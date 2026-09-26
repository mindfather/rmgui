/*
 * rmgui_showcase_page_document.c — the DOCUMENT exhibit page: an article set
 * in the serif and sans-serif font classes by one greedy line breaker over
 * (face, text) spans, and a C listing in the mono class whose tokens take the
 * colour rmgui_style_scheme_syntax gives their role under the active scheme,
 * with a legend of every role. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 *
 * The layout kernel measures text with one font, so both panes are
 * host-painted cells, each scrolled by an rmgui_scroll_t this file owns (bar,
 * wheel and thumb drag through rmgui_scroll_input). The panes draw with font
 * instances of their own, independent of the interface font g.font, each a
 * class in one variant, loaded from the font assigned to that class: they
 * live while this page does, initialized when the page is built (again when
 * the assignment changes) and finalized when it is left. The article is
 * broken again whenever the page is built or the prose pane's text width
 * changes.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Page-local cell ids of the page's ROLE_EXHIBIT nodes. A pane's cell id is
 * its index in `panes`; its readout is CELL_READOUT + that index. */
enum {
    CELL_PROSE,
    CELL_CODE,
    PANE_COUNT,
    CELL_READOUT = PANE_COUNT,
    CELL_COUNT_ENTRY = CELL_READOUT + PANE_COUNT,
    /* Legend entry of role r: CELL_ROLE_BASE + r. */
    CELL_ROLE_BASE = 16,
    /* Container ids start here: node_id(TAG_EXHIBIT, BOX_BASE + n). */
    BOX_BASE = 64
};

#define PANE_PAD 10
#define PROSE_FLEX 2
#define CODE_FLEX 3
#define READOUT_PX 14
#define CODE_PX 14
#define TAB_COLUMNS 4
#define GUTTER_PAD 6
#define BULLET_INDENT 22
#define QUOTE_INDENT 28
#define QUOTE_RULE_X 10
#define QUOTE_RULE_W 3
#define BULLET_X 6
#define SWATCH 14
#define SWATCH_GAP 6
#define LEGEND_GAP 14
/* Laid-out lines and fragments of the article: enough for the narrowest
 * sheet; a layout that fills either stops and reports capped=1. */
#define MAX_LINES 320
#define MAX_FRAGMENTS 640
/* Spans one word may cross. */
#define MAX_PIECES 8
#define SYNTAX_PREFIX (sizeof "RMGUI_STYLE_SYNTAX_" - 1u)

/* ---------------------------------------------------------------- faces */

/* The faces the panes draw with, each a class in one variant. */
typedef enum {
    FACE_SANS,
    FACE_SANS_BOLD,
    FACE_SANS_ITALIC,
    FACE_SERIF,
    FACE_SERIF_ITALIC,
    FACE_MONO,
    FACE_MONO_BOLD,
    FACE_COUNT
} face_t;

static const struct {
    font_class_t cls;
    font_variant_t variant;
    const char *name;
} FACES[FACE_COUNT] = {
    [FACE_SANS] = {FONT_CLASS_SANS_SERIF, FONT_VARIANT_REGULAR, "sans-serif"},
    [FACE_SANS_BOLD] = {FONT_CLASS_SANS_SERIF, FONT_VARIANT_BOLD,
                        "sans-serif-bold"},
    [FACE_SANS_ITALIC] = {FONT_CLASS_SANS_SERIF, FONT_VARIANT_ITALIC,
                          "sans-serif-italic"},
    [FACE_SERIF] = {FONT_CLASS_SERIF, FONT_VARIANT_REGULAR, "serif"},
    [FACE_SERIF_ITALIC] = {FONT_CLASS_SERIF, FONT_VARIANT_ITALIC, "serif-italic"},
    [FACE_MONO] = {FONT_CLASS_MONO, FONT_VARIANT_REGULAR, "mono"},
    [FACE_MONO_BOLD] = {FONT_CLASS_MONO, FONT_VARIANT_BOLD, "mono-bold"},
};

/* The page's own instance of every face. face_result[f] is rmgui_font_init's
 * result for face f while the page is live; faces_generation the
 * g.font_generation the instances were loaded at. */
static rmgui_font_t fonts[FACE_COUNT];
static int face_result[FACE_COUNT];
static int faces_live;
static unsigned faces_generation;

/* The article's caption, naming the fonts it is set in. */
static char caption[160];

static void faces_leave(void)
{
    int face;

    if (!faces_live)
        return;
    for (face = 0; face < FACE_COUNT; ++face) {
        if (face_result[face] == 0)
            SHOW(rmgui_font_fini)(&fonts[face]);
        face_result[face] = -1;
    }
    faces_live = 0;
}

/* Load every face from the fonts assigned now, unless they are loaded
 * already. */
static void faces_enter(void)
{
    int face;

    if (faces_live && faces_generation == g.font_generation)
        return;
    faces_leave();
    for (face = 0; face < FACE_COUNT; ++face) {
        size_t length = 0;
        const unsigned char *bytes =
            class_font_bytes(FACES[face].cls, FACES[face].variant, &length);
        face_result[face] = bytes == NULL ? -1
                                          : SHOW(rmgui_font_init)(&fonts[face],
                                                                  bytes, length);
    }
    faces_live = 1;
    faces_generation = g.font_generation;
    (void)snprintf(caption, sizeof caption,
                   "Set in %s and %s; the listing in %s. Noto fonts by the "
                   "Noto Project Authors, SIL Open Font License 1.1.",
                   font_label(g.class_font[FONT_CLASS_SERIF]),
                   font_label(g.class_font[FONT_CLASS_SANS_SERIF]),
                   font_label(g.class_font[FONT_CLASS_MONO]));
}

/* How many faces of `mask` (bit f: face f) are not usable. */
static int refused_of(unsigned mask)
{
    int face, refused = 0;
    for (face = 0; face < FACE_COUNT; ++face)
        refused += ((mask >> face) & 1u) != 0 && face_result[face] != 0;
    return refused;
}

/* -------------------------------------------------------------- article */

typedef enum {
    BLOCK_TITLE,
    BLOCK_BYLINE,
    BLOCK_HEADING,
    BLOCK_BODY,
    BLOCK_QUOTE,
    BLOCK_BULLET,
    BLOCK_CAPTION,
    BLOCK_KIND_COUNT
} block_kind_t;

typedef struct {
    face_t face;
    const char *text;
} span_t;

/* A paragraph-level block: its kind decides size, indent, spacing and ink;
 * its spans decide the faces. */
typedef struct {
    block_kind_t kind;
    const span_t *spans;
    size_t count;
} block_t;

typedef struct {
    int px;
    int indent;
    int space_quarters; /* gap above the block, in quarters of its line height */
    int dim;            /* ink: text_dim rather than text */
} block_style_t;

static const block_style_t BLOCK_STYLES[BLOCK_KIND_COUNT] = {
    [BLOCK_TITLE] = {26, 0, 0, 0},
    [BLOCK_BYLINE] = {14, 0, 1, 1},
    [BLOCK_HEADING] = {19, 0, 4, 0},
    [BLOCK_BODY] = {16, 0, 2, 0},
    [BLOCK_QUOTE] = {16, QUOTE_INDENT, 2, 0},
    [BLOCK_BULLET] = {16, BULLET_INDENT, 1, 0},
    [BLOCK_CAPTION] = {13, 0, 4, 1}};

