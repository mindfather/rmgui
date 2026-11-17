/*
 * rmgui_host_cocoa.m — the macOS window host of the RMGui showcase.
 *
 * A sibling of web/rmgui.js on a Mac, through AppKit alone: it opens one
 * window, presents the sheet the showcase paints and forwards input to the
 * entry points rmgui_showcase.h declares, with the browser host's key
 * numbering, frame pacing and transports. Nothing here lays out, styles or
 * paints; the window shows the sheet's pixels 1:1 on the backing store.
 *
 *   present   the view draws the sheet's RGBA8 rows in place as an sRGB
 *             image (the fourth byte skipped), anchored top-left, black past
 *             it; each frame invalidates only the rect rmgui_showcase_damage
 *             reports, and AppKit draws the invalid rect from the sheet,
 *             which always holds the last frame.
 *   pace      rmgui_showcase_advance's wake decides the next frame: 0 waits
 *             for an event, 1 the next frame (FRAME_MS), N a timer N ms out.
 *             The process sleeps in nextEventMatchingMask; one run-loop
 *             timer, parked while idle, fires at the wake, also inside live
 *             resize and the file panels, so an idle page costs no CPU. The
 *             clock moves by real time, at most max(wake, 100) ms a frame,
 *             and not at all while idle, as in the browser.
 *   scale     the sheet is the view's backing store in device pixels and
 *             the UI scale is its backing scale factor (1.0 = 100%), as the
 *             browser host uses devicePixelRatio; followed when the window
 *             changes screens.
 *   input     pointer, both wheel axes (fractional and trackpad deltas
 *             accumulate to whole detents), keys, Cmd/Ctrl+A and Cmd/Ctrl+C
 *             as page commands, Cmd/Ctrl+V as a paste of the general
 *             pasteboard, Cmd+W and Cmd+Q close; Option character chords use Alt.
 *   clipboard every copy the page makes becomes the general pasteboard's
 *             string.
 *   cursor    while rmgui_showcase_cursor_hidden() reads 1 (a page paints
 *             its own cursor) the system cursor is hidden while the pointer
 *             is over the view, and shown again when it leaves.
 *   files     export and import go through NSSavePanel and NSOpenPanel, run
 *             modally from the event loop (never from inside an event
 *             handler); a cancel does nothing.
 *
 * usage: rmgui-showcase-window [--page N] [--import PATH]
 */
#import <Cocoa/Cocoa.h>
#import <CoreGraphics/CoreGraphics.h>

#include <math.h>
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysctl.h>

#include "../rmgui_showcase.h"

/* The pause between frames while the wake asks for the next one. */
#define FRAME_MS 16u
/* Trackpad (precise) scroll deltas are points; a wheel detent reports one
 * line, which the system scrolls as 10 points. */
#define WHEEL_POINTS_PER_DETENT 10.0
#define TITLE_CAP 256
#define NOTICE_CAP 160

@interface RMGuiView : NSView
@end

@interface RMGuiDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
- (void)wake:(NSTimer *)timer;
@end

static NSWindow *window;
static RMGuiView *sheet_view;
static RMGuiDelegate *delegate;
/* The one wake timer: fires at the frame deadline, parked in the distant
 * future while the page is idle. */
static NSTimer *wake_timer;
static CGColorSpaceRef srgb;

/* Device pixels per view point the sheet was last sized for. */
static CGFloat backing = 1.0;
static int ready;
static int running = 1;
static int exit_status;
static int want_frame = 1;
static int want_resize;
static int want_export_dialog, want_import_dialog;

static int animating;
static unsigned due;
static unsigned long long last_ms, deadline_ms;
static double report_ms_per_tick;
/* The sheet size the view last showed in full. */
static int shown_w, shown_h;

static unsigned clip_serial;
static int export_serial;
static unsigned import_serial;
static int title_page = -1;
static char notice[NOTICE_CAP];

static double wheel_x_remainder, wheel_y_remainder;
/* Whether the page paints its own cursor, whether the pointer is over the
 * view, and whether this process holds the system cursor hidden. */
