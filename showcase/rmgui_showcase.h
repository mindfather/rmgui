/*
 * rmgui_showcase.h — the RMGui showcase: a SECOND HOST of the library.
 *
 * The showcase is a consumer of the installed package, not part of it: it
 * compiles against the installed <rmgui/...> headers and links librmgui.a libckdl.a -lm.
 * The default sheet is painted by the library's element painters from
 * records resolved by rmgui_style_resolve. A host can opt into borrowed
 * Desktop Environment mesh presentation without replacing the shared page or its input,
 * layout, styles, animation, receipts or two-dimensional painters.
 *
 * Four platform hosts drive this API and all are thin:
 *   - showcase/rmgui_host_cli.c — a script driver: argv in, receipt lines
 *     and raw sheet bytes out, a pure function of the arguments; it opens no
 *     window and is the oracle the gates compare with;
 *   - web/rmgui.js — boot, canvas presentation and pointer/key forwarding
 *     only: no style parsing, no layout, no DOM program UI;
 *   - showcase/window/rmgui_host_x11.c and rmgui_host_win32.c — a desktop
 *     window each (Xlib; user32, gdi32 and comdlg32), with the browser
 *     host's key numbering, frame pacing and transports.
 * Presentation and input arrive through the exported entry points, so the
 * surface needs no windowing dependency to be shown or proved; only a
 * window host links one.
 *
 * Bounding: the whole vocabulary on one page needs more than RMGUI_SHOWCASE_NODE_CAPACITY
 * nodes, so the surface is paged — one page per style class, the
 * kernel-vocabulary page and one page per remaining area of the public
 * surface — and rmgui_showcase_node_count() reports the arranged node count
 * of the live page so a gate can assert the bound instead of trusting it.
 *
 * The playground: a floating Settings window, opened from the top bar,
 * carries an inspector whose control rows ARE the rows of the style KDL
 * schema table (rmgui/core/style_schema.h) — the same table the decoder and
 * the encoder expand, so a schema field cannot be editable here and absent
 * there, or the reverse. Editing a control copies the host's snapshot, writes
 * the one field, validates the candidate with rmgui_style_validate and keeps
 * it as the host's snapshot; this host re-resolves every cell from that
 * snapshot every frame, never caching a resolved record across frames, so the
 * specimens restyle in the canvas with no reload.
 *
 * Coverage: every public function, enum constant and value macro the page
 * exhibits is recorded, with the pages that showed it, at the moment the
 * call executes or the label is painted; rmgui_showcase_exhibit_line
 * publishes that record.
 *
 * Export is the other half of "see what would be produced": the page encodes
 * the live declaration as schema-3 KDL and verifies decode(encode(s)) == s
 * with the real decoder before offering the bytes, so a broken round trip is
 * visible ON the page rather than discovered in a file later.
 *
 * The faces are the stripped Noto files under assets/fonts/, linked into the
 * program as static read-only arrays on every target (no file is read at run
 * time); the interface face is Noto Sans Regular.
 * There is no search and no fallback: rmgui_showcase_init fails and
 * rmgui_showcase_diagnostic() names the file when the interface face cannot
 * be read or is refused.
 */
#ifndef RMGUI_SHOWCASE_H
#define RMGUI_SHOWCASE_H

#include <stddef.h>
#include <stdint.h>

#include <rmgui/fb.h>
#include <rmgui/style.h>
#include <rmgui/rmgui.h>
#include <rmgui/mesh_paint.h>
#include <rmgui/draw_target.h>
#include <rmgui/mesh_large.h>

/*
 * Pages, from the page TABLE in rmgui_showcase.c: a class page hosts every
 * class whose behaviour is coupled to its own — DROPDOWN hosts LIST_ROW,
 * because a dropdown row IS a list row. CHARTS exhibits the chart painters
 * and hosts the CHART class without becoming a class-contract page. The
 * count is the table's length, asserted against this macro where the table
 * is declared; the gate requires each class on exactly one default page.
 * ELEMENTS groups controls and interactive surfaces; LIBRARY groups their
 * supporting machinery. Each bank uses host-provided tab storage. Page numbers
 * are global; composed pages expose page-view hotspots for their topics.
 */
#define RMGUI_SHOWCASE_PAGE_COUNT 36
#define RMGUI_SHOWCASE_KERNEL_PAGE 15
#define RMGUI_SHOWCASE_NODE_CAPACITY 512
#define RMGUI_SHOWCASE_LABEL_CAP 96
#define RMGUI_SHOWCASE_LINE_CAP 512
/* Diagnostics and export verdicts, which compose into a receipt line. */
#define RMGUI_SHOWCASE_MESSAGE_CAP 192
/*
 * Painted specimens of one page: one live element, its per-page extras (the
 * dropdown's options and list, the tab strip, the radio group), or the
 * kernel page's layout demonstrations, which are the busiest.
 */
#define RMGUI_SHOWCASE_MAX_SPECIMENS 40
/*
 * Control rows one inspector tab holds: every schema field of its group, in
 * one scrolled column. A whole-snapshot inspector has hundreds of nodes and
 * does not fit under RMGUI_SHOWCASE_NODE_CAPACITY, so the schema is split into
 * groups (tabs); the largest group must fit here, and a group that does not
 * refuses the frame with a diagnostic rather than dropping rows.
 */
#define RMGUI_SHOWCASE_MAX_VARIABLES 64
/* Channels of one control row: four for a colour, one for a metric. */
#define RMGUI_SHOWCASE_MAX_CHANNELS 4
/* Host-selected import/export budget, including a terminating NUL.
 * The library codecs accept independently chosen per-call limits. */
#define RMGUI_SHOWCASE_EXPORT_CAP (RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u)
/* Bytes the showcase clipboard holds, its NUL included. */
#define RMGUI_SHOWCASE_CLIPBOARD_CAP 16384
/*
 * Whether a program bundle, run by an embedding runtime, can author the
 * vocabulary entry a specimen shows. The labels are informational: the
 * library enforces none of them. The page labels; it never exposes.
 */
typedef enum {
    RMGUI_EXPOSURE_PUBLIC,      /* a bundle can author this kind today */
    RMGUI_EXPOSURE_HOST_ONLY,   /* trusted C hosts only */
    RMGUI_EXPOSURE_KERNEL_ONLY  /* no public lowering at all */
} rmgui_exposure_t;

/*
 * One painted specimen of the live page. The sample points and their colours
 * are declaration-derived: each point is computed from the resolved record
 * the way tests/conformance/checks_basic.c derives its sample points, and
 * the colour is the resolved face (or border) composited over this surface's
 * backdrop by the library's own primitive. A gate or a browser test
 * therefore reads where to look and what to expect out of the host instead of
 * hardcoding coordinates that the kernel owns.
 *
 * There are TWO points because a state SET is two independent roles: `sample`
 * is on the face, `edge` is on the stroke the resolver picked. SELECTED
 * +FOCUSED is only provable with both — the selected face and the focus ring
 * at the same time.
 */
