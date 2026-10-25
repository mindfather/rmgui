#include "gpu_replay_internal.h"
#include <limits.h>
#include <string.h>
#ifndef RMGUI_GPU_REPLAY_ROUNDED_SHADER_HEADER
#define RMGUI_GPU_REPLAY_ROUNDED_SHADER_HEADER "gpu_replay_fx_rounded_glsl430_300es.h"
#endif
#include RMGUI_GPU_REPLAY_ROUNDED_SHADER_HEADER

typedef struct {
    sg_shader shader;
    sg_pipeline pipelines[2];
} rounded_state_t;

/* Integer Q8 coverage for STROKE_ROUNDED, GLOW_ROUNDED and FRAME_SHADOW. */
extern const replay_op_hooks_t rmgui__replay_rounded_hooks;

static rmgui_replay_result_t create(rmgui_replay_t *g, void *memory)
{
    (void)g;
    rounded_state_t *state = memory;
    const sg_shader_desc *shader = rmgui_fx_rounded_rounded_shader_desc(sg_query_backend());
    if (shader == NULL) return RMGUI_REPLAY_BACKEND;
    state->shader = sg_make_shader(shader);
    if (sg_query_shader_state(state->shader) != SG_RESOURCESTATE_VALID)
        return RMGUI_REPLAY_BACKEND;
    for (int add = 0; add < 2; ++add) {
        state->pipelines[add] = sg_make_pipeline(&(sg_pipeline_desc){
            .shader = state->shader,
            .layout = {.buffers[0].stride = 2 * (int)sizeof(float),
                .attrs[0] = {.format = SG_VERTEXFORMAT_FLOAT2}},
            .depth.pixel_format = SG_PIXELFORMAT_NONE, .sample_count = 1,
            .colors[0] = {.pixel_format = SG_PIXELFORMAT_RGBA8,
                .blend = {.enabled = true,
                    .src_factor_rgb = SG_BLENDFACTOR_SRC_ALPHA,
                    .dst_factor_rgb = add ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
                    .src_factor_alpha = SG_BLENDFACTOR_ONE,
                    .dst_factor_alpha = add ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}},
            .label = "rmgui-rounded"});
        if (sg_query_pipeline_state(state->pipelines[add]) != SG_RESOURCESTATE_VALID)
            return RMGUI_REPLAY_BACKEND;
    }
    return RMGUI_REPLAY_OK;
}

static void release(rmgui_replay_t *g, void *memory)
{
    (void)g;
    rounded_state_t *state = memory;
    for (int i = 0; i < 2; ++i)
        if (state->pipelines[i].id) sg_destroy_pipeline(state->pipelines[i]);
    if (state->shader.id) sg_destroy_shader(state->shader);
    memset(state, 0, sizeof *state);
}

static rmgui_replay_result_t preflight(rmgui_replay_t *g,
    const rmgui_draw_stream_t *stream, const rmgui_draw_command_t *c,
    const unsigned *map)
{
    (void)stream; (void)map;
    if (c->rect.x < -32768 || c->rect.x > 32767 ||
        c->rect.y < -32768 || c->rect.y > 32767 ||
        c->rect.w > 32767 || c->rect.h > 32767) {
        g->refused_operation = rmgui__replay_op_names[c->op];
        return RMGUI_REPLAY_REFUSED;
    }
    return RMGUI_REPLAY_OK;
}

