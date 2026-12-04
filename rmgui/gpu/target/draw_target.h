#ifndef RMGUI_DRAW_TARGET_H
#define RMGUI_DRAW_TARGET_H

#include "draw.h"
#include "image_fill.h"
#include "layer.h"
#include "gradient.h"
#include "rounded.h"
#include "backdrop.h"
#include "emboss.h"
#include "particle.h"

#ifndef RMGUI_VERIFY_PINNED_SOURCES
#ifdef NDEBUG
#define RMGUI_VERIFY_PINNED_SOURCES 0
#else
#define RMGUI_VERIFY_PINNED_SOURCES 1
#endif
#endif

typedef enum {
    RMGUI_TARGET_OK, RMGUI_TARGET_CAPACITY, RMGUI_TARGET_REFUSED,
    RMGUI_TARGET_RESOURCE_CHANGED, RMGUI_TARGET_STATE, RMGUI_TARGET_INVALID
} rmgui_target_status_t;

typedef enum {
    RMGUI_CMD_REPLACE, RMGUI_CMD_RECT, RMGUI_CMD_PIXEL, RMGUI_CMD_HLINE,
    RMGUI_CMD_VLINE, RMGUI_CMD_OUTLINE, RMGUI_CMD_ROUNDED, RMGUI_CMD_LINE,
    RMGUI_CMD_VGRAD, RMGUI_CMD_AA_DISC, RMGUI_CMD_AA_RING, RMGUI_CMD_AA_LINE,
    RMGUI_CMD_AA_POLYGON, RMGUI_CMD_BLIT, RMGUI_CMD_BLIT_SCALED,
    RMGUI_CMD_BLIT_STRETCH, RMGUI_CMD_BLIT_FILTERED, RMGUI_CMD_BLIT_MASKED,
    RMGUI_CMD_BLIT_SHAPED, RMGUI_CMD_NINE, RMGUI_CMD_TILE, RMGUI_CMD_GLYPH,
    RMGUI_CMD_LAYER, RMGUI_CMD_COMPOSITE,
    RMGUI_CMD_GRADIENT_LINEAR = 24, RMGUI_CMD_GRADIENT_RADIAL,
    RMGUI_CMD_STROKE_ROUNDED, RMGUI_CMD_GLOW_ROUNDED,
    RMGUI_CMD_FRAME_SHADOW, RMGUI_CMD_LAYER_SHADOW,
    RMGUI_CMD_BACKDROP_RADIAL, RMGUI_CMD_BACKDROP_NOISE,
    RMGUI_CMD_BACKDROP_TILE, RMGUI_CMD_EMBOSS, RMGUI_CMD_PARTICLES,
    RMGUI_CMD_MASK_FILL, RMGUI_CMD_INVERT, RMGUI_CMD_CAPTURE,
    RMGUI_CMD_NINE_SHADE, RMGUI_CMD_TILE_SHADE,
    RMGUI_CMD_AA_ELLIPSE = 40,
    RMGUI_CMD_IMAGE_BLUR = 41, RMGUI_CMD_BACKDROP_BLUR = 42,
    RMGUI_CMD_PATH_FILL = 43, RMGUI_CMD_PATH_STROKE,
    RMGUI_CMD_CONIC_GRADIENT, RMGUI_CMD_FILL_ROUNDED_CORNERS,
    RMGUI_CMD_RECT_BORDER, RMGUI_CMD_NINE_FILTERED, RMGUI_CMD_TILE_FILTERED,
    RMGUI_CMD_GLYPH_RUN = 50,
    RMGUI_CMD_COUNT
} rmgui_target_op_t;

typedef struct {
    uint16_t op, flags;
    uint32_t resource;
    rmgui_rect_t rect, clip;
    unsigned char data[24];
} rmgui_draw_command_t;

typedef enum {
    RMGUI_RESOURCE_PINNED_RGBA, RMGUI_RESOURCE_PINNED_MASK,
    RMGUI_RESOURCE_SNAPSHOT_RGBA, RMGUI_RESOURCE_GLYPH,
    RMGUI_RESOURCE_SUBSTREAM,
    RMGUI_RESOURCE_CAPTURE_RGBA
} rmgui_resource_kind_t;

typedef struct {
    uint64_t identity, generation;
} rmgui_source_stamp_t;

