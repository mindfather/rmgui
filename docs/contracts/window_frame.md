# window_frame.h contracts

window_frame.h — the window frame element (one window's chrome: arrange,
measure, paint, control input, move/resize drag) and the desktop chrome
catalog a shell host arranges its taskbar, tray, clock, cursor and windows
with. Every rectangle and resolved metric is in device pixels, half-open
on its right and bottom edges.

## `rmgui_window_frame_control_t`

A window control; NONE is 0 so a zeroed rmgui_window_frame_t holds none.

## `RMGUI_WINDOW_FRAME_CLOSE`

Caption control/capability bits. MAXIMIZABLE without RESIZABLE displays
a disabled maximize control; unknown bits are invalid.

## `rmgui_window_frame_kind_t`

Chrome of one declared window: framed shell window, or rounded card.

## `rmgui_window_frame_metrics_t`

Chrome metrics are device pixels, except explicitly named percentages and
selectors. Window offsets are from the frame's top-left, desktop offsets
from the desktop's top-left; card percentages scale actual card dimensions.
controls_order is exterior-to-interior: 0 close/minimize/maximize,
1 close/maximize/minimize, 2 minimize/maximize/close,
3 minimize/close/maximize, 4 maximize/minimize/close,
5 maximize/close/minimize. Omitted controls are removed before counting
gaps; the final control contributes no gap. RESTORE uses MAXIMIZE's slot.
controls_side=0 places right-to-left, 1 left-to-right.

## `rmgui_window_frame_metrics_t.border_width`

frame edge thickness, &gt; 0

## `rmgui_window_frame_metrics_t.inner_border_inset`

inner outline inset, &gt; 0

## `rmgui_window_frame_metrics_t.title_height`

title bar height, &gt; 0

## `rmgui_window_frame_metrics_t.content_top`

content top offset, &gt;= border_width + title_height

## `rmgui_window_frame_metrics_t.title_button_width`, `rmgui_window_frame_metrics_t.title_button_height`

each control size, &gt; 0

## `rmgui_window_frame_metrics_t.title_button_margin_right`

chosen outside edge to controls, &gt;= 0

## `rmgui_window_frame_metrics_t.title_button_top`

control top offset, &gt;= 0

## `rmgui_window_frame_metrics_t.title_button_bevel_width`

face inset, twice &lt;= button dimensions

## `rmgui_window_frame_metrics_t.card_close_margin_right_pct`

0..100% of actual card width

## `rmgui_window_frame_metrics_t.card_close_size_pct`

1..100% of actual card height

## `rmgui_window_frame_metrics_t.title_button_gap`

gap between controls, &gt;= 0

## `rmgui_window_frame_metrics_t.resize_corner_size`

corner resize grip, &gt; 0

## `rmgui_window_frame_metrics_t.resize_edge_width`

edge resize band, &gt; 0

## `rmgui_window_frame_metrics_t.title_label_top`

label top offset, &gt;= 0

## `rmgui_window_frame_metrics_t.font_height`

label line height, &gt; 0

## `rmgui_window_frame_metrics_t.taskbar_top`, `rmgui_window_frame_metrics_t.taskbar_height`

band offset and height, &gt;= 0; height 0 declares
no band: its cells, tray and clock stay empty

## `rmgui_window_frame_metrics_t.taskbar_buttons_left`

first taskbar cell offset, &gt;= 0

## `rmgui_window_frame_metrics_t.taskbar_button_gap`

gap after each taskbar cell, &gt;= 0

## `rmgui_window_frame_metrics_t.taskbar_button_padding_x`

taskbar and clock label inset, &gt;= 0

## `rmgui_window_frame_metrics_t.tray_cell_width`

tray cell width, &gt;= 0

## `rmgui_window_frame_metrics_t.clock_min_width`, `rmgui_window_frame_metrics_t.clock_margin_right`

clock cell minimum and right margin, &gt;= 0

## `rmgui_window_frame_metrics_t.clock_label_width`

measured clock label width, &gt;= 0

## `rmgui_window_frame_metrics_t.start_orb`

offset from taskbar origin; w, h &gt;= 0

## `rmgui_window_frame_metrics_t.cursor_width`, `rmgui_window_frame_metrics_t.cursor_height`

