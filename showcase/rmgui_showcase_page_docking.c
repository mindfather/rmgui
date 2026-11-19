/*
 * rmgui_showcase_page_docking.c — the DOCKING exhibit page: one canvas that
 * hosts a live rmgui_dock_t of four named panels. Every group is a WINDOW
 * frame whose sole header is the model strip: a one-panel group shows only
 * its WINDOW title, a group of several only its TAB strip inside the same
 * border. Ctrl+drag on a title, or on the empty part of a strip, moves the
 * whole group (rmgui_dock_drag_begin_group); Ctrl+drag on the active tab
 * moves that panel alone (rmgui_dock_drag_begin); both end in
 * rmgui_dock_drag_commit, whose backend (rmgui_dock_move_group or
 * rmgui_dock_move) the readout names. Tabs otherwise only select; split
 * separators resize with rmgui_dock_resize_split; floating groups are moved,
 * resized and raised with the window frame element
 * (rmgui_window_frame_arrange/drag) feeding rmgui_dock_float_frame. Each
 * panel's content (rmgui_showcase_docking_content.c) paints and scrolls in
 * its client fitted to the panel's aspect lock (rmgui_dock_content_fit).
 * Escape cancels the gesture in flight, DELETE removes the current panel, a
 * secondary click restores closed panels and ctrl+left/ctrl+right reorders
 * the current tab. Part of the showcase host; see rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_docking_content.h"

#include <stdio.h>
#include <string.h>

/* Page-local cell ids; containers take ids above them. */
enum { CELL_CANVAS, CELL_READOUT, CELL_BODY, CELL_COUNT, CONTAINER_BASE = 64 };

#define PANELS 4
#define DOCK_NODE_CAPACITY (2 * PANELS - 1)
#define READOUT_W 320
#define READOUT_LINES 8
#define READOUT_PAD 6
#define DOCK_TAB_STATES 9
#define DOCK_SPLITTER 6
/* A group's allocated content minimum below its header; chrome borders
 * come out of it. */
#define DOCK_MIN_W 80
#define DOCK_MIN_H 60
/* A press must travel this far before it is a drag, not a click. */
#define DRAG_THRESHOLD 4

#define DOCK_PREFIX (sizeof "RMGUI_DOCK_" - 1u)

/* The four panels, in id and receipt order, with each content lock
 * (aspect_w:aspect_h; 0:0 fills the client). The hotspot kinds are static:
 * every dynamic rect rides beside one of these spellings. */
static const struct {
    uint64_t id;
    const char *name;
    const char *title;
    uint32_t aspect_w, aspect_h;
    const char *hot_tab, *hot_content, *hot_group, *hot_title, *hot_strip,
        *hot_resize;
} PANEL[PANELS] = {
    {1, "project", "Project", 0, 0, "dock-tab-project", "dock-content-project",
     "dock-group-project", "dock-title-project", "dock-strip-project",
     "dock-resize-project"},
    {2, "editor", "Editor", 3, 4, "dock-tab-editor", "dock-content-editor",
     "dock-group-editor", "dock-title-editor", "dock-strip-editor",
     "dock-resize-editor"},
    {3, "console", "Console", 0, 0, "dock-tab-console", "dock-content-console",
     "dock-group-console", "dock-title-console", "dock-strip-console",
     "dock-resize-console"},
    {4, "inspector", "Inspector", 1, 1, "dock-tab-inspector",
     "dock-content-inspector", "dock-group-inspector", "dock-title-inspector",
     "dock-strip-inspector", "dock-resize-inspector"},
};

/* What a held press is dragging. */
typedef enum {
    GRAB_NONE, GRAB_TAB, GRAB_DOCK, GRAB_FRAME, GRAB_SPLIT, GRAB_CONTENT,
    GRAB_PANEL
} grab_kind_t;

/* Page state, kept for the showcase's lifetime: the layout survives page
 * switches; only grabs in flight are dropped on leave. */
static struct {
    int entered;
    int started;          /* the model holds the default layout */
    int scale;            /* scale `started` and frames are device px of */
    rmgui_dock_t dock;
    rmgui_dock_node_t dock_nodes[DOCK_NODE_CAPACITY];
    uint64_t dock_ids[DOCK_NODE_CAPACITY * PANELS];
    rmgui_dock_aspect_t dock_aspects[PANELS];
    size_t nodes[CELL_COUNT];
    int built[CELL_COUNT];
    rmgui_rect_t canvas;
    int arranged;         /* the last arrange() published geometry */
    int tab_height, tab_gap, tab_width[PANELS];
    uint64_t tab_style_generation;
    uint8_t tab_font_id;  /* class_font[interface_class] at measurement */
    int tab_scale, tab_metrics_ready;
    grab_kind_t grab;
    uint64_t grab_id;     /* pressed tab, dock source, frame or content panel */
    int grab_x, grab_y;   /* press point */
    int block;            /* GRAB_DOCK moves the source's whole group */
    int dragging;         /* GRAB_DOCK travelled past DRAG_THRESHOLD */
    rmgui_dock_preview_t preview;
    int preview_ok;
    rmgui_rect_t marker;  /* the painted drop marker of `preview` */
    rmgui_window_frame_drag_t frame_drag;
    rmgui_size_t frame_min;     /* floor the resize drag clamps to */
    rmgui_rect_t frame_saved;   /* floating frame at the press (Escape) */
    uint8_t split_slot;         /* GRAB_SPLIT's node slot */
    uint16_t split_saved;       /* ratio at press, restored on cancellation */
    uint64_t current;           /* panel DELETE/ctrl+arrows act on; 0 none */
    char last[48];              /* the receipt's last action */
} dk;

/* The "dock-split-<slot>" kinds: static storage, formatted once. */
static char split_kinds[DOCK_NODE_CAPACITY][16];
static int split_kinds_ready;

static int page_is_live(void)
{
    return g.ready && dk.entered && PAGES[g.page].hooks == &DOCKING_PAGE;
}

/* 1 while the canvas holds a press: the router keeps the press across a
 * pointer leave, so a drag survives outside the window until the release
 * the host's own pointer capture delivers (rmgui_showcase_input.c). */
int docking_pointer_capture(void)
{
    return page_is_live() && dk.grab != GRAB_NONE;
}

static const rmgui_layout_snapshot_node_t *cell_node(int cell)
{
    if (!dk.built[cell])
        return NULL;
    return rmgui_layout_snapshot_node(&g.kernel, dk.nodes[cell]);
}

static int text_w(const char *text, int font_px)
{
    return rmgui_font_measure(&g.font, text, strlen(text), font_px);
}

static const char *panel_name(uint64_t id)
{
    int i;
    for (i = 0; i < PANELS; ++i)
        if (PANEL[i].id == id)
            return PANEL[i].name;
    return "?";
}

static int panel_index(uint64_t id)
{
    int i;
    for (i = 0; i < PANELS; ++i)
        if (PANEL[i].id == id)
            return i;
    return -1;
}

/* 1 while panel `i` is in the dock. */
static int panel_present(int i)
{
    rmgui_dock_window_t w;
    return SHOW(rmgui_dock_window)(&dk.dock, PANEL[i].id, &w) == 0;
}

/* ------------------------------------------------------- the layout */

/* The floating frame starts below the tab strips, with room for a
 * downward/rightward frame move and resize inside the canvas. */
static rmgui_rect_t default_float_frame(rmgui_rect_t canvas)
{
    rmgui_rect_t f = {canvas.x + (int)((int64_t)canvas.w * 53 / 100),
                      canvas.y + (int)((int64_t)canvas.h / 4),
                      dpx(280), dpx(210)};
    return f;
}

/* Add panel `i` (appended for TAB) and apply its content lock: 0, or -1
 * when either step refused. */
static int add_panel(int i, uint64_t target, rmgui_dock_placement_t placement,
                     rmgui_rect_t frame)
{
    if (SHOW(rmgui_dock_add)(&dk.dock, PANEL[i].id, target, placement,
                             RMGUI_DOCK_NONE, frame) != 0)
        return -1;
    return SHOW(rmgui_dock_aspect)(&dk.dock, PANEL[i].id, PANEL[i].aspect_w,
                                   PANEL[i].aspect_h);
}

/* The first look: project | (editor, console) split, inspector floating.
 * A new layout starts every panel's content scrolled to its top. 0; or -1
 * with the diagnostic set and the layout left unstarted when the model
 * refuses any step. */
static int start_layout(rmgui_rect_t canvas)
{
    rmgui_rect_t zero = {0, 0, 0, 0};
    dk.started = 0;
    if (SHOW(rmgui_dock_init)(&dk.dock, dk.dock_nodes, DOCK_NODE_CAPACITY,
        dk.dock_ids, DOCK_NODE_CAPACITY * PANELS, dk.dock_aspects, PANELS) != 0)
        return -1;
    docking_content_reset();
    /* Every added tab takes the active slot; the first look is editor's. */
    if (add_panel(1, 0, RMGUI_DOCK_TAB, zero) != 0 ||
        add_panel(2, PANEL[1].id, RMGUI_DOCK_TAB, zero) != 0 ||
        add_panel(0, PANEL[1].id, RMGUI_DOCK_LEFT, zero) != 0 ||
        add_panel(3, 0, RMGUI_DOCK_FLOAT, default_float_frame(canvas)) != 0 ||
        SHOW(rmgui_dock_activate)(&dk.dock, PANEL[1].id) != 0) {
        note_diagnostic("docking: the dock model refused the default layout");
        dk.current = 0;
        return -1;
    }
    dk.current = PANEL[1].id;
    dk.started = 1;
    dk.scale = g.scale_percent;
    (void)snprintf(dk.last, sizeof dk.last, "enter");
    return 0;
}

