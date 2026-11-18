#ifndef RMGUI_PATH_H
#define RMGUI_PATH_H

#include "draw_target.h"

typedef enum {
    RMGUI_PATH_MOVE, RMGUI_PATH_LINE, RMGUI_PATH_QUAD, RMGUI_PATH_CUBIC,
    RMGUI_PATH_ARC, RMGUI_PATH_CLOSE
} rmgui_path_verb_t;

typedef struct {
    rmgui_path_verb_t verb;
    size_t point;
    int32_t radius_x_q16, radius_y_q16, rotation_q16;
    unsigned flags;
} rmgui_path_command_t;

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
int rmgui_path_arc_to(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t,
    int32_t, unsigned);
int rmgui_path_close(rmgui_path_t *);
int rmgui_path_rect(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t);
int rmgui_path_rounded_rect(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t,
    int32_t);
int rmgui_path_ellipse(rmgui_path_t *, rmgui_draw_point_t, int32_t, int32_t);

typedef struct {
    rmgui_draw_vertex_t *vertices;
    size_t vertex_capacity;
    rmgui_draw_vertex_t *geometry;
    size_t geometry_capacity;
    rmgui_draw_crossing_t *crossings;
    size_t crossing_capacity;
} rmgui_path_scratch_t;

typedef enum { RMGUI_PATH_CAP_BUTT, RMGUI_PATH_CAP_ROUND,
    RMGUI_PATH_CAP_SQUARE } rmgui_path_cap_t;
typedef enum { RMGUI_PATH_JOIN_MITER, RMGUI_PATH_JOIN_ROUND,
    RMGUI_PATH_JOIN_BEVEL } rmgui_path_join_t;
typedef struct {
    int32_t width_q16, miter_limit_q16;
    rmgui_path_cap_t cap;
    rmgui_path_join_t join;
    const int32_t *dashes_q16;
    size_t dash_count;
    int32_t dash_offset_q16;
} rmgui_path_stroke_t;

int rmgui_path_fill(rmgui_fb_t *, rmgui_rect_t, const rmgui_path_t *,
    rmgui_draw_fill_rule_t, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);
int rmgui_path_stroke(rmgui_fb_t *, rmgui_rect_t, const rmgui_path_t *,
    const rmgui_path_stroke_t *, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);
int rmgui_path_fill_to(rmgui_target_t *, rmgui_rect_t, const rmgui_path_t *,
    rmgui_draw_fill_rule_t, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);
int rmgui_path_stroke_to(rmgui_target_t *, rmgui_rect_t, const rmgui_path_t *,
    const rmgui_path_stroke_t *, rmgui_color_t, rmgui_draw_mode_t,
    rmgui_path_scratch_t *);

#endif