static int page_hides_cursor;
static int pointer_inside;
static int primary_down;
static int system_cursor_hidden;

static void set_report_host_info(NSScreen *screen);

static int fail(const char *what)
{
    const char *why = rmgui_showcase_diagnostic();
    fprintf(stderr, "rmgui-showcase-window: %s%s%s\n", what, why[0] ? ": " : "", why);
    return 1;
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
    return (unsigned long long)([[NSProcessInfo processInfo] systemUptime] * 1000.0);
}

static double report_now_ms(void)
{
    return (double)mach_absolute_time() * report_ms_per_tick;
}

/* An application-defined event, so a blocked nextEventMatchingMask returns
 * and the event loop sees what a timer frame changed. */
static void wake_event_loop(void)
{
    NSEvent *event = [NSEvent otherEventWithType:NSEventTypeApplicationDefined
                                        location:NSZeroPoint
                                   modifierFlags:0
                                       timestamp:0
                                    windowNumber:0
                                         context:nil
                                         subtype:0
                                           data1:0
                                           data2:0];
    if (event != nil)
        [NSApp postEvent:event atStart:NO];
}

static void stop(int status)
{
    exit_status = status;
    running = 0;
    wake_event_loop();
}

/* ------------------------------------------------------------ scale */

static int scale_of(CGFloat factor)
{
    long percent = (long)(factor * 100.0 + 0.5);
    return percent < 100 ? 100 : percent > 400 ? 400 : (int)percent;
}

/* The sheet's device-px minimum, from the SCALE receipt's min=WxH, as the
 * window's minimum content size in points. */
static void set_min_size(void)
{
    const char *min = strstr(rmgui_showcase_scale_line(), "min=");
    int w = 0, h = 0;

    if (min != NULL && sscanf(min, "min=%dx%d", &w, &h) == 2 && w > 0 && h > 0)
        [window setContentMinSize:NSMakeSize(ceil(w / backing), ceil(h / backing))];
}

/* ---------------------------------------------------------- present */

/* The sheet's rows as an image, read in place when it is drawn: R, G, B
 * and an unused fourth byte per pixel. NULL when CoreGraphics refuses. */
