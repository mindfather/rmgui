/*
 * rmgui_showcase_page_about.c — the ABOUT exhibit page: the linked archive's
 * version and ABI beside the headers', the builtin declaration, the style
 * schema's census and sections, the vocabulary sizes and every public value
 * macro. Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Readout rows are ROLE_EXHIBIT text nodes. A row records the identifiers it
 * names only when painted whole (visible, not clipped, not ellipsized).
 * Directory buttons navigate to live demonstrations from the page table.
 * Calls are recorded where they run (SHOW), at build.
 */
#include "rmgui_showcase_internal.h"
#include <rmgui/target_native_geometry.h>
#include <rmgui/target_native_effects.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* What painting a row whole records. */
typedef enum {
    ROW_HEADING,    /* nothing: a panel heading */
    ROW_READOUT,    /* nothing: the calls it reports were recorded at build */
    ROW_LIMIT,      /* LIMITS[arg] */
    ROW_VOCABULARY, /* VOCABULARY[arg] */
    ROW_FIELD_KIND, /* the rmgui_style_field_kind_t arg */
    ROW_SPRING,     /* named spring preset */
    ROW_SECTION,    /* the rmgui_style_section_t arg, and the class `served` */
    ROW_LINK
} row_kind_t;

/* Cells are the rows in build order; containers take ids above them. */
#define ABOUT_CELLS 160u
#define PANEL_GAP 16
#define LIMIT_COLUMNS 3
#define ABOUT_VIEWPORT_CELL (-1)

#define SECTION_PREFIX (sizeof "RMGUI_STYLE_SECTION_" - 1u)
#define CLASS_PREFIX (sizeof "RMGUI_STYLE_CLASS_" - 1u)

/* The enum sizes: each is the count of its type's constants. */
static const limit_t VOCABULARY[] = {
    LIMIT(RMGUI_STYLE_CLASS_COUNT), LIMIT(RMGUI_STYLE_SECTION_COUNT),
    LIMIT(RMGUI_STYLE_TEXT_COUNT), LIMIT(RMGUI_STYLE_SPRING_COUNT),
    LIMIT(RMGUI_LAYOUT_NODE_KIND_COUNT), LIMIT(RMGUI_SKIN_TARGET_COUNT),
    LIMIT(RMGUI_SKIN_PART_COUNT), LIMIT(RMGUI_STYLE_ROLE_COUNT)};

static const named_t DRAW_VALUES[] = {
    NAMED(RMGUI_TARGET_OK), NAMED(RMGUI_TARGET_CAPACITY), NAMED(RMGUI_TARGET_REFUSED),
    NAMED(RMGUI_TARGET_RESOURCE_CHANGED), NAMED(RMGUI_TARGET_STATE), NAMED(RMGUI_TARGET_INVALID),
    NAMED(RMGUI_TARGET_CPU), NAMED(RMGUI_TARGET_RECORD),
    NAMED(RMGUI_RESOURCE_PINNED_RGBA), NAMED(RMGUI_RESOURCE_PINNED_MASK),
    NAMED(RMGUI_RESOURCE_SNAPSHOT_RGBA), NAMED(RMGUI_RESOURCE_GLYPH),
    NAMED(RMGUI_RESOURCE_SUBSTREAM), NAMED(RMGUI_RESOURCE_CAPTURE_RGBA),
    NAMED(RMGUI_CMD_REPLACE), NAMED(RMGUI_CMD_RECT), NAMED(RMGUI_CMD_PIXEL),
    NAMED(RMGUI_CMD_HLINE), NAMED(RMGUI_CMD_VLINE), NAMED(RMGUI_CMD_OUTLINE),
    NAMED(RMGUI_CMD_ROUNDED), NAMED(RMGUI_CMD_LINE), NAMED(RMGUI_CMD_VGRAD),
    NAMED(RMGUI_CMD_AA_DISC), NAMED(RMGUI_CMD_AA_RING), NAMED(RMGUI_CMD_AA_LINE),
    NAMED(RMGUI_CMD_AA_POLYGON), NAMED(RMGUI_CMD_BLIT), NAMED(RMGUI_CMD_BLIT_SCALED),
    NAMED(RMGUI_CMD_BLIT_STRETCH), NAMED(RMGUI_CMD_BLIT_FILTERED),
    NAMED(RMGUI_CMD_BLIT_MASKED), NAMED(RMGUI_CMD_BLIT_SHAPED), NAMED(RMGUI_CMD_NINE),
    NAMED(RMGUI_CMD_TILE), NAMED(RMGUI_CMD_GLYPH), NAMED(RMGUI_CMD_LAYER),
    NAMED(RMGUI_CMD_COMPOSITE), NAMED(RMGUI_CMD_GRADIENT_LINEAR),
    NAMED(RMGUI_CMD_GRADIENT_RADIAL), NAMED(RMGUI_CMD_STROKE_ROUNDED),
    NAMED(RMGUI_CMD_GLOW_ROUNDED), NAMED(RMGUI_CMD_FRAME_SHADOW),
    NAMED(RMGUI_CMD_LAYER_SHADOW), NAMED(RMGUI_CMD_BACKDROP_RADIAL),
    NAMED(RMGUI_CMD_BACKDROP_NOISE), NAMED(RMGUI_CMD_BACKDROP_TILE),
    NAMED(RMGUI_CMD_EMBOSS), NAMED(RMGUI_CMD_PARTICLES), NAMED(RMGUI_CMD_MASK_FILL),
    NAMED(RMGUI_CMD_INVERT), NAMED(RMGUI_CMD_CAPTURE), NAMED(RMGUI_CMD_NINE_SHADE),
    NAMED(RMGUI_CMD_TILE_SHADE), NAMED(RMGUI_CMD_AA_ELLIPSE),
    NAMED(RMGUI_CMD_IMAGE_BLUR), NAMED(RMGUI_CMD_BACKDROP_BLUR), NAMED(RMGUI_CMD_GLYPH_RUN),
    NAMED(RMGUI_CMD_COUNT),
    NAMED(RMGUI_COMPOSITE_IMAGE), NAMED(RMGUI_COMPOSITE_SUBSTREAM)
};