/* Cache measured faces by style/font/scale generation; all visible TAB
 * states and labels determine common strip height and stable face widths. */
static int tab_metrics(void)
{
    static const rmgui_style_states_t states[DOCK_TAB_STATES] = {
        RMGUI_STYLE_STATE_NORMAL, RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_SELECTED, RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED,
        RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED | RMGUI_STYLE_STATE_HOVER,
        RMGUI_STYLE_STATE_SELECTED | RMGUI_STYLE_STATE_FOCUSED |
            RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED
    };
    rmgui_style_resolved_t rs;
    int i, j;
    if (dk.tab_metrics_ready &&
        dk.tab_style_generation == g.style_generation &&
        dk.tab_font_id == g.class_font[g.interface_class] &&
        dk.tab_scale == g.scale_percent)
        return 0;
    dk.tab_metrics_ready = 0;
    dk.tab_height = 0;
    memset(dk.tab_width, 0, sizeof dk.tab_width);
    for (i = 0; i < DOCK_TAB_STATES; ++i) {
        if (resolve(RMGUI_STYLE_CLASS_TAB, states[i], &rs) != 0)
            return -1;
        if (i == 0)
            dk.tab_gap = rs.gap;
        for (j = 0; j < PANELS; ++j) {
            rmgui_size_t size = SHOW(rmgui_tab_measure)(
                &g.font, &rs, PANEL[j].title);
            if (size.h > dk.tab_height)
                dk.tab_height = size.h;
            if (size.w > dk.tab_width[j])
                dk.tab_width[j] = size.w;
        }
    }
    if (dk.tab_height <= 0)
        return -1;
    dk.tab_style_generation = g.style_generation;
    dk.tab_font_id = g.class_font[g.interface_class];
    dk.tab_scale = g.scale_percent;
    dk.tab_metrics_ready = 1;
    return 0;
}

/* The WINDOW style's border width and content top (border plus title bar),
 * read from a floor-sized STANDARD window. 0, or -1. */
static int window_insets(int *border, int *content_top)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t w;
    rmgui_size_t floor;

    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    floor = showcase_window_measure(&rs, 0, (rmgui_size_t){1, 1}, FRAME_FLAGS_STANDARD);
    if (showcase_window_arrange(
            &rs, (rmgui_rect_t){0, 0, floor.w, floor.h}, 0,
            FRAME_FLAGS_STANDARD, 0, &w) != 0)
        return -1;
    *border = w.content.x;
    *content_top = w.content.y;
    return 0;
}

/* Arrange the model against the canvas: 1 when geometry is published.
 * A singleton's header is the WINDOW title down to its content top; a
 * group of several's is the top border plus one measured TAB row. Frames
 * are device px, so a scale change starts the layout over. */
static int arrange(void)
{
    const rmgui_layout_snapshot_node_t *node = cell_node(CELL_CANVAS);
    int border, title;

    dk.arranged = 0;
    if (!page_is_live() || node == NULL)
        return 0;
    if ((!dk.started || dk.scale != g.scale_percent) &&
        start_layout(node->rect) != 0)
        return 0;
    dk.canvas = node->rect;
    if (tab_metrics() != 0 || window_insets(&border, &title) != 0 ||
        SHOW(rmgui_dock_arrange)(
            &dk.dock, node->rect, title, border + dk.tab_height,
            dpx(DOCK_SPLITTER),
            (rmgui_size_t){dpx(DOCK_MIN_W), dpx(DOCK_MIN_H)}) != 0)
        return 0;
    dk.arranged = 1;
    return 1;
}

/* ------------------------------------------------------- group chrome */

/* Group `grp`'s active window id (0 when empty). */
static uint64_t group_active_id(const rmgui_dock_node_t *grp)
{
    return (int)grp->count > 0 ? grp->ids[grp->active] : 0;
}

/* 1 when group `grp` paints FOCUSED: the frontmost float, or the docked
 * group showing the current panel. */
static int group_focused(const rmgui_dock_node_t *grp)
{
    int i;
    if (g.skin != 0 && settings_is_open())
        return 0;
    if (!grp->floating)
        return dk.current != 0 && dk.current == group_active_id(grp);
    for (i = 0; i < DOCK_NODE_CAPACITY; ++i)
        if (dk.dock.nodes[i].used && dk.dock.nodes[i].floating &&
            dk.dock.nodes[i].z > grp->z)
            return 0;
    return 1;
}

/* A group of several's WINDOW frame without its title bar: the library
 * arranges border, inner outline and resize grips around `outer`; the
 * title row and its controls give way to the TAB band, which is the drag
 * handle, and the content box starts below the band. */
static int bare_chrome(const rmgui_style_resolved_t *rs, rmgui_rect_t outer,
                       rmgui_window_frame_window_t *w)
{
    static const rmgui_rect_t none = {0, 0, 0, 0};
    int border, inside, band;

    if (showcase_window_arrange(rs, outer, 0, FRAME_FLAGS_STANDARD, 0, w) != 0)
        return -1;
    border = w->content.x - w->frame.x;
    inside = outer.h - 2 * border;
    band = dk.tab_height < inside ? dk.tab_height : inside;
    w->title = w->title_label = none;
    w->close_button = w->close_face = none;
    w->minimize_button = w->minimize_face = none;
    w->maximize_button = w->maximize_face = w->control_group = none;
    w->drag_handle = (rmgui_rect_t){w->content.x, outer.y + border,
                                    w->content.w, band};
    w->content.y = outer.y + border + band;
    w->content.h = inside - band;
    return 0;
}

/* The WINDOW chrome of group `grp` over its outer frame — the exact
 * floating frame, or the docked arranged rect — so the model strip holds
 * exactly the header it draws: a singleton's title bar, or the TAB band of
 * a group of several. Its controls are removed (DELETE closes panels), so
 * the drag handle is the whole header band in both cases. 0, or -1. */
static int group_chrome(const rmgui_dock_node_t *grp, rmgui_style_resolved_t *rs,
                        rmgui_window_frame_window_t *w)
{
    int p = panel_index(group_active_id(grp));
    rmgui_rect_t outer = grp->floating ? grp->frame : grp->rect;
    int tw;

    if (p < 0 ||
        resolve(RMGUI_STYLE_CLASS_WINDOW,
                group_focused(grp) ? RMGUI_STYLE_STATE_FOCUSED
                                   : (g.skin != 0 ? RMGUI_STYLE_STATE_INACTIVE : RMGUI_STYLE_STATE_NORMAL), rs) != 0)
        return -1;
    if ((int)grp->count > 1)
        return bare_chrome(rs, outer, w);
    tw = text_w(PANEL[p].title, body_px());
    if (showcase_window_arrange(rs, outer, tw, FRAME_FLAGS_BARE, 0, w) != 0)
        return -1;
    return 0;
}

/* One panel as its group shows it: the chrome, the client (the chrome's
 * content box clipped to the canvas) and the viewport fitted inside the
 * client to the panel's lock. Paint, hits, content input and receipts all
 * read this one record. */
typedef struct {
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t w;
    rmgui_rect_t client, fit;
} pane_t;

/* Panel `id` within group `grp`. 0; -1 when the chrome cannot be arranged
 * (client and fit then empty at the group's origin) or the model refuses
 * the fit (fit then empty at the client's origin). */
static int pane_of(const rmgui_dock_node_t *grp, uint64_t id, pane_t *out)
{
    rmgui_rect_t empty = {grp->rect.x, grp->rect.y, 0, 0};

    out->client = out->fit = empty;
    if (group_chrome(grp, &out->rs, &out->w) != 0)
        return -1;
    out->client = rmgui_rect_intersect(out->w.content, dk.canvas);
    out->fit = (rmgui_rect_t){out->client.x, out->client.y, 0, 0};
    return SHOW(rmgui_dock_content_fit)(&dk.dock, id, out->client,
                                        &out->fit) == 0 ? 0 : -1;
}

/* Panel `id` within its own group; -1 when it is closed or unarranged, with
 * client and fit empty. */
static int pane_of_id(uint64_t id, pane_t *out)
{
    rmgui_dock_window_t win;
    rmgui_rect_t empty = {0, 0, 0, 0};
    if (SHOW(rmgui_dock_window)(&dk.dock, id, &win) != 0) {
        out->client = out->fit = empty;
        return -1;
    }
    return pane_of(&dk.dock.nodes[win.group], id, out);
}

/* The group's header band (title, or TAB band); empty without chrome. */
static rmgui_rect_t header_band(const rmgui_dock_node_t *grp)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t w;
    rmgui_rect_t none = {0, 0, 0, 0};
    return group_chrome(grp, &rs, &w) == 0 ? w.drag_handle : none;
}