static CGImageRef sheet_image(void)
{
    int w = rmgui_showcase_width();
    int h = rmgui_showcase_height();
    size_t row_bytes = (size_t)w * 4u;
    CGDataProviderRef provider;
    CGImageRef image;

    if (w <= 0 || h <= 0 || rmgui_showcase_pixels() == NULL)
        return NULL;
    provider = CGDataProviderCreateWithData(NULL, rmgui_showcase_pixels(),
                                            row_bytes * (size_t)h, NULL);
    if (provider == NULL)
        return NULL;
    image = CGImageCreate((size_t)w, (size_t)h, 8, 32, row_bytes, srgb,
                          (CGBitmapInfo)kCGImageAlphaNoneSkipLast, provider, NULL, false,
                          kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    return image;
}

/* Invalidate the sheet rect (x, y, w, h), in device pixels from the top
 * left, as the view's rect in points. */
static void invalidate(int x, int y, int w, int h)
{
    CGFloat top = [sheet_view bounds].size.height;
    NSRect rect = NSMakeRect(x / backing, top - (y + h) / backing, w / backing, h / backing);

    [sheet_view setNeedsDisplayInRect:NSIntegralRect(rect)];
}

/* ------------------------------------------------------------- title */

static void update_title(void)
{
    char title[TITLE_CAP];
    int page = rmgui_showcase_page();
    NSString *string;

    if (page == title_page)
        return;
    if (title_page >= 0)
        notice[0] = '\0';
    title_page = page;
    (void)snprintf(title, sizeof title, "RMGui showcase: %s%s%s",
                   rmgui_showcase_page_label(page), notice[0] ? " - " : "", notice);
    string = [NSString stringWithUTF8String:title];
    if (string != nil)
        [window setTitle:string];
}

/* --------------------------------------------------------- clipboard */

/* Publish the page's newest copy as the general pasteboard's string. */
static void sync_clipboard(void)
{
    unsigned serial = rmgui_showcase_clipboard_serial();
    const char *text;
    NSPasteboard *board;
    NSString *string;

    if (serial == clip_serial)
        return;
    clip_serial = serial;
    text = rmgui_showcase_clipboard();
    if (strncmp(text, "report=RMGui diagnostics and performance\n",
                sizeof "report=RMGui diagnostics and performance\n" - 1u) == 0)
        say(text);
    string = [NSString stringWithUTF8String:text];
    if (string == nil) {
        say("the copy is not UTF-8; the pasteboard keeps its text");
        return;
    }
    board = [NSPasteboard generalPasteboard];
    (void)[board clearContents];
    if (![board setString:string forType:NSPasteboardTypeString])
        say("the pasteboard refused the copy");
}

/* Cmd/Ctrl+V: the general pasteboard's string to the page. */
static void paste(void)
{
    NSString *string = [[NSPasteboard generalPasteboard] stringForType:NSPasteboardTypeString];
    const char *text = string != nil ? [string UTF8String] : NULL;
    size_t bytes = text != NULL ? strlen(text) : 0;

    if (bytes == 0)
        return;
    if (bytes > RMGUI_STYLE_DEFAULT_MAX_BYTES) {
        say("clipboard text is over the style cap; not pasted");
        return;
    }
    (void)rmgui_showcase_paste_text(text, bytes);
    want_frame = 1;
}

/* ----------------------------------------------------- file dialogs */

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

static void import_dialog(void)
{
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    const char *path;

    [panel setCanChooseFiles:YES];
    [panel setCanChooseDirectories:NO];
    [panel setAllowsMultipleSelection:NO];
    [panel setMessage:@"Import a style declaration"];
    if ([panel runModal] != NSModalResponseOK)
        return;
    path = [[panel URL] fileSystemRepresentation];
    if (path != NULL)
        import_file(path);
}

static void export_dialog(void)
{
    NSSavePanel *panel = [NSSavePanel savePanel];
    NSString *name = [NSString stringWithUTF8String:rmgui_showcase_export_filename()];
    const char *path;

    if (name != nil)
        [panel setNameFieldStringValue:name];
    [panel setMessage:@"Export the style declaration"];
    if ([panel runModal] != NSModalResponseOK)
        return;
    path = [[panel URL] fileSystemRepresentation];
    if (path != NULL)
        export_to(path);
}

/* After a frame: a verified export or an import request the page made since
 * the last one, for the event loop to open a panel for. */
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

/* ------------------------------------------------------------ cursor */

/* The system cursor is hidden exactly while the page paints its own and the
 * pointer is over the view; hide and unhide stay balanced. */
static void sync_cursor(void)
{
    int hide = page_hides_cursor && pointer_inside;

    if (hide == system_cursor_hidden)
        return;
    system_cursor_hidden = hide;
    if (hide)
        [NSCursor hide];
    else
        [NSCursor unhide];
}

/* ------------------------------------------------------------- frame */
static int apply_resize(void);

/* One frame: the clock by the real time since the last one while the page
 * animates, a paint, the damage invalidated, then the transports. -1 when
 * the showcase failed the frame. */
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
        (void)fail("the showcase failed a frame");
        return -1;
    }
    if (shown_w != rmgui_showcase_width() || shown_h != rmgui_showcase_height()) {
        shown_w = rmgui_showcase_width();
        shown_h = rmgui_showcase_height();
        (void)rmgui_showcase_damage(NULL, NULL, NULL, NULL);
        [sheet_view setNeedsDisplay:YES];
    } else if (rmgui_showcase_damage(&x, &y, &w, &h) != 0) {
        invalidate(x, y, w, h);
    }
    note_requests();
    sync_clipboard();
    update_title();
    page_hides_cursor = rmgui_showcase_cursor_hidden();
    sync_cursor();
    due = wake;
    animating = wake != 0;
    last_ms = now;
    deadline_ms = now + (wake == 1 ? FRAME_MS : wake);
    return 0;
}

