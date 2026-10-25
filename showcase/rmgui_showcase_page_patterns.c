/*
 * Texture and relief topics share bounded storage and persistent choices.
 * Only the entered topic owns pixel blocks and masks; leave frees them.
 * Tiles and stages are premultiplied and keyed by parameters, scale,
 * style and geometry. Every painter respects the arranged node's clip.
 */
#include "rmgui_showcase_topics.h"

#include <stdio.h>
#include <string.h>

/* The parameter groups, each a row of BUTTON cells. */
enum { PG_CELL, PG_GROUT, PG_COLORS, PG_DIRECTION, PG_RELIEF, PG_DEPTH, PG_COUNT };
#define CONTROLS 25
static const unsigned char PG_FIRST[PG_COUNT] = {0, 4, 7, 10, 19, 21};
static const unsigned char PG_COUNTS[PG_COUNT] = {4, 3, 3, 9, 2, 4};
/* The direction group's ninth button turns the light on by one step. */
#define TURN_VALUE 8
#define DIRECTIONS 8

/* Hotspot kinds of the groups. */
static const char *const PG_KIND[PG_COUNT] = {"cell", "grout", "colors", "dir", "relief", "depth"};

/* The exhibit cells: control c is cell c, then the painted cells. */
enum {
    CELL_PANEL = 32,
    CELL_PANEL_READ,
    CELL_SWATCH,     /* + 0..SWATCHES-1 */
    CELL_PLATE = 40, /* + 2 * shape + which (0: chosen relief, 1: opposite) */
    CELL_CARD_ZELLIGE = 46,
    CELL_CARD_SHAPES,
    CELL_CARD_RELIEF,
    CELL_VIEWPORT,
    CELL_COUNT,
    /* Container ids follow the topic's painted cells. */
    CONTAINER_BASE = 64
};
#define SWATCHES 6
#define SHAPED_SWATCHES 4
#define PLATES 6

/* Shapes: the masks the swatches and plates share. */
enum { SHAPE_HEX, SHAPE_STAR, SHAPE_BUTTON, SHAPE_COUNT };

enum { TOPIC_TEXTURES, TOPIC_RELIEF, TOPIC_RELIEF_BUTTON };

/* Chosen values, by button index within the group. */
static const int CELL_SIZES[4] = {16, 24, 32, 48};
static const int GROUT_WIDTHS[3] = {1, 2, 3};
static const int DEPTHS[4] = {1, 2, 3, 4};
static const char *const CELL_LABELS[4] = {"16", "24", "32", "48"};
static const char *const GROUT_LABELS[3] = {"1", "2", "3"};
static const char *const DEPTH_LABELS[4] = {"1", "2", "3", "4"};
static const char *const GROUP_TITLES[PG_COUNT] = {"Cell px", "Grout px", "Colours",
                                                   "Light", "Relief", "Depth px"};

typedef struct {
    const char *name;
    rmgui_pattern_zellige_colors_t colors;
} colour_set_t;

/* Fez and Rose are opaque; Glass is translucent and shows the gradient. */
static const colour_set_t SETS[3] = {
    {"Fez",
     {{244, 236, 216, 255}, {31, 95, 139, 255}, {46, 139, 106, 255}, {201, 162, 39, 255}}},
    {"Rose",
     {{58, 40, 48, 255}, {232, 193, 90, 255}, {192, 80, 77, 255}, {244, 236, 216, 255}}},
    {"Glass",
     {{255, 255, 255, 70}, {30, 110, 230, 150}, {255, 200, 60, 120}, {255, 255, 255, 40}}}};

static const named_t EMBOSS_DIRECTION_NAMES[DIRECTIONS] = {
    NAMED(RMGUI_EMBOSS_LIGHT_N),  NAMED(RMGUI_EMBOSS_LIGHT_NE), NAMED(RMGUI_EMBOSS_LIGHT_E),
    NAMED(RMGUI_EMBOSS_LIGHT_SE), NAMED(RMGUI_EMBOSS_LIGHT_S),  NAMED(RMGUI_EMBOSS_LIGHT_SW),
    NAMED(RMGUI_EMBOSS_LIGHT_W),  NAMED(RMGUI_EMBOSS_LIGHT_NW)};
static const named_t EMBOSS_RELIEF_NAMES[2] = {NAMED(RMGUI_EMBOSS_RAISED),
                                               NAMED(RMGUI_EMBOSS_RECESSED)};
#define DIRECTION_PREFIX (sizeof "RMGUI_EMBOSS_LIGHT_" - 1u)
#define RELIEF_PREFIX (sizeof "RMGUI_EMBOSS_" - 1u)

static const char *const SWATCH_LABELS[SWATCHES] = {"hexagon zellige", "star zellige",
                                                    "hexagon hatch",   "star hatch",
                                                    "hatch 6/1 px",    "hatch 12/4 px"};

static const char ZELLIGE_CAPTION[] =
    "rmgui_pattern_zellige renders one cell from rmgui_pattern_zellige_colors_t. "
    "rmgui_backdrop_tile_shaped repeats it through a rounded mask over the gradient. "
    "Glass is translucent.";
static const char SHAPES_CAPTION[] =
    "rmgui_backdrop_tile_shaped lays the zellige and a hatch through a hexagon "
    "(rmgui_mask_polygon) and a concave star (rmgui_mask_from_alpha). "
    "rmgui_pattern_hatch tiles the plain swatches.";
static const char RELIEF_CAPTION[] =
    "rmgui_draw_emboss lights the edge of a mask that faces the light. Each plate is "
    "the chosen relief, then the opposite.";

/* Geometry, logical px. */
#define CONTROL_H 26
#define CONTROL_MIN_W 34
#define COMPASS_W 46
#define LABEL_W 64
#define CONTROLS_W 330
#define CAPTION_W 340
#define CARD_PAD 6
#define CARD_GAP 8
#define ROW_GAP_PX 4
#define PANEL_MIN_H 150
#define PANEL_INSET 10
#define PANEL_RADIUS 14
#define SWATCH 88
#define SWATCH_LABEL_H 22
#define SWATCH_CELL_W 124
#define PLATE_CELL_W 108
#define PLATE_BUTTON_W 104
#define PLATE_BUTTON_H 40
#define PLATE_RADIUS 8
#define READOUT_LINES 3
#define HATCH_FINE_SPACING 6
#define HATCH_FINE_WIDTH 1
#define HATCH_BOLD_SPACING 12
#define HATCH_BOLD_WIDTH 4

