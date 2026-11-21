/*
 * IMAGES owns FIT, CUT-OUTS and DECODE; BUTTON/IMAGE owns the sprite button.
 * Three procedural PNG files (rmgui_showcase_assets.c) are decoded lazily
 * into one lifetime artwork store. Both surfaces paint library IMAGE and
 * BUTTON nodes from the kernel's published geometry:
 *
 *   - FIT: a thumbnail of the photo in four IMAGE nodes of one resizable
 *     cell, one per fit, painted by rmgui_image_paint (image_rect,
 *     image_clip, image_scale, corner_radius);
 *   - CUT-OUTS: the RGBA icon plain, inside a corner_radius, through a
 *     circular `shape` mask (which is also the node's hit area) and tinted;
 *   - DECODE: the three files' decoded sizes beside the library's caps, and
 *     a button that decodes a damaged copy of a file, which the decoder
 *     refuses without touching its destination;
 *   - IMAGE BUTTON: the sprite sheet as a BUTTON node whose hit shape is the
 *     REST frame's alpha; input goes through rmgui_input_shape and then
 *     rmgui_button_input, and the frame follows the state set.
 *
 * The decoded framebuffers and the masks the nodes' `shape` fields point at
 * live until images_release (showcase shutdown): a published snapshot may be
 * queried after the page is left, and a mask it points at must stay allocated
 * for as long as it can be. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_topics.h"

#include "rmgui_showcase_assets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    CELL_VIEWPORT = 1,
    CELL_NARROWER,
    CELL_WIDER,
    CELL_FIT_INFO,
    CELL_ICON_INFO,
    CELL_ASSET_INFO,
    CELL_CORRUPT,
    CELL_CORRUPT_INFO,
    CELL_IBUTTON,
    CELL_IMASK,
    CELL_FRAMES,
    CELL_DISABLE,
    CELL_IBUTTON_INFO,
    /* Four fit cells, four icon cells, three asset previews. */
    CELL_FIT,
    CELL_ICON = CELL_FIT + 4,
    CELL_ASSET = CELL_ICON + 4,
    CELL_COUNT = CELL_ASSET + 3,
    CONTAINER_BASE = 128
};

#define FITS 4
#define ICONS 4
#define ASSETS 3
#define FRAMES 4
enum { IMAGE_MODE_NONE, IMAGE_MODE_IMAGES, IMAGE_MODE_BUTTON };

/* The fit cells, one per fit, in the order the page shows them. CONTAIN and
 * COVER also ask for a rounded corner, which the kernel publishes as
 * corner_radius. */
static const rmgui_layout_image_fit_t FIT_OF[FITS] = {
    RMGUI_LAYOUT_IMAGE_FIT_CONTAIN, RMGUI_LAYOUT_IMAGE_FIT_STRETCH,
    RMGUI_LAYOUT_IMAGE_FIT_INTEGER_SCALE, RMGUI_LAYOUT_IMAGE_FIT_COVER};
static const int FIT_RADII[FITS] = {10, 0, 0, 12};

/* The three sizes of the resizable cell, logical px: with the thumbnail at
 * 32 x 24 the INTEGER_SCALE image grows 2x, 3x, 4x. */
#define CELL_SIZES 3
static const int CELL_W[CELL_SIZES] = {88, 112, 136};
static const int CELL_H[CELL_SIZES] = {72, 88, 112};
#define DEFAULT_CELL_SIZE 1
#define THUMB_W 32
#define THUMB_H 24

enum { ICON_PLAIN, ICON_ROUNDED, ICON_SHAPED, ICON_TINTED };
static const char *const ICON_CAPTIONS[ICONS] = {"plain", "corner_radius 32",
                                                 "shape: ellipse", "tint a=110"};
#define ICON_RADIUS 32
static const rmgui_color_t ICON_TINT = {255, 255, 255, 110};
static const rmgui_color_t UNTINTED = {255, 255, 255, 255};

static const char *const ASSET_NAMES[ASSETS] = {"photo.png", "icon.png", "sheet.png"};
static const showcase_asset_t *const ASSET_FILES[ASSETS] = {&ASSET_PHOTO, &ASSET_ICON,
                                                           &ASSET_SHEET};
static const char *const FRAME_NAMES[FRAMES] = {"REST", "HOVER", "PRESSED", "DISABLED"};
static const char *const DAMAGE_NAMES[4] = {"truncated to half", "signature byte flipped",
                                            "IHDR type byte flipped", "cut inside IHDR"};

#define IMAGE_PAD 2
#define ICON_CELL 72
#define BUTTON_CELL 72
#define MINI_FRAME 36
#define INFO_PAD 6
#define WIDE_MIN_W 1180
#define LINE_CAP 112

#define FIT_PREFIX (sizeof "RMGUI_LAYOUT_IMAGE_FIT_" - 1u)

/*
 * Page state. The decoded images and masks outlive the page; the buttons'
 * states are dropped when it is left; the rest is the demonstration's
 * state, which a rebuild keeps.
 */
static struct {
    int loaded;
    int mode;
    rmgui_fb_t photo, icon, sheet, thumb;
    rmgui_mask_t round_mask, button_mask;
    uint32_t photo_fnv;
    int icon_semi; /* pixels of the icon neither transparent nor opaque */
    rmgui_button_t buttons[CELL_COUNT];
    rmgui_image_button_view_t image_button;
    int cell_size;
    int activations;
    int attempts;
    struct {
        int made, asset, damage, status, untouched, intact;
        size_t bytes;
    } last;
    int built[CELL_COUNT];
    size_t nodes[CELL_COUNT];
    uint32_t viewport_scroll;
    unsigned serial;
} im = {.cell_size = DEFAULT_CELL_SIZE};

/* Embedded artwork is deterministic and never edited after load_artwork.
 * Reloading after images_release recreates the identical revision. */
static const rmgui_source_stamp_t artwork_stamps[6] = {
    {UINT64_C(0x524d494d0001),1}, {UINT64_C(0x524d494d0002),1},
    {UINT64_C(0x524d494d0003),1}, {UINT64_C(0x524d494d0004),1},
    {UINT64_C(0x524d494d0005),1}, {UINT64_C(0x524d494d0006),1}};