/* The floating group slots, back to front, in `out` (cap PANELS); count. */
static int float_slots(uint8_t *out)
{
    uint8_t slots[PANELS];
    int n = 0;
    int i, j;
    for (i = 0; i < DOCK_NODE_CAPACITY && n < PANELS; ++i)
        if (dk.dock.nodes[i].used && dk.dock.nodes[i].floating)
            slots[n++] = (uint8_t)i;
    for (i = 1; i < n; ++i) {
        uint8_t s = slots[i];
        for (j = i; j > 0 && dk.dock.nodes[slots[j - 1]].z > dk.dock.nodes[s].z; --j)
            slots[j] = slots[j - 1];
        slots[j] = s;
    }
    for (i = 0; i < n; ++i)
        out[i] = slots[i];
    return n;
}

/* ---------------------------------------------------------- hit tests */

/* The frontmost floating group holding (x, y), else -1. The chrome frame
 * is the model frame, so the clipped model rect is the whole hit area. */
static int float_at(int x, int y)
{
    uint8_t slots[PANELS];
    int n = float_slots(slots);
    int k;
    for (k = n - 1; k >= 0; --k)
        if (rect_contains(dk.dock.nodes[slots[k]].rect, x, y))
            return slots[k];
    return -1;
}

/* The docked group whose rect holds (x, y), else -1. */
static int docked_at(int x, int y)
{
    int i;
    for (i = 0; i < DOCK_NODE_CAPACITY; ++i) {
        const rmgui_dock_node_t *g = &dk.dock.nodes[i];
        if (g->used && g->kind == RMGUI_DOCK_GROUP && !g->floating &&
            rect_contains(g->rect, x, y))
            return i;
    }
    return -1;
}

/* The topmost group at (x, y), as the model's hover ranks them; else -1. */
static int group_at(int x, int y)
{
    int slot = float_at(x, y);
    return slot >= 0 ? slot : docked_at(x, y);
}

/* The model owns strip bounds; the showcase owns measured TAB faces and gap
 * inside the header band. Shrink faces proportionally only when their
 * intrinsic widths cannot fit. Empty for a singleton, which has no tabs. */
static rmgui_rect_t tab_rect(const rmgui_dock_node_t *group, rmgui_rect_t band,
                             int index)
{
    int widths[PANELS];
    int gap, available, total = 0, used = 0, x, i;
    rmgui_rect_t empty = {0, 0, 0, 0};
    if ((int)group->count < 2 || (int)group->count > PANELS || index < 0 ||
        index >= (int)group->count)
        return empty;
    gap = dk.tab_gap > 0 ? dk.tab_gap : 0;
    if (gap > band.w / ((int)group->count - 1))
        gap = band.w / ((int)group->count - 1);
    available = band.w - gap * ((int)group->count - 1);
    for (i = 0; i < (int)group->count; ++i) {
        int p = panel_index(group->ids[i]);
        if (p < 0)
            return empty;
        widths[i] = dk.tab_width[p];
        total += widths[i];
    }
    x = band.x;
    for (i = 0; i <= index; ++i) {
        int width = total > available && total > 0
                        ? (int)((int64_t)available * widths[i] / total)
                        : widths[i];
        if (i == (int)group->count - 1 && total > available)
            width = available - used;
        if (i == index)
            return (rmgui_rect_t){x, band.y, width, band.h};
        x += width + gap;
        used += width;
    }
    return empty;
}

/* Header slot `i` for drop boundaries: a TAB face, or a singleton's whole
 * title band. */
static rmgui_rect_t header_face(const rmgui_dock_node_t *grp, rmgui_rect_t band,
                                int i)
{
    return (int)grp->count > 1 ? tab_rect(grp, band, i) : band;
}

/* The panel whose tab holds (x, y) within group `g`, else 0. */
static uint64_t tab_at(const rmgui_dock_node_t *g, rmgui_rect_t band, int x, int y)
{
    int i;
    for (i = 0; i < (int)g->count && (int)g->count > 1; ++i)
        if (rect_contains(tab_rect(g, band, i), x, y))
            return g->ids[i];
    return 0;
}

/* The empty header space right of a group's last TAB face. */
static rmgui_rect_t strip_space(const rmgui_dock_node_t *grp, rmgui_rect_t band)
{
    rmgui_rect_t last = tab_rect(grp, band, (int)grp->count - 1);
    int x = last.x + last.w;
    rmgui_rect_t none = {0, 0, 0, 0};
    if ((int)grp->count < 2 || last.w <= 0 || x >= band.x + band.w)
        return none;
    return (rmgui_rect_t){x, band.y, band.x + band.w - x, band.h};
}

/* The split whose separator holds (x, y), else -1. */
static int split_at(int x, int y)
{
    int i;
    for (i = 0; i < DOCK_NODE_CAPACITY; ++i) {
        const rmgui_dock_node_t *n = &dk.dock.nodes[i];
        if (n->used && n->kind != RMGUI_DOCK_GROUP &&
            rect_contains(n->splitter, x, y))
            return i;
    }
    return -1;
}

/* ------------------------------------------------------------- events */

static void set_last(const char *fmt, const char *name)
{
    if (name != NULL)
        (void)snprintf(dk.last, sizeof dk.last, fmt, name);
    else
        (void)snprintf(dk.last, sizeof dk.last, "%s", fmt);
}

static void report(const char *element, rmgui_input_result_kind_t kind, int value)
{
    rmgui_input_result_t r;
    memset(&r, 0, sizeof r);
    r.kind = kind;
    r.value = value;
    r.consumed = 1;
    r.repaint = 1;
    note_result(element, r);
}

/* Route one pointer event to panel `id`'s content in viewport `fit`; the
 * input line names the pane. */
static rmgui_input_result_t content_event(uint64_t id, rmgui_rect_t fit,
                                          const rmgui_input_t *in)
{
    rmgui_input_result_t r =
        docking_content_input(id, fit, &dk.dock, dk.current, in);
    int p = panel_index(id);
    if (p >= 0)
        note_result(PANEL[p].hot_content, r);
    return r;
}

/* Drop every grab: the dock drag token, the frame drag, the separator, a
 * content scrollbar drag (ended by a LEAVE in its current viewport, which
 * is empty should the pane be gone: the content must end its drag either
 * way, so a refused pane is not a reason to skip it). */
static void let_go(rmgui_target_t *target, int prepare)
{
    (void)target;
    (void)prepare;

    if (dk.grab == GRAB_CONTENT) {
        pane_t pane;
        rmgui_input_t leave;
        memset(&leave, 0, sizeof leave);
        leave.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
        (void)pane_of_id(dk.grab_id, &pane);
        (void)docking_content_input(dk.grab_id, pane.fit, &dk.dock,
                                    dk.current, &leave);
    }
    if (dk.dock.drag.held)
        SHOW(rmgui_dock_drag_cancel)(&dk.dock);
    memset(&dk.frame_drag, 0, sizeof dk.frame_drag);
    dk.grab = GRAB_NONE;
    dk.dragging = 0;
    dk.preview_ok = 0;
    dk.block = 0;
}

/* A tab press only activates and shows its own pressed face; it never arms
 * docking, with or without Ctrl, unless the tab is already active. */
static int tab_press(uint64_t id)
{
    (void)SHOW(rmgui_dock_activate)(&dk.dock, id);
    dk.grab = GRAB_TAB;
    dk.grab_id = id;
    dk.current = id;
    set_last("activate:%s", panel_name(id));
    report("docking", RMGUI_INPUT_RESULT_CHANGE, (int)id);
    return 1;
}

/* Arm the dock token for panel `id` alone, or for its whole group. */
static int dock_grab_press(uint64_t id, int x, int y, int block)
{
    if ((block ? SHOW(rmgui_dock_drag_begin_group)(&dk.dock, id)
               : SHOW(rmgui_dock_drag_begin)(&dk.dock, id)) != 0)
        return 0;
    dk.grab = GRAB_DOCK;
    dk.grab_id = id;
    dk.block = block;
    dk.grab_x = x;
    dk.grab_y = y;
    dk.dragging = dk.preview_ok = 0;
    dk.current = id;
    set_last(block ? "block:%s" : "dock:%s", panel_name(id));
    report("docking", RMGUI_INPUT_RESULT_CHANGE, (int)id);
    return 1;
}

/* A press on floating group `grp`'s chrome outside its tabs: Ctrl on the
 * header band arms the whole-group dock drag; otherwise a frame part arms
 * the frame drag. 1 when a grab was taken. */
static int frame_press(const rmgui_dock_node_t *grp, const pane_t *pane,
                       int x, int y, const rmgui_input_t *in)
{
    uint64_t id = group_active_id(grp);
    rmgui_window_frame_part_t part =
        SHOW(rmgui_window_frame_part_at)(&pane->w, x, y);
    rmgui_rect_t out;
    int header = (int)grp->count > 1 ? dk.dock.tab_height : dk.dock.title_height;

    if (part == RMGUI_WINDOW_FRAME_PART_NONE)
        return 0;
    if (part == RMGUI_WINDOW_FRAME_PART_MOVE &&
        (g.pointer_mods & RMGUI_INPUT_MOD_CTRL) != 0)
        return dock_grab_press(id, x, y, 1);
    dk.frame_min = (rmgui_size_t){dpx(DOCK_MIN_W), header + dpx(DOCK_MIN_H)};
    (void)SHOW(rmgui_window_frame_drag)(&dk.frame_drag, &pane->w, dk.frame_min,
                                        dk.canvas, NULL, in, &out);
    if (dk.frame_drag.part == RMGUI_WINDOW_FRAME_PART_NONE)
        return 0;
    dk.grab = GRAB_FRAME;
    dk.grab_id = id;
    dk.frame_saved = grp->frame;
    set_last("frame:%s", panel_name(id));
    report("docking", RMGUI_INPUT_RESULT_CHANGE, (int)part);
    return 1;
}

