# Layout, text and accessibility

## Layout and snapshot storage

The layout kernel borrows all storage from its caller. For example,
`RMGUI_LAYOUT_STORAGE(arena, 3, 0, 0, 0, 128, 256, 8)` declares three nodes,
no grid/scroll/overlay records, 128 integer work slots, 256 text-scratch bytes
and eight damage rectangles; initialize with
`rmgui_layout_init(&kernel, &arena.storage)` and check its return value.
The descriptor also accepts separately allocated arrays (including both
snapshot buffers), so heap-backed large trees need no library rebuild.
There is no fixed node, child, depth, column or flex-weight cap; record and
traversal-scratch exhaustion return `-1`, preserve output arguments, and never
replace a published snapshot. Grid columns are borrowed immutable arrays
that must remain alive until reset. Borrowed text and retained line buffers
must also outlive every snapshot that uses them.

Field setters (`rmgui_layout_set_text`, `_set_hidden`, `_set_preferred_size`,
`_set_min_size`, `_set_max_size`, `_set_padding`, `_set_margin`, `_set_flex`,
`_set_visual`) invalidate only the affected declaration and ancestor
measurements; invalid calls refuse without mutation. Setting text invalidates
even when its borrowed pointer is unchanged. After arrangement,
`kernel.damage[0..damage_count)` describes repaint regions; unchanged passes
publish zero damage, and exhausted damage storage collapses to one union
with `damage_collapsed` set. Repaint the scene clipped to each region, not
just the changed node. The showcase owns its 512-node capacity and its
Layout storage / damage page demonstrates smaller storage, exhaustion,
setters and an unchanged pass interactively.

## Value types across modules

Three cross-module edges to know. `core/image.h` includes `core/layout.h`
to paint published IMAGE artwork. `core/layout.h` includes
`effects/layer.h` and embeds its `rmgui_layer_transform_t` /
`rmgui_layer_shadow_t` by value in every layout node's visual record —
those two types are shared value types, part of the layout ABI wherever
they are declared. Size layer and layout storage from matching headers,
using `sizeof` or the storage macros rather than hard-coded byte counts.
`effects/element_motion.h` includes `core/style.h`:
it turns a class's resolved record (`rmgui_style_resolved_t`) into a layer
transform and shadow, and a dragged element's sway into a layer rotation.
`rmgui.h` includes core, then elements, then effects.

## Text flow and shaping

Text flow has no library text-length ceiling. `rmgui_text_flow_line` and
`rmgui_text_flow_line_prefix` take `char *scratch, size_t scratch_capacity`
before the output line. Fallback measurement needs enough disjoint caller
scratch for the remaining paragraph through its next newline plus NUL;
insufficient scratch returns `-1` with the output unchanged. An exact prefix
provider needs no scratch (`NULL, 0`), including for layout ellipsis.
Retained paragraph line-array exhaustion likewise refuses rather than
truncating. Text fields retain their separate editable-buffer capacity.

Optional `bidi`, `fallback` and `shaping` modules provide the explicit
`text_shape.h` pipeline; legacy font/text calls are unchanged. Unicode 17.0.0
UAX #9 resolves embeddings, isolates, brackets and per-line visual ordering.
Fonts are borrowed in priority order, with complete-cluster coverage, optional
sticky preference and a host resolver. `rmgui_shaper_t` accepts a borrowed
UTF-8 run, script, direction and language and returns face glyph ids, logical
byte clusters and integer positions into caller storage. The built-in adapter
preserves Latin cmap/kerning rounding; Arabic joining and complex scripts need
a host shaper such as HarfBuzz, which is not bundled.

`rmgui_text_options_t` borrows all workspace arrays. Capacity exhaustion returns
`-1` without publishing a result; workspace contents may change even on refusal.
Prepare shaped layouts for their CPU/record target before painting; shaping and
painting allocate nothing, while glyph preparation uses the existing raster
cache. Carets carry boundary affinity; logical arrows skip whole clusters and
visual arrows follow reordered edges. Selection returns caller-owned lists of
visual rectangles, while offsets remain logical UTF-8 bytes. The optional
`a11y_text` module exposes the same mapping through `a11y_shaped_text.h`.
Fields opt in through `rmgui_field_t.text_options` and borrow selection-rectangle
storage; hint and IME composition use a separate auxiliary workspace.
The 65,534-byte field ceiling remains. Check every layout result: a refused
shaping call leaves the result struct unchanged but invalidates borrowed
workspace content, including previously returned shaped results.
The SHAPING showcase generates its RTL box font in caller storage and
demonstrates fallback, mirroring and a host `fi` ligature adapter.

