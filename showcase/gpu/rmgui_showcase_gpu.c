/* Browser-owned WebGL2 presentation of bounded recorded UI commands. */
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include <rmgui/gpu_mesh.h>
#include <rmgui/gpu_replay.h>
#include "../rmgui_showcase.h"
#include "rmgui_showcase_gpu_pools.h"
#include "rmgui_showcase_native.h"
#include "../rmgui_showcase_target.h"
#include "rmgui_showcase_native_mesh.h"
#include <emscripten.h>
#include <emscripten/html5.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Limits are device pixels. Replay storage follows rmgui_showcase_gpu_pools.h:
 * same-size union growth preserves replay and output; viewport/budget replacement
 * recreates storage. Steady frames create no presenter storage or GPU resources. */
enum { ITEMS = 5, TILE_SIDE = 384, COMMANDS = 65536, RESOURCES = SHOWCASE_REPLAY_RESOURCES,
       IMAGE_RESOURCES = SHOWCASE_REPLAY_BINDINGS, INSTANCES = SHOWCASE_REPLAY_INSTANCES,
       PAYLOAD_BYTES = 16 * 1024 * 1024, CLASS_COUNT = 4096, CLASS_HASH = 8192 };
static struct {
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
    rmgui_replay_t *replay;
    rmgui_native_t *native;
    showcase_native_capacity_t native_capacity;
    rmgui_showcase_native_mesh_t *native_mesh;
    rmgui_showcase_native_mesh_stats_t native_mesh_stats;
    int native_mode, output_valid, refused;
    unsigned refused_opcode;
    size_t refused_command;
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[COMMANDS];
    rmgui_draw_resource_t resources[RESOURCES];
    union { max_align_t align; unsigned char bytes[PAYLOAD_BYTES]; } payload;
    rmgui_gpu_mesh_t *meshes[ITEMS];
    const rmgui_mesh_large_model_t *models[ITEMS];
    uint64_t generations[ITEMS];
    sg_image linear, depth, tiles[ITEMS], output;
    sg_view linear_attachment, linear_texture, depth_attachment;
    sg_view tile_attachments[ITEMS], tile_textures[ITEMS], output_attachment, output_texture;
    int tile_w[ITEMS], tile_h[ITEMS];
    size_t mesh_draws[ITEMS];
    sg_sampler sampler;
    sg_shader transfer_shader;
    sg_pipeline encode_pipeline, copy_pipeline;
    sg_buffer triangle;
    rmgui_replay_external_t external[ITEMS];
    const rmgui_fb_t *captures[IMAGE_RESOURCES];
    size_t capture_count, command_count;
    size_t recorded_resources, recorded_images;
    int source_width, source_height;
    size_t frame_draws, total_draws, image_bytes, image_peak_bytes;
    struct { uint32_t id; size_t bytes; } image_allocations[512];
    uint16_t *class_pixels;
    showcase_native_provenance_t *provenance;
    size_t glyph_upload_bytes, cpu_fallbacks;
    uint64_t classes[CLASS_COUNT];
    uint16_t class_hash[CLASS_HASH];
    size_t class_count;
    showcase_pools_t pools;
    unsigned frames, pool_grows, replay_creates;
    int width, height, failed, ready, inspect, control, control_applied;
    int control_command, control_second, control_op, control_shifted;
    rmgui_rect_t control_rect;
    double prepare_ms, pool_prepare_ms, consume_ms;
    char diagnostic[256], info[524288];
} host;

static int fail(const char *message)
{
    (void)snprintf(host.diagnostic, sizeof host.diagnostic, "%s", message);
    return -1;
}
static void logger(const char *tag, uint32_t level, uint32_t item,
                   const char *message, uint32_t line, const char *file, void *user)
{
    (void)tag; (void)item; (void)line; (void)file; (void)user;
    if (level <= 1) { host.failed = 1; (void)fail(message ? message : "GPU backend failure"); }
}
static void trace_image(const sg_image_desc *desc, sg_image image, void *user)
{
    (void)user;
    size_t channels = desc->pixel_format == SG_PIXELFORMAT_R8 ? 1u : 4u;
    size_t bytes = (size_t)desc->width * (size_t)desc->height * channels;
    for (size_t i = 0; i < 512; ++i) if (!host.image_allocations[i].id) {
        host.image_allocations[i].id = image.id; host.image_allocations[i].bytes = bytes;
        host.image_bytes += bytes;
        if (host.image_bytes > host.image_peak_bytes) host.image_peak_bytes = host.image_bytes;
        return;
    }
    host.failed = 1; (void)fail("GPU image accounting capacity exceeded");
}
static void trace_destroy_image(sg_image image, void *user)
{
    (void)user;
    for (size_t i = 0; i < 512; ++i) if (host.image_allocations[i].id == image.id) {
        host.image_bytes -= host.image_allocations[i].bytes;
        host.image_allocations[i].id = 0; return;
    }
}

static void trace_draw(int first, int vertices, int instances, void *user)
{
    (void)first; (void)vertices; (void)instances; (void)user;
    ++host.frame_draws; ++host.total_draws;
}
static void trace_draw_ex(int first, int vertices, int instances, int vertex, int instance, void *user)
{
    (void)vertex; (void)instance; trace_draw(first, vertices, instances, user);
}

