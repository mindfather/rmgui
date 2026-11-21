/*
 * rmgui_showcase_settings.c — the floating Settings window that hosts the
 * style inspector. Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * The window is a STANDARD window_frame drawn around a VBOX that is a
 * MODELESS overlay child of the root LAYER, placed at the frame's top-left
 * by its margins (place_at): it paints above the page and shares hit
 * testing and focus traversal with it. The host owns the frame (position
 * and size); the element owns the chrome's control states and the drag.
 * The frame is the one geometry both sides use: this file keeps it inside
 * the sheet before it declares it, so the arranged node and the frame
 * agree, and a drag that only moves the frame moves the node without a
 * rebuild.
 */
#include "rmgui_showcase_internal.h"
#include "rmgui_showcase_skin_internal.h"

#include <stdio.h>
#include <string.h>

static const char TITLE[] = "Settings";

int settings_select_skin(int skin)
{
    rmgui_style_snapshot_t candidate = g.style, baseline = g.baseline;
    rmgui_style_scheme_t scheme;
    if (skin < 0 || skin >= rmgui_showcase_skin_count()) {
        note_diagnostic("no such skin");
        return -1;
    }
    if (skin == g.skin)
        return 0;
    scheme = SHOWCASE_SKINS[skin].default_scheme;
    if (scheme != RMGUI_STYLE_SCHEME_COUNT &&
        (rmgui_style_scheme_apply(&candidate, scheme) != 0 ||
         rmgui_style_scheme_apply(&baseline, scheme) != 0)) {
        note_diagnostic("no such preferred colour scheme");
        return -1;
    }
    if (skins_select_candidate(skin, &candidate) != 0)
        return -1;
    if (scheme != RMGUI_STYLE_SCHEME_COUNT) {
        g.baseline = baseline;
        g.scheme = scheme;
        memset(&g.assets.refs, 0, sizeof g.assets.refs);
        memset(&g.assets.baseline_refs, 0, sizeof g.assets.baseline_refs);
        settings_choice_sync(CHOICE_SCHEME);
    }
    settings_choice_sync(CHOICE_SKIN);
    refresh_variables(&g.style);
    g.export_status[0] = '\0';
    g.export_bytes = 0;
    g.export_ok = 0;
    return 0;
}

/* The first-open size; the measured minimum and the surface win over it. */
#define SETTINGS_DEFAULT_W 496
#define SETTINGS_DEFAULT_H 628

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
    int choice_built[CHOICE_COUNT]; /* ... and each choice row */
    size_t choice_node[CHOICE_COUNT]; /* ... its dropdown's node */
    uint64_t revealed;            /* the focus settings_reveal_focus last saw */
    char list_label[48];          /* the settings-list hotspot's label */
} s;

void settings_report_checkpoint(int restore)
{
    static unsigned char saved[sizeof s];
    if (restore)
        memcpy(&s, saved, sizeof s);
    else {
        memcpy(saved, &s, sizeof s);
        s.open = 0;
    }
}

/* The status line above the inspector. */
static int status_h(void)
{
    return rmgui_font_line_height(body_px()) + dpx(VAR_GAP);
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
    in.l += dpx(VAR_GAP);
    in.t += dpx(VAR_GAP);
    in.r += dpx(VAR_GAP);
    in.b += dpx(VAR_GAP);
    return in;
}