Paragraph layouts using `rmgui_font_metrics_measure_layout` publish their
caller-owned `rmgui_font_metrics_t` cache in the snapshot. Paragraph painting
shares its 1024 exact pair advances and 256 codepoint-to-glyph tokens with
measurement instead of repeating font-table walks; retained line breaks still
avoid paint-time wrapping. `rmgui_font_draw_with_metrics` and its `_to` form
opt standalone runs into the same cache. Pair lookups probe at most 16 slots
before eviction; tokens are direct mapped. Eviction recomputes exact values,
never changes output or allocates. The context is single-owner through
measurement and painting, must outlive snapshots using it, and must be
reinitialized after reinstalling a font. Font/size changes invalidate cached
values automatically. Layout and metrics structs grow; rebuild consumers
with matching headers.

## Accessibility data

`<rmgui/a11y.h>` provides plain, deterministic accessibility data for a host
bridge to AT-SPI, UIA, NSAccessibility or another platform. It makes no OS
calls and allocates no memory. Metadata carries roles, borrowed UTF-8 names,
descriptions/value text, integer numeric ranges, states, orientation, set
position, live-region politeness and borrowed node-ID relations.

Opt a layout into semantic publication by supplying two disjoint
`a11y_records` banks in `rmgui_layout_storage_t`, each with `node_capacity`
records. Existing storage without these banks remains valid; attachment
refuses until both are supplied. `rmgui_layout_set_a11y` attaches a borrowed
source record or detaches with NULL. Arrange copies it transactionally into
the snapshot; source records may be rewritten immediately before calling
the setter, but strings and relation arrays must outlive snapshots using
them. Metadata-only changes do not invalidate measurements or pixel damage.
Arrange after layout focus changes before reading semantic focus.

`rmgui_a11y_walk` visits annotated visible nodes in paint/reading order,
flattening unannotated containers; parent IDs and ordered visits define
children and siblings. Hidden/unarranged nodes and semantic HIDDEN subtrees
are excluded. Rectangles are clipped device coordinates; the host adds its
screen-origin transform. Focus and hit queries use that same snapshot.
Element builders derive supported states/values from public element state.
`rmgui_a11y_perform` dispatches host actions through caller bindings and
public element operations, or reports unsupported. Refresh element records
and layout after mutation. Text-range/line helpers expose UTF-8 byte offsets,
not UTF-16 indices, from a current field layout, including offscreen rows.
The host owns platform registration, announcements and event delivery.

## Docking

`<rmgui/dock.h>` provides a retained tree in caller-supplied node, tab-ID
and aspect-lock arrays. The host chooses the window and node capacities.
The library owns each ID's unique docked-tab or floating-group membership,
active tab, split ratio, floating frame, stacking order and optional
content aspect lock. The host owns content, labels, eligibility,
persistence, and any native OS windows. Arrangement gives every group one
header, its strip: `title_height` tall for a single window (paint it as
that window's title bar), `tab_height` tall for several (paint only the
tab strip; a single window's `tab` is a zero rectangle). The rest is
`content`, allocated before chrome. Frame move/resize gestures can use
`rmgui_window_frame_drag` and pass its result to `rmgui_dock_float_frame`.
`rmgui_dock_aspect` locks an ID's content to a width:height ratio (0:0
unlocks); `rmgui_dock_content_fit` fits that lock inside the client the
host is left with after its own chrome and clipping, as the largest whole
multiple of the reduced ratio, centred — never stretched, and 0x0 when not
even one ratio step fits; an unlocked ID gets the client unchanged.

On the showcase's DOCKING page a single panel shows only its WINDOW title
and several panels share one TAB strip. Click a tab to select it; dragging
a tab never docks, and Ctrl only arms a tab that is already active. Hold
Ctrl and drag the active tab to move that panel alone, or a title or the
empty part of a tab strip to move the whole group with its order and
active tab: onto a title or strip to merge, onto a content edge to split,
or outside the groups to float. Keep Ctrl held until release; releasing
it early cancels the dock gesture. A floating group's header moves its
frame without Ctrl; its resize corner resizes even with Ctrl. Editor's
content keeps 3:4 and Inspector's 1:1 through every move and resize.
Escape cancels a held gesture, Delete removes the current panel, and
right-click restores closed panels.

