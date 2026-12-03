/*
 * rmgui_showcase_internal.h — the showcase host's private seam: the page
 * vocabulary (sizes, roles, table rows), the one state record `g`, and the
 * functions one unit of the host calls in another. Only the host's own
 * units include it; rmgui_showcase.h is the surface the platform hosts use.
 *
 * Units (showcase/):
 *   rmgui_showcase.c            page table, state, tree utilities, lifecycle
 *   rmgui_showcase_exhibit.c    the exhibit record, name tables, limits table
 *   rmgui_showcase_vars.c       style variables, edits, typed value entry
 *   rmgui_showcase_pages.c      the page frame: top bar, heading, body, status
 *   rmgui_showcase_classes.c    the class pages: live elements and extras
 *   rmgui_showcase_inspector.c  the inspector column and its scrolled tabs
 *   rmgui_showcase_settings.c   the floating Settings window
 *   rmgui_showcase_kernel.c     the kernel-vocabulary page
 *   rmgui_showcase_desktop.c    the window_frame desktop preview
 *   rmgui_showcase_page_*.c     the exhibit pages (DRAW TEXT LAYOUT SCROLL
 *                               OVERLAY DOCUMENT MOTION EFFECTS BACKDROPS
 *                               TARGET CHARTS ABOUT)
 *   rmgui_showcase_specimens.c  specimen states, samples and published geometry
 *   rmgui_showcase_paint.c      painting the arranged tree
 *   rmgui_showcase_anim.c       interaction motion of every interactive element
 *   rmgui_showcase_input.c      pointer and keyboard dispatch
 *   rmgui_showcase_receipts.c   receipt lines, exposure table, export
 */
#ifndef RMGUI_SHOWCASE_INTERNAL_H
#define RMGUI_SHOWCASE_INTERNAL_H

#include "rmgui_showcase.h"

#include "rmgui_showcase_target.h"
#include <rmgui/draw.h>
#include <rmgui/style_schema.h>
#include <rmgui/rmgui.h>
#include <rmgui/font.h>

#include <limits.h>

/*
 * Lengths in this header and in the page files are LOGICAL px: the sheet is
 * laid out and painted at one UI scale, g.scale_percent device px per 100
 * logical px, and every length the host declares, compares with arranged
 * geometry or paints goes through dpx() (motion quantities through
 * dpx_q16()). Arranged rects, pointer coordinates, the framebuffer and every
 * receipt are device px. A 1 px stroke stays 1 device px, as the library's
 * own RMGUI_PAINT_STROKE_PX does.
 *
 * The default and minimum sheet are logical sizes (the device minimum rounds
 * up); the maximum is a device-px bound on the framebuffer.
 */
#define SHEET_DEFAULT_W 1180
#define SHEET_DEFAULT_H 760
#define SHEET_MIN_W 720
#define SHEET_MIN_H 520
#define SHEET_MAX_W 8192
#define SHEET_MAX_H 4608
#define SCALE_MIN_PERCENT 100
#define SCALE_MAX_PERCENT 400
_Static_assert((int64_t)SHEET_MIN_W * SCALE_MAX_PERCENT <= (int64_t)SHEET_MAX_W * 100 &&
                   (int64_t)SHEET_MIN_H * SCALE_MAX_PERCENT <= (int64_t)SHEET_MAX_H * 100,
               "the minimum sheet fits the maximum at every scale");

/* The sheet resolves at one font size, SHEET_FONT_PX logical (the body
 * font); rmgui_style_resolve scales it and body_px() is its device size. */
#define SHEET_FONT_PX 16
/* The caption controls and capability a standard framed window is arranged
 * and measured with: close, minimize and resize bands, no maximize. */
#define FRAME_FLAGS_STANDARD                                              \
    (RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE |             \
     RMGUI_WINDOW_FRAME_RESIZABLE)
/* The same window with its close and minimize controls omitted. */
#define FRAME_FLAGS_BARE RMGUI_WINDOW_FRAME_RESIZABLE

#define MARGIN 8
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

/* The inspector column. Each titled section is a two-column grid: the label
 * column is as wide as the section's widest name and the controls column
 * takes the rest, so every control of a section starts at one x. */
#define SHOWCASE_GRID_CAPACITY 64
#define SHOWCASE_SCROLL_CAPACITY 32
#define SHOWCASE_OVERLAY_CAPACITY 32
#define GROUP_TAB_H 26
#define VAR_ROW_H 20
/* Narrowest a track may shrink to and still be draggable. */
#define VAR_TRACK_MIN_W 24
#define VAR_STEP_W 20
#define VAR_VALUE_W 104
/* The narrowest controls cell: four 36 px colour channels, their gaps and
 * the value readout; a metric's track and a named value's cycle take what
 * the other controls of their row leave. */
#define VAR_CONTROLS_W (4 * 36 + 4 * VAR_GAP + VAR_VALUE_W)
#define VAR_GAP 4
/* Between the rows of a section, and between its label and controls columns. */
#define VAR_ROW_GAP 2
#define VAR_COLUMN_GAP 8
/* Rows one section grid holds: two cells each. A longer run of rows
 * continues in a second section under the same title. */
#define SECTION_MAX_ROWS 32
/* Between two sections of the list, the sections one tab may hold, and the
 * least padding between a section's border and its content. */
#define INSPECTOR_SECTION_GAP 6
#define INSPECTOR_MAX_SECTIONS 8
#define SECTION_PAD_X 6
#define SECTION_PAD_Y 3
#define ACTION_W 132
#define ACTION_H 26
/* Three host-painted rows at least: generation and export verdict (wrapped,
 * over the diagnostic row while there is no diagnostic; status_band_h),
 * diagnostic, and the input line. */
#define STATUS_H 60
/* Prose in the inspector column wraps at this width instead of widening the
 * column to fit one long line. */
#define INSPECTOR_TEXT_W 320
/* Rows the inspector's scrolled list shows at least: the row holding the
 * focus and one on each side, so keyboard traversal always finds the next
 * row unclipped (settings_reveal_focus). */
#define INSPECTOR_MIN_ROWS 3

#define MAX_TEXT_SLOTS 256
#define SPECIMEN_TEXT_CAP 64
/* The live text field's buffer, and one inspector value being typed. */
#define FIELD_TEXT_CAP 64
/* Rows the live text field shows: it grows with its text between these. */
#define FIELD_MIN_ROWS 2
#define FIELD_MAX_ROWS 6
#define VALUE_TEXT_CAP 48
/* Milliseconds of the showcase clock per caret blink phase; the phase
 * restarts, caret shown, at every edit or focus change. */
#define CARET_HALF_PERIOD_MS 500u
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

/* Group 0 is shared tokens; class groups follow. WINDOW adds DESKTOP after
 * its class group. INTERFACE is last (scheme, fonts, import; no schema rows).
 * Paging the schema keeps the arranged tree under RMGUI_SHOWCASE_NODE_CAPACITY. */
#define GROUP_SHARED 0

typedef enum {
    ROLE_NONE = 0,
    ROLE_PAGE_STRIP,  /* the tab strip the shelf is drawn under */
    ROLE_PAGE_TAB,
    ROLE_STRIP_STEP,  /* previous/next page while the strip is paged */
    ROLE_BANK_STRIP,  /* the bank strip, left of the page strip */
    ROLE_BANK_TAB,
    ROLE_SETTINGS_BUTTON, /* the top bar's Settings window toggle */
    ROLE_SPECIMEN,
    ROLE_TOGGLE,
    ROLE_STATE_LABEL, /* the live element's current state SET, host-painted */
    ROLE_EMIT,        /* the values the live elements emitted */
    ROLE_TEXT,
    ROLE_PANEL,       /* the panel the tab strip selects */
    ROLE_GROUP_STRIP,
    ROLE_SHEET,       /* the live-element column, for the layout receipt */
    ROLE_INSPECTOR,
    ROLE_DEMO_BUTTON, /* a kernel-page layout child, painted as a button */
    ROLE_DEMO_BOX,    /* ... or as a list row */
    ROLE_SCROLLBAR,
    ROLE_GROUP_TAB,   /* inspector group selector */
    ROLE_VAR_TRACK,   /* draggable channel of one schema field */
    ROLE_VAR_STEP,    /* single-unit -/+ on a metric */
    ROLE_VAR_CYCLE,   /* next declared name of a text style */
    ROLE_VAR_VALUE,   /* the live value: a readout at rest, a field focused */
    ROLE_RESET,
    ROLE_EXPORT,
    ROLE_IMPORT,     /* in-canvas import request; the host opens the picker */
    ROLE_STATUS,      /* generation, edit count, export verdict, diagnostic */
    ROLE_EXHIBIT,     /* a page-hook cell: the page's hooks paint and route it */
    ROLE_SETTINGS,    /* the Settings window node: settings_paint paints it */
    ROLE_CHOICE,      /* a Settings choice row's dropdown; `cell` is the choice */
    ROLE_CHOICE_OPTION, /* a row of its open popup; `cell` is the choice,
                        * `page` the popup row */
    ROLE_REPORT,
    ROLE_SECTION      /* a titled section grid of the inspector list */
} role_kind_t;

