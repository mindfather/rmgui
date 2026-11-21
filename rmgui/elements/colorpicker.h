#ifndef RMGUI_COLORPICKER_H
#define RMGUI_COLORPICKER_H
#include "field.h"
#include "style_ext.h"
#include "a11y_types.h"
#include "ui_context.h"

typedef struct { uint16_t h, s, v; uint8_t a; } rmgui_colorpicker_hsva_t;
int rmgui_colorpicker_rgb_to_hsv(rmgui_color_t, rmgui_colorpicker_hsva_t *out);
int rmgui_colorpicker_hsv_to_rgb(rmgui_colorpicker_hsva_t, rmgui_color_t *out);

typedef enum {
    RMGUI_COLORPICKER_HUE, RMGUI_COLORPICKER_SATURATION,
    RMGUI_COLORPICKER_VALUE, RMGUI_COLORPICKER_ALPHA, RMGUI_COLORPICKER_EYEDROPPER
} rmgui_colorpicker_component_t;
#define RMGUI_COLORPICKER_SWATCH_BASE 5u
#define RMGUI_COLORPICKER_NONE SIZE_MAX
#define RMGUI_COLORPICKER_ACTION_EYEDROPPER 1

typedef enum {
    RMGUI_COLORPICKER_FIELD_HEX, RMGUI_COLORPICKER_FIELD_R,
    RMGUI_COLORPICKER_FIELD_G, RMGUI_COLORPICKER_FIELD_B,
    RMGUI_COLORPICKER_FIELD_H, RMGUI_COLORPICKER_FIELD_S,
    RMGUI_COLORPICKER_FIELD_V, RMGUI_COLORPICKER_FIELD_A,
    RMGUI_COLORPICKER_FIELD_COUNT
} rmgui_colorpicker_field_id_t;
typedef struct {
    rmgui_field_t field[RMGUI_COLORPICKER_FIELD_COUNT];
    rmgui_field_layout_t layout[RMGUI_COLORPICKER_FIELD_COUNT];
} rmgui_colorpicker_fields_t;

typedef struct {
    rmgui_color_t rgba;
    rmgui_colorpicker_hsva_t hsva;
    const rmgui_color_t *palette;
    size_t palette_count;
    rmgui_color_t *recent;
    size_t recent_capacity, recent_count, recent_next;
    size_t focus, capture;
    uint8_t states;
    const rmgui_host_t *host;
    rmgui_colorpicker_fields_t *fields;
} rmgui_colorpicker_t;

/** A picker with a borrowed device-resolved extension style and, when
 * component fields are bound, a borrowed device-resolved text field style. */
typedef struct {
    rmgui_colorpicker_t state;
    const rmgui_style_ext_resolved_t *style;
    const rmgui_style_resolved_t *field_style;
} rmgui_colorpicker_view_t;

/** Draw the picker, excluding the optional fields. Returns -1 for invalid
 * arguments or style, otherwise 0; paint failures latch on the target. */
int rmgui_colorpicker_draw(const rmgui_ui_t *, const rmgui_colorpicker_view_t *, rmgui_rect_t);
/** Route one event to the picker with its bound style. Invalid arguments
 * produce an empty result. The host still handles eyedropper actions. */
rmgui_input_result_t rmgui_colorpicker_event(rmgui_colorpicker_view_t *,
    rmgui_rect_t, const rmgui_input_t *);
/** Route one event to a bound component field using its current metrics and
 * box. Invalid arguments produce an empty result. The host owns routing. */
rmgui_input_result_t rmgui_colorpicker_field_event(rmgui_colorpicker_view_t *,
    size_t field, const rmgui_field_metrics_t *, rmgui_rect_t, const rmgui_input_t *);
/** Stage the laid-out component fields before recording. CPU targets need no
 * staging. Returns 0 on success or -1 on error. */
int rmgui_colorpicker_fields_prepare(const rmgui_ui_t *, const rmgui_colorpicker_view_t *);
/** Draw the bound and laid-out component fields using caller-owned boxes in
 * component order. A NULL font omits the fields. Returns -1 for invalid
 * arguments, otherwise 0; paint failures latch on the target. */
