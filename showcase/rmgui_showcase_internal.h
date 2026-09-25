/*
 * rmgui_showcase_internal.h — the showcase host's private seam: the page
 * vocabulary (sizes, roles, table rows), the one state record `g`, and the
 * functions one unit of the host calls in another. Only the host's own
 * units include it; rmgui_showcase.h is the surface the platform hosts use.
 *
 * Units (showcase/):
 *   rmgui_showcase.c            page table, state, tree utilities, lifecycle
 *   rmgui_showcase_vars.c       style variables, edits, typed value entry
 *   rmgui_showcase_pages.c      the class pages' retained tree
 *   rmgui_showcase_inspector.c  the inspector column and its paging
 *   rmgui_showcase_kernel.c     the kernel-vocabulary page
 *   rmgui_showcase_specimens.c  specimen states, samples and published geometry
 *   rmgui_showcase_paint.c      painting the arranged tree
 *   rmgui_showcase_input.c      pointer and keyboard dispatch
 *   rmgui_showcase_receipts.c   receipt lines, exposure table, export
 */
#ifndef RMGUI_SHOWCASE_INTERNAL_H
#define RMGUI_SHOWCASE_INTERNAL_H

#include "rmgui_showcase.h"

#include <rmgui/draw.h>
#include <rmgui/style_schema.h>
#include <rmgui/rmgui.h>
#include <rmgui/font.h>

#define SHEET_DEFAULT_W 1180
#define SHEET_DEFAULT_H 760
#define SHEET_MIN_W 720
#define SHEET_MIN_H 520
#define SHEET_MAX_W 3840
#define SHEET_MAX_H 2160

/* The sheet resolves at one font size and one scale: the scale path is
 * native.scale-invariance's subject, not this surface's. */
#define SHEET_FONT_PX 16
#define SHEET_SCALE 100

#define MARGIN 8
#define TAB_W 126
#define TAB_H 28
#define TOGGLE_W 168
#define TOGGLE_H 28
#define ROW_GAP 6
#define EMIT_LINES 3
#define KERNEL_CELL_H 36
#define KERNEL_PAD 4
/*
 * The kernel page's own faces are painted with fixed pads rather than with a
 * class record (they demonstrate LAYOUT, not a style template), so the pads
 * live here and are used TWICE: the node declares them plus the face's
 * stroke, and the painter is handed the same numbers. One constant is what
 * keeps the measured content box and the painted one the same box.
 */
#define DEMO_BUTTON_PAD_X 8
#define DEMO_BUTTON_PAD_Y 5
#define DEMO_CHILD_PAD_X 4
#define DEMO_CHILD_PAD_Y 1

/* The inspector column. Only the controls are fixed-width: the label is
 * intrinsic and the column is as wide as its widest row, never a
 * hand-tuned constant. */
#define GROUP_TAB_W 120
#define GROUP_TAB_H 26
#define VAR_ROW_H 24
#define VAR_CHANNEL_W 48
#define VAR_METRIC_W 176
/* Narrowest a track may shrink to and still be draggable. */
#define VAR_TRACK_MIN_W 24
#define VAR_STEP_W 22
#define VAR_VALUE_W 104
#define VAR_CYCLE_W 96
#define VAR_GAP 4
#define PAGE_STEP_W 26
#define ACTION_W 132
#define ACTION_H 26
#define STATUS_H 40
/* Prose in the inspector column wraps at this width instead of widening the
 * column to fit one long line. */
#define INSPECTOR_TEXT_W 320
/* The field-page line, spelled once: the inspector prints it with the range
 * it is showing, and the row budget measures it with the widest numbers the
 * group could ever put in it (inspector_rows_that_fit). */
#define PAGING_PROSE_FMT                                                      \
    "fields %zu-%zu of %zu, page %d/%d — drag, step or type a value; "        \
    "* = nothing here reads it"

#define MAX_TEXT_SLOTS 96
#define SPECIMEN_TEXT_CAP 64
/* The live text field's buffer, and one inspector value being typed. */
#define FIELD_TEXT_CAP 64
#define VALUE_TEXT_CAP 48
/* Frames between caret phases: the caret is the one thing on the page that is
 * a function of the frame counter, and the counter is part of the input
 * history the parity comparison replays. */