typedef struct {
    int page;
    int style_specimen;          /* 1: class_id/states are meaningful */
    rmgui_style_class_t class_id;
    rmgui_style_states_t states;    /* the SET this specimen is resolved for */
    int kernel_specimen;         /* 1: kind is meaningful */
    rmgui_layout_node_kind_t kind;
    rmgui_rect_t rect;
    int sample_x, sample_y;
    uint32_t sample_rgb;         /* 0xRRGGBB expected at (sample_x, sample_y) */
    int edge_x, edge_y;
    uint32_t edge_rgb;           /* 0xRRGGBB expected at (edge_x, edge_y) */
    int library_painter;         /* 0: painted outside the library (see owner) */
    int live;                    /* 1: the set follows pointer/focus ownership */
    rmgui_exposure_t exposure;
    char label[RMGUI_SHOWCASE_LABEL_CAP];
    char owner[RMGUI_SHOWCASE_LABEL_CAP];
} rmgui_specimen_t;

/*
 * Lifecycle. The sheet is `width` x `height` device px, laid out and painted
 * at UI scale `scale_percent` (device px per 100 logical px, 100..400): the
 * UI keeps its physical size on a denser screen. width/height <= 0 select
 * the default sheet, 1180x760 logical; a smaller size is clamped up to the
 * minimum, 720x520 logical rounded up to device px. A width over 8192 or a
 * height over 4608 device px is refused, never clamped: init returns -1,
 * and resize returns -1 and keeps the current sheet and scale untouched,
 * with the diagnostic naming the requested and maximum sizes. init returns
 * -1 on a scale out of range; resize refuses one with -1 and keeps the
 * current sheet, as it does on a failed re-arrangement. Scale and
 * size change together so a host moved to another screen re-lays out once.
 */
int rmgui_showcase_init(int width, int height, int scale_percent);
void rmgui_showcase_shutdown(void);
int rmgui_showcase_resize(int width, int height, int scale_percent);
/* The SCALE receipt body: `percent=<s> logical=<w>x<h> min=<w>x<h>`, the
 * sheet's size in logical px (rounded down) and its device-px minimum. */
const char *rmgui_showcase_scale_line(void);

/*
 * One frame: poll the style seam, rebuild the page's retained tree when its
 * structure changed, arrange, paint. Only the pixels that changed since the
 * last frame are painted; every other pixel of the sheet already holds what
 * a whole paint would give it. Returns 0 on success.
 */
int rmgui_showcase_frame(void);
/*
 * The sheet region the frames painted since the last call (since init at
 * the first): 1 with its bounding rect in *x, *y, *w, *h (any may be NULL),
 * 0 when they changed no pixel, so a host presenting after every frame
 * presents only that rect, and nothing on 0.
 */
int rmgui_showcase_damage(int *x, int *y, int *w, int *h);
/*
 * Paint the whole sheet again from the state the last frame painted, as a
 * frame repainting every pixel would: the reference a damage check compares
 * the last frame's sheet with. 0, or -1 before init.
 */
int rmgui_showcase_repaint(void);

const rmgui_fb_t *rmgui_showcase_framebuffer(void);
int rmgui_showcase_width(void);
int rmgui_showcase_height(void);
/* Base of the RGBA8 rows the browser blits straight into an ImageData. */
uint8_t *rmgui_showcase_pixels(void);
/* 0xRRGGBB at (x, y); 0xffffffff outside the sheet (the probe idiom). */
uint32_t rmgui_showcase_pixel(int x, int y);

/*
 * One desktop mesh insertion in paint order. instance and its immutable model
 * are borrowed from the core; camera/style are the exact CPU painter inputs.
 * rect and clip use sheet device pixels. icon is 0=globe, 1=volume, 2=bell,
 * 3=bug, 4=gear. notification_count is 0..99.
 * Normal icons occupy four free-standing bar-height squares in the right
 * tray (at most 64 logical px), including closed windows' launcher slots.
 * Left taskbar cells contain window labels, not duplicate meshes. On the legacy
 * Desktop Environment the start globe is last, diameter floor(1.5 * bar height),
 * at most 96 logical px, offset by resolved start-orb-left and bottom-aligned;
 * one third protrudes above the bar. Vista instead uses round(10 * bar height / 9),
 * bottom-aligned in a circular glass socket, with only its top tenth protruding.
 * Its circular hit area wins over windows, not its corners. The legacy bar and
 * normal icons paint before windows; its globe paints after windows. Period
 * shells retain their own paint order. Cursor and final-sheet overlays stay topmost.
 *
 * The CPU captures underlay (rect.w by rect.h RGBA8, positioned at rect.x/y)
 * immediately before this mesh and clears only rect intersect clip to zero.
 * It then paints the badge, active/minimized marks and all later content.
 * Present each underlay OVER, then its mesh clipped to clip, in query order;
 * present the final sheet OVER last. This preserves overlapping slots,
 * cursor, tray, windows, Settings, shadows and popovers in their paint order.
 * Captured tiles and the final sheet use ordinary straight-alpha, encoded
 * RGBA8, suitable for the same surface upload path as the default CPU sheet.
 * With a record presenter installed, underlay instead identifies an immutable
 * 384x384 placeholder source. The stream COMPOSITEs its rect.w by rect.h prefix
 * at the insertion position. Bind a host-rendered encoded RGBA8 texture for
 * this source through the native presenter's external bindings; no CPU tile
 * is painted or cleared. Mesh content, later badges, windows and the enlarged
 * globe retain the same command order without sheet uploads.
 *
 * Poses, tiles and descriptors expire at the next mutating showcase call.
 * Models remain live and immutable across page leaves and scale changes while
 * the presenter is enabled. Destroy retained GPU resources BEFORE disabling
 * the presenter, reinitializing or shutting down the showcase. Key resources by
 * model pointer AND model_generation; generation is never reset by shutdown.
 * All calls and borrowed uses belong to the showcase's single calling thread.
 */
typedef struct {
    int icon, minimized, active, hovered, notification_count;
    uint64_t model_generation;
    const rmgui_mesh_large_instance_t *instance;
    rmgui_mesh_camera_t camera;
    rmgui_mesh_style_t style;
    rmgui_rect_t rect, clip;
    const rmgui_fb_t *underlay;
} rmgui_showcase_mesh_item_t;

/*
 * Opt into host mesh presentation (nonzero), or restore CPU pixels (zero).
 * Default and shutdown state is disabled. Call after init, then frame before
 * presenting. Changing the setting invalidates borrowed items and damages the
 * whole sheet; it changes no page state, receipt or library ABI.
 * Enabled desktop frames repaint the whole sheet and publish a coherent
 * insertion list even when page state is unchanged.
 */
void rmgui_showcase_mesh_presenter(int enabled);
/* Borrowed insertions of the last successful frame/repaint: 0 without a desktop
 * or with the presenter disabled, otherwise at most five. No allocation. */
int rmgui_showcase_mesh_item_count(void);
/* Copy insertion index into *out: 0 on success, -1 for NULL/out-of-range,
 * leaving *out unchanged. No ownership transfers and no allocation occurs. */
