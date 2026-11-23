/* Desktop Environment mesh specimens retain independent 48/56/64 logical-pixel sizing.
 * Period shells choose their own fixed menu, Dock and taskbar geometry. */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_assets.h"
#include "rmgui_showcase_chrome.h"
#include <rmgui/mesh_large.h>
#include <rmgui/mesh_large_paint.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { ICONS = 5, CELL_INFO = 19, CELL_SIZE = 20, CELL_MINUS = 23, CELL_PLUS, CELL_BUDGET, CELLS };
static const char *const ICON_NAMES[ICONS] = {"globe", "volume", "bell", "bug", "gear"};
static const char *const SIZE_NAMES[3] = {"48 px", "56 px", "64 px"};
static const int SIZES[3] = {48, 56, 64};
static const named_t RESULTS[] = {
    NAMED(RMGUI_MESH_OK), NAMED(RMGUI_MESH_INVALID), NAMED(RMGUI_MESH_UNSUPPORTED),
    NAMED(RMGUI_MESH_LIMIT), NAMED(RMGUI_MESH_ARGUMENT), NAMED(RMGUI_MESH_STORAGE), NAMED(RMGUI_MESH_MEMORY)};
static const named_t PATHS[] = {
    NAMED(RMGUI_MESH_TRANSLATION), NAMED(RMGUI_MESH_ROTATION), NAMED(RMGUI_MESH_SCALE)};
/* Host policy for bundled assets; applications choose their own budgets. */
static const rmgui_mesh_limits_t MESH_LIMITS = {
    .bytes = 16u * 1024u * 1024u, .json_bytes = 1024u * 1024u,
    .json_tokens = 131072, .json_depth = 64, .json_members = 2048,
    .views = 1024, .accessors = 1024, .nodes = 256, .meshes = 256,
    .primitives = 512, .materials = 256, .vertices = 262144,
    .triangles = 131072, .channels = 256, .keys = 4096, .name_bytes = 4096,
    .clips = 256, .total_keys = 256u * 4096u,
    .png_bytes = 8u * 1024u * 1024u, .png_dimension = 4096, .png_pixels = 16777216
};
static struct {
    rmgui_mesh_large_model_t *models[ICONS];
    rmgui_mesh_large_instance_t *poses[ICONS];
    int hover_clips[ICONS];
    float sampled_at[ICONS];
    unsigned sampled;
    rmgui_mesh_model_t *compatibility_model;
    rmgui_mesh_instance_t *compatibility_pose;
    int compatibility_hover_clip;
    int compatibility_side, compatibility_count;
    rmgui_mesh_large_instance_t *bake_pose;
    rmgui_button_t counts[2];
    rmgui_button_t budget;
    int budget_tight, budget_result, budget_unchanged;
    size_t budget_bytes;
    rmgui_choice_view_t size;
    uint8_t size_selected[3];
    void *scratch;
    size_t scratch_bytes, embedded_bytes, model_record_bytes;
    size_t nodes[CELLS];
    int loaded, models_ready, selected, size_index, count, active;
    uint64_t started_ms;
    int paint_result;
} tb = {.size_index = 1, .count = 12, .active = -1};

/* Four bar-size insertions and one 1.5x globe, at scale <=400. */
enum { MESH_TILE_SIDE = 64 * 4, GLOBE_TILE_SIDE = 96 * 4 };
static struct {
    int enabled, count, recording;
    uint64_t generation;
    rmgui_showcase_mesh_item_t items[ICONS];
    rmgui_fb_t tiles[ICONS];
    rmgui_fb_t surfaces[ICONS];
    uint8_t pixels[ICONS - 1][MESH_TILE_SIDE * MESH_TILE_SIDE * RMGUI_FB_BYTES_PER_PIXEL];
    uint8_t globe_pixels[GLOBE_TILE_SIDE * GLOBE_TILE_SIDE * RMGUI_FB_BYTES_PER_PIXEL];
} presenter;

/* Inputs of the last successful surface paint per icon. A surface whose
 * pose, camera, style, extent and model generation are unchanged already
 * holds exactly the pixels a repaint would produce, so it is reused. */
static struct {
    int valid, width, height;
    uint64_t generation;
    rmgui_mesh_camera_t camera;
    rmgui_mesh_style_t style;
    rmgui_mesh_large_instance_t *pose;
} painted[ICONS];

static int surface_current(int icon, const rmgui_fb_t *surface,
                           const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style)
{
    return painted[icon].valid && painted[icon].width == surface->width &&
           painted[icon].height == surface->height &&
           painted[icon].generation == presenter.generation &&
           memcmp(&painted[icon].camera, camera, sizeof *camera) == 0 &&
           memcmp(&painted[icon].style, style, sizeof *style) == 0 &&
           memcmp(painted[icon].pose->world, tb.poses[icon]->world,
               tb.models[icon]->node_count * sizeof *tb.poses[icon]->world) == 0 &&
           memcmp(painted[icon].pose->visible, tb.poses[icon]->visible, tb.models[icon]->node_count) == 0 &&
           memcmp(painted[icon].pose->uv_offset, tb.poses[icon]->uv_offset,
               tb.models[icon]->primitive_count * sizeof *tb.poses[icon]->uv_offset) == 0;
}