static int layout_binding_probe(rmgui_font_metrics_t *metrics)
{
    static RMGUI_LAYOUT_STORAGE(storage, 1, 0, 0, 0, 16, 0, 2);
    rmgui_layout_t layout;
    rmgui_layout_node_t text = {
        .id = 1, .kind = RMGUI_LAYOUT_NODE_KIND_TEXT, .font_px = 12,
        .overflow = RMGUI_LAYOUT_OVERFLOW_ELLIPSIS, .text = "A long line of text"};
    const rmgui_rect_t box = {0, 0, 32, 16};
    size_t root;
    if (rmgui_layout_init(&layout, &storage.storage) != 0 ||
        rmgui_layout_add_root(&layout, &text, &root) != 0)
        return 0;
    /* With no scratch, a measure-only provider cannot fit an ellipsis
     * prefix. Explicitly attaching a matching prefix provider enables it. */
    SHOW(rmgui_layout_set_text_measure)(&layout, rmgui_font_metrics_measure_layout, metrics);
    int refused = rmgui_layout_arrange(&layout, root, box) == -1;
    SHOW(rmgui_layout_set_text_prefix)(&layout, rmgui_font_metrics_measure_prefix);
    if (rmgui_layout_arrange(&layout, root, box) != 0)
        return 0;
    const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&layout, root);
    if (!node->text_ellipsis || node->text_metrics)
        return 0;
    /* Install the callbacks and paint cache together for the same box. */
    SHOW(rmgui_layout_set_text_binding)(&layout, &(rmgui_layout_text_binding_t){
        .measure = rmgui_font_metrics_measure_layout,
        .prefix = rmgui_font_metrics_measure_prefix, .userdata = metrics, .metrics = metrics
    });
    if (rmgui_layout_arrange(&layout, root, box) != 0)
        return 0;
    node = rmgui_layout_snapshot_node(&layout, root);
    return refused && node->text_ellipsis && node->text_metrics == metrics;
}

/* The shaping cache, prepared snapshots and retained-mask layer path each
 * agree exactly with the call they refine. */
