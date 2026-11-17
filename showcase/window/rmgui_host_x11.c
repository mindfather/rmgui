/*
 * rmgui_host_x11.c — the X11 window host of the RMGui showcase.
 *
 * A sibling of web/rmgui.js on an X11 desktop, through Xlib alone: it opens
 * one window, presents the sheet the showcase paints and forwards input to
 * the entry points rmgui_showcase.h declares, with the browser host's key
 * numbering, frame pacing and transports. Nothing here lays out, styles or
 * paints; the window shows the sheet's pixels 1:1.
 *
 *   present   the sheet is converted into an XImage in the window's visual
 *             (TrueColor only) and each frame puts only the rect
 *             rmgui_showcase_damage reports; an Expose puts the exposed rect
 *             from that image, which always holds the last frame.
 *   pace      rmgui_showcase_advance's wake decides the next frame: 0 waits
 *             for an event, 1 the next frame (FRAME_MS), N a timer N ms out.
 *             The process sleeps in select() on the X connection and the
 *             file-dialog pipe with that timeout, so an idle page costs no
 *             CPU. The clock moves by real time, at most max(wake, 100) ms a
 *             frame, and not at all while idle, as in the browser.
 *   scale     the UI scale is the desktop's Xft.dpi (96 dpi = 100%) from the
 *             root window's RESOURCE_MANAGER, followed when it changes.
 *   input     pointer, wheel (buttons 4-7), keys (Xutf8LookupString through
 *             an input method), Ctrl+A / Ctrl+C as page commands, Ctrl+V as
 *             a paste of CLIPBOARD; modified character chords retain Alt/Meta.
 *   clipboard every copy the page makes becomes this window's CLIPBOARD
 *             selection (UTF8_STRING).
 *   cursor    while rmgui_showcase_cursor_hidden() reads 1 (a page paints
 *             its own cursor) the window's cursor is a blank 1x1 pixmap
 *             cursor; XUndefineCursor gives the parent's back.
 *   files     export and import go through the desktop's file picker:
 *             `kdialog --attach XID`, else `zenity --attach=XID`, run as a
 *             child whose stdout (the chosen path) is read without blocking
 *             in the same select(), so frames keep painting while it is
 *             open; at most one dialog at a time, and a cancel does nothing.
 *             With neither tool on PATH, export writes the page's file name
 *             into the working directory and import takes a paste or
 *             --import PATH; the window title says which happened.
 *
 * usage: rmgui-showcase-window [--page N] [--import PATH]
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>

#include "../rmgui_showcase.h"

/* The pause between frames while the wake asks for the next one. */
#define FRAME_MS 16u
/* The desktop's reference density: Xft.dpi 96 is UI scale 100%. */
#define BASE_DPI 96.0
#define TITLE_CAP 256
#define NOTICE_CAP 160
#define WINDOW_NAME "rmgui-showcase-window"

static Display *dpy;
static Window root;
static Window win;
static Visual *visual;
static int depth;
static GC gc;
static XIC xic;
static XIM xim;
static Atom atom_protocols, atom_delete, atom_clipboard, atom_utf8, atom_targets,
    atom_paste, atom_net_wm_name;

/* The sheet in the window's pixel format; always holds the last frame. */
static XImage *image;
static unsigned red_shift, red_bits, green_shift, green_bits, blue_shift, blue_bits;

static int scale = 100;
static int window_w, window_h;
static int want_frame = 1;
static int want_resize;
static int running = 1;
static int primary_down;
/* The server time of the last input event: selection ownership's stamp. */
static Time input_time = CurrentTime;

/* The copy the CLIPBOARD selection serves while this window owns it. */
static char *clip_text;
static size_t clip_bytes;
static unsigned clip_serial;

static int export_serial;
static unsigned import_serial;
static int title_page = -1;
static char notice[NOTICE_CAP];
/* The blank cursor, made the first time a page hides the system one, and
 * whether the window wears it. */
static Cursor blank_cursor;
static int cursor_hidden;

typedef enum { DIALOG_NONE, DIALOG_IMPORT, DIALOG_EXPORT } dialog_kind_t;

/* The one file dialog that may be open: its child and the read end of its
 * stdout, which collects the chosen path. */
static struct {
    dialog_kind_t kind;
    pid_t pid;
    int fd;
    char path[PATH_MAX + 2];
    size_t length;
} dialog = {DIALOG_NONE, -1, -1, {0}, 0};

static int fail(const char *what)
{
    const char *why = rmgui_showcase_diagnostic();
    fprintf(stderr, "rmgui-showcase-window: %s%s%s\n", what, why[0] ? ": " : "", why);
    return 1;
}

/* A protocol error is reported and the session goes on: most come from
 * another client's window vanishing mid-request (a selection requestor).
 * Xlib's default handler would exit. */
static int x_error(Display *display, XErrorEvent *error)
{
    char text[128];
    XGetErrorText(display, error->error_code, text, sizeof text);
    fprintf(stderr, "rmgui-showcase-window: X error: %s (request %d)\n", text,
            error->request_code);
    return 0;
}

static void say(const char *text)
{
    fprintf(stderr, "rmgui-showcase-window: %s\n", text);
    (void)snprintf(notice, sizeof notice, "%s", text);
    want_frame = 1;
    title_page = -1;
}