int rmgui_showcase_mesh_item(int index, rmgui_showcase_mesh_item_t *out);
/* Borrow an insertion's straight RGBA8 underlay bytes, or NULL for an invalid
 * index. Width/height are item.underlay dimensions; lifetime matches mesh_item.
 * Record presenters expose placeholder bytes, not CPU-rendered underlays. */
const uint8_t *rmgui_showcase_mesh_underlay_pixels(int index);

int rmgui_showcase_page_count(void);
const char *rmgui_showcase_page_label(int page);
int rmgui_showcase_page(void);
int rmgui_showcase_select_page(int page);
/*
 * The showcase clock: milliseconds since init, moved only by
 * rmgui_showcase_advance. It adds `dt_ms` to the clock and steps the live
 * page's animations by it, then returns the wake: 0 when nothing on the page
 * changes with time, 1 when the next frame differs, N when the next change
 * is N ms away (the caret's next blink phase). A `dt_ms` of 0 moves nothing
 * and reports the wake. What is painted is a function of the input sequence
 * and the clock, never of how many frames ran. 0 before init.
 */
unsigned rmgui_showcase_advance(uint32_t dt_ms);
/* Seed every effect generator of the showcase derives its sequence from; a
 * page reseeds what it holds before its next step. */
void rmgui_showcase_seed(uint32_t seed);
/* The CLOCK receipt body: `clock=<ms> wake=<ms> seed=<n>`, the wake as
 * rmgui_showcase_advance(0) reports it. */
const char *rmgui_showcase_clock_line(void);
/* Arranged nodes of the live page; the RMGUI_SHOWCASE_NODE_CAPACITY bound is asserted on it. */
int rmgui_showcase_node_count(void);
int rmgui_showcase_specimen_count(void);
int rmgui_showcase_specimen(int index, rmgui_specimen_t *out);
/* Index of the pointer/focus-driven specimen of the live page, or -1. */
int rmgui_showcase_live_specimen(void);
/* The SET the live specimen is resolved for (a rmgui_style_states_t), or -1. */
int rmgui_showcase_live_state(void);
uint64_t rmgui_showcase_style_generation(void);

/*
 * Receipt lines. One formatter, every consumer: the CLI host prints them and
 * a browser test reads them out of the module instead of duplicating the
 * format in JavaScript.
 */
const char *rmgui_showcase_summary_line(void);
const char *rmgui_showcase_page_line(int page);
const char *rmgui_showcase_specimen_line(int index);
/*
 * The live element: its state SET as an integer and as the library's own
 * spelling, plus the values it holds. This is the line the state label beside
 * it paints, so a gate asserting the label asserts the pixels' own source.
 */
const char *rmgui_showcase_live_line(void);
/*
 * The live field's retained layout (rmgui_field_layout), the same record the
 * painter reads: the text column the rows flow in (the content box less the
 * action strips), the rows the text flowed to, the rows its box shows, the
 * wrap width once the RMGUI_SCROLL_BAR_WIDTH gutter was reserved, the bar in
 * that gutter, how many of the bar's own pixels still show the field's
 * face, the face, text and placeholder colours it paints in, the
 * glyph-motion mode, how many edits still animate and whether they move,
 * the caret argument (SHOWN or HIDDEN) its blink phase on the showcase clock
 * gives the painter, and its text on one line (a line break printed as \n).
 * A field that scrolls rows without painting the affordance reports
 * face_px > 0, which is a verdict rather than a screenshot.
 */
const char *rmgui_showcase_entry_line(void);
int rmgui_showcase_exposure_count(void);
const char *rmgui_showcase_exposure_line(int index);
/*
 * Where the three bands of the page ended up, so a gate can assert that the
 * sheet re-PLACES on a resize instead of being clipped by one: the specimen
 * column, the Settings window's inspector column (all zero while the window
 * does not show it) and the status band.
 */
const char *rmgui_showcase_layout_line(void);
/*
 * Every text node of the live page with its rect, its parent's rect and the
 * kernel's own truncation verdict: "no text leaves its box" and "no name
 * truncates" are both assertions about these lines.
 */
int rmgui_showcase_text_count(void);
const char *rmgui_showcase_text_line(int index);
/*
 * The kernel page's arranged geometry, one line per probed node of one layout
 * demonstration: flex distribution, justification,
 * cross-axis alignment, row wrap and image fit are all read back from the
 * rects the kernel produced, never from the declaration that asked for them.
 * The last line is the pointer probe: `index=N row=<KIND|-> demo=pointer
 * probe=hit_test at=X,Y inside=<0|1> hit=<0|1> node=<index> id=0x<id>
 * contains=<0|1> settings=<0|1>`, what rmgui_layout_hit_test and
 * rmgui_layout_contains report at the retained pointer (settings=1: the node
 * is in the Settings window). Zero lines off the kernel page.
 */
int rmgui_showcase_kernel_count(void);
const char *rmgui_showcase_kernel_line(int index);
/*
 * TEXT / DOCUMENT's two host-painted panes as the last frame laid them out
 * and painted them, 3 + RMGUI_STYLE_SYNTAX_COUNT lines:
 *   `pane=prose lines=N paragraphs=P width=W faces=<list> refused=R
 *    capped=<0|1> offset=O max=M` — the article broken at W pixels;
 *   `pane=code lines=N columns=C clipped=K faces=<list> refused=R offset=O
 *    max=M` — the listing, its widest line in columns and the lines wider
 *    than the pane shows;
 *   `pane=code role=<ROLE> tokens=N sample=X,Y rgb=R,G,B`, one per
 *    rmgui_style_syntax_t: the tokens of that role in the listing, the most
 *    inked pixel of the first token of it the last frame painted whole
 *    (-1,-1 when none), and the colour rmgui_style_scheme_syntax gives the
 *    role under the active scheme;
 *   `selection pane=<prose|code|none> start=S end=E bytes=B
 *    focus=<prose|code|none> menu=<prose|code|none>` — the selection, bytes
 *    [S, E) of that pane's source text (the article's blocks joined by '\n',
 *    the listing's lines joined by '\n'), the pane holding the focus, and
 *    the pane the context menu is open on.
 * `faces` names the faces the pane draws with, each a font class and variant
 * (sans-serif-bold, mono), `refused` how many of them rmgui_font_init
 * refused. Zero lines while the DOCUMENT topic is not entered.
 */
int rmgui_showcase_doc_count(void);
const char *rmgui_showcase_doc_line(int index);
/*
 * The MOTION page's state as the last frame painted it, one line; "" off the
 * MOTION page:
 *   `clock=<ms> moving=<0|1> wake=<ms> shake=dx:<px>,digest:<fnv8>
 *    refuse=dx:<px> pop=scale:<q16>,opacity:<0-255> score=<n>/<to>
 *    flash=alpha:<a> pulse=face:#rrggbb card=rect:x,y,w,h,slot:<A|B>,
 *    held:<0|1>,offset:<q16>,<q16>,scale:<q16>,rotation:<q16>,shadow:<a>
 *    bounds=x,y,w,h hit_visual:<cell|other|none> identity_equal=<0|1>
 *    filter=<NEAREST|BILINEAR>`.
 * `moving` is 1 while any tween or spring of the page is not at rest (or the
 * pulse is hovered), `wake` what rmgui_showcase_advance(0) reports; `digest`
 * the FNV-1a of the shake button's arranged-rect pixels; the card's rect is
 * its arranged rect and the rest its visual transform; `bounds` is
 * rmgui_layer_bounds of that transform and its shadow; `hit_visual` is what
 * rmgui_layout_hit_test finds at the first bounds corner, inset by 1 px,
 * outside the arranged rect; `identity_equal` is 1 when a button painted
 * through RMGUI_LAYER_IDENTITY left the same bytes as the same button
 * painted plainly.
 */
