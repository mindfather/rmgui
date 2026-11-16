/*
 * rmgui_showcase_page_target.c — the TARGET topic: an admin
 * panel's "target and ban", built from icons and effects instead of
 * standard widgets. Every part is consumer code over the public surface;
 * the library supplies the shapes, blits, layers, motion and particles.
 * Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Two windows painted with rmgui_window_frame: Tools holds four icon
 * GRAPHIC nodes the page paints with the anti-aliased shapes (the
 * crosshair, two placeholders that do nothing, Reset), and Users is one
 * cell painting its chrome and a column of list rows (rmgui_list_row_t),
 * each a circular avatar blitted from a procedural picture and a name.
 *
 * The crosshair arms targeting: a full-canvas MODAL overlay takes every
 * event (the kernel's hit test scopes to it), the host hides the system
 * cursor (rmgui_showcase_cursor_hidden) and the overlay paints a crosshair
 * at the pointer. The row under it highlights. A click on a row bans that
 * user and ends targeting; a click beside the rows does nothing and keeps
 * targeting armed; a click on the crosshair icon, Escape or a secondary
 * click cancels. Up/Down pick a row and Enter bans it from the keyboard.
 *
 * A ban shakes the Users window (the attention shake, whole px) and rocks
 * it (a sway impulse), composed in one layer transform; the avatar
 * shatters into nine pieces composited through the layer with their own
 * offset, rotation and opacity, and a glitter burst flies from the impact.
 * Under the pieces the after-state is already painted: crack lines from
 * the impact to the avatar's edge and a translucent red fill, which stay.
 * A banned user refuses a second ban (the row's refusal shake; targeting
 * stays armed). Reset lifts every ban. The bans are kept for the
 * showcase's lifetime; leaving the page drops targeting and every effect
 * in flight. Everything that moves is a function of the input, the
 * showcase clock and rmgui_showcase_seed.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_topics.h"

#include <stdio.h>
#include <string.h>

enum { TOOL_CROSSHAIR, TOOL_WARN, TOOL_MUTE, TOOL_RESET, TOOLS };
#define USERS 7

/* Page-local cell ids; a tool's cell is its index. */
enum {
    CELL_TOOLBAR = TOOLS,
    CELL_USERS,
    CELL_READOUT,
    CELL_BODY,
    CELL_TOP, /* last in the body: the pieces and the glitter */
    CELL_SCRIM,
    CELL_TOOLTIP,
    CELL_COUNT,
    CONTAINER_BASE = 64
};

static const char *const TOOL_KINDS[TOOLS] = {"crosshair", "warn", "mute", "reset"};
static const char *const TOOL_TIPS[TOOLS] = {
    "Target: arm the crosshair, then click a user", "Warn (placeholder)",
    "Mute (placeholder)", "Reset: lift every ban"};

static const struct {
    const char *name;
    rmgui_color_t top, bottom, hair, skin, shirt;
} USER[USERS] = {
    {"ada", {70, 110, 190, 255}, {30, 50, 110, 255}, {60, 40, 30, 255}, {236, 196, 160, 255},
     {200, 70, 60, 255}},
    {"grace", {90, 170, 120, 255}, {30, 90, 60, 255}, {30, 30, 36, 255}, {210, 160, 120, 255},
     {60, 80, 170, 255}},
    {"linus", {200, 150, 70, 255}, {120, 70, 30, 255}, {220, 190, 110, 255}, {240, 205, 175, 255},
     {40, 40, 50, 255}},
    {"mallory", {150, 60, 150, 255}, {70, 20, 80, 255}, {200, 50, 40, 255}, {180, 130, 100, 255},
     {30, 140, 140, 255}},
    {"eve", {60, 150, 170, 255}, {20, 70, 90, 255}, {90, 60, 40, 255}, {140, 95, 70, 255},
     {230, 200, 60, 255}},
    {"trent", {170, 170, 180, 255}, {80, 80, 95, 255}, {120, 120, 120, 255}, {225, 185, 150, 255},
     {120, 40, 40, 255}},
    {"oscar", {110, 90, 200, 255}, {40, 30, 110, 255}, {20, 20, 20, 255}, {110, 75, 55, 255},
     {240, 140, 40, 255}}};

/* Geometry, logical px. */
#define ICON_CELL 40
#define ICON_ART 28
#define ICON_GAP 6
#define ICON_PAD 8
#define AVATAR 36
#define ROW_PAD 6
#define NAME_GAP 10
#define ROWS_MIN_W 220
#define READOUT_W 300
#define READOUT_LINES 6
#define READOUT_PAD 6
#define TOOLTIP_PAD 4
#define CURSOR_R 14
/* The procedural pictures are SOURCE_PX square, downscaled once per scale. */
#define SOURCE_PX 96

/* The ban: the rock's full lean in degrees and the impulse, in full leans. */
#define SWAY_MAX_DEG 3
#define KICK_Q16 (RMGUI_MOTION_ONE * 3 / 4)

/* The shatter: a PIECE_GRID x PIECE_GRID cut of the avatar. Speeds are px/s
 * per px of the piece's distance from the impact plus a logical kick,
 * gravity logical px/s^2, spin turns/s in Q16. */
#define PIECE_GRID 3
#define PIECES (PIECE_GRID * PIECE_GRID)
#define SPREAD_PER_PX 7
#define JITTER 40
#define KICK_MIN 70
#define KICK_MAX 190
#define PIECE_GRAVITY 1300
#define SPIN_MAX (2 * RMGUI_MOTION_ONE)
#define DELAY_MAX 90
#define LIFE_MIN 650
#define LIFE_MAX 1050
#define SHATTER_MS (DELAY_MAX + LIFE_MAX)

#define GLITTER_CAP 96
#define GLITTER_COUNT 48

static const rmgui_color_t WHITE = {255, 255, 255, 255};
static const rmgui_color_t RED = {226, 36, 36, 255};
static const rmgui_color_t GREEN = {46, 184, 92, 255};
static const rmgui_color_t BAN_FILL = {214, 28, 28, 118};
static const rmgui_color_t CRACK = {24, 8, 8, 225};

/* A kept ban: the impact in avatar radii (Q16) from the avatar's centre
 * and the seed its crack lines are drawn from, so it repaints the same at
 * every scale. */
typedef struct {
    uint8_t banned;
    int32_t impact_x_q16, impact_y_q16;
    uint32_t crack_seed;
} ban_t;

/* One piece of a shatter, in device px of the scale it was cut at. */
typedef struct {
    int home_x, home_y, w, h;
    int32_t vx, vy;     /* px/s */
    int32_t spin_q16;   /* turns/s */
    uint16_t delay_ms, life_ms;
} piece_t;

typedef enum { LAST_NONE, LAST_BAN, LAST_REFUSED, LAST_RESET, LAST_CANCEL } last_t;
static const char *const LAST_NAMES[] = {"none", "ban", "refused", "reset", "cancel"};

/* Kept while the showcase runs: the bans and how many were made. */
static ban_t bans[USERS];
static unsigned ban_serial;

/* The page: zero while it is not entered. */
static struct {
    int entered;
    int armed;
    /* The row an armed press began on; -1 on none. */
    int scrim_press;
    /* The tool whose tooltip shows; -1 none. */
    int tooltip;
    last_t last;
    int last_row;
    rmgui_button_t tools[TOOLS];
    rmgui_list_row_t list;
    rmgui_style_motion_resolved_t motion;
    uint64_t motion_generation;
    rmgui_element_motion_t shake, refusal;
    rmgui_element_sway_t sway;
    int refused_row;
    /* The Users window's surface, sized to its cell. */
    rmgui_layer_t layer;
    int layer_w, layer_h;
    /* All-zero: the pieces composite without a shadow. */
    rmgui_layer_t pieces_layer;
    int avatar_px;
    rmgui_fb_t avatars[USERS];
    rmgui_fb_t piece_fb[PIECES];
    piece_t pieces[PIECES];
    int effect_row; /* the shatter's row; -1 before the first */
    uint32_t effect_ms;
    rmgui_particle_t glitter[GLITTER_CAP];
    rmgui_motion_rng_t rng;
    size_t nodes[CELL_COUNT];
    int built[CELL_COUNT];
} tg;

/* ------------------------------------------------------------ the values */

static int page_is_live(void)
{
    return g.ready && tg.entered;
}

int rmgui_showcase_cursor_hidden(void)
{
    return page_is_live() && tg.armed;
}