typedef struct {
    role_kind_t role;
    int page;      /* ROLE_PAGE_TAB: page; ROLE_GROUP_TAB: group;
                    * ROLE_BANK_TAB: bank */
    int specimen;  /* ROLE_SPECIMEN: index into g.specimens */
    int slot;      /* ROLE_TEXT: text slot; ROLE_SCROLLBAR: scroll handle */
    int dim;       /* ROLE_TEXT: paint in the dim palette colour */
    int variable;  /* ROLE_VAR_*: index into g.variables */
    int channel;   /* ROLE_VAR_TRACK: rgba channel; VAR_STEP/STRIP_STEP:
                    * +-1 */
    int cell;      /* ROLE_EXHIBIT: the page-local cell id its hooks key on;
                    * ROLE_CHOICE*: the settings_choice_t */
    const char *title; /* ROLE_SECTION: its title (static storage) or NULL */
    int disabled;  /* ROLE_VAR_*: a dependent control its controlling field
                    * switches off: unfocusable, unhit, painted DISABLED */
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

/* What a page shows: one live element of its classes, the kernel's layout
 * vocabulary, or exhibits of the rest of the public surface. */
typedef enum { PAGE_KIND_CLASS, PAGE_KIND_KERNEL, PAGE_KIND_EXHIBIT } page_kind_t;

/*
 * A page's own code, called by the page frame. `build` is required: it
 * appends the page body under the sheet column `parent` and returns 0, or -1
 * when the tree refused a node (the frame then fails). The others may be
 * NULL:
 *   paint     paints ROLE_EXHIBIT node `index` (page-local id `cell`) of the
 *             published snapshot, called in paint order, clipped to node->clip;
 *   event     receives every input event the router aims at ROLE_EXHIBIT node
 *             `index` (pointer events when under it or captured by it, keys
 *             and text while it is focused, FOCUS_IN/OUT, WHEEL at it); 1 when
 *             consumed. The page reports what happened with note_result;
 *   hotspots  publishes the page's named targets with push_hotspot, called
 *             every frame after arrange; 0, or -1 when a push was refused;
 *   leave     releases page-lifetime resources when the page stops being the
 *             live page (selection of another page, shutdown);
 *   advance   steps the page's animations by `dt_ms` of the showcase clock
 *             (g.clock_ms already includes it) and returns the page's wake:
 *             0 when nothing it shows changes with time, 1 when its next
 *             frame differs, N when its next change is N ms away. With
 *             dt_ms 0 it changes nothing and reports the wake. NULL for a
 *             page without motion;
 *   context   receives a secondary (context) click at device px (x, y) on
 *             the live page; 1 when the page consumed it (opened a menu,
 *             acted), 0 when it has nothing there. NULL for a page without
 *             a context action;
 *   command   receives an rmgui_showcase_command_t the host forwarded
 *             (select all, copy); 1 when the page acted on it. NULL for a
 *             page without edit commands.
 */
typedef struct {
    int  (*build)(int parent);
    void (*paint)(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell);
    int  (*event)(size_t index, int cell, const rmgui_input_t *in);
    int  (*hotspots)(void);
    void (*leave)(void);
    unsigned (*advance)(uint16_t dt_ms);
    int (*context)(int x, int y);
    int (*command)(int command);
} page_hooks_t;

/*
 * The navigation banks: the top bar's bank strip selects one, and the page
 * strip holds that bank's pages, bank_first(b) up to the next bank's first
 * page. Page numbers are global; each bank fits one rmgui_tab_t.
 */
typedef enum { BANK_ELEMENTS, BANK_LIBRARY, BANK_COUNT } bank_t;
#define BANK_ELEMENTS_PAGE_COUNT 15
/* Host storage for navigation and specimen tab strips. */
#define SHOWCASE_TAB_CAPACITY 32
_Static_assert(BANK_ELEMENTS_PAGE_COUNT > 0 &&
                   BANK_ELEMENTS_PAGE_COUNT <= SHOWCASE_TAB_CAPACITY &&
                   RMGUI_SHOWCASE_PAGE_COUNT > BANK_ELEMENTS_PAGE_COUNT &&
                   RMGUI_SHOWCASE_PAGE_COUNT - BANK_ELEMENTS_PAGE_COUNT <= SHOWCASE_TAB_CAPACITY &&
                   BANK_COUNT <= SHOWCASE_TAB_CAPACITY,
               "every bank fits one tab strip");
/* The bank page `page` (0 <= page < RMGUI_SHOWCASE_PAGE_COUNT) is in, its
 * first page, how many pages it holds, and its label. */
bank_t bank_of(int page);
int bank_first(bank_t bank);
int bank_size(bank_t bank);
const char *bank_label(bank_t bank);

/*
 * The page table. A class page hosts one primary
 * class — the live element — plus the classes inherent to it: a dropdown
 * option and a list row are the same class, so LIST_ROW is on the DROPDOWN
 * page rather than on a page of its own. The gate extracts this mapping from
 * the receipt and requires every rmgui_style_class_t on exactly one page, so a
 * class added without a page is red by construction. CHARTS is an exhibit
 * hosting CHART; other exhibit and kernel rows have class_count 0.
 * `kernel` is 1 exactly on PAGE_KIND_KERNEL. Bank is independent of kind.
 */
typedef struct {
    const char *name;
    unsigned char class_count;
    rmgui_style_class_t classes[2];
    unsigned char kernel;
    page_kind_t kind;
    bank_t bank;
    const page_hooks_t *hooks; /* never NULL */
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
 * The generic font classes content asks for, in the order the Interface
 * font dropdown lists them. Each class is assigned one font of the font
 * table (rmgui_showcase.c); any font may take any class.
 */
typedef enum {
    FONT_CLASS_MONO,
    FONT_CLASS_SANS_SERIF,
    FONT_CLASS_SERIF,
    FONT_CLASS_COUNT
} font_class_t;

/* The variant files a font may carry. Regular is required; a missing bold
 * or italic resolves to the font's regular file. */
typedef enum {
    FONT_VARIANT_REGULAR,
    FONT_VARIANT_BOLD,
    FONT_VARIANT_ITALIC,
    FONT_VARIANT_COUNT
} font_variant_t;

/* Settings choice rows in list order; font assignments occupy one
 * contiguous range. The renderer row exists only while the host offers it. */
typedef enum {
    CHOICE_SCHEME,
    CHOICE_SKIN,
    CHOICE_RENDERER,
    CHOICE_INTERFACE_FONT,
    CHOICE_SANS_SERIF_FONT,
    CHOICE_SERIF_FONT,
    CHOICE_MONO_FONT,
    CHOICE_COUNT
} settings_choice_t;

/* Options one choice may list: its popup rows take that many node ids. */
#define CHOICE_OPTIONS_MAX 16u

/*
 * Who receives an input event: one of the page's elements, an exhibit cell
 * (the page's event hook, identified by node id beside the target), or a host
 * control (the DISABLED toggle, the top bar's steps and Settings button, and
 * the inspector's actions and tracks), whose hover/press the host tracks
 * itself. TARGET_LIVE covers the dropdown's popup rows too: they are parts of
 * the live element. Choice c of the Settings window is TARGET_CHOICE + c.
 */
typedef enum {
    TARGET_NONE,
    TARGET_LIVE,
    TARGET_PAGE_STRIP,
    TARGET_BANK_STRIP,
    TARGET_GROUP_STRIP,
    TARGET_PANEL_STRIP,
    TARGET_DENSITY,
    TARGET_LIST,
    TARGET_VALUE,
    TARGET_CHOICE,
    TARGET_CHOICE_LAST = TARGET_CHOICE + CHOICE_COUNT - 1,
    TARGET_EXHIBIT,
    TARGET_HOST
} target_t;

/* Images a document's skins can name: the sheets pages register with
 * assets_image_add while they hold them. */
#define SHOWCASE_MAX_IMAGES 24
/* Host-selected storage, not a library skin limit. */
#define SHOWCASE_SKIN_CAPACITY 2048u

/*
 * The sidecar of the installed declaration: what a plain snapshot cannot
 * carry. `palette` is the palette every role reference decodes and applies
 * against (`palette_installed` once a document replaced the builtin DEFAULT
 * mapping); `refs` the identity of each of the eleven root colours of
 * g.style and `baseline_refs` the same for g.baseline. `set` is the
 * declared skin table, sorted, borrowed from `declarations[declaration_half]`;
 * a new document decodes into the other half and swaps only on success, so
 * the published set is never written. `images` are the sheets pages
 * registered; `binding` (valid while `bound`) is the table assets_bind built
 * from them in `bound_entries[bound_half]`, rebuilt into the other half so a
 * binding is never rebuilt over its own storage.
 */
typedef struct {
    rmgui_style_palette_t palette;
    int palette_installed;
    rmgui_style_palette_refs_t refs;
    rmgui_style_palette_refs_t baseline_refs;
    rmgui_skin_t declarations[2][SHOWCASE_SKIN_CAPACITY];
    char names[2][RMGUI_STYLE_DEFAULT_MAX_BYTES];
    rmgui_skin_set_t set;
    unsigned declaration_half;
    rmgui_skin_image_t images[SHOWCASE_MAX_IMAGES];
    size_t image_count;
    rmgui_skin_bound_t bound_entries[2][SHOWCASE_SKIN_CAPACITY];
    rmgui_skin_binding_t binding;
    unsigned bound_half;
    int bound;
} showcase_assets_t;

struct showcase_state {
    int ready;
    /* The UI scale in [SCALE_MIN_PERCENT, SCALE_MAX_PERCENT]; dpx(). */
    int scale_percent;
    rmgui_fb_t fb;
    size_t fb_capacity;
    rmgui_font_t font; /* the one font every sheet measure and paint uses:
                        * the interface class's regular variant, initialized
                        * in place */
    rmgui_fb_t pattern; /* the procedural image test pattern */
    /* One cell of the zellige laid over every Settings section's face, and
     * the cell size and ink it was rendered for (cell 0: not rendered). */
    rmgui_fb_t section_tile;
    int section_tile_cell_px;
    rmgui_color_t section_tile_ink;
    /* The background of the section record's box, and what it was taken
     * from (scale 0: not taken). */
    rmgui_mask_nine_t section_ground;
    uint64_t section_ground_generation;
    int section_ground_skin, section_ground_scale;
    const rmgui_skin_binding_t *section_ground_binding;
    rmgui_layout_t kernel;
    /* The declaration every cell resolves from, owned by this host, and the
     * count of installs that produced it (1 = the declaration it booted
     * with). */
    rmgui_style_snapshot_t style;
    uint64_t style_generation;
    rmgui_style_snapshot_t scroll_styles[2];
    uint64_t scroll_style_generation;
    rmgui_tab_t tabs;       /* the page strip: the live bank's pages, tab i
                             * is page bank_first(bank) + i */
    rmgui_tab_t bank_tabs;  /* the bank strip: tab b is bank b */
    rmgui_tab_t group_tabs; /* the inspector's group strip */
    rmgui_tab_t panel_tabs; /* the TAB page's three-tab strip */
    int page;
    int structure_dirty;
    int rebuilt;

    size_t root;      /* the LAYER every overlay is a child of, and the
                       * focus-traversal root */
    size_t page_root; /* the page's own VBOX */
    node_role_t roles[RMGUI_SHOWCASE_NODE_CAPACITY];
    char text[MAX_TEXT_SLOTS][RMGUI_SHOWCASE_LINE_CAP];
    int text_count;
    /* The next free TAG_LABEL index of add_paragraph/add_label: one serial
     * per build, so every text node id is unique whatever its parent or
     * slot. */
    unsigned text_serial;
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
     * and the host controls' own states), and the targets they belong to.
     * An exhibit target is the cell whose node id rides beside it (0 for
     * every other target), so two cells of one page are two targets. */
    int hover_node, press_node;
    target_t hover_target, press_target, focus_target;
    uint64_t hover_exhibit, press_exhibit, focus_exhibit;
    /* The status band's input line: the last event an element received and
     * what it reported, the kinds of every event elements received since the
     * last frame (a click is MOVE, PRESS, FOCUS_IN, RELEASE), the last key,
     * and the direction of the last Tab traversal. The replay of the pointer
     * against a rebuilt tree is not input and is not recorded. */
    struct {
        int seen;                 /* an element has received an event */
        rmgui_input_kind_t kind;
        rmgui_input_key_t key;    /* of the last KIND_KEY event */
        unsigned mods;            /* of the last KIND_KEY event */
        int notches_x, notches_y; /* KIND_WHEEL only */
        size_t text_bytes;        /* KIND_TEXT only */
        const char *element;      /* static storage; NULL until reported */
        int reported;             /* `result` belongs to this event */
        rmgui_input_result_t result;
        int traversed;            /* a Tab traversal happened */
        rmgui_focus_direction_t direction;
        rmgui_input_kind_t trail[8];
        int trail_count;          /* consecutive repeats count once */
        unsigned trail_frame;     /* the frame the trail belongs to */
    } input;
    /* The focused node lay inside the Settings window when the tree was last
     * rebuilt, so a vanished focus falls back to the Settings button. */
    int focus_in_settings;
    /* The id of the node that anchored the POPUP/MODAL layer holding the
     * focus when the tree was rebuilt (0: none), so a closed popup hands
     * the focus back to the node that opened it. */
    uint64_t focus_invoker;
    /* The host's two bits of the live element's state set: the SELECTED
     * demonstration a completed click toggles, and the DISABLED toggle. */
    int live_selected, live_disabled;
    /* The built-in colour scheme the declaration was last recoloured with
     * (RMGUI_STYLE_SCHEME_DEFAULT at boot). */
    rmgui_style_scheme_t scheme;
    /* Host skin selection; zero leaves the declaration's painters plain. */
    int skin;
    /* The class the interface is set in (sans-serif at boot), the font table
     * row each class is assigned, and the count of assignment changes, which
     * pages holding font instances of their own compare to refresh them. */
    font_class_t interface_class;
    uint8_t class_font[FONT_CLASS_COUNT];
    unsigned font_generation;
    /* Each Settings choice row's dropdown. */
    rmgui_dropdown_t choice_dropdown[CHOICE_COUNT];
    int renderer_offered;
    int renderer;
    unsigned renderer_serial;
    /* The live elements. The values the page emits are read from them. */
    rmgui_button_t button;
    rmgui_slider_t slider;
    rmgui_choice_t check;   /* the RADIO page's live checkbox */
    rmgui_choice_t density; /* the RADIO page's two-radio group */
    rmgui_dropdown_t dropdown;
    rmgui_list_row_view_t list;
    rmgui_tab_t live_tab; /* the TAB page's live tab: a strip of one */
    rmgui_context_menu_t menu;
    rmgui_window_frame_t frame;
    int activations; /* the button's activate count */
    char field_text[FIELD_TEXT_CAP];
    rmgui_field_t field_entry;
    rmgui_field_layout_t field_layout;
    rmgui_field_glyphs_t field_glyphs;          /* the live field's recent edits */
    rmgui_field_glyphs_mode_t field_glyph_mode; /* how they animate (Glyphs button) */
    char value_text[VALUE_TEXT_CAP];
    rmgui_field_t value_entry;
    rmgui_field_layout_t value_layout;
    int value_row; /* the inspector row being typed, or -1 */
    uint64_t focus_id; /* focus survives a rebuild by id, not by index */
    /* Frames painted since init: the input line's per-frame trail. */
    unsigned frame_serial;
    uint64_t paint_generation;
    /* The showcase clock (rmgui_showcase_advance) and the clock time the
     * caret's blink phase last restarted. */
    uint32_t clock_ms, caret_epoch_ms;
    /* What every effect generator derives its sequence from
     * (rmgui_showcase_seed); a page holding a generator reseeds it when
     * this differs from the seed it was derived from. */
    uint32_t seed;
    /* The live window's chrome, arranged when its cell or style changes. */
    rmgui_window_frame_window_t frame_chrome;
    rmgui_rect_t frame_cell;
    uint64_t frame_generation;
    int frame_skin;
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
    /* The open tab's titled sections, in list order: each one's container
     * node and the rows it holds. */
    struct {
        size_t node;
        int first_row, row_count;
    } sections[INSPECTOR_MAX_SECTIONS];
    int section_count;
    int group_field_count;
    size_t inspector_node;
    /* The open tab's scrolled list, as add_inspector last built it: the
     * SCROLL node, its scroll-state handle (0 while the inspector is not in
     * the tree) and the column its rows are the children of. */
    size_t inspector_scroll_node;
    uint32_t inspector_scroll;
    size_t inspector_rows;
    /* The next add_inspector starts the list at its top (a new tab). */
    int inspector_scroll_top;
    char export_text[RMGUI_SHOWCASE_EXPORT_CAP];
    char export_status[RMGUI_SHOWCASE_MESSAGE_CAP];
    size_t export_bytes;
    int export_ok;
    int export_serial;
    unsigned import_serial;

    /* The showcase clipboard: the last text a page copied, NUL-terminated,
     * and a serial bumped on every copy so a host can forward it once. */
    char clipboard[RMGUI_SHOWCASE_CLIPBOARD_CAP];
    size_t clipboard_bytes;
    unsigned clipboard_serial;
    /* The RMGUI_INPUT_MOD_* set the host reported held for pointer events
     * (rmgui_showcase_pointer_mods). */
    unsigned pointer_mods;

    /* Damage (rmgui_showcase_paint.c). 1: the next frame repaints the whole
     * sheet (damage_full). */
    int damage_full;
    /* The sheet region the paint under way repaints: its clear, the clips it
     * hands the painters and every layer's composite lie inside it. */
    rmgui_rect_t paint_damage;
    /* The last frame's damage, and the bounding rect of the damage of every
     * frame since rmgui_showcase_damage last read it; empty: none. */
    rmgui_rect_t frame_damage;
    rmgui_rect_t presented;
    /* What the last paint read, for the next frame to compare: 0 before
     * the first paint; the caret's blink phase; the arrangement's key; each
     * ROLE_TEXT node's text key. */
    int painted;
    int painted_caret;
    uint32_t arranged_key;
    uint32_t text_keys[RMGUI_SHOWCASE_NODE_CAPACITY];

    showcase_assets_t assets;

    char line[RMGUI_SHOWCASE_LINE_CAP];
};

extern struct showcase_state g;

/*
 * `logical` px in device px at g.scale_percent, rounded half away from zero:
 * dpx(0) == 0, dpx(-n) == -dpx(n), n <= m implies dpx(n) <= dpx(m), and
 * dpx(n) == n at scale 100. Saturates at INT_MAX.
 */
static inline int dpx(int logical)
{
    int64_t magnitude = logical < 0 ? -(int64_t)logical : (int64_t)logical;
    int64_t device = (magnitude * g.scale_percent + 50) / 100;
    if (device > INT_MAX)
        device = INT_MAX;
    return logical < 0 ? -(int)device : (int)device;
}

/* A Q16 length, speed or acceleration (px, px/s, px/s^2 in 16.16) in device
 * units, rounded as dpx() and saturated to int32_t. */
static inline int32_t dpx_q16(int32_t logical_q16)
{
    int64_t magnitude = logical_q16 < 0 ? -(int64_t)logical_q16 : (int64_t)logical_q16;
    int64_t device = (magnitude * g.scale_percent + 50) / 100;
    if (device > INT32_MAX)
        device = INT32_MAX;
    return logical_q16 < 0 ? -(int32_t)device : (int32_t)device;
}

/* The body font in device px: what node.font_px and every host-painted
 * sheet text use. */
static inline int body_px(void)
{
    return dpx(SHEET_FONT_PX);
}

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
 * rebuilt identically whenever the group changes or the window resizes. */
#define TAG_BODY 13u
#define TAG_INSPECTOR 14u
#define TAG_GROUP_TAB 15u
/* One per section of the open tab: its titled grid. */
#define TAG_VAR_ROW 16u
#define TAG_VAR_CONTROL 17u
/* One per row: the cell holding that row's controls. */
#define TAG_VAR_CONTROLS 10u
#define TAG_ACTION 18u
#define TAG_STATUS 19u
#define TAG_PAGE 20u
#define TAG_OVERLAY 21u
#define TAG_EMIT 22u
#define TAG_DEMO 23u
#define TAG_TOP_BAR 24u
#define TAG_STRIP_STEP 25u
#define TAG_SETTINGS_BUTTON 26u
/* Free for the Settings window's nodes and for exhibit-page cells: ids are
 * node_id(TAG_SETTINGS, n) and node_id(TAG_EXHIBIT, n), n page-local. */
#define TAG_SETTINGS 27u
#define TAG_EXHIBIT 28u
#define TAG_BANK_TAB 29u

/*
 * The exhibit record (rmgui_showcase_exhibit.c).
 *
 * exhibit(identifier) records that the live page (BOOT before the first
 * frame) showed `identifier`, a string with static storage duration naming a
 * public function, enum constant or value macro, and returns it. SHOW, NAMED
 * and LIMIT stringize their argument, which must be the identifier itself,
 * never another macro that expands to it:
 *   SHOW(fn)(args...)     records fn and calls it: one expression, so the
 *                         note and the call cannot drift apart;
 *   SHOW(RMGUI_CONST)     records the constant and yields its value;
 *   named(table, n, v)    records and returns the name of value `v`, READ
 *                         BACK from what was applied; "?" when v is not in
 *                         the table (nothing recorded);
 *   name_of(table, n, v)  the same name without recording, for receipts;
 *   LIMIT rows            the value macros; a painter records exhibit(name)
 *                         for each row it paints.
 */
const char *exhibit(const char *identifier);
#define SHOW(id) (exhibit(#id), (id))
typedef struct { int value; const char *name; } named_t;
#define NAMED(id) {(int)(id), #id}
const char *named(const named_t *table, size_t count, int value);
const char *name_of(const named_t *table, size_t count, int value);
/* `name` less its first `prefix` bytes ("POINTER_MOVE" of
 * "RMGUI_INPUT_KIND_POINTER_MOVE"); `name` itself when not longer. */
const char *name_tail(const char *name, size_t prefix);
#define NAMES_COUNT(table) (sizeof (table) / sizeof (table)[0])
typedef struct { const char *name; long long value; const char *text; } limit_t;
#define LIMIT(id) {#id, (long long)(id), NULL}
#define LIMIT_TEXT(id) {#id, 0, (id)}
/* Forget every record (rmgui_showcase_init starts a fresh one). */
void exhibit_reset(void);

/* One table per public enum type, every constant in declaration order
 * (the _COUNT constants excepted); flag tables list single bits. */
extern const named_t CHOICE_KIND_NAMES[2];
extern const named_t CONTEXT_MENU_ACTION_NAMES[RMGUI_CONTEXT_MENU_ACTION_COUNT];
extern const named_t DOCK_KIND_NAMES[3];
extern const named_t DOCK_PLACEMENT_NAMES[6];
extern const named_t DRAW_MODE_NAMES[2];
extern const named_t FIELD_CARET_NAMES[2];
extern const named_t FIELD_GLYPHS_MODE_NAMES[2];
extern const named_t FIELD_SLOT_NAMES[2];
extern const named_t FOCUS_DIRECTION_NAMES[2];
extern const named_t INPUT_KIND_NAMES[9];
extern const named_t INPUT_KEY_NAMES[15];
extern const named_t INPUT_MOD_NAMES[4];
extern const named_t INPUT_RESULT_NAMES[8];
extern const named_t LAYER_FILTER_NAMES[2];
extern const named_t LAYOUT_ALIGN_NAMES[4];
extern const named_t GRID_COLUMN_KIND_NAMES[3];
extern const named_t IMAGE_FIT_NAMES[4];
extern const named_t MAIN_ALIGN_NAMES[4];
extern const named_t NODE_KIND_NAMES[RMGUI_LAYOUT_NODE_KIND_COUNT];
extern const named_t OVERFLOW_NAMES[7];
extern const named_t OVERLAY_MODE_NAMES[4];
extern const named_t PLACE_NAMES[6];
extern const named_t MOTION_EASE_NAMES[5];
extern const named_t PARTICLE_SHAPE_NAMES[3];
extern const named_t SCROLL_AXES_NAMES[3];
extern const named_t SCROLL_VISIBILITY_NAMES[3];
extern const named_t STYLE_CLASS_NAMES[RMGUI_STYLE_CLASS_COUNT];
extern const named_t STYLE_FIELD_KIND_NAMES[4];
extern const named_t STYLE_SCHEME_NAMES[RMGUI_STYLE_SCHEME_COUNT];
extern const named_t STYLE_SECTION_NAMES[RMGUI_STYLE_SECTION_COUNT];
extern const named_t STYLE_SYNTAX_NAMES[RMGUI_STYLE_SYNTAX_COUNT];
extern const named_t STYLE_STATE_NAMES[RMGUI_STYLE_STATE_FLAG_COUNT];
extern const named_t STYLE_TEXT_NAMES[RMGUI_STYLE_TEXT_COUNT];
extern const named_t STYLE_SPRING_NAMES[RMGUI_STYLE_SPRING_COUNT];
extern const named_t TAB_FOCUS_NAMES[2];
extern const named_t WINDOW_FRAME_CONTROL_NAMES[5];
extern const named_t WINDOW_FRAME_KIND_NAMES[2];
extern const named_t WINDOW_FRAME_PART_NAMES[10];
extern const named_t PROGRESS_MODE_NAMES[2];
extern const named_t PROGRESS_ORIENTATION_NAMES[2];
extern const named_t PROGRESS_FILL_NAMES[3];
extern const named_t SCROLL_PART_NAMES[6];
extern const named_t SCROLL_ARROWS_NAMES[4];
extern const named_t SCROLL_TRACK_ACTION_NAMES[2];
extern const named_t SKIN_TARGET_NAMES[RMGUI_SKIN_TARGET_COUNT];
extern const named_t SKIN_PART_NAMES[RMGUI_SKIN_PART_COUNT];
extern const named_t SKIN_MODE_NAMES[2];
extern const named_t SKIN_TINT_NAMES[5];
extern const named_t STYLE_COLOR_ROLE_NAMES[RMGUI_STYLE_ROLE_COUNT];
extern const named_t STYLE_PALETTE_REF_KIND_NAMES[3];
extern const named_t RECIPE_OP_NAMES[12];
/* Every public value macro, in name order. */
#define LIMIT_ROWS 45
extern const limit_t LIMITS[LIMIT_ROWS];

/* One root hook table per page. BUTTON composes CLASS_PAGE's live contract;
 * CLASS_PAGE serves the other seven class pages. */
extern const page_hooks_t CLASS_PAGE, KERNEL_PAGE;
extern const page_hooks_t BUTTON_PAGE, DRAW_PAGE, TEXT_PAGE, LAYOUT_PAGE,
    SCROLL_PAGE, OVERLAY_PAGE, ABOUT_PAGE, MOTION_PAGE, EFFECTS_PAGE,
    BACKDROPS_PAGE, CHARTS_PAGE, DOCKING_PAGE, IMAGES_PAGE, PROGRESS_PAGE,
    SKINS_PAGE, TASKBAR_PAGE, INPUT_PAGE, IMAGE_FORMATS_PAGE, LAYOUT_STORAGE_PAGE,
    STYLE_CONFIG_PAGE, A11Y_PAGE, TRACKS_PAGE;
extern const page_hooks_t WIDGETS_PAGE;
extern const page_hooks_t SHAPING_PAGE;
extern const page_hooks_t MODELS_PAGE;
extern const page_hooks_t CONTROLS_PAGE;
extern const page_hooks_t EXAMPLES_PAGE;
extern const page_hooks_t RECIPES_PAGE;
int widgets_gallery_init(void);
void widgets_gallery_leave(void);
void *widgets_gallery_object(unsigned kind);
int widgets_gallery_record(unsigned kind, const char *name, rmgui_a11y_record_t *out);
int controls_gallery_init(void);
void *controls_gallery_object(unsigned kind);
int controls_gallery_record(unsigned kind, const char *name, rmgui_a11y_record_t *out);
rmgui_input_result_t controls_gallery_event(unsigned kind, rmgui_rect_t, const rmgui_input_t *);
void controls_gallery_paint(unsigned kind, rmgui_target_t *, int prepare, rmgui_rect_t, rmgui_rect_t);

/*
 * An exhibit node: node_append of `node` under `parent` (-1: root) with role
 * ROLE_EXHIBIT and page-local cell id `cell`, so the page's paint and event
 * hooks receive it. 0, or -1 when the tree refused the node.
 */
int exhibit_node(const rmgui_layout_node_t *node, int parent, int cell, size_t *out_index);
/*
 * The status band's input line (rmgui_showcase_input.c). note_event: an
 * element (or the Settings window's chrome) is about to receive `in`; the
 * line starts describing it, adds its kind to this frame's trail, and has no
 * result until the receiver's caller reports one. note_result: what
 * `element` (static storage, e.g. "BUTTON", "scroll-y") made of that event;
 * the line names r.kind. Call it from the code that called the element's
 * input function.
 */
void note_event(const rmgui_input_t *in);
void note_result(const char *element, rmgui_input_result_t r);
/*
 * Copy `text[0, length)` to the showcase clipboard: 0, or -1 (clipboard
 * unchanged) when text is NULL or length >= RMGUI_SHOWCASE_CLIPBOARD_CAP.
 */
int showcase_copy(const char *text, size_t length);
/*
 * Publish one hotspot of the live page: `kind` and `label` have static
 * storage (or live until the next frame), `rect` is arranged geometry. 0, or
 * -1 with a diagnostic when RMGUI_SHOWCASE_MAX_HOTSPOTS is full (the frame
 * then fails).
 */
int push_hotspot(const char *kind, const char *label, int page, rmgui_rect_t rect);

/*
 * The Settings window (rmgui_showcase_settings.c). Its state outlives page
 * switches and rebuilds.
 *   settings_build     appends the window under the root LAYER `root_layer`
 *                      when it shows (build_page calls it right after the
 *                      page VBOX, before the page body); 0, or -1 refused;
 *   settings_pointer   sees every pointer event first while the window
 *                      shows; 1 when the window consumed it (move, resize,
 *                      controls, and the inspector list's wheel and
 *                      scrollbar). Other events on the window's content fall
 *                      through (0) to the host router, which routes the
 *                      inspector's nodes like any other;
 *   settings_paint     paints ROLE_SETTINGS node `index` (the chrome);
 *   settings_toggle    the top-bar button: closed -> open, open -> closed,
 *                      minimized -> restored; marks the structure dirty;
 *   settings_clamp     keeps the frame inside a surface_w x surface_h sheet;
 *   settings_is_open   1 while open and not minimized (the inspector shows);
 *   settings_is_shown  1 while open, minimized or not (the button is SELECTED);
 *   settings_hotspots  publishes the window's named targets (push_hotspot);
 *   settings_reveal_focus  after an arrangement: when the focus moved onto
 *                      a row of the inspector's list since the last call,
 *                      scrolls that row and the nearest row on each side
 *                      that takes the focus into the viewport; 1 when the
 *                      offset changed (the caller arranges again), else 0;
 *   settings_prepare_traversal  before Tab: reveals the focused list row
 *                      and its neighbours if a wheel hid them, then arranges
 *                      so focus_traverse sees the next stop; 0, or -1 on
 *                      an arrangement failure;
 *   settings_line      the SETTINGS receipt body (static storage).
 */
int  settings_build(int root_layer);
int  settings_pointer(const rmgui_input_t *in);
void settings_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node);
void settings_toggle(void);
void settings_clamp(int surface_w, int surface_h);
/* The window's frame, held in device px, carried from scale `from_percent`
 * to `to_percent`; a drag in flight is dropped. */
void settings_rescale(int from_percent, int to_percent);
int  settings_is_open(void);
/* The Settings window's node while its title bar is being dragged (the
 * window is lifted), else -1. */
int  settings_lifted_node(void);
int  settings_is_shown(void);
int  settings_hotspots(void);
int  settings_reveal_focus(void);
int  settings_prepare_traversal(void);
const char *settings_line(void);
/* A report sweep preserves navigation and Settings state without live input. */
extern int showcase_report_running;
void settings_report_checkpoint(int restore);
/*
 * The Settings window's choice rows, the INTERFACE tab's content, each a
 * library dropdown: Colour scheme lists rmgui_style_scheme_name of every
 * scheme, Interface font the generic classes, and each class's font row
 * every font of the font table by its readable name.
 *   settings_choices_build   appends every row, in settings_choice_t order,
 *                            under the column `column`; 0, or -1 refused;
 *   settings_choices_w       the narrowest column holding every row;
 *   settings_choice_h        the tallest row;
 *   settings_choice_reset    closes the dropdown and selects the value in
 *                            force, keeping the focus it holds;
 *   settings_choice_sync     settings_choice_reset, unless the dropdown is
 *                            closed on the value in force already;
 *   settings_choice_deliver  one event to the dropdown (TARGET_CHOICE +
 *                            choice); a picked option installs it;
 *   settings_choice_paint    paints a ROLE_CHOICE or ROLE_CHOICE_OPTION node.
 */
int  settings_choices_build(int column);
int  settings_choices_w(void);
int  settings_choice_h(void);
void settings_choice_reset(settings_choice_t choice);
void settings_choice_sync(settings_choice_t choice);
rmgui_input_result_t settings_choice_deliver(settings_choice_t choice,
                                             const rmgui_input_t *in);
void settings_choice_paint(rmgui_target_t *target, int prepare, const node_role_t *role,
                           const rmgui_layout_snapshot_node_t *node);

/* The desktop (rmgui_showcase_desktop.c), shown on the WINDOW_FRAME class
 * page: desktop_build appends its readout under `readout_parent` and the
 * desktop under `desktop_parent` (0, or -1 refused); desktop_paint paints
 * its ROLE_EXHIBIT nodes, desktop_event routes the pointer events aimed at
 * them (1 when consumed), desktop_hotspots publishes the desktop's named
 * targets (0, or -1 when a push was refused) and desktop_advance steps the
 * lift of every window a title drag holds or let go by dt_ms of the
 * showcase clock (1 while one moves, else 0). */
int  desktop_build(int readout_parent, int desktop_parent);
/* Prepare period desktop art after layout, before any painting or borrowing. */
int desktop_prepare(void);
/* Release desktop-local state and art outside a frame. Repeatable. */
void desktop_reset(void);
/* Nonzero only for active Tiger/Vista Desktop Environment shells, never the WINDOW exhibit. */
int desktop_period_active(void);
/* Desktop Environment painters accept partial damage clips. */
int desktop_clip_safe(size_t index);
/* Glass damage includes forward dependencies; CPU repaint borrows a saved halo. */
rmgui_rect_t desktop_damage_clip(rmgui_rect_t rect);
/* The region a repaint of rect paints: rect with the glass halo it reads. */
rmgui_rect_t desktop_damage_work(rmgui_rect_t rect);
rmgui_rect_t desktop_damage_begin(rmgui_rect_t rect);
void desktop_damage_end(rmgui_rect_t rect, rmgui_rect_t work);
void desktop_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node);
void desktop_paint_window(rmgui_target_t *target, int prepare, int id, rmgui_rect_t clip);
/* Invalidate retained client pixels without changing desktop state. */
void desktop_clients_invalidate(void);
/* Bypass retained client pixels for an independent whole-repaint oracle. */
void desktop_clients_uncached(int enabled);
int  desktop_event(size_t index, const rmgui_input_t *in);
int  desktop_hotspots(void);
unsigned desktop_advance(uint16_t dt_ms);

