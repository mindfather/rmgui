#include "rmgui_showcase_native_mesh.h"
#include <rmgui/gpu_mesh.h>
#include "../../rmgui/mesh/mesh_render.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define CAP RMGUI_SHOWCASE_NATIVE_MESH_CAPACITY
#define SIDE RMGUI_SHOWCASE_NATIVE_MESH_SIDE
#define SAMPLE_SIDE (SIDE * 2)

int rmgui__gpu_mesh_surface_mode(rmgui_gpu_mesh_t *gpu, int mode);

typedef struct {
    const rmgui_fb_t *source;
    const rmgui_mesh_large_model_t *model;
    uint64_t generation;
    rmgui_gpu_mesh_t *gpu;
    rmgui_mesh_large_instance_t *pose;
    rmgui_mesh_camera_t camera;
    rmgui_mesh_style_t style;
    rmgui_rect_t bounds;
    int width, height, valid, present;
    sg_image tile;
    sg_view attachment, texture;
} mesh_slot;

struct rmgui_showcase_native_mesh {
    rmgui_showcase_native_mesh_desc_t desc;
    mesh_slot slots[CAP];
    sg_image linear, depth;
    sg_view linear_attachment, linear_texture, depth_attachment;
    sg_image surface[2];
    sg_view surface_attachment[2], surface_texture[2];
    sg_shader shader;
    sg_pipeline pipeline;
    sg_sampler sampler;
    sg_buffer triangle;
    rmgui_native_external_t external[CAP];
    size_t count;
    rmgui_showcase_native_mesh_stats_t stats;
};

static rmgui_rect_t bounds_union(rmgui_rect_t a, rmgui_rect_t b)
{
    if (a.w <= 0 || a.h <= 0) return b;
    if (b.w <= 0 || b.h <= 0) return a;
    int x = a.x < b.x ? a.x : b.x, y = a.y < b.y ? a.y : b.y;
    int right = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int bottom = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (rmgui_rect_t){x, y, right - x, bottom - y};
}