static void release_output(void)
{
    rmgui_replay_release(host.replay); host.replay = NULL;
    rmgui_native_release(host.native); host.native = NULL;
    host.output_valid = 0;
    if (host.output_texture.id) sg_destroy_view(host.output_texture);
    if (host.output_attachment.id) sg_destroy_view(host.output_attachment);
    if (host.output.id) sg_destroy_image(host.output);
    host.output_texture = host.output_attachment = (sg_view){0};
    host.output = (sg_image){0};
    free(host.class_pixels); host.class_pixels = NULL;
    showcase_native_provenance_release(host.provenance); host.provenance = NULL;
    host.width = host.height = 0;
}
/* Release the presenter before core shutdown invalidates borrowed models. */
EMSCRIPTEN_KEEPALIVE void rmgui_showcase_gpu_shutdown(void)
{
    show_native_mode(0);
    rmgui_showcase_record_presenter(NULL);
    if (host.context <= 0) return;
    if (sg_isvalid()) {
        release_output();
        rmgui_showcase_native_mesh_release(host.native_mesh); host.native_mesh = NULL;
        for (int i = 0; i < ITEMS; ++i) {
            rmgui_gpu_mesh_destroy(host.meshes[i]); host.meshes[i] = NULL;
            if (host.tile_textures[i].id) sg_destroy_view(host.tile_textures[i]);
            if (host.tile_attachments[i].id) sg_destroy_view(host.tile_attachments[i]);
            if (host.tiles[i].id) sg_destroy_image(host.tiles[i]);
        }
        if (host.linear_texture.id) sg_destroy_view(host.linear_texture);
        if (host.linear_attachment.id) sg_destroy_view(host.linear_attachment);
        if (host.depth_attachment.id) sg_destroy_view(host.depth_attachment);
        if (host.linear.id) sg_destroy_image(host.linear);
        if (host.depth.id) sg_destroy_image(host.depth);
        if (host.encode_pipeline.id) sg_destroy_pipeline(host.encode_pipeline);
        if (host.copy_pipeline.id) sg_destroy_pipeline(host.copy_pipeline);
        if (host.transfer_shader.id) sg_destroy_shader(host.transfer_shader);
        if (host.triangle.id) sg_destroy_buffer(host.triangle);
        if (host.sampler.id) sg_destroy_sampler(host.sampler);
        sg_shutdown();
    }
    emscripten_webgl_destroy_context(host.context);
    host.context = 0; host.ready = 0;
}
static sg_shader transfer_shader(void)
{
    static const char vertex[] = "#version 300 es\nprecision highp float;\nin vec2 position;out vec2 uv;void main(){gl_Position=vec4(position,0,1);uv=position*0.5+0.5;}";
    static const char fragment[] = "#version 300 es\nprecision highp float;\nuniform sampler2D picture;uniform vec4 control;in vec2 uv;out vec4 color;void main(){vec2 at=uv;if(control.x>0.5)at=vec2(uv.x*control.y,1.0-(1.0-uv.y)*control.z);vec4 p=texture(picture,at);if(control.x>0.5){vec3 c=p.a>0.0?clamp(p.rgb/p.a,0.0,1.0):vec3(0);p.rgb=mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),c));}color=p;}";
    return sg_make_shader(&(sg_shader_desc){
        .vertex_func.source = vertex, .fragment_func.source = fragment,
        .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT, .glsl_name = "position"},
        .uniform_blocks[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .size = 16,
            .glsl_uniforms[0] = {.glsl_name = "control", .type = SG_UNIFORMTYPE_FLOAT4}},
        .views[0].texture = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .image_type = SG_IMAGETYPE_2D, .sample_type = SG_IMAGESAMPLETYPE_FLOAT},
        .samplers[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .sampler_type = SG_SAMPLERTYPE_FILTERING},
        .texture_sampler_pairs[0] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .view_slot = 0, .sampler_slot = 0, .glsl_name = "picture"}});
}
static int create_transfer(void)
{
    static const float vertices[] = {-1, -1, 3, -1, -1, 3};
    host.sampler = sg_make_sampler(&(sg_sampler_desc){.min_filter = SG_FILTER_NEAREST,
        .mag_filter = SG_FILTER_NEAREST, .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE});
    host.triangle = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(vertices)});
    host.transfer_shader = transfer_shader();
    sg_pipeline_desc p = {.shader = host.transfer_shader,
        .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2, .sample_count = 1,
        .depth.pixel_format = SG_PIXELFORMAT_NONE, .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8};
    host.encode_pipeline = sg_make_pipeline(&p);
    p.depth.pixel_format = SG_PIXELFORMAT_DEPTH;
    host.copy_pipeline = sg_make_pipeline(&p);
    if (host.native_mode) return !host.failed;
    host.linear = sg_make_image(&(sg_image_desc){.width = TILE_SIDE, .height = TILE_SIDE,
        .pixel_format = SG_PIXELFORMAT_SRGB8A8, .usage.color_attachment = true});
    host.depth = sg_make_image(&(sg_image_desc){.width = TILE_SIDE, .height = TILE_SIDE,
        .pixel_format = SG_PIXELFORMAT_DEPTH, .usage.depth_stencil_attachment = true});
    host.linear_attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = host.linear});
    host.linear_texture = sg_make_view(&(sg_view_desc){.texture.image = host.linear});
    host.depth_attachment = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = host.depth});
    return !host.failed;
}
static void transfer(sg_pipeline pipeline, sg_view texture, int width, int height, int encode)
{
    float control[4] = {(float)encode, (float)width / TILE_SIDE, (float)height / TILE_SIDE, 0};
    sg_apply_viewport(0, 0, width, height, true);
    sg_apply_scissor_rect(0, 0, width, height, true);
    sg_apply_pipeline(pipeline);
    sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = host.triangle,
        .views[0] = texture, .samplers[0] = host.sampler});
    sg_apply_uniforms(0, &SG_RANGE(control)); sg_draw(0, 3, 1);
}
static int resize_output(int width, int height, const showcase_pools_t *pools)
{
    release_output();
    host.output = sg_make_image(&(sg_image_desc){.width = width, .height = height,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .usage.color_attachment = true});
    host.output_attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = host.output});
    host.output_texture = sg_make_view(&(sg_view_desc){.texture.image = host.output});
    host.pools = *pools;
    if (host.native_mode) {
        rmgui_native_desc_t desc = showcase_native_desc(&host.pools, &host.native_capacity);
        if (rmgui_native_create(&host.native, &desc) != RMGUI_REPLAY_OK || host.failed)
            return fail("Native GPU viewport storage creation failed");
    } else {
        rmgui_replay_desc_t desc = showcase_pools_desc(&host.pools);
        if (rmgui_replay_create(&host.replay, &desc) != RMGUI_REPLAY_OK || host.failed)
            return fail("GPU replay viewport storage creation failed");
    }
    ++host.replay_creates;
    if (host.inspect) {
        host.class_pixels = calloc((size_t)width * (size_t)height, sizeof *host.class_pixels);
        if (!host.class_pixels) return fail("GPU inspection storage creation failed");
    }
    host.width = width; host.height = height;
    return 0;
}
static int draw_item(const rmgui_showcase_mesh_item_t *item, int slot)
{
    const rmgui_gpu_desc_t desc = {SG_PIXELFORMAT_SRGB8A8, SG_PIXELFORMAT_DEPTH, 1};
    if (host.models[slot] != item->instance->model || host.generations[slot] != item->model_generation) {
        rmgui_gpu_mesh_destroy(host.meshes[slot]); host.meshes[slot] = NULL;
        if (rmgui_gpu_mesh_large_create(&host.meshes[slot], &desc, item->instance->model) != RMGUI_GPU_OK)
            return fail("GPU taskbar model upload failed");
        host.models[slot] = item->instance->model; host.generations[slot] = item->model_generation;
    }
    int width = item->underlay->width, height = item->underlay->height;
    if (width <= 0 || height <= 0 || width > TILE_SIDE || height > TILE_SIDE)
        return fail("GPU taskbar insertion exceeds tile capacity");
    if (host.tile_w[slot] != width || host.tile_h[slot] != height) {
        if (host.tile_textures[slot].id) sg_destroy_view(host.tile_textures[slot]);
        if (host.tile_attachments[slot].id) sg_destroy_view(host.tile_attachments[slot]);
        if (host.tiles[slot].id) sg_destroy_image(host.tiles[slot]);
        host.tiles[slot] = sg_make_image(&(sg_image_desc){.width = width, .height = height,
            .pixel_format = SG_PIXELFORMAT_RGBA8, .usage.color_attachment = true});
        host.tile_attachments[slot] = sg_make_view(&(sg_view_desc){.color_attachment.image = host.tiles[slot]});
        host.tile_textures[slot] = sg_make_view(&(sg_view_desc){.texture.image = host.tiles[slot]});
        host.tile_w[slot] = width; host.tile_h[slot] = height;
        if (host.failed) return -1;
    }
    rmgui_rect_t rect = {0, 0, item->rect.w, item->rect.h};
    rmgui_rect_t clip = item->clip; clip.x -= item->rect.x; clip.y -= item->rect.y;
    sg_begin_pass(&(sg_pass){.attachments = {.colors[0] = host.linear_attachment,
        .depth_stencil = host.depth_attachment}, .action = {.colors[0] = {
        .load_action = SG_LOADACTION_CLEAR, .clear_value = {0, 0, 0, 0}},
        .depth = {.load_action = SG_LOADACTION_CLEAR, .clear_value = 1}}});
    const rmgui_gpu_frame_t frame = {TILE_SIDE, TILE_SIDE};
    rmgui_gpu_mesh_begin(host.meshes[slot], &frame);
    size_t first_draw = host.frame_draws;
    int result = rmgui_gpu_mesh_large_draw(host.meshes[slot], item->instance,
        rect, clip, &item->camera, &item->style);
    rmgui_gpu_mesh_end(host.meshes[slot]); sg_end_pass();
    host.mesh_draws[slot] = host.frame_draws - first_draw;
    if (result != RMGUI_GPU_OK) return fail("GPU mesh refused the frame");
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = host.tile_attachments[slot],
        .action.colors[0].load_action = SG_LOADACTION_DONTCARE});
    transfer(host.encode_pipeline, host.linear_texture, width, height, 1); sg_end_pass();
    host.external[slot] = (rmgui_replay_external_t){.source = item->underlay,
        .image = host.tiles[slot], .view = host.tile_textures[slot],
        .width = width, .height = height, .v_up = 1};
    return host.failed ? -1 : 0;
}
static void stream_inventory(const rmgui_draw_stream_t *stream, unsigned depth)
{
    if (depth == 32) return;
    host.command_count += stream->command_count;
    host.recorded_resources += stream->resource_count;
    for (size_t i = 0; i < stream->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &stream->resources[i];
        if (r->kind != RMGUI_RESOURCE_GLYPH) {
            ++host.recorded_images;
            if (r->width > host.source_width) host.source_width = r->width;
            if (r->height > host.source_height) host.source_height = r->height;
        }
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM) stream_inventory(r->borrowed, depth + 1);
        if (r->kind == RMGUI_RESOURCE_CAPTURE_RGBA && host.capture_count < IMAGE_RESOURCES)
            host.captures[host.capture_count++] = r->borrowed;
    }
}
static unsigned class_index(uint64_t bits)
{
    size_t at = (size_t)((bits ^ (bits >> 29) ^ (bits >> 47)) * UINT64_C(11400714819323198485)) & (CLASS_HASH - 1);
    for (size_t n = 0; n < CLASS_HASH; ++n, at = (at + 1) & (CLASS_HASH - 1)) {
        unsigned id = host.class_hash[at];
        if (id && host.classes[id - 1] == bits) return id - 1;
        if (!id) {
            if (host.class_count == CLASS_COUNT) return CLASS_COUNT;
            id = (unsigned)host.class_count++; host.classes[id] = bits;
            host.class_hash[at] = (uint16_t)(id + 1); return id;
        }
    }
    return CLASS_COUNT;
}
static int particle_floor(int64_t value)
{
    return (int)(value >= 0 ? value / 65536 : -((-value + 65535) / 65536));
}
/* Recorded PARTICLES use the whole target extent, including dead slots.
 * Inspection instead scans the CPU painter's visible integer support. */