#define SPANS(...)                                                            \
    (const span_t[]){__VA_ARGS__},                                            \
        sizeof (const span_t[]){__VA_ARGS__} / sizeof (span_t)

static const block_t ARTICLE[] = {
    {BLOCK_TITLE, SPANS({FACE_SANS_BOLD, "Setting type in a small machine"})},
    {BLOCK_BYLINE,
     SPANS({FACE_SANS_ITALIC,
            "Notes on text in a retained-mode interface, from the rmgui "
            "showcase"})},
    {BLOCK_BODY,
     SPANS({FACE_SERIF,
            "Every interface is mostly text. Buttons carry labels, lists "
            "carry names, and the space around the controls is prose that "
            "explains what they are for. A toolkit can draw perfect "
            "rectangles and still feel broken when the letters inside them "
            "are ragged, cramped or cut off at the edge of a box."})},
    {BLOCK_HEADING, SPANS({FACE_SANS_BOLD, "Measure before you draw"})},
    {BLOCK_BODY,
     SPANS({FACE_SERIF,
            "A line breaker is a loop that asks one question again and "
            "again: does the next word fit? To answer it honestly, the "
            "breaker has to measure with the same advances the painter will "
            "use, kerning included, or the painted line runs past the edge "
            "it was promised. Here every face answers for itself, so one "
            "line can mix faces and still end exactly where it was measured "
            "to end."})},
    {BLOCK_QUOTE,
     SPANS({FACE_SERIF_ITALIC,
            "A reader never notices a good line break. A bad one is the "
            "only thing on the page they see."})},
    {BLOCK_BODY,
     SPANS({FACE_SERIF,
            "The breaker on this page is greedy: it fills each line with as "
            "many words as fit and moves on. It is not the optimal "
            "Knuth-Plass method, but it is "},
           {FACE_SANS_BOLD, "fast"}, {FACE_SERIF, ", "},
           {FACE_SERIF_ITALIC, "predictable"},
           {FACE_SERIF,
            " and easy to reason about. Each span keeps its own face, so a "},
           {FACE_SANS_BOLD, "bold"},
           {FACE_SERIF,
            " word measures wider than its regular twin and can push its "
            "neighbour onto the next line."})},
    {BLOCK_HEADING, SPANS({FACE_SANS_BOLD, "What the pane does"})},
    {BLOCK_BULLET,
     SPANS({FACE_SERIF,
            "Measures every word with rmgui_font_measure in the face it is "
            "drawn in."})},
    {BLOCK_BULLET,
     SPANS({FACE_SERIF,
            "Breaks a word wider than the whole line with rmgui_font_fit, so "
            "no letter leaves the pane."})},
    {BLOCK_BULLET,
     SPANS({FACE_SERIF,
            "Takes each line height and every paragraph gap from "
            "rmgui_font_line_height at the size in use."})},
    {BLOCK_BULLET,
     SPANS({FACE_SERIF,
            "Lays the article out again whenever the width of the pane "
            "changes."})},
    {BLOCK_BODY,
     SPANS({FACE_SERIF,
            "Vertical rhythm comes from the same place. A line is as tall as "
            "the font size plus two pixels, the gap before a paragraph is "
            "half a line, and a heading takes a whole line of air above it, "
            "so the spacing scales with the type instead of being tuned by "
            "hand for one size."})},
    {BLOCK_BODY,
     SPANS({FACE_SERIF,
            "Resize the window and the paragraphs reflow: the scrollbar "
            "grows or shrinks with the content, and the offset you scrolled "
            "to stays clamped inside the new height. A long compound such as "
            "Donaudampfschifffahrtsgesellschaftskapit\xc3\xa4n is broken "
            "inside itself only when it cannot fit on a line of its own."})},
    {BLOCK_HEADING, SPANS({FACE_SANS_BOLD, "Colour follows the scheme"})},
    {BLOCK_BODY,
     SPANS({FACE_SERIF,
            "Nothing on this page names a colour. The article takes its ink "
            "from the text roles of the active scheme, and the listing "
            "beside it asks rmgui_style_scheme_syntax for one colour per "
            "syntax role, so moving from a dark scheme to a light one "
            "recolours both panes in the same frame."})},
    {BLOCK_CAPTION, SPANS({FACE_SANS, caption})}};
#define ARTICLE_BLOCKS NAMES_COUNT(ARTICLE)

static const char BULLET[] = "\xe2\x80\xa2";

/* One drawn run: text[0, length) in `face` at `x` from the block's indent. */
typedef struct {
    const char *text;
    uint16_t length;
    int16_t x;
    uint8_t face;
} fragment_t;

/* One laid-out line: its box top in content pixels and its fragments. */
typedef struct {
    int y;
    uint16_t first;
    uint8_t count;
    uint8_t block;
    uint8_t lead; /* the block's first line */
} line_t;

static struct {
    fragment_t fragments[MAX_FRAGMENTS];
    line_t lines[MAX_LINES];
    int fragment_count, line_count;
    int width;     /* the text width the article was broken at; -1: none */
    int content_h;
    int capped;    /* a table filled before the article ended */
    unsigned faces; /* bit f: the article draws with face f */
} prose;

/* A run of one span. */
typedef struct {
    const char *text;
    size_t length;
    face_t face;
} run_t;

/* Where the breaker is: the block it breaks, at what size and width, and
 * the open line (its last fragment ends at x = pen). */
typedef struct {
    size_t block;
    int px, max_w;
    line_t *line;
    int pen;
} breaker_t;

typedef struct {
    size_t span, offset;
} cursor_t;

static int run_width(const run_t *run, int px)
{
    return SHOW(rmgui_font_measure)(&fonts[run->face], run->text, run->length,
                                    px);
}

static int open_line(breaker_t *b, int y, int lead)
{
    line_t *line;
    if (prose.line_count >= MAX_LINES)
        return -1;
    line = &prose.lines[prose.line_count++];
    line->y = y;
    line->first = (uint16_t)prose.fragment_count;
    line->count = 0;
    line->block = (uint8_t)b->block;
    line->lead = (uint8_t)lead;
    b->line = line;
    b->pen = 0;
    return 0;
}

static int next_line(breaker_t *b, int *y)
{
    *y += SHOW(rmgui_font_line_height)(b->px);
    return open_line(b, *y, 0);
}

/*
 * Place runs[0, n) after the open line's pen: a run that continues the
 * line's last fragment (same face, next byte) extends it, any other run
 * starts a fragment. Returns the pen after them, measured over whole
 * fragments so kerning inside a fragment counts; records the placement only
 * when `commit` (-1: the fragment table is full).
 */
static int place(breaker_t *b, const run_t *runs, size_t n, int commit)
{
    fragment_t tail;
    int has_tail = b->line->count > 0;
    int pen = b->pen;
    size_t i;

    if (has_tail)
        tail = prose.fragments[b->line->first + b->line->count - 1u];
    for (i = 0; i < n; ++i) {
        const run_t *run = &runs[i];
        if (has_tail && tail.face == (uint8_t)run->face &&
            tail.text + tail.length == run->text) {
            tail.length = (uint16_t)(tail.length + run->length);
            pen = tail.x + rmgui_font_measure(&fonts[run->face], tail.text,
                                              tail.length, b->px);
            if (commit)
                prose.fragments[prose.fragment_count - 1].length = tail.length;
            continue;
        }
        tail = (fragment_t){run->text, (uint16_t)run->length, (int16_t)pen,
                            (uint8_t)run->face};
        has_tail = 1;
        pen += run_width(run, b->px);
        if (!commit)
            continue;
        if (prose.fragment_count >= MAX_FRAGMENTS)
            return -1;
        prose.fragments[prose.fragment_count++] = tail;
        ++b->line->count;
    }
    if (commit)
        b->pen = pen;
    return pen;
}