static sg_shader encode_shader(void)
{
#define MESH_TRANSFER_VERTEX "in vec2 position;out vec2 uv;void main(){" \
    "gl_Position=vec4(position,0,1);uv=position*0.5+0.5;}"
#define MESH_TRANSFER_FRAGMENT "uniform sampler2D picture;uniform sampler2D normals;" \
    "uniform sampler2D depths;uniform vec4 extent;uniform vec4 ink;uniform vec4 edge;" \
    "in vec2 uv;out vec4 color;" \
    "bool valid(ivec2 q){ivec2 size=textureSize(picture,0);" \
    "return q.x>=0&&q.x<int(extent.x*float(size.x)+0.5)&&q.y>=size.y-int(extent.w)&&q.y<size.y;}" \
    "vec4 normal_at(ivec2 q){return valid(q)?texelFetch(normals,q,0):vec4(0);}" \
    "vec4 depth_at(ivec2 q){return valid(q)?texelFetch(depths,q,0):vec4(0);}" \
    "bool depth_edge(vec4 a,vec4 b,ivec2 d){" \
    "float difference=b.x-a.x;vec2 delta=vec2(d.x,-d.y);" \
    "return min(abs(difference-dot(a.yz,delta)),abs(difference-dot(b.yz,delta)))>max(edge.y,edge.z);}" \
    "bool marks(ivec2 a,ivec2 b,bool second){" \
    "vec4 na=normal_at(a),nb=normal_at(b);if(na.w==0.0||nb.w==0.0)return false;" \
    "vec4 da=depth_at(a),db=depth_at(b);bool de=depth_edge(da,db,b-a);" \
    "bool marked=na.w!=nb.w||de||dot(na.xyz,nb.xyz)<0.5;" \
    "return marked&&((de&&db.x<da.x)==second);}" \
    "bool seed(ivec2 q){return marks(q,q+ivec2(1,0),false)||marks(q,q+ivec2(0,-1),false)||" \
    "marks(q-ivec2(1,0),q,true)||marks(q-ivec2(0,-1),q,true);}" \
    "vec4 sample_at(ivec2 q){" \
    "vec4 p=texelFetch(picture,q,0);if(edge.w==0.0)return p;" \
    "vec4 n=normal_at(q),d=depth_at(q);bool inside=n.w!=0.0;" \
    "if(inside&&edge.w>1.5)return p;" \
    "int radius=int(edge.x)-(inside?1:0),best=10000;ivec2 nearest=q;" \
    "for(int y=radius;y>=-radius;--y)for(int x=-radius;x<=radius;++x){" \
    "int distance=x*x+y*y;if(distance>radius*radius||distance>=best)continue;" \
    "ivec2 at=q+ivec2(x,y);vec4 candidate=normal_at(at);" \
    "if(inside?seed(at):candidate.w!=0.0){best=distance;nearest=at;}}" \
    "if(best==10000)return p;" \
    "if(inside){vec4 other=normal_at(nearest);" \
    "if(n.w!=other.w||dot(n.xyz,other.xyz)<0.9||depth_edge(depth_at(nearest),d,q-nearest))return p;}" \
    "return vec4(ink.rgb*ink.a,ink.a)+p*(1.0-ink.a);}" \
    "void main(){vec4 p;if(extent.z==2.0){" \
    "ivec2 at=ivec2(gl_FragCoord.xy)*2+ivec2(0,textureSize(picture,0).y-int(extent.w));" \
    "p=(sample_at(at)+sample_at(at+ivec2(1,0))+" \
    "sample_at(at+ivec2(0,1))+sample_at(at+ivec2(1,1)))*0.25;" \
    "}else p=texture(picture,vec2(uv.x*extent.x,1.0-(1.0-uv.y)*extent.y));" \
    "vec3 c=p.a>0.0?clamp(p.rgb/p.a,0.0,1.0):vec3(0);" \
    "c=mix(12.92*c,1.055*pow(c,vec3(1.0/2.4))-0.055," \
    "step(vec3(0.0031308),c));color=vec4(c*p.a,p.a);}"
    static const char vertex_gl[] = "#version 330\n" MESH_TRANSFER_VERTEX;
    static const char vertex_es[] = "#version 300 es\nprecision highp float;\n" MESH_TRANSFER_VERTEX;
    static const char fragment_gl[] = "#version 330\n" MESH_TRANSFER_FRAGMENT;
    static const char fragment_es[] = "#version 300 es\nprecision highp float;\n" MESH_TRANSFER_FRAGMENT;
#undef MESH_TRANSFER_VERTEX
#undef MESH_TRANSFER_FRAGMENT
    int es = sg_query_backend() == SG_BACKEND_GLES3;
    return sg_make_shader(&(sg_shader_desc){
        .vertex_func.source = es ? vertex_es : vertex_gl,
        .fragment_func.source = es ? fragment_es : fragment_gl,
        .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT, .glsl_name = "position"},
        .uniform_blocks[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .size = 48,
            .glsl_uniforms = {
                {.glsl_name = "extent", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "ink", .type = SG_UNIFORMTYPE_FLOAT4},
                {.glsl_name = "edge", .type = SG_UNIFORMTYPE_FLOAT4}}},
        .views[0].texture = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .image_type = SG_IMAGETYPE_2D, .sample_type = SG_IMAGESAMPLETYPE_FLOAT},
        .views[1].texture = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .image_type = SG_IMAGETYPE_2D, .sample_type = SG_IMAGESAMPLETYPE_FLOAT},
        .views[2].texture = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .image_type = SG_IMAGETYPE_2D, .sample_type = SG_IMAGESAMPLETYPE_FLOAT},
        .samplers[0] = {.stage = SG_SHADERSTAGE_FRAGMENT, .sampler_type = SG_SAMPLERTYPE_FILTERING},
        .texture_sampler_pairs[0] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .view_slot = 0, .sampler_slot = 0, .glsl_name = "picture"},
        .texture_sampler_pairs[1] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .view_slot = 1, .sampler_slot = 0, .glsl_name = "normals"},
        .texture_sampler_pairs[2] = {.stage = SG_SHADERSTAGE_FRAGMENT,
            .view_slot = 2, .sampler_slot = 0, .glsl_name = "depths"}});
}

