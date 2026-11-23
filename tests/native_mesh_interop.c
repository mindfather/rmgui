#include "gpu_harness.c"
#include "../showcase/gpu/rmgui_showcase_native_mesh.h"
#include "native_metrics.h"
#include <rmgui/mesh_large_paint.h>
#include <time.h>

enum { MI = 6, MW = 400, MH = 120, MAX_BYTES = MW * MH * 16,
    TILE_BYTES = 384 * 384 * 4 };
static rmgui_mesh_large_model_t *models[5];
static rmgui_mesh_large_instance_t *poses[MI];
static rmgui_showcase_mesh_item_t mesh_items[MI];
static rmgui_fb_t placeholders[MI];
static uint8_t placeholder_pixels[MI][TILE_BYTES];
static uint8_t cpu_mesh_pixels[MAX_BYTES], gpu_mesh_pixels[MAX_BYTES], mesh_raw[MAX_BYTES];
static uint8_t underlays[MI][TILE_BYTES], edge_maps[MI][384 * 384];
static uint8_t ui_cpu[MAX_BYTES], ui_gpu[MAX_BYTES];
static recording_t mesh_record;
static int mesh_scale, mesh_width, mesh_height, native_mesh_guard;
static size_t mesh_raster_calls, mesh_buffer_creates, mesh_image_creates;
static size_t measured_frames, measured_draws, measured_uploads;
static double measured_prepare_ms, measured_submit_ms;

/* Test-only reference provenance supplied by gpu_showcase_mesh.c. */
int rmgui_test_mesh_edges(int index, unsigned char *out, size_t capacity, int bits);

/* Test source of the same bounded insertion list consumed by the host bridge. */
int rmgui_showcase_mesh_item(int index, rmgui_showcase_mesh_item_t *out)
{
    if (!out || index < 0 || index >= MI) return -1;
    *out = mesh_items[index]; return 0;
}

rmgui_mesh_result_t __real_rmgui_mesh_large_paint(rmgui_fb_t *, rmgui_rect_t,
    rmgui_rect_t, const rmgui_mesh_large_instance_t *, const rmgui_mesh_camera_t *,
    const rmgui_mesh_style_t *, void *, size_t);
rmgui_mesh_result_t __wrap_rmgui_mesh_large_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_large_instance_t *pose,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch_memory, size_t scratch_size)
{
    if (native_mesh_guard) ++mesh_raster_calls;
    return __real_rmgui_mesh_large_paint(fb, rect, clip, pose, camera, style, scratch_memory, scratch_size);
}

rmgui_mesh_result_t __real_rmgui_mesh_paint(rmgui_fb_t *, rmgui_rect_t,
    rmgui_rect_t, const rmgui_mesh_instance_t *, const rmgui_mesh_camera_t *,
    const rmgui_mesh_style_t *, void *, size_t);
rmgui_mesh_result_t __wrap_rmgui_mesh_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *pose,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *memory, size_t bytes)
{
    if (native_mesh_guard) ++mesh_raster_calls;
    return __real_rmgui_mesh_paint(fb, rect, clip, pose, camera, style, memory, bytes);
}
rmgui_mesh_result_t __real_rmgui_mesh_paint_surface(rmgui_fb_t *, rmgui_rect_t,
    rmgui_rect_t, const rmgui_mesh_instance_t *, const rmgui_mesh_camera_t *,
    const rmgui_mesh_style_t *, void *, size_t);
rmgui_mesh_result_t __wrap_rmgui_mesh_paint_surface(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *pose,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *memory, size_t bytes)
{
    if (native_mesh_guard) ++mesh_raster_calls;
    return __real_rmgui_mesh_paint_surface(fb, rect, clip, pose, camera, style, memory, bytes);
}