/* A press inside group `slot`: a tab selects (Ctrl on the active tab arms
 * that panel's dock drag); Ctrl on the rest of the header arms the whole
 * group's; a floating frame part moves or resizes; the fitted viewport
 * routes to the active panel's content. */
static int group_press(rmgui_target_t *target, int prepare, int slot, int x, int y, const rmgui_input_t *in)
{
    (void)target;
    (void)prepare;

    const rmgui_dock_node_t *grp = &dk.dock.nodes[slot];
    uint64_t id = group_active_id(grp), tab;
    int ctrl = (g.pointer_mods & RMGUI_INPUT_MOD_CTRL) != 0;
    pane_t pane;

    if (grp->floating) {
        (void)SHOW(rmgui_dock_raise)(&dk.dock, id);
        set_last("raise:%s", panel_name(id));
    }
    if (pane_of(grp, id, &pane) != 0) {
        dk.grab = GRAB_PANEL;
        return 1;
    }
    tab = tab_at(grp, pane.w.drag_handle, x, y);
    if (tab != 0)
        return ctrl && tab == id ? dock_grab_press(tab, x, y, 0) : tab_press(tab);
    dk.current = id;
    if (grp->floating) {
        if (frame_press(grp, &pane, x, y, in))
            return 1;
    } else if (ctrl && rect_contains(pane.w.drag_handle, x, y)) {
        return dock_grab_press(id, x, y, 1);
    }
    if (rect_contains(pane.fit, x, y) &&
        content_event(id, pane.fit, in).captured) {
        dk.grab = GRAB_CONTENT;
        dk.grab_id = id;
        return 1;
    }
    dk.grab = GRAB_PANEL;
    return 1;
}

/* A press on a split separator: the pointer now owns its ratio. */
static int split_press(int slot)
{
    rmgui_dock_node_t n;
    if (SHOW(rmgui_dock_node)(&dk.dock, (uint8_t)slot, &n) != 0)
        return 0;
    dk.grab = GRAB_SPLIT;
    dk.split_slot = (uint8_t)slot;
    dk.split_saved = n.ratio;
    (void)snprintf(dk.last, sizeof dk.last, "split:%d", slot);
    report("docking", RMGUI_INPUT_RESULT_CHANGE, slot);
    return 1;
}

static int dock_press(rmgui_target_t *target, int prepare, int x, int y, const rmgui_input_t *in)
{
    int slot;
    if (dk.grab != GRAB_NONE)
        return 1;
    slot = group_at(x, y);
    if (slot >= 0)
        return group_press(target, prepare, slot, x, y, in);
    slot = split_at(x, y);
    if (slot >= 0)
        return split_press(slot);
    dk.grab = GRAB_PANEL;
    return 1;
}

/* The insertion boundary 0..count under x in group `grp`'s header. */
static int header_boundary(const rmgui_dock_node_t *grp, int x)
{
    rmgui_rect_t band = header_band(grp);
    int j;
    for (j = 0; j < (int)grp->count; ++j) {
        rmgui_rect_t face = header_face(grp, band, j);
        if (x < face.x + face.w / 2)
            break;
    }
    return j;
}

/* A thin marker at insertion boundary `at` of group `grp`'s header. */
static rmgui_rect_t boundary_marker(const rmgui_dock_node_t *grp, int at)
{
    rmgui_rect_t band = header_band(grp);
    rmgui_rect_t face = header_face(grp, band, at < (int)grp->count ? at : (int)grp->count - 1);
    int x = at < (int)grp->count ? face.x : face.x + face.w;
    int width = dpx(2);
    if (x + width > band.x + band.w)
        x = band.x + band.w - width;
    return (rmgui_rect_t){x, band.y, width, band.h};
}

/* Hover the dock token at (x, y). Over a header the pointer picks a
 * measured face boundary, handed to the model as the matching proportional
 * strip point, and the marker is that same boundary; a whole group over its
 * own header (or a singleton over its own title) stays as it is, so the
 * marker is the unchanged header. */
static void dock_hover(int x, int y)
{
    int over = group_at(x, y);
    int boundary = -1;
    rmgui_dock_window_t target, source;

    dk.marker = (rmgui_rect_t){0, 0, 0, 0};
    if (over >= 0 && rect_contains(dk.dock.nodes[over].strip, x, y)) {
        const rmgui_dock_node_t *grp = &dk.dock.nodes[over];
        boundary = header_boundary(grp, x);
        x = grp->strip.x + (int)((int64_t)grp->strip.w * boundary / (int)grp->count);
        if (x >= grp->strip.x + grp->strip.w)
            x = grp->strip.x + grp->strip.w - 1;
    }
    dk.preview_ok =
        SHOW(rmgui_dock_drag_hover)(&dk.dock, x, y, &dk.preview) == 0;
    if (!dk.preview_ok)
        return;
    dk.marker = dk.preview.rect;
    if (dk.preview.placement != RMGUI_DOCK_TAB || dk.preview.target == 0 ||
        SHOW(rmgui_dock_window)(&dk.dock, dk.preview.target, &target) != 0 ||
        SHOW(rmgui_dock_window)(&dk.dock, dk.grab_id, &source) != 0)
        return;
    {
        const rmgui_dock_node_t *grp = &dk.dock.nodes[target.group];
        if (target.group == source.group && (dk.block || (int)grp->count == 1))
            dk.marker = header_band(grp);
        else
            dk.marker = boundary_marker(
                grp, target.group == (size_t)over && boundary >= 0 ? boundary
                                                            : (int)grp->count);
    }
}

static int dock_move(rmgui_target_t *target, int prepare, int x, int y, const rmgui_input_t *in)
{
    if (dk.grab == GRAB_DOCK) {
        if ((g.pointer_mods & RMGUI_INPUT_MOD_CTRL) == 0) {
            let_go(target, prepare);
            set_last("cancel:ctrl-release", NULL);
            report("docking", RMGUI_INPUT_RESULT_CANCEL, 0);
            return 1;
        }
        if (!dk.dragging) {
            int dx = x - dk.grab_x;
            int dy = y - dk.grab_y;
            if (dx < DRAG_THRESHOLD && dx > -DRAG_THRESHOLD &&
                dy < DRAG_THRESHOLD && dy > -DRAG_THRESHOLD)
                return 1;
            dk.dragging = 1;
        }
        dock_hover(x, y);
        return 1;
    }
    if (dk.grab == GRAB_FRAME) {
        pane_t pane;
        rmgui_input_result_t d;
        rmgui_rect_t out;
        if (pane_of_id(dk.grab_id, &pane) != 0)
            return 1;
        d = SHOW(rmgui_window_frame_drag)(&dk.frame_drag, &pane.w, dk.frame_min,
                                          dk.canvas, NULL, in, &out);
        if (d.kind == RMGUI_INPUT_RESULT_CHANGE)
            (void)SHOW(rmgui_dock_float_frame)(&dk.dock, dk.grab_id, out);
        return 1;
    }
    if (dk.grab == GRAB_SPLIT) {
        rmgui_dock_node_t n;
        if (SHOW(rmgui_dock_node)(&dk.dock, dk.split_slot, &n) == 0)
            (void)SHOW(rmgui_dock_resize_split)(
                &dk.dock, dk.split_slot,
                n.kind == RMGUI_DOCK_SPLIT_H ? x : y);
        return 1;
    }
    if (dk.grab == GRAB_CONTENT) {
        /* A held scrollbar follows its pane's viewport, empty if gone. */
        pane_t pane;
        (void)pane_of_id(dk.grab_id, &pane);
        (void)content_event(dk.grab_id, pane.fit, in);
        return 1;
    }
    if (dk.grab == GRAB_NONE) {
        int slot = group_at(x, y);
        pane_t pane;
        if (slot >= 0) {
            uint64_t id = group_active_id(&dk.dock.nodes[slot]);
            if (pane_of(&dk.dock.nodes[slot], id, &pane) == 0 &&
                rect_contains(pane.fit, x, y))
                (void)docking_content_input(id, pane.fit, &dk.dock,
                                            dk.current, in);
        }
    }
    return 0;
}

/* Release the dock token: refresh its preview at the release point, then
 * let the token's own commit apply it, which refuses a stale preview. */
static int dock_commit(int x, int y)
{
    dock_hover(x, y);
    if (!dk.preview_ok) {
        SHOW(rmgui_dock_drag_cancel)(&dk.dock);
        return 0;
    }
    return SHOW(rmgui_dock_drag_commit)(&dk.dock) == 0;
}

