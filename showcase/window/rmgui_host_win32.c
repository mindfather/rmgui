/*
 * rmgui_host_win32.c — the Win32 window host of the RMGui showcase.
 *
 * A sibling of web/rmgui.js on Windows, through user32, gdi32 and comdlg32
 * alone: it opens one window, presents the sheet the showcase paints and
 * forwards input to the entry points rmgui_showcase.h declares, with the
 * browser host's key numbering, frame pacing and transports. Nothing here
 * lays out, styles or paints; the window shows the sheet's pixels 1:1.
 *
 *   present   the sheet is converted into a top-down 32-bit DIB section and
 *             each frame blits only the rect rmgui_showcase_damage reports;
 *             WM_PAINT blits the invalid rect from the DIB, which always
 *             holds the last frame.
 *   pace      rmgui_showcase_advance's wake decides the next frame: 0 waits
 *             for a message, 1 the next frame (FRAME_MS), N a timeout N ms
 *             out. The thread sleeps in MsgWaitForMultipleObjectsEx with that
 *             timeout, so an idle page costs no CPU. The clock moves by real
 *             time, at most max(wake, 100) ms a frame, and not at all while
 *             idle, as in the browser.
 *   scale     the UI scale is the window's DPI (96 = 100%): per-monitor aware
 *             where Windows offers it, followed on WM_DPICHANGED.
 *   input     mouse, both wheels, keys (WM_KEYDOWN for the showcase keys,
 *             WM_CHAR / WM_UNICHAR for text), Ctrl+A / Ctrl+C as page
 *             commands, Ctrl+V pastes; WM_SYSKEYDOWN forwards Alt mnemonics.
 *   clipboard every copy the page makes goes to the clipboard as
 *             CF_UNICODETEXT.
 *   cursor    while rmgui_showcase_cursor_hidden() reads 1 (a page paints
 *             its own cursor) WM_SETCURSOR sets no cursor over the client
 *             area; otherwise the class arrow.
 *   files     export and import go through GetSaveFileNameW and
 *             GetOpenFileNameW, opened from the message loop (never from
 *             inside a window procedure); a cancel does nothing.
 *
 * Failures a user must see (a refused init or frame) are message boxes; the
 * title carries the last notice (a saved export, a refused paste).
 *
 * usage: rmgui-showcase-window.exe [--page N] [--import PATH]
 */
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <commdlg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "../rmgui_showcase.h"

/* The pause between frames while the wake asks for the next one. */
#define FRAME_MS 16u
#define BASE_DPI 96
#define NOTICE_CAP 160
#define TITLE_CAP 256
#define PATH_CAP 4096
#define CLASS_NAME L"RMGuiShowcaseWindow"

/* Messages and constants newer SDKs name; declared here so the exe runs
 * (and builds) where they are absent. */
#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif
#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif
#ifndef WM_UNICHAR
#define WM_UNICHAR 0x0109
#endif
#ifndef UNICODE_NOCHAR
#define UNICODE_NOCHAR 0xFFFF
#endif

typedef BOOL(WINAPI *set_awareness_context_fn)(HANDLE);
typedef BOOL(WINAPI *set_aware_fn)(void);
typedef UINT(WINAPI *dpi_for_window_fn)(HWND);
typedef BOOL(WINAPI *adjust_for_dpi_fn)(LPRECT, DWORD, BOOL, DWORD, UINT);

static const DWORD window_style = WS_OVERLAPPEDWINDOW;
static HWND hwnd;
static int ready;
static dpi_for_window_fn dpi_for_window;
static adjust_for_dpi_fn adjust_for_dpi;

/* The sheet as a top-down BGRX DIB; always holds the last frame. */
static HDC memory_dc;
static HBITMAP dib;
static HGDIOBJ previous_bitmap;
static uint32_t *dib_bits;
static int dib_w, dib_h;

static int scale = 100;
static int client_w, client_h;
static int want_frame = 1;
static int want_resize;
static int tracking_leave;
static int primary_capture, middle_capture;
static int wheel_x_remainder, wheel_y_remainder;
static WCHAR high_surrogate;

static unsigned clip_serial;
static int export_serial;
static unsigned import_serial;
static int want_export_dialog;
static int want_import_dialog;
static int title_page = -1;
static char notice[NOTICE_CAP];
/* rmgui_showcase_cursor_hidden() as the last frame read it. */
static int cursor_hidden;