static void surface_painted(int icon, const rmgui_fb_t *surface,
                            const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style)
{
    painted[icon].valid = tb.paint_result == RMGUI_MESH_OK;
    painted[icon].width = surface->width;
    painted[icon].height = surface->height;
    painted[icon].generation = presenter.generation;
    painted[icon].camera = *camera;
    painted[icon].style = *style;
    memcpy(painted[icon].pose->world, tb.poses[icon]->world,
        tb.models[icon]->node_count * sizeof *tb.poses[icon]->world);
    memcpy(painted[icon].pose->visible, tb.poses[icon]->visible, tb.models[icon]->node_count);
    memcpy(painted[icon].pose->uv_offset, tb.poses[icon]->uv_offset,
        tb.models[icon]->primitive_count * sizeof *tb.poses[icon]->uv_offset);
}

static void release_models(void);

void rmgui_showcase_mesh_presenter(int enabled)
{
    if (!g.ready || presenter.enabled == (enabled != 0))
        return;
    presenter.enabled = enabled != 0;
    presenter.count = 0;
    if (!presenter.enabled && !tb.loaded && tb.models_ready)
        release_models();
    damage_full();
}

int rmgui_showcase_mesh_item_count(void)
{
    return g.ready && presenter.enabled && tb.loaded ? presenter.count : 0;
}

int rmgui_showcase_mesh_item(int index, rmgui_showcase_mesh_item_t *out)
{
    if (out == NULL || index < 0 || index >= rmgui_showcase_mesh_item_count())
        return -1;
    *out = presenter.items[index];
    return 0;
}

const uint8_t *rmgui_showcase_mesh_underlay_pixels(int index)
{
    return index >= 0 && index < rmgui_showcase_mesh_item_count()
        ? presenter.items[index].underlay->pixels : NULL;
}

void taskbar_mesh_frame_begin(void)
{
    presenter.count = 0;
    presenter.recording = 0;
}

static void straight_pixel(uint8_t *pixel)
{
    unsigned alpha = pixel[3];
    int channel;
    if (alpha == 0) {
        pixel[0] = pixel[1] = pixel[2] = 0;
        return;
    }
    if (alpha == 255)
        return;
    for (channel = 0; channel < 3; ++channel) {
        unsigned value = ((unsigned)pixel[channel] * 255u + alpha / 2u) / alpha;
        pixel[channel] = (uint8_t)(value > 255u ? 255u : value);
    }
}

