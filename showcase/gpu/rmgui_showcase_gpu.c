/* Standalone WebGL2 host. Assets are mounted at /assets/tycoon by emcc.
 * Mesh/cloud shading and alpha composition are linear in an sRGB scene target.
 * The opaque scene is sampled with hardware sRGB decode, then encoded once for
 * the RGBA8 browser swapchain; no alpha composition occurs in encoded space. */
#define SOKOL_IMPL
#include <rmgui/gpu_mesh.h>
#include <rmgui/gpu_cloud_orb.h>
#include <emscripten.h>
#include <emscripten/html5.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/* Read one bounded HTML control value on the browser's main thread. */
EM_JS(int, rmgui_gpu_showcase_input, (int field), {
    var s = window.rmguiGpu;
    return field === 0 ? s.hover : field === 1 ? s.selected :
        field === 2 ? s.size : field === 3 ? s.count : s.capture;
})
/* Display a terminal host failure without throwing a JavaScript exception. */
EM_JS(void, rmgui_gpu_showcase_error, (const char *message), {
    window.rmguiGpu.fail(UTF8ToString(message));
})
/* Publish a completed GPU frame and deterministic screenshot receipt. */
EM_JS(void, rmgui_gpu_showcase_frame, (unsigned frame, double activity, double phase), {
    window.rmguiGpu.present(frame, activity, phase);
})

enum { ICONS = 5, WIDTH = 768, HEIGHT = 368 };
static const char *const names[ICONS] = {"start", "volume", "bell", "bug", "gear"};
static struct {
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
    rmgui_mesh_model_t models[ICONS];
    rmgui_mesh_instance_t poses[ICONS];
    rmgui_gpu_mesh_t *meshes[ICONS];
    rmgui_gpu_cloud_orb_t *cloud;
    rmgui_gpu_cloud_orb_motion_t motion;
    sg_image scene_image, depth_image;
    sg_view scene_attachment, scene_texture, depth_attachment;
    sg_sampler sampler;
    sg_shader transfer_shader;
    sg_pipeline transfer_pipeline;
    sg_buffer triangle;
    double previous_ms;
    float hover_seconds[ICONS];
    unsigned frame;
    int failed, stopped, badge_count;
} host = {.badge_count = -1};

static void fail(const char *message)
{
    if (!host.failed) rmgui_gpu_showcase_error(message);
    host.failed = 1;
}

static void logger(const char *tag, uint32_t level, uint32_t item,
                   const char *message, uint32_t line, const char *file, void *user)
{
    (void)tag; (void)item; (void)line; (void)file; (void)user;
    if (level <= 1) fail(message ? message : "GPU backend failure");
}

static void shutdown_host(void)
{
    if (host.stopped) return;
    host.stopped = 1;
    emscripten_cancel_main_loop();
    if (sg_isvalid()) {
        for (int i = 0; i < ICONS; ++i) rmgui_gpu_mesh_destroy(host.meshes[i]);
        rmgui_gpu_cloud_orb_destroy(host.cloud);
        if (host.transfer_pipeline.id) sg_destroy_pipeline(host.transfer_pipeline);
        if (host.transfer_shader.id) sg_destroy_shader(host.transfer_shader);
        if (host.triangle.id) sg_destroy_buffer(host.triangle);
        if (host.sampler.id) sg_destroy_sampler(host.sampler);
        if (host.scene_texture.id) sg_destroy_view(host.scene_texture);
        if (host.scene_attachment.id) sg_destroy_view(host.scene_attachment);
        if (host.depth_attachment.id) sg_destroy_view(host.depth_attachment);
        if (host.scene_image.id) sg_destroy_image(host.scene_image);
        if (host.depth_image.id) sg_destroy_image(host.depth_image);
        sg_shutdown();
    }
    for (int i = 0; i < ICONS; ++i) rmgui_mesh_release(&host.models[i]);
    if (host.context > 0) emscripten_webgl_destroy_context(host.context);
}

static int load_icon(int icon, const rmgui_gpu_desc_t *desc)
{
    char path[80];
    (void)snprintf(path, sizeof path, "/assets/tycoon/%s.glb", names[icon]);
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    int good = fseek(file, 0, SEEK_END) == 0;
    long length = good ? ftell(file) : -1;
    good = length > 0 && length <= RMGUI_MESH_MAX_BYTES && fseek(file, 0, SEEK_SET) == 0;
    unsigned char *bytes = good ? malloc((size_t)length) : NULL;
    good = bytes && fread(bytes, 1, (size_t)length, file) == (size_t)length;
    if (fclose(file) != 0) good = 0;
    if (good) good = rmgui_mesh_load(&host.models[icon], sizeof host.models[icon],
                                    bytes, (size_t)length) == RMGUI_MESH_OK;
    free(bytes);
    if (!good) return 0;
    return rmgui_mesh_instance_init(&host.poses[icon], &host.models[icon]) == RMGUI_MESH_OK &&
           rmgui_gpu_mesh_create(&host.meshes[icon], desc, &host.models[icon]) == RMGUI_GPU_OK;
}