cursor sprite dimensions, &gt; 0

## `rmgui_window_frame_metrics_t.tray_count`

caller-supplied tray array count

## `rmgui_window_frame_metrics_t.controls_side`, `rmgui_window_frame_metrics_t.controls_order`

0 right/1 left; order table 0..5

## `rmgui_window_frame_metrics_t.close_size`, `rmgui_window_frame_metrics_t.minimize_size`, `rmgui_window_frame_metrics_t.maximize_size`

0 inherits width/height

## `rmgui_window_frame_metrics_t.close_gap`, `rmgui_window_frame_metrics_t.minimize_gap`, `rmgui_window_frame_metrics_t.maximize_gap`

-1 inherits button gap

## `rmgui_window_frame_metrics_t.title_alignment`

0 frame-centred then clamped, 1 free-interval left

## `rmgui_window_frame_metrics_t.opening_radius`

content opening corner radius, 0..256; 0 keeps the opening square

## `rmgui_window_frame_window_decl_t`

One declared window of a catalog.

## `rmgui_window_frame_window_decl_t.frame`

outer frame; w, h &gt;= 0

## `rmgui_window_frame_window_decl_t.title_label_w`

measured title width, &gt;= 0

## `rmgui_window_frame_window_decl_t.taskbar_desired_w`

taskbar cell width wanted, &gt;= taskbar_min_w

## `rmgui_window_frame_window_decl_t.taskbar_min_w`

taskbar cell width floor, &gt;= 0

## `rmgui_window_frame_window_decl_t.min_content_w`, `rmgui_window_frame_window_decl_t.min_content_h`

content minimum, &gt;= 0

## `rmgui_window_frame_window_decl_t.flags`, `rmgui_window_frame_window_decl_t.maximized`

Maximized is 0/1 and requires RESIZABLE|MAXIMIZABLE. CARD rejects
MAXIMIZABLE and keeps only its optional close control.

## `rmgui_window_frame_decl_t`

A desktop declaration: windows[0..window_count) are arranged, the first
taskbar_count of them also get taskbar cells.

## `rmgui_window_frame_decl_t.desktop`

w, h &gt; 0

## `rmgui_window_frame_decl_t.windows`

borrowed declarations

## `rmgui_window_frame_decl_t.window_count`

declaration array length

## `rmgui_window_frame_decl_t.taskbar_count`

&lt;= window_count

## `rmgui_window_frame_window_t`

One arranged window. Absent control rectangles and unavailable resize
bands are empty. title_label is fitted to the free title interval.
control_group bounds present controls including gaps; RESTORE uses the
maximize rectangles. CARD keeps frame/content, optional close and drag
geometry, with empty title/minimize/maximize rects and nonzero card_radius.

## `rmgui_window_frame_window_t.resize_lt`, `rmgui_window_frame_window_t.resize_rt`, `rmgui_window_frame_window_t.resize_lb`, `rmgui_window_frame_window_t.resize_rb`

corner grips

## `rmgui_window_frame_window_t.resize_l`, `rmgui_window_frame_window_t.resize_t`, `rmgui_window_frame_window_t.resize_r`, `rmgui_window_frame_window_t.resize_b`

edge bands

## `rmgui_window_frame_window_t.min_frame_w`, `rmgui_window_frame_window_t.min_frame_h`

frame size that holds the content minimum

## `rmgui_window_frame_window_t.card_radius`

nonzero only for CARD chrome

## `rmgui_window_frame_window_t.opening_radius`

metrics opening_radius clamped to half the content's smaller side; 0 for
CARD. Hosts round content and any effect behind it at this radius.

## `rmgui_window_frame_catalog_t`

An arranged desktop. Taskbar cells beyond the visible ones and tray cells
beyond the visible ones are zero-width at their declared position, so
indices keep mapping to declarations. The host supplies windows, three
parallel taskbar arrays, and tray_cells with their respective capacities.
Arrays must not overlap declarations, out, or one another and remain
alive until the catalog is retired. Capacities need cover only declared
counts. Counts above INT_MAX are refused (integer geometry ceiling).

## `rmgui_window_frame_t`