static const rmgui_layout_snapshot_node_t *cell_node(int cell)
{
    if (!tg.built[cell])
        return NULL;
    return rmgui_layout_snapshot_node(&g.kernel, tg.nodes[cell]);
}

static rmgui_rect_t cell_rect(int cell)
{
    const rmgui_layout_snapshot_node_t *node = cell_node(cell);
    rmgui_rect_t none = {0, 0, 0, 0};
    return node != NULL && node->visible ? node->rect : none;
}

/* The page body's visible rect: where the window rocks, pieces fall and
 * glitter flies. */
static rmgui_rect_t body_clip(void)
{
    const rmgui_layout_snapshot_node_t *node = cell_node(CELL_BODY);
    rmgui_rect_t none = {0, 0, 0, 0};
    return node != NULL ? rmgui_rect_intersect(node->rect, node->clip) : none;
}

static rmgui_color_t with_alpha(rmgui_color_t c, uint8_t a)
{
    c.a = a;
    return c;
}

static int is_light(rmgui_color_t c)
{
    return (299 * c.r + 587 * c.g + 114 * c.b) / 1000 >= 128;
}

static rmgui_draw_mode_t ink_mode(void)
{
    return is_light(g.style.colors.background) ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
}

static rmgui_draw_point_t point_q16(int32_t x_q16, int32_t y_q16)
{
    rmgui_draw_point_t p = {x_q16, y_q16};
    return p;
}

/* `px` device px scaled by `num / den`, Q16. */
static int32_t part_q16(int px, int num, int den)
{
    return (int32_t)((int64_t)px * RMGUI_MOTION_ONE * num / den);
}

/* A draw in [lo, hi] from the page's generator. */
static int32_t draw_between(int32_t lo, int32_t hi)
{
    uint32_t span = (uint32_t)(hi - lo) + 1u;
    return lo + (int32_t)(SHOW(rmgui_motion_rng_next)(&tg.rng) % span);
}

static int glitter_live(void)
{
    int n = 0;
    size_t i;
    for (i = 0; i < GLITTER_CAP; ++i)
        n += tg.glitter[i].life_ms != 0;
    return n;
}

/* Milliseconds piece `i` has flown; 0 before its delay. */
static uint32_t piece_age(int i)
{
    uint32_t delay = tg.pieces[i].delay_ms;
    return tg.effect_ms > delay ? tg.effect_ms - delay : 0u;
}

static int piece_visible(int i)
{
    return tg.effect_row >= 0 && piece_age(i) < tg.pieces[i].life_ms;
}

static int pieces_visible(void)
{
    int n = 0;
    int i;
    for (i = 0; i < PIECES; ++i)
        n += piece_visible(i);
    return n;
}

static int target_moving(void)
{
    return SHOW(rmgui_element_motion_is_moving)(&tg.shake) ||
           rmgui_element_motion_is_moving(&tg.refusal) ||
           SHOW(rmgui_element_sway_is_moving)(&tg.sway) ||
           (tg.effect_row >= 0 && tg.effect_ms < SHATTER_MS) || glitter_live() > 0;
}

/* ------------------------------------------------------------- geometry */

static int row_h(void)
{
    return dpx(AVATAR + 2 * ROW_PAD);
}

static int title_w(const char *title)
{
    return rmgui_font_measure(&g.font, title, strlen(title), body_px());
}

/* The Users window arranged at `r` with its controls removed: 0, or -1. */
static int users_window(rmgui_rect_t r, rmgui_window_frame_window_t *w)
{
    rmgui_style_resolved_t rs;
    int tw = title_w("Users");
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        showcase_window_arrange(&rs, r, tw, FRAME_FLAGS_BARE, 0, w) != 0)
        return -1;
    return 0;
}

/* Row `i` of the rows whose column is `content`. */
static rmgui_rect_t row_rect(rmgui_rect_t content, int i)
{
    rmgui_rect_t r = {content.x, content.y + i * row_h(), content.w, row_h()};
    return r;
}

static rmgui_rect_t avatar_rect(rmgui_rect_t row)
{
    int d = dpx(AVATAR);
    rmgui_rect_t r = {row.x + dpx(ROW_PAD), row.y + (row.h - d) / 2, d, d};
    return r;
}

/* The rows as the Users cell is arranged (sheet px, never shaken); 0, or
 * -1 when it is not. */
static int sheet_rows(rmgui_rect_t rows[USERS])
{
    rmgui_window_frame_window_t w;
    rmgui_rect_t r = cell_rect(CELL_USERS);
    int i;
    if (r.w <= 0 || users_window(r, &w) != 0)
        return -1;
    for (i = 0; i < USERS; ++i)
        rows[i] = row_rect(w.content, i);
    return 0;
}

static int row_at(int x, int y)
{
    rmgui_rect_t rows[USERS];
    int i;
    if (sheet_rows(rows) != 0)
        return -1;
    for (i = 0; i < USERS; ++i)
        if (rect_contains(rows[i], x, y))
            return i;
    return -1;
}

/* ------------------------------------------------------------ resources */

