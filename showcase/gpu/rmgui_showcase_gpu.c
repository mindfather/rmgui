/* Browser-owned WebGL2 lifecycle; CPU painters feed gpu_sokol surfaces.
 * Encoded UI layers are decoded before linear blending in the SRGB8A8 scene.
 * The final pass encodes exactly once for the RGBA8 browser swapchain. */
#define SOKOL_IMPL
#include <rmgui/gpu_mesh.h>
#include <rmgui/gpu_cloud_orb.h>
#include "../rmgui_showcase.h"
#include <emscripten.h>
#include <emscripten/html5.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

enum { ITEMS = 5 };
static struct {
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
    rmgui_gpu_t *compositor;
    rmgui_gpu_surface_t *sheet, *tiles[ITEMS];
    rmgui_gpu_mesh_t *meshes[ITEMS];
    const rmgui_mesh_model_t *models[ITEMS];
    uint64_t generations[ITEMS];
    int tile_w[ITEMS], tile_h[ITEMS];
    rmgui_gpu_cloud_orb_t *cloud;
    rmgui_gpu_cloud_orb_motion_t motion;
    sg_image scene_image, stage_image, depth_image;
    sg_view scene_attachment, scene_texture, stage_attachment, stage_texture, depth_attachment;
    sg_sampler sampler;
    sg_shader encode_shader, decode_shader;
    sg_pipeline encode_pipeline, decode_pipeline;
    sg_buffer triangle;
    unsigned frames;
    int width, height, failed, ready;
    char diagnostic[256], info[4096];
} host;

static int fail(const char *message)
{
    if (!host.failed) (void)snprintf(host.diagnostic, sizeof host.diagnostic, "%s", message);
    host.failed = 1;
    return -1;
}

static void logger(const char *tag, uint32_t level, uint32_t item,
                   const char *message, uint32_t line, const char *file, void *user)
{
    (void)tag; (void)item; (void)line; (void)file; (void)user;
    if (level <= 1) (void)fail(message ? message : "GPU backend failure");
}

static void release_targets(void)
{
    rmgui_gpu_surface_destroy(host.sheet);
    host.sheet = NULL;
    if (host.scene_texture.id) sg_destroy_view(host.scene_texture);
    if (host.scene_attachment.id) sg_destroy_view(host.scene_attachment);
    if (host.stage_texture.id) sg_destroy_view(host.stage_texture);
    if (host.stage_attachment.id) sg_destroy_view(host.stage_attachment);
    if (host.depth_attachment.id) sg_destroy_view(host.depth_attachment);
    if (host.scene_image.id) sg_destroy_image(host.scene_image);
    if (host.stage_image.id) sg_destroy_image(host.stage_image);
    if (host.depth_image.id) sg_destroy_image(host.depth_image);
    host.scene_texture = host.scene_attachment = host.stage_texture =
        host.stage_attachment = host.depth_attachment = (sg_view){0};
    host.scene_image = host.stage_image = host.depth_image = (sg_image){0};
    host.width = host.height = 0;
}

/* Release GPU resources before the core releases its borrowed model data. */
EMSCRIPTEN_KEEPALIVE void rmgui_showcase_gpu_shutdown(void)
{
    if (host.context <= 0) return;
    if (sg_isvalid()) {
        release_targets();
        for (int i = 0; i < ITEMS; ++i) {
            rmgui_gpu_mesh_destroy(host.meshes[i]);
            rmgui_gpu_surface_destroy(host.tiles[i]);
            host.meshes[i] = NULL;
            host.tiles[i] = NULL;
        }
        rmgui_gpu_cloud_orb_destroy(host.cloud);
        rmgui_gpu_destroy(host.compositor);
        if (host.encode_pipeline.id) sg_destroy_pipeline(host.encode_pipeline);
        if (host.decode_pipeline.id) sg_destroy_pipeline(host.decode_pipeline);
        if (host.encode_shader.id) sg_destroy_shader(host.encode_shader);
        if (host.decode_shader.id) sg_destroy_shader(host.decode_shader);
        if (host.triangle.id) sg_destroy_buffer(host.triangle);
        if (host.sampler.id) sg_destroy_sampler(host.sampler);
        sg_shutdown();
    }
    emscripten_webgl_destroy_context(host.context);
    host.context = 0;
    host.ready = 0;
}