const char *rmgui_showcase_motion_line(void);
/*
 * The site-wide interaction motion, as the state reads now: one ANIM line
 * per element whose motion is in flight (index 0 up to
 * rmgui_showcase_anim_count() - 1; "" outside), in store order:
 *   `node=<tag>.<n> role=<role> class=<CLASS> levels=<h|-><p|-><l|->
 *    hover=<q16> press=<q16> lift=<q16> rest=<0|1> moving=<0|1> dx=<px>
 *    scale=<q16> shadow=<none|over|add>:<a> blur=<px> dy=<px>
 *    path=<plain|direct|surface|fallback> turn=<q16> sway=<0|1>
 *    radius=<px>`,
 * where levels are the held hover, press and lift, hover, press and lift
 * their rmgui_element_motion_progress, rest and moving the element's
 * rmgui_element_motion_is_at_rest and _is_moving, dx, scale and shadow its
 * rmgui_element_motion_visual (blur and dy 0 without a shadow), radius the
 * corner radius of that shadow, which is its class's painted face's,
 * and path how the last frame painted it. rmgui_showcase_anims_line is
 * `active=<n> fallback=<n> wake=<0|1> generation=<n>`: slots in use,
 * elements painted plainly although their motion had a visual since init
 * (store full with none at rest, layer refused, nested in a lifted
 * window), 1 while any slot still moves, and the motion store's
 * rmgui_motion_store_generation.
 */
int rmgui_showcase_anim_count(void);
const char *rmgui_showcase_anim_line(int index);
const char *rmgui_showcase_anims_line(void);
/*
 * EFFECTS / PARTICLES's state as the last frame painted it, one line; ""
 * while the PARTICLES topic is not entered:
 *   `clock=<ms> moving=<0|1> wake=<0|1> seed=<n> burst=<name>
 *    knobs=count:<n>,gravity:<px/s2>,drag:<n>,spread:<deg>,shape:<SHAPE>,
 *          blend:<auto|OVER|ADD>
 *    last=burst:<name>,spawned:<n>,x:<x>,y:<y>|none
 *    live=<pool>:<n>,... refused=<n> out=<n> box=<x0>,<y0>,<x1>,<y1>|none
 *    digest=<fnv8>`.
 * `burst` is the active burst (confetti sparks fireworks embers smoke
 * shockwave glitter snow coins) and `knobs` its parameters (gravity in the
 * device px/s^2 used). `last` is the last click's burst, the count it
 * spawned and the device point it was emitted at. `live` counts the live
 * particles of every pool: one per burst, then `stars` (the fireworks'
 * second emission) and `trail`. `moving` is 1 while a particle lives or a
 * pointer emitter is still armed; `wake` what rmgui_showcase_advance(0)
 * reports; `seed` the generator's seed (rmgui_showcase_seed plus the Seed
 * button's presses). `refused` counts every particle a full pool refused
 * since the page was entered; `out` the live particles whose position lies
 * outside the page body; `box` the inclusive bounds of every live position;
 * `digest` the FNV-1a of every slot's fields over every pool.
 */
const char *rmgui_showcase_effects_line(void);
/*
 * BACKDROPS / SCENES's state as the last frame painted it, one line; ""
 * while the SCENES topic is not entered:
 *   `clock=<ms> moving=<0|1> wake=<ms> drift=<on|off> drift_ms=<ms>
 *    parallax=far:<x>,<y>,near:<x>,<y> glow=<x>,<y>|off
 *    stop0=#rrggbb surface=#rrggbb cache=<w>x<h> heap=<bytes>`.
 * `moving` is 1 while drift is on or a parallax spring is off its target;
 * `wake` what rmgui_showcase_advance(0) reports; `drift_ms` the drift clock
 * the scrolling offsets derive from. `parallax` gives the star tiles'
 * offsets, `glow` the scene's pointer glow centre, `stop0` the base
 * palette's entry 0 and `surface` the style's surface colour. `cache` is the
 * scene cache's size (0x0 before the scene first paints) and `heap` the
 * bytes of every pixel block the page holds (tiles, scene cache and canvas
 * caches).
 */
const char *rmgui_showcase_backdrops_line(void);
/*
 * The entered pattern topic's state as the last frame painted it, one line;
 * "" outside BACKDROPS / TEXTURES, EFFECTS / RELIEF and BUTTON / RELIEF:
 *   `topic=<TEXTURES|RELIEF|RELIEF_BUTTON> cell=<px> grout=<px> colors=<name>
 *    tile=<w>x<h> period=<px>
 *    tile00=#rrggbbaa light=<N..NW> relief=<RAISED|RECESSED> depth=<px>
 *    panel=<w>x<h> stage=#rrggbb probe=#rrggbb digest=<fnv8>
 *    renders=tile:<n>,panel:<n>,shapes:<n>,hatch:<n>,masks:<n>
 *    plate=n:#rrggbb,e:#,s:#,w:#,in:#,face:# moving=0 wake=<ms> heap=<bytes>`.
 * `cell` and `grout` are the device px the zellige tile was rendered with,
 * `tile` its size and `tile00` its premultiplied top-left pixel (a star
 * centre). `stage` is the panel pixel at two tiles in from the panel's inset
 * corner (a star centre, over the gradient for a translucent set); `probe`
 * is at logical (13,7) from that inset corner, independent of the cell size.
 * `digest` is the FNV-1a of the whole panel stage. `renders` counts how many
 * times each cache was rendered since the page was entered. `plate` gives
 * the sheet pixels at the middle of the chosen-relief button plate's four
 * edges, two device rows in from its top edge, and on its face left of the
 * label; `depth` is the emboss depth in device px. `wake` is what
 * rmgui_showcase_advance(0) reports.
 */