#define CARET_HALF_PERIOD 30
#define SLIDER_MAX 10
#define DROPDOWN_OPTIONS 4
#define LIST_ROWS 3
#define PANEL_TABS 3
#define RADIO_OPTIONS 2
#define WRAP_BUTTON_MAX_W 96
/* Common flex basis of the 1:2:1 row's three children. */
#define FLEX_BASIS_W 48
#define FRAME_CELL_H 148
#define IMAGE_W 64
#define IMAGE_H 48

/* Group 0 is the shared tokens (four schema sections); groups 1.. are the
 * templates of the classes this page hosts. Paging the schema this way is
 * what keeps the arranged tree under RMGUI_LAYOUT_MAX_NODES. */
#define GROUP_SHARED 0

typedef enum {
    ROLE_NONE = 0,
    ROLE_PAGE_STRIP,  /* the tab strip the shelf is drawn under */
    ROLE_PAGE_TAB,
    ROLE_SPECIMEN,
    ROLE_TOGGLE,
    ROLE_STATE_LABEL, /* the live element's current state SET, host-painted */
    ROLE_EMIT,        /* the values the live elements emitted */
    ROLE_TEXT,
    ROLE_PANEL,       /* the panel the tab strip selects */
    ROLE_TAB_STRIP,   /* the three-tab strip, ditto */
    ROLE_GROUP_STRIP,
    ROLE_SHEET,       /* the live-element column, for the layout receipt */
    ROLE_INSPECTOR,
    ROLE_DEMO_BUTTON, /* a kernel-page layout child, painted as a button */
    ROLE_DEMO_BOX,    /* ... or as a list row */
    ROLE_SCROLLBAR,
    ROLE_GROUP_TAB,   /* inspector group selector */
    ROLE_FIELD_STEP,  /* previous/next field page */
    ROLE_VAR_TRACK,   /* draggable channel of one schema field */
    ROLE_VAR_STEP,    /* single-unit -/+ on a metric */
    ROLE_VAR_CYCLE,   /* next declared name of a text style */
    ROLE_VAR_VALUE,   /* the live value: a readout at rest, a field focused */
    ROLE_RESET,
    ROLE_EXPORT,
    ROLE_STATUS       /* generation, edit count, export verdict, diagnostic */
} role_kind_t;

typedef struct {
    role_kind_t role;
    int page;      /* ROLE_PAGE_TAB: page; ROLE_GROUP_TAB: group */
    int specimen;  /* ROLE_SPECIMEN: index into g.specimens */
    int slot;      /* ROLE_TEXT: text slot; ROLE_SCROLLBAR: scroll handle */
    int dim;       /* ROLE_TEXT: paint in the dim palette colour */
    int variable;  /* ROLE_VAR_*: index into g.variables */
    int channel;   /* ROLE_VAR_TRACK: rgba channel; VAR_STEP/FIELD_STEP: +-1 */
} node_role_t;

typedef struct {
    rmgui_style_class_t class_id;
    const char *name;
    /* The authored kind name a bundle would use, "" when the class has no
     * public lowering. Informational, like rmgui_exposure_t. */
    const char *authored;
    rmgui_exposure_t exposure;
    int library_painter;
    const char *owner;
} class_row_t;

/*
 * The page table. A page hosts one primary
 * class — the live element — plus the classes inherent to it: a dropdown
 * option and a list row are the same class, so LIST_ROW is on the DROPDOWN
 * page rather than on a page of its own. The gate extracts this mapping from
 * the receipt and requires every rmgui_style_class_t on exactly one page, so a
 * class added without a page is red by construction.
 */
typedef struct {
    const char *name;
    unsigned char class_count;
    rmgui_style_class_t classes[2];
    unsigned char kernel;
} page_row_t;

/* One row per rmgui_layout_node_kind_t: the exposure receipt's authority. */
typedef struct {
    rmgui_layout_node_kind_t kind;
    const char *name;
    const char *authored;
    rmgui_exposure_t exposure;
} kind_row_t;

/*
 * The kernel page. Each row is a layout the
 * kernel ARRANGES with real content in it, and each publishes the rects it
 * produced: flex distribution, justification, cross-axis alignment, row wrap
 * and image fit are read back from geometry, never from the declaration that
 * asked for them. Every rmgui_layout_node_kind_t is the cell kind of at least one row,
 * which the gate checks against the header's enum.
 */