static int metrics_prepare_probe(void)
{
    static unsigned char ink_px[16 * 16 * 4], cached_px[16 * 16 * 4],
        target_px[16 * 16 * 4], plain_px[16 * 16 * 4], layer_px[16 * 16 * 4],
        prepared_px[4 * 4 * 4];
    rmgui_fb_t ink = {16, 16, ink_px}, cached = {16, 16, cached_px},
        via_target = {16, 16, target_px}, plain = {16, 16, plain_px},
        layered = {16, 16, layer_px}, prepared = {0};
    static rmgui_font_metrics_t metrics;
    rmgui_rect_t whole = {0, 0, 16, 16};
    rmgui_color_t paper = {20, 30, 50, 255}, pen = {230, 200, 40, 255};
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    rmgui_layer_t layer = {0};
    rmgui_fb_clear(&ink, paper);
    rmgui_fb_clear(&cached, paper);
    rmgui_fb_clear(&via_target, paper);
    rmgui_fb_clear(&plain, paper);
    rmgui_fb_clear(&layered, paper);
    SHOW(rmgui_font_metrics_init)(&metrics, &g.font);
    rmgui_font_draw(&g.font, &ink, whole, 1, 1, "Ag", 2, 12, pen);
    SHOW(rmgui_font_draw_with_metrics)(&g.font, &metrics, &cached, whole,
        1, 1, "Ag", 2, 12, pen);
    rmgui_target_t cpu_target = rmgui_target_cpu(&via_target);
    SHOW(rmgui_font_draw_with_metrics_to)(&g.font, &metrics, &cpu_target, whole,
        1, 1, "Ag", 2, 12, pen);
    int equal = memcmp(ink_px, cached_px, sizeof ink_px) == 0 &&
        memcmp(ink_px, target_px, sizeof ink_px) == 0 &&
        sizeof metrics.pairs / sizeof metrics.pairs[0] == RMGUI_FONT_METRICS_PAIRS &&
        sizeof metrics.tokens / sizeof metrics.tokens[0] == RMGUI_FONT_METRICS_TOKENS;
    int width = 0, height = 0, prefix_width = 0, prefix_height = 0;
    rmgui_text_prefix_cursor_t cursor = {0};
    equal &= SHOW(rmgui_font_metrics_measure_layout)(&metrics, "Ag", 12, 0,
        &width, &height) == 0 &&
        SHOW(rmgui_font_metrics_measure_prefix)(&metrics, "Ag", 2, 0, 2, 12,
        &cursor, &prefix_width, &prefix_height) == 0 &&
        width == prefix_width && height == prefix_height;
    equal &= layout_binding_probe(&metrics);
    equal &= SHOW(rmgui_image_prepare)(&prepared, &ink, whole, 4, 4, 1,
        prepared_px, sizeof prepared_px) == 0 && prepared.width == 4;
    rmgui_target_t parent = rmgui_target_cpu(&layered), plain_parent = rmgui_target_cpu(&plain);
    rmgui_target_t child = rmgui_target_cpu(&ink);
    equal &= SHOW(rmgui_layer_composite_cached_to)(&layer, &parent, &child, whole,
        whole, &transform, NULL) == 0 &&
        rmgui_layer_composite_to(&plain_parent, &child, whole, whole, &transform, NULL) == 0 &&
        memcmp(layer_px, plain_px, sizeof layer_px) == 0;
    return equal;
}