static int dock_release(rmgui_target_t *target, int prepare, int x, int y, const rmgui_input_t *in)
{
    if (dk.grab == GRAB_DOCK) {
        if ((g.pointer_mods & RMGUI_INPUT_MOD_CTRL) == 0) {
            let_go(target, prepare);
            set_last("cancel:ctrl-release", NULL);
            report("docking", RMGUI_INPUT_RESULT_CANCEL, 0);
            return 1;
        }
        if (dk.dragging) {
            int ok = dock_commit(x, y);
            if (ok) {
                rmgui_dock_window_t w;
                int floated = SHOW(rmgui_dock_window)(&dk.dock, dk.grab_id,
                                                      &w) == 0 && w.floating;
                (void)snprintf(dk.last, sizeof dk.last, "commit:%s:%s",
                               panel_name(dk.grab_id),
                               floated ? "float" : "dock");
            } else {
                set_last("commit-refused", NULL);
            }
            report("docking", ok ? RMGUI_INPUT_RESULT_CHANGE
                                 : RMGUI_INPUT_RESULT_REFUSED,
                   (int)dk.grab_id);
        } else {
            SHOW(rmgui_dock_drag_cancel)(&dk.dock);
        }
    } else if (dk.grab == GRAB_FRAME) {
        memset(&dk.frame_drag, 0, sizeof dk.frame_drag);
        set_last("frame-end:%s", panel_name(dk.grab_id));
    } else if (dk.grab == GRAB_CONTENT) {
        /* The release ends the content's drag even in an empty viewport. */
        pane_t pane;
        (void)pane_of_id(dk.grab_id, &pane);
        (void)content_event(dk.grab_id, pane.fit, in);
    }
    dk.grab = GRAB_NONE;
    dk.dragging = 0;
    dk.preview_ok = 0;
    dk.block = 0;
    return 1;
}

/* A wheel over the visible fitted viewport scrolls that panel's content. */
static int dock_wheel(rmgui_target_t *target, int prepare, const rmgui_input_t *in)
{
    (void)target;
    (void)prepare;

    int slot = group_at(in->u.wheel.x, in->u.wheel.y);
    uint64_t id;
    pane_t pane;
    if (slot < 0)
        return 0;
    id = group_active_id(&dk.dock.nodes[slot]);
    if (pane_of(&dk.dock.nodes[slot], id, &pane) != 0 ||
        !rect_contains(pane.fit, in->u.wheel.x, in->u.wheel.y))
        return 0;
    return content_event(id, pane.fit, in).consumed;
}

/* DELETE removes the current panel; the model collapses what empties. */
static int dock_delete(void)
{
    int i = panel_index(dk.current);
    if (i < 0 || !panel_present(i)) {
        report("docking", RMGUI_INPUT_RESULT_REFUSED, 0);
        return 1;
    }
    if (SHOW(rmgui_dock_remove)(&dk.dock, dk.current) == 0) {
        set_last("remove:%s", panel_name(dk.current));
        report("docking", RMGUI_INPUT_RESULT_CHANGE, (int)dk.current);
        dk.current = 0;
    } else {
        report("docking", RMGUI_INPUT_RESULT_REFUSED, 0);
    }
    return 1;
}

/* ctrl+left/right: the current tab moves one slot within its group. */
static int dock_reorder(int dir)
{
    rmgui_dock_window_t w;
    rmgui_dock_node_t g;
    int at, to;

    if (dk.current == 0 ||
        SHOW(rmgui_dock_window)(&dk.dock, dk.current, &w) != 0 ||
        SHOW(rmgui_dock_node)(&dk.dock, w.group, &g) != 0 || (int)g.count < 2) {
        report("docking", RMGUI_INPUT_RESULT_REFUSED, 0);
        return 1;
    }
    at = w.index;
    to = at + dir;
    if (to < 0 || to >= (int)g.count) {
        report("docking", RMGUI_INPUT_RESULT_REFUSED, at);
        return 1;
    }
    if (SHOW(rmgui_dock_move)(&dk.dock, dk.current,
                              g.ids[at == 0 ? 1 : 0], RMGUI_DOCK_TAB,
                              (uint8_t)to, (rmgui_rect_t){0, 0, 0, 0}) == 0) {
        set_last("reorder:%s", panel_name(dk.current));
        report("docking", RMGUI_INPUT_RESULT_CHANGE, to);
    } else {
        report("docking", RMGUI_INPUT_RESULT_REFUSED, at);
    }
    return 1;
}

/* Arrow keys follow the TAB element's own selection policy; the dock model
 * remains the sole owner of the active member. */
static int dock_step(const rmgui_input_t *in)
{
    rmgui_dock_window_t w;
    rmgui_dock_node_t group;
    rmgui_tab_item_t items[PANELS];
    uint64_t saved[PANELS];
    uint8_t disabled[PANELS] = {0};
    rmgui_tab_t strip;
    rmgui_input_result_t result;
    int i;

    if (dk.current == 0 ||
        SHOW(rmgui_dock_window)(&dk.dock, dk.current, &w) != 0 ||
        SHOW(rmgui_dock_node)(&dk.dock, w.group, &group) != 0)
        return 0;
    for (i = 0; i < (int)group.count; ++i)
        items[i] = (rmgui_tab_item_t){group.ids[i], group.ids[i], 0};
    if (SHOW(rmgui_tab_init)(&strip, items, (int)group.count, saved, disabled, PANELS, group.active) != 0)
        return 0;
    result = SHOW(rmgui_tab_input)(&strip, NULL, in);
    if (result.kind != RMGUI_INPUT_RESULT_CHANGE)
        return 0;
    dk.current = group.ids[result.value];
    if (SHOW(rmgui_dock_activate)(&dk.dock, dk.current) != 0)
        return 0;
    set_last("activate:%s", panel_name(dk.current));
    report("docking", RMGUI_INPUT_RESULT_CHANGE, result.value);
    return 1;
}


static int dock_key(rmgui_target_t *target, int prepare, const rmgui_input_t *in)
{
    int mods = in->u.key.mods;

    if (in->u.key.key == RMGUI_INPUT_KEY_ESCAPE) {
        if (dk.grab == GRAB_DOCK && dk.dock.drag.held) {
            let_go(target, prepare);
            set_last("cancel:%s", panel_name(dk.grab_id));
            report("docking", RMGUI_INPUT_RESULT_CANCEL, 0);
            return 1;
        }
        if (dk.grab == GRAB_FRAME) {
            (void)SHOW(rmgui_dock_float_frame)(&dk.dock, dk.grab_id,
                                               dk.frame_saved);
            let_go(target, prepare);
            set_last("frame-cancel:%s", panel_name(dk.grab_id));
            report("docking", RMGUI_INPUT_RESULT_CANCEL, 0);
            return 1;
        }
        if (dk.grab == GRAB_SPLIT) {
            (void)SHOW(rmgui_dock_split_ratio)(&dk.dock, dk.split_slot,
                                               dk.split_saved);
            let_go(target, prepare);
            set_last("split-cancel", NULL);
            report("docking", RMGUI_INPUT_RESULT_CANCEL, 0);
            return 1;
        }
        if (dk.grab != GRAB_NONE) {
            let_go(target, prepare);
            set_last("cancel", NULL);
            report("docking", RMGUI_INPUT_RESULT_CANCEL, 0);
            return 1;
        }
        return 0;
    }
    if (in->u.key.key == RMGUI_INPUT_KEY_DELETE && mods == 0)
        return dock_delete();
    if ((in->u.key.key == RMGUI_INPUT_KEY_LEFT ||
         in->u.key.key == RMGUI_INPUT_KEY_RIGHT) &&
        (mods & RMGUI_INPUT_MOD_CTRL) != 0)
        return dock_reorder(in->u.key.key == RMGUI_INPUT_KEY_RIGHT ? 1 : -1);
    if ((in->u.key.key == RMGUI_INPUT_KEY_LEFT ||
         in->u.key.key == RMGUI_INPUT_KEY_RIGHT) && mods == 0)
        return dock_step(in);
    return 0;
}

static int event_dock(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_target_t cpu_target = rmgui_target_cpu(&g.fb);
    rmgui_target_t *target = &cpu_target;
    int prepare = 0;

    int x, y;

    (void)index;

    if (cell != CELL_CANVAS || !arrange())
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE) {
        let_go(target, prepare);
        return 1;
    }
    if (in->kind == RMGUI_INPUT_KIND_KEY)
        return dock_key(target, prepare, in);
    if (in->kind == RMGUI_INPUT_KIND_WHEEL)
        return dock_wheel(target, prepare, in);
    if (in->kind != RMGUI_INPUT_KIND_POINTER_PRESS &&
        in->kind != RMGUI_INPUT_KIND_POINTER_MOVE &&
        in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE)
        return 0;
    x = in->u.pointer.x;
    y = in->u.pointer.y;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
        return dock_press(target, prepare, x, y, in);
    if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE)
        return dock_move(target, prepare, x, y, in) || rect_contains(dk.canvas, x, y);
    return dock_release(target, prepare, x, y, in);
}

/* A secondary click re-adds every closed panel at its default place, with
 * its content lock. */
