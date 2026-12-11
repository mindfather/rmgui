#include "mesh_paint.h"
#include "mesh_large_paint.h"
#include "mesh_render.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#define PAINT_NO_SURFACE (-1)
#define PAINT_NO_SEED (-1)

/* The nearest surface at a sample, read by the edge and outline passes.
 * Colour, the opaque depth the raster tests against and the edge flag are
 * planes of their own, so each pass streams only the bytes it uses. */
typedef struct {
    float depth;
    float normal[3], slope[2];
    int material;
} paint_surface_t;

typedef struct {
    int node, primitive;
    float depth;
} paint_draw_t;

typedef struct {
    float xy[2], depth;
} paint_position_t;

typedef struct {
    float xy[2], depth, normal[3], uv[2];
} paint_vertex_t;

typedef struct {
    paint_vertex_t vertex[3];
    float area, inverse_area, slope[2];
    int x0, y0, x1, y1, back;
} paint_triangle_t;

typedef struct {
    const rmgui_mesh_render_model_t *model;
    const rmgui_mesh_render_instance_t *instance;
    paint_position_t *projected;
    uint8_t *projected_valid;
    int projected_node;
    const rmgui_mesh_camera_t *camera;
    const rmgui_mesh_style_t *style;
    float (*color)[4];
    float *opaque_depth;
    paint_surface_t *surface;
    uint8_t *edge;
    int *nearest_x, *rows;
    int64_t *starts;
    int width, height, outlined;
    float outline[4];
    float forward[3], right[3], up[3], light[3], projection;
    float (*normal_matrix)[9];
    float srgb[256];
    paint_draw_t *draws;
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
    float x = fabsf(vector[0]), y = fabsf(vector[1]), z = fabsf(vector[2]);
    float maximum = x > y ? x : y;
    if (z > maximum)
        maximum = z;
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

/* Layout arithmetic is shared by queries and paint; scratch contains every
 * variable-sized table, not just the sample framebuffer. */
static void *paint_take(void *storage, size_t *offset, size_t count, size_t size)
{
    size_t align = _Alignof(max_align_t), padding = (align - *offset % align) % align;
    if (*offset > SIZE_MAX - padding || count > (SIZE_MAX - *offset - padding) / size) {
        *offset = SIZE_MAX;
        return NULL;
    }
    size_t start = *offset + padding;
    *offset = start + count * size;
    return storage ? (uint8_t *)storage + start : NULL;
}

static size_t paint_layout(const rmgui_mesh_render_model_t *model,
    int width, int height, int supersample, void *storage, paint_context_t *context)
{
    if (!model || width <= 0 || height <= 0 ||
        (supersample != 1 && supersample != 2 && supersample != 4) ||
        width > INT_MAX / supersample || height > INT_MAX / supersample)
        return 0;
    size_t sw = (size_t)width * (size_t)supersample;
    size_t sh = (size_t)height * (size_t)supersample;
    if (sh > SIZE_MAX / sw) return 0;
    size_t offset = 0, count = sw * sh;
    paint_context_t layout = {0};
    layout.color = paint_take(storage, &offset, count, sizeof *layout.color);
    layout.opaque_depth = paint_take(storage, &offset, count, sizeof *layout.opaque_depth);
    layout.surface = paint_take(storage, &offset, count, sizeof *layout.surface);
    layout.edge = paint_take(storage, &offset, count, sizeof *layout.edge);
    layout.nearest_x = paint_take(storage, &offset, count, sizeof *layout.nearest_x);
    layout.rows = paint_take(storage, &offset, sh, sizeof *layout.rows);
    layout.starts = paint_take(storage, &offset, sh, sizeof *layout.starts);
    layout.normal_matrix = paint_take(storage, &offset, model->node_count, sizeof *layout.normal_matrix);
    layout.draws = paint_take(storage, &offset, model->draw_count, sizeof *layout.draws);
    if (model->large) {
        layout.projected = paint_take(storage, &offset, model->vertex_count, sizeof *layout.projected);
        layout.projected_valid = paint_take(storage, &offset, model->vertex_count, sizeof *layout.projected_valid);
    }
    if (offset == SIZE_MAX) return 0;
    if (context) *context = layout;
    return offset;
}

size_t rmgui_mesh_scratch_size(const rmgui_mesh_model_t *model,
    int width, int height, int supersample)
{
    if (!model) return 0;
    rmgui_mesh_render_model_t view = rmgui_mesh_render_legacy(model);
    return paint_layout(&view, width, height, supersample, NULL, NULL);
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

static int paint_project_position(const paint_context_t *context, int node,
                                  uint32_t index, paint_position_t *out)
{
    const float *position = context->model->vertices[index].position;
    const float *world = context->instance->world[node];
    float relative[3];
    for (int i = 0; i < 3; ++i)
        relative[i] = world[i] * position[0] + world[4 + i] * position[1] +
                      world[8 + i] * position[2] + world[12 + i] -
                      context->camera->position[i];
    if (!paint_finite(relative, 3))
        return 0;
    out->depth = paint_dot(relative, context->forward);
    out->xy[0] = (float)context->width * 0.5f +
                 paint_dot(relative, context->right) * context->projection;
    out->xy[1] = (float)context->height * 0.5f -
                 paint_dot(relative, context->up) * context->projection;
    return isfinite(out->depth) && out->depth > 0.0f && paint_finite(out->xy, 2);
}

static int paint_attributes(const paint_context_t *context, int node, int primitive,
                             uint32_t index, paint_vertex_t *out)
{
    const rmgui_mesh_vertex_t *vertex = &context->model->vertices[index];
    const float *normal = context->normal_matrix[node];
    for (int i = 0; i < 3; ++i)
        out->normal[i] = normal[i] * vertex->normal[0] +
                         normal[3 + i] * vertex->normal[1] +
                         normal[6 + i] * vertex->normal[2];
    if (!paint_finite(out->normal, 3) ||
        (out->normal[0] == 0.0f && out->normal[1] == 0.0f && out->normal[2] == 0.0f))
        return 0;
    for (int axis = 0; axis < 2; ++axis)
        out->uv[axis] = vertex->uv[axis] + context->instance->uv_offset[primitive][axis];
    return 1;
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
    if (!paint_finite(relative, 3) || !paint_finite(out->normal, 3) ||
        (out->normal[0] == 0.0f && out->normal[1] == 0.0f && out->normal[2] == 0.0f))
        return 0;
    out->depth = paint_dot(relative, context->forward);
    out->xy[0] = (float)context->width * 0.5f +
                 paint_dot(relative, context->right) * context->projection;
    out->xy[1] = (float)context->height * 0.5f -
                 paint_dot(relative, context->up) * context->projection;
    memcpy(out->uv, context->instance->uv ? context->instance->uv[index] :
           vertex->uv, sizeof out->uv);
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
    const rmgui_mesh_render_model_t *model = context->model;
    if (model->node_count > INT_MAX || model->mesh_count > INT_MAX ||
        model->primitive_count > INT_MAX || model->material_count > INT_MAX ||
        model->draw_count > INT_MAX ||
        (!model->large && model->vertex_count > (uint32_t)UINT16_MAX + 1u))
        return RMGUI_MESH_LIMIT;
    if ((model->node_count && (!model->nodes || !context->instance->world || !context->instance->visible)) ||
        (model->primitive_count && !model->primitives) ||
        (model->material_count && !model->materials) ||
        (model->vertex_count && !model->vertices) ||
        (model->index_count && !(model->large ? (const void *)model->indices32 :
                                             (const void *)model->indices16)))
        return RMGUI_MESH_INVALID;
    if (model->large) {
        for (uint32_t p = 0; p < model->primitive_count; ++p) {
            const float *offset = context->instance->uv_offset[p];
            if (!paint_finite(offset, 2))
                return RMGUI_MESH_INVALID;
            if (offset[0] == 0.0f && offset[1] == 0.0f)
                continue;
            const rmgui_mesh_primitive_t *primitive = &model->primitives[p];
            for (uint32_t j = 0; j < primitive->vertex_count; ++j)
                for (int axis = 0; axis < 2; ++axis)
                    if (!isfinite(model->vertices[primitive->first_vertex + j].uv[axis] +
                                  offset[axis]))
                        return RMGUI_MESH_INVALID;
        }
        for (uint32_t node = 0; node < model->node_count; ++node)
            if (!paint_normal_matrix(context->instance->world[node],
                                     context->normal_matrix[node]))
                return RMGUI_MESH_INVALID;
        return RMGUI_MESH_OK;
    }
    for (uint32_t i = 0; i < model->vertex_count; ++i) {
        const rmgui_mesh_vertex_t *vertex = &model->vertices[i];
        if (!paint_finite(vertex->position, 3) ||
            !paint_finite(vertex->normal, 3) ||
            (vertex->normal[0] == 0.0f && vertex->normal[1] == 0.0f && vertex->normal[2] == 0.0f) ||
            !paint_finite(vertex->uv, 2) ||
            (context->instance->uv && !paint_finite(context->instance->uv[i], 2)))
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
            model->atlas.height <= 0 || model->atlas.pixels == NULL))
            return RMGUI_MESH_INVALID;
    }
    uint64_t triangles = 0;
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
            uint32_t index = rmgui_mesh_render_index(model, primitive->first_index + j);
            if (index < primitive->first_vertex ||
                index - primitive->first_vertex >= primitive->vertex_count)
                return RMGUI_MESH_INVALID;
        }
    }
    if (triangles != model->triangle_count)
        return RMGUI_MESH_INVALID;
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