static int draw_contract_probe(void)
{
    static struct {
        rmgui_draw_command_t commands[16];
        unsigned char payload[4096];
        rmgui_draw_resource_t resources[12];
        rmgui_draw_command_t child_commands[2];
        unsigned char child_payload[64];
        rmgui_draw_resource_t child_resources[1];
        unsigned char source_pixels[16], output_pixels[16], expected_pixels[16], captured_pixels[4];
        unsigned char coverage;
    } storage;
    rmgui_draw_stream_t stream = {
        .commands = storage.commands, .command_capacity = 16,
        .payload = storage.payload, .payload_capacity = sizeof storage.payload,
        .resources = storage.resources, .resource_capacity = 12
    };
    rmgui_draw_stream_t child_stream = {
        .commands = storage.child_commands, .command_capacity = 2,
        .payload = storage.child_payload, .payload_capacity = sizeof storage.child_payload,
        .resources = storage.child_resources, .resource_capacity = 1
    };
    rmgui_fb_t source = {2, 2, storage.source_pixels};
    rmgui_fb_t output = {2, 2, storage.output_pixels};
    rmgui_fb_t expected = {2, 2, storage.expected_pixels};
    rmgui_fb_t captured = {1, 1, storage.captured_pixels};
    rmgui_mask_t mask = {0}, stamped_mask = {0};
    rmgui_source_stamp_t source_stamp = {1, 1}, mask_stamp = {2, 1};
    rmgui_rect_t whole = {0, 0, 2, 2};
    rmgui_target_t cpu = SHOW(rmgui_target_cpu)(&expected);
    rmgui_target_t target = SHOW(rmgui_target_record)(&stream, 2, 2);
    rmgui_target_t child = rmgui_target_record(&child_stream, 1, 1);
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    unsigned char scratch[256];
    rmgui_target_basic_args_t basic = {.color = {10, 30, 80, 255}};
    uint32_t identity = 1;
    int equal = 0;
    storage.coverage = 255;
    if (rmgui_mask_alloc(&mask, 1, 1) != 0 || rmgui_mask_alloc(&stamped_mask, 1, 1) != 0)
        goto done;
    mask.coverage[0] = 255;
    stamped_mask.coverage[0] = 255;
    rmgui_fb_clear(&source, (rmgui_color_t){32, 64, 96, 255});
    if (SHOW(rmgui_font_prepare_to)(&g.font, &target, "A", 1, 14) != 0)
        goto done;
    rmgui_draw_command_t *command = SHOW(rmgui_target_command)(&target, RMGUI_CMD_REPLACE);
    if (command == NULL)
        goto done;
    command->rect = whole;
    command->clip = whole;
    memcpy(command->data, &basic, sizeof basic);
    if (SHOW(rmgui_target_payload)(&target, &identity, sizeof identity, _Alignof(uint32_t)) == SIZE_MAX ||
        SHOW(rmgui_target_source)(&target, &source, 1) == UINT32_MAX ||
        SHOW(rmgui_target_mask)(&target, &mask) == UINT32_MAX ||
        SHOW(rmgui_target_source_stamped)(&target, &source, &source_stamp) == UINT32_MAX ||
        SHOW(rmgui_target_mask_stamped)(&target, &stamped_mask, &mask_stamp) == UINT32_MAX ||
        SHOW(rmgui_target_glyph)(&target, 1, 1, 1, &storage.coverage, 1, 1, 1, 0, 0) == UINT32_MAX ||
        SHOW(rmgui_target_find_glyph)(&target, 1, 1, 1) == UINT32_MAX)
        goto done;
    rmgui_fb_clear_to(&cpu, basic.color);
    rmgui_fb_blit_to(&cpu, &source, 0, 0);
    rmgui_fb_blit_to(&target, &source, 0, 0);
    SHOW(rmgui_capture_to)(&target, (rmgui_rect_t){0, 0, 1, 1}, &captured);
    SHOW(rmgui_invert_to)(&target, whole, whole);
    rmgui_invert_to(&cpu, whole, whole);
    rmgui_draw_fill_rect_to(&child, (rmgui_rect_t){0, 0, 1, 1},
        (rmgui_color_t){20, 40, 60, 255});
    if (SHOW(rmgui_layer_composite_to)(&target, &child, (rmgui_rect_t){0, 0, 1, 1},
        whole, &transform, NULL) != 0)
        goto done;
    rmgui_draw_fill_rect_to(&cpu, (rmgui_rect_t){0, 0, 1, 1},
        (rmgui_color_t){20, 40, 60, 255});
    SHOW(rmgui_draw_aa_ellipse)(&expected, whole,
        (rmgui_draw_point_t){65536, 65536}, 49152, 32768,
        (rmgui_color_t){200, 90, 30, 181}, RMGUI_DRAW_MODE_OVER);
    SHOW(rmgui_draw_aa_ellipse_to)(&target, whole,
        (rmgui_draw_point_t){65536, 65536}, 49152, 32768,
        (rmgui_color_t){200, 90, 30, 181}, RMGUI_DRAW_MODE_OVER);
    rmgui_blur_desc_t blur = {
        .source_rect = whole, .rect = whole, .clip = whole, .mask = whole,
        .sigma = 0.5f, .tint = {255, 255, 255, 255}
    };
    rmgui_composite_source_t blur_source = {
        .kind = RMGUI_COMPOSITE_IMAGE, .value.image = &source
    };
    if (SHOW(rmgui_blur_scratch_size)(2, 2, blur.sigma) > sizeof scratch ||
        SHOW(rmgui_image_blur_to)(&cpu, &blur_source, &blur, scratch, sizeof scratch) != 0 ||
        rmgui_image_blur_to(&target, &blur_source, &blur, NULL, 0) != 0 ||
        SHOW(rmgui_backdrop_blur_to)(&cpu, &blur, scratch, sizeof scratch) != 0 ||
        rmgui_backdrop_blur_to(&target, &blur, NULL, 0) != 0)
        goto done;
    if (SHOW(rmgui_target_finish)(&stream) == RMGUI_TARGET_OK &&
        SHOW(rmgui_target_submit)(&stream, &output, scratch, sizeof scratch) == RMGUI_TARGET_OK)
        equal = memcmp(output.pixels, expected.pixels, sizeof storage.output_pixels) == 0 &&
            memcmp(captured.pixels, source.pixels, sizeof storage.captured_pixels) == 0;
done:
    SHOW(rmgui_target_discard)(&stream);
    rmgui_target_discard(&child_stream);
    rmgui_mask_free(&mask);
    rmgui_mask_free(&stamped_mask);
    target = rmgui_target_record(&stream, 2, 2);
    SHOW(rmgui_target_refuse)(&target, "ABOUT intentional unsupported-operation diagnostic");
    equal &= rmgui_target_finish(&stream) == RMGUI_TARGET_REFUSED;
    rmgui_target_discard(&stream);
    return equal;
}
static struct {
    row_kind_t kind;
    int arg;
    int served; /* ROW_SECTION: the class it styles, -1 for a token group */
} rows[ABOUT_CELLS];
static unsigned row_count;
static unsigned box_count;
static rmgui_button_t links[ABOUT_CELLS];
static uint32_t about_scroll;
static size_t about_viewport;