static int context_dock(int x, int y)
{
    int restored = 0;
    int i;

    if (!arrange() || !rect_contains(dk.canvas, x, y))
        return 0;
    for (i = 0; i < PANELS; ++i) {
        uint64_t docked = 0;
        int j;
        if (panel_present(i))
            continue;
        for (j = 0; j < PANELS; ++j) {
            rmgui_dock_window_t w;
            if (panel_present(j) &&
                SHOW(rmgui_dock_window)(&dk.dock, PANEL[j].id, &w) == 0 &&
                !w.floating) {
                docked = PANEL[j].id;
                break;
            }
        }
        switch (i) {
        case 0: /* project: left of the first docked group */
            restored |= add_panel(i, docked,
                                  docked != 0 ? RMGUI_DOCK_LEFT : RMGUI_DOCK_TAB,
                                  (rmgui_rect_t){0, 0, 0, 0}) == 0;
            break;
        case 2: /* console: beside editor, else any docked group */
            if (panel_present(1))
                docked = PANEL[1].id;
            restored |= add_panel(i, docked, RMGUI_DOCK_TAB,
                                  (rmgui_rect_t){0, 0, 0, 0}) == 0;
            break;
        case 3: /* inspector: floating at its default frame */
            restored |= add_panel(i, 0, RMGUI_DOCK_FLOAT,
                                  default_float_frame(dk.canvas)) == 0;
            break;
        default: /* editor: into any docked group, or the empty root */
            restored |= add_panel(i, docked, RMGUI_DOCK_TAB,
                                  (rmgui_rect_t){0, 0, 0, 0}) == 0;
            break;
        }
    }
    set_last(restored ? "restore" : "restore-none", NULL);
    report("docking", restored ? RMGUI_INPUT_RESULT_CHANGE
                               : RMGUI_INPUT_RESULT_REFUSED,
           restored);
    return 1;
}

/* --------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &dk.nodes[cell]) != 0)
        return -1;
    dk.built[cell] = 1;
    return 0;
}

static int build_dock(int parent)
{
    rmgui_layout_node_t body =
        node_new(node_id(TAG_EXHIBIT, CELL_BODY), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t row =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 1), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t canvas =
        node_new(node_id(TAG_EXHIBIT, CELL_CANVAS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    rmgui_layout_node_t readout =
        node_new(node_id(TAG_EXHIBIT, CELL_READOUT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    size_t row_index = 0;
    int line_h = rmgui_font_line_height(body_px());

    dk.entered = 1;
    memset(dk.built, 0, sizeof dk.built);
    body.flex = 1;
    body.min_w = 0;
    body.gap = dpx(ROW_GAP);
    body.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    body.pad_l = body.pad_t = body.pad_r = body.pad_b = dpx(MARGIN);
    row.gap = dpx(MARGIN);
    row.min_w = 0;
    row.flex = 1;
    row.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    canvas.flex = 1;
    canvas.min_w = dpx(280);
    canvas.min_h = dpx(360);
    canvas.preferred_w = dpx(640);
    canvas.preferred_h = dpx(420);
    canvas.focusable = 1;
    readout.preferred_w = dpx(READOUT_W);
    readout.preferred_h = READOUT_LINES * line_h + 2 * dpx(READOUT_PAD);
    readout.align_v = RMGUI_LAYOUT_ALIGN_START;
    if (add_cell(&body, parent, CELL_BODY) != 0 ||
        add_paragraph((int)dk.nodes[CELL_BODY],
            text_slot(NULL, "Caller-owned docking: %d tree nodes, %d tab IDs and %d aspect locks; drag, split and close panels to inspect the live tree.",
                DOCK_NODE_CAPACITY, DOCK_NODE_CAPACITY * PANELS, PANELS),
            -1, 0, 0, 0) != 0 ||
        add_paragraph((int)dk.nodes[CELL_BODY],
                      text_slot(NULL, "%s",
                                "Ctrl+drag a title or empty tab strip to move the whole "
                                "group, or the active tab to move it alone: onto a header to "
                                "merge, a content edge to split, outside to float. Releasing "
                                "Ctrl cancels. A floating header moves and its corner "
                                "resizes without Ctrl. Editor keeps 3:4, Inspector 1:1."),
                      -1, 1, 0, 0) != 0 ||
        node_append(&row, (int)dk.nodes[CELL_BODY], &row_index) != 0 ||
        add_cell(&canvas, (int)row_index, CELL_CANVAS) != 0 ||
        add_cell(&readout, (int)row_index, CELL_READOUT) != 0)
        return -1;
    return 0;
}

static void leave_dock(void)
{
    rmgui_target_t cpu_target = rmgui_target_cpu(&g.fb);
    rmgui_target_t *target = &cpu_target;
    int prepare = 0;

    if (dk.grab == GRAB_SPLIT)
        (void)SHOW(rmgui_dock_split_ratio)(&dk.dock, dk.split_slot,
                                           dk.split_saved);
    if (dk.grab != GRAB_NONE && g.press_target == TARGET_EXHIBIT) {
        g.press_target = TARGET_NONE;
        g.press_exhibit = 0;
        g.press_node = -1;
        g.pointer_down = 0;
    }
    let_go(target, prepare);
    dk.entered = 0;
    dk.arranged = 0;
}

/* ------------------------------------------------------------ painting */

static rmgui_color_t opaque(rmgui_color_t color)
{
    color.a = 255;
    return color;
}

static void fill(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t color)
{
    rmgui_rect_t part = rmgui_rect_intersect(r, clip);
    if (part.w > 0 && part.h > 0)
        showcase_rmgui_draw_fill_rect(target, prepare, part, color);
}

/* Paint each measured TAB face and the canonical shelf in the header band. */
static void paint_strip(rmgui_target_t *target, int prepare, const rmgui_dock_node_t *grp, rmgui_rect_t band,
                        rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs, shelf;
    rmgui_rect_t selected = {0, 0, 0, 0};
    int slot = (int)(grp - dk.dock.nodes);
    int i;

    if (resolve(RMGUI_STYLE_CLASS_TAB, RMGUI_STYLE_STATE_NORMAL, &shelf) != 0)
        return;
    fill(target, prepare, band, clip, opaque(shelf.background));
    if (showcase_tabs_segmented(&shelf)) {
        rmgui_rect_t first = tab_rect(grp, band, 0);
        rmgui_rect_t last = tab_rect(grp, band, (int)grp->count - 1);
        rmgui_rect_t bar = {first.x, first.y, last.x + last.w - first.x, first.h};
        showcase_rmgui_tab_paint_shelf(target, prepare, &shelf, bar, clip, selected);
    }
    for (i = 0; i < (int)grp->count; ++i) {
        rmgui_rect_t tab = tab_rect(grp, band, i);
        int p = panel_index(grp->ids[i]);
        rmgui_style_states_t state = RMGUI_STYLE_STATE_NORMAL;
        int hovered;
        if (p < 0 || tab.w <= 0)
            continue;
        hovered = g.pointer_inside && rect_contains(tab, g.pointer_x, g.pointer_y) &&
                  group_at(g.pointer_x, g.pointer_y) == slot;
        if (hovered)
            state |= RMGUI_STYLE_STATE_HOVER;
        if (hovered && dk.grab == GRAB_TAB && dk.grab_id == grp->ids[i])
            state |= RMGUI_STYLE_STATE_PRESSED;
        if (grp->active == (size_t)i) {
            state |= RMGUI_STYLE_STATE_SELECTED;
            if (g.focus_target == TARGET_EXHIBIT)
                state |= RMGUI_STYLE_STATE_FOCUSED;
            selected = tab;
        }
        if (resolve(RMGUI_STYLE_CLASS_TAB, state, &rs) == 0)
            showcase_rmgui_tab_paint_segment(target, prepare, &g.font, &rs, tab, clip,
                PANEL[p].title, (int)grp->count == 1 ? RMGUI_TAB_SEGMENT_SINGLE :
                i == 0 ? RMGUI_TAB_SEGMENT_FIRST : i + 1 == (int)grp->count ?
                RMGUI_TAB_SEGMENT_LAST : RMGUI_TAB_SEGMENT_MIDDLE);
    }
    if (!showcase_tabs_segmented(&shelf))
        ((void)SHOW(rmgui_tab_paint_shelf), showcase_rmgui_tab_paint_shelf)(target, prepare, &shelf, band, clip, selected);
}

/* One group: its WINDOW frame (a singleton's title, else no title row),
 * the TAB band of a group of several, the client's letterbox and the
 * active panel's content in its fitted viewport. The content module is
 * called even for an empty viewport, so its record follows this frame. */
static void paint_group(rmgui_target_t *target, int prepare, const rmgui_dock_node_t *grp, rmgui_rect_t clip)
{
    uint64_t id = group_active_id(grp);
    int p = panel_index(id);
    pane_t pane;

    if (p < 0)
        return;
    if (pane_of(grp, id, &pane) == 0) {
        if (g.skin != 0 && grp->floating)
            showcase_rmgui_window_frame_paint_shadow(target, prepare, &pane.rs, &pane.w, clip);
        showcase_rmgui_window_frame_paint(target, prepare, &g.font, &pane.rs, &pane.w, clip,
                                 (int)grp->count == 1 ? PANEL[p].title : NULL, NULL);
        if ((int)grp->count > 1)
            paint_strip(target, prepare, grp, pane.w.drag_handle, clip);
        if (showcase_rmgui_skin_paint(target, prepare, &pane.rs, RMGUI_SKIN_TARGET_WINDOW,
                             RMGUI_SKIN_PART_BODY, pane.rs.states,
                             pane.client, clip, pane.rs.skin_origin_x,
                             pane.rs.skin_origin_y) != 1)
            fill(target, prepare, pane.client, clip, opaque(g.style.colors.background));
    }
    docking_content_paint(target, prepare, id, pane.fit, rmgui_rect_intersect(clip, pane.client),
                          &dk.dock, dk.current);
}

/* The drop preview: the model's split/float rect, or the exact measured
 * header insertion boundary. */
