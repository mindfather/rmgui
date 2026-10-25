/* Dense docking-panel fixtures; geometry and input remain client-local. */
#include "rmgui_showcase_skin_internal.h"
#include "rmgui_showcase_docking_content.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define PANEL_COUNT 4
#define CONTENT_PAD 10
#define SECTION_GAP 14
#define SMALL_PX 13
#define HEADING_PX 21
#define SUBHEAD_PX 16
#define RECEIPT_CAP 192

typedef struct {
    unsigned lines, blocks, items;
    unsigned first_visible, last_visible;
} content_stats_t;

typedef struct {
    rmgui_rect_t viewport;
    uint64_t selected_id, style_generation;
    int scale_percent, skin;
    /* Exact Inspector query: arrange geometry does not advance generation. */
    rmgui_dock_window_t inspected;
    uint8_t loaded_font, inspected_present, valid;
} content_key_t;

typedef struct {
    rmgui_scroll_t scroll;
    content_stats_t stats;
    content_key_t key;
    char receipt[RECEIPT_CAP];
} content_state_t;

typedef struct {
    rmgui_rect_t outer, viewport, clip;
    int width, y, offset_y, draw;
    content_stats_t *stats;
} flow_t;

typedef struct {
    unsigned char depth;
    const char *mark, *name, *meta;
} tree_row_t;

typedef struct {
    const char *time, *severity, *target, *message;
} log_row_t;

static content_state_t content[PANEL_COUNT];
static const char *const FIXTURE_KIND[PANEL_COUNT] = {
    "tree", "document", "transcript", "properties"
};

static const tree_row_t PROJECT_TREE[] = {
    {0, "[-]", "rmgui/", "library"},
    {1, "[-]", "core/", "12 sample files"},
    {2, " C ", "draw_shapes.c", "raster paths"},
    {2, " H ", "font.h", "measurement contract"},
    {2, " C ", "layout_arrange.c", "retained geometry"},
    {1, "[-]", "elements/", "18 sample controls"},
    {2, " C ", "dock.c", "fixed-slot model"},
    {2, " C ", "scroll.c", "viewport state"},
    {2, " C ", "window_frame.c", "chrome geometry"},
    {1, "[-]", "showcase/", "host fixtures"},
    {2, " C ", "rmgui_showcase_page_docking.c", "interaction"},
    {2, " C ", "rmgui_showcase_docking_content.c", "documents"},
    {1, "[-]", "tests/", "native checks"},
    {2, " C ", "dock.c", "model invariants"},
    {1, " # ", "README.md", "public guide"},
    {1, " > ", "Makefile", "explicit targets"},
};

static const log_row_t CONSOLE_ROWS[] = {
    {"14:32:04.011", "INFO", "configure", "sample workspace: cc=clang, standard=c11, scale matrix=100/200/400"},
    {"14:32:04.086", "NOTE", "assets", "fixture font and procedural image inputs discovered"},
    {"14:32:04.129", "BUILD", "core", "compiling layout_arrange.c with strict warnings enabled"},
    {"14:32:04.172", "BUILD", "core", "compiling dock.c and scroll.c"},
    {"14:32:04.244", "BUILD", "showcase", "linking the native showcase fixture"},
    {"14:32:04.311", "TEST", "geometry", "split minima preserve nonnegative child rectangles"},
    {"14:32:04.338", "PASS", "geometry", "24 sample cases completed"},
    {"14:32:04.392", "TEST", "tabs", "active member remains selected after a block move"},
    {"14:32:04.429", "PASS", "tabs", "ordering and membership fixture matched"},
    {"14:32:04.477", "WARN", "viewport", "portrait document is narrower than its preferred reading measure; wrapping expected"},
    {"14:32:04.523", "TEST", "scroll", "wheel moves only the active panel's independent offset"},
    {"14:32:04.557", "PASS", "scroll", "offset clamped at both content boundaries"},
    {"14:32:04.612", "NOTE", "render", "square specimen uses the client rectangle supplied by the dock host"},
    {"14:32:04.668", "PASS", "sample", "fixture transcript reached its final synthetic step"},
};

static int panel_index(uint64_t id)
{
    return id >= 1 && id <= PANEL_COUNT ? (int)id - 1 : -1;
}

static int same_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static content_key_t make_content_key(int index, rmgui_rect_t viewport,
                                      const rmgui_dock_t *dock,
                                      uint64_t selected_id)
{
    content_key_t key;
    memset(&key, 0, sizeof key);
    key.viewport = viewport;
    key.style_generation = g.style_generation;
    key.scale_percent = g.scale_percent;
    key.skin = g.skin;
    key.loaded_font = g.class_font[g.interface_class];
    if (index == 3) {
        key.selected_id = selected_id;
        if (dock != NULL && selected_id != 0 &&
            rmgui_dock_window(dock, selected_id, &key.inspected) == 0)
            key.inspected_present = 1;
    }
    key.valid = 1;
    return key;
}

static int same_inspected_window(const content_key_t *a,
                                 const content_key_t *b)
{
    const rmgui_dock_window_t *wa = &a->inspected;
    const rmgui_dock_window_t *wb = &b->inspected;
    return a->inspected_present == b->inspected_present &&
           (!a->inspected_present ||
            (wa->group == wb->group && wa->index == wb->index &&
             wa->active == wb->active && wa->floating == wb->floating &&
             wa->z == wb->z &&
             wa->aspect_width == wb->aspect_width &&
             wa->aspect_height == wb->aspect_height &&
             same_rect(wa->frame, wb->frame) &&
             same_rect(wa->tab, wb->tab) &&
             same_rect(wa->content, wb->content)));
}