struct rmgui_draw_stream;
typedef struct {
    rmgui_resource_kind_t kind;
    uint64_t identity;
    const void *borrowed;
    size_t offset, bytes;
    uint64_t hash;
    int width, height, stride;
    int glyph, pixel_size, xoff, yoff;
    const rmgui_source_stamp_t *stamp;
    uint64_t source_identity, generation;
} rmgui_draw_resource_t;

typedef struct rmgui_draw_stream {
    rmgui_draw_command_t *commands;
    size_t command_capacity, command_count;
    unsigned char *payload;
    size_t payload_capacity, payload_bytes;
    rmgui_draw_resource_t *resources;
    size_t resource_capacity, resource_count;
    size_t glyph_placements;
    rmgui_target_status_t status;
    const char *operation;
    unsigned phase;
    int width, height;
} rmgui_draw_stream_t;

typedef enum { RMGUI_ANTIALIAS_OFF, RMGUI_ANTIALIAS_ON } rmgui_antialias_t;

typedef struct {
    enum { RMGUI_TARGET_CPU, RMGUI_TARGET_RECORD } kind;
    int width, height;
    union { rmgui_fb_t *cpu; rmgui_draw_stream_t *record; } destination;
    rmgui_antialias_t antialias;
} rmgui_target_t;

rmgui_target_t rmgui_target_cpu(rmgui_fb_t *fb);
rmgui_target_t rmgui_target_record(rmgui_draw_stream_t *stream, int width, int height);
void rmgui_target_refuse(rmgui_target_t *target, const char *operation);
rmgui_target_status_t rmgui_target_finish(rmgui_draw_stream_t *stream);
void rmgui_target_discard(rmgui_draw_stream_t *stream);
rmgui_target_status_t rmgui_target_submit(rmgui_draw_stream_t *stream,
    rmgui_fb_t *destination, void *scratch, size_t scratch_capacity);
rmgui_draw_command_t *rmgui_target_command(rmgui_target_t *target, rmgui_target_op_t op);
size_t rmgui_target_payload(rmgui_target_t *target, const void *bytes,
    size_t size, size_t alignment);
uint32_t rmgui_target_source(rmgui_target_t *target, const rmgui_fb_t *source, int snapshot);
uint32_t rmgui_target_source_stamped(rmgui_target_t *, const rmgui_fb_t *,
    const rmgui_source_stamp_t *);
uint32_t rmgui_target_mask_stamped(rmgui_target_t *, const rmgui_mask_t *,
    const rmgui_source_stamp_t *);
uint32_t rmgui_target_glyph(rmgui_target_t *target, uint64_t face_generation, int glyph,
    int pixel_size, const unsigned char *coverage, int width, int height,
    int stride, int xoff, int yoff);

void rmgui_fb_clear_to(rmgui_target_t *, rmgui_color_t);
void rmgui_fb_fill_rect_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t);
void rmgui_draw_pixel_to(rmgui_target_t *, int, int, rmgui_color_t);
void rmgui_draw_hline_to(rmgui_target_t *, int, int, int, rmgui_color_t);
void rmgui_draw_vline_to(rmgui_target_t *, int, int, int, rmgui_color_t);
void rmgui_draw_rect_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t);
void rmgui_draw_fill_rect_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t);
void rmgui_draw_fill_rounded_to(rmgui_target_t *, rmgui_rect_t, int, rmgui_color_t);
void rmgui_draw_line_to(rmgui_target_t *, int, int, int, int, rmgui_color_t);
void rmgui_draw_vgrad_to(rmgui_target_t *, rmgui_rect_t, const rmgui_draw_vgrad_stop_t *, int);
void rmgui_draw_bevel_raised_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t, rmgui_color_t);
void rmgui_draw_bevel_recessed_to(rmgui_target_t *, rmgui_rect_t, rmgui_color_t, rmgui_color_t);
void rmgui_draw_aa_disc_to(rmgui_target_t *, rmgui_rect_t, rmgui_draw_point_t, int32_t, rmgui_color_t, rmgui_draw_mode_t);
void rmgui_draw_aa_ring_to(rmgui_target_t *, rmgui_rect_t, rmgui_draw_point_t, int32_t, int32_t, rmgui_color_t, rmgui_draw_mode_t);
void rmgui_draw_aa_line_to(rmgui_target_t *, rmgui_rect_t, rmgui_draw_point_t, rmgui_draw_point_t, int32_t, rmgui_draw_cap_t, rmgui_color_t, rmgui_draw_mode_t);
void rmgui_draw_aa_polygon_to(rmgui_target_t *, rmgui_rect_t, const rmgui_draw_point_t *, int, rmgui_color_t, rmgui_draw_mode_t);
int rmgui_draw_aa_contours_to(rmgui_target_t *, rmgui_rect_t,
    const rmgui_draw_vertex_t *, size_t, rmgui_draw_fill_rule_t,
    rmgui_color_t, rmgui_draw_mode_t, rmgui_draw_crossing_t *, size_t);