static unsigned long long now_ms(void)
{
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned long long)ts.tv_sec * 1000ull + (unsigned long long)ts.tv_nsec / 1000000ull;
}

static double report_now_ms(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0)
        return -1.0;
    return (double)ts.tv_sec * 1000.0 + (double)ts.tv_nsec / 1000000.0;
}

/* ------------------------------------------------------------ scale */

/* Xft.dpi from the root window's RESOURCE_MANAGER as a UI scale percent,
 * clamped to the showcase's 100..400; 100 when the desktop sets none. */
static int desktop_scale(void)
{
    Atom type;
    int format;
    unsigned long count, after;
    unsigned char *data = NULL;
    const char *line;
    double dpi = 0.0;
    long percent;

    if (XGetWindowProperty(dpy, root, XA_RESOURCE_MANAGER, 0, 1l << 20, False, XA_STRING,
                           &type, &format, &count, &after, &data) != Success ||
        data == NULL)
        return 100;
    for (line = (const char *)data; line != NULL && *line != '\0';) {
        if (strncmp(line, "Xft.dpi:", 8) == 0) {
            dpi = strtod(line + 8, NULL);
            break;
        }
        line = strchr(line, '\n');
        if (line != NULL)
            ++line;
    }
    XFree(data);
    if (!(dpi > 0.0))
        return 100;
    percent = (long)(dpi * 100.0 / BASE_DPI + 0.5);
    return percent < 100 ? 100 : percent > 400 ? 400 : (int)percent;
}

/* The sheet's device-px minimum, from the SCALE receipt's min=WxH. */
static void set_size_hints(void)
{
    XSizeHints *hints = XAllocSizeHints();
    const char *min = strstr(rmgui_showcase_scale_line(), "min=");
    int w = 0, h = 0;

    if (hints == NULL)
        return;
    if (min != NULL && sscanf(min, "min=%dx%d", &w, &h) == 2) {
        hints->flags = PMinSize;
        hints->min_width = w;
        hints->min_height = h;
        XSetWMNormalHints(dpy, win, hints);
    }
    XFree(hints);
}

/* ---------------------------------------------------------- present */

static void mask_layout(unsigned long mask, unsigned *shift, unsigned *bits)
{
    *shift = 0;
    *bits = 0;
    if (mask == 0)
        return;
    while ((mask & 1ul) == 0) {
        mask >>= 1;
        ++*shift;
    }
    while ((mask & 1ul) != 0) {
        mask >>= 1;
        ++*bits;
    }
}

static unsigned long channel(unsigned value, unsigned shift, unsigned bits)
{
    if (bits == 0)
        return 0;
    return bits >= 8 ? (unsigned long)value << (shift + bits - 8)
                     : (unsigned long)(value >> (8 - bits)) << shift;
}

/* Convert the sheet rect (x, y, w, h) into the image. */
static void convert(int x, int y, int w, int h)
{
    const uint8_t *pixels = rmgui_showcase_pixels();
    int sheet_w = rmgui_showcase_width();
    int row, col;

    for (row = y; row < y + h; ++row) {
        const uint8_t *src = pixels + ((size_t)row * (size_t)sheet_w + (size_t)x) * 4u;
        for (col = x; col < x + w; ++col, src += 4) {
            unsigned long pixel = channel(src[0], red_shift, red_bits) |
                                  channel(src[1], green_shift, green_bits) |
                                  channel(src[2], blue_shift, blue_bits);
            if (image->bits_per_pixel == 32)
                ((uint32_t *)(void *)(image->data + (size_t)row * (size_t)image->bytes_per_line))
                    [col] = (uint32_t)pixel;
            else
                XPutPixel(image, col, row, pixel);
        }
    }
}

/* An image of the sheet's size in the window's format, filled from the
 * sheet. -1 when it cannot be allocated. */
static int rebuild_image(void)
{
    const uint16_t probe = 1;
    int w = rmgui_showcase_width();
    int h = rmgui_showcase_height();

    if (image != NULL)
        XDestroyImage(image);
    image = XCreateImage(dpy, visual, (unsigned)depth, ZPixmap, 0, NULL, (unsigned)w,
                         (unsigned)h, 32, 0);
    if (image == NULL)
        return -1;
    /* Pixels are stored as native integers; Xlib swaps for the server. */
    image->byte_order = *(const uint8_t *)&probe ? LSBFirst : MSBFirst;
    image->data = malloc((size_t)image->bytes_per_line * (size_t)h);
    if (image->data == NULL) {
        XDestroyImage(image);
        image = NULL;
        return -1;
    }
    convert(0, 0, w, h);
    return 0;
}

/* Put the image rect (x, y, w, h), clipped to the sheet. */
static void put(int x, int y, int w, int h)
{
    if (image == NULL)
        return;
    if (x < 0) {
        w += x;
        x = 0;
    }
    if (y < 0) {
        h += y;
        y = 0;
    }
    if (x + w > image->width)
        w = image->width - x;
    if (y + h > image->height)
        h = image->height - y;
    if (w > 0 && h > 0)
        XPutImage(dpy, win, gc, image, x, y, x, y, (unsigned)w, (unsigned)h);
}

/* ------------------------------------------------------------- title */