/* Re-lay out at the view's size in device pixels and its backing scale. A
 * refused size keeps the current sheet and says why. */
static int apply_resize(void)
{
    NSSize pixels = [sheet_view convertRectToBacking:[sheet_view bounds]].size;
    CGFloat factor = [window backingScaleFactor];
    int w = (int)(pixels.width + 0.5);
    int h = (int)(pixels.height + 0.5);
    int next_scale = scale_of(factor);
    int old_scale = 0;
    int changed;

    (void)sscanf(rmgui_showcase_scale_line(), "percent=%d", &old_scale);
    changed = w != rmgui_showcase_width() || h != rmgui_showcase_height() ||
        next_scale != old_scale;

    want_resize = 0;
    if (w <= 0 || h <= 0)
        return 0;
    if (rmgui_showcase_resize(w, h, next_scale) != 0) {
        (void)fail("the showcase refused this window size");
        return 0;
    }
    backing = factor;
    set_report_host_info([window screen]);
    set_min_size();
    return changed;
}

/* Whatever input, a resize or the clock asked for, then the wake timer set
 * to the next deadline, or parked while the page is idle. */
static void pump(void)
{
    unsigned long long now;
    NSDate *fire;

    if (!ready || !running)
        return;
    now = now_ms();
    if ((want_resize || want_frame || (animating && now >= deadline_ms)) && step(now) != 0) {
        stop(1);
        return;
    }
    if (animating)
        fire = [NSDate dateWithTimeIntervalSinceNow:
                           deadline_ms > now ? (double)(deadline_ms - now) / 1000.0 : 0.0];
    else
        fire = [NSDate distantFuture];
    [wake_timer setFireDate:fire];
}

/* ------------------------------------------------------------- input */

static unsigned mods_of(NSEventModifierFlags flags)
{
    return ((flags & NSEventModifierFlagShift) ? RMGUI_INPUT_MOD_SHIFT : 0u) |
           ((flags & NSEventModifierFlagControl) ? RMGUI_INPUT_MOD_CTRL : 0u);
}

/* The event's position in sheet pixels from the view's top left. */
static void sheet_point(NSEvent *event, int *x, int *y)
{
    NSPoint point = [sheet_view convertPoint:[event locationInWindow] fromView:nil];

    *x = (int)floor(point.x * backing);
    *y = (int)floor(([sheet_view bounds].size.height - point.y) * backing);
}

/* The rmgui_showcase_key_t a key's unmodified character forwards, or -1.
 * Shift+Tab is Tab with the SHIFT modifier, as the browser sends it; the
 * Mac's Delete key is BACKSPACE and its forward delete DELETE. */
static int key_of(unichar code)
{
    switch (code) {
    case NSTabCharacter:
    case NSBackTabCharacter: return RMGUI_SHOWCASE_KEY_TAB;
    case NSLeftArrowFunctionKey: return RMGUI_SHOWCASE_KEY_LEFT;
    case NSRightArrowFunctionKey: return RMGUI_SHOWCASE_KEY_RIGHT;
    case NSHomeFunctionKey: return RMGUI_SHOWCASE_KEY_HOME;
    case NSEndFunctionKey: return RMGUI_SHOWCASE_KEY_END;
    case ' ': return RMGUI_SHOWCASE_KEY_SPACE;
    case NSCarriageReturnCharacter:
    case NSEnterCharacter: return RMGUI_SHOWCASE_KEY_ENTER;
    case NSBackspaceCharacter:
    case NSDeleteCharacter: return RMGUI_SHOWCASE_KEY_BACKSPACE;
    case NSDeleteFunctionKey: return RMGUI_SHOWCASE_KEY_DELETE;
    case 0x1b: return RMGUI_SHOWCASE_KEY_ESCAPE;
    case NSUpArrowFunctionKey: return RMGUI_SHOWCASE_KEY_UP;
    case NSDownArrowFunctionKey: return RMGUI_SHOWCASE_KEY_DOWN;
    case NSPageUpFunctionKey: return RMGUI_SHOWCASE_KEY_PAGE_UP;
    case NSPageDownFunctionKey: return RMGUI_SHOWCASE_KEY_PAGE_DOWN;
    default: return -1;
    }
}

