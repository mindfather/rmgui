/* One caller-owned registry dispatches embedded PNG, JPEG and WebP files. Artwork
 * stays immutable until shutdown so published snapshots/recordings can pin it. */
#include "rmgui_showcase_internal.h"
#include "rmgui/image_jpeg.h"
#include "rmgui/image_webp.h"
#include "rmgui/image_svg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FORMATS 4
enum { FORMAT_LIMIT = FORMATS, FORMAT_STATUS, FORMAT_VIEWPORT, FORMAT_REVISION,
    FORMAT_JPEG, FORMAT_JPEG_NEXT, FORMAT_SVG_NEXT, FORMAT_SVG_STRICT,
    FORMAT_SVG_SIZE, FORMAT_SVG_TARGET, FORMAT_SVG_RGBA, FORMAT_SVG_VECTOR, FORMAT_SVG_STATUS };
static const char *const FORMAT_PATHS[FORMATS] = {
    "tests/fixtures/image_jpeg_showcase.png",
    "tests/fixtures/image_jpeg_baseline.jpg",
    "tests/fixtures/image_jpeg_showcase_lossy.webp",
    "tests/fixtures/image_jpeg_showcase_lossless.webp"
};
static const char *const FORMAT_NAMES[FORMATS] = {
    "PNG", "JPEG baseline", "WebP lossy", "WebP lossless"
};
static const rmgui_source_stamp_t FORMAT_STAMPS[2][FORMATS] = {
    {{UINT64_C(0x524d464d0001), 1}, {UINT64_C(0x524d464d0002), 1},
     {UINT64_C(0x524d464d0003), 1}, {UINT64_C(0x524d464d0004), 1}},
    {{UINT64_C(0x524d464d0001), 2}, {UINT64_C(0x524d464d0002), 2},
     {UINT64_C(0x524d464d0003), 2}, {UINT64_C(0x524d464d0004), 2}}
};
extern const char *const embedded_file_paths[];
extern const unsigned char *const embedded_file_bytes[];
extern const size_t embedded_file_lengths[];
extern const size_t embedded_file_count;

static struct {
    rmgui_image_codecs_t registry;
    const rmgui_image_codec_t *storage[4];
    rmgui_fb_t pixels[FORMATS], revised[FORMATS];
    rmgui_fb_t jpeg[9];
    size_t bytes[FORMATS];
    size_t nodes[FORMATS];
    size_t limit_node, revision_node;
    size_t jpeg_node, jpeg_next_node;
    size_t viewport;
    uint32_t scroll;
    rmgui_button_t limit_button, revision_button, jpeg_button, image_buttons[FORMATS];
    int limited, refusals, preserved, revision, selected, selected_result, jpeg_view;
    unsigned serial;
    int loaded;
} formats;

static const named_t SVG_ISSUE_NAMES[] = {
    NAMED(RMGUI_SVG_MALFORMED), NAMED(RMGUI_SVG_UNSUPPORTED),
    NAMED(RMGUI_SVG_STORAGE), NAMED(RMGUI_SVG_RANGE), NAMED(RMGUI_SVG_REFERENCE)
};
static const char *const SVG_NAMES[] = {"Icons / use", "Gradient scene", "Arcs / dashes", "Unsupported"};
static const char *const SVG_SOURCES[] = {
    "<svg viewBox='0 0 64 64' width='64' height='64'><defs><g id='icon'><rect x='3' y='3' width='24' height='24' rx='5'/><path d='M8 16l5 5 9-12' fill='none' stroke='white' stroke-width='3'/></g></defs><g fill='currentColor' color='royalblue'><use href='#icon'/><use href='#icon' x='30' y='30' color='coral'/></g></svg>",
    "<svg viewBox='0 0 64 64' width='64' height='64'><defs><linearGradient id='sky' gradientTransform='rotate(15 .5 .5)'><stop stop-color='navy'/><stop offset='1' stop-color='skyblue'/></linearGradient><radialGradient id='sun' fx='.3' fy='.3'><stop stop-color='white'/><stop offset='1' stop-color='gold'/></radialGradient></defs><rect width='64' height='64' fill='url(#sky)'/><circle cx='43' cy='20' r='13' fill='url(#sun)'/><path d='M0 55Q20 26 35 51T64 42V64H0Z' fill='seagreen'/></svg>",
    "<svg viewBox='0 0 64 64' width='64' height='64'><path d='M8 32A24 18 25 1 1 55 33a16 12 0 0 1-30 10' fill='none' stroke='crimson' stroke-width='3' stroke-linecap='round' stroke-dasharray='0 6 5 3'/><path d='M4 55C16 35 24 65 34 48S51 38 60 55' fill='none' stroke='navy' stroke-width='2' stroke-dasharray='4 2'/></svg>",
    "<svg viewBox='0 0 64 64' width='64' height='64'><rect x='4' y='4' width='56' height='56' fill='orange' filter='url(#blur)' clip-path='url(#clip)'/><text x='5' y='30'>Unsupported text</text></svg>"
};
static struct {
    rmgui_svg_t document;
    rmgui_svg_diagnostic_t diagnostic;
    union { max_align_t alignment; unsigned char bytes[65536]; } nodes;
    union { max_align_t alignment; unsigned char bytes[8*1024*1024]; } work;
    unsigned char pixels[384*384*4];
    rmgui_fb_t image;
    size_t controls[4], rgba_node, vector_node, status_node;
    rmgui_button_t buttons[4];
    /* Inverted so the all-zero state is strict: any nonzero initialiser would
     * move this 9 MB struct from .bss into the file's .data. */
    int sample, permissive, large, vector, result;
} svg_formats;