/* Desktop Environment shares the desktop engine; icon ids are globe, volume, bell, bug,
 * gear. Hover is -1 off a slot; keyboard slot focus is a hover equivalent. */
int desktop_is_taskbar(void);
int desktop_taskbar_hover(void);
/* Load retained large meshes and reserve painter scratch for the current scale. */
int taskbar_mesh_prepare(void);
int taskbar_icon_size(void);
/* Add delta to the retained notification count, saturating at 0 and 99. */
void taskbar_notifications_change(int delta);
int taskbar_notification_count(void);
void taskbar_icon_paint(rmgui_target_t *target, int prepare, int icon, rmgui_rect_t rect, rmgui_rect_t clip,
                       int minimized, int active, int hovered,
                       const rmgui_style_resolved_t *window,
                       const rmgui_desktop_style_resolved_t *desktop);
/* A client's independent retained mesh, positioned relative to its surface. */
typedef struct {
    int present, icon, minimized, active, hovered;
    rmgui_rect_t rect;
    rmgui_style_resolved_t window;
    rmgui_desktop_style_resolved_t desktop;
} taskbar_client_icon_t;
/* Capture a declaration instead of painting it; NULL ends capture. */
void taskbar_client_icon_capture(taskbar_client_icon_t *icon, rmgui_rect_t origin);
/* Composite the retained mesh, preserving native per-frame insertions. */
void taskbar_client_icon_paint(rmgui_target_t *target, const taskbar_client_icon_t *icon,
    rmgui_rect_t origin, rmgui_rect_t clip);