static int same_content_key(const content_key_t *a, const content_key_t *b)
{
    return a->valid && b->valid &&
           same_rect(a->viewport, b->viewport) &&
           a->selected_id == b->selected_id &&
           a->style_generation == b->style_generation &&
           a->scale_percent == b->scale_percent &&
           a->skin == b->skin &&
           a->loaded_font == b->loaded_font &&
           same_inspected_window(a, b);
}

static int clamp_nonnegative(int value)
{
    return value > 0 ? value : 0;
}

static int add_saturated(int a, int b)
{
    int64_t sum = (int64_t)a + b;
    if (sum > INT_MAX)
        return INT_MAX;
    if (sum < INT_MIN)
        return INT_MIN;
    return (int)sum;
}

static const char *format_text(char *out, size_t capacity, const char *format, ...)
{
    int written;
    va_list args;
    if (out == NULL || capacity == 0 || format == NULL)
        return "";
    va_start(args, format);
    written = vsnprintf(out, capacity, format, args);
    va_end(args);
    if (written < 0)
        out[0] = '\0';
    else if ((size_t)written >= capacity)
        out[capacity - 1] = '\0';
    return out;
}

static rmgui_color_t solid(rmgui_color_t color)
{
    color.a = 255;
    return color;
}

static void fill(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip, rmgui_color_t color)
{
    rmgui_rect_t part = rmgui_rect_intersect(rect, clip);
    if (part.w > 0 && part.h > 0)
        showcase_rmgui_draw_fill_rect(target, prepare, part, color);
}

static void chrome_fill(rmgui_target_t *target, int prepare, rmgui_rect_t rect, rmgui_rect_t clip, rmgui_color_t color)
{
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             rect, clip) != 1)
        fill(target, prepare, rect, clip, color);
}

static rmgui_rect_t flow_rect(const flow_t *flow, int x, int y, int w, int h)
{
    rmgui_rect_t rect;
    rect.x = add_saturated(flow->viewport.x, add_saturated(dpx(CONTENT_PAD), x));
    rect.y = add_saturated(flow->viewport.y, add_saturated(y, -flow->offset_y));
    rect.w = clamp_nonnegative(w);
    rect.h = clamp_nonnegative(h);
    return rect;
}

static int line_visible(const flow_t *flow, int y, int height)
{
    int64_t top = (int64_t)flow->viewport.y + y - flow->offset_y;
    int64_t bottom = top + height;
    return bottom > flow->clip.y && top < (int64_t)flow->clip.y + flow->clip.h;
}

static void record_line(flow_t *flow, int y, int height)
{
    int64_t top, bottom, view_bottom;
    unsigned line;
    if (flow->stats == NULL)
        return;
    line = ++flow->stats->lines;
    top = (int64_t)flow->viewport.y + y - flow->offset_y;
    bottom = top + height;
    view_bottom = (int64_t)flow->viewport.y + flow->viewport.h;
    if (bottom <= flow->viewport.y || top >= view_bottom)
        return;
    if (flow->stats->first_visible == 0)
        flow->stats->first_visible = line;
    flow->stats->last_visible = line;
}

static void text_n_at(rmgui_target_t *target, int prepare, const flow_t *flow, int x, int y, int width,
                      const char *text, size_t length, int font_px,
                      rmgui_color_t color)
{
    int height = rmgui_font_line_height(font_px);
    rmgui_rect_t bounds;
    if (!flow->draw || text == NULL || width <= 0 || height <= 0 ||
        !line_visible(flow, y, height))
        return;
    bounds = flow_rect(flow, x, y, width, height);
    showcase_rmgui_paint_text(target, prepare, &g.font, bounds, flow->clip, bounds.x, bounds.y,
                     text, length, font_px, color);
}

static void text_at(rmgui_target_t *target, int prepare, const flow_t *flow, int x, int y, int width,
                    const char *text, int font_px, rmgui_color_t color)
{
    if (text != NULL)
        text_n_at(target, prepare, flow, x, y, width, text, strlen(text), font_px, color);
}

static void flow_space(flow_t *flow, int pixels)
{
    flow->y = add_saturated(flow->y, clamp_nonnegative(pixels));
}

static void flow_line(rmgui_target_t *target, int prepare, flow_t *flow, const char *text, int font_px,
                      rmgui_color_t color)
{
    int height = rmgui_font_line_height(font_px);
    text_at(target, prepare, flow, 0, flow->y, flow->width, text, font_px, color);
    record_line(flow, flow->y, height);
    flow->y = add_saturated(flow->y, height);
}

static int flow_wrap_at(rmgui_target_t *target, int prepare, flow_t *flow, int x, int width, const char *text,
                        int font_px, rmgui_color_t color)
{
    size_t length, offset = 0;
    int line_height;
    if (text == NULL)
        return -1;
    length = strlen(text);
    if (length >= RMGUI_TEXT_MEASURE_CAP)
        return -1;
    line_height = rmgui_font_line_height(font_px);
    if (line_height <= 0)
        return -1;
    width = width > 0 ? width : 1;
    do {
        rmgui_text_line_t line;
        if (rmgui_text_flow_line_prefix(text, length, offset, font_px, width,
                                        rmgui_font_measure_layout,
                                        rmgui_font_measure_prefix, &g.font,
                                        &line) != 0 || line.next <= offset)
            return -1;
        if (line.end > offset)
            text_n_at(target, prepare, flow, x, flow->y, width, text + offset,
                      line.end - offset, font_px, color);
        record_line(flow, flow->y, line_height);
        flow->y = add_saturated(flow->y, line_height);
        offset = line.next;
    } while (offset < length);
    return 0;
}