static int update_svg(void)
{
    const char *source=SVG_SOURCES[svg_formats.sample];
    for (size_t i=0;i<sizeof SVG_ISSUE_NAMES/sizeof SVG_ISSUE_NAMES[0];++i)
        (void)named(SVG_ISSUE_NAMES,sizeof SVG_ISSUE_NAMES/sizeof SVG_ISSUE_NAMES[0],SVG_ISSUE_NAMES[i].value);
    svg_formats.result=SHOW(rmgui_svg_parse)(&svg_formats.document,source,strlen(source),
        svg_formats.nodes.bytes,sizeof svg_formats.nodes.bytes,!svg_formats.permissive,&svg_formats.diagnostic);
    if (svg_formats.result) return 0;
    rmgui_svg_diagnostic_t parsed=svg_formats.diagnostic;
    int extent=dpx(svg_formats.large?96:64);
    if (extent>384) return -1;
    svg_formats.image=(rmgui_fb_t){extent,extent,svg_formats.pixels};
    svg_formats.result=SHOW(rmgui_svg_decode_into)(&svg_formats.document,&svg_formats.image,
        svg_formats.work.bytes,sizeof svg_formats.work.bytes,&svg_formats.diagnostic);
    if (!svg_formats.result) svg_formats.diagnostic=parsed;
    return svg_formats.result;
}

void image_formats_release(void)
{
    for (int i = 0; i < FORMATS; ++i) {
        rmgui_fb_free(&formats.pixels[i]);
        rmgui_fb_free(&formats.revised[i]);
    }
    for (int i = 0; i < 9; ++i)
        rmgui_fb_free(&formats.jpeg[i]);
    memset(&formats, 0, sizeof formats);
    svg_formats.vector=0;
}

static int load_jpeg_views(void)
{
    size_t baseline = embedded_file_count, progressive = embedded_file_count;
    for (size_t i = 0; i < embedded_file_count; ++i) {
        if (strcmp(embedded_file_paths[i], FORMAT_PATHS[1]) == 0) baseline = i;
        if (strcmp(embedded_file_paths[i], "tests/fixtures/image_jpeg_progressive.jpg") == 0)
            progressive = i;
    }
    if (baseline == embedded_file_count || progressive == embedded_file_count ||
        rmgui_image_decode(&formats.registry, &formats.jpeg[0],
            embedded_file_bytes[progressive], embedded_file_lengths[progressive], NULL) != 0)
        return -1;
    const uint8_t app1[] = {
        0xff, 0xe1, 0, 34, 'E', 'x', 'i', 'f', 0, 0,
        'I', 'I', 42, 0, 8, 0, 0, 0, 1, 0,
        0x12, 1, 3, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0
    };
    size_t length = embedded_file_lengths[baseline];
    if (length < 2 || length > SIZE_MAX - sizeof app1) return -1;
    uint8_t *bytes = malloc(length + sizeof app1);
    if (bytes == NULL) return -1;
    memcpy(bytes, embedded_file_bytes[baseline], 2);
    memcpy(bytes + 2, app1, sizeof app1);
    memcpy(bytes + 2 + sizeof app1, embedded_file_bytes[baseline] + 2, length - 2);
    int result = 0;
    for (int orientation = 1; orientation <= 8; ++orientation) {
        bytes[30] = (uint8_t)orientation;
        if (rmgui_image_decode(&formats.registry, &formats.jpeg[orientation],
                bytes, length + sizeof app1, NULL) != 0) {
            result = -1;
            break;
        }
    }
    free(bytes);
    return result;
}