void taskbar_mesh_frame_end(void)
{
    int i;
    if (presenter.recording)
        return;
    for (i = 0; i < presenter.count; ++i) {
        rmgui_rect_t clip = presenter.items[i].clip;
        int x, y;
        for (y = clip.y; y < clip.y + clip.h; ++y)
            for (x = clip.x; x < clip.x + clip.w; ++x) {
                int earlier;
                for (earlier = 0; earlier < i; ++earlier)
                    if (rect_contains(presenter.items[earlier].clip, x, y))
                        break;
                if (earlier == i)
                    straight_pixel(g.fb.pixels + ((size_t)y * (size_t)g.fb.width +
                                   (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL);
            }
    }
}

static void release_models(void)
{
    int i;
    for (i = 0; i < ICONS; ++i) {
        SHOW(rmgui_mesh_large_release)(tb.models[i]);
        free(tb.models[i]); tb.models[i] = NULL;
        free(tb.poses[i]); tb.poses[i] = NULL;
        free(painted[i].pose); painted[i].pose = NULL; painted[i].valid = 0;
    }
    free(tb.bake_pose); tb.bake_pose = NULL;
    free(tb.compatibility_pose); tb.compatibility_pose = NULL;
    tb.compatibility_side = 0;
    if (tb.compatibility_model) {
        SHOW(rmgui_mesh_release)(tb.compatibility_model);
        free(tb.compatibility_model);
        tb.compatibility_model = NULL;
    }
    tb.models_ready = 0;
}

static const rmgui_layout_snapshot_node_t *cell_node(int cell)
{
    return rmgui_layout_snapshot_node(&g.kernel, tb.nodes[cell]);
}

static void update_active(void)
{
    int active = desktop_taskbar_hover();
    int selected = tb.selected;
    int playing = tb.active == 0 || tb.active >= 2;
    if (active == tb.active)
        return;
    tb.active = active;
    tb.started_ms = g.clock_ms;
    if (active >= 0 && active < ICONS)
        tb.selected = active;
    if (selected != tb.selected || playing != (tb.active == 0 || tb.active >= 2)) {
        const rmgui_layout_snapshot_node_t *node = cell_node(CELL_INFO);
        if (node != NULL)
            damage_rect((rmgui_rect_t){node->rect.x, node->rect.y, node->rect.w,
                rmgui_font_line_height(body_px())});
    }
}

static uint64_t elapsed_ms(void)
{
    return tb.active == 0 || tb.active >= 2 ? g.clock_ms - tb.started_ms : 0;
}

static void leave_taskbar(void)
{
    presenter.count = 0;
    if (!presenter.enabled)
        release_models();
    free(tb.scratch);
    tb.scratch = NULL;
    tb.scratch_bytes = 0;
    tb.loaded = 0;
    tb.active = -1;
    memset(tb.counts, 0, sizeof tb.counts);
    memset(painted, 0, sizeof painted);
}

/* Release retained model storage and reset taskbar controls at shutdown. */
void taskbar_shutdown(void)
{
    leave_taskbar();
    if (tb.models_ready)
        release_models();
    presenter.enabled = presenter.count = 0;
    memset(&tb, 0, sizeof tb);
    tb.size_index = 1;
    tb.count = 12;
    tb.active = -1;
}

static int size_scratch(void)
{
    int side = 3 * dpx(64) / 2, i;
    size_t bytes = 0;
    void *scratch;
    for (i = 0; i < ICONS; ++i) {
        size_t required = SHOW(rmgui_mesh_large_scratch_size)(tb.models[i], side, side, 2);
        if (!required)
            return -1;
        if (required > bytes)
            bytes = required;
    }
    if (tb.compatibility_model) {
        size_t legacy = SHOW(rmgui_mesh_scratch_size)(tb.compatibility_model, side, side, 2);
        if (!legacy)
            return -1;
        if (legacy > bytes)
            bytes = legacy;
    }
    if (bytes <= tb.scratch_bytes)
        return 0;
    if ((scratch = realloc(tb.scratch, bytes)) == NULL)
        return -1;
    tb.scratch = scratch;
    tb.scratch_bytes = bytes;
    return 0;
}

int taskbar_mesh_prepare(void)
{
    int i;
    if (tb.loaded)
        return size_scratch();
    tb.sampled = 0;
    if (!tb.models_ready) {
        tb.embedded_bytes = 0;
        tb.model_record_bytes = 0;
        for (i = 0; i < ICONS; ++i) {
            showcase_asset_t asset = showcase_mesh_asset((size_t)i);
            size_t measured = 0;
            if (SHOW(rmgui_mesh_large_measure)(asset.bytes, asset.length, &MESH_LIMITS, &measured) != RMGUI_MESH_OK)
                goto fail;
            tb.models[i] = calloc(1, measured);
            if (!tb.models[i] || SHOW(rmgui_mesh_large_load)(tb.models[i], measured,
                asset.bytes, asset.length, &MESH_LIMITS) != RMGUI_MESH_OK) goto fail;
            if (i == 1) {
                tb.hover_clips[i] = SHOW(RMGUI_MESH_REST);
            } else {
                tb.hover_clips[i] = SHOW(rmgui_mesh_large_clip_find)(tb.models[i], "Hover");
                if (tb.hover_clips[i] < 0)
                    goto fail;
            }
            size_t pose_bytes = SHOW(rmgui_mesh_large_instance_size)(tb.models[i]);
            tb.poses[i] = malloc(pose_bytes);
            painted[i].pose = malloc(pose_bytes);
            if (!tb.poses[i] || !painted[i].pose ||
                SHOW(rmgui_mesh_large_instance_init)(tb.poses[i], pose_bytes, tb.models[i]) != RMGUI_MESH_OK ||
                SHOW(rmgui_mesh_large_instance_init)(painted[i].pose, pose_bytes, tb.models[i]) != RMGUI_MESH_OK)
                goto fail;
            if (i == 0) {
                tb.bake_pose = malloc(pose_bytes);
                if (!tb.bake_pose) goto fail;
            }
            tb.embedded_bytes += asset.length;
            tb.model_record_bytes += measured;
        }
        tb.models_ready = 1;
        ++presenter.generation;
    } else {
        exhibit("rmgui_mesh_large_measure");
        exhibit("rmgui_mesh_large_load");
        exhibit("rmgui_mesh_large_clip_find");
        exhibit("RMGUI_MESH_REST");
        for (i = 0; i < ICONS; ++i)
            if (SHOW(rmgui_mesh_large_instance_init)(tb.poses[i],
                SHOW(rmgui_mesh_large_instance_size)(tb.models[i]), tb.models[i]) != RMGUI_MESH_OK)
                goto fail;
    }
    {
        int badge = SHOW(rmgui_mesh_large_node_find)(tb.models[2], "NotificationBadge");
        if (SHOW(rmgui_mesh_large_badge)(tb.poses[2], 0) != RMGUI_MESH_OK ||
            SHOW(rmgui_mesh_large_visible)(tb.poses[2], badge, 0) != RMGUI_MESH_OK)
            goto fail;
    }
    if (size_scratch() != 0)
        goto fail;
    for (i = 0; i < 3; ++i) tb.size_selected[i] = i == tb.size_index;
    if (rmgui_choice_view_init(&tb.size, RMGUI_CHOICE_KIND_RADIO, NAMES_COUNT(SIZE_NAMES),
            tb.size_selected, sizeof tb.size_selected, SIZE_NAMES) != 0)
        goto fail;
    tb.loaded = 1;
    return 0;
fail:
    leave_taskbar();
    if (presenter.enabled && !tb.models_ready)
        release_models();
    note_diagnostic("Desktop Environment could not load its embedded GLBs or allocate cel scratch");
    return -1;
}

int taskbar_globe_bake(rmgui_fb_t *destination, rmgui_rect_t rect)
{
    rmgui_mesh_camera_t camera = SHOW(rmgui_mesh_camera_default)();
    rmgui_mesh_style_t style = SHOW(rmgui_mesh_style_default)();
    rmgui_mesh_large_instance_t *pose;
    size_t required;
    if (!destination || !destination->pixels || rect.w <= 0 || rect.w != rect.h ||
        rect.x < 0 || rect.y < 0 || rect.x > destination->width - rect.w ||
        rect.y > destination->height - rect.h || taskbar_mesh_prepare() != 0)
        return -1;
    pose = tb.bake_pose;
    camera.scale = 2.2f;
    style.outline_width = 0;
    style.supersample = 1;
    required = SHOW(rmgui_mesh_large_scratch_size)(tb.models[0], rect.w, rect.h, style.supersample);
    if (!required) return -1;
    if (required > tb.scratch_bytes) {
        void *scratch = realloc(tb.scratch, required);
        if (!scratch) return -1;
        tb.scratch = scratch;
        tb.scratch_bytes = required;
    }
    if (SHOW(rmgui_mesh_large_instance_init)(pose,
        SHOW(rmgui_mesh_large_instance_size)(tb.models[0]), tb.models[0]) != RMGUI_MESH_OK ||
        SHOW(rmgui_mesh_large_sample_clip)(pose, tb.hover_clips[0], 0, 1) != RMGUI_MESH_OK)
        return -1;
    return SHOW(rmgui_mesh_large_paint)(destination, rect, rect, pose, &camera,
        &style, tb.scratch, tb.scratch_bytes) == RMGUI_MESH_OK ? 0 : -1;
}

static int compatibility_prepare(void)
{
    showcase_asset_t asset = showcase_mesh_asset(2);
    size_t bytes = 0;
    if (tb.compatibility_model)
        return 0;
    if (SHOW(rmgui_mesh_measure)(asset.bytes, asset.length, &MESH_LIMITS, &bytes) != RMGUI_MESH_OK)
        return -1;
    tb.compatibility_model = calloc(1, bytes);
    size_t pose_bytes = 0;
    if (!tb.compatibility_model ||
        SHOW(rmgui_mesh_load)(tb.compatibility_model, bytes, asset.bytes, asset.length, &MESH_LIMITS) != RMGUI_MESH_OK ||
        (tb.compatibility_hover_clip = SHOW(rmgui_mesh_clip_find)(tb.compatibility_model, "Hover")) < 0 ||
        (pose_bytes = SHOW(rmgui_mesh_instance_size)(tb.compatibility_model)) == 0 ||
        (tb.compatibility_pose = malloc(pose_bytes)) == NULL ||
        SHOW(rmgui_mesh_instance_init)(tb.compatibility_pose, pose_bytes, tb.compatibility_model) != RMGUI_MESH_OK) {
        SHOW(rmgui_mesh_release)(tb.compatibility_model);
        free(tb.compatibility_model);
        tb.compatibility_model = NULL;
        free(tb.compatibility_pose); tb.compatibility_pose = NULL;
        return -1;
    }
    return size_scratch();
}

static int append_cell(int parent, int cell, int w, int h, int focusable)
{
    rmgui_layout_node_t n = node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    n.preferred_w = dpx(w);
    n.preferred_h = dpx(h);
    n.min_w = 0;
    n.min_h = dpx(h);
    n.focusable = focusable;
    return exhibit_node(&n, parent, cell, &tb.nodes[cell]);
}

static void measure_budget(void)
{
    showcase_asset_t asset = showcase_mesh_asset(0);
    rmgui_mesh_limits_t limits = MESH_LIMITS;
    size_t bytes = 12345;
    if (tb.budget_tight)
        limits.bytes = asset.length - 1;
    tb.budget_result = SHOW(rmgui_mesh_large_measure)(asset.bytes, asset.length,
        &limits, &bytes);
    tb.budget_unchanged = bytes == 12345;
    tb.budget_bytes = bytes;
    emit_value("mesh-budget", "policy=%s result=%d bytes=%zu unchanged=%d",
        tb.budget_tight ? "one-byte-short" : "host", tb.budget_result,
        tb.budget_bytes, tb.budget_unchanged);
}

static int build_taskbar(int parent)
{
    size_t choices;
    rmgui_layout_node_t row;
    int i;
    if (tb.budget_bytes == 0)
        measure_budget();
    if (taskbar_mesh_prepare() != 0 || compatibility_prepare() != 0)
        return -1;
    if (add_paragraph(parent, "System tray mesh icons · hover or focus to animate · bell opens notifications · count -/+ (0-99)", -1, 0, 0, 0) != 0)
        return -1;
    row = node_new(node_id(TAG_EXHIBIT, 40), RMGUI_LAYOUT_NODE_KIND_HBOX);
    row.gap = dpx(12);
    if (node_append(&row, parent, &choices) != 0)
        return -1;
    for (i = 0; i < 3; ++i)
        if (append_cell((int)choices, CELL_SIZE + i, 88, 30, 1) != 0)
            return -1;
    if (append_cell((int)choices, CELL_MINUS, 42, 30, 1) != 0 ||
        append_cell((int)choices, CELL_PLUS, 42, 30, 1) != 0 ||
        append_cell((int)choices, CELL_BUDGET, 196, 30, 1) != 0 ||
        desktop_build(parent, parent) != 0)
        return -1;
    return append_cell(parent, CELL_INFO, 900, 100, 0);
}

/* Logical mesh specimen size; period shell dimensions do not depend on it. */
int taskbar_icon_size(void)
{
    return SIZES[tb.size_index];
}

/* Retained notification count, clamped to 0..99 by the count controls. */
int taskbar_notification_count(void)
{
    return tb.count;
}

static float linear_byte(uint8_t value)
{
    float encoded = (float)value / 255.0f;
    return encoded <= 0.04045f ? encoded / 12.92f : powf((encoded + 0.055f) / 1.055f, 2.4f);
}

typedef struct {
    rmgui_rect_t rect;
    char digits[12];
    int font_px, line_h, text_w;
} taskbar_badge_t;

static taskbar_badge_t badge_prepare(rmgui_rect_t rect)
{
    taskbar_badge_t badge = {0};
    int side = rect.w < rect.h ? rect.w : rect.h;
    int height = side * 3 / 8, width, padding = dpx(1);
    if (!tb.count || side <= 0) return badge;
    if (height < 1) height = 1;
    width = height;
    badge.font_px = side / 4;
    if (badge.font_px >= dpx(10)) {
        badge.line_h = rmgui_font_line_height(badge.font_px);
        (void)snprintf(badge.digits, sizeof badge.digits, "%d", tb.count);
        badge.text_w = rmgui_font_measure(&g.font, badge.digits, strlen(badge.digits), badge.font_px);
        if (badge.line_h + 2 * padding <= side * 2 / 5 &&
            badge.text_w + 4 * padding <= side * 3 / 5) {
            height = badge.line_h + 2 * padding;
            width = badge.text_w + 4 * padding;
            if (width < height) width = height;
        } else {
            badge.digits[0] = '\0';
        }
    }
    badge.rect = (rmgui_rect_t){rect.x + rect.w - width, rect.y, width, height};
    return badge;
}

static void paint_badge(rmgui_target_t *target, int prepare, rmgui_rect_t clip, const taskbar_badge_t *badge)
{
    rmgui_rect_t rect = badge->rect;
    rmgui_draw_point_t from, to;
    if (rect.w <= 0 || rect.h <= 0) return;
    from = (rmgui_draw_point_t){rect.x * 65536 + rect.h * 32768, rect.y * 65536 + rect.h * 32768};
    to = (rmgui_draw_point_t){(rect.x + rect.w) * 65536 - rect.h * 32768, from.y_q16};
    showcase_rmgui_draw_aa_line(target, prepare, clip, from, to, rect.h * 65536, RMGUI_DRAW_CAP_ROUND,
                       (rmgui_color_t){196, 24, 36, 255}, RMGUI_DRAW_MODE_OVER);
    if (badge->digits[0])
        showcase_rmgui_paint_text(target, prepare, &g.font, rect, clip, rect.x + (rect.w - badge->text_w) / 2,
                         rect.y + (rect.h - badge->line_h) / 2, badge->digits, strlen(badge->digits), badge->font_px,
                         (rmgui_color_t){255, 255, 255, 255});
}

static void mesh_insertion(rmgui_target_t *target, int icon, rmgui_rect_t rect, rmgui_rect_t clip,
                           int minimized, int active, int hovered,
                           const rmgui_mesh_camera_t *camera,
                           const rmgui_mesh_style_t *style)
{
    int index = presenter.count++;
    rmgui_showcase_mesh_item_t *item = &presenter.items[index];
    rmgui_fb_t *tile = &presenter.tiles[index];
    rmgui_rect_t visible = rmgui_rect_intersect(rect, clip);
    int y;

    visible = rmgui_rect_intersect(visible, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    *tile = (rmgui_fb_t){rect.w, rect.h,
                       icon == 0 ? presenter.globe_pixels : presenter.pixels[icon - 1]};
    painted[icon].valid = 0;
    if (target->kind == RMGUI_TARGET_RECORD) {
        presenter.recording = 1;
        showcase_rmgui_fb_composite(target, 0, tile,
            (rmgui_rect_t){0, 0, rect.w, rect.h}, rect, clip,
            (rmgui_color_t){255, 255, 255, 255});
    } else {
        memset(tile->pixels, 0, (size_t)rect.w * (size_t)rect.h * RMGUI_FB_BYTES_PER_PIXEL);
        for (y = visible.y; visible.w > 0 && y < visible.y + visible.h; ++y)
            memcpy(tile->pixels + ((size_t)(y - rect.y) * (size_t)rect.w +
                                   (size_t)(visible.x - rect.x)) * RMGUI_FB_BYTES_PER_PIXEL,
                   g.fb.pixels + ((size_t)y * (size_t)g.fb.width + (size_t)visible.x) *
                                     RMGUI_FB_BYTES_PER_PIXEL,
                   (size_t)visible.w * RMGUI_FB_BYTES_PER_PIXEL);
        for (y = visible.y; visible.w > 0 && y < visible.y + visible.h; ++y) {
            int x;
            for (x = visible.x; x < visible.x + visible.w; ++x)
                straight_pixel(tile->pixels + ((size_t)(y - rect.y) * (size_t)rect.w +
                               (size_t)(x - rect.x)) * RMGUI_FB_BYTES_PER_PIXEL);
        }
        rmgui_fb_fill_rect(&g.fb, visible, (rmgui_color_t){0, 0, 0, 0});
    }
    *item = (rmgui_showcase_mesh_item_t){
        .icon = icon, .minimized = minimized, .active = active, .hovered = hovered,
        .notification_count = tb.count, .model_generation = presenter.generation,
        .instance = tb.poses[icon], .camera = *camera, .style = *style,
        .rect = rect, .clip = visible, .underlay = tile
    };
}

/* Paint a free-standing icon, <=64 logical px or <=96 for the start globe.
 * Minimized cel bands blend 60% toward window.text_disabled in linear RGB. */
static taskbar_client_icon_t *client_icon_capture;
static rmgui_rect_t client_icon_origin;

void taskbar_client_icon_capture(taskbar_client_icon_t *icon, rmgui_rect_t origin)
{
    client_icon_capture = icon;
    client_icon_origin = origin;
    if (icon != NULL) icon->present = 0;
}

void taskbar_client_icon_paint(rmgui_target_t *target, const taskbar_client_icon_t *icon,
    rmgui_rect_t origin, rmgui_rect_t clip)
{
    rmgui_rect_t rect = icon->rect;
    if (!icon->present) return;
    rect.x += origin.x;
    rect.y += origin.y;
    taskbar_icon_paint(target, 0, icon->icon, rect, clip, icon->minimized, icon->active,
        icon->hovered, &icon->window, &icon->desktop);
}

void taskbar_icon_paint(rmgui_target_t *target, int prepare, int icon, rmgui_rect_t rect, rmgui_rect_t clip,
                       int minimized, int active, int hovered,
                       const rmgui_style_resolved_t *window,
                       const rmgui_desktop_style_resolved_t *desktop)
{
    rmgui_mesh_camera_t camera = SHOW(rmgui_mesh_camera_default)();
    rmgui_mesh_style_t style;
    taskbar_badge_t badge = {0};
    float seconds;
    int band, channel;
    if (!tb.loaded || icon < 0 || icon >= ICONS)
        return;
    if (client_icon_capture != NULL) {
        taskbar_client_icon_t *declaration = client_icon_capture;
        declaration->present = 1;
        declaration->icon = icon;
        declaration->minimized = minimized;
        declaration->active = active;
        declaration->hovered = hovered;
        declaration->rect = rect;
        declaration->rect.x -= client_icon_origin.x;
        declaration->rect.y -= client_icon_origin.y;
        declaration->window = *window;
        declaration->desktop = *desktop;
        return;
    }
    {
        int side = rect.w < rect.h ? rect.w : rect.h;
        int maximum = dpx(taskbar_icon_size());
        if (icon == 0)
            maximum = 3 * maximum / 2;
        if (side > maximum)
            side = maximum;
        if (side <= 0)
            return;
        rect.x += (rect.w - side) / 2;
        rect.y += (rect.h - side) / 2;
        rect.w = rect.h = side;
    }
    if (icon == 2) badge = badge_prepare(rect);
    if (!presenter.enabled) {
        rmgui_rect_t visible = rmgui_rect_intersect(rect, clip);
        rmgui_rect_t badge_visible = rmgui_rect_intersect(badge.rect, clip);
        if (visible.w <= 0 || visible.h <= 0) {
            if (badge_visible.w > 0 && badge_visible.h > 0)
                paint_badge(target, prepare, clip, &badge);
            return;
        }
    }
    camera.scale = icon == 0 && active ? 2.3f : 2.2f;
    update_active();
    style = SHOW(rmgui_mesh_style_default)();
    if (icon == 0) {
        int vista = desktop_period_active() && showcase_chrome_active() == SHOWCASE_CHROME_VISTA;
        style.outline_width = 0;
        style.supersample = vista ? 2 : 1;
    }
    if (minimized) {
        float disabled[3] = {linear_byte(window->text_disabled.r), linear_byte(window->text_disabled.g), linear_byte(window->text_disabled.b)};
        for (band = 0; band < 3; ++band)
            for (channel = 0; channel < 3; ++channel)
                style.bands[band][channel] = style.bands[band][channel] * 0.4f + disabled[channel] * 0.6f;
    }
    seconds = hovered && (icon == 0 || icon >= 2) ? (float)elapsed_ms() / 1000.0f : 0;
    const unsigned bit = 1u << icon;
    if ((tb.sampled & bit) && tb.sampled_at[icon] == seconds) {
        exhibit("rmgui_mesh_large_sample_clip");
        tb.paint_result = RMGUI_MESH_OK;
    } else {
        tb.paint_result = SHOW(rmgui_mesh_large_sample_clip)(tb.poses[icon], tb.hover_clips[icon], seconds, 1);
        if (tb.paint_result == RMGUI_MESH_OK) {
            tb.sampled_at[icon] = seconds;
            tb.sampled |= bit;
        }
    }
    if (tb.paint_result == RMGUI_MESH_OK) {
        if (presenter.enabled) {
            if (!prepare)
                mesh_insertion(target, icon, rect, clip, minimized, active, hovered,
                               &camera, &style);
        } else {
            rmgui_fb_t *surface = &presenter.surfaces[icon];
            rmgui_rect_t local = {0, 0, rect.w, rect.h};
            if (prepare || target->kind == RMGUI_TARGET_CPU) {
                *surface = (rmgui_fb_t){rect.w, rect.h,
                    icon == 0 ? presenter.globe_pixels : presenter.pixels[icon - 1]};
                if (surface_current(icon, surface, &camera, &style)) {
                    exhibit("rmgui_mesh_large_paint");
                } else {
                    memset(surface->pixels, 0, (size_t)rect.w * (size_t)rect.h * RMGUI_FB_BYTES_PER_PIXEL);
                    tb.paint_result = SHOW(rmgui_mesh_large_paint)(surface, local, local,
                        tb.poses[icon], &camera, &style, tb.scratch, tb.scratch_bytes);
                    surface_painted(icon, surface, &camera, &style);
                }
            }
            if (!prepare && tb.paint_result == RMGUI_MESH_OK)
                showcase_rmgui_fb_blit_masked(target, 0, surface, local, rect, clip, rect, 0,
                    (rmgui_color_t){255, 255, 255, 255});
        }
    }
    if (tb.paint_result != RMGUI_MESH_OK)
        note_diagnostic("Desktop Environment cel painter refused its pose or scratch");
    if (active && icon != 0) {
        rmgui_rect_t line = {rect.x + rect.w / 4, rect.y + rect.h - dpx(3), rect.w / 2, dpx(2)};
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(line, clip), desktop->taskbar_button_selected);
    }
    if (minimized) {
        rmgui_rect_t mark = {rect.x + rect.w / 2 - dpx(2),
                            rect.y + rect.h - dpx(4), dpx(4), dpx(3)};
        showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(mark, clip),
                             window->text_disabled);
    }
    if (icon == 2)
        paint_badge(target, prepare, clip, &badge);
}

static void line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row, const char *text)
{
    int height = rmgui_font_line_height(body_px());
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
        node->rect.y + row * height, text, strlen(text), body_px(), g.style.colors.text);
}