static int create_transfer(void)
{
    static const float vertices[] = {-1, -1, 3, -1, -1, 3};
    static const char vertex[] =
        "#version 300 es\nprecision highp float;\n"
        "in vec2 rmgui_gpu_position;out vec2 rmgui_gpu_uv;"
        "void main(){gl_Position=vec4(rmgui_gpu_position,0,1);"
        "rmgui_gpu_uv=rmgui_gpu_position*0.5+0.5;}";
    static const char fragment[] =
        "#version 300 es\nprecision highp float;\n"
        "uniform sampler2D rmgui_gpu_linear;in vec2 rmgui_gpu_uv;out vec4 rmgui_gpu_color;"
        "void main(){vec3 c=clamp(texture(rmgui_gpu_linear,rmgui_gpu_uv).rgb,0.0,1.0);"
        "vec3 e=mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055,"
        "step(vec3(0.0031308),c));rmgui_gpu_color=vec4(e,1);}";
    host.scene_image = sg_make_image(&(sg_image_desc){
        .width = WIDTH, .height = HEIGHT, .pixel_format = SG_PIXELFORMAT_SRGB8A8,
        .sample_count = 1, .usage.color_attachment = true,
        .label = "rmgui_gpu_scene_srgb"});
    host.depth_image = sg_make_image(&(sg_image_desc){
        .width = WIDTH, .height = HEIGHT, .pixel_format = SG_PIXELFORMAT_DEPTH,
        .sample_count = 1, .usage.depth_stencil_attachment = true,
        .label = "rmgui_gpu_scene_depth"});
    host.scene_attachment = sg_make_view(&(sg_view_desc){
        .color_attachment.image = host.scene_image});
    host.scene_texture = sg_make_view(&(sg_view_desc){.texture.image = host.scene_image});
    host.depth_attachment = sg_make_view(&(sg_view_desc){
        .depth_stencil_attachment.image = host.depth_image});
    host.sampler = sg_make_sampler(&(sg_sampler_desc){
        .min_filter = SG_FILTER_NEAREST, .mag_filter = SG_FILTER_NEAREST,
        .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE});
    host.triangle = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(vertices)});
    host.transfer_shader = sg_make_shader(&(sg_shader_desc){
        .vertex_func.source = vertex, .fragment_func.source = fragment,
        .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT,
                     .glsl_name = "rmgui_gpu_position"},
        .views[0].texture = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .image_type = SG_IMAGETYPE_2D, .sample_type = SG_IMAGESAMPLETYPE_FLOAT},
        .samplers[0] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .sampler_type = SG_SAMPLERTYPE_FILTERING},
        .texture_sampler_pairs[0] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .view_slot = 0, .sampler_slot = 0, .glsl_name = "rmgui_gpu_linear"}});
    host.transfer_pipeline = sg_make_pipeline(&(sg_pipeline_desc){
        .shader = host.transfer_shader, .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2,
        .depth = {.pixel_format = SG_PIXELFORMAT_DEPTH, .compare = SG_COMPAREFUNC_ALWAYS},
        .sample_count = 1, .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8});
    return sg_query_image_state(host.scene_image) == SG_RESOURCESTATE_VALID &&
        sg_query_image_state(host.depth_image) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(host.scene_attachment) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(host.scene_texture) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(host.depth_attachment) == SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(host.sampler) == SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(host.triangle) == SG_RESOURCESTATE_VALID &&
        sg_query_shader_state(host.transfer_shader) == SG_RESOURCESTATE_VALID &&
        sg_query_pipeline_state(host.transfer_pipeline) == SG_RESOURCESTATE_VALID;
}

static rmgui_rect_t icon_rect(int icon, int size)
{
    return (rmgui_rect_t){344 + icon * 76 + (64 - size) / 2,
                          128 + (64 - size) / 2, size, size};
}

static void draw_cloud(rmgui_rect_t dst)
{
    rmgui_gpu_cloud_orb_params_t params = rmgui_gpu_cloud_orb_default_params(1.0f);
    params.motion[0] = (float)host.motion.phase;
    params.motion[1] = (float)host.motion.activity;
    if (rmgui_gpu_cloud_orb_draw(host.cloud, &params, dst, dst) != RMGUI_GPU_OK)
        fail("Cloud renderer refused the frame");
}

static void draw_mesh(int icon, rmgui_rect_t dst)
{
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    /* Preserve CrystalGlass material alpha; never use the opaque CPU orb style. */
    if (icon == 0) {
        style.outline_width = 0;
        style.rim_threshold = 0.82f;
        style.rim_tint[0] = style.rim_tint[1] = style.rim_tint[2] = 0.25f;
    }
    rmgui_gpu_mesh_begin(host.meshes[icon], &(rmgui_gpu_frame_t){WIDTH, HEIGHT});
    if (rmgui_gpu_mesh_draw(host.meshes[icon], &host.poses[icon], dst, dst,
                           &camera, &style) != RMGUI_GPU_OK)
        fail("Mesh renderer refused the frame");
    rmgui_gpu_mesh_end(host.meshes[icon]);
}