static int load_formats(void)
{
    if (formats.loaded)
        return 0;
    const rmgui_image_limits_t limits = RMGUI_IMAGE_LIMITS_DEFAULT;
    (void)exhibit("RMGUI_IMAGE_LIMITS_DEFAULT");
    if (SHOW(rmgui_image_codecs_init)(&formats.registry, formats.storage, 4) != 0 ||
        SHOW(rmgui_image_codecs_add)(&formats.registry, &rmgui_image_codec_png) != 0 ||
        SHOW(rmgui_image_codecs_add)(&formats.registry, &rmgui_image_codec_jpeg) != 0 ||
        SHOW(rmgui_image_codecs_add)(&formats.registry, &rmgui_image_codec_webp) != 0 ||
        SHOW(rmgui_image_codecs_add)(&formats.registry, &rmgui_image_codec_svg) != 0)
        goto fail;
    {
        rmgui_fb_t direct={0}, dispatched={0};
        const uint8_t *source=(const uint8_t *)SVG_SOURCES[0];
        size_t length=strlen(SVG_SOURCES[0]);
        int a=SHOW(rmgui_image_decode_svg)(&direct,source,length,&limits);
        int b=rmgui_image_decode(&formats.registry,&dispatched,source,length,&limits);
        int equal=!a && !b && direct.width==dispatched.width && direct.height==dispatched.height &&
            !memcmp(direct.pixels,dispatched.pixels,(size_t)direct.width*(size_t)direct.height*4);
        rmgui_fb_free(&direct); rmgui_fb_free(&dispatched);
        if (!equal) goto fail;
    }
    for (int i = 0; i < FORMATS; ++i) {
        size_t asset = 0;
        while (asset < embedded_file_count &&
               strcmp(embedded_file_paths[asset], FORMAT_PATHS[i]) != 0)
            ++asset;
        if (asset == embedded_file_count)
            goto fail;
        const uint8_t *bytes = embedded_file_bytes[asset];
        size_t length = embedded_file_lengths[asset];
        if (SHOW(rmgui_image_decode)(&formats.registry, &formats.pixels[i],
                                    bytes, length, &limits) != 0)
            goto fail;
        /* Two immutable pixel banks demonstrate source revisions without
         * changing or freeing an allocation a recording may still pin. */
        if (rmgui_image_decode(&formats.registry, &formats.revised[i], bytes, length, &limits) != 0)
            goto fail;
        size_t pixel_count = (size_t)formats.revised[i].width * (size_t)formats.revised[i].height;
        for (size_t p = 0; p < pixel_count; ++p) {
            uint8_t *pixel = formats.revised[i].pixels + 4 * p;
            uint8_t gray = (uint8_t)((77u * pixel[0] + 150u * pixel[1] + 29u * pixel[2]) / 256u);
            pixel[0] = pixel[1] = pixel[2] = gray;
        }
        formats.bytes[i] = length;
        /* Exercise the optional modules' direct APIs as well as registry
         * dispatch, checking they produce exactly the same real pixels. */
        if (i != 0) {
            rmgui_fb_t direct = {0};
            int status = i == 1
                ? SHOW(rmgui_image_decode_jpeg)(&direct, bytes, length, &limits)
                : SHOW(rmgui_image_decode_webp)(&direct, bytes, length, &limits);
            int equal = status == 0 && direct.width == formats.pixels[i].width &&
                direct.height == formats.pixels[i].height &&
                memcmp(direct.pixels, formats.pixels[i].pixels,
                       (size_t)direct.width * (size_t)direct.height * 4) == 0;
            rmgui_fb_free(&direct);
            if (!equal)
                goto fail;
        }
    }
    if (load_jpeg_views() != 0)
        goto fail;
    formats.loaded = 1;
    formats.preserved = 1;
    return 0;
fail:
    image_formats_release();
    note_diagnostic("IMAGE FORMATS could not decode its embedded artwork");
    return -1;
}