static double mesh_now(void *user)
{
    struct timespec time; (void)user;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &time) == 0);
    return time.tv_sec * 1000.0 + time.tv_nsec / 1000000.0;
}
static size_t mesh_draw_count(void *user) { (void)user; return traced_draws; }
static void mesh_trace_buffer(const sg_buffer_desc *desc, sg_buffer buffer, void *user)
{ (void)desc; (void)buffer; (void)user; ++mesh_buffer_creates; }
static void mesh_trace_image(const sg_image_desc *desc, sg_image image, void *user)
{ (void)desc; (void)image; (void)user; ++mesh_image_creates; }

static void mesh_load(void)
{
    static const char *const names[] = {"start", "volume", "bell", "bug", "gear"};
    for (size_t i = 0; i < 5; ++i) {
        char path[128];
        CHECK(snprintf(path, sizeof path, "assets/tycoon/%s.glb", names[i]) > 0);
        FILE *file = fopen(path, "rb"); CHECK(file);
        CHECK(fseek(file, 0, SEEK_END) == 0); long length = ftell(file);
        CHECK(length > 0 && length <= UINT32_MAX);
        CHECK(fseek(file, 0, SEEK_SET) == 0);
        uint8_t *bytes = malloc((size_t)length); CHECK(bytes);
        CHECK(fread(bytes, 1, (size_t)length, file) == (size_t)length);
        CHECK(fclose(file) == 0);
        size_t model_bytes = 0;
        CHECK(rmgui_mesh_large_measure(bytes, (size_t)length, NULL, &model_bytes) == RMGUI_MESH_OK);
        models[i] = malloc(model_bytes); CHECK(models[i]);
        CHECK(rmgui_mesh_large_load(models[i], model_bytes, bytes, (size_t)length, NULL) == RMGUI_MESH_OK);
        free(bytes);
    }
    CHECK(models[0]->clip_count == 1);
    for (int i = 0; i < MI; ++i) {
        int model = i == MI - 1 ? 0 : i % 4 + 1;
        poses[i] = malloc(rmgui_mesh_large_instance_size(models[model])); CHECK(poses[i]);
    }
}

static void mesh_layout(int state)
{
    mesh_width = MW * mesh_scale; mesh_height = MH * mesh_scale;
    for (int i = 0; i < MI; ++i) {
        int model = i == MI - 1 ? 0 : i % 4 + 1;
        CHECK(rmgui_mesh_large_instance_init(poses[i],
            rmgui_mesh_large_instance_size(models[model]), models[model]) == RMGUI_MESH_OK);
        if (state == 1 && i == MI - 1)
            CHECK(rmgui_mesh_large_sample_clip(poses[i], 0,
                models[model]->clips[0].duration * 0.25f, 0) == RMGUI_MESH_OK);
        rmgui_mesh_style_t style = rmgui_mesh_style_default(); style.supersample = state >= 4 ? 2 : 1;
        rmgui_mesh_camera_t camera = rmgui_mesh_camera_default(); camera.scale = 2.2f;
        if (model == 0 && state <= 4) style.outline_width = 0;
        if (state == 3 && i == 2) for (int band = 0; band < 3; ++band)
            for (int c = 0; c < 3; ++c) style.bands[band][c] *= 0.6f;
        int side = state >= 5 ? (state == 5 ? 24 : state == 6 ? 32 : state == 7 ? 40 : 48) * mesh_scale :
            state == 4 ? (model == 0 ? (10 * (24 * mesh_scale) + 4) / 9 : 16 * mesh_scale) :
            (model == 0 ? 72 : 48) * mesh_scale;
        int x = (8 + i * 60) * mesh_scale, y = (model == 0 ? 28 : 52) * mesh_scale;
        placeholders[i] = (rmgui_fb_t){side, side, placeholder_pixels[i]};
        mesh_items[i] = (rmgui_showcase_mesh_item_t){.icon = model,
            .active = state == 2 && i == 1, .minimized = state == 3 && i == 2,
            .hovered = state == 1 && model == 0, .notification_count = state == 2 ? 12 : 0,
            .model_generation = 1, .instance = poses[i], .camera = camera, .style = style,
            .rect = {x, y, side, side}, .clip = {0, 0, mesh_width, mesh_height},
            .underlay = &placeholders[i]};
    }
}