const char *rmgui_showcase_patterns_line(void);
/*
 * EFFECTS / TARGET's state as the last frame painted it, one line; ""
 * while the TARGET topic is not entered:
 *   `clock=<ms> armed=<0|1> cursor=<0|1> hover=<row>|- bans=<row>,...|none
 *    last=<none|ban|refused|reset|cancel>:<row> shake=<px> shaking=<0|1>
 *    rock=<turns_q16> rocking=<0|1> refusing=<0|1>
 *    shatter=row:<row>,ms:<ms>,pieces:<n>|none glitter=<n> moving=<0|1>
 *    wake=<ms> seed=<n> digest=<fnv8>`.
 * Rows count from 0 in the Users window. `armed` is 1 while targeting holds
 * the modal overlay and `cursor` what rmgui_showcase_cursor_hidden says;
 * `hover` the row under the crosshair or the pointer; `bans` every banned
 * row; `last` the last targeting outcome and its row (-1 for none).
 * `shake` is the Users window's shake offset in device px and `rock` its
 * rotation; `shaking`, `rocking` and `refusing` whether the shake, the rock
 * and a refused row's shake still move. `shatter` is the last ban's row, the
 * ms the shatter has run (it stops at the shatter's length) and the pieces
 * still falling; `glitter` the live glitter
 * particles; `moving` 1 while anything above moves; `wake` what
 * rmgui_showcase_advance(0) reports; `digest` the FNV-1a of every kept ban
 * (flag, impact, crack seed) and the seed.
 */
const char *rmgui_showcase_target_line(void);
/*
 * The CHARTS page's dashboard as the last events and ticks left it, ""
 * off the page:
 *   `clock=<ms> tick=<n> samples=<n> spark=<n> moving=<0|1> hit=<idx|-1>
 *    hit_at=<x>,<y> tv=<ms>,<value> frame=<idx|-1> candle=<first_t>
 *    heat=<v0>..<v1> up_rgb=<r>/<g>/<b> down_rgb=<r>/<g>/<b>
 *    up_at=<x>,<y> down_at=<x>,<y> wake=<ms>`.
 * `tick` the ticks since entry and `samples`/`spark` the held samples of
 * the plot's sine and of the sparkline's walk; `moving` 1 while the Run
 * toggle runs the dashboard (the tick and the wake are 0 while it rests).
 * `hit` is the plot sample under the pointer with its mapped
 * pixel `hit_at` and its time and value `tv` (-1/- when the pointer is
 * elsewhere); `frame` the flame frame under the pointer. `candle` the
 * oldest visible candle's time, one candle per tick. `heat` the strip's
 * ramp bounds; `up_rgb`/`down_rgb` the resolved candle colours and
 * `up_at`/`down_at` the body-centre pixels of the newest candle painted in
 * each. `wake` what rmgui_showcase_advance(0) reports.
 */
const char *rmgui_showcase_charts_line(void);
/*
 * 1 while the live topic paints its own pointer (EFFECTS / TARGET's
 * crosshair while targeting is armed): the host hides the system cursor
 * over the sheet until it reads 0 again. Hosts poll it after each frame.
 */
int rmgui_showcase_cursor_hidden(void);
/*
 * The WINDOW and Desktop Environment pages' shared desktop as the last frame arranged
 * it: count lines, 0 off those pages or while its declaration is refused
 * ("" for an index outside [0, rmgui_showcase_desktop_count())).
 * WINDOW declares notes/mail/clock/welcome/card; Desktop Environment declares
 * volume/bell/bug/gear. Both use the CLI's DESK receipt prefix.
 * Line 0 is the desktop:
 *   `desktop=x,y,w,h area=x,y,w,h taskbar=x,y,w,h start=x,y,w,h
 *    z=<name>,...|- active=<name>|- drag=<name>:<PART>|-`,
 * `area` the part above the taskbar every window is kept inside, `start`
 * the full legacy start-globe bounds (diameter floor(1.5 * taskbar.h) on Desktop
 * Environment, bottom-aligned, including its protrusion); Vista's shell-hit-1
 * instead reports its bottom-aligned round(10 * taskbar.h / 9) socket. `z` is the
 * open windows in paint order (back to front), `active` the frontmost open
 * one and `drag` the window a held rmgui_window_frame_drag moves or resizes
 * with its part.
 * Desktop Environment also publishes `tray=x,y,w,h clock=x,y,w,h`: the tray reserves
 * four bar-height squares at 48/56/64 logical px, scaled once at 100..400%;
 * its slots and far-right clock remain contained at a 720x520 logical sheet.
 * Line 1 + i is declared window i:
 *   `window=<name> state=<open|minimized|closed> frame=x,y,w,h
 *    title=x,y,w,h label=x,y,w,h close=x,y,w,h minimize=x,y,w,h
 *    task=x,y,w,h scale=<q16> turn=<q16> shadow=<0-255>`,
 * its arranged frame, drag handle, title label, controls and taskbar cell;
 * A closed window's rects and a removed control's are 0,0,0,0.
 * Desktop Environment adds `tray=x,y,w,h` for each persistent icon slot, even when closed. `scale`,
 * `turn` and `shadow` are its paint-only lift under a title drag: the
 * layer scale, the lean in Q16 turns and the lift shadow's alpha (65536,
 * 0 and 0 at rest).
 */
int rmgui_showcase_desktop_count(void);
const char *rmgui_showcase_desktop_line(int index);
/*
 * The DOCKING page's dock model as the last frame arranged it: count lines,
 * 0 off the page. Line 0 is the canvas, the model counters and the drag in
 * flight (drag=tab:<panel> for one panel, block:<panel> for its whole
 * group; prect is the painted drop marker). One line per panel follows (a
 * closed panel's is present=0, its rects zero, aspect=-): its membership;
 * frame, the exact floating frame; header, its group's sole header (the
 * model strip); title, a lone panel's WINDOW title, else zero; tab, its TAB
 * face in a group of several, else zero; content, the model's allocation
 * below the header before chrome; client, the chrome's content box clipped
 * to the canvas; fit, the viewport its content paints and takes input in,
 * the client fitted to aspect=<w>:<h> (- when unlocked, fit == client); and
 * for the visible panel the content's own fixture record.
 */
int rmgui_showcase_dock_count(void);
const char *rmgui_showcase_dock_line(int index);
/* BUTTON / SHAPES's four BUTTON counters and row-major 8 x 6 kernel hit
 * verdicts, with mask and published-node predicates for comparison; 0 lines
 * while the topic is not entered. An invalid index returns an empty string. */
int rmgui_showcase_shapes_count(void);
const char *rmgui_showcase_shapes_line(int index);
/*
 * The values the live elements emitted, newest first. The vocabulary
 * is the authored surface's: activate, change, submit, context.
 */
int rmgui_showcase_emit_count(void);
const char *rmgui_showcase_emit_line(int index);
/*
 * The status band's input line: the kind, key and modifiers of the last
 * event an element received, which element, and what it reported
 * ("event=- ..." before the first).
 */
const char *rmgui_showcase_input_line(void);
/*
 * The Settings window: open, minimized, frame, minimum, the open tab's rows,
 * its scroll offset and maximum, the rows wholly inside the viewport
 * (`shown=FIRST-LAST`, `-` for none) and the row holding the focus
 * (`focus-row`, -1 for none), and whether the focus is in the window.
 */
const char *rmgui_showcase_settings_line(void);
/*
 * The exhibit record: one line per public identifier the page has shown
 * since rmgui_showcase_init, in first-shown order, naming every page (or BOOT,
 * before the first frame) that showed it. rmgui_showcase_exhibit_line returns
 * "" for an index outside [0, rmgui_showcase_exhibit_count()).
 * rmgui_showcase_exhibit_dropped counts the identifiers shown since then that
 * the full record could not hold: any other value than 0 means the record
 * is incomplete.
 */
