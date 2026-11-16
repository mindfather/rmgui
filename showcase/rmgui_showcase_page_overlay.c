/*
 * rmgui_showcase_page_overlay.c — the OVERLAY exhibit page: overlay layers of
 * every mode and every placement, each a child of the page's root LAYER
 * declared with rmgui_layout_overlay_declare. Four anchor buttons open
 * anchored POPUP layers (the two at the sheet's edges have no room on their
 * side, so the kernel flips them), a click on the upper canvas opens one
 * AT_POINTER (clamped into the layer), one on the lower canvas opens one
 * CORNER_AT_POINTER (the corner that fits at the pointer), hovering
 * `Hover me` shows a TOOLTIP layer, and
 * `Open modal` opens a MODAL layer that holds the pointer and the focus until
 * it is dismissed. Every mode and placement label is named from what the
 * kernel published: the layer's mode, the side of the anchor the popup was
 * actually arranged on, and the gap left between them (measured against
 * RMGUI_LAYOUT_OVERLAY_GAP). Part of the showcase host; see
 * rmgui_showcase_internal.h.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* Page-local cell ids. The four anchors and the two canvases are the
 * placement they declare. */
enum {
    CELL_PLACE_BELOW = RMGUI_LAYOUT_PLACE_BELOW,
    CELL_PLACE_ABOVE = RMGUI_LAYOUT_PLACE_ABOVE,
    CELL_PLACE_AFTER = RMGUI_LAYOUT_PLACE_AFTER,
    CELL_PLACE_BEFORE = RMGUI_LAYOUT_PLACE_BEFORE,
    CELL_CANVAS = RMGUI_LAYOUT_PLACE_AT_POINTER,
    CELL_CORNER_CANVAS = RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER,
    CELL_TOOLTIP_ANCHOR,
    CELL_MODAL_OPEN,
    CELL_READOUT,
    CELL_POPUP,
    CELL_POPUP_CLOSE,
    CELL_TOOLTIP,
    CELL_SCRIM,
    CELL_DIALOG,
    CELL_MODAL_OK,
    CELL_MODAL_CANCEL,
    CELL_COUNT
};

/* The places the page opens a popup at: the four anchors, then the two
 * canvases. */
#define PLACES 6
#define NO_POPUP (-1)
/* Ids of the page's plain containers, above every cell id. */
#define CONTAINER_BASE 64u

typedef char rmgui_overlay_canvases_are_the_pointer_places[
    CELL_CANVAS == PLACES - 2 && CELL_CORNER_CANVAS == PLACES - 1 ? 1 : -1];

/* Each canvas' caption, three lines. */
static const char *const CANVAS_TEXT[2][3] = {
    {"Click anywhere here (or Enter while focused): a",
     "POPUP layer opens AT_POINTER, clamped into the",
     "layer when it would leave it."},
    {"Click anywhere here (or Enter while focused): a",
     "POPUP layer opens CORNER_AT_POINTER: the corner",
     "that fits goes at the pointer, flipped, not shifted."}};

static const char *const CELL_NAMES[CELL_COUNT] = {
    "place-below", "place-above", "place-after", "place-before",
    "canvas",      "corner-canvas", "tooltip-anchor", "modal-open", "readout",
    "popup",       "popup-close",    "tooltip",    "modal-scrim",
    "modal-dialog", "modal-ok",      "modal-cancel"};

/* The label a button cell carries; NULL for the cells that are not buttons. */
static const char *const BUTTON_LABELS[CELL_COUNT] = {
    "BELOW", "ABOVE", "AFTER", "BEFORE", NULL, NULL, "Hover me", "Open modal",
    NULL,    NULL,    "Close", NULL,     NULL, NULL,       "OK",
    "Cancel"};

static const char TOOLTIP_TEXT[] =
    "TOOLTIP layer: it paints, and takes neither input nor focus";
static const char DIALOG_TEXT[] =
    "Tab and Shift+Tab stay inside this layer; the page, the top bar and the "
    "Settings window take no pointer and no focus until it closes. Esc or "
    "Cancel cancels, OK accepts.";

#define MODE_PREFIX (sizeof "RMGUI_LAYOUT_OVERLAY_MODE_" - 1u)
#define PLACE_PREFIX (sizeof "RMGUI_LAYOUT_PLACE_" - 1u)
#define CANVAS_W 440
#define CANVAS_H 72
#define OVERLAY_PAD 6
#define POPUP_LINES 4
#define READOUT_LINES 4
#define DIALOG_W 420
/* The click marker's arm on each side of the 1 px centre stroke. */
#define CROSS_ARM 6

/* What the page has open, and the node each cell was built at. It outlives
 * rebuilds (the tree is rebuilt whenever a layer opens or closes) and is
 * dropped when the page is left. */
static struct {
    rmgui_button_t buttons[CELL_COUNT];
    int popup;              /* NO_POPUP, or the place it was opened from */
    int pointer_x, pointer_y; /* the click a canvas popup opened at */
    /* Per canvas, indexed by cell - CELL_CANVAS: a press on it is held; it
     * holds the focus. */
    int canvas_pressed[2];
    int canvas_focused[2];
    int popup_reported;     /* its arranged placement was emitted */
    int tooltip;
    int modal;
    int built[CELL_COUNT];
    size_t nodes[CELL_COUNT];
} ov = {.popup = NO_POPUP};