/* Bytes of the codepoint starting `text`, at most `length`. */
static size_t codepoint_bytes(const char *text, size_t length)
{
    size_t n = 1;
    while (n < length && ((unsigned char)text[n] & 0xC0u) == 0x80u)
        ++n;
    return n;
}

/*
 * Set word[0, n) on the open line, which is empty: whole when it fits,
 * otherwise as many leading bytes as rmgui_font_fit keeps (one codepoint at
 * least) and the rest on the lines after it. `word` is consumed. Every pass
 * places at least one codepoint, so the loop ends within the word's bytes.
 */
static int set_on_empty_line(breaker_t *b, run_t *word, size_t n, int *y)
{
    while (n > 0) {
        size_t whole = 0;
        size_t fit;
        int pen = 0;

        if (place(b, word, n, 0) <= b->max_w)
            return place(b, word, n, 1) < 0 ? -1 : 0;
        /* A word's pieces are distinct spans: on an empty line their widths
         * add up. */
        while (whole + 1 < n && pen + run_width(&word[whole], b->px) <= b->max_w)
            pen += run_width(&word[whole++], b->px);
        fit = SHOW(rmgui_font_fit)(&fonts[word[whole].face], word[whole].text,
                                   word[whole].length, b->px, b->max_w - pen);
        if (fit == 0 && whole == 0)
            fit = codepoint_bytes(word[0].text, word[0].length);
        if (place(b, word, whole, 1) < 0)
            return -1;
        if (fit > 0) {
            run_t head = word[whole];
            head.length = fit;
            if (place(b, &head, 1, 1) < 0)
                return -1;
            word[whole].text += fit;
            word[whole].length -= fit;
        }
        if (word[whole].length == 0)
            ++whole;
        memmove(word, word + whole, (n - whole) * sizeof *word);
        n -= whole;
        if (n > 0 && next_line(b, y) != 0)
            return -1;
    }
    return 0;
}

/* Set one word and the blanks before it: after them on the open line when
 * they fit, else on the next line without them. */
static int set_word(breaker_t *b, const run_t *blanks, size_t blank_count,
                    run_t *word, size_t n, int *y)
{
    run_t joined[2 * MAX_PIECES];

    if (b->line->count > 0) {
        memcpy(joined, blanks, blank_count * sizeof *joined);
        memcpy(joined + blank_count, word, n * sizeof *joined);
        if (place(b, joined, blank_count + n, 0) <= b->max_w)
            return place(b, joined, blank_count + n, 1) < 0 ? -1 : 0;
        if (next_line(b, y) != 0)
            return -1;
    }
    return set_on_empty_line(b, word, n, y);
}

/* The runs from `at` up to the first byte that is (`blank` 0) or is not
 * (`blank` 1) a space, across spans, at most `cap`; `at` moves past them. */
static size_t gather(const block_t *block, cursor_t *at, int blank,
                     run_t *runs, size_t cap)
{
    size_t n = 0;
    while (at->span < block->count && n < cap) {
        const span_t *span = &block->spans[at->span];
        size_t length = strlen(span->text);
        size_t end = at->offset;
        while (end < length && (span->text[end] == ' ') == (blank != 0))
            ++end;
        if (end > at->offset)
            runs[n++] = (run_t){span->text + at->offset, end - at->offset,
                                span->face};
        if (end < length) {
            at->offset = end;
            return n;
        }
        ++at->span;
        at->offset = 0;
    }
    return n;
}

/* Break block `index` into lines from content y = *y; *y ends below its
 * last line. */
static int break_block(size_t index, int width, int *y)
{
    const block_t *block = &ARTICLE[index];
    const block_style_t *style = &BLOCK_STYLES[block->kind];
    breaker_t b;
    cursor_t at = {0, 0};
    run_t blanks[MAX_PIECES], word[MAX_PIECES];

    b.block = index;
    b.px = style->px;
    b.max_w = width - style->indent;
    if (open_line(&b, *y, 1) != 0)
        return -1;
    while (at.span < block->count) {
        size_t blank_count = gather(block, &at, 1, blanks, MAX_PIECES);
        size_t n = gather(block, &at, 0, word, MAX_PIECES);
        if (n > 0 && set_word(&b, blanks, blank_count, word, n, y) != 0)
            return -1;
    }
    *y += rmgui_font_line_height(b.px);
    return 0;
}

/* Lay the whole article out at text width `width`; nothing when a face it
 * draws with was refused. */
static void break_article(int width)
{
    int y = PANE_PAD;
    size_t i;

    prose.line_count = 0;
    prose.fragment_count = 0;
    prose.capped = 0;
    prose.width = width;
    prose.content_h = 0;
    if (refused_of(prose.faces) != 0)
        return;
    for (i = 0; i < ARTICLE_BLOCKS; ++i) {
        const block_style_t *style = &BLOCK_STYLES[ARTICLE[i].kind];
        if (i > 0)
            y += rmgui_font_line_height(style->px) * style->space_quarters / 4;
        if (break_block(i, width < 1 ? 1 : width, &y) != 0) {
            prose.capped = 1;
            break;
        }
    }
    prose.content_h = y + PANE_PAD;
}

static unsigned article_faces(void)
{
    unsigned mask = 0;
    size_t i, s;
    for (i = 0; i < ARTICLE_BLOCKS; ++i)
        for (s = 0; s < ARTICLE[i].count; ++s)
            mask |= 1u << ARTICLE[i].spans[s].face;
    return mask;
}

/* -------------------------------------------------------------- listing */