static int flow_wrap(rmgui_target_t *target, int prepare, flow_t *flow, const char *text, int font_px,
                     rmgui_color_t color)
{
    return flow_wrap_at(target, prepare, flow, 0, flow->width, text, font_px, color);
}

static void flow_rule(rmgui_target_t *target, int prepare, flow_t *flow)
{
    if (flow->draw)
        chrome_fill(target, prepare, flow_rect(flow, 0, flow->y, flow->width, 1), flow->clip,
             g.style.colors.border);
    flow_space(flow, dpx(7));
}

static int flow_section(rmgui_target_t *target, int prepare, flow_t *flow, const char *heading)
{
    if (flow->stats != NULL)
        ++flow->stats->blocks;
    flow_space(flow, dpx(SECTION_GAP));
    if (flow_wrap(target, prepare, flow, heading, dpx(SUBHEAD_PX),
                  g.style.colors.text) != 0)
        return -1;
    flow_rule(target, prepare, flow);
    return 0;
}

static int boxed_paragraph(rmgui_target_t *target, int prepare, flow_t *flow, const char *text)
{
    flow_t measure = *flow;
    int start = flow->y;
    int inset = dpx(8);
    int width = clamp_nonnegative(flow->width - 2 * inset);
    if (flow->stats != NULL)
        ++flow->stats->blocks;
    measure.draw = 0;
    measure.stats = NULL;
    if (flow_wrap_at(target, prepare, &measure, inset, width, text, body_px(),
                     g.style.colors.text) != 0)
        return -1;
    if (flow->draw)
        chrome_fill(target, prepare, flow_rect(flow, 0, start - dpx(4), flow->width,
                       measure.y - start + dpx(8)), flow->clip,
             g.style.colors.background);
    if (flow_wrap_at(target, prepare, flow, inset, width, text, body_px(),
                     g.style.colors.text) != 0)
        return -1;
    flow_space(flow, dpx(4));
    return 0;
}

static int paint_project(rmgui_target_t *target, int prepare, flow_t *flow)
{
    size_t i;
    int row_h = rmgui_font_line_height(body_px()) + dpx(3);
    if (flow_wrap(target, prepare, flow, "workspace / rmgui", dpx(HEADING_PX),
                  g.style.colors.text) != 0 ||
        flow_wrap(target, prepare, flow, "EXAMPLE WORKSPACE  |  C11  |  caller-owned state",
                  dpx(SMALL_PX), g.style.colors.text_muted) != 0)
        return -1;
    flow_space(flow, dpx(8));
    if (boxed_paragraph(target, prepare, flow,
                        "EXAMPLE INVENTORY   46 files   18 controls   4 fixtures") != 0 ||
        flow_section(target, prepare, flow, "SOURCE HIERARCHY") != 0)
        return -1;
    for (i = 0; i < sizeof PROJECT_TREE / sizeof PROJECT_TREE[0]; ++i) {
        const tree_row_t *row = &PROJECT_TREE[i];
        int indent = dpx((int)row->depth * 15);
        int meta_w = dpx(118);
        if (flow->draw && (i & 1u) != 0)
            chrome_fill(target, prepare, flow_rect(flow, 0, flow->y, flow->width, row_h), flow->clip,
                 g.style.colors.background);
        text_at(target, prepare, flow, indent, flow->y, dpx(30), row->mark, body_px(),
                row->depth < 2 ? g.style.colors.accent : g.style.colors.text_muted);
        text_at(target, prepare, flow, indent + dpx(31), flow->y,
                flow->width - indent - dpx(31) - meta_w, row->name, body_px(),
                g.style.colors.text);
        text_at(target, prepare, flow, flow->width - meta_w, flow->y, meta_w, row->meta,
                dpx(SMALL_PX), g.style.colors.text_muted);
        record_line(flow, flow->y, row_h);
        if (flow->stats != NULL)
            ++flow->stats->items;
        flow_space(flow, row_h);
    }
    if (flow_section(target, prepare, flow, "EXAMPLE FILE STATUS") != 0)
        return -1;
    flow_line(target, prepare, flow, "PATH                              KIND       SAMPLE STATUS",
              dpx(SMALL_PX), g.style.colors.text_muted);
    flow_rule(target, prepare, flow);
    flow_line(target, prepare, flow, "rmgui/elements/dock.h             header     modified",
              dpx(SMALL_PX), g.style.colors.text);
    flow_line(target, prepare, flow, "showcase/docking_content.c         source     added",
              dpx(SMALL_PX), g.style.colors.text);
    flow_line(target, prepare, flow, "tests/dock.c                       test       unchanged",
              dpx(SMALL_PX), g.style.colors.text);
    if (flow_section(target, prepare, flow, "METADATA") != 0)
        return -1;
    flow_line(target, prepare, flow, "Language        ISO C11", body_px(), g.style.colors.text);
    flow_line(target, prepare, flow, "Targets         native / web / window hosts", body_px(),
              g.style.colors.text);
    flow_line(target, prepare, flow, "Allocation      fixed-capacity models", body_px(),
              g.style.colors.text);
    flow_line(target, prepare, flow, "Ownership       explicit and caller-held", body_px(),
              g.style.colors.text);
    return 0;
}