/* Q16 trigonometry of the star and the hexagon. */
#define Q16_ONE 65536
#define SIN60_Q16 56756
#define STAR_INNER_Q16 29491
static const int32_t STAR_UNIT[10][2] = {
    {0, -65536},      {38521, -53019},  {62328, -20252},  {62328, 20252},  {38521, 53019},
    {0, 65536},       {-38521, 53019},  {-62328, 20252},  {-62328, -20252}, {-38521, -53019}};

typedef struct {
    unsigned version;
    int w, h, scale, valid;
} stage_key_t;

/* The pixel blocks, masks and counters the page holds while it is shown. */
static struct {
    int entered;
    int topic;
    int built[CELL_COUNT];
    size_t nodes[CELL_COUNT];
    rmgui_button_t buttons[CONTROLS];
    unsigned serial;

    rmgui_fb_t tile; /* the zellige cell, premultiplied */
    struct {
        int cell_px, grout_px, colors, scale, valid;
    } tile_key;
    unsigned tile_version;
    rmgui_fb_t hatch[2]; /* fine, bold */
    struct {
        uint64_t generation;
        int scale, valid;
    } hatch_key;
    unsigned hatch_version;

    rmgui_mask_t panel_mask;
    rmgui_mask_t shape_mask[SHAPE_COUNT];
    int panel_mask_w, panel_mask_h;
    int masks_scale;
    unsigned mask_version;

    rmgui_fb_t panel_stage;
    stage_key_t panel_key;
    int panel_sample_x, panel_sample_y;
    uint32_t panel_digest;
    rmgui_fb_t shape_stage[SHAPED_SWATCHES];
    stage_key_t shape_key[SHAPED_SWATCHES];
    unsigned shape_mask_version[SHAPED_SWATCHES];

    unsigned renders_tile, renders_panel, renders_shapes, renders_hatch, renders_masks;
} pt;

/* The chosen button of each group. It outlives the page: Cell 24, Grout 2,
 * Fez, light NW, RAISED, depth 2. */
static int selection[PG_COUNT] = {1, 1, 0, 7, 0, 1};

/* ------------------------------------------------------------- values */

static int page_is_live(void)
{
    return g.ready && pt.entered;
}

static uint64_t topic_id(unsigned cell)
{
    unsigned tag = pt.topic == TOPIC_TEXTURES ? TAG_TOPIC_TEXTURES : TAG_TOPIC_RELIEF;
    return node_id(tag, cell + (pt.topic == TOPIC_RELIEF_BUTTON ? 512u : 0u));
}

static int group_of(int control)
{
    int group;
    for (group = PG_COUNT - 1; group > 0; --group)
        if (control >= PG_FIRST[group])
            break;
    return group;
}

static const char *control_label(int control, int record)
{
    int group = group_of(control);
    int value = control - PG_FIRST[group];

    switch (group) {
    case PG_CELL:
        return CELL_LABELS[value];
    case PG_GROUT:
        return GROUT_LABELS[value];
    case PG_COLORS:
        return SETS[value].name;
    case PG_DIRECTION:
        if (value == TURN_VALUE)
            return "Turn";
        return name_tail(record ? named(EMBOSS_DIRECTION_NAMES, DIRECTIONS,
                                        EMBOSS_DIRECTION_NAMES[value].value)
                                : name_of(EMBOSS_DIRECTION_NAMES, DIRECTIONS,
                                          EMBOSS_DIRECTION_NAMES[value].value),
                         DIRECTION_PREFIX);
    case PG_RELIEF:
        return name_tail(record ? named(EMBOSS_RELIEF_NAMES, 2, EMBOSS_RELIEF_NAMES[value].value)
                                : name_of(EMBOSS_RELIEF_NAMES, 2, EMBOSS_RELIEF_NAMES[value].value),
                         RELIEF_PREFIX);
    default:
        return DEPTH_LABELS[value];
    }
}

static rmgui_color_t opaque(rmgui_color_t c)
{
    c.a = 255;
    return c;
}

static rmgui_emboss_direction_t light_direction(void)
{
    return (rmgui_emboss_direction_t)EMBOSS_DIRECTION_NAMES[selection[PG_DIRECTION]].value;
}

/* The relief `which` plates show: 0 is the chosen one, 1 the opposite. */
static rmgui_emboss_relief_t plate_relief(int which)
{
    return (rmgui_emboss_relief_t)EMBOSS_RELIEF_NAMES[(selection[PG_RELIEF] + which) & 1].value;
}

static int emboss_depth_px(void)
{
    return dpx(DEPTHS[selection[PG_DEPTH]]);
}

static int square_px(void)
{
    return dpx(SWATCH);
}