static int animating;
static unsigned due;
static unsigned long long last_ms, deadline_ms;
static LARGE_INTEGER counter_hz;

static unsigned long long now_ms(void)
{
    LARGE_INTEGER counter;
    QueryPerformanceCounter(&counter);
    return (unsigned long long)(counter.QuadPart / (counter_hz.QuadPart / 1000));
}

static double report_now_ms(void)
{
    LARGE_INTEGER counter;
    if (!QueryPerformanceCounter(&counter))
        return -1.0;
    return (double)counter.QuadPart * 1000.0 / (double)counter_hz.QuadPart;
}

/* UTF-8 `text` as UTF-16 into `out` (cap units, NUL included); 0 on
 * failure. */
static int widen(const char *text, WCHAR *out, int cap)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, out, cap);
    if (n == 0 && cap > 0)
        out[0] = 0;
    return n;
}

static void report(const char *what)
{
    WCHAR text[RMGUI_SHOWCASE_MESSAGE_CAP * 2 + 64];
    char line[RMGUI_SHOWCASE_MESSAGE_CAP + 64];
    const char *why = rmgui_showcase_diagnostic();

    (void)snprintf(line, sizeof line, "%s%s%s", what, why[0] ? ": " : "", why);
    (void)widen(line, text, (int)(sizeof text / sizeof text[0]));
    MessageBoxW(hwnd, text, L"RMGui showcase", MB_OK | MB_ICONERROR);
}

static void say(const char *text)
{
    (void)snprintf(notice, sizeof notice, "%s", text);
    title_page = -1;
    want_frame = 1;
}

static void update_title(void)
{
    char title[TITLE_CAP];
    WCHAR wide[TITLE_CAP];
    int page = rmgui_showcase_page();

    if (page == title_page)
        return;
    if (title_page >= 0)
        notice[0] = '\0';
    title_page = page;
    (void)snprintf(title, sizeof title, "RMGui showcase: %s%s%s",
                   rmgui_showcase_page_label(page), notice[0] ? " - " : "", notice);
    if (widen(title, wide, TITLE_CAP) != 0)
        SetWindowTextW(hwnd, wide);
}

/* ------------------------------------------------------------ scale */

static void load_dpi_functions(void)
{
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    set_awareness_context_fn set_context;
    set_aware_fn set_aware;

    if (user32 == NULL)
        return;
    /* Function pointers pass through void (*)(void), the one conversion
     * target GCC does not warn about. */
    set_context = (set_awareness_context_fn)(void (*)(void))GetProcAddress(
        user32, "SetProcessDpiAwarenessContext");
    set_aware = (set_aware_fn)(void (*)(void))GetProcAddress(user32, "SetProcessDPIAware");
    dpi_for_window = (dpi_for_window_fn)(void (*)(void))GetProcAddress(user32, "GetDpiForWindow");
    adjust_for_dpi =
        (adjust_for_dpi_fn)(void (*)(void))GetProcAddress(user32, "AdjustWindowRectExForDpi");
    /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
    if (set_context == NULL || !set_context((HANDLE)(INT_PTR)-4)) {
        if (set_aware != NULL)
            (void)set_aware();
    }
}

static int scale_of(UINT dpi)
{
    int percent = (int)((dpi * 100u + BASE_DPI / 2) / BASE_DPI);
    return percent < 100 ? 100 : percent > 400 ? 400 : percent;
}

static UINT window_dpi(void)
{
    UINT dpi = dpi_for_window != NULL ? dpi_for_window(hwnd) : 0;
    if (dpi == 0) {
        HDC dc = GetDC(hwnd);
        dpi = (UINT)GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(hwnd, dc);
    }
    return dpi != 0 ? dpi : BASE_DPI;
}

/* The outer size of a window whose client area is w x h at `dpi`. */
static SIZE outer_size(int w, int h, UINT dpi)
{
    RECT rect = {0, 0, w, h};
    SIZE size;
    if (adjust_for_dpi == NULL || !adjust_for_dpi(&rect, window_style, FALSE, 0, dpi))
        (void)AdjustWindowRectEx(&rect, window_style, FALSE, 0);
    size.cx = rect.right - rect.left;
    size.cy = rect.bottom - rect.top;
    return size;
}

/* ---------------------------------------------------------- present */

