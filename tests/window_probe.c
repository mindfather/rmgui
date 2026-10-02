/*
 * window_probe.c — the window gate's hands and eyes on an X server, in plain
 * Xlib: it finds the showcase's window, reads its pixels back and sends it
 * synthetic input with XSendEvent (no XTest); Xfixes reads the cursor the
 * server shows. tests/window.sh drives it.
 *
 *   find TIMEOUT_MS            print "XID W H" of the viewable top-level
 *                              whose WM_CLASS name is rmgui-showcase-window
 *   title XID                  print its _NET_WM_NAME
 *   expect XID SHEET TIMEOUT_MS  poll until the window's pixels equal SHEET
 *                              (raw RGBA8 rows at the window's size; the
 *                              window's channels are converted to 8-bit
 *                              R, G, B and alpha is ignored); a TIMEOUT_MS
 *                              of 0 compares once. On a mismatch the last
 *                              read is written to SHEET.window as RGBA8
 *   settle XID QUIET_MS TIMEOUT_MS  poll until the pixels stay unchanged
 *                              for QUIET_MS; print the ms, from the start,
 *                              of the last change seen
 *   move XID X Y               a pointer move to window pixel (X, Y)
 *   click XID X Y              a move, then a press and release of button 1
 *   drag XID SX SY EX EY [shift|ctrl|shift+ctrl]  move, hold and release
 *                              button 1 with the specified modifiers
 *   wheel XID X Y BUTTON COUNT  a move, then COUNT clicks of BUTTON (4-7)
 *   key XID KEYSYM [shift|ctrl|shift+ctrl]  one key press and release
 *   type XID TEXT              printable ASCII, one key press per byte
 *   resize XID W H             resize the window
 *   warp X Y                   move the real pointer to root pixel (X, Y)
 *   dpi DPI                    set the root's RESOURCE_MANAGER to Xft.dpi
 *   occlude XID MS             cover the window with another for MS ms
 *   clipboard TIMEOUT_MS       print "bytes=N fnv=X" (FNV-1a) of the
 *                              CLIPBOARD selection's UTF8_STRING
 *   serve-clipboard FILE MS    own CLIPBOARD as FILE's bytes for MS ms, or
 *                              until another client takes it (prints
 *                              "serving" once it owns it)
 *   cursor XID X Y hidden|shown TIMEOUT_MS  move the real pointer to window
 *                              pixel (X, Y) and poll until the cursor the
 *                              server shows there (XFixesGetCursorImage) is
 *                              blank (no pixel with alpha > 0) or not;
 *                              print "cursor WxH opaque=N" of the last read
 *   close XID                  send WM_DELETE_WINDOW
 *
 * Every event goes to the client that created the window, and each is
 * followed by a 50 ms pause, so the host paints a frame per event. Exit 0 on
 * success, 1 on a failed check, 2 on bad usage.
 */
#define _POSIX_C_SOURCE 200809L

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xfixes.h>

static Display *dpy;

static int x_error(Display *display, XErrorEvent *error)
{
    char text[128];
    XGetErrorText(display, error->error_code, text, sizeof text);
    fprintf(stderr, "window_probe: X error: %s (request %d)\n", text, error->request_code);
    exit(1);
}