static uint32_t pixel_at(const rmgui_fb_t *fb, int x, int y)
{
    const uint8_t *p;
    if (fb->pixels == NULL || x < 0 || y < 0 || x >= fb->width || y >= fb->height)
        return 0;
    p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static size_t fb_bytes(const rmgui_fb_t *fb)
{
    return (size_t)fb->width * (size_t)fb->height * RMGUI_FB_BYTES_PER_PIXEL;
}

static size_t mask_bytes(const rmgui_mask_t *mask)
{
    return mask->coverage != NULL ? (size_t)mask->width * (size_t)mask->height : 0;
}

static size_t heap_bytes(void)
{
    size_t total = fb_bytes(&pt.tile) + fb_bytes(&pt.hatch[0]) + fb_bytes(&pt.hatch[1]) +
                   fb_bytes(&pt.panel_stage) + mask_bytes(&pt.panel_mask);
    int i;
    for (i = 0; i < SHAPED_SWATCHES; ++i)
        total += fb_bytes(&pt.shape_stage[i]);
    for (i = 0; i < SHAPE_COUNT; ++i)
        total += mask_bytes(&pt.shape_mask[i]);
    return total;
}

/* ------------------------------------------------------------- render */

/* The zellige cell for the chosen cell size, grout and colour set. */
static int sync_tile(void)
{
    int cell_px = dpx(CELL_SIZES[selection[PG_CELL]]);
    int grout_px = dpx(GROUT_WIDTHS[selection[PG_GROUT]]);

    if (grout_px * 4 > cell_px)
        grout_px = cell_px / 4;
    if (grout_px < 1)
        grout_px = 1;
    if (pt.tile_key.valid && pt.tile_key.cell_px == cell_px && pt.tile_key.grout_px == grout_px &&
        pt.tile_key.colors == selection[PG_COLORS] && pt.tile_key.scale == g.scale_percent)
        return pt.tile.pixels != NULL ? 0 : -1;
    pt.tile_key.valid = 0;
    if (rmgui_fb_resize(&pt.tile, cell_px, cell_px) != 0 ||
        SHOW(rmgui_pattern_zellige)(&pt.tile, cell_px, grout_px, &SETS[selection[PG_COLORS]].colors) !=
            0) {
        note_diagnostic("the patterns page could not render its zellige tile");
        return -1;
    }
    pt.tile_key.cell_px = cell_px;
    pt.tile_key.grout_px = grout_px;
    pt.tile_key.colors = selection[PG_COLORS];
    pt.tile_key.scale = g.scale_percent;
    pt.tile_key.valid = 1;
    ++pt.tile_version;
    ++pt.renders_tile;
    return 0;
}

/* The two hatch tiles in the style's accent over its raised surface. */
static int sync_hatch(void)
{
    static const int SPACING[2] = {HATCH_FINE_SPACING, HATCH_BOLD_SPACING};
    static const int WIDTH[2] = {HATCH_FINE_WIDTH, HATCH_BOLD_WIDTH};
    rmgui_color_t line = opaque(g.style.colors.accent);
    rmgui_color_t field = opaque(g.style.colors.raised);
    int i;

    if (pt.hatch_key.valid && pt.hatch_key.generation == g.style_generation &&
        pt.hatch_key.scale == g.scale_percent)
        return pt.hatch[0].pixels != NULL ? 0 : -1;
    pt.hatch_key.valid = 0;
    for (i = 0; i < 2; ++i) {
        int spacing = dpx(SPACING[i]);
        if (rmgui_fb_resize(&pt.hatch[i], spacing, spacing) != 0 ||
            SHOW(rmgui_pattern_hatch)(&pt.hatch[i], spacing, dpx(WIDTH[i]), line, field) != 0) {
            note_diagnostic("the patterns page could not render its hatch tile");
            return -1;
        }
    }
    pt.hatch_key.generation = g.style_generation;
    pt.hatch_key.scale = g.scale_percent;
    pt.hatch_key.valid = 1;
    ++pt.hatch_version;
    ++pt.renders_hatch;
    return 0;
}

static int resize_mask(rmgui_mask_t *mask, int w, int h)
{
    if (mask->coverage != NULL && mask->width == w && mask->height == h)
        return 0;
    SHOW(rmgui_mask_free)(mask);
    return SHOW(rmgui_mask_alloc)(mask, w, h);
}

static rmgui_draw_point_t point_q16(int64_t x, int64_t y)
{
    rmgui_draw_point_t p;
    p.x_q16 = (int32_t)x;
    p.y_q16 = (int32_t)y;
    return p;
}

/* The hexagon, flat sides up and down, a convex polygon of the mask. */
static int make_hexagon(rmgui_mask_t *mask, int side)
{
    int64_t c = (int64_t)side * (Q16_ONE / 2);
    int64_t r = c - dpx(2) * (int64_t)Q16_ONE;
    int64_t dy = r * SIN60_Q16 / Q16_ONE;
    rmgui_draw_point_t pts[6];

    pts[0] = point_q16(c + r, c);
    pts[1] = point_q16(c + r / 2, c + dy);
    pts[2] = point_q16(c - r / 2, c + dy);
    pts[3] = point_q16(c - r, c);
    pts[4] = point_q16(c - r / 2, c - dy);
    pts[5] = point_q16(c + r / 2, c - dy);
    return SHOW(rmgui_mask_polygon)(mask, pts, 6);
}

/* The five-pointed star is concave, so its mask is the alpha of a scratch
 * framebuffer the star is drawn into: ten triangles, centre and two
 * neighbouring vertices, whose coverage ADD sums exactly across the shared
 * edges. */
static int make_star(rmgui_mask_t *mask, int side)
{
    rmgui_fb_t scratch = {0, 0, NULL};
    int64_t c = (int64_t)side * (Q16_ONE / 2);
    int64_t outer = c - dpx(2) * (int64_t)Q16_ONE;
    int64_t inner = outer * STAR_INNER_Q16 / Q16_ONE;
    rmgui_draw_point_t v[10];
    rmgui_rect_t all = {0, 0, side, side};
    int k, result;

    if (rmgui_fb_resize(&scratch, side, side) != 0)
        return -1;
    for (k = 0; k < 10; ++k) {
        int64_t radius = (k & 1) ? inner : outer;
        v[k] = point_q16(c + radius * STAR_UNIT[k][0] / Q16_ONE,
                         c + radius * STAR_UNIT[k][1] / Q16_ONE);
    }
    for (k = 0; k < 10; ++k) {
        rmgui_draw_point_t tri[3];
        tri[0] = point_q16(c, c);
        tri[1] = v[k];
        tri[2] = v[(k + 1) % 10];
        rmgui_draw_aa_polygon(&scratch, all, tri, 3, (rmgui_color_t){255, 255, 255, 255},
                              RMGUI_DRAW_MODE_ADD);
    }
    result = SHOW(rmgui_mask_from_alpha)(mask, &scratch);
    rmgui_fb_free(&scratch);
    return result;
}

/* Allocate only the masks demonstrated by the entered topic. */
static int sync_masks(void)
{
    int side = square_px();
    int button = pt.topic == TOPIC_RELIEF_BUTTON;

    if (pt.masks_scale == g.scale_percent &&
        pt.shape_mask[button ? SHAPE_BUTTON : SHAPE_HEX].coverage != NULL)
        return 0;
    if (button) {
        if (resize_mask(&pt.shape_mask[SHAPE_BUTTON], dpx(PLATE_BUTTON_W),
                        dpx(PLATE_BUTTON_H)) != 0 ||
            SHOW(rmgui_mask_rounded_rect)(&pt.shape_mask[SHAPE_BUTTON], dpx(PLATE_RADIUS)) != 0)
            goto refused;
    } else if (resize_mask(&pt.shape_mask[SHAPE_HEX], side, side) != 0 ||
               resize_mask(&pt.shape_mask[SHAPE_STAR], side, side) != 0 ||
               make_hexagon(&pt.shape_mask[SHAPE_HEX], side) != 0 ||
               make_star(&pt.shape_mask[SHAPE_STAR], side) != 0) {
        goto refused;
    }
    pt.masks_scale = g.scale_percent;
    ++pt.mask_version;
    ++pt.renders_masks;
    return 0;
refused:
    note_diagnostic("the entered topic could not build its shape masks");
    return -1;
}

static uint32_t digest_of(const rmgui_fb_t *fb)
{
    uint32_t h = 2166136261u;
    size_t i, n = fb_bytes(fb);
    for (i = 0; i < n; ++i)
        h = (h ^ fb->pixels[i]) * 16777619u;
    return h;
}

/* The panel's rounded mask, inset from the gradient ground. */
static int sync_panel_mask(int w, int h)
{
    if (pt.panel_mask.coverage != NULL && pt.panel_mask_w == w && pt.panel_mask_h == h)
        return 0;
    if (resize_mask(&pt.panel_mask, w, h) != 0 ||
        rmgui_mask_rounded_rect(&pt.panel_mask, dpx(PANEL_RADIUS)) != 0)
        return -1;
    pt.panel_mask_w = w;
    pt.panel_mask_h = h;
    return 0;
}

/* The panel exhibit at size r: a vertical gradient over every pixel, then
 * the zellige laid through the inset rounded mask over it. */
static int sync_panel(rmgui_rect_t r)
{
    static const rmgui_color_t TOP = {255, 150, 80, 255};
    static const rmgui_color_t MIDDLE = {200, 70, 140, 255};
    static const rmgui_color_t BOTTOM = {40, 60, 170, 255};
    rmgui_draw_vgrad_stop_t stops[3];
    int inset = dpx(PANEL_INSET);
    rmgui_rect_t inner = {inset, inset, r.w - 2 * inset, r.h - 2 * inset};

    if (sync_tile() != 0 || inner.w <= 0 || inner.h <= 0)
        return -1;
    if (pt.panel_key.valid && pt.panel_key.version == pt.tile_version && pt.panel_key.w == r.w &&
        pt.panel_key.h == r.h && pt.panel_key.scale == g.scale_percent)
        return 0;
    pt.panel_key.valid = 0;
    if (sync_panel_mask(inner.w, inner.h) != 0 || rmgui_fb_resize(&pt.panel_stage, r.w, r.h) != 0) {
        note_diagnostic("the patterns page could not prepare its zellige panel");
        return -1;
    }
    stops[0] = (rmgui_draw_vgrad_stop_t){0, TOP};
    stops[1] = (rmgui_draw_vgrad_stop_t){r.h / 2, MIDDLE};
    stops[2] = (rmgui_draw_vgrad_stop_t){r.h - 1, BOTTOM};
    rmgui_draw_vgrad(&pt.panel_stage, (rmgui_rect_t){0, 0, r.w, r.h}, stops, 3);
    SHOW(rmgui_backdrop_tile_shaped)(&pt.panel_stage, inner, &pt.tile, 0, 0, &pt.panel_mask,
                                     RMGUI_DRAW_MODE_OVER);
    pt.panel_sample_x = inset + 2 * pt.tile.width;
    pt.panel_sample_y = inset + 2 * pt.tile.height;
    pt.panel_digest = digest_of(&pt.panel_stage);
    pt.panel_key.version = pt.tile_version;
    pt.panel_key.w = r.w;
    pt.panel_key.h = r.h;
    pt.panel_key.scale = g.scale_percent;
    pt.panel_key.valid = 1;
    ++pt.renders_panel;
    return 0;
}

/* Shaped swatch `i` (hexagon zellige, star zellige, hexagon hatch, star
 * hatch): the tile laid through the shape into transparent pixels. */
static int sync_shape_stage(int i)
{
    int side = square_px();
    int hatch = i >= 2;
    const rmgui_fb_t *tile = hatch ? &pt.hatch[1] : &pt.tile;
    unsigned version;
    stage_key_t *key = &pt.shape_key[i];

    if ((hatch ? sync_hatch() : sync_tile()) != 0 || sync_masks() != 0)
        return -1;
    version = hatch ? pt.hatch_version : pt.tile_version;
    if (key->valid && key->version == version && pt.shape_mask_version[i] == pt.mask_version &&
        key->w == side && key->scale == g.scale_percent)
        return 0;
    key->valid = 0;
    if (rmgui_fb_resize(&pt.shape_stage[i], side, side) != 0)
        return -1;
    SHOW(rmgui_backdrop_tile_shaped)(&pt.shape_stage[i], (rmgui_rect_t){0, 0, side, side}, tile, 0,
                                     0, &pt.shape_mask[(i & 1) ? SHAPE_STAR : SHAPE_HEX],
                                     RMGUI_DRAW_MODE_OVER);
    key->version = version;
    key->w = key->h = side;
    key->scale = g.scale_percent;
    key->valid = 1;
    pt.shape_mask_version[i] = pt.mask_version;
    ++pt.renders_shapes;
    return 0;
}

/* ------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &pt.nodes[cell]) != 0)
        return -1;
    pt.built[cell] = 1;
    return 0;
}

/* A container: painted cell `cell`, or a plain one when `cell` is -1.
 * Returns its node index, or -1 when the tree refused it. */
static int add_box(int parent, int cell, rmgui_layout_node_kind_t kind, int gap,
                   rmgui_layout_align_t align, unsigned flex, int pad)
{
    rmgui_layout_node_t n = node_new(
        topic_id(cell >= 0 ? (unsigned)cell : CONTAINER_BASE + pt.serial++), kind);
    size_t index = 0;

    n.gap = gap;
    n.align = align;
    n.flex = flex;
    n.min_w = 0;
    n.pad_l = n.pad_t = n.pad_r = n.pad_b = pad;
    if (cell >= 0) {
        if (add_cell(&n, parent, cell) != 0)
            return -1;
        return (int)pt.nodes[cell];
    }
    if (node_append(&n, parent, &index) != 0)
        return -1;
    return (int)index;
}

/* A FIXED cell of w x h device px. */
static int add_fixed(int parent, int cell, int w, int h)
{
    rmgui_layout_node_t n = node_new(topic_id((unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    n.preferred_w = w;
    n.preferred_h = h;
    return add_cell(&n, parent, cell);
}

static int add_button(int parent, int control, int min_w)
{
    rmgui_layout_node_t n =
        node_new(topic_id((unsigned)control), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;
    int w;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    w = rmgui_button_measure(&g.font, &rs, control_label(control, 0), 0).w;
    n.preferred_w = w > min_w ? w : min_w;
    n.preferred_h = dpx(CONTROL_H);
    n.focusable = 1;
    return add_cell(&n, parent, control);
}

/* A fixed-width single-line label. */
static int add_row_label(int parent, const char *text)
{
    size_t index = 0;
    rmgui_layout_node_t n;

    if (add_label(parent, text, -1, 0, 0, &index) != 0)
        return -1;
    n = node_declared(index);
    n.preferred_w = dpx(LABEL_W);
    return rmgui_layout_update(&g.kernel, index, &n);
}

/* A row: the group's label, then its buttons. */
static int add_control_row(int parent, int group)
{
    int row = add_box(parent, -1, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(ROW_GAP_PX),
                      RMGUI_LAYOUT_ALIGN_CENTER, 0, 0);
    int c;

    if (row < 0 || add_row_label(row, GROUP_TITLES[group]) != 0)
        return -1;
    for (c = PG_FIRST[group]; c < PG_FIRST[group] + PG_COUNTS[group]; ++c)
        if (add_button(row, c, dpx(CONTROL_MIN_W)) != 0)
            return -1;
    return 0;
}

/* The light compass: three rows of the eight directions around Turn. */
static int add_compass(int parent)
{
    static const unsigned char ORDER[3][3] = {{7, 0, 1}, {6, 8, 2}, {5, 4, 3}};
    int col = add_box(parent, -1, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP_PX),
                      RMGUI_LAYOUT_ALIGN_START, 0, 0);
    int r, k;

    if (col < 0)
        return -1;
    for (r = 0; r < 3; ++r) {
        int row = add_box(col, -1, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(ROW_GAP_PX),
                          RMGUI_LAYOUT_ALIGN_CENTER, 0, 0);
        if (row < 0)
            return -1;
        for (k = 0; k < 3; ++k)
            if (add_button(row, PG_FIRST[PG_DIRECTION] + ORDER[r][k], dpx(COMPASS_W)) != 0)
                return -1;
    }
    return 0;
}

static int line_h(void)
{
    return rmgui_font_line_height(body_px());
}

static int add_zellige_card(int parent)
{
    int card = add_box(parent, CELL_CARD_ZELLIGE, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(CARD_GAP),
                       RMGUI_LAYOUT_ALIGN_STRETCH, 1, dpx(CARD_PAD));
    int col;
    rmgui_layout_node_t panel = node_new(topic_id(CELL_PANEL), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t col_node;

    if (card < 0)
        return -1;
    panel.flex = 1;
    panel.min_w = 0;
    panel.min_h = dpx(PANEL_MIN_H);
    if (add_cell(&panel, card, CELL_PANEL) != 0)
        return -1;
    col = add_box(card, -1, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP_PX),
                  RMGUI_LAYOUT_ALIGN_STRETCH, 0, 0);
    if (col < 0)
        return -1;
    col_node = node_declared((size_t)col);
    col_node.preferred_w = dpx(CONTROLS_W);
    if (rmgui_layout_update(&g.kernel, (size_t)col, &col_node) != 0 ||
        add_paragraph(col, ZELLIGE_CAPTION, -1, 0, 0, 0) != 0 ||
        add_control_row(col, PG_CELL) != 0 || add_control_row(col, PG_GROUT) != 0 ||
        add_control_row(col, PG_COLORS) != 0)
        return -1;
    return add_fixed(col, CELL_PANEL_READ, 0, READOUT_LINES * line_h());
}

/* Row wrap on container `index`: its children re-flow into more rows as the
 * sheet narrows, each row placed by `main_align`. */
static int set_wrap(int index, rmgui_layout_main_align_t main_align)
{
    rmgui_layout_node_t n = node_declared((size_t)index);

    n.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    n.main_align = main_align;
    return rmgui_layout_update(&g.kernel, (size_t)index, &n);
}

static int add_shapes_card(int parent)
{
    int card = add_box(parent, CELL_CARD_SHAPES, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(CARD_GAP),
                       RMGUI_LAYOUT_ALIGN_START, 0, dpx(CARD_PAD));
    int i;

    if (card < 0 || set_wrap(card, RMGUI_LAYOUT_MAIN_ALIGN_SPACE_BETWEEN) != 0 ||
        add_paragraph(card, SHAPES_CAPTION, -1, 0, dpx(CAPTION_W), 0) != 0)
        return -1;
    for (i = 0; i < SWATCHES; ++i)
        if (add_fixed(card, CELL_SWATCH + i, dpx(SWATCH_CELL_W), dpx(SWATCH + SWATCH_LABEL_H)) != 0)
            return -1;
    return 0;
}

static int add_relief_card(int parent)
{
    int card = add_box(parent, CELL_CARD_RELIEF, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(CARD_GAP),
                       RMGUI_LAYOUT_ALIGN_STRETCH, 0, dpx(CARD_PAD));
    int col, plates, i;
    int first = pt.topic == TOPIC_RELIEF_BUTTON ? 4 : 0;
    int count = pt.topic == TOPIC_RELIEF_BUTTON ? 2 : 4;

    if (card < 0 || add_compass(card) != 0)
        return -1;
    col = add_box(card, -1, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP_PX),
                  RMGUI_LAYOUT_ALIGN_START, 0, 0);
    if (col < 0 || add_paragraph(col, RELIEF_CAPTION, -1, 0, dpx(260), 0) != 0 ||
        add_control_row(col, PG_RELIEF) != 0 || add_control_row(col, PG_DEPTH) != 0)
        return -1;
    plates = add_box(card, -1, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(ROW_GAP_PX),
                     RMGUI_LAYOUT_ALIGN_START, 0, 0);
    if (plates < 0 || set_wrap(plates, RMGUI_LAYOUT_MAIN_ALIGN_START) != 0)
        return -1;
    for (i = first; i < first + count; ++i)
        if (add_fixed(plates, CELL_PLATE + i, dpx(PLATE_CELL_W), dpx(SWATCH + SWATCH_LABEL_H)) != 0)
            return -1;
    return 0;
}

static uint16_t viewport_handle;

/* Each topic scrolls independently at a small sheet. */
static int build_topic(int parent, int topic)
{
    rmgui_layout_node_t viewport;
    rmgui_scroll_t scroll;
    int root;

    if (!pt.entered) {
        memset(&pt, 0, sizeof pt);
        pt.entered = 1;
        pt.topic = topic;
    }
    viewport = node_new(topic_id(CELL_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    memset(pt.built, 0, sizeof pt.built);
    pt.serial = 0;
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &viewport_handle) != 0)
        return -1;
    viewport.scroll = viewport_handle;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (add_cell(&viewport, parent, CELL_VIEWPORT) != 0)
        return -1;
    root = add_box((int)pt.nodes[CELL_VIEWPORT], -1, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP),
                   RMGUI_LAYOUT_ALIGN_STRETCH, 1, 0);
    if (root < 0)
        return -1;
    if (topic == TOPIC_TEXTURES)
        return add_zellige_card(root) != 0 || add_shapes_card(root) != 0 ? -1 : 0;
    return add_relief_card(root);
}

static int build_textures(int parent)
{
    return build_topic(parent, TOPIC_TEXTURES);
}

static int build_relief(int parent)
{
    return build_topic(parent, TOPIC_RELIEF);
}

static int build_relief_button(int parent)
{
    return build_topic(parent, TOPIC_RELIEF_BUTTON);
}

/* ------------------------------------------------------------- paint */

static void put_text(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int x, int y, const char *text,
                     rmgui_color_t color)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, x, y, text, strlen(text), body_px(),
                     color);
}