static void convert(int x, int y, int w, int h)
{
    const uint8_t *pixels = rmgui_showcase_pixels();
    int row, col;

    GdiFlush();
    for (row = y; row < y + h; ++row) {
        const uint8_t *src = pixels + ((size_t)row * (size_t)dib_w + (size_t)x) * 4u;
        uint32_t *dst = dib_bits + (size_t)row * (size_t)dib_w + (size_t)x;
        for (col = 0; col < w; ++col, src += 4)
            dst[col] = (uint32_t)src[2] | (uint32_t)src[1] << 8 | (uint32_t)src[0] << 16;
    }
}

static void release_dib(void)
{
    if (memory_dc != NULL) {
        SelectObject(memory_dc, previous_bitmap);
        DeleteDC(memory_dc);
        memory_dc = NULL;
    }
    if (dib != NULL) {
        DeleteObject(dib);
        dib = NULL;
    }
    dib_bits = NULL;
}

/* A DIB of the sheet's size, filled from the sheet. -1 when GDI refuses. */
static int rebuild_dib(void)
{
    BITMAPINFO info;
    void *bits = NULL;

    release_dib();
    dib_w = rmgui_showcase_width();
    dib_h = rmgui_showcase_height();
    memset(&info, 0, sizeof info);
    info.bmiHeader.biSize = sizeof info.bmiHeader;
    info.bmiHeader.biWidth = dib_w;
    info.bmiHeader.biHeight = -dib_h;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    dib = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &bits, NULL, 0);
    memory_dc = CreateCompatibleDC(NULL);
    if (dib == NULL || memory_dc == NULL || bits == NULL) {
        release_dib();
        return -1;
    }
    dib_bits = (uint32_t *)bits;
    previous_bitmap = SelectObject(memory_dc, dib);
    convert(0, 0, dib_w, dib_h);
    return 0;
}

/* The DIB rect (x, y, w, h), clipped to the sheet, onto `dc`. */
static void blit(HDC dc, int x, int y, int w, int h)
{
    if (x + w > dib_w)
        w = dib_w - x;
    if (y + h > dib_h)
        h = dib_h - y;
    if (memory_dc != NULL && w > 0 && h > 0)
        BitBlt(dc, x, y, w, h, memory_dc, x, y, SRCCOPY);
}

static void present(int x, int y, int w, int h)
{
    HDC dc = GetDC(hwnd);
    blit(dc, x, y, w, h);
    ReleaseDC(hwnd, dc);
}

/* WM_PAINT: the invalid rect from the DIB; client area past the sheet is
 * black. */
static void paint(void)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(hwnd, &ps);
    RECT r = ps.rcPaint;
    HBRUSH black = (HBRUSH)GetStockObject(BLACK_BRUSH);

    blit(dc, r.left, r.top, r.right - r.left, r.bottom - r.top);
    if (r.right > dib_w) {
        RECT right = {dib_w, r.top, r.right, r.bottom};
        FillRect(dc, &right, black);
    }
    if (r.bottom > dib_h) {
        RECT below = {r.left, dib_h, r.right < dib_w ? r.right : dib_w, r.bottom};
        FillRect(dc, &below, black);
    }
    EndPaint(hwnd, &ps);
}

/* --------------------------------------------------------- clipboard */

static void sync_clipboard(void)
{
    unsigned serial = rmgui_showcase_clipboard_serial();
    const char *text;
    HGLOBAL memory;
    WCHAR *wide;
    int units;

    if (serial == clip_serial)
        return;
    clip_serial = serial;
    text = rmgui_showcase_clipboard();
    units = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    if (units <= 0)
        return;
    memory = GlobalAlloc(GMEM_MOVEABLE, (SIZE_T)units * sizeof(WCHAR));
    if (memory == NULL) {
        say("out of memory for the clipboard copy");
        return;
    }
    wide = (WCHAR *)GlobalLock(memory);
    (void)MultiByteToWideChar(CP_UTF8, 0, text, -1, wide, units);
    GlobalUnlock(memory);
    if (!OpenClipboard(hwnd)) {
        GlobalFree(memory);
        say("the clipboard is busy; the copy did not reach it");
        return;
    }
    EmptyClipboard();
    if (SetClipboardData(CF_UNICODETEXT, memory) == NULL) {
        GlobalFree(memory);
        say("the clipboard refused the copy");
    }
    CloseClipboard();
}

