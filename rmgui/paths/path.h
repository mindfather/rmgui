/* Caller-owned Q16 paths and deterministic sample-coverage painting. */
#ifndef RMGUI_PATH_H
#define RMGUI_PATH_H

#include "draw_target.h"

/* Stored verbs. ARC flags are bit 0 large arc, bit 1 clockwise. */
typedef enum {
    RMGUI_PATH_MOVE, RMGUI_PATH_LINE, RMGUI_PATH_QUAD, RMGUI_PATH_CUBIC,
    RMGUI_PATH_ARC, RMGUI_PATH_CLOSE
} rmgui_path_verb_t;

/* One verb, indexing the path's caller-owned Q16 point array. Rotation is
 * Q16 turns; positive rotation is clockwise in device coordinates. */
typedef struct {
    rmgui_path_verb_t verb;
    size_t point;
    int32_t radius_x_q16, radius_y_q16, rotation_q16;
    unsigned flags;
} rmgui_path_command_t;

/* Initialize counts to zero. Storage stays borrowed, never allocated or grown.
 * Builders return -1 without changing counts or existing elements on NULL,
 * exhausted storage, invalid arc arguments or a drawing verb before MOVE.
 * Counts and capacities are size_t; points are limited only by signed Q16. */
typedef struct {
    rmgui_path_command_t *commands;
    size_t command_capacity, command_count;
    rmgui_draw_point_t *points;
    size_t point_capacity, point_count;
} rmgui_path_t;

int rmgui_path_move_to(rmgui_path_t *, rmgui_draw_point_t);
int rmgui_path_line_to(rmgui_path_t *, rmgui_draw_point_t);
int rmgui_path_quad_to(rmgui_path_t *, rmgui_draw_point_t, rmgui_draw_point_t);
int rmgui_path_cubic_to(rmgui_path_t *, rmgui_draw_point_t, rmgui_draw_point_t,
    rmgui_draw_point_t);
/* SVG endpoint arc: nonnegative radii, flags 0..3; zero radius is a line,
 * equal endpoints paint no arc. Radii enlarge as needed to reach the endpoint.
 * Refuses if enlarged radii or resulting vertices exceed signed Q16 range. */
int rmgui_path_arc_to(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t,
    int32_t, unsigned);
int rmgui_path_close(rmgui_path_t *);
/* Append closed shapes atomically. Nonpositive extents or ellipse radii
 * refuse. Rects use Q16 origin and extents. A rounded radius must be
 * nonnegative and clamps to half the smaller extent; zero gives square corners. */
int rmgui_path_rect(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t);
int rmgui_path_rounded_rect(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t,
    int32_t);
int rmgui_path_ellipse(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t);

/* Caller-owned temporary vertices and intersections. Flattening uses a fixed
 * 32-level subdivision stack, stopping when every control coordinate differs
 * from its chord's parameter-linear control by <= 1/1024 pixel. Including
 * subdivision rounding, curve error is <= 1/512 pixel before raster rounding.
 * Arc chord error is <= 1/512 pixel, plus integer endpoint conversion error.
 * Vertices round to 1/256 pixel, halves up, exactly as draw_aa. */
/* Scratch storage must not overlap its other arrays, the path or pixels.
 * No heap allocation occurs. Scratch is mutable and must not alias the path,
 * destination, stream storage, or itself. Each capacity is independently
 * caller selected; exhaustion refuses before destination pixels change. */
typedef struct {
    rmgui_draw_vertex_t *vertices;
    size_t vertex_capacity;
    rmgui_draw_vertex_t *geometry;
    size_t geometry_capacity;
    rmgui_draw_crossing_t *crossings;
    size_t crossing_capacity;
} rmgui_path_scratch_t;

/* Caps and joins for the geometry of a stroked path. */
typedef enum { RMGUI_PATH_CAP_BUTT, RMGUI_PATH_CAP_ROUND,
    RMGUI_PATH_CAP_SQUARE } rmgui_path_cap_t;
typedef enum { RMGUI_PATH_JOIN_MITER, RMGUI_PATH_JOIN_ROUND,
    RMGUI_PATH_JOIN_BEVEL } rmgui_path_join_t;
/* Positive Q16 width and miter limit (ratio >= 1). Dashes are nonnegative Q16
 * lengths; zero count or an all-zero sequence means solid. Zero painted
 * lengths produce round/square cap dots (square follows the path tangent);
 * butt caps paint nothing. An odd count repeats the sequence twice.
 * Offset is signed Q16 distance, wrapping the period; phase resets at MOVE.
 * The complete period (twice the sum for odd counts) must fit int64_t. */
typedef struct {
    int32_t width_q16, miter_limit_q16;
    rmgui_path_cap_t cap;
    rmgui_path_join_t join;
    const int32_t *dashes_q16;
    size_t dash_count;
    int32_t dash_offset_q16;
} rmgui_path_stroke_t;

/* Nonzero/even-odd AA fill; open subpaths close implicitly. Each contour's
 * boundary contributes no winding; other containing contours still fill.
 * Nonconvex and self-intersecting contours are valid.
 * Clip never rebases samples. Returns 0, or -1 without destination changes
 * for NULL, malformed paths, invalid mode/rule, or insufficient scratch.
 * Work is bounded by visible pixels, flattened geometry and its sorting. */
int rmgui_path_fill(rmgui_fb_t *, rmgui_rect_t, const rmgui_path_t *,
    rmgui_draw_fill_rule_t, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);
/* Stroke produces consistently wound component contours then fills their
 * union once with nonzero winding, avoiding overdraw at joins/intersections.
 * Fill's refusal rules apply; invalid styles or geometry outside signed
 * Q16 range also return -1 before destination writes. Each intermediate
 * miter offset must fit UINT32_MAX Q16 units (the full coordinate span),
 * including before the miter-limit comparison. */
int rmgui_path_stroke(rmgui_fb_t *, rmgui_rect_t, const rmgui_path_t *,
    const rmgui_path_stroke_t *, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);
/* Target variants snapshot flattened geometry before returning. Scratch is
 * needed only during this call; replay intersections use submit scratch. */
int rmgui_path_fill_to(rmgui_target_t *, rmgui_rect_t, const rmgui_path_t *,
    rmgui_draw_fill_rule_t, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);
int rmgui_path_stroke_to(rmgui_target_t *, rmgui_rect_t, const rmgui_path_t *,
    const rmgui_path_stroke_t *, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);

#endif