static int code_block(rmgui_target_t *target, int prepare, flow_t *flow)
{
    static const char *const lines[] = {
        "01  rmgui_rect_t client = arranged.content;",
        "02  rmgui_rect_t fitted;",
        "03  if (rmgui_dock_content_fit(&dock, id, client, &fitted) != 0)",
        "04      return refuse_without_mutation();",
        "05  paint_document(fitted, rmgui_rect_intersect(fitted, clip));",
    };
    size_t i;
    int line_h = rmgui_font_line_height(dpx(SMALL_PX));
    int start = flow->y;
    if (flow->stats != NULL)
        ++flow->stats->blocks;
    if (flow->draw)
        chrome_fill(target, prepare, flow_rect(flow, 0, start, flow->width,
                       (int)(sizeof lines / sizeof lines[0]) * line_h + dpx(12)),
             flow->clip, g.style.colors.background);
    flow_space(flow, dpx(6));
    for (i = 0; i < sizeof lines / sizeof lines[0]; ++i)
        flow_line(target, prepare, flow, lines[i], dpx(SMALL_PX),
                  i == 2 ? g.style.colors.accent : g.style.colors.text);
    flow_space(flow, dpx(6));
    return 0;
}

static int paint_editor(rmgui_target_t *target, int prepare, flow_t *flow)
{
    static const char intro[] =
        "A dock allocates space; the document decides how to use it. The client "
        "rectangle is the only reading measure that matters, so paragraphs reflow "
        "when a split moves and retain their scroll position when another tab is active.";
    static const char semantics[] =
        "Aspect locks apply to the content viewport rather than the surrounding tab "
        "strip or floating frame. Unused allocation remains host chrome. Text is never "
        "stretched to satisfy a ratio.";
    static const char closing[] =
        "The useful invariant is local: painting intersects the supplied viewport with "
        "the damage clip, while input reaches only this panel's scroll model. Moving a "
        "tab therefore changes membership without changing document state.";
    if (flow_wrap(target, prepare, flow, "Retained UI Layout Notes", dpx(HEADING_PX),
                  g.style.colors.text) != 0 ||
        flow_wrap(target, prepare, flow, "Design memo 07  /  content viewport semantics",
                  dpx(SMALL_PX), g.style.colors.text_muted) != 0)
        return -1;
    flow_space(flow, dpx(10));
    if (flow_wrap(target, prepare, flow, intro, body_px(), g.style.colors.text) != 0 ||
        flow_section(target, prepare, flow, "1. A stable contract") != 0 ||
        boxed_paragraph(target, prepare, flow, semantics) != 0 ||
        flow_section(target, prepare, flow, "2. Layout sequence") != 0)
        return -1;
    if (flow->stats != NULL)
        flow->stats->items += 4;
    if (flow_wrap_at(target, prepare, flow, dpx(18), flow->width - dpx(18),
                     "1. Arrange the split tree and tab strips.", body_px(),
                     g.style.colors.text) != 0 ||
        flow_wrap_at(target, prepare, flow, dpx(18), flow->width - dpx(18),
                     "2. Fit each active content viewport using its own optional ratio.",
                     body_px(), g.style.colors.text) != 0 ||
        flow_wrap_at(target, prepare, flow, dpx(18), flow->width - dpx(18),
                     "3. Paint only the viewport intersected with the current clip.",
                     body_px(), g.style.colors.text) != 0 ||
        flow_wrap_at(target, prepare, flow, dpx(18), flow->width - dpx(18),
                     "4. Route wheel and scrollbar input back to that panel.",
                     body_px(), g.style.colors.text) != 0)
        return -1;
    if (flow_section(target, prepare, flow, "3. Reference sketch") != 0)
        return -1;
    if (code_block(target, prepare, flow) != 0)
        return -1;
    flow_space(flow, dpx(4));
    flow_line(target, prepare, flow, "allocated group", dpx(SMALL_PX), g.style.colors.text_muted);
    flow_line(target, prepare, flow, "+------------------------------------------+",
              dpx(SMALL_PX), g.style.colors.accent);
    flow_line(target, prepare, flow, "| tab strip                                |",
              dpx(SMALL_PX), g.style.colors.accent);
    flow_line(target, prepare, flow, "|      +----------------------------+      |",
              dpx(SMALL_PX), g.style.colors.accent);
    flow_line(target, prepare, flow, "|      | fitted content viewport    |      |",
              dpx(SMALL_PX), g.style.colors.accent);
    flow_line(target, prepare, flow, "|      +----------------------------+      |",
              dpx(SMALL_PX), g.style.colors.accent);
    flow_line(target, prepare, flow, "+------------------------------------------+",
              dpx(SMALL_PX), g.style.colors.accent);
    if (flow_section(target, prepare, flow, "4. Behavior matrix") != 0)
        return -1;
    flow_line(target, prepare, flow, "ACTION              MEMBERSHIP   SCROLL   RATIO",
              dpx(SMALL_PX), g.style.colors.text_muted);
    flow_rule(target, prepare, flow);
    flow_line(target, prepare, flow, "activate tab         same         kept     own lock",
              dpx(SMALL_PX), g.style.colors.text);
    flow_line(target, prepare, flow, "move active tab      changes      kept     kept",
              dpx(SMALL_PX), g.style.colors.text);
    flow_line(target, prepare, flow, "move whole block     changes      kept     mixed",
              dpx(SMALL_PX), g.style.colors.text);
    flow_line(target, prepare, flow, "float and redock     changes      kept     kept",
              dpx(SMALL_PX), g.style.colors.text);
    if (flow_section(target, prepare, flow, "5. Closing note") != 0)
        return -1;
    if (flow_wrap(target, prepare, flow, closing, body_px(), g.style.colors.text) != 0)
        return -1;
    return 0;
}