static void paste(void)
{
    HANDLE memory;
    const WCHAR *wide;
    char *text;
    int bytes;

    if (!OpenClipboard(hwnd))
        return;
    memory = GetClipboardData(CF_UNICODETEXT);
    wide = memory != NULL ? (const WCHAR *)GlobalLock(memory) : NULL;
    if (wide == NULL) {
        CloseClipboard();
        return;
    }
    bytes = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);
    if (bytes > 1 && (unsigned)bytes - 1u > RMGUI_STYLE_DEFAULT_MAX_BYTES) {
        say("clipboard text is over the style cap; not pasted");
    } else if (bytes > 1 && (text = malloc((size_t)bytes)) != NULL) {
        (void)WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, bytes, NULL, NULL);
        (void)rmgui_showcase_paste_text(text, (size_t)bytes - 1u);
        free(text);
        want_frame = 1;
    }
    GlobalUnlock(memory);
    CloseClipboard();
}

/* ----------------------------------------------------- file dialogs */

static void import_file(const WCHAR *path)
{
    FILE *in = _wfopen(path, L"rb");
    char *text;
    size_t got;

    if (in == NULL) {
        say("could not open the chosen file");
        return;
    }
    /* One byte past the cap, so the decoder refuses an oversized file with
     * its own diagnostic instead of reading a truncated one. */
    text = malloc(RMGUI_STYLE_DEFAULT_MAX_BYTES + 2u);
    if (text == NULL) {
        fclose(in);
        say("out of memory for the import");
        return;
    }
    got = fread(text, 1, RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u, in);
    if (ferror(in)) {
        say("could not read the chosen file");
    } else {
        text[got] = '\0';
        (void)rmgui_showcase_install_text(text, got);
        want_frame = 1;
    }
    fclose(in);
    free(text);
}

static void import_dialog(void)
{
    static WCHAR path[PATH_CAP];
    OPENFILENAMEW dialog;

    path[0] = 0;
    memset(&dialog, 0, sizeof dialog);
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = hwnd;
    dialog.lpstrFilter = L"KDL style declaration (*.kdl)\0*.kdl\0All files\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = PATH_CAP;
    dialog.lpstrTitle = L"Import a style declaration";
    dialog.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog))
        import_file(path);
    else if (CommDlgExtendedError() != 0)
        say("the file dialog failed");
}

static void export_dialog(void)
{
    static WCHAR path[PATH_CAP];
    OPENFILENAMEW dialog;
    const char *text = rmgui_showcase_export_text();
    size_t bytes = strlen(text);
    FILE *out;
    int written;

    if (widen(rmgui_showcase_export_filename(), path, PATH_CAP) == 0)
        path[0] = 0;
    memset(&dialog, 0, sizeof dialog);
    dialog.lStructSize = sizeof dialog;
    dialog.hwndOwner = hwnd;
    dialog.lpstrFilter = L"KDL style declaration (*.kdl)\0*.kdl\0All files\0*.*\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = PATH_CAP;
    dialog.lpstrTitle = L"Export the style declaration";
    dialog.lpstrDefExt = L"kdl";
    dialog.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&dialog)) {
        if (CommDlgExtendedError() != 0)
            say("the file dialog failed");
        return;
    }
    out = _wfopen(path, L"wb");
    written = out != NULL && fwrite(text, 1, bytes, out) == bytes;
    if (out != NULL && fclose(out) != 0)
        written = 0;
    say(written ? "saved the style declaration" : "could not write the export");
}

/* After a frame: a verified export or an import request the page made since
 * the last one, for the message loop to open a dialog for. */
static void note_requests(void)
{
    int serial = rmgui_showcase_export_serial();
    unsigned request = rmgui_showcase_import_serial();

    if (serial != export_serial) {
        export_serial = serial;
        if (rmgui_showcase_export_ok() == 1 && rmgui_showcase_export_text()[0] != '\0')
            want_export_dialog = 1;
    }
    if (request != import_serial) {
        import_serial = request;
        want_import_dialog = 1;
    }
}

/* Over the client area the cursor is none while the page paints its own,
 * else the class arrow. */
static int set_client_cursor(void)
{
    SetCursor(cursor_hidden ? NULL : LoadCursorW(NULL, (LPCWSTR)IDC_ARROW));
    return 1;
}

/* A change of rmgui_showcase_cursor_hidden applies at once when the pointer
 * is over the client area, not at its next move. */
static void sync_cursor(void)
{
    int hidden = rmgui_showcase_cursor_hidden();
    POINT at;
    RECT client;

    if (hidden == cursor_hidden)
        return;
    cursor_hidden = hidden;
    if (GetCursorPos(&at) && WindowFromPoint(at) == hwnd && ScreenToClient(hwnd, &at) &&
        GetClientRect(hwnd, &client) && PtInRect(&client, at))
        (void)set_client_cursor();
}