static const struct {
    const page_hooks_t *hooks;
    const char *summary;
} discoveries[] = {
    {&INPUT_PAGE, "Clipboard, IME, gestures and large fields"},
    {&IMAGE_FORMATS_PAGE, "PNG, JPEG, WebP and decode limits"},
    {&LAYOUT_STORAGE_PAGE, "Caller storage, setters and damage"},
    {&STYLE_CONFIG_PAGE, "KDL / JSON, palettes and runtime classes"},
    {&A11Y_PAGE, "Semantic trees, focus and host actions"},
    {&TRACKS_PAGE, "Interruptible game UI and track mixing"},
    {&EXAMPLES_PAGE, "Editable built-in palette role data"},
    {&DRAW_PAGE, "PATHS: curves, dashes and advanced fills"},
    {&MOTION_PAGE, "Rounded shadows, glow and drag lift"},
    {&DOCKING_PAGE, "Caller-owned docking and aspect locks"},
    {&TASKBAR_PAGE, "Measured mesh arenas and loader budgets"}
};

/* One text row under `parent`, formatted into a text slot. A heading opens
 * a panel, so it keeps a panel's distance from whatever is above it. */
static int add_row(int parent, row_kind_t kind, int arg, int served,
                   const char *fmt, ...)
{
    char line[RMGUI_SHOWCASE_LINE_CAP];
    rmgui_layout_node_t node;
    va_list args;
    int slot = -1;
    const char *text;

    if (row_count >= ABOUT_CELLS)
        return -1;
    va_start(args, fmt);
    (void)vsnprintf(line, sizeof line, fmt, args);
    va_end(args);
    text = text_slot(&slot, "%s", line);
    if (slot < 0)
        return -1;
    node = node_new(node_id(TAG_EXHIBIT, row_count), RMGUI_LAYOUT_NODE_KIND_TEXT);
    node.text = text;
    /* The dense three-column limit table fits its full rows in the sheet. */
    node.font_px = body_px() - dpx(kind == ROW_LIMIT ? 3 : 2);
    /* ELLIPSIS publishes the truncation verdict the painter checks. */
    node.overflow = RMGUI_LAYOUT_OVERFLOW_ELLIPSIS;
    node.min_w = 0;
    if (kind == ROW_LINK) {
        node.kind = RMGUI_LAYOUT_NODE_KIND_BUTTON;
        node.focusable = 1;
        node.preferred_h = node.min_h = dpx(34);
        memset(&links[row_count], 0, sizeof links[row_count]);
    }
    if (kind == ROW_HEADING)
        node.mar_t = dpx(ROW_GAP);
    if (exhibit_node(&node, parent, (int)row_count, NULL) != 0)
        return -1;
    rows[row_count].kind = kind;
    rows[row_count].arg = arg;
    rows[row_count].served = served;
    ++row_count;
    return 0;
}

/* A container: an HBOX of panel columns or one VBOX column of rows. */
static int add_box(int parent, rmgui_layout_node_kind_t kind, int gap,
                   unsigned flex, size_t *out_index)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, ABOUT_CELLS + box_count++), kind);
    node.gap = gap;
    node.flex = flex;
    node.min_w = 0;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    return node_append(&node, parent, out_index);
}

static int add_columns(int parent, size_t *columns, size_t count)
{
    size_t band = 0;
    size_t i;
    if (add_box(parent, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(PANEL_GAP), 0, &band) != 0)
        return -1;
    for (i = 0; i < count; ++i) {
        if (add_box((int)band, RMGUI_LAYOUT_NODE_KIND_VBOX, 0, 1, &columns[i]) != 0)
            return -1;
    }
    return 0;
}

static int add_version(int column)
{
    const char *version = SHOW(rmgui_version)();
    int abi = SHOW(rmgui_abi_version)();
    int string_match = strcmp(version, RMGUI_VERSION_STRING) == 0;
    int abi_match = abi == RMGUI_ABI_VERSION;

    return add_row(column, ROW_HEADING, 0, -1,
                   "Version: linked archive beside the headers") ||
           add_row(column, ROW_READOUT, 0, -1,
                   "rmgui_version() \"%s\" %s RMGUI_VERSION_STRING", version,
                   string_match ? "==" : "!=") ||
           add_row(column, ROW_READOUT, 0, -1,
                   "rmgui_abi_version() %d %s RMGUI_ABI_VERSION", abi,
                   abi_match ? "==" : "!=") ||
           add_row(column, ROW_READOUT, 0, -1, "match=%d",
                   string_match && abi_match)
               ? -1
               : 0;
}