/* The procedural picture of user `u` into `src` (SOURCE_PX square). */
static void paint_source(rmgui_fb_t *src, int u)
{
    const int32_t one = RMGUI_MOTION_ONE;
    rmgui_rect_t all = {0, 0, SOURCE_PX, SOURCE_PX};
    rmgui_draw_vgrad_stop_t stops[2] = {{0, USER[u].top}, {SOURCE_PX - 1, USER[u].bottom}};
    rmgui_draw_point_t eye_l = {41 * one, 47 * one}, eye_r = {55 * one, 47 * one};

    rmgui_draw_vgrad(src, all, stops, 2);
    SHOW(rmgui_draw_aa_disc)(src, all, point_q16(48 * one, 118 * one), 44 * one, USER[u].shirt,
                             RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_disc(src, all, point_q16(48 * one, 40 * one), 24 * one, USER[u].hair,
                       RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_disc(src, all, point_q16(48 * one, 47 * one), 20 * one, USER[u].skin,
                       RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_disc(src, all, eye_l, 5 * one / 2, (rmgui_color_t){30, 24, 24, 255},
                       RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_disc(src, all, eye_r, 5 * one / 2, (rmgui_color_t){30, 24, 24, 255},
                       RMGUI_DRAW_MODE_OVER);
}

/* Every avatar at `d` device px: the pictures drawn once at SOURCE_PX and
 * downscaled (rmgui_fb_blit_filtered). 0, or -1 with the diagnostic set. */
static int make_avatars(int d)
{
    rmgui_fb_t src;
    rmgui_rect_t from = {0, 0, SOURCE_PX, SOURCE_PX};
    rmgui_rect_t to = {0, 0, d, d};
    int u;

    memset(&src, 0, sizeof src);
    if (SHOW(rmgui_fb_alloc)(&src, SOURCE_PX, SOURCE_PX) != 0) {
        note_diagnostic("the target page could not allocate its avatar source");
        return -1;
    }
    for (u = 0; u < USERS; ++u) {
        if (SHOW(rmgui_fb_resize)(&tg.avatars[u], d, d) != 0) {
            rmgui_fb_free(&src);
            note_diagnostic("the target page could not allocate its avatars");
            return -1;
        }
        paint_source(&src, u);
        SHOW(rmgui_fb_blit_filtered)(&tg.avatars[u], &src, from, to, to);
    }
    rmgui_fb_free(&src);
    tg.avatar_px = d;
    return 0;
}

/* The Users window's surface holds a w x h window. */
static int size_layer(int w, int h)
{
    if (tg.layer_w == w && tg.layer_h == h)
        return 0;
    SHOW(rmgui_layer_free)(&tg.layer);
    tg.layer_w = tg.layer_h = 0;
    if (SHOW(rmgui_layer_alloc)(&tg.layer, w, h, dpx(16)) != 0) {
        note_diagnostic("the target page could not allocate its window layer");
        return -1;
    }
    tg.layer_w = w;
    tg.layer_h = h;
    return 0;
}

/* The motion record follows the style: the BUTTON class's, the record the
 * built-in declaration authors its attention and refusal shakes in, drives
 * the window's shake and rock and a refused row's shake. */
static int sync_motion(rmgui_style_resolved_t *rs)
{
    if (tg.motion_generation == g.style_generation)
        return 0;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return -1;
    tg.motion = rs->motion;
    tg.motion_generation = g.style_generation;
    return 0;
}

static void leave_target(void)
{
    int i;
    for (i = 0; i < USERS; ++i)
        rmgui_fb_free(&tg.avatars[i]);
    for (i = 0; i < PIECES; ++i)
        SHOW(rmgui_fb_free)(&tg.piece_fb[i]);
    rmgui_layer_free(&tg.layer);
    memset(&tg, 0, sizeof tg);
}

/* Page entry: targeting off, nothing moving, the motion at rest. */
static int enter_target(rmgui_style_resolved_t *rs)
{
    memset(&tg, 0, sizeof tg);
    tg.tooltip = -1;
    tg.scrim_press = -1;
    tg.refused_row = -1;
    tg.effect_row = -1;
    tg.last_row = -1;
    tg.motion_generation = g.style_generation + 1u;
    if (SHOW(rmgui_list_row_init)(&tg.list, USERS, RMGUI_LIST_ROW_NONE) != 0 ||
        sync_motion(rs) != 0)
        return -1;
    SHOW(rmgui_element_motion_init)(&tg.shake, &tg.motion);
    rmgui_element_motion_init(&tg.refusal, &tg.motion);
    SHOW(rmgui_element_sway_init)(&tg.sway, &tg.motion);
    tg.entered = 1;
    return 0;
}

/* ----------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &tg.nodes[cell]) != 0)
        return -1;
    tg.built[cell] = 1;
    return 0;
}

static int add_layer(rmgui_layout_node_t *node, int cell, rmgui_layout_overlay_mode_t mode,
                     uint64_t anchor_id)
{
    rmgui_layout_overlay_t overlay;
    uint32_t handle = 0;

    memset(&overlay, 0, sizeof overlay);
    overlay.anchor_id = anchor_id;
    overlay.mode = mode;
    overlay.placement = RMGUI_LAYOUT_PLACE_BELOW;
    if (SHOW(rmgui_layout_overlay_declare)(&g.kernel, &overlay, &handle) != 0)
        return -1;
    node->overlay = handle;
    return add_cell(node, (int)g.root, cell);
}

/* The chrome around a window's content: left, top, right, bottom. */
static int chrome(const char *title, int pads[4], rmgui_style_resolved_t *rs)
{
    rmgui_window_frame_window_t w;
    rmgui_size_t floor;
    rmgui_rect_t frame;

    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return -1;
    floor = showcase_window_measure(rs, title_w(title), (rmgui_size_t){1, 1},
                                    FRAME_FLAGS_STANDARD);
    frame = (rmgui_rect_t){0, 0, floor.w, floor.h};
    if (showcase_window_arrange(rs, frame, title_w(title), FRAME_FLAGS_STANDARD, 0, &w) != 0)
        return -1;
    pads[0] = w.content.x;
    pads[1] = w.content.y;
    pads[2] = frame.w - (w.content.x + w.content.w);
    pads[3] = frame.h - (w.content.y + w.content.h);
    return 0;
}

static int add_toolbar(int parent, rmgui_layout_node_t *node, rmgui_style_resolved_t *rs)
{
    size_t row_index = 0;
    int pads[4];
    int t;

    if (chrome("Tools", pads, rs) != 0)
        return -1;
    node_init(node, node_id(TAG_TOPIC_TARGET, CELL_TOOLBAR), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node->pad_l = pads[0] + dpx(ICON_PAD);
    node->pad_t = pads[1] + dpx(ICON_PAD);
    node->pad_r = pads[2] + dpx(ICON_PAD);
    node->pad_b = pads[3] + dpx(ICON_PAD);
    node->align = RMGUI_LAYOUT_ALIGN_START;
    if (add_cell(node, parent, CELL_TOOLBAR) != 0)
        return -1;
    node_init(node, node_id(TAG_TOPIC_TARGET, CONTAINER_BASE + 2), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node->gap = dpx(ICON_GAP);
    if (node_append(node, (int)tg.nodes[CELL_TOOLBAR], &row_index) != 0)
        return -1;
    for (t = 0; t < TOOLS; ++t) {
        node_init(node, node_id(TAG_TOPIC_TARGET, (unsigned)t), RMGUI_LAYOUT_NODE_KIND_GRAPHIC);
        node->preferred_w = node->preferred_h = dpx(ICON_CELL);
        node->image_w = node->image_h = dpx(ICON_ART);
        node->image_fit = RMGUI_LAYOUT_IMAGE_FIT_CONTAIN;
        node->focusable = 1;
        if (add_cell(node, (int)row_index, t) != 0)
            return -1;
    }
    return 0;
}

/* The Users window: one cell as large as its chrome around the rows. */
static int add_users(int parent, rmgui_layout_node_t *node, rmgui_style_resolved_t *rs)
{
    rmgui_size_t size;
    int names = 0;
    int u;

    for (u = 0; u < USERS; ++u) {
        int w = title_w(USER[u].name);
        names = w > names ? w : names;
    }
    names += title_w(" banned");
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return -1;
    size.w = dpx(ROW_PAD) + dpx(AVATAR) + dpx(NAME_GAP) + names + dpx(ROW_PAD);
    size.w = size.w > dpx(ROWS_MIN_W) ? size.w : dpx(ROWS_MIN_W);
    size.h = USERS * row_h();
    size = showcase_window_measure(rs, title_w("Users"), size, FRAME_FLAGS_STANDARD);
    node_init(node, node_id(TAG_TOPIC_TARGET, CELL_USERS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node->preferred_w = size.w;
    node->preferred_h = size.h;
    if (size_layer(size.w, size.h) != 0)
        return -1;
    return add_cell(node, parent, CELL_USERS);
}

static int add_scrim(rmgui_layout_node_t *node)
{
    node_init(node, node_id(TAG_TOPIC_TARGET, CELL_SCRIM), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node->align_h = node->align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    node->focusable = 1;
    return add_layer(node, CELL_SCRIM, RMGUI_LAYOUT_OVERLAY_MODE_MODAL, 0u);
}

static int add_tooltip(int tool, rmgui_layout_node_t *node)
{
    node_init(node, node_id(TAG_TOPIC_TARGET, CELL_TOOLTIP), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node->pad_l = node->pad_r = node->pad_t = node->pad_b = dpx(TOOLTIP_PAD);
    if (add_layer(node, CELL_TOOLTIP, RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP,
                  node_id(TAG_TOPIC_TARGET, (unsigned)tool)) != 0)
        return -1;
    return add_label((int)tg.nodes[CELL_TOOLTIP], text_slot(NULL, "%s", TOOL_TIPS[tool]), -1, 0,
                     0, NULL);
}

static int build_target(int parent)
{
    rmgui_layout_node_t node;
    rmgui_style_resolved_t rs;
    size_t row_index = 0;

    if (!tg.entered && enter_target(&rs) != 0)
        return -1;
    if (sync_motion(&rs) != 0 || (tg.avatar_px != dpx(AVATAR) && make_avatars(dpx(AVATAR)) != 0))
        return -1;
    memset(tg.built, 0, sizeof tg.built);
    node_init(&node, node_id(TAG_TOPIC_TARGET, CELL_BODY), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.flex = 1;
    node.min_w = 0;
    node.gap = dpx(ROW_GAP);
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    node.pad_l = node.pad_t = node.pad_r = node.pad_b = dpx(MARGIN);
    if (add_cell(&node, parent, CELL_BODY) != 0 ||
        add_paragraph((int)tg.nodes[CELL_BODY],
                      text_slot(NULL, "%s",
                                "The crosshair arms targeting: a MODAL layer takes every event, "
                                "the system cursor hides and a crosshair follows the pointer. A "
                                "click on a user bans them: the window shakes and rocks, the "
                                "picture shatters, cracks and a red tint stay. A click beside "
                                "the rows does nothing and keeps targeting armed; Esc or a "
                                "right-click cancels. A banned user refuses a second ban; Reset "
                                "lifts every ban."),
                      -1, 1, 0, 0) != 0)
        return -1;
    node_init(&node, node_id(TAG_TOPIC_TARGET, CONTAINER_BASE + 1), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.gap = dpx(MARGIN);
    node.min_w = 0;
    node.align = RMGUI_LAYOUT_ALIGN_START;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&node, (int)tg.nodes[CELL_BODY], &row_index) != 0 ||
        add_toolbar((int)row_index, &node, &rs) != 0 ||
        add_users((int)row_index, &node, &rs) != 0)
        return -1;
    node_init(&node, node_id(TAG_TOPIC_TARGET, CELL_READOUT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = dpx(READOUT_W);
    node.preferred_h = READOUT_LINES * rmgui_font_line_height(body_px()) + 2 * dpx(READOUT_PAD);
    if (add_cell(&node, (int)row_index, CELL_READOUT) != 0)
        return -1;
    node_init(&node, node_id(TAG_TOPIC_TARGET, CELL_TOP), RMGUI_LAYOUT_NODE_KIND_FIXED);
    /* One pixel, so it is published and painted last in the body. */
    node.preferred_w = node.preferred_h = 1;
    if (add_cell(&node, (int)tg.nodes[CELL_BODY], CELL_TOP) != 0)
        return -1;
    if (tg.armed)
        return add_scrim(&node);
    return tg.tooltip >= 0 ? add_tooltip(tg.tooltip, &node) : 0;
}

/* ---------------------------------------------------------------- icons */

static rmgui_draw_point_t at_polar(rmgui_draw_point_t c, int32_t r_q16, int32_t turns_q16)
{
    rmgui_draw_point_t p;
    p.x_q16 = c.x_q16 + (int32_t)((int64_t)r_q16 * SHOW(rmgui_motion_sine)(turns_q16 + 16384) /
                                  RMGUI_MOTION_ONE);
    p.y_q16 = c.y_q16 + (int32_t)((int64_t)r_q16 * rmgui_motion_sine(turns_q16) /
                                  RMGUI_MOTION_ONE);
    return p;
}

/* The scope: a green ring, four green bars each notched where it crosses
 * inside the ring, and a red dot. */
static void icon_crosshair(rmgui_target_t *target, int prepare, rmgui_rect_t a, rmgui_rect_t clip,
                           rmgui_draw_point_t *points)
{
    points[0] = point_q16(a.x * RMGUI_MOTION_ONE + part_q16(a.w, 1, 2),
                          a.y * RMGUI_MOTION_ONE + part_q16(a.h, 1, 2));
    int32_t r = part_q16(a.w, 38, 100);
    int32_t bar = part_q16(a.w, 11, 100);
    int32_t notch = part_q16(a.w, 6, 100);
    int k;

    ((void)SHOW(rmgui_draw_aa_ring), showcase_rmgui_draw_aa_ring)(target, prepare, clip, points[0], r, r - part_q16(a.w, 9, 100), GREEN,
                             RMGUI_DRAW_MODE_OVER);
    for (k = 0; k < 4; ++k) {
        int32_t turn = k * 16384;
        int32_t inner = r * 30 / 100;
        int32_t cut = r * 68 / 100;
        int32_t outer = r * 128 / 100;
        points[1] = at_polar(points[0], inner, turn);
        points[2] = at_polar(points[0], cut - notch, turn);
        ((void)SHOW(rmgui_draw_aa_line), showcase_rmgui_draw_aa_line)(target, prepare, clip, points[1],
                                 points[2], bar, RMGUI_DRAW_CAP_BUTT, GREEN,
                                 RMGUI_DRAW_MODE_OVER);
        points[1] = at_polar(points[0], cut + notch, turn);
        points[2] = at_polar(points[0], outer, turn);
        showcase_rmgui_draw_aa_line(target, prepare, clip, points[1], points[2],
                           bar, RMGUI_DRAW_CAP_BUTT, GREEN, RMGUI_DRAW_MODE_OVER);
    }
    showcase_rmgui_draw_aa_disc(target, prepare, clip, points[0], part_q16(a.w, 12, 100), RED, RMGUI_DRAW_MODE_OVER);
}

static rmgui_draw_point_t in_art(rmgui_rect_t a, int x_pct, int y_pct)
{
    return point_q16(a.x * RMGUI_MOTION_ONE + part_q16(a.w, x_pct, 100),
                     a.y * RMGUI_MOTION_ONE + part_q16(a.h, y_pct, 100));
}

/* A warning triangle with a mark: a placeholder. */
static void icon_warn(rmgui_target_t *target, int prepare, rmgui_rect_t a, rmgui_rect_t clip,
                      rmgui_draw_point_t *points)
{
    rmgui_color_t ink = {40, 28, 8, 255};
    points[0] = in_art(a, 50, 8);
    points[1] = in_art(a, 94, 90);
    points[2] = in_art(a, 6, 90);
    ((void)SHOW(rmgui_draw_aa_polygon), showcase_rmgui_draw_aa_polygon)(target, prepare, clip, points, 3, (rmgui_color_t){240, 180, 40, 255},
                                RMGUI_DRAW_MODE_OVER);
    points[0] = in_art(a, 50, 36);
    points[1] = in_art(a, 50, 62);
    showcase_rmgui_draw_aa_line(target, prepare, clip, points[0], points[1], part_q16(a.w, 10, 100),
                       RMGUI_DRAW_CAP_ROUND, ink, RMGUI_DRAW_MODE_OVER);
    points[0] = in_art(a, 50, 77);
    showcase_rmgui_draw_aa_disc(target, prepare, clip, points[0], part_q16(a.w, 6, 100), ink,
                       RMGUI_DRAW_MODE_OVER);
}

/* A speaker struck through: a placeholder. */
static void icon_mute(rmgui_target_t *target, int prepare, rmgui_rect_t a, rmgui_rect_t clip,
                      rmgui_draw_point_t *points)
{
    rmgui_color_t ink = with_alpha(g.style.colors.text, 255);
    int32_t w = part_q16(a.w, 9, 100);
    points[0] = in_art(a, 8, 36);
    points[1] = in_art(a, 26, 36);
    points[2] = in_art(a, 26, 64);
    points[3] = in_art(a, 8, 64);
    showcase_rmgui_draw_aa_polygon(target, prepare, clip, points, 4, ink, RMGUI_DRAW_MODE_OVER);
    points[0] = in_art(a, 24, 36);
    points[1] = in_art(a, 52, 12);
    points[2] = in_art(a, 52, 88);
    points[3] = in_art(a, 24, 64);
    showcase_rmgui_draw_aa_polygon(target, prepare, clip, points, 4, ink, RMGUI_DRAW_MODE_OVER);
    points[0] = in_art(a, 64, 34);
    points[1] = in_art(a, 92, 66);
    showcase_rmgui_draw_aa_line(target, prepare, clip, points[0], points[1], w, RMGUI_DRAW_CAP_ROUND,
                       RED, RMGUI_DRAW_MODE_OVER);
    points[0] = in_art(a, 92, 34);
    points[1] = in_art(a, 64, 66);
    showcase_rmgui_draw_aa_line(target, prepare, clip, points[0], points[1], w, RMGUI_DRAW_CAP_ROUND,
                       RED, RMGUI_DRAW_MODE_OVER);
}

/* A ring with an arrowhead: lift every ban. */
static void icon_reset(rmgui_target_t *target, int prepare, rmgui_rect_t a, rmgui_rect_t clip,
                       rmgui_draw_point_t *points)
{
    rmgui_color_t ink = with_alpha(g.style.colors.focus, 255);
    points[0] = in_art(a, 50, 54);
    showcase_rmgui_draw_aa_ring(target, prepare, clip, points[0], part_q16(a.w, 36, 100), part_q16(a.w, 26, 100), ink,
                       RMGUI_DRAW_MODE_OVER);
    points[0] = in_art(a, 60, 4);
    points[1] = in_art(a, 88, 20);
    points[2] = in_art(a, 60, 36);
    showcase_rmgui_draw_aa_polygon(target, prepare, clip, points, 3, ink, RMGUI_DRAW_MODE_OVER);
}

static rmgui_style_states_t tool_states(int t)
{
    unsigned states = tg.tools[t].states;
    if (t == TOOL_CROSSHAIR && tg.armed)
        states |= RMGUI_STYLE_STATE_SELECTED;
    return (rmgui_style_states_t)states;
}

static void paint_tool(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int t)
{
    rmgui_style_states_t states = tool_states(t);
    rmgui_rect_t clip = node->clip;
    union {
        rmgui_style_resolved_t style;
        rmgui_draw_point_t points[4];
    } scratch;
    int painted = 0;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, states, &scratch.style) == 0)
        painted = showcase_rmgui_skin_paint(target, prepare, &scratch.style,
                                            RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
                                            states, node->rect, clip,
                                            scratch.style.skin_origin_x,
                                            scratch.style.skin_origin_y);
    if (painted != 1 &&
        (states & (RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED |
                   RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED)) != 0 &&
        resolve(RMGUI_STYLE_CLASS_BUTTON, states, &scratch.style) == 0) {
        if (rect_inside(node->rect, clip))
            showcase_rmgui_draw_fill_rounded(target, prepare, node->rect, dpx(6), scratch.style.background);
        if ((states & RMGUI_STYLE_STATE_FOCUSED) != 0 && rect_inside(node->rect, clip))
            showcase_rmgui_draw_rect(target, prepare, node->rect, with_alpha(g.style.colors.focus, 255));
    }
    switch (t) {
    case TOOL_CROSSHAIR:
        icon_crosshair(target, prepare, node->image_rect, clip, scratch.points);
        break;
    case TOOL_WARN:
        icon_warn(target, prepare, node->image_rect, clip, scratch.points);
        break;
    case TOOL_MUTE:
        icon_mute(target, prepare, node->image_rect, clip, scratch.points);
        break;
    default:
        icon_reset(target, prepare, node->image_rect, clip, scratch.points);
        break;
    }
}

/* -------------------------------------------------------------- windows */

static void paint_chrome(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, const rmgui_window_frame_window_t *w, rmgui_rect_t clip,
                         const char *title)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    if (showcase_rmgui_skin_paint(target, prepare, &rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY,
                         rs.states, w->frame, clip, rs.skin_origin_x,
                         rs.skin_origin_y) != 1)
        showcase_rmgui_fb_fill_rect(target, prepare, rmgui_rect_intersect(w->frame, clip),
                           with_alpha(g.style.colors.background, 255));
    ((void)SHOW(rmgui_window_frame_paint), showcase_rmgui_window_frame_paint)(target, prepare, &g.font, &rs, w, clip, title, NULL);
}

static void paint_toolbar(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t w;
    int tw = title_w("Tools");
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0 ||
        showcase_window_arrange(&rs, node->rect, tw, FRAME_FLAGS_BARE, 0, &w) != 0)
        return;
    paint_chrome(target, prepare, &g.fb, &w, node->clip, "Tools");
}

/* A kept ban over the avatar `av` in `fb`: the red fill, the ring at the
 * impact and the crack lines from it to the avatar's edge. */
static void paint_ban(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t av, rmgui_rect_t clip, const ban_t *ban)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    rmgui_motion_rng_t rng;
    int32_t radius = part_q16(av.w, 1, 2);
    rmgui_draw_point_t c = {av.x * RMGUI_MOTION_ONE + radius, av.y * RMGUI_MOTION_ONE + radius};
    rmgui_draw_point_t impact = {
        c.x_q16 + (int32_t)((int64_t)ban->impact_x_q16 * radius / RMGUI_MOTION_ONE),
        c.y_q16 + (int32_t)((int64_t)ban->impact_y_q16 * radius / RMGUI_MOTION_ONE)};
    int32_t width = dpx_q16(RMGUI_MOTION_ONE * 3 / 2);
    int rays, k;
    uint32_t base;

    showcase_rmgui_draw_aa_disc(target, prepare, clip, c, radius, BAN_FILL, RMGUI_DRAW_MODE_OVER);
    SHOW(rmgui_motion_rng_seed)(&rng, ban->crack_seed);
    rays = 5 + (int)(rmgui_motion_rng_next(&rng) % 3u);
    base = rmgui_motion_rng_next(&rng) % 65536u;
    for (k = 0; k < rays; ++k) {
        int32_t jitter = (int32_t)(rmgui_motion_rng_next(&rng) % 4097u) - 2048;
        int32_t turn = (int32_t)(base + (uint32_t)(k * 65536 / rays)) + jitter;
        rmgui_draw_point_t end = at_polar(c, radius * 96 / 100, turn);
        rmgui_draw_point_t p[4];
        int32_t dx = end.x_q16 - impact.x_q16;
        int32_t dy = end.y_q16 - impact.y_q16;
        int s;
        p[0] = impact;
        p[3] = end;
        for (s = 1; s <= 2; ++s) {
            int32_t bend = (int32_t)(rmgui_motion_rng_next(&rng) % 25u) - 12; /* percent */
            p[s].x_q16 = impact.x_q16 + dx * s / 3 - (int32_t)((int64_t)dy * bend / 100);
            p[s].y_q16 = impact.y_q16 + dy * s / 3 + (int32_t)((int64_t)dx * bend / 100);
        }
        for (s = 0; s < 3; ++s)
            showcase_rmgui_draw_aa_line(target, prepare, clip, p[s], p[s + 1], width, RMGUI_DRAW_CAP_ROUND, CRACK,
                               RMGUI_DRAW_MODE_OVER);
    }
    showcase_rmgui_draw_aa_ring(target, prepare, clip, impact, dpx_q16(RMGUI_MOTION_ONE * 7 / 2),
                       dpx_q16(RMGUI_MOTION_ONE * 2), CRACK, RMGUI_DRAW_MODE_OVER);
}

/* The visual of `m` under tg.motion: only its offset is used here, so the
 * record carries no face. */
static unsigned motion_visual(const rmgui_element_motion_t *m, rmgui_layer_transform_t *t,
                              rmgui_layer_shadow_t *shadow)
{
    rmgui_style_resolved_t rs;
    memset(&rs, 0, sizeof rs);
    rs.motion = tg.motion;
    rs.scale_percent = g.scale_percent;
    return SHOW(rmgui_element_motion_visual)(m, &rs, rmgui_corner_radii_uniform(rs.corner_radius), t, shadow);
}

/* The Users window at `r` of `fb` inside `clip`: chrome, then each row's
 * face, avatar, kept ban and name. */
static void paint_users_window(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip)
{
    rmgui_target_t local_target;
    if (target == NULL) {
        local_target = rmgui_target_cpu(fb);
        target = &local_target;
    }
    (void)fb;

    rmgui_window_frame_window_t w;
    rmgui_rect_t inside;
    int line_h = rmgui_font_line_height(body_px());
    int i;

    if (users_window(r, &w) != 0)
        return;
    paint_chrome(target, prepare, fb, &w, clip, "Users");
    inside = rmgui_rect_intersect(w.content, clip);
    for (i = 0; i < USERS; ++i) {
        rmgui_style_resolved_t rs;
        rmgui_rect_t row = row_rect(w.content, i);
        rmgui_rect_t av;
        const char *name = USER[i].name;
        int x;

        if (i == tg.refused_row) {
            rmgui_layer_transform_t t;
            rmgui_layer_shadow_t shadow;
            (void)motion_visual(&tg.refusal, &t, &shadow);
            row.x += t.offset_x_q16 / RMGUI_MOTION_ONE;
        }
        if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, SHOW(rmgui_list_row_states)(&tg.list, (size_t)i),
                    &rs) != 0)
            continue;
        ((void)SHOW(rmgui_list_row_paint), showcase_rmgui_list_row_paint)(target, prepare, &g.font, &rs, row, inside, NULL);
        if (tg.armed && tg.list.hover == (uint16_t)i)
            showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(row, inside), RED);
        av = avatar_rect(row);
        ((void)SHOW(rmgui_fb_blit_masked), showcase_rmgui_fb_blit_masked)(target, prepare, &tg.avatars[i], (rmgui_rect_t){0, 0, av.w, av.h}, av,
                                   inside, av, av.w / 2, WHITE);
        if (bans[i].banned)
            paint_ban(target, prepare, fb, av, inside, &bans[i]);
        x = av.x + av.w + dpx(NAME_GAP);
        showcase_rmgui_paint_text(target, prepare, &g.font, row, inside, x, row.y + (row.h - line_h) / 2, name,
                         strlen(name), body_px(), rs.text);
        if (bans[i].banned)
            showcase_rmgui_paint_text(target, prepare, &g.font, row, inside, x + title_w(name),
                             row.y + (row.h - line_h) / 2, " banned", 7, body_px(), RED);
    }
}

/* The shake (whole px, rmgui_element_motion_visual) and the rock (the
 * sway's rotation about the window's top centre) in one transform. */
static void users_transform(rmgui_rect_t r, rmgui_layer_transform_t *t)
{
    rmgui_layer_shadow_t shadow;
    (void)motion_visual(&tg.shake, t, &shadow);
    t->rotation_turns_q16 =
        SHOW(rmgui_element_sway_turns_q16)(&tg.sway, SWAY_MAX_DEG * RMGUI_MOTION_ONE);
    t->pivot_x_q16 = 0;
    t->pivot_y_q16 = -(r.h / 2) * RMGUI_MOTION_ONE;
}

static void paint_users(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_layer_transform_t t;
    rmgui_layer_target_t out;

    users_transform(node->rect, &t);
    if (prepare) {
        paint_users_window(target, prepare, &g.fb, node->rect, node->clip);
        return;
    }
    if (target->kind == RMGUI_TARGET_RECORD) {
        if (show_scope_begin(target, node->rect, body_clip(), &t, NULL) != 0)
            return;
        paint_users_window(target, 0, NULL, node->rect, node->clip);
        show_scope_end(target);
        return;
    }
    if (SHOW(rmgui_layer_begin)(&tg.layer, target->destination.cpu, node->rect,
        body_clip(), &t, NULL, &out) != 0) {
        paint_users_window(target, 0, target->destination.cpu, node->rect, node->clip);
        return;
    }
    paint_users_window(NULL, 0, out.fb, out.rect, out.clip);
    SHOW(rmgui_layer_end)(&tg.layer);
}

/* ------------------------------------------------------------- effects */

static void paint_pieces(rmgui_target_t *target, int prepare, rmgui_rect_t clip)
{
    int i;
    for (i = 0; i < PIECES; ++i) {
        const piece_t *p = &tg.pieces[i];
        rmgui_layer_transform_t t = RMGUI_LAYER_IDENTITY;
        int64_t age = piece_age(i);
        int32_t fade;
        if (!piece_visible(i))
            continue;
        fade = SHOW(rmgui_motion_ease)(RMGUI_MOTION_EASE_IN_QUAD, (uint32_t)age, p->life_ms);
        t.offset_x_q16 = (int32_t)((int64_t)p->vx * RMGUI_MOTION_ONE * age / 1000);
        t.offset_y_q16 =
            (int32_t)((int64_t)p->vy * RMGUI_MOTION_ONE * age / 1000 +
                      (int64_t)dpx(PIECE_GRAVITY) * RMGUI_MOTION_ONE * age * age / 2000000);
        t.rotation_turns_q16 = (int32_t)((int64_t)p->spin_q16 * age / 1000);
        t.opacity = (uint8_t)(255 - SHOW(rmgui_motion_mix)(0, 255, fade));
        rmgui_rect_t rect = {p->home_x, p->home_y, p->w, p->h};
        if (prepare)
            continue;
        if (target->kind == RMGUI_TARGET_RECORD) {
            if (show_scope_surface_begin(target, rect, clip, &t, NULL) != 0)
                return;
            showcase_rmgui_fb_blit(target, 0, &tg.piece_fb[i], rect.x, rect.y);
            show_scope_end(target);
        } else
            (void)SHOW(rmgui_layer_composite)(&tg.pieces_layer, target->destination.cpu,
                &tg.piece_fb[i], rect, clip, &t, NULL);
    }
}

static void paint_top(rmgui_target_t *target, int prepare)
{
    rmgui_rect_t clip = body_clip();
    paint_pieces(target, prepare, clip);
    ((void)SHOW(rmgui_particle_paint), showcase_rmgui_particle_paint)(target, prepare, clip, tg.glitter, GLITTER_CAP, ink_mode(),
                               RMGUI_MOTION_EASE_IN_QUAD, 0);
}

/* The software cursor: a red ring and cross over a dark halo, centred on
 * the pointer pixel. */
static void paint_crosshair(rmgui_target_t *target, int prepare, rmgui_rect_t clip)
{
    rmgui_draw_point_t c;
    int32_t r = dpx_q16(CURSOR_R * RMGUI_MOTION_ONE);
    int32_t thin = dpx_q16(RMGUI_MOTION_ONE);
    int32_t ring = dpx_q16(2 * RMGUI_MOTION_ONE);
    rmgui_color_t halo = {0, 0, 0, 150};
    int pass, k;

    if (!g.pointer_inside)
        return;
    c = point_q16(g.pointer_x * RMGUI_MOTION_ONE + RMGUI_MOTION_ONE / 2,
                  g.pointer_y * RMGUI_MOTION_ONE + RMGUI_MOTION_ONE / 2);
    for (pass = 0; pass < 2; ++pass) {
        int32_t grow = pass == 0 ? thin : 0;
        rmgui_color_t ink = pass == 0 ? halo : RED;
        showcase_rmgui_draw_aa_ring(target, prepare, clip, c, r + grow, r - ring - grow, ink, RMGUI_DRAW_MODE_OVER);
        for (k = 0; k < 4; ++k) {
            int32_t turn = k * 16384;
            showcase_rmgui_draw_aa_line(target, prepare, clip, at_polar(c, r * 35 / 100 - grow, turn),
                               at_polar(c, r * 150 / 100 + grow, turn), thin + 2 * grow,
                               RMGUI_DRAW_CAP_BUTT, ink, RMGUI_DRAW_MODE_OVER);
        }
    }
    showcase_rmgui_draw_aa_disc(target, prepare, clip, c, dpx_q16(RMGUI_MOTION_ONE * 3 / 2), RED,
                       RMGUI_DRAW_MODE_OVER);
}

/* -------------------------------------------------------------- readout */

static void readout_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row, const char *text,
                         rmgui_color_t color)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x + dpx(READOUT_PAD),
                     node->rect.y + dpx(READOUT_PAD) + row * rmgui_font_line_height(body_px()),
                     text, strlen(text), body_px(), color);
}

static void ban_names(char *out, size_t cap)
{
    size_t used = 0;
    int u;
    out[0] = '\0';
    for (u = 0; u < USERS && used < cap; ++u) {
        int n;
        if (!bans[u].banned)
            continue;
        n = snprintf(out + used, cap - used, "%s%s", used == 0 ? "" : ", ", USER[u].name);
        if (n < 0)
            return;
        used += (size_t)n;
    }
    if (used == 0)
        (void)snprintf(out, cap, "none");
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_layer_transform_t t;
    rmgui_color_t text = g.style.colors.text;
    char line[96], names[64];

    users_transform(cell_rect(CELL_USERS), &t);
    readout_line(target, prepare, node, 0,
                 tg.armed ? "targeting: armed, click a user" : "targeting: off",
                 tg.armed ? RED : g.style.colors.text_muted);
    (void)snprintf(line, sizeof line, "hover: %s",
                   tg.list.hover < USERS ? USER[tg.list.hover].name : "-");
    readout_line(target, prepare, node, 1, line, text);
    ban_names(names, sizeof names);
    (void)snprintf(line, sizeof line, "banned: %s", names);
    readout_line(target, prepare, node, 2, line, text);
    (void)snprintf(line, sizeof line, "last: %s %s", LAST_NAMES[tg.last],
                   tg.last_row >= 0 ? USER[tg.last_row].name : "");
    readout_line(target, prepare, node, 3, line, text);
    (void)snprintf(line, sizeof line, "shake %d px  rock %ld/65536 turn",
                   t.offset_x_q16 / RMGUI_MOTION_ONE, (long)t.rotation_turns_q16);
    readout_line(target, prepare, node, 4, line, text);
    (void)snprintf(line, sizeof line, "pieces %d/%d  glitter %d  seed %lu", pieces_visible(),
                   PIECES, glitter_live(), (unsigned long)g.seed);
    readout_line(target, prepare, node, 5, line, text);
}

static void paint_target(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!tg.entered || cell < 0 || cell >= CELL_COUNT)
        return;
    if (cell < TOOLS) {
        paint_tool(target, prepare, node, cell);
        return;
    }
    switch (cell) {
    case CELL_TOOLBAR:
        paint_toolbar(target, prepare, node);
        break;
    case CELL_USERS:
        paint_users(target, prepare, node);
        break;
    case CELL_READOUT:
        paint_readout(target, prepare, node);
        break;
    case CELL_TOP:
        paint_top(target, prepare);
        break;
    case CELL_SCRIM:
        paint_crosshair(target, prepare, node->clip);
        break;
    case CELL_TOOLTIP:
        if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                                 RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                 node->rect, node->clip) != 1 &&
            rect_inside(node->rect, node->clip)) {
            showcase_rmgui_draw_fill_rect(target, prepare, node->rect, with_alpha(g.style.colors.background, 255));
            showcase_rmgui_draw_rect(target, prepare, node->rect, with_alpha(g.style.colors.border, 255));
        }
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------------- time */