static const char *const LISTING[] = {
    "/*",
    " * panel.c - build, arrange and paint one retained-mode panel",
    " * into a software framebuffer with rmgui.",
    " */",
    "#include <rmgui/rmgui.h>",
    "#include <stdio.h>",
    "",
    "#define PANEL_W 320",
    "#define PANEL_H 0xC8\t/* 200 px */",
    "#define INK(r, g, b) \\",
    "\t((rmgui_color_t){(r), (g), (b), 255})",
    "",
    "static rmgui_layout_t kernel;",
    "static rmgui_font_t font;",
    "",
    "_Static_assert(PANEL_W > 0 && PANEL_H > 0, \"a panel needs an area\");",
    "",
    "/* One TEXT leaf under `parent`; -1 when the kernel refuses it. */",
    "static int add_text(size_t parent, uint64_t id, const char *text)",
    "{",
    "\trmgui_layout_node_t node = {0};",
    "",
    "\tnode.id = id;",
    "\tnode.kind = RMGUI_LAYOUT_NODE_KIND_TEXT;",
    "\tnode.text = text;",
    "\tnode.font_px = 16;",
    "\tnode.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;",
    "\treturn rmgui_layout_add_child(&kernel, parent, &node, NULL);",
    "}",
    "",
    "int panel_paint(rmgui_fb_t *fb, const unsigned char *ttf, size_t bytes)",
    "{",
    "\trmgui_layout_node_t column = {0};",
    "\trmgui_rect_t box = {0, 0, PANEL_W, PANEL_H};",
    "\tconst rmgui_layout_snapshot_t *shot;",
    "\tsize_t root = 0, i;",
    "",
    "\tif (rmgui_font_init(&font, ttf, bytes) != 0)",
    "\t\treturn -1;",
    "\trmgui_layout_init(&kernel);",
    "\trmgui_layout_set_text_measure(&kernel, rmgui_font_measure_layout, &font);",
    "",
    "\tcolumn.id = 1u;",
    "\tcolumn.kind = RMGUI_LAYOUT_NODE_KIND_VBOX;",
    "\tcolumn.gap = 8;",
    "\tif (rmgui_layout_add_root(&kernel, &column, &root) != 0 ||",
    "\t    add_text(root, 2u, \"Hello, \\\"retained\\\" world.\\n\") != 0 ||",
    "\t    add_text(root, 3u, \"Tabs\\tand quotes ('\\\\'') survive.\") != 0)",
    "\t\treturn -1;",
    "\tif (rmgui_layout_arrange(&kernel, root, box) != 0)",
    "\t\treturn -1;\t// refused: the previous frame stays",
    "",
    "\trmgui_fb_clear(fb, INK(0x09, 0x0b, 0x10));",
    "\tshot = rmgui_layout_snapshot(&kernel);",
    "\tif (shot == NULL)",
    "\t\treturn -1;",
    "\tfor (i = 0; i < shot->node_count; ++i) {",
    "\t\tconst rmgui_layout_snapshot_node_t *n = &shot->nodes[i];",
    "\t\trmgui_layout_node_t declared;",
    "",
    "\t\tif (!n->visible || rmgui_layout_node_get(&kernel, i, &declared) != 0)",
    "\t\t\tcontinue;",
    "\t\tswitch (declared.kind) {",
    "\t\tcase RMGUI_LAYOUT_NODE_KIND_TEXT:",
    "\t\t\trmgui_paint_paragraph(fb, &font, n, declared.text, 16,",
    "\t\t\t                      INK(231, 235, 240));",
    "\t\t\tbreak;",
    "\t\tdefault:",
    "\t\t\tbreak;",
    "\t\t}",
    "\t}",
    "\tprintf(\"%zu nodes, %.1f%% of the cap\\n\", shot->node_count,",
    "\t       100.0 * (double)shot->node_count / RMGUI_LAYOUT_MAX_NODES);",
    "\treturn 0;",
    "}"};
#define LISTING_LINES NAMES_COUNT(LISTING)

/* C11's keywords, split by role: the builtin type keywords are TYPE. */
static const char *const KEYWORDS[] = {
    "auto",     "break",    "case",         "const",          "continue",
    "default",  "do",       "else",         "enum",           "extern",
    "for",      "goto",     "if",           "inline",         "register",
    "restrict", "return",   "sizeof",       "static",         "struct",
    "switch",   "typedef",  "union",        "volatile",       "while",
    "_Alignas", "_Alignof", "_Atomic",      "_Generic",       "_Noreturn",
    "_Static_assert",       "_Thread_local"};
static const char *const TYPE_KEYWORDS[] = {
    "char", "double", "float",  "int",   "long",     "short",
    "signed", "unsigned", "void", "_Bool", "_Complex", "_Imaginary"};
/* Multi-character operators, longest first; any other punctuator is one
 * character of PUNCTUATORS. */
static const char *const OPERATORS[] = {
    "<<=", ">>=", "...", "->", "++", "--", "<<", ">>", "<=", ">=", "==", "!=",
    "&&",  "||",  "+=",  "-=", "*=", "/=", "%=", "&=", "^=", "|=", "##"};
static const char PUNCTUATORS[] = "{}[]()<>;,.+-*/%=!&|^~?:#";

/* The state a listing line starts in. */
typedef enum { CARRY_NONE, CARRY_COMMENT, CARRY_DIRECTIVE } carry_t;

typedef struct {
    size_t start, end;
    rmgui_style_syntax_t role;
} token_t;

static struct {
    carry_t carry[LISTING_LINES];
    uint8_t columns[LISTING_LINES];
    unsigned tokens[RMGUI_STYLE_SYNTAX_COUNT];
    int widest;    /* columns of the widest line */
    int advance;   /* one column, px */
    int gutter_w;
    int text_w;    /* px of a line the pane shows */
    int clipped;   /* lines wider than text_w */
    struct {
        int x, y;
    } sample[RMGUI_STYLE_SYNTAX_COUNT];
    unsigned sampled; /* bit r: sample[r] is from the last paint */
} code;

static const unsigned CODE_FACES = (1u << FACE_MONO) | (1u << FACE_MONO_BOLD);

static int is_blank(char c)
{
    return c == ' ' || c == '\t';
}

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static int is_word_start(char c)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static int is_word(char c)
{
    return is_word_start(c) || is_digit(c);
}

static int listed(const char *const *list, size_t count, const char *word,
                  size_t length)
{
    size_t i;
    for (i = 0; i < count; ++i) {
        if (strlen(list[i]) == length && memcmp(list[i], word, length) == 0)
            return 1;
    }
    return 0;
}

/* The end of a block comment whose body continues at `at`: past its "*" "/",
 * or `length` with *carry CARRY_COMMENT when it does not close on this
 * line. */
static size_t comment_close(const char *line, size_t length, size_t at,
                            carry_t *carry)
{
    for (; at + 1 < length; ++at) {
        if (line[at] == '*' && line[at + 1] == '/') {
            *carry = CARRY_NONE;
            return at + 2;
        }
    }
    *carry = CARRY_COMMENT;
    return length;
}

/* A string or character literal from its opening quote to its closing one
 * (escapes skipped), or to the end of the line. */
static size_t literal_end(const char *line, size_t length, size_t at)
{
    char quote = line[at++];
    while (at < length) {
        if (line[at] == '\\' && at + 1 < length)
            at += 2;
        else if (line[at++] == quote)
            break;
    }
    return at;
}

/* A preprocessing number: digits, letters, '.', and a sign after an
 * exponent letter (decimal, hex, float, suffixes). */
static size_t number_end(const char *line, size_t length, size_t at)
{
    for (++at; at < length; ++at) {
        char c = line[at];
        int sign = (c == '+' || c == '-') && strchr("eEpP", line[at - 1]) != NULL;
        if (!is_word(c) && c != '.' && !sign)
            break;
    }
    return at;
}

/* The role of the identifier line[at, end): keyword, type (builtin or
 * ending in _t), function (followed by blanks and '('), or plain. */
static rmgui_style_syntax_t word_role(const char *line, size_t length,
                                      size_t at, size_t end)
{
    size_t n = end - at;
    if (listed(KEYWORDS, NAMES_COUNT(KEYWORDS), line + at, n))
        return RMGUI_STYLE_SYNTAX_KEYWORD;
    if (listed(TYPE_KEYWORDS, NAMES_COUNT(TYPE_KEYWORDS), line + at, n) ||
        (n > 2 && line[end - 2] == '_' && line[end - 1] == 't'))
        return RMGUI_STYLE_SYNTAX_TYPE;
    while (end < length && is_blank(line[end]))
        ++end;
    return end < length && line[end] == '(' ? RMGUI_STYLE_SYNTAX_FUNCTION
                                            : RMGUI_STYLE_SYNTAX_PLAIN;
}