/* Whether the focused node lies inside the window. */
static int focus_inside(void)
{
    int index = focused_node();
    int depth;
    if (!s.built)
        return 0;
    for (depth = 0; index >= 0 && depth <= RMGUI_SHOWCASE_NODE_CAPACITY; ++depth) {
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
    int focused = focus_inside();
    int index = focused_node();
    int foreground = focused || (s.open && !s.minimized &&
        (index < 0 || node_declared((size_t)index).id == node_id(TAG_SETTINGS_BUTTON, 0)));
    int result;
    rmgui_style_states_t states = s.chrome.states;
    if (focused || (g.skin != 0 && foreground))
        states = (rmgui_style_states_t)(states | RMGUI_STYLE_STATE_FOCUSED);
    if (g.skin != 0 && !foreground)
        states = (rmgui_style_states_t)(states | RMGUI_STYLE_STATE_INACTIVE);
    result = resolve(RMGUI_STYLE_CLASS_WINDOW, states, rs);
    if (result == 0 && g.skin != 0 && !focused)
        rs->states &= (rmgui_style_states_t)~RMGUI_STYLE_STATE_FOCUSED;
    return result;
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
    return showcase_window_measure(rs, title_w(rs), content, FRAME_FLAGS_STANDARD);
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
    return showcase_window_arrange(rs, frame, title_w(rs), FRAME_FLAGS_STANDARD, 0, win);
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
    return dpx(MARGIN + TAB_H);
}

static void place_default(void)
{
    int top = top_bar_bottom();
    int room = g.fb.height - top - 2 * dpx(MARGIN);
    s.frame.w = dpx(SETTINGS_DEFAULT_W);
    s.frame.h = dpx(SETTINGS_DEFAULT_H) < room ? dpx(SETTINGS_DEFAULT_H) : room;
    s.frame.x = g.fb.width - s.frame.w - dpx(MARGIN);
    s.frame.y = top + dpx(MARGIN);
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

/*
 * Places the window node, a START-aligned child of the root LAYER (which
 * spans the sheet from 0,0), at frame's top-left: the leading margins put it
 * there and the trailing ones cancel them, so the child measures against the
 * whole layer as without margins. Precondition: frame lies inside the sheet
 * (keep_inside), which is where the layer's clamp would leave it.
 */
static void place_at(rmgui_layout_node_t *node, rmgui_rect_t frame)
{
    node->mar_l = frame.x;
    node->mar_r = -frame.x;
    node->mar_t = frame.y;
    node->mar_b = -frame.y;
}

/*
 * A drag moved the frame of the built window without resizing it: the
 * window node moves to the shown frame through its declaration (place_at),
 * and the next arrangement moves the arranged subtree; nothing is rebuilt.
 * -1 when the window must be rebuilt instead: it is not built, keep_inside
 * would change the frame (as the rebuild's would), or the shown size differs
 * from the declared one.
 */
static int move_built(void)
{
    rmgui_style_resolved_t rs;
    rmgui_layout_node_t node;
    rmgui_rect_t frame, kept;
    if (!s.built || chrome_rs(&rs) != 0)
        return -1;
    frame = shown_frame(&rs);
    keep_inside(&rs, g.fb.width, g.fb.height);
    kept = shown_frame(&rs);
    node = node_declared(s.node);
    if (kept.x != frame.x || kept.y != frame.y || kept.w != frame.w || kept.h != frame.h ||
        node.preferred_w != frame.w || node.preferred_h != frame.h)
        return -1;
    place_at(&node, frame);
    return rmgui_layout_update(&g.kernel, s.node, &node);
}

static int add_choice_popup(settings_choice_t choice, int layer);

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
    uint32_t handle = 0;
    size_t index = 0;
    int choice;

    s.built = 0;
    memset(s.choice_built, 0, sizeof s.choice_built);
    g.inspector_scroll = 0;
    g.inspector_scroll_node = 0;
    g.inspector_rows = 0;
    g.section_count = 0;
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
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0)
        return -1;

    node_init(&node, node_id(TAG_SETTINGS, 1u), RMGUI_LAYOUT_NODE_KIND_VBOX);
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
    place_at(&node, frame);
    if (node_append(&node, root_layer, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_SETTINGS;
    s.node = index;
    s.built = 1;
    if (s.minimized)
        return 0;

    if (add_inspector((int)index) != 0)
        return -1;
    if (rmgui_layout_node_get(&g.kernel, g.inspector_node, &node) != 0)
        return -1;
    s.content_min.w = node.min_w + in.l + in.r - (frame.w - win.content.w);
    s.content_min.h = node.min_h + status_h() + in.t + in.b -
                      (frame.h - win.content.h);
    keep_inside(&rs, g.fb.width, g.fb.height);
    if (s.frame.x != frame.x || s.frame.y != frame.y || s.frame.w != frame.w ||
        s.frame.h != frame.h) {
        /* A frame that grew past the sheet moved back inside. */
        if (rmgui_layout_node_get(&g.kernel, index, &node) != 0)
            return -1;
        node.preferred_w = s.frame.w;
        node.preferred_h = s.frame.h;
        place_at(&node, s.frame);
        if (rmgui_layout_update(&g.kernel, index, &node) != 0)
            return -1;
    }
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        if (add_choice_popup((settings_choice_t)choice, root_layer) != 0)
            return -1;
    }
    return 0;
}

/* ------------------------------------------------------- the choice rows */

/*
 * A choice row of the inspector: its caption, the hotspot kinds of the
 * closed row and of each open popup row, and the input line's element name.
 */
typedef struct {
    const char *label;
    const char *hotspot;
    const char *option_hotspot;
    const char *element;
} choice_row_t;

static const choice_row_t CHOICES[CHOICE_COUNT] = {
    [CHOICE_SCHEME] = {"Colour scheme", "scheme", "scheme-option",
                       "colour-scheme"},
    [CHOICE_SKIN] = {"Skin", "skin", "skin-option", "skin"},
    [CHOICE_INTERFACE_FONT] = {"Interface font", "font", "font-option",
                               "interface-font"},
    [CHOICE_SANS_SERIF_FONT] = {"Sans-serif font", "sans-serif-font",
                                "sans-serif-font-option", "sans-serif-font"},
    [CHOICE_SERIF_FONT] = {"Serif font", "serif-font", "serif-font-option",
                           "serif-font"},
    [CHOICE_MONO_FONT] = {"Mono font", "mono-font", "mono-font-option",
                          "mono-font"},
    [CHOICE_RENDERER] = {"Renderer", "renderer", "renderer-option", "renderer"},
};

/* Node ids node_id(TAG_SETTINGS, n): 0 and 1 are the window's; choice c's
 * row is CHOICE_ID(c), its dropdown CHOICE_ID(c) + 1, its popup
 * CHOICE_ID(c) + 2, and popup row i CHOICE_OPTION_ID(c) + i. */
#define CHOICE_ID(c) (2u + 3u * (unsigned)(c))
#define CHOICE_OPTION_ID(c) (2u * CHOICE_OPTIONS_MAX + CHOICE_OPTIONS_MAX * (unsigned)(c))

_Static_assert(CHOICE_ID(CHOICE_COUNT) <= CHOICE_OPTION_ID(0),
               "the choice rows' node ids run into their popup rows'");
_Static_assert(RMGUI_STYLE_SCHEME_COUNT <= CHOICE_OPTIONS_MAX &&
                   FONT_CLASS_COUNT <= CHOICE_OPTIONS_MAX,
               "a choice lists more options than its popup has node ids");

/* The class font choice `choice` assigns. */
static font_class_t assigned_class(settings_choice_t choice)
{
    switch (choice) {
    case CHOICE_SANS_SERIF_FONT:
        return FONT_CLASS_SANS_SERIF;
    case CHOICE_SERIF_FONT:
        return FONT_CLASS_SERIF;
    default:
        return FONT_CLASS_MONO;
    }
}

/* How many options `choice` lists. */
static size_t option_count(settings_choice_t choice)
{
    switch (choice) {
    case CHOICE_SCHEME:
        return RMGUI_STYLE_SCHEME_COUNT;
    case CHOICE_SKIN:
        return (size_t)rmgui_showcase_skin_count();
    case CHOICE_RENDERER:
        return 2;
    case CHOICE_INTERFACE_FONT:
        return FONT_CLASS_COUNT;
    default:
        return font_count();
    }
}

/* How option `option` of `choice` reads: a scheme or skin name, a font
 * class's name, the readable name of a font. */
static const char *option_label(settings_choice_t choice, size_t option)
{
    switch (choice) {
    case CHOICE_SCHEME:
        return rmgui_style_scheme_name((rmgui_style_scheme_t)option);
    case CHOICE_SKIN:
        return rmgui_showcase_skin_name((int)option);
    case CHOICE_RENDERER:
        return option == 0 ? "cpu" : "gpu";
    case CHOICE_INTERFACE_FONT:
        return rmgui_showcase_font_class_name((int)option);
    default:
        return font_label(option);
    }
}

/* Its kebab spelling, which names it in the hotspot receipt. */
static const char *option_name(settings_choice_t choice, size_t option)
{
    if (choice == CHOICE_SCHEME || choice == CHOICE_SKIN ||
        choice == CHOICE_INTERFACE_FONT || choice == CHOICE_RENDERER)
        return option_label(choice, option);
    return rmgui_showcase_font_name((int)option);
}

/* The option in force, which the closed row shows. */
static size_t choice_value(settings_choice_t choice)
{
    switch (choice) {
    case CHOICE_SCHEME:
        return (size_t)g.style.scheme;
    case CHOICE_SKIN:
        return (size_t)g.skin;
    case CHOICE_RENDERER:
        return (size_t)g.renderer;
    case CHOICE_INTERFACE_FONT:
        return (size_t)g.interface_class;
    default:
        return g.class_font[assigned_class(choice)];
    }
}

/* Install option `option` of `choice`; 0, or -1 refused. */
static int choice_install(settings_choice_t choice, size_t option)
{
    uint8_t assignment[FONT_CLASS_COUNT];

    switch (choice) {
    case CHOICE_SCHEME:
        return install_scheme((rmgui_style_scheme_t)option);
    case CHOICE_SKIN:
        return settings_select_skin((int)option);
    case CHOICE_RENDERER:
        if (g.renderer != (int)option) {
            g.renderer = (int)option;
            ++g.renderer_serial;
        }
        return 0;
    case CHOICE_INTERFACE_FONT:
        return install_fonts((font_class_t)option, g.class_font);
    default:
        memcpy(assignment, g.class_font, sizeof assignment);
        assignment[assigned_class(choice)] = (uint8_t)option;
        return install_fonts(g.interface_class, assignment);
    }
}

static const char *choice_text[CHOICE_COUNT][CHOICE_OPTIONS_MAX];

/* Every option of `choice` in order: the dropdown's labels. */
static const char *const *choice_labels(settings_choice_t choice)
{
    const char **labels = choice_text[choice];
    size_t count = choice == CHOICE_SCHEME ? SHOW(RMGUI_STYLE_SCHEME_COUNT)
                                           : option_count(choice);
    size_t i;
    for (i = 0; i < count; ++i)
        labels[i] = choice == CHOICE_SCHEME
                        ? SHOW(rmgui_style_scheme_name)((rmgui_style_scheme_t)i)
                        : option_label(choice, i);
    return labels;
}

/* The closed row's size: the widest option in the DROPDOWN template. */
static rmgui_size_t choice_size(settings_choice_t choice)
{
    rmgui_style_resolved_t rs;
    rmgui_size_t none = {0, 0};
    if (resolve(RMGUI_STYLE_CLASS_DROPDOWN, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return none;
    return rmgui_dropdown_measure(&g.font, &rs, choice_labels(choice),
                                  option_count(choice));
}

int settings_choice_h(void)
{
    int h = 0;
    int choice;
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        int row_h = choice_size((settings_choice_t)choice).h;
        if (row_h > h)
            h = row_h;
    }
    return h;
}

/* The widest choice caption: every caption cell takes this width, so the
 * dropdowns of the tab's sections start at one x. */
static int caption_w(void)
{
    int widest = 0;
    int choice;
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        int w = rmgui_font_measure(&g.font, CHOICES[choice].label,
                                   strlen(CHOICES[choice].label), body_px());
        if (w > widest)
            widest = w;
    }
    return widest;
}

/* The widest closed dropdown: every choice's control takes this width, so
 * the dropdowns of every section share both edges. */
static int choice_control_w(void)
{
    int widest = 0;
    int choice;
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        int w = choice_size((settings_choice_t)choice).w;
        if (w > widest)
            widest = w;
    }
    return widest;
}