static int is_button(int cell)
{
    return cell >= 0 && cell < CELL_COUNT && BUTTON_LABELS[cell] != NULL;
}

static int in_modal(int cell)
{
    return cell == CELL_SCRIM || cell == CELL_DIALOG || cell == CELL_MODAL_OK ||
           cell == CELL_MODAL_CANCEL;
}

static int in_popup(int cell)
{
    return cell == CELL_POPUP || cell == CELL_POPUP_CLOSE;
}

/* The canvases open their popup at the pointer, the other places against
 * their anchor. */
static int is_canvas(int cell)
{
    return cell == CELL_CANVAS || cell == CELL_CORNER_CANVAS;
}

static void forget_buttons(int first, int last)
{
    int cell;
    for (cell = first; cell <= last; ++cell)
        memset(&ov.buttons[cell], 0, sizeof ov.buttons[cell]);
}

/* ---------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &ov.nodes[cell]) != 0)
        return -1;
    ov.built[cell] = 1;
    return 0;
}

/* A button cell at the measured size of its label. */
static int add_button(int parent, int cell)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    rmgui_style_resolved_t rs;
    rmgui_size_t size;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    size = rmgui_button_measure(&g.font, &rs, BUTTON_LABELS[cell], 0);
    node.preferred_w = size.w;
    node.preferred_h = size.h;
    node.focusable = 1;
    return add_cell(&node, parent, cell);
}

/* A row of cells, placed on its cross axis by `align`. */
static int add_row(int parent, unsigned serial, rmgui_layout_align_t align,
                   size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + serial),
                                        RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.gap = dpx(MARGIN);
    node.align = align;
    return node_append(&node, parent, out_index);
}

static int add_spacer(int parent, unsigned serial)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + serial),
                 RMGUI_LAYOUT_NODE_KIND_SPACER);
    node.flex = 1;
    return node_append(&node, parent, NULL);
}

/* One overlay layer: its declaration, and its node as a child of the root
 * LAYER, which is the area it is placed and clamped in. */
static int add_layer(rmgui_layout_node_t *node, int cell,
                     rmgui_layout_overlay_mode_t mode,
                     rmgui_layout_place_t placement, uint64_t anchor_id,
                     int pointer_x, int pointer_y)
{
    rmgui_layout_overlay_t overlay;
    uint32_t handle = 0;

    memset(&overlay, 0, sizeof overlay);
    overlay.anchor_id = anchor_id;
    overlay.mode = mode;
    overlay.placement = placement;
    overlay.pointer_x = pointer_x;
    overlay.pointer_y = pointer_y;
    if (SHOW(rmgui_layout_overlay_declare)(&g.kernel, &overlay, &handle) != 0)
        return -1;
    node->overlay = handle;
    return add_cell(node, (int)g.root, cell);
}

static int widest(const char *const *lines, size_t count)
{
    int w = 0;
    size_t i;
    for (i = 0; i < count; ++i) {
        int line_w = rmgui_font_measure(&g.font, lines[i], strlen(lines[i]),
                                        body_px());
        if (line_w > w)
            w = line_w;
    }
    return w;
}

/* A wrapped paragraph. Its text goes through a text slot, whose running
 * count is what keeps the ids of the page's text nodes apart. */
static int add_prose(int parent, const char *text, int dim, int flex)
{
    return add_paragraph(parent, text_slot(NULL, "%s", text), -1, dim, 0, flex);
}

/* The open popup: a POPUP layer against the anchor it was opened from, or at
 * a canvas click. Its caption is painted from what the kernel arranged, so
 * the node is sized for the widest caption it can carry. */
static int add_popup(void)
{
    static const char *const WIDEST[] = {
        "MODELESS layer, node 511", "asked CORNER_AT_POINTER at 9999,9999",
        "asked BEFORE, placed AFTER: flipped",
        "placed 9999,9999: clamped into the layer",
        "placed 9999,9999: its bottom-right corner",
        "rect 9999,9999 9999x9999", "gap -9999 px != RMGUI_LAYOUT_OVERLAY_GAP"};
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, CELL_POPUP), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_style_resolved_t rs;
    int at_pointer = is_canvas(ov.popup);

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    node.pad_l = node.pad_r = node.pad_b = dpx(OVERLAY_PAD);
    node.pad_t = dpx(OVERLAY_PAD) + POPUP_LINES * rmgui_font_line_height(body_px());
    node.preferred_w = widest(WIDEST, sizeof WIDEST / sizeof WIDEST[0]) +
                       2 * dpx(OVERLAY_PAD);
    node.preferred_h = node.pad_t +
                       rmgui_button_measure(&g.font, &rs, "Close", 0).h +
                       node.pad_b;
    node.align = RMGUI_LAYOUT_ALIGN_START;
    if (add_layer(&node, CELL_POPUP, RMGUI_LAYOUT_OVERLAY_MODE_POPUP,
                  (rmgui_layout_place_t)ov.popup,
                  at_pointer ? 0u : node_id(TAG_EXHIBIT, (unsigned)ov.popup),
                  ov.pointer_x, ov.pointer_y) != 0)
        return -1;
    return add_button((int)ov.nodes[CELL_POPUP], CELL_POPUP_CLOSE);
}