typedef enum {
    DEMO_FIXED_LEAF,
    DEMO_COLUMN,
    DEMO_FLEX,
    DEMO_JUSTIFY,
    DEMO_ALIGN,
    DEMO_WRAP,
    DEMO_GRID,
    DEMO_SCROLL,
    DEMO_LAYER,
    DEMO_PARAGRAPH,
    DEMO_IMAGE_CONTAIN,
    DEMO_IMAGE_INTEGER,
    DEMO_MAX_WIDTH,
    DEMO_SELECTABLE,
    DEMO_SPACER,
    DEMO_GRAPHIC
} demo_id_t;

typedef struct {
    demo_id_t id;
    const char *name;
    rmgui_layout_node_kind_t kind;
    int height; /* 0: intrinsic, which is what a wrapped row needs */
    /* What the cell's caption PAINTS: one line beside a narrow column, so
     * sixteen demonstrations still fit the sheet. */
    const char *caption;
    /* The full sentence, published on the specimen's receipt line: the page
     * carries the explanation without spending the sheet's height on it. */
    const char *label;
} kernel_demo_t;
#define MAX_KERNEL_PROBES 96
#define PROBE_NAME_CAP 24

/* What a specimen IS, which decides its state set, its painter and what a
 * click on it does. The public receipt carries the class and the set; this is
 * the page's own bookkeeping. */
typedef enum {
    SPEC_LIVE,        /* the one element the pointer and keyboard own */
    SPEC_STATIC,      /* painted at NORMAL, not interactive */
    SPEC_OPTION,      /* a row of the open dropdown popup */
    SPEC_LIST_ROW,    /* a row of the list beside it */
    SPEC_RADIO,       /* a radio of the density group */
    SPEC_PANEL_TAB,   /* a tab of the three-tab strip */
    SPEC_KERNEL       /* a layout demonstration */
} spec_purpose_t;

/*
 * Who receives an input event: one of the page's elements, or a host control
 * (the DISABLED toggle and the inspector's actions and tracks), whose
 * hover/press the host tracks itself. TARGET_LIVE covers the dropdown's
 * popup rows too: they are parts of the live element.
 */
typedef enum {
    TARGET_NONE,
    TARGET_LIVE,
    TARGET_PAGE_STRIP,
    TARGET_GROUP_STRIP,
    TARGET_PANEL_STRIP,
    TARGET_DENSITY,
    TARGET_LIST,
    TARGET_VALUE,
    TARGET_HOST
} target_t;

struct showcase_state {
    int ready;
    rmgui_fb_t fb;
    rmgui_font_t font; /* the one face every measure and paint uses */
    rmgui_fb_t pattern; /* the procedural image test pattern */
    rmgui_layout_t kernel;
    /* The declaration every cell resolves from, owned by this host, and the
     * count of installs that produced it (1 = the declaration it booted
     * with). */
    rmgui_style_snapshot_t style;
    uint64_t style_generation;
    rmgui_tab_t tabs;       /* the page strip */
    rmgui_tab_t group_tabs; /* the inspector's group strip */
    rmgui_tab_t panel_tabs; /* the TAB page's three-tab strip */
    int page;
    int structure_dirty;
    int rebuilt;

    size_t root;      /* the LAYER the popup is an overlay of */
    size_t page_root; /* the page's own VBOX, and the focus-traversal root */
    node_role_t roles[RMGUI_LAYOUT_MAX_NODES];
    char text[MAX_TEXT_SLOTS][RMGUI_SHOWCASE_LINE_CAP];
    int text_count;
    size_t text_nodes[MAX_TEXT_SLOTS];
    int text_node_count;

    rmgui_specimen_t specimens[RMGUI_SHOWCASE_MAX_SPECIMENS];
    size_t specimen_nodes[RMGUI_SHOWCASE_MAX_SPECIMENS];
    char specimen_text[RMGUI_SHOWCASE_MAX_SPECIMENS][SPECIMEN_TEXT_CAP];
    struct {
        spec_purpose_t purpose;
        int index; /* option/row/tab index, or the demo index */
    } specimen_meta[RMGUI_SHOWCASE_MAX_SPECIMENS];
    int specimen_count;
    int live_specimen;

    struct {
        int demo;
        char probe[PROBE_NAME_CAP];
        size_t node;
    } probes[MAX_KERNEL_PROBES];
    int probe_count;
    /* Running id for the kernel page's demonstration children. */
    unsigned demo_serial;