int settings_choices_w(void)
{
    return caption_w() + dpx(VAR_COLUMN_GAP) + choice_control_w() +
           inspector_section_chrome_w();
}

/* The row of `choice` in the section grid `section`: its caption cell, then
 * its closed dropdown. 0, or -1 refused. */
static int choice_build(settings_choice_t choice, int section)
{
    rmgui_layout_node_t control = node_new(node_id(TAG_SETTINGS,
                                                   CHOICE_ID(choice) + 1u),
                                           RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
    rmgui_layout_node_t caption;
    rmgui_size_t size = choice_size(choice);
    size_t caption_index = 0;
    size_t index = 0;

    if (add_label(section, CHOICES[choice].label, -1, 0, size.h,
                  &caption_index) != 0)
        return -1;
    caption = node_declared(caption_index);
    caption.min_w = caption_w();
    if (rmgui_layout_update(&g.kernel, caption_index, &caption) != 0)
        return -1;
    control.min_w = control.preferred_w = choice_control_w();
    control.preferred_h = size.h;
    control.focusable = 1;
    if (node_append(&control, section, &index) != 0)
        return -1;
    g.roles[index].role = ROLE_CHOICE;
    g.roles[index].cell = (int)choice;
    s.choice_node[choice] = index;
    s.choice_built[choice] = 1;
    ++g.sections[g.section_count - 1].row_count;
    return 0;
}

int settings_choices_build(int column)
{
    /* The first choice of each section, in settings_choice_t order. */
    static const struct {
        settings_choice_t first;
        const char *title;
    } sections[] = {{CHOICE_SCHEME, "Appearance"},
                    {CHOICE_INTERFACE_FONT, "Fonts"}};
    size_t section = 0;
    size_t next = 0;
    int row = 0;
    int choice;
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        if (choice == CHOICE_RENDERER && !g.renderer_offered)
            continue;
        if (next < sizeof sections / sizeof sections[0] &&
            sections[next].first == (settings_choice_t)choice &&
            inspector_section_add(column, sections[next++].title, SECTION_GRID_FIT,
                                  row, &section) != 0)
            return -1;
        if (choice_build((settings_choice_t)choice, (int)section) != 0)
            return -1;
        ++row;
    }
    return 0;
}