static size_t operator_end(const char *line, size_t length, size_t at)
{
    size_t i;
    for (i = 0; i < NAMES_COUNT(OPERATORS); ++i) {
        size_t n = strlen(OPERATORS[i]);
        if (at + n <= length && memcmp(line + at, OPERATORS[i], n) == 0)
            return at + n;
    }
    return at + 1;
}

/* A token outside comments and directives starting at line[at]. */
static size_t code_token_end(const char *line, size_t length, size_t at,
                             rmgui_style_syntax_t *role)
{
    char c = line[at];
    size_t end;

    if (c == '"' || c == '\'') {
        *role = RMGUI_STYLE_SYNTAX_STRING;
        return literal_end(line, length, at);
    }
    if (is_digit(c) || (c == '.' && at + 1 < length && is_digit(line[at + 1]))) {
        *role = RMGUI_STYLE_SYNTAX_NUMBER;
        return number_end(line, length, at);
    }
    if (is_word_start(c)) {
        for (end = at + 1; end < length && is_word(line[end]); ++end)
            ;
        *role = word_role(line, length, at, end);
        return end;
    }
    if (strchr(PUNCTUATORS, c) != NULL) {
        *role = RMGUI_STYLE_SYNTAX_PUNCTUATION;
        return operator_end(line, length, at);
    }
    *role = RMGUI_STYLE_SYNTAX_PLAIN;
    return at + codepoint_bytes(line + at, length - at);
}

/* 1 when only blanks precede line[at]. */
static int starts_line(const char *line, size_t at)
{
    while (at > 0 && is_blank(line[at - 1]))
        --at;
    return at == 0;
}

/*
 * The next token of line[0, length) at or after `at`, lexed in state
 * *carry, which it updates: 1 with *out set, 0 when only blanks remain.
 * Comments are // to the end of the line and block comments across lines;
 * a directive is a line whose first non-blank is '#', continued by a
 * trailing backslash.
 */
static int next_token(const char *line, size_t length, size_t at,
                      carry_t *carry, token_t *out)
{
    while (at < length && is_blank(line[at]))
        ++at;
    if (at >= length)
        return 0;
    out->start = at;
    if (*carry == CARRY_COMMENT) {
        out->role = RMGUI_STYLE_SYNTAX_COMMENT;
        out->end = comment_close(line, length, at, carry);
    } else if (*carry == CARRY_DIRECTIVE ||
               (line[at] == '#' && starts_line(line, at))) {
        out->role = RMGUI_STYLE_SYNTAX_PREPROCESSOR;
        out->end = length;
        *carry = line[length - 1] == '\\' ? CARRY_DIRECTIVE : CARRY_NONE;
    } else if (line[at] == '/' && at + 1 < length &&
               (line[at + 1] == '/' || line[at + 1] == '*')) {
        out->role = RMGUI_STYLE_SYNTAX_COMMENT;
        out->end = line[at + 1] == '/' ? length
                                       : comment_close(line, length, at + 2, carry);
    } else {
        out->end = code_token_end(line, length, at, &out->role);
    }
    return 1;
}

/* The column after text[0, length) starting at `column`: tabs stop every
 * TAB_COLUMNS, every other codepoint is one column. */
static int advance_columns(const char *text, size_t length, int column)
{
    size_t i;
    for (i = 0; i < length; ++i) {
        if (text[i] == '\t')
            column = (column / TAB_COLUMNS + 1) * TAB_COLUMNS;
        else if (((unsigned char)text[i] & 0xC0u) != 0x80u)
            ++column;
    }
    return column;
}

/* Lex the whole listing once: the state each line starts in, the tokens of
 * each role, each line's width in columns. */
static void scan_listing(void)
{
    carry_t carry = CARRY_NONE;
    size_t i;

    memset(code.tokens, 0, sizeof code.tokens);
    code.widest = 0;
    for (i = 0; i < LISTING_LINES; ++i) {
        const char *line = LISTING[i];
        size_t length = strlen(line), at = 0;
        token_t token;
        int columns = advance_columns(line, length, 0);

        code.carry[i] = carry;
        while (next_token(line, length, at, &carry, &token)) {
            ++code.tokens[token.role];
            at = token.end;
        }
        /* A blank line ends a directive: only a backslash continues one. */
        if (carry == CARRY_DIRECTIVE && (length == 0 || line[length - 1] != '\\'))
            carry = CARRY_NONE;
        code.columns[i] = (uint8_t)(columns > 255 ? 255 : columns);
        if (columns > code.widest)
            code.widest = columns;
    }
}

/* Mono metrics: one column and the line-number gutter. */
static void measure_listing(void)
{
    int digits = 1;
    size_t n;
    for (n = LISTING_LINES; n >= 10; n /= 10)
        ++digits;
    code.advance = refused_of(CODE_FACES) != 0
                       ? 0
                       : rmgui_font_measure(&fonts[FACE_MONO], "0", 1, CODE_PX);
    code.gutter_w = 2 * GUTTER_PAD + digits * code.advance;
}

static int code_content_h(void)
{
    return 2 * PANE_PAD + (int)LISTING_LINES * rmgui_font_line_height(CODE_PX);
}

/* -------------------------------------------------------------- panes */

/* key 0: no kernel node stands behind these states. They outlive rebuilds
 * and page switches. */
static rmgui_scroll_t panes[PANE_COUNT] = {
    {.axes = RMGUI_SCROLL_AXES_Y,
     .scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC,
     .thickness = RMGUI_SCROLL_BAR_WIDTH},
    {.axes = RMGUI_SCROLL_AXES_Y,
     .scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC,
     .thickness = RMGUI_SCROLL_BAR_WIDTH}};
static const char *const PANE_HOTSPOTS[PANE_COUNT] = {"doc-prose", "doc-code"};

/* Node index of every cell in the current tree. */
static size_t cell_nodes[CELL_ROLE_BASE + RMGUI_STYLE_SYNTAX_COUNT];
static unsigned box_serial;
static int built;

static const limit_t SYNTAX_COUNT = LIMIT(RMGUI_STYLE_SYNTAX_COUNT);
static char count_text[32];

/* The x where a code line's text starts in pane rect `r`, and the width of
 * the text the pane shows. */
static int code_text_x(rmgui_rect_t r)
{
    return r.x + code.gutter_w + GUTTER_PAD;
}

static int code_text_w(rmgui_rect_t r)
{
    return r.x + r.w - RMGUI_SCROLL_BAR_WIDTH - 1 - code_text_x(r);
}

/* Break the article at the prose pane's text width when it changed, then
 * lay out both scrollbars in their panes' right RMGUI_SCROLL_BAR_WIDTH
 * pixels. */
static void lay_out_panes(void)
{
    rmgui_rect_t r = node_rect(cell_nodes[CELL_PROSE]);
    int width = r.w - 2 * PANE_PAD - RMGUI_SCROLL_BAR_WIDTH;
    size_t i;

    if (width != prose.width)
        break_article(width);
    SHOW(rmgui_scroll_layout)(&panes[CELL_PROSE], prose.content_h, r.h,
                              r.x + r.w - RMGUI_SCROLL_BAR_WIDTH, r.y, r.h);
    r = node_rect(cell_nodes[CELL_CODE]);
    SHOW(rmgui_scroll_layout)(&panes[CELL_CODE], code_content_h(), r.h,
                              r.x + r.w - RMGUI_SCROLL_BAR_WIDTH, r.y, r.h);
    code.text_w = code_text_w(r);
    code.clipped = 0;
    for (i = 0; i < LISTING_LINES; ++i)
        code.clipped += code.columns[i] * code.advance > code.text_w;
}

