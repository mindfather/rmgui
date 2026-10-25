#include "mesh_paint.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define PAINT_MAX_DRAWS (RMGUI_MESH_MAX_NODES * RMGUI_MESH_MAX_PRIMITIVES)
#define PAINT_MAX_SAMPLES (RMGUI_MESH_MAX_DIMENSION * 4)
#define PAINT_NO_SURFACE (-1)
#define PAINT_EDGE 256
#define PAINT_NO_SEED UINT16_MAX

typedef struct {
    float rgba[4];
    float depth, opaque_depth;
    float normal[3], slope[2];
    int material;
} paint_sample_t;

typedef struct {
    int node, primitive;
    float depth;
} paint_draw_t;

typedef struct {
    float xy[2], depth, normal[3], uv[2];
} paint_vertex_t;

typedef struct {
    paint_vertex_t vertex[3];
    float area, inverse_area, slope[2];
    int x0, y0, x1, y1, back;
} paint_triangle_t;

typedef struct {
    const rmgui_mesh_model_t *model;
    const rmgui_mesh_instance_t *instance;
    const rmgui_mesh_camera_t *camera;
    const rmgui_mesh_style_t *style;
    paint_sample_t *samples;
    uint16_t *nearest_x;
    int width, height;
    float forward[3], right[3], up[3], light[3], projection;
    float normal_matrix[RMGUI_MESH_MAX_NODES][9];
    float srgb[256];
    paint_draw_t draws[PAINT_MAX_DRAWS];
    int draw_count;
} paint_context_t;

static const rmgui_mesh_material_t paint_default_material = {
    {1.0f, 1.0f, 1.0f, 1.0f}, 0, 0, 0
};

static float paint_clamp(float value)
{
    if (value < 0.0f)
        return 0.0f;
    if (value > 1.0f)
        return 1.0f;
    return value;
}

static float paint_decode(uint8_t value)
{
    float encoded = (float)value / 255.0f;
    return encoded <= 0.04045f ? encoded / 12.92f :
           powf((encoded + 0.055f) / 1.055f, 2.4f);
}

static int paint_finite(const float *values, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (!isfinite(values[i]))
            return 0;
    }
    return 1;
}