/* `characters` as UTF-8 when every one is printable: no control character
 * and none of AppKit's function-key private-use characters. */
static const char *printable(NSString *characters)
{
    NSUInteger length = [characters length];
    NSUInteger i;

    if (length == 0)
        return NULL;
    for (i = 0; i < length; ++i) {
        unichar c = [characters characterAtIndex:i];
        if (c < 0x20 || c == 0x7f || (c >= 0xf700 && c <= 0xf8ff))
            return NULL;
    }
    return [characters UTF8String];
}

static void key_press(NSEvent *event)
{
    NSEventModifierFlags flags = [event modifierFlags];
    NSString *base = [event charactersIgnoringModifiers];
    unichar code = [base length] > 0 ? [base characterAtIndex:0] : 0;
    int command = (flags & NSEventModifierFlagCommand) != 0;
    int control = (flags & NSEventModifierFlagControl) != 0;
    int option = (flags & NSEventModifierFlagOption) != 0;
    const char *text;
    int key;

    if (command && !control && !option && (code == 'w' || code == 'q')) {
        stop(0);
        return;
    }
    if ((command || control) && !option) {
        unichar lower = code >= 'A' && code <= 'Z' ? (unichar)(code + ('a' - 'A')) : code;
        if (lower == 'a' || lower == 'c') {
            (void)rmgui_showcase_command(lower == 'a' ? RMGUI_SHOWCASE_COMMAND_SELECT_ALL
                                                      : RMGUI_SHOWCASE_COMMAND_COPY);
            want_frame = 1;
            return;
        }
        if (lower == 'v') {
            paste();
            return;
        }
    }
    if (command || control || option) {
        uint32_t scalar = code;
        if (code >= 0xd800 && code <= 0xdbff && [base length] > 1) {
            unichar low = [base characterAtIndex:1];
            if (low >= 0xdc00 && low <= 0xdfff)
                scalar = 0x10000u + ((uint32_t)code - 0xd800u) * 1024u + low - 0xdc00u;
        }
        if (scalar > 0x20 && !(scalar >= 0xf700 && scalar <= 0xf8ff)) {
            rmgui_showcase_character(scalar, mods_of(flags) |
                (option ? RMGUI_INPUT_MOD_ALT : 0u) |
                (command ? RMGUI_INPUT_MOD_META : 0u));
            want_frame = 1;
            return;
        }
    }
    key = key_of(code);
    if (key >= 0) {
        rmgui_showcase_key(key, mods_of(flags));
        want_frame = 1;
        return;
    }
    if (command || control)
        return;
    text = printable([event characters]);
    if (text == NULL)
        return;
    rmgui_showcase_text(text);
    want_frame = 1;
}

static void pointer_motion(NSEvent *event)
{
    int x, y;

    sheet_point(event, &x, &y);
    rmgui_showcase_pointer_mods(mods_of([event modifierFlags]));
    if (rmgui_showcase_pointer_move_repaints(x, y) != 0)
        want_frame = 1;
}

static void primary_button(NSEvent *event, int down)
{
    int x, y;

    sheet_point(event, &x, &y);
    primary_down = down;
    rmgui_showcase_pointer_mods(mods_of([event modifierFlags]));
    rmgui_showcase_pointer_button(x, y, down);
    want_frame = 1;
}

/* AppKit numbers the middle button 2. */
static void middle_button(NSEvent *event, int down)
{
    int x, y;

    if ([event buttonNumber] != 2)
        return;
    sheet_point(event, &x, &y);
    rmgui_showcase_pointer_middle(x, y, down);
    want_frame = 1;
}

static void context_click(NSEvent *event)
{
    int x, y;

    sheet_point(event, &x, &y);
    rmgui_showcase_pointer_mods(mods_of([event modifierFlags]));
    rmgui_showcase_pointer_move(x, y);
    (void)rmgui_showcase_context_click(x, y);
    want_frame = 1;
}