static int add_builtin(int column)
{
    const rmgui_style_snapshot_t *builtin = SHOW(rmgui_style_builtin)();
    static char document[RMGUI_STYLE_DEFAULT_MAX_BYTES];
    static rmgui_style_snapshot_t decoded;
    rmgui_color_t comment;
    char error[RMGUI_STYLE_ERROR_CAP];
    int valid = SHOW(rmgui_style_validate)(builtin, error, sizeof error);
    size_t bytes = SHOW(rmgui_style_encode_kdl)(builtin, NULL, 0);
    int decoded_ok;
    size_t palette_bytes = SHOW(rmgui_style_palette_encode_kdl)(&g.assets.palette, NULL, 0);
    int syntax_ok = SHOW(rmgui_style_palette_syntax)(
        &g.assets.palette, RMGUI_STYLE_SYNTAX_COMMENT, &comment);

    (void)rmgui_style_encode_kdl(builtin, document, sizeof document);
    decoded_ok = SHOW(rmgui_style_decode_kdl)(document, bytes, 0, &decoded, error, sizeof error);

    return add_row(column, ROW_HEADING, 0, -1,
                   "Builtin declaration: rmgui_style_builtin()") ||
           add_row(column, ROW_READOUT, 0, -1, "validate -> %d%s%s", valid,
                   valid == 0 ? "" : ": ", valid == 0 ? "" : error) ||
           add_row(column, ROW_READOUT, 0, -1, "KDL encode %zu bytes; decode -> %d",
                   bytes, decoded_ok) ||
           add_row(column, ROW_READOUT, 0, -1, "Palette encode %zu bytes; comment %u,%u,%u (%d)",
                   palette_bytes, comment.r, comment.g, comment.b, syntax_ok) ||
           add_row(column, ROW_READOUT, 0, -1, "RESET source is the starting preset: %s",
                   memcmp(&g.baseline, preset_declaration(), sizeof g.baseline) == 0
                       ? "yes"
                       : "no")
               ? -1
               : 0;
}

static int add_vocabulary(int column)
{
    size_t i;
    if (add_row(column, ROW_HEADING, 0, -1, "Vocabulary sizes") != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(VOCABULARY); ++i) {
        if (add_row(column, ROW_VOCABULARY, (int)i, -1, "%s = %lld",
                    VOCABULARY[i].name, VOCABULARY[i].value) != 0)
            return -1;
    }
    return 0;
}

/* The census tallies every schema row; `sections` receives the per-section
 * counts for the sections panel's cross-check. */
static int add_census(int column, size_t sections[RMGUI_STYLE_SECTION_COUNT])
{
    size_t total = SHOW(rmgui_style_schema_field_count)();
    size_t kinds[NAMES_COUNT(STYLE_FIELD_KIND_NAMES)] = {0};
    size_t literal = 0;
    size_t palette = 0;
    size_t i;

    for (i = 0; i < total; ++i) {
        const rmgui_style_field_t *row = SHOW(rmgui_style_schema_field)(i);
        if (row == NULL)
            return -1;
        if (row->kind < NAMES_COUNT(kinds))
            ++kinds[row->kind];
        if (row->section < RMGUI_STYLE_SECTION_COUNT)
            ++sections[row->section];
        literal += (row->flags & RMGUI_STYLE_FIELD_LITERAL) != 0;
        palette += (row->flags & RMGUI_STYLE_FIELD_PALETTE) != 0;
    }
    if (add_row(column, ROW_HEADING, 0, -1,
                "Schema census: %zu rows by schema_field(i)", total) != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(kinds); ++i) {
        int kind = STYLE_FIELD_KIND_NAMES[i].value;
        if (add_row(column, ROW_FIELD_KIND, kind, -1, "%s: %zu",
                    STYLE_FIELD_KIND_NAMES[i].name, kinds[i]) != 0)
            return -1;
    }
    return add_row(column, ROW_READOUT, 0, -1, "flag LITERAL: %zu rows",
                   literal) ||
           add_row(column, ROW_READOUT, 0, -1, "flag PALETTE: %zu rows",
                   palette)
               ? -1
               : 0;
}

/* The class whose template is `section`, -1 for a token group. */
static int class_served(rmgui_style_section_t section)
{
    int c;
    for (c = 0; c < RMGUI_STYLE_CLASS_COUNT; ++c) {
        if (SHOW(rmgui_style_schema_class_section)((rmgui_style_class_t)c) ==
            section)
            return c;
    }
    return -1;
}

static int add_sections(int column,
                        const size_t census[RMGUI_STYLE_SECTION_COUNT])
{
    size_t i;
    if (add_row(column, ROW_HEADING, 0, -1,
                "Sections: KDL name, rows, class styled") != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(STYLE_SECTION_NAMES); ++i) {
        rmgui_style_section_t section =
            (rmgui_style_section_t)STYLE_SECTION_NAMES[i].value;
        size_t count = 0;
        int served = class_served(section);
        (void)SHOW(rmgui_style_schema_section_fields)(section, &count);
        if (add_row(column, ROW_SECTION, (int)section, served, "%s \"%s\" %zu%s %s",
                    name_tail(STYLE_SECTION_NAMES[i].name, SECTION_PREFIX),
                    SHOW(rmgui_style_schema_section_name)(section), count,
                    count == census[section] ? "" : " (census differs)",
                    served < 0
                        ? (section == RMGUI_STYLE_SECTION_DESKTOP ? "desktop" : "shared")
                        : name_tail(name_of(STYLE_CLASS_NAMES,
                                            NAMES_COUNT(STYLE_CLASS_NAMES), served),
                                    CLASS_PREFIX)) != 0)
            return -1;
    }
    return 0;
}

