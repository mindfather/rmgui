#ifndef RMGUI_NATIVE_GPU_H
#define RMGUI_NATIVE_GPU_H
#include "draw_target.h"
#ifndef SOKOL_GFX_INCLUDED
#include <sokol_gfx.h>
#endif

typedef enum {
    RMGUI_NATIVE_OK, RMGUI_NATIVE_ARGS, RMGUI_NATIVE_STATE,
    RMGUI_NATIVE_STORAGE_EXHAUSTED, RMGUI_NATIVE_INVALID, RMGUI_NATIVE_CHANGED,
    RMGUI_NATIVE_REFUSED, RMGUI_NATIVE_BACKEND, RMGUI_NATIVE_ATLAS_FULL,
    RMGUI_NATIVE_GLYPH_TOO_LARGE
} rmgui_native_result_t;
typedef enum {
    RMGUI_NATIVE_CAPACITY_NONE, RMGUI_NATIVE_CAPACITY_INSTANCES,
    RMGUI_NATIVE_CAPACITY_RESOURCES, RMGUI_NATIVE_CAPACITY_UPLOAD,
    RMGUI_NATIVE_CAPACITY_IMAGES, RMGUI_NATIVE_CAPACITY_ATLAS,
    RMGUI_NATIVE_CAPACITY_STAGING, RMGUI_NATIVE_CAPACITY_GRADIENT_RAMPS
} rmgui_native_capacity_t;
typedef struct {
    rmgui_native_result_t result;
    rmgui_native_capacity_t capacity;
    unsigned opcode;
    size_t command_index;
    size_t instances, resources, images, upload_bytes;
} rmgui_native_status_t;
typedef rmgui_native_result_t (*rmgui_native_readback_fn)(void *userdata,
    sg_image image, rmgui_rect_t region, void *pixels, size_t stride);
typedef struct {
    int width, height;
    size_t count;
} rmgui_native_pool_t;
typedef struct {
    size_t instances, resources, upload_bytes;
    int atlas_width, atlas_height;
    size_t glyphs;
    int resource_width, resource_height;
    rmgui_native_readback_fn readback;
    void *readback_userdata;
    size_t image_resources;
    const rmgui_native_pool_t *image_pools;
    size_t image_pool_count;
    const rmgui_native_pool_t *mask_pools;
    size_t mask_pool_count;
    const rmgui_native_pool_t *surface_pools;
    size_t surface_pool_count;
    int root_width, root_height;
    size_t retained_surface_slots;
    size_t gradient_ramp_rows;
} rmgui_native_storage_desc_t;
typedef struct {
    const rmgui_fb_t *source;
    sg_image image;
    sg_view view;
    int width, height, v_up;
} rmgui_native_external_binding_t;
typedef struct rmgui_native rmgui_native_t;
typedef enum {
    RMGUI_NATIVE_STRAIGHT_RGBA, RMGUI_NATIVE_PREMULTIPLIED_RGBA, RMGUI_NATIVE_R8
} rmgui_native_alpha_t;
typedef struct {
    rmgui_native_external_binding_t binding;
    rmgui_native_alpha_t representation;
} rmgui_native_external_t;
typedef struct {
    rmgui_native_storage_desc_t storage;
    size_t vertices, indices, parameters, runs, passes, dependencies;
} rmgui_native_desc_t;
typedef struct {
    size_t retained_vertex_bytes, retained_index_bytes;
    int nearest_only;
} rmgui_native_profile_t;
typedef struct {
    size_t instances, vertices, indices, parameters, runs, passes, dependencies;
    size_t resources, image_resources, upload_bytes;
    size_t retained_vertex_bytes, retained_index_bytes;
} rmgui_native_high_water_t;
typedef struct {
    int width, height;
    const rmgui_rect_t *damage;
    sg_image initial;
    sg_view initial_view;
    int initial_v_up, transparent_initial;
    const rmgui_fb_t *const *gpu_only_captures;
    size_t gpu_only_capture_count;
    const rmgui_native_external_t *external_resources;
    size_t external_resource_count;
} rmgui_native_prepare_desc_t;
enum { RMGUI_NATIVE_OPCODE_CAPACITY = RMGUI_CMD_COUNT, RMGUI_NATIVE_MEMORY_CLASSES = 8,
    RMGUI_NATIVE_FLUSH_REASONS = 5 };
typedef struct {
    size_t commands[RMGUI_NATIVE_OPCODE_CAPACITY], culled_commands;
    size_t instances, triangles, fringe_vertices, runs, draws, submissions;
    size_t pipeline_changes, binding_changes, scissor_changes;
    size_t flushes[RMGUI_NATIVE_FLUSH_REASONS];
    size_t glyph_hits, glyph_misses, image_hits, image_misses;
    size_t compared_bytes, hashed_bytes, glyph_upload_bytes, image_upload_bytes;
    size_t staging_upload_bytes, instance_upload_bytes, index_upload_bytes;
    size_t retained_geometry_hits;
    size_t gpu_bytes[RMGUI_NATIVE_MEMORY_CLASSES];
    size_t peak_gpu_bytes[RMGUI_NATIVE_MEMORY_CLASSES];
    size_t pool_slots, pool_slots_used, allocations, recreations;
    size_t root_copies, capture_copies, copied_pixels, layers_rendered, layers_reused;
    size_t blur_chains, blur_levels, blur_taps, blur_working_pixels;
    size_t damage_pixels, dependency_pixels, readbacks, readback_bytes;
    size_t cpu_fallbacks, mesh_preparations, mesh_draws, present_draws;
} rmgui_native_stats_t;
rmgui_native_result_t rmgui_native_create(rmgui_native_t **out,
    const rmgui_native_desc_t *desc);
rmgui_native_result_t rmgui_native_storage_bytes(const rmgui_native_desc_t *desc,
    size_t max_image_size_2d, size_t out_bytes[RMGUI_NATIVE_MEMORY_CLASSES]);
rmgui_native_result_t rmgui_native_create_profile(rmgui_native_t **out,
    const rmgui_native_desc_t *desc, const rmgui_native_profile_t *profile);
rmgui_native_result_t rmgui_native_storage_bytes_profile(const rmgui_native_desc_t *desc,
    const rmgui_native_profile_t *profile, size_t max_image_size_2d,
    size_t out_bytes[RMGUI_NATIVE_MEMORY_CLASSES]);
rmgui_native_high_water_t rmgui_native_high_water(const rmgui_native_t *native);
void rmgui_native_release(rmgui_native_t *native);
rmgui_native_result_t rmgui_native_prepare(rmgui_native_t *native,
    rmgui_draw_stream_t *stream, const rmgui_native_prepare_desc_t *desc);
rmgui_native_result_t rmgui_native_consume(rmgui_native_t *native);
rmgui_native_result_t rmgui_native_begin_and_consume(rmgui_native_t *native,
    const sg_pass *output, const rmgui_rect_t *regions, size_t region_count);
void rmgui_native_cancel(rmgui_native_t *native);
rmgui_native_stats_t rmgui_native_stats(const rmgui_native_t *native);
rmgui_native_status_t rmgui_native_status(const rmgui_native_t *native);
#endif