static unsigned advance_target(uint16_t dt_ms)
{
    rmgui_style_resolved_t rs;
    static const rmgui_particle_physics_t NONE = {0, 0, 0};
    rmgui_particle_physics_t physics = NONE;

    if (!tg.entered)
        return 0;
    if (sync_motion(&rs) != 0)
        return 0;
    (void)SHOW(rmgui_element_motion_step)(&tg.shake, &tg.motion, dt_ms);
    (void)rmgui_element_motion_step(&tg.refusal, &tg.motion, dt_ms);
    (void)SHOW(rmgui_element_sway_step)(&tg.sway, &tg.motion, dt_ms);
    if (tg.effect_row >= 0 && tg.effect_ms < SHATTER_MS)
        tg.effect_ms = tg.effect_ms + dt_ms < SHATTER_MS ? tg.effect_ms + dt_ms : SHATTER_MS;
    physics.gravity_y = dpx(420);
    physics.drag = 300;
    (void)SHOW(rmgui_particle_step)(tg.glitter, GLITTER_CAP, &physics, dt_ms);
    return target_moving() ? 1u : 0u;
}

/* ------------------------------------------------------------ the ban */

static void report(const char *element, rmgui_input_result_kind_t kind, int value)
{
    rmgui_input_result_t r;
    memset(&r, 0, sizeof r);
    r.kind = kind;
    r.value = value;
    r.consumed = 1;
    note_result(element, r);
}