static rmgui_color_t severity_color(const char *severity)
{
    if (strcmp(severity, "PASS") == 0)
        return g.style.colors.accent;
    if (strcmp(severity, "WARN") == 0)
        return g.style.colors.focus;
    if (strcmp(severity, "TEST") == 0)
        return g.style.colors.border_strong;
    return g.style.colors.text_muted;
}

static int console_row(rmgui_target_t *target, int prepare, flow_t *flow, const log_row_t *row, size_t index)
{
    int start = flow->y;
    int small = dpx(SMALL_PX);
    int wide = flow->width >= dpx(500);
    flow_t measure = *flow;
    char prefix[96];
    int message_x = wide ? dpx(244) : dpx(16);
    int message_w = flow->width - message_x;
    measure.draw = 0;
    measure.stats = NULL;
    if (flow->stats != NULL)
        ++flow->stats->items;
    if (wide) {
        if (flow_wrap_at(target, prepare, &measure, message_x, message_w, row->message, small,
                         g.style.colors.text) != 0)
            return -1;
    } else {
        measure.y = add_saturated(measure.y, rmgui_font_line_height(small));
        if (flow_wrap_at(target, prepare, &measure, message_x, message_w, row->message, small,
                         g.style.colors.text) != 0)
            return -1;
    }
    if (flow->draw && (index & 1u) != 0)
        chrome_fill(target, prepare, flow_rect(flow, 0, start, flow->width, measure.y - start),
             flow->clip, g.style.colors.background);
    if (wide) {
        text_at(target, prepare, flow, 0, start, dpx(92), row->time, small,
                g.style.colors.text_muted);
        text_at(target, prepare, flow, dpx(96), start, dpx(54), row->severity, small,
                severity_color(row->severity));
        text_at(target, prepare, flow, dpx(154), start, dpx(86), row->target, small,
                g.style.colors.text_muted);
    } else {
        format_text(prefix, sizeof prefix, "%s  %-5s  %s", row->time,
                    row->severity, row->target);
        text_at(target, prepare, flow, 0, start, flow->width, prefix, small,
                severity_color(row->severity));
        record_line(flow, flow->y, rmgui_font_line_height(small));
        flow_space(flow, rmgui_font_line_height(small));
    }
    if (flow_wrap_at(target, prepare, flow, message_x, message_w, row->message, small,
                     g.style.colors.text) != 0)
        return -1;
    flow_space(flow, dpx(3));
    return 0;
}

static int paint_console(rmgui_target_t *target, int prepare, flow_t *flow)
{
    size_t i;
    if (flow_wrap(target, prepare, flow, "SAMPLE TRANSCRIPT  /  STATIC FIXTURE",
                  dpx(HEADING_PX), g.style.colors.text) != 0 ||
        flow_wrap(target, prepare, flow,
                  "Illustrative compiler/test output; not live verification",
                  dpx(SMALL_PX), g.style.colors.accent) != 0)
        return -1;
    flow_space(flow, dpx(10));
    flow_line(target, prepare, flow, "TIME          LEVEL  TARGET        MESSAGE",
              dpx(SMALL_PX), g.style.colors.text_muted);
    flow_rule(target, prepare, flow);
    for (i = 0; i < sizeof CONSOLE_ROWS / sizeof CONSOLE_ROWS[0]; ++i)
        if (console_row(target, prepare, flow, &CONSOLE_ROWS[i], i) != 0)
            return -1;
    if (flow_section(target, prepare, flow, "FIXTURE SUMMARY") != 0)
        return -1;
    flow_line(target, prepare, flow, "sample steps     14", body_px(), g.style.colors.text);
    flow_line(target, prepare, flow, "sample warnings   1 (expected narrow viewport)", body_px(),
              g.style.colors.text);
    flow_line(target, prepare, flow, "proven live runs  0 (this panel makes no such claim)", body_px(),
              g.style.colors.text);
    return 0;
}