/*
 * The open popup: a POPUP layer of the root LAYER anchored below the closed
 * row, declared after the window so it paints (and is hit) above it, one
 * LIST_ROW per visible option, as the DROPDOWN class page declares its own.
 */
static int add_choice_popup(settings_choice_t choice, int layer)
{
    const rmgui_dropdown_t *dd = &g.choice_dropdown[choice];
    rmgui_layout_overlay_t overlay;
    rmgui_layout_node_t popup;
    rmgui_style_resolved_t rs;
    uint32_t handle = 0;
    size_t popup_index = 0;
    unsigned i;

    if (!s.choice_built[choice] || !dd->open)
        return 0;
    if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    memset(&overlay, 0, sizeof overlay);
    overlay.id = node_id(TAG_SETTINGS, CHOICE_ID(choice) + 2u);
    overlay.anchor_id = node_declared(s.choice_node[choice]).id;
    overlay.mode = RMGUI_LAYOUT_OVERLAY_MODE_POPUP;
    overlay.placement = RMGUI_LAYOUT_PLACE_BELOW;
    if (rmgui_layout_overlay_declare(&g.kernel, &overlay, &handle) != 0)
        return -1;
    popup = node_new(overlay.id, RMGUI_LAYOUT_NODE_KIND_VBOX);
    popup.overlay = handle;
    popup.preferred_w = node_declared(s.choice_node[choice]).min_w;
    popup.preferred_h = dd->visible_rows * rs.min_height + 2;
    popup.pad_l = popup.pad_t = popup.pad_r = popup.pad_b = 1;
    popup.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&popup, layer, &popup_index) != 0)
        return -1;
    for (i = 0; i < dd->visible_rows; ++i) {
        rmgui_layout_node_t option =
            node_new(node_id(TAG_SETTINGS, CHOICE_OPTION_ID(choice) + i),
                     RMGUI_LAYOUT_NODE_KIND_SELECTABLE);
        size_t index = 0;
        option.text = option_label(choice, (size_t)dd->first_visible + i);
        option.font_px = rs.font_px;
        option.preferred_h = rs.min_height;
        if (node_append(&option, (int)popup_index, &index) != 0)
            return -1;
        g.roles[index].role = ROLE_CHOICE_OPTION;
        g.roles[index].cell = (int)choice;
        g.roles[index].page = (int)i;
    }
    return 0;
}