static void compatibility_paint(rmgui_target_t *target, int prepare,
                                const rmgui_layout_snapshot_node_t *node)
{
    int side = dpx(28);
    static uint8_t pixels[2][112 * 112 * RMGUI_FB_BYTES_PER_PIXEL];
    static rmgui_fb_t surfaces[2];
    int i;
    if (!tb.compatibility_model)
        return;
    /* These two u16 examples are static bitmaps, not the live mesh insertions.
     * Their ink changes only with the notification count or pixel extent. */
    if (side != tb.compatibility_side || tb.count != tb.compatibility_count) {
        if (!prepare && target->kind == RMGUI_TARGET_RECORD) {
            rmgui_target_refuse(target, "u16 mesh specimen not prepared");
            return;
        }
        tb.compatibility_side = 0;
        rmgui_mesh_camera_t camera = SHOW(rmgui_mesh_camera_default)();
        rmgui_mesh_style_t styles[2] = {
            SHOW(rmgui_mesh_style_default)(), SHOW(rmgui_mesh_style_start_orb)(0)};
        int badge = SHOW(rmgui_mesh_node_find)(tb.compatibility_model, "NotificationBadge");
        if (SHOW(rmgui_mesh_badge)(tb.compatibility_pose, tb.count) != RMGUI_MESH_OK ||
            SHOW(rmgui_mesh_visible)(tb.compatibility_pose, badge, tb.count != 0) != RMGUI_MESH_OK ||
            SHOW(rmgui_mesh_sample_clip)(tb.compatibility_pose, tb.compatibility_hover_clip, 0, 1) != RMGUI_MESH_OK) {
            note_diagnostic("u16 mesh specimen pose refused");
            return;
        }
        rmgui_rect_t local = {0, 0, side, side};
        for (i = 0; i < 2; ++i) {
            rmgui_fb_t *surface = &surfaces[i];
            *surface = (rmgui_fb_t){side, side, pixels[i]};
            memset(surface->pixels, 0, (size_t)side * (size_t)side * RMGUI_FB_BYTES_PER_PIXEL);
            rmgui_mesh_result_t result = i == 0
                ? SHOW(rmgui_mesh_paint_surface)(surface, local, local, tb.compatibility_pose,
                    &camera, &styles[i], tb.scratch, tb.scratch_bytes)
                : SHOW(rmgui_mesh_paint)(surface, local, local, tb.compatibility_pose,
                    &camera, &styles[i], tb.scratch, tb.scratch_bytes);
            if (result != RMGUI_MESH_OK) {
                note_diagnostic("u16 mesh specimen paint refused");
                return;
            }
        }
        tb.compatibility_count = tb.count;
        tb.compatibility_side = side;
    }
    if (prepare) return;
    for (i = 0; i < 2; ++i) {
        rmgui_rect_t rect = {node->rect.x + node->rect.w - dpx(56 - i * 28),
                            node->rect.y, side, side};
        rmgui_rect_t local = {0, 0, side, side};
        if (i == 0)
            showcase_rmgui_fb_composite(target, 0, &surfaces[i], local, rect, node->clip,
                (rmgui_color_t){255, 255, 255, 255});
        else
            showcase_rmgui_fb_blit_masked(target, 0, &surfaces[i], local, rect, node->clip, rect, 0,
                (rmgui_color_t){255, 255, 255, 255});
    }
}