/* ------------------------------------------------------------- frame */
static int apply_resize(void);

/* One frame: the clock by the real time since the last one while the page
 * animates, a paint, the damage presented, then the transports. -1 when the
 * showcase failed the frame. */
static int step(unsigned long long now)
{
    unsigned dt = 0;
    unsigned wake;
    int x, y, w, h;
    int resized;

    if (animating) {
        unsigned long long cap = due > 100u ? due : 100u;
        dt = (unsigned)(now - last_ms < cap ? now - last_ms : cap);
    }
    want_frame = 0;
    wake = rmgui_showcase_advance(dt);
    resized = want_resize && apply_resize();
    if (resized) wake = rmgui_showcase_advance(0);
    if (!resized && rmgui_showcase_frame() != 0) {
        report("the showcase failed a frame");
        return -1;
    }
    if (dib_w != rmgui_showcase_width() || dib_h != rmgui_showcase_height() || dib == NULL) {
        if (rebuild_dib() != 0) {
            report("out of memory for the window image");
            return -1;
        }
        (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
        InvalidateRect(hwnd, NULL, FALSE);
    } else if (rmgui_showcase_damage(&x, &y, &w, &h) != 0) {
        convert(x, y, w, h);
        present(x, y, w, h);
    }
    note_requests();
    sync_clipboard();
    update_title();
    sync_cursor();
    due = wake;
    animating = wake != 0;
    last_ms = now;
    deadline_ms = now + (wake == 1 ? FRAME_MS : wake);
    return 0;
}

/* Re-lay out at the client size and scale; a refused size keeps the sheet. */
static int apply_resize(void)
{
    int old_scale = 0;
    int changed;

    (void)sscanf(rmgui_showcase_scale_line(), "percent=%d", &old_scale);
    changed = client_w != rmgui_showcase_width() ||
        client_h != rmgui_showcase_height() || scale != old_scale;
    want_resize = 0;
    if (client_w <= 0 || client_h <= 0)
        return 0;
    if (rmgui_showcase_resize(client_w, client_h, scale) != 0) {
        say("the showcase refused this window size");
        return 0;
    }
    return changed;
}

/* ------------------------------------------------------------- input */

static unsigned key_mods(void)
{
    return (GetKeyState(VK_SHIFT) < 0 ? RMGUI_INPUT_MOD_SHIFT : 0u) |
           (GetKeyState(VK_CONTROL) < 0 ? RMGUI_INPUT_MOD_CTRL : 0u);
}

static unsigned pointer_mods(WPARAM wparam)
{
    return ((wparam & MK_SHIFT) ? RMGUI_INPUT_MOD_SHIFT : 0u) |
           ((wparam & MK_CONTROL) ? RMGUI_INPUT_MOD_CTRL : 0u);
}

/* The rmgui_showcase_key_t a virtual key forwards, or -1. */
static int key_of(WPARAM vk)
{
    switch (vk) {
    case VK_TAB: return RMGUI_SHOWCASE_KEY_TAB;
    case VK_LEFT: return RMGUI_SHOWCASE_KEY_LEFT;
    case VK_RIGHT: return RMGUI_SHOWCASE_KEY_RIGHT;
    case VK_HOME: return RMGUI_SHOWCASE_KEY_HOME;
    case VK_END: return RMGUI_SHOWCASE_KEY_END;
    case VK_SPACE: return RMGUI_SHOWCASE_KEY_SPACE;
    case VK_RETURN: return RMGUI_SHOWCASE_KEY_ENTER;
    case VK_BACK: return RMGUI_SHOWCASE_KEY_BACKSPACE;
    case VK_DELETE: return RMGUI_SHOWCASE_KEY_DELETE;
    case VK_ESCAPE: return RMGUI_SHOWCASE_KEY_ESCAPE;
    case VK_UP: return RMGUI_SHOWCASE_KEY_UP;
    case VK_DOWN: return RMGUI_SHOWCASE_KEY_DOWN;
    case VK_PRIOR: return RMGUI_SHOWCASE_KEY_PAGE_UP;
    case VK_NEXT: return RMGUI_SHOWCASE_KEY_PAGE_DOWN;
    default: return -1;
    }
}

static void key_down(WPARAM vk)
{
    int ctrl = GetKeyState(VK_CONTROL) < 0;
    int alt = GetKeyState(VK_MENU) < 0;
    int key;

    if (ctrl && !alt && (vk == 'A' || vk == 'C')) {
        (void)rmgui_showcase_command(vk == 'A' ? RMGUI_SHOWCASE_COMMAND_SELECT_ALL
                                               : RMGUI_SHOWCASE_COMMAND_COPY);
        want_frame = 1;
        return;
    }
    if (ctrl && !alt && vk == 'V') {
        paste();
        return;
    }
    if ((ctrl || alt || GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) &&
        ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))) {
        unsigned mods = key_mods() | (alt ? RMGUI_INPUT_MOD_ALT : 0u) |
            ((GetKeyState(VK_LWIN) < 0 || GetKeyState(VK_RWIN) < 0) ? RMGUI_INPUT_MOD_META : 0u);
        rmgui_showcase_character((uint32_t)vk, mods);
        want_frame = 1;
        return;
    }
    key = key_of(vk);
    if (key < 0)
        return;
    rmgui_showcase_key(key, key_mods());
    want_frame = 1;
}

