/*
 * ui_widget.h — RMGui widget-face family surface (#781).
 *
 * Responsibility: declare the stateless face/chrome painters in ui_widget.c
 * and the editable text/scroll painters in ui_widget_entry.c, including the
 * two geometry primitives shared only across those units.
 *
 * State/authority owner: none. Every framebuffer, style, text span, layout,
 * scroll and chrome record is caller-owned and borrowed for the call.
 *
 * Dependencies: the tier-1 draw/render/style/kernel public types only.
 * Boundary: no globals, wm, ui_panel_t, runtime, SDL or product dependency.
 * client/tests/test_rmgui_boundary.sh enforces that tier-1 boundary.
 *
 * Provenance: the public painters moved from client/src/ui.c unchanged. #781
 * retained the general faces in ui_widget.c and moved the cohesive editable
 * text/scroll family to ui_widget_entry.c without changing this public API.
 */
#ifndef UI_WIDGET_H
#define UI_WIDGET_H

#include <stddef.h>

#include "draw.h"
#include "render.h"
#include "ui_style.h"
#include "uk_kernel.h"

/*
 * Ellipsize scratch for one row of text. The capacity is part of the painted
 * result (ui_style_ellipsize truncates to it), so it matches the value buffer
 * the dropdown host used before the move (uk_settings.h UK_SETTINGS_VALUE_CAP).
 */
#define UI_WIDGET_TEXT_CAP 96

/*
 * Longest single line these painters draw in one uifont call, excluding the
 * terminator. uifont has no length-bounded draw, so a line is copied out
 * before it is drawn; the bound is the longest text an editable field can
 * hold (uk_runtime_copy.h UK_RUNTIME_STRING_BYTES, asserted where a host
 * binds one) so no painted row is ever silently shortened.
 */
#define UI_WIDGET_LINE_CAP 4096

/*
 * The box model every face below obeys, stated ONCE so that a painter and
 * the node it paints cannot disagree about where the content goes.
 *
 * A face strokes itself INSIDE the rect it is handed, over the face colour,
 * so an element's content box is its rect inset by the padding the
 * declaration asks for plus that stroke. The kernel adds a node's declared
 * padding back to the intrinsic size it measures (uk_kernel.c uk_measure_node:
 * `*out_w = intrinsic_w + pad_l + pad_r + reserve_w`), so a host that
 * declares THESE insets as the node's padding gets the property the operator
 * asked for: padding GROWS the element and the content box stays the size of
 * the content. A host that declares something else — bare `pad_x` against a
 * face that also clears a stroke, or padding hand-added into `preferred_w`
 * while the node itself declares none — makes the kernel measure, wrap,
 * ellipsize, arrange and hit-test against a content box no painter uses, and
 * the content then leaves the rect it belongs to.
 *
 * The insets differ per CLASS because the faces differ, never per caller:
 * BUTTON clears its one-pixel stroke outside the padding (the box model
 * docs/rmgui-conformance-design.md T1 asserts), FIELD clears its declared
 * `border_w`, and the row/tab faces stroke under the padding their record
 * already carries.
 */
typedef struct { int x, y; } ui_widget_inset_t;
#define UI_WIDGET_STROKE_PX 1
ui_widget_inset_t ui_widget_face_inset(ui_style_class_t class_id,
                                       const ui_style_resolved_t *style);
/* `r` inset by `inset` on both axes. The result is always INSIDE `r`: an
 * inset wider than the rect yields an empty content box centred in it, never
 * a negative width whose centring arithmetic lands outside the element. */
uk_rect_t ui_widget_content_box(uk_rect_t r, ui_widget_inset_t inset);

/*
 * Family-private geometry seam used by both C units. Coordinates and extents
 * are framebuffer pixels; non-positive overlap returns a zero extent. The
 * function borrows both value rects, cannot fail, and allocates nothing.
 */
uk_rect_t ui_widget_intersection(uk_rect_t a, uk_rect_t b);

/*
 * Family-private clipped horizontal/rectangular rule painter. Coordinates,
 * width and height are framebuffer pixels; pixels outside `clip` are never
 * touched. `fb` remains caller-owned; callers provide valid storage. The
 * function has no return value or recoverable failure.
 */
void ui_widget_rule(Framebuffer *fb, int x, int y, int w, int h,
                    uk_rect_t clip, ui_style_color_t color);

/* Face + border of one resolved class/state record. */
void ui_widget_box(Framebuffer *fb, uk_rect_t r,
                   const ui_style_resolved_t *style);

/* One text run clipped to the intersection of a node rect and its clip rect. */
void ui_widget_text_clipped(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                            int x, int y, const char *text, int font_size,
                            ui_style_color_t color);