static void update_title(void)
{
    char title[TITLE_CAP];
    int page = rmgui_showcase_page();
    int length;

    if (page == title_page)
        return;
    if (title_page >= 0)
        notice[0] = '\0';
    title_page = page;
    length = snprintf(title, sizeof title, "RMGui showcase: %s%s%s",
                      rmgui_showcase_page_label(page), notice[0] ? " - " : "", notice);
    if (length < 0)
        return;
    if (length >= (int)sizeof title)
        length = (int)sizeof title - 1;
    XChangeProperty(dpy, win, XA_WM_NAME, XA_STRING, 8, PropModeReplace,
                    (const unsigned char *)title, length);
    XChangeProperty(dpy, win, atom_net_wm_name, atom_utf8, 8, PropModeReplace,
                    (const unsigned char *)title, length);
}

/* --------------------------------------------------------- clipboard */

/* Publish the page's newest copy as the CLIPBOARD selection. */
static void sync_clipboard(void)
{
    unsigned serial = rmgui_showcase_clipboard_serial();
    const char *text;
    size_t bytes;
    char *copy;

    if (serial == clip_serial)
        return;
    clip_serial = serial;
    text = rmgui_showcase_clipboard();
    bytes = strlen(text);
    copy = malloc(bytes + 1u);
    if (copy == NULL) {
        say("out of memory for the clipboard copy");
        return;
    }
    memcpy(copy, text, bytes + 1u);
    free(clip_text);
    clip_text = copy;
    clip_bytes = bytes;
    XSetSelectionOwner(dpy, atom_clipboard, win, input_time);
    if (XGetSelectionOwner(dpy, atom_clipboard) != win)
        say("the X server refused the clipboard to this window");
}

static void serve_selection(const XSelectionRequestEvent *request)
{
    XEvent reply;
    Atom property = request->property != None ? request->property : request->target;

    memset(&reply, 0, sizeof reply);
    reply.xselection.type = SelectionNotify;
    reply.xselection.requestor = request->requestor;
    reply.xselection.selection = request->selection;
    reply.xselection.target = request->target;
    reply.xselection.time = request->time;
    reply.xselection.property = None;
    if (request->selection == atom_clipboard && clip_text != NULL) {
        if (request->target == atom_targets) {
            Atom targets[2];
            targets[0] = atom_targets;
            targets[1] = atom_utf8;
            XChangeProperty(dpy, request->requestor, property, XA_ATOM, 32, PropModeReplace,
                            (const unsigned char *)targets, 2);
            reply.xselection.property = property;
        } else if (request->target == atom_utf8) {
            XChangeProperty(dpy, request->requestor, property, atom_utf8, 8, PropModeReplace,
                            (const unsigned char *)clip_text, (int)clip_bytes);
            reply.xselection.property = property;
        }
    }
    XSendEvent(dpy, request->requestor, False, 0, &reply);
}

static void paste(const char *text, size_t bytes)
{
    if (bytes == 0)
        return;
    (void)rmgui_showcase_paste_text(text, bytes);
    want_frame = 1;
}

/* Ctrl+V: ask the CLIPBOARD owner for UTF-8; the SelectionNotify carries it. */
static void request_paste(void)
{
    Window owner = XGetSelectionOwner(dpy, atom_clipboard);

    if (owner == None)
        return;
    if (owner == win) {
        if (clip_text != NULL)
            paste(clip_text, clip_bytes);
        return;
    }
    XConvertSelection(dpy, atom_clipboard, atom_utf8, atom_paste, win, input_time);
}

static void receive_paste(const XSelectionEvent *event)
{
    Atom type;
    int format;
    unsigned long count, after;
    unsigned char *data = NULL;

    if (event->property == None)
        return;
    if (XGetWindowProperty(dpy, win, event->property, 0, RMGUI_STYLE_DEFAULT_MAX_BYTES / 4, True,
                           AnyPropertyType, &type, &format, &count, &after, &data) != Success)
        return;
    if (data != NULL && type == atom_utf8 && format == 8) {
        if (after != 0)
            say("clipboard text is over the style cap; not pasted");
        else
            paste((const char *)data, (size_t)count);
    }
    if (data != NULL)
        XFree(data);
}

/* ----------------------------------------------------- file dialogs */

/* `name`'s path on PATH into `out`, or -1 when no directory holds it. */
static int find_tool(const char *name, char *out, size_t cap)
{
    const char *path = getenv("PATH");
    const char *start = path;

    if (path == NULL)
        return -1;
    while (*start != '\0') {
        const char *end = strchr(start, ':');
        size_t length = end != NULL ? (size_t)(end - start) : strlen(start);
        struct stat st;
        if (length > 0 && length + strlen(name) + 2u <= cap) {
            memcpy(out, start, length);
            out[length] = '/';
            strcpy(out + length + 1, name);
            if (stat(out, &st) == 0 && S_ISREG(st.st_mode) && access(out, X_OK) == 0)
                return 0;
        }
        if (end == NULL)
            break;
        start = end + 1;
    }
    return -1;
}

/* Start the desktop's picker for `kind`; -1 when neither tool is on PATH or
 * the child cannot be started. */