static rmgui_rect_t particle_bounds(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    rmgui_target_array_args_t array;
    rmgui_target_particles_args_t args;
    memcpy(&array, c->data, sizeof array);
    memcpy(&args, s->payload + array.offset, sizeof args);
    rmgui_rect_t result = {0}, clip = rmgui_rect_intersect(c->clip, (rmgui_rect_t){0, 0, s->width, s->height});
    for (size_t i = 0; i < args.count; ++i) {
        rmgui_particle_t p;
        memcpy(&p, s->payload + args.pool_offset + i * sizeof p, sizeof p);
        if (!p.life_ms) continue;
        int64_t keep = 65536 - (int64_t)rmgui_motion_ease(args.fade, p.age_ms, p.life_ms);
        if (keep < 0) keep = 0;
        if (keep > 65536) keep = 65536;
        if ((p.color.a * keep + 32768) / 65536 == 0) continue;
        int x = particle_floor(p.x_q16), y = particle_floor(p.y_q16);
        rmgui_rect_t r;
        if (p.shape == RMGUI_PARTICLE_SHAPE_STREAK) {
            int64_t bx = (int64_t)p.vx_q16 * args.streak_ms, by = (int64_t)p.vy_q16 * args.streak_ms;
            bx = bx >= 0 ? (bx + 500) / 1000 : -((-bx + 500) / 1000);
            by = by >= 0 ? (by + 500) / 1000 : -((-by + 500) / 1000);
            int x1 = particle_floor((int64_t)p.x_q16 - bx), y1 = particle_floor((int64_t)p.y_q16 - by);
            r = (rmgui_rect_t){x < x1 ? x : x1, y < y1 ? y : y1, abs(x - x1) + 1, abs(y - y1) + 1};
        } else {
            int w = p.w;
            if (p.shape == RMGUI_PARTICLE_SHAPE_RECT) {
                int64_t cosine = rmgui_motion_sine((int32_t)(((uint64_t)p.spin_turns_q16 + 16384) & 65535));
                if (cosine < 0) cosine = -cosine;
                w = (int)((w * cosine + 32768) / 65536); if (w < 1) w = 1;
            }
            r = (rmgui_rect_t){x - w / 2, y - p.h / 2, w, p.h};
        }
        r = rmgui_rect_intersect(r, clip);
        if (r.w <= 0 || r.h <= 0) continue;
        if (result.w <= 0 || result.h <= 0) { result = r; continue; }
        int right = result.x + result.w > r.x + r.w ? result.x + result.w : r.x + r.w;
        int bottom = result.y + result.h > r.y + r.h ? result.y + result.h : r.y + r.h;
        if (r.x < result.x) result.x = r.x;
        if (r.y < result.y) result.y = r.y;
        result.w = right - result.x; result.h = bottom - result.y;
    }
    return result;
}

