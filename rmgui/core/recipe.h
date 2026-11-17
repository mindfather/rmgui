/* Caller-owned declarative painting over the bounded target command stream. */
#ifndef RMGUI_RECIPE_H
#define RMGUI_RECIPE_H
#include "style_ext.h"
#include "target_effects.h"

/* Literal or class-local resolved property. A property must have the requested
 * COLOR or LENGTH/INT kind; metric literals are logical pixels at 100%. */
typedef struct { int literal; size_t property; int use_property; } rmgui_recipe_number_t;
typedef struct { rmgui_color_t literal; size_t property; int use_property; } rmgui_recipe_color_t;
/* Operations preserve the corresponding target primitive's sampling rules.
 * SHADED images use 1 (multiply), 2 (luminance ramp), or 3 (bevel) colors. */
typedef enum {
    RMGUI_RECIPE_FILL, RMGUI_RECIPE_STROKE, RMGUI_RECIPE_GLOW,
    RMGUI_RECIPE_LINEAR, RMGUI_RECIPE_RADIAL, RMGUI_RECIPE_CONIC,
    RMGUI_RECIPE_IMAGE, RMGUI_RECIPE_NINE_PATCH, RMGUI_RECIPE_TILE,
    RMGUI_RECIPE_CONTOURS, RMGUI_RECIPE_INK
} rmgui_recipe_op_t;
/* A borrowed immutable layer. Insets and radii are logical pixels, except
 * property lengths which are already resolved. from/to use Q16 fractions of
 * the inset rectangle; radial to is its fractional radii, conic angle is Q16
 * turns. Contour vertices are absolute device Q16 coordinates. Image source
 * and patch insets are physical sheet pixels; image_scale is a percentage.
 * Zero image_scale inherits the resolved UI scale. All source storage must
 * remain immutable through RECORD submit/discard. */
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
/* No count limit beyond caller storage and the selected primitive's limits. */
typedef struct rmgui_recipe { const rmgui_recipe_step_t *steps; size_t count; } rmgui_recipe_t;
/* A class's part/state mapping. target and part use the skin enums. Entries
 * may be in any order, but duplicate target/part/state tuples are invalid.
 * Selection uses the most specific subset of active states; equal specificity
 * chooses the earliest entry. State zero supplies a fallback. */
typedef struct { unsigned target, part;
    rmgui_style_states_t states; const rmgui_recipe_t *recipe; } rmgui_recipe_part_t;
typedef struct rmgui_recipe_set { const rmgui_recipe_part_t *parts; size_t count; } rmgui_recipe_set_t;
/* Caller-owned intersections for contour steps. Other operations need none. */
typedef struct rmgui_recipe_scratch { rmgui_draw_crossing_t *crossings; size_t capacity; } rmgui_recipe_scratch_t;
/* Validate all active steps before painting. Return 0/-1; invalid input leaves
 * destination and ink unchanged. RECORD exhaustion latches on its stream and
 * prevents prefix replay. CPU image sources must not alias the destination.
 * ink may be NULL; otherwise INK selects it, with resolved text as default.
 * No allocation, retained scratch, or mutation of recipes/properties occurs. */
int rmgui_recipe_paint_to(rmgui_target_t *, const rmgui_recipe_t *,
    const rmgui_style_resolved_t *, const rmgui_style_ext_resolved_t *,
    rmgui_rect_t, rmgui_rect_t, rmgui_recipe_scratch_t *, rmgui_color_t *ink);
/* Bind borrowed recipe data to a registered class; validates tuple uniqueness
 * and state bits. NULL removes a binding. Failure leaves the registry intact. */
int rmgui_style_ext_bind_recipes(rmgui_style_ext_t *, size_t,
    const rmgui_recipe_set_t *);
/* Resolve a builtin geometry template and the registered class properties,
 * attaching its recipes to out. Resolved property storage and registry must
 * outlive out. Both outputs remain unchanged on refusal. For contour steps,
 * assign caller-owned intersections to out->recipe_scratch before painting. */
int rmgui_style_resolve_recipes(const rmgui_style_snapshot_t *,
    const rmgui_style_ext_t *, size_t, rmgui_style_class_t,
    rmgui_style_states_t, int, int, rmgui_style_ext_resolved_t *,
    rmgui_style_resolved_t *);
#endif