/* The DOCKING page (rmgui_showcase_page_docking.c): 1 while its canvas holds
 * a press, so pointer_leave keeps the press for the host's capture. */
int docking_pointer_capture(void);
/* Release SHAPES masks after all layout queries at showcase shutdown. */
void shapes_shutdown(void);

/* The IMAGES page (rmgui_showcase_page_images.c): releases the framebuffers
 * it decoded and the masks its nodes' `shape` fields point at. Called once
 * by rmgui_showcase_shutdown, after which no snapshot is queried. */
void images_release(void);
/* The IMAGE FORMATS page retains its immutable decoded artwork until shutdown. */
void image_formats_release(void);

/* Release taskbar model atlases and scratch, and reset its retained controls
 * at showcase shutdown. Page switches retain size, selection and count. */
void taskbar_shutdown(void);
/* Invalidate the bounded mesh insertion list before a frame or full repaint. */
void taskbar_mesh_frame_begin(void);
/* Publish straight-alpha pixels only after all CPU overlays have painted. */
void taskbar_mesh_frame_end(void);

/* The tables, each defined once beside its owner. */
extern const class_row_t CLASSES[RMGUI_STYLE_CLASS_COUNT];
extern const page_row_t PAGES[RMGUI_SHOWCASE_PAGE_COUNT];
extern const kind_row_t KIND_ROWS[RMGUI_LAYOUT_NODE_KIND_COUNT];
extern const kernel_demo_t KERNEL_DEMOS[];