static sg_shader transfer_shader(const char *fragment)
{
    static const char vertex[] =
        "#version 300 es\nprecision highp float;\n"
        "in vec2 position;out vec2 uv;"
        "void main(){gl_Position=vec4(position,0,1);uv=position*0.5+0.5;}";
    return sg_make_shader(&(sg_shader_desc){
        .vertex_func.source = vertex, .fragment_func.source = fragment,
        .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT, .glsl_name = "position"},
        .views[0].texture = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .image_type = SG_IMAGETYPE_2D, .sample_type = SG_IMAGESAMPLETYPE_FLOAT},
        .samplers[0] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .sampler_type = SG_SAMPLERTYPE_FILTERING},
        .texture_sampler_pairs[0] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .view_slot = 0, .sampler_slot = 0, .glsl_name = "picture"}});
}

static int create_transfer(void)
{
    static const float vertices[] = {-1, -1, 3, -1, -1, 3};
    static const char encode[] =
        "#version 300 es\nprecision highp float;\n"
        "uniform sampler2D picture;in vec2 uv;out vec4 color;"
        "void main(){vec3 c=clamp(texture(picture,uv).rgb,0.0,1.0);"
        "vec3 e=mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055,"
        "step(vec3(0.0031308),c));color=vec4(e,1);}";
    static const char decode[] =
        "#version 300 es\nprecision highp float;\n"
        "uniform sampler2D picture;in vec2 uv;out vec4 color;"
        "void main(){vec4 p=texture(picture,uv);if(p.a<=0.0)discard;"
        /* gpu_sokol staged straight-alpha CPU pixels onto transparent black. */
        "vec3 e=clamp(p.rgb/p.a,0.0,1.0);"
        "vec3 c=mix(e/12.92,pow((e+0.055)/1.055,vec3(2.4)),"
        "step(vec3(0.04045),e));color=vec4(c,p.a);}";
    host.sampler = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = SG_FILTER_NEAREST, .mag_filter = SG_FILTER_NEAREST,
        .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE});
    host.triangle = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(vertices)});
    host.encode_shader = transfer_shader(encode);
    host.decode_shader = transfer_shader(decode);
    sg_pipeline_desc pipeline = {
        .shader = host.encode_shader, .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2,
        .depth = {.pixel_format = SG_PIXELFORMAT_DEPTH, .compare = SG_COMPAREFUNC_ALWAYS},
        .sample_count = 1, .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8};
    host.encode_pipeline = sg_make_pipeline(&pipeline);
    pipeline.shader = host.decode_shader;
    pipeline.colors[0].pixel_format = SG_PIXELFORMAT_SRGB8A8;
    pipeline.colors[0].blend = (sg_blend_state){
        .enabled = true, .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA,
        .dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
        .src_factor_alpha = SG_BLENDFACTOR_ONE,
        .dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA};
    host.decode_pipeline = sg_make_pipeline(&pipeline);
    return sg_query_sampler_state(host.sampler) == SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(host.triangle) == SG_RESOURCESTATE_VALID &&
        sg_query_shader_state(host.encode_shader) == SG_RESOURCESTATE_VALID &&
        sg_query_shader_state(host.decode_shader) == SG_RESOURCESTATE_VALID &&
        sg_query_pipeline_state(host.encode_pipeline) == SG_RESOURCESTATE_VALID &&
        sg_query_pipeline_state(host.decode_pipeline) == SG_RESOURCESTATE_VALID;
}

static int resize_targets(int width, int height)
{
    release_targets();
    host.scene_image = sg_make_image(&(sg_image_desc){
        .width = width, .height = height, .pixel_format = SG_PIXELFORMAT_SRGB8A8,
        .sample_count = 1, .usage.color_attachment = true});
    host.stage_image = sg_make_image(&(sg_image_desc){
        .width = width, .height = height, .pixel_format = SG_PIXELFORMAT_RGBA8,
        .sample_count = 1, .usage.color_attachment = true});
    host.depth_image = sg_make_image(&(sg_image_desc){
        .width = width, .height = height, .pixel_format = SG_PIXELFORMAT_DEPTH,
        .sample_count = 1, .usage.depth_stencil_attachment = true});
    host.scene_attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = host.scene_image});
    host.scene_texture = sg_make_view(&(sg_view_desc){.texture.image = host.scene_image});
    host.stage_attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = host.stage_image});
    host.stage_texture = sg_make_view(&(sg_view_desc){.texture.image = host.stage_image});
    host.depth_attachment = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = host.depth_image});
    if (sg_query_image_state(host.scene_image) != SG_RESOURCESTATE_VALID ||
        sg_query_image_state(host.stage_image) != SG_RESOURCESTATE_VALID ||
        sg_query_image_state(host.depth_image) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(host.scene_attachment) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(host.scene_texture) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(host.stage_attachment) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(host.stage_texture) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(host.depth_attachment) != SG_RESOURCESTATE_VALID ||
        rmgui_gpu_surface_create(host.compositor, &host.sheet, width, height) != RMGUI_GPU_OK)
        return fail("GPU sheet or scene allocation failed for this viewport");
    host.width = width;
    host.height = height;
    return 0;
}