/* Positive detents move content toward each axis' end. AppKit's deltas are
 * positive toward the start (up, left), so their signs flip; fractional
 * line deltas and trackpad points accumulate to whole detents. */
static void wheel(NSEvent *event)
{
    double unit = [event hasPreciseScrollingDeltas] ? WHEEL_POINTS_PER_DETENT : 1.0;
    int notches_x, notches_y;
    int x, y;

    wheel_x_remainder += [event scrollingDeltaX] / unit;
    wheel_y_remainder += [event scrollingDeltaY] / unit;
    notches_x = (int)wheel_x_remainder;
    notches_y = (int)wheel_y_remainder;
    wheel_x_remainder -= notches_x;
    wheel_y_remainder -= notches_y;
    if (notches_x == 0 && notches_y == 0)
        return;
    sheet_point(event, &x, &y);
    rmgui_showcase_wheel(x, y, -notches_x, -notches_y);
    want_frame = 1;
}

/* ------------------------------------------------------------- view */

@implementation RMGuiView

- (BOOL)isOpaque
{
    return YES;
}

- (BOOL)acceptsFirstResponder
{
    return YES;
}

- (BOOL)acceptsFirstMouse:(NSEvent *)event
{
    (void)event;
    return YES;
}

/* The sheet anchored at the view's top left; the view past it is black. */
- (void)drawRect:(NSRect)dirty
{
    CGContextRef context = [[NSGraphicsContext currentContext] CGContext];
    NSRect bounds = [self bounds];
    CGRect sheet;
    CGImageRef image;

    CGContextSetRGBFillColor(context, 0.0, 0.0, 0.0, 1.0);
    if (!ready) {
        CGContextFillRect(context, NSRectToCGRect(dirty));
        return;
    }
    sheet = CGRectMake(0.0, bounds.size.height - rmgui_showcase_height() / backing,
                       rmgui_showcase_width() / backing, rmgui_showcase_height() / backing);
    if (CGRectGetMaxX(sheet) < bounds.size.width)
        CGContextFillRect(context, CGRectMake(CGRectGetMaxX(sheet), 0.0,
                                              bounds.size.width - CGRectGetMaxX(sheet),
                                              bounds.size.height));
    if (sheet.origin.y > 0.0)
        CGContextFillRect(context, CGRectMake(0.0, 0.0, CGRectGetMaxX(sheet), sheet.origin.y));
    image = sheet_image();
    if (image == NULL)
        return;
    CGContextSetInterpolationQuality(context, kCGInterpolationNone);
    CGContextDrawImage(context, sheet, image);
    CGImageRelease(image);
}

- (void)mouseMoved:(NSEvent *)event
{
    pointer_motion(event);
}

- (void)mouseDragged:(NSEvent *)event
{
    pointer_motion(event);
}

- (void)rightMouseDragged:(NSEvent *)event
{
    pointer_motion(event);
}

- (void)otherMouseDragged:(NSEvent *)event
{
    pointer_motion(event);
}

- (void)mouseDown:(NSEvent *)event
{
    primary_button(event, 1);
}

- (void)mouseUp:(NSEvent *)event
{
    primary_button(event, 0);
}

- (void)rightMouseDown:(NSEvent *)event
{
    context_click(event);
}

- (void)rightMouseUp:(NSEvent *)event
{
    (void)event;
}

- (void)otherMouseDown:(NSEvent *)event
{
    middle_button(event, 1);
}

- (void)otherMouseUp:(NSEvent *)event
{
    middle_button(event, 0);
}

- (void)scrollWheel:(NSEvent *)event
{
    wheel(event);
}

- (void)mouseEntered:(NSEvent *)event
{
    (void)event;
    pointer_inside = 1;
    sync_cursor();
}

- (void)mouseExited:(NSEvent *)event
{
    (void)event;
    pointer_inside = 0;
    rmgui_showcase_pointer_leave();
    want_frame = 1;
    sync_cursor();
}

- (void)keyDown:(NSEvent *)event
{
    key_press(event);
}