static void put_text_centred(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int y, const char *text,
                             rmgui_color_t color)
{
    int w = rmgui_font_measure(&g.font, text, strlen(text), body_px());
    put_text(target, prepare, node, node->rect.x + (node->rect.w - w) / 2, y, text, color);
}

static void paint_card(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_rect_t vis = rmgui_rect_intersect(node->rect, node->clip);
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, node->clip) == 1)
        return;
    showcase_rmgui_draw_fill_rect(target, prepare, vis, g.style.colors.background);
    if (rect_inside(node->rect, node->clip))
        showcase_rmgui_draw_rect(target, prepare, node->rect, g.style.colors.border);
}

static void paint_control(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int control)
{
    rmgui_style_states_t states = pt.buttons[control].states;
    int group = group_of(control);
    rmgui_style_resolved_t rs;

    if (control - PG_FIRST[group] == selection[group])
        states = (rmgui_style_states_t)(states | RMGUI_STYLE_STATE_SELECTED);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, states, &rs) == 0)
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, control_label(control, 1));
}

/* `stage` (premultiplied, node-sized at `origin`) put on the sheet inside
 * `vis`. */
static void put_stage(rmgui_target_t *target, int prepare, rmgui_rect_t vis, rmgui_rect_t origin, const rmgui_fb_t *stage)
{
    if (vis.w <= 0 || vis.h <= 0 || stage->pixels == NULL)
        return;
    ((void)SHOW(rmgui_backdrop_tile), showcase_rmgui_backdrop_tile)(target, prepare, vis, stage, vis.x - origin.x, vis.y - origin.y,
                              RMGUI_DRAW_MODE_OVER);
}

