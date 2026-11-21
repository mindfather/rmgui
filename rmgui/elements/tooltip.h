#ifndef RMGUI_TOOLTIP_H
#define RMGUI_TOOLTIP_H
#include <stdint.h>
#include "input.h"
#include "paint.h"
#include "style_ext.h"
#include "ui_context.h"

typedef enum { RMGUI_TOOLTIP_TOP, RMGUI_TOOLTIP_BOTTOM,
    RMGUI_TOOLTIP_LEFT, RMGUI_TOOLTIP_RIGHT } rmgui_tooltip_side_t;
typedef struct { uint8_t pointer, focus, blocked; } rmgui_tooltip_t;
typedef struct {
    rmgui_tooltip_t *active;
    uint32_t delay_ms, hide_ms, warm_ms, remaining_ms, warm_remaining_ms;
    uint8_t visible, hiding;
} rmgui_tooltip_group_t;
typedef struct {
    rmgui_rect_t rect, content, arrow;
    rmgui_tooltip_side_t side;
} rmgui_tooltip_placement_t;
int rmgui_tooltip_group_init(rmgui_tooltip_group_t *, uint32_t delay_ms,
    uint32_t hide_ms, uint32_t warm_ms);
int rmgui_tooltip_input(rmgui_tooltip_group_t *, rmgui_tooltip_t *,
    rmgui_rect_t anchor, const rmgui_input_t *);
int rmgui_tooltip_step(rmgui_tooltip_group_t *, uint32_t dt_ms);
int rmgui_tooltip_visible(const rmgui_tooltip_group_t *, const rmgui_tooltip_t *);
int rmgui_tooltip_place(rmgui_rect_t anchor, rmgui_rect_t bounds,
    rmgui_size_t size, rmgui_tooltip_side_t preferred, int gap,
    int arrow_size, int padding, rmgui_tooltip_placement_t *out);
typedef void (*rmgui_tooltip_content_fn)(rmgui_target_t *, rmgui_rect_t content,
    rmgui_rect_t clip, void *user);
void rmgui_tooltip_paint_to(rmgui_target_t *,
    const rmgui_style_ext_resolved_t *, const rmgui_tooltip_placement_t *,
    rmgui_rect_t clip, rmgui_tooltip_content_fn, void *user);
void rmgui_tooltip_paint(rmgui_fb_t *, const rmgui_style_ext_resolved_t *,
    const rmgui_tooltip_placement_t *, rmgui_rect_t clip,
    rmgui_tooltip_content_fn, void *user);

/** A zero-initialized tooltip state, its borrowed timing group, and optional content hook.
 * Keep the view at a stable address while the group references its state. */
typedef struct {
    rmgui_tooltip_t state;
    rmgui_tooltip_group_t *group;
    rmgui_tooltip_content_fn content;
    void *user;
} rmgui_tooltip_view_t;

/** Route one event for the host-supplied anchor. Returns 1 on change, 0 on no change,
 * or -1 for invalid arguments. Use rmgui_tooltip_step to advance the shared clock. */
int rmgui_tooltip_event(rmgui_tooltip_view_t *tooltip, rmgui_rect_t anchor,
    const rmgui_input_t *event);

/** Draw a visible tooltip using a placement from rmgui_tooltip_place and a resolved extension
 * style. A hidden tooltip returns 0 without using the placement or style.
 * The host stages any glyphs used by the content hook before recording.
 * Returns -1 for invalid arguments or style, otherwise 0; paint errors latch on the target. */
int rmgui_tooltip_draw(const rmgui_ui_t *ui, const rmgui_tooltip_view_t *tooltip,
    const rmgui_style_ext_resolved_t *style, const rmgui_tooltip_placement_t *placement);
#endif