/* The list hears the pointer leave, so no row stays hovered. */
static void forget_hover(void)
{
    rmgui_rect_t rows[USERS];
    rmgui_input_t leave;
    memset(&leave, 0, sizeof leave);
    leave.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
    if (sheet_rows(rows) == 0)
        (void)rmgui_list_row_input(&tg.list, rows, &leave);
}

static void arm(void)
{
    tg.armed = 1;
    tg.tooltip = -1;
    tg.scrim_press = -1;
    g.structure_dirty = 1;
    report("crosshair", RMGUI_INPUT_RESULT_OPEN, 0);
    emit_value("open", "targeting=armed");
}

static void disarm(int cancelled)
{
    tg.armed = 0;
    tg.scrim_press = -1;
    forget_hover();
    g.structure_dirty = 1;
    if (!cancelled)
        return;
    tg.last = LAST_CANCEL;
    tg.last_row = -1;
    report("targeting", RMGUI_INPUT_RESULT_CANCEL, 0);
    emit_value("cancel", "targeting=off");
}

/* Cuts the avatar of `row`, at `av` on the sheet, into the pieces and
 * gives each its flight away from `impact` (device px from the avatar's
 * centre). */
static int cut_pieces(int row, rmgui_rect_t av, int impact_x, int impact_y)
{
    int d = av.w;
    int i;

    for (i = 0; i < PIECES; ++i) {
        int col = i % PIECE_GRID, line = i / PIECE_GRID;
        int x0 = d * col / PIECE_GRID, x1 = d * (col + 1) / PIECE_GRID;
        int y0 = d * line / PIECE_GRID, y1 = d * (line + 1) / PIECE_GRID;
        piece_t *p = &tg.pieces[i];
        rmgui_rect_t whole = {-x0, -y0, d, d};
        int dx = (x0 + x1) / 2 - d / 2 - impact_x;
        int dy = (y0 + y1) / 2 - d / 2 - impact_y;

        if (rmgui_fb_resize(&tg.piece_fb[i], x1 - x0, y1 - y0) != 0) {
            note_diagnostic("the target page could not allocate its pieces");
            return -1;
        }
        /* Over transparent black the blend leaves premultiplied colour,
         * the form rmgui_layer_composite reads. */
        rmgui_fb_blit_masked(&tg.piece_fb[i], &tg.avatars[row], (rmgui_rect_t){0, 0, d, d}, whole,
                             (rmgui_rect_t){0, 0, x1 - x0, y1 - y0}, whole, d / 2, WHITE);
        p->home_x = av.x + x0;
        p->home_y = av.y + y0;
        p->w = x1 - x0;
        p->h = y1 - y0;
        p->vx = dx * SPREAD_PER_PX + dpx(draw_between(-JITTER, JITTER));
        p->vy = dy * SPREAD_PER_PX - dpx(draw_between(KICK_MIN, KICK_MAX));
        p->spin_q16 = draw_between(-SPIN_MAX, SPIN_MAX);
        p->delay_ms = (uint16_t)draw_between(0, DELAY_MAX);
        p->life_ms = (uint16_t)draw_between(LIFE_MIN, LIFE_MAX);
    }
    return 0;
}