static int add_tooltip(void)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, CELL_TOOLTIP), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.pad_l = node.pad_r = node.pad_t = node.pad_b = dpx(OVERLAY_PAD);
    if (add_layer(&node, CELL_TOOLTIP, RMGUI_LAYOUT_OVERLAY_MODE_TOOLTIP,
                  RMGUI_LAYOUT_PLACE_AFTER,
                  node_id(TAG_EXHIBIT, CELL_TOOLTIP_ANCHOR), 0, 0) != 0)
        return -1;
    return add_label((int)ov.nodes[CELL_TOOLTIP], text_slot(NULL, "%s", TOOLTIP_TEXT),
                     -1, 0, 0, NULL);
}

/* The modal: a scrim over the whole layer (it is what holds the pointer) and
 * a dialog centred on it. */
static int add_modal(void)
{
    rmgui_layout_node_t scrim =
        node_new(node_id(TAG_EXHIBIT, CELL_SCRIM), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t dialog =
        node_new(node_id(TAG_EXHIBIT, CELL_DIALOG), RMGUI_LAYOUT_NODE_KIND_VBOX);
    size_t row = 0;

    scrim.align_h = scrim.align_v = RMGUI_LAYOUT_ALIGN_STRETCH;
    scrim.align = RMGUI_LAYOUT_ALIGN_CENTER;
    scrim.main_align = RMGUI_LAYOUT_MAIN_ALIGN_CENTER;
    if (add_layer(&scrim, CELL_SCRIM, RMGUI_LAYOUT_OVERLAY_MODE_MODAL,
                  RMGUI_LAYOUT_PLACE_BELOW, 0u, 0, 0) != 0)
        return -1;
    dialog.preferred_w = dpx(DIALOG_W);
    dialog.pad_l = dialog.pad_r = dialog.pad_b = 2 * dpx(OVERLAY_PAD);
    dialog.pad_t = 2 * dpx(OVERLAY_PAD) + rmgui_font_line_height(body_px());
    dialog.gap = dpx(ROW_GAP);
    dialog.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (add_cell(&dialog, (int)ov.nodes[CELL_SCRIM], CELL_DIALOG) != 0 ||
        add_prose((int)ov.nodes[CELL_DIALOG], DIALOG_TEXT, 0, 0) != 0 ||
        add_row((int)ov.nodes[CELL_DIALOG], 8u, RMGUI_LAYOUT_ALIGN_CENTER, &row) != 0 ||
        add_spacer((int)row, 9u) != 0 || add_button((int)row, CELL_MODAL_OK) != 0 ||
        add_button((int)row, CELL_MODAL_CANCEL) != 0)
        return -1;
    return 0;
}

static int build_overlay(int parent)
{
    rmgui_layout_node_t node;
    size_t row = 0;
    size_t canvases = 0;

    memset(ov.built, 0, sizeof ov.built);
    if (add_prose(parent,
                  "Every layer is a child of the root LAYER, declared with "
                  "rmgui_layout_overlay_declare: a mode (who takes input) "
                  "and a placement against an anchor, flipped when it would "
                  "leave the layer, then clamped into it. AFTER and BELOW sit "
                  "at the sheet's edges, so they flip. Open modal: a MODAL "
                  "layer. Hover me: a TOOLTIP layer.",
                  1, 0) != 0)
        return -1;

    if (add_row(parent, 0u, RMGUI_LAYOUT_ALIGN_CENTER, &row) != 0 ||
        add_button((int)row, CELL_PLACE_ABOVE) != 0 || add_spacer((int)row, 1u) != 0 ||
        add_button((int)row, CELL_PLACE_BEFORE) != 0 ||
        add_button((int)row, CELL_PLACE_AFTER) != 0)
        return -1;

    if (add_row(parent, 2u, RMGUI_LAYOUT_ALIGN_CENTER, &row) != 0 ||
        add_button((int)row, CELL_MODAL_OPEN) != 0 ||
        add_button((int)row, CELL_TOOLTIP_ANCHOR) != 0)
        return -1;

    node_init(&node, node_id(TAG_EXHIBIT, CELL_READOUT), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = READOUT_LINES * rmgui_font_line_height(body_px()) +
                       dpx(OVERLAY_PAD);
    if (add_cell(&node, parent, CELL_READOUT) != 0 ||
        add_spacer(parent, 3u) != 0)
        return -1;

    /* The bottom row sits on the sheet's bottom edge: no room below it. The
     * corner canvas is its lowest cell. */
    if (add_row(parent, 4u, RMGUI_LAYOUT_ALIGN_END, &row) != 0 ||
        add_button((int)row, CELL_PLACE_BELOW) != 0 || add_spacer((int)row, 5u) != 0)
        return -1;
    node_init(&node, node_id(TAG_EXHIBIT, CONTAINER_BASE + 6u), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.gap = dpx(MARGIN);
    if (node_append(&node, (int)row, &canvases) != 0)
        return -1;
    node_init(&node, node_id(TAG_EXHIBIT, CELL_CANVAS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = dpx(CANVAS_W);
    node.preferred_h = dpx(CANVAS_H);
    node.focusable = 1;
    if (add_cell(&node, (int)canvases, CELL_CANVAS) != 0)
        return -1;
    node_init(&node, node_id(TAG_EXHIBIT, CELL_CORNER_CANVAS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = dpx(CANVAS_W);
    node.preferred_h = dpx(CANVAS_H);
    node.focusable = 1;
    if (add_cell(&node, (int)canvases, CELL_CORNER_CANVAS) != 0)
        return -1;

    /* Declared in z-order: the modal covers everything the page opened. */
    if (ov.tooltip && add_tooltip() != 0)
        return -1;
    if (ov.popup != NO_POPUP && add_popup() != 0)
        return -1;
    if (ov.modal && add_modal() != 0)
        return -1;
    return 0;
}

/* ------------------------------------------------------ published reads */

/* The published layer holding node `index` (its own layer included), or -1
 * for a node of the root tree. */
static int layer_of(const rmgui_layout_snapshot_t *s, size_t index)
{
    int node = (int)index;
    int depth;
    for (depth = 0; node >= 0 && depth <= RMGUI_SHOWCASE_NODE_CAPACITY; ++depth) {
        size_t i;
        for (i = 0; i < s->overlay_count; ++i) {
            if (s->overlay_layers[i].node == (uint32_t)node)
                return (int)i;
        }
        node = rmgui_layout_links(&g.kernel, (size_t)node).parent;
    }
    return -1;
}

/* The frontmost POPUP or MODAL layer: the scope of hit testing and focus. */
static int front_layer(const rmgui_layout_snapshot_t *s)
{
    size_t i;
    for (i = s->overlay_count; i-- > 0;) {
        if (s->overlay_layers[i].mode == RMGUI_LAYOUT_OVERLAY_MODE_POPUP ||
            s->overlay_layers[i].mode == RMGUI_LAYOUT_OVERLAY_MODE_MODAL)
            return (int)i;
    }
    return -1;
}

static const char *mode_label(rmgui_layout_overlay_mode_t mode)
{
    return name_tail(named(OVERLAY_MODE_NAMES, NAMES_COUNT(OVERLAY_MODE_NAMES),
                           (int)mode),
                     MODE_PREFIX);
}

static const char *place_label(int place)
{
    return name_tail(named(PLACE_NAMES, NAMES_COUNT(PLACE_NAMES), place),
                     PLACE_PREFIX);
}

/* The side of `anchor` the kernel put `popup` on, read from their arranged
 * rects; -1 when the clamp left it overlapping the anchor. */
static int arranged_side(rmgui_rect_t anchor, rmgui_rect_t popup)
{
    if (popup.y >= anchor.y + anchor.h)
        return RMGUI_LAYOUT_PLACE_BELOW;
    if (popup.y + popup.h <= anchor.y)
        return RMGUI_LAYOUT_PLACE_ABOVE;
    if (popup.x >= anchor.x + anchor.w)
        return RMGUI_LAYOUT_PLACE_AFTER;
    if (popup.x + popup.w <= anchor.x)
        return RMGUI_LAYOUT_PLACE_BEFORE;
    return -1;
}

/* The pixels between `anchor` and `popup` across `side` (an arranged_side
 * result), read from their arranged rects. */
static int arranged_gap(rmgui_rect_t anchor, rmgui_rect_t popup, int side)
{
    switch (side) {
    case RMGUI_LAYOUT_PLACE_BELOW:
        return popup.y - (anchor.y + anchor.h);
    case RMGUI_LAYOUT_PLACE_ABOVE:
        return anchor.y - (popup.y + popup.h);
    case RMGUI_LAYOUT_PLACE_AFTER:
        return popup.x - (anchor.x + anchor.w);
    default:
        return anchor.x - (popup.x + popup.w);
    }
}

/* What a node is, for the readout: the page's cell name, or its index. */
static void describe(const rmgui_layout_snapshot_t *s, int index, char *out,
                     size_t cap)
{
    int layer;
    if (index < 0) {
        (void)snprintf(out, cap, "nothing");
        return;
    }
    layer = layer_of(s, (size_t)index);
    (void)snprintf(out, cap, "node %d %s in %s", index,
                   g.roles[index].role == ROLE_EXHIBIT &&
                           g.roles[index].cell >= 0 &&
                           g.roles[index].cell < CELL_COUNT
                       ? CELL_NAMES[g.roles[index].cell]
                       : g.roles[index].role == ROLE_SETTINGS ? "Settings window"
                                                              : "(host)",
                   layer < 0 ? "the root tree"
                             : mode_label(s->overlay_layers[layer].mode));
}

/* ---------------------------------------------------------------- paint */

static void paint_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int line,
                       const char *text, int dim)
{
    int line_h = rmgui_font_line_height(body_px());
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                     node->rect.x + dpx(OVERLAY_PAD),
                     node->rect.y + dpx(OVERLAY_PAD) / 2 + line * line_h, text,
                     strlen(text), body_px(),
                     dim ? g.style.colors.text_muted : g.style.colors.text);
}

static void paint_box(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                      rmgui_style_class_t class_id, rmgui_style_resolved_t *rs)
{
    if (resolve(class_id, RMGUI_STYLE_STATE_NORMAL, rs) == 0)
        showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, rs);
}

/* The published layers, the front scope, and what the library's hit test
 * and focus make of the pointer and the keyboard right now. */
static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_t *s,
                          const rmgui_layout_snapshot_node_t *node)
{
    char line[RMGUI_SHOWCASE_LINE_CAP];
    char what[160];
    size_t used = 0;
    size_t i;
    int front = front_layer(s);
    size_t hit = 0;

    used = (size_t)snprintf(line, sizeof line, "published layers, back to front:");
    for (i = 0; i < s->overlay_count && used < sizeof line; ++i)
        used += (size_t)snprintf(line + used, sizeof line - used, "%s %s node %u",
                                 i == 0 ? "" : ",",
                                 mode_label(s->overlay_layers[i].mode),
                                 (unsigned)s->overlay_layers[i].node);
    if (s->overlay_count == 0)
        (void)snprintf(line + used, sizeof line - used,
                       " none (open one with the buttons above)");
    paint_line(target, prepare, node, 0, line, 0);

    if (front < 0)
        (void)snprintf(line, sizeof line,
                       "front scope: none; the root tree (and any MODELESS "
                       "layer) takes the pointer and the focus");
    else
        (void)snprintf(line, sizeof line,
                       "front scope: the %s layer, node %u; hit testing and "
                       "focus stop there",
                       mode_label(s->overlay_layers[front].mode),
                       (unsigned)s->overlay_layers[front].node);
    paint_line(target, prepare, node, 1, line, 0);

    if (!g.pointer_inside) {
        (void)snprintf(line, sizeof line, "rmgui_layout_hit_test: the pointer is "
                                          "outside the sheet");
    } else {
        describe(s, rmgui_layout_hit_test(&g.kernel, g.pointer_x, g.pointer_y,
                                          &hit) == 0
                        ? (int)hit
                        : -1,
                 what, sizeof what);
        (void)snprintf(line, sizeof line, "rmgui_layout_hit_test(%d,%d) -> %s",
                       g.pointer_x, g.pointer_y, what);
    }
    paint_line(target, prepare, node, 2, line, 0);

    describe(s, focused_node(), what, sizeof what);
    (void)snprintf(line, sizeof line, "focus: %s",
                   focused_node() < 0 ? "none" : what);
    paint_line(target, prepare, node, 3, line, 0);
}

/* The popup's gap line: the pixels the kernel left between the anchor and
 * the popup `r` arranged on `placed`, against RMGUI_LAYOUT_OVERLAY_GAP.
 * Writes the receipt field ("gap=N", or "gap=-" with no anchor side). */
static void paint_gap(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_t *s,
                      const rmgui_layout_snapshot_node_t *node, rmgui_rect_t r,
                      int placed, char *field, size_t cap)
{
    char line[RMGUI_SHOWCASE_LABEL_CAP];
    int gap;

    (void)snprintf(field, cap, "gap=-");
    if (is_canvas(ov.popup)) {
        (void)snprintf(line, sizeof line, "at the pointer: no gap");
    } else if (placed < 0) {
        (void)snprintf(line, sizeof line, "gap: none, clamped over the anchor");
    } else {
        gap = arranged_gap(s->nodes[ov.nodes[ov.popup]].rect, r, placed);
        (void)snprintf(line, sizeof line, "gap %d px %s RMGUI_LAYOUT_OVERLAY_GAP",
                       gap, gap == SHOW(RMGUI_LAYOUT_OVERLAY_GAP) ? "=" : "!=");
        (void)snprintf(field, cap, "gap=%d", gap);
    }
    paint_line(target, prepare, node, 3, line, 1);
}

/* Where CORNER_AT_POINTER puts an overlay `size` long on one axis of the
 * layer [start, end) with a corner at `point`: forward from it when that
 * fits, else backward when that fits, else forward clamped into the layer. */
static int corner_expected(int point, int size, int start, int end)
{
    int at = point + size > end && point - size >= start ? point - size : point;
    if (at > end - size)
        at = end - size;
    return at < start ? start : at;
}

/* The popup's caption: its published mode, the placement it asked for, the
 * side it was arranged on (or where the pointer put it) and, when anchored,
 * the gap the kernel left against RMGUI_LAYOUT_OVERLAY_GAP. */
static void paint_popup(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_t *s,
                        const rmgui_layout_snapshot_node_t *node, size_t index,
                        rmgui_style_resolved_t *rs)
{
    char line[RMGUI_SHOWCASE_LINE_CAP];
    int layer = layer_of(s, index);
    rmgui_rect_t r = node->rect;
    rmgui_rect_t area = s->nodes[g.root].rect;
    int placed;
    int moved = 0;
    char gap[16];

    paint_box(target, prepare, node, RMGUI_STYLE_CLASS_CONTEXT_MENU, rs);
    (void)snprintf(line, sizeof line, "%s layer, node %u",
                   layer < 0 ? "?" : mode_label(s->overlay_layers[layer].mode),
                   (unsigned)index);
    paint_line(target, prepare, node, 0, line, 0);
    if (ov.popup == CELL_CORNER_CANVAS) {
        int x = corner_expected(ov.pointer_x, r.w, area.x, area.x + area.w);
        int y = corner_expected(ov.pointer_y, r.h, area.y, area.y + area.h);
        int left = r.x == ov.pointer_x, right = r.x + r.w == ov.pointer_x;
        int top = r.y == ov.pointer_y, bottom = r.y + r.h == ov.pointer_y;
        placed = r.x == x && r.y == y ? RMGUI_LAYOUT_PLACE_CORNER_AT_POINTER : -1;
        moved = !(left || right) || !(top || bottom);
        (void)snprintf(line, sizeof line, "asked %s at %d,%d",
                       place_label(ov.popup), ov.pointer_x, ov.pointer_y);
        paint_line(target, prepare, node, 1, line, 0);
        if (moved)
            (void)snprintf(line, sizeof line, "placed %d,%d: clamped into the layer",
                           r.x, r.y);
        else
            (void)snprintf(line, sizeof line, "placed %d,%d: its %s-%s corner",
                           r.x, r.y, top ? "top" : "bottom", left ? "left" : "right");
    } else if (ov.popup == CELL_CANVAS) {
        int x = ov.pointer_x, y = ov.pointer_y;
        if (x > area.x + area.w - r.w)
            x = area.x + area.w - r.w;
        if (y > area.y + area.h - r.h)
            y = area.y + area.h - r.h;
        if (x < area.x)
            x = area.x;
        if (y < area.y)
            y = area.y;
        placed = r.x == x && r.y == y ? RMGUI_LAYOUT_PLACE_AT_POINTER : -1;
        moved = r.x != ov.pointer_x || r.y != ov.pointer_y;
        (void)snprintf(line, sizeof line, "asked %s at %d,%d",
                       place_label(ov.popup), ov.pointer_x, ov.pointer_y);
        paint_line(target, prepare, node, 1, line, 0);
        (void)snprintf(line, sizeof line, "placed %d,%d%s", r.x, r.y,
                       moved ? ": clamped into the layer" : "");
    } else {
        rmgui_rect_t anchor = s->nodes[ov.nodes[ov.popup]].rect;
        placed = arranged_side(anchor, r);
        (void)snprintf(line, sizeof line, "asked %s, placed %s%s",
                       place_label(ov.popup),
                       placed < 0 ? "over it" : place_label(placed),
                       placed >= 0 && placed != ov.popup ? ": flipped" : "");
        paint_line(target, prepare, node, 1, line, 0);
        (void)snprintf(line, sizeof line, "rect %d,%d %dx%d", r.x, r.y, r.w, r.h);
    }
    paint_line(target, prepare, node, 2, line, 1);
    paint_gap(target, prepare, s, node, r, placed, gap, sizeof gap);
    if (!ov.popup_reported) {
        ov.popup_reported = 1;
        emit_value("placed", "asked=%s placed=%s rect=%d,%d,%d,%d%s %s",
                   name_tail(name_of(PLACE_NAMES, PLACES, ov.popup), PLACE_PREFIX),
                   placed < 0 ? "-"
                              : name_tail(name_of(PLACE_NAMES, PLACES, placed),
                                          PLACE_PREFIX),
                   r.x, r.y, r.w, r.h, moved ? " clamped" : "", gap);
    }
}

/* A canvas: a click on it opens the popup at the placement it is named for,
 * and the click is marked while that popup is open. */
static void paint_canvas(rmgui_target_t *target, int prepare,
    const rmgui_layout_snapshot_node_t *node, int cell, rmgui_style_resolved_t *rs)
{
    const char *const *text = CANVAS_TEXT[cell - CELL_CANVAS];

    if (resolve(RMGUI_STYLE_CLASS_LIST_ROW, RMGUI_STYLE_STATE_NORMAL, rs) != 0)
        return;
    showcase_rmgui_paint_box_clipped(target, prepare, node->rect, node->clip, rs);
    if (ov.canvas_focused[cell - CELL_CANVAS]) {
        /* The focus ring: a one-pixel border, no fill, one pixel inside. */
        rs->background = (rmgui_color_t){0, 0, 0, 0};
        rs->border = g.style.colors.focus;
        rs->border_width = 1;
        rs->skin = NULL;
        showcase_rmgui_paint_box_clipped(target, prepare, inset(node->rect, 1), node->clip, rs);
    }
    paint_line(target, prepare, node, 0, text[0], 0);
    paint_line(target, prepare, node, 1, text[1], 0);
    paint_line(target, prepare, node, 2, text[2], 0);
    if (ov.popup == cell) {
        showcase_rmgui_draw_hline(target, prepare, ov.pointer_x - dpx(CROSS_ARM), ov.pointer_y,
                         2 * dpx(CROSS_ARM) + 1, g.style.colors.text);
        showcase_rmgui_draw_vline(target, prepare, ov.pointer_x, ov.pointer_y - dpx(CROSS_ARM),
                         2 * dpx(CROSS_ARM) + 1, g.style.colors.text);
    }
}

static void paint_cell(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                       int cell)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(&g.kernel);
    rmgui_style_resolved_t rs;

    if (s == NULL || cell < 0 || cell >= CELL_COUNT)
        return;
    if (is_button(cell)) {
        rmgui_style_states_t states = ov.buttons[cell].states;
        if ((cell < PLACES && ov.popup == cell) ||
            (cell == CELL_MODAL_OPEN && ov.modal) ||
            (cell == CELL_TOOLTIP_ANCHOR && ov.tooltip))
            states = (rmgui_style_states_t)(states | RMGUI_STYLE_STATE_SELECTED);
        if (resolve(RMGUI_STYLE_CLASS_BUTTON, states, &rs) == 0)
            showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip,
                               BUTTON_LABELS[cell]);
        return;
    }
    switch (cell) {
    case CELL_CANVAS:
    case CELL_CORNER_CANVAS:
        paint_canvas(target, prepare, node, cell, &rs);
        break;
    case CELL_READOUT:
        paint_readout(target, prepare, s, node);
        break;
    case CELL_POPUP:
        paint_popup(target, prepare, s, node, index, &rs);
        break;
    case CELL_TOOLTIP:
        paint_box(target, prepare, node, RMGUI_STYLE_CLASS_CONTEXT_MENU, &rs);
        break;
    case CELL_SCRIM:
        if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_WINDOW, RMGUI_SKIN_TARGET_BACKDROP,
                                 RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_INACTIVE,
                                 node->rect, node->clip) != 1)
            showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(node->rect, node->clip),
                                 (rmgui_color_t){0, 0, 0, 112});
        break;
    case CELL_DIALOG: {
        char line[96];
        int layer = layer_of(s, index);
        paint_box(target, prepare, node, RMGUI_STYLE_CLASS_WINDOW, &rs);
        (void)snprintf(line, sizeof line, "%s layer: it holds the input",
                       layer < 0 ? "?" : mode_label(s->overlay_layers[layer].mode));
        showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip,
                         node->rect.x + 2 * dpx(OVERLAY_PAD),
                         node->rect.y + dpx(OVERLAY_PAD), line, strlen(line),
                         body_px(), g.style.colors.text);
        break;
    }
    default:
        break;
    }
}