int rmgui_showcase_exhibit_count(void);
const char *rmgui_showcase_exhibit_line(int index);
int rmgui_showcase_exhibit_dropped(void);

/*
 * The style-variable playground. One control row per schema-3 field in the
 * selected group: shared tokens, one live page class, the WINDOW page's
 * DESKTOP section, or INTERFACE (scheme, fonts and import). The schema table
 * determines the rows; none is silently omitted.
 */
typedef enum {
    RMGUI_VAR_INT,
    RMGUI_VAR_COLOR,
    RMGUI_VAR_TEXT_STYLE,
    RMGUI_VAR_SPRING
} rmgui_var_kind_t;

typedef struct {
    /* "button.background", "spacing.md": schema-3 section and field. */
    char label[RMGUI_SHOWCASE_LABEL_CAP];
    /* The field name shown beside the control; the group names its section. */
    char field[RMGUI_SHOWCASE_LABEL_CAP];
    rmgui_var_kind_t kind;
    int minimum, maximum;     /* the range rmgui_style_validate enforces */
    int value;                /* INT, TEXT_STYLE and SPRING rows */
    unsigned char rgba[4];    /* COLOR rows */
    rmgui_rect_t rect;           /* the arranged row: both cells together */
    rmgui_rect_t label_rect;     /* the arranged label cell */
    rmgui_rect_t controls_rect;  /* the arranged controls cell */
    int section;                 /* the titled section listing the row */
    /*
     * The kernel's verdict on that label: a name must never
     * truncate, so the label node is intrinsic and single-line, and this is
     * the published `text_truncated` of it. A gate asserts 0 on every row of
     * every group at every sheet size; putting a fixed width back on the
     * label turns it to 1 on the longest window_frame names.
     */
    int truncated;
    /* The value readout, which is also a text entry when it is focused. */
    rmgui_rect_t value_rect;
    /* Draggable tracks: four channels for a colour, one for a metric, none
     * for a text style (whose control cycles the three declared names). */
    rmgui_rect_t track[RMGUI_SHOWCASE_MAX_CHANNELS];
    int track_count;
    /*
     * Whether editing this row moves a pixel of this sheet. It is PROBED,
     * never listed: the surface perturbs the field in a copy of the installed
     * declaration and asks whether any class it paints resolves differently
     * (rmgui_style_resolve) or whether its own chrome colours changed. A row
     * that moves nothing is declaration-only — the export still carries it,
     * and the inspector marks it with a leading `*` instead of pretending the
     * control does something. `consumer` names who reads it instead, and is
     * "" for a live row.
     */
    int live;
    const char *consumer;
    /* 0 for a dependent row while the row controlling it is 0: its controls
     * are DISABLED and take neither pointer nor focus. */
    int enabled;
} rmgui_variable_t;

int rmgui_showcase_group_count(void);
const char *rmgui_showcase_group_label(int group);
int rmgui_showcase_group(void);
int rmgui_showcase_select_group(int group);
/* Schema rows of the selected group; every one is a control row. */
int rmgui_showcase_group_field_count(void);
int rmgui_showcase_variable_count(void);
int rmgui_showcase_variable(int index, rmgui_variable_t *out);
const char *rmgui_showcase_variable_line(int index);
/* The titled sections of the open Settings tab, in list order. */
int rmgui_showcase_section_count(void);
/*
 * One section: its title, the rows it lists (`rows=FIRST-LAST`, `-` for
 * none), its arranged rect, and the title and content boxes
 * rmgui_section_arrange gives that rect. "" for an index out of range.
 */
const char *rmgui_showcase_section_line(int index);
/*
 * Set one channel of one visible control: the scripted equivalent of
 * dragging its track, and the same code path (copy the host's snapshot,
 * write the field, validate with rmgui_style_validate, keep). Returns -1
 * when validation refused the candidate, in which case the previous
 * generation stays installed and rmgui_showcase_diagnostic() says why.
 */
int rmgui_showcase_variable_set(int index, int channel, int value);
/* Restore the loaded declaration and palette, removing all skin declarations
 * and selecting skin none. Unreferenced built-in sheets are released. */
int rmgui_showcase_reset(void);
/*
 * Recolour the whole sheet with the built-in colour scheme spelled `name`
 * (rmgui_style_scheme_name): every colour of the installed declaration and
 * of the one RESET restores, as the Settings window's Colour scheme
 * dropdown does. Metrics and edit count are untouched. Returns -1 with
 * rmgui_showcase_diagnostic() set for an unknown name (nothing changes).
 */
int rmgui_showcase_select_scheme(const char *name);
/*
 * Number of built-in showcase skin choices, including none at index zero;
 * name returns the lowercase CLI token, or NULL for an invalid index.
 */
int rmgui_showcase_skin_count(void);
const char *rmgui_showcase_skin_name(int index);
/*
 * Apply the named skin globally without changing the palette, edited colours,
 * text colours, metrics or edit count. none removes all skin declarations.
 * Sheets are generated on demand and retained while referenced by the
 * installed skin declarations; an ordinary switch retires the old sheet.
 * Returns -1 with a diagnostic for an unknown name or allocation/bind failure;
 * the installed declaration and selection remain unchanged on failure.
 */
int rmgui_showcase_select_skin(const char *name);
/*
 * The STYLE receipt body: `scheme=<name>` last applied (default at boot)
 * and `modified=1` once any colour of the installed declaration differs
 * from that scheme's (a colour edit, or a loaded declaration), else 0.
 * Non-none host skin selections append `skin=<name>`; omission means none.
 */
const char *rmgui_showcase_style_line(void);
/*
 * The name of generic font class `font_class` (mono, sans-serif, serif, in
 * that order from 0); NULL past the last.
 */
const char *rmgui_showcase_font_class_name(int font_class);
/*
 * The kebab name of font `font` of the showcase's font table (noto-sans,
 * noto-serif, noto-sans-mono, in that order from 0); NULL past the last.
 */
const char *rmgui_showcase_font_name(int font);
/*
 * Set the interface, every sheet surface's measure and paint, in the font
 * assigned to the class spelled `font_class` (rmgui_showcase_font_class_name;
 * sans-serif at boot), as the Settings window's Interface font dropdown
 * does. Returns -1 with rmgui_showcase_diagnostic() set for an unknown name
 * (nothing changes) or a font that cannot be installed (the previous one
 * stays).
 */
int rmgui_showcase_select_interface_font(const char *font_class);
/*
 * Assign the font spelled `font` (rmgui_showcase_font_name) to the class
 * spelled `font_class`, as the Settings window's Sans-serif, Serif and Mono
 * font dropdowns do. Any font may take any class; at boot each font takes
 * its own. Page content set in a class follows it, and the interface does
 * when it is set in that class. Returns -1 with rmgui_showcase_diagnostic()
 * set for an unknown name (nothing changes) or a font that cannot be
 * installed (the previous assignment stays).
 */
int rmgui_showcase_assign_font(const char *font_class, const char *font);
/*
 * The FONT receipt body: `interface=<class> sans-serif=<font> serif=<font>
 * mono=<font>`, the interface class and each class's font by name.
 */