/* Printable text: one codepoint as UTF-8. Control characters and the space
 * (a showcase key) are not text; Ctrl without Alt (AltGr) is a shortcut. */
static void text_input(unsigned long codepoint)
{
    char bytes[5];
    int ctrl = GetKeyState(VK_CONTROL) < 0;
    int alt = GetKeyState(VK_MENU) < 0;

    if (codepoint < 0x20 || codepoint == 0x20 || codepoint == 0x7f || (ctrl && !alt) ||
        codepoint > 0x10ffff)
        return;
    if (codepoint < 0x80) {
        bytes[0] = (char)codepoint;
        bytes[1] = 0;
    } else if (codepoint < 0x800) {
        bytes[0] = (char)(0xc0 | (codepoint >> 6));
        bytes[1] = (char)(0x80 | (codepoint & 0x3f));
        bytes[2] = 0;
    } else if (codepoint < 0x10000) {
        bytes[0] = (char)(0xe0 | (codepoint >> 12));
        bytes[1] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
        bytes[2] = (char)(0x80 | (codepoint & 0x3f));
        bytes[3] = 0;
    } else {
        bytes[0] = (char)(0xf0 | (codepoint >> 18));
        bytes[1] = (char)(0x80 | ((codepoint >> 12) & 0x3f));
        bytes[2] = (char)(0x80 | ((codepoint >> 6) & 0x3f));
        bytes[3] = (char)(0x80 | (codepoint & 0x3f));
        bytes[4] = 0;
    }
    rmgui_showcase_text(bytes);
    want_frame = 1;
}

static void char_unit(WCHAR unit)
{
    if (unit >= 0xd800 && unit <= 0xdbff) {
        high_surrogate = unit;
        return;
    }
    if (unit >= 0xdc00 && unit <= 0xdfff) {
        if (high_surrogate != 0)
            text_input(0x10000ul + (((unsigned long)high_surrogate - 0xd800ul) << 10) +
                       ((unsigned long)unit - 0xdc00ul));
        high_surrogate = 0;
        return;
    }
    high_surrogate = 0;
    text_input(unit);
}

/* Positive detents move content toward each axis' end: a wheel turned
 * toward the user (negative delta) scrolls down, a tilt right scrolls
 * right. Partial deltas of fine wheels accumulate to whole detents. */