/* ---------------------------------------------------------------- input */

static void report(const char *element, rmgui_input_result_kind_t kind,
                   int value)
{
    rmgui_input_result_t r;
    memset(&r, 0, sizeof r);
    r.kind = kind;
    r.value = value;
    r.consumed = 1;
    note_result(element, r);
}

static void open_popup(int place, int x, int y)
{
    ov.popup = place;
    ov.pointer_x = x;
    ov.pointer_y = y;
    ov.popup_reported = 0;
    forget_buttons(CELL_POPUP_CLOSE, CELL_POPUP_CLOSE);
    g.structure_dirty = 1;
    report("popup", RMGUI_INPUT_RESULT_OPEN, place);
    emit_value("open", "layer=POPUP asked=%s",
               name_tail(name_of(PLACE_NAMES, PLACES, place), PLACE_PREFIX));
}

static void close_popup(void)
{
    int place = ov.popup;
    ov.popup = NO_POPUP;
    g.structure_dirty = 1;
    report("popup", RMGUI_INPUT_RESULT_CANCEL, place);
    emit_value("cancel", "layer=POPUP");
}

static void open_modal(void)
{
    ov.modal = 1;
    forget_buttons(CELL_MODAL_OK, CELL_MODAL_CANCEL);
    g.structure_dirty = 1;
    report("modal", RMGUI_INPUT_RESULT_OPEN, 0);
    emit_value("open", "layer=MODAL");
}