    int pointer_x, pointer_y, pointer_inside, pointer_down;
    /* The node under the pointer and the node the press began on (routing
     * and the host controls' own states), and the targets they belong to. */
    int hover_node, press_node;
    target_t hover_target, press_target, focus_target;
    /* The host's two bits of the live element's state set: the SELECTED
     * demonstration a completed click toggles, and the DISABLED toggle. */
    int live_selected, live_disabled;
    /* The live elements. The values the page emits are read from them. */
    rmgui_button_t button;
    rmgui_slider_t slider;
    rmgui_choice_t check;   /* the RADIO page's live checkbox */
    rmgui_choice_t density; /* the RADIO page's two-radio group */
    rmgui_dropdown_t dropdown;
    rmgui_list_row_t list;
    rmgui_tab_t live_tab; /* the TAB page's live tab: a strip of one */
    rmgui_context_menu_t menu;
    rmgui_window_frame_t frame;
    int activations; /* the button's activate count */
    char field_text[FIELD_TEXT_CAP];
    rmgui_field_t field_entry;
    rmgui_field_layout_t field_layout;
    char value_text[VALUE_TEXT_CAP];
    rmgui_field_t value_entry;
    rmgui_field_layout_t value_layout;
    int value_row; /* the inspector row being typed, or -1 */
    uint64_t focus_id; /* focus survives a rebuild by id, not by index */
    unsigned caret_frame, caret_epoch;
    /* The live window's chrome, arranged when its cell or style changes. */
    rmgui_window_frame_window_t frame_chrome;
    rmgui_rect_t frame_cell;
    uint64_t frame_generation;
    int frame_chrome_valid;

    struct {
        char event[24];
        char value[96];
    } emissions[8];
    int emission_count;

    int node_count;
    rmgui_rect_t sheet_rect, inspector_rect, status_rect;
    struct {
        const char *kind;
        const char *label;
        int page;
        rmgui_rect_t rect;
    } hotspots[RMGUI_SHOWCASE_MAX_HOTSPOTS];
    int hotspot_count;

    /* The playground. `baseline` is the declaration the page was loaded with,
     * which is what RESET reinstalls; every edit is a copy of `style` with
     * one field written, handed to install_candidate. */
    rmgui_style_snapshot_t baseline;
    int group;
    int field_page;
    int edits;
    char diagnostic[RMGUI_SHOWCASE_MESSAGE_CAP];
    rmgui_variable_t variables[RMGUI_SHOWCASE_MAX_VARIABLES];
    const rmgui_style_field_t *variable_rows[RMGUI_SHOWCASE_MAX_VARIABLES];
    size_t variable_nodes[RMGUI_SHOWCASE_MAX_VARIABLES];
    size_t variable_labels[RMGUI_SHOWCASE_MAX_VARIABLES];
    size_t variable_values[RMGUI_SHOWCASE_MAX_VARIABLES];
    size_t variable_tracks[RMGUI_SHOWCASE_MAX_VARIABLES]
                          [RMGUI_SHOWCASE_MAX_CHANNELS];
    int variable_count;
    int group_field_count;
    /* How many control rows one field page shows: NOT a constant, because a
     * row the column cannot hold is a row the kernel clips and the focus
     * router refuses. Re-measured from the arranged column every time the
     * tree is rebuilt, bounded above by the side tables' capacity. */
    int rows_per_page;
    size_t inspector_node;
    size_t paging_node; /* the field-page prose, whose height the budget fixes */
    char export_text[RMGUI_SHOWCASE_EXPORT_CAP];
    char export_status[RMGUI_SHOWCASE_MESSAGE_CAP];
    size_t export_bytes;
    int export_ok;
    int export_serial;

    char line[RMGUI_SHOWCASE_LINE_CAP];
};

extern struct showcase_state g;

#define TAG_ROOT 1u
#define TAG_STRIP 2u
#define TAG_TAB 3u
#define TAG_LABEL 8u
#define TAG_ROWS 5u
#define TAG_ROW 6u
#define TAG_CELL 7u
#define TAG_TOGGLE 9u
#define TAG_INNER 11u
#define TAG_PANEL 12u
/* Inspector nodes. Ids are stable per (tag, index), so the retained tree is
 * rebuilt identically whenever the group or the field page changes. */
#define TAG_BODY 13u
#define TAG_INSPECTOR 14u
#define TAG_GROUP_TAB 15u
#define TAG_VAR_ROW 16u
#define TAG_VAR_CONTROL 17u
#define TAG_ACTION 18u
#define TAG_STATUS 19u
#define TAG_PAGE 20u
#define TAG_OVERLAY 21u
#define TAG_EMIT 22u
#define TAG_DEMO 23u