static void pin_artwork(rmgui_target_t *target, int prepare,
    const rmgui_fb_t *image, const rmgui_mask_t *shape)
{
    if (prepare || target->kind != RMGUI_TARGET_RECORD) return;
    const rmgui_fb_t *images[4] = {&im.photo,&im.icon,&im.sheet,&im.thumb};
    for (unsigned i=0;i<4;++i)
        if (image == images[i])
            (void)SHOW(rmgui_target_source_stamped)(target,image,&artwork_stamps[i]);
    if (shape == &im.round_mask)
        (void)SHOW(rmgui_target_mask_stamped)(target,shape,&artwork_stamps[4]);
    if (shape == &im.button_mask)
        (void)SHOW(rmgui_target_mask_stamped)(target,shape,&artwork_stamps[5]);
}

static unsigned image_tag(void)
{
    return im.mode == IMAGE_MODE_BUTTON ? TAG_TOPIC_IMAGE_BUTTON : TAG_EXHIBIT;
}

static int is_button(int cell)
{
    return cell == CELL_NARROWER || cell == CELL_WIDER || cell == CELL_CORRUPT ||
           cell == CELL_DISABLE || cell == CELL_IBUTTON;
}

/* -------------------------------------------------------------- artwork */

static uint32_t fnv_pixels(const rmgui_fb_t *fb)
{
    uint32_t hash = 2166136261u;
    size_t i;
    for (i = 0; i < (size_t)fb->width * (size_t)fb->height * RMGUI_FB_BYTES_PER_PIXEL; ++i)
        hash = (hash ^ fb->pixels[i]) * 16777619u;
    return hash;
}

static int count_semi_transparent(const rmgui_fb_t *fb)
{
    int count = 0;
    size_t i;
    for (i = 0; i < (size_t)fb->width * (size_t)fb->height; ++i) {
        uint8_t alpha = fb->pixels[i * RMGUI_FB_BYTES_PER_PIXEL + 3];
        count += alpha != 0 && alpha != 255;
    }
    return count;
}

void images_release(void)
{
    rmgui_fb_free(&im.photo);
    rmgui_fb_free(&im.icon);
    rmgui_fb_free(&im.sheet);
    rmgui_fb_free(&im.thumb);
    SHOW(rmgui_mask_free)(&im.round_mask);
    rmgui_mask_free(&im.button_mask);
    memset(&im, 0, sizeof im);
    im.cell_size = DEFAULT_CELL_SIZE;
}

static const rmgui_image_limits_t IMAGE_LIMITS = RMGUI_IMAGE_LIMITS_DEFAULT;

static int decode_bytes(rmgui_fb_t *out, const unsigned char *bytes, size_t length)
{
    return SHOW(rmgui_image_decode_png)(out, bytes, length, &IMAGE_LIMITS);
}

static int decode_asset(rmgui_fb_t *out, const showcase_asset_t *asset)
{
    return decode_bytes(out, asset->bytes, asset->length);
}

/* Decodes the three files, derives the thumbnail and builds the two masks;
 * 0, or -1 with everything released and a diagnostic set. */
static int load_artwork(void)
{
    const rmgui_rect_t whole_thumb = {0, 0, THUMB_W, THUMB_H};
    rmgui_size_t natural;

    if (im.loaded)
        return 0;
    if (decode_asset(&im.photo, &ASSET_PHOTO) != 0 ||
        decode_asset(&im.icon, &ASSET_ICON) != 0 ||
        decode_asset(&im.sheet, &ASSET_SHEET) != 0)
        goto fail;
    natural = SHOW(rmgui_image_button_measure)(&im.sheet, FRAMES);
    if (rmgui_fb_alloc(&im.thumb, THUMB_W, THUMB_H) != 0 ||
        SHOW(rmgui_mask_alloc)(&im.round_mask, im.icon.width, im.icon.height) != 0 ||
        SHOW(rmgui_mask_ellipse)(&im.round_mask) != 0 ||
        rmgui_mask_alloc(&im.button_mask, natural.w, natural.h) != 0 ||
        SHOW(rmgui_image_button_shape)(&im.button_mask, &im.sheet, FRAMES) != 0)
        goto fail;
    im.image_button.sheet = &im.sheet;
    im.image_button.frame_count = FRAMES;
    rmgui_fb_blit_filtered(&im.thumb, &im.photo,
                           (rmgui_rect_t){0, 0, im.photo.width, im.photo.height}, whole_thumb,
                           whole_thumb);
    im.photo_fnv = fnv_pixels(&im.photo);
    im.icon_semi = count_semi_transparent(&im.icon);
    im.last.intact = 1;
    im.loaded = 1;
    return 0;
fail:
    images_release();
    note_diagnostic("the IMAGES page could not decode its embedded PNG files");
    return -1;
}

/* ---------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &im.nodes[cell]) != 0)
        return -1;
    im.built[cell] = 1;
    return 0;
}

static int add_container_flex(int parent, rmgui_layout_node_kind_t kind, int gap,
                              rmgui_layout_align_t align, unsigned flex, size_t *index)
{
    rmgui_layout_node_t node =
        node_new(node_id(image_tag(), CONTAINER_BASE + im.serial++), kind);
    node.gap = gap;
    node.align = align;
    node.flex = flex;
    if (flex && kind == RMGUI_LAYOUT_NODE_KIND_VBOX)
        node.preferred_w = dpx(560);
    node.min_w = 0;
    return node_append(&node, parent, index);
}

static int add_container(int parent, rmgui_layout_node_kind_t kind, int gap,
                         rmgui_layout_align_t align, size_t *index)
{
    return add_container_flex(parent, kind, gap, align, 0, index);
}

static int add_prose(int parent, const char *text)
{
    return add_paragraph(parent, text, -1, 0, 0, 0);
}

/* A caption over a column: ellipsised, one line. */
static int add_caption(int parent, const char *text)
{
    return add_label(parent, text_slot(NULL, "%s", text), -1, 1, 0, NULL);
}

static int image_button_disabled(void)
{
    return (im.image_button.state.states & RMGUI_STYLE_STATE_DISABLED) != 0;
}