static void paint_preview(rmgui_target_t *target, int prepare, rmgui_rect_t clip)
{
    rmgui_color_t tint = g.style.colors.accent;
    rmgui_color_t edge = g.style.colors.accent;
    rmgui_rect_t r;
    if (!dk.dragging || !dk.preview_ok)
        return;
    r = rmgui_rect_intersect(dk.marker, clip);
    if (r.w <= 0 || r.h <= 0)
        return;
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TAB, RMGUI_SKIN_TARGET_TAB,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_SELECTED,
                             dk.marker, clip) == 1)
        return;
    tint.a = 96;
    edge.a = 220;
    fill(target, prepare, r, clip, tint);
    fill(target, prepare, (rmgui_rect_t){r.x, r.y, r.w, 1}, clip, edge);
    fill(target, prepare, (rmgui_rect_t){r.x, r.y + r.h - 1, r.w, 1}, clip, edge);
    fill(target, prepare, (rmgui_rect_t){r.x, r.y, 1, r.h}, clip, edge);
    fill(target, prepare, (rmgui_rect_t){r.x + r.w - 1, r.y, 1, r.h}, clip, edge);
}

static void paint_canvas(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    uint8_t floats[PANELS];
    int count;
    rmgui_rect_t clip = rmgui_rect_intersect(node->clip, dk.canvas);
    int i, k;

    fill(target, prepare, dk.canvas, clip, opaque(g.style.colors.background));
    for (i = 0; i < DOCK_NODE_CAPACITY; ++i) {
        const rmgui_dock_node_t *n = &dk.dock.nodes[i];
        if (!n->used || n->floating)
            continue;
        if (n->kind == RMGUI_DOCK_GROUP) {
            paint_group(target, prepare, n, clip);
        } else if (n->splitter.w > 0 && n->splitter.h > 0) {
            int held = dk.grab == GRAB_SPLIT && dk.split_slot == i;
            if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_BUTTON, RMGUI_SKIN_TARGET_BUTTON,
                                     RMGUI_SKIN_PART_FACE,
                                     held ? RMGUI_STYLE_STATE_PRESSED : RMGUI_STYLE_STATE_NORMAL,
                                     n->splitter, clip) != 1)
                fill(target, prepare, n->splitter, clip,
                     opaque(held ? g.style.colors.accent
                                 : g.style.colors.border_strong));
        }
    }
    count = float_slots(floats);
    for (k = 0; k < count; ++k)
        paint_group(target, prepare, &dk.dock.nodes[floats[k]], clip);
    paint_preview(target, prepare, clip);
}

static void label(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, const char *text,
                  int font_px, rmgui_color_t color)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, r.x, r.y, text, strlen(text),
                     font_px, color);
}

/* The readout's live tree and drag lines, with the dock vocabulary spelled
 * from the name tables (painting them whole is what records them). */
static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    shown_line_t tree, drag;
    int line_h = rmgui_font_line_height(body_px());
    int x = node->rect.x + dpx(READOUT_PAD);
    int y = node->rect.y + dpx(READOUT_PAD);
    char text[RMGUI_SHOWCASE_LABEL_CAP];
    size_t used;
    int i, j;

    memset(&tree, 0, sizeof tree);
    shown_line_printf(&tree, "nodes:");
    for (i = 0; i < DOCK_NODE_CAPACITY; ++i) {
        const rmgui_dock_node_t *n = &dk.dock.nodes[i];
        if (!n->used)
            continue;
        shown_line_printf(&tree, " %d:", i);
        shown_line_name(&tree, DOCK_KIND_NAMES, NAMES_COUNT(DOCK_KIND_NAMES),
                        (int)n->kind, DOCK_PREFIX);
        if (n->kind == RMGUI_DOCK_GROUP) {
            shown_line_printf(&tree, "=");
            for (j = 0; j < (int)n->count; ++j)
                shown_line_printf(&tree, "%s%s", j != 0 ? "," : "",
                                  panel_name(n->ids[j]));
            if (n->floating)
                shown_line_printf(&tree, "(float,z=%lu)", (unsigned long)n->z);
        } else {
            shown_line_printf(&tree, "(%lu)", (unsigned long)n->ratio);
        }
    }
    shown_line_paint(target, prepare, &tree, node->rect, node->clip, x, y, g.style.colors.text);
    memset(&drag, 0, sizeof drag);
    shown_line_printf(&drag, "drag: ");
    if (dk.grab == GRAB_DOCK && dk.dock.drag.held) {
        shown_line_printf(&drag, "%s %s", dk.block ? "group" : "tab",
                          panel_name(dk.grab_id));
        if (dk.dragging && dk.preview_ok) {
            shown_line_printf(&drag, " -> ");
            shown_line_name(&drag, DOCK_PLACEMENT_NAMES,
                            NAMES_COUNT(DOCK_PLACEMENT_NAMES),
                            (int)dk.preview.placement, DOCK_PREFIX);
            if (dk.preview.placement != RMGUI_DOCK_FLOAT) {
                shown_line_printf(&drag, " %s", panel_name(dk.preview.target));
                if (dk.preview.placement == RMGUI_DOCK_TAB &&
                    dk.preview.index != RMGUI_DOCK_NONE)
                    shown_line_printf(&drag, "[%u]", (unsigned)dk.preview.index);
            }
        }
    } else if (dk.grab == GRAB_FRAME) {
        shown_line_printf(&drag, "frame %s", panel_name(dk.grab_id));
    } else if (dk.grab == GRAB_SPLIT) {
        shown_line_printf(&drag, "split %d", (int)dk.split_slot);
    } else if (dk.grab == GRAB_CONTENT) {
        shown_line_printf(&drag, "scroll %s", panel_name(dk.grab_id));
    } else {
        shown_line_printf(&drag, "-");
    }
    shown_line_paint(target, prepare, &drag, node->rect, node->clip, x, y + line_h,
                     g.style.colors.text);
    used = 0;
    for (i = 0; i < PANELS; ++i) {
        int n;
        if (panel_present(i))
            continue;
        n = snprintf(text + used, sizeof text - used, "%s%s", used ? "," : "",
                     PANEL[i].name);
        if (n > 0)
            used += (size_t)n;
    }
    if (used == 0)
        (void)snprintf(text, sizeof text, "-");
    {
        char line[sizeof text + RMGUI_SHOWCASE_LABEL_CAP];
        (void)snprintf(line, sizeof line, "current: %s; closed: %s",
                       dk.current != 0 ? panel_name(dk.current) : "-", text);
        label(target, prepare, (rmgui_rect_t){x, y + 2 * line_h, node->rect.w, line_h}, node->clip,
              line, body_px(), g.style.colors.text);
        (void)snprintf(line, sizeof line,
                       "generation=%lu windows=%u last=%s",
                       (unsigned long)dk.dock.generation,
                       (unsigned)dk.dock.window_count, dk.last);
        label(target, prepare, (rmgui_rect_t){x, y + 3 * line_h, node->rect.w, line_h}, node->clip,
              line, body_px(), g.style.colors.text_muted);
        /* While the token is held, the backend its commit calls: painting
         * the name is what records it. */
        if (dk.grab == GRAB_DOCK && dk.dock.drag.held)
            (void)snprintf(line, sizeof line, "commit: %s",
                           exhibit(dk.block ? "rmgui_dock_move_group"
                                            : "rmgui_dock_move"));
        else
            (void)snprintf(line, sizeof line, "%s",
                           "DELETE removes; right-click restores");
        label(target, prepare, (rmgui_rect_t){x, y + 4 * line_h, node->rect.w, line_h}, node->clip,
              line, body_px(), g.style.colors.text_muted);
    }
    memset(&tree, 0, sizeof tree);
    shown_line_printf(&tree, "nodes:");
    for (i = RMGUI_DOCK_GROUP; i <= RMGUI_DOCK_SPLIT_V; ++i) {
        shown_line_printf(&tree, " ");
        shown_line_name(&tree, DOCK_KIND_NAMES, NAMES_COUNT(DOCK_KIND_NAMES),
                        i, DOCK_PREFIX);
    }
    shown_line_paint(target, prepare, &tree, node->rect, node->clip, x, y + 5 * line_h,
                     g.style.colors.text_muted);
    memset(&tree, 0, sizeof tree);
    shown_line_printf(&tree, "split:");
    for (i = RMGUI_DOCK_LEFT; i <= RMGUI_DOCK_BOTTOM; ++i) {
        shown_line_printf(&tree, " ");
        shown_line_name(&tree, DOCK_PLACEMENT_NAMES,
                        NAMES_COUNT(DOCK_PLACEMENT_NAMES), i, DOCK_PREFIX);
    }
    shown_line_paint(target, prepare, &tree, node->rect, node->clip, x, y + 6 * line_h,
                     g.style.colors.text_muted);
    memset(&tree, 0, sizeof tree);
    shown_line_printf(&tree, "merge:");
    for (i = RMGUI_DOCK_TAB; i <= RMGUI_DOCK_FLOAT; ++i) {
        shown_line_printf(&tree, " ");
        shown_line_name(&tree, DOCK_PLACEMENT_NAMES,
                        NAMES_COUNT(DOCK_PLACEMENT_NAMES), i, DOCK_PREFIX);
    }
    shown_line_paint(target, prepare, &tree, node->rect, node->clip, x, y + 7 * line_h,
                     g.style.colors.text_muted);
}