static void close_modal(rmgui_input_result_kind_t how)
{
    ov.modal = 0;
    g.structure_dirty = 1;
    report("modal", how, 0);
    emit_value(how == RMGUI_INPUT_RESULT_ACTIVATE ? "activate" : "cancel",
               "layer=MODAL");
}

static int is_key(const rmgui_input_t *in, rmgui_input_key_t key)
{
    return in->kind == RMGUI_INPUT_KIND_KEY && in->u.key.key == key;
}

/* A focus arriving at a cell names the layer it landed in, which is how a
 * receipt proves Tab never leaves an open modal. */
static void note_focus(size_t index, int cell)
{
    const rmgui_layout_snapshot_t *s = rmgui_layout_snapshot(&g.kernel);
    int layer = s != NULL ? layer_of(s, index) : -1;
    emit_value("focus", "cell=%s layer=%s", CELL_NAMES[cell],
               layer < 0 ? "root"
                         : name_tail(name_of(OVERLAY_MODE_NAMES,
                                             NAMES_COUNT(OVERLAY_MODE_NAMES),
                                             (int)s->overlay_layers[layer].mode),
                                     MODE_PREFIX));
}

/* A button cell hears the event; a completed activation is its result. */
static rmgui_input_result_t press_button(size_t index, int cell,
                                         const rmgui_input_t *in)
{
    rmgui_input_result_t r =
        rmgui_button_input(&ov.buttons[cell], node_rect(index), in);
    if (in->kind == RMGUI_INPUT_KIND_FOCUS_IN)
        note_focus(index, cell);
    note_result(CELL_NAMES[cell], r);
    return r;
}