static const char *disable_label(int disabled)
{
    return disabled ? "Enable the image button" : "Disable the image button";
}

static const char *button_label(int cell)
{
    switch (cell) {
    case CELL_NARROWER:
        return "Narrower";
    case CELL_WIDER:
        return "Wider";
    case CELL_CORRUPT:
        return "Decode a corrupted copy";
    default:
        return disable_label(image_button_disabled());
    }
}

/* A BUTTON cell at the measured size of its widest label. */
static int add_button(int parent, int cell)
{
    rmgui_layout_node_t node =
        node_new(node_id(image_tag(), (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;
    rmgui_size_t size, other;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    size = SHOW(rmgui_button_measure)(&g.font, &rs, button_label(cell), 0);
    if (cell == CELL_DISABLE) {
        other = rmgui_button_measure(&g.font, &rs, disable_label(!image_button_disabled()), 0);
        if (other.w > size.w)
            size.w = other.w;
    }
    node.preferred_w = size.w;
    node.preferred_h = size.h;
    node.focusable = 1;
    return add_cell(&node, parent, cell);
}

static rmgui_layout_node_t image_node(int cell, int w, int h, const rmgui_fb_t *source,
                                      rmgui_layout_image_fit_t fit)
{
    rmgui_layout_node_t node =
        node_new(node_id(image_tag(), (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_IMAGE);
    node.preferred_w = dpx(w);
    node.preferred_h = dpx(h);
    node.pad_l = node.pad_t = node.pad_r = node.pad_b = dpx(IMAGE_PAD);
    node.image_w = source->width;
    node.image_h = source->height;
    node.image_max_scale = dpx(4);
    node.image_fit = fit;
    return node;
}

static rmgui_layout_node_t info_node(int cell, int lines)
{
    rmgui_layout_node_t node =
        node_new(node_id(image_tag(), (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = lines * rmgui_font_line_height(body_px()) + 2 * dpx(INFO_PAD);
    node.min_w = 0;
    return node;
}

static int add_fit_section(int column)
{
    size_t controls = 0, row = 0;
    int i;

    if (add_prose(column,
                  text_slot(NULL,
                            "FIT. The photo reduced to %dx%d (rmgui_fb_blit_filtered) in four "
                            "IMAGE nodes of one cell, each painted by rmgui_image_paint from what "
                            "the kernel published: image_rect (outlined), image_clip, "
                            "image_scale and corner_radius.",
                            THUMB_W, THUMB_H)) != 0 ||
        add_container(column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN),
                      RMGUI_LAYOUT_ALIGN_CENTER, &controls) != 0 ||
        add_button((int)controls, CELL_NARROWER) != 0 ||
        add_button((int)controls, CELL_WIDER) != 0 ||
        add_label((int)controls,
                  text_slot(NULL, "cell %dx%d (resize the window too)",
                            CELL_W[im.cell_size], CELL_H[im.cell_size]),
                  -1, 1, 0, NULL) != 0 ||
        add_container(column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN),
                      RMGUI_LAYOUT_ALIGN_START, &row) != 0)
        return -1;
    for (i = 0; i < FITS; ++i) {
        rmgui_layout_node_t node = image_node(CELL_FIT + i, CELL_W[im.cell_size],
                                              CELL_H[im.cell_size], &im.thumb, FIT_OF[i]);
        size_t col = 0, index = 0;
        node.corner_radius = dpx(FIT_RADII[i]);
        if (add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2),
                          RMGUI_LAYOUT_ALIGN_START, &col) != 0 ||
            exhibit_node(&node, (int)col, CELL_FIT + i, &index) != 0)
            return -1;
        im.nodes[CELL_FIT + i] = index;
        im.built[CELL_FIT + i] = 1;
        /* The caption names the fit the kernel holds for the node. */
        if (add_caption((int)col, name_tail(named(IMAGE_FIT_NAMES,
                                                  NAMES_COUNT(IMAGE_FIT_NAMES),
                                                  (int)node_declared(index).image_fit),
                                            FIT_PREFIX)) != 0)
            return -1;
    }
    {
        rmgui_layout_node_t info = info_node(CELL_FIT_INFO, FITS);
        if (add_cell(&info, column, CELL_FIT_INFO) != 0)
            return -1;
    }
    return 0;
}

static int add_icon_section(int column)
{
    size_t row = 0;
    int i;

    if (add_prose(column,
                  text_slot(NULL,
                            "CUT-OUTS. The %dx%d RGBA icon (%d soft-edged pixels) over a checker, "
                            "painted by rmgui_image_paint: plain, inside the node's corner_radius, "
                            "through the node's shape (a circle, which is also its hit area) and "
                            "tinted.",
                            im.icon.width, im.icon.height, im.icon_semi)) != 0 ||
        add_container(column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN),
                      RMGUI_LAYOUT_ALIGN_START, &row) != 0)
        return -1;
    for (i = 0; i < ICONS; ++i) {
        rmgui_layout_node_t node = image_node(CELL_ICON + i, ICON_CELL, ICON_CELL, &im.icon,
                                              RMGUI_LAYOUT_IMAGE_FIT_CONTAIN);
        size_t col = 0;
        if (i == ICON_ROUNDED)
            node.corner_radius = dpx(ICON_RADIUS);
        if (i == ICON_SHAPED)
            node.shape = &im.round_mask;
        if (add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2),
                          RMGUI_LAYOUT_ALIGN_START, &col) != 0 ||
            add_cell(&node, (int)col, CELL_ICON + i) != 0 ||
            add_caption((int)col, ICON_CAPTIONS[i]) != 0)
            return -1;
    }
    {
        rmgui_layout_node_t info = info_node(CELL_ICON_INFO, 2);
        if (add_cell(&info, column, CELL_ICON_INFO) != 0)
            return -1;
    }
    return 0;
}

static int add_decode_section(int column)
{
    static const int PREVIEW_W[ASSETS] = {100, 68, 40};
    static const int PREVIEW_H[ASSETS] = {76, 68, 148};
    const rmgui_fb_t *source[ASSETS] = {&im.photo, &im.icon, &im.sheet};
    size_t row = 0, controls = 0;
    int i;

    if (add_prose(column,
                  text_slot(NULL,
                            "DECODE. rmgui_image_decode_png turns the three embedded PNG files into "
                            "straight-alpha RGBA8 framebuffers. It takes trusted bytes only and "
                            "refuses a width or height above max_dimension (%d) or a "
                            "picture of more than max_pixels (%d) pixels.",
                            IMAGE_LIMITS.max_dimension, (int)IMAGE_LIMITS.max_pixels)) != 0 ||
        add_container(column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN),
                      RMGUI_LAYOUT_ALIGN_START, &row) != 0)
        return -1;
    for (i = 0; i < ASSETS; ++i) {
        rmgui_layout_node_t node = image_node(CELL_ASSET + i, PREVIEW_W[i], PREVIEW_H[i],
                                              source[i], RMGUI_LAYOUT_IMAGE_FIT_CONTAIN);
        size_t col = 0;
        if (add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2),
                          RMGUI_LAYOUT_ALIGN_START, &col) != 0 ||
            add_cell(&node, (int)col, CELL_ASSET + i) != 0 ||
            add_caption((int)col, ASSET_NAMES[i]) != 0)
            return -1;
    }
    {
        rmgui_layout_node_t info = info_node(CELL_ASSET_INFO, 4);
        info.flex = 1;
        if (add_cell(&info, (int)row, CELL_ASSET_INFO) != 0)
            return -1;
    }
    if (add_container(column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN),
                      RMGUI_LAYOUT_ALIGN_CENTER, &controls) != 0 ||
        add_button((int)controls, CELL_CORRUPT) != 0)
        return -1;
    {
        rmgui_layout_node_t info = info_node(CELL_CORRUPT_INFO, 3);
        info.flex = 1;
        if (add_cell(&info, (int)controls, CELL_CORRUPT_INFO) != 0)
            return -1;
    }
    return 0;
}