static int create_attachments(rmgui_showcase_native_mesh_t *m)
{
    m->linear = sg_make_image(&(sg_image_desc){.width = SAMPLE_SIDE, .height = SAMPLE_SIDE,
        .pixel_format = SG_PIXELFORMAT_SRGB8A8, .usage.color_attachment = true});
    m->depth = sg_make_image(&(sg_image_desc){.width = SAMPLE_SIDE, .height = SAMPLE_SIDE,
        .pixel_format = SG_PIXELFORMAT_DEPTH, .usage.depth_stencil_attachment = true});
    m->linear_attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = m->linear});
    m->linear_texture = sg_make_view(&(sg_view_desc){.texture.image = m->linear});
    m->depth_attachment = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = m->depth});
    if (sg_query_image_state(m->linear) != SG_RESOURCESTATE_VALID ||
        sg_query_image_state(m->depth) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(m->linear_attachment) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(m->linear_texture) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(m->depth_attachment) != SG_RESOURCESTATE_VALID) return -1;
    return 0;
}

static int create_surface_attachments(rmgui_showcase_native_mesh_t *m)
{
    if (m->surface[0].id || m->surface[1].id)
        return sg_query_view_state(m->surface_texture[0]) == SG_RESOURCESTATE_VALID &&
            sg_query_view_state(m->surface_texture[1]) == SG_RESOURCESTATE_VALID ? 0 : -1;
    for (int i = 0; i < 2; ++i) {
        m->surface[i] = sg_make_image(&(sg_image_desc){.width = SAMPLE_SIDE, .height = SAMPLE_SIDE,
            .pixel_format = SG_PIXELFORMAT_RGBA32F, .usage.color_attachment = true});
        m->surface_attachment[i] = sg_make_view(&(sg_view_desc){.color_attachment.image = m->surface[i]});
        m->surface_texture[i] = sg_make_view(&(sg_view_desc){.texture.image = m->surface[i]});
        if (sg_query_image_state(m->surface[i]) != SG_RESOURCESTATE_VALID ||
            sg_query_view_state(m->surface_attachment[i]) != SG_RESOURCESTATE_VALID ||
            sg_query_view_state(m->surface_texture[i]) != SG_RESOURCESTATE_VALID) return -1;
    }
    return 0;
}

void rmgui_showcase_native_mesh_release(rmgui_showcase_native_mesh_t *m)
{
    if (!m) return;
    for (size_t i = 0; i < CAP; ++i) {
        mesh_slot *s = &m->slots[i];
        rmgui_gpu_mesh_destroy(s->gpu);
        free(s->pose);
        if (s->attachment.id) sg_destroy_view(s->attachment);
        if (s->texture.id) sg_destroy_view(s->texture);
        if (s->tile.id) sg_destroy_image(s->tile);
    }
    for (int i = 0; i < 2; ++i) {
        if (m->surface_attachment[i].id) sg_destroy_view(m->surface_attachment[i]);
        if (m->surface_texture[i].id) sg_destroy_view(m->surface_texture[i]);
        if (m->surface[i].id) sg_destroy_image(m->surface[i]);
    }
    if (m->linear_attachment.id) sg_destroy_view(m->linear_attachment);
    if (m->linear_texture.id) sg_destroy_view(m->linear_texture);
    if (m->depth_attachment.id) sg_destroy_view(m->depth_attachment);
    if (m->linear.id) sg_destroy_image(m->linear);
    if (m->depth.id) sg_destroy_image(m->depth);
    if (m->pipeline.id) sg_destroy_pipeline(m->pipeline);
    if (m->shader.id) sg_destroy_shader(m->shader);
    if (m->sampler.id) sg_destroy_sampler(m->sampler);
    if (m->triangle.id) sg_destroy_buffer(m->triangle);
    free(m);
}