/* ---------------------------------------------------------------- build */

/* A box; `flex` > 0 grows it from a one-pixel basis on its parent's main
 * axis (`along_x` when the parent is an HBOX). */
static int add_box(int parent, rmgui_layout_node_kind_t kind, int gap,
                   unsigned flex, int along_x, size_t *out_index)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, BOX_BASE + box_serial++), kind);
    node.gap = gap;
    node.min_w = 0;
    node.min_h = 0;
    node.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    node.flex = flex;
    if (flex > 0) {
        if (along_x)
            node.preferred_w = 1;
        else
            node.preferred_h = 1;
    }
    return node_append(&node, parent, out_index);
}

static int add_cell(int parent, int cell, int w, int h, unsigned flex)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = w;
    node.preferred_h = h;
    node.flex = flex;
    node.min_w = 0;
    node.min_h = 0;
    return exhibit_node(&node, parent, cell, &cell_nodes[cell]);
}

/* A pane's column: its caption, the pane taking the column's height, and
 * the one-line readout under it. */
static int add_pane_column(int row, int pane, const char *caption,
                           unsigned flex, int along_x)
{
    size_t column = 0;
    int slot = -1;

    if (add_box(row, RMGUI_LAYOUT_NODE_KIND_VBOX, ROW_GAP, flex, along_x,
                &column) != 0)
        return -1;
    return add_paragraph((int)column, text_slot(&slot, "%s", caption), slot, 1,
                         0, 0) != 0 ||
                   add_cell((int)column, pane, 0, 0, 1) != 0 ||
                   add_cell((int)column, CELL_READOUT + pane, 0,
                            rmgui_font_line_height(READOUT_PX) + 2, 0) != 0
               ? -1
               : 0;
}

/* The legend: a wrapping row naming every rmgui_style_syntax_t with its
 * colour's swatch, then RMGUI_STYLE_SYNTAX_COUNT. */
static int add_legend(int parent)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, BOX_BASE + box_serial++),
                 RMGUI_LAYOUT_NODE_KIND_HBOX);
    int line_h = rmgui_font_line_height(SHEET_FONT_PX);
    size_t legend = 0;
    int slot = -1;
    int role;

    node.gap = LEGEND_GAP;
    node.min_w = 0;
    node.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&node, parent, &legend) != 0 ||
        add_label((int)legend, text_slot(&slot, "rmgui_style_syntax_t:"), slot,
                  1, line_h, NULL) != 0)
        return -1;
    for (role = 0; role < (int)RMGUI_STYLE_SYNTAX_COUNT; ++role) {
        const char *name = name_tail(
            name_of(STYLE_SYNTAX_NAMES, NAMES_COUNT(STYLE_SYNTAX_NAMES), role),
            SYNTAX_PREFIX);
        int w = SWATCH + SWATCH_GAP +
                rmgui_font_measure(&g.font, name, strlen(name), SHEET_FONT_PX);
        if (add_cell((int)legend, CELL_ROLE_BASE + role, w, line_h, 0) != 0)
            return -1;
    }
    (void)snprintf(count_text, sizeof count_text, "COUNT = %lld",
                   SYNTAX_COUNT.value);
    return add_cell((int)legend, CELL_COUNT_ENTRY,
                    rmgui_font_measure(&g.font, count_text, strlen(count_text),
                                       SHEET_FONT_PX),
                    line_h, 0);
}

/* Side by side, the prose taking two parts of the width to the listing's
 * three; stacked on a sheet taller than it is wide. Then the legend. */
static int build_document(int parent)
{
    int stacked = g.fb.height > g.fb.width;
    size_t row = 0;

    box_serial = 0;
    faces_enter();
    prose.faces = article_faces();
    prose.width = -1;
    scan_listing();
    measure_listing();
    if (add_box(parent,
                stacked ? RMGUI_LAYOUT_NODE_KIND_VBOX : RMGUI_LAYOUT_NODE_KIND_HBOX,
                MARGIN, 1, 0, &row) != 0 ||
        add_pane_column((int)row, CELL_PROSE,
                        "Serif body, sans-serif headings: one greedy breaker "
                        "over (face, text) spans.",
                        PROSE_FLEX, !stacked) != 0 ||
        add_pane_column((int)row, CELL_CODE,
                        "C in the mono font, coloured by "
                        "rmgui_style_scheme_syntax. Tabs are 4 columns; long "
                        "lines are not wrapped: they clip.",
                        CODE_FLEX, !stacked) != 0 ||
        add_legend(parent) != 0)
        return -1;
    built = 1;
    return 0;
}

/* ---------------------------------------------------------------- paint */

static rmgui_color_t ink(int dim)
{
    return dim ? g.style.colors.text_dim : g.style.colors.text;
}

/* The pane's page: the surface every syntax colour is chosen against, its
 * outline, and the rect inside both the outline and the scrollbar. */
static rmgui_rect_t paint_page(const rmgui_layout_snapshot_node_t *node,
                               const rmgui_scroll_t *s)
{
    rmgui_rect_t clip = rmgui_rect_intersect(node->rect, node->clip);
    rmgui_rect_t view = inset(node->rect, 1);

    rmgui_draw_fill_rect(&g.fb, clip, g.style.colors.surface);
    rmgui_draw_rect(&g.fb, clip, g.style.colors.border);
    view.w -= s->bar_w;
    return rmgui_rect_intersect(view, node->clip);
}

static void paint_refusal(const rmgui_layout_snapshot_node_t *node,
                          rmgui_rect_t view, unsigned mask)
{
    char text[64];
    (void)snprintf(text, sizeof text, "rmgui_font_init refused %d face(s)",
                   refused_of(mask));
    rmgui_paint_text(&g.fb, &g.font, view, node->clip, view.x + PANE_PAD,
                     view.y + PANE_PAD, text, strlen(text), SHEET_FONT_PX,
                     g.style.colors.text_dim);
}

static void paint_prose_line(const line_t *line, rmgui_rect_t view, int left,
                             int top)
{
    const block_kind_t kind = ARTICLE[line->block].kind;
    const block_style_t *style = &BLOCK_STYLES[kind];
    int y = top + line->y;
    int x = left + style->indent;
    int line_h = rmgui_font_line_height(style->px);
    unsigned i;

    if (kind == BLOCK_QUOTE)
        rmgui_draw_fill_rect(&g.fb,
                             rmgui_rect_intersect((rmgui_rect_t){left + QUOTE_RULE_X,
                                                                 y, QUOTE_RULE_W,
                                                                 line_h},
                                                  view),
                             g.style.colors.focus);
    if (kind == BLOCK_BULLET && line->lead)
        SHOW(rmgui_font_draw)(&fonts[ARTICLE[line->block].spans[0].face], &g.fb,
                              view, left + BULLET_X, y, BULLET,
                              sizeof BULLET - 1u, style->px,
                              g.style.colors.text_dim);
    for (i = 0; i < line->count; ++i) {
        const fragment_t *f = &prose.fragments[line->first + i];
        SHOW(rmgui_font_draw)(&fonts[f->face], &g.fb, view,
                              x + f->x, y, f->text, f->length, style->px,
                              ink(style->dim));
    }
}