static void paint_info(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char text[256];
    const rmgui_mesh_large_model_t *m = tb.models[tb.selected];
    int clip = tb.hover_clips[tb.selected];
    int i;
    if (rmgui_rect_intersect(node->rect, node->clip).w <= 0 ||
        rmgui_rect_intersect(node->rect, node->clip).h <= 0)
        return;
    (void)snprintf(text, sizeof text, "%s · %d px mesh · count %d · nodes %u · triangles %u · Hover %.1f s · %s",
                   ICON_NAMES[tb.selected], SIZES[tb.size_index], tb.count, m->node_count, m->triangle_count,
                   clip >= 0 ? (double)m->clips[clip].duration : 0.0,
                   tb.active == 0 || tb.active >= 2 ? "playing" : "rest");
    line(target, prepare, node, 0, text);
    (void)snprintf(text, sizeof text, "GLBs %zu bytes · model records %zu bytes · scratch %zu bytes · CPU/GPU textured cel",
                   tb.embedded_bytes, tb.model_record_bytes, tb.scratch_bytes);
    line(target, prepare, node, 1, text);
    line(target, prepare, node, 2, "Caller model/pose arenas + GLB/JSON/PNG budgets; atlas, dimmed meshes and u16 cel/radial bell");
    line(target, prepare, node, 3, "Paths: TRANSLATION / ROTATION / SCALE · Results: OK / INVALID / UNSUPPORTED / LIMIT / ARGUMENT / STORAGE / MEMORY");
    if (tb.budget_tight)
        (void)snprintf(text, sizeof text,
            "Budget: GLB limit one byte short · result %d (LIMIT) · output unchanged %s · live scene preserved",
            tb.budget_result, tb.budget_unchanged ? "yes" : "no");
    else
        (void)snprintf(text, sizeof text,
            "Budget: host policy · result %d (OK) · measured arena %zu bytes · click Refuse GLB budget to compare",
            tb.budget_result, tb.budget_bytes);
    line(target, prepare, node, 4, text);
    if (rect_inside(node->rect, node->clip)) {
        for (i = 0; i < (int)NAMES_COUNT(PATHS); ++i)
            (void)named(PATHS, NAMES_COUNT(PATHS), PATHS[i].value);
        for (i = 0; i < (int)NAMES_COUNT(RESULTS); ++i)
            (void)named(RESULTS, NAMES_COUNT(RESULTS), RESULTS[i].value);
    }
    compatibility_paint(target, prepare, node);
}