/* The arranged rect of each visible popup row of `choice`, by popup row;
 * empty rects past them and while the popup is closed. */
static void option_rects(settings_choice_t choice,
                         rmgui_rect_t rects[CHOICE_OPTIONS_MAX])
{
    const rmgui_dropdown_t *dd = &g.choice_dropdown[choice];
    unsigned i;

    memset(rects, 0, CHOICE_OPTIONS_MAX * sizeof rects[0]);
    for (i = 0; dd->open && i < dd->visible_rows && i < CHOICE_OPTIONS_MAX; ++i) {
        size_t index = 0;
        if (rmgui_layout_find(&g.kernel,
                              node_id(TAG_SETTINGS, CHOICE_OPTION_ID(choice) + i),
                              &index) == 0)
            rects[i] = node_rect(index);
    }
}

void settings_choice_reset(settings_choice_t choice)
{
    rmgui_dropdown_t *dd = &g.choice_dropdown[choice];
    size_t count = option_count(choice);
    int focus = focused_node();
    (void)SHOW(rmgui_dropdown_init)(dd, count, count, choice_value(choice));
    g.structure_dirty = 1;
    if (focus >= 0 && g.roles[focus].role == ROLE_CHOICE &&
        g.roles[focus].cell == (int)choice) {
        rmgui_input_t in;
        memset(&in, 0, sizeof in);
        in.kind = RMGUI_INPUT_KIND_FOCUS_IN;
        (void)rmgui_dropdown_input(dd, node_rect((size_t)focus), NULL, &in);
    }
}

void settings_choice_sync(settings_choice_t choice)
{
    const rmgui_dropdown_t *dd = &g.choice_dropdown[choice];
    if (dd->open || dd->selected != (uint16_t)choice_value(choice))
        settings_choice_reset(choice);
}

/* Close every open choice popup. */
static void close_choices(void)
{
    int choice;
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        if (g.choice_dropdown[choice].open)
            settings_choice_reset((settings_choice_t)choice);
    }
}

rmgui_input_result_t settings_choice_deliver(settings_choice_t choice,
                                             const rmgui_input_t *in)
{
    rmgui_dropdown_t *dd = &g.choice_dropdown[choice];
    rmgui_rect_t options[CHOICE_OPTIONS_MAX];
    rmgui_input_result_t r;

    memset(&r, 0, sizeof r);
    if (!s.choice_built[choice])
        return r;
    option_rects(choice, options);
    r = rmgui_dropdown_input(dd, node_rect(s.choice_node[choice]),
                             dd->open ? options : NULL, in);
    note_result(CHOICES[choice].element, r);
    if (r.kind == RMGUI_INPUT_RESULT_OPEN || r.kind == RMGUI_INPUT_RESULT_CANCEL ||
        r.kind == RMGUI_INPUT_RESULT_CHANGE)
        g.structure_dirty = 1;
    if (r.kind == RMGUI_INPUT_RESULT_CHANGE &&
        choice_install(choice, (size_t)r.value) != 0)
        settings_choice_reset(choice);
    return r;
}

void settings_choice_paint(rmgui_target_t *target, int prepare, const node_role_t *role,
                           const rmgui_layout_snapshot_node_t *node)
{
    settings_choice_t choice = (settings_choice_t)role->cell;
    const rmgui_dropdown_t *dd = &g.choice_dropdown[choice];
    const rmgui_dropdown_view_t dropdown = {.state = dd, .labels = choice_text[choice]};
    const rmgui_ui_t ui = {
        .target = target, .font = &g.font, .clip = show_scope_clip(target, node->clip),
        .theme = &g.style, .font_px = SHEET_FONT_PX, .scale_percent = g.scale_percent,
        .skins = g.assets.bound ? &g.assets.binding : NULL
    };

    if (role->role == ROLE_CHOICE) {
        if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
            SHOW(rmgui_dropdown_prepare)(&ui, &dropdown) != 0)
            return;
        if (!prepare && SHOW(rmgui_dropdown_draw)(&ui, &dropdown,
                                                  show_local_rect(target, node->rect)) != 0)
            return;
        /* The row exhibits the scheme named by the installed snapshot. */
        if (choice == CHOICE_SCHEME && node->visible && !node->clipped)
            (void)named(STYLE_SCHEME_NAMES, NAMES_COUNT(STYLE_SCHEME_NAMES),
                        (int)g.style.scheme);
        return;
    }
    const size_t option = dd->first_visible + (size_t)role->page;
    if ((prepare || target->kind == RMGUI_TARGET_CPU) &&
        SHOW(rmgui_dropdown_option_prepare)(&ui, &dropdown, option) != 0)
        return;
    if (!prepare && SHOW(rmgui_dropdown_option_draw)(&ui, &dropdown, option,
                                                     show_local_rect(target, node->rect)) != 0)
        return;
}

/* Whether node `index` of the published tree shows whole: a control the
 * list has scrolled (partly) out of view is no pointer target. */
static int shown_whole(size_t index)
{
    const rmgui_layout_snapshot_node_t *node =
        rmgui_layout_snapshot_node(&g.kernel, index);
    return node != NULL && node->visible && !node->clipped;
}

/* The closed row while it shows whole and, while open, each popup row by
 * the option it shows. */