const char *rmgui_showcase_font_line(void);
/*
 * The FONT receipt body of class `font_class`: `class=<class> font=<font>
 * regular=<file> bold=<file> italic=<file> fallback=<variants>`, the file
 * each variant resolved to (a font without a bold or italic file resolves it
 * to its regular one) and the comma-separated variants that fell back, or
 * `none`. NULL past the last class.
 */
const char *rmgui_showcase_font_class_line(int font_class);
/*
 * Load a declaration from schema-2 or schema-3 KDL bytes: decode with the real
 * asset-aware decoder against the active palette, install it (its role
 * references and skin declarations with it), and make it the declaration
 * RESET restores without skins. This is the inverse of the export.
 * Built-in sheet names generate and bind their neutral artwork on demand;
 * other skins bind only while their owner registers their sheets.
 * Skins remain declared when a sheet cannot be bound. Returns -1 with
 * rmgui_showcase_diagnostic() set when the bytes are not a valid declaration;
 * the previous generation, references and skins stay installed.
 */
int rmgui_showcase_install_text(const char *text, size_t length);
/*
 * Install a palette document (schema-3 `palette` KDL) as the palette every
 * role reference resolves against: the installed declaration's palette-bound
 * root colours are re-evaluated against it, literal colours and class rows
 * are untouched, and RESET keeps its own references. Returns -1 with
 * rmgui_showcase_diagnostic() set when the bytes are not a valid palette or
 * the re-evaluated declaration is refused; nothing changes.
 */
int rmgui_showcase_install_palette_text(const char *text, size_t length);
/* Paste into the focused text control unless the bytes decode as a complete
 * style declaration. Without a focused text control, a rejected declaration
 * reports its diagnostic like install_text. Returns -1 on install refusal. */
int rmgui_showcase_paste_text(const char *text, size_t length);
/* The last install refusal or round-trip failure; "" when nothing failed. */
const char *rmgui_showcase_diagnostic(void);
int rmgui_showcase_edit_count(void);

/*
 * Export: encode the installed declaration as schema-3 KDL (with its role
 * references and skin declarations through the asset encoder when either is
 * in force) and require decode(encode(s)) == s, references and skin
 * declarations included, before publishing the bytes. Returns 0 when the
 * round trip held. The serial lets a presentation host notice a new export
 * without polling the text.
 */
int rmgui_showcase_export(void);
int rmgui_showcase_export_ok(void);
int rmgui_showcase_export_serial(void);
/* Increments once per activation of the Settings INTERFACE import button.
 * The host uses the change to request a file; this function performs no I/O. */
unsigned rmgui_showcase_import_serial(void);
/* Declare the active renderer (0 cpu, 1 gpu) and offer switching in Settings.
 * Call after init. Returns 0, or -1 before init or for another value.
 * This host configuration is not style data and does not issue a request. */
int rmgui_showcase_offer_renderer(int renderer);
/* The requested renderer: 0 cpu, 1 gpu; initially cpu until the host declares it. */
int rmgui_showcase_renderer(void);
/* Increments once per changed renderer choice; host declarations do not bump it. */
unsigned rmgui_showcase_renderer_serial(void);
const char *rmgui_showcase_export_text(void);
const char *rmgui_showcase_export_filename(void);
const char *rmgui_showcase_export_line(void);
/*
 * The PALETTE receipt body: `active=<0|1> refs=<n> skins=<n> bound=<0|1>`,
 * whether a palette document replaced the builtin mapping, how many of the
 * eleven root colours are bound to a palette slot or role, how many skin
 * declarations the installed document holds and whether they are bound to
 * sheets.
 */
const char *rmgui_showcase_palette_line(void);
/*
 * The ROLE receipt body of root colour `role` (0 <= role < 11, in
 * rmgui_style_color_role_t order): `<name> kind=<literal|slot|role> slot=<n>
 * rgba=<r>,<g>,<b>,<a>`, its palette binding and its effective colour in the
 * installed declaration. NULL past the last role.
 */
const char *rmgui_showcase_role_line(int role);
const char *rmgui_showcase_playground_line(void);

/*
 * Interaction hotspots of the live page: the bank tabs, the page tabs of the
 * live page's bank and the strip steps, the
 * Settings button, the live element, the DISABLED toggle, the per-page extras
 * (a dropdown option, a list row, a radio of the group, a tab of the strip, a
 * window control), the named targets of an exhibit page, and the Settings
 * window's controls, each with its arranged rect and centre. An interaction
 * driver (the CLI host's named targets, a browser test's mouse) reads WHERE
 * to click out of the surface instead of hardcoding geometry that the kernel
 * owns.
 *
 * The receipt is the whole interaction surface or it is a lie, so a page that
 * arranges more hotspots than the cap REFUSES THE FRAME with a diagnostic
 * naming the count instead of publishing a truncated list. The cap is
 * overridable so a gate can compile a host that cannot fit its own page and
 * assert the refusal.
 */
#ifndef RMGUI_SHOWCASE_MAX_HOTSPOTS
#define RMGUI_SHOWCASE_MAX_HOTSPOTS \
    (RMGUI_SHOWCASE_PAGE_COUNT + 64 + RMGUI_SHOWCASE_MAX_VARIABLES)
#endif
int rmgui_showcase_hotspot_count(void);
const char *rmgui_showcase_hotspot_line(int index);

/* Input. Coordinates are sheet pixels; the host owns state selection. */
void rmgui_showcase_pointer_move(int x, int y);
/*
 * rmgui_showcase_pointer_move, then whether the next rmgui_showcase_frame
 * can paint anything other than a frame taken just before the move would:
 * 0 when it would paint the same bytes (the move is quiet; a host whose
 * sheet is current may skip that frame), 1 when it may differ. A move is
 * quiet only when no button, pan or Settings window is involved, it stays
 * on the element it was over and leaves that element's state unchanged,
 * and no painter of the live page reads the pointer at either end.
 */
int rmgui_showcase_pointer_move_repaints(int x, int y);
/* The primary button at sheet pixel (x, y): 1 pressed, 0 released. */
void rmgui_showcase_pointer_button(int x, int y, int down);
/*
 * The middle button at sheet pixel (x, y): 1 pressed, 0 released. A press
 * grabs the scrollable nearest the frontmost node under the point (a kernel
 * SCROLL viewport, or a pane a page paints itself) that has room to scroll,
 * unless the primary button is down; the release lets it go, as does
 * rmgui_showcase_pointer_leave. While it is held, every
 * rmgui_showcase_pointer_move drags the content with the pointer: each
 * enabled axis' offset is its offset at the press minus the pointer's
 * travel since, clamped to [0, max], and the bars follow. Middle presses and
 * the moves they hold reach no element: nothing is pressed, focused,
 * hovered anew or activated.
 */
void rmgui_showcase_pointer_middle(int x, int y, int down);
/*
 * A secondary (context) click at device px (x, y): the live page's context
 * action there, if any. 1 when something consumed it, else 0 (and the host
 * may show nothing). Not a primary press: it neither focuses nor activates.
 */