int rmgui_showcase_native_mesh_create(rmgui_showcase_native_mesh_t **out,
    const rmgui_showcase_native_mesh_desc_t *desc)
{
    if (!out || !desc || !desc->now_ms || !desc->draw_count ||
        (!!desc->gpu_begin != !!desc->gpu_end) || !sg_isvalid() ||
        sg_query_pass_state() != SG_PASSSTATE_NONE ||
        (sg_query_backend() != SG_BACKEND_GLCORE && sg_query_backend() != SG_BACKEND_GLES3)) return -1;
    rmgui_showcase_native_mesh_t *m = calloc(1, sizeof *m);
    if (!m) return -1;
    m->desc = *desc; m->stats.gpu_ms = -1;
    static const float vertices[] = {-1, -1, 3, -1, -1, 3};
    m->shader = encode_shader();
    m->triangle = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(vertices)});
    m->sampler = sg_make_sampler(&(sg_sampler_desc){.min_filter = SG_FILTER_NEAREST,
        .mag_filter = SG_FILTER_NEAREST, .wrap_u = SG_WRAP_CLAMP_TO_EDGE, .wrap_v = SG_WRAP_CLAMP_TO_EDGE});
    m->pipeline = sg_make_pipeline(&(sg_pipeline_desc){.shader = m->shader,
        .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2, .sample_count = 1,
        .depth.pixel_format = SG_PIXELFORMAT_NONE, .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8});
    if (sg_query_shader_state(m->shader) != SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(m->pipeline) != SG_RESOURCESTATE_VALID ||
        sg_query_buffer_state(m->triangle) != SG_RESOURCESTATE_VALID ||
        sg_query_sampler_state(m->sampler) != SG_RESOURCESTATE_VALID || create_attachments(m)) {
        rmgui_showcase_native_mesh_release(m); return -1;
    }
    *out = m; return 0;
}

static int inputs_valid(const rmgui_showcase_mesh_item_t *items, size_t count)
{
    if (count > CAP || (count && !items)) return 0;
    for (size_t i = 0; i < count; ++i) {
        const rmgui_showcase_mesh_item_t *p = &items[i];
        if (!p->instance || !p->instance->model || !p->underlay || !p->underlay->pixels ||
            p->rect.w <= 0 || p->rect.h <= 0 || p->rect.w > SIDE || p->rect.h > SIDE ||
            p->underlay->width != p->rect.w || p->underlay->height != p->rect.h ||
            p->rect.x < 0 || p->rect.y < 0 || p->rect.x > INT_MAX - SIDE ||
            p->rect.y > INT_MAX - SIDE || p->clip.x < 0 || p->clip.y < 0 ||
            p->clip.w < 0 || p->clip.h < 0 || p->clip.x > INT_MAX - p->clip.w ||
            p->clip.y > INT_MAX - p->clip.h) return 0;
        for (size_t j = 0; j < i; ++j) if (items[j].underlay == p->underlay) return 0;
    }
    return 1;
}

static int changed(const mesh_slot *s, const rmgui_showcase_mesh_item_t *p)
{
    return !s->valid || s->model != p->instance->model || s->generation != p->model_generation ||
        s->width != p->rect.w || s->height != p->rect.h ||
        !s->pose ||
        memcmp(s->pose->world, p->instance->world,
            s->model->node_count * sizeof *s->pose->world) ||
        memcmp(s->pose->visible, p->instance->visible, s->model->node_count) ||
        memcmp(s->pose->uv_offset, p->instance->uv_offset,
            s->model->primitive_count * sizeof *s->pose->uv_offset) ||
        memcmp(&s->camera, &p->camera, sizeof s->camera) ||
        memcmp(&s->style, &p->style, sizeof s->style);
}