static void burst_glitter(int x, int y)
{
    rmgui_particle_emitter_t e;
    memset(&e, 0, sizeof e);
    e.x_q16 = x * RMGUI_MOTION_ONE;
    e.y_q16 = y * RMGUI_MOTION_ONE;
    e.spread_w = e.spread_h = (uint16_t)dpx(10);
    e.angle_turns_q16 = -16384;
    e.angle_spread_q16 = 32768;
    e.speed_min = dpx(60);
    e.speed_max = dpx(280);
    e.life_min_ms = 350;
    e.life_max_ms = 900;
    e.spin_rate_max = 400;
    e.w_min = e.h_min = (uint8_t)dpx(2);
    e.w_max = e.h_max = (uint8_t)dpx(4);
    e.shape = RMGUI_PARTICLE_SHAPE_RECT;
    e.color_count = 4;
    const rmgui_color_t colors[] = {
        {255, 214, 90, 255}, WHITE, with_alpha(g.style.colors.focus, 255), RED};
    e.colors = colors;
    (void)SHOW(rmgui_particle_emit)(tg.glitter, GLITTER_CAP, &e, &tg.rng, GLITTER_COUNT);
}

/* Bans user `row`, hit at sheet (x, y): the kept ban, the shatter, the
 * glitter, the shake and the rock. */