- (void)flagsChanged:(NSEvent *)event
{
    rmgui_showcase_pointer_mods(mods_of([event modifierFlags]));
    want_frame = 1;
}

@end

/* --------------------------------------------------------- delegate */

@implementation RMGuiDelegate

- (void)wake:(NSTimer *)timer
{
    (void)timer;
    pump();
    if (want_export_dialog || want_import_dialog)
        wake_event_loop();
}

- (void)windowDidResize:(NSNotification *)notification
{
    (void)notification;
    want_resize = 1;
    /* Live resize runs AppKit's own loop, not ours: frame here. */
    pump();
}

- (void)windowDidChangeBackingProperties:(NSNotification *)notification
{
    (void)notification;
    want_resize = 1;
    pump();
}

- (void)windowDidResignKey:(NSNotification *)notification
{
    (void)notification;
    if (!primary_down)
        return;
    primary_down = 0;
    rmgui_showcase_key(RMGUI_SHOWCASE_KEY_ESCAPE, 0);
    rmgui_showcase_pointer_leave();
    want_frame = 1;
}

- (BOOL)windowShouldClose:(NSWindow *)sender
{
    (void)sender;
    stop(0);
    return NO;
}

- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)sender
{
    (void)sender;
    stop(0);
    return NSTerminateCancel;
}

@end

/* ------------------------------------------------------------- setup */

static void set_report_host_info(NSScreen *screen)
{
    NSOperatingSystemVersion version = [[NSProcessInfo processInfo] operatingSystemVersion];
    char model[256];
    size_t model_size = sizeof model;
    char refresh[32] = "unknown";
    char info[1024];
    CGDirectDisplayID display = (CGDirectDisplayID)
        [[[screen deviceDescription] objectForKey:@"NSScreenNumber"] unsignedIntValue];
    CGDisplayModeRef mode = CGDisplayCopyDisplayMode(display);

    if (sysctlbyname("hw.model", model, &model_size, NULL, 0) != 0)
        (void)snprintf(model, sizeof model, "%s", "unknown");
    model[sizeof model - 1u] = '\0';
    if (mode != NULL) {
        double hz = CGDisplayModeGetRefreshRate(mode);
        if (hz > 0.0)
            (void)snprintf(refresh, sizeof refresh, "%.3f", hz);
        CGDisplayModeRelease(mode);
    }
    (void)snprintf(info, sizeof info,
                   "build_target=macos\nhost=cocoa\nos_version=macOS %ld.%ld.%ld\nhw.model=%s\n"
                   "backingScaleFactor=%.3f\ndisplay_refresh_hz=%s\n",
                   (long)version.majorVersion, (long)version.minorVersion,
                   (long)version.patchVersion, model, (double)[window backingScaleFactor],
                   refresh);
    rmgui_showcase_set_host_info(info);
}

static int open_window(void)
{
    NSRect frame = NSMakeRect(0.0, 0.0, rmgui_showcase_width() / backing,
                              rmgui_showcase_height() / backing);
    NSWindowStyleMask style = NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                              NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable;
    NSTrackingArea *area;

    srgb = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    if (srgb == NULL) {
        fprintf(stderr, "rmgui-showcase-window: no sRGB colour space\n");
        return -1;
    }
    delegate = [[RMGuiDelegate alloc] init];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyRegular];
    [NSApp setDelegate:delegate];
    window = [[NSWindow alloc] initWithContentRect:frame
                                         styleMask:style
                                           backing:NSBackingStoreBuffered
                                             defer:NO];
    if (window == nil) {
        fprintf(stderr, "rmgui-showcase-window: cannot create the window\n");
        return -1;
    }
    [window setReleasedWhenClosed:NO];
    sheet_view = [[RMGuiView alloc] initWithFrame:frame];
    area = [[NSTrackingArea alloc]
        initWithRect:NSZeroRect
             options:NSTrackingMouseEnteredAndExited | NSTrackingMouseMoved |
                     NSTrackingActiveAlways | NSTrackingInVisibleRect
               owner:sheet_view
            userInfo:nil];
    [sheet_view addTrackingArea:area];
    [area release];
    [window setContentView:sheet_view];
    [sheet_view release];
    [window setDelegate:delegate];
    (void)[window makeFirstResponder:sheet_view];
    set_min_size();
    update_title();

    wake_timer = [[NSTimer alloc] initWithFireDate:[NSDate distantFuture]
                                          interval:1.0e9
                                            target:delegate
                                          selector:@selector(wake:)
                                          userInfo:nil
                                           repeats:YES];
    [[NSRunLoop currentRunLoop] addTimer:wake_timer forMode:NSRunLoopCommonModes];

    [NSApp finishLaunching];
    /* Ready first: a content area the system sizes differently from the
     * sheet (a screen smaller than it) reaches the showcase as a resize. */
    ready = 1;
    shown_w = rmgui_showcase_width();
    shown_h = rmgui_showcase_height();
    [window center];
    [window makeKeyAndOrderFront:nil];
    (void)[[NSRunningApplication currentApplication]
        activateWithOptions:NSApplicationActivateAllWindows];
    if ([window backingScaleFactor] != backing)
        want_resize = 1;
    return 0;
}