/*
 * Button face, then the label. The state SET comes from the record: PRESSED
 * shifts the label block one pixel down (the host's existing pixel) and
 * DISABLED composites `fill` over the face last. The stroke is reserved
 * OUTSIDE the padding (the HTML box model), so the content box is `r` inset
 * by pad + 1; the label is flowed through uk_text_flow_line at the content
 * width -- the same call and width the kernel measured the node with, so
 * line breaks agree by construction -- and each line is centred
 * horizontally with the block centred vertically.
 */
void ui_widget_button(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                      const ui_style_resolved_t *style, const char *text,
                      int font_size, int pad_x, int pad_y);

/*
 * Checkbox (radio == 0) or radio (radio != 0) indicator plus its label. The
 * indicator is filled iff the record's set holds SELECTED, and the label
 * takes the record's own text colour (for RADIO that is colors.text, or
 * colors.text_dim under DISABLED).
 */
void ui_widget_choice(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                      const ui_style_resolved_t *style, const char *text,
                      int font_size, int label_pad_y, int radio);

/* Integer slider: track, fill up to value/maximum, thumb. */
void ui_widget_slider(Framebuffer *fb, uk_rect_t r,
                      const ui_style_resolved_t *style, int value,
                      int maximum);

/*
 * Continuous slider with detent notches. Kept separate from ui_widget_slider
 * rather than folded into it: the two host bodies differ in painted pixels
 * (inclusive track width, notch column, focus-coloured thumb border), and this
 * move is required to change none of them.
 */
void ui_widget_slider_range(Framebuffer *fb, uk_rect_t r,
                            const ui_style_resolved_t *style, double value,
                            double minimum, double maximum,
                            const double *detents, size_t detent_count);

/*
 * Tab face: three (unselected: four) edges of the record's border colour,
 * which the resolver already set to `focus` under FOCUSED. SELECTED (from
 * the record's set) is what drops the bottom edge.
 */
void ui_widget_tab(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                   const ui_style_resolved_t *style, const char *text);

/*
 * The shelf a row of tabs sits on: one border_w-thick rule of the record's
 * border colour along `strip`'s bottom edge, interrupted under the selected
 * tab's rect. A row of tabs reads as tabs because of this rule plus the
 * selected tab's missing bottom edge; pass a zero-width `selected` for a
 * strip whose selection is off-screen.
 */
void ui_widget_tab_shelf(Framebuffer *fb, uk_rect_t strip, uk_rect_t clip,
                         const ui_style_resolved_t *style,
                         uk_rect_t selected);

/* List row face plus its label. */
void ui_widget_list_row(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                        const ui_style_resolved_t *style, const char *text,
                        int font_size);

/*
 * Dropdown closed row (chevron != 0) or option row. chevron_w is the already
 * scaled chevron reservation: scaling is the host's metric, the arrow itself
 * is this painter's.
 */
void ui_widget_dropdown_row(Framebuffer *fb, uk_rect_t r, uk_rect_t clip,
                            const ui_style_resolved_t *style,
                            const char *label, int chevron, int chevron_w,
                            ui_style_color_t chevron_color);
/*
 * The context menu vocabulary is part of the element: every host gets the
 * same actions and order instead of constructing a program-local popup.
 * The host resolves one CONTEXT_MENU record per action with that action's
 * combinable state set, plus one NORMAL record for the container.
 */
typedef enum {
    UI_WIDGET_CONTEXT_CUT,
    UI_WIDGET_CONTEXT_COPY,
    UI_WIDGET_CONTEXT_PASTE,
    UI_WIDGET_CONTEXT_SELECT_ALL,
    UI_WIDGET_CONTEXT_ACTION_COUNT
} ui_widget_context_action_t;

const char *ui_widget_context_action_label(ui_widget_context_action_t action);
void ui_widget_context_menu_measure(const ui_style_resolved_t *style,
                                    int *width, int *height);
uk_rect_t ui_widget_context_menu_action_rect(
    uk_rect_t menu, const ui_style_resolved_t *style,
    ui_widget_context_action_t action);
void ui_widget_context_menu(
    Framebuffer *fb, uk_rect_t menu, uk_rect_t clip,
    const ui_style_resolved_t *menu_style,
    const ui_style_resolved_t
        action_styles[UI_WIDGET_CONTEXT_ACTION_COUNT]);


/*
 * Scrollbar gutter and thumb for a kernel scroll state. Takes no style record:
 * the moved body paints fixed colours, and a style-driven scrollbar would be a
 * pixel change rather than a move.
 */
void ui_widget_scrollbar(Framebuffer *fb, const uk_scroll_t *scroll);

/*
 * The rows, selection and caret of one editable field, at the text origin
 * its host published. `flow` is the entry authority's own layout pass
 * (uk_textentry_layout_compute / _text): this painter re-wraps nothing and
 * re-measures nothing but the selection's own x offsets. Selection is the
 * inversion those pixels have always been; `sel_end <= sel_start` means no
 * selection, and `caret_visible` is the host's blink decision.
 */