static rmgui_replay_result_t encode(rmgui_replay_t *g,
    const rmgui_draw_stream_t *stream, const rmgui_draw_command_t *c,
    const unsigned *map)
{
    rmgui_replay_result_t status = preflight(g, stream, c, map);
    if (status != RMGUI_REPLAY_OK) return status;
    if (c->rect.w <= 0 || c->rect.h <= 0) return RMGUI_REPLAY_OK;
    rmgui_target_array_args_t array;
    memcpy(&array, c->data, sizeof array);
    rmgui_target_rounded_args_t p = {0};
    unsigned kind = c->op == RMGUI_CMD_STROKE_ROUNDED ? 0u : 1u;
    if (c->op == RMGUI_CMD_FRAME_SHADOW) {
        rmgui_target_shadow_args_t shadow;
        memcpy(&shadow, stream->payload + array.offset, sizeof shadow);
        p.radii = (rmgui_corner_radii_t){shadow.radius, shadow.radius, shadow.radius, shadow.radius};
        p.value = shadow.blur; p.color = shadow.color; kind = 2;
    } else memcpy(&p, stream->payload + array.offset, sizeof p);
    if (p.color.a == 0 || (kind == 0 && p.value < 128)) return RMGUI_REPLAY_OK;
    int grow = kind == 0 ? 0 : p.value;
    rmgui_rect_t bounds = {c->rect.x - grow, c->rect.y - grow,
        c->rect.w + 2 * grow, c->rect.h + 2 * grow};
    rmgui_rect_t clip = rmgui_rect_intersect(c->clip, g->damage);
    clip = rmgui_rect_intersect(clip, (rmgui_rect_t){0, 0, g->width, g->height});
    rmgui_rect_t visible = rmgui_rect_intersect(bounds, clip);
    if (visible.w <= 0 || visible.h <= 0) return RMGUI_REPLAY_OK;
    if (g->draw_count >= g->desc.instances)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_INSTANCES,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    replay_draw_t *d = &g->draws[g->draw_count++];
    memset(d, 0, sizeof *d);
    d->hooks = &rmgui__replay_rounded_hooks;
    d->clip = clip;
    d->blend = c->op == RMGUI_CMD_FRAME_SHADOW ? REPLAY_OVER :
        ((c->flags & 1u) ? REPLAY_ADD : REPLAY_OVER);
    d->vertex.rect[0] = (float)bounds.x; d->vertex.rect[1] = (float)bounds.y;
    d->vertex.rect[2] = (float)bounds.w; d->vertex.rect[3] = (float)bounds.h;
    d->vertex.uv[0] = (float)c->rect.x; d->vertex.uv[1] = (float)c->rect.y;
    d->vertex.uv[2] = (float)c->rect.w; d->vertex.uv[3] = (float)c->rect.h;
    int limit = (c->rect.w < c->rect.h ? c->rect.w : c->rect.h) / 2;
    int radii[4] = {p.radii.top_left, p.radii.top_right,
        p.radii.bottom_right, p.radii.bottom_left};
    for (int i = 0; i < 4; ++i)
        d->vertex.p0[i] = (float)(radii[i] < 0 ? 0 : radii[i] > limit ? limit : radii[i]);
    d->vertex.color[0] = p.color.r; d->vertex.color[1] = p.color.g;
    d->vertex.color[2] = p.color.b; d->vertex.color[3] = p.color.a;
    d->vertex.p1[0] = (float)kind;
    d->vertex.p1[1] = kind == 0 ? (float)(((int64_t)p.value + 128) / 256) : (float)p.value;
    return RMGUI_REPLAY_OK;
}

static void consume(rmgui_replay_t *g, size_t first, size_t count, int width, int height)
{
    rounded_state_t *state = rmgui__replay_family_state(g, RMGUI_CMD_STROKE_ROUNDED);
    sg_apply_viewport(0, 0, width, height, true);
    for (size_t i = first; i < first + count; ++i) {
        const replay_draw_t *d = &g->draws[i];
        rmgui_fx_rounded_vertex_params_t vertex = {
            .target = {(float)width, (float)height, g->y_sign, 0}};
        rmgui_fx_rounded_rounded_params_t fragment;
        memcpy(vertex.bounds, d->vertex.rect, sizeof vertex.bounds);
        memcpy(fragment.shape_rect, d->vertex.uv, sizeof fragment.shape_rect);
        memcpy(fragment.shape_radii, d->vertex.p0, sizeof fragment.shape_radii);
        memcpy(fragment.ink, d->vertex.color, sizeof fragment.ink);
        memcpy(fragment.settings, d->vertex.p1, sizeof fragment.settings);
        sg_apply_pipeline(state->pipelines[d->blend == REPLAY_ADD]);
        sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = g->corners});
        sg_apply_uniforms(UB_rmgui_fx_rounded_vertex_params, &(sg_range){&vertex, sizeof vertex});
        sg_apply_uniforms(UB_rmgui_fx_rounded_rounded_params, &(sg_range){&fragment, sizeof fragment});
        sg_apply_scissor_rect(d->clip.x, d->clip.y, d->clip.w, d->clip.h, true);
        sg_draw(0, 6, 1);
        ++g->pending_draws; g->pending_state_changes += 3;
    }
}

/* One shader draw per command; fixed shader/two pipelines, no scratch targets. */
const replay_op_hooks_t rmgui__replay_rounded_hooks = {
    .preflight = preflight, .encode = encode, .consume = consume,
    .state_bytes = sizeof(rounded_state_t), .create = create, .release = release
};