static int add_container(int parent, rmgui_layout_node_kind_t kind, int gap,
                         rmgui_layout_align_t align, size_t *index)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, 32u + formats.serial++), kind);
    node.gap = gap;
    node.align = align;
    node.min_w = 0;
    if (kind == RMGUI_LAYOUT_NODE_KIND_HBOX)
        node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    return node_append(&node, parent, index);
}

static int formats_event(size_t index, int cell, const rmgui_input_t *input)
{
    if (cell>=FORMAT_SVG_NEXT && cell<=FORMAT_SVG_TARGET) {
        int control=cell-FORMAT_SVG_NEXT;
        rmgui_input_result_t result=rmgui_button_input(&svg_formats.buttons[control],node_rect(index),input);
        if (result.kind==RMGUI_INPUT_RESULT_ACTIVATE) {
            if (control==0) svg_formats.sample=(svg_formats.sample+1)%4;
            if (control==1) svg_formats.permissive=!svg_formats.permissive;
            if (control==2) svg_formats.large=!svg_formats.large;
            if (control==3) svg_formats.vector=!svg_formats.vector;
            g.structure_dirty=1;
        }
        return result.consumed;
    }
    if (cell == FORMAT_JPEG_NEXT) {
        rmgui_input_result_t result = rmgui_button_input(&formats.jpeg_button, node_rect(index), input);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            formats.jpeg_view = (formats.jpeg_view + 1) % 9;
            const rmgui_fb_t *image = &formats.jpeg[formats.jpeg_view];
            emit_value("jpeg-view", "orientation=%d dimensions=%dx%d",
                formats.jpeg_view, image->width, image->height);
            g.structure_dirty = 1;
        }
        return result.consumed;
    }
    if (cell >= 0 && cell < FORMATS) {
        rmgui_input_result_t result = rmgui_button_input(&formats.image_buttons[cell], node_rect(index), input);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            formats.selected = cell;
            size_t asset = 0;
            while (asset < embedded_file_count &&
                   strcmp(embedded_file_paths[asset], FORMAT_PATHS[cell]) != 0)
                ++asset;
            rmgui_image_limits_t limits = RMGUI_IMAGE_LIMITS_DEFAULT;
            if (formats.limited) limits.max_dimension = 1;
            rmgui_fb_t output = formats.pixels[cell];
            formats.selected_result = rmgui_image_decode(&formats.registry, &output,
                embedded_file_bytes[asset], embedded_file_lengths[asset], &limits);
            if (formats.selected_result == 0)
                rmgui_fb_free(&output);
            damage_full();
        }
        return result.consumed;
    }
    if (cell == FORMAT_VIEWPORT) {
        rmgui_input_result_t result = rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel, formats.scroll), input);
        return result.consumed;
    }
    if (cell == FORMAT_REVISION) {
        rmgui_input_result_t result = rmgui_button_input(&formats.revision_button, node_rect(index), input);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            formats.revision = !formats.revision;
            emit_value("image-generation", "generation=%d artwork=%s",
                formats.revision + 1, formats.revision ? "grayscale" : "original");
            damage_full();
        }
        return result.consumed;
    }
    if (cell != FORMAT_LIMIT)
        return 0;
    rmgui_input_result_t result = rmgui_button_input(&formats.limit_button, node_rect(index), input);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        formats.limited = !formats.limited;
        formats.refusals = 0;
        formats.preserved = 1;
        for (int i = 0; i < FORMATS; ++i) {
            size_t asset = 0;
            while (asset < embedded_file_count &&
                   strcmp(embedded_file_paths[asset], FORMAT_PATHS[i]) != 0)
                ++asset;
            rmgui_image_limits_t limits = RMGUI_IMAGE_LIMITS_DEFAULT;
            if (formats.limited)
                limits.max_dimension = 1;
            /* A borrowed sentinel proves that refusal leaves the output intact.
             * Successful probes own a separate allocation, never the pinned art. */
            rmgui_fb_t output = formats.pixels[i];
            int rc = SHOW(rmgui_image_decode)(&formats.registry, &output,
                embedded_file_bytes[asset], embedded_file_lengths[asset], &limits);
            if (rc != 0) {
                ++formats.refusals;
                if (memcmp(&output, &formats.pixels[i], sizeof output) != 0)
                    formats.preserved = 0;
            } else {
                rmgui_fb_free(&output);
            }
        }
        emit_value("image-limits", "dimension=%d refused=%d/4 output_preserved=%d",
            formats.limited ? 1 : 16384, formats.refusals, formats.preserved);
        damage_full();
    }
    note_result("image-limits", result);
    return result.consumed;
}