static void wheel(HWND window, LPARAM lparam, int delta, int horizontal)
{
    POINT point;
    int *remainder = horizontal ? &wheel_x_remainder : &wheel_y_remainder;
    int notches;

    *remainder += delta;
    notches = *remainder / WHEEL_DELTA;
    if (notches == 0)
        return;
    *remainder -= notches * WHEEL_DELTA;
    point.x = (short)LOWORD(lparam);
    point.y = (short)HIWORD(lparam);
    ScreenToClient(window, &point);
    if (horizontal)
        rmgui_showcase_wheel(point.x, point.y, notches, 0);
    else
        rmgui_showcase_wheel(point.x, point.y, 0, -notches);
    want_frame = 1;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam)
{
    int x = (short)LOWORD(lparam);
    int y = (short)HIWORD(lparam);

    if (!ready)
        return DefWindowProcW(window, message, wparam, lparam);
    switch (message) {
    case WM_PAINT: paint(); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (wparam != SIZE_MINIMIZED && (x != client_w || y != client_h)) {
            client_w = x;
            client_h = y;
            want_resize = 1;
            /* The modal size loop runs no message loop of ours: frame here. */
            (void)step(now_ms());
        }
        return 0;
    case WM_DPICHANGED: {
        const RECT *suggested = (const RECT *)lparam;
        scale = scale_of(HIWORD(wparam));
        want_resize = 1;
        SetWindowPos(window, NULL, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        MINMAXINFO *info = (MINMAXINFO *)lparam;
        const char *min = strstr(rmgui_showcase_scale_line(), "min=");
        int w = 0, h = 0;
        if (min != NULL && sscanf(min, "min=%dx%d", &w, &h) == 2) {
            SIZE outer = outer_size(w, h, window_dpi());
            info->ptMinTrackSize.x = outer.cx;
            info->ptMinTrackSize.y = outer.cy;
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (!tracking_leave) {
            TRACKMOUSEEVENT track;
            track.cbSize = sizeof track;
            track.dwFlags = TME_LEAVE;
            track.hwndTrack = window;
            track.dwHoverTime = 0;
            tracking_leave = TrackMouseEvent(&track) != 0;
        }
        rmgui_showcase_pointer_mods(pointer_mods(wparam));
        if (rmgui_showcase_pointer_move_repaints(x, y) != 0)
            want_frame = 1;
        return 0;
    case WM_MOUSELEAVE:
        tracking_leave = 0;
        rmgui_showcase_pointer_leave();
        want_frame = 1;
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
        if (message == WM_LBUTTONDOWN) {
            if (!middle_capture)
                SetCapture(window);
            primary_capture = 1;
        }
        rmgui_showcase_pointer_mods(pointer_mods(wparam));
        rmgui_showcase_pointer_button(x, y, message == WM_LBUTTONDOWN);
        if (message == WM_LBUTTONUP) {
            primary_capture = 0;
            if (!middle_capture)
                ReleaseCapture();
        }
        want_frame = 1;
        return 0;
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
        if (message == WM_MBUTTONDOWN) {
            if (!primary_capture)
                SetCapture(window);
            middle_capture = 1;
        }
        rmgui_showcase_pointer_middle(x, y, message == WM_MBUTTONDOWN);
        if (message == WM_MBUTTONUP) {
            middle_capture = 0;
            if (!primary_capture)
                ReleaseCapture();
        }
        want_frame = 1;
        return 0;
    case WM_RBUTTONUP:
        rmgui_showcase_pointer_mods(pointer_mods(wparam));
        rmgui_showcase_pointer_move(x, y);
        (void)rmgui_showcase_context_click(x, y);
        want_frame = 1;
        return 0;
    case WM_MOUSEWHEEL: wheel(window, lparam, GET_WHEEL_DELTA_WPARAM(wparam), 0); return 0;
    case WM_MOUSEHWHEEL: wheel(window, lparam, GET_WHEEL_DELTA_WPARAM(wparam), 1); return 0;
    case WM_SYSKEYDOWN:
        if ((wparam >= 'A' && wparam <= 'Z') || (wparam >= '0' && wparam <= '9')) {
            key_down(wparam);
            return 0;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    case WM_SYSCHAR:
        if (wparam >= 0x20 && wparam <= 0x7e) return 0;
        return DefWindowProcW(window, message, wparam, lparam);
    case WM_KEYDOWN: key_down(wparam); return 0;
    case WM_KEYUP:
    case WM_SYSKEYUP:
        rmgui_showcase_pointer_mods(key_mods());
        want_frame = 1;
        return 0;
    case WM_CAPTURECHANGED:
        if ((primary_capture || middle_capture) && (HWND)lparam != window) {
            if (primary_capture)
                rmgui_showcase_key(RMGUI_SHOWCASE_KEY_ESCAPE, 0);
            primary_capture = middle_capture = 0;
            rmgui_showcase_pointer_leave();
            want_frame = 1;
        }
        return 0;
    case WM_CHAR: char_unit((WCHAR)wparam); return 0;
    case WM_UNICHAR:
        if (wparam == UNICODE_NOCHAR)
            return TRUE;
        text_input((unsigned long)wparam);
        return FALSE;
    case WM_CLOSE: DestroyWindow(window); return 0;
    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT)
            return set_client_cursor();
        return DefWindowProcW(window, message, wparam, lparam);
    case WM_DESTROY: PostQuitMessage(0); return 0;
    default: return DefWindowProcW(window, message, wparam, lparam);
    }
}

/* ------------------------------------------------------------- setup */

static int open_window(HINSTANCE instance)
{
    WNDCLASSEXW window_class;
    UINT dpi;

    memset(&window_class, 0, sizeof window_class);
    window_class.cbSize = sizeof window_class;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = instance;
    window_class.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    window_class.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    window_class.lpszClassName = CLASS_NAME;
    if (RegisterClassExW(&window_class) == 0)
        return -1;
    hwnd = CreateWindowExW(0, CLASS_NAME, L"RMGui showcase", window_style, CW_USEDEFAULT,
                           CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, instance,
                           NULL);
    if (hwnd == NULL)
        return -1;
    dpi = window_dpi();
    scale = scale_of(dpi);
    return (int)dpi;
}

static int run(int page, const WCHAR *import_path)
{
    MSG message;
    int status = 0;
    int dpi;
    SIZE outer;

    dpi = open_window(GetModuleHandleW(NULL));
    if (dpi < 0) {
        MessageBoxW(NULL, L"cannot create the window", L"RMGui showcase", MB_OK | MB_ICONERROR);
        return 1;
    }
    if (rmgui_showcase_init(0, 0, scale) != 0) {
        report("the showcase surface did not initialise");
        return 1;
    }
    rmgui_showcase_set_clock(report_now_ms);
    rmgui_showcase_set_host_info("build_target=windows\nhost=win32\n");
    if (page >= 0 && rmgui_showcase_select_page(page) != 0) {
        report("--page could not be selected");
        rmgui_showcase_shutdown();
        return 1;
    }
    if (import_path != NULL)
        import_file(import_path);
    export_serial = rmgui_showcase_export_serial();
    import_serial = rmgui_showcase_import_serial();
    clip_serial = rmgui_showcase_clipboard_serial();
    client_w = rmgui_showcase_width();
    client_h = rmgui_showcase_height();
    outer = outer_size(client_w, client_h, (UINT)dpi);
    /* Ready first: a client area the system sizes differently from the sheet
     * (a screen smaller than it) reaches the showcase as a WM_SIZE. */
    ready = 1;
    SetWindowPos(hwnd, NULL, 0, 0, outer.cx, outer.cy, SWP_NOMOVE | SWP_NOZORDER);
    ShowWindow(hwnd, SW_SHOWDEFAULT);

    for (;;) {
        unsigned long long now;
        DWORD timeout;

        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE)) {
            if (message.message == WM_QUIT) {
                status = (int)message.wParam;
                goto done;
            }
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        now = now_ms();
        if ((want_resize || want_frame || (animating && now >= deadline_ms)) && step(now) != 0) {
            status = 1;
            break;
        }
        if (want_export_dialog) {
            want_export_dialog = 0;
            export_dialog();
            continue;
        }
        if (want_import_dialog) {
            want_import_dialog = 0;
            import_dialog();
            continue;
        }
        if (want_frame || want_resize)
            continue;
        now = now_ms();
        timeout = !animating ? INFINITE
                  : deadline_ms > now ? (DWORD)(deadline_ms - now)
                                      : 0;
        (void)MsgWaitForMultipleObjectsEx(0, NULL, timeout, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
done:
    release_dib();
    if (IsWindow(hwnd))
        DestroyWindow(hwnd);
    rmgui_showcase_shutdown();
    return status;
}

int wmain(int argc, wchar_t **argv)
{
    int page = -1;
    const WCHAR *import_path = NULL;
    int i;

    QueryPerformanceFrequency(&counter_hz);
    for (i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--page") == 0 && i + 1 < argc) {
            WCHAR *end;
            long value = wcstol(argv[++i], &end, 10);
            if (*end != 0 || value < 0 || value >= RMGUI_SHOWCASE_PAGE_COUNT) {
                MessageBoxW(NULL, L"--page wants a page number", L"RMGui showcase",
                            MB_OK | MB_ICONERROR);
                return 2;
            }
            page = (int)value;
        } else if (wcscmp(argv[i], L"--import") == 0 && i + 1 < argc) {
            import_path = argv[++i];
        } else {
            MessageBoxW(NULL,
                        L"usage: rmgui-showcase-window.exe [--page N] [--import PATH]",
                        L"RMGui showcase", MB_OK | MB_ICONINFORMATION);
            return wcscmp(argv[i], L"--help") == 0 ? 0 : 2;
        }
    }
    load_dpi_functions();
    return run(page, import_path);
}