void ui_widget_field_text(Framebuffer *fb, int text_x, int text_y,
                          uk_rect_t clip, const char *text,
                          const uk_textentry_layout_t *flow,
                          int line_height, int font_px,
                          ui_style_color_t color, size_t sel_start,
                          size_t sel_end, int caret_visible);

/*
 * The ONE overflow pass every editable field in the client shares. The
 * caller supplies the metrics its arranged box implies; this flows the text
 * at that full width and, when the rows overflow the box, reserves the
 * UK_SCROLLBAR_WIDTH gutter its scrollbar occupies and flows again --
 * exactly how a scroll container decides its bar from content measured at
 * the full width (uk_kernel.c arrange_scroll). Narrowing can only add rows,
 * so a field that overflows at the full width still overflows in the
 * gutter's shadow: the decision is a pure function of the text and cannot
 * oscillate. `metrics` is updated in place, so one call serves the painter,
 * the hit test, a drag and the wheel with the same width.
 *
 * `entry` is the authority for a field being edited; pass NULL to flow
 * borrowed bytes. Returns 0 on success, -1 when the flow failed.
 */
int ui_widget_field_flow(const uk_textentry_t *entry, const char *text,
                         size_t length, size_t caret,
                         uk_textentry_metrics_t *metrics,
                         uk_textentry_layout_t *flow);

/*
 * The overflow affordance for one editable field. Geometry is the desktop's
 * ONE scroll model (uk_scroll_model_layout) over the entry authority's own
 * flow -- rows are the unit, `line_height` the scale -- laid out in the
 * UK_SCROLLBAR_WIDTH gutter at `box`'s right edge, where `box` is the
 * field's visible row box: text origin, full inner width, visible rows.
 * Returns 1 when the field overflows its visible rows, which is the only
 * state that has a bar, and otherwise 0 with `out` zeroed. One arrangement
 * feeds all three consumers: ui_widget_scrollbar above paints it,
 * uk_scroll_model_hit_test routes a press to it, and the row below turns
 * that press into the window the entry authority should show.
 */
int ui_widget_field_scroll(uk_rect_t box, const uk_textentry_layout_t *flow,
                           int line_height, uk_scroll_t *out);

/*
 * The row a pointer inside the affordance asks to see first: the same
 * absolute thumb placement uk_scroll_model_pointer performs for a track
 * press, expressed in the rows uk_textentry_scroll_rows moves by. Routing
 * is by the bar's x band alone, so a drag that runs off either end still
 * pins the window there instead of dropping the gesture. Returns -1 when
 * the point is outside that band or the bar carries no geometry.
 */
int ui_widget_field_scroll_row(const uk_scroll_t *bar, int line_height,
                               int x, int y);

/*
 * One text node exactly as the kernel published it: the measured prefix
 * (plus U+2026 when the node was ellipsized) when `text_truncated`, and
 * otherwise every wrapped line at the node's own flow width. Painters never
 * re-fit: this is the one place a bounded text node becomes pixels.
 */
void ui_widget_paragraph(Framebuffer *fb, const uk_layout_node_t *node,
                         const char *text, int font_px,
                         ui_style_color_t color);

/*
 * Shell window chrome for one arranged uk_chrome_window_t: outer and inner
 * frame, the title gradient and label, and the close/minimize faces with
 * their bevels and glyphs. The card-chrome arm stays with the host that owns
 * card windows; everything here is style plus arranged geometry.
 */
void ui_widget_window_frame(Framebuffer *fb,
                            const uk_chrome_window_t *chrome,
                            const ui_style_resolved_t *t, const char *title,
                            int font_px);

/*
 * The chrome declaration a WINDOW_FRAME record implies: every metric
 * uk_chrome_catalog needs that comes from the style, plus the four the host
 * owns (taskbar height, measured clock label, cursor extent). The tray slot
 * count, window and taskbar counts, desktop rect and cursor position stay
 * the caller's: they are not style. This is the ONE style->chrome mapping.
 */
void ui_widget_chrome_metrics(const ui_style_resolved_t *t, int taskbar_h,
                              int clock_label_w, int cursor_w, int cursor_h,
                              uk_chrome_metrics_t *out);

/* The frame painter's two conversions, shared with the host's taskbar
 * gradient: a draw.h gradient stop, and the 3-byte RGB view draw_bevel_*
 * takes. */
draw_vgrad_stop_t ui_widget_vgrad_stop(int row, ui_style_color_t color);
const uint8_t *ui_widget_rgb3(const ui_style_color_t *color);

#endif /* UI_WIDGET_H */
