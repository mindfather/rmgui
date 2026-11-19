#ifndef RMGUI_RECIPE_H
#define RMGUI_RECIPE_H
#include "style_ext.h"
#include "target_effects.h"

typedef struct { int literal; size_t property; int use_property; } rmgui_recipe_number_t;
typedef struct { rmgui_color_t literal; size_t property; int use_property; } rmgui_recipe_color_t;
typedef enum {
    RMGUI_RECIPE_FILL, RMGUI_RECIPE_STROKE, RMGUI_RECIPE_GLOW,
    RMGUI_RECIPE_LINEAR, RMGUI_RECIPE_RADIAL, RMGUI_RECIPE_CONIC,
    RMGUI_RECIPE_IMAGE, RMGUI_RECIPE_NINE_PATCH, RMGUI_RECIPE_TILE,
    RMGUI_RECIPE_CONTOURS, RMGUI_RECIPE_INK, RMGUI_RECIPE_TILE_PREMUL
} rmgui_recipe_op_t;
typedef struct rmgui_recipe_step {
    rmgui_recipe_op_t op;
    rmgui_style_states_t require, exclude;
    rmgui_recipe_number_t inset[4], radius[4], width, blur;
    rmgui_recipe_color_t color[3];
    rmgui_draw_mode_t mode;
    rmgui_draw_point_t from, to;
    int32_t angle;
    const rmgui_gradient_stop_t *stops;
    int stop_count;
    const rmgui_fb_t *image;
    rmgui_rect_t source;
    rmgui_nine_patch_t patch;
    int image_scale, shade_count, origin_x, origin_y;
    const rmgui_draw_vertex_t *vertices;
    size_t vertex_count;
    rmgui_draw_fill_rule_t rule;
} rmgui_recipe_step_t;
typedef struct rmgui_recipe { const rmgui_recipe_step_t *steps; size_t count; } rmgui_recipe_t;
typedef struct { unsigned target, part;
    rmgui_style_states_t states; const rmgui_recipe_t *recipe; } rmgui_recipe_part_t;
typedef struct rmgui_recipe_set { const rmgui_recipe_part_t *parts; size_t count; } rmgui_recipe_set_t;
typedef struct rmgui_recipe_scratch { rmgui_draw_crossing_t *crossings; size_t capacity; } rmgui_recipe_scratch_t;
int rmgui_recipe_paint_to(rmgui_target_t *, const rmgui_recipe_t *,
    const rmgui_style_resolved_t *, const rmgui_style_ext_resolved_t *,
    rmgui_rect_t, rmgui_rect_t, rmgui_recipe_scratch_t *, rmgui_color_t *ink);
int rmgui_style_ext_bind_recipes(rmgui_style_ext_t *, size_t,
    const rmgui_recipe_set_t *);
int rmgui_style_resolve_recipes(const rmgui_style_snapshot_t *,
    const rmgui_style_ext_t *, size_t, rmgui_style_class_t,
    rmgui_style_states_t, int, int, rmgui_style_ext_resolved_t *,
    rmgui_style_resolved_t *);
#endif