static int add_prose(int parent, const char *text)
{
    return add_paragraph(parent, text, -1, 0, 0, 0);
}

static int add_caption(int parent, const char *text)
{
    return add_label(parent, text_slot(NULL, "%s", text), -1, 1, 0, NULL);
}

static int build_svg_formats(int parent)
{
    size_t row,images;
    (void)exhibit("rmgui_svg_paint_to");
    if (update_svg()!=0 || add_caption(parent,"SVG geometry: caller RGBA / direct vector target")!=0 ||
        add_container(parent,RMGUI_LAYOUT_NODE_KIND_HBOX,dpx(8),RMGUI_LAYOUT_ALIGN_START,&row)!=0)
        return -1;
    static const char *const labels[]={"Next SVG", "SVG strict / permissive", "SVG 64 / 96 px", "SVG vector on / off"};
    for (int i=0;i<4;++i) {
        rmgui_layout_node_t node=node_new(node_id(TAG_EXHIBIT,FORMAT_SVG_NEXT+(unsigned)i),RMGUI_LAYOUT_NODE_KIND_BUTTON);
        node.text=labels[i]; node.font_px=body_px(); node.pad_l=node.pad_r=dpx(8);
        node.preferred_w=dpx(i==0?80:i==1?160:i==2?112:144);
        node.preferred_h=dpx(34);
        node.pad_t=node.pad_b=dpx(6); node.focusable=1;
        if (exhibit_node(&node,(int)row,FORMAT_SVG_NEXT+i,&svg_formats.controls[i])!=0) return -1;
    }
    if (add_caption(parent,svg_formats.vector
        ?"Direct vector target enabled: CPU / RECORD only."
        :"Direct vector target off: CPU / RECORD only; native GPU refuses paths.")!=0) return -1;
    if (add_container(parent,RMGUI_LAYOUT_NODE_KIND_HBOX,dpx(16),RMGUI_LAYOUT_ALIGN_START,&images)!=0) return -1;
    for (int i=0;i<2;++i) {
        rmgui_layout_node_t node=node_new(node_id(TAG_EXHIBIT,FORMAT_SVG_RGBA+(unsigned)i),
            i?RMGUI_LAYOUT_NODE_KIND_FIXED:RMGUI_LAYOUT_NODE_KIND_IMAGE);
        node.image_w=node.image_h=dpx(svg_formats.large?96:64);
        node.image_fit=RMGUI_LAYOUT_IMAGE_FIT_CONTAIN;
        node.preferred_w=node.preferred_h=dpx(svg_formats.large?96:64);
        if (exhibit_node(&node,(int)images,FORMAT_SVG_RGBA+i,i?&svg_formats.vector_node:&svg_formats.rgba_node)!=0) return -1;
    }
    rmgui_layout_node_t status=node_new(node_id(TAG_EXHIBIT,FORMAT_SVG_STATUS),RMGUI_LAYOUT_NODE_KIND_FIXED);
    status.preferred_h=dpx(52);
    return exhibit_node(&status,parent,FORMAT_SVG_STATUS,&svg_formats.status_node);
}