static int property_row(rmgui_target_t *target, int prepare, flow_t *flow, const char *name, const char *value,
                        size_t row)
{
    int line_h = rmgui_font_line_height(body_px());
    int pad = dpx(5);
    int narrow = flow->width < dpx(300);
    int start = flow->y;
    if (name == NULL || value == NULL || line_h <= 0)
        return -1;
    if (narrow) {
        flow_t measure = *flow;
        int value_w = clamp_nonnegative(flow->width - 2 * pad);
        measure.draw = 0;
        measure.stats = NULL;
        measure.y = add_saturated(measure.y, line_h);
        if (flow_wrap_at(target, prepare, &measure, pad, value_w, value, body_px(),
                         g.style.colors.text) != 0)
            return -1;
        flow_space(&measure, dpx(4));
        if (flow->draw && (row & 1u) != 0)
            chrome_fill(target, prepare, flow_rect(flow, 0, start, flow->width, measure.y - start),
                 flow->clip, g.style.colors.background);
        text_at(target, prepare, flow, pad, flow->y, flow->width - 2 * pad, name, body_px(),
                g.style.colors.text_muted);
        record_line(flow, flow->y, line_h);
        flow_space(flow, line_h);
        if (flow_wrap_at(target, prepare, flow, pad, value_w, value, body_px(),
                         g.style.colors.text) != 0)
            return -1;
        flow_space(flow, dpx(4));
    } else {
        flow_t measure = *flow;
        int name_w = flow->width / 2;
        int value_w = flow->width - name_w;
        measure.draw = 0;
        measure.stats = NULL;
        if (flow_wrap_at(target, prepare, &measure, name_w, value_w, value, body_px(),
                         g.style.colors.text) != 0)
            return -1;
        flow_space(&measure, dpx(4));
        if (flow->draw && (row & 1u) != 0)
            chrome_fill(target, prepare, flow_rect(flow, 0, flow->y, flow->width,
                           measure.y - flow->y),
                 flow->clip, g.style.colors.background);
        text_at(target, prepare, flow, pad, flow->y, name_w - pad, name, body_px(),
                g.style.colors.text_muted);
        if (flow_wrap_at(target, prepare, flow, name_w, value_w, value, body_px(),
                         g.style.colors.text) != 0)
            return -1;
        flow_space(flow, dpx(4));
    }
    if (flow->stats != NULL)
        ++flow->stats->items;
    return 0;
}

static void square_specimen(rmgui_target_t *target, int prepare, flow_t *flow)
{
    int size = flow->width < dpx(190) ? flow->width : dpx(190);
    int start = flow->y;
    int inset, cell, x, y;
    if (size < 1)
        return;
    if (flow->stats != NULL)
        ++flow->stats->blocks;
    if (flow->draw) {
        rmgui_rect_t square = flow_rect(flow, (flow->width - size) / 2, start,
                                        size, size);
        fill(target, prepare, square, flow->clip, g.style.colors.background);
        inset = size / 8;
        for (y = 0; y < 4; ++y) {
            for (x = 0; x < 4; ++x) {
                cell = (size - 2 * inset) / 4;
                if (((x + y) & 1) != 0)
                    fill(target, prepare, (rmgui_rect_t){square.x + inset + x * cell,
                                        square.y + inset + y * cell,
                                        cell, cell},
                         flow->clip, g.style.colors.raised);
            }
        }
        fill(target, prepare, (rmgui_rect_t){square.x + size / 2, square.y + inset,
                            1, size - 2 * inset}, flow->clip,
             g.style.colors.accent);
        fill(target, prepare, (rmgui_rect_t){square.x + inset, square.y + size / 2,
                            size - 2 * inset, 1}, flow->clip,
             g.style.colors.accent);
        fill(target, prepare, (rmgui_rect_t){square.x, square.y, size, 1}, flow->clip,
             g.style.colors.border_strong);
        fill(target, prepare, (rmgui_rect_t){square.x, square.y + size - 1, size, 1},
             flow->clip, g.style.colors.border_strong);
        fill(target, prepare, (rmgui_rect_t){square.x, square.y, 1, size}, flow->clip,
             g.style.colors.border_strong);
        fill(target, prepare, (rmgui_rect_t){square.x + size - 1, square.y, 1, size},
             flow->clip, g.style.colors.border_strong);
    }
    flow_space(flow, size + dpx(6));
}