static int add_button_section(int column)
{
    rmgui_size_t natural = SHOW(rmgui_image_button_measure)(&im.sheet, FRAMES);
    rmgui_layout_node_t button = node_new(node_id(image_tag(), CELL_IBUTTON),
                                          RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_layout_node_t mask =
        node_new(node_id(image_tag(), CELL_IMASK), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t frames =
        node_new(node_id(image_tag(), CELL_FRAMES), RMGUI_LAYOUT_NODE_KIND_FIXED);
    size_t row = 0, col = 0;

    /* The node is the natural size of one frame; its hit shape is the REST
     * frame's alpha, stretched over the arranged rect. */
    button.preferred_w = dpx(natural.w);
    button.preferred_h = dpx(natural.h);
    button.focusable = 1;
    button.shape = &im.button_mask;
    mask.preferred_w = dpx(natural.w);
    mask.preferred_h = dpx(natural.h);
    frames.preferred_w = FRAMES * dpx(MINI_FRAME) + (FRAMES - 1) * dpx(4);
    frames.preferred_h = dpx(MINI_FRAME);
    if (add_prose(column,
                  text_slot(NULL,
                            "IMAGE BUTTON. A %dx%d sprite sheet of %d frames: REST, HOVER, PRESSED, "
                            "DISABLED. rmgui_image_button_measure sizes the node, "
                            "rmgui_image_button_frame picks the frame its state set asks for, "
                            "rmgui_image_button_draw draws it, and rmgui_image_button_shape turns "
                            "the REST alpha into the node's shape: the transparent corners are "
                            "dead (rmgui_input_shape, then rmgui_button_input).",
                            im.sheet.width, im.sheet.height, FRAMES)) != 0 ||
        add_container(column, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(MARGIN),
                      RMGUI_LAYOUT_ALIGN_START, &row) != 0 ||
        add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2),
                      RMGUI_LAYOUT_ALIGN_START, &col) != 0 ||
        add_cell(&button, (int)col, CELL_IBUTTON) != 0 ||
        add_caption((int)col, "the button") != 0 ||
        add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(2),
                      RMGUI_LAYOUT_ALIGN_START, &col) != 0 ||
        add_cell(&mask, (int)col, CELL_IMASK) != 0 ||
        add_caption((int)col, "its hit shape") != 0 ||
        add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(MARGIN),
                      RMGUI_LAYOUT_ALIGN_START, &col) != 0 ||
        add_cell(&frames, (int)col, CELL_FRAMES) != 0 ||
        add_button((int)col, CELL_DISABLE) != 0)
        return -1;
    {
        rmgui_layout_node_t info = info_node(CELL_IBUTTON_INFO, 4);
        if (add_cell(&info, column, CELL_IBUTTON_INFO) != 0)
            return -1;
    }
    return 0;
}

static int build_sections(int parent)
{
    int wide = (int)((int64_t)g.fb.width * 100 / g.scale_percent) >= WIDE_MIN_W;
    size_t left = 0, right = 0, columns = 0;

    if (!wide)
        return add_fit_section(parent) != 0 || add_icon_section(parent) != 0 ||
                       add_decode_section(parent) != 0 ? -1 : 0;
    if (add_container(parent, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(2 * MARGIN),
                      RMGUI_LAYOUT_ALIGN_STRETCH, &columns) != 0 ||
        add_container_flex((int)columns, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP),
                           RMGUI_LAYOUT_ALIGN_STRETCH, 1, &left) != 0 ||
        add_container_flex((int)columns, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP),
                           RMGUI_LAYOUT_ALIGN_STRETCH, 1, &right) != 0)
        return -1;
    return add_fit_section((int)left) != 0 || add_decode_section((int)left) != 0 ||
                   add_icon_section((int)right) != 0
               ? -1
               : 0;
}

static void sync_size_buttons(void)
{
    if (im.cell_size == 0)
        im.buttons[CELL_NARROWER].states |= RMGUI_STYLE_STATE_DISABLED;
    else
        im.buttons[CELL_NARROWER].states &= (uint8_t)~RMGUI_STYLE_STATE_DISABLED;
    if (im.cell_size == CELL_SIZES - 1)
        im.buttons[CELL_WIDER].states |= RMGUI_STYLE_STATE_DISABLED;
    else
        im.buttons[CELL_WIDER].states &= (uint8_t)~RMGUI_STYLE_STATE_DISABLED;
}