static rmgui_rect_t command_bounds(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    rmgui_rect_t r = c->rect;
    if (host.native_mode && c->op == RMGUI_CMD_PARTICLES) return particle_bounds(s, c);
    if (c->op == RMGUI_CMD_HLINE) r.h = 1;
    if (c->op == RMGUI_CMD_VLINE) { r.h = r.w; r.w = 1; }
    if (c->op == RMGUI_CMD_LINE) {
        int x = r.x < r.w ? r.x : r.w, y = r.y < r.h ? r.y : r.h;
        r = (rmgui_rect_t){x, y, abs(r.w - r.x) + 1, abs(r.h - r.y) + 1};
    }
    if (c->op == RMGUI_CMD_GLYPH && c->resource < s->resource_count) {
        r.w = s->resources[c->resource].width; r.h = s->resources[c->resource].height;
    }
    if (c->op >= RMGUI_CMD_AA_DISC && c->op <= RMGUI_CMD_AA_LINE) {
        rmgui_target_aa_args_t a; memcpy(&a, c->data, sizeof a);
        double x0 = (double)a.from.x_q16 / 65536.0, y0 = (double)a.from.y_q16 / 65536.0;
        double x1 = x0, y1 = y0, radius = (double)a.width / 65536.0;
        if (c->op == RMGUI_CMD_AA_LINE) {
            x1 = (double)a.to.x_q16 / 65536.0; y1 = (double)a.to.y_q16 / 65536.0; radius *= 0.5;
        }
        /* The painter rounds endpoints/radii to its 1/256-pixel lattice. */
        radius += 1.0 / 256.0;
        int x = (int)floor(fmin(x0, x1) - radius), y = (int)floor(fmin(y0, y1) - radius);
        r = (rmgui_rect_t){x, y, (int)ceil(fmax(x0, x1) + radius) - x,
            (int)ceil(fmax(y0, y1) + radius) - y};
    }
    if (c->op == RMGUI_CMD_AA_POLYGON) {
        rmgui_target_array_args_t a; memcpy(&a, c->data, sizeof a);
        int min_x = s->width, min_y = s->height, max_x = 0, max_y = 0;
        for (int i = 0; i < a.count; ++i) {
            rmgui_draw_point_t p; memcpy(&p, s->payload + a.offset + (size_t)i * sizeof p, sizeof p);
            int x = (int)floor((double)p.x_q16 / 65536.0), y = (int)floor((double)p.y_q16 / 65536.0);
            if (x < min_x) min_x = x;
            if (y < min_y) min_y = y;
            if (x + 2 > max_x) max_x = x + 2;
            if (y + 2 > max_y) max_y = y + 2;
        }
        r = (rmgui_rect_t){min_x, min_y, max_x - min_x, max_y - min_y};
    }
    if (c->op == RMGUI_CMD_LAYER || c->op == RMGUI_CMD_LAYER_SHADOW ||
        c->op == RMGUI_CMD_FRAME_SHADOW || c->op == RMGUI_CMD_GLOW_ROUNDED)
        r = c->clip;
    if ((c->op == RMGUI_CMD_BLIT || c->op == RMGUI_CMD_BLIT_SCALED) && c->resource < s->resource_count) {
        r.w = s->resources[c->resource].width; r.h = s->resources[c->resource].height;
        if (c->op == RMGUI_CMD_BLIT_SCALED) {
            rmgui_target_blit_args_t a; memcpy(&a, c->data, sizeof a);
            r.w *= (int)a.extra; r.h *= (int)a.extra;
        }
    }
    return rmgui_rect_intersect(r, c->clip);
}

static int stream_classes(const rmgui_draw_stream_t *s, unsigned depth, uint64_t *bits)
{
    if (depth == 32) return 0;
    for (size_t i = 0; i < s->command_count; ++i) {
        if (s->commands[i].op > RMGUI_CMD_TILE_SHADE)
            return fail("Native-only opcode has no exact replay tolerance class");
        *bits |= UINT64_C(1) << s->commands[i].op;
    }
    for (size_t i = 0; i < s->resource_count; ++i)
        if (s->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM &&
            stream_classes(s->resources[i].borrowed, depth + 1, bits) != 0)
            return -1;
    return 0;
}

static int coverage(const rmgui_draw_stream_t *s)
{
    rmgui_rect_t sheet = {0, 0, host.width, host.height};
    memset(host.class_pixels, 0, (size_t)host.width * (size_t)host.height * sizeof *host.class_pixels);
    memset(host.class_hash, 0, sizeof host.class_hash); host.class_count = 0;
    (void)class_index(0);
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        if (c->op == RMGUI_CMD_CAPTURE) continue;
        rmgui_rect_t r = rmgui_rect_intersect(command_bounds(s, c), sheet);
        unsigned op = c->op;
        if (op > RMGUI_CMD_TILE_SHADE)
            return fail("Native-only opcode has no exact replay tolerance class");
        int reset = op == RMGUI_CMD_REPLACE || op == RMGUI_CMD_VGRAD ||
            (op == RMGUI_CMD_RECT && c->data[3] == 255);
        uint64_t bits = reset ? 0 : UINT64_C(1) << op;
        if (op == RMGUI_CMD_LAYER || op == RMGUI_CMD_COMPOSITE || op == RMGUI_CMD_LAYER_SHADOW)
            bits |= UINT64_C(1) << (RMGUI_CMD_TILE_SHADE + 3);
        if (c->resource < s->resource_count && s->resources[c->resource].kind == RMGUI_RESOURCE_SUBSTREAM &&
            stream_classes(s->resources[c->resource].borrowed, 0, &bits) != 0)
            return -1;
        for (int y = r.y; y < r.y + r.h; ++y) for (int x = r.x; x < r.x + r.w; ++x) {
            size_t pixel = (size_t)y * (size_t)host.width + (size_t)x;
            uint64_t combined = bits | (reset ? 0 : host.classes[host.class_pixels[pixel]]);
            unsigned id = class_index(combined);
            if (id == CLASS_COUNT) return fail("GPU class receipt storage exhausted");
            host.class_pixels[pixel] = (uint16_t)id;
        }
    }
    return 0;
}
static int control_fixture(rmgui_draw_stream_t *s)
{
    if (!host.native_mode || host.control < 3) return 0;
    int percent = 100;
    if (sscanf(rmgui_showcase_scale_line(), "percent=%d", &percent) != 1) return fail("Native control scale unavailable");
    int scale = percent / 100;
    if (scale < 1) scale = 1;
    rmgui_target_t target = {.kind = RMGUI_TARGET_RECORD, .width = s->width, .height = s->height,
        .destination.record = s};
    const int boxes[2][4] = {{16,16,48,32},{40,28,48,32}};
    const rmgui_color_t colors[2] = {{255,0,13,173},{0,29,255,197}};
    s->phase = 0;
    for (int i = 0; i < 2; ++i) {
        int x = boxes[i][0] * scale, y = boxes[i][1] * scale;
        int w = boxes[i][2] * scale, h = boxes[i][3] * scale;
        rmgui_draw_point_t points[4] = {{x*65536,y*65536},{(x+w)*65536,y*65536},
            {(x+w)*65536,(y+h)*65536},{x*65536,(y+h)*65536}};
        rmgui_draw_aa_polygon_to(&target, (rmgui_rect_t){0,0,s->width,s->height},
            points, 4, colors[i], RMGUI_DRAW_MODE_OVER);
    }
    return rmgui_target_finish(s) == RMGUI_TARGET_OK ? 0 : fail("Native control fixture storage exhausted");
}