static long long now_ms(void)
{
    struct timespec ts;
    (void)clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void pause_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

static Window parse_window(const char *text)
{
    return (Window)strtoul(text, NULL, 0);
}

/* ----------------------------------------------------------- pixels */

static unsigned shift_of(unsigned long mask)
{
    unsigned shift = 0;
    while (mask != 0 && (mask & 1ul) == 0) {
        mask >>= 1;
        ++shift;
    }
    return shift;
}

static unsigned to8(unsigned long pixel, unsigned long mask)
{
    unsigned long max = mask >> shift_of(mask);
    unsigned long value = (pixel & mask) >> shift_of(mask);
    return max == 0 ? 0 : (unsigned)((value * 255ul + max / 2) / max);
}

/* The window's pixels as RGBA8 rows (alpha 255) in a new buffer; its size in
 * *w, *h. NULL when it cannot be read. */
static unsigned char *read_window(Window window, int *w, int *h)
{
    XWindowAttributes attributes;
    XImage *image;
    unsigned char *rgba;
    int x, y;

    if (!XGetWindowAttributes(dpy, window, &attributes))
        return NULL;
    image = XGetImage(dpy, window, 0, 0, (unsigned)attributes.width,
                      (unsigned)attributes.height, AllPlanes, ZPixmap);
    if (image == NULL)
        return NULL;
    rgba = malloc((size_t)attributes.width * (size_t)attributes.height * 4u);
    if (rgba == NULL) {
        XDestroyImage(image);
        return NULL;
    }
    for (y = 0; y < attributes.height; ++y) {
        for (x = 0; x < attributes.width; ++x) {
            unsigned long pixel = XGetPixel(image, x, y);
            unsigned char *out = rgba + ((size_t)y * (size_t)attributes.width + (size_t)x) * 4u;
            out[0] = (unsigned char)to8(pixel, attributes.visual->red_mask);
            out[1] = (unsigned char)to8(pixel, attributes.visual->green_mask);
            out[2] = (unsigned char)to8(pixel, attributes.visual->blue_mask);
            out[3] = 255;
        }
    }
    XDestroyImage(image);
    *w = attributes.width;
    *h = attributes.height;
    return rgba;
}

static unsigned char *read_file(const char *path, size_t *bytes)
{
    FILE *in = fopen(path, "rb");
    unsigned char *data;
    long size;

    if (in == NULL || fseek(in, 0, SEEK_END) != 0 || (size = ftell(in)) < 0 ||
        fseek(in, 0, SEEK_SET) != 0) {
        if (in != NULL)
            fclose(in);
        return NULL;
    }
    data = malloc((size_t)size + 1u);
    if (data == NULL || fread(data, 1, (size_t)size, in) != (size_t)size) {
        free(data);
        fclose(in);
        return NULL;
    }
    fclose(in);
    *bytes = (size_t)size;
    return data;
}

/* Pixels of (w, h) window RGBA `got` that differ from `want` in R, G or B;
 * the first one in *first. */
static long differing(const unsigned char *got, const unsigned char *want, int w, int h,
                      long *first)
{
    long count = 0;
    long i;

    *first = -1;
    for (i = 0; i < (long)w * h; ++i) {
        if (memcmp(got + i * 4, want + i * 4, 3) != 0) {
            if (count == 0)
                *first = i;
            ++count;
        }
    }
    return count;
}

static int expect(Window window, const char *sheet_path, long timeout_ms)
{
    size_t bytes = 0;
    unsigned char *sheet = read_file(sheet_path, &bytes);
    long long start = now_ms();
    unsigned char *got = NULL;
    int w = 0, h = 0;
    long count = -1, first = -1;
    char dump[4096];
    FILE *out;

    if (sheet == NULL) {
        fprintf(stderr, "window_probe: cannot read %s\n", sheet_path);
        return 1;
    }
    for (;;) {
        free(got);
        got = read_window(window, &w, &h);
        if (got != NULL && (size_t)w * (size_t)h * 4u == bytes) {
            count = differing(got, sheet, w, h, &first);
            if (count == 0) {
                printf("match %dx%d after %lld ms\n", w, h, now_ms() - start);
                free(got);
                free(sheet);
                return 0;
            }
        }
        if (now_ms() - start >= timeout_ms)
            break;
        pause_ms(20);
    }
    if (got == NULL) {
        fprintf(stderr, "window_probe: cannot read the window\n");
    } else if ((size_t)w * (size_t)h * 4u != bytes) {
        fprintf(stderr, "window_probe: window is %dx%d, %s holds %zu bytes\n", w, h,
                sheet_path, bytes);
    } else {
        const unsigned char *a = got + first * 4, *b = sheet + first * 4;
        fprintf(stderr,
                "window_probe: %ld of %d pixels differ from %s; first at %ld,%ld "
                "window #%02x%02x%02x sheet #%02x%02x%02x\n",
                count, w * h, sheet_path, first % w, first / w, a[0], a[1], a[2], b[0], b[1],
                b[2]);
    }
    if (got != NULL && snprintf(dump, sizeof dump, "%s.window", sheet_path) < (int)sizeof dump &&
        (out = fopen(dump, "wb")) != NULL) {
        (void)fwrite(got, 1, (size_t)w * (size_t)h * 4u, out);
        fclose(out);
    }
    free(got);
    free(sheet);
    return 1;
}

static int settle(Window window, long quiet_ms, long timeout_ms)
{
    long long start = now_ms();
    long long changed = start;
    unsigned char *last = NULL;
    size_t last_bytes = 0;

    for (;;) {
        int w = 0, h = 0;
        unsigned char *got = read_window(window, &w, &h);
        long long now = now_ms();
        size_t bytes = (size_t)w * (size_t)h * 4u;
        if (got == NULL)
            return 1;
        if (last == NULL || bytes != last_bytes || memcmp(got, last, bytes) != 0)
            changed = now;
        free(last);
        last = got;
        last_bytes = bytes;
        if (now - changed >= quiet_ms)
            break;
        if (now - start >= timeout_ms) {
            fprintf(stderr, "window_probe: still changing after %ld ms\n", timeout_ms);
            free(last);
            return 1;
        }
        pause_ms(5);
    }
    free(last);
    printf("%lld\n", changed - start);
    return 0;
}

/* ------------------------------------------------------------ input */

/* Each event, then a pause far longer than a frame, so the host paints one
 * frame per event: the CLI script a check compares with renders a frame
 * after each of its steps. */
static void send(Window window, XEvent *event)
{
    XSendEvent(dpy, window, False, 0, event);
    XSync(dpy, False);
    pause_ms(50);
}

static void pointer_event(Window window, int type, int x, int y, unsigned button,
                          unsigned state)
{
    XEvent event;

    memset(&event, 0, sizeof event);
    event.type = type;
    if (type == MotionNotify) {
        event.xmotion.window = window;
        event.xmotion.root = DefaultRootWindow(dpy);
        event.xmotion.time = CurrentTime;
        event.xmotion.x = event.xmotion.x_root = x;
        event.xmotion.y = event.xmotion.y_root = y;
        event.xmotion.state = state;
        event.xmotion.same_screen = True;
    } else {
        event.xbutton.window = window;
        event.xbutton.root = DefaultRootWindow(dpy);
        event.xbutton.time = CurrentTime;
        event.xbutton.x = event.xbutton.x_root = x;
        event.xbutton.y = event.xbutton.y_root = y;
        event.xbutton.state = state;
        event.xbutton.button = button;
        event.xbutton.same_screen = True;
    }
    send(window, &event);
}

static void key_event(Window window, KeySym sym, unsigned state)
{
    XEvent event;
    KeyCode code = XKeysymToKeycode(dpy, sym);

    memset(&event, 0, sizeof event);
    event.xkey.display = dpy;
    event.xkey.window = window;
    event.xkey.root = DefaultRootWindow(dpy);
    event.xkey.time = CurrentTime;
    event.xkey.keycode = code;
    event.xkey.same_screen = True;
    /* A symbol on the key's shifted level needs Shift held. */
    if (XLookupKeysym(&event.xkey, 0) != sym)
        state |= ShiftMask;
    event.xkey.state = state;
    event.type = KeyPress;
    send(window, &event);
    event.type = KeyRelease;
    send(window, &event);
}

static unsigned parse_mods(const char *text)
{
    unsigned state = 0;
    if (strstr(text, "shift") != NULL)
        state |= ShiftMask;
    if (strstr(text, "ctrl") != NULL)
        state |= ControlMask;
    return state;
}

/* ------------------------------------------------------------ other */

static int find(long timeout_ms)
{
    long long start = now_ms();
    for (;;) {
        Window root_return, parent, *children = NULL;
        unsigned count = 0, i;
        if (XQueryTree(dpy, DefaultRootWindow(dpy), &root_return, &parent, &children, &count)) {
            for (i = count; i-- > 0;) {
                XClassHint hint;
                XWindowAttributes attributes;
                int named = 0;
                if (XGetClassHint(dpy, children[i], &hint)) {
                    named = hint.res_name != NULL &&
                            strcmp(hint.res_name, "rmgui-showcase-window") == 0;
                    XFree(hint.res_name);
                    XFree(hint.res_class);
                }
                if (named && XGetWindowAttributes(dpy, children[i], &attributes) &&
                    attributes.map_state == IsViewable) {
                    printf("%lu %d %d\n", (unsigned long)children[i], attributes.width,
                           attributes.height);
                    XFree(children);
                    return 0;
                }
            }
            if (children != NULL)
                XFree(children);
        }
        if (now_ms() - start >= timeout_ms) {
            fprintf(stderr, "window_probe: no rmgui-showcase-window mapped in %ld ms\n",
                    timeout_ms);
            return 1;
        }
        pause_ms(20);
    }
}

static int title(Window window)
{
    Atom type;
    int format;
    unsigned long count, after;
    unsigned char *data = NULL;

    if (XGetWindowProperty(dpy, window, XInternAtom(dpy, "_NET_WM_NAME", False), 0, 1024,
                           False, XInternAtom(dpy, "UTF8_STRING", False), &type, &format,
                           &count, &after, &data) != Success ||
        data == NULL) {
        fprintf(stderr, "window_probe: the window has no _NET_WM_NAME\n");
        return 1;
    }
    printf("%.*s\n", (int)count, (const char *)data);
    XFree(data);
    return 0;
}

static int occlude(Window window, long ms)
{
    XWindowAttributes attributes;
    XSetWindowAttributes set;
    Window cover;

    if (!XGetWindowAttributes(dpy, window, &attributes))
        return 1;
    set.override_redirect = True;
    set.background_pixel = WhitePixel(dpy, DefaultScreen(dpy));
    cover = XCreateWindow(dpy, DefaultRootWindow(dpy), attributes.x, attributes.y,
                          (unsigned)attributes.width, (unsigned)attributes.height, 0,
                          CopyFromParent, InputOutput, CopyFromParent,
                          CWOverrideRedirect | CWBackPixel, &set);
    XMapRaised(dpy, cover);
    XSync(dpy, False);
    pause_ms(ms);
    XDestroyWindow(dpy, cover);
    XSync(dpy, False);
    return 0;
}

/* An unmapped window of the probe's own, for the selection protocol. */
static Window own_window(void)
{
    return XCreateSimpleWindow(dpy, DefaultRootWindow(dpy), 0, 0, 1, 1, 0, 0, 0);
}

/* Print the CLIPBOARD selection's UTF-8 as `bytes=N fnv=X`, the fields of
 * the CLI receipt's CLIPBOARD line. */
static int clipboard(long timeout_ms)
{
    Window self = own_window();
    Atom clipboard_atom = XInternAtom(dpy, "CLIPBOARD", False);
    Atom utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    Atom property = XInternAtom(dpy, "WINDOW_PROBE", False);
    long long start = now_ms();

    XConvertSelection(dpy, clipboard_atom, utf8, property, self, CurrentTime);
    XFlush(dpy);
    while (now_ms() - start < timeout_ms) {
        XEvent event;
        if (!XCheckTypedWindowEvent(dpy, self, SelectionNotify, &event)) {
            pause_ms(10);
            continue;
        }
        if (event.xselection.property == None) {
            fprintf(stderr, "window_probe: the CLIPBOARD owner refused UTF8_STRING\n");
            return 1;
        } else {
            Atom type;
            int format;
            unsigned long count, after;
            unsigned char *data = NULL;
            if (XGetWindowProperty(dpy, self, property, 0, 1l << 16, True, AnyPropertyType,
                                   &type, &format, &count, &after, &data) != Success ||
                data == NULL || type != utf8)
                return 1;
            unsigned long i;
            uint32_t hash = 2166136261u;
            for (i = 0; i < count; ++i)
                hash = (hash ^ data[i]) * 16777619u;
            printf("bytes=%lu fnv=%08x\n", count, (unsigned)hash);
            XFree(data);
            return 0;
        }
    }
    fprintf(stderr, "window_probe: no CLIPBOARD reply in %ld ms\n", timeout_ms);
    return 1;
}

/* Own the CLIPBOARD selection with the bytes of file `path` and serve
 * UTF8_STRING requests for ms milliseconds, or until another client takes
 * it. */
static int serve_clipboard(const char *path, long ms)
{
    size_t bytes = 0;
    unsigned char *text = read_file(path, &bytes);
    Window self = own_window();
    Atom clipboard_atom = XInternAtom(dpy, "CLIPBOARD", False);
    Atom utf8 = XInternAtom(dpy, "UTF8_STRING", False);
    long long start = now_ms();

    if (text == NULL) {
        fprintf(stderr, "window_probe: cannot read %s\n", path);
        return 1;
    }
    XSetSelectionOwner(dpy, clipboard_atom, self, CurrentTime);
    if (XGetSelectionOwner(dpy, clipboard_atom) != self)
        return 1;
    printf("serving\n");
    fflush(stdout);
    while (now_ms() - start < ms) {
        XEvent event;
        if (!XPending(dpy)) {
            pause_ms(5);
            continue;
        }
        XNextEvent(dpy, &event);
        if (event.type == SelectionClear)
            break;
        if (event.type == SelectionRequest) {
            XSelectionRequestEvent *request = &event.xselectionrequest;
            XEvent reply;
            memset(&reply, 0, sizeof reply);
            reply.xselection.type = SelectionNotify;
            reply.xselection.requestor = request->requestor;
            reply.xselection.selection = request->selection;
            reply.xselection.target = request->target;
            reply.xselection.time = request->time;
            reply.xselection.property = None;
            if (request->target == utf8 && request->property != None) {
                XChangeProperty(dpy, request->requestor, request->property, utf8, 8,
                                PropModeReplace, text, (int)bytes);
                reply.xselection.property = request->property;
            }
            XSendEvent(dpy, request->requestor, False, 0, &reply);
            XFlush(dpy);
        }
    }
    free(text);
    return 0;
}

/* Warp the real pointer to window pixel (x, y) and poll the cursor image
 * until it is blank (want_hidden) or visible. */
static int cursor(Window window, int x, int y, int want_hidden, long timeout_ms)
{
    long long start = now_ms();
    int event_base, error_base;
    Window child;
    int root_x, root_y;

    if (!XFixesQueryExtension(dpy, &event_base, &error_base)) {
        fprintf(stderr, "window_probe: the server has no XFIXES\n");
        return 1;
    }
    if (!XTranslateCoordinates(dpy, window, DefaultRootWindow(dpy), x, y, &root_x, &root_y,
                               &child))
        return 1;
    XWarpPointer(dpy, None, DefaultRootWindow(dpy), 0, 0, 0, 0, root_x, root_y);
    XSync(dpy, False);
    for (;;) {
        XFixesCursorImage *image = XFixesGetCursorImage(dpy);
        long opaque = 0;
        int w = 0, h = 0;
        long i;

        if (image != NULL) {
            w = image->width;
            h = image->height;
            for (i = 0; i < (long)w * h; ++i)
                if ((image->pixels[i] >> 24 & 0xfful) != 0)
                    ++opaque;
            XFree(image);
        }
        if (image != NULL && (opaque == 0) == want_hidden) {
            printf("cursor %dx%d opaque=%ld\n", w, h, opaque);
            return 0;
        }
        if (now_ms() - start >= timeout_ms) {
            printf("cursor %dx%d opaque=%ld\n", w, h, opaque);
            return 1;
        }
        pause_ms(20);
    }
}

static int usage(void)
{
    fprintf(stderr, "usage: window_probe find|title|expect|settle|move|click|drag|wheel|key|type|"
                    "resize|warp|dpi|occlude|clipboard|serve-clipboard|cursor|close ...\n");
    return 2;
}

int main(int argc, char **argv)
{
    const char *verb = argc > 1 ? argv[1] : "";
    Window window = argc > 2 ? parse_window(argv[2]) : None;
    int status = 0;

    if (argc < 3)
        return usage();
    dpy = XOpenDisplay(NULL);
    if (dpy == NULL) {
        fprintf(stderr, "window_probe: cannot open the display\n");
        return 1;
    }
    XSetErrorHandler(x_error);
    if (strcmp(verb, "find") == 0) {
        status = find(atol(argv[2]));
    } else if (strcmp(verb, "title") == 0) {
        status = title(window);
    } else if (strcmp(verb, "expect") == 0 && argc == 5) {
        status = expect(window, argv[3], atol(argv[4]));
    } else if (strcmp(verb, "settle") == 0 && argc == 5) {
        status = settle(window, atol(argv[3]), atol(argv[4]));
    } else if (strcmp(verb, "move") == 0 && argc == 5) {
        pointer_event(window, MotionNotify, atoi(argv[3]), atoi(argv[4]), 0, 0);
    } else if (strcmp(verb, "click") == 0 && argc == 5) {
        int x = atoi(argv[3]), y = atoi(argv[4]);
        pointer_event(window, MotionNotify, x, y, 0, 0);
        pointer_event(window, ButtonPress, x, y, Button1, 0);
        pointer_event(window, ButtonRelease, x, y, Button1, Button1Mask);
    } else if (strcmp(verb, "drag") == 0 && (argc == 7 || argc == 8)) {
        int sx = atoi(argv[3]), sy = atoi(argv[4]);
        int ex = atoi(argv[5]), ey = atoi(argv[6]);
        unsigned mods = argc == 8 ? parse_mods(argv[7]) : 0;
        pointer_event(window, MotionNotify, sx, sy, 0, mods);
        pointer_event(window, ButtonPress, sx, sy, Button1, mods);
        pointer_event(window, MotionNotify, ex, ey, 0, mods | Button1Mask);
        pointer_event(window, ButtonRelease, ex, ey, Button1, mods | Button1Mask);
    } else if (strcmp(verb, "wheel") == 0 && argc == 7) {
        int x = atoi(argv[3]), y = atoi(argv[4]);
        unsigned wheel = (unsigned)atoi(argv[5]);
        int count = atoi(argv[6]);
        pointer_event(window, MotionNotify, x, y, 0, 0);
        while (count-- > 0) {
            pointer_event(window, ButtonPress, x, y, wheel, 0);
            pointer_event(window, ButtonRelease, x, y, wheel, 0);
        }
    } else if (strcmp(verb, "key") == 0 && (argc == 4 || argc == 5)) {
        KeySym sym = XStringToKeysym(argv[3]);
        if (sym == NoSymbol)
            return usage();
        key_event(window, sym, argc == 5 ? parse_mods(argv[4]) : 0);
    } else if (strcmp(verb, "type") == 0 && argc == 4) {
        const char *c;
        for (c = argv[3]; *c != '\0'; ++c)
            key_event(window, (KeySym)(unsigned char)*c, 0);
    } else if (strcmp(verb, "resize") == 0 && argc == 5) {
        XResizeWindow(dpy, window, (unsigned)atoi(argv[3]), (unsigned)atoi(argv[4]));
        XSync(dpy, False);
    } else if (strcmp(verb, "dpi") == 0) {
        char line[64];
        int length = snprintf(line, sizeof line, "Xft.dpi:\t%s\n", argv[2]);
        XChangeProperty(dpy, DefaultRootWindow(dpy), XA_RESOURCE_MANAGER, XA_STRING, 8,
                        PropModeReplace, (const unsigned char *)line, length);
        XSync(dpy, False);
    } else if (strcmp(verb, "occlude") == 0 && argc == 4) {
        status = occlude(window, atol(argv[3]));
    } else if (strcmp(verb, "clipboard") == 0) {
        status = clipboard(atol(argv[2]));
    } else if (strcmp(verb, "serve-clipboard") == 0 && argc == 4) {
        status = serve_clipboard(argv[2], atol(argv[3]));
    } else if (strcmp(verb, "warp") == 0 && argc == 4) {
        XWarpPointer(dpy, None, DefaultRootWindow(dpy), 0, 0, 0, 0, atoi(argv[2]),
                     atoi(argv[3]));
        XSync(dpy, False);
    } else if (strcmp(verb, "cursor") == 0 && argc == 7 &&
               (strcmp(argv[5], "hidden") == 0 || strcmp(argv[5], "shown") == 0)) {
        status = cursor(window, atoi(argv[3]), atoi(argv[4]), strcmp(argv[5], "hidden") == 0,
                        atol(argv[6]));
    } else if (strcmp(verb, "close") == 0) {
        XEvent event;
        memset(&event, 0, sizeof event);
        event.xclient.type = ClientMessage;
        event.xclient.window = window;
        event.xclient.message_type = XInternAtom(dpy, "WM_PROTOCOLS", False);
        event.xclient.format = 32;
        event.xclient.data.l[0] = (long)XInternAtom(dpy, "WM_DELETE_WINDOW", False);
        event.xclient.data.l[1] = CurrentTime;
        send(window, &event);
    } else {
        status = usage();
    }
    XCloseDisplay(dpy);
    return status;
}