static int choice_hotspots(settings_choice_t choice)
{
    const choice_row_t *c = &CHOICES[choice];
    const rmgui_dropdown_t *dd = &g.choice_dropdown[choice];
    rmgui_rect_t options[CHOICE_OPTIONS_MAX];
    size_t i;

    if (!s.choice_built[choice])
        return 0;
    if (shown_whole(s.choice_node[choice]) &&
        push_hotspot(c->hotspot, option_name(choice, choice_value(choice)),
                     g.page, node_rect(s.choice_node[choice])) != 0)
        return -1;
    if (!dd->open)
        return 0;
    option_rects(choice, options);
    for (i = 0; i < dd->visible_rows; ++i) {
        if (push_hotspot(c->option_hotspot,
                         option_name(choice, dd->first_visible + i), g.page,
                         options[i]) != 0)
            return -1;
    }
    return 0;
}

/* ----------------------------------------------------------------- paint */

static int tab_rows(void);

void settings_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t win;
    shown_line_t line;
    rmgui_size_t min;
    int mode;

    if (!s.built || index != s.node || chrome_rs(&rs) != 0 ||
        arrange_at(&rs, node->rect, &win) != 0)
        return;
    if (g.skin != 0)
        showcase_rmgui_window_frame_paint_shadow(target, prepare, &rs, &win, node->clip);
    /* The window is opaque: the page does not show through its content. */
    showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(win.content, node->clip),
                                 backdrop(&g.style));
    ((void)SHOW(rmgui_window_frame_paint), showcase_rmgui_window_frame_paint)(target, prepare, &g.font, &rs, &win, node->clip, TITLE,
                                   g.skin != 0 ? &s.chrome : NULL);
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
    shown_line_printf(&line, " min=%dx%d rows=%d", min.w, min.h, tab_rows());
    {
        insets_t in = content_insets(&win);
        shown_line_paint(target, prepare, &line, win.content, node->clip, win.frame.x + in.l,
                         win.frame.y + in.t, g.style.colors.text_muted);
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
    close_choices();
}

/* The open tab's rows: the INTERFACE tab's choice rows, else one control
 * row per schema field; 0 while the inspector is not in the tree. */
static int tab_rows(void)
{
    if (g.inspector_rows == 0)
        return 0;
    return g.group == interface_group(g.page)
        ? CHOICE_COUNT - !g.renderer_offered : g.variable_count;
}

/* The choice row `row` of the INTERFACE tab lists. */
static settings_choice_t row_choice(int row)
{
    return (settings_choice_t)(row + (!g.renderer_offered && row >= CHOICE_RENDERER));
}

/* The node of row `row` (0 <= row < tab_rows()): its controls cell. */
static size_t row_node(int row)
{
    return g.group == interface_group(g.page) ? s.choice_node[row_choice(row)]
                                              : g.variable_nodes[row];
}

/* The row of the open tab holding node `index`, or -1. */
static int row_of(size_t index)
{
    int node = (int)index;
    int depth;
    int row;
    for (depth = 0; node >= 0 && depth <= RMGUI_SHOWCASE_NODE_CAPACITY; ++depth) {
        int parent = rmgui_layout_links(&g.kernel, (size_t)node).parent;
        if (parent >= 0 && g.roles[parent].role == ROLE_SECTION)
            break;
        node = parent;
    }
    for (row = 0; node >= 0 && row < tab_rows(); ++row) {
        if (row_node(row) == (size_t)node)
            return row;
    }
    return -1;
}

/* The list's viewport as it shows: its arranged rect inside its clip. */
static rmgui_rect_t list_view(void)
{
    const rmgui_layout_snapshot_node_t *node =
        rmgui_layout_snapshot_node(&g.kernel, g.inspector_scroll_node);
    rmgui_rect_t none = {0, 0, 0, 0};
    if (node == NULL || !node->visible)
        return none;
    return rmgui_rect_intersect(node->rect, node->clip);
}

/*
 * The list's own pointer events: a wheel over its viewport, and a press on
 * its scrollbar with every move and the release that press captures, go to
 * rmgui_scroll_input on the kernel-held state (the next arrangement shows
 * the new offset). 1 when the list took the event.
 */
static int list_pointer(const rmgui_input_t *in)
{
    rmgui_scroll_t *scroll = inspector_scroll_state();
    rmgui_input_result_t r;

    if (scroll == NULL)
        return 0;
    switch (in->kind) {
    case RMGUI_INPUT_KIND_WHEEL:
        if (!rect_contains(list_view(), in->u.wheel.x, in->u.wheel.y))
            return 0;
        break;
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (!rect_contains(scroll->vertical.track, in->u.pointer.x,
                           in->u.pointer.y))
            return 0;
        break;
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (!scroll->vertical.dragging)
            return 0;
        break;
    default:
        return 0;
    }
    note_event(in);
    r = SHOW(rmgui_scroll_input)(scroll, in);
    note_result("settings-list", r);
    return 1;
}

/* The nearest row from `row` towards `step` (-1 or 1) whose controls take
 * the focus; `row` itself when there is none. */
static int focus_neighbour(int row, int step)
{
    int r;
    for (r = row + step; r >= 0 && r < tab_rows(); r += step)
        if (g.group == interface_group(g.page) || g.variables[r].enabled)
            return r;
    return row;
}