static rmgui_rect_t mesh_mark(int index)
{
    rmgui_rect_t r = mesh_items[index].rect;
    return (rmgui_rect_t){r.x + 3 * mesh_scale, r.y + r.h - 4 * mesh_scale,
        15 * mesh_scale, 3 * mesh_scale};
}

static void mesh_ui(rmgui_target_t *t, int phase)
{
    if (phase == 0) {
        rmgui_draw_fill_rect_to(t, (rmgui_rect_t){0, 0, mesh_width, mesh_height},
            (rmgui_color_t){31, 43, 67, 255});
        rmgui_draw_fill_rect_to(t, (rmgui_rect_t){0, 66 * mesh_scale, mesh_width, 54 * mesh_scale},
            (rmgui_color_t){76, 91, 114, 255});
        return;
    }
    for (int i = 0; i < MI; ++i) if (mesh_items[i].active || mesh_items[i].minimized)
        rmgui_draw_fill_rect_to(t, mesh_mark(i), mesh_items[i].active ?
            (rmgui_color_t){255, 211, 38, 255} : (rmgui_color_t){121, 130, 148, 255});
    if (mesh_items[0].notification_count)
        rmgui_draw_fill_rect_to(t, (rmgui_rect_t){45 * mesh_scale, 54 * mesh_scale,
            9 * mesh_scale, 9 * mesh_scale}, (rmgui_color_t){210, 31, 49, 255});
}

static void mesh_oracle(void)
{
    rmgui_fb_t fb = {mesh_width, mesh_height, cpu_mesh_pixels};
    rmgui_target_t cpu = rmgui_target_cpu(&fb); mesh_ui(&cpu, 0);
    for (int i = 0; i < MI; ++i) {
        rmgui_showcase_mesh_item_t *p = &mesh_items[i];
        for (int y = 0; y < p->rect.h; ++y)
            memcpy(underlays[i] + (size_t)y * (size_t)p->rect.w * 4,
                fb.pixels + ((size_t)(p->rect.y + y) * (size_t)mesh_width + (size_t)p->rect.x) * 4,
                (size_t)p->rect.w * 4);
        size_t bytes = rmgui_mesh_large_scratch_size(p->instance->model, p->rect.w, p->rect.h, p->style.supersample);
        void *memory = malloc(bytes); CHECK(memory);
        CHECK(rmgui_mesh_large_paint(&fb, p->rect, p->clip, p->instance, &p->camera,
            &p->style, memory, bytes) == RMGUI_MESH_OK); free(memory);
        CHECK(rmgui_test_mesh_edges(i, edge_maps[i], sizeof edge_maps[i], 8) == 0);
    }
    mesh_ui(&cpu, 1);
}

static void mesh_record_scene(int omit)
{
    rmgui_target_t target = reset(&mesh_record, mesh_width, mesh_height);
    mesh_ui(&target, 0);
    for (int i = 0; i < MI; ++i) if (i != omit) {
        rmgui_showcase_mesh_item_t *p = &mesh_items[i];
        rmgui_fb_composite_to(&target, p->underlay, (rmgui_rect_t){0, 0, p->rect.w, p->rect.h},
            p->rect, p->clip, p->rect, 0, NULL, p->rect, 0, (rmgui_color_t){255,255,255,255});
    }
    mesh_ui(&target, 1);
    CHECK(rmgui_target_finish(&mesh_record.stream) == RMGUI_TARGET_OK);
}