static void paint_panel(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_rect_t vis = rmgui_rect_intersect(node->rect, node->clip);

    if (vis.w <= 0 || vis.h <= 0 || sync_panel(node->rect) != 0)
        return;
    put_stage(target, prepare, vis, node->rect, &pt.panel_stage);
    if (rect_inside(node->rect, node->clip))
        showcase_rmgui_draw_rect(target, prepare, node->rect, g.style.colors.border);
}

static void paint_panel_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[96];
    int y = node->rect.y;

    if (sync_tile() != 0)
        return;
    (void)snprintf(line, sizeof line, "cell %d px, grout %d px, set %s", pt.tile_key.cell_px,
                   pt.tile_key.grout_px, SETS[selection[PG_COLORS]].name);
    put_text(target, prepare, node, node->rect.x, y, line, g.style.colors.text_muted);
    y += line_h();
    (void)snprintf(line, sizeof line, "tile %dx%d px, limit %d px", pt.tile.width, pt.tile.height,
                   SHOW(RMGUI_PATTERN_SIZE_MAX));
    put_text(target, prepare, node, node->rect.x, y, line, g.style.colors.text_muted);
    y += line_h();
    (void)snprintf(line, sizeof line, "tile (0,0) = #%08lx premultiplied",
                   (unsigned long)pixel_at(&pt.tile, 0, 0));
    put_text(target, prepare, node, node->rect.x, y, line, g.style.colors.text_muted);
}