static float paint_dot(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void paint_cross(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

static int paint_normalize(float vector[3])
{
    float maximum = fmaxf(fabsf(vector[0]),
                         fmaxf(fabsf(vector[1]), fabsf(vector[2])));
    if (!paint_finite(vector, 3) || maximum == 0.0f)
        return 0;
    for (int i = 0; i < 3; ++i)
        vector[i] /= maximum;
    float length = sqrtf(paint_dot(vector, vector));
    for (int i = 0; i < 3; ++i)
        vector[i] /= length;
    return 1;
}

static int paint_range(const void *pointer, size_t size)
{
    return pointer != NULL && size <= UINTPTR_MAX - (uintptr_t)pointer;
}

static int paint_overlap(const void *a, size_t asize,
                         const void *b, size_t bsize)
{
    if (asize == 0 || bsize == 0)
        return 0;
    uintptr_t aa = (uintptr_t)a;
    uintptr_t bb = (uintptr_t)b;
    return aa < bb + bsize && bb < aa + asize;
}

static int paint_fb_bytes(const rmgui_fb_t *fb, size_t *bytes)
{
    if (fb->width == 0 && fb->height == 0 && fb->pixels == NULL) {
        *bytes = 0;
        return 1;
    }
    if (fb->width <= 0 || fb->height <= 0 || fb->pixels == NULL)
        return 0;
    size_t width = (size_t)fb->width;
    size_t height = (size_t)fb->height;
    if (width > SIZE_MAX / 4 || height > SIZE_MAX / (width * 4))
        return 0;
    *bytes = width * height * 4;
    return paint_range(fb->pixels, *bytes);
}

/* Return the orthographic preview camera in world-space units. */
rmgui_mesh_camera_t rmgui_mesh_camera_default(void)
{
    rmgui_mesh_camera_t camera = {
        {3.1f, 2.8f, 8.0f}, {0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, 2.8f
    };
    return camera;
}

/* Return linear-light cel bands, an opaque dark outline, and 2x sampling. */
rmgui_mesh_style_t rmgui_mesh_style_default(void)
{
    rmgui_mesh_style_t style = {
        {-0.4f, 0.8f, 0.7f}, {0.15f, 0.65f},
        {{0.45f, 0.48f, 0.55f}, {0.82f, 0.85f, 0.90f},
         {1.0f, 1.0f, 1.0f}},
        0.0f, {0.0f, 0.0f, 0.0f},
        {24, 28, 39, 255}, 1, 2, 0
    };
    return style;
}

/* Return radial palette shading without changing retained mesh materials. */
rmgui_mesh_style_t rmgui_mesh_style_start_orb(int hovered)
{
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    const uint8_t dark[3] = {0, 144, 0}, light[3] = {166, 228, 0};
    for (int i = 0; i < 3; ++i) {
        style.bands[0][i] = paint_decode(dark[i]);
        style.bands[2][i] = paint_decode(light[i]);
        float mix = hovered ? 0.70f : 0.48f;
        style.bands[1][i] = style.bands[0][i] * (1.0f - mix) +
                            style.bands[2][i] * mix;
    }
    style.start_orb = hovered ? 2 : 1;
    style.outline_width = 0;
    return style;
}

/* Return aligned caller-storage bytes, or zero for unsupported dimensions. */
size_t rmgui_mesh_scratch_size(int width, int height, int supersample)
{
    if (width <= 0 || height <= 0 ||
        width > RMGUI_MESH_MAX_DIMENSION ||
        height > RMGUI_MESH_MAX_DIMENSION ||
        (supersample != 1 && supersample != 2 && supersample != 4))
        return 0;
    size_t sw = (size_t)width * (size_t)supersample;
    size_t sh = (size_t)height * (size_t)supersample;
    if (sh > SIZE_MAX / sw)
        return 0;
    size_t count = sw * sh;
    size_t per_sample = sizeof(paint_sample_t) + sizeof(uint16_t);
    if (count > SIZE_MAX / per_sample)
        return 0;
    return count * per_sample;
}

static int paint_style_valid(const rmgui_mesh_style_t *style)
{
    if (style->outline_width < 0 || style->outline_width > 4 ||
        (style->start_orb < 0 || style->start_orb > 2) ||
        (style->supersample != 1 && style->supersample != 2 &&
         style->supersample != 4) ||
        !paint_finite(style->light, 3) ||
        !paint_finite(style->threshold, 2) ||
        style->threshold[0] < -1.0f || style->threshold[1] > 1.0f ||
        style->threshold[0] > style->threshold[1] ||
        !isfinite(style->rim_threshold) ||
        style->rim_threshold < 0.0f || style->rim_threshold > 1.0f)
        return 0;
    for (int i = 0; i < 3; ++i) {
        if (!isfinite(style->rim_tint[i]) || style->rim_tint[i] < 0.0f)
            return 0;
        for (int j = 0; j < 3; ++j) {
            if (!isfinite(style->bands[j][i]) || style->bands[j][i] < 0.0f)
                return 0;
        }
    }
    return 1;
}

static int paint_camera_setup(paint_context_t *context)
{
    const rmgui_mesh_camera_t *camera = context->camera;
    if (!paint_finite(camera->position, 3) ||
        !paint_finite(camera->target, 3) || !paint_finite(camera->up, 3) ||
        !isfinite(camera->scale) || camera->scale <= 0.0f)
        return 0;
    for (int i = 0; i < 3; ++i)
        context->forward[i] = camera->target[i] - camera->position[i];
    if (!paint_normalize(context->forward))
        return 0;
    float up[3];
    memcpy(up, camera->up, sizeof up);
    if (!paint_normalize(up))
        return 0;
    paint_cross(context->forward, up, context->right);
    if (!paint_normalize(context->right))
        return 0;
    paint_cross(context->right, context->forward, context->up);
    memcpy(context->light, context->style->light, sizeof context->light);
    if (!paint_normalize(context->light))
        return 0;
    context->projection = (float)context->height / camera->scale;
    return isfinite(context->projection) && context->projection > 0.0f;
}

static int paint_normal_matrix(const float world[16], float out[9])
{
    if (!paint_finite(world, 16) || world[3] != 0.0f ||
        world[7] != 0.0f || world[11] != 0.0f || world[15] != 1.0f)
        return 0;
    float a[3] = {world[0], world[1], world[2]};
    float b[3] = {world[4], world[5], world[6]};
    float c[3] = {world[8], world[9], world[10]};
    paint_cross(b, c, out);
    paint_cross(c, a, out + 3);
    paint_cross(a, b, out + 6);
    float determinant = paint_dot(a, out);
    if (!isfinite(determinant) || determinant == 0.0f ||
        !paint_finite(out, 9))
        return 0;
    for (int i = 0; i < 9; ++i)
        out[i] /= determinant;
    return paint_finite(out, 9);
}

static int paint_project(const paint_context_t *context, int node,
                         uint32_t index, paint_vertex_t *out)
{
    const rmgui_mesh_vertex_t *vertex = &context->model->vertices[index];
    const float *world = context->instance->world[node];
    const float *normal = context->normal_matrix[node];
    float relative[3];
    for (int i = 0; i < 3; ++i) {
        relative[i] = world[i] * vertex->position[0] +
                      world[4 + i] * vertex->position[1] +
                      world[8 + i] * vertex->position[2] + world[12 + i] -
                      context->camera->position[i];
        out->normal[i] = normal[i] * vertex->normal[0] +
                         normal[3 + i] * vertex->normal[1] +
                         normal[6 + i] * vertex->normal[2];
    }
    if (!paint_finite(relative, 3) || !paint_finite(out->normal, 3))
        return 0;
    float check[3];
    memcpy(check, out->normal, sizeof check);
    if (!paint_normalize(check))
        return 0;
    out->depth = paint_dot(relative, context->forward);
    out->xy[0] = (float)context->width * 0.5f +
                 paint_dot(relative, context->right) * context->projection;
    out->xy[1] = (float)context->height * 0.5f -
                 paint_dot(relative, context->up) * context->projection;
    memcpy(out->uv, context->instance->uv[index], sizeof out->uv);
    return isfinite(out->depth) && out->depth > 0.0f &&
           paint_finite(out->xy, 2);
}

static const rmgui_mesh_material_t *paint_material(
    const paint_context_t *context, int primitive)
{
    int index = context->model->primitives[primitive].material;
    return index < 0 ? &paint_default_material : &context->model->materials[index];
}

static rmgui_mesh_result_t paint_model_valid(paint_context_t *context)
{
    const rmgui_mesh_model_t *model = context->model;
    if (model->node_count > RMGUI_MESH_MAX_NODES ||
        model->mesh_count > RMGUI_MESH_MAX_PRIMITIVES ||
        model->primitive_count > RMGUI_MESH_MAX_PRIMITIVES ||
        model->material_count > RMGUI_MESH_MAX_MATERIALS ||
        model->vertex_count > RMGUI_MESH_MAX_VERTICES ||
        model->index_count > RMGUI_MESH_MAX_TRIANGLES * 3 ||
        model->triangle_count > RMGUI_MESH_MAX_TRIANGLES ||
        model->draw_count > PAINT_MAX_DRAWS ||
        model->channel_count > RMGUI_MESH_MAX_CHANNELS)
        return RMGUI_MESH_LIMIT;
    for (uint32_t i = 0; i < model->vertex_count; ++i) {
        const rmgui_mesh_vertex_t *vertex = &model->vertices[i];
        float normal[3];
        memcpy(normal, vertex->normal, sizeof normal);
        if (!paint_finite(vertex->position, 3) ||
            !paint_normalize(normal) || !paint_finite(vertex->uv, 2) ||
            !paint_finite(context->instance->uv[i], 2))
            return RMGUI_MESH_INVALID;
    }
    for (uint32_t i = 0; i < model->material_count; ++i) {
        const rmgui_mesh_material_t *material = &model->materials[i];
        for (int j = 0; j < 4; ++j) {
            if (!isfinite(material->color[j]) || material->color[j] < 0.0f ||
                material->color[j] > 1.0f)
                return RMGUI_MESH_INVALID;
        }
        if (material->textured && (model->atlas.width <= 0 ||
            model->atlas.height <= 0 || model->atlas.width > 1024 ||
            model->atlas.height > 1024 || model->atlas.pixels == NULL))
            return RMGUI_MESH_INVALID;
    }
    uint32_t triangles = 0;
    for (uint32_t i = 0; i < model->primitive_count; ++i) {
        const rmgui_mesh_primitive_t *primitive = &model->primitives[i];
        if (primitive->first_vertex > model->vertex_count ||
            primitive->vertex_count > model->vertex_count - primitive->first_vertex ||
            primitive->first_index > model->index_count ||
            primitive->index_count > model->index_count - primitive->first_index ||
            primitive->index_count % 3 != 0 ||
            primitive->material < -1 ||
            primitive->material >= (int)model->material_count ||
            primitive->mesh < 0 || primitive->mesh >= (int)model->mesh_count)
            return RMGUI_MESH_INVALID;
        triangles += primitive->index_count / 3;
        for (uint32_t j = 0; j < primitive->index_count; ++j) {
            uint32_t index = model->indices[primitive->first_index + j];
            if (index < primitive->first_vertex ||
                index - primitive->first_vertex >= primitive->vertex_count)
                return RMGUI_MESH_INVALID;
        }
    }
    if (triangles > RMGUI_MESH_MAX_TRIANGLES)
        return RMGUI_MESH_LIMIT;
    for (uint32_t i = 0; i < model->node_count; ++i) {
        const rmgui_mesh_node_t *node = &model->nodes[i];
        if (node->parent < -1 || node->parent >= (int)model->node_count ||
            node->mesh < -1 || node->mesh >= (int)model->mesh_count ||
            !paint_normal_matrix(context->instance->world[i],
                                 context->normal_matrix[i]))
            return RMGUI_MESH_INVALID;
        int ancestor = (int)i;
        uint32_t depth = 0;
        while (ancestor >= 0 && depth < model->node_count) {
            ancestor = model->nodes[ancestor].parent;
            if (ancestor < -1 || ancestor >= (int)model->node_count)
                return RMGUI_MESH_INVALID;
            ++depth;
        }
        if (ancestor >= 0)
            return RMGUI_MESH_INVALID;
    }
    return RMGUI_MESH_OK;
}

static int paint_node_visible(const paint_context_t *context, int node)
{
    for (uint32_t depth = 0; depth < context->model->node_count && node >= 0;
         ++depth) {
        if (!context->instance->visible[node])
            return 0;
        node = context->model->nodes[node].parent;
    }
    return 1;
}

static int paint_collect_draws(paint_context_t *context)
{
    const rmgui_mesh_model_t *model = context->model;
    context->draw_count = 0;
    for (uint32_t node = 0; node < model->node_count; ++node) {
        int visible = paint_node_visible(context, (int)node);
        for (uint32_t p = 0; p < model->primitive_count; ++p) {
            const rmgui_mesh_primitive_t *primitive = &model->primitives[p];
            if (primitive->mesh != model->nodes[node].mesh)
                continue;
            float depth = 0.0f;
            for (uint32_t v = 0; v < primitive->index_count; ++v) {
                paint_vertex_t vertex;
                uint32_t index = model->indices[primitive->first_index + v];
                if (!paint_project(context, (int)node, index, &vertex))
                    return 0;
                depth += vertex.depth / (float)primitive->index_count;
            }
            if (!isfinite(depth))
                return 0;
            if (!visible || primitive->index_count == 0)
                continue;
            paint_draw_t *draw = &context->draws[context->draw_count++];
            draw->node = (int)node;
            draw->primitive = (int)p;
            draw->depth = depth;
        }
    }
    return 1;
}

static float paint_edge(const paint_vertex_t *a, const paint_vertex_t *b,
                        float x, float y)
{
    return (b->xy[0] - a->xy[0]) * (y - a->xy[1]) -
           (b->xy[1] - a->xy[1]) * (x - a->xy[0]);
}

static int paint_triangle_setup(const paint_context_t *context,
                                const paint_draw_t *draw, uint32_t first,
                                paint_triangle_t *triangle)
{
    for (int i = 0; i < 3; ++i) {
        uint32_t index = context->model->indices[first + (uint32_t)i];
        if (!paint_project(context, draw->node, index, &triangle->vertex[i]))
            return -1;
    }
    paint_vertex_t *v = triangle->vertex;
    float xmin = fminf(v[0].xy[0], fminf(v[1].xy[0], v[2].xy[0]));
    float xmax = fmaxf(v[0].xy[0], fmaxf(v[1].xy[0], v[2].xy[0]));
    float ymin = fminf(v[0].xy[1], fminf(v[1].xy[1], v[2].xy[1]));
    float ymax = fmaxf(v[0].xy[1], fmaxf(v[1].xy[1], v[2].xy[1]));
    if (xmax < 0.5f || ymax < 0.5f || xmin > (float)context->width - 0.5f ||
        ymin > (float)context->height - 0.5f)
        return 0;
    float area = paint_edge(&v[0], &v[1], v[2].xy[0], v[2].xy[1]);
    if (!isfinite(area))
        return -1;
    if (area == 0.0f)
        return 0;
    triangle->back = area > 0.0f;
    if (triangle->back && !paint_material(context, draw->primitive)->double_sided)
        return 0;
    if (area < 0.0f) {
        paint_vertex_t temporary = v[1];
        v[1] = v[2];
        v[2] = temporary;
        area = -area;
    }
    triangle->area = area;
    triangle->inverse_area = 1.0f / area;
    triangle->slope[0] = ((v[1].depth - v[0].depth) * (v[2].xy[1] - v[0].xy[1]) -
                          (v[2].depth - v[0].depth) * (v[1].xy[1] - v[0].xy[1])) /
                         area;
    triangle->slope[1] = ((v[1].xy[0] - v[0].xy[0]) * (v[2].depth - v[0].depth) -
                          (v[2].xy[0] - v[0].xy[0]) * (v[1].depth - v[0].depth)) /
                         area;
    if (!isfinite(triangle->inverse_area) || !paint_finite(triangle->slope, 2))
        return -1;
    triangle->x0 = (int)ceilf(fmaxf(xmin - 0.5f, 0.0f));
    triangle->y0 = (int)ceilf(fmaxf(ymin - 0.5f, 0.0f));
    triangle->x1 = (int)floorf(fminf(xmax - 0.5f, (float)context->width - 1.0f));
    triangle->y1 = (int)floorf(fminf(ymax - 0.5f, (float)context->height - 1.0f));
    for (int edge = 0; edge < 3; ++edge) {
        const paint_vertex_t *a = &v[edge];
        const paint_vertex_t *b = &v[(edge + 1) % 3];
        if (!isfinite(paint_edge(a, b, (float)triangle->x0 + 0.5f,
                                 (float)triangle->y0 + 0.5f)) ||
            !isfinite(paint_edge(a, b, (float)triangle->x1 + 0.5f,
                                 (float)triangle->y0 + 0.5f)) ||
            !isfinite(paint_edge(a, b, (float)triangle->x0 + 0.5f,
                                 (float)triangle->y1 + 0.5f)) ||
            !isfinite(paint_edge(a, b, (float)triangle->x1 + 0.5f,
                                 (float)triangle->y1 + 0.5f)))
            return -1;
    }
    return 1;
}

static int paint_top_left(const paint_vertex_t *a, const paint_vertex_t *b)
{
    float dy = b->xy[1] - a->xy[1];
    return dy < 0.0f || (dy == 0.0f && b->xy[0] > a->xy[0]);
}

static void paint_atlas(const paint_context_t *context, float u, float v,
                         float rgba[4])
{
    const rmgui_fb_t *atlas = &context->model->atlas;
    int x = (int)(paint_clamp(u) * (float)atlas->width);
    int y = (int)(paint_clamp(v) * (float)atlas->height);
    if (x >= atlas->width)
        x = atlas->width - 1;
    if (y >= atlas->height)
        y = atlas->height - 1;
    const uint8_t *pixel = atlas->pixels +
        ((size_t)y * (size_t)atlas->width + (size_t)x) * 4;
    for (int i = 0; i < 3; ++i)
        rgba[i] = context->srgb[pixel[i]];
    rgba[3] = (float)pixel[3] / 255.0f;
}

static void paint_orb(const paint_context_t *context, const float normal[3],
                       float color[4])
{
    float x = paint_dot(normal, context->right);
    float y = paint_dot(normal, context->up);
    float dx = x + 0.22f, dy = y - 0.26f;
    float radius2 = dx * dx + dy * dy;
    int band = radius2 < 0.28f ? 2 : (radius2 < 0.82f ? 1 : 0);
    dx = (x + 0.34f) / 0.15f;
    dy = (y - 0.40f) / 0.20f;
    float spot = dx * dx + dy * dy;
    dx = (x + 0.06f) / 0.065f;
    dy = (y - 0.60f) / 0.075f;
    int white = spot <= 1.0f || dx * dx + dy * dy <= 1.0f;
    float highlight = context->style->start_orb == 2 ? 1.0f : 0.78f;
    for (int i = 0; i < 3; ++i)
        color[i] = white ? highlight : context->style->bands[band][i];
    color[3] = 1.0f;
}

static void paint_badge_ink(const paint_context_t *context, const float uv[2],
                             float color[4])
{
    static const int offset[5][2] = {{0,0},{-2,0},{2,0},{0,-2},{0,2}};
    float alpha = 0.0f;
    for (int tap = 0; tap < 5; ++tap) {
        float texel[4];
        paint_atlas(context, uv[0] + (float)offset[tap][0] /
                    (float)context->model->atlas.width,
                    uv[1] + (float)offset[tap][1] /
                    (float)context->model->atlas.height, texel);
        alpha = fmaxf(alpha, texel[3]);
    }
    color[0] = color[1] = color[2] = 1.0f;
    color[3] = alpha;
}

static int paint_shade(const paint_context_t *context,
                       const rmgui_mesh_material_t *material,
                       const paint_triangle_t *triangle, const float weight[3],
                       int badge_ink, float normal[3], float color[4])
{
    for (int i = 0; i < 3; ++i) {
        normal[i] = triangle->vertex[0].normal[i] * weight[0] +
                    triangle->vertex[1].normal[i] * weight[1] +
                    triangle->vertex[2].normal[i] * weight[2];
    }
    if (!paint_normalize(normal))
        return 0;
    if (triangle->back) {
        for (int i = 0; i < 3; ++i)
            normal[i] = -normal[i];
    }
    if (context->style->start_orb) {
        paint_orb(context, normal, color);
        return 1;
    }
    float texture[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    if (material->textured) {
        float uv[2];
        for (int i = 0; i < 2; ++i) {
            uv[i] = triangle->vertex[0].uv[i] * weight[0] +
                    triangle->vertex[1].uv[i] * weight[1] +
                    triangle->vertex[2].uv[i] * weight[2];
        }
        if (!paint_finite(uv, 2))
            return 0;
        if (badge_ink) {
            paint_badge_ink(context, uv, color);
            return 1;
        }
        paint_atlas(context, uv[0], uv[1], texture);
    }
    float illumination = paint_dot(normal, context->light);
    int band = illumination < context->style->threshold[0] ? 0 :
               (illumination < context->style->threshold[1] ? 1 : 2);
    float facing = fabsf(paint_dot(normal, context->forward));
    int rim = context->style->rim_threshold > 0.0f &&
              1.0f - facing >= context->style->rim_threshold;
    for (int i = 0; i < 3; ++i) {
        float linear = material->color[i] * texture[i];
        linear = paint_clamp(linear * context->style->bands[band][i]);
        if (rim)
            linear = paint_clamp(linear + context->style->rim_tint[i]);
        color[i] = linear;
    }
    color[3] = material->blend ? material->color[3] * texture[3] : 1.0f;
    return 1;
}

static void paint_over(float destination[4], const float source[4])
{
    float inverse = 1.0f - source[3];
    for (int i = 0; i < 3; ++i)
        destination[i] = source[i] * source[3] + destination[i] * inverse;
    destination[3] = source[3] + destination[3] * inverse;
}

static int paint_raster_triangle(paint_context_t *context,
                                  const paint_draw_t *draw,
                                  const paint_triangle_t *triangle)
{
    const rmgui_mesh_material_t *material = paint_material(context, draw->primitive);
    const char *node_name = context->model->nodes[draw->node].name;
    int badge_ink = material->textured && material->blend &&
        (strcmp(node_name, "BadgeDigitOnes") == 0 ||
         strcmp(node_name, "BadgeDigitTens") == 0);
    int material_id = context->model->primitives[draw->primitive].material;
    if (material_id < 0)
        material_id = RMGUI_MESH_MAX_MATERIALS;
    const paint_vertex_t *v = triangle->vertex;
    int inclusive[3] = {paint_top_left(&v[1], &v[2]),
                        paint_top_left(&v[2], &v[0]),
                        paint_top_left(&v[0], &v[1])};
    for (int y = triangle->y0; y <= triangle->y1; ++y) {
        for (int x = triangle->x0; x <= triangle->x1; ++x) {
            float px = (float)x + 0.5f;
            float py = (float)y + 0.5f;
            float weight[3] = {paint_edge(&v[1], &v[2], px, py),
                               paint_edge(&v[2], &v[0], px, py),
                               paint_edge(&v[0], &v[1], px, py)};
            int inside = 1;
            for (int i = 0; i < 3; ++i) {
                if (weight[i] < 0.0f || (weight[i] == 0.0f && !inclusive[i]))
                    inside = 0;
                weight[i] *= triangle->inverse_area;
            }
            if (!inside)
                continue;
            float depth = v[0].depth * weight[0] + v[1].depth * weight[1] +
                          v[2].depth * weight[2];
            if (!isfinite(depth) || depth <= 0.0f)
                return 0;
            paint_sample_t *sample = &context->samples[
                (size_t)y * (size_t)context->width + (size_t)x];
            if (depth >= sample->opaque_depth)
                continue;
            float normal[3], color[4];
            if (!paint_shade(context, material, triangle, weight, badge_ink,
                             normal, color))
                return 0;
            if (color[3] <= 0.0f)
                continue;
            if (material->blend) {
                paint_over(sample->rgba, color);
            } else {
                memcpy(sample->rgba, color, sizeof sample->rgba);
                sample->opaque_depth = depth;
            }
            if (depth < sample->depth) {
                sample->depth = depth;
                memcpy(sample->normal, normal, sizeof sample->normal);
                memcpy(sample->slope, triangle->slope, sizeof sample->slope);
                sample->material = material_id;
            }
        }
    }
    return 1;
}

static int paint_draw(paint_context_t *context, const paint_draw_t *draw)
{
    const rmgui_mesh_primitive_t *primitive =
        &context->model->primitives[draw->primitive];
    for (uint32_t i = 0; i < primitive->index_count; i += 3) {
        paint_triangle_t triangle;
        int result = paint_triangle_setup(context, draw,
                                          primitive->first_index + i, &triangle);
        if (result < 0)
            return 0;
        if (result > 0 && !paint_raster_triangle(context, draw, &triangle))
            return 0;
    }
    return 1;
}

static int paint_render(paint_context_t *context)
{
    size_t count = (size_t)context->width * (size_t)context->height;
    memset(context->samples, 0, count * sizeof *context->samples);
    for (size_t i = 0; i < count; ++i) {
        context->samples[i].depth = INFINITY;
        context->samples[i].opaque_depth = INFINITY;
        context->samples[i].material = PAINT_NO_SURFACE;
    }
    for (int i = 0; i < context->draw_count; ++i) {
        if (!paint_material(context, context->draws[i].primitive)->blend &&
            !paint_draw(context, &context->draws[i]))
            return 0;
    }
    /* Insertion sort preserves node/primitive order at equal centroid depth. */
    for (int i = 1; i < context->draw_count; ++i) {
        paint_draw_t draw = context->draws[i];
        int j = i;
        while (j > 0 && context->draws[j - 1].depth < draw.depth) {
            context->draws[j] = context->draws[j - 1];
            --j;
        }
        context->draws[j] = draw;
    }
    for (int i = 0; i < context->draw_count; ++i) {
        if (paint_material(context, context->draws[i].primitive)->blend &&
            !paint_draw(context, &context->draws[i]))
            return 0;
    }
    return 1;
}

static int paint_depth_edge(const paint_context_t *context,
                             const paint_sample_t *a, const paint_sample_t *b,
                             int dx, int dy)
{
    float difference = b->depth - a->depth;
    float predicted_a = a->slope[0] * (float)dx + a->slope[1] * (float)dy;
    float predicted_b = b->slope[0] * (float)dx + b->slope[1] * (float)dy;
    float residual = fminf(fabsf(difference - predicted_a),
                          fabsf(difference - predicted_b));
    float tolerance = fmaxf(context->camera->scale * 0.002f,
                            1.5f / context->projection);
    return residual > tolerance;
}

static void paint_mark_edge(paint_context_t *context, paint_sample_t *a,
                             paint_sample_t *b, int dx, int dy)
{
    if (a->material < 0 || b->material < 0)
        return;
    int material_a = a->material & ~PAINT_EDGE;
    int material_b = b->material & ~PAINT_EDGE;
    if (material_a != material_b) {
        const rmgui_mesh_model_t *model = context->model;
        int decal_a = material_a < (int)model->material_count &&
            model->materials[material_a].textured && model->materials[material_a].blend;
        int decal_b = material_b < (int)model->material_count &&
            model->materials[material_b].textured && model->materials[material_b].blend;
        if (decal_a || decal_b)
            return;
    }
    int depth_edge = paint_depth_edge(context, a, b, dx, dy);
    int crease = paint_dot(a->normal, b->normal) < 0.5f;
    if (material_a == material_b && !depth_edge && !crease)
        return;
    paint_sample_t *near = depth_edge && b->depth < a->depth ? b : a;
    near->material |= PAINT_EDGE;
}

static void paint_mark_edges(paint_context_t *context)
{
    for (int y = 0; y < context->height; ++y) {
        for (int x = 0; x < context->width; ++x) {
            size_t index = (size_t)y * (size_t)context->width + (size_t)x;
            if (x + 1 < context->width)
                paint_mark_edge(context, &context->samples[index],
                                 &context->samples[index + 1], 1, 0);
            if (y + 1 < context->height)
                paint_mark_edge(context, &context->samples[index],
                                 &context->samples[index + (size_t)context->width],
                                 0, 1);
        }
    }
}

static int paint_seed(const paint_sample_t *sample, int interior)
{
    return interior ? sample->material >= PAINT_EDGE : sample->material >= 0;
}

static void paint_nearest_rows(paint_context_t *context, int interior)
{
    for (int y = 0; y < context->height; ++y) {
        size_t row = (size_t)y * (size_t)context->width;
        uint16_t previous = PAINT_NO_SEED;
        for (int x = 0; x < context->width; ++x) {
            if (paint_seed(&context->samples[row + (size_t)x], interior))
                previous = (uint16_t)x;
            context->nearest_x[row + (size_t)x] = previous;
        }
        previous = PAINT_NO_SEED;
        for (int x = context->width - 1; x >= 0; --x) {
            if (paint_seed(&context->samples[row + (size_t)x], interior))
                previous = (uint16_t)x;
            uint16_t *nearest = &context->nearest_x[row + (size_t)x];
            if (previous != PAINT_NO_SEED &&
                (*nearest == PAINT_NO_SEED ||
                 (int)previous - x < x - (int)*nearest))
                *nearest = previous;
        }
    }
}

static int64_t paint_floor_divide(int64_t numerator, int64_t denominator)
{
    int64_t quotient = numerator / denominator;
    if (numerator % denominator < 0)
        --quotient;
    return quotient;
}

static int paint_row_distance(const paint_context_t *context, int x, int y)
{
    uint16_t seed = context->nearest_x[(size_t)y * (size_t)context->width +
                                       (size_t)x];
    int dx = x - (int)seed;
    return dx * dx;
}

static int paint_envelope(const paint_context_t *context, int x,
                           int rows[PAINT_MAX_SAMPLES],
                           int starts[PAINT_MAX_SAMPLES])
{
    int count = 0;
    for (int y = 0; y < context->height; ++y) {
        if (context->nearest_x[(size_t)y * (size_t)context->width + (size_t)x] ==
            PAINT_NO_SEED)
            continue;
        int start = INT_MIN;
        int fy = paint_row_distance(context, x, y);
        while (count > 0) {
            int old = rows[count - 1];
            int fold = paint_row_distance(context, x, old);
            int64_t numerator = (int64_t)fy + (int64_t)y * y -
                                fold - (int64_t)old * old;
            int64_t crossing = paint_floor_divide(numerator, 2 * (y - old)) + 1;
            start = (int)crossing;
            if (start > starts[count - 1])
                break;
            --count;
        }
        if (count == 0)
            start = INT_MIN;
        rows[count] = y;
        starts[count] = start;
        ++count;
    }
    return count;
}

static int paint_same_surface(const paint_context_t *context,
                               const paint_sample_t *sample,
                               const paint_sample_t *seed, int dx, int dy)
{
    if (sample->material < 0 ||
        (sample->material & ~PAINT_EDGE) != (seed->material & ~PAINT_EDGE) ||
        paint_dot(sample->normal, seed->normal) < 0.9f)
        return 0;
    return !paint_depth_edge(context, seed, sample, dx, dy);
}

static void paint_outline_pass(paint_context_t *context, int interior,
                                int radius, const float color[4])
{
    int rows[PAINT_MAX_SAMPLES];
    int starts[PAINT_MAX_SAMPLES];
    paint_nearest_rows(context, interior);
    for (int x = 0; x < context->width; ++x) {
        int count = paint_envelope(context, x, rows, starts);
        if (count == 0)
            continue;
        int candidate = 0;
        for (int y = 0; y < context->height; ++y) {
            while (candidate + 1 < count && starts[candidate + 1] <= y)
                ++candidate;
            int seed_y = rows[candidate];
            int seed_x = context->nearest_x[
                (size_t)seed_y * (size_t)context->width + (size_t)x];
            int dx = x - seed_x;
            int dy = y - seed_y;
            if (dx * dx + dy * dy > radius * radius)
                continue;
            paint_sample_t *sample = &context->samples[
                (size_t)y * (size_t)context->width + (size_t)x];
            if (interior) {
                const paint_sample_t *seed = &context->samples[
                    (size_t)seed_y * (size_t)context->width + (size_t)seed_x];
                if (!paint_same_surface(context, sample, seed, dx, dy))
                    continue;
            } else if (sample->material >= 0) {
                continue;
            }
            paint_over(sample->rgba, color);
        }
    }
}

static void paint_outline(paint_context_t *context)
{
    if (context->style->outline_width == 0 || context->style->outline.a == 0)
        return;
    rmgui_color_t outline = context->style->outline;
    float color[4] = {paint_decode(outline.r), paint_decode(outline.g),
                      paint_decode(outline.b), (float)outline.a / 255.0f};
    paint_mark_edges(context);
    int width = context->style->outline_width * context->style->supersample;
    paint_outline_pass(context, 1, width - 1, color);
    paint_outline_pass(context, 0, width, color);
}

static uint8_t paint_byte(float value)
{
    return (uint8_t)floorf(paint_clamp(value) * 255.0f + 0.5f);
}

static uint8_t paint_encode(float linear)
{
    linear = paint_clamp(linear);
    float encoded = linear <= 0.0031308f ? 12.92f * linear :
                    1.055f * powf(linear, 1.0f / 2.4f) - 0.055f;
    return paint_byte(encoded);
}

static uint8_t paint_divide_255(unsigned value)
{
    unsigned biased = value + 128;
    return (uint8_t)((biased + (biased >> 8)) >> 8);
}

static int64_t paint_max64(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static int64_t paint_min64(int64_t a, int64_t b)
{
    return a < b ? a : b;
}

static void paint_present(const paint_context_t *context, rmgui_fb_t *fb,
                           rmgui_rect_t rect, rmgui_rect_t clip, int straight)
{
    if (clip.w <= 0 || clip.h <= 0)
        return;
    int64_t x0 = paint_max64(0, paint_max64(rect.x, clip.x));
    int64_t y0 = paint_max64(0, paint_max64(rect.y, clip.y));
    int64_t x1 = paint_min64(fb->width,
                            paint_min64((int64_t)rect.x + rect.w,
                                        (int64_t)clip.x + clip.w));
    int64_t y1 = paint_min64(fb->height,
                            paint_min64((int64_t)rect.y + rect.h,
                                        (int64_t)clip.y + clip.h));
    int supersample = context->style->supersample;
    float divisor = (float)(supersample * supersample);
    for (int64_t y = y0; y < y1; ++y) {
        for (int64_t x = x0; x < x1; ++x) {
            float sum[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            size_t sx = (size_t)(x - rect.x) * (size_t)supersample;
            size_t sy = (size_t)(y - rect.y) * (size_t)supersample;
            for (int dy = 0; dy < supersample; ++dy) {
                for (int dx = 0; dx < supersample; ++dx) {
                    const paint_sample_t *sample = &context->samples[
                        (sy + (size_t)dy) * (size_t)context->width + sx +
                        (size_t)dx];
                    for (int i = 0; i < 4; ++i)
                        sum[i] += sample->rgba[i];
                }
            }
            uint8_t *pixel = fb->pixels +
                ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            if (sum[3] <= 0.0f) {
                if (straight)
                    memset(pixel, 0, 4);
                continue;
            }
            uint8_t alpha = paint_byte(sum[3] / divisor);
            for (int i = 0; i < 3; ++i) {
                uint8_t channel = paint_encode(sum[i] / sum[3]);
                pixel[i] = straight ? channel :
                    paint_divide_255((unsigned)channel * alpha +
                                     (unsigned)pixel[i] * (255u - alpha));
            }
            pixel[3] = straight ? alpha :
                paint_divide_255(255u * alpha +
                                 (unsigned)pixel[3] * (255u - alpha));
        }
    }
}

static rmgui_mesh_result_t paint_storage_valid(
    rmgui_fb_t *fb, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size, size_t required)
{
    size_t fb_bytes, atlas_bytes;
    const rmgui_mesh_model_t *model = instance->model;
    if (!paint_fb_bytes(fb, &fb_bytes) ||
        !paint_fb_bytes(&model->atlas, &atlas_bytes))
        return RMGUI_MESH_ARGUMENT;
    if (scratch == NULL || scratch_size < required)
        return RMGUI_MESH_STORAGE;
    if ((uintptr_t)scratch % _Alignof(max_align_t) != 0 ||
        !paint_range(scratch, scratch_size))
        return RMGUI_MESH_ARGUMENT;
    if (paint_overlap(scratch, scratch_size, fb, sizeof *fb) ||
        paint_overlap(scratch, scratch_size, fb->pixels, fb_bytes) ||
        paint_overlap(scratch, scratch_size, model, sizeof *model) ||
        paint_overlap(scratch, scratch_size, instance, sizeof *instance) ||
        paint_overlap(scratch, scratch_size, camera, sizeof *camera) ||
        paint_overlap(scratch, scratch_size, style, sizeof *style) ||
        paint_overlap(scratch, scratch_size, model->atlas.pixels, atlas_bytes) ||
        paint_overlap(fb->pixels, fb_bytes, model, sizeof *model) ||
        paint_overlap(fb->pixels, fb_bytes, instance, sizeof *instance) ||
        paint_overlap(fb->pixels, fb_bytes, camera, sizeof *camera) ||
        paint_overlap(fb->pixels, fb_bytes, style, sizeof *style) ||
        paint_overlap(fb->pixels, fb_bytes, fb, sizeof *fb) ||
        paint_overlap(fb->pixels, fb_bytes, model->atlas.pixels, atlas_bytes))
        return RMGUI_MESH_ARGUMENT;
    return RMGUI_MESH_OK;
}

/* Render a complete validated pose without allocation. Refusal never writes fb;
 * scratch is temporary, aligned, disjoint storage and may change on refusal. */
static rmgui_mesh_result_t paint(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size, int straight)
{
    if (!paint_range(fb, sizeof *fb) ||
        (uintptr_t)fb % _Alignof(rmgui_fb_t) != 0 ||
        !paint_range(instance, sizeof *instance) ||
        (uintptr_t)instance % _Alignof(rmgui_mesh_instance_t) != 0 ||
        !paint_range(camera, sizeof *camera) ||
        (uintptr_t)camera % _Alignof(rmgui_mesh_camera_t) != 0 ||
        !paint_range(style, sizeof *style) ||
        (uintptr_t)style % _Alignof(rmgui_mesh_style_t) != 0)
        return RMGUI_MESH_ARGUMENT;
    if (!paint_range(instance->model, sizeof *instance->model) ||
        (uintptr_t)instance->model % _Alignof(rmgui_mesh_model_t) != 0 ||
        !paint_style_valid(style))
        return RMGUI_MESH_ARGUMENT;
    if (rect.w > RMGUI_MESH_MAX_DIMENSION || rect.h > RMGUI_MESH_MAX_DIMENSION)
        return RMGUI_MESH_LIMIT;
    size_t required = rmgui_mesh_scratch_size(rect.w, rect.h, style->supersample);
    if (required == 0)
        return RMGUI_MESH_ARGUMENT;
    rmgui_mesh_result_t result = paint_storage_valid(
        fb, instance, camera, style, scratch, scratch_size, required);
    if (result != RMGUI_MESH_OK)
        return result;
    paint_context_t context;
    memset(&context, 0, sizeof context);
    context.model = instance->model;
    context.instance = instance;
    context.camera = camera;
    context.style = style;
    context.width = rect.w * style->supersample;
    context.height = rect.h * style->supersample;
    context.samples = scratch;
    size_t count = (size_t)context.width * (size_t)context.height;
    context.nearest_x = (uint16_t *)((unsigned char *)scratch +
                                    count * sizeof(paint_sample_t));
    if (!paint_camera_setup(&context))
        return RMGUI_MESH_ARGUMENT;
    result = paint_model_valid(&context);
    if (result != RMGUI_MESH_OK)
        return result;
    if (!paint_collect_draws(&context))
        return RMGUI_MESH_INVALID;
    if (context.model->atlas.pixels != NULL) {
        for (int i = 0; i < 256; ++i)
            context.srgb[i] = paint_decode((uint8_t)i);
    }
    if (!paint_render(&context))
        return RMGUI_MESH_INVALID;
    paint_outline(&context);
    paint_present(&context, fb, rect, clip, straight);
    return RMGUI_MESH_OK;
}

rmgui_mesh_result_t rmgui_mesh_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size)
{
    return paint(fb, rect, clip, instance, camera, style, scratch, scratch_size, 0);
}

rmgui_mesh_result_t rmgui_mesh_paint_surface(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size)
{
    return paint(fb, rect, clip, instance, camera, style, scratch, scratch_size, 1);
}