static void transfer(sg_pipeline pipeline, sg_view texture)
{
    sg_apply_viewport(0, 0, host.width, host.height, true);
    sg_apply_scissor_rect(0, 0, host.width, host.height, true);
    sg_apply_pipeline(pipeline);
    sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = host.triangle,
        .views[0] = texture, .samplers[0] = host.sampler});
    sg_draw(0, 3, 1);
}

static void begin_scene(int clear)
{
    sg_begin_pass(&(sg_pass){
        .attachments = {.colors[0] = host.scene_attachment,
            .depth_stencil = host.depth_attachment},
        .action = {.colors[0] = {.load_action = clear ? SG_LOADACTION_CLEAR : SG_LOADACTION_LOAD,
            .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 1}},
            .depth = {.load_action = SG_LOADACTION_CLEAR, .clear_value = 1.0f}}});
}

/* Stage one CPU layer in encoded RGBA8, then straight-over it in linear space. */
static int composite(const rmgui_gpu_surface_t *surface, rmgui_rect_t dst,
                     rmgui_rect_t clip, int clear)
{
    sg_begin_pass(&(sg_pass){
        .attachments = {.colors[0] = host.stage_attachment,
            .depth_stencil = host.depth_attachment},
        .action = {.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}},
            .depth = {.load_action = SG_LOADACTION_DONTCARE}}});
    rmgui_gpu_begin(host.compositor, &(rmgui_gpu_frame_t){host.width, host.height});
    int result = rmgui_gpu_draw_surface(host.compositor, surface, dst, clip);
    rmgui_gpu_end(host.compositor);
    sg_end_pass();
    if (result != RMGUI_GPU_OK) return fail("GPU compositor refused a CPU layer");
    begin_scene(clear);
    transfer(host.decode_pipeline, host.stage_texture);
    sg_end_pass();
    return host.failed ? -1 : 0;
}

static float linear_channel(uint8_t byte)
{
    float value = (float)byte / 255.0f;
    return value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
}

static int mesh_frame(const rmgui_showcase_mesh_item_t *item, int slot)
{
    const rmgui_gpu_desc_t desc = {SG_PIXELFORMAT_SRGB8A8, SG_PIXELFORMAT_DEPTH, 1};
    if (host.models[slot] != item->instance->model ||
        host.generations[slot] != item->model_generation) {
        rmgui_gpu_mesh_destroy(host.meshes[slot]);
        host.meshes[slot] = NULL;
        if (rmgui_gpu_mesh_create(&host.meshes[slot], &desc, item->instance->model) != RMGUI_GPU_OK)
            return fail("GPU taskbar model upload failed");
        host.models[slot] = item->instance->model;
        host.generations[slot] = item->model_generation;
    }
    if (host.tile_w[slot] != item->underlay->width || host.tile_h[slot] != item->underlay->height) {
        rmgui_gpu_surface_destroy(host.tiles[slot]);
        host.tiles[slot] = NULL;
        if (rmgui_gpu_surface_create(host.compositor, &host.tiles[slot],
                item->underlay->width, item->underlay->height) != RMGUI_GPU_OK)
            return fail("GPU taskbar underlay allocation failed");
        host.tile_w[slot] = item->underlay->width;
        host.tile_h[slot] = item->underlay->height;
    }
    if (rmgui_gpu_surface_write(host.tiles[slot], item->underlay,
            (rmgui_rect_t){0, 0, item->underlay->width, item->underlay->height}) != RMGUI_GPU_OK)
        return fail("GPU taskbar underlay upload failed");
    return 0;
}