/* rmgui_showcase.c */
uint64_t node_id(unsigned tag, unsigned index);
void node_init(rmgui_layout_node_t *node, uint64_t id, rmgui_layout_node_kind_t kind);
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
int rect_inside(rmgui_rect_t inner, rmgui_rect_t outer);
int rect_contains(rmgui_rect_t r, int x, int y);
/* `device` px at scale `from_percent` in device px at scale `to_percent`
 * (both > 0), rounded half away from zero. */
int rescale_px(int device, int from_percent, int to_percent);
rmgui_rect_t top_half(rmgui_rect_t r);
rmgui_rect_t bottom_half(rmgui_rect_t r);
const char *page_label_of(int page);
int page_is_class(int page);
rmgui_style_class_t page_class(int page);
int playground_active(void);
int group_count_of(int page);
void emit_value(const char *event, const char *fmt, ...);
int resolve(rmgui_style_class_t class_id, rmgui_style_states_t states,
            rmgui_style_resolved_t *out);
/* Apply the selected caption arrangement and skinned inactive-window state. */
void showcase_window_style(rmgui_style_resolved_t *rs);
/* Active-skin geometry shared by ordinary showcase window consumers. */
int showcase_window_arrange(const rmgui_style_resolved_t *style, rmgui_rect_t frame,
                            int title_width, unsigned flags, int maximized,
                            rmgui_window_frame_window_t *out);