static int build_image_view(int parent)
{
    rmgui_layout_node_t viewport = node_new(node_id(image_tag(), CELL_VIEWPORT),
                                            RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_layout_node_t body = node_new(node_id(image_tag(), CONTAINER_BASE - 1u),
                                        RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_scroll_t scroll;
    size_t viewport_index = 0, body_index = 0;

    if (load_artwork() != 0)
        return -1;
    memset(im.built, 0, sizeof im.built);
    im.serial = 0;
    sync_size_buttons();
    /* The page scrolls rather than paint past the sheet at a small size. */
    memset(&scroll, 0, sizeof scroll);
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &im.viewport_scroll) != 0)
        return -1;
    viewport.scroll = im.viewport_scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    body.gap = dpx(ROW_GAP);
    body.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&viewport, parent, CELL_VIEWPORT, &viewport_index) != 0 ||
        node_append(&body, (int)viewport_index, &body_index) != 0)
        return -1;
    return im.mode == IMAGE_MODE_BUTTON ? add_button_section((int)body_index) :
                                         build_sections((int)body_index);
}

static int build_images(int parent)
{
    im.mode = IMAGE_MODE_IMAGES;
    return build_image_view(parent);
}

static int build_image_button(int parent)
{
    im.mode = IMAGE_MODE_BUTTON;
    return build_image_view(parent);
}

/* ---------------------------------------------------------------- paint */

static const rmgui_layout_snapshot_node_t *published(int cell)
{
    const rmgui_layout_snapshot_node_t *node;
    if (!im.built[cell])
        return NULL;
    node = rmgui_layout_snapshot_node(&g.kernel, im.nodes[cell]);
    return node != NULL && node->visible ? node : NULL;
}

static void fill_clipped(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip, rmgui_color_t color)
{
    rmgui_rect_t r = rmgui_rect_intersect(rect, clip);
    if (r.w > 0 && r.h > 0)
        showcase_rmgui_draw_fill_rect(target, prepare, r, color);
}

static void outline(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t color)
{
    fill_clipped(target, prepare, (rmgui_rect_t){r.x, r.y, r.w, 1}, clip, color);
    fill_clipped(target, prepare, (rmgui_rect_t){r.x, r.y + r.h - 1, r.w, 1}, clip, color);
    fill_clipped(target, prepare, (rmgui_rect_t){r.x, r.y, 1, r.h}, clip, color);
    fill_clipped(target, prepare, (rmgui_rect_t){r.x + r.w - 1, r.y, 1, r.h}, clip, color);
}

static void paint_checker(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip)
{
    const int square = dpx(8);
    rmgui_color_t light = rmgui_draw_blend(g.style.colors.panel, (rmgui_color_t){255, 255, 255, 36});
    int x, y;

    fill_clipped(target, prepare, rect, clip, g.style.colors.panel);
    for (y = 0; y * square < rect.h; ++y)
        for (x = 0; x * square < rect.w; ++x) {
            if ((x + y) % 2 == 0)
                continue;
            fill_clipped(target, prepare, (rmgui_rect_t){rect.x + x * square, rect.y + y * square,
                                        x * square + square > rect.w ? rect.w - x * square : square,
                                        y * square + square > rect.h ? rect.h - y * square : square},
                         clip, light);
        }
}

/* An IMAGE cell: the backdrop, the picture by rmgui_image_paint, then the
 * outline of the rect the kernel placed it in. */
static void paint_picture(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, const rmgui_fb_t *source,
                          rmgui_color_t tint, int checker)
{
    int skinned = showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                                       RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                       node->rect, node->clip) == 1;
    if (checker)
        paint_checker(target, prepare, node->rect, node->clip);
    else if (!skinned)
        fill_clipped(target, prepare, node->rect, node->clip, g.style.colors.background);
    pin_artwork(target, prepare, source, node->shape);
    ((void)SHOW(rmgui_image_paint), showcase_rmgui_image_paint)(target, prepare, source, node, node->clip, tint);
    if (!skinned)
        outline(target, prepare, node->rect, node->clip, g.style.colors.border);
    outline(target, prepare, node->image_rect, node->image_clip, g.style.colors.border_strong);
}

static void paint_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int line, const char *text,
                       int dim)
{
    int line_h = rmgui_font_line_height(body_px());
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x + dpx(INFO_PAD),
                     node->rect.y + dpx(INFO_PAD) + line * line_h, text, strlen(text), body_px(),
                     dim ? g.style.colors.text_muted : g.style.colors.text);
}

static void paint_info_box(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, node->clip) != 1) {
        fill_clipped(target, prepare, node->rect, node->clip, g.style.colors.background);
        outline(target, prepare, node->rect, node->clip, g.style.colors.border);
    }
}

static void fit_line(char *out, size_t cap, int fit)
{
    const rmgui_layout_snapshot_node_t *node = published(CELL_FIT + fit);
    const char *name =
        name_tail(name_of(IMAGE_FIT_NAMES, NAMES_COUNT(IMAGE_FIT_NAMES), (int)FIT_OF[fit]),
                  FIT_PREFIX);
    if (node == NULL) {
        (void)snprintf(out, cap, "%s: not arranged", name);
        return;
    }
    (void)snprintf(out, cap, "%-13s image_rect %d,%d %dx%d  scale %d  radius %d", name,
                   node->image_rect.x, node->image_rect.y, node->image_rect.w,
                   node->image_rect.h, node->image_scale, node->corner_radius);
}

static void paint_fit_info(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[LINE_CAP];
    int i;
    paint_info_box(target, prepare, node);
    for (i = 0; i < FITS; ++i) {
        fit_line(line, sizeof line, i);
        paint_line(target, prepare, node, i, line, 0);
    }
}

/* Whether the kernel's hit test (rmgui_layout_contains) reaches the node at
 * its corner pixel and at its centre. */
static void hit_probe(int cell, int *corner, int *centre)
{
    const rmgui_layout_snapshot_node_t *node = published(cell);
    *corner = *centre = -1;
    if (node == NULL)
        return;
    *corner = SHOW(rmgui_layout_contains)(node, node->rect.x, node->rect.y);
    *centre = rmgui_layout_contains(node, node->rect.x + node->rect.w / 2,
                                    node->rect.y + node->rect.h / 2);
}