/* The modal holds every event: its buttons take all keys but Tab (which the
 * host turns into a traversal the kernel keeps inside the layer), and the
 * scrim swallows the pointer everywhere else. */
static int modal_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;
    if (!in_modal(cell)) {
        /* A page button under the modal still hears that it lost the
         * pointer or the focus, so it does not stay lit behind it. */
        if (is_button(cell) && (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT ||
                                in->kind == RMGUI_INPUT_KIND_POINTER_LEAVE))
            (void)rmgui_button_input(&ov.buttons[cell], node_rect(index), in);
        return 1;
    }
    if (cell == CELL_SCRIM || cell == CELL_DIALOG) {
        report(CELL_NAMES[cell], RMGUI_INPUT_RESULT_NONE, 0);
        return 1;
    }
    if (is_key(in, RMGUI_INPUT_KEY_TAB))
        return 0;
    if (is_key(in, RMGUI_INPUT_KEY_ESCAPE)) {
        close_modal(RMGUI_INPUT_RESULT_CANCEL);
        return 1;
    }
    r = press_button(index, cell, in);
    if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        close_modal(cell == CELL_MODAL_OK ? RMGUI_INPUT_RESULT_ACTIVATE
                                          : RMGUI_INPUT_RESULT_CANCEL);
    return in->kind == RMGUI_INPUT_KIND_KEY || r.consumed;
}