static int paint_inspector(rmgui_target_t *target, int prepare, flow_t *flow, const rmgui_dock_t *dock,
                           uint64_t selected_id)
{
    rmgui_dock_window_t window;
    char value[96];
    int present = dock != NULL && selected_id != 0 &&
                  rmgui_dock_window(dock, selected_id, &window) == 0;
    size_t row = 0;
    if (!present)
        memset(&window, 0, sizeof window);
    if (flow_wrap(target, prepare, flow, "Selection & Geometry", dpx(HEADING_PX),
                  g.style.colors.text) != 0 ||
        flow_wrap(target, prepare, flow, "Live model values for the current docking selection",
                  dpx(SMALL_PX), g.style.colors.text_muted) != 0 ||
        flow_section(target, prepare, flow, "CONTENT VIEWPORT") != 0 ||
        property_row(target, prepare, flow, "selected id",
                     format_text(value, sizeof value, "#%" PRIu64, selected_id),
                     row++) != 0 ||
        property_row(target, prepare, flow, "visible",
                     present ? "present in dock" : "not present", row++) != 0 ||
        property_row(target, prepare, flow, "viewport origin",
                     format_text(value, sizeof value, "%d, %d", flow->outer.x,
                                 flow->outer.y), row++) != 0 ||
        property_row(target, prepare, flow, "viewport size",
                     format_text(value, sizeof value, "%d x %d", flow->outer.w,
                                 flow->outer.h), row++) != 0 ||
        flow_section(target, prepare, flow, "MEMBERSHIP") != 0 ||
        property_row(target, prepare, flow, "group / index",
                     present ? format_text(value, sizeof value, "%u / %u",
                                           (unsigned)window.group,
                                           (unsigned)window.index)
                             : "-- / --",
                     row++) != 0 ||
        property_row(target, prepare, flow, "active / floating",
                     present ? format_text(value, sizeof value, "%s / %s",
                                           window.active ? "yes" : "no",
                                           window.floating ? "yes" : "no")
                             : "-- / --",
                     row++) != 0 ||
        property_row(target, prepare, flow, "stack z",
                     present ? format_text(value, sizeof value, "%" PRIu32,
                                           window.z)
                             : "--",
                     row++) != 0 ||
        property_row(target, prepare, flow, "tab rect",
                     present ? format_text(value, sizeof value,
                                           "%d,%d  %dx%d", window.tab.x,
                                           window.tab.y, window.tab.w,
                                           window.tab.h)
                             : "--",
                     row++) != 0 ||
        property_row(target, prepare, flow, "model content",
                     present ? format_text(value, sizeof value,
                                           "%d,%d  %dx%d", window.content.x,
                                           window.content.y, window.content.w,
                                           window.content.h)
                             : "--",
                     row++) != 0 ||
        property_row(target, prepare, flow, "floating frame",
                     present && window.floating
                         ? format_text(value, sizeof value, "%d,%d  %dx%d",
                                       window.frame.x, window.frame.y,
                                       window.frame.w, window.frame.h)
                         : "--",
                     row++) != 0 ||
        flow_section(target, prepare, flow, "ASPECT POLICY") != 0 ||
        property_row(target, prepare, flow, "content lock",
                     !present
                         ? "--"
                         : window.aspect_width != 0
                               ? format_text(value, sizeof value,
                                             "%" PRIu32 ":%" PRIu32,
                                             window.aspect_width,
                                             window.aspect_height)
                               : "unlocked",
                     row++) != 0 ||
        property_row(target, prepare, flow, "fit behavior",
                     !present ? "--"
                              : window.aspect_width != 0
                                    ? "contained, never stretched"
                                    : "fills allocation",
                     row++) != 0 ||
        flow_section(target, prepare, flow, "SQUARE SPECIMEN") != 0 ||
        flow_wrap(target, prepare, flow,
                  "A square property specimen painted inside the viewport supplied by "
                  "the host. The painter does not fit or reshape its own client area.",
                  body_px(), g.style.colors.text) != 0)
        return -1;
    flow_space(flow, dpx(8));
    square_specimen(target, prepare, flow);
    if (property_row(target, prepare, flow, "sample bounds",
                     format_text(value, sizeof value, "%d x %d",
                                 flow->width < dpx(190) ? flow->width : dpx(190),
                                 flow->width < dpx(190) ? flow->width : dpx(190)),
                     row++) != 0 ||
        property_row(target, prepare, flow, "grid", "4 x 4", row++) != 0 ||
        property_row(target, prepare, flow, "crosshair", "centered", row++) != 0)
        return -1;
    return 0;
}

static int render_panel(rmgui_target_t *target, int prepare, int index, flow_t *flow, const rmgui_dock_t *dock,
                        uint64_t selected_id)
{
    switch (index) {
    case 0:
        return paint_project(target, prepare, flow);
    case 1:
        return paint_editor(target, prepare, flow);
    case 2:
        return paint_console(target, prepare, flow);
    case 3:
        return paint_inspector(target, prepare, flow, dock, selected_id);
    default:
        return -1;
    }
}

static int measure_panel(rmgui_target_t *target, int prepare, int index, int width, rmgui_rect_t viewport,
                         const rmgui_dock_t *dock, uint64_t selected_id,
                         int *height)
{
    flow_t flow;
    if (height == NULL)
        return -1;
    memset(&flow, 0, sizeof flow);
    flow.outer = viewport;
    flow.viewport = viewport;
    flow.width = clamp_nonnegative(width - 2 * dpx(CONTENT_PAD));
    flow.y = dpx(CONTENT_PAD);
    if (render_panel(target, prepare, index, &flow, dock, selected_id) != 0)
        return -1;
    *height = add_saturated(flow.y, dpx(CONTENT_PAD));
    return 0;
}

static int layout_panel(rmgui_target_t *target, int prepare, int index, rmgui_rect_t viewport,
                        const rmgui_dock_t *dock, uint64_t selected_id,
                        int *changed)
{
    content_state_t *state = &content[index];
    content_key_t key = make_content_key(index, viewport, dock, selected_id);
    rmgui_scroll_t next;
    int height, width;
    if (changed != NULL)
        *changed = 0;
    if (same_content_key(&state->key, &key))
        return 0;
    next = state->scroll;
    next.axes = RMGUI_SCROLL_AXES_Y;
    next.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    next.scale_percent = g.scale_percent;
    next.style = showcase_scroll_style(NULL);
    if (viewport.w <= 0 || viewport.h <= 0) {
        rmgui_rect_t empty = {viewport.x, viewport.y, 0, 0};
        rmgui_scroll_layout(&next, 0, 0, empty);
    } else {
        if (measure_panel(target, prepare, index, viewport.w, viewport, dock, selected_id,
                          &height) != 0)
            return -1;
        rmgui_scroll_layout(&next, viewport.w, height, viewport);
        width = next.viewport_w;
        if (width != viewport.w) {
            if (measure_panel(target, prepare, index, width, viewport, dock, selected_id,
                              &height) != 0)
                return -1;
            rmgui_scroll_layout(&next, viewport.w, height, viewport);
        }
    }
    state->scroll = next;
    state->key = key;
    if (changed != NULL)
        *changed = 1;
    return 0;
}

static void begin_flow(flow_t *flow, rmgui_rect_t outer, rmgui_rect_t clip,
                       content_state_t *state, int draw)
{
    memset(flow, 0, sizeof *flow);
    flow->outer = outer;
    flow->viewport = outer;
    flow->viewport.w = state->scroll.viewport_w;
    flow->viewport.h = state->scroll.viewport_h;
    flow->clip = draw ? rmgui_rect_intersect(flow->viewport, clip)
                      : flow->viewport;
    flow->width =
        clamp_nonnegative(state->scroll.viewport_w - 2 * dpx(CONTENT_PAD));
    flow->y = dpx(CONTENT_PAD);
    flow->offset_y = state->scroll.offset_y;
    flow->draw = draw;
    flow->stats = &state->stats;
}

