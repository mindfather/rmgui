/*
 * rmgui_showcase_settings.c — the floating Settings window that hosts the
 * style inspector. Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * The window is a STANDARD window_frame drawn around a VBOX that is a
 * MODELESS overlay child of the root LAYER, placed AT_POINTER at the frame's
 * top-left: it paints above the page and shares hit testing and focus
 * traversal with it. The host owns the frame (position and size); the
 * element owns the chrome's control states and the drag. The frame is the
 * one geometry both sides use: this file clamps it before it declares it,
 * and the kernel's clamp into the layer is the same rule, so the arranged
 * node and the frame agree.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

static const char TITLE[] = "Settings";

/* The first-open size; the measured minimum and the surface win over it. */
#define SETTINGS_DEFAULT_W 480
#define SETTINGS_DEFAULT_H 560

/* What the status line drops from the shared name tables' spellings. */
#define PART_PREFIX (sizeof "RMGUI_WINDOW_FRAME_PART_" - 1u)
#define MODE_PREFIX (sizeof "RMGUI_LAYOUT_OVERLAY_MODE_" - 1u)

/*
 * The window's state. It outlives page switches and rebuilds: nothing but
 * this file writes it. `frame` is the restored frame; while minimized the
 * window shows at the same x/y, as wide, and as high as its title bar.
 */
static struct {
    int open;
    int minimized;
    int placed;                   /* the first-open geometry was chosen */
    rmgui_rect_t frame;
    rmgui_size_t content_min;     /* what the content needs, last measured */
    rmgui_window_frame_drag_t drag;
    rmgui_window_frame_t chrome;
    rmgui_window_frame_part_t hover_part;
    int built;                    /* the current tree holds the window */
    size_t node;                  /* ... at this index */
    int scheme_built;             /* ... and its Colour scheme row */
    size_t scheme_node;           /* ... the dropdown's node */
} s;

/* The status line above the inspector. */
static int status_h(void)
{
    return rmgui_font_line_height(SHEET_FONT_PX) + VAR_GAP;
}

/* Distances from the frame's edges to the content the window holds. */
typedef struct {
    int l, t, r, b;
} insets_t;

static int at_least(int value, int floor)
{
    return value > floor ? value : floor;
}

/*
 * How far the chrome reaches in from each edge of an arranged window — the
 * content inset, or a resize band's or grip's inner edge where that lies
 * further in — plus a gap. Nothing the inspector holds lies under a part the
 * pointer drags the window by.
 */
static insets_t content_insets(const rmgui_window_frame_window_t *win)
{
    rmgui_rect_t f = win->frame;
    rmgui_rect_t c = win->content;
    insets_t in;
    in.l = at_least(c.x - f.x, win->resize_l.x + win->resize_l.w - f.x);
    in.l = at_least(in.l, win->resize_lt.x + win->resize_lt.w - f.x);
    in.l = at_least(in.l, win->resize_lb.x + win->resize_lb.w - f.x);
    in.t = at_least(c.y - f.y, win->resize_t.y + win->resize_t.h - f.y);
    in.t = at_least(in.t, win->resize_lt.y + win->resize_lt.h - f.y);
    in.t = at_least(in.t, win->resize_rt.y + win->resize_rt.h - f.y);
    in.r = at_least(f.x + f.w - (c.x + c.w), f.x + f.w - win->resize_r.x);
    in.r = at_least(in.r, f.x + f.w - win->resize_rt.x);
    in.r = at_least(in.r, f.x + f.w - win->resize_rb.x);
    in.b = at_least(f.y + f.h - (c.y + c.h), f.y + f.h - win->resize_b.y);
    in.b = at_least(in.b, f.y + f.h - win->resize_lb.y);
    in.b = at_least(in.b, f.y + f.h - win->resize_rb.y);
    in.l += VAR_GAP;
    in.t += VAR_GAP;
    in.r += VAR_GAP;
    in.b += VAR_GAP;
    return in;
}

/* Whether the focused node lies inside the window. */
static int focus_inside(void)
{
    int index = focused_node();
    int depth;
    if (!s.built)
        return 0;
    for (depth = 0; index >= 0 && depth <= RMGUI_LAYOUT_MAX_DEPTH; ++depth) {
        if ((size_t)index == s.node)
            return 1;
        index = rmgui_layout_links(&g.kernel, (size_t)index).parent;
    }
    return 0;
}