static void paint_taskbar(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    update_active();
    if (cell == CELL_INFO) {
        paint_info(target, prepare, node);
    } else if (cell >= CELL_SIZE && cell < CELL_SIZE + 3) {
        size_t option = (size_t)(cell - CELL_SIZE);
        const rmgui_ui_t ui = {
            .target = target, .font = &g.font, .clip = show_scope_clip(target, node->clip),
            .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
            .skins = assets_binding()
        };
        if (prepare)
            (void)rmgui_choice_prepare(&ui, &tb.size, option);
        else
            (void)rmgui_choice_draw(&ui, &tb.size, option, show_local_rect(target, node->rect));
    } else if (cell == CELL_MINUS || cell == CELL_PLUS) {
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, tb.counts[cell - CELL_MINUS].states, &rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, cell == CELL_MINUS ? "-1" : "+1");
    } else if (cell == CELL_BUDGET) {
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, tb.budget.states, &rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs,
                node->rect, node->clip, tb.budget_tight ? "Restore GLB budget" : "Refuse GLB budget");
    } else {
        desktop_paint(target, prepare, index, node);
    }
}

void taskbar_notifications_change(int delta)
{
    int count = tb.count + delta;
    tb.count = count < 0 ? 0 : count > 99 ? 99 : count;
    {
        const rmgui_layout_snapshot_node_t *node = cell_node(CELL_INFO);
        if (node != NULL) damage_rect(rmgui_rect_intersect(node->rect, node->clip));
    }
    emit_value("notifications", "%d", tb.count);
}