static void update_receipt(int index, int layout_ok)
{
    content_state_t *state = &content[index];
    char visible[32];
    int maximum;
    if (!layout_ok) {
        format_text(state->receipt, sizeof state->receipt,
                    "fixture=%s layout=error", FIXTURE_KIND[index]);
        return;
    }
    if (state->stats.first_visible != 0)
        format_text(visible, sizeof visible, "%u-%u",
                    state->stats.first_visible, state->stats.last_visible);
    else
        format_text(visible, sizeof visible, "none");
    maximum = rmgui_scroll_max_offset(&state->scroll, RMGUI_SCROLL_AXES_Y);
    format_text(state->receipt, sizeof state->receipt,
                "fixture=%s view=%dx%d extent=%dx%d scroll_y=%d/%d "
                "lines=%u visible=%s blocks=%u items=%u",
                FIXTURE_KIND[index], state->scroll.viewport_w,
                state->scroll.viewport_h, state->scroll.content_w,
                state->scroll.content_h, state->scroll.offset_y, maximum,
                state->stats.lines, visible, state->stats.blocks,
                state->stats.items);
}

static void summarize_panel(rmgui_target_t *target, int prepare, int index, rmgui_rect_t viewport,
                            const rmgui_dock_t *dock, uint64_t selected_id)
{
    content_state_t *state = &content[index];
    flow_t flow;
    memset(&state->stats, 0, sizeof state->stats);
    begin_flow(&flow, viewport, viewport, state, 0);
    if (render_panel(target, prepare, index, &flow, dock, selected_id) != 0) {
        update_receipt(index, 0);
        return;
    }
    update_receipt(index, 1);
}

void docking_content_reset(void)
{
    int i;
    memset(content, 0, sizeof content);
    for (i = 0; i < PANEL_COUNT; ++i) {
        content[i].scroll.axes = RMGUI_SCROLL_AXES_Y;
        content[i].scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
        content[i].scroll.scale_percent = 100;
    }
}

void docking_content_paint(rmgui_target_t *target, int prepare, uint64_t panel_id, rmgui_rect_t viewport,
                           rmgui_rect_t clip, const rmgui_dock_t *dock,
                           uint64_t selected_id)
{
    int index = panel_index(panel_id);
    content_state_t *state;
    flow_t flow;
    int changed, draws;
    if (index < 0)
        return;
    state = &content[index];
    if (layout_panel(target, prepare, index, viewport, dock, selected_id, &changed) != 0) {
        update_receipt(index, 0);
        return;
    }
    if (viewport.w <= 0 || viewport.h <= 0) {
        memset(&state->stats, 0, sizeof state->stats);
        update_receipt(index, 1);
        return;
    }
    clip = rmgui_rect_intersect(viewport, clip);
    draws = clip.w > 0 && clip.h > 0;
    if (!draws) {
        if (changed)
            summarize_panel(target, prepare, index, viewport, dock, selected_id);
        return;
    }
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_WINDOW,
                             g.skin == SK_RETRO ? RMGUI_SKIN_TARGET_PANEL : RMGUI_SKIN_TARGET_WINDOW,
                             g.skin == SK_RETRO ? RMGUI_SKIN_PART_FACE : RMGUI_SKIN_PART_BODY,
                             RMGUI_STYLE_STATE_NORMAL,
                             viewport, clip) != 1)
        fill(target, prepare, viewport, clip, solid(g.style.colors.background));
    memset(&state->stats, 0, sizeof state->stats);
    begin_flow(&flow, viewport, clip, state, 1);
    if (render_panel(target, prepare, index, &flow, dock, selected_id) != 0) {
        update_receipt(index, 0);
        return;
    }
    update_receipt(index, 1);
    paint_scroll_default(target, prepare, &state->scroll, clip, &g.style);
}

rmgui_input_result_t docking_content_input(uint64_t panel_id,
                                           rmgui_rect_t viewport,
                                           const rmgui_dock_t *dock,
                                           uint64_t selected_id,
                                           const rmgui_input_t *input)
{
    rmgui_target_t cpu_target = rmgui_target_cpu(&g.fb);
    rmgui_target_t *target = &cpu_target;
    int prepare = 0;

    rmgui_input_result_t none = {0};
    rmgui_input_result_t result;
    int index = panel_index(panel_id);
    int changed;
    if (index < 0 || input == NULL)
        return none;
    if (layout_panel(target, prepare, index, viewport, dock, selected_id, &changed) != 0) {
        update_receipt(index, 0);
        return none;
    }
    if (viewport.w <= 0 || viewport.h <= 0) {
        memset(&content[index].stats, 0, sizeof content[index].stats);
        update_receipt(index, 1);
        return none;
    }
    result = rmgui_scroll_input(&content[index].scroll, input);
    if (changed || result.kind == RMGUI_INPUT_RESULT_CHANGE)
        summarize_panel(target, prepare, index, viewport, dock, selected_id);
    return result;
}

const char *docking_content_line(uint64_t panel_id)
{
    int index = panel_index(panel_id);
    return index >= 0 ? content[index].receipt : "";
}