static void frame(void)
{
    const rmgui_rect_t preview = {32, 32, 256, 256};
    int hovered = rmgui_gpu_showcase_input(0), selected = rmgui_gpu_showcase_input(1);
    int size = rmgui_gpu_showcase_input(2), count = rmgui_gpu_showcase_input(3);
    int capture = rmgui_gpu_showcase_input(4);
    double now = emscripten_get_now();
    float dt = capture ? 1.0f / 60.0f :
        (host.previous_ms > 0 ? (float)((now - host.previous_ms) / 1000.0) : 0.0f);
    host.previous_ms = now;
    if (host.failed) { shutdown_host(); return; }
    if (capture && host.frame >= 180) return;
    if (rmgui_gpu_cloud_orb_motion_update(&host.motion, hovered == 0, dt) != RMGUI_GPU_OK)
        fail("Cloud motion state is invalid");
    for (int i = 0; i < ICONS; ++i) {
        if (hovered != i && host.hover_seconds[i] == 0) continue;
        host.hover_seconds[i] = hovered == i ? host.hover_seconds[i] + dt : 0;
        if (rmgui_mesh_sample(&host.poses[i], host.hover_seconds[i], 1) != RMGUI_MESH_OK)
            fail("Mesh Hover animation was refused");
    }
    if (count != host.badge_count) {
        if (rmgui_mesh_badge(&host.poses[2], count) != RMGUI_MESH_OK)
            fail("Bell badge update was refused");
        else host.badge_count = count;
    }
    if (host.failed) { shutdown_host(); return; }
    sg_begin_pass(&(sg_pass){
        .attachments = {.colors[0] = host.scene_attachment,
            .depth_stencil = host.depth_attachment},
        .action = {.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
            .store_action = SG_STOREACTION_STORE,
            .clear_value = {0.001935f, 0.003677f, 0.005209f, 1}},
            .depth = {.load_action = SG_LOADACTION_CLEAR, .clear_value = 1.0f}}});
    rmgui_gpu_cloud_orb_begin(host.cloud, &(rmgui_gpu_frame_t){WIDTH, HEIGHT});
    draw_cloud(icon_rect(0, size));
    if (selected == 0) draw_cloud(preview);
    rmgui_gpu_cloud_orb_end(host.cloud);
    for (int i = 0; i < ICONS; ++i) draw_mesh(i, icon_rect(i, size));
    draw_mesh(selected, preview);
    sg_end_pass();
    sg_begin_pass(&(sg_pass){
        .swapchain = {.width = WIDTH, .height = HEIGHT, .sample_count = 1,
            .color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_DEPTH,
            .gl.framebuffer = 0},
        .action = {.colors[0] = {.load_action = SG_LOADACTION_DONTCARE},
            .depth = {.load_action = SG_LOADACTION_DONTCARE}}});
    sg_apply_viewport(0, 0, WIDTH, HEIGHT, true);
    sg_apply_scissor_rect(0, 0, WIDTH, HEIGHT, true);
    sg_apply_pipeline(host.transfer_pipeline);
    sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = host.triangle,
        .views[0] = host.scene_texture, .samplers[0] = host.sampler});
    sg_draw(0, 3, 1);
    sg_end_pass();
    sg_commit();
    if (host.failed) { shutdown_host(); return; }
    rmgui_gpu_showcase_frame(++host.frame, host.motion.activity, host.motion.phase);
}

/* Boot the standalone browser demo; context/resource failure reports in the page. */
int main(void)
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
    host.context = emscripten_webgl_create_context("#rmgui-gpu-canvas", &attr);
    if (host.context <= 0 ||
        emscripten_webgl_make_context_current(host.context) != EMSCRIPTEN_RESULT_SUCCESS) {
        fail("WebGL2 is unavailable. Enable WebGL2 or use a browser with GPU support.");
        shutdown_host();
        return 0;
    }
    sg_setup(&(sg_desc){.environment.defaults = {
        .color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_DEPTH,
        .sample_count = 1}, .logger.func = logger});
    rmgui_gpu_desc_t mesh_desc = {SG_PIXELFORMAT_SRGB8A8, SG_PIXELFORMAT_DEPTH, 1};
    rmgui_gpu_desc_t cloud_desc = {SG_PIXELFORMAT_SRGB8A8, SG_PIXELFORMAT_DEPTH, 1};
    if (!sg_isvalid() || !create_transfer() ||
        rmgui_gpu_cloud_orb_create(&host.cloud, &cloud_desc) != RMGUI_GPU_OK)
        fail("WebGL2 GPU resources could not be created");
    for (int i = 0; i < ICONS && !host.failed; ++i)
        if (!load_icon(i, &mesh_desc)) fail("Embedded taskbar GLB could not be loaded");
    if (host.failed) { shutdown_host(); return 0; }
    if (atexit(shutdown_host) != 0) { fail("Host cleanup registration failed"); shutdown_host(); return 0; }
    emscripten_set_main_loop(frame, rmgui_gpu_showcase_input(4) ? 60 : 0, 0);
    return 0;
}