/* Only the lines the viewport shows, each at its content y less the
 * offset. */
static void paint_prose(const rmgui_layout_snapshot_node_t *node)
{
    const rmgui_scroll_t *s = &panes[CELL_PROSE];
    rmgui_rect_t view = paint_page(node, s);
    int top = node->rect.y - s->offset_y;
    int i;

    if (refused_of(prose.faces) != 0) {
        paint_refusal(node, view, prose.faces);
        return;
    }
    for (i = 0; i < prose.line_count; ++i) {
        const line_t *line = &prose.lines[i];
        int y = top + line->y;
        if (y >= view.y + view.h)
            break;
        if (y + rmgui_font_line_height(BLOCK_STYLES[ARTICLE[line->block].kind].px) >
            view.y)
            paint_prose_line(line, view, node->rect.x + PANE_PAD, top);
    }
    SHOW(rmgui_scroll_paint)(&g.fb, s, node->clip);
}

/* Where the code pane's tokens land this frame. */
typedef struct {
    rmgui_rect_t clip; /* the text column: right of the gutter */
    int x;             /* column 0 */
    rmgui_color_t palette[RMGUI_STYLE_SYNTAX_COUNT];
    rmgui_color_t under;
} code_pen_t;

/* The pixel of `box` farthest from `under`: a token's most inked pixel. */
static void sample_ink(rmgui_rect_t box, rmgui_color_t under, int *out_x,
                       int *out_y)
{
    int best = -1;
    int x, y;

    box = rmgui_rect_intersect(box, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height});
    for (y = box.y; y < box.y + box.h; ++y) {
        for (x = box.x; x < box.x + box.w; ++x) {
            const uint8_t *px =
                g.fb.pixels +
                ((size_t)y * (size_t)g.fb.width + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
            int d = abs(px[0] - under.r) + abs(px[1] - under.g) +
                    abs(px[2] - under.b);
            if (d > best) {
                best = d;
                *out_x = x;
                *out_y = y;
            }
        }
    }
}

/* Draw one token from `column` on the line whose box top is `y`, split at
 * its tabs; returns the column after it. The first token of each role
 * painted whole is sampled. */
static int draw_token(const code_pen_t *pen, const char *text, size_t length,
                      int column, int y, rmgui_style_syntax_t role)
{
    face_t face =
        role == RMGUI_STYLE_SYNTAX_KEYWORD ? FACE_MONO_BOLD : FACE_MONO;
    int line_h = rmgui_font_line_height(CODE_PX);
    size_t at = 0;

    while (at < length) {
        size_t run = at;
        while (run < length && text[run] != '\t')
            ++run;
        if (run > at) {
            int after = advance_columns(text + at, run - at, column);
            rmgui_rect_t box = {pen->x + column * code.advance, y,
                                (after - column) * code.advance, line_h};
            SHOW(rmgui_font_draw)(&fonts[face], &g.fb, pen->clip, box.x, y,
                                  text + at, run - at, CODE_PX,
                                  pen->palette[role]);
            if ((code.sampled >> role & 1u) == 0 && rect_inside(box, pen->clip)) {
                sample_ink(box, pen->under, &code.sample[role].x,
                           &code.sample[role].y);
                code.sampled |= 1u << role;
            }
            column = after;
        }
        if (run < length)
            column = advance_columns(text + run++, 1, column);
        at = run;
    }
    return column;
}

static void paint_code_line(const code_pen_t *pen, rmgui_rect_t view,
                            int gutter_x, size_t i, int y)
{
    const char *line = LISTING[i];
    size_t length = strlen(line), at = 0;
    carry_t carry = code.carry[i];
    token_t token;
    int column = 0;
    char number[8];
    int digits = (code.gutter_w - 2 * GUTTER_PAD) / code.advance;

    (void)snprintf(number, sizeof number, "%*zu", digits, i + 1u);
    SHOW(rmgui_font_draw)(&fonts[FACE_MONO], &g.fb, view, gutter_x, y, number,
                          strlen(number), CODE_PX, g.style.colors.text_dim);
    while (next_token(line, length, at, &carry, &token)) {
        column = advance_columns(line + at, token.start - at, column);
        column = draw_token(pen, line + token.start, token.end - token.start,
                            column, y, token.role);
        at = token.end;
    }
}

/* The listing: a line-number gutter, then each visible line's tokens in
 * their role's colour for the active scheme. */
static void paint_code(const rmgui_layout_snapshot_node_t *node)
{
    const rmgui_scroll_t *s = &panes[CELL_CODE];
    rmgui_rect_t view = paint_page(node, s);
    int line_h = rmgui_font_line_height(CODE_PX);
    int gutter_x = node->rect.x + GUTTER_PAD;
    code_pen_t pen;
    size_t i;
    int role;

    code.sampled = 0;
    if (refused_of(CODE_FACES) != 0) {
        paint_refusal(node, view, CODE_FACES);
        return;
    }
    for (role = 0; role < (int)RMGUI_STYLE_SYNTAX_COUNT; ++role) {
        if (SHOW(rmgui_style_scheme_syntax)(g.scheme, (rmgui_style_syntax_t)role,
                                            &pen.palette[role]) != 0) {
            paint_refusal(node, view, 0);
            return;
        }
    }
    pen.x = code_text_x(node->rect);
    pen.clip = rmgui_rect_intersect(
        view, (rmgui_rect_t){pen.x, view.y, code.text_w, view.h});
    pen.under = g.style.colors.surface;
    rmgui_draw_fill_rect(&g.fb,
                         rmgui_rect_intersect((rmgui_rect_t){node->rect.x + code.gutter_w,
                                                             view.y, 1, view.h},
                                              view),
                         g.style.colors.border);
    for (i = 0; i < LISTING_LINES; ++i) {
        int y = node->rect.y + PANE_PAD + (int)i * line_h - s->offset_y;
        if (y >= view.y + view.h)
            break;
        if (y + line_h > view.y)
            paint_code_line(&pen, view, gutter_x, i, y);
    }
    SHOW(rmgui_scroll_paint)(&g.fb, s, node->clip);
}

static void paint_readout(const rmgui_layout_snapshot_node_t *node, int pane)
{
    const rmgui_scroll_t *s = &panes[pane];
    char text[128];

    if (pane == CELL_PROSE)
        (void)snprintf(text, sizeof text, "%d lines at %d px, offset %d of %d",
                       prose.line_count, prose.width, s->offset_y,
                       rmgui_scroll_max_offset(s));
    else
        (void)snprintf(text, sizeof text, "%s: offset %d of %d, %d of %zu lines clip",
                       rmgui_style_scheme_name(g.scheme), s->offset_y,
                       rmgui_scroll_max_offset(s), code.clipped, LISTING_LINES);
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                     node->rect.y + 1, text, strlen(text), READOUT_PX,
                     g.style.colors.text_dim);
}

/* A role's swatch in its colour under the active scheme, then its name; the
 * name is recorded once painted whole. */