static void mesh_render(rmgui_native_t *native, rmgui_showcase_native_mesh_t *bridge, int control)
{
    native_mesh_guard = 1;
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) == 0);
    native_mesh_guard = 0;
    rmgui_showcase_native_mesh_stats_t stats = rmgui_showcase_native_mesh_stats(bridge);
    CHECK(stats.cpu_rasterizations == 0 && mesh_raster_calls == 0 && stats.gpu_ms == -1);
    measured_prepare_ms += stats.prepare_ms; measured_submit_ms += stats.draw_submit_ms;
    measured_draws += stats.draws; measured_uploads += stats.geometry_uploads; ++measured_frames;
    size_t count;
    const rmgui_native_external_t *table = rmgui_showcase_native_mesh_external(bridge, &count);
    CHECK(count == MI);
    rmgui_native_external_t external[MI]; memcpy(external, table, sizeof external);
    for (int i = 0; i < MI; ++i) CHECK(external[i].representation == RMGUI_NATIVE_PREMULTIPLIED_RGBA &&
        external[i].binding.v_up == 1 && external[i].binding.width == mesh_items[i].rect.w);
    sg_image wrong_image = {0}; sg_view wrong_view = {0};
    if (control == 2) external[MI - 1].binding.v_up = 0;
    if (control == 3) {
        int side = mesh_items[MI - 1].rect.w;
        static uint8_t wrong_pixels[TILE_BYTES];
        for (int i = 0; i < side * side; ++i) {
            wrong_pixels[4 * i] = wrong_pixels[4 * i + 2] = wrong_pixels[4 * i + 3] = 255;
            wrong_pixels[4 * i + 1] = 0;
        }
        wrong_image = sg_make_image(&(sg_image_desc){.width = side, .height = side,
            .pixel_format = SG_PIXELFORMAT_RGBA8,
            .data.mip_levels[0] = {wrong_pixels, (size_t)side * (size_t)side * 4}});
        wrong_view = sg_make_view(&(sg_view_desc){.texture.image = wrong_image});
        external[MI - 1].binding.image = wrong_image;
        external[MI - 1].binding.view = wrong_view;
    }
    if (control == 1) { --count; }
    mesh_record_scene(control == 1 ? MI - 1 : -1);
    sg_image image = sg_make_image(&(sg_image_desc){.width = mesh_width, .height = mesh_height,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .usage.color_attachment = true});
    sg_view attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = image});
    CHECK(rmgui_native_prepare(native, &mesh_record.stream, &(rmgui_native_prepare_desc_t){
        .width = mesh_width, .height = mesh_height, .transparent_initial = 1,
        .external_resources = external, .external_resource_count = count}) == RMGUI_NATIVE_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = attachment,
        .action.colors[0].load_action = SG_LOADACTION_CLEAR});
    CHECK(rmgui_native_consume(native) == RMGUI_NATIVE_OK);
    glReadPixels(0, 0, mesh_width, mesh_height, GL_RGBA, GL_UNSIGNED_BYTE, mesh_raw);
    sg_end_pass();
    for (int y = 0; y < mesh_height; ++y)
        memcpy(gpu_mesh_pixels + (size_t)y * (size_t)mesh_width * 4,
            mesh_raw + (size_t)(mesh_height - 1 - y) * (size_t)mesh_width * 4, (size_t)mesh_width * 4);
    CHECK(rmgui_native_stats(native).cpu_fallbacks == 0);
    sg_commit(); sg_destroy_view(attachment); sg_destroy_image(image);
    if (wrong_view.id) sg_destroy_view(wrong_view);
    if (wrong_image.id) sg_destroy_image(wrong_image);
}

static int covered_by_mark(int index, int x, int y)
{
    if (mesh_items[index].active || mesh_items[index].minimized) {
        rmgui_rect_t m = mesh_mark(index);
        if (x >= m.x && y >= m.y && x < m.x + m.w && y < m.y + m.h) return 1;
    }
    return mesh_items[0].notification_count && x >= 45 * mesh_scale && y >= 54 * mesh_scale &&
        x < 54 * mesh_scale && y < 63 * mesh_scale;
}

/* Same insertion-local max, flat 5x5 interior, MAE and silhouette tests as the
 * exact browser gate. Reference-derived triangle edges alone exempt interiors. */