/* The square a swatch or plate cell paints its shape in: centred in the
 * cell's width, at the top. */
static rmgui_rect_t square_in(const rmgui_layout_snapshot_node_t *node)
{
    int side = square_px();
    return (rmgui_rect_t){node->rect.x + (node->rect.w - side) / 2, node->rect.y, side, side};
}

static rmgui_rect_t button_plate_rect(const rmgui_layout_snapshot_node_t *node)
{
    int w = dpx(PLATE_BUTTON_W);
    int h = dpx(PLATE_BUTTON_H);

    return (rmgui_rect_t){node->rect.x + (node->rect.w - w) / 2,
                          node->rect.y + (square_px() - h) / 2, w, h};
}

static void paint_plain_swatch(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int which)
{
    rmgui_rect_t r = square_in(node);
    rmgui_rect_t vis = rmgui_rect_intersect(r, node->clip);

    if (sync_hatch() != 0 || vis.w <= 0 || vis.h <= 0)
        return;
    ((void)SHOW(rmgui_backdrop_tile), showcase_rmgui_backdrop_tile)(target, prepare, vis, &pt.hatch[which], vis.x - r.x, vis.y - r.y,
                              RMGUI_DRAW_MODE_OVER);
    if (rect_inside(r, node->clip))
        showcase_rmgui_draw_rect(target, prepare, r, g.style.colors.border);
}