int settings_reveal_focus(void)
{
    rmgui_scroll_t *scroll = inspector_scroll_state();
    const rmgui_layout_snapshot_node_t *at, *above, *below;
    rmgui_rect_t view;
    uint64_t id;
    int focus = focused_node();
    int row;
    int margin;
    int view_bottom;
    int shift = 0;

    if (scroll == NULL || focus < 0)
        return 0;
    id = node_declared((size_t)focus).id;
    if (id == s.revealed)
        return 0;
    s.revealed = id;
    row = row_of((size_t)focus);
    if (row < 0)
        return 0;
    at = rmgui_layout_snapshot_node(&g.kernel, row_node(row));
    above = rmgui_layout_snapshot_node(&g.kernel, row_node(focus_neighbour(row, -1)));
    below = rmgui_layout_snapshot_node(&g.kernel, row_node(focus_neighbour(row, 1)));
    view = node_rect(g.inspector_scroll_node);
    if (at == NULL || above == NULL || below == NULL)
        return 0;
    /* A section's title above the span stays in view with it. */
    margin = dpx(VAR_GAP) + inspector_section_chrome_h();
    view_bottom = view.y + scroll->viewport_h;
    if (below->rect.y + below->rect.h + margin > view_bottom)
        shift = below->rect.y + below->rect.h + margin - view_bottom;
    if (above->rect.y - margin - shift < view.y)
        shift = above->rect.y - margin - view.y;
    /* The focused row outranks a span taller than the viewport. */
    if (at->rect.y + at->rect.h - shift > view_bottom)
        shift = at->rect.y + at->rect.h - view_bottom;
    if (at->rect.y - shift < view.y)
        shift = at->rect.y - view.y;
    return rmgui_scroll_set_offset(scroll, RMGUI_SCROLL_AXES_Y, scroll->offset_y + shift);
}