static int mesh_compare_insertion(int index, int verbose)
{
    rmgui_rect_t r = mesh_items[index].rect;
    double sum = 0, interior = 0; size_t flat_count = 0, candidates = 0, excluded = 0;
    size_t intersection = 0, union_count = 0; unsigned max[3] = {0};
    for (int y = 0; y < r.h; ++y) for (int x = 0; x < r.w; ++x) {
        size_t local = (size_t)y * (size_t)r.w + (size_t)x;
        size_t at = ((size_t)(r.y + y) * (size_t)mesh_width + (size_t)(r.x + x)) * 4;
        int cpu_ink = 0, gpu_ink = 0, occluded = covered_by_mark(index, r.x + x, r.y + y);
        for (int c = 0; c < 3; ++c) {
            cpu_ink |= !occluded && abs(cpu_mesh_pixels[at + c] - underlays[index][4 * local + c]) > 8;
            gpu_ink |= !occluded && abs(gpu_mesh_pixels[at + c] - underlays[index][4 * local + c]) > 8;
        }
        union_count += cpu_ink || gpu_ink; intersection += cpu_ink && gpu_ink;
        int flat = cpu_ink && x >= 2 && y >= 2 && x < r.w - 2 && y < r.h - 2;
        for (int dy = -2; flat && dy <= 2; ++dy) for (int dx = -2; flat && dx <= 2; ++dx) {
            size_t q = ((size_t)(r.y + y + dy) * (size_t)mesh_width + (size_t)(r.x + x + dx)) * 4;
            if (covered_by_mark(index, r.x + x + dx, r.y + y + dy)) flat = 0;
            for (int c = 0; c < 3; ++c) if (abs(cpu_mesh_pixels[q + c] - cpu_mesh_pixels[at + c]) > 2) flat = 0;
        }
        if (flat) { ++candidates; if (edge_maps[index][local]) { ++excluded; flat = 0; } }
        if (flat) ++flat_count;
        for (int c = 0; c < 3; ++c) {
            unsigned delta = (unsigned)abs(cpu_mesh_pixels[at + c] - gpu_mesh_pixels[at + c]);
            sum += delta; if (flat) interior += delta;
            if (!edge_maps[index][local] && delta > max[c]) max[c] = delta;
        }
    }
    double small = fmin(1, fmax(0, (r.w - 48.0) / 16)), large = fmin(1, fmax(0, (r.w - 64.0) / 192));
    double area = (2.8 / 2.2) * (2.8 / 2.2);
    double limit = (r.w <= 64 ? 8.5 + (6.3 - 8.5) * small : 6.3 + (2.0 - 6.3) * large) * area;
    double minimum_iou = 1 - (1 - (r.w <= 64 ? .90 + (.925 - .90) * small : .925 + (.975 - .925) * large)) * area;
    double mae = sum / (r.w * r.h * 3.0), flat_mae = flat_count ? interior / (flat_count * 3) : 0;
    double iou = union_count ? (double)intersection / union_count : 0;
    int good = max[0] <= 205 && max[1] <= 200 && max[2] <= 215 && mae <= limit &&
        flat_mae <= .1 && iou >= minimum_iou && (!candidates || excluded * 2 <= candidates);
    if (verbose || !good) printf("%s native-mesh item=%d size=%d max=%u,%u,%u mae=%.9g/%.9g interior=%.9g/.1 flat=%zu edges=%zu/%zu iou=%.9g/%.9g\n",
        good ? "PASS" : "FAIL", index, r.w, max[0], max[1], max[2], mae, limit, flat_mae,
        flat_count, excluded, candidates, iou, minimum_iou);
    return good;
}