static void paint_swatch(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int i)
{
    rmgui_rect_t r = square_in(node);

    if (i < SHAPED_SWATCHES) {
        if (sync_shape_stage(i) == 0)
            put_stage(target, prepare, rmgui_rect_intersect(r, node->clip), r, &pt.shape_stage[i]);
    } else {
        paint_plain_swatch(target, prepare, node, i - SHAPED_SWATCHES);
    }
    put_text_centred(target, prepare, node, node->rect.y + square_px() + dpx(2), SWATCH_LABELS[i],
                     g.style.colors.text_muted);
}

/* Plate `shape` in relief `which`: the mask filled with the raised surface,
 * then its relief in the chosen light, depth and relief; the button plate
 * carries a real label. */
static void paint_plate(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    static const rmgui_color_t LIGHT = {255, 255, 255, 170};
    static const rmgui_color_t DARK = {0, 0, 0, 150};
    int shape = (cell - CELL_PLATE) / 2;
    int which = (cell - CELL_PLATE) & 1;
    rmgui_rect_t r = square_in(node);
    rmgui_style_resolved_t rs;
    rmgui_emboss_relief_t relief = plate_relief(which);

    if (sync_masks() != 0)
        return;
    if (shape == SHAPE_BUTTON)
        r = button_plate_rect(node);
    ((void)SHOW(rmgui_mask_fill), showcase_rmgui_mask_fill)(target, prepare, r, node->clip, &pt.shape_mask[shape],
                          opaque(g.style.colors.raised));
    ((void)SHOW(rmgui_draw_emboss), showcase_rmgui_draw_emboss)(target, prepare, r, &pt.shape_mask[shape], emboss_depth_px(), light_direction(),
                            relief, LIGHT, DARK, node->clip);
    if (shape == SHAPE_BUTTON && resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) == 0) {
        const char *label = "Apply";
        int w = rmgui_font_measure(&g.font, label, strlen(label), rs.font_px);
        showcase_rmgui_paint_text(target, prepare, &g.font, r, node->clip, r.x + (r.w - w) / 2,
                         r.y + (r.h - rmgui_font_line_height(rs.font_px)) / 2, label, strlen(label),
                         rs.font_px, rs.text);
    }
    put_text_centred(target, prepare, node, node->rect.y + square_px() + dpx(2),
                     name_tail(named(EMBOSS_RELIEF_NAMES, 2, (int)relief), RELIEF_PREFIX),
                     g.style.colors.text_muted);
}

static void paint_patterns(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!pt.entered || cell < 0 || cell >= CELL_COUNT || !pt.built[cell])
        return;
    if (cell < CONTROLS)
        paint_control(target, prepare, node, cell);
    else if (cell == CELL_PANEL)
        paint_panel(target, prepare, node);
    else if (cell == CELL_PANEL_READ)
        paint_panel_readout(target, prepare, node);
    else if (cell >= CELL_SWATCH && cell < CELL_SWATCH + SWATCHES)
        paint_swatch(target, prepare, node, cell - CELL_SWATCH);
    else if (cell >= CELL_PLATE && cell < CELL_PLATE + PLATES)
        paint_plate(target, prepare, node, cell);
    else if (cell >= CELL_CARD_ZELLIGE && cell <= CELL_CARD_RELIEF)
        paint_card(target, prepare, node);
    else if (cell == CELL_VIEWPORT)
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, viewport_handle),
                             node->clip, &g.style);
}

/* ------------------------------------------------------------- input */

static void choose(int control)
{
    int group = group_of(control);
    int value = control - PG_FIRST[group];

    if (group == PG_DIRECTION && value == TURN_VALUE)
        value = (selection[group] + 1) % DIRECTIONS;
    if (value == selection[group])
        return;
    selection[group] = value;
    emit_value("change", "group=%s value=%s", PG_KIND[group],
               control_label(PG_FIRST[group] + value, 0));
}

static int event_patterns(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;

    if (!pt.entered)
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_WHEEL || cell == CELL_VIEWPORT) {
        r = SHOW(rmgui_scroll_input)(rmgui_layout_scroll_state(&g.kernel, viewport_handle), in);
        note_result("patterns-viewport", r);
        return r.consumed;
    }
    if (cell < 0 || cell >= CONTROLS || !pt.built[cell])
        return 0;
    r = SHOW(rmgui_button_input)(&pt.buttons[cell], node_rect(index), in);
    note_result(PG_KIND[group_of(cell)], r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        choose(cell);
    return r.consumed;
}

static int push_node(const char *kind, const char *label, int cell)
{
    const rmgui_layout_snapshot_node_t *node;

    if (!pt.built[cell])
        return 0;
    node = rmgui_layout_snapshot_node(&g.kernel, pt.nodes[cell]);
    if (node == NULL || !node->visible)
        return 0;
    return push_hotspot(kind, label, g.page, node->rect);
}