static int draw_item(const rmgui_showcase_mesh_item_t *item, int slot)
{
    begin_scene(0);
    const rmgui_gpu_frame_t frame = {host.width, host.height};
    if (item->icon == 0) {
        rmgui_gpu_cloud_orb_params_t params = rmgui_gpu_cloud_orb_default_params(
            (float)item->rect.w / (float)item->rect.h);
        params.motion[0] = (float)host.motion.phase;
        params.motion[1] = (float)host.motion.activity;
        params.dark_color[0] = linear_channel(item->cloud_dark.r);
        params.dark_color[1] = linear_channel(item->cloud_dark.g);
        params.dark_color[2] = linear_channel(item->cloud_dark.b);
        params.light_color[0] = linear_channel(item->cloud_light.r);
        params.light_color[1] = linear_channel(item->cloud_light.g);
        params.light_color[2] = linear_channel(item->cloud_light.b);
        rmgui_gpu_cloud_orb_begin(host.cloud, &frame);
        int result = rmgui_gpu_cloud_orb_draw(host.cloud, &params, item->rect, item->clip);
        rmgui_gpu_cloud_orb_end(host.cloud);
        if (result != RMGUI_GPU_OK) {
            sg_end_pass();
            return fail("GPU cloud orb refused the frame");
        }
    }
    rmgui_mesh_style_t style = item->style;
    if (item->icon == 0) {
        /* The cloud volume supplies the interior; retain the GLB glass alpha. */
        style = rmgui_mesh_style_default();
        style.outline_width = 0;
        style.rim_threshold = 0.82f;
        style.rim_tint[0] = style.rim_tint[1] = style.rim_tint[2] = 0.25f;
    }
    rmgui_gpu_mesh_begin(host.meshes[slot], &frame);
    int result = rmgui_gpu_mesh_draw(host.meshes[slot], item->instance,
        item->rect, item->clip, &item->camera, &style);
    rmgui_gpu_mesh_end(host.meshes[slot]);
    sg_end_pass();
    return result == RMGUI_GPU_OK && !host.failed ? 0 : fail("GPU mesh refused the frame");
}

/* Initialize WebGL2 after the shared core; failure leaves the CPU core usable. */
EMSCRIPTEN_KEEPALIVE int rmgui_showcase_gpu_init(void)
{
    EmscriptenWebGLContextAttributes attr;
    emscripten_webgl_init_context_attributes(&attr);
    attr.majorVersion = 2;
    attr.minorVersion = 0;
    attr.alpha = EM_FALSE;
    attr.depth = EM_TRUE;
    attr.stencil = EM_FALSE;
    attr.antialias = EM_FALSE;
    attr.preserveDrawingBuffer = EM_TRUE;
    host.context = emscripten_webgl_create_context("#rmgui-canvas", &attr);
    if (host.context <= 0 ||
        emscripten_webgl_make_context_current(host.context) != EMSCRIPTEN_RESULT_SUCCESS)
        return fail("WebGL2 context creation failed");
    sg_setup(&(sg_desc){.environment.defaults = {
        .color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_DEPTH,
        .sample_count = 1}, .logger.func = logger});
    const rmgui_gpu_desc_t ui = {SG_PIXELFORMAT_RGBA8, SG_PIXELFORMAT_DEPTH, 1};
    const rmgui_gpu_desc_t scene = {SG_PIXELFORMAT_SRGB8A8, SG_PIXELFORMAT_DEPTH, 1};
    if (!sg_isvalid() || !create_transfer() ||
        rmgui_gpu_create(&host.compositor, &ui) != RMGUI_GPU_OK ||
        rmgui_gpu_cloud_orb_create(&host.cloud, &scene) != RMGUI_GPU_OK || host.failed)
        return fail("WebGL2 compositor resources could not be created");
    host.ready = 1;
    return 0;
}

/* Present the shared core frame. dirty is device pixels; dt is core elapsed ms.
 * Zero dirty extents retain the sheet upload. Return 0 idle, 1 next frame,
 * -1 failure (the CPU core remains usable). */
