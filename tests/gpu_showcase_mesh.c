/* Test-only reference provenance; never linked into the shipped modules. */
#include "../showcase/rmgui_showcase.h"
#include <stdlib.h>
#include <float.h>

#define rmgui_mesh_camera_default rmgui_test_camera_default
#define rmgui_mesh_style_default rmgui_test_style_default
#define rmgui_mesh_style_start_orb rmgui_test_style_start_orb
#define rmgui_mesh_scratch_size rmgui_test_scratch_size
#define rmgui_mesh_large_scratch_size rmgui_test_large_scratch_size
#define rmgui_mesh_paint rmgui_test_paint
#define rmgui_mesh_paint_surface rmgui_test_paint_surface
#define rmgui_mesh_large_paint rmgui_test_large_paint
#include "../rmgui/mesh/mesh_paint.c"

/* Write one byte per insertion pixel, marking reference owning-triangle edges
 * within one reported raster-grid unit plus floating projection epsilon.
 * GPU pixels never enter this calculation. Supports 1x/2x/4x sampling and
 * 4..16 subpixel bits; return 0, or -1 on invalid input/allocation/refusal. */
int rmgui_test_mesh_edges(int index, unsigned char *out, size_t capacity, int bits)
{
    rmgui_showcase_mesh_item_t item;
    paint_context_t context = {0};
    if (rmgui_showcase_mesh_item(index, &item) != 0 || !out || bits < 4 || bits > 16 ||
        (item.style.supersample != 1 && item.style.supersample != 2 &&
         item.style.supersample != 4) || item.rect.w <= 0 || item.rect.h <= 0 ||
        (size_t)item.rect.w * (size_t)item.rect.h > capacity)
        return -1;
    int samples = item.style.supersample;
    size_t count = (size_t)item.rect.w * (size_t)item.rect.h * (size_t)samples * (size_t)samples;
    if (count > SIZE_MAX / (2 * sizeof(float))) return -1;
    float *depths = malloc(count * 2 * sizeof *depths);
    if (!depths) return -1;
    float *edge_depths = depths + count;
    rmgui_mesh_render_model_t model = rmgui_mesh_render_large(item.instance->model);
    rmgui_mesh_render_instance_t pose = {
        .world = (const float (*)[16])item.instance->world, .uv_offset = (const float (*)[2])item.instance->uv_offset,
        .visible = item.instance->visible, .owner = item.instance,
        .owner_size = sizeof *item.instance};
    size_t scratch_bytes = paint_layout(&model, item.rect.w, item.rect.h, samples, NULL, NULL);
    void *scratch = scratch_bytes ? malloc(scratch_bytes) : NULL;
    if (!scratch) { free(depths); return -1; }
    (void)paint_layout(&model, item.rect.w, item.rect.h, samples, scratch, &context);
    context.projected = NULL;
    context.projected_node = -1;
    context.model = &model; context.instance = &pose;
    context.camera = &item.camera; context.style = &item.style;
    context.width = item.rect.w * samples; context.height = item.rect.h * samples;
    if (!paint_camera_setup(&context) || paint_model_valid(&context) != RMGUI_MESH_OK ||
        !paint_collect_draws(&context)) goto fail;
    memset(out, 0, (size_t)item.rect.w * (size_t)item.rect.h);
    for (size_t i = 0; i < count * 2; ++i) depths[i] = INFINITY;
    float tolerance = 1.0f / (float)(1u << bits) +
        8.0f * FLT_EPSILON * (float)(context.width + context.height);
    for (int d = 0; d < context.draw_count; ++d) {
        const paint_draw_t *draw = &context.draws[d];
        const rmgui_mesh_primitive_t *primitive = &model.primitives[draw->primitive];
        for (uint32_t first = primitive->first_index;
             first < primitive->first_index + primitive->index_count; first += 3) {
            paint_triangle_t triangle;
            int result = paint_triangle_setup(&context, draw, first, &triangle);
            if (result < 0) goto fail;
            if (!result) continue;
            const paint_vertex_t *v = triangle.vertex;
            const int inclusive[3] = {paint_top_left(v + 1, v + 2),
                paint_top_left(v + 2, v), paint_top_left(v, v + 1)};
            const float lengths[3] = {
                hypotf(v[2].xy[0] - v[1].xy[0], v[2].xy[1] - v[1].xy[1]),
                hypotf(v[0].xy[0] - v[2].xy[0], v[0].xy[1] - v[2].xy[1]),
                hypotf(v[1].xy[0] - v[0].xy[0], v[1].xy[1] - v[0].xy[1])};
            if (triangle.x0 > 0) --triangle.x0;
            if (triangle.y0 > 0) --triangle.y0;
            if (triangle.x1 < context.width - 1) ++triangle.x1;
            if (triangle.y1 < context.height - 1) ++triangle.y1;
            for (int y = triangle.y0; y <= triangle.y1; ++y)
                for (int x = triangle.x0; x <= triangle.x1; ++x) {
                    float px = (float)x + 0.5f, py = (float)y + 0.5f;
                    float edges[3] = {paint_edge(v + 1, v + 2, px, py),
                        paint_edge(v + 2, v, px, py), paint_edge(v, v + 1, px, py)};
                    int inside = 1, expanded = 1, boundary = 0;
                    float depth = 0;
                    for (int i = 0; i < 3; ++i) {
                        if (edges[i] < 0 || (edges[i] == 0 && !inclusive[i])) inside = 0;
                        if (edges[i] < -lengths[i] * tolerance) expanded = 0;
                        if (fabsf(edges[i]) <= lengths[i] * tolerance) boundary = 1;
                        depth += edges[i] * triangle.inverse_area * v[i].depth;
                    }
                    size_t pixel = (size_t)y * (size_t)context.width + (size_t)x;
                    if (inside && depth > 0 && depth < depths[pixel]) depths[pixel] = depth;
                    if (expanded && boundary && depth > 0 && depth < edge_depths[pixel])
                        edge_depths[pixel] = depth;
                }
        }
    }
    for (int y = 0; y < context.height; ++y)
        for (int x = 0; x < context.width; ++x) {
            size_t i = (size_t)y * (size_t)context.width + (size_t)x;
            size_t pixel = (size_t)(y / samples) * (size_t)item.rect.w + (size_t)(x / samples);
            out[pixel] |= (unsigned char)(isfinite(edge_depths[i]) &&
                edge_depths[i] <= depths[i] + 8.0f * FLT_EPSILON * fmaxf(1.0f, depths[i]));
        }
    free(scratch); free(depths);
    return 0;
fail:
    free(scratch); free(depths);
    return -1;
}