void rmgui_fb_blit_to(rmgui_target_t *, const rmgui_fb_t *, int, int);
void rmgui_fb_blit_scaled_to(rmgui_target_t *, const rmgui_fb_t *, int, int, int);
void rmgui_fb_blit_stretch_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t);
void rmgui_fb_blit_filtered_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t);
void rmgui_fb_blit_masked_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, int, rmgui_color_t);
void rmgui_fb_blit_shaped_to(rmgui_target_t *, const rmgui_fb_t *, rmgui_rect_t, rmgui_rect_t, rmgui_rect_t, const rmgui_mask_t *, rmgui_color_t);
int rmgui_draw_nine_patch_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t, const rmgui_fb_t *, rmgui_rect_t, const rmgui_nine_patch_t *, int, rmgui_color_t);
int rmgui_draw_tile_to(rmgui_target_t *, rmgui_rect_t, rmgui_rect_t, const rmgui_fb_t *, rmgui_rect_t, int, int, int, rmgui_color_t);

typedef struct { rmgui_rect_t mask; int radius; } rmgui_target_mask_args_t;
typedef struct { rmgui_nine_patch_t patch; int scale; } rmgui_target_nine_args_t;
typedef struct { int origin_x, origin_y, scale; } rmgui_target_tile_args_t;
typedef struct { rmgui_layer_transform_t transform; } rmgui_target_layer_args_t;

typedef struct { rmgui_color_t color; int values[5]; } rmgui_target_basic_args_t;
typedef struct { uint32_t offset; int count; rmgui_color_t color; } rmgui_target_array_args_t;
/* One placement of a GLYPH_RUN: a GLYPH resource drawn with its top-left
 * coverage pixel at (x, y), destination device pixels. */
typedef struct { uint32_t resource; int32_t x, y; } rmgui_target_glyph_t;
typedef struct { rmgui_draw_point_t from, to; int32_t width; rmgui_color_t color; } rmgui_target_aa_args_t;
typedef struct { rmgui_rect_t src; rmgui_color_t tint; uint32_t extra; } rmgui_target_blit_args_t;
typedef struct {
    uint32_t offset, rule;
    uint64_t count;
    rmgui_color_t color;
    uint32_t reserved;
} rmgui_target_contour_args_t;

#define RMGUI_TARGET_LAYER_DEPTH_MAX 32

typedef struct {
    rmgui_draw_point_t from, to;
    uint32_t stops_offset;
    int count;
} rmgui_target_gradient_args_t;
typedef struct {
    rmgui_corner_radii_t radii;
    int32_t value;
    rmgui_color_t color;
} rmgui_target_rounded_args_t;
typedef struct {
    rmgui_insets_t widths;
    rmgui_color_t color;
} rmgui_target_border_args_t;
typedef struct { int radius, blur; rmgui_color_t color; } rmgui_target_shadow_args_t;
typedef struct {
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
} rmgui_target_layer_shadow_args_t;
typedef struct {
    uint32_t palette_offset, seed;
    int x, y, radius, cell_log2, offset_x, offset_y;
} rmgui_target_backdrop_args_t;
typedef struct {
    int offset_x, offset_y;
    uint32_t shape_resource;
} rmgui_target_backdrop_tile_args_t;
typedef struct {
    int depth_px;
    rmgui_emboss_direction_t direction;
    rmgui_emboss_relief_t relief;
    rmgui_color_t light, dark;
} rmgui_target_emboss_args_t;
typedef struct {
    uint32_t pool_offset, count;
    rmgui_motion_ease_t fade;
    uint16_t streak_ms;
} rmgui_target_particles_args_t;

typedef struct {
    rmgui_nine_patch_t patch;
    int scale, origin_x, origin_y, stops;
    rmgui_color_t low, middle, high;
} rmgui_target_shade_args_t;

uint32_t rmgui_target_find_glyph(const rmgui_target_t *, uint64_t, int, int);
uint32_t rmgui_target_mask(rmgui_target_t *, const rmgui_mask_t *);

void rmgui_capture_to(rmgui_target_t *, rmgui_rect_t source, rmgui_fb_t *output);

#endif