static int taskbar_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t result;
    if (cell == CELL_BUDGET) {
        result = rmgui_button_input(&tb.budget, node_rect(index), in);
        note_result("mesh-budget", result);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            tb.budget_tight = !tb.budget_tight;
            measure_budget();
        }
        return result.consumed;
    }
    if (cell >= CELL_SIZE && cell < CELL_SIZE + 3) {
        rmgui_rect_t options[3];
        int i;
        for (i = 0; i < 3; ++i)
            options[i] = cell_node(CELL_SIZE + i)->rect;
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN)
            tb.size.state.focus = (size_t)(cell - CELL_SIZE);
        result = rmgui_choice_event(&tb.size, options, in);
        if (result.kind == RMGUI_INPUT_RESULT_CHANGE) {
            tb.size_index = result.value;
            g.structure_dirty = 1;
            emit_value("icon-size", "%d", SIZES[tb.size_index]);
        }
        note_result("taskbar-size", result);
        return result.consumed;
    }
    if (cell == CELL_MINUS || cell == CELL_PLUS) {
        result = rmgui_button_input(&tb.counts[cell - CELL_MINUS], node_rect(index), in);
        note_result(cell == CELL_MINUS ? "taskbar-count-minus" : "taskbar-count-plus", result);
        if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE)
            taskbar_notifications_change(cell == CELL_MINUS ? -1 : 1);
        return result.consumed;
    }
    {
        int consumed = desktop_event(index, in);
        update_active();
        return consumed;
    }
}