static int event_cell(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;

    if (cell < 0 || cell >= CELL_COUNT)
        return 0;
    if (ov.modal)
        return modal_event(index, cell, in);
    if (ov.popup != NO_POPUP) {
        /* Esc anywhere, or a press outside the popup, dismisses it. */
        if (is_key(in, RMGUI_INPUT_KEY_ESCAPE) ||
            (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS && !in_popup(cell))) {
            close_popup();
            return 1;
        }
        if (in_popup(cell) && in->kind == RMGUI_INPUT_KIND_KEY &&
            !is_key(in, RMGUI_INPUT_KEY_TAB) &&
            !is_key(in, RMGUI_INPUT_KEY_SPACE) &&
            !is_key(in, RMGUI_INPUT_KEY_ENTER))
            return 1;
    }
    switch (cell) {
    case CELL_PLACE_BELOW:
    case CELL_PLACE_ABOVE:
    case CELL_PLACE_AFTER:
    case CELL_PLACE_BEFORE:
    case CELL_MODAL_OPEN:
        r = press_button(index, cell, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
            if (cell == CELL_MODAL_OPEN)
                open_modal();
            else
                open_popup(cell, 0, 0);
        }
        return r.consumed;
    case CELL_POPUP_CLOSE:
        r = press_button(index, cell, in);
        if (r.kind == RMGUI_INPUT_RESULT_ACTIVATE)
            close_popup();
        return r.consumed;
    case CELL_TOOLTIP_ANCHOR: {
        int hovered;
        r = press_button(index, cell, in);
        hovered = (ov.buttons[cell].states & RMGUI_STYLE_STATE_HOVER) != 0;
        if (hovered != ov.tooltip) {
            ov.tooltip = hovered;
            g.structure_dirty = 1;
        }
        return r.consumed;
    }
    case CELL_CANVAS:
    case CELL_CORNER_CANVAS:
        /* A completed click opens the popup where it was released; Enter or
         * Space opens it at the canvas centre. */
        switch (in->kind) {
        case RMGUI_INPUT_KIND_FOCUS_IN:
        case RMGUI_INPUT_KIND_FOCUS_OUT:
            ov.canvas_focused[cell - CELL_CANVAS] = in->kind == RMGUI_INPUT_KIND_FOCUS_IN;
            if (ov.canvas_focused[cell - CELL_CANVAS])
                note_focus(index, cell);
            return 1;
        case RMGUI_INPUT_KIND_KEY:
            if (!is_key(in, RMGUI_INPUT_KEY_ENTER) &&
                !is_key(in, RMGUI_INPUT_KEY_SPACE))
                return 0;
            {
                rmgui_rect_t r = node_rect(index);
                open_popup(cell, r.x + r.w / 2, r.y + r.h / 2);
            }
            return 1;
        case RMGUI_INPUT_KIND_POINTER_PRESS:
            ov.canvas_pressed[cell - CELL_CANVAS] = 1;
            return 1;
        case RMGUI_INPUT_KIND_POINTER_RELEASE:
            if (!ov.canvas_pressed[cell - CELL_CANVAS])
                return 0;
            ov.canvas_pressed[cell - CELL_CANVAS] = 0;
            if (rect_contains(node_rect(index), in->u.pointer.x, in->u.pointer.y))
                open_popup(cell, in->u.pointer.x, in->u.pointer.y);
            return 1;
        default:
            return 0;
        }
    default:
        return 0;
    }
}