static void paint_icon_info(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[LINE_CAP];
    int corner, centre;
    int i, used = 0;

    paint_info_box(target, prepare, node);
    line[0] = '\0';
    for (i = 0; i < ICONS; ++i) {
        hit_probe(CELL_ICON + i, &corner, &centre);
        used += snprintf(line + used, sizeof line - (size_t)used, "%s%s %d/%d", i ? "  " : "",
                         i == ICON_PLAIN ? "plain" : i == ICON_ROUNDED ? "rounded"
                                                  : i == ICON_SHAPED   ? "shaped" : "tinted",
                         corner, centre);
    }
    paint_line(target, prepare, node, 0, "hit test, corner/centre (rmgui_layout_contains):", 1);
    paint_line(target, prepare, node, 1, line, 0);
}

static void paint_asset_info(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    const rmgui_fb_t *decoded[ASSETS] = {&im.photo, &im.icon, &im.sheet};
    char line[LINE_CAP];
    int i;

    paint_info_box(target, prepare, node);
    for (i = 0; i < ASSETS; ++i) {
        if (i == 2)
            (void)snprintf(line, sizeof line, "%s %dx%d; %d frames %dx%d",
                           ASSET_NAMES[i], decoded[i]->width, decoded[i]->height,
                           FRAMES, decoded[i]->width, decoded[i]->height / FRAMES);
        else
            (void)snprintf(line, sizeof line, "%s  %zu B -> %dx%d %s", ASSET_NAMES[i],
                           ASSET_FILES[i]->length, decoded[i]->width, decoded[i]->height,
                           i == 0 ? "opaque" : "RGBA");
        paint_line(target, prepare, node, i, line, 0);
    }
    (void)snprintf(line, sizeof line, "caps %d px a side, %d px in all", IMAGE_LIMITS.max_dimension,
                   (int)IMAGE_LIMITS.max_pixels);
    paint_line(target, prepare, node, 3, line, 1);
}

static void paint_corrupt_info(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[LINE_CAP];

    paint_info_box(target, prepare, node);
    if (!im.last.made) {
        paint_line(target, prepare, node, 0, "No damaged copy decoded yet.", 1);
        (void)snprintf(line, sizeof line, "The photo shown stays %dx%d (fnv %08x).",
                       im.photo.width, im.photo.height, (unsigned)im.photo_fnv);
        paint_line(target, prepare, node, 2, line, 1);
        return;
    }
    (void)snprintf(line, sizeof line, "%s, %s: %zu bytes", ASSET_NAMES[im.last.asset],
                   DAMAGE_NAMES[im.last.damage], im.last.bytes);
    paint_line(target, prepare, node, 0, line, 0);
    (void)snprintf(line, sizeof line, "decode returned %d; destination %s",
                   im.last.status, im.last.untouched ? "untouched" : "OVERWRITTEN");
    paint_line(target, prepare, node, 1, line, 0);
    (void)snprintf(line, sizeof line, "the shown photo %s: %dx%d fnv %08x",
                   im.last.intact ? "is intact" : "CHANGED", im.photo.width, im.photo.height,
                   (unsigned)im.photo_fnv);
    paint_line(target, prepare, node, 2, line, 1);
}

static const char *state_text(unsigned states, char *out, size_t cap)
{
    size_t used = 0;
    static const struct {
        unsigned bit;
        const char *name;
    } BITS[] = {{RMGUI_STYLE_STATE_HOVER, "HOVER"}, {RMGUI_STYLE_STATE_PRESSED, "PRESSED"},
                {RMGUI_STYLE_STATE_FOCUSED, "FOCUSED"}, {RMGUI_STYLE_STATE_DISABLED, "DISABLED"}};
    size_t i;

    out[0] = '\0';
    for (i = 0; i < sizeof BITS / sizeof BITS[0]; ++i) {
        if (states & BITS[i].bit)
            used += (size_t)snprintf(out + used, cap - used, "%s%s", used ? "+" : "",
                                     BITS[i].name);
    }
    if (used == 0)
        (void)snprintf(out, cap, "none");
    return out;
}

static unsigned button_frame(void)
{
    return SHOW(rmgui_image_button_frame)(im.image_button.state.states, im.image_button.frame_count);
}

static void paint_button_info(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char line[LINE_CAP], states[48];
    rmgui_size_t natural = rmgui_image_button_measure(&im.sheet, FRAMES);

    paint_info_box(target, prepare, node);
    (void)snprintf(line, sizeof line, "measure %dx%d, %d frames, hit mask %dx%d from REST alpha",
                   natural.w, natural.h, FRAMES, im.button_mask.width, im.button_mask.height);
    paint_line(target, prepare, node, 0, line, 0);
    (void)snprintf(line, sizeof line, "states %s -> frame %u %s",
                   state_text(im.image_button.state.states, states, sizeof states),
                   button_frame(), FRAME_NAMES[button_frame()]);
    paint_line(target, prepare, node, 1, line, 0);
    (void)snprintf(line, sizeof line, "activations %d", im.activations);
    paint_line(target, prepare, node, 2, line, 0);
    paint_line(target, prepare, node, 3, "A press in a transparent corner reaches nothing.", 1);
}

static void paint_button_cell(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    if (cell == CELL_IBUTTON) {
        if (!prepare) {
            const rmgui_ui_t ui = {
                .target = target, .clip = show_scope_clip(target, node->clip),
                .theme = &g.style, .scale_percent = g.scale_percent, .skins = assets_binding()
            };
            pin_artwork(target, prepare, im.image_button.sheet, NULL);
            (void)SHOW(rmgui_image_button_draw)(&ui, &im.image_button,
                                                show_local_rect(target, node->rect));
        }
        return;
    }
    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, im.buttons[cell].states, &rs) == 0)
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, button_label(cell));
}

/* The four frames at a fraction of their size, each drawn for the state it
 * belongs to; the one the live button shows is outlined. */