/* The chrome's record: the element's own states, FOCUSED while the focus is
 * inside the window (the active title). */
static int chrome_rs(rmgui_style_resolved_t *rs)
{
    rmgui_style_states_t states = s.chrome.states;
    if (focus_inside())
        states = (rmgui_style_states_t)(states | RMGUI_STYLE_STATE_FOCUSED);
    return resolve(RMGUI_STYLE_CLASS_WINDOW_FRAME, states, rs);
}

static int title_w(const rmgui_style_resolved_t *rs)
{
    return rmgui_font_measure(&g.font, TITLE, sizeof TITLE - 1u, rs->font_px);
}

/* The smallest frame of the window as it shows: every inspector control
 * inside it, or (minimized) the title bar alone. */
static rmgui_size_t min_size(const rmgui_style_resolved_t *rs)
{
    rmgui_size_t content = s.content_min;
    if (s.minimized)
        content.h = 0;
    return SHOW(rmgui_window_frame_measure)(rs, title_w(rs), content);
}

/* The frame as the window shows. */
static rmgui_rect_t shown_frame(const rmgui_style_resolved_t *rs)
{
    rmgui_rect_t frame = s.frame;
    if (s.minimized)
        frame.h = min_size(rs).h;
    return frame;
}

/*
 * Keep the shown frame inside a surface_w x surface_h sheet: shrink to the
 * sheet, never below the minimum, then move inside; the top-left wins when
 * the minimum is larger than the sheet. The kernel clamps an AT_POINTER
 * overlay into its layer the same way.
 */
static void keep_inside(const rmgui_style_resolved_t *rs, int surface_w,
                        int surface_h)
{
    rmgui_size_t min = min_size(rs);
    rmgui_rect_t f = shown_frame(rs);
    if (f.w > surface_w)
        f.w = surface_w;
    if (f.h > surface_h)
        f.h = surface_h;
    if (f.w < min.w)
        f.w = min.w;
    if (f.h < min.h)
        f.h = min.h;
    if (f.x > surface_w - f.w)
        f.x = surface_w - f.w;
    if (f.y > surface_h - f.h)
        f.y = surface_h - f.h;
    if (f.x < 0)
        f.x = 0;
    if (f.y < 0)
        f.y = 0;
    s.frame.x = f.x;
    s.frame.y = f.y;
    s.frame.w = f.w;
    if (!s.minimized)
        s.frame.h = f.h;
}

/* The chrome arranged at the shown frame: the geometry input and hotspots
 * use, and (at the node's rect, which is the same) paint. */
static int arrange_at(const rmgui_style_resolved_t *rs, rmgui_rect_t frame,
                      rmgui_window_frame_window_t *win)
{
    return SHOW(rmgui_window_frame_arrange)(rs, frame, title_w(rs), win);
}

/* The top bar's bottom edge in the published tree; the first-open window
 * starts a margin below it. */
static int top_bar_bottom(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t index = 0;
    if (snapshot != NULL &&
        rmgui_layout_find(&g.kernel, node_id(TAG_TOP_BAR, 0), &index) == 0 &&
        index < snapshot->node_count)
        return snapshot->nodes[index].rect.y + snapshot->nodes[index].rect.h;
    return MARGIN + TAB_H;
}

static void place_default(void)
{
    int top = top_bar_bottom();
    int room = g.fb.height - top - 2 * MARGIN;
    s.frame.w = SETTINGS_DEFAULT_W;
    s.frame.h = SETTINGS_DEFAULT_H < room ? SETTINGS_DEFAULT_H : room;
    s.frame.x = g.fb.width - s.frame.w - MARGIN;
    s.frame.y = top + MARGIN;
    s.placed = 1;
}

/* A POPUP or MODAL layer is the input and focus scope while published: the
 * window is unreachable until it closes. */
static int scope_elsewhere(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;
    if (snapshot == NULL)
        return 0;
    for (i = 0; i < snapshot->overlay_count; ++i) {
        rmgui_layout_overlay_mode_t mode = snapshot->overlay_layers[i].mode;
        if (mode == RMGUI_LAYOUT_OVERLAY_MODE_POPUP ||
            mode == RMGUI_LAYOUT_OVERLAY_MODE_MODAL)
            return 1;
    }
    return 0;
}