static int upload_model(rmgui_showcase_native_mesh_t *m, mesh_slot *s,
    const rmgui_showcase_mesh_item_t *p)
{
    if (s->gpu && s->model == p->instance->model && s->generation == p->model_generation) return 0;
    rmgui_gpu_mesh_t *gpu = NULL;
    rmgui_gpu_desc_t desc = {SG_PIXELFORMAT_SRGB8A8, SG_PIXELFORMAT_DEPTH, 1};
    if (rmgui_gpu_mesh_large_create(&gpu, &desc, p->instance->model) != RMGUI_GPU_OK) return -1;
    size_t pose_bytes = rmgui_mesh_large_instance_size(p->instance->model);
    rmgui_mesh_large_instance_t *pose = pose_bytes ? malloc(pose_bytes) : NULL;
    if (!pose || rmgui_mesh_large_instance_init(pose, pose_bytes, p->instance->model) != RMGUI_MESH_OK) {
        free(pose); rmgui_gpu_mesh_destroy(gpu); return -1;
    }
    free(s->pose); s->pose = pose;
    rmgui_gpu_mesh_destroy(s->gpu); s->gpu = gpu;
    s->model = p->instance->model; s->generation = p->model_generation; s->valid = 0;
    ++m->stats.geometry_uploads;
    return 0;
}
static int size_tile(mesh_slot *s, int width, int height)
{
    if (s->tile.id && s->width == width && s->height == height &&
        sg_query_image_state(s->tile) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(s->attachment) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(s->texture) == SG_RESOURCESTATE_VALID) return 0;
    if (s->texture.id) sg_destroy_view(s->texture);
    if (s->attachment.id) sg_destroy_view(s->attachment);
    if (s->tile.id) sg_destroy_image(s->tile);
    s->tile = sg_make_image(&(sg_image_desc){.width = width, .height = height,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .usage.color_attachment = true});
    s->attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = s->tile});
    s->texture = sg_make_view(&(sg_view_desc){.texture.image = s->tile});
    s->valid = 0; s->width = width; s->height = height;
    return sg_query_image_state(s->tile) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(s->attachment) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(s->texture) == SG_RESOURCESTATE_VALID ? 0 : -1;
}