/* Minimum size under the identical active-skin geometry. Invalid input yields zero. */
rmgui_size_t showcase_window_measure(const rmgui_style_resolved_t *style,
                                     int title_width, rmgui_size_t content, unsigned flags);
/* Effective default/installed scrollbar metrics; explicit exhibit styles pass through. */
const rmgui_style_snapshot_t *showcase_scroll_style(const rmgui_style_snapshot_t *style);
/* Paint host-owned chrome through the installed binding; 0 keeps the
 * original painter responsible for every pixel. */
static inline int showcase_skin_paint(rmgui_target_t *destination, int prepare,
                                      rmgui_style_class_t class_id,
                                      rmgui_skin_target_t target,
                                      rmgui_skin_part_t part,
                                      rmgui_style_states_t states,
                                      rmgui_rect_t rect, rmgui_rect_t clip)
{
    rmgui_style_resolved_t rs;
    if (resolve(class_id, states, &rs) != 0)
        return 0;
    return showcase_rmgui_skin_paint(destination, prepare, &rs, target, part, states, rect, clip,
                            rs.skin_origin_x, rs.skin_origin_y);
}
/* Repaint only a panel's one-device-pixel perimeter after authored content. */
void showcase_skin_panel_edges(rmgui_target_t *target, int prepare,
                               const rmgui_style_resolved_t *rs,
                               const rmgui_layout_snapshot_node_t *node);
int init_group_tabs(void);
/* A strip of `count` tabs whose ids are node_id(tag, base + i), selecting
 * `selected`; 0, or -1 when rmgui_tab_init refused it. */
int init_strip(rmgui_tab_t *strip, unsigned tag, unsigned base, size_t count,
               size_t selected);
/* How many fonts the font table holds; rows are numbered from 0. */
size_t font_count(void);
/* The readable name of font `font` ("Noto Sans Mono"); "" out of range. Its
 * kebab spelling is rmgui_showcase_font_name's. */
const char *font_label(size_t font);
/*
 * Put `interface` and `assignment` (a font table row per class) in force.
 * When the interface class's font changes, g.font is re-initialized in place
 * from that font's regular variant, and every measurement the layout, the
 * window chrome and the fields took with the previous font is retaken. Any
 * change marks the tree for a rebuild; a changed assignment also advances
 * g.font_generation, so pages holding font instances refresh them. 0; or -1
 * with the diagnostic set and nothing changed when the new interface font
 * cannot be read or rmgui_font_init refuses it. Should the previous font then
 * not reinstall either (its bytes are the ones rmgui_font_init accepted, so
 * its contract rules that out), the surface is unusable: g.ready is cleared.
 */
int install_fonts(font_class_t interface,
                  const uint8_t assignment[FONT_CLASS_COUNT]);
/*
 * The bytes of the file `variant` of the font assigned to `cls` resolves to
 * (the font's regular file when it has no such variant), read on the first
 * successful call into process-lifetime memory that every font instance of
 * the host borrows, and *length set. NULL, *length unchanged and the
 * diagnostic naming the file set when the file cannot be read.
 */
const unsigned char *class_font_bytes(font_class_t cls, font_variant_t variant,
                                      size_t *length);

/* rmgui_showcase_vars.c */
size_t group_fields(int page, int group,
                    const rmgui_style_field_t **out, size_t cap);
/* The INTERFACE group of page `page` (0 <= page < RMGUI_SHOWCASE_PAGE_COUNT):
 * its last group. */
int interface_group(int page);
/* The tab label of group `group` of page `page`; "" out of range. */
const char *group_label_at(int page, int group);
/* group_label_at of the live page while the playground is active, else "". */
const char *group_label_of(int group);
rmgui_var_kind_t var_kind_of(const rmgui_style_field_t *row);
const char *text_style_name_of(int value);
int field_moves_a_pixel(const rmgui_style_snapshot_t *style,
                        const rmgui_style_field_t *row);
/* The title of the section a schema row is listed under; static storage.
 * Rows of one title are contiguous in group_fields order. */