static void paint_frames(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    static const rmgui_style_states_t STATES[FRAMES] = {
        RMGUI_STYLE_STATE_NORMAL, RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_DISABLED};
    rmgui_style_resolved_t rs;
    unsigned active = button_frame();
    unsigned i;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    pin_artwork(target, prepare, &im.sheet, NULL);
    for (i = 0; i < FRAMES; ++i) {
        rmgui_rect_t r = {node->rect.x + (int)i * (dpx(MINI_FRAME) + dpx(4)), node->rect.y,
                          dpx(MINI_FRAME), dpx(MINI_FRAME)};
        fill_clipped(target, prepare, r, node->clip, g.style.colors.background);
        ((void)SHOW(rmgui_image_button_paint), showcase_rmgui_image_button_paint)(
            target, prepare, &im.sheet, FRAMES, &rs, r, node->clip, STATES[i]);
        outline(target, prepare, r, node->clip,
                i == active ? g.style.colors.accent : g.style.colors.border);
    }
}

static void paint_mask(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    int skinned = showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                                       RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                                       node->rect, node->clip) == 1;
    if (!skinned)
        fill_clipped(target, prepare, node->rect, node->clip, g.style.colors.background);
    pin_artwork(target, prepare, NULL, &im.button_mask);
    ((void)SHOW(rmgui_mask_fill), showcase_rmgui_mask_fill)(target, prepare, node->rect, node->clip, &im.button_mask, g.style.colors.text);
    if (!skinned)
        outline(target, prepare, node->rect, node->clip, g.style.colors.border);
}

static void paint_cell(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (is_button(cell)) {
        paint_button_cell(target, prepare, node, cell);
        return;
    }
    if (cell >= CELL_FIT && cell < CELL_FIT + FITS) {
        paint_picture(target, prepare, node, &im.thumb, UNTINTED, 0);
        return;
    }
    if (cell >= CELL_ICON && cell < CELL_ICON + ICONS) {
        paint_picture(target, prepare, node, &im.icon, cell == CELL_ICON + ICON_TINTED ? ICON_TINT : UNTINTED, 1);
        return;
    }
    if (cell >= CELL_ASSET && cell < CELL_ASSET + ASSETS) {
        const rmgui_fb_t *source[ASSETS] = {&im.photo, &im.icon, &im.sheet};
        paint_picture(target, prepare, node, source[cell - CELL_ASSET], UNTINTED, cell != CELL_ASSET);
        return;
    }
    switch (cell) {
    case CELL_VIEWPORT:
        paint_scroll_default(target, prepare, rmgui_layout_scroll_state(&g.kernel, im.viewport_scroll),
                             node->clip, &g.style);
        break;
    case CELL_FIT_INFO:
        paint_fit_info(target, prepare, node);
        break;
    case CELL_ICON_INFO:
        paint_icon_info(target, prepare, node);
        break;
    case CELL_ASSET_INFO:
        paint_asset_info(target, prepare, node);
        break;
    case CELL_CORRUPT_INFO:
        paint_corrupt_info(target, prepare, node);
        break;
    case CELL_IBUTTON_INFO:
        paint_button_info(target, prepare, node);
        break;
    case CELL_IMASK:
        paint_mask(target, prepare, node);
        break;
    case CELL_FRAMES:
        paint_frames(target, prepare, node);
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------- input */

static int scroll_event(const rmgui_input_t *in)
{
    rmgui_input_result_t r =
        rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, im.viewport_scroll), in);
    note_result("images-scroll", r);
    return r.consumed;
}

static const char *button_name(int cell)
{
    switch (cell) {
    case CELL_NARROWER:
        return "images-narrower";
    case CELL_WIDER:
        return "images-wider";
    case CELL_CORRUPT:
        return "images-corrupt";
    case CELL_DISABLE:
        return "images-disable";
    default:
        return "images-button";
    }
}

/* Decodes a damaged copy of the next file in the cycle into a destination
 * that holds a recognisable sentinel, and records what came of it. */
static void decode_corrupt(void)
{
    const showcase_asset_t *asset = ASSET_FILES[im.attempts % ASSETS];
    int damage = (im.attempts / ASSETS) % 4;
    size_t length = asset->length;
    rmgui_fb_t dest = {7, 5, NULL};
    unsigned char *copy = malloc(length);
    int status;

    ++im.attempts;
    if (copy == NULL) {
        note_diagnostic("the IMAGES page could not copy a file to damage");
        return;
    }
    memcpy(copy, asset->bytes, length);
    switch (damage) {
    case 0:
        length /= 2;
        break;
    case 1:
        copy[0] ^= 0xFFu;
        break;
    case 2:
        copy[12] ^= 0x20u;
        break;
    default:
        length = 20;
        break;
    }
    status = decode_bytes(&dest, copy, length);
    im.last.made = 1;
    im.last.asset = (im.attempts - 1) % ASSETS;
    im.last.damage = damage;
    im.last.bytes = length;
    im.last.status = status;
    im.last.untouched = dest.width == 7 && dest.height == 5 && dest.pixels == NULL;
    im.last.intact = fnv_pixels(&im.photo) == im.photo_fnv;
    if (status == 0)
        rmgui_fb_free(&dest);
    free(copy);
    emit_value("decode", "%s %s bytes=%zu/%zu result=%d untouched=%d", ASSET_NAMES[im.last.asset],
               DAMAGE_NAMES[damage], length, asset->length, status, im.last.untouched);
}

static void report_activation(int cell)
{
    switch (cell) {
    case CELL_NARROWER:
    case CELL_WIDER:
        im.cell_size += cell == CELL_WIDER ? 1 : -1;
        sync_size_buttons();
        g.structure_dirty = 1;
        emit_value("cell", "%dx%d", CELL_W[im.cell_size], CELL_H[im.cell_size]);
        break;
    case CELL_CORRUPT:
        decode_corrupt();
        break;
    case CELL_DISABLE:
        if (!image_button_disabled()) {
            im.image_button.state.states |= RMGUI_STYLE_STATE_DISABLED;
            im.image_button.state.states &=
                (uint8_t)~(RMGUI_STYLE_STATE_PRESSED | RMGUI_STYLE_STATE_HOVER);
            im.image_button.state.capture = 0;
        } else {
            im.image_button.state.states &= (uint8_t)~RMGUI_STYLE_STATE_DISABLED;
        }
        g.structure_dirty = 1;
        emit_value("image-button", "disabled=%d frame=%u", image_button_disabled(), button_frame());
        break;
    default:
        ++im.activations;
        emit_value("image-button", "activate count=%d frame=%u", im.activations,
                   button_frame());
        break;
    }
}