static void controls(rmgui_draw_stream_t *s, unsigned depth)
{
    if (depth == 32) return;
    if (depth == 0 && host.native_mode && host.control >= 3) {
        if (s->command_count < 2) return;
        size_t first = s->command_count - 2, second = first + 1;
        rmgui_draw_command_t *a = &s->commands[first], *b = &s->commands[second];
        host.control_command = (int)first; host.control_second = (int)second;
        host.control_op = RMGUI_CMD_AA_POLYGON; host.control_applied = 1;
        host.control_rect = host.control == 3 ?
            rmgui_rect_intersect(command_bounds(s, a), command_bounds(s, b)) : command_bounds(s, a);
        if (host.control == 3) { rmgui_draw_command_t saved = *a; *a = *b; *b = saved; }
        if (host.control == 4) a->flags ^= 1;
        return;
    }
    if (host.control == 2) for (size_t i = 0; i < s->command_count; ++i) {
        ++s->commands[i].clip.x; ++host.control_shifted; host.control_applied = 1;
    }
    if (host.control == 1 && !host.control_applied) {
        for (size_t i = s->command_count; i > 0; --i) {
            rmgui_draw_command_t *c = &s->commands[i - 1];
            rmgui_rect_t r = command_bounds(s, c);
            if (c->op != RMGUI_CMD_GLYPH || r.w <= 0 || r.h <= 0) continue;
            host.control_command = (int)(i - 1); host.control_op = c->op;
            host.control_rect = r; host.control_applied = 1;
            memmove(c, c + 1, (s->command_count - i) * sizeof *c); --s->command_count; break;
        }
    }
    for (size_t i = 0; i < s->resource_count; ++i)
        if (s->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM)
            controls((rmgui_draw_stream_t *)s->resources[i].borrowed, depth + 1);
}
/* Enable expensive per-pixel command-class receipts for parity tests only. */
EMSCRIPTEN_KEEPALIVE void rmgui_showcase_gpu_inspect(int enabled)
{
    host.inspect = enabled != 0;
    if (host.inspect && !host.class_pixels && host.width > 0)
        host.class_pixels = calloc((size_t)host.width * (size_t)host.height, sizeof *host.class_pixels);
    (void)rmgui_showcase_repaint();
}
/* Select actual-record mutation: 0 normal, 1 dropped glyph, 2 shifted clips,
 * 3 reordered translucent rectangles, 4 incorrect OVER/ADD blend. */
EMSCRIPTEN_KEEPALIVE void rmgui_showcase_gpu_control(int mode)
{
    if (mode < 0 || mode > (host.native_mode ? 5 : 2)) return;
    host.control = mode; (void)rmgui_showcase_repaint();
}
/* Select the independent renderer before initialization: 0 replay, 1 native.
 * A live presenter cannot change mode; callers reload the host instead. */