static void close_window(void)
{
    if (system_cursor_hidden)
        [NSCursor unhide];
    system_cursor_hidden = 0;
    [wake_timer invalidate];
    [wake_timer release];
    [window setDelegate:nil];
    [window close];
    [window release];
    [NSApp setDelegate:nil];
    [delegate release];
    CGColorSpaceRelease(srgb);
}

/* Every queued event, waiting for the first only when nothing is pending. */
static void dispatch_events(void)
{
    NSDate *until = want_frame || want_resize ? [NSDate distantPast] : [NSDate distantFuture];

    while (running) {
        NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny
                                            untilDate:until
                                               inMode:NSDefaultRunLoopMode
                                              dequeue:YES];
        if (event == nil)
            return;
        [NSApp sendEvent:event];
        until = [NSDate distantPast];
    }
}

static int run(int page, const char *import_path)
{
    NSScreen *screen;
    mach_timebase_info_data_t timebase;
    int status = 0;

    [NSApplication sharedApplication];
    screen = [NSScreen mainScreen];
    if (screen == nil) {
        fprintf(stderr, "rmgui-showcase-window: no screen to open a window on\n");
        return 1;
    }
    backing = [screen backingScaleFactor];
    if (rmgui_showcase_init(0, 0, scale_of(backing)) != 0)
        return fail("the showcase surface did not initialise");
    if (mach_timebase_info(&timebase) != KERN_SUCCESS) {
        status = fail("the monotonic clock did not initialise");
        goto done;
    }
    report_ms_per_tick = (double)timebase.numer / (double)timebase.denom / 1000000.0;
    rmgui_showcase_set_clock(report_now_ms);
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
    set_report_host_info([window screen] != nil ? [window screen] : screen);

    while (running) {
        NSAutoreleasePool *pool = [[NSAutoreleasePool alloc] init];
        dispatch_events();
        pump();
        if (running && want_export_dialog) {
            want_export_dialog = 0;
            export_dialog();
            pump();
        }
        if (running && want_import_dialog) {
            want_import_dialog = 0;
            import_dialog();
            pump();
        }
        [pool drain];
    }
    status = exit_status;
    close_window();
done:
    rmgui_showcase_shutdown();
    return status;
}

static void usage(void)
{
    fprintf(stderr,
            "usage: rmgui-showcase-window [--page N] [--import PATH]\n"
            "The RMGui showcase in a macOS window, at the screen's backing scale.\n"
            "--page N opens page N; --import PATH installs the style declaration\n"
            "in PATH before the first frame. Settings > INTERFACE import and\n"
            "export open the system's file panels.\n");
}

int main(int argc, char **argv)
{
    NSAutoreleasePool *pool;
    int page = -1;
    const char *import_path = NULL;
    int status;
    int i;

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

    pool = [[NSAutoreleasePool alloc] init];
    status = run(page, import_path);
    [pool drain];
    return status;
}
