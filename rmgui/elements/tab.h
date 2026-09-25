/* tab.h — the tab element: bounded content-tabs model, tab face and tab shelf. */
#ifndef RMGUI_TAB_H
#define RMGUI_TAB_H

#include <stddef.h>
#include <stdint.h>
#include "fb.h"
#include "geom.h"
#include "input.h"
#include "style.h"

/* Bounded content tabs: IDs, not labels, associate a tab with exactly one
 * panel. Hosts arrange only the active panel and the visible tab interval.
 * Arrow/Home/End navigation selects enabled tabs; entering a panel restores
 * its remembered focus (or its declared first focus). */
#define RMGUI_TAB_MAX 16
typedef struct {
    uint64_t tab_id, panel_id, first_focus;
    int disabled;
} rmgui_tab_item_t;
typedef struct {
    rmgui_tab_item_t items[RMGUI_TAB_MAX];
    uint64_t saved_focus[RMGUI_TAB_MAX];
    size_t count, selected, first_visible, visible_count;
} rmgui_tab_t;
int rmgui_tab_init(rmgui_tab_t *tabs,
    const rmgui_tab_item_t *items, size_t count, size_t selected);
void rmgui_tab_viewport(rmgui_tab_t *tabs, size_t capacity);
int rmgui_tab_select(rmgui_tab_t *tabs, size_t selected,
    uint64_t leaving_focus, int enter_panel, uint64_t *focus);
int rmgui_tab_navigate(rmgui_tab_t *tabs, int direction, int edge,
    uint64_t leaving_focus, uint64_t *focus);
uint64_t rmgui_tab_panel(const rmgui_tab_t *tabs);
uint64_t rmgui_tab_enter(const rmgui_tab_t *tabs);

/*
 * Tab face: three (unselected: four) edges of the record's border colour,
 * which the resolver already set to `focus` under FOCUSED. SELECTED (from
 * the record's set) is what drops the bottom edge.
 */
void rmgui_tab_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                   const rmgui_style_resolved_t *style, const char *text);

/*
 * The shelf a row of tabs sits on: one border_w-thick rule of the record's
 * border colour along `strip`'s bottom edge, interrupted under the selected
 * tab's rect. A row of tabs reads as tabs because of this rule plus the
 * selected tab's missing bottom edge; pass a zero-width `selected` for a
 * strip whose selection is off-screen.
 */
void rmgui_tab_paint_shelf(rmgui_fb_t *fb, rmgui_rect_t strip, rmgui_rect_t clip,
                         const rmgui_style_resolved_t *style,
                         rmgui_rect_t selected);


#endif /* RMGUI_TAB_H */