static int build_formats(int parent)
{
    size_t row = 0;
    size_t body;
    formats.serial = 0;
    if (load_formats() != 0 ||
        add_prose(parent, "Compare PNG, JPEG and WebP; toggle a one-pixel limit to test refusal.") != 0)
        return -1;
    rmgui_scroll_t scroll = {0};
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    rmgui_layout_node_t viewport = node_new(node_id(TAG_EXHIBIT, FORMAT_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &formats.scroll) != 0)
        return -1;
    viewport.scroll = formats.scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&viewport, parent, FORMAT_VIEWPORT, &formats.viewport) != 0 ||
        add_container((int)formats.viewport, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(8),
            RMGUI_LAYOUT_ALIGN_STRETCH, &body) != 0 ||
        add_container((int)body, RMGUI_LAYOUT_NODE_KIND_HBOX, dpx(8),
            RMGUI_LAYOUT_ALIGN_START, &row) != 0)
        return -1;
    for (int i = 0; i < FORMATS; ++i) {
        size_t column = 0;
        rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, (unsigned)i),
                                             RMGUI_LAYOUT_NODE_KIND_IMAGE);
        node.preferred_w = dpx(112);
        node.preferred_h = dpx(96);
        node.image_w = formats.pixels[i].width;
        node.image_h = formats.pixels[i].height;
        node.image_fit = SHOW(RMGUI_LAYOUT_IMAGE_FIT_CONTAIN);
        node.focusable = 1;
        if (add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(4),
                          RMGUI_LAYOUT_ALIGN_START, &column) != 0 ||
            add_caption((int)column, FORMAT_NAMES[i]) != 0 ||
            exhibit_node(&node, (int)column, i, &formats.nodes[i]) != 0 ||
            add_caption((int)column, text_slot(NULL, "%dx%d / %zu bytes",
                formats.pixels[i].width, formats.pixels[i].height, formats.bytes[i])) != 0)
            return -1;
    }
    {
        size_t column;
        const rmgui_fb_t *image = &formats.jpeg[formats.jpeg_view];
        rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, FORMAT_JPEG),
            RMGUI_LAYOUT_NODE_KIND_IMAGE);
        node.preferred_w = dpx(112);
        node.preferred_h = dpx(96);
        node.image_w = image->width;
        node.image_h = image->height;
        node.image_fit = RMGUI_LAYOUT_IMAGE_FIT_CONTAIN;
        if (add_container((int)row, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(4),
                RMGUI_LAYOUT_ALIGN_START, &column) != 0 ||
            add_caption((int)column, formats.jpeg_view ?
                text_slot(NULL, "EXIF orientation %d", formats.jpeg_view) : "JPEG progressive") != 0 ||
            exhibit_node(&node, (int)column, FORMAT_JPEG, &formats.jpeg_node) != 0)
            return -1;
        node = node_new(node_id(TAG_EXHIBIT, FORMAT_JPEG_NEXT), RMGUI_LAYOUT_NODE_KIND_BUTTON);
        node.text = "Next JPEG";
        node.preferred_w = dpx(112);
        node.preferred_h = dpx(34);
        node.font_px = body_px();
        node.pad_l = node.pad_r = dpx(8);
        node.pad_t = node.pad_b = dpx(5);
        node.focusable = 1;
        if (exhibit_node(&node, (int)column, FORMAT_JPEG_NEXT, &formats.jpeg_next_node) != 0)
            return -1;
    }
    if (build_svg_formats((int)body)!=0) return -1;
    rmgui_layout_node_t button = node_new(node_id(TAG_EXHIBIT, FORMAT_LIMIT), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    button.text = "Toggle 1px / default limits";
    button.font_px = body_px();
    button.pad_l = button.pad_r = dpx(10);
    button.pad_t = button.pad_b = dpx(8);
    button.focusable = 1;
    rmgui_layout_node_t status = node_new(node_id(TAG_EXHIBIT, FORMAT_STATUS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    status.preferred_h = dpx(110);
    if (exhibit_node(&button, (int)body, FORMAT_LIMIT, &formats.limit_node) != 0 ||
        exhibit_node(&status, (int)body, FORMAT_STATUS, NULL) != 0)
        return -1;
    button.id = node_id(TAG_EXHIBIT, FORMAT_REVISION);
    button.text = "Original / grayscale revision";
    if (exhibit_node(&button, (int)body, FORMAT_REVISION, &formats.revision_node) != 0)
        return -1;
    return add_prose((int)body, "Four local codec slots dispatch by magic, not filename, into straight RGBA8. "
                     "JPEG supports baseline / progressive scans and EXIF orientations; alpha is 255. "
                     "WebP lossy and lossless share one descriptor. Limits bound dimensions and output pixels, "
                     "not intermediate work. Red frames mark refused decodes; the last good artwork stays intact.");
}

static void paint_formats(rmgui_target_t *target, int prepare, size_t index,
                          const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (cell>=FORMAT_SVG_NEXT && cell<=FORMAT_SVG_TARGET) {
        static const char *const labels[]={"Next SVG", "SVG strict / permissive", "SVG 64 / 96 px", "SVG vector on / off"};
        int control=cell-FORMAT_SVG_NEXT;
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON,svg_formats.buttons[control].states,&style)==0)
            showcase_rmgui_button_paint(target,prepare,&g.font,&style,node->rect,node->clip,labels[control]);
        return;
    }
    if (cell==FORMAT_SVG_STATUS) {
        char text[256];
        (void)snprintf(text,sizeof text,"%s; %s; %d px; rc=%d; flags=%u count=%zu offset=%zu",
            SVG_NAMES[svg_formats.sample],!svg_formats.permissive?"strict":"permissive",dpx(svg_formats.large?96:64),
            svg_formats.result,svg_formats.diagnostic.flags,svg_formats.diagnostic.count,svg_formats.diagnostic.offset);
        showcase_rmgui_paint_text(target,prepare,&g.font,node->rect,node->clip,node->rect.x,node->rect.y,
            text,strlen(text),body_px(),g.style.colors.text);
        const char *message=svg_formats.diagnostic.message?svg_formats.diagnostic.message:"No unsupported constructs.";
        showcase_rmgui_paint_text(target,prepare,&g.font,node->rect,node->clip,node->rect.x,node->rect.y+dpx(24),
            message,strlen(message),body_px(),g.style.colors.text);
        return;
    }
    if (cell==FORMAT_SVG_RGBA || cell==FORMAT_SVG_VECTOR) {
        if (!prepare && !svg_formats.result) {
            if (cell==FORMAT_SVG_RGBA)
                showcase_rmgui_image_paint(target,prepare,&svg_formats.image,node,node->clip,
                    (rmgui_color_t){255,255,255,255});
            else if (svg_formats.vector) {
                rmgui_svg_diagnostic_t diagnostic;
                if (SHOW(rmgui_svg_paint_to)(&svg_formats.document,target,node->rect,node->clip,
                    svg_formats.work.bytes,sizeof svg_formats.work.bytes,&diagnostic)!=0)
                    note_diagnostic("SVG direct vector paint refused");
            }
        }
        return;
    }
    if (cell == FORMAT_JPEG_NEXT) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, formats.jpeg_button.states, &style) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &style,
                node->rect, node->clip, "Next JPEG");
        return;
    }
    if (cell == FORMAT_JPEG) {
        showcase_rmgui_image_paint(target, prepare, &formats.jpeg[formats.jpeg_view],
            node, node->clip, (rmgui_color_t){255, 255, 255, 255});
        return;
    }
    if (cell == FORMAT_VIEWPORT) {
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, formats.scroll), node->clip, &g.style);
        return;
    }
    if (cell == FORMAT_REVISION) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, formats.revision_button.states, &style) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip,
                "Original / grayscale revision");
        return;
    }
    if (cell == FORMAT_LIMIT) {
        rmgui_style_resolved_t style;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, formats.limit_button.states, &style) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip,
                "Toggle 1px / default limits");
        return;
    }
    if (cell == FORMAT_STATUS) {
        char text[128];
        (void)snprintf(text, sizeof text, "%s: %d / 4 refused; output %s.",
            formats.limited ? "1px limit" : "Default limits", formats.refusals,
            !formats.limited || formats.preserved ? "preserved" : "CHANGED");
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
            node->rect.x, node->rect.y, text, strlen(text), body_px(), g.style.colors.text);
        static const char policy[] = "Default: 16,384px / side; 16,777,216 pixels.";
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
            node->rect.x, node->rect.y + dpx(24), policy, sizeof policy - 1, body_px(), g.style.colors.text);
        (void)snprintf(text, sizeof text, "Source generation %d: %s (both banks retained).",
            formats.revision + 1, formats.revision ? "grayscale" : "original");
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
            node->rect.x, node->rect.y + dpx(48), text, strlen(text), body_px(), g.style.colors.text);
        (void)snprintf(text, sizeof text, "Click to decode: %s; rc=%d", FORMAT_NAMES[formats.selected], formats.selected_result);
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
            node->rect.x, node->rect.y + dpx(72), text, strlen(text), body_px(), g.style.colors.text);
        return;
    }
    if (cell < 0 || cell >= FORMATS || !formats.loaded)
        return;
    const rmgui_fb_t *image = formats.revision ? &formats.revised[cell] : &formats.pixels[cell];
    if (!prepare && target->kind == RMGUI_TARGET_RECORD)
        (void)SHOW(rmgui_target_source_stamped)(target, image,
                                               &FORMAT_STAMPS[formats.revision][cell]);
    ((void)SHOW(rmgui_image_paint), showcase_rmgui_image_paint)(target, prepare,
        image, node, node->clip, (rmgui_color_t){255, 255, 255, 255});
    if (cell == formats.selected)
        showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(node->rect, node->clip), g.style.colors.accent);
    if (formats.limited)
        showcase_rmgui_draw_rect(target, prepare, rmgui_rect_intersect(node->rect, node->clip),
            (rmgui_color_t){240, 65, 60, 255});
}

