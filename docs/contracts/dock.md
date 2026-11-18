# dock.h contracts

Caller-owned, capacity-defined docking tree. Rectangles are logical pixels.

## `RMGUI_DOCK_NONE`

No node, or append when passed as a tab insertion index.

## `rmgui_dock_placement_t`

A window's destination; split directions are relative to target's group.

## `rmgui_dock_kind_t`

Node interpretation: horizontal splits place first left of second.

## `rmgui_dock_node_t`

A node's retained identity and latest arranged geometry. Read with node().

## `rmgui_dock_node_t.ratio`

First child's share, in thousandths (0..1000).

## `rmgui_dock_node_t.ids`

borrowed node-local tab storage

## `rmgui_dock_node_t.z`

Floating stacking order; greatest is frontmost.

## `rmgui_dock_node_t.frame`

Exact floating frame, unaffected by clipping.

## `rmgui_dock_node_t.rect`, `rmgui_dock_node_t.strip`, `rmgui_dock_node_t.content`, `rmgui_dock_node_t.splitter`

Arranged, viewport-clipped.

## `rmgui_dock_node_t.allocation`

Unclipped traversal geometry.

## `rmgui_dock_node_t.minimum`

Arranged subtree minimum.

## `rmgui_dock_window_t`

One window's membership, allocated content before chrome, per-ID aspect
lock, and latest arranged tab (zero rectangle for a singleton).

## `rmgui_dock_window_t.aspect_width`, `rmgui_dock_window_t.aspect_height`

Zero/zero means unlocked.

## `rmgui_dock_preview_t`

A potential drag destination; valid only while model generation is unchanged.

## `rmgui_dock_aspect_t`

Caller-owned per-window aspect-lock storage, initialized by dock_init.

## `rmgui_dock_t`

Retained model and geometry; fields are read-only to callers. Initialize
before any other operation and mutate only through this API.

## `rmgui_dock_init`

Reset an empty root using caller-owned nodes, aspects[window_capacity],
and ids[id_capacity]. Each node borrows window_capacity IDs from ids, so
id_capacity must be at least node_capacity * window_capacity. All storage
must remain alive, nonoverlapping, and unmodified until model retirement.
Capacities are 1..INT_MAX (internal integer index ceiling). Returns 0, or
-1 leaving model and storage unchanged for NULL, invalid capacities or
insufficient ID storage. Add/move refuse unchanged on storage exhaustion.

## `rmgui_dock_add`

Add a nonzero unique ID. For an empty root use TAB with target 0; FLOAT
ignores target/index and requires positive frame. For other placements target
must identify a docked or floating group. Index is 0..count for TAB, or
RMGUI_DOCK_NONE to append. Return 0, or -1 with model unchanged.

## `rmgui_dock_move`

Reposition an existing ID using add's destination rules; same-group TAB
index is interpreted after removing that ID. 0, or -1 unchanged.

## `rmgui_dock_move_group`

Move the entire group containing source_id, preserving member order and
active selection. TAB merges at index (or appends at NONE); self TAB
succeeds unchanged, other self destinations refuse unchanged. FLOAT uses
a positive frame. TAB target 0 docks into an empty root. Refused moves
leave the entire model unchanged.

## `rmgui_dock_remove`

Remove ID, collapsing empty groups and their parent splits. 0, or -1 unchanged.

## `rmgui_dock_activate`

Make ID its group's active tab. 0, or -1 unchanged for missing ID.

## `rmgui_dock_raise`

Bring ID's floating group to front. 0, or -1 unchanged for docked/missing.

## `rmgui_dock_float_frame`

Set the exact floating group frame (positive extent, representable far
edges), suitable for frames returned by rmgui_window_frame_drag. 0 or -1
unchanged on invalid frame or docked/missing ID.

## `rmgui_dock_aspect`

Lock one ID's content viewport to width:height; 0:0 unlocks. Mixed zero,
missing ID, or invalid ratio returns -1 without changing the model.

## `rmgui_dock_content_fit`

Fit the window's locked viewport centrally inside its actual visible client
box, after the caller applies style/chrome insets. Client must be a
nonnegative representable rectangle. Unlocked IDs return client unchanged;
-1 leaves out unchanged. Locked dimensions use the largest whole multiple
of the reduced width:height pair that fits; if too small, both are zero.
Centering offsets round down.

## `rmgui_dock_arrange`

Arrange docked tree inside viewport and each float intersected with it;
nonpositive extents become zero. A single-member group reserves only
title_height, a multi-member group reserves only tab_height. Negative
metrics/minimum components count as zero. Return -1 unchanged for an
unrepresentable viewport; otherwise 0. A changed viewport or metric
invalidates an old drag preview but preserves its source and membership.

## `rmgui_dock_node`

Copy occupied node at slot; ids borrows model storage and is valid only
until the next model mutation. Return 0, or -1 with out unchanged for
NULL, unused or out-of-range.

## `rmgui_dock_window`

Resolve ID's membership/geometry; 0 on success, -1 for missing ID.

## `rmgui_dock_drag_begin`

Start a drag of this ID alone without changing membership; -1 for missing ID.

## `rmgui_dock_drag_begin_group`

Start a whole-group drag using any member ID and the same hover/commit/
cancel token. Return 0 on success, -1 for a NULL model or missing ID;
membership is unchanged.

## `rmgui_dock_drag_hover`

Classify pointer against arranged groups, frontmost float first. A blank
empty root offers TAB with target 0; elsewhere outside groups gives FLOAT,
clamped wholly into the viewport with source/minimum-derived dimensions.
Return preview in out on success, -1 for idle/stale drag or an impossible
self-split. Hover never mutates membership, order, ratios or frames.

## `rmgui_dock_drag_commit`

Apply latest preview, preserving model on invalid/stale/impossible target;
always end the drag. 0 success, -1 refusal.

## `rmgui_dock_drag_cancel`

End drag without altering membership, order, ratio or frame.

## `rmgui_dock_resize_split`

Resize a split to pointer coordinate along its axis, respecting recursive
content minima; in undersized viewports both children remain nonnegative.
0 on success, -1 unchanged on a non-split/unused slot.

## `rmgui_dock_split_ratio`

Restore an exact saved split ratio (0..1000), for canceling a live splitter
gesture or applying caller-owned workspace state. Arrangement still enforces
content minima. 0 on success, -1 unchanged for invalid slot or ratio.