Retained control state of one window; zero-initialised is the initial
state. The host sets or clears RMGUI_STYLE_STATE_DISABLED in `states`.

## `rmgui_window_frame_t.hover`

control under the pointer (rmgui_window_frame_control_t)

## `rmgui_window_frame_t.pressed`

control the held press began on

## `rmgui_window_frame_t.capture`

1 while a press that began inside the frame is held

## `rmgui_window_frame_t.states`

HOVER/PRESSED/FOCUSED (input), DISABLED (host)

## `rmgui_window_frame_t.group_hover`

Pointer inside control_group, including gaps.

## `rmgui_window_frame_part_t`

A part of an arranged window the pointer can drag: the drag handle moves the
frame, a corner grip or edge band resizes it. RESIZE_* follow the resize_*
rects of rmgui_window_frame_window_t. NONE is 0 so a zeroed drag is idle.

## `rmgui_window_frame_drag_t`

One pointer drag of a window, caller-owned; zero-initialised is idle.
Written only by rmgui_window_frame_drag.

## `rmgui_window_frame_drag_t.part`

held part; NONE while idle

## `rmgui_window_frame_drag_t.grab_x`, `rmgui_window_frame_drag_t.grab_y`

pointer at the press

## `rmgui_window_frame_drag_t.start`

frame at the press

## `rmgui_window_frame_catalog`

Arranges a whole desktop. When taskbar cells, tray and clock do not fit,
cells first shrink to their minimum, then tray cells drop from the end,
then the clock, then trailing cells. Returns 0, or -1 (*out unchanged)
when an argument is NULL, a declared value is outside its documented
range, storage is NULL or insufficient, a window is smaller than its chrome, or a rect overflows int.

## `rmgui_window_frame_arrange`

Arranges one STANDARD window at `frame` with the chrome metrics the
WINDOW record `rs` implies and a `title_label_w` wide title. flags selects
present controls/capabilities; maximized is 0/1 and requires RESIZABLE and
MAXIMIZABLE. No resize bands exist if not resizable or if maximized.
Returns 0, or -1 (*out unchanged) for NULL, invalid flags/state/metrics,
negative title_label_w, overflow, or a frame smaller than its chrome.

## `rmgui_window_frame_measure`

Smallest frame rmgui_window_frame_arrange accepts whose content holds
`content_min` and whose title bar shows a `title_label_w` wide title whole
between the frame edge and the controls selected by flags, assuming not
maximized. Negative dimensions count as 0; NULL rs or invalid flags
returns {0, 0}.

## `rmgui_window_frame_paint`

Paints STANDARD chrome of an arranged window: outer and inner outlines,
the title gradient, `title` (NULL: none) in `font` cut with "..." to
title_label's width and kept inside its free interval, and each present
control (face, bevel and glyph). self=NULL selects normal interaction;
otherwise hover/press are per control. rs DISABLED/INACTIVE remain
orthogonal; glyph-hover-only uses group_hover or rs FOCUSED. group_hover
supplies HOVER to every glyph query without changing the other faces.
A ROLE_RAMP title selects scheme TEXT or BACKGROUND ink by contrast to its
center source sample; other titles retain rs-&gt;text. Body ink is unchanged.
A CARD paints nothing. No pixel outside window-&gt;frame intersect clip is
written. NULL fb/rs/window paints nothing; NULL font paints no title.

With opening_radius &gt; 0 the content opening's corners are rounded. Each
bottom corner re-lays the bands beside and below the content around the
opening's arc out to the frame's edges, closing on the face's
rs-&gt;corner_radius; each top corner re-lays the title bar rows above the
content corner, leaving the side bands straight. The bands are the frame's
own paint, read from its straight edges, so strokes and bevels follow the
curve with any skin. In each corner, pixels the content's rounded rect
(content, opening_radius) covers whole are left untouched, and pixels it
covers in part are painted whole, under content composited through that
rect; everywhere else the paint is the square opening's.

## `rmgui_window_frame_paint_to`

Explicit destination STANDARD chrome, preserving CPU geometry and order.
RECORD titles require prepared glyphs, including "..."; sheets remain
immutable until submit/discard. No allocation; stream failures latch.
A rounded opening's corners are snapshotted into the payload as nearest
composites, at most (64 + opening_radius)^2 * 4 bytes per corner.