/* ------------------------------------------------------------- hotspots */

static int push_cell(const char *kind, int cell)
{
    const rmgui_layout_snapshot_node_t *node;
    if (!ov.built[cell])
        return 0;
    node = rmgui_layout_snapshot_node(&g.kernel, ov.nodes[cell]);
    if (node == NULL || !node->visible)
        return 0;
    return push_hotspot(kind, CELL_NAMES[cell], g.page, node->rect);
}

/* `place:0..5` in placement order (4 = the AT_POINTER canvas, 5 = the
 * CORNER_AT_POINTER canvas). */
static int overlay_hotspots(void)
{
    int place;
    for (place = 0; place < PLACES; ++place) {
        if (push_cell("place", place) != 0)
            return -1;
    }
    if (push_cell("tooltip-anchor", CELL_TOOLTIP_ANCHOR) != 0 ||
        push_cell("modal-open", CELL_MODAL_OPEN) != 0 ||
        push_cell("popup-close", CELL_POPUP_CLOSE) != 0 ||
        push_cell("modal-ok", CELL_MODAL_OK) != 0 ||
        push_cell("modal-cancel", CELL_MODAL_CANCEL) != 0)
        return -1;
    return 0;
}

static void leave_overlay(void)
{
    memset(&ov, 0, sizeof ov);
    ov.popup = NO_POPUP;
}

const page_hooks_t OVERLAY_PAGE = {build_overlay, paint_cell, event_cell,
                                   overlay_hotspots, leave_overlay, NULL, NULL, NULL};