static void paint_dock(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                       int cell)
{
    (void)index;
    if (!node->visible || (cell != CELL_CANVAS && cell != CELL_READOUT) ||
        !arrange())
        return;
    if (cell == CELL_CANVAS)
        paint_canvas(target, prepare, node);
    else
        paint_readout(target, prepare, node);
}

/* ------------------------------------------------------------ hotspots */

static int push(const char *kind, const char *label, rmgui_rect_t r)
{
    r = rmgui_rect_intersect(r, dk.canvas);
    return r.w > 0 && r.h > 0 ? push_hotspot(kind, label, g.page, r) : 0;
}

/* One group's hotspots: its TAB faces and empty strip, or its title; the
 * active panel's fitted content; the group; a float's resize corner. */
static int group_hotspots(const rmgui_dock_node_t *n)
{
    uint64_t id = group_active_id(n);
    int active = panel_index(id);
    pane_t pane;
    int j;

    if (active < 0)
        return 0;
    if (pane_of(n, id, &pane) == 0) {
        rmgui_rect_t band = pane.w.drag_handle;
        if ((int)n->count > 1) {
            for (j = 0; j < (int)n->count; ++j) {
                int p = panel_index(n->ids[j]);
                if (p >= 0 &&
                    push(PANEL[p].hot_tab, PANEL[p].title,
                         tab_rect(n, band, j)) != 0)
                    return -1;
            }
            if (push(PANEL[active].hot_strip, PANEL[active].title,
                     strip_space(n, band)) != 0)
                return -1;
        } else if (push(PANEL[active].hot_title, PANEL[active].title,
                        band) != 0) {
            return -1;
        }
        if (n->floating &&
            push(PANEL[active].hot_resize, PANEL[active].title,
                 pane.w.resize_rb) != 0)
            return -1;
    }
    if (push(PANEL[active].hot_content, PANEL[active].title, pane.fit) != 0 ||
        push(PANEL[active].hot_group, PANEL[active].title, n->rect) != 0)
        return -1;
    return 0;
}

static int hotspots_dock(void)
{
    int i;

    if (!arrange())
        return 0;
    if (!split_kinds_ready) {
        for (i = 0; i < DOCK_NODE_CAPACITY; ++i)
            (void)snprintf(split_kinds[i], sizeof split_kinds[i], "dock-split-%d", i);
        split_kinds_ready = 1;
    }
    if (push("dock-canvas", "canvas", dk.canvas) != 0)
        return -1;
    for (i = 0; i < DOCK_NODE_CAPACITY; ++i) {
        const rmgui_dock_node_t *n = &dk.dock.nodes[i];
        if (!n->used)
            continue;
        if (n->kind == RMGUI_DOCK_GROUP) {
            if (group_hotspots(n) != 0)
                return -1;
        } else if (n->splitter.w > 0 && n->splitter.h > 0) {
            if (push(split_kinds[i], "separator", n->splitter) != 0)
                return -1;
        }
    }
    return 0;
}

/* ------------------------------------------------------------- receipts */

int rmgui_showcase_dock_count(void)
{
    return page_is_live() && dk.arranged ? 1 + PANELS : 0;
}

/* The receipt line being written; static, as it is larger than the stack
 * guard allows beside a caller's frame. */
static shown_line_t receipt;

static void put_rect(const char *key, rmgui_rect_t r)
{
    shown_line_printf(&receipt, " %s=%d,%d,%d,%d", key, r.x, r.y, r.w, r.h);
}

/* The summary line: the canvas, the model counters, who is closed and the
 * drag in flight with its preview. */
static void dock_summary(void)
{
    int groups = 0, floats = 0, closed = 0;
    int i;

    for (i = 0; i < DOCK_NODE_CAPACITY; ++i) {
        if (!dk.dock.nodes[i].used)
            continue;
        if (dk.dock.nodes[i].floating)
            ++floats;
        else if (dk.dock.nodes[i].kind == RMGUI_DOCK_GROUP)
            ++groups;
    }
    shown_line_printf(&receipt, "canvas=%d,%d,%d,%d", dk.canvas.x,
                      dk.canvas.y, dk.canvas.w, dk.canvas.h);
    shown_line_printf(&receipt, " generation=%lu windows=%u root=",
                      (unsigned long)dk.dock.generation,
                      (unsigned)dk.dock.window_count);
    if (dk.dock.root == RMGUI_DOCK_NONE)
        shown_line_printf(&receipt, "-");
    else
        shown_line_printf(&receipt, "%u", (unsigned)dk.dock.root);
    shown_line_printf(&receipt, " groups=%d floats=%d current=%s closed=",
                      groups, floats,
                      dk.current != 0 ? panel_name(dk.current) : "-");
    for (i = 0; i < PANELS; ++i) {
        if (panel_present(i))
            continue;
        shown_line_printf(&receipt, "%s%s", closed != 0 ? "," : "",
                          PANEL[i].name);
        ++closed;
    }
    if (closed == 0)
        shown_line_printf(&receipt, "-");
    if (dk.grab == GRAB_DOCK && dk.dock.drag.held) {
        shown_line_printf(&receipt, " drag=%s:%s", dk.block ? "block" : "tab",
                          panel_name(dk.grab_id));
        if (dk.dragging && dk.preview_ok) {
            shown_line_printf(&receipt, " preview=");
            shown_line_name(&receipt, DOCK_PLACEMENT_NAMES,
                            NAMES_COUNT(DOCK_PLACEMENT_NAMES),
                            (int)dk.preview.placement, DOCK_PREFIX);
            shown_line_printf(&receipt, " target=%s index=",
                              dk.preview.placement == RMGUI_DOCK_FLOAT ||
                                      dk.preview.target == 0
                                  ? "-"
                                  : panel_name(dk.preview.target));
            if (dk.preview.index == RMGUI_DOCK_NONE)
                shown_line_printf(&receipt, "-");
            else
                shown_line_printf(&receipt, "%u", (unsigned)dk.preview.index);
            put_rect("prect", dk.marker);
        } else {
            shown_line_printf(&receipt, " preview=-");
        }
    } else if (dk.grab == GRAB_FRAME) {
        shown_line_printf(&receipt, " drag=frame:%s preview=-",
                          panel_name(dk.grab_id));
    } else if (dk.grab == GRAB_SPLIT) {
        shown_line_printf(&receipt, " drag=split:%d preview=-",
                          (int)dk.split_slot);
    } else if (dk.grab == GRAB_CONTENT) {
        shown_line_printf(&receipt, " drag=scroll:%s preview=-",
                          panel_name(dk.grab_id));
    } else {
        shown_line_printf(&receipt, " drag=- preview=-");
    }
    shown_line_printf(&receipt, " last=%s", dk.last);
}

/* One panel's line: membership, its group's sole header and the geometry
 * its content sees (allocated, clipped client, fitted viewport, lock), then
 * the content module's record while the panel is the visible one. A closed
 * panel's is present=0 with every field zeroed. */
static void dock_window_line(int i)
{
    static const rmgui_rect_t none = {0, 0, 0, 0};
    rmgui_dock_window_t w;
    const rmgui_dock_node_t *grp;
    pane_t pane;
    int chrome;

    shown_line_printf(&receipt, "window=%s", PANEL[i].name);
    if (SHOW(rmgui_dock_window)(&dk.dock, PANEL[i].id, &w) != 0) {
        shown_line_printf(&receipt,
                          " present=0 group=0 index=0 active=0 floating=0 z=0");
        put_rect("frame", none);
        put_rect("header", none);
        put_rect("title", none);
        put_rect("tab", none);
        put_rect("content", none);
        put_rect("client", none);
        put_rect("fit", none);
        shown_line_printf(&receipt, " aspect=-");
        return;
    }
    grp = &dk.dock.nodes[w.group];
    chrome = pane_of(grp, PANEL[i].id, &pane) == 0;
    shown_line_printf(&receipt, " present=1 group=%u index=%u active=%d"
                                " floating=%d z=%lu",
                      (unsigned)w.group, (unsigned)w.index, (int)w.active,
                      (int)w.floating, (unsigned long)w.z);
    put_rect("frame", w.floating ? w.frame : none);
    put_rect("header", grp->strip);
    put_rect("title", chrome && (int)grp->count == 1 ? pane.w.drag_handle : none);
    put_rect("tab", chrome ? tab_rect(grp, pane.w.drag_handle, w.index) : none);
    put_rect("content", w.content);
    put_rect("client", pane.client);
    put_rect("fit", pane.fit);
    if (w.aspect_width != 0)
        shown_line_printf(&receipt, " aspect=%lu:%lu",
                          (unsigned long)w.aspect_width,
                          (unsigned long)w.aspect_height);
    else
        shown_line_printf(&receipt, " aspect=-");
    if (w.active) {
        const char *content = docking_content_line(PANEL[i].id);
        if (content != NULL && content[0] != '\0')
            shown_line_printf(&receipt, " %s", content);
    }
}

const char *rmgui_showcase_dock_line(int index)
{
    memset(&receipt, 0, sizeof receipt);
    if (index < 0 || index >= rmgui_showcase_dock_count())
        return receipt.text;
    if (index == 0)
        dock_summary();
    else
        dock_window_line(index - 1);
    return receipt.text;
}

const page_hooks_t DOCKING_PAGE = {build_dock, paint_dock, event_dock,
                                   hotspots_dock, leave_dock, NULL,
                                   context_dock, NULL};