static int images_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;

    if (in->kind == RMGUI_INPUT_KIND_WHEEL || cell == CELL_VIEWPORT)
        return scroll_event(in);
    if (!is_button(cell))
        return 0;
    if (cell == CELL_IBUTTON) {
        /* The sheet's alpha decides which presses, releases and hovers the
         * button hears. */
        rmgui_input_t filtered;
        SHOW(rmgui_input_shape)(&im.button_mask, node_rect(index), in, &filtered);
        r = rmgui_button_input(&im.image_button.state, node_rect(index), &filtered);
    } else {
        r = rmgui_button_input(&im.buttons[cell], node_rect(index), in);
    }
    note_result(button_name(cell), r);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        report_activation(cell);
    return r.consumed;
}

/* ------------------------------------------------------------- hotspots */

static int push_cell(const char *kind, const char *label, int cell)
{
    const rmgui_layout_snapshot_node_t *node = published(cell);
    if (node == NULL)
        return 0;
    return push_hotspot(kind, label, g.page, node->rect);
}

/*
 * images-asset (photo, icon, sheet: the decoded size), images-fit (the fit
 * and the image_rect and image_scale the kernel published), images-icon (the
 * hit test at the corner and the centre), images-corrupt / images-narrower /
 * images-wider / images-disable (the buttons) and images-button (the frame
 * the live state picks, the state set, the activation count).
 */
static int images_hotspots(void)
{
    static char asset[ASSETS][48], fit[FITS][96], icon[ICONS][48], decode[160];
    const rmgui_fb_t *decoded[ASSETS] = {&im.photo, &im.icon, &im.sheet};
    int i, corner, centre;

    if (!im.loaded || im.mode != IMAGE_MODE_IMAGES)
        return 0;
    for (i = 0; i < ASSETS; ++i) {
        (void)snprintf(asset[i], sizeof asset[i], "%s %dx%d", ASSET_NAMES[i], decoded[i]->width,
                       decoded[i]->height);
        if (push_cell("images-asset", asset[i], CELL_ASSET + i) != 0)
            return -1;
    }
    for (i = 0; i < FITS; ++i) {
        const rmgui_layout_snapshot_node_t *node = published(CELL_FIT + i);
        if (node == NULL)
            continue;
        (void)snprintf(fit[i], sizeof fit[i], "%s image=%d,%d,%d,%d scale=%d radius=%d",
                       name_tail(name_of(IMAGE_FIT_NAMES, NAMES_COUNT(IMAGE_FIT_NAMES),
                                         (int)FIT_OF[i]),
                                 FIT_PREFIX),
                       node->image_rect.x, node->image_rect.y, node->image_rect.w,
                       node->image_rect.h, node->image_scale, node->corner_radius);
        if (push_cell("images-fit", fit[i], CELL_FIT + i) != 0)
            return -1;
    }
    for (i = 0; i < ICONS; ++i) {
        hit_probe(CELL_ICON + i, &corner, &centre);
        (void)snprintf(icon[i], sizeof icon[i], "%s corner=%d centre=%d", ICON_CAPTIONS[i],
                       corner, centre);
        if (push_cell("images-icon", icon[i], CELL_ICON + i) != 0)
            return -1;
    }
    if (push_cell("images-narrower", "Narrower", CELL_NARROWER) != 0 ||
        push_cell("images-wider", "Wider", CELL_WIDER) != 0 ||
        push_cell("images-corrupt", "Decode a corrupted copy", CELL_CORRUPT) != 0)
        return -1;
    (void)snprintf(decode, sizeof decode,
                   "attempts=%d result=%d untouched=%d intact=%d photo=%dx%d fnv=%08x caps=%d,%d",
                   im.attempts, im.last.status, im.last.untouched, im.last.intact,
                   im.photo.width, im.photo.height, (unsigned)im.photo_fnv,
                   IMAGE_LIMITS.max_dimension, (int)IMAGE_LIMITS.max_pixels);
    return push_cell("images-decode", decode, CELL_CORRUPT_INFO);
}

static int image_button_hotspots(void)
{
    static char button[160];
    char states[48];
    if (!im.loaded || im.mode != IMAGE_MODE_BUTTON)
        return 0;
    if (push_cell("images-disable", "Disable", CELL_DISABLE) != 0)
        return -1;
    (void)snprintf(button, sizeof button,
                   "frame=%u state=%s count=%d disabled=%d mask=%dx%d measure=%dx%d decoded=%s",
                   button_frame(),
                   state_text(im.image_button.state.states, states, sizeof states),
                   im.activations, image_button_disabled(), im.button_mask.width, im.button_mask.height,
                   rmgui_image_button_measure(&im.sheet, FRAMES).w,
                   rmgui_image_button_measure(&im.sheet, FRAMES).h,
                   im.last.made ? (im.last.status == 0 ? "accepted" : "refused") : "none");
    return push_cell("images-button", button, CELL_IBUTTON);
}

/* The buttons forget their hover, press and focus; everything else the page
 * decoded or counted stays until images_release. */
static void leave_images(void)
{
    memset(im.buttons, 0, sizeof im.buttons);
    im.image_button.state = (rmgui_button_t){
        .states = (uint8_t)(im.image_button.state.states & RMGUI_STYLE_STATE_DISABLED)
    };
    sync_size_buttons();
    memset(im.built, 0, sizeof im.built);
    im.mode = IMAGE_MODE_NONE;
}

const page_hooks_t IMAGES_PAGE = {build_images, paint_cell, images_event, images_hotspots,
                                  leave_images, NULL, NULL, NULL};

const page_hooks_t IMAGE_BUTTON_TOPIC = {build_image_button, paint_cell, images_event,
                                        image_button_hotspots, leave_images, NULL, NULL, NULL};