EMSCRIPTEN_KEEPALIVE int rmgui_showcase_gpu_mode(int mode)
{
    if (host.context || (mode != 0 && mode != 1)) return fail("GPU mode selection requires an uninitialized host");
    host.native_mode = mode;
    show_native_mode(mode);
    return 0;
}
static double native_now(void *user) { (void)user; return emscripten_get_now(); }
static size_t native_draws(void *user) { (void)user; return host.total_draws; }
/* Initialize after the core; startup failure leaves the CPU host available. */
EMSCRIPTEN_KEEPALIVE int rmgui_showcase_gpu_init(void)
{
    EmscriptenWebGLContextAttributes attr;
    emscripten_webgl_init_context_attributes(&attr);
    attr.majorVersion = 2; attr.minorVersion = 0; attr.alpha = EM_FALSE;
    attr.depth = EM_TRUE; attr.stencil = EM_FALSE; attr.antialias = EM_FALSE;
    attr.preserveDrawingBuffer = EM_TRUE;
    host.context = emscripten_webgl_create_context("#rmgui-canvas", &attr);
    if (host.context <= 0 || emscripten_webgl_make_context_current(host.context) != EMSCRIPTEN_RESULT_SUCCESS)
        { (void)fail("WebGL2 context creation failed"); return -2; }
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_DEPTH, .sample_count = 1}, .logger.func = logger,
        .image_pool_size = 512, .view_pool_size = 1024, .buffer_pool_size = 128,
        .shader_pool_size = 64, .pipeline_pool_size = 256});
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.make_image = trace_image,
        .destroy_image = trace_destroy_image, .draw = trace_draw, .draw_ex = trace_draw_ex});
    if (!sg_isvalid() || !create_transfer() || host.failed)
        return fail("GPU presenter resources could not be created");
    if (host.native_mode && rmgui_showcase_native_mesh_create(&host.native_mesh,
            &(rmgui_showcase_native_mesh_desc_t){.now_ms = native_now, .draw_count = native_draws}) != 0)
        return fail("Native GPU mesh storage initialization failed");
    show_native_mode(host.native_mode);
    host.stream = (rmgui_draw_stream_t){.commands = host.commands, .command_capacity = COMMANDS,
        .resources = host.resources, .resource_capacity = RESOURCES,
        .payload = host.payload.bytes, .payload_capacity = sizeof host.payload.bytes};
    rmgui_showcase_record_presenter(&host.stream);
    host.ready = 1; return 0;
}
static int receipt(const rmgui_showcase_mesh_item_t *items, int count, rmgui_replay_stats_t stats)
{
    int used = snprintf(host.info, sizeof host.info,
        "{\"mode\":\"%s\",\"native\":%s,\"supported\":true,\"frames\":%u,\"replay\":%s,\"commands\":%zu,\"draws\":%zu,\"instances\":%zu,\"uploadBytes\":%zu,\"imageUploadBytes\":%zu,\"residentHits\":%zu,\"residentMisses\":%zu,\"prepareMs\":%.6f,\"poolPrepareMs\":%.6f,\"poolGrows\":%u,\"replayCreates\":%u,\"consumeMs\":%.6f,\"imageAllocationBytes\":%zu,\"imagePeakBytes\":%zu,\"resourceSlots\":%zu,\"recordedImages\":%zu,\"sourceWidth\":%d,\"sourceHeight\":%d,\"poolBytes\":%zu,\"rootWidth\":%d,\"rootHeight\":%d,\"control\":{\"mode\":%d,\"applied\":%s,\"command\":%d,\"op\":%d,\"rect\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d},\"shifted\":%d,\"second\":%d,\"fixture\":%s,\"reason\":\"%s\"},\"regions\":[",
        host.native_mode ? "native" : "exact-replay", host.native_mode ? "true" : "false",
        host.frames, host.native_mode ? "false" : "true", host.command_count, host.frame_draws, stats.instances, stats.upload_bytes,
        stats.image_upload_bytes, stats.resident_hits, stats.resident_misses,
        host.prepare_ms, host.pool_prepare_ms, host.pool_grows, host.replay_creates,
        host.consume_ms, host.image_bytes, host.image_peak_bytes, stats.resources,
        host.recorded_images, host.source_width, host.source_height, showcase_pools_bytes(&host.pools),
        host.pools.root_width, host.pools.root_height,
        host.control, host.control_applied ? "true" : "false", host.control_command,
        host.control_op, host.control_rect.x, host.control_rect.y, host.control_rect.w,
        host.control_rect.h, host.control_shifted, host.control_second,
        host.native_mode && host.control >= 3 ? "true" : "false",
        host.control_applied || !host.control ? "" : "No applicable recorded command");
    for (int i = 0; i < count && used > 0 && (size_t)used < sizeof host.info; ++i) {
        const rmgui_showcase_mesh_item_t *item = &items[i];
        rmgui_rect_t r = rmgui_rect_intersect(item->rect, item->clip);
        int n = snprintf(host.info + used, sizeof host.info - (size_t)used,
            "%s{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"kind\":\"%s\",\"icon\":%d,\"meshDraws\":%zu,\"slot\":\"%s\",\"hovered\":%d,\"count\":%d,\"underlayWidth\":%d,\"underlayHeight\":%d,\"underlayPixels\":0,\"rect\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d},\"clip\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d}}",
            i ? "," : "", r.x, r.y, r.w, r.h, item->icon ? "mesh" : "globe", item->icon, host.mesh_draws[i],
            item->icon ? "tray" : "start", item->hovered, item->notification_count,
            item->underlay->width, item->underlay->height, item->rect.x, item->rect.y, item->rect.w, item->rect.h,
            item->clip.x, item->clip.y, item->clip.w, item->clip.h);
        if (n < 0 || (size_t)n >= sizeof host.info - (size_t)used) return fail("GPU receipt capacity exceeded");
        used += n;
    }
    if (used < 0 || (size_t)used >= sizeof host.info) return fail("GPU receipt capacity exceeded");
    int n = snprintf(host.info + used, sizeof host.info - (size_t)used,
        "],\"classMap\":{\"pixels\":%u,\"width\":%d,\"height\":%d,\"classes\":[",
        (unsigned)(uintptr_t)host.class_pixels, host.width, host.height);
    if (n < 0 || (size_t)n >= sizeof host.info - (size_t)used) return fail("GPU receipt capacity exceeded");
    used += n;
    for (size_t i = 0; i < host.class_count; ++i) {
        n = snprintf(host.info + used, sizeof host.info - (size_t)used, "%s[%u,%u]",
            i ? "," : "", (unsigned)host.classes[i], (unsigned)(host.classes[i] >> 32));
        if (n < 0 || (size_t)n >= sizeof host.info - (size_t)used) return fail("GPU receipt capacity exceeded");
        used += n;
    }
    n = snprintf(host.info + used, sizeof host.info - (size_t)used,
        "]},\"glyphUploadBytes\":%zu,\"cpuFallbacks\":%zu,\"cpuDynamicSurfaces\":%zu,\"provenance\":{\"edgeSource\":\"standalone\",\"pixels\":%u,\"width\":%d,\"height\":%d,\"sets\":[",
        host.glyph_upload_bytes, host.cpu_fallbacks, show_native_cpu_surfaces(),
        (unsigned)(uintptr_t)(host.provenance ? host.provenance->pixels : NULL), host.width, host.height);
    if (n < 0 || (size_t)n >= sizeof host.info - (size_t)used) return fail("GPU receipt capacity exceeded");
    used += n;
    if (host.provenance) for (size_t i = 0; i < host.provenance->count; ++i) {
        uint64_t *set = host.provenance->sets[i];
        n = snprintf(host.info + used, sizeof host.info - (size_t)used,
            "%s[%u,%u,%u,%u,%u,%u,%u]", i ? "," : "", (unsigned)set[0], (unsigned)(set[0] >> 32),
            (unsigned)set[1], (unsigned)(set[1] >> 32), (unsigned)set[2], (unsigned)(set[2] >> 32), (unsigned)set[3]);
        if (n < 0 || (size_t)n >= sizeof host.info - (size_t)used) return fail("GPU receipt capacity exceeded");
        used += n;
    }
    n = snprintf(host.info + used, sizeof host.info - (size_t)used,
        "]},\"reference\":{\"pixels\":%u,\"width\":%d,\"height\":%d},\"mesh\":{\"preparations\":%zu,\"draws\":%zu,\"conversionDraws\":%zu,\"geometryUploads\":%zu,\"retainedHits\":%zu,\"cpuRasterizations\":%zu,\"prepareMs\":%.6f,\"drawSubmitMs\":%.6f,\"gpuMs\":%.6f}}",
        (unsigned)(uintptr_t)(host.provenance ? host.provenance->reference : NULL), host.width, host.height,
        host.native_mesh_stats.preparations, host.native_mesh_stats.draws, host.native_mesh_stats.conversion_draws,
        host.native_mesh_stats.geometry_uploads, host.native_mesh_stats.retained_hits,
        host.native_mesh_stats.cpu_rasterizations, host.native_mesh_stats.prepare_ms,
        host.native_mesh_stats.draw_submit_ms, host.native_mesh_stats.gpu_ms);
    if (n < 0 || (size_t)n >= sizeof host.info - (size_t)used) return fail("GPU receipt capacity exceeded");
    return 0;
}
/* Present recorded UI with device-pixel damage. Failure retains the last frame
 * and publishes a diagnostic; no implicit CPU rasterization is attempted. */