```c
#include <rmgui/dock.h>

int example(void)
{
    rmgui_dock_t dock;
    rmgui_dock_node_t nodes[3];
    uint64_t ids[3 * 2];
    rmgui_dock_aspect_t aspects[2];
    rmgui_dock_window_t panel;
    rmgui_dock_node_t group;
    rmgui_dock_preview_t preview;
    rmgui_rect_t client;
    if (rmgui_dock_init(&dock, nodes, 3, ids, 6, aspects, 2) != 0)
        return -1;
    if (rmgui_dock_add(&dock, 101, 0, RMGUI_DOCK_TAB, 0,
                       (rmgui_rect_t){0}) != 0 ||
        rmgui_dock_add(&dock, 102, 101, RMGUI_DOCK_RIGHT, 0,
                       (rmgui_rect_t){0}) != 0 ||
        rmgui_dock_aspect(&dock, 101, 4, 3) != 0 ||
        rmgui_dock_arrange(&dock, (rmgui_rect_t){0, 0, 800, 500},
                           24, 28, 6, (rmgui_size_t){80, 60}) != 0 ||
        rmgui_dock_window(&dock, 101, &panel) != 0 ||
        rmgui_dock_node(&dock, panel.group, &group) != 0 ||
        rmgui_dock_drag_begin_group(&dock, 102) != 0)
        return -1;
    /* 101 is alone, so its strip is its title: merge 102's group there. */
    if (rmgui_dock_drag_hover(&dock, group.strip.x + group.strip.w/2,
                              group.strip.y + group.strip.h/2, &preview) != 0) {
        rmgui_dock_drag_cancel(&dock);
        return -1;
    }
    rmgui_dock_drag_cancel(&dock); /* or check rmgui_dock_drag_commit */
    /* 101's content at 4:3 inside a 2 px inset of its allocation. */
    client = (rmgui_rect_t){panel.content.x + 2, panel.content.y,
                            panel.content.w - 4, panel.content.h - 2};
    return rmgui_dock_content_fit(&dock, 101, client, &client);
}
```

Pass nonzero stable IDs. Splits accept a target ID in a docked group;
TAB merges into the target's group, FLOAT detaches to a positive frame.
`rmgui_dock_move_group` and `rmgui_dock_drag_begin_group` move the entire
group holding an ID with its member order and active tab; a group dropped
on its own strip is unchanged and cannot split against itself.
Drag hover only describes a destination; commit refuses a target made
stale by intervening model mutation. An empty dock root offers TAB on
its unoccupied viewport so floating windows can redock. Outside drops
produce visible viewport-clamped frames with source-derived sizes. Cancel
does not change membership, order, ratio or frame. Invalid IDs, capacity,
placement or geometry return `-1` without changing the model. Removing a
final tab collapses its group and parent split; the root may be empty.

### Capacity

Storage belongs to the host; painters and element kernels do not allocate it.
Docking borrows nodes, per-node tab IDs and per-window aspect records. Tabs
borrow identities, saved-focus entries and disabled bytes; choice groups
borrow selection bytes. Window catalogs borrow declarations and output arrays
for windows, taskbar cells/labels/separators and tray cells. Their capacities
are explicit, and exhaustion refuses without changing published state.
List rows and dropdowns retain only indexed state, not collection data; their
counts, like tab and choice counts, fit the input result's int index.
Flame charts walk the supplied frame array without a fixed depth bound;
parents use int32_t. Axis ticks stream without a scratch array.

Backdrop palettes borrow stop arrays; particle emitters borrow color arrays
and use caller-owned particle slots. Patterns render into caller surfaces.
Layer surfaces use caller-chosen dimensions and an explicit device-pixel blur
allowance; sampling coordinates must fit unsigned 32-bit Q16. Skin declarations
borrow sheet names; asset decoding writes names and entries into caller arenas.
Mesh models and poses use caller-owned, max_align_t-aligned contiguous arenas
sized by the measure and instance-size queries; loading and initialization
receive explicit byte capacities. Mesh input budgets are caller supplied; zero
budgets select the corresponding integer representation ceilings. CPU mesh
scratch is sized for the model and target dimensions.