static unsigned advance_taskbar(uint16_t dt_ms)
{
    unsigned moving = desktop_advance(dt_ms);
    update_active();
    return tb.active == 0 || tb.active >= 2 ? 1 : moving;
}

static int taskbar_hotspots(void)
{
    static char info[256];
    static const char *const size_hot[3] = {"taskbar-size-48", "taskbar-size-56", "taskbar-size-64"};
    int i;
    update_active();
    if (desktop_hotspots() != 0)
        return -1;
    for (i = 0; i < 3; ++i)
        if (push_hotspot(size_hot[i], tb.size.labels[i], g.page, cell_node(CELL_SIZE + i)->rect) != 0)
            return -1;
    if (push_hotspot("taskbar-count-minus", "notifications -1", g.page, cell_node(CELL_MINUS)->rect) != 0 ||
        push_hotspot("taskbar-count-plus", "notifications +1", g.page, cell_node(CELL_PLUS)->rect) != 0 ||
        push_hotspot("mesh-budget", "compare GLB safety budgets", g.page, cell_node(CELL_BUDGET)->rect) != 0)
        return -1;
    (void)snprintf(info, sizeof info, "size=%d count=%d selected=%s active=%s elapsed=%llu result=%d bytes=%zu scratch=%zu budget=%d unchanged=%d arena=%zu",
                   SIZES[tb.size_index], tb.count, ICON_NAMES[tb.selected], tb.active < 0 ? "none" : ICON_NAMES[tb.active],
                   (unsigned long long)elapsed_ms(), tb.paint_result, tb.embedded_bytes, tb.scratch_bytes,
                   tb.budget_result, tb.budget_unchanged, tb.budget_bytes);
    return push_hotspot("taskbar-state", info, g.page, cell_node(CELL_INFO)->rect);
}

const page_hooks_t TASKBAR_PAGE = {build_taskbar, paint_taskbar, taskbar_event, taskbar_hotspots, leave_taskbar, advance_taskbar, NULL, NULL};