EMSCRIPTEN_KEEPALIVE int rmgui_showcase_gpu_present(int x, int y, int w, int h, unsigned dt)
{
    (void)dt;
    if (!host.ready || host.failed) return -1;
    int width = rmgui_showcase_width(), height = rmgui_showcase_height();
    rmgui_showcase_mesh_item_t items[ITEMS];
    rmgui_replay_external_t underlays[ITEMS];
    int count = rmgui_showcase_mesh_item_count(), animated = 0;
    if (count < 0 || count > ITEMS) return fail("Core taskbar item count exceeds presenter capacity");
    for (int i = 0; i < count; ++i) {
        if (rmgui_showcase_mesh_item(i, &items[i]) != 0) return fail("Core taskbar insertion unavailable");
        animated |= items[i].hovered && (items[i].icon == 0 || items[i].icon >= 2);
        underlays[i] = (rmgui_replay_external_t){.source = items[i].underlay};
    }
    if (host.stream.phase == 1 && control_fixture(&host.stream) != 0) return -1;
    double pool_start = emscripten_get_now();
    static showcase_pools_t need, next;
    if (host.stream.phase == 1) {
        host.capture_count = host.command_count = host.recorded_resources = host.recorded_images = 0;
        host.source_width = host.source_height = 0; stream_inventory(&host.stream, 0);
        int inventoried = host.native_mode ?
            showcase_native_pools_require(&need, &host.stream, underlays, (size_t)count, width, height) :
            showcase_pools_require(&need, &host.stream, underlays, (size_t)count, width, height);
        if (!inventoried)
            return fail("GPU replay pool inventory exceeds presenter capacity");
    } else {
        memset(&need, 0, sizeof need);
        need.root_width = width; need.root_height = height;
    }
    int geometry_changed = 0;
    if (host.native_mode && host.stream.phase == 1) {
        showcase_native_capacity_t need_capacity;
        if (!showcase_native_require(&need_capacity, &host.stream))
            return fail("Native GPU frame exceeds bounded geometry/scheduling storage");
        if (!showcase_native_cover(&host.native_capacity, &need_capacity)) {
            if (need_capacity.instances > host.native_capacity.instances) host.native_capacity.instances = need_capacity.instances;
            if (need_capacity.vertices > host.native_capacity.vertices) host.native_capacity.vertices = need_capacity.vertices;
            if (need_capacity.indices > host.native_capacity.indices) host.native_capacity.indices = need_capacity.indices;
            if (need_capacity.parameters > host.native_capacity.parameters) host.native_capacity.parameters = need_capacity.parameters;
            if (need_capacity.runs > host.native_capacity.runs) host.native_capacity.runs = need_capacity.runs;
            if (need_capacity.passes > host.native_capacity.passes) host.native_capacity.passes = need_capacity.passes;
            if (need_capacity.dependencies > host.native_capacity.dependencies) host.native_capacity.dependencies = need_capacity.dependencies;
            geometry_changed = 1;
        }
    }
    int resized = host.width != width || host.height != height;
    if (showcase_pools_next(&next, &host.pools, &need, resized) || geometry_changed) {
        if (geometry_changed && !resized && showcase_pools_cover(&host.pools, &need)) next = host.pools;
        if (showcase_pools_bytes(&next) > SHOWCASE_POOL_BUDGET_BYTES)
            return fail("GPU replay frame exceeds presenter texture budget");
        if (!host.native_mode && !resized && host.replay && showcase_pools_cover(&next, &host.pools)) {
            rmgui_replay_grow_desc_t growth = showcase_pools_grow_desc(&next);
            if (rmgui_replay_grow(host.replay, &growth) != RMGUI_REPLAY_OK || host.failed)
                return fail("GPU replay pool growth failed");
            host.pools = next;
            ++host.pool_grows;
        } else {
            if (resize_output(width, height, &next) != 0) return -1;
            x = y = 0; w = width; h = height;
        }
    }
    host.pool_prepare_ms = emscripten_get_now() - pool_start;
    if (w > 0 && h > 0) {
        host.frame_draws = 0;
        if (host.stream.status != RMGUI_TARGET_OK || host.stream.phase != 1) {
            char message[256];
            (void)snprintf(message, sizeof message, "GPU recording refused: status=%d operation=%s",
                (int)host.stream.status, host.stream.operation ? host.stream.operation : "unknown");
            return fail(message);
        }
        if (host.native_mode) {
            if (!host.native_mesh || rmgui_showcase_native_mesh_prepare(host.native_mesh, items, (size_t)count) != 0)
                return fail("Native GPU mesh insertion refused");
            host.native_mesh_stats = rmgui_showcase_native_mesh_stats(host.native_mesh);
            for (int i = 0; i < count; ++i) host.mesh_draws[i] = host.native_mesh_stats.item_draws[i];
        } else for (int i = 0; i < count; ++i) if (draw_item(&items[i], i) != 0) return -1;
        if (host.inspect && (!host.class_pixels || coverage(&host.stream) != 0)) return -1;
        if (host.inspect && host.native_mode) {
            if (!host.provenance) host.provenance = showcase_native_provenance_create(width, height);
            if (!host.provenance || !showcase_native_provenance_build(host.provenance, &host.stream, command_bounds))
                return fail("Native reference provenance storage/oracle refused");
        }
        host.control_applied = 0; host.control_shifted = 0; host.control_command = host.control_second = -1;
        controls(&host.stream, 0);
        rmgui_rect_t damage = {x, y, w, h};
        rmgui_rect_t moved = host.native_mesh_stats.damage;
        if (host.native_mode && moved.w > 0 && moved.h > 0) {
            int left = damage.x < moved.x ? damage.x : moved.x;
            int top = damage.y < moved.y ? damage.y : moved.y;
            int right = damage.x + damage.w > moved.x + moved.w ? damage.x + damage.w : moved.x + moved.w;
            int bottom = damage.y + damage.h > moved.y + moved.h ? damage.y + damage.h : moved.y + moved.h;
            damage = rmgui_rect_intersect((rmgui_rect_t){left, top, right - left, bottom - top},
                (rmgui_rect_t){0, 0, width, height});
        }
        double start = emscripten_get_now();
        int retained = !host.native_mode || damage.x != 0 || damage.y != 0 || damage.w != width || damage.h != height;
        if (retained && !host.output_valid) { damage = (rmgui_rect_t){0, 0, width, height}; }
        rmgui_replay_result_t result;
        if (host.native_mode) {
            const rmgui_native_external_t *external = NULL;
            size_t external_count = 0;
            external = rmgui_showcase_native_mesh_external(host.native_mesh, &external_count);
            result = rmgui_native_prepare(host.native, &host.stream,
                &(rmgui_native_prepare_desc_t){.width = width, .height = height, .damage = &damage,
                    .initial = host.output_valid ? host.output : (sg_image){0},
                    .initial_view = host.output_valid ? host.output_texture : (sg_view){0},
                    .initial_v_up = 1, .transparent_initial = 1,
                    .gpu_only_captures = host.captures, .gpu_only_capture_count = host.capture_count,
                    .external_resources = external, .external_resource_count = external_count});
        } else result = rmgui_replay_prepare(host.replay, &host.stream,
            &(rmgui_replay_prepare_desc_t){.width = width, .height = height, .damage = &damage,
                .transparent_initial = 1,
                .gpu_only_captures = host.captures, .gpu_only_capture_count = host.capture_count,
                .external_resources = host.external, .external_resource_count = (size_t)count});
        host.prepare_ms = host.pool_prepare_ms + emscripten_get_now() - start;
        if (result != RMGUI_REPLAY_OK) {
            char message[256];
            rmgui_replay_status_t status = host.native_mode ? rmgui_native_status(host.native) : rmgui_replay_status(host.replay);
            host.refused = result == RMGUI_REPLAY_REFUSED;
            host.refused_opcode = status.opcode; host.refused_command = status.command_index;
            (void)snprintf(message, sizeof message,
                "%s %s: result=%d capacity=%d opcode=%u command=%zu instances=%zu/%u resources=%zu/%u images=%zu/%u upload=%zu/%zu extent=%dx%d",
                host.native_mode && host.refused ? "native: unsupported" : "GPU prepare refused",
                host.native_mode && host.refused ? showcase_native_op_name(status.opcode) : "",
                (int)result, (int)status.capacity, status.opcode, status.command_index,
                status.instances, INSTANCES, status.resources, RESOURCES,
                status.images, IMAGE_RESOURCES, status.upload_bytes,
                showcase_pools_upload_bytes(&host.pools),
                host.source_width, host.source_height);
            sg_commit(); return fail(message);
        }
        sg_pass pass = {.action.colors[0] = {.load_action = SG_LOADACTION_LOAD,
            .store_action = SG_STOREACTION_STORE}};
        if (retained) pass.attachments.colors[0] = host.output_attachment;
        else pass.swapchain = (sg_swapchain){.width = width, .height = height, .sample_count = 1,
            .color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_NONE, .gl.framebuffer = 0};
        sg_begin_pass(&pass);
        start = emscripten_get_now();
        result = host.native_mode ? rmgui_native_consume(host.native) : rmgui_replay_consume(host.replay);
        host.consume_ms = emscripten_get_now() - start; sg_end_pass();
        if (result != RMGUI_REPLAY_OK) {
            if (host.native_mode) rmgui_native_cancel(host.native); else rmgui_replay_cancel(host.replay);
            sg_commit(); return fail("GPU consume refused recorded frame");
        }
        host.output_valid = retained; host.refused = 0;
        ++host.frames;
        if (retained) ++host.frame_draws;
        rmgui_replay_stats_t stats = rmgui_replay_stats(host.replay);
        if (host.native_mode) {
            rmgui_native_stats_t native = rmgui_native_stats(host.native);
            stats.instances = native.instances; stats.upload_bytes = native.staging_upload_bytes + native.instance_upload_bytes + native.index_upload_bytes;
            stats.image_upload_bytes = native.image_upload_bytes; stats.resident_hits = native.image_hits;
            stats.resident_misses = native.image_misses; stats.resources = native.pool_slots_used;
            host.glyph_upload_bytes = native.glyph_upload_bytes; host.cpu_fallbacks = native.cpu_fallbacks;
        }
        if (receipt(items, count, stats) != 0) return -1;
    }
    if (host.native_mode && !host.output_valid) { sg_commit(); return animated ? 1 : 0; }
    sg_begin_pass(&(sg_pass){.swapchain = {.width = width, .height = height, .sample_count = 1,
        .color_format = SG_PIXELFORMAT_RGBA8, .depth_format = SG_PIXELFORMAT_DEPTH, .gl.framebuffer = 0},
        .action = {.colors[0].load_action = SG_LOADACTION_DONTCARE,
            .depth.load_action = SG_LOADACTION_DONTCARE}});
    transfer(host.copy_pipeline, host.output_texture, width, height, 0); sg_end_pass(); sg_commit();
    if (host.failed) return -1;
    return animated ? 1 : 0;
}
/* Last persistent presentation failure, including explicit recording refusals. */
EMSCRIPTEN_KEEPALIVE const char *rmgui_showcase_gpu_diagnostic(void) { return host.diagnostic; }
/* Last replay counters and optional command-class receipt; pointers borrow storage. */
EMSCRIPTEN_KEEPALIVE const char *rmgui_showcase_gpu_info(void)
{
    if (host.native_mode && host.refused) {
        (void)snprintf(host.info, sizeof host.info,
            "{\"mode\":\"native\",\"native\":true,\"supported\":false,\"refused\":true,\"cpuFallbacks\":0,\"cpuDynamicSurfaces\":%zu,\"unsupported\":\"%s\",\"opcode\":%u,\"command\":%zu,\"frames\":%u,\"regions\":[]}",
            show_native_cpu_surfaces(), showcase_native_op_name(host.refused_opcode), host.refused_opcode, host.refused_command, host.frames);
        return host.info;
    }
    return host.frames ? host.info : host.native_mode ?
        "{\"mode\":\"native\",\"native\":true,\"frames\":0,\"supported\":true,\"cpuFallbacks\":0,\"cpuDynamicSurfaces\":0,\"replay\":false,\"regions\":[]}" :
        "{\"mode\":\"exact-replay\",\"frames\":0,\"replay\":true,\"regions\":[]}";
}