static void ban(int row, int x, int y)
{
    rmgui_rect_t rows[USERS];
    rmgui_rect_t av;
    int r, ix, iy;
    int32_t limit = RMGUI_MOTION_ONE * 35 / 100;
    ban_t *b = &bans[row];

    if (sheet_rows(rows) != 0)
        return;
    av = avatar_rect(rows[row]);
    r = av.w / 2;
    ++ban_serial;
    rmgui_motion_rng_seed(&tg.rng, g.seed ^ (ban_serial * 0x9E3779B9u) ^
                                       ((uint32_t)row * 0x85EBCA6Bu));
    ix = x - (av.x + r);
    iy = y - (av.y + r);
    if (r > 0 && ix * ix + iy * iy < r * r) {
        b->impact_x_q16 = ix * RMGUI_MOTION_ONE / r;
        b->impact_y_q16 = iy * RMGUI_MOTION_ONE / r;
    } else {
        b->impact_x_q16 = draw_between(-limit, limit);
        b->impact_y_q16 = draw_between(-limit, limit);
        ix = (int)((int64_t)b->impact_x_q16 * r / RMGUI_MOTION_ONE);
        iy = (int)((int64_t)b->impact_y_q16 * r / RMGUI_MOTION_ONE);
    }
    b->crack_seed = rmgui_motion_rng_next(&tg.rng);
    b->banned = 1;
    tg.effect_row = row;
    tg.effect_ms = 0;
    if (cut_pieces(row, av, ix, iy) != 0)
        tg.effect_row = -1;
    burst_glitter(av.x + r + ix, av.y + r + iy);
    (void)SHOW(rmgui_element_motion_shake)(&tg.shake, &tg.motion);
    (void)SHOW(rmgui_element_sway_impulse)(&tg.sway, ix < 0 ? KICK_Q16 : -KICK_Q16);
    tg.last = LAST_BAN;
    tg.last_row = row;
    report("ban", RMGUI_INPUT_RESULT_ACTIVATE, row);
    emit_value("ban", "row=%d user=%s", row, USER[row].name);
}

/* A click on row `row` while armed: a ban, or a refusal when the user is
 * banned already (targeting then stays armed). */
static void target_row(int row, int x, int y)
{
    if (bans[row].banned) {
        tg.refused_row = row;
        (void)SHOW(rmgui_element_motion_refuse)(&tg.refusal, &tg.motion,
                                                g.seed ^ (uint32_t)row);
        tg.last = LAST_REFUSED;
        tg.last_row = row;
        report("ban", RMGUI_INPUT_RESULT_REFUSED, row);
        emit_value("refuse", "row=%d user=%s", row, USER[row].name);
        return;
    }
    ban(row, x, y);
    disarm(0);
}

