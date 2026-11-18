# toast.h contracts

Caller-owned transient notification queue, integer time and reflow.

## `rmgui_toast_severity_t`

Severity chooses one caller-resolved extension style.

## `rmgui_toast_corner_t`

Stack origin; queued notifications enter at the origin after promotion.

## `rmgui_toast_item_t`

Borrowed message/action strings; timeout_ms=0 persists until dismissed.
id is nonzero and &lt;=INT_MAX, unique within the queue. Other fields private.

## `rmgui_toast_t`

Zero-initialize or init. Entries [0,count) are FIFO; only the first
max_visible age or paint. Capacity has no library-imposed bound. Geometry
and durations are caller configuration: width/height&gt;0, gap&gt;=0,
reflow_ms bounds each damped-spring transition (0 snaps); reduced_motion
also snaps. Q16 stack extents are limited to 32767 pixels. Arrange refuses
larger extents unchanged.

## `rmgui_toast_init`

Bind caller slots; max_visible&gt;0 &lt;=capacity. 0 or -1 for invalid/NULL
arguments, unchanged. Defaults: top right, 300x64, 8 gap, 180ms reflow.

## `rmgui_toast_enqueue`

Append a borrowed notification; duplicates/full/invalid return -1 without
mutation. Queue overflow never evicts an existing notification.

## `rmgui_toast_dismiss`

Remove id and compact remaining FIFO items. 0, or -1 missing/invalid.

## `rmgui_toast_arrange`

Set stack viewport/reflow targets. Width/height must fit viewport and Q16
stack extent. 0 or -1 invalid, unchanged. Call after queue/config changes.

## `rmgui_toast_step`

Advance visible unhovered timers and damped-spring reflow; expired
items dismiss. Newly promoted items do not consume the current dt. Returns
1 changed, 0 quiet, -1 invalid configuration (unchanged).

## `rmgui_toast_rect`

Visible item's current rect; -1 for NULL/queued/out of bounds, unchanged.

## `rmgui_toast_input`

Hover pauses timeout. Rightmost height-wide region dismisses; the adjacent
width 2*height region activates action, if present. Press/release or focused
ENTER activates, DELETE/ESC dismiss. Keyboard item is supplied by caller
focus routing. ACTION/CANCEL value is id. NULL yields zero result.

## `rmgui_toast_paint_to`

Paint visible stack with four severity extension styles. CPU/RECORD parity;
prepare borrowed message/action glyphs before RECORD. No allocation.

## `rmgui_toast_paint`

CPU equivalent.

## `rmgui_toast_style_register`

Register extension class "toast": background,text,border COLOR properties.
Hosts author per-state overlays and severity styles; no builtin class added.

## `rmgui_a11y_from_toast`

ERROR/WARNING are assertive ALERT; others polite STATUS. Queued items are
HIDDEN. 0 or -1 invalid arguments/item, out unchanged.