static int render_slot(rmgui_showcase_native_mesh_t *m, mesh_slot *s,
    const rmgui_showcase_mesh_item_t *p, size_t index)
{
    int samples = p->style.supersample == 2 ? 2 : 1;
    rmgui_rect_t local = {0, 0, p->rect.w * samples, p->rect.h * samples};
    uint8_t outline_alpha = rmgui_mesh_render_outline_alpha(p->style.outline.a, p->rect.w, p->rect.h);
    rmgui_mesh_style_t style = p->style;
    if (samples == 2) style.outline_width = 0;
    if (samples == 2 && p->style.outline_width && outline_alpha &&
        create_surface_attachments(m) != 0) return -1;
    size_t before = m->desc.draw_count(m->desc.user);
    sg_begin_pass(&(sg_pass){.attachments = {.colors[0] = m->linear_attachment,
        .depth_stencil = m->depth_attachment}, .action = {.colors[0] = {
        .load_action = SG_LOADACTION_CLEAR, .clear_value = {0, 0, 0, 0}},
        .depth = {.load_action = SG_LOADACTION_CLEAR, .clear_value = 1}}});
    rmgui_gpu_frame_t frame = {SAMPLE_SIDE, SAMPLE_SIDE};
    rmgui_gpu_mesh_begin(s->gpu, &frame);
    int result = rmgui_gpu_mesh_large_draw(s->gpu, p->instance, local, local, &p->camera, &style);
    rmgui_gpu_mesh_end(s->gpu); sg_end_pass();
    if (result == RMGUI_GPU_OK && samples == 2 && p->style.outline_width && outline_alpha)
        for (int pass = 0; pass < 2; ++pass) {
            if (rmgui__gpu_mesh_surface_mode(s->gpu, pass + 1) != 0) return -1;
            sg_begin_pass(&(sg_pass){.attachments = {.colors[0] = m->surface_attachment[pass],
                .depth_stencil = m->depth_attachment}, .action = {.colors[0] = {
                    .load_action = SG_LOADACTION_CLEAR, .clear_value = {0, 0, 0, 0}},
                    .depth = {.load_action = SG_LOADACTION_CLEAR, .clear_value = 1}}});
            rmgui_gpu_mesh_begin(s->gpu, &frame);
            result = rmgui_gpu_mesh_large_draw(s->gpu, p->instance, local, local, &p->camera, &style);
            rmgui_gpu_mesh_end(s->gpu); sg_end_pass();
            if (result != RMGUI_GPU_OK) break;
        }
    if (rmgui__gpu_mesh_surface_mode(s->gpu, 0) != 0) return -1;
    size_t draws = m->desc.draw_count(m->desc.user) - before;
    m->stats.item_draws[index] = draws; m->stats.draws += draws;
    if (result != RMGUI_GPU_OK) { s->valid = 0; return -1; }
    sg_begin_pass(&(sg_pass){.attachments.colors[0] = s->attachment,
        .action.colors[0].load_action = SG_LOADACTION_DONTCARE});
    sg_apply_pipeline(m->pipeline);
    sg_apply_viewport(0, 0, p->rect.w, p->rect.h, true);
    sg_apply_scissor_rect(0, 0, p->rect.w, p->rect.h, true);
    sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = m->triangle,
        .views = {m->linear_texture,
            m->surface_texture[0].id ? m->surface_texture[0] : m->linear_texture,
            m->surface_texture[1].id ? m->surface_texture[1] : m->linear_texture},
        .samplers[0] = m->sampler});
    float uniforms[12] = {(float)local.w / SAMPLE_SIDE, (float)local.h / SAMPLE_SIDE,
        (float)samples, (float)local.h};
    const uint8_t channels[] = {p->style.outline.r, p->style.outline.g, p->style.outline.b};
    for (int channel = 0; channel < 3; ++channel) {
        float value = (float)channels[channel] / 255.0f;
        uniforms[4 + channel] = value <= 0.04045f ? value / 12.92f : powf((value + 0.055f) / 1.055f, 2.4f);
    }
    uniforms[7] = (float)outline_alpha / 255.0f;
    uniforms[8] = (float)(p->style.outline_width * samples);
    uniforms[9] = p->camera.scale * 0.002f;
    uniforms[10] = 1.5f * p->camera.scale / (float)local.h;
    uniforms[11] = samples == 2 && p->style.outline_width && outline_alpha ?
        (p->rect.w < 48 || p->rect.h < 48 ? 2.0f : 1.0f) : 0.0f;
    sg_apply_uniforms(0, &SG_RANGE(uniforms));
    sg_draw(0, 3, 1); sg_end_pass(); ++m->stats.conversion_draws;
    memcpy(s->pose->world, p->instance->world, s->model->node_count * sizeof *s->pose->world);
    memcpy(s->pose->visible, p->instance->visible, s->model->node_count);
    memcpy(s->pose->uv_offset, p->instance->uv_offset,
        s->model->primitive_count * sizeof *s->pose->uv_offset);
    s->camera = p->camera; s->style = p->style;
    s->width = p->rect.w; s->height = p->rect.h; s->valid = 1;
    return 0;
}