static int open_dialog(dialog_kind_t kind)
{
    static char tool[PATH_MAX];
    static char filename[PATH_MAX + 16];
    char xid[32];
    char attach[48];
    const char *argv[8];
    int fds[2];
    pid_t pid;
    int n = 0;

    (void)snprintf(xid, sizeof xid, "%lu", (unsigned long)win);
    if (find_tool("kdialog", tool, sizeof tool) == 0) {
        argv[n++] = "kdialog";
        argv[n++] = "--attach";
        argv[n++] = xid;
        if (kind == DIALOG_IMPORT) {
            argv[n++] = "--getopenfilename";
        } else {
            argv[n++] = "--getsavefilename";
            argv[n++] = rmgui_showcase_export_filename();
        }
    } else if (find_tool("zenity", tool, sizeof tool) == 0) {
        (void)snprintf(attach, sizeof attach, "--attach=%s", xid);
        argv[n++] = "zenity";
        argv[n++] = "--file-selection";
        if (kind == DIALOG_EXPORT) {
            (void)snprintf(filename, sizeof filename, "--filename=%s",
                           rmgui_showcase_export_filename());
            argv[n++] = "--save";
            argv[n++] = filename;
        }
        argv[n++] = attach;
    } else {
        return -1;
    }
    argv[n] = NULL;
    if (pipe(fds) != 0)
        return -1;
    pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -1;
    }
    if (pid == 0) {
        int null = open("/dev/null", O_RDONLY);
        if (null >= 0)
            (void)dup2(null, STDIN_FILENO);
        (void)dup2(fds[1], STDOUT_FILENO);
        close(fds[0]);
        close(fds[1]);
        execv(tool, (char *const *)(void *)argv);
        _exit(127);
    }
    close(fds[1]);
    (void)fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[0], F_SETFL, O_NONBLOCK);
    dialog.kind = kind;
    dialog.pid = pid;
    dialog.fd = fds[0];
    dialog.length = 0;
    return 0;
}