/* Paint each named spring preset, not just the number of presets. */
static int add_springs(int column)
{
    size_t i;
    if (add_row(column, ROW_HEADING, 0, -1, "Motion spring presets") != 0)
        return -1;
    for (i = 0; i < NAMES_COUNT(STYLE_SPRING_NAMES); ++i)
        if (add_row(column, ROW_SPRING, STYLE_SPRING_NAMES[i].value, -1,
                    "%s", STYLE_SPRING_NAMES[i].name) != 0)
            return -1;
    return 0;
}

/* Every value macro, name order, split top to bottom over the columns. */
static int add_limits(int about)
{
    size_t columns[LIMIT_COLUMNS];
    size_t per_column = (LIMIT_ROWS + LIMIT_COLUMNS - 1) / LIMIT_COLUMNS;
    size_t i;

    if (add_row(about, ROW_HEADING, 0, -1,
                "Limits: every public value macro, printed from the macro "
                "itself (%d)",
                LIMIT_ROWS) != 0 ||
        add_columns(about, columns, LIMIT_COLUMNS) != 0)
        return -1;
    for (i = 0; i < LIMIT_ROWS; ++i) {
        int column = (int)columns[i / per_column];
        int added = LIMITS[i].text != NULL
                        ? add_row(column, ROW_LIMIT, (int)i, -1, "%s = \"%s\"",
                                  LIMITS[i].name, LIMITS[i].text)
                        : add_row(column, ROW_LIMIT, (int)i, -1, "%s = %lld",
                                  LIMITS[i].name, LIMITS[i].value);
        if (added != 0)
            return -1;
    }
    return 0;
}

static int add_discoveries(int parent)
{
    size_t columns[2];
    if (add_paragraph(parent,
            "Explore the new capabilities in 0.10.0: choose a destination below, then try its live controls.",
            -1, 0, 0, 0) != 0 ||
        add_row(parent, ROW_HEADING, 0, -1, "New in 0.10.0 · click to explore") != 0 ||
        add_columns(parent, columns, 2) != 0)
        return -1;
    for (size_t i = 0; i < NAMES_COUNT(discoveries); ++i) {
        for (int page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
            if (PAGES[page].hooks != discoveries[i].hooks)
                continue;
            if (add_row((int)columns[i % 2], ROW_LINK, page, -1, "%s: %s",
                    PAGES[page].name, discoveries[i].summary) != 0)
                return -1;
            break;
        }
    }
    return 0;
}

static int build_about(int parent)
{
    size_t about = 0;
    size_t panels[3];
    size_t census[RMGUI_STYLE_SECTION_COUNT] = {0};

    int record_equal = draw_contract_probe() & metrics_prepare_probe();
    (void)exhibit("RMGUI_FONT_METRICS_PAIRS");
    (void)exhibit("RMGUI_FONT_METRICS_PROBES");
    (void)exhibit("RMGUI_FONT_METRICS_TOKENS");
    (void)exhibit("RMGUI_VERIFY_PINNED_SOURCES");
    for (size_t i = 0; i < NAMES_COUNT(DRAW_VALUES); ++i)
        (void)exhibit(DRAW_VALUES[i].name);
    (void)exhibit("RMGUI_TARGET_LAYER_DEPTH_MAX");
    row_count = 0;
    box_count = 0;
    {
        rmgui_layout_node_t viewport = node_new(node_id(TAG_EXHIBIT, 1024),
            RMGUI_LAYOUT_NODE_KIND_SCROLL);
        rmgui_scroll_t scroll = {0};
        scroll.axes = RMGUI_SCROLL_AXES_Y;
        scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
        if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll,
                &about_scroll) != 0)
            return -1;
        viewport.scroll = about_scroll;
        viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
        viewport.flex = 1;
        viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
        if (exhibit_node(&viewport, parent, ABOUT_VIEWPORT_CELL, &about_viewport) != 0)
            return -1;
        parent = (int)about_viewport;
    }
    if (add_box(parent, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(ROW_GAP), 0, &about) != 0 ||
        add_discoveries((int)about) != 0 ||
        add_columns((int)about, panels, 3) != 0 ||
        add_version((int)panels[0]) != 0 ||
        add_builtin((int)panels[0]) != 0 ||
        add_vocabulary((int)panels[1]) != 0 ||
        add_census((int)panels[1], census) != 0 ||
        add_sections((int)panels[2], census) != 0 ||
        add_springs((int)panels[0]) != 0 ||
        add_row((int)panels[0], ROW_READOUT, 0, -1,
            "Bounded RECORD: byte-equal=%d commands=%d scopes=%d", record_equal,
            RMGUI_CMD_COUNT, RMGUI_TARGET_LAYER_DEPTH_MAX) != 0)
        return -1;
    return add_limits((int)about);
}