int settings_prepare_traversal(void)
{
    int focus = focused_node();
    if (focus < 0 || inspector_scroll_state() == NULL ||
        row_of((size_t)focus) < 0)
        return 0;
    /* A wheel may leave the focused row offscreen. Before the kernel walks
     * its visible/unclipped focus stops, reveal this row and its neighbours
     * without changing the focus; the next stop is then the logical next
     * control, not one elsewhere on the sheet. */
    s.revealed = 0;
    if (!settings_reveal_focus())
        return 0;
    return rmgui_layout_arrange(&g.kernel, g.root,
                                (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
}

/*
 * Every pointer event while the window shows, before the page router: the
 * drag first (a press on the title bar moves, one on a grip or edge
 * resizes; minimized, only the title bar moves), then the chrome's controls
 * with the same event, then the inspector list's wheel and scrollbar.
 * Returns 1 when the window took the event: a drag, a control press or a
 * scrollbar press is held, the pointer is on the frame outside the content,
 * or the wheel turned over the list; the status input line then reports the
 * event as the window's. Other content events return 0 and reach the
 * inspector through the host router.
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
    int resized = 0;

    if (in == NULL || !s.open || chrome_rs(&rs) != 0)
        return 0;
    shown = shown_frame(&rs);
    if (arrange_at(&rs, shown, &win) != 0)
        return 0;
    if (in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE || scope_elsewhere()) {
        rmgui_input_t leave;
        memset(&leave, 0, sizeof leave);
        leave.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
        (void)list_pointer(&leave);
        (void)rmgui_window_frame_drag(&s.drag, &win, min_size(&rs),
                                      (rmgui_rect_t){0, 0, g.fb.width,
                                                     g.fb.height},
                                      NULL, &leave, &out);
        (void)rmgui_window_frame_input(&s.chrome, &win, &leave);
        s.hover_part = RMGUI_WINDOW_FRAME_PART_NONE;
        return 0;
    }
    if (in->kind == RMGUI_INPUT_KIND_WHEEL) {
        if (list_pointer(in))
            return 1;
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
    if (!held && list_pointer(in)) {
        if (in->kind == RMGUI_INPUT_KIND_POINTER_MOVE)
            (void)rmgui_window_frame_input(&s.chrome, &win, in);
        return 1;
    }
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
                                    NULL, in, &out);
    if (r.kind == RMGUI_INPUT_RESULT_CHANGE) {
        /* The drag moved the painted frame: the call is exhibited by the
         * change it made, never by a hover or a held press alone. */
        (void)SHOW(rmgui_window_frame_drag);
        (void)SHOW(rmgui_window_frame_constrain);
        resized = !s.minimized && (s.frame.w != out.w || s.frame.h != out.h);
        s.frame.x = out.x;
        s.frame.y = out.y;
        if (!s.minimized) {
            s.frame.w = out.w;
            s.frame.h = out.h;
        }
        s.revealed = 0;
    }
    c = SHOW(rmgui_window_frame_input)(&s.chrome, &win, in);
    if (r.kind == RMGUI_INPUT_RESULT_CHANGE && (resized || move_built() != 0))
        g.structure_dirty = 1;
    note_result("settings-window",
                r.kind == RMGUI_INPUT_RESULT_CHANGE ? r : c);
    if (c.kind == RMGUI_INPUT_RESULT_ACTION) {
        if (c.value == RMGUI_WINDOW_FRAME_CONTROL_CLOSE) {
            close_window();
        } else if (c.value == RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE) {
            s.minimized = !s.minimized;
            g.value_row = -1;
            g.structure_dirty = 1;
            close_choices();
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
    if (s.placed && chrome_rs(&rs) == 0) {
        keep_inside(&rs, surface_w, surface_h);
        s.revealed = 0;
    }
}

void settings_rescale(int from_percent, int to_percent)
{
    rmgui_scroll_t *scroll = inspector_scroll_state();
    if (scroll != NULL) {
        scroll->offset_y = rescale_px(scroll->offset_y, from_percent, to_percent);
        scroll->vertical.dragging = 0;
    } else {
        /* The scroll key survives a reset even while the window is closed
         * or minimized, but its old offset cannot be rescaled without the
         * active handle. Open at the top rather than reusing stale pixels. */
        g.inspector_scroll_top = 1;
    }
    s.revealed = 0;
    s.frame.x = rescale_px(s.frame.x, from_percent, to_percent);
    s.frame.y = rescale_px(s.frame.y, from_percent, to_percent);
    s.frame.w = rescale_px(s.frame.w, from_percent, to_percent);
    s.frame.h = rescale_px(s.frame.h, from_percent, to_percent);
    s.content_min.w = rescale_px(s.content_min.w, from_percent, to_percent);
    s.content_min.h = rescale_px(s.content_min.h, from_percent, to_percent);
    memset(&s.drag, 0, sizeof s.drag);
    s.hover_part = RMGUI_WINDOW_FRAME_PART_NONE;
}

int settings_is_open(void)
{
    return s.open && !s.minimized;
}

int settings_lifted_node(void)
{
    return s.open && s.built && s.drag.part == RMGUI_WINDOW_FRAME_PART_MOVE ? (int)s.node
                                                                          : -1;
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

/* The list's viewport, labelled with its offset and maximum, and while it
 * overflows the scrollbar's thumb, which a drag moves. */
static int list_hotspots(void)
{
    const rmgui_scroll_t *scroll = inspector_scroll_state();
    const char *label = s.list_label;
    if (scroll == NULL)
        return 0;
    (void)snprintf(s.list_label, sizeof s.list_label, "offset=%d max=%d",
                   scroll->offset_y, rmgui_scroll_max_offset(scroll, RMGUI_SCROLL_AXES_Y));
    if (push_hotspot("settings-list", label, g.page, list_view()) != 0)
        return -1;
    if (scroll->vertical.thumb.h <= 0)
        return 0;
    return push_hotspot("settings-thumb", label, g.page, scroll->vertical.thumb);
}

int settings_hotspots(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t win;
    int choice;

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
    for (choice = 0; choice < CHOICE_COUNT; ++choice) {
        if (choice_hotspots((settings_choice_t)choice) != 0)
            return -1;
    }
    if (push_hotspot("settings-content", TITLE, g.page, win.content) != 0)
        return -1;
    return list_hotspots();
}

/* The rows of the open tab wholly inside the list's viewport, as FIRST-LAST
 * ("-" for none) in `out`. */
static void shown_rows(char *out, size_t cap)
{
    int first = -1;
    int last = -1;
    int row;
    for (row = 0; row < tab_rows(); ++row) {
        if (!shown_whole(row_node(row)))
            continue;
        if (first < 0)
            first = row;
        last = row;
    }
    if (first < 0)
        (void)snprintf(out, cap, "-");
    else
        (void)snprintf(out, cap, "%d-%d", first, last);
}

const char *settings_line(void)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t frame = s.frame;
    rmgui_size_t min = {0, 0};
    const rmgui_scroll_t *scroll = inspector_scroll_state();
    char shown[32];
    int mode = published_mode();
    int focus = focused_node();

    shown_rows(shown, sizeof shown);
    if (chrome_rs(&rs) == 0) {
        frame = shown_frame(&rs);
        min = min_size(&rs);
    }
    (void)snprintf(g.line, sizeof g.line,
                   "open=%d minimized=%d frame=%d,%d,%d,%d min=%d,%d "
                   "surface=%dx%d layer=%s part=%s rows=%d scroll=%d,%d "
                   "shown=%s focus-row=%d focus=%d",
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
                   settings_is_open() ? tab_rows() : 0,
                   scroll != NULL ? scroll->offset_y : 0,
                   rmgui_scroll_max_offset(scroll, RMGUI_SCROLL_AXES_Y), shown,
                   focus >= 0 && tab_rows() > 0 ? row_of((size_t)focus) : -1,
                   focus_inside());
    return g.line;
}

int rmgui_showcase_offer_renderer(int renderer)
{
    if (!g.ready || (renderer != 0 && renderer != 1))
        return -1;
    g.renderer = renderer;
    g.renderer_offered = 1;
    settings_choice_sync(CHOICE_RENDERER);
    g.structure_dirty = 1;
    return 0;
}

int rmgui_showcase_renderer(void)
{
    return g.renderer;
}

unsigned rmgui_showcase_renderer_serial(void)
{
    return g.renderer_serial;
}