static void import_file(const char *path)
{
    char *text;
    size_t got;
    FILE *in = fopen(path, "rb");

    if (in == NULL) {
        say("could not open the chosen file");
        return;
    }
    /* One byte past the cap, so the decoder refuses an oversized file with
     * its own diagnostic instead of reading a truncated one. */
    text = malloc(RMGUI_STYLE_DEFAULT_MAX_BYTES + 2u);
    if (text == NULL) {
        (void)fclose(in);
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
    (void)fclose(in);
    free(text);
}

static int write_export(const char *path)
{
    const char *text = rmgui_showcase_export_text();
    size_t bytes = strlen(text);
    FILE *out = fopen(path, "wb");

    if (out == NULL)
        return -1;
    if (fwrite(text, 1, bytes, out) != bytes) {
        (void)fclose(out);
        return -1;
    }
    return fclose(out) == 0 ? 0 : -1;
}

static void export_to(const char *path)
{
    char line[NOTICE_CAP];
    (void)snprintf(line, sizeof line, "%s %s",
                   write_export(path) == 0 ? "saved" : "could not write", path);
    say(line);
}

/* Drain the dialog's stdout; at its end, reap the child and act on the path
 * it chose: a nonzero exit or no path is a cancel. */
static void read_dialog(void)
{
    int status = 0;
    char *newline;

    for (;;) {
        char chunk[256];
        ssize_t got = read(dialog.fd, chunk, sizeof chunk);
        if (got > 0) {
            size_t room = sizeof dialog.path - 1u - dialog.length;
            size_t take = (size_t)got < room ? (size_t)got : room;
            memcpy(dialog.path + dialog.length, chunk, take);
            dialog.length += take;
            continue;
        }
        if (got < 0 && errno == EINTR)
            continue;
        if (got < 0)
            return; /* EAGAIN: the child is still open */
        break;
    }
    close(dialog.fd);
    dialog.fd = -1;
    while (waitpid(dialog.pid, &status, 0) < 0 && errno == EINTR) {
    }
    dialog.path[dialog.length] = '\0';
    newline = strchr(dialog.path, '\n');
    if (newline != NULL)
        *newline = '\0';
    if (WIFEXITED(status) && WEXITSTATUS(status) == 0 && dialog.path[0] != '\0' &&
        dialog.length < sizeof dialog.path - 1u) {
        if (dialog.kind == DIALOG_IMPORT)
            import_file(dialog.path);
        else
            export_to(dialog.path);
    }
    dialog.kind = DIALOG_NONE;
    dialog.pid = -1;
    want_frame = 1;
}

static void close_dialog(void)
{
    if (dialog.kind == DIALOG_NONE)
        return;
    (void)kill(dialog.pid, SIGTERM);
    close(dialog.fd);
    while (waitpid(dialog.pid, NULL, 0) < 0 && errno == EINTR) {
    }
    dialog.kind = DIALOG_NONE;
}

/* A verified export the page produced since the last one delivered. */
static void deliver_export(void)
{
    int serial = rmgui_showcase_export_serial();

    if (serial == export_serial)
        return;
    export_serial = serial;
    if (rmgui_showcase_export_ok() != 1 || rmgui_showcase_export_text()[0] == '\0')
        return;
    if (dialog.kind != DIALOG_NONE) {
        say("a file dialog is already open");
        return;
    }
    if (open_dialog(DIALOG_EXPORT) != 0)
        export_to(rmgui_showcase_export_filename());
}

static void request_import(void)
{
    unsigned serial = rmgui_showcase_import_serial();

    if (serial == import_serial)
        return;
    import_serial = serial;
    if (dialog.kind != DIALOG_NONE) {
        say("a file dialog is already open");
        return;
    }
    if (open_dialog(DIALOG_IMPORT) != 0)
        say("no kdialog or zenity: paste a declaration (Ctrl+V) or run with --import PATH");
}

/* ------------------------------------------------------------- input */

static unsigned mods_of(unsigned state)
{
    return ((state & ShiftMask) ? RMGUI_INPUT_MOD_SHIFT : 0u) |
           ((state & ControlMask) ? RMGUI_INPUT_MOD_CTRL : 0u);
}

/* The rmgui_showcase_key_t a keysym forwards, or -1. Shift+Tab is Tab with
 * the SHIFT modifier, as the browser sends it. */
static int key_of(KeySym sym)
{
    switch (sym) {
    case XK_Tab:
    case XK_ISO_Left_Tab: return RMGUI_SHOWCASE_KEY_TAB;
    case XK_Left:
    case XK_KP_Left: return RMGUI_SHOWCASE_KEY_LEFT;
    case XK_Right:
    case XK_KP_Right: return RMGUI_SHOWCASE_KEY_RIGHT;
    case XK_Home:
    case XK_KP_Home: return RMGUI_SHOWCASE_KEY_HOME;
    case XK_End:
    case XK_KP_End: return RMGUI_SHOWCASE_KEY_END;
    case XK_space: return RMGUI_SHOWCASE_KEY_SPACE;
    case XK_Return:
    case XK_KP_Enter: return RMGUI_SHOWCASE_KEY_ENTER;
    case XK_BackSpace: return RMGUI_SHOWCASE_KEY_BACKSPACE;
    case XK_Delete:
    case XK_KP_Delete: return RMGUI_SHOWCASE_KEY_DELETE;
    case XK_Escape: return RMGUI_SHOWCASE_KEY_ESCAPE;
    case XK_Up:
    case XK_KP_Up: return RMGUI_SHOWCASE_KEY_UP;
    case XK_Down:
    case XK_KP_Down: return RMGUI_SHOWCASE_KEY_DOWN;
    case XK_Page_Up:
    case XK_KP_Page_Up: return RMGUI_SHOWCASE_KEY_PAGE_UP;
    case XK_Page_Down:
    case XK_KP_Page_Down: return RMGUI_SHOWCASE_KEY_PAGE_DOWN;
    default: return -1;
    }
}

/* Latin-1 bytes from XLookupString as UTF-8, in place into `out`. */
static void latin1_to_utf8(const char *in, int length, char *out, size_t cap)
{
    size_t n = 0;
    int i;

    for (i = 0; i < length && n + 3u <= cap; ++i) {
        unsigned char c = (unsigned char)in[i];
        if (c < 0x80) {
            out[n++] = (char)c;
        } else {
            out[n++] = (char)(0xc0 | (c >> 6));
            out[n++] = (char)(0x80 | (c & 0x3f));
        }
    }
    out[n] = '\0';
}

static void key_press(XKeyEvent *event)
{
    char bytes[64];
    char text[128];
    KeySym sym = NoSymbol;
    Status status = XLookupNone;
    unsigned mods = mods_of(event->state);
    int ctrl = (event->state & ControlMask) != 0;
    int other = (event->state & (Mod1Mask | Mod4Mask)) != 0;
    int length;
    int key;

    if (xic != NULL) {
        length = Xutf8LookupString(xic, event, bytes, (int)sizeof bytes - 1, &sym, &status);
        if (status == XBufferOverflow || status == XLookupNone)
            length = 0;
        if (status == XLookupChars)
            sym = NoSymbol;
        bytes[length > 0 ? length : 0] = '\0';
        memcpy(text, bytes, (size_t)(length > 0 ? length : 0) + 1u);
    } else {
        length = XLookupString(event, bytes, (int)sizeof bytes - 1, &sym, NULL);
        latin1_to_utf8(bytes, length > 0 ? length : 0, text, sizeof text);
    }
    if (ctrl && !other) {
        /* The key's unshifted symbol: with Ctrl held an input method may
         * report only the control character. */
        KeySym base = XLookupKeysym(event, 0);
        if (base == XK_a || base == XK_c) {
            (void)rmgui_showcase_command(base == XK_a ? RMGUI_SHOWCASE_COMMAND_SELECT_ALL
                                                      : RMGUI_SHOWCASE_COMMAND_COPY);
            want_frame = 1;
            return;
        }
        if (base == XK_v) {
            request_paste();
            return;
        }
    }
    if (ctrl || other) {
        KeySym base = XLookupKeysym(event, 0);
        uint32_t scalar = base >= 0x01000000UL && base <= 0x0110ffffUL ?
            (uint32_t)(base - 0x01000000UL) :
            base >= 0x20 && base <= 0xff ? (uint32_t)base : 0;
        if (scalar > 0x20) {
            unsigned chord = mods |
                ((event->state & Mod1Mask) ? RMGUI_INPUT_MOD_ALT : 0u) |
                ((event->state & Mod4Mask) ? RMGUI_INPUT_MOD_META : 0u);
            rmgui_showcase_character(scalar, chord);
            want_frame = 1;
            return;
        }
    }
    key = key_of(sym);
    if (key >= 0) {
        rmgui_showcase_key(key, mods);
        want_frame = 1;
        return;
    }
    if (ctrl || other)
        return;
    if ((unsigned char)text[0] < 0x20 || text[0] == 0x7f)
        return;
    rmgui_showcase_text(text);
    want_frame = 1;
}

static void button(const XButtonEvent *event, int down)
{
    int x = event->x;
    int y = event->y;

    switch (event->button) {
    case Button1:
        primary_down = down;
        rmgui_showcase_pointer_mods(mods_of(event->state));
        rmgui_showcase_pointer_button(x, y, down);
        break;
    case Button2: rmgui_showcase_pointer_middle(x, y, down); break;
    case Button3:
        if (!down)
            return;
        rmgui_showcase_pointer_mods(mods_of(event->state));
        rmgui_showcase_pointer_move(x, y);
        (void)rmgui_showcase_context_click(x, y);
        break;
    /* Positive detents move content toward each axis' end. */
    case Button4:
    case Button5:
    case 6:
    case 7:
        if (!down)
            return;
        rmgui_showcase_wheel(x, y, event->button == 6 ? -1 : event->button == 7 ? 1 : 0,
                             event->button == Button4 ? -1 : event->button == Button5 ? 1 : 0);
        break;
    default: return;
    }
    want_frame = 1;
}

/* The newest of a run of queued pointer moves: only it is forwarded. */
static void pointer_motion(XEvent *event)
{
    XEvent next;

    while (XEventsQueued(dpy, QueuedAlready) > 0) {
        XPeekEvent(dpy, &next);
        if (next.type != MotionNotify || next.xmotion.window != win)
            break;
        XNextEvent(dpy, event);
    }
    rmgui_showcase_pointer_mods(mods_of(event->xmotion.state));
    if (rmgui_showcase_pointer_move_repaints(event->xmotion.x, event->xmotion.y) != 0)
        want_frame = 1;
}

static void handle(XEvent *event)
{
    switch (event->type) {
    case Expose:
        put(event->xexpose.x, event->xexpose.y, event->xexpose.width, event->xexpose.height);
        break;
    case ConfigureNotify:
        if (event->xconfigure.window == win &&
            (event->xconfigure.width != window_w || event->xconfigure.height != window_h)) {
            window_w = event->xconfigure.width;
            window_h = event->xconfigure.height;
            want_resize = 1;
        }
        break;
    case PropertyNotify:
        if (event->xproperty.window == root && event->xproperty.atom == XA_RESOURCE_MANAGER &&
            desktop_scale() != scale)
            want_resize = 1;
        break;
    case MotionNotify: pointer_motion(event); break;
    case ButtonPress:
    case ButtonRelease:
        input_time = event->xbutton.time;
        button(&event->xbutton, event->type == ButtonPress);
        break;
    case LeaveNotify:
        if (event->xcrossing.mode == NotifyNormal) {
            rmgui_showcase_pointer_leave();
            want_frame = 1;
        }
        break;
    case KeyPress:
        input_time = event->xkey.time;
        key_press(&event->xkey);
        break;
    case KeyRelease: {
        unsigned state = event->xkey.state;
        KeySym key = XLookupKeysym(&event->xkey, 0);
        if (key == XK_Control_L || key == XK_Control_R)
            state &= ~ControlMask;
        if (key == XK_Shift_L || key == XK_Shift_R)
            state &= ~ShiftMask;
        rmgui_showcase_pointer_mods(mods_of(state));
        want_frame = 1;
        break;
    }
    case FocusIn:
        if (xic != NULL)
            XSetICFocus(xic);
        break;
    case FocusOut:
        if (xic != NULL)
            XUnsetICFocus(xic);
        if (primary_down) {
            primary_down = 0;
            rmgui_showcase_key(RMGUI_SHOWCASE_KEY_ESCAPE, 0);
        }
        rmgui_showcase_pointer_leave();
        want_frame = 1;
        break;
    case MappingNotify:
        if (event->xmapping.request != MappingPointer)
            XRefreshKeyboardMapping(&event->xmapping);
        break;
    case SelectionRequest: serve_selection(&event->xselectionrequest); break;
    case SelectionClear:
        if (event->xselectionclear.selection == atom_clipboard) {
            free(clip_text);
            clip_text = NULL;
            clip_bytes = 0;
        }
        break;
    case SelectionNotify:
        if (event->xselection.selection == atom_clipboard)
            receive_paste(&event->xselection);
        break;
    case ClientMessage:
        if (event->xclient.message_type == atom_protocols &&
            (Atom)event->xclient.data.l[0] == atom_delete)
            running = 0;
        break;
    default: break;
    }
}

/* ------------------------------------------------------------- frame */

/* Re-lay out at the window's size and the desktop's scale. A refused size
 * keeps the current sheet and says why. */
static int apply_resize(void)
{
    int next_scale = desktop_scale();
    int old_scale = 0;
    int changed;

    (void)sscanf(rmgui_showcase_scale_line(), "percent=%d", &old_scale);
    changed = window_w != rmgui_showcase_width() ||
        window_h != rmgui_showcase_height() || next_scale != old_scale;

    want_resize = 0;
    if (rmgui_showcase_resize(window_w, window_h, next_scale) != 0) {
        (void)fail("the showcase refused this window size");
        return 0;
    }
    if (next_scale != scale) {
        scale = next_scale;
        set_size_hints();
    }
    return changed;
}

/* The window's cursor follows rmgui_showcase_cursor_hidden: blank while the
 * page paints its own, the parent's otherwise. Changes only on a change. */
static void sync_cursor(void)
{
    int hidden = rmgui_showcase_cursor_hidden();

    if (hidden == cursor_hidden)
        return;
    if (hidden && blank_cursor == None) {
        static const char bits[1] = {0};
        XColor black;
        Pixmap blank = XCreateBitmapFromData(dpy, win, bits, 1, 1);

        if (blank == None)
            return;
        memset(&black, 0, sizeof black);
        blank_cursor = XCreatePixmapCursor(dpy, blank, blank, &black, &black, 0, 0);
        XFreePixmap(dpy, blank);
        if (blank_cursor == None)
            return;
    }
    cursor_hidden = hidden;
    if (hidden)
        XDefineCursor(dpy, win, blank_cursor);
    else
        XUndefineCursor(dpy, win);
}

/* One frame: the clock by `dt_ms`, a paint, the damage presented, then the
 * transports the frame may have asked for. Returns the wake, or -1. */
static long present_frame(unsigned dt_ms)
{
    unsigned wake = rmgui_showcase_advance(dt_ms);
    int x, y, w, h;
    int resized = want_resize ? apply_resize() : 0;
    if (resized) wake = rmgui_showcase_advance(0);

    if (!resized && rmgui_showcase_frame() != 0) {
        (void)fail("the showcase failed a frame");
        return -1;
    }
    if (image == NULL || image->width != rmgui_showcase_width() ||
        image->height != rmgui_showcase_height()) {
        if (rebuild_image() != 0) {
            (void)fail("out of memory for the window image");
            return -1;
        }
        (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
        put(0, 0, image->width, image->height);
    } else if (rmgui_showcase_damage(&x, &y, &w, &h) != 0) {
        convert(x, y, w, h);
        put(x, y, w, h);
    }
    deliver_export();
    request_import();
    sync_clipboard();
    update_title();
    sync_cursor();
    return (long)wake;
}

/* ------------------------------------------------------------- setup */

static int open_window(void)
{
    XSetWindowAttributes attributes;
    XClassHint class_hint;
    XVisualInfo match;
    XVisualInfo *info;
    int count = 0;
    char *res_name = WINDOW_NAME;
    char *res_class = "RMGui";
    pid_t pid = getpid();
    Atom atom_pid;
    long pid_value = (long)pid;
    unsigned long event_mask = ExposureMask | StructureNotifyMask | PointerMotionMask |
                               ButtonPressMask | ButtonReleaseMask | LeaveWindowMask |
                               KeyPressMask | KeyReleaseMask | FocusChangeMask;

    root = DefaultRootWindow(dpy);
    visual = DefaultVisual(dpy, DefaultScreen(dpy));
    depth = DefaultDepth(dpy, DefaultScreen(dpy));
    match.visualid = XVisualIDFromVisual(visual);
    info = XGetVisualInfo(dpy, VisualIDMask, &match, &count);
    if (info == NULL || count < 1 || info->class != TrueColor) {
        if (info != NULL)
            XFree(info);
        fprintf(stderr, "rmgui-showcase-window: the default visual is not TrueColor\n");
        return -1;
    }
    mask_layout(info->red_mask, &red_shift, &red_bits);
    mask_layout(info->green_mask, &green_shift, &green_bits);
    mask_layout(info->blue_mask, &blue_shift, &blue_bits);
    XFree(info);

    atom_protocols = XInternAtom(dpy, "WM_PROTOCOLS", False);
    atom_delete = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    atom_clipboard = XInternAtom(dpy, "CLIPBOARD", False);
    atom_utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    atom_targets = XInternAtom(dpy, "TARGETS", False);
    atom_paste = XInternAtom(dpy, "RMGUI_PASTE", False);
    atom_net_wm_name = XInternAtom(dpy, "_NET_WM_NAME", False);
    atom_pid = XInternAtom(dpy, "_NET_WM_PID", False);

    attributes.background_pixel = BlackPixel(dpy, DefaultScreen(dpy));
    attributes.bit_gravity = NorthWestGravity;
    attributes.event_mask = (long)event_mask;
    window_w = rmgui_showcase_width();
    window_h = rmgui_showcase_height();
    win = XCreateWindow(dpy, root, 0, 0, (unsigned)window_w, (unsigned)window_h, 0, depth,
                        InputOutput, visual, CWBackPixel | CWBitGravity | CWEventMask,
                        &attributes);
    gc = XCreateGC(dpy, win, 0, NULL);
    class_hint.res_name = res_name;
    class_hint.res_class = res_class;
    XSetClassHint(dpy, win, &class_hint);
    XSetWMProtocols(dpy, win, &atom_delete, 1);
    XChangeProperty(dpy, win, atom_pid, XA_CARDINAL, 32, PropModeReplace,
                    (const unsigned char *)&pid_value, 1);
    set_size_hints();
    XSelectInput(dpy, root, PropertyChangeMask);

    if (XSupportsLocale() && XSetLocaleModifiers("") != NULL)
        xim = XOpenIM(dpy, NULL, NULL, NULL);
    if (xim != NULL) {
        xic = XCreateIC(xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                        XNClientWindow, win, XNFocusWindow, win, (void *)NULL);
        if (xic != NULL) {
            unsigned long filter = 0;
            if (XGetICValues(xic, XNFilterEvents, &filter, (void *)NULL) == NULL)
                XSelectInput(dpy, win, (long)(event_mask | filter));
            XSetICFocus(xic);
        }
    }
    update_title();
    XMapWindow(dpy, win);
    return 0;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: rmgui-showcase-window [--page N] [--import PATH]\n"
            "The RMGui showcase in an X11 window, at the desktop's Xft.dpi scale.\n"
            "--page N opens page N; --import PATH installs the style declaration\n"
            "in PATH before the first frame. Settings > INTERFACE import and\n"
            "export open kdialog, else zenity; without either, export writes\n"
            "the file into the working directory and import takes a paste.\n");
}

int main(int argc, char **argv)
{
    int page = -1;
    const char *import_path = NULL;
    int status = 0;
    int i;
    int animating = 0;
    unsigned long long last = 0, deadline = 0;
    unsigned due = 0;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--page") == 0 && i + 1 < argc) {
            char *end;
            long value = strtol(argv[++i], &end, 10);
            if (*end != '\0' || value < 0 || value >= RMGUI_SHOWCASE_PAGE_COUNT) {
                fprintf(stderr, "rmgui-showcase-window: --page wants 0..%d\n",
                        RMGUI_SHOWCASE_PAGE_COUNT - 1);
                return 2;
            }
            page = (int)value;
        } else if (strcmp(argv[i], "--import") == 0 && i + 1 < argc) {
            import_path = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0) {
            usage();
            return 0;
        } else {
            usage();
            return 2;
        }
    }

    (void)setlocale(LC_CTYPE, "");
    dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        fprintf(stderr, "rmgui-showcase-window: cannot open the X display (DISPLAY=%s)\n",
                getenv("DISPLAY") != NULL ? getenv("DISPLAY") : "");
        return 1;
    }
    XSetErrorHandler(x_error);
    root = DefaultRootWindow(dpy);
    scale = desktop_scale();
    if (rmgui_showcase_init(0, 0, scale) != 0) {
        XCloseDisplay(dpy);
        return fail("the showcase surface did not initialise");
    }
    rmgui_showcase_set_clock(report_now_ms);
    rmgui_showcase_set_host_info("build_target=linux\nhost=x11\n");
    if (page >= 0 && rmgui_showcase_select_page(page) != 0) {
        status = fail("--page could not be selected");
        goto done;
    }
    if (import_path != NULL) {
        FILE *probe = fopen(import_path, "rb");
        if (probe == NULL) {
            fprintf(stderr, "rmgui-showcase-window: cannot open --import %s\n", import_path);
            status = 2;
            goto done;
        }
        (void)fclose(probe);
        import_file(import_path);
    }
    export_serial = rmgui_showcase_export_serial();
    import_serial = rmgui_showcase_import_serial();
    clip_serial = rmgui_showcase_clipboard_serial();
    if (open_window() != 0) {
        status = 1;
        goto done;
    }

    while (running) {
        int fd = ConnectionNumber(dpy);
        fd_set readable;
        struct timeval timeout;
        unsigned long long now;
        int ready;

        while (running && XPending(dpy) > 0) {
            XEvent event;
            XNextEvent(dpy, &event);
            if (XFilterEvent(&event, None))
                continue;
            handle(&event);
        }
        if (!running)
            break;
        now = now_ms();
        if (want_resize || want_frame || (animating && now >= deadline)) {
            unsigned dt = 0;
            long wake;
            if (animating) {
                unsigned long long cap = due > 100u ? due : 100u;
                dt = (unsigned)(now - last < cap ? now - last : cap);
            }
            want_frame = 0;
            wake = present_frame(dt);
            if (wake < 0) {
                status = 1;
                break;
            }
            due = (unsigned)wake;
            animating = due != 0;
            last = now;
            deadline = now + (due == 1 ? FRAME_MS : due);
        }
        XFlush(dpy);
        if (XPending(dpy) > 0)
            continue;
        FD_ZERO(&readable);
        FD_SET(fd, &readable);
        if (dialog.fd >= 0)
            FD_SET(dialog.fd, &readable);
        if (animating) {
            unsigned long long wait = deadline > now ? deadline - now : 0;
            timeout.tv_sec = (time_t)(wait / 1000u);
            timeout.tv_usec = (suseconds_t)((wait % 1000u) * 1000u);
        }
        ready = select((fd > dialog.fd ? fd : dialog.fd) + 1, &readable, NULL, NULL,
                       animating ? &timeout : NULL);
        if (ready < 0 && errno != EINTR) {
            perror("rmgui-showcase-window: select");
            status = 1;
            break;
        }
        if (ready > 0 && dialog.fd >= 0 && FD_ISSET(dialog.fd, &readable))
            read_dialog();
    }

    close_dialog();
    if (image != NULL)
        XDestroyImage(image);
    if (xic != NULL)
        XDestroyIC(xic);
    if (xim != NULL)
        XCloseIM(xim);
    if (win != 0) {
        XFreeGC(dpy, gc);
        if (blank_cursor != None)
            XFreeCursor(dpy, blank_cursor);
        XDestroyWindow(dpy, win);
    }
    free(clip_text);
done:
    XCloseDisplay(dpy);
    rmgui_showcase_shutdown();
    return status;
}
