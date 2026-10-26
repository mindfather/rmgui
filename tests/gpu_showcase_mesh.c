/* Test-only reference provenance; never linked into the shipped modules. */
#include "../showcase/rmgui_showcase.h"
#include <stdlib.h>

#define rmgui_mesh_camera_default rmgui_test_camera_default
#define rmgui_mesh_style_default rmgui_test_style_default
#define rmgui_mesh_style_start_orb rmgui_test_style_start_orb
#define rmgui_mesh_scratch_size rmgui_test_scratch_size
#define rmgui_mesh_large_scratch_size rmgui_test_large_scratch_size
#define rmgui_mesh_paint rmgui_test_paint
#define rmgui_mesh_paint_surface rmgui_test_paint_surface
#define rmgui_mesh_large_paint rmgui_test_large_paint
#include "../rmgui/mesh/mesh_paint.c"

static int reference_owners(paint_context_t *context, float *depths, int *owners,
                            rmgui_color_t *colors, unsigned char *near, float grid, int snap)
{
    size_t count = (size_t)context->width * (size_t)context->height;
    for (size_t i = 0; i < count; ++i) { depths[i] = INFINITY; owners[i] = -1; }
    for (int d = 0; d < context->draw_count; ++d) {
        const paint_draw_t *draw = &context->draws[d];
        const rmgui_mesh_primitive_t *primitive = &context->model->primitives[draw->primitive];
        for (uint32_t first = primitive->first_index;
             first < primitive->first_index + primitive->index_count; first += 3) {
            paint_triangle_t triangle;
            int result = paint_triangle_setup(context, draw, first, &triangle);
            if (result < 0) return -1;
            if (result == 0) continue;
            paint_vertex_t *v = triangle.vertex;
            if (snap) {
                for (int i = 0; i < 3; ++i)
                    for (int axis = 0; axis < 2; ++axis)
                        v[i].xy[axis] = nearbyintf(v[i].xy[axis] / grid) * grid;
                float area = paint_edge(v, v + 1, v[2].xy[0], v[2].xy[1]);
                if (area <= 0 || !paint_finite_bounds(context, &triangle)) continue;
                triangle.inverse_area = 1.0f / area;
            }
            const int inclusive[3] = {paint_top_left(v + 1, v + 2),
                paint_top_left(v + 2, v), paint_top_left(v, v + 1)};
            const float lengths[3] = {
                hypotf(v[2].xy[0] - v[1].xy[0], v[2].xy[1] - v[1].xy[1]),
                hypotf(v[0].xy[0] - v[2].xy[0], v[0].xy[1] - v[2].xy[1]),
                hypotf(v[1].xy[0] - v[0].xy[0], v[1].xy[1] - v[0].xy[1])};
            for (int y = triangle.y0; y <= triangle.y1; ++y)
                for (int x = triangle.x0; x <= triangle.x1; ++x) {
                    float px = (float)x + 0.5f, py = (float)y + 0.5f;
                    float edges[3] = {paint_edge(v + 1, v + 2, px, py),
                        paint_edge(v + 2, v, px, py), paint_edge(v, v + 1, px, py)};
                    int inside = 1, boundary = 0;
                    float depth = 0;
                    for (int i = 0; i < 3; ++i) {
                        if (edges[i] < 0 || (edges[i] == 0 && !inclusive[i])) inside = 0;
                        if (edges[i] <= lengths[i] * grid) boundary = 1;
                        depth += edges[i] * triangle.inverse_area * v[i].depth;
                    }
                    size_t pixel = (size_t)y * (size_t)context->width + (size_t)x;
                    if (inside && depth > 0 && depth < depths[pixel]) {
                        float weights[3], normal[3], color[4];
                        for (int i = 0; i < 3; ++i)
                            weights[i] = edges[i] * triangle.inverse_area;
                        if (!paint_shade(context, paint_material(context, draw->primitive),
                            &triangle, weights, 0, normal, color)) return -1;
                        colors[pixel] = (rmgui_color_t){
                            paint_encode(color[0]), paint_encode(color[1]), paint_encode(color[2]), 255};
                        depths[pixel] = depth;
                        owners[pixel] = draw->primitive;
                        if (near) near[pixel] = (unsigned char)boundary;
                    }
                }
        }
    }
    return 0;
}

/* Write one byte per insertion pixel, marking only reference owning-triangle
 * edges within one reported raster-grid unit whose source primitive or reference
 * shade changes after snapping. GPU colors never enter this calculation. Single-sample
 * meshes and 4..16 subpixel bits only; return 0, or -1 on refusal/allocation. */
int rmgui_test_mesh_edges(int index, unsigned char *out, size_t capacity, int bits)
{
    rmgui_showcase_mesh_item_t item;
    paint_context_t context = {0};
    float *depths = NULL;
    int *owners = NULL;
    rmgui_color_t *colors = NULL;
    if (rmgui_showcase_mesh_item(index, &item) != 0 || !out || bits < 4 || bits > 16 ||
        item.style.supersample != 1 || item.rect.w <= 0 || item.rect.h <= 0 ||
        (size_t)item.rect.w * (size_t)item.rect.h > capacity)
        return -1;
    size_t count = (size_t)item.rect.w * (size_t)item.rect.h;
    if (count > SIZE_MAX / (2 * sizeof *owners) || count > SIZE_MAX / sizeof *depths ||
        count > SIZE_MAX / (2 * sizeof *colors))
        return -1;
    depths = malloc(count * sizeof *depths);
    owners = malloc(count * 2 * sizeof *owners);
    colors = calloc(count * 2, sizeof *colors);
    if (!depths || !owners || !colors) goto fail;
    rmgui_mesh_render_model_t model = rmgui_mesh_render_large(item.instance->model);
    rmgui_mesh_render_instance_t pose = {
        .world = item.instance->world, .uv_offset = item.instance->uv_offset,
        .visible = item.instance->visible, .owner = item.instance,
        .owner_size = sizeof *item.instance};
    context.model = &model; context.instance = &pose;
    context.camera = &item.camera; context.style = &item.style;
    context.width = item.rect.w; context.height = item.rect.h;
    if (!paint_camera_setup(&context) || paint_model_valid(&context) != RMGUI_MESH_OK ||
        !paint_collect_draws(&context)) goto fail;
    for (int i = 0; i < 256; ++i) context.srgb[i] = paint_decode((uint8_t)i);
    memset(out, 0, count);
    float grid = 1.0f / (float)(1u << bits);
    if (reference_owners(&context, depths, owners, colors, out, grid, 0) != 0 ||
        reference_owners(&context, depths, owners + count, colors + count, NULL, grid, 1) != 0) goto fail;
    for (size_t i = 0; i < count; ++i) {
        const rmgui_color_t a = colors[i], b = colors[count + i];
        int changed = owners[i] != owners[count + i] ||
            abs((int)a.r - b.r) > 2 || abs((int)a.g - b.g) > 2 || abs((int)a.b - b.b) > 2;
        out[i] = (unsigned char)(out[i] && owners[i] >= 0 && changed);
    }
    free(colors); free(owners); free(depths);
    return 0;
fail:
    free(colors); free(owners); free(depths);
    return -1;
}