static int formats_hotspots(void)
{
    static char labels[FORMATS][96];
    static char state[192];
    static char svg_state[192];
    static const char *const svg_controls[]={"svg-next","svg-strict","svg-size","svg-target"};
    static const char *const svg_labels[]={"Next SVG document","Toggle SVG strict parsing","Toggle SVG render extent","Toggle SVG CPU / RECORD vector target"};
    for (int i=0;i<4;++i)
        if (push_hotspot(svg_controls[i],svg_labels[i],g.page,node_rect(svg_formats.controls[i]))!=0) return -1;
    (void)snprintf(svg_state,sizeof svg_state,"sample=%d strict=%d extent=%d rc=%d flags=%u count=%zu offset=%zu vector=%d",
        svg_formats.sample,!svg_formats.permissive,dpx(svg_formats.large?96:64),svg_formats.result,
        svg_formats.diagnostic.flags,svg_formats.diagnostic.count,svg_formats.diagnostic.offset,svg_formats.vector);
    if (push_hotspot("svg-state",svg_state,g.page,node_rect(svg_formats.status_node))!=0 ||
        push_hotspot("svg-rgba","SVG caller RGBA pixels",g.page,node_rect(svg_formats.rgba_node))!=0 ||
        push_hotspot("svg-vector","SVG direct vector geometry",g.page,node_rect(svg_formats.vector_node))!=0) return -1;
    static const char *const decode_names[FORMATS] = {
        "image-decode-png", "image-decode-jpeg", "image-decode-webp-lossy", "image-decode-webp-lossless"
    };
    for (int i = 0; i < FORMATS; ++i) {
        (void)snprintf(labels[i], sizeof labels[i], "%s %dx%d bytes=%zu registry=%zu",
            FORMAT_NAMES[i], formats.pixels[i].width, formats.pixels[i].height,
            formats.bytes[i], formats.registry.count);
        if (push_hotspot("image-format", labels[i], g.page, node_rect(formats.nodes[i])) != 0)
            return -1;
        if (push_hotspot(decode_names[i], FORMAT_NAMES[i], g.page, node_rect(formats.nodes[i])) != 0)
            return -1;
    }
    if (push_hotspot("image-jpeg-next", "Cycle progressive JPEG / EXIF orientations 1-8",
            g.page, node_rect(formats.jpeg_next_node)) != 0)
        return -1;
    static char jpeg_state[80];
    (void)snprintf(jpeg_state, sizeof jpeg_state, "orientation=%d dimensions=%dx%d",
        formats.jpeg_view, formats.jpeg[formats.jpeg_view].width, formats.jpeg[formats.jpeg_view].height);
    if (push_hotspot("image-jpeg-state", jpeg_state, g.page, node_rect(formats.jpeg_node)) != 0)
        return -1;
    if (push_hotspot("image-limits", "Toggle one-pixel decode limit", g.page, node_rect(formats.limit_node)) != 0)
        return -1;
    if (push_hotspot("image-generation", "Original / grayscale revision", g.page, node_rect(formats.revision_node)) != 0)
        return -1;
    (void)snprintf(state, sizeof state,
        "selected=%d rc=%d dimension=%d refused=%d generation=%d preserved=%d",
        formats.selected, formats.selected_result, formats.limited ? 1 : 16384,
        formats.refusals, formats.revision + 1, formats.preserved);
    if (push_hotspot("image-state", state, g.page, node_rect(formats.viewport)) != 0)
        return -1;
    return push_hotspot("image-formats-scroll", "Image formats viewport", g.page, node_rect(formats.viewport));
}

const page_hooks_t IMAGE_FORMATS_PAGE = {
    build_formats, paint_formats, formats_event, formats_hotspots, NULL, NULL, NULL, NULL
};