## `rmgui_window_frame_activate`

Activate a present control using the same validation as pointer release.
ACTION carries its control (MAXIMIZE becomes RESTORE when maximized).
Disabled whole window/capability returns consumed REFUSED; inactive alone
remains actionable. NULL, invalid or absent control returns NONE.
Hosts route Enter/Space from their own logical caption focus targets.

## `rmgui_window_frame_shadow_bounds`

Conservative device bounds of the offset/inset rounded shadow plus glow.
Transparent shadow or NULL arguments return an empty rect; overflow is
clamped. Damage unions old/new shadow bounds with old/new frame bounds.

## `rmgui_window_frame_paint_shadow`

Paint WINDOW/SHADOW over shadow_bounds when bound; otherwise paint the
shadow silhouette fill and outer glow. Clipped to fb and clip, before
host body and frame paint. NULL or transparent shadow paints nothing.
No allocation or pixels outside shadow_bounds are permitted.

## `rmgui_window_frame_paint_shadow_to`

Explicit shadow destination; skin dispatch precedes the procedural shadow.
RECORD pins skin sheets and appends bounded commands; failures latch.

## `rmgui_window_frame_paint_opening`

Lay the rounded opening's corners over content painted since the frame:
inside window-&gt;content, each corner pixel of the frame at 256 - c of the
content's rounded rect coverage c (draw.h's sample count), so square content
takes the anti-aliased corners rmgui_window_frame_paint drew. Translucent
bands show that content beneath; composite such content instead through
rmgui_fb_composite_to with rounded_mask content and radius opening_radius,
which the frame's corners already lie under. Square opening, CARD or NULL
arguments paint nothing. No pixel outside content intersect clip is written.

## `rmgui_window_frame_paint_opening_to`

Explicit destination; RECORD snapshots corners as rmgui_window_frame_paint_to
does. No allocation; stream failures latch.

## `rmgui_window_frame_input`

Applies one event to an arranged window. A press inside the frame holds
the pointer (PRESSED while it stays inside the frame); releasing it over
the control the press began on returns ACTION, value = that
rmgui_window_frame_control_t through activate. group_hover includes gaps.
Keys are host-owned. Disabled whole/capability presses return consumed
REFUSED without capture/action; INACTIVE alone remains actionable.
Rearrangement removing the captured control cancels it on the next input.
self, window or in NULL returns NONE.

## `rmgui_window_frame_metrics`

Fills `out` from a WINDOW and a DESKTOP resolved record, plus the host's
taskbar height, measured clock label width and cursor size; tray_count is
0. NULL window, desktop or out writes nothing. The host sizes are pixel
dimensions and must not be scaled again. title_button_top equals
title_label_top unless the record's title_button_alignment is 1: then it
centres the band of the tallest control in the title bar, and the same inset
is added to title_button_margin_right.

## `rmgui_window_frame_part_at`

The part under (x, y): NONE over any present control, even a disabled one,
else corner grip, edge band, MOVE over drag_handle, else NONE.
window NULL returns NONE.

## `rmgui_window_frame_drag`

Applies one pointer event to a drag of `window`. PRESS on a part (see
rmgui_window_frame_part_at) starts a drag: consumed and captured; a PRESS
while a drag is held is consumed and changes nothing. MOVE or RELEASE while
one is held writes *out_frame: the frame at the press moved (MOVE) or with
the grabbed edges moved (RESIZE_*) by the pointer's travel since the press.
A moving edge stops where the frame would be narrower or lower than
min_size (negative counts as 0) or leave `bounds`, and never travels
further past a limit its start already crossed; a moved frame is kept
inside bounds (its top-left wins when it is larger). A frame that would not
fit int is written as window-&gt;frame. Returns CHANGE, value = the part, when
*out_frame differs from window-&gt;frame, else NONE. RELEASE and LEAVE end the
drag (consumed). Other events, and a press off every part, are not
consumed and leave *out_frame unwritten. Call it beside
rmgui_window_frame_input with the same event; a host skips it for a
DISABLED window. self, window, in or out_frame NULL, or bounds with w or
h &lt;= 0, returns NONE and writes nothing.