int rmgui_showcase_native_mesh_prepare(rmgui_showcase_native_mesh_t *m,
    const rmgui_showcase_mesh_item_t *items, size_t count)
{
    if (!m) return -1;
    m->count = 0; m->stats = (rmgui_showcase_native_mesh_stats_t){.gpu_ms = -1};
    if (!sg_isvalid() || sg_query_pass_state() != SG_PASSSTATE_NONE || !inputs_valid(items, count)) return -1;
    double start = m->desc.now_ms(m->desc.user);
    size_t slots[CAP]; int used[CAP] = {0}, dirty[CAP] = {0};
    for (size_t i = 0; i < count; ++i) {
        slots[i] = CAP;
        for (size_t j = 0; j < CAP; ++j) if (m->slots[j].source == items[i].underlay) {
            slots[i] = j; used[j] = 1; break;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        if (slots[i] == CAP) for (size_t j = 0; j < CAP; ++j) if (!used[j]) {
            slots[i] = j; used[j] = 1;
            m->stats.damage = bounds_union(m->stats.damage, m->slots[j].bounds);
            m->slots[j].source = items[i].underlay; m->slots[j].valid = 0; break;
        }
        mesh_slot *s = &m->slots[slots[i]];
        dirty[i] = changed(s, &items[i]);
        rmgui_rect_t bounds = rmgui_rect_intersect(items[i].rect, items[i].clip);
        if (dirty[i] || !s->present || memcmp(&s->bounds, &bounds, sizeof bounds)) {
            m->stats.damage = bounds_union(m->stats.damage, s->bounds);
            m->stats.damage = bounds_union(m->stats.damage, bounds);
        }
        s->bounds = bounds; s->present = 1;
        ++m->stats.preparations;
        if (dirty[i] && (upload_model(m, s, &items[i]) ||
            size_tile(s, items[i].rect.w, items[i].rect.h))) return -1;
    }
    for (size_t j = 0; j < CAP; ++j) if (!used[j] && m->slots[j].present) {
        m->stats.damage = bounds_union(m->stats.damage, m->slots[j].bounds);
        m->slots[j].present = 0; m->slots[j].bounds = (rmgui_rect_t){0};
    }
    m->stats.prepare_ms = m->desc.now_ms(m->desc.user) - start;
    int draws = 0;
    for (size_t i = 0; i < count; ++i) draws |= dirty[i];
    if (draws && m->desc.gpu_begin) m->desc.gpu_begin(m->desc.user);
    start = m->desc.now_ms(m->desc.user);
    int result = 0;
    for (size_t i = 0; i < count; ++i) {
        mesh_slot *s = &m->slots[slots[i]];
        if (dirty[i]) { if (render_slot(m, s, &items[i], i)) { result = -1; break; } }
        else ++m->stats.retained_hits;
        m->external[i] = (rmgui_native_external_t){.binding = {
            .source = items[i].underlay, .image = s->tile, .view = s->texture,
            .width = s->width, .height = s->height, .v_up = 1},
            .representation = RMGUI_NATIVE_PREMULTIPLIED_RGBA};
    }
    m->stats.draw_submit_ms = m->desc.now_ms(m->desc.user) - start;
    if (draws && m->desc.gpu_end) m->stats.gpu_ms = m->desc.gpu_end(m->desc.user);
    if (!result) m->count = count;
    else for (size_t i = 0; i < count; ++i) m->slots[slots[i]].valid = 0;
    return result;
}

const rmgui_native_external_t *rmgui_showcase_native_mesh_external(
    const rmgui_showcase_native_mesh_t *m, size_t *count)
{
    if (count) *count = m ? m->count : 0;
    return m ? m->external : NULL;
}

rmgui_showcase_native_mesh_stats_t rmgui_showcase_native_mesh_stats(
    const rmgui_showcase_native_mesh_t *m)
{
    return m ? m->stats : (rmgui_showcase_native_mesh_stats_t){.gpu_ms = -1};
}