static void mesh_compare_ui(void)
{
    size_t bytes = (size_t)mesh_width * (size_t)mesh_height * 4;
    memcpy(ui_cpu, cpu_mesh_pixels, bytes); memcpy(ui_gpu, gpu_mesh_pixels, bytes);
    for (int i = 0; i < MI; ++i) {
        rmgui_rect_t r = mesh_items[i].rect;
        for (int y = r.y; y < r.y + r.h; ++y) for (int x = r.x; x < r.x + r.w; ++x)
            if (!covered_by_mark(i, x, y)) {
                size_t at = ((size_t)y * (size_t)mesh_width + (size_t)x) * 4;
                memset(ui_cpu + at, 0, 4); memset(ui_gpu + at, 0, 4);
            }
    }
    native_report report;
    CHECK(native_compare(NATIVE_RECT,
        (native_image){ui_cpu, mesh_width, mesh_height, (size_t)mesh_width * 4},
        (native_image){ui_gpu, mesh_width, mesh_height, (size_t)mesh_width * 4}, NULL, &report));
}

static void mesh_retention(rmgui_showcase_native_mesh_t *bridge, int animated)
{
    size_t buffers = mesh_buffer_creates, images = mesh_image_creates, draws = traced_draws;
    native_mesh_guard = 1;
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) == 0);
    native_mesh_guard = 0;
    rmgui_showcase_native_mesh_stats_t s = rmgui_showcase_native_mesh_stats(bridge);
    CHECK(s.draws == 0 && s.conversion_draws == 0 && s.geometry_uploads == 0 && s.retained_hits == MI);
    CHECK(s.damage.w == 0 && s.damage.h == 0 && mesh_buffer_creates == buffers &&
        mesh_image_creates == images && traced_draws == draws && mesh_raster_calls == 0);
    sg_commit();
    if (!animated) return;
    for (int step = 1; step <= 2; ++step) {
        CHECK(rmgui_mesh_large_sample_clip(poses[MI - 1], 0,
            models[0]->clips[0].duration * (0.3f + 0.1f * step), 0) == RMGUI_MESH_OK);
        CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) == 0);
        s = rmgui_showcase_native_mesh_stats(bridge);
        CHECK(s.draws == 2 && s.item_draws[MI - 1] == 2 && s.conversion_draws == 1 &&
            s.geometry_uploads == 0 && s.retained_hits == MI - 1 && mesh_buffer_creates == buffers);
        sg_commit();
    }
    rmgui_rect_t old = mesh_items[MI - 1].rect;
    mesh_items[MI - 1].rect.x += 3 * mesh_scale;
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) == 0);
    s = rmgui_showcase_native_mesh_stats(bridge);
    CHECK(s.draws == 0 && s.damage.x == old.x && s.damage.y == old.y &&
        s.damage.w == old.w + 3 * mesh_scale && s.damage.h == old.h);
    sg_commit(); mesh_items[MI - 1].rect = old;
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, 0) == 0);
    s = rmgui_showcase_native_mesh_stats(bridge); CHECK(s.draws == 0 && s.damage.w > 0);
    sg_commit();
    size_t count = 123;
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY + 1) != 0);
    CHECK(rmgui_showcase_native_mesh_external(bridge, &count) && count == 0);
    CHECK(mesh_buffer_creates == buffers && mesh_raster_calls == 0);
}

static void mesh_invalidation(rmgui_showcase_native_mesh_t *bridge)
{
    size_t buffers = mesh_buffer_creates;
    mesh_layout(0);
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) == 0); sg_commit();
    for (int kind = 0; kind < 4; ++kind) {
        if (kind == 0) mesh_items[MI - 1].camera.scale += 0.1f;
        if (kind == 1) mesh_items[MI - 1].style.bands[0][0] *= 0.9f;
        if (kind == 2) {
            mesh_items[MI - 1].rect.w += mesh_scale;
            mesh_items[MI - 1].rect.h += mesh_scale;
            placeholders[MI - 1].width += mesh_scale;
            placeholders[MI - 1].height += mesh_scale;
        }
        if (kind == 3) ++mesh_items[MI - 1].model_generation;
        native_mesh_guard = 1;
        CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) == 0);
        native_mesh_guard = 0;
        rmgui_showcase_native_mesh_stats_t s = rmgui_showcase_native_mesh_stats(bridge);
        CHECK(s.draws == 2 && s.conversion_draws == 1 && s.retained_hits == MI - 1 &&
            s.geometry_uploads == (size_t)(kind == 3));
        CHECK(mesh_buffer_creates == buffers + (kind == 3 ? 2u : 0u)); sg_commit();
        CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) == 0);
        s = rmgui_showcase_native_mesh_stats(bridge);
        CHECK(s.draws == 0 && s.geometry_uploads == 0 && s.retained_hits == MI); sg_commit();
    }
    size_t draws = traced_draws, images = mesh_image_creates;
    mesh_items[1].underlay = mesh_items[0].underlay;
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) != 0);
    CHECK(traced_draws == draws && mesh_image_creates == images);
    mesh_items[1].underlay = &placeholders[1];
    ++placeholders[1].width;
    CHECK(rmgui_showcase_native_mesh_prepare(bridge, mesh_items, MI) != 0);
    CHECK(traced_draws == draws && mesh_image_creates == images); --placeholders[1].width;
    CHECK(mesh_raster_calls == 0);
    puts("PASS native-mesh camera/style/size/generation invalidation; duplicate/extent refusal before draws");
}