static int hotspots_patterns(void)
{
    int c, i;
    const rmgui_scroll_t *scroll = rmgui_layout_scroll_state(&g.kernel, viewport_handle);

    for (c = 0; c < CONTROLS; ++c)
        if (push_node(PG_KIND[group_of(c)], control_label(c, 0), c) != 0)
            return -1;
    if (push_node("panel", "zellige-panel", CELL_PANEL) != 0)
        return -1;
    for (i = 0; i < SWATCHES; ++i)
        if (push_node("swatch", SWATCH_LABELS[i], CELL_SWATCH + i) != 0)
            return -1;
    for (i = 0; i < PLATES; ++i)
        if (push_node("plate", i & 1 ? "opposite-relief" : "chosen-relief", CELL_PLATE + i) != 0)
            return -1;
    if (scroll != NULL && scroll->vertical.track.w > 0 && scroll->vertical.track.h > 0) {
        if (push_hotspot("scroll-track-y", "patterns-viewport", g.page, scroll->vertical.track) != 0 ||
            push_hotspot("scroll-thumb-y", "patterns-viewport", g.page, scroll->vertical.thumb) != 0)
            return -1;
    }
    return 0;
}

static void leave_patterns(void)
{
    int i;
    rmgui_scroll_t *scroll = pt.built[CELL_VIEWPORT]
                                ? rmgui_layout_scroll_state(&g.kernel, viewport_handle) : NULL;

    if (scroll != NULL) {
        scroll->vertical.dragging = 0;
        scroll->offset_y = 0;
    }

    rmgui_fb_free(&pt.tile);
    rmgui_fb_free(&pt.hatch[0]);
    rmgui_fb_free(&pt.hatch[1]);
    rmgui_fb_free(&pt.panel_stage);
    for (i = 0; i < SHAPED_SWATCHES; ++i)
        rmgui_fb_free(&pt.shape_stage[i]);
    rmgui_mask_free(&pt.panel_mask);
    for (i = 0; i < SHAPE_COUNT; ++i)
        rmgui_mask_free(&pt.shape_mask[i]);
    memset(&pt, 0, sizeof pt);
}

/* ------------------------------------------------------------- receipt */

/* The fully visible chosen-relief button plate's edge, inner-band and
 * label-free face pixels in the current arrangement; unavailable otherwise. */
static void plate_samples(char *out, size_t cap)
{
    const rmgui_layout_snapshot_node_t *node;
    rmgui_rect_t p;
    int cx, cy;

    (void)snprintf(out, cap, "n:-,e:-,s:-,w:-,in:-,face:-");
    if (!pt.built[CELL_PLATE + 4])
        return;
    node = rmgui_layout_snapshot_node(&g.kernel, pt.nodes[CELL_PLATE + 4]);
    if (node == NULL || !node->visible)
        return;
    p = button_plate_rect(node);
    if (!rect_inside(p, node->clip) ||
        !rect_inside(p, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height}))
        return;
    cx = p.x + p.w / 2;
    cy = p.y + p.h / 2;
    (void)snprintf(out, cap, "n:#%06lx,e:#%06lx,s:#%06lx,w:#%06lx,in:#%06lx,face:#%06lx",
                   (unsigned long)(pixel_at(&g.fb, cx, p.y) >> 8),
                   (unsigned long)(pixel_at(&g.fb, p.x + p.w - 1, cy) >> 8),
                   (unsigned long)(pixel_at(&g.fb, cx, p.y + p.h - 1) >> 8),
                   (unsigned long)(pixel_at(&g.fb, p.x, cy) >> 8),
                   (unsigned long)(pixel_at(&g.fb, cx, p.y + 2) >> 8),
                   (unsigned long)(pixel_at(&g.fb, p.x + p.w / 6, cy) >> 8));
}

const char *rmgui_showcase_patterns_line(void)
{
    char plate[96];

    if (!page_is_live()) {
        g.line[0] = '\0';
        return g.line;
    }
    plate_samples(plate, sizeof plate);
    (void)snprintf(
        g.line, sizeof g.line,
        "topic=%s cell=%d grout=%d colors=%s tile=%dx%d period=%d tile00=#%08lx light=%s relief=%s depth=%d "
        "panel=%dx%d stage=#%06lx probe=#%06lx digest=%08lx "
        "renders=tile:%u,panel:%u,shapes:%u,hatch:%u,masks:%u plate=%s moving=0 wake=%u heap=%zu",
        pt.topic == TOPIC_TEXTURES ? "TEXTURES" :
            pt.topic == TOPIC_RELIEF ? "RELIEF" : "RELIEF_BUTTON",
        pt.tile_key.cell_px, pt.tile_key.grout_px, SETS[selection[PG_COLORS]].name, pt.tile.width,
        pt.tile.height, pt.tile.width, (unsigned long)pixel_at(&pt.tile, 0, 0),
        name_tail(name_of(EMBOSS_DIRECTION_NAMES, DIRECTIONS,
                          EMBOSS_DIRECTION_NAMES[selection[PG_DIRECTION]].value),
                  DIRECTION_PREFIX),
        name_tail(name_of(EMBOSS_RELIEF_NAMES, 2, EMBOSS_RELIEF_NAMES[selection[PG_RELIEF]].value),
                  RELIEF_PREFIX),
        emboss_depth_px(), pt.panel_stage.width, pt.panel_stage.height,
        (unsigned long)(pixel_at(&pt.panel_stage, pt.panel_sample_x, pt.panel_sample_y) >> 8),
        (unsigned long)(pixel_at(&pt.panel_stage, dpx(PANEL_INSET + 13), dpx(PANEL_INSET + 7)) >> 8),
        (unsigned long)pt.panel_digest, pt.renders_tile, pt.renders_panel, pt.renders_shapes,
        pt.renders_hatch, pt.renders_masks, plate, rmgui_showcase_advance(0), heap_bytes());
    return g.line;
}

const page_hooks_t TEXTURES_TOPIC = {build_textures, paint_patterns, event_patterns,
                                     hotspots_patterns, leave_patterns, NULL, NULL, NULL};
const page_hooks_t RELIEF_TOPIC = {build_relief, paint_patterns, event_patterns,
                                   hotspots_patterns, leave_patterns, NULL, NULL, NULL};
const page_hooks_t RELIEF_BUTTON_TOPIC = {build_relief_button, paint_patterns, event_patterns,
                                          hotspots_patterns, leave_patterns, NULL, NULL, NULL};