/* The published mode of the window's layer, or -1 when none is published. */
static int published_mode(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;
    if (!s.built || snapshot == NULL)
        return -1;
    for (i = 0; i < snapshot->overlay_count; ++i) {
        if ((size_t)snapshot->overlay_layers[i].node == s.node)
            return (int)snapshot->overlay_layers[i].mode;
    }
    return -1;
}

/* ------------------------------------------------------------ the tree */

static int add_scheme_popup(int layer);

/*
 * The window node and, unless minimized, the inspector inside it. The node's
 * padding is content_insets of the chrome arranged at the origin (the insets
 * depend on neither the frame's position nor its size), with the status line
 * in the top padding. The inspector column declares what its controls cannot
 * give up; that plus the padding the chrome does not already count becomes
 * the window's minimum, and a frame below it grows before the tree is
 * arranged.
 */
int settings_build(int root_layer)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t win;
    rmgui_layout_overlay_t overlay;
    rmgui_layout_node_t node;
    rmgui_rect_t frame;
    insets_t in;
    uint16_t handle = 0;
    size_t index = 0;

    s.built = 0;
    s.scheme_built = 0;
    if (!s.open)
        return 0;
    if (chrome_rs(&rs) != 0)
        return -1;
    keep_inside(&rs, g.fb.width, g.fb.height);
    frame = shown_frame(&rs);
    if (arrange_at(&rs, (rmgui_rect_t){0, 0, frame.w, frame.h}, &win) != 0)
        return -1;
    in = content_insets(&win);

    memset(&overlay, 0, sizeof overlay);
    overlay.id = node_id(TAG_SETTINGS, 0);
    overlay.mode = RMGUI_LAYOUT_OVERLAY_MODE_MODELESS;
    overlay.placement = RMGUI_LAYOUT_PLACE_AT_POINTER;
    overlay.pointer_x = frame.x;
    overlay.pointer_y = frame.y;
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0)
        return -1;

    node = node_new(node_id(TAG_SETTINGS, 1u), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.overlay = handle;
    node.preferred_w = frame.w;
    node.preferred_h = frame.h;
    node.pad_l = in.l;
    node.pad_t = in.t + status_h();
    node.pad_r = in.r;
    node.pad_b = in.b;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    node.align_h = RMGUI_LAYOUT_ALIGN_START;
    node.align_v = RMGUI_LAYOUT_ALIGN_START;
    if (node_append(&node, root_layer, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_SETTINGS;
    s.node = index;
    s.built = 1;
    if (s.minimized)
        return 0;

    if (add_inspector((int)index) != 0)
        return -1;
    {
        rmgui_layout_node_t column = node_declared(g.inspector_node);
        s.content_min.w = column.min_w + in.l + in.r - (frame.w - win.content.w);
        s.content_min.h = column.min_h + status_h() + in.t + in.b -
                          (frame.h - win.content.h);
    }
    keep_inside(&rs, g.fb.width, g.fb.height);
    if (s.frame.w != frame.w || s.frame.h != frame.h) {
        /* The overlay's pointer stays where it was declared: the kernel
         * moves a frame that grew past the sheet back inside, exactly as
         * keep_inside just did. */
        node = node_declared(index);
        node.preferred_w = s.frame.w;
        node.preferred_h = s.frame.h;
        if (rmgui_layout_update(&g.kernel, index, &node) != 0)
            return -1;
    }
    return add_scheme_popup(root_layer);
}

/* ------------------------------------------------------ the colour scheme */

static const char SCHEME_LABEL[] = "Colour scheme";

/* Every built-in scheme by the library's own spelling, in enum order: the
 * dropdown's options. */
static const char *const *scheme_labels(void)
{
    static const char *labels[RMGUI_STYLE_SCHEME_COUNT];
    size_t count = SHOW(RMGUI_STYLE_SCHEME_COUNT);
    size_t i;
    for (i = 0; i < count; ++i)
        labels[i] = SHOW(rmgui_style_scheme_name)((rmgui_style_scheme_t)i);
    return labels;
}

/* The closed row's size: the widest scheme name in the DROPDOWN template. */
static rmgui_size_t scheme_size(void)
{
    rmgui_style_resolved_t rs;
    rmgui_size_t none = {0, 0};
    if (resolve(RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return none;
    return rmgui_dropdown_measure(&g.font, &rs, scheme_labels(),
                                  RMGUI_STYLE_SCHEME_COUNT);
}

int settings_scheme_h(void)
{
    return scheme_size().h;
}

int settings_scheme_build(int column)
{
    rmgui_layout_node_t row = node_new(node_id(TAG_SETTINGS, 2u),
                                       RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t control = node_new(node_id(TAG_SETTINGS, 3u),
                                           RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
    rmgui_size_t size = scheme_size();
    size_t row_index = 0;
    size_t index = 0;

    row.gap = VAR_GAP;
    row.align = RMGUI_LAYOUT_ALIGN_CENTER;
    if (node_append(&row, column, &row_index) != 0 ||
        add_label((int)row_index, SCHEME_LABEL, -1, 0, size.h, NULL) != 0)
        return -1;
    control.min_w = control.preferred_w = size.w;
    control.preferred_h = size.h;
    control.focusable = 1;
    if (node_append(&control, (int)row_index, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_SCHEME;
    s.scheme_node = index;
    s.scheme_built = 1;
    return 0;
}

/*
 * The open popup: a POPUP layer of the root LAYER anchored below the closed
 * row, declared after the window so it paints (and is hit) above it, one
 * LIST_ROW per visible option, as the DROPDOWN class page declares its own.
 */
static int add_scheme_popup(int layer)
{
    rmgui_layout_overlay_t overlay;
    rmgui_layout_node_t popup;
    rmgui_style_resolved_t rs;
    uint16_t handle = 0;
    size_t popup_index = 0;
    int i;

    if (!s.scheme_built || !g.scheme_dropdown.open)
        return 0;
    if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    memset(&overlay, 0, sizeof overlay);
    overlay.id = node_id(TAG_SETTINGS, 4u);
    overlay.anchor_id = node_declared(s.scheme_node).id;
    overlay.mode = RMGUI_LAYOUT_OVERLAY_MODE_POPUP;
    overlay.placement = RMGUI_LAYOUT_PLACE_BELOW;
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0)
        return -1;
    popup = node_new(overlay.id, RMGUI_LAYOUT_NODE_KIND_VBOX);
    popup.overlay = handle;
    popup.preferred_w = node_declared(s.scheme_node).min_w;
    popup.preferred_h = g.scheme_dropdown.visible_rows * rs.min_h + 2;
    popup.pad_l = popup.pad_t = popup.pad_r = popup.pad_b = 1;
    popup.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&popup, layer, &popup_index) != 0)
        return -1;
    for (i = 0; i < (int)g.scheme_dropdown.visible_rows; ++i) {
        rmgui_layout_node_t option = node_new(node_id(TAG_SETTINGS, 16u + (unsigned)i),
                                              RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        size_t index = 0;
        option.text = rmgui_style_scheme_name((rmgui_style_scheme_t)(
            g.scheme_dropdown.first_visible + (unsigned)i));
        option.font_px = rs.font_px;
        option.preferred_h = rs.min_h;
        if (node_append(&option, (int)popup_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_SCHEME_OPTION;
        g.roles[index].page = i;
    }
    return 0;
}

void settings_scheme_reset(void)
{
    int focus = focused_node();
    (void)SHOW(rmgui_dropdown_init)(&g.scheme_dropdown, RMGUI_STYLE_SCHEME_COUNT,
                                    RMGUI_STYLE_SCHEME_COUNT, (size_t)g.scheme);
    g.structure_dirty = 1;
    if (focus >= 0 && g.roles[focus].role == ROLE_SCHEME) {
        rmgui_input_t in;
        memset(&in, 0, sizeof in);
        in.kind = RMGUI_INPUT_KIND_FOCUS_IN;
        (void)rmgui_dropdown_input(&g.scheme_dropdown, node_rect((size_t)focus),
                                   NULL, &in);
    }
}

rmgui_input_result_t settings_scheme_deliver(const rmgui_input_t *in)
{
    rmgui_rect_t options[RMGUI_STYLE_SCHEME_COUNT];
    rmgui_input_result_t r;

    memset(&r, 0, sizeof r);
    if (!s.scheme_built)
        return r;
    part_rects(ROLE_SCHEME_OPTION, SPEC_STATIC, options, RMGUI_STYLE_SCHEME_COUNT);
    r = rmgui_dropdown_input(&g.scheme_dropdown, node_rect(s.scheme_node),
                             g.scheme_dropdown.open ? options : NULL, in);
    note_result("colour-scheme", r);
    if (r.kind == RMGUI_INPUT_RESULT_OPEN || r.kind == RMGUI_INPUT_RESULT_CANCEL)
        g.structure_dirty = 1;
    else if (r.kind == RMGUI_INPUT_RESULT_CHANGE &&
             install_scheme((rmgui_style_scheme_t)r.value) != 0)
        settings_scheme_reset();
    return r;
}

void settings_scheme_paint(const node_role_t *role,
                           const rmgui_layout_snapshot_node_t *node)
{
    const rmgui_dropdown_t *dd = &g.scheme_dropdown;
    rmgui_style_resolved_t rs;

    if (role->role == ROLE_SCHEME) {
        if (resolve(RMGUI_STYLE_CLASS_DROPDOWN, dd->states, &rs) != 0)
            return;
        rmgui_dropdown_paint(&g.fb, &g.font, &rs, node->rect, node->clip,
                             rmgui_style_scheme_name(
                                 (rmgui_style_scheme_t)dd->selected));
        /* The row shows the scheme the declaration was recoloured with. */
        if (node->visible && !node->clipped)
            (void)named(STYLE_SCHEME_NAMES, NAMES_COUNT(STYLE_SCHEME_NAMES),
                        (int)g.scheme);
        return;
    }
    {
        size_t option = (size_t)dd->first_visible + (size_t)role->page;
        if (resolve(RMGUI_STYLE_CLASS_LIST_ROW,
                    rmgui_dropdown_option_states(dd, option), &rs) == 0)
            rmgui_list_row_paint(&g.fb, &g.font, &rs, node->rect, node->clip,
                                 rmgui_style_scheme_name(
                                     (rmgui_style_scheme_t)option));
    }
}

/* The closed row and, while open, each popup row by the scheme it shows. */
static int scheme_hotspots(void)
{
    rmgui_rect_t options[RMGUI_STYLE_SCHEME_COUNT];
    size_t i;

    if (!s.scheme_built)
        return 0;
    if (push_hotspot("scheme", rmgui_style_scheme_name(g.scheme), g.page,
                     node_rect(s.scheme_node)) != 0)
        return -1;
    if (!g.scheme_dropdown.open)
        return 0;
    part_rects(ROLE_SCHEME_OPTION, SPEC_STATIC, options, RMGUI_STYLE_SCHEME_COUNT);
    for (i = 0; i < g.scheme_dropdown.visible_rows; ++i) {
        if (push_hotspot("scheme-option",
                         rmgui_style_scheme_name((rmgui_style_scheme_t)(
                             g.scheme_dropdown.first_visible + i)),
                         g.page, options[i]) != 0)
            return -1;
    }
    return 0;
}

/* ----------------------------------------------------------------- paint */

void settings_paint(size_t index, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t win;
    shown_line_t line;
    rmgui_size_t min;
    int mode;

    if (!s.built || index != s.node || chrome_rs(&rs) != 0 ||
        arrange_at(&rs, node->rect, &win) != 0)
        return;
    /* The window is opaque: the page does not show through its content. */
    rmgui_draw_fill_rect(&g.fb, rmgui_rect_intersect(win.content, node->clip),
                         backdrop(&g.style));
    SHOW(rmgui_window_frame_paint)(&g.fb, &g.font, &rs, &win, node->clip, TITLE);
    if (s.minimized)
        return;
    mode = published_mode();
    min = min_size(&rs);
    memset(&line, 0, sizeof line);
    shown_line_printf(&line, "layer=");
    if (mode < 0)
        shown_line_printf(&line, "-");
    else
        shown_line_name(&line, OVERLAY_MODE_NAMES,
                        NAMES_COUNT(OVERLAY_MODE_NAMES), mode, MODE_PREFIX);
    shown_line_printf(&line, " part=");
    shown_line_name(&line, WINDOW_FRAME_PART_NAMES,
                    NAMES_COUNT(WINDOW_FRAME_PART_NAMES), (int)s.hover_part,
                    PART_PREFIX);
    shown_line_printf(&line, " min=%dx%d rows=%d", min.w, min.h,
                      g.variable_count);
    {
        insets_t in = content_insets(&win);
        shown_line_paint(&line, win.content, node->clip, win.frame.x + in.l,
                         win.frame.y + in.t, g.style.colors.text_dim);
    }
}

/* ----------------------------------------------------------------- input */

static void close_window(void)
{
    s.open = 0;
    s.minimized = 0;
    memset(&s.drag, 0, sizeof s.drag);
    s.hover_part = RMGUI_WINDOW_FRAME_PART_NONE;
    g.value_row = -1;
    g.structure_dirty = 1;
    if (g.scheme_dropdown.open)
        settings_scheme_reset();
}

/*
 * Every pointer event while the window shows, before the page router: the
 * drag first (a press on the title bar moves, one on a grip or edge
 * resizes; minimized, only the title bar moves), then the chrome's controls
 * with the same event. Returns 1 when the chrome took the event: a drag or a
 * control press is held, or the pointer is on the frame outside the content;
 * the status input line then reports the event as the window's. Content
 * events return 0 and reach the inspector through the host router.
 */
int settings_pointer(const rmgui_input_t *in)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t win;
    rmgui_rect_t shown;
    rmgui_rect_t out;
    rmgui_input_result_t r;
    rmgui_input_result_t c;
    int x;
    int y;
    int held;
    int on_chrome;

    if (in == NULL || !s.open || chrome_rs(&rs) != 0)
        return 0;
    shown = shown_frame(&rs);
    if (arrange_at(&rs, shown, &win) != 0)
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE || scope_elsewhere()) {
        rmgui_input_t leave;
        memset(&leave, 0, sizeof leave);
        leave.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
        (void)rmgui_window_frame_drag(&s.drag, &win, min_size(&rs),
                                      (rmgui_rect_t){0, 0, g.fb.width,
                                                     g.fb.height},
                                      &leave, &out);
        (void)rmgui_window_frame_input(&s.chrome, &win, &leave);
        s.hover_part = RMGUI_WINDOW_FRAME_PART_NONE;
        return 0;
    }
    if (in->kind == RMGUI_INPUT_KIND_WHEEL) {
        x = in->u.wheel.x;
        y = in->u.wheel.y;
        return rect_contains(win.frame, x, y) &&
               (s.minimized ||
                rmgui_window_frame_part_at(&win, x, y) != RMGUI_WINDOW_FRAME_PART_NONE ||
                !rect_contains(win.content, x, y));
    }
    if (in->kind != RMGUI_INPUT_KIND_POINTER_MOVE &&
        in->kind != RMGUI_INPUT_KIND_POINTER_PRESS &&
        in->kind != RMGUI_INPUT_KIND_POINTER_RELEASE)
        return 0;
    x = in->u.pointer.x;
    y = in->u.pointer.y;
    held = s.drag.part != RMGUI_WINDOW_FRAME_PART_NONE || s.chrome.capture;
    s.hover_part = SHOW(rmgui_window_frame_part_at)(&win, x, y);
    on_chrome = rect_contains(win.frame, x, y) &&
                (s.minimized || s.hover_part != RMGUI_WINDOW_FRAME_PART_NONE ||
                 !rect_contains(win.content, x, y));
    if (!held && !on_chrome) {
        /* Over the content or off the window: the controls lose their
         * hover, and the event is the page's. */
        if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE)
            (void)rmgui_window_frame_input(&s.chrome, &win, in);
        return 0;
    }
    note_event(in);
    memset(&r, 0, sizeof r);
    if (!(s.minimized && in->kind == RMGUI_INPUT_KIND_POINTER_PRESS &&
          s.hover_part != RMGUI_WINDOW_FRAME_PART_MOVE))
        r = rmgui_window_frame_drag(&s.drag, &win, min_size(&rs),
                                    (rmgui_rect_t){0, 0, g.fb.width,
                                                   g.fb.height},
                                    in, &out);
    if (r.kind == RMGUI_INPUT_RESULT_CHANGE) {
        /* The drag moved the painted frame: the call is exhibited by the
         * change it made, never by a hover or a held press alone. */
        (void)SHOW(rmgui_window_frame_drag);
        s.frame.x = out.x;
        s.frame.y = out.y;
        if (!s.minimized) {
            s.frame.w = out.w;
            s.frame.h = out.h;
        }
        g.structure_dirty = 1;
    }
    c = SHOW(rmgui_window_frame_input)(&s.chrome, &win, in);
    note_result("settings-window",
                r.kind == RMGUI_INPUT_RESULT_CHANGE ? r : c);
    if (c.kind == RMGUI_INPUT_RESULT_ACTION) {
        if (c.value == RMGUI_WINDOW_FRAME_CONTROL_CLOSE) {
            close_window();
        } else if (c.value == RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE) {
            s.minimized = !s.minimized;
            g.value_row = -1;
            g.structure_dirty = 1;
            if (g.scheme_dropdown.open)
                settings_scheme_reset();
        }
    }
    return 1;
}

/* ------------------------------------------------------ the host's surface */

void settings_toggle(void)
{
    if (!s.open) {
        s.open = 1;
        s.minimized = 0;
        if (!s.placed)
            place_default();
    } else if (s.minimized) {
        s.minimized = 0;
    } else {
        close_window();
        return;
    }
    memset(&s.drag, 0, sizeof s.drag);
    g.structure_dirty = 1;
}

void settings_clamp(int surface_w, int surface_h)
{
    rmgui_style_resolved_t rs;
    if (s.placed && chrome_rs(&rs) == 0)
        keep_inside(&rs, surface_w, surface_h);
}

int settings_is_open(void)
{
    return s.open && !s.minimized;
}

int settings_is_shown(void)
{
    return s.open;
}

/*
 * One named target per part the window can be dragged by, at a point where
 * rmgui_window_frame_part_at reports that part: the part's rect when its
 * centre does (a corner grip under a control does not), else the first of
 * its corners that does, as a one-pixel rect.
 */
static int push_part(const rmgui_window_frame_window_t *win,
                     rmgui_window_frame_part_t part, rmgui_rect_t rect)
{
    int xs[4] = {rect.x, rect.x + rect.w - 1, rect.x, rect.x + rect.w - 1};
    int ys[4] = {rect.y, rect.y, rect.y + rect.h - 1, rect.y + rect.h - 1};
    const char *label = name_tail(name_of(WINDOW_FRAME_PART_NAMES,
                                          NAMES_COUNT(WINDOW_FRAME_PART_NAMES),
                                          (int)part),
                                  PART_PREFIX);
    int i;
    if (rmgui_window_frame_part_at(win, rect.x + rect.w / 2,
                                   rect.y + rect.h / 2) == part)
        return push_hotspot("settings-part", label, g.page, rect);
    for (i = 0; i < 4; ++i) {
        if (rmgui_window_frame_part_at(win, xs[i], ys[i]) == part)
            return push_hotspot("settings-part", label, g.page,
                                (rmgui_rect_t){xs[i], ys[i], 1, 1});
    }
    return push_hotspot("settings-part", label, g.page, rect);
}

int settings_hotspots(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t win;

    if (!s.built || snapshot == NULL || s.node >= snapshot->node_count ||
        chrome_rs(&rs) != 0 ||
        arrange_at(&rs, snapshot->nodes[s.node].rect, &win) != 0)
        return 0;
    if (push_hotspot("settings-close", TITLE, g.page, win.close_button) != 0 ||
        push_hotspot("settings-minimize", TITLE, g.page, win.minimize_button) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_MOVE, win.drag_handle) != 0)
        return -1;
    if (s.minimized)
        return 0;
    if (push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_L, win.resize_l) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_T, win.resize_t) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_R, win.resize_r) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_B, win.resize_b) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_LT, win.resize_lt) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_RT, win.resize_rt) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_LB, win.resize_lb) != 0 ||
        push_part(&win, RMGUI_WINDOW_FRAME_PART_RESIZE_RB, win.resize_rb) != 0)
        return -1;
    if (scheme_hotspots() != 0)
        return -1;
    return push_hotspot("settings-content", TITLE, g.page, win.content);
}

const char *settings_line(void)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t frame = s.frame;
    rmgui_size_t min = {0, 0};
    int mode = published_mode();

    if (chrome_rs(&rs) == 0) {
        frame = shown_frame(&rs);
        min = min_size(&rs);
    }
    (void)snprintf(g.line, sizeof g.line,
                   "open=%d minimized=%d frame=%d,%d,%d,%d min=%d,%d "
                   "surface=%dx%d layer=%s part=%s rows=%d focus=%d",
                   s.open, s.minimized, frame.x, frame.y, frame.w, frame.h,
                   min.w, min.h, g.fb.width, g.fb.height,
                   mode < 0 ? "-"
                            : name_tail(name_of(OVERLAY_MODE_NAMES,
                                                NAMES_COUNT(OVERLAY_MODE_NAMES), mode),
                                        MODE_PREFIX),
                   s.open ? name_tail(name_of(WINDOW_FRAME_PART_NAMES,
                                              NAMES_COUNT(WINDOW_FRAME_PART_NAMES),
                                              (int)s.hover_part),
                                      PART_PREFIX)
                          : "-",
                   settings_is_open() ? g.variable_count : 0, focus_inside());
    return g.line;
}