int main(void)
{
    CHECK(context_open()); mesh_load();
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}, .logger.func = logger,
        .image_pool_size = 256, .view_pool_size = 512, .buffer_pool_size = 128,
        .pipeline_pool_size = 256});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw = trace_draw, .draw_ex = trace_draw_ex,
        .make_buffer = mesh_trace_buffer, .make_image = mesh_trace_image});
    rmgui_showcase_native_mesh_t *bridge = NULL;
    CHECK(rmgui_showcase_native_mesh_create(&bridge, &(rmgui_showcase_native_mesh_desc_t){
        .now_ms = mesh_now, .draw_count = mesh_draw_count}) == 0);
    rmgui_native_t *native = NULL;
    rmgui_native_desc_t desc = {.storage = {.instances = 128, .resources = 32,
        .upload_bytes = 1024 * 1024, .atlas_width = 32, .atlas_height = 32, .glyphs = 8,
        .resource_width = 384, .resource_height = 384, .image_resources = 8},
        .vertices = 32, .indices = 64, .parameters = 128, .runs = 32, .passes = 8, .dependencies = 8};
    CHECK(rmgui_native_create(&native, &desc) == RMGUI_NATIVE_OK);
    for (mesh_scale = 1; mesh_scale <= 2; ++mesh_scale) for (int state = 0; state < 9; ++state) {
        mesh_layout(state); mesh_oracle(); mesh_render(native, bridge, 0);
        for (int i = 0; i < MI; ++i) CHECK(mesh_compare_insertion(i, 1));
        mesh_compare_ui(); mesh_retention(bridge, state < 4);
        if (state == 0) {
            mesh_layout(state); mesh_oracle();
            for (int control = 1; control <= 3; ++control) {
                mesh_render(native, bridge, control);
                CHECK(!mesh_compare_insertion(MI - 1, 0));
                printf("PASS native-mesh negative-control=%s rejected\n",
                    control == 1 ? "omit" : control == 2 ? "flip-orientation" : "omit-texture");
            }
        }
    }
    CHECK(measured_uploads == MI && mesh_raster_calls == 0);
    printf("PASS native-mesh measured software-only frames=%zu geometry-uploads=%zu draws=%zu cpu-rasterizations=%zu prepare-ms=%.6f draw-submit-ms=%.6f gpu-ms=unavailable\n",
        measured_frames, measured_uploads, measured_draws, mesh_raster_calls, measured_prepare_ms, measured_submit_ms);
    mesh_invalidation(bridge);
    rmgui_native_release(native); rmgui_showcase_native_mesh_release(bridge);
    CHECK(glGetError() == GL_NO_ERROR && log_errors == 0);
    sg_shutdown(); context_close();
    for (int i = 0; i < 5; ++i) { rmgui_mesh_large_release(models[i]); free(models[i]); }
    for (int i = 0; i < MI; ++i) free(poses[i]);
    return 0;
}