const char *field_section_title(const rmgui_style_field_t *row);
/* 0 for a dependent row while the row controlling it is 0 in `style`. */
int field_is_enabled(const rmgui_style_snapshot_t *style,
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
/* Recolour the installed declaration, and the one RESET restores, with
 * `scheme`; 0, or -1 (nothing changes) when it is refused. */
int install_scheme(rmgui_style_scheme_t scheme);
/* 1 when a colour of the installed declaration is not `g.scheme`'s. */
int scheme_modified(void);
/*
 * The declaration the showcase starts with, which RESET restores until a
 * declaration is loaded: the builtin with authored interaction motion on
 * every interactive class (the playful preset), decoded from KDL over the
 * builtin. install_preset installs it as generation 1; 0, or -1 with the
 * diagnostic set when it does not decode or validate. preset_declaration is
 * the decoded preset once installed.
 */
int install_preset(void);
const rmgui_style_snapshot_t *preset_declaration(void);
/*
 * The sidecar (g.assets). assets_reset starts it empty with the builtin
 * DEFAULT palette mapping: 0, or -1 when that mapping is refused.
 * assets_ref_count is how many of the eleven root colours `refs` binds to a
 * palette slot or role; assets_active is 1 when the installed declaration
 * binds any or declares skins, which is exactly when export must use the
 * asset codec to keep them.
 *
 * assets_image_add registers a borrowed sheet under `name` (lowercase
 * kebab-case without a library length limit, replacing an earlier
 * sheet of that name): 0, or -1 when the name is invalid or the table is
 * full. `name` and the sheet's header and pixels must stay alive until
 * assets_unbind. assets_bind binds the declared skins to the registered
 * sheets: 0 and assets_binding() is then the table every resolve() consults;
 * -1 with the diagnostic set and no binding when a declared sheet is missing
 * or invalid. A document that declares no skins binds nothing and returns 0.
 * Registering a sheet outdates the binding until the next assets_bind.
 * assets_unbind drops the binding and every registered sheet, and must run
 * before the owner frees one. assets_binding is NULL while nothing is bound.
 */
int assets_reset(void);
int assets_ref_count(const rmgui_style_palette_refs_t *refs);
int assets_active(void);
int assets_image_add(const char *name, const rmgui_fb_t *sheet);
int assets_bind(void);
void assets_unbind(void);
const rmgui_skin_binding_t *assets_binding(void);
/* Shared procedural artwork and run-lifetime global skin installation. */
/* A preferred palette is applied once only when skin selection changes.
 * COUNT means no preference: preserve the user's current scheme. */
typedef struct {
    const char *name;
    rmgui_style_scheme_t default_scheme;
} showcase_skin_descriptor_t;
extern const showcase_skin_descriptor_t SHOWCASE_SKINS[];
/* Settings/CLI skin-selection action: install the selected skin and, only on
 * a change of skin, its preferred scheme as one transaction. Later scheme
 * choices persist until another skin change. Return 0/-1; failure preserves
 * the prior skin/style/art and reports a diagnostic. No host OS effects. */
int settings_select_skin(int skin);
int install_skin(int skin);
int skins_import_candidate(const rmgui_style_snapshot_t *candidate,
                           const rmgui_skin_set_t *declarations);
void skins_shutdown(void);
/* The frame's bounded skin cache scope; restore the returned scope afterward. */
rmgui_skin_cache_t *skins_cache_begin(void);
void skins_cache_clear(void);
/* Regenerate the selected provider skin's artwork for g.scale_percent. On
 * refusal the previous artwork stays installed and a diagnostic is noted. */
void skins_rescale(void);
/* 1 when `text` decodes, with the active palette, as a complete schema-2 or
 * schema-3 declaration (role references and skins included); nothing is
 * installed or changed. The paste path asks it before routing text to a
 * control. */
int style_text_decodes(const char *text, size_t length);

/* rmgui_showcase_pages.c */
int build_page(void);
/* 1 when the status band's height is no longer status_band_h of the page's
 * inner width (its first line or the diagnostic changed): the tree is
 * stale. */
int status_band_stale(void);

/* rmgui_showcase_classes.c */
extern const char *const DROPDOWN_LABELS[DROPDOWN_OPTIONS];
extern const char *const LIST_LABELS[LIST_ROWS];
extern const char *const PANEL_LABELS[PANEL_TABS];
extern const char *const DENSITY_LABELS[RADIO_OPTIONS];
void reset_live_elements(void);
void apply_live_disabled(void);
/* The live slider as its thumb is painted: g.slider over a finer range
 * whose value is where a key's or a track press's glide has the thumb;
 * the same thumb rect as g.slider once the glide has finished. */
rmgui_slider_t slider_shown(void);
/* The class of the live specimen, RMGUI_STYLE_CLASS_COUNT when none. */
rmgui_style_class_t live_class(void);
/* The caret argument the live field is painted with: SHOWN while it holds
 * the focus and the caret is on its visible blink phase. */
rmgui_field_caret_t live_field_caret(void);
/* The live field's text on one line, as receipts and emitted values print
 * it: a backslash and a line break escaped as \\ and \n. A static buffer
 * each call rewrites. */
const char *live_field_text(void);
/* One event to a class-page element target (LIVE, PANEL_STRIP, DENSITY,
 * LIST) and the page's response; other targets return a zero result. */
rmgui_input_result_t class_deliver(target_t target, const rmgui_input_t *in);
/* A completed activation of specimen `slot` the element does not own (a
 * panel tab reached by the keyboard). */
void class_activate(int slot);
void class_paint_specimen(rmgui_target_t *target, int prepare, int slot, const rmgui_specimen_t *spec,
                          const rmgui_style_resolved_t *rs,
                          const rmgui_layout_snapshot_node_t *node);
/*
 * The CHART class's static SPEC specimen under `parent`: a FIXED cell of
 * `w` x `h` device px painted by the chart painters (rmgui_showcase_
 * specimens.c's mini plot and grouped bar), so the class hosts a real
 * specimen on the CHARTS page. 0, or -1 when the tree refused the node.
 */
int add_chart_specimen(int parent, int w, int h);
/* Register a page-painted exhibit node as a static class specimen. Its page
 * retains painting/input ownership; out_index receives its arranged node. */
int add_painted_specimen(int parent, rmgui_layout_node_t *node, int cell,
                         rmgui_style_class_t class_id, size_t *out_index);
/* Sample the standalone SCROLL pane's track and stroke from its layout. */
void scrollbar_specimen_sample(rmgui_specimen_t *spec,
                                const rmgui_style_resolved_t *rs);
/* The panel under the three-tab strip, then that strip's shelf (the panel
 * paints after the strip's tabs). */
void class_paint_panel(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                       const rmgui_style_snapshot_t *style);

/* rmgui_showcase_inspector.c */
/*
 * The inspector column under `parent`: the group strip, the open tab's rows
 * in one scrolled list, and the RESET / EXPORT actions; 0, or -1 refused
 * (a group with more rows than RMGUI_SHOWCASE_MAX_VARIABLES sets the
 * diagnostic).
 */
int add_inspector(int parent);
/* The live scroll state of the inspector's list; NULL while it is not in
 * the tree. */
rmgui_scroll_t *inspector_scroll_state(void);
/* How a section lays its children out: label and controls cells in two
 * grid columns, the controls column taking the leftover width (FILL) or its
 * widest cell's (FIT), or one stacked column. */
typedef enum { SECTION_GRID_FILL, SECTION_GRID_FIT, SECTION_STACK } section_kind_t;
/* Appends a section holding rows first_row.. under the list column `parent`
 * and records it in g.sections; *out_index is its container. 0, or -1
 * refused. `title` has static storage; NULL makes the section untitled. */
int inspector_section_add(int parent, const char *title, section_kind_t kind,
                          int first_row, size_t *out_index);
/* The record the list's sections are measured and painted from, and the
 * title placement the installed WINDOW template asks of its own titles. */
int inspector_section_style(rmgui_style_resolved_t *rs);
rmgui_section_title_t inspector_section_align(void);
/* The section zellige for record `rs`: one cell in the record's text ink at
 * a few percent alpha, so it reads as a texture of the face under every
 * scheme. NULL when it could not be rendered. */
const rmgui_fb_t *inspector_section_tile(const rmgui_style_resolved_t *rs);
/* The background of the box `rs` paints: the shape the section zellige is
 * laid through, so it reaches the border and follows rounded corners. NULL
 * when it could not be taken. */
const rmgui_mask_nine_t *inspector_section_ground(const rmgui_style_resolved_t *rs);
/* What a section adds around its content: both side insets; and the title,
 * both edge insets and the gap to the next section. */
int inspector_section_chrome_w(void);
int inspector_section_chrome_h(void);

/* rmgui_showcase_kernel.c */
int add_kernel_body(int sheet);
/* The pointer-probe cell's painter (KERNEL_PAGE's paint hook). */
void kernel_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node,
                  int cell);

/* rmgui_showcase_specimens.c */
rmgui_style_states_t live_states(void);
rmgui_rect_t menu_live_rect(void);
/* The CHART class's specimen face: the fixture painted with the chart
 * painters over the specimen's rect. */
void chart_specimen_paint(rmgui_target_t *target, int prepare, rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                          rmgui_rect_t r, rmgui_rect_t clip);
void refresh_specimens(const rmgui_style_snapshot_t *style);
void refresh_variable_geometry(void);
void refresh_bands(void);
int collect_hotspots(void);

/* rmgui_showcase_paint.c */
/* The status band's height at `width`: STATUS_H, or taller when the first
 * line as it reads now wraps into more rows than the band leaves it above the
 * diagnostic (while there is one) and the input line. */
int status_band_h(int width);
/*
 * One painted text line that spells names from the name tables. A name is
 * recorded as exhibited only when shown_line_paint paints its whole glyph
 * span: inside r, clip and the sheet, with the whole line box. A name
 * appended past the text capacity or past SHOWN_LINE_NAMES is shown as far as
 * it fits and never recorded. Zero-initialise before the first append.
 */
#define SHOWN_LINE_NAMES 40
typedef struct {
    char text[RMGUI_SHOWCASE_LINE_CAP];
    size_t used; /* bytes appended; past the capacity once truncated */
    int name_count;
    struct {
        size_t start, end;      /* text[start, end) spells it */
        const char *identifier; /* the name table's full spelling */
    } names[SHOWN_LINE_NAMES];
} shown_line_t;
/* printf onto the end of line->text; a line that runs out of room stays
 * truncated and terminated. */
void shown_line_printf(shown_line_t *line, const char *fmt, ...);
/* Append the name of `value` in `table` less its first `prefix` bytes; "?"
 * (never recorded) when `value` is not in the table. */
void shown_line_name(shown_line_t *line, const named_t *table, size_t count,
                     int value, size_t prefix);
/* Paint line->text at body_px() with its line box's top-left at (x, y),
 * writing only pixels inside r and clip, then record every name it painted
 * whole. */
void shown_line_paint(rmgui_target_t *target, int prepare, const shown_line_t *line, rmgui_rect_t r,
                      rmgui_rect_t clip, int x, int y, rmgui_color_t color);
rmgui_field_metrics_t entry_metrics(const rmgui_style_resolved_t *rs, const rmgui_field_t *entry);
int entry_layout(const rmgui_layout_snapshot_node_t *node,
                 const rmgui_style_resolved_t *rs, const rmgui_field_t *entry,
                 rmgui_field_layout_t *layout);
/* 1 on the caret's visible blink phase, a function of the showcase clock. */
int caret_is_visible(void);
/* The ms until the caret's next blink phase while an entry holding the
 * focus paints one (the live field, an inspector value being typed); 0 when
 * none does. */
unsigned caret_wake(void);
/* One editable field painted over its retained layout; `focused` shows the
 * caret on its blink phase. */
void paint_entry(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                 const rmgui_style_resolved_t *rs, const rmgui_field_t *entry,
                 rmgui_field_layout_t *layout, int focused);
/*
 * Damage. A frame repaints only the pixels that changed since the last
 * frame painted. Between frames a state change the frame cannot read back
 * asks for the whole sheet; the frame reads back the rest itself:
 *   damage_full   the next frame repaints the whole sheet: the answer for
 *                 every change paint_frame does not read back;
 *   node_clip     node `index`'s arranged clip. While a paint repaints part
 *                 of the sheet the published snapshot's clips are narrowed
 *                 to it; this is the clip before that;
 *   paint_frame   after arrangement and refresh: paints the whole sheet off
 *                 the eight class pages, and on them after damage_full, the
 *                 first paint, a rebuild, or a changed arrangement, page,
 *                 group, scale, declaration, font, edit count, export,
 *                 import, diagnostic, DISABLED toggle, inspector entry,
 *                 strip record or ROLE_TEXT text, or a live change under an
 *                 open overlay or a caret blink off the live field;
 *                 otherwise the bounding rect of the live set (the live
 *                 specimen, the state label, the emissions, every exhibit
 *                 cell and the status band) when a live element record, the
 *                 input line, the emissions, the caret epoch, the live
 *                 field's glyph motion or its caret's blink phase changed,
 *                 and of every anim visual that changes (anim_damage_ahead),
 *                 grown until it cuts no specimen, exhibit cell, Settings
 *                 node or carried visual it meets; nothing when that is
 *                 empty. Pixels outside what it paints are left as they are
 *                 and equal a whole-sheet paint's; a paint whose anim damage
 *                 (anim_damage_take, anim_damage_whole) is not inside what
 *                 it painted is painted again whole. g.frame_damage is what
 *                 it painted;
 *   paint_whole   paints the whole sheet from the state the last
 *                 paint_frame read, leaving what it read as it was.
 */