int rmgui_showcase_context_click(int x, int y);
/*
 * The showcase clipboard: the last text a page copied (NUL-terminated, ""
 * before any copy) and a serial that changes on every copy, so a host
 * forwards each copy to the system clipboard exactly once.
 */
const char *rmgui_showcase_clipboard(void);
unsigned rmgui_showcase_clipboard_serial(void);
/* "serial=<n> bytes=<n> fnv=<8 hex>" over the clipboard's bytes. */
const char *rmgui_showcase_clipboard_line(void);
/*
 * Edit commands a platform host forwards from its own shortcuts (Ctrl+A,
 * Ctrl+C, the system copy event), numbered by position: web/rmgui.js sends
 * these integers.
 */
typedef enum {
    RMGUI_SHOWCASE_COMMAND_SELECT_ALL,
    RMGUI_SHOWCASE_COMMAND_COPY,
    RMGUI_SHOWCASE_COMMAND_COUNT
} rmgui_showcase_command_t;
/*
 * `command` (an rmgui_showcase_command_t) to the live page: 1 when the page
 * acted on it (a copy lands on the showcase clipboard), else 0, also for a
 * value outside the enum. A host keeps its own default for a 0.
 */
int rmgui_showcase_command(int command);
/*
 * The RMGUI_INPUT_MOD_* set held down for the pointer events that follow
 * (shift+click); other bits are dropped. 0 until a host reports one.
 */
void rmgui_showcase_pointer_mods(unsigned mods);
void rmgui_showcase_pointer_leave(void);
/*
 * A two-axis wheel turn in integer detents (positive moves content toward
 * its end) at sheet pixel (x, y), delivered to the element under that point;
 * an open popup sees it first. The retained pointer position is not moved.
 */
void rmgui_showcase_wheel(int x, int y, int notches_x, int notches_y);

/*
 * The keys a platform host forwards, numbered by position: web/rmgui.js
 * sends these integers, so the order is part of the wasm surface. The page
 * translates each into an rmgui_input_t key event. While a text entry holds
 * the focus the motion keys go to it instead of to the page strip, which is
 * why editing and navigation are one vocabulary.
 */
typedef enum {
    RMGUI_SHOWCASE_KEY_TAB,
    RMGUI_SHOWCASE_KEY_SHIFT_TAB, /* TAB with RMGUI_INPUT_MOD_SHIFT added */
    RMGUI_SHOWCASE_KEY_LEFT,
    RMGUI_SHOWCASE_KEY_RIGHT,
    RMGUI_SHOWCASE_KEY_HOME,
    RMGUI_SHOWCASE_KEY_END,
    RMGUI_SHOWCASE_KEY_SPACE,
    RMGUI_SHOWCASE_KEY_ENTER,
    RMGUI_SHOWCASE_KEY_BACKSPACE,
    RMGUI_SHOWCASE_KEY_DELETE,
    RMGUI_SHOWCASE_KEY_ESCAPE,
    RMGUI_SHOWCASE_KEY_UP,
    RMGUI_SHOWCASE_KEY_DOWN,
    RMGUI_SHOWCASE_KEY_PAGE_UP,
    RMGUI_SHOWCASE_KEY_PAGE_DOWN,
    RMGUI_SHOWCASE_KEY_COUNT
} rmgui_showcase_key_t;

/*
 * One key press with `mods`, a set of RMGUI_INPUT_MOD_* bits (other bits are
 * ignored). A `key` outside rmgui_showcase_key_t is ignored.
 */
void rmgui_showcase_key(int key, unsigned mods);
/* A Unicode scalar KEY/CHAR event, never text insertion. SHIFT/CTRL/ALT/META
 * are retained. Invalid scalars and calls before init are ignored. Deliver to
 * the focused element first; an unconsumed Alt chord may reach the live page's
 * exhibit controls even without focus. Settings keeps its own input scope. */
void rmgui_showcase_character(uint32_t codepoint, unsigned mods);
/*
 * Printable input, as UTF-8 bytes: the browser forwards a length-1 `keydown`
 * key and the CLI host `--text STRING`. Goes to whichever entry holds the
 * focus (the live FIELD, or an inspector value being typed); with no focused
 * entry it is dropped, exactly as a page with no caret should.
 */
void rmgui_showcase_text(const char *utf8);

/* Install caller-owned recording storage for subsequent frame/repaint calls.
 * NULL restores CPU painting. Storage and pinned sources stay live until the
 * presenter consumes/discards the stream; each new frame discards its predecessor.
 * Recording failures remain latched in the stream and must be shown by the host.
 * The CPU framebuffer and pixel observers retain the last CPU paint, not GPU
 * readback; the presenter owns the recorded frame's actual output pixels. */
void rmgui_showcase_record_presenter(rmgui_draw_stream_t *stream);
/* The presenter keeps its last output (nonzero) or not; while it does, a
 * frame records only its damage, which the presenter composites over that
 * output. Recording a new stream, or a refusal, clears it. */
void rmgui_showcase_presenter_retained(int retained);
/* 1 when the presenter stream repaints `damage`: it was recorded whole, or
 * for a damage holding it. Otherwise rmgui_showcase_presenter_record_whole()
 * re-records the arranged frame whole. */
int rmgui_showcase_presenter_covers(rmgui_rect_t damage);
void rmgui_showcase_presenter_record_whole(void);

/* Explicit glyph planning walks the arranged full frame without painting.
 * Caller owns bounded stream storage; planning may populate font caches. */
int rmgui_showcase_target_prepare(rmgui_target_t *target);
/* Record the same full composition, seal and replay into the host framebuffer.
 * Failure preserves framebuffer bytes, paint generation and published damage.
 * Success advances paint generation once and publishes whole-frame damage. */
int rmgui_showcase_target_frame(rmgui_target_t *target, void *scratch, size_t capacity);
/* Number of successful CPU paints or explicit record/replay commits. */
uint64_t rmgui_showcase_paint_generation(void);

/* Install a monotonic millisecond report clock. NULL selects performance.now
 * on web builds and disables reporting on other targets. */
void rmgui_showcase_set_clock(double (*now_ms)(void));
/* Copy newline-separated host key=value facts; NULL clears them. Oversized
 * facts refuse subsequent reports with a diagnostic, never truncate. */
void rmgui_showcase_set_host_info(const char *lines);
/* Optional synchronous presenter, called after each report repaint. It must
 * finish submitted GPU work and publish timings; NULL means record-only. */
void rmgui_showcase_set_present_hook(void (*present)(void));
/* Presenter's last prepare/consume milliseconds; negative values mean failure.
 * gpu_ms is GPU elapsed milliseconds, or -1 when unavailable. */
void rmgui_showcase_set_present_timings(double prepare_ms, double consume_ms, double gpu_ms);
/* Sweep every page and return bounded plain text until the next call. Nonzero
 * copy publishes it once through the showcase clipboard and posts its size.
 * NULL means failure, with a diagnostic and no clipboard change. */
const char *rmgui_showcase_report(int copy);

#endif /* RMGUI_SHOWCASE_H */