/* What row `cell` names, recorded once it has been painted whole. */
static void record_row(unsigned cell)
{
    switch (rows[cell].kind) {
    case ROW_LIMIT:
        (void)exhibit(LIMITS[rows[cell].arg].name);
        break;
    case ROW_VOCABULARY:
        (void)exhibit(VOCABULARY[rows[cell].arg].name);
        if (strcmp(VOCABULARY[rows[cell].arg].name, "RMGUI_SKIN_PART_COUNT") == 0) {
            int part;
            for (part = RMGUI_SKIN_PART_SHADOW; part < RMGUI_SKIN_PART_COUNT; ++part)
                (void)named(SKIN_PART_NAMES, RMGUI_SKIN_PART_COUNT, part);
        }
        break;
    case ROW_FIELD_KIND:
        (void)named(STYLE_FIELD_KIND_NAMES, NAMES_COUNT(STYLE_FIELD_KIND_NAMES),
                    rows[cell].arg);
        break;
    case ROW_SPRING:
        (void)named(STYLE_SPRING_NAMES, NAMES_COUNT(STYLE_SPRING_NAMES),
                    rows[cell].arg);
        break;
    case ROW_SECTION:
        (void)named(STYLE_SECTION_NAMES, NAMES_COUNT(STYLE_SECTION_NAMES),
                    rows[cell].arg);
        if (rows[cell].served >= 0)
            (void)named(STYLE_CLASS_NAMES, NAMES_COUNT(STYLE_CLASS_NAMES),
                        rows[cell].served);
        break;
    case ROW_HEADING:
    case ROW_READOUT:
    default:
        break;
    }
}

static void paint_about(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                        int cell)
{
    rmgui_layout_node_t declared = node_declared(index);
    if (cell == ABOUT_VIEWPORT_CELL) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, about_scroll), node->clip, &g.style);
        return;
    }

    if (cell < 0 || (unsigned)cell >= row_count || declared.text == NULL)
        return;
    if (rows[cell].kind == ROW_LINK) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, links[cell].states, &style) == 0) {
            style.font_px = declared.font_px;
            showcase_rmgui_button_paint(target, prepare, &g.font, &style,
                node->rect, node->clip, declared.text);
        }
        return;
    }
    showcase_rmgui_paint_paragraph(target, prepare, &g.font, node, declared.text, declared.font_px,
                          rows[cell].kind == ROW_HEADING ? g.style.colors.text_muted
                                                         : g.style.colors.text);
    if (node->visible && !node->clipped && !node->text_truncated &&
        !node->text_ellipsis)
        record_row((unsigned)cell);
}

static int about_event(size_t index, int cell, const rmgui_input_t *input)
{
    rmgui_input_result_t result;
    if (cell == ABOUT_VIEWPORT_CELL || input->kind == RMGUI_INPUT_KIND_WHEEL) {
        result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, about_scroll), input);
        note_result("about-scroll", result);
        return result.consumed;
    }
    if (cell < 0 || (unsigned)cell >= row_count || rows[cell].kind != ROW_LINK)
        return 0;
    result = rmgui_button_input(&links[cell], node_rect(index), input);
    note_result("about-destination", result);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        return rmgui_showcase_select_page(rows[cell].arg) == 0;
    return result.consumed;
}

static int about_hotspots(void)
{
    static char names[ABOUT_CELLS][32];
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    for (size_t i = 0; i < snapshot->node_count; ++i) {
        int cell = g.roles[i].cell;
        if (g.roles[i].role != ROLE_EXHIBIT || cell < 0 ||
            (unsigned)cell >= row_count || rows[cell].kind != ROW_LINK)
            continue;
        (void)snprintf(names[cell], sizeof names[cell], "about-page-%d", rows[cell].arg);
        if (push_hotspot(names[cell], PAGES[rows[cell].arg].name, g.page,
                snapshot->nodes[i].rect) != 0)
            return -1;
    }
    return push_hotspot("about-scroll", "Explore the directory and library contracts", g.page,
        node_rect(about_viewport));
}

const page_hooks_t ABOUT_PAGE = {build_about, paint_about, about_event, about_hotspots,
                                 NULL, NULL, NULL, NULL};