static int paint_prepare_node(paint_context_t *context, int node)
{
    if (!context->projected || context->projected_node == node ||
        context->model->nodes[node].mesh < 0)
        return 1;
    const rmgui_mesh_render_model_t *model = context->model;
    memset(context->projected_valid, 0, model->vertex_count);
    for (uint32_t p = 0; p < model->primitive_count; ++p) {
        const rmgui_mesh_primitive_t *primitive = &model->primitives[p];
        if (primitive->mesh != model->nodes[node].mesh)
            continue;
        for (uint32_t j = 0; j < primitive->index_count; ++j) {
            uint32_t index = rmgui_mesh_render_index(model, primitive->first_index + j);
            if (!context->projected_valid[index]) {
                if (!paint_project_position(context, node, index, &context->projected[index]))
                    return 0;
                context->projected_valid[index] = 1;
            }
        }
    }
    context->projected_node = node;
    return 1;
}

static int paint_collect_draws(paint_context_t *context)
{
    const rmgui_mesh_render_model_t *model = context->model;
    context->draw_count = 0;
    for (uint32_t node = 0; node < model->node_count; ++node) {
        if (!paint_prepare_node(context, (int)node))
            return 0;
        int visible = paint_node_visible(context, (int)node);
        for (uint32_t p = 0; p < model->primitive_count; ++p) {
            const rmgui_mesh_primitive_t *primitive = &model->primitives[p];
            if (primitive->mesh != model->nodes[node].mesh)
                continue;
            float depth = 0.0f;
            int needs_mean = !model->large || paint_material(context, (int)p)->blend;
            for (uint32_t v = 0; needs_mean && v < primitive->index_count; ++v) {
                paint_vertex_t vertex;
                uint32_t index = rmgui_mesh_render_index(model, primitive->first_index + v);
                if (context->projected) {
                    vertex.depth = context->projected[index].depth;
                } else if (!paint_project(context, (int)node, index, &vertex)) {
                    return 0;
                }
                depth += vertex.depth / (float)primitive->index_count;
            }
            if (!isfinite(depth))
                return 0;
            if (!visible || primitive->index_count == 0)
                continue;
            if ((uint32_t)context->draw_count >= model->draw_count) return 0;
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

static int paint_top_left(const paint_vertex_t *a, const paint_vertex_t *b)
{
    float dy = b->xy[1] - a->xy[1];
    return dy < 0.0f || (dy == 0.0f && b->xy[0] > a->xy[0]);
}

/* Triangles narrower than this scan their whole bounds per row. */
#define PAINT_SPAN_MIN_WIDTH 8

typedef struct {
    float ax, ay, ex, ey;
    double inverse_ey, reach;
} paint_span_edge_t;

typedef struct {
    paint_span_edge_t edge[3];
} paint_span_t;

/* Return whether rows of the triangle are worth narrowing; if so, fill span. */
static int paint_span_setup(const paint_triangle_t *triangle, paint_span_t *span)
{
    if (triangle->x1 - triangle->x0 < PAINT_SPAN_MIN_WIDTH)
        return 0;
    const paint_vertex_t *v = triangle->vertex;
    for (int i = 0; i < 3; ++i) {
        const paint_vertex_t *a = &v[(i + 1) % 3], *b = &v[(i + 2) % 3];
        paint_span_edge_t *edge = &span->edge[i];
        edge->ax = a->xy[0];
        edge->ay = a->xy[1];
        edge->ex = b->xy[0] - a->xy[0];
        edge->ey = b->xy[1] - a->xy[1];
        edge->inverse_ey = edge->ey == 0.0f ? 0.0 : 1.0 / edge->ey;
        double reach0 = fabs((double)triangle->x0 + 0.5 - edge->ax);
        double reach1 = fabs((double)triangle->x1 + 0.5 - edge->ax);
        edge->reach = fabs((double)edge->ey) * (reach0 > reach1 ? reach0 : reach1);
    }
    return 1;
}

/* Narrow [*left, *right] on row y to the samples that can pass every edge
 * test. Each crossing is widened by a bound on the rounding error of
 * paint_edge, so the per-sample tests remain the only coverage rule. */
static int paint_row_span(const paint_span_t *span, int y, int *left, int *right)
{
    double lo = *left, hi = *right;
    float py = (float)y + 0.5f;
    for (int i = 0; i < 3; ++i) {
        const paint_span_edge_t *edge = &span->edge[i];
        double rise = (double)edge->ex * (double)(py - edge->ay);
        double bound = rise + (fabs(rise) + edge->reach) * 0x1p-20 + 0x1p-140;
        if (edge->ey == 0.0f) {
            if (bound < 0.0)
                return 0;
            continue;
        }
        double cross = edge->ax + bound * edge->inverse_ey - 0.5;
        if (edge->ey > 0.0f) {
            if (cross + 1.0 < hi)
                hi = floor(cross) + 1.0;
        } else if (cross - 1.0 > lo) {
            lo = ceil(cross) - 1.0;
        }
    }
    if (lo > hi)
        return 0;
    *left = (int)lo;
    *right = (int)hi;
    return 1;
}

static int paint_triangle_has_sample(const paint_triangle_t *triangle)
{
    const paint_vertex_t *v = triangle->vertex;
    int inclusive[3] = {paint_top_left(&v[1], &v[2]),
                        paint_top_left(&v[2], &v[0]),
                        paint_top_left(&v[0], &v[1])};
    paint_span_t span;
    int narrowed = paint_span_setup(triangle, &span);
    for (int y = triangle->y0; y <= triangle->y1; ++y) {
        int left = triangle->x0, right = triangle->x1;
        if (narrowed && !paint_row_span(&span, y, &left, &right))
            continue;
        for (int x = left; x <= right; ++x) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f;
            float edge[3] = {paint_edge(&v[1], &v[2], px, py),
                             paint_edge(&v[2], &v[0], px, py),
                             paint_edge(&v[0], &v[1], px, py)};
            if ((edge[0] > 0.0f || (edge[0] == 0.0f && inclusive[0])) &&
                (edge[1] > 0.0f || (edge[1] == 0.0f && inclusive[1])) &&
                (edge[2] > 0.0f || (edge[2] == 0.0f && inclusive[2])))
                return 1;
        }
    }
    return 0;
}

static int paint_finite_bounds(const paint_context_t *context,
                                paint_triangle_t *triangle)
{
    const paint_vertex_t *v = triangle->vertex;
    float xmin = v[0].xy[0], xmax = xmin;
    float ymin = v[0].xy[1], ymax = ymin;
    for (int i = 1; i < 3; ++i) {
        if (v[i].xy[0] < xmin) xmin = v[i].xy[0];
        if (v[i].xy[0] > xmax) xmax = v[i].xy[0];
        if (v[i].xy[1] < ymin) ymin = v[i].xy[1];
        if (v[i].xy[1] > ymax) ymax = v[i].xy[1];
    }
    if (xmax < 0.5f || ymax < 0.5f || xmin > (float)context->width - 0.5f ||
        ymin > (float)context->height - 0.5f)
        return 0;
    double x0 = xmin - 0.5f, y0 = ymin - 0.5f;
    double x1 = xmax - 0.5f, y1 = ymax - 0.5f;
    if (x0 < 0.0f) x0 = 0.0f;
    if (y0 < 0.0f) y0 = 0.0f;
    if (x1 > (double)context->width - 1) x1 = (double)context->width - 1;
    if (y1 > (double)context->height - 1) y1 = (double)context->height - 1;
    if (x0 > (double)context->width - 1 || y0 > (double)context->height - 1) return 0;
    triangle->x0 = (int)x0 + ((float)(int)x0 < x0);
    triangle->y0 = (int)y0 + ((float)(int)y0 < y0);
    triangle->x1 = (int)x1;
    triangle->y1 = (int)y1;
    return triangle->x0 <= triangle->x1 && triangle->y0 <= triangle->y1;
}

static int paint_triangle_setup(const paint_context_t *context,
                                const paint_draw_t *draw, uint32_t first,
                                paint_triangle_t *triangle)
{
    uint32_t indices[3];
    for (int i = 0; i < 3; ++i) {
        uint32_t index = rmgui_mesh_render_index(context->model, first + (uint32_t)i);
        indices[i] = index;
        if (context->projected) {
            memcpy(triangle->vertex[i].xy, context->projected[index].xy, sizeof(float) * 2);
            triangle->vertex[i].depth = context->projected[index].depth;
        } else if (!paint_project(context, draw->node, index, &triangle->vertex[i])) {
            return -1;
        }
    }
    paint_vertex_t *v = triangle->vertex;
    if (!paint_finite_bounds(context, triangle)) return 0;
    float area = paint_edge(&v[0], &v[1], v[2].xy[0], v[2].xy[1]);
    if (!isfinite(area))
        return -1;
    if (area == 0.0f)
        return 0;
    triangle->back = area > 0.0f;
    if (triangle->back && !paint_material(context, draw->primitive)->double_sided)
        return 0;
    if (area < 0.0f) {
        if (context->projected) {
            float x = v[1].xy[0], y = v[1].xy[1], depth = v[1].depth;
            memcpy(v[1].xy, v[2].xy, sizeof v[1].xy);
            v[1].depth = v[2].depth;
            v[2].xy[0] = x; v[2].xy[1] = y; v[2].depth = depth;
            uint32_t index = indices[1];
            indices[1] = indices[2]; indices[2] = index;
        } else {
            paint_vertex_t temporary = v[1];
            v[1] = v[2];
            v[2] = temporary;
        }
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
    if (context->projected) {
        if (!paint_triangle_has_sample(triangle))
            return 0;
        for (int i = 0; i < 3; ++i)
            if (!paint_attributes(context, draw->node, draw->primitive, indices[i], &v[i]))
                return -1;
    }
    return 1;
}


static int paint_texel_index(int64_t index, int size, int repeat)
{
    if (repeat) {
        index %= size;
        return (int)(index < 0 ? index + size : index);
    }
    return index < 0 ? 0 : (index >= size ? size - 1 : (int)index);
}

static void paint_texel(const paint_context_t *context, int64_t x, int64_t y, float rgba[4])
{
    const rmgui_mesh_render_model_t *model = context->model;
    const rmgui_fb_t *atlas = &model->atlas;
    x = paint_texel_index(x, atlas->width, model->atlas_repeat_u);
    y = paint_texel_index(y, atlas->height, model->atlas_repeat_v);
    const uint8_t *pixel = atlas->pixels +
        ((size_t)y * (size_t)atlas->width + (size_t)x) * 4;
    for (int i = 0; i < 3; ++i)
        rgba[i] = context->srgb[pixel[i]];
    rgba[3] = (float)pixel[3] / 255.0f;
}

static void paint_atlas(const paint_context_t *context, float u, float v,
                         float rgba[4])
{
    const rmgui_mesh_render_model_t *model = context->model;
    u = model->atlas_repeat_u ? u - floorf(u) : paint_clamp(u);
    v = model->atlas_repeat_v ? v - floorf(v) : paint_clamp(v);
    float x = u * (float)model->atlas.width;
    float y = v * (float)model->atlas.height;
    if (!model->atlas_linear) {
        paint_texel(context, (int64_t)x, (int64_t)y, rgba);
        return;
    }
    x -= 0.5f;
    y -= 0.5f;
    int64_t x0 = (int64_t)floorf(x), y0 = (int64_t)floorf(y);
    float fx = x - (float)x0, fy = y - (float)y0;
    float taps[4][4];
    paint_texel(context, x0, y0, taps[0]);
    paint_texel(context, x0 + 1, y0, taps[1]);
    paint_texel(context, x0, y0 + 1, taps[2]);
    paint_texel(context, x0 + 1, y0 + 1, taps[3]);
    for (int i = 0; i < 4; ++i) {
        float top = taps[0][i] * (1.0f - fx) + taps[1][i] * fx;
        float bottom = taps[2][i] * (1.0f - fx) + taps[3][i] * fx;
        rgba[i] = top * (1.0f - fy) + bottom * fy;
    }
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
        material_id = (int)context->model->material_count;
    const paint_vertex_t *v = triangle->vertex;
    int inclusive[3] = {paint_top_left(&v[1], &v[2]),
                        paint_top_left(&v[2], &v[0]),
                        paint_top_left(&v[0], &v[1])};
    paint_span_t span;
    int narrowed = paint_span_setup(triangle, &span);
    for (int y = triangle->y0; y <= triangle->y1; ++y) {
        int left = triangle->x0, right = triangle->x1;
        if (narrowed && !paint_row_span(&span, y, &left, &right))
            continue;
        for (int x = left; x <= right; ++x) {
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
            size_t index = (size_t)y * (size_t)context->width + (size_t)x;
            if (depth >= context->opaque_depth[index])
                continue;
            float normal[3], color[4];
            if (!paint_shade(context, material, triangle, weight, badge_ink,
                             normal, color))
                return 0;
            if (color[3] <= 0.0f)
                continue;
            if (material->blend) {
                paint_over(context->color[index], color);
            } else {
                memcpy(context->color[index], color, sizeof color);
                context->opaque_depth[index] = depth;
            }
            if (!context->outlined)
                continue;
            paint_surface_t *surface = &context->surface[index];
            if (depth < surface->depth) {
                surface->depth = depth;
                memcpy(surface->normal, normal, sizeof surface->normal);
                memcpy(surface->slope, triangle->slope, sizeof surface->slope);
                surface->material = material_id;
            }
        }
    }
    return 1;
}

static int paint_draw(paint_context_t *context, const paint_draw_t *draw)
{
    if (!paint_prepare_node(context, draw->node))
        return 0;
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
    const paint_surface_t empty = {INFINITY, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f},
                                   PAINT_NO_SURFACE};
    float *opaque_depth = context->opaque_depth;
    paint_surface_t *surface = context->surface;
    memset(context->color, 0, count * sizeof *context->color);
    for (size_t i = 0; i < count; ++i)
        opaque_depth[i] = INFINITY;
    if (context->outlined) {
        for (size_t i = 0; i < count; ++i)
            surface[i] = empty;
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
                             const paint_surface_t *a, const paint_surface_t *b,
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

static void paint_mark_edge(const paint_context_t *context,
                             const paint_surface_t *surface, uint8_t *edge,
                             size_t ia, size_t ib, int dx, int dy)
{
    const paint_surface_t *a = &surface[ia], *b = &surface[ib];
    if (a->material < 0 || b->material < 0)
        return;
    int material_a = a->material;
    int material_b = b->material;
    if (material_a != material_b) {
        const rmgui_mesh_render_model_t *model = context->model;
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
    edge[depth_edge && b->depth < a->depth ? ib : ia] = 1;
}

static void paint_mark_edges(paint_context_t *context)
{
    const paint_surface_t *surface = context->surface;
    uint8_t *edge = context->edge;
    size_t width = (size_t)context->width, height = (size_t)context->height;
    for (size_t y = 0; y < height; ++y) {
        for (size_t x = 0; x < width; ++x) {
            size_t index = y * width + x;
            if (x + 1 < width)
                paint_mark_edge(context, surface, edge, index, index + 1, 1, 0);
            if (y + 1 < height)
                paint_mark_edge(context, surface, edge, index, index + width, 0, 1);
        }
    }
}

static int paint_seed(const paint_context_t *context, size_t index, int interior)
{
    return interior ? context->edge[index] : context->surface[index].material >= 0;
}

static void paint_nearest_rows(paint_context_t *context, int interior)
{
    for (int y = 0; y < context->height; ++y) {
        size_t row = (size_t)y * (size_t)context->width;
        int previous = PAINT_NO_SEED;
        for (int x = 0; x < context->width; ++x) {
            if (paint_seed(context, row + (size_t)x, interior))
                previous = x;
            context->nearest_x[row + (size_t)x] = previous;
        }
        previous = PAINT_NO_SEED;
        for (int x = context->width - 1; x >= 0; --x) {
            if (paint_seed(context, row + (size_t)x, interior))
                previous = x;
            int *nearest = &context->nearest_x[row + (size_t)x];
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

static int64_t paint_row_distance(const paint_context_t *context, int x, int y)
{
    int seed = context->nearest_x[(size_t)y * (size_t)context->width + (size_t)x];
    int64_t dx = (int64_t)x - seed;
    return dx * dx;
}

static int paint_envelope(const paint_context_t *context, int x,
                           int *rows, int64_t *starts)
{
    int count = 0;
    for (int y = 0; y < context->height; ++y) {
        if (context->nearest_x[(size_t)y * (size_t)context->width + (size_t)x] ==
            PAINT_NO_SEED)
            continue;
        int64_t start = INT64_MIN;
        int64_t fy = paint_row_distance(context, x, y);
        while (count > 0) {
            int old = rows[count - 1];
            int64_t fold = paint_row_distance(context, x, old);
            int64_t numerator = (int64_t)fy + (int64_t)y * y -
                                fold - (int64_t)old * old;
            int64_t crossing = paint_floor_divide(numerator, 2 * ((int64_t)y - old)) + 1;
            start = crossing;
            if (start > starts[count - 1])
                break;
            --count;
        }
        if (count == 0)
            start = INT64_MIN;
        rows[count] = y;
        starts[count] = start;
        ++count;
    }
    return count;
}

static int paint_same_surface(const paint_context_t *context,
                               const paint_surface_t *sample,
                               const paint_surface_t *seed, int dx, int dy)
{
    if (sample->material < 0 ||
        sample->material != seed->material ||
        paint_dot(sample->normal, seed->normal) < 0.9f)
        return 0;
    return !paint_depth_edge(context, seed, sample, dx, dy);
}

static void paint_outline_pass(paint_context_t *context, int interior,
                                int radius, const float color[4])
{
    int *rows = context->rows;
    int64_t *starts = context->starts;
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
            if ((int64_t)dx * dx + (int64_t)dy * dy > radius * radius)
                continue;
            size_t index = (size_t)y * (size_t)context->width + (size_t)x;
            const paint_surface_t *sample = &context->surface[index];
            if (interior) {
                const paint_surface_t *seed = &context->surface[
                    (size_t)seed_y * (size_t)context->width + (size_t)seed_x];
                if (!paint_same_surface(context, sample, seed, dx, dy))
                    continue;
            } else if (sample->material >= 0) {
                continue;
            }
            paint_over(context->color[index], color);
        }
    }
}

static int paint_outline_color(const paint_context_t *context, float color[4])
{
    rmgui_color_t outline = context->style->outline;
    outline.a = rmgui_mesh_render_outline_alpha(outline.a,
        context->width / context->style->supersample,
        context->height / context->style->supersample);
    if (context->style->outline_width == 0 || outline.a == 0)
        return 0;
    color[0] = paint_decode(outline.r);
    color[1] = paint_decode(outline.g);
    color[2] = paint_decode(outline.b);
    color[3] = (float)outline.a / 255.0f;
    return 1;
}

static void paint_outline(paint_context_t *context)
{
    if (!context->outlined)
        return;
    int width = context->style->outline_width * context->style->supersample;
    if (context->width >= 48 * context->style->supersample &&
        context->height >= 48 * context->style->supersample) {
        memset(context->edge, 0,
               (size_t)context->width * (size_t)context->height * sizeof *context->edge);
        paint_mark_edges(context);
        paint_outline_pass(context, 1, width - 1, context->outline);
    }
    paint_outline_pass(context, 0, width, context->outline);
}

static uint8_t paint_byte(float value)
{
    return (uint8_t)floorf(paint_clamp(value) * 255.0f + 0.5f);
}

/* Least linear value that encodes to each sRGB byte from 1 to 255. */
static const float paint_encode_floor[255] = {
    0x1.3e4566p-13f, 0x1.dd681cp-12f, 0x1.8dd6c2p-11f, 0x1.167cbap-10f,
    0x1.660e16p-10f, 0x1.b59f6ep-10f, 0x1.029864p-9f, 0x1.2a6112p-9f,
    0x1.5229bep-9f, 0x1.79f26cp-9f, 0x1.a1e5a2p-9f, 0x1.cbf734p-9f,
    0x1.f86808p-9f, 0x1.13a0cp-8f, 0x1.2c4666p-8f, 0x1.46297cp-8f,
    0x1.614e62p-8f, 0x1.7db96cp-8f, 0x1.9b6ed8p-8f, 0x1.ba72ccp-8f,
    0x1.dac95cp-8f, 0x1.fc7688p-8f, 0x1.0fbf2p-7f, 0x1.21f232p-7f,
    0x1.34d664p-7f, 0x1.486d8ep-7f, 0x1.5cb98ep-7f, 0x1.71bc32p-7f,
    0x1.877746p-7f, 0x1.9dec8cp-7f, 0x1.b51dc4p-7f, 0x1.cd0ca8p-7f,
    0x1.e5bae6p-7f, 0x1.ff2a24p-7f, 0x1.0cae06p-6f, 0x1.1a292p-6f,
    0x1.28072cp-6f, 0x1.3648f8p-6f, 0x1.44ef5p-6f, 0x1.53faf2p-6f,
    0x1.636ca8p-6f, 0x1.734532p-6f, 0x1.838552p-6f, 0x1.942dc6p-6f,
    0x1.a53f48p-6f, 0x1.b6ba9ap-6f, 0x1.c8a068p-6f, 0x1.daf16cp-6f,
    0x1.edae5ep-6f, 0x1.006bf8p-5f, 0x1.0a376cp-5f, 0x1.1439dcp-5f,
    0x1.1e73a2p-5f, 0x1.28e514p-5f, 0x1.338e8ap-5f, 0x1.3e7056p-5f,
    0x1.498ad4p-5f, 0x1.54de48p-5f, 0x1.606b0cp-5f, 0x1.6c3172p-5f,
    0x1.7831ccp-5f, 0x1.846c68p-5f, 0x1.90e196p-5f, 0x1.9d91a6p-5f,
    0x1.aa7ce8p-5f, 0x1.b7a3a6p-5f, 0x1.c50632p-5f, 0x1.d2a4d4p-5f,
    0x1.e07fdcp-5f, 0x1.ee979cp-5f, 0x1.fcec4ep-5f, 0x1.05bf24p-4f,
    0x1.0d26e8p-4f, 0x1.14ad98p-4f, 0x1.1c535ap-4f, 0x1.24185p-4f,
    0x1.2bfcap-4f, 0x1.34006cp-4f, 0x1.3c23d8p-4f, 0x1.446708p-4f,
    0x1.4cca2p-4f, 0x1.554d4p-4f, 0x1.5df08ep-4f, 0x1.66b42ep-4f,
    0x1.6f983ap-4f, 0x1.789cd8p-4f, 0x1.81c22cp-4f, 0x1.8b0854p-4f,
    0x1.946f74p-4f, 0x1.9df7aep-4f, 0x1.a7a12p-4f, 0x1.b16becp-4f,
    0x1.bb5832p-4f, 0x1.c56614p-4f, 0x1.cf95b2p-4f, 0x1.d9e72ap-4f,
    0x1.e45a9ep-4f, 0x1.eef034p-4f, 0x1.f9a7fcp-4f, 0x1.02411p-3f,
    0x1.07bf5ep-3f, 0x1.0d4ef8p-3f, 0x1.12efeep-3f, 0x1.18a24ep-3f,
    0x1.1e6628p-3f, 0x1.243b8cp-3f, 0x1.2a2288p-3f, 0x1.301b2ap-3f,
    0x1.362584p-3f, 0x1.3c41a2p-3f, 0x1.426f96p-3f, 0x1.48af6ep-3f,
    0x1.4f0134p-3f, 0x1.5564f8p-3f, 0x1.5bdacep-3f, 0x1.6262cp-3f,
    0x1.68fcdep-3f, 0x1.6fa93ap-3f, 0x1.7667dap-3f, 0x1.7d38dp-3f,
    0x1.841c28p-3f, 0x1.8b11f4p-3f, 0x1.921a42p-3f, 0x1.99351ep-3f,
    0x1.a06296p-3f, 0x1.a7a2b8p-3f, 0x1.aef592p-3f, 0x1.b65b32p-3f,
    0x1.bdd3a4p-3f, 0x1.c55ef8p-3f, 0x1.ccfd3ap-3f, 0x1.d4ae8p-3f,
    0x1.dc72c6p-3f, 0x1.e44a24p-3f, 0x1.ec34a6p-3f, 0x1.f4325ap-3f,
    0x1.fc434cp-3f, 0x1.0233c4p-2f, 0x1.064f9p-2f, 0x1.0a750ep-2f,
    0x1.0ea444p-2f, 0x1.12dd3cp-2f, 0x1.171ff8p-2f, 0x1.1b6c82p-2f,
    0x1.1fc2ep-2f, 0x1.242316p-2f, 0x1.288d2cp-2f, 0x1.2d0128p-2f,
    0x1.317f12p-2f, 0x1.3606eep-2f, 0x1.3a98c2p-2f, 0x1.3f3496p-2f,
    0x1.43da7p-2f, 0x1.488a54p-2f, 0x1.4d444ap-2f, 0x1.52085ap-2f,
    0x1.56d686p-2f, 0x1.5baed6p-2f, 0x1.609152p-2f, 0x1.657e02p-2f,
    0x1.6a74e4p-2f, 0x1.6f7602p-2f, 0x1.748164p-2f, 0x1.79970cp-2f,
    0x1.7eb704p-2f, 0x1.83e14ep-2f, 0x1.8915f4p-2f, 0x1.8e54fap-2f,
    0x1.939e64p-2f, 0x1.98f23cp-2f, 0x1.9e5084p-2f, 0x1.a3b944p-2f,
    0x1.a92c82p-2f, 0x1.aeaa42p-2f, 0x1.b4328ap-2f, 0x1.b9c562p-2f,
    0x1.bf62cep-2f, 0x1.c50ad4p-2f, 0x1.cabd78p-2f, 0x1.d07ac4p-2f,
    0x1.d642b8p-2f, 0x1.dc155ep-2f, 0x1.e1f2bap-2f, 0x1.e7dad2p-2f,
    0x1.edcdacp-2f, 0x1.f3cb4cp-2f, 0x1.f9d3cp-2f, 0x1.ffe6fep-2f,
    0x1.03028ap-1f, 0x1.061704p-1f, 0x1.0930fp-1f, 0x1.0c504ep-1f,
    0x1.0f7524p-1f, 0x1.129f74p-1f, 0x1.15cf3ep-1f, 0x1.190488p-1f,
    0x1.1c3f54p-1f, 0x1.1f7fa4p-1f, 0x1.22c57cp-1f, 0x1.2610dcp-1f,
    0x1.2961c8p-1f, 0x1.2cb844p-1f, 0x1.301452p-1f, 0x1.3375f2p-1f,
    0x1.36dd2ap-1f, 0x1.3a49fcp-1f, 0x1.3dbc6ap-1f, 0x1.413476p-1f,
    0x1.44b224p-1f, 0x1.483576p-1f, 0x1.4bbe6ep-1f, 0x1.4f4d1p-1f,
    0x1.52e15cp-1f, 0x1.567b58p-1f, 0x1.5a1b08p-1f, 0x1.5dc066p-1f,
    0x1.616b7cp-1f, 0x1.651c4ap-1f, 0x1.68d2d2p-1f, 0x1.6c8f18p-1f,
    0x1.70511ep-1f, 0x1.7418e6p-1f, 0x1.77e674p-1f, 0x1.7bb9cap-1f,
    0x1.7f92eap-1f, 0x1.8371d6p-1f, 0x1.87569p-1f, 0x1.8b411ep-1f,
    0x1.8f317ep-1f, 0x1.9327b4p-1f, 0x1.9723c4p-1f, 0x1.9b25bp-1f,
    0x1.9f2d7ap-1f, 0x1.a33b22p-1f, 0x1.a74ebp-1f, 0x1.ab682p-1f,
    0x1.af877ap-1f, 0x1.b3acbcp-1f, 0x1.b7d7ecp-1f, 0x1.bc090ap-1f,
    0x1.c0401ap-1f, 0x1.c47d22p-1f, 0x1.c8c016p-1f, 0x1.cd090cp-1f,
    0x1.d157f4p-1f, 0x1.d5ace2p-1f, 0x1.da07c6p-1f, 0x1.de68b6p-1f,
    0x1.e2cfap-1f, 0x1.e73c9ap-1f, 0x1.ebaf94p-1f, 0x1.f028a4p-1f,
    0x1.f4a7b6p-1f, 0x1.f92ce2p-1f, 0x1.fdb81cp-1f
};

static uint8_t paint_encode(float linear)
{
    unsigned low = 0, high = 255;
    while (low < high) {
        unsigned middle = (low + high) / 2;
        if (linear >= paint_encode_floor[middle])
            low = middle + 1;
        else
            high = middle;
    }
    return (uint8_t)low;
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
    float encoded_from[3] = {0.0f, 0.0f, 0.0f};
    uint8_t encoded[3] = {0, 0, 0};
    for (int64_t y = y0; y < y1; ++y) {
        for (int64_t x = x0; x < x1; ++x) {
            size_t sx = (size_t)(x - rect.x) * (size_t)supersample;
            size_t sy = (size_t)(y - rect.y) * (size_t)supersample;
            const float *sum = context->color[sy * (size_t)context->width + sx];
            float total[4];
            if (supersample > 1) {
                memset(total, 0, sizeof total);
                for (int dy = 0; dy < supersample; ++dy) {
                    for (int dx = 0; dx < supersample; ++dx) {
                        const float *sample = context->color[
                            (sy + (size_t)dy) * (size_t)context->width + sx +
                            (size_t)dx];
                        for (int i = 0; i < 4; ++i)
                            total[i] += sample[i];
                    }
                }
                sum = total;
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
                float linear = sum[i] / sum[3];
                if (linear != encoded_from[i]) {
                    encoded_from[i] = linear;
                    encoded[i] = paint_encode(linear);
                }
                uint8_t channel = encoded[i];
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
    rmgui_fb_t *fb, const rmgui_mesh_render_model_t *model,
    const rmgui_mesh_render_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size, size_t required)
{
    size_t fb_bytes, atlas_bytes;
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
        paint_overlap(scratch, scratch_size, model->owner, model->owner_size) ||
        paint_overlap(scratch, scratch_size, instance->owner, instance->owner_size) ||
        paint_overlap(scratch, scratch_size, camera, sizeof *camera) ||
        paint_overlap(scratch, scratch_size, style, sizeof *style) ||
        paint_overlap(scratch, scratch_size, model->atlas.pixels, atlas_bytes) ||
        paint_overlap(fb->pixels, fb_bytes, model->owner, model->owner_size) ||
        paint_overlap(fb->pixels, fb_bytes, instance->owner, instance->owner_size) ||
        paint_overlap(fb->pixels, fb_bytes, camera, sizeof *camera) ||
        paint_overlap(fb->pixels, fb_bytes, style, sizeof *style) ||
        paint_overlap(fb->pixels, fb_bytes, fb, sizeof *fb) ||
        paint_overlap(fb->pixels, fb_bytes, model->atlas.pixels, atlas_bytes))
        return RMGUI_MESH_ARGUMENT;
    if (model->large) {
        size_t vertex_bytes = (size_t)model->vertex_count * sizeof *model->vertices;
        size_t index_bytes = (size_t)model->index_count * sizeof *model->indices32;
        if (!paint_range(model->vertices, vertex_bytes) ||
            !paint_range(model->indices32, index_bytes) ||
            paint_overlap(scratch, scratch_size, model->vertices, vertex_bytes) ||
            paint_overlap(scratch, scratch_size, model->indices32, index_bytes) ||
            paint_overlap(fb->pixels, fb_bytes, model->vertices, vertex_bytes) ||
            paint_overlap(fb->pixels, fb_bytes, model->indices32, index_bytes))
            return RMGUI_MESH_ARGUMENT;
    }
    return RMGUI_MESH_OK;
}

/* Render a validated pose; scratch is temporary and may change on refusal. */
static rmgui_mesh_result_t paint_scene(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_render_model_t *model,
    const rmgui_mesh_render_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size, int straight)
{
    if (!paint_range(fb, sizeof *fb) ||
        (uintptr_t)fb % _Alignof(rmgui_fb_t) != 0 ||
        !paint_range(instance->owner, instance->owner_size) ||
        !paint_range(camera, sizeof *camera) ||
        (uintptr_t)camera % _Alignof(rmgui_mesh_camera_t) != 0 ||
        !paint_range(style, sizeof *style) ||
        (uintptr_t)style % _Alignof(rmgui_mesh_style_t) != 0)
        return RMGUI_MESH_ARGUMENT;
    if (!paint_style_valid(style))
        return RMGUI_MESH_ARGUMENT;
    size_t required = paint_layout(model, rect.w, rect.h, style->supersample, NULL, NULL);
    if (required == 0)
        return RMGUI_MESH_ARGUMENT;
    rmgui_mesh_result_t result = paint_storage_valid(
        fb, model, instance, camera, style, scratch, scratch_size, required);
    if (result != RMGUI_MESH_OK)
        return result;
    paint_context_t context;
    (void)paint_layout(model, rect.w, rect.h, style->supersample, scratch, &context);
    context.model = model;
    context.instance = instance;
    context.camera = camera;
    context.style = style;
    context.width = rect.w * style->supersample;
    context.height = rect.h * style->supersample;
    context.outlined = paint_outline_color(&context, context.outline);
    context.projected_node = -1;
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

size_t rmgui_mesh_large_scratch_size(const rmgui_mesh_large_model_t *model,
                                    int width, int height, int supersample)
{
    if (!model) return 0;
    rmgui_mesh_render_model_t view = rmgui_mesh_render_large(model);
    return paint_layout(&view, width, height, supersample, NULL, NULL);
}

static rmgui_mesh_result_t paint_legacy(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size, int straight)
{
    if (!paint_range(instance, sizeof *instance) ||
        (uintptr_t)instance % _Alignof(rmgui_mesh_instance_t) ||
        !paint_range(instance->model, sizeof *instance->model) ||
        (uintptr_t)instance->model % _Alignof(rmgui_mesh_model_t))
        return RMGUI_MESH_ARGUMENT;
    rmgui_mesh_render_model_t model = rmgui_mesh_render_legacy(instance->model);
    rmgui_mesh_render_instance_t pose = {
        .world = (const float (*)[16])instance->world, .uv = (const float (*)[2])instance->uv, .visible = instance->visible,
        .owner = instance, .owner_size = instance->storage_size
    };
    return paint_scene(fb, rect, clip, &model, &pose, camera, style, scratch, scratch_size, straight);
}

rmgui_mesh_result_t rmgui_mesh_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size)
{
    return paint_legacy(fb, rect, clip, instance, camera, style, scratch, scratch_size, 0);
}

rmgui_mesh_result_t rmgui_mesh_paint_surface(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t scratch_size)
{
    return paint_legacy(fb, rect, clip, instance, camera, style, scratch, scratch_size, 1);
}

rmgui_mesh_result_t rmgui_mesh_large_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
                                         rmgui_rect_t clip,
                                         const rmgui_mesh_large_instance_t *instance,
                                         const rmgui_mesh_camera_t *camera,
                                         const rmgui_mesh_style_t *style,
                                         void *scratch, size_t scratch_size)
{
    if (!paint_range(instance, sizeof *instance) ||
        (uintptr_t)instance % _Alignof(rmgui_mesh_large_instance_t) ||
        !paint_range(instance->model, sizeof *instance->model) ||
        (uintptr_t)instance->model % _Alignof(rmgui_mesh_large_model_t))
        return RMGUI_MESH_ARGUMENT;
    rmgui_mesh_render_model_t model = rmgui_mesh_render_large(instance->model);
    rmgui_mesh_render_instance_t pose = {
        .world = (const float (*)[16])instance->world, .uv_offset = (const float (*)[2])instance->uv_offset,
        .visible = instance->visible, .owner = instance, .owner_size = instance->storage_size
    };
    return paint_scene(fb, rect, clip, &model, &pose, camera, style, scratch, scratch_size, 0);
}