static void paint_legend_entry(const rmgui_layout_snapshot_node_t *node, int role)
{
    static shown_line_t line;
    rmgui_rect_t r = node->rect;
    rmgui_rect_t clip = rmgui_rect_intersect(r, node->clip);
    rmgui_rect_t swatch = rmgui_rect_intersect(
        (rmgui_rect_t){r.x, r.y + (r.h - SWATCH) / 2, SWATCH, SWATCH}, clip);
    rmgui_color_t color;

    if (SHOW(rmgui_style_scheme_syntax)(g.scheme, (rmgui_style_syntax_t)role,
                                        &color) == 0)
        rmgui_draw_fill_rect(&g.fb, swatch, color);
    rmgui_draw_rect(&g.fb, swatch, g.style.colors.border);
    memset(&line, 0, sizeof line);
    shown_line_name(&line, STYLE_SYNTAX_NAMES, NAMES_COUNT(STYLE_SYNTAX_NAMES),
                    role, SYNTAX_PREFIX);
    shown_line_paint(&line, r, node->clip, r.x + SWATCH + SWATCH_GAP, r.y,
                     g.style.colors.text);
}

static void paint_count_entry(const rmgui_layout_snapshot_node_t *node)
{
    rmgui_paint_text(&g.fb, &g.font, node->rect, node->clip, node->rect.x,
                     node->rect.y, count_text, strlen(count_text), SHEET_FONT_PX,
                     g.style.colors.text_dim);
    if (node->visible && !node->clipped)
        (void)exhibit(SYNTAX_COUNT.name);
}

static void paint_document(size_t index, const rmgui_layout_snapshot_node_t *node,
                           int cell)
{
    (void)index;
    switch (cell) {
    case CELL_PROSE:
        paint_prose(node);
        return;
    case CELL_CODE:
        paint_code(node);
        return;
    case CELL_READOUT + CELL_PROSE:
    case CELL_READOUT + CELL_CODE:
        paint_readout(node, cell - CELL_READOUT);
        return;
    case CELL_COUNT_ENTRY:
        paint_count_entry(node);
        return;
    default:
        if (cell >= CELL_ROLE_BASE &&
            cell < CELL_ROLE_BASE + (int)RMGUI_STYLE_SYNTAX_COUNT)
            paint_legend_entry(node, cell - CELL_ROLE_BASE);
        return;
    }
}

/* ---------------------------------------------------------------- input */

/* A pane takes the wheel, and presses on its bar (thumb drag, track page). */
static int document_event(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_input_result_t r;

    (void)index;
    if (cell != CELL_PROSE && cell != CELL_CODE)
        return 0;
    r = SHOW(rmgui_scroll_input)(&panes[cell], in);
    note_result(PANE_HOTSPOTS[cell], r);
    return r.consumed;
}

/* ------------------------------------------------------------- hotspots */

/*
 * The first hook after arrange each frame, so both panes are laid out here
 * from their arranged rects before anything paints or reads them. Then the
 * page's targets: doc-prose and doc-code (labels carry the offsets), and
 * doc-thumb for each shown thumb, prose first.
 */
static int document_hotspots(void)
{
    static char labels[PANE_COUNT][64];
    int pane;

    lay_out_panes();
    for (pane = 0; pane < PANE_COUNT; ++pane) {
        const rmgui_scroll_t *s = &panes[pane];
        (void)snprintf(labels[pane], sizeof labels[pane], "offset=%d max=%d",
                       s->offset_y, rmgui_scroll_max_offset(s));
        if (push_hotspot(PANE_HOTSPOTS[pane], labels[pane], g.page,
                         node_rect(cell_nodes[pane])) != 0)
            return -1;
    }
    for (pane = 0; pane < PANE_COUNT; ++pane) {
        const rmgui_scroll_t *s = &panes[pane];
        if (s->thumb_w > 0 && s->thumb_h > 0 &&
            push_hotspot("doc-thumb", PANE_HOTSPOTS[pane], g.page,
                         (rmgui_rect_t){s->thumb_x, s->thumb_y, s->thumb_w,
                                        s->thumb_h}) != 0)
            return -1;
    }
    return 0;
}

/* Leaving the page finalizes its faces and drops a thumb drag in flight. */
static void leave_document(void)
{
    int pane;
    faces_leave();
    for (pane = 0; pane < PANE_COUNT; ++pane)
        panes[pane].drag_y = 0;
    prose.width = -1;
    built = 0;
}

const page_hooks_t DOCUMENT_PAGE = {build_document, paint_document,
                                    document_event, document_hotspots,
                                    leave_document, NULL};

/* -------------------------------------------------------------- receipt */

static void faces_field(char *out, size_t cap, unsigned mask)
{
    size_t used = 0;
    int face;
    out[0] = '\0';
    for (face = 0; face < FACE_COUNT && used < cap; ++face) {
        int wrote;
        if ((mask >> face & 1u) == 0)
            continue;
        wrote = snprintf(out + used, cap - used, "%s%s", used > 0 ? "," : "",
                         FACES[face].name);
        if (wrote < 0)
            return;
        used += (size_t)wrote;
    }
}

/* The receipt line of syntax role `role`; rgb=- if the library refused it. */
static const char *role_line(int role)
{
    rmgui_color_t color;
    int sampled = ((code.sampled >> role) & 1u) != 0;
    int used = snprintf(g.line, sizeof g.line,
                        "pane=code role=%s tokens=%u sample=%d,%d rgb=",
                        name_tail(name_of(STYLE_SYNTAX_NAMES,
                                          NAMES_COUNT(STYLE_SYNTAX_NAMES), role),
                                  SYNTAX_PREFIX),
                        code.tokens[role], sampled ? code.sample[role].x : -1,
                        sampled ? code.sample[role].y : -1);

    if (used < 0 || (size_t)used >= sizeof g.line)
        return g.line;
    if (rmgui_style_scheme_syntax(g.scheme, (rmgui_style_syntax_t)role, &color) != 0)
        (void)snprintf(g.line + used, sizeof g.line - (size_t)used, "-");
    else
        (void)snprintf(g.line + used, sizeof g.line - (size_t)used, "%u,%u,%u",
                       color.r, color.g, color.b);
    return g.line;
}

int rmgui_showcase_doc_count(void)
{
    return g.ready && built ? 2 + (int)RMGUI_STYLE_SYNTAX_COUNT : 0;
}

const char *rmgui_showcase_doc_line(int index)
{
    char faces[96];
    const rmgui_scroll_t *s;

    if (index < 0 || index >= rmgui_showcase_doc_count()) {
        g.line[0] = '\0';
        return g.line;
    }
    if (index < PANE_COUNT) {
        s = &panes[index];
        faces_field(faces, sizeof faces, index == CELL_PROSE ? prose.faces : CODE_FACES);
        if (index == CELL_PROSE)
            (void)snprintf(g.line, sizeof g.line,
                           "pane=prose lines=%d paragraphs=%zu width=%d faces=%s "
                           "refused=%d capped=%d offset=%d max=%d",
                           prose.line_count, ARTICLE_BLOCKS, prose.width, faces,
                           refused_of(prose.faces), prose.capped, s->offset_y,
                           rmgui_scroll_max_offset(s));
        else
            (void)snprintf(g.line, sizeof g.line,
                           "pane=code lines=%zu columns=%d clipped=%d faces=%s "
                           "refused=%d offset=%d max=%d",
                           LISTING_LINES, code.widest, code.clipped, faces,
                           refused_of(CODE_FACES), s->offset_y,
                           rmgui_scroll_max_offset(s));
        return g.line;
    }
    return role_line(index - PANE_COUNT);
}