/* The tables, each defined once beside its owner. */
extern const class_row_t CLASSES[RMGUI_STYLE_CLASS_COUNT];
extern const page_row_t PAGES[RMGUI_SHOWCASE_PAGE_COUNT];
extern const kind_row_t KIND_ROWS[RMGUI_LAYOUT_NODE_KIND_COUNT];
extern const kernel_demo_t KERNEL_DEMOS[];
extern const char *const DROPDOWN_LABELS[DROPDOWN_OPTIONS];
extern const char *const LIST_LABELS[LIST_ROWS];
extern const char *const PANEL_LABELS[PANEL_TABS];
extern const char *const DENSITY_LABELS[RADIO_OPTIONS];

/* rmgui_showcase.c */
uint64_t node_id(unsigned tag, unsigned index);
rmgui_layout_node_t node_new(uint64_t id, rmgui_layout_node_kind_t kind);
int node_append(const rmgui_layout_node_t *node, int parent,
                size_t *out_index);
rmgui_layout_node_t node_declared(size_t index);
int focused_node(void);
const char *text_slot(int *slot, const char *fmt, ...);
int add_paragraph(int parent, const char *text, int slot, int dim,
                  int max_w, int flex);
int add_label(int parent, const char *text, int slot, int dim,
              int height, size_t *out_index);
const char *exposure_name(rmgui_exposure_t exposure);
uint32_t composite(rmgui_color_t under, rmgui_color_t top);
rmgui_color_t backdrop(const rmgui_style_snapshot_t *style);
uint32_t packed(rmgui_color_t color);
rmgui_rect_t inset(rmgui_rect_t r, int by);
rmgui_rect_t intersect(rmgui_rect_t a, rmgui_rect_t b);
int rect_inside(rmgui_rect_t inner, rmgui_rect_t outer);
int rect_contains(rmgui_rect_t r, int x, int y);
rmgui_rect_t top_half(rmgui_rect_t r);
rmgui_rect_t bottom_half(rmgui_rect_t r);
const char *page_label_of(int page);
int page_is_kernel(int page);
rmgui_style_class_t page_class(int page);
int playground_active(void);
int group_count_of(int page);
void emit_value(const char *event, const char *fmt, ...);
int resolve(rmgui_style_class_t class_id, rmgui_style_states_t states,
            rmgui_style_resolved_t *out);
int init_group_tabs(void);
void reset_live_elements(void);
void apply_live_disabled(void);

/* rmgui_showcase_vars.c */
size_t group_fields(int page, int group,
                    const rmgui_style_field_t **out, size_t cap);
int rows_per_page(void);
int field_page_count(void);
const char *group_label_of(int group);
rmgui_var_kind_t var_kind_of(const rmgui_style_field_t *row);
const char *text_style_name_of(int value);
int field_moves_a_pixel(const rmgui_style_snapshot_t *style,
                        const rmgui_style_field_t *row);
const char *consumer_of(const rmgui_style_field_t *row);
void format_variable_value(const rmgui_variable_t *var, char *out,
                           size_t cap);
void refresh_variables(const rmgui_style_snapshot_t *style);
void note_diagnostic(const char *message);
int install_candidate(const rmgui_style_snapshot_t *candidate);
int value_from_track(const rmgui_variable_t *var, int channel, int x);
void begin_value_edit(int row);
void commit_value_edit(int commit);

/* rmgui_showcase_pages.c */
int build_page(void);

/* rmgui_showcase_inspector.c */
int add_inspector(int parent);
int inspector_rows_that_fit(void);

/* rmgui_showcase_kernel.c */
int add_kernel_body(int sheet);

/* rmgui_showcase_specimens.c */
rmgui_style_states_t live_states(void);
rmgui_rect_t menu_live_rect(void);
void refresh_specimens(const rmgui_style_snapshot_t *style);
void refresh_variable_geometry(void);
void refresh_bands(void);
int collect_hotspots(void);

/* rmgui_showcase_paint.c */
rmgui_field_metrics_t entry_metrics(const rmgui_style_resolved_t *rs);
int entry_layout(const rmgui_layout_snapshot_node_t *node,
                 const rmgui_style_resolved_t *rs, const rmgui_field_t *entry,
                 rmgui_field_layout_t *layout);
void paint(const rmgui_style_snapshot_t *style);
void paint_pattern(void);

/* rmgui_showcase_input.c */
int interactive_at(int x, int y);
void pointer_rebuilt(void);
void sync_focus(void);

#endif /* RMGUI_SHOWCASE_INTERNAL_H */