EMSCRIPTEN_KEEPALIVE int rmgui_showcase_gpu_present(int x, int y, int w, int h, unsigned dt)
{
    if (!host.ready || host.failed) return -1;
    int width = rmgui_showcase_width(), height = rmgui_showcase_height();
    if (host.width != width || host.height != height) {
        if (resize_targets(width, height) != 0) return -1;
        x = y = 0;
        w = width;
        h = height;
    }
    rmgui_showcase_mesh_item_t items[ITEMS];
    int count = rmgui_showcase_mesh_item_count();
    if (count < 0 || count > ITEMS) return fail("Core taskbar item count exceeds host capacity");
    int hovered = 0;
    for (int i = 0; i < count; ++i) {
        if (rmgui_showcase_mesh_item(i, &items[i]) != 0) return fail("Core taskbar item is unavailable");
        if (items[i].clip.w > 0 && items[i].clip.h > 0 && mesh_frame(&items[i], i) != 0)
            return -1;
        if (items[i].icon == 0) hovered = items[i].hovered;
    }
    if (rmgui_gpu_cloud_orb_motion_update(&host.motion, hovered != 0, (float)dt / 1000.0f) != RMGUI_GPU_OK)
        return fail("GPU cloud motion is invalid");
    if (w > 0 && h > 0) {
        const rmgui_fb_t fb = {width, height, (uint8_t *)rmgui_showcase_pixels()};
        if (rmgui_gpu_surface_write(host.sheet, &fb, (rmgui_rect_t){x, y, w, h}) != RMGUI_GPU_OK)
            return fail("GPU dirty sheet upload failed");
    }
    /* Each captured underlay contains CPU marks painted since the preceding
     * item. Interleave it with its mesh, then composite the final CPU overlay. */
    if (count > 0) {
        begin_scene(1);
        sg_end_pass();
    }
    for (int i = 0; i < count; ++i) {
        if (items[i].clip.w <= 0 || items[i].clip.h <= 0) continue;
        if (composite(host.tiles[i], items[i].rect, items[i].clip, 0) != 0 ||
            draw_item(&items[i], i) != 0) return -1;
    }
    rmgui_rect_t sheet = {0, 0, width, height};
    if (composite(host.sheet, sheet, sheet, count == 0) != 0) return -1;
    sg_begin_pass(&(sg_pass){
        .swapchain = {.width = width, .height = height, .sample_count = 1,
            .color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_DEPTH,
            .gl.framebuffer = 0},
        .action = {.colors[0] = {.load_action = SG_LOADACTION_DONTCARE},
            .depth = {.load_action = SG_LOADACTION_DONTCARE}}});
    transfer(host.encode_pipeline, host.scene_texture);
    sg_end_pass();
    sg_commit();
    if (host.failed) return -1;
    ++host.frames;
    int used = snprintf(host.info, sizeof host.info,
        "{\"frames\":%u,\"activity\":%.6f,\"phase\":%.6f,\"regions\":[",
        host.frames, host.motion.activity, host.motion.phase);
    for (int i = 0; i < count && used > 0 && (size_t)used < sizeof host.info; ++i) {
        const rmgui_showcase_mesh_item_t *item = &items[i];
        rmgui_rect_t visible = rmgui_rect_intersect(item->rect, item->clip);
        int added = snprintf(host.info + used, sizeof host.info - (size_t)used,
            "%s{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"kind\":\"%s\",\"icon\":%d,"
            "\"slot\":\"%s\",\"hovered\":%d,\"count\":%d,\"underlayWidth\":%d,\"underlayHeight\":%d,"
            "\"underlayPixels\":%u,\"rect\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d},"
            "\"clip\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}}",
            i ? "," : "", visible.x, visible.y, visible.w, visible.h,
            item->icon == 0 ? "orb" : "mesh", item->icon,
            item->icon == 0 ? "start" : "tray", item->hovered,
            item->notification_count, item->underlay->width, item->underlay->height,
            (unsigned)(uintptr_t)item->underlay->pixels,
            item->rect.x, item->rect.y, item->rect.w, item->rect.h,
            item->clip.x, item->clip.y, item->clip.w, item->clip.h);
        if (added < 0 || (size_t)added >= sizeof host.info - (size_t)used)
            return fail("GPU frame receipt exceeds host capacity");
        used += added;
    }
    if (used < 0 || (size_t)used + 3 > sizeof host.info)
        return fail("GPU frame receipt exceeds host capacity");
    memcpy(host.info + used, "]}", 3);
    return count > 0 && (hovered || host.motion.activity > 0) ? 1 : 0;
}

/* Last GPU failure; remains valid after shutdown so the CPU fallback can report it. */
EMSCRIPTEN_KEEPALIVE const char *rmgui_showcase_gpu_diagnostic(void)
{
    return host.diagnostic;
}

/* JSON receipt for the last presentation; tile pointers borrow the core frame. */
EMSCRIPTEN_KEEPALIVE const char *rmgui_showcase_gpu_info(void)
{
    return host.frames ? host.info : "{\"frames\":0,\"regions\":[]}";
}