static void reset_bans(void)
{
    memset(bans, 0, sizeof bans);
    memset(tg.glitter, 0, sizeof tg.glitter);
    tg.effect_row = -1;
    tg.effect_ms = 0;
    tg.refused_row = -1;
    rmgui_element_motion_init(&tg.shake, &tg.motion);
    rmgui_element_motion_init(&tg.refusal, &tg.motion);
    rmgui_element_sway_init(&tg.sway, &tg.motion);
    tg.last = LAST_RESET;
    tg.last_row = -1;
    emit_value("reset", "bans=0");
}

/* ---------------------------------------------------------------- input */

static int is_key(const rmgui_input_t *in, rmgui_input_key_t key)
{
    return in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == key;
}

/* The row the keyboard targets: Up/Down move the hover. */
static void step_hover(int by)
{
    int at = tg.list.hover < USERS ? (int)tg.list.hover + by : by > 0 ? 0 : USERS - 1;
    tg.list.hover = (uint16_t)(at < 0 ? 0 : at >= USERS ? USERS - 1 : at);
}

/* Every event while targeting is armed: the modal overlay holds them all. */
static int scrim_event(const rmgui_input_t *in)
{
    rmgui_rect_t rows[USERS];
    int row;

    switch (in->kind) {
    case RMGUI_INPUT_KIND_KEY:
        if (is_key(in, RMGUI_INPUT_KEY_TAB))
            return 0;
        if (is_key(in, RMGUI_INPUT_KEY_ESCAPE))
            disarm(1);
        else if (is_key(in, RMGUI_INPUT_KEY_UP) || is_key(in, RMGUI_INPUT_KEY_DOWN))
            step_hover(is_key(in, RMGUI_INPUT_KEY_UP) ? -1 : 1);
        else if ((is_key(in, RMGUI_INPUT_KEY_ENTER) || is_key(in, RMGUI_INPUT_KEY_SPACE)) &&
                 tg.list.hover < USERS) {
            rmgui_rect_t av;
            row = tg.list.hover;
            if (sheet_rows(rows) != 0)
                return 1;
            av = rows[row];
            target_row(row, av.x + av.w - 1, av.y);
        }
        return 1;
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (sheet_rows(rows) == 0)
            (void)rmgui_list_row_input(&tg.list, rows, in);
        return 1;
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        tg.scrim_press = row_at(in->u.pointer.x, in->u.pointer.y);
        return 1;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        row = row_at(in->u.pointer.x, in->u.pointer.y);
        if (row >= 0 && row == tg.scrim_press)
            target_row(row, in->u.pointer.x, in->u.pointer.y);
        else if (rect_contains(cell_rect(TOOL_CROSSHAIR), in->u.pointer.x, in->u.pointer.y))
            disarm(1);
        tg.scrim_press = -1;
        return 1;
    default:
        return 1;
    }
}

static void tool_action(int t)
{
    switch (t) {
    case TOOL_CROSSHAIR:
        arm();
        break;
    case TOOL_RESET:
        reset_bans();
        break;
    default:
        /* The placeholders do nothing. */
        break;
    }
}

static int tool_event(size_t index, int t, const rmgui_input_t *in)
{
    rmgui_input_result_t r = SHOW(rmgui_button_input)(&tg.tools[t], node_rect(index), in);
    int hovered = (tg.tools[t].states & RMGUI_STYLE_STATE_HOVER) != 0 && !tg.armed;
    note_result(TOOL_KINDS[t], r);
    if (hovered != (tg.tooltip == t)) {
        tg.tooltip = hovered ? t : -1;
        g.structure_dirty = 1;
    }
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE && !tg.armed)
        tool_action(t);
    return r.consumed;
}

static int event_target(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_rect_t rows[USERS];
    rmgui_input_result_t r;

    if (!tg.entered || cell < 0 || cell >= CELL_COUNT)
        return 0;
    if (cell < TOOLS)
        return tool_event(index, cell, in);
    if (cell == CELL_SCRIM)
        return tg.armed ? scrim_event(in) : 1;
    if (cell != CELL_USERS || tg.armed || sheet_rows(rows) != 0)
        return 0;
    r = SHOW(rmgui_list_row_input)(&tg.list, rows, in);
    note_result("users", r);
    return r.consumed;
}

/* A secondary click cancels targeting. */
static int context_target(int x, int y)
{
    (void)x;
    (void)y;
    if (!tg.entered || !tg.armed)
        return 0;
    disarm(1);
    return 1;
}

/* ------------------------------------------------------------- hotspots */

static int push_cell(const char *kind, int cell)
{
    rmgui_rect_t r = cell_rect(cell);
    return r.w > 0 ? push_hotspot(kind, kind, g.page, r) : 0;
}

static int hotspots_target(void)
{
    rmgui_rect_t rows[USERS];
    int i;

    if (!tg.entered)
        return 0;
    for (i = 0; i < TOOLS; ++i)
        if (push_cell(TOOL_KINDS[i], i) != 0)
            return -1;
    if (push_cell("toolbar", CELL_TOOLBAR) != 0 || push_cell("users", CELL_USERS) != 0)
        return -1;
    if (sheet_rows(rows) != 0)
        return 0;
    for (i = 0; i < USERS; ++i)
        if (push_hotspot("ban-row", USER[i].name, g.page, rows[i]) != 0 ||
            push_hotspot("avatar", USER[i].name, g.page, avatar_rect(rows[i])) != 0)
            return -1;
    return 0;
}

/* -------------------------------------------------------------- receipt */

/* FNV-1a of every kept ban and the seed. */
static uint32_t bans_digest(void)
{
    uint32_t hash = 2166136261u;
    int u;
    for (u = 0; u < USERS; ++u) {
        uint32_t v[4] = {bans[u].banned, (uint32_t)bans[u].impact_x_q16,
                         (uint32_t)bans[u].impact_y_q16, bans[u].crack_seed};
        size_t k;
        for (k = 0; k < 4 * sizeof v[0]; ++k) {
            hash ^= (v[k / 4] >> (8 * (k % 4))) & 0xFFu;
            hash *= 16777619u;
        }
    }
    for (u = 0; u < 4; ++u) {
        hash ^= (g.seed >> (8 * u)) & 0xFFu;
        hash *= 16777619u;
    }
    return hash;
}

const char *rmgui_showcase_target_line(void)
{
    rmgui_layer_transform_t t;
    char list[48], shatter[48], hover[8];
    size_t used = 0;
    unsigned wake;
    int u;

    if (!page_is_live()) {
        g.line[0] = '\0';
        return g.line;
    }
    wake = rmgui_showcase_advance(0);
    list[0] = '\0';
    for (u = 0; u < USERS; ++u) {
        int n;
        if (!bans[u].banned)
            continue;
        n = snprintf(list + used, sizeof list - used, "%s%d", used == 0 ? "" : ",", u);
        used += n > 0 ? (size_t)n : 0u;
    }
    if (used == 0)
        (void)snprintf(list, sizeof list, "none");
    if (tg.list.hover < USERS)
        (void)snprintf(hover, sizeof hover, "%u", (unsigned)tg.list.hover);
    else
        (void)snprintf(hover, sizeof hover, "-");
    if (tg.effect_row >= 0)
        (void)snprintf(shatter, sizeof shatter, "row:%d,ms:%lu,pieces:%d", tg.effect_row,
                       (unsigned long)tg.effect_ms, pieces_visible());
    else
        (void)snprintf(shatter, sizeof shatter, "none");
    users_transform(cell_rect(CELL_USERS), &t);
    (void)snprintf(g.line, sizeof g.line,
                   "clock=%lu armed=%d cursor=%d hover=%s bans=%s last=%s:%d shake=%d "
                   "shaking=%d rock=%ld rocking=%d refusing=%d shatter=%s glitter=%d moving=%d "
                   "wake=%u seed=%lu digest=%08lx",
                   (unsigned long)g.clock_ms, tg.armed, rmgui_showcase_cursor_hidden(), hover,
                   list, LAST_NAMES[tg.last], tg.last_row, t.offset_x_q16 / RMGUI_MOTION_ONE,
                   rmgui_element_motion_is_moving(&tg.shake), (long)t.rotation_turns_q16,
                   rmgui_element_sway_is_moving(&tg.sway),
                   rmgui_element_motion_is_moving(&tg.refusal), shatter, glitter_live(),
                   target_moving(), wake, (unsigned long)g.seed, (unsigned long)bans_digest());
    return g.line;
}

/* Targeting, bans and effects while entered; leave drops transient resources. */
const page_hooks_t TARGET_TOPIC = {build_target, paint_target, event_target, hotspots_target,
                                   leave_target, advance_target, context_target, NULL};
