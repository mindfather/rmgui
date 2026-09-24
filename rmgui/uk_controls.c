/* uk_controls.c — retained control-model bodies (#876): dropdown
 * selection state, bounded content tabs, and overlay declaration.
 *
 * Responsibility: navigation, clamping, wheel scrolling and scrollbar
 * dragging for kernel-backed dropdowns stay authoritative here (hosts
 * provide labels and paint their theme); tab navigation selects enabled
 * tabs, remembers per-panel focus and reports the visible interval;
 * uk_overlay_declare stages overlay declarations into the kernel's side
 * table.
 *
 * State/authority owner: none at file scope. Dropdown and tab state is
 * caller-owned structs (uk_controls.h); overlay declarations live in
 * uk_kernel_t.
 *
 * Dependencies: libc only, the uk_controls.h vocabulary.
 *
 * Boundary: library-side (rmgui), input-model only — no rendering, no
 * timing, no allocation.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "uk_kernel_internal.h"

#include <string.h>

static size_t dropdown_clamp(size_t value, size_t option_count)
{
    return option_count == 0 ? 0 :
           value < option_count ? value : option_count - 1u;
}

static void dropdown_reveal(uk_dropdown_t *dropdown, size_t option_count,
                            size_t visible_rows)
{
    size_t maximum_first;
    if (dropdown == NULL)
        return;
    if (visible_rows == 0)
        visible_rows = 1;
    if (visible_rows > option_count)
        visible_rows = option_count;
    maximum_first = option_count > visible_rows
                        ? option_count - visible_rows : 0;
    if (dropdown->highlighted < dropdown->first_visible)
        dropdown->first_visible = dropdown->highlighted;
    else if (visible_rows != 0 &&
             dropdown->highlighted >=
                 dropdown->first_visible + visible_rows)
        dropdown->first_visible =
            dropdown->highlighted - visible_rows + 1u;
    if (dropdown->first_visible > maximum_first)
        dropdown->first_visible = maximum_first;
}

void uk_dropdown_init(uk_dropdown_t *dropdown, size_t selected)
{
    if (dropdown == NULL)
        return;
    memset(dropdown, 0, sizeof *dropdown);
    dropdown->selected = selected;
    dropdown->highlighted = selected;
}

void uk_dropdown_sync(uk_dropdown_t *dropdown, size_t option_count,
                      size_t selected)
{
    if (dropdown == NULL)
        return;
    dropdown->selected = dropdown_clamp(selected, option_count);
    if (!dropdown->open)
        dropdown->highlighted = dropdown->selected;
    else
        dropdown->highlighted =
            dropdown_clamp(dropdown->highlighted, option_count);
    if (dropdown->first_visible >= option_count)
        dropdown->first_visible = 0;
}

void uk_dropdown_open(uk_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows)
{
    if (dropdown == NULL || option_count == 0)
        return;
    dropdown->open = 1;
    dropdown->highlighted =
        dropdown_clamp(dropdown->selected, option_count);
    dropdown_reveal(dropdown, option_count, visible_rows);
}

void uk_dropdown_close(uk_dropdown_t *dropdown)
{
    if (dropdown == NULL)
        return;
    dropdown->open = 0;
    dropdown->dragging = 0;
    dropdown->highlighted = dropdown->selected;
}

void uk_dropdown_move(uk_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int delta)
{
    size_t amount;
    if (dropdown == NULL || !dropdown->open || option_count == 0 ||
        delta == 0)
        return;
    amount = delta < 0 ? (size_t)(-(long long)delta) : (size_t)delta;
    amount %= option_count;
    if (delta < 0)
        dropdown->highlighted =
            (dropdown->highlighted + option_count - amount) % option_count;
    else
        dropdown->highlighted =
            (dropdown->highlighted + amount) % option_count;
    dropdown_reveal(dropdown, option_count, visible_rows);
}

void uk_dropdown_scroll(uk_dropdown_t *dropdown, size_t option_count,
                        size_t visible_rows, int delta)
{
    long long target;
    if (dropdown == NULL || !dropdown->open || option_count == 0 ||
        delta == 0)
        return;
    target = (long long)dropdown->highlighted + delta;
    if (target < 0)
        target = 0;
    if ((size_t)target >= option_count)
        target = (long long)option_count - 1;
    dropdown->highlighted = (size_t)target;
    dropdown_reveal(dropdown, option_count, visible_rows);
}

void uk_dropdown_drag_begin(uk_dropdown_t *dropdown, int pointer_y,
                            int thumb_y)
{
    if (dropdown == NULL || !dropdown->open)
        return;
    dropdown->dragging = 1;
    dropdown->drag_anchor_y = pointer_y - thumb_y;
}

void uk_dropdown_drag(uk_dropdown_t *dropdown, size_t option_count,
                      size_t visible_rows, int pointer_y,
                      int track_y, int track_h, int thumb_h)
{
    size_t maximum_first;
    int travel;
    int position;
    if (dropdown == NULL || !dropdown->open || !dropdown->dragging ||
        option_count <= visible_rows || track_h <= 0 || thumb_h <= 0)
        return;
    maximum_first = option_count - visible_rows;
    travel = track_h - thumb_h;
    if (travel <= 0) {
        dropdown->first_visible = 0;
        return;
    }
    position = pointer_y - dropdown->drag_anchor_y - track_y;
    if (position < 0)
        position = 0;
    if (position > travel)
        position = travel;
    dropdown->first_visible =
        (size_t)(((long long)position * (long long)maximum_first +
                  travel / 2) / travel);
    if (dropdown->highlighted < dropdown->first_visible)
        dropdown->highlighted = dropdown->first_visible;
    else if (dropdown->highlighted >=
             dropdown->first_visible + visible_rows)
        dropdown->highlighted =
            dropdown->first_visible + visible_rows - 1u;
}

void uk_dropdown_drag_end(uk_dropdown_t *dropdown)
{
    if (dropdown != NULL)
        dropdown->dragging = 0;
}

int uk_dropdown_commit(uk_dropdown_t *dropdown, size_t option_count,
                       size_t *selected)
{
    if (dropdown == NULL || selected == NULL || !dropdown->open ||
        option_count == 0)
        return 0;
    dropdown->selected =
        dropdown_clamp(dropdown->highlighted, option_count);
    *selected = dropdown->selected;
    uk_dropdown_close(dropdown);
    return 1;
}

void uk_content_tabs_viewport(uk_content_tabs_t *tabs, size_t capacity)
{
    if (!tabs || !tabs->count) return;
    if (!capacity) capacity = 1;
    tabs->visible_count = capacity < tabs->count ? capacity : tabs->count;
    if (tabs->selected < tabs->first_visible)
        tabs->first_visible = tabs->selected;
    if (tabs->selected >= tabs->first_visible + tabs->visible_count)
        tabs->first_visible = tabs->selected - tabs->visible_count + 1;
    if (tabs->first_visible > tabs->count - tabs->visible_count)
        tabs->first_visible = tabs->count - tabs->visible_count;
}

int uk_content_tabs_init(uk_content_tabs_t *tabs,
    const uk_content_tab_t *items, size_t count, size_t selected)
{
    if (!tabs || !items || !count || count > UK_CONTENT_TABS_MAX ||
        selected >= count || items[selected].disabled) return -1;
    for (size_t i = 0; i < count; ++i) {
        if (!items[i].tab_id || !items[i].panel_id) return -1;
        for (size_t j = 0; j < i; ++j)
            if (items[i].tab_id == items[j].tab_id ||
                items[i].panel_id == items[j].panel_id) return -1;
    }
    memset(tabs, 0, sizeof *tabs);
    memcpy(tabs->items, items, count * sizeof *items);
    tabs->count = count;
    tabs->selected = selected;
    uk_content_tabs_viewport(tabs, count);
    return 0;
}

uint64_t uk_content_tabs_panel(const uk_content_tabs_t *tabs)
{
    return tabs && tabs->count ? tabs->items[tabs->selected].panel_id : 0;
}

uint64_t uk_content_tabs_enter(const uk_content_tabs_t *tabs)
{
    if (!tabs || !tabs->count) return 0;
    return tabs->saved_focus[tabs->selected] ?
        tabs->saved_focus[tabs->selected] : tabs->items[tabs->selected].first_focus;
}

int uk_content_tabs_select(uk_content_tabs_t *tabs, size_t selected,
    uint64_t leaving_focus, int enter_panel, uint64_t *focus)
{
    if (!tabs || selected >= tabs->count || tabs->items[selected].disabled)
        return -1;
    if (leaving_focus) {
        int is_tab = 0;
        for (size_t i = 0; i < tabs->count; ++i)
            if (leaving_focus == tabs->items[i].tab_id) is_tab = 1;
        if (!is_tab) tabs->saved_focus[tabs->selected] = leaving_focus;
    }
    tabs->selected = selected;
    uk_content_tabs_viewport(tabs, tabs->visible_count);
    if (focus) *focus = enter_panel ? uk_content_tabs_enter(tabs) :
        tabs->items[selected].tab_id;
    return 0;
}

int uk_content_tabs_navigate(uk_content_tabs_t *tabs, int direction, int edge,
    uint64_t leaving_focus, uint64_t *focus)
{
    if (!tabs || !tabs->count || (!direction && !edge)) return -1;
    size_t target = edge < 0 ? tabs->count - 1 :
        edge > 0 ? 0 : tabs->selected;
    int step = edge < 0 ? 1 : edge > 0 ? -1 : direction;
    for (size_t i = 0; i < tabs->count; ++i) {
        target = step < 0 ? (target + tabs->count - 1) % tabs->count :
            (target + 1) % tabs->count;
        if (!tabs->items[target].disabled)
            return uk_content_tabs_select(tabs, target, leaving_focus, 0, focus);
    }
    return -1;
}

int uk_overlay_declare(uk_kernel_t *k, const uk_overlay_t *overlay,
                       uint16_t *handle) {
    if (!k || !overlay || k->overlay_count == UK_MAX_OVERLAYS ||
        overlay->mode > UK_OVERLAY_MODAL ||
        overlay->placement > UK_PLACE_BEFORE ||
        overlay->desktop < 0 || overlay->desktop > 1 ||
        (overlay->desktop && !overlay->anchor_id)) return -1;
    k->overlays[k->overlay_count] = *overlay;
    k->overlay_count++;
    if (handle) *handle = (uint16_t)k->overlay_count;
    return 0;
}