int rmgui_colorpicker_fields_draw(const rmgui_ui_t *, const rmgui_colorpicker_view_t *,
    const rmgui_rect_t rects[RMGUI_COLORPICKER_FIELD_COUNT], rmgui_field_caret_t);

int rmgui_colorpicker_init(rmgui_colorpicker_t *, rmgui_color_t,
    const rmgui_color_t *palette, size_t palette_count,
    rmgui_color_t *recent, size_t recent_capacity);
int rmgui_colorpicker_set_rgba(rmgui_colorpicker_t *, rmgui_color_t);
int rmgui_colorpicker_set_hsva(rmgui_colorpicker_t *, rmgui_colorpicker_hsva_t);
int rmgui_colorpicker_remember(rmgui_colorpicker_t *);
int rmgui_colorpicker_recent(const rmgui_colorpicker_t *, size_t newest_index,
    rmgui_color_t *out);
int rmgui_colorpicker_choose(rmgui_colorpicker_t *, int recent, size_t index);

int rmgui_colorpicker_bind_fields(rmgui_colorpicker_t *,
    rmgui_colorpicker_fields_t *, char *const storage[RMGUI_COLORPICKER_FIELD_COUNT],
    const size_t capacity[RMGUI_COLORPICKER_FIELD_COUNT]);
int rmgui_colorpicker_fields_sync(rmgui_colorpicker_t *);
int rmgui_colorpicker_field_commit(rmgui_colorpicker_t *, size_t field);
rmgui_input_result_t rmgui_colorpicker_field_input(rmgui_colorpicker_t *,
    size_t field, const rmgui_field_metrics_t *, const rmgui_style_resolved_t *, rmgui_rect_t,
    const rmgui_input_t *);
int rmgui_colorpicker_fields_layout(rmgui_colorpicker_t *,
    const rmgui_field_metrics_t *, const rmgui_style_resolved_t *,
    const rmgui_rect_t rects[RMGUI_COLORPICKER_FIELD_COUNT]);
void rmgui_colorpicker_fields_paint_to(rmgui_target_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, const rmgui_colorpicker_t *,
    const rmgui_rect_t rects[RMGUI_COLORPICKER_FIELD_COUNT], rmgui_rect_t clip,
    rmgui_field_caret_t);
void rmgui_colorpicker_fields_paint(rmgui_fb_t *, rmgui_font_t *,
    const rmgui_style_resolved_t *, const rmgui_colorpicker_t *,
    const rmgui_rect_t rects[RMGUI_COLORPICKER_FIELD_COUNT], rmgui_rect_t clip,
    rmgui_field_caret_t);

#define RMGUI_COLORPICKER_STYLE_PROPERTIES 9u
int rmgui_colorpicker_style_register(rmgui_style_ext_t *, size_t *class_id);
typedef struct { rmgui_rect_t sv, hue, alpha, palette, recent, eyedropper; }
    rmgui_colorpicker_geometry_t;
int rmgui_colorpicker_geometry(const rmgui_style_ext_resolved_t *,
    rmgui_rect_t, rmgui_colorpicker_geometry_t *out);
void rmgui_colorpicker_paint_to(rmgui_target_t *,
    const rmgui_style_ext_resolved_t *, rmgui_rect_t, rmgui_rect_t clip,
    const rmgui_colorpicker_t *);
void rmgui_colorpicker_paint(rmgui_fb_t *,
    const rmgui_style_ext_resolved_t *, rmgui_rect_t, rmgui_rect_t clip,
    const rmgui_colorpicker_t *);
rmgui_input_result_t rmgui_colorpicker_input(rmgui_colorpicker_t *,
    const rmgui_style_ext_resolved_t *, rmgui_rect_t, const rmgui_input_t *);
int rmgui_a11y_from_colorpicker(const rmgui_colorpicker_t *, size_t component,
    const char *name, rmgui_a11y_record_t *out);
int rmgui_colorpicker_accessibility_action(rmgui_colorpicker_t *, size_t component,
    int operation, int64_t value, rmgui_input_result_t *out);
#endif