void damage_full(void);
rmgui_rect_t node_clip(size_t index);
void paint_frame(const rmgui_style_snapshot_t *style);
void paint_whole(const rmgui_style_snapshot_t *style);
/* Add a device-pixel repaint region without requesting a whole-sheet repaint. */
void damage_rect(rmgui_rect_t rect);
void paint_pattern(void);
/* Record the arranged full frame without sealing or committing. Requires a
 * ready host and an open record target matching its framebuffer dimensions. */
void showcase_target_record(rmgui_target_t *target);
/* showcase_target_record() and rmgui_showcase_target_prepare() of only the
 * nodes a repaint of `damage` paints, clipped to it. */
void showcase_target_record_region(rmgui_target_t *target, rmgui_rect_t damage);
int showcase_target_prepare_region(rmgui_target_t *target, rmgui_rect_t damage);
/* Seal/submit a matching recorded frame; commit host generation/damage only
 * after successful replay. Failed streams release resources without painting. */
int showcase_target_submit(rmgui_target_t *target, void *scratch, size_t capacity);
/* Paint `scroll` as every scroll pane of the sheet has always painted: the
 * builtin SCROLLBAR geometry, the panel, border and border_strong tokens of
 * `style` as track, outline and thumb. NULL `scroll` paints nothing. */
void paint_scroll_default(rmgui_target_t *target, int prepare, const rmgui_scroll_t *scroll, rmgui_rect_t clip,
                          const rmgui_style_snapshot_t *style);

/*
 * rmgui_showcase_anim.c. The motion store: elements whose authored motion
 * is in flight, keyed by node id.
 *   anim_sync         holds every element's levels as the input state says
 *                     (hover, press, the Settings window's title drag),
 *                     and a lifted element's lean, taking and releasing
 *                     slots; idempotent;
 *   anim_advance      anim_sync, then steps every slot by dt_ms of the
 *                     showcase clock; 1 while a slot still moves, else 0;
 *   anim_refuse       the refusal shake of node `index` (a disabled element
 *                     refused a press); index < 0 or a node without motion:
 *                     no-op;
 *   anim_paint_begin  before painting node `index`: sets the paint up
 *                     through the element's visual; anim_paint_end after
 *                     it; the Settings window's node opens a group that
 *                     anim_group_end closes, called where its overlay tree
 *                     ends (the next overlay's root, the end of paint).
 *                     Every visual is bounded by node_clip, and every
 *                     composite and glow is kept inside g.paint_damage too;
 *   anim_glows_under  after node `root` painted (anim_paint_end): casts the
 *                     hover glow of every element whose visual root it is,
 *                     beneath everything its subtree paints next;
 *   anim_lift_*       an element page code paints itself that lifts while
 *                     the pointer drags it (the WINDOW page's desktop
 *                     windows): anim_lift_hold sets whether it is lifted
 *                     (its arranged rect at the grab gives the lean's
 *                     pivot) and feeds the pointer's travel to its lean,
 *                     after every pointer event; anim_lift_step steps it
 *                     by dt_ms of the showcase clock, 1 while it moves,
 *                     and drops it (layer freed) once at rest and let go;
 *                     anim_lift_visual is its lift of class `class_id`, its
 *                     shadow following the corners the class's painter draws
 *                     (rmgui_style_resolved_t.corner_radius), plus the lean
 *                     as `*t` and `*shadow` (identity and a non-casting
 *                     shadow when at rest), its
 *                     RMGUI_ELEMENT_MOTION_VISUAL_ flags; anim_lift_open
 *                     opens that visual over the element arranged at
 *                     `rect`, kept inside `clip`: the painters that follow
 *                     draw at `rect` into g.fb and anim_lift_close puts
 *                     them on the sheet. 0, or -1 when the element is to be
 *                     painted plainly (no close then needed); never inside
 *                     another open lift;
 *   anim_frame_done   after paint: records the frame's visuals for
 *                     anim_damage_take; scratch capacity is held until reset;
 *   anim_damage_take  between frames: the damage of every visual (an
 *                     element's scale, lean, lift, shake, shadow or glow;
 *                     a page-painted lift) that began, changed, moved or
 *                     ended in the frames painted since the last call, as
 *                     one rect in *out holding every sheet pixel such a
 *                     visual wrote in either frame it changed between. A
 *                     visual is unchanged when it has the same mode,
 *                     arranged rect, transform, shadow and bounds. 1 with
 *                     the rect; 0 (*out empty) when no visual's pixels
 *                     changed; -1 (*out the whole sheet) when unknown: the
 *                     first call, after a size change or anim_reset, or
 *                     when one frame painted more visuals than are
 *                     recorded. Any other pixel that changes (the sheet
 *                     beneath a visual, an element's own pixels) is the
 *                     caller's damage;
 *   anim_damage_ahead between frames, after arrangement and anim_sync, with
 *                     *damage the caller's damage for the next paint: joins
 *                     into it every visual of a slot the next paint records
 *                     differently from the last paint (both bounds), then
 *                     the whole bounds of every visual that carries its
 *                     element (a surface or moved paint) it meets, until it
 *                     cuts none. What it cannot foresee (a glow or element
 *                     inside a staged paint, a store that falls back)
 *                     anim_damage_take reports after the paint. 1 when
 *                     *damage is not empty, 0 when it is, -1 (*damage the
 *                     whole sheet) when anim_damage_take would report
 *                     unknown or the last paint painted a lift;
 *   anim_damage_whole after anim_frame_done: 1 when no visual of the frame
 *                     just painted that carries its element is cut by
 *                     `damage`, else 0;
 *   anim_reset        releases every slot and the scratch.
 */
void anim_sync(void);
unsigned anim_advance(uint16_t dt_ms);
void anim_refuse(int index);
void anim_paint_begin(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node);
void anim_paint_end(rmgui_target_t *target, int prepare);
void anim_group_end(rmgui_target_t *target, int prepare);
void anim_glows_under(rmgui_target_t *target, int prepare, size_t root);
/* Captures the backdrop beneath an open staged surface, or the target otherwise.
 * rect lies inside target; out is a distinct framebuffer of rect.w by rect.h.
 * Returns one for an imported recorded capture, zero for a local capture. */
int anim_capture_backdrop(rmgui_target_t *target, rmgui_rect_t rect, rmgui_fb_t *out);
/* A lifted element's lean (rmgui_element_sway_*), by at most the Settings
 * window's angle about the point where the drag grabbed it. */
typedef struct {
    rmgui_element_sway_t sway;
    int swaying;          /* 1 from the lift's grab to its drop */
    int sway_x;           /* the pointer's x at the sway's last sample */
    int pivot_x, pivot_y; /* the grab point from the element's centre, px */
} anim_lean_t;
/* One page-painted lift; zero-initialised is at rest. */
typedef struct {
    rmgui_element_motion_t motion;
    anim_lean_t lean;
    rmgui_layer_t layer;
    rmgui_rect_t rect;
    rmgui_style_class_t class_id;
    int live; /* motion and lean hold state: lifted, or not yet at rest */
} anim_lift_t;
void anim_lift_hold(anim_lift_t *lift, rmgui_style_class_t class_id, int lifted,
                    rmgui_rect_t rect);
unsigned anim_lift_step(anim_lift_t *lift, rmgui_style_class_t class_id, uint16_t dt_ms);
unsigned anim_lift_visual(const anim_lift_t *lift, rmgui_style_class_t class_id,
                          rmgui_layer_transform_t *t, rmgui_layer_shadow_t *shadow);
int anim_lift_open(rmgui_target_t *target, int prepare, anim_lift_t *lift, rmgui_style_class_t class_id, rmgui_rect_t rect,
                   rmgui_rect_t clip);
void anim_lift_close(rmgui_target_t *target, int prepare);
void anim_frame_done(void);
int anim_damage_take(rmgui_rect_t *out);
int anim_damage_ahead(rmgui_rect_t *damage);
int anim_damage_whole(rmgui_rect_t damage);
void anim_reset(void);

/* rmgui_showcase_input.c */
int interactive_at(int x, int y);
/* After a rebuild (and restore of the focus by id): the elements hear whether
 * they still hold the focus and pointer ownership is re-found from the
 * retained pointer position; the input line records neither. */
void input_rebuilt(void);
/* The arranged rect of node `index`; empty when it is not published. */
rmgui_rect_t node_rect(size_t index);
/* The arranged rects of one multi-part element, part i at parts[i]: nodes of
 * `role` indexed by role.page, or specimens of `purpose` by their index;
 * parts not on the page stay empty. */
void part_rects(role_kind_t role, spec_purpose_t purpose, rmgui_rect_t *parts,
                size_t count);
rmgui_input_t pointer_event(rmgui_input_kind_t kind, int x, int y);
/*
 * Offers the host-painted pane `scroll`, painted in node `index`, to
 * middle-button panning for the current frame: a middle press whose
 * frontmost node under the pointer is `index` (or inside it) drags `scroll`.
 * Called from a page's hotspots hook, every frame the pane is shown; the
 * offer lapses at the next frame. `scroll` must be static storage. 0, or -1
 * when PAN_OFFER_CAP panes were already offered this frame.
 */
#define PAN_OFFER_CAP 4
int pan_offer(size_t index, rmgui_scroll_t *scroll);

#endif /* RMGUI_SHOWCASE_INTERNAL_H */
