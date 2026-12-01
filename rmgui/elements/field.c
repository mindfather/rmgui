/* field.c — the text field element: validated byte edits, the retained and
 * incrementally updated wrap layout, the painter and the input function.
 *
 * Layout invariants (rmgui_field_layout_t, when valid):
 *   - row[0..count) are rows base..base+count of the text wrapped at wrap_w;
 *     starts strictly increase; `tail` is the start of row base+count when
 *     base+count < rows.
 *   - the retained range covers first-1 (when first > 0) .. first+visible.
 *   - text/length/revision equal the field's at the last update, so a row
 *     never indexes past the field's bytes while the layout is current. */
#include "field.h"

#include <string.h>

#include "font.h"
#include "paint.h"
#include "paint_internal.h"
#include "skin.h"
#include "target_font.h"
#include "target_scroll.h"
#include "target_effects.h"
#include "ui_internal.h"

#define NO_ROW UINT32_MAX
#define ROW_NONE UINT16_MAX
#define LOOKAHEAD_ROWS 2u

enum { CAPTURE_NONE, CAPTURE_TEXT, CAPTURE_BAR, CAPTURE_ACTION };

/* ------------------------------------------------------------------ UTF-8 */

static int is_continuation(unsigned char c) { return (c & 0xC0u) == 0x80u; }

/* Bytes of the well-formed, non-NUL UTF-8 sequence at s[0..avail), else 0. */
static size_t utf8_sequence(const unsigned char *s, size_t avail)
{
    unsigned lead = s[0], low = 0x80u, high = 0xBFu;
    size_t n, i;

    if (lead == 0) return 0;
    if (lead < 0x80u) return 1;
    if (lead < 0xC2u) return 0;
    if (lead < 0xE0u) n = 2;
    else if (lead < 0xF0u) {
        n = 3;
        if (lead == 0xE0u) low = 0xA0u;
        if (lead == 0xEDu) high = 0x9Fu;
    } else if (lead < 0xF5u) {
        n = 4;
        if (lead == 0xF0u) low = 0x90u;
        if (lead == 0xF4u) high = 0x8Fu;
    } else return 0;
    if (avail < n || s[1] < low || s[1] > high) return 0;
    for (i = 2; i < n; ++i)
        if (!is_continuation(s[i])) return 0;
    return n;
}

/* Longest well-formed, NUL-free prefix of text[0..length) of at most `limit`
 * bytes, ending on a codepoint boundary. */
static size_t utf8_prefix(const char *text, size_t length, size_t limit)
{
    size_t at = 0;

    while (at < length) {
        size_t n = utf8_sequence((const unsigned char *)text + at, length - at);
        if (n == 0 || n > limit - at) break;
        at += n;
    }
    return at;
}

static uint32_t prev_boundary(const char *text, uint32_t at)
{
    if (at == 0) return 0;
    --at;
    while (at > 0 && is_continuation((unsigned char)text[at])) --at;
    return at;
}

static uint32_t next_boundary(const char *text, uint32_t length, uint32_t at)
{
    if (at >= length) return length;
    ++at;
    while (at < length && is_continuation((unsigned char)text[at])) ++at;
    return at;
}

/* Word tier: ASCII/Latin letters, digits and underscore form runs; whitespace
 * and punctuation each form runs; other scripts are single-codepoint words. */
static unsigned word_class(const char *text, uint32_t length, uint32_t at)
{
    const unsigned char *s = (const unsigned char *)text + at;
    uint32_t cp;
    size_t n, i;
    if (at >= length) return 0;
    n = utf8_sequence(s, length - at);
    cp = s[0] & (n == 1 ? 127u : n == 2 ? 31u : n == 3 ? 15u : 7u);
    for (i = 1; i < n; ++i) cp = (cp << 6) | (s[i] & 63u);
    if (cp == 32 || (cp >= 9 && cp <= 13) || cp == 0x85 ||
        cp == 0xA0 || cp == 0x1680 || (cp >= 0x2000 && cp <= 0x200A) ||
        cp == 0x2028 || cp == 0x2029 || cp == 0x202F || cp == 0x205F ||
        cp == 0x3000) return 1;
    if ((cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
        (cp >= '0' && cp <= '9') || cp == '_' ||
        cp == 0xAA || cp == 0xB5 || cp == 0xBA ||
        (cp >= 0xC0 && cp <= 0x2AF && cp != 0xD7 && cp != 0xF7) ||
        (cp >= 0x1E00 && cp <= 0x1EFF) || (cp >= 0x2C60 && cp <= 0x2C7F) ||
        (cp >= 0xA720 && cp <= 0xA7FF) || (cp >= 0xAB30 && cp <= 0xAB6F) ||
        (cp >= 0x10780 && cp <= 0x107BF) || (cp >= 0x1DF00 && cp <= 0x1DFFF)) return 2;
    if (cp < 0xC0 || (cp >= 0x2000 && cp <= 0x206F) ||
        (cp >= 0x3001 && cp <= 0x303F)) return 3;
    return 4;
}

static uint32_t word_edge(const rmgui_field_t *self, uint32_t at, int right)
{
    unsigned c;
    uint32_t next;
    if (self->mask.codepoint != 0)
        return right ? next_boundary(self->text, self->length, at) : prev_boundary(self->text, at);
    if (right) {
        if (at == self->length) return at;
        c = word_class(self->text, self->length, at);
        do {
            at = next_boundary(self->text, self->length, at);
        } while (c != 4 && at < self->length &&
                 word_class(self->text, self->length, at) == c);
        while (at < self->length && word_class(self->text, self->length, at) == 1)
            at = next_boundary(self->text, self->length, at);
    } else {
        while (at > 0 && word_class(self->text, self->length,
                                   prev_boundary(self->text, at)) == 1)
            at = prev_boundary(self->text, at);
        if (at == 0) return at;
        at = prev_boundary(self->text, at);
        c = word_class(self->text, self->length, at);
        while (c != 4 && at > 0) {
            next = prev_boundary(self->text, at);
            if (word_class(self->text, self->length, next) != c) break;
            at = next;
        }
    }
    return at;
}

static void history_break(rmgui_field_t *self)
{
    if (self->history != NULL) self->history->coalesce = 0;
}

static void history_clear(rmgui_field_t *self)
{
    if (self->history != NULL) {
        self->history->first = self->history->count = self->history->applied = 0;
        self->history->coalesce = 0;
    }
}

static void history_note(rmgui_field_t *self, uint32_t at, uint32_t removed,
                         const char *bytes, uint32_t inserted)
{
    rmgui_field_history_t *h = self->history;
    rmgui_field_edit_t *r;
    char *slot;
    size_t index;
    unsigned mode = removed == 0 ? 1u : inserted == 0 ?
                    (at < self->caret ? 2u : 3u) : 0u;
    if (h == NULL) return;
    if (h->records == NULL || h->bytes == NULL || h->capacity == 0 ||
        h->stride == 0 || h->capacity > SIZE_MAX / h->stride ||
        (size_t)removed + inserted > h->stride) {
        history_clear(self);
        return;
    }
    h->count = h->applied;
    if (h->count > 0 && mode != 0 && h->coalesce == mode) {
        index = (h->first + h->count - 1) % h->capacity;
        r = &h->records[index];
        slot = h->bytes + index * h->stride;
        if ((size_t)r->removed + r->inserted + removed + inserted <= h->stride &&
            self->caret == self->anchor) {
            if (mode == 1 && r->removed == 0 && at == r->at + r->inserted) {
                memcpy(slot + r->inserted, bytes, inserted);
                r->inserted += inserted;
            } else if (mode == 2 && r->inserted == 0 && at + removed == r->at) {
                memmove(slot + removed, slot, r->removed);
                memcpy(slot, self->text + at, removed);
                r->at = at;
                r->removed += removed;
            } else if (mode == 3 && r->inserted == 0 && at == r->at) {
                memcpy(slot + r->removed, self->text + at, removed);
                r->removed += removed;
            } else goto new_record;
            r->after_caret = r->after_anchor = at + inserted;
            return;
        }
    }
new_record:
    if (h->count == h->capacity) {
        h->first = (h->first + 1) % h->capacity;
        --h->count;
    }
    index = (h->first + h->count) % h->capacity;
    r = &h->records[index];
    slot = h->bytes + index * h->stride;
    r->at = at; r->removed = removed; r->inserted = inserted;
    r->caret = self->caret; r->anchor = self->anchor;
    r->after_caret = r->after_anchor = at + inserted;
    if (removed != 0) memcpy(slot, self->text + at, removed);
    if (inserted != 0) memcpy(slot + removed, bytes, inserted);
    ++h->count;
    h->applied = h->count;
    h->coalesce = self->caret == self->anchor ? mode : 0;
}
/* -------------------------------------------------------------- the model */

int rmgui_field_bind(rmgui_field_t *self, char *storage, size_t capacity)
{
    size_t length = 0;
    uint8_t revision, multiline;
    const char *hint;
    const rmgui_field_actions_t *actions;

    if (self == NULL || storage == NULL || capacity == 0 ||
        capacity > RMGUI_FIELD_CAPACITY_MAX)
        return -1;
    while (length < capacity && storage[length] != '\0') ++length;
    if (utf8_prefix(storage, length, length) != length) return -1;
    revision = (uint8_t)(self->revision + 1u);
    hint = self->hint;
    actions = self->actions;
    multiline = self->multiline;
    history_clear(self);
    memset(self, 0, offsetof(rmgui_field_t, host));
    self->preedit_length = self->preedit_cursor = self->preedit_start = self->preedit_end = 0;
    self->affinity = RMGUI_TEXT_AFFINITY_AFTER;
    storage[length] = '\0';
    self->text = storage;
    self->hint = hint;
    self->actions = actions;
    self->multiline = multiline;
    self->capacity = (uint32_t)capacity;
    self->length = self->caret = self->anchor = (uint32_t)length;
    self->revision = revision;
    return 0;
}

int rmgui_field_adopt(rmgui_field_t *self, const char *text, size_t length)
{
    if (self == NULL || self->text == NULL || length > self->capacity ||
        (text == NULL && length > 0))
        return -1;
    if (length > 0 && utf8_prefix(text, length, length) != length) return -1;
    if (length == self->length && (length == 0 || memcmp(self->text, text, length) == 0))
        return 0;
    history_clear(self);
    self->preedit_length = 0;
    memmove(self->text, text, length);
    self->text[length] = '\0';
    self->length = (uint32_t)length;
    if (self->caret > length) self->caret = (uint32_t)length;
    if (self->anchor > length) self->anchor = (uint32_t)length;
    while (self->caret > 0 && is_continuation((unsigned char)self->text[self->caret]))
        --self->caret;
    while (self->anchor > 0 && is_continuation((unsigned char)self->text[self->anchor]))
        --self->anchor;
    self->view_explicit = 0;
    self->nav_set = 0;
    ++self->revision;
    return 0;
}

int rmgui_field_selection(const rmgui_field_t *self, size_t *start, size_t *end)
{
    if (self == NULL || self->text == NULL || self->caret == self->anchor) return -1;
    if (start != NULL) *start = self->caret < self->anchor ? self->caret : self->anchor;
    if (end != NULL) *end = self->caret < self->anchor ? self->anchor : self->caret;
    return 0;
}

void rmgui_field_select_all(rmgui_field_t *self)
{
    if (self == NULL || self->text == NULL) return;
    history_break(self);
    self->anchor = 0;
    self->caret = self->length;
    self->nav_set = 0;
}

/* ------------------------------------------------------ glyph motion */

/* The record describes the field as the last recording call left it. */
static int glyphs_current(const rmgui_field_glyphs_t *g, const rmgui_field_t *self)
{
    return g->text == self->text && g->length == self->length && g->revision == self->revision;
}

static void glyphs_stamp(rmgui_field_glyphs_t *g, const rmgui_field_t *self)
{
    g->text = self->text;
    g->length = self->length;
    g->revision = self->revision;
}

/* The glyph slots of a record: a field's, or a label's, whose ghost colours
 * move with their slots. */
typedef struct {
    rmgui_field_glyph_t *glyph;
    rmgui_color_t (*ghost_color)[RMGUI_FIELD_GLYPHS_GHOST_CAP]; /* NULL for a field */
    uint8_t *count;
} glyph_store_t;

static glyph_store_t field_store(rmgui_field_glyphs_t *g)
{
    glyph_store_t s = {g->glyph, NULL, &g->count};
    return s;
}

static void glyph_remove(const glyph_store_t *s, unsigned i)
{
    size_t after = *s->count - i - 1u;

    memmove(&s->glyph[i], &s->glyph[i + 1], after * sizeof s->glyph[0]);
    if (s->ghost_color != NULL)
        memmove(&s->ghost_color[i], &s->ghost_color[i + 1], after * sizeof s->ghost_color[0]);
    --*s->count;
}

/* Append `glyph`, retiring the oldest edit first when the record is full.
 * A label's slot takes the ghost's colours `color` (none for an
 * insertion). */
static void glyph_append(const glyph_store_t *s, const rmgui_field_glyph_t *glyph,
                         const rmgui_color_t *color)
{
    unsigned at;

    if (*s->count == RMGUI_FIELD_GLYPHS_CAP) {
        unsigned i, oldest = 0;
        for (i = 1; i < *s->count; ++i)
            if (s->glyph[i].age_ms > s->glyph[oldest].age_ms) oldest = i;
        glyph_remove(s, oldest);
    }
    at = *s->count;
    s->glyph[at] = *glyph;
    if (s->ghost_color != NULL) {
        memset(s->ghost_color[at], 0, sizeof s->ghost_color[at]);
        if (color != NULL) memcpy(s->ghost_color[at], color, glyph->ghost_length * sizeof *color);
    }
    ++*s->count;
}

/* Record the replacement of `removed` bytes at `at` (still readable at
 * `gone`, coloured `gone_color` in a label) by `inserted` bytes. Recorded
 * spans after the edit move with it; a span the edit reaches into is
 * retired. The removed bytes become the record's only ghost, retiring any
 * earlier one; when they leave none, an earlier ghost at `at` moves past
 * the inserted bytes. Removed bytes holding a '\n' leave no ghost: the font
 * would draw the line break as a glyph. 1 when the edit left a ghost. */
static int glyphs_note(const glyph_store_t *s, uint32_t at, uint32_t removed, const char *gone,
                       const rmgui_color_t *gone_color, uint32_t inserted)
{
    int ghost = removed > 0 && removed <= RMGUI_FIELD_GLYPHS_GHOST_CAP &&
                memchr(gone, '\n', removed) == NULL;
    rmgui_field_glyph_t glyph;
    unsigned i = 0;

    while (i < *s->count) {
        rmgui_field_glyph_t *r = &s->glyph[i];
        if (r->ghost_length > 0) {
            if (ghost || (r->at > at && r->at < at + removed)) {
                glyph_remove(s, i);
                continue;
            }
            if (r->at == at)
                r->at = at + inserted;
            else if (r->at > at)
                r->at = r->at - removed + inserted;
        } else if (r->at + r->length > at) {
            if (r->at < at + removed) {
                glyph_remove(s, i);
                continue;
            }
            r->at = r->at - removed + inserted;
        }
        ++i;
    }
    if (ghost) {
        memset(&glyph, 0, sizeof glyph);
        glyph.at = at + inserted;
        glyph.ghost_length = (uint8_t)removed;
        memcpy(glyph.ghost, gone, removed);
        glyph_append(s, &glyph, gone_color);
    }
    if (inserted > 0) {
        memset(&glyph, 0, sizeof glyph);
        glyph.at = at;
        glyph.length = inserted;
        glyph_append(s, &glyph, NULL);
    }
    return ghost;
}

/* Age every slot by `dt_ms`, retiring insertions at
 * RMGUI_FIELD_GLYPHS_DURATION_MS and deletions at RMGUI_FIELD_GLYPHS_ERASE_MS.
 * 1 when the record changed. */
static int glyphs_age(const glyph_store_t *s, uint32_t dt_ms)
{
    unsigned i = 0;

    if (*s->count == 0 || dt_ms == 0) return 0;
    while (i < *s->count) {
        rmgui_field_glyph_t *r = &s->glyph[i];
        uint32_t life = r->ghost_length > 0 ? RMGUI_FIELD_GLYPHS_ERASE_MS
                                            : RMGUI_FIELD_GLYPHS_DURATION_MS;
        if (dt_ms >= life - r->age_ms) {
            glyph_remove(s, i);
            continue;
        }
        r->age_ms = (uint16_t)(r->age_ms + dt_ms);
        ++i;
    }
    return 1;
}

/* One byte replacement: [at, at+removed) becomes `inserted` bytes, recorded
 * in `glyphs` when not NULL. The caller guarantees the bounds and the
 * capacity. */
typedef struct { uint32_t at, removed, inserted; } field_edit_t;

static field_edit_t field_replace(rmgui_field_t *self, uint32_t at, uint32_t removed,
                                  const char *bytes, uint32_t inserted,
                                  rmgui_field_glyphs_t *glyphs)
{
    field_edit_t edit = {at, removed, inserted};
    char *text = self->text;

    history_note(self, at, removed, bytes, inserted);
    self->preedit_length = 0;
    if (glyphs != NULL) {
        glyph_store_t s = field_store(glyphs);
        if (glyphs_note(&s, at, removed, text + at, NULL, inserted))
            glyphs->caret_after_ghost = self->caret == at + removed;
    }
    memmove(text + at + inserted, text + at + removed, self->length - at - removed);
    if (inserted > 0) memcpy(text + at, bytes, inserted);
    self->length = self->length - removed + inserted;
    text[self->length] = '\0';
    self->caret = self->anchor = at + inserted;
    if (self->text_options != NULL) self->affinity = RMGUI_TEXT_AFFINITY_AFTER;
    self->view_explicit = 0;
    self->nav_set = 0;
    ++self->revision;
    return edit;
}

/* Replace the selection (or insert at the caret) with the longest valid
 * prefix of `bytes` that fits. Returns 1 and the edit when bytes changed. */
static int field_insert(rmgui_field_t *self, const char *bytes, size_t length,
                        field_edit_t *edit, rmgui_field_glyphs_t *glyphs)
{
    uint32_t start = self->caret < self->anchor ? self->caret : self->anchor;
    uint32_t end = self->caret < self->anchor ? self->anchor : self->caret;
    size_t room = self->capacity - (self->length - (end - start));
    size_t fit = bytes != NULL ? utf8_prefix(bytes, length, room) : 0;

    if (fit == 0) return 0;
    *edit = field_replace(self, start, end - start, bytes, (uint32_t)fit, glyphs);
    return 1;
}

size_t rmgui_field_insert(rmgui_field_t *self, const char *text, size_t bytes)
{
    field_edit_t edit;

    if (self == NULL || self->text == NULL || !field_insert(self, text, bytes, &edit, NULL))
        return 0;
    return edit.inserted;
}

/* Remove the selection, else the codepoint before (backward) or after the
 * caret. Returns 1 and the edit when bytes changed. */
static int field_erase(rmgui_field_t *self, int backward, field_edit_t *edit,
                       rmgui_field_glyphs_t *glyphs)
{
    uint32_t start = self->caret < self->anchor ? self->caret : self->anchor;
    uint32_t end = self->caret < self->anchor ? self->anchor : self->caret;

    if (start == end) {
        if (backward) start = prev_boundary(self->text, self->caret);
        else end = next_boundary(self->text, self->length, self->caret);
    }
    if (start == end) return 0;
    *edit = field_replace(self, start, end - start, NULL, 0, glyphs);
    return 1;
}

static int field_command(rmgui_field_t *self, rmgui_field_command_t command,
                         rmgui_field_glyphs_t *glyphs)
{
    rmgui_field_history_t *h;
    const rmgui_host_t *host;
    uint32_t a, b;
    if (self == NULL || self->text == NULL) return -1;
    h = self->history;
    host = self->host;
    a = self->caret < self->anchor ? self->caret : self->anchor;
    b = self->caret < self->anchor ? self->anchor : self->caret;
    if (command == RMGUI_FIELD_COMMAND_UNDO || command == RMGUI_FIELD_COMMAND_REDO) {
        int redo = command == RMGUI_FIELD_COMMAND_REDO;
        size_t index;
        rmgui_field_edit_t *r;
        char *slot;
        if (h == NULL || h->records == NULL || h->bytes == NULL ||
            h->capacity == 0 || (redo ? h->applied == h->count : h->applied == 0))
            return -1;
        index = (h->first + h->applied - (redo ? 0u : 1u)) % h->capacity;
        r = &h->records[index];
        slot = h->bytes + index * h->stride;
        if (r->at > self->length ||
            (redo ? r->removed : r->inserted) > self->length - r->at ||
            (uint64_t)self->length + (redo ? r->inserted : r->removed) >
            (uint64_t)self->capacity + (redo ? r->removed : r->inserted)) return -1;
        self->history = NULL;
        field_replace(self, r->at, redo ? r->removed : r->inserted,
                      redo ? slot + r->removed : slot,
                      redo ? r->inserted : r->removed, glyphs);
        self->history = h;
        self->caret = redo ? r->after_caret : r->caret;
        self->anchor = redo ? r->after_anchor : r->anchor;
        if (redo) ++h->applied;
        else --h->applied;
        history_break(self);
        return 0;
    }
    if (command == RMGUI_FIELD_COMMAND_SELECT_ALL) {
        rmgui_field_select_all(self);
        self->preedit_length = 0;
        return 0;
    }
    if (command == RMGUI_FIELD_COMMAND_COPY || command == RMGUI_FIELD_COMMAND_CUT) {
        if (self->mask.codepoint != 0 || a == b || host == NULL || host->clipboard_set == NULL ||
            host->clipboard_set(host->context, self->text + a, b - a) != 0) return -1;
        history_break(self);
        if (command == RMGUI_FIELD_COMMAND_CUT)
            field_replace(self, a, b - a, NULL, 0, glyphs);
        history_break(self);
        return 0;
    }
    if (command == RMGUI_FIELD_COMMAND_PASTE) {
        size_t length = 0;
        if (host == NULL || host->clipboard_get == NULL || self->clipboard == NULL ||
            host->clipboard_get(host->context, self->clipboard,
                                self->clipboard_capacity, &length) != 0 ||
            length > self->clipboard_capacity || length > self->capacity - self->length + b - a ||
            utf8_prefix(self->clipboard, length, length) != length) return -1;
        history_break(self);
        if (length != 0 || a != b)
            field_replace(self, a, b - a, self->clipboard, (uint32_t)length, glyphs);
        history_break(self);
        return 0;
    }
    return -1;
}

int rmgui_field_command(rmgui_field_t *self, rmgui_field_command_t command)
{
    return field_command(self, command, NULL);
}

/* --------------------------------------------------------- the text flow */

static unsigned mask_encode(uint32_t cp, char utf8[4])
{
    unsigned n;

    if (cp == 0 || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu)) return 0;
    if (cp < 0x80u) {
        utf8[0] = (char)cp;
        return 1;
    }
    n = cp < 0x800u ? 2u : cp < 0x10000u ? 3u : 4u;
    for (unsigned i = n - 1u; i != 0; --i) {
        utf8[i] = (char)(0x80u | (cp & 0x3fu));
        cp >>= 6;
    }
    utf8[0] = (char)((n == 2 ? 0xc0u : n == 3 ? 0xe0u : 0xf0u) | cp);
    return n;
}

/* Retained field offsets are source bytes; font and shaper offsets are
 * display bytes. The table includes the source end boundary. */
static uint32_t source_byte(const rmgui_field_layout_t *layout, size_t display)
{
    return layout->mask_bytes ? layout->mask.offsets[display / layout->mask_bytes] :
        (uint32_t)display;
}

static uint32_t display_byte(const rmgui_field_layout_t *layout, uint32_t source)
{
    if (layout->mask_bytes == 0) return source;
    size_t low = 0, high = layout->mask_length / layout->mask_bytes;
    while (low < high) {
        size_t mid = low + (high - low) / 2;
        if (layout->mask.offsets[mid] < source) low = mid + 1;
        else high = mid;
    }
    return (uint32_t)(low * layout->mask_bytes);
}

static int mask_preedit(rmgui_field_layout_t *layout, const char *text, size_t length,
                         size_t cursor, size_t start, size_t end)
{
    size_t count = 0, c = 0, a = 0, b = 0, bytes = layout->mask_bytes;
    char *display = layout->mask.utf8 + layout->mask_length;
    char glyph[4];

    for (size_t i = 0; i < length; ++i) {
        if (is_continuation((unsigned char)text[i])) continue;
        ++count;
        c += i < cursor;
        a += i < start;
        b += i < end;
    }
    if (count > (layout->mask.utf8_capacity - layout->mask_length) / bytes) return -1;
    if (count != 0) {
        if (mask_encode(layout->mask.codepoint, glyph) != bytes) return -1;
        for (size_t i = 0; i < count; ++i) memcpy(display + i * bytes, glyph, bytes);
    }
    layout->mask_preedit_length = count * bytes;
    layout->mask_cursor = c * bytes;
    layout->mask_start = a * bytes;
    layout->mask_end = b * bytes;
    return 0;
}

static int mask_prepare(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    const rmgui_field_mask_t *mask = &self->mask;
    size_t count = 0, limit;
    char glyph[4];

    layout->mask_bytes = 0;
    layout->mask.codepoint = mask->codepoint;
    if (mask->codepoint == 0) return 0;
    unsigned bytes = mask_encode(mask->codepoint, glyph);
    if (bytes == 0 || mask->offsets == NULL || mask->offset_capacity == 0 || mask->utf8 == NULL)
        return -1;
    limit = mask->utf8_capacity / bytes;
    if (limit >= mask->offset_capacity) limit = mask->offset_capacity - 1u;
    for (uint32_t at = 0; at < self->length; at = next_boundary(self->text, self->length, at)) {
        if (count == limit) return -1;
        mask->offsets[count] = (uint16_t)at;
        memcpy(mask->utf8 + count * bytes, glyph, bytes);
        ++count;
    }
    mask->offsets[count] = (uint16_t)self->length;
    layout->mask = *mask;
    layout->mask_bytes = (uint8_t)bytes;
    layout->mask_length = count * bytes;
    return mask_preedit(layout, self->preedit, self->preedit_length,
        self->preedit_cursor, self->preedit_start, self->preedit_end);
}

static const char *display_preedit(const rmgui_field_t *self, const rmgui_field_layout_t *layout)
{
    return layout->mask_bytes ? layout->mask.utf8 + layout->mask_length : self->preedit;
}

static size_t display_preedit_length(const rmgui_field_t *self, const rmgui_field_layout_t *layout)
{
    return layout->mask_bytes ? layout->mask_preedit_length : self->preedit_length;
}

typedef struct {
    const char *text;
    uint32_t length;
    const rmgui_field_metrics_t *metrics;
    int wrap_w;
    const rmgui_field_layout_t *layout;
} field_flow_t;

static int metrics_valid(const rmgui_field_metrics_t *m)
{
    return m->font != NULL && m->font_px > 0 && m->line_height > 0 &&
           m->line_height <= UINT16_MAX && m->min_rows > 0 && m->max_rows >= 0 &&
           m->scale_percent >= 1 && m->scale_percent <= 400;
}

static int metrics_equal(const rmgui_field_metrics_t *a, const rmgui_field_metrics_t *b)
{
    return a->font == b->font && a->font_px == b->font_px && a->line_height == b->line_height &&
           a->min_rows == b->min_rows && a->scale_percent == b->scale_percent &&
           a->style == b->style;
}

static int bar_width(const rmgui_field_metrics_t *metrics)
{
    int width = (RMGUI_SCROLL_BAR_WIDTH * metrics->scale_percent + 50) / 100;
    return width > 0 ? width : 1;
}

/* ---------------------------------------------------------------- actions */

static int actions_valid(const rmgui_field_actions_t *actions)
{
    unsigned i;

    if (actions == NULL) return 1;
    if (actions->count > RMGUI_FIELD_ACTION_MAX || (actions->count > 0 && actions->action == NULL))
        return 0;
    for (i = 0; i < actions->count; ++i)
        if (actions->action[i].label == NULL || actions->action[i].slot > RMGUI_FIELD_SLOT_TRAIL)
            return 0;
    return 1;
}

/* A quarter line height: a label's inset in its button, and the space
 * between neighbouring buttons and between a strip and the text column. */
static int action_gap(const rmgui_field_metrics_t *m)
{
    return m->line_height >= 4 ? m->line_height / 4 : 1;
}

static int action_width(const rmgui_field_metrics_t *m, const rmgui_field_action_t *a)
{
    return rmgui_font_measure(m->font, a->label, strlen(a->label), m->font_px) +
           2 * action_gap(m);
}

/* Lay a valid table's actions out in `box` for a text that is `filled`
 * (non-empty): rect[i] for action i ({0} when it does not exist), *column
 * the text column between the strips (zero width when they fill the box). */
static void place_actions(const rmgui_field_actions_t *actions, int filled,
                          const rmgui_field_metrics_t *m, rmgui_rect_t box,
                          rmgui_rect_t rect[RMGUI_FIELD_ACTION_MAX], rmgui_rect_t *column)
{
    int64_t left = box.x, right = (int64_t)box.x + box.w;
    int gap = action_gap(m);
    unsigned i, count = actions->count;

    memset(rect, 0, RMGUI_FIELD_ACTION_MAX * sizeof rect[0]);
    for (i = 0; i < count; ++i) {
        const rmgui_field_action_t *a = &actions->action[i];
        if (a->slot != RMGUI_FIELD_SLOT_LEAD || (a->needs_content && !filled)) continue;
        rect[i] = (rmgui_rect_t){(int)left, box.y, action_width(m, a), m->line_height};
        left += (int64_t)rect[i].w + gap;
    }
    for (i = count; i-- > 0;) {
        const rmgui_field_action_t *a = &actions->action[i];
        if (a->slot != RMGUI_FIELD_SLOT_TRAIL || (a->needs_content && !filled)) continue;
        rect[i].w = action_width(m, a);
        right -= rect[i].w;
        rect[i] = (rmgui_rect_t){(int)right, box.y, rect[i].w, m->line_height};
        right -= gap;
    }
    *column = box;
    column->x = (int)left;
    column->w = right > left ? (int)(right - left) : 0;
}

static void cache_actions(rmgui_field_layout_t *layout, const rmgui_field_actions_t *actions,
                          const rmgui_rect_t rect[RMGUI_FIELD_ACTION_MAX])
{
    if (actions != NULL) {
        memcpy(layout->action, rect, sizeof layout->action);
        layout->has_actions = 1;
    } else if (layout->has_actions) {
        memset(layout->action, 0, sizeof layout->action);
        layout->has_actions = 0;
    }
}

static field_flow_t flow_of(const rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    if (layout->mask_bytes != 0)
        return (field_flow_t){layout->mask.utf8, (uint32_t)layout->mask_length,
            &layout->metrics, layout->wrap_w, layout};
    return (field_flow_t){self->text, self->length, &layout->metrics, layout->wrap_w, layout};
}

/* Wrap the row starting at `start`; *next is the following row's start or
 * NO_ROW. A text ending in '\n' owns one more empty row at its end. */
static int flow_row(const field_flow_t *f, uint32_t start, rmgui_field_row_t *row,
                    uint32_t *next)
{
    rmgui_text_line_t line;
    uint32_t display = display_byte(f->layout, start);

    if (display >= f->length) {
        row->start = row->end = (uint16_t)start;
        row->width = 0;
        *next = NO_ROW;
        return 0;
    }
    if (rmgui_text_flow_line_prefix(f->text, f->length, display, f->metrics->font_px,
                                    f->wrap_w, rmgui_font_measure_layout,
                                    rmgui_font_measure_prefix, f->metrics->font,
                                    NULL, 0, &line) != 0 ||
        line.next <= display || line.next > f->length || line.end < display ||
        line.end > line.next)
        return -1;
    row->start = (uint16_t)start;
    row->end = (uint16_t)source_byte(f->layout, line.end);
    row->width = line.width;
    if (line.next < f->length) *next = source_byte(f->layout, line.next);
    else if (f->text[f->length - 1] == '\n') *next = source_byte(f->layout, f->length);
    else *next = NO_ROW;
    return 0;
}

/* Width of text[start, end) of the `length`-byte text, through a prefix
 * cursor over non-decreasing ends. */
static int measure_span(const rmgui_font_t *font, int font_px, const char *text, uint32_t length,
                        uint32_t start, uint32_t end, void *cursor, int *width)
{
    int h = 0;

    *width = 0;
    if (end <= start) return 0;
    return rmgui_font_measure_prefix(font, text, length, start, end, font_px, cursor, width,
                                     &h) != 0 ? -1 : 0;
}

static int span_width(const field_flow_t *f, uint32_t start, uint32_t end, void *cursor,
                      int *width)
{
    return measure_span(f->metrics->font, f->metrics->font_px, f->text, f->length,
        display_byte(f->layout, start), display_byte(f->layout, end), cursor, width);
}

/* Rows the box can show: content height in rows, 1..RMGUI_FIELD_VISIBLE_MAX. */
static unsigned rows_cap_of(const rmgui_field_layout_t *layout)
{
    int rows = layout->content.h / layout->metrics.line_height;

    if (rows < 1) return 1;
    return rows > RMGUI_FIELD_VISIBLE_MAX ? RMGUI_FIELD_VISIBLE_MAX : (unsigned)rows;
}

/* Count every row and retain rows 0..CAP. */
static int flow_scan(rmgui_field_layout_t *layout, const field_flow_t *f)
{
    uint32_t start = 0, next;
    unsigned n = 0;
    rmgui_field_row_t row;

    layout->base = layout->count = layout->tail = 0;
    while (start != NO_ROW) {
        if (n > RMGUI_FIELD_CAPACITY_MAX + 1u || flow_row(f, start, &row, &next) != 0)
            return -1;
        if (n < RMGUI_FIELD_ROWS_CAP) layout->row[n] = row;
        ++n;
        if (n == RMGUI_FIELD_ROWS_CAP && next != NO_ROW) layout->tail = (uint16_t)next;
        start = next;
    }
    layout->rows = (uint16_t)n;
    layout->count = (uint16_t)(n < RMGUI_FIELD_ROWS_CAP ? n : RMGUI_FIELD_ROWS_CAP);
    return 0;
}

/* *rows: the rows the text wraps to at `wrap_w`, counting stopped at `limit`. */
static int flow_count(const field_flow_t *f, unsigned limit, unsigned *rows)
{
    uint32_t start = 0, next;
    rmgui_field_row_t row;

    *rows = 0;
    while (start != NO_ROW && *rows < limit) {
        if (flow_row(f, start, &row, &next) != 0) return -1;
        ++*rows;
        start = next;
    }
    return 0;
}

/* Shaped mode retains the complete caller-owned result; row[] remains the
 * same small public viewport cache used by scrolling and accessibility. */
static int shaped_flow(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    const char *text = layout->mask_bytes ? layout->mask.utf8 : self->text;
    size_t length = layout->mask_bytes ? layout->mask_length : self->length;

    layout->wrap_w = layout->content.w > 0 ? layout->content.w : 0;
    layout->has_bar = 0;
    if (rmgui_text_shape(layout->metrics.font, text, length,
        layout->metrics.font_px, layout->wrap_w, self->text_options, &layout->shaped) != 0)
        return -1;
    if (layout->shaped.line_count == 0 || layout->shaped.line_count > UINT16_MAX) return -1;
    layout->shaped_full_rows = (uint16_t)layout->shaped.line_count;
    if (layout->shaped.line_count > rows_cap_of(layout) &&
        layout->content.w > bar_width(&layout->metrics)) {
        layout->wrap_w = layout->content.w - bar_width(&layout->metrics);
        layout->has_bar = 1;
        if (rmgui_text_shape(layout->metrics.font, text, length,
            layout->metrics.font_px, layout->wrap_w, self->text_options, &layout->shaped) != 0)
            return -1;
    }
    if (layout->shaped.line_count == 0 || layout->shaped.line_count > UINT16_MAX) return -1;
    layout->rows = (uint16_t)layout->shaped.line_count;
    return 0;
}

/* Wrap the whole text: full width first, narrowed by the scrollbar gutter
 * when the rows overflow the box. Narrowing only adds rows, so the decision
 * cannot oscillate. */
static int flow_full(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    field_flow_t f;
    unsigned rows_cap = rows_cap_of(layout);

    if (self->text_options != NULL) return shaped_flow(layout, self);
    layout->wrap_w = layout->content.w > 0 ? layout->content.w : 0;
    layout->has_bar = 0;
    f = flow_of(layout, self);
    if (flow_scan(layout, &f) != 0) return -1;
    if (layout->rows > rows_cap && layout->content.w > bar_width(&layout->metrics)) {
        layout->wrap_w = layout->content.w - bar_width(&layout->metrics);
        layout->has_bar = 1;
        f.wrap_w = layout->wrap_w;
        if (flow_scan(layout, &f) != 0) return -1;
    }
    return 0;
}

/* Index into row[] of the retained row holding `byte`, or -1 outside. */
static int retained_row_of(const rmgui_field_layout_t *layout, uint32_t byte)
{
    int low = 0, high = (int)layout->count - 1;

    if (layout->count == 0 || byte < layout->row[0].start) return -1;
    if ((unsigned)layout->base + layout->count < layout->rows && byte >= layout->tail)
        return -1;
    while (low < high) {
        int mid = (low + high + 1) / 2;
        if (layout->row[mid].start <= byte) low = mid;
        else high = mid - 1;
    }
    return low;
}

/* Nearest known row start at or before row `row`: the retained range when it
 * reaches that far, else the text start. */
static void known_start(const rmgui_field_layout_t *layout, unsigned row,
                        uint32_t *start, unsigned *index)
{
    unsigned end = (unsigned)layout->base + layout->count;

    *start = 0;
    *index = 0;
    if (layout->count == 0 || row < layout->base) return;
    if (row < end) {
        *start = layout->row[row - layout->base].start;
        *index = row;
    } else if (end < layout->rows) {
        *start = layout->tail;
        *index = end;
    }
}

/* Make row[] hold rows base..base+CAP (fewer at the end of the text). */
static int retain(rmgui_field_layout_t *layout, const field_flow_t *f, unsigned base)
{
    uint32_t start, next;
    unsigned index, kept = 0;
    rmgui_field_row_t row;

    known_start(layout, base, &start, &index);
    if (index == base && layout->count > 0 && base >= layout->base &&
        base < (unsigned)layout->base + layout->count) {
        kept = (unsigned)layout->base + layout->count - base;
        memmove(layout->row, layout->row + (base - layout->base), kept * sizeof row);
        start = (unsigned)layout->base + layout->count < layout->rows ? layout->tail : NO_ROW;
        index = base + kept;
    }
    for (; index < base; ++index) {
        if (start == NO_ROW || flow_row(f, start, &row, &next) != 0) return -1;
        start = next;
    }
    while (kept < RMGUI_FIELD_ROWS_CAP && start != NO_ROW) {
        if (flow_row(f, start, &layout->row[kept], &next) != 0) return -1;
        ++kept;
        start = next;
    }
    if ((start == NO_ROW) != (base + kept == layout->rows)) return -1;
    layout->base = (uint16_t)base;
    layout->count = (uint16_t)kept;
    layout->tail = start == NO_ROW ? 0 : (uint16_t)start;
    return 0;
}

/* Row index holding `byte`, flowing forward from the nearest known start. */
static int locate(const rmgui_field_layout_t *layout, const field_flow_t *f, uint32_t byte,
                  unsigned *out)
{
    uint32_t start = 0, next;
    unsigned index = 0;
    rmgui_field_row_t row;
    int local = retained_row_of(layout, byte);

    if (local >= 0) {
        *out = layout->base + (unsigned)local;
        return 0;
    }
    if (layout->count > 0 && (unsigned)layout->base + layout->count < layout->rows &&
        byte >= layout->tail) {
        start = layout->tail;
        index = (unsigned)layout->base + layout->count;
    }
    for (; index < layout->rows; ++index) {
        if (flow_row(f, start, &row, &next) != 0) return -1;
        if (next == NO_ROW || next > byte) {
            *out = index;
            return 0;
        }
        start = next;
    }
    return -1;
}

/* ------------------------------------------------ window, caret, selection */

static unsigned visible_of(const rmgui_field_layout_t *layout)
{
    unsigned cap = rows_cap_of(layout);
    unsigned least = (unsigned)layout->metrics.min_rows < cap ? (unsigned)layout->metrics.min_rows : cap;

    if (layout->rows < least) return least;
    return layout->rows > cap ? cap : layout->rows;
}

static int place_window(rmgui_field_layout_t *layout, const field_flow_t *f)
{
    unsigned visible = visible_of(layout);
    unsigned max_first = layout->rows > visible ? layout->rows - visible : 0;
    unsigned first, base, want_end;

    layout->visible = (uint16_t)visible;
    if (layout->view_explicit) {
        first = layout->view_row < max_first ? layout->view_row : max_first;
    } else {
        unsigned caret_row;
        if (locate(layout, f, layout->caret, &caret_row) != 0) return -1;
        first = layout->first;
        if (first + visible <= caret_row) first = caret_row + 1 - visible;
        if (first > caret_row) first = caret_row;
        if (first > max_first) first = max_first;
    }
    layout->first = (uint16_t)first;
    base = first > 0 ? first - 1 : 0;
    want_end = first + visible + LOOKAHEAD_ROWS;
    if (want_end > layout->rows) want_end = layout->rows;
    if (layout->count == 0 || base < layout->base ||
        want_end > (unsigned)layout->base + layout->count)
        return retain(layout, f, base);
    return 0;
}

/* Pixel offset of `byte` within its retained row, clamped to the row's ink. */
static int row_offset(const rmgui_field_layout_t *layout, const field_flow_t *f, int local,
                      uint32_t byte, int *x)
{
    rmgui_text_prefix_cursor_t cursor;
    const rmgui_field_row_t *row = &layout->row[local];

    memset(&cursor, 0, sizeof cursor);
    return span_width(f, row->start, byte, cursor.bytes, x);
}

static int place_caret(rmgui_field_layout_t *layout, const field_flow_t *f)
{
    int local = retained_row_of(layout, layout->caret);
    unsigned row;

    layout->caret_in_view = 0;
    layout->caret_row = ROW_NONE;
    layout->caret_x = layout->caret_y = 0;
    if (local < 0) return 0;
    row = layout->base + (unsigned)local;
    layout->caret_row = (uint16_t)row;
    if (row < layout->first || row >= (unsigned)layout->first + layout->visible) return 0;
    layout->caret_in_view = 1;
    layout->caret_y = (int)(row - layout->first) * layout->metrics.line_height;
    return row_offset(layout, f, local, layout->caret, &layout->caret_x);
}

static int place_selection(rmgui_field_layout_t *layout, const field_flow_t *f)
{
    uint32_t a = layout->caret < layout->anchor ? layout->caret : layout->anchor;
    uint32_t b = layout->caret < layout->anchor ? layout->anchor : layout->caret;
    int la, lb;

    layout->sel_x0 = layout->sel_x1 = 0;
    if (a == b) return 0;
    la = retained_row_of(layout, a);
    lb = retained_row_of(layout, b);
    if (la >= 0) {
        uint32_t end = layout->row[la].end;
        if (row_offset(layout, f, la, a < end ? a : end, &layout->sel_x0) != 0) return -1;
    }
    if (lb >= 0) {
        uint32_t end = layout->row[lb].end;
        if (row_offset(layout, f, lb, b < end ? b : end, &layout->sel_x1) != 0) return -1;
    }
    return 0;
}

static void place_bar(rmgui_field_layout_t *layout)
{
    int line_height = layout->metrics.line_height;
    int view_h = (int)layout->visible * line_height;

    if (!layout->has_bar) {
        memset(&layout->bar, 0, sizeof layout->bar);
        return;
    }
    layout->bar.axes = RMGUI_SCROLL_AXES_Y;
    layout->bar.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    layout->bar.scale_percent = layout->metrics.scale_percent;
    layout->bar.style = layout->metrics.style;
    layout->bar.offset_y = (int)layout->first * line_height;
    rmgui_scroll_layout(&layout->bar, layout->content.w,
                        (int)layout->rows * line_height,
                        (rmgui_rect_t){layout->content.x, layout->content.y,
                                       layout->content.w, view_h});
}

static int shaped_auxiliary(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    const char *text = self->preedit_length ? display_preedit(self, layout) :
        (self->length == 0 ? self->hint : NULL);
    size_t length = self->preedit_length ? display_preedit_length(self, layout) :
        (text ? strlen(text) : 0);
    if (length == 0) {
        memset(&layout->shaped_aux, 0, sizeof layout->shaped_aux);
        layout->auxiliary_text_options = self->auxiliary_text_options;
        return 0;
    }
    if (self->auxiliary_text_options == NULL ||
        self->auxiliary_text_options->storage == self->text_options->storage)
        return -1;
    if (layout->shaped_aux.text == text && layout->shaped_aux.length == length &&
        layout->shaped_aux.font_px == layout->metrics.font_px &&
        layout->auxiliary_text_options == self->auxiliary_text_options)
        return 0;
    if (rmgui_text_shape(layout->metrics.font, text, length, layout->metrics.font_px, 0,
        self->auxiliary_text_options, &layout->shaped_aux) != 0) return -1;
    layout->auxiliary_text_options = self->auxiliary_text_options;
    return 0;
}

static int shaped_sync(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    int x, y, height = layout->metrics.font_px + 2;
    unsigned row, visible = visible_of(layout), first = layout->first;
    unsigned max_first = layout->rows > visible ? layout->rows - visible : 0;
    size_t a = display_byte(layout, self->caret < self->anchor ? self->caret : self->anchor);
    size_t b = display_byte(layout, self->caret < self->anchor ? self->anchor : self->caret);
    size_t count = 0;
    const rmgui_text_shaped_t *selected = &layout->shaped;

    if (shaped_auxiliary(layout, self) != 0 ||
        rmgui_text_caret(&layout->shaped, display_byte(layout, self->caret),
                        self->affinity, &x, &y) != 0)
        return -1;
    row = (unsigned)(y / height);
    if (row >= layout->rows) return -1;
    if (self->view_explicit) first = self->view_row;
    else {
        if (first + visible <= row) first = row + 1 - visible;
        if (first > row) first = row;
    }
    if (first > max_first) first = max_first;
    layout->first = (uint16_t)first;
    layout->visible = (uint16_t)visible;
    layout->base = (uint16_t)(first > 0 ? first - 1 : 0);
    layout->count = (uint16_t)(layout->rows - layout->base);
    if (layout->count > RMGUI_FIELD_ROWS_CAP) layout->count = RMGUI_FIELD_ROWS_CAP;
    for (unsigned i = 0; i < layout->count; ++i) {
        const rmgui_text_shaped_line_t *line = &layout->shaped.lines[layout->base + i];
        layout->row[i] = (rmgui_field_row_t){(uint16_t)source_byte(layout, line->start),
            (uint16_t)source_byte(layout, line->end), line->width};
    }
    layout->tail = (unsigned)layout->base + layout->count < layout->rows ?
        (uint16_t)source_byte(layout, layout->shaped.lines[layout->base + layout->count].start) : 0;
    layout->caret = self->caret;
    layout->anchor = self->anchor;
    layout->affinity = self->affinity;
    layout->view_row = self->view_row;
    layout->view_explicit = self->view_explicit;
    layout->caret_row = (uint16_t)row;
    layout->caret_in_view = row >= first && row < first + visible;
    layout->caret_x = x;
    layout->caret_y = ((int)row - (int)first) * layout->metrics.line_height;
    if (self->preedit_length != 0) {
        selected = &layout->shaped_aux;
        a = layout->mask_bytes ? layout->mask_start : self->preedit_start;
        b = layout->mask_bytes ? layout->mask_end : self->preedit_end;
    }
    if (rmgui_text_selection(selected, a, b, self->selection_rects,
        self->selection_rect_capacity, &count) != 0 ||
        (count != 0 && self->selection_rects == NULL)) return -1;
    layout->selection_rects = self->selection_rects;
    layout->selection_rect_capacity = self->selection_rect_capacity;
    layout->selection_rect_count = count;
    place_bar(layout);
    return 0;
}

static int preedit_offset(const rmgui_field_t *self, const rmgui_field_layout_t *layout)
{
    int x = 0, y;
    size_t cursor = layout->mask_bytes ? layout->mask_cursor : self->preedit_cursor;
    if (self->text_options != NULL)
        (void)rmgui_text_caret(&layout->shaped_aux, cursor,
            RMGUI_TEXT_AFFINITY_AFTER, &x, &y);
    else x = rmgui_font_measure(layout->metrics.font, display_preedit(self, layout),
        cursor, layout->metrics.font_px);
    return x;
}

/* Copy the field's caret/view state into the layout and derive the window,
 * caret offsets, selection offsets and scrollbar from the retained rows. */
static int sync(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    field_flow_t f = flow_of(layout, self);

    if (self->text_options != NULL) return shaped_sync(layout, self);
    layout->caret = self->caret;
    layout->anchor = self->anchor;
    layout->view_explicit = self->view_explicit;
    layout->view_row = self->view_row;
    if (place_window(layout, &f) != 0 || place_caret(layout, &f) != 0 ||
        place_selection(layout, &f) != 0)
        return -1;
    place_bar(layout);
    return 0;
}

static int layout_current(const rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    if (!layout->valid || layout->length != self->length || layout->revision != self->revision ||
        layout->text_options != self->text_options || layout->mask.codepoint != self->mask.codepoint)
        return 0;
    if (self->mask.codepoint == 0) return layout->text == self->text;
    return layout->mask.utf8 == self->mask.utf8 &&
        layout->mask.utf8_capacity == self->mask.utf8_capacity &&
        layout->mask.offsets == self->mask.offsets &&
        layout->mask.offset_capacity == self->mask.offset_capacity;
}

static void stamp(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    layout->text = layout->mask_bytes ? layout->mask.utf8 : self->text;
    layout->length = self->length;
    layout->revision = self->revision;
    layout->text_options = self->text_options;
    layout->valid = 1;
}

void rmgui_field_layout_invalidate(rmgui_field_layout_t *layout)
{
    if (layout != NULL) layout->valid = 0;
}

int rmgui_field_layout(const rmgui_field_t *self, const rmgui_field_metrics_t *metrics,
                       rmgui_rect_t box, rmgui_field_layout_t *layout)
{
    rmgui_field_layout_t next;
    rmgui_rect_t rect[RMGUI_FIELD_ACTION_MAX], content = box;
    const rmgui_field_actions_t *actions;
    int current, rewrap;

    if (self == NULL || metrics == NULL || layout == NULL || self->text == NULL ||
        !metrics_valid(metrics))
        return -1;
    actions = self->actions;
    if (actions != NULL) {
        if (!actions_valid(actions)) return -1;
        place_actions(actions, self->length > 0, metrics, box, rect, &content);
    } else if (content.w < 0) {
        content.w = 0;
    }
    current = layout_current(layout, self);
    rewrap = !current || !metrics_equal(&layout->metrics, metrics) ||
             content.w != layout->content.w || content.h != layout->content.h;
    if (!rewrap && content.x == layout->content.x && content.y == layout->content.y &&
        self->caret == layout->caret && self->anchor == layout->anchor &&
        (self->text_options == NULL ||
         (self->affinity == layout->affinity &&
          self->selection_rects == layout->selection_rects &&
          self->selection_rect_capacity == layout->selection_rect_capacity &&
          self->auxiliary_text_options == layout->auxiliary_text_options &&
          (self->preedit_length != 0 ?
           (layout->shaped_aux.text == display_preedit(self, layout) &&
            layout->shaped_aux.length == display_preedit_length(self, layout)) :
           (self->length != 0 || self->hint == NULL || self->hint[0] == '\0' ||
            (layout->shaped_aux.text == self->hint &&
             layout->shaped_aux.length == strlen(self->hint)))))) &&
        self->view_explicit == layout->view_explicit &&
        (!self->view_explicit || self->view_row == layout->view_row)) {
        layout->box = box;
        cache_actions(layout, actions, rect);
        return 0;
    }
    next = *layout;
    next.metrics = *metrics;
    next.box = box;
    next.content = content;
    cache_actions(&next, actions, rect);
    if (!current) {
        next.first = 0;
        if (mask_prepare(&next, self) != 0) return -1;
    }
    if (rewrap && (self->text_options != NULL || next.mask_bytes != 0))
        memset(&next.shaped_aux, 0, sizeof next.shaped_aux);
    if (rewrap && self->text_options == NULL && next.mask_bytes != 0)
        memset(&next.shaped, 0, sizeof next.shaped);
    if (rewrap && flow_full(&next, self) != 0) return -1;
    stamp(&next, self);
    if (sync(&next, self) != 0) return -1;
    *layout = next;
    return 0;
}

/* --------------------------------------------------- incremental re-wrap */

static int breaks_in(const char *text, uint32_t start, uint32_t end)
{
    for (; start < end; ++start)
        if (text[start] == ' ' || text[start] == '\t' || text[start] == '\n') return 1;
    return 0;
}

/* First retained row an edit at byte `at` can change: the row holding it,
 * extended upward while the preceding row's break decision reads the token
 * that reaches `at`. -1 when that row is not retained. */
static int first_affected(const rmgui_field_layout_t *layout, const char *text, uint32_t at)
{
    int local = retained_row_of(layout, at);

    if (local < 0) return -1;
    while (local > 0 && !breaks_in(text, layout->row[local].start, at)) --local;
    if (local == 0 && layout->base > 0 && !breaks_in(text, layout->row[0].start, at))
        return -1;
    return local;
}

typedef struct {
    rmgui_field_row_t row[RMGUI_FIELD_ROWS_CAP];
    unsigned produced;  /* rows produced from base, may exceed the cap */
    uint32_t tail;      /* start of row base+CAP once produced passes the cap */
} field_rows_t;

static void rows_push(field_rows_t *out, const rmgui_field_row_t *row, uint32_t start)
{
    if (out->produced < RMGUI_FIELD_ROWS_CAP) out->row[out->produced] = *row;
    else if (out->produced == RMGUI_FIELD_ROWS_CAP) out->tail = start;
    ++out->produced;
}

/* Re-wrap after one replacement, from the first affected row until a new row
 * start equals an old one shifted by the edit (the wrap has converged) or the
 * text ends. Returns 1 when the retained rows cannot answer (full re-wrap). */
static int rewrap_edit(rmgui_field_layout_t *layout, const rmgui_field_t *self,
                       field_edit_t edit)
{
    field_flow_t f = flow_of(layout, self);
    field_rows_t out;
    int64_t delta = (int64_t)edit.inserted - edit.removed;
    uint32_t hi_new = edit.at + edit.inserted, start, next;
    unsigned old_end = (unsigned)layout->base + layout->count;
    unsigned old_rows = layout->rows, m;
    int local = first_affected(layout, self->text, edit.at), converged = 0;
    int has_tail = old_end < old_rows;

    if (local < 0) return 1;
    memcpy(out.row, layout->row, (size_t)local * sizeof out.row[0]);
    out.produced = (unsigned)local;
    out.tail = 0;
    start = layout->row[local].start;
    m = (unsigned)local;
    while (start != NO_ROW && !converged) {
        rmgui_field_row_t row;
        if (start >= hi_new) {
            int64_t old_start = (int64_t)start - delta;
            while (m < layout->count && layout->row[m].start < old_start) ++m;
            converged = (m < layout->count && layout->row[m].start == old_start) ||
                        (m == layout->count && has_tail && layout->tail == old_start);
            if (converged) break;
        }
        if (layout->base + out.produced > RMGUI_FIELD_CAPACITY_MAX + 1u ||
            flow_row(&f, start, &row, &next) != 0)
            return -1;
        rows_push(&out, &row, start);
        start = next;
    }
    if (converged) {
        unsigned new_index = layout->base + out.produced;
        layout->rows = (uint16_t)(old_rows + new_index - (layout->base + m));
        for (; m < layout->count && out.produced <= RMGUI_FIELD_ROWS_CAP; ++m) {
            rmgui_field_row_t row = layout->row[m];
            row.start = (uint16_t)(row.start + delta);
            row.end = (uint16_t)(row.end + delta);
            rows_push(&out, &row, row.start);
        }
        if (out.produced <= RMGUI_FIELD_ROWS_CAP && has_tail)
            out.tail = (uint32_t)(layout->tail + delta);
    } else {
        layout->rows = (uint16_t)(layout->base + out.produced);
    }
    layout->count = (uint16_t)(out.produced < RMGUI_FIELD_ROWS_CAP ? out.produced
                                                                   : RMGUI_FIELD_ROWS_CAP);
    memcpy(layout->row, out.row, layout->count * sizeof out.row[0]);
    layout->tail = (unsigned)layout->base + layout->count < layout->rows ? (uint16_t)out.tail : 0;
    return 0;
}

/* The scrollbar decision is made at full width: re-wrap fully when an edit
 * flips it. Costs at most rows_cap + 1 rows while a bar is shown. */
static int bar_flipped(const rmgui_field_layout_t *layout, const rmgui_field_t *self,
                       int *flipped)
{
    unsigned rows_cap = rows_cap_of(layout), rows = 0;
    field_flow_t f = flow_of(layout, self);

    *flipped = 0;
    if (layout->content.w <= bar_width(&layout->metrics)) return 0;
    if (!layout->has_bar) {
        *flipped = layout->rows > rows_cap;
        return 0;
    }
    f.wrap_w = layout->content.w;
    if (flow_count(&f, rows_cap + 1u, &rows) != 0) return -1;
    *flipped = rows <= rows_cap;
    return 0;
}

/* Keep a layout that was current before `edit` current after it; a layout
 * that cannot be updated is invalidated for the next rmgui_field_layout. An
 * edit that adds or removes a needs_content action moves the text column,
 * which re-wraps the whole text. */
static void layout_after_edit(rmgui_field_layout_t *layout, const rmgui_field_t *self,
                              field_edit_t edit, int was_current)
{
    rmgui_rect_t content = layout->content;
    int status = 1, flipped = 0;

    if (!was_current) return;
    if (self->text_options != NULL || self->mask.codepoint != 0) {
        rmgui_field_metrics_t metrics = layout->metrics;
        rmgui_rect_t box = layout->box;
        if (rmgui_field_layout(self, &metrics, box, layout) != 0) layout->valid = 0;
        return;
    }
    if (self->actions != NULL) {
        if (!actions_valid(self->actions)) {
            layout->valid = 0;
            return;
        }
        place_actions(self->actions, self->length > 0, &layout->metrics, layout->box,
                      layout->action, &content);
        layout->has_actions = 1;
    }
    if (content.x == layout->content.x && content.w == layout->content.w) {
        status = rewrap_edit(layout, self, edit);
        if (status == 0 && bar_flipped(layout, self, &flipped) != 0) status = -1;
    }
    layout->content = content;
    if (status == 1 || (status == 0 && flipped)) status = flow_full(layout, self);
    stamp(layout, self);
    if (status != 0 || sync(layout, self) != 0) layout->valid = 0;
}

/* Caret, selection or view moved without an edit. */
static void layout_after_move(rmgui_field_layout_t *layout, const rmgui_field_t *self)
{
    if (layout_current(layout, self) && sync(layout, self) != 0) layout->valid = 0;
}

/* ---------------------------------------------------------------- measure */

rmgui_size_t rmgui_field_measure(const rmgui_style_resolved_t *rs,
                                 const rmgui_field_metrics_t *metrics,
                                 const rmgui_field_t *self, const rmgui_field_layout_t *layout)
{
    rmgui_size_t size = {0, 0};
    const rmgui_field_actions_t *actions = self != NULL ? self->actions : NULL;
    rmgui_paint_inset_t inset;
    int64_t strips = 0;
    unsigned rows, most, i;

    if (rs == NULL || metrics == NULL || metrics->line_height <= 0 ||
        metrics->line_height > UINT16_MAX || metrics->min_rows <= 0 || metrics->max_rows < 0 ||
        !actions_valid(actions) || (actions != NULL && actions->count > 0 && metrics->font == NULL))
        return size;
    inset = rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, rs);
    rows = metrics->min_rows < RMGUI_FIELD_VISIBLE_MAX ? (unsigned)metrics->min_rows
                                                       : RMGUI_FIELD_VISIBLE_MAX;
    most = metrics->max_rows < RMGUI_FIELD_VISIBLE_MAX ? (unsigned)metrics->max_rows
                                                       : RMGUI_FIELD_VISIBLE_MAX;
    if (most > rows && self != NULL && self->text != NULL && layout != NULL &&
        layout_current(layout, self)) {
        unsigned wrapped = layout->rows;
        if (layout->has_bar && self->text_options != NULL) {
            wrapped = layout->shaped_full_rows;
        } else if (layout->has_bar) {
            field_flow_t f = flow_of(layout, self);
            f.wrap_w = layout->content.w;
            if (flow_count(&f, most, &wrapped) != 0) return size;
        }
        if (wrapped > rows) rows = wrapped < most ? wrapped : most;
    }
    for (i = 0; actions != NULL && i < actions->count; ++i)
        strips += (int64_t)action_width(metrics, &actions->action[i]) + action_gap(metrics);
    size.w = (int)(1 + strips + 2 * inset.x);
    size.h = (int)rows * metrics->line_height + 2 * inset.y;
    return size;
}

/* ------------------------------------------------------------------ paint */

static void paint_outline(rmgui_target_t *fb, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t c)
{
    rmgui__paint_rule_to(fb, r.x, r.y, r.w, 1, clip, c);
    if (r.h > 1) rmgui__paint_rule_to(fb, r.x, r.y + r.h - 1, r.w, 1, clip, c);
    if (r.h > 2) {
        rmgui__paint_rule_to(fb, r.x, r.y + 1, 1, r.h - 2, clip, c);
        if (r.w > 1) rmgui__paint_rule_to(fb, r.x + r.w - 1, r.y + 1, 1, r.h - 2, clip, c);
    }
}

static void paint_face(rmgui_target_t *fb, const rmgui_style_resolved_t *rs, rmgui_rect_t r,
                       rmgui_rect_t clip)
{
    int inset;

    if (rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_TEXT_FIELD, RMGUI_SKIN_PART_FACE,
        rs->states, r, clip, rs->skin_origin_x, rs->skin_origin_y))
        return;

    rmgui__paint_rule_to(fb, r.x, r.y, r.w, r.h, clip, rs->background);
    for (inset = 0; inset < rs->border_width && r.w > 2 * inset && r.h > 2 * inset; ++inset) {
        rmgui_rect_t ring = {r.x + inset, r.y + inset, r.w - 2 * inset, r.h - 2 * inset};
        paint_outline(fb, ring, clip, rs->border);
    }
}

/* Invert RGB of every pixel in `box`; `box` lies inside the framebuffer. */
static void invert(rmgui_target_t *target, rmgui_rect_t box)
{
    rmgui_invert_to(target, box, box);
}

static void paint_row(rmgui_target_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                      const rmgui_field_layout_t *layout,
                      unsigned index, rmgui_rect_t clip)
{
    const rmgui_field_row_t *row = &layout->row[index - layout->base];
    int line_height = layout->metrics.line_height;
    int y = layout->content.y + (int)(index - layout->first) * line_height;
    uint32_t a = layout->caret < layout->anchor ? layout->caret : layout->anchor;
    uint32_t b = layout->caret < layout->anchor ? layout->anchor : layout->caret;
    uint32_t start = row->start, end = row->end;

    if (end > start) {
        uint32_t from = display_byte(layout, start), to = display_byte(layout, end);
        rmgui_font_draw_to(font, fb, clip, layout->content.x, y, layout->text + from,
                          to - from, layout->metrics.font_px, rs->text);
    }
    if ((a > start ? a : start) < (b < end ? b : end)) {
        int x0 = a > start ? layout->sel_x0 : 0;
        int x1 = b < end ? layout->sel_x1 : row->width;
        rmgui_rect_t box = {layout->content.x + x0, y, x1 - x0, line_height};
        invert(fb, rmgui_rect_intersect(box, clip));
    }
}

static uint32_t preedit_byte(const rmgui_field_t *self, const rmgui_field_layout_t *layout,
                             const rmgui_field_row_t *row)
{
    return display_byte(layout, self->caret < row->end ? self->caret : row->end);
}

/* Preedit occupies the insertion column without mutating committed text or
 * its wrap cache. The suffix on this row moves right; clipping bounds the
 * transient IME run until TEXT commits and reflows it. */
static void paint_preedit_row(rmgui_target_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs,
                              const rmgui_field_t *self, const rmgui_field_layout_t *layout,
                              unsigned index, rmgui_rect_t clip)
{
    const rmgui_field_row_t *row = &layout->row[index - layout->base];
    uint32_t at = preedit_byte(self, layout, row);
    uint32_t start = display_byte(layout, row->start), end = display_byte(layout, row->end);
    const char *preedit = display_preedit(self, layout);
    size_t length = display_preedit_length(self, layout);
    size_t selection_start = layout->mask_bytes ? layout->mask_start : self->preedit_start;
    size_t selection_end = layout->mask_bytes ? layout->mask_end : self->preedit_end;
    int px = layout->metrics.font_px;
    int y = layout->content.y + (int)(index - layout->first) * layout->metrics.line_height;
    int x = layout->content.x;
    int width, sel0, sel1;
    rmgui_font_draw_to(font, fb, clip, x, y, layout->text + start, at - start, px, rs->text);
    x += rmgui_font_measure(font, layout->text + start, at - start, px);
    width = rmgui_font_measure(font, preedit, length, px);
    rmgui_font_draw_to(font, fb, clip, x, y, preedit, length, px, rs->text);
    rmgui__paint_rule_to(fb, x, y + layout->metrics.line_height - 1, width, 1, clip, rs->text);
    sel0 = rmgui_font_measure(font, preedit, selection_start, px);
    sel1 = rmgui_font_measure(font, preedit, selection_end, px);
    if (sel1 > sel0) {
        rmgui_rect_t selected = {x + sel0, y, sel1 - sel0, layout->metrics.line_height};
        invert(fb, rmgui_rect_intersect(selected, clip));
    }
    rmgui_font_draw_to(font, fb, clip, x + width, y, layout->text + at, end - at, px, rs->text);
}

static rmgui_text_shaped_t shaped_rows(const rmgui_field_layout_t *layout,
                                       unsigned first, unsigned end)
{
    const rmgui_text_shaped_line_t *lines = layout->shaped.lines;
    size_t start = lines[first].first;
    rmgui_text_shaped_t row = layout->shaped;
    if (row.glyphs != NULL) row.glyphs += start;
    row.glyph_count = lines[end - 1u].first + lines[end - 1u].count - start;
    return row;
}

static void paint_shaped_row(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                            const rmgui_field_t *self, const rmgui_field_layout_t *layout,
                            unsigned index, rmgui_rect_t clip)
{
    const rmgui_text_shaped_line_t *line = &layout->shaped.lines[index];
    rmgui_text_shaped_t row = shaped_rows(layout, index, index + 1u);
    int x = layout->content.x;
    int y = layout->content.y + (int)(index - layout->first) * layout->metrics.line_height;
    int preedit = self->preedit_length != 0 && index == layout->caret_row;
    if (preedit) {
        int at = x + layout->caret_x, width = layout->shaped_aux.width;
        rmgui_rect_t left = rmgui_rect_intersect(clip,
            (rmgui_rect_t){clip.x, clip.y, at > clip.x ? at - clip.x : 0, clip.h});
        rmgui_rect_t right = clip;
        if (right.x < at + width) {
            int delta = at + width - right.x;
            right.x += delta; right.w = right.w > delta ? right.w - delta : 0;
        }
        rmgui_text_shape_draw_to(&row, fb, left, x, y - line->y, rs->text);
        rmgui_text_shape_draw_to(&row, fb, right, x + width, y - line->y, rs->text);
        rmgui_rect_t insertion = rmgui_rect_intersect(clip,
            (rmgui_rect_t){at, y, width, layout->metrics.line_height});
        rmgui_text_shape_draw_to(&layout->shaped_aux, fb, insertion, at, y, rs->text);
        rmgui__paint_rule_to(fb, at, y + layout->metrics.line_height - 1,
            width, 1, clip, rs->text);
    } else rmgui_text_shape_draw_to(&row, fb, clip, x, y - line->y, rs->text);
    for (size_t i = 0; i < layout->selection_rect_count; ++i) {
        rmgui_rect_t selected = layout->selection_rects[i];
        unsigned selected_row = (unsigned)(selected.y / (layout->metrics.font_px + 2));
        if (self->preedit_length != 0) {
            if (!preedit || selected_row != 0) continue;
            selected.x += layout->caret_x;
        } else if (selected_row != index) continue;
        selected.x += x; selected.y = y;
        selected.h = layout->metrics.line_height;
        invert(fb, rmgui_rect_intersect(selected, clip));
    }
}

/* Glyph motion geometry, in Q16 fixed point (Q16 is 1). */
#define Q16 65536
/* Size a landing glyph starts at over its own, in percent. */
#define LAND_GROW_PCT 50
/* Breakpoints of one row: its two ends and two per recorded edit. */
#define ROW_POINTS (2 * RMGUI_FIELD_GLYPHS_CAP + 2)

_Static_assert(RMGUI_FIELD_GLYPHS_WIPE_MS <= RMGUI_FIELD_GLYPHS_DURATION_MS &&
                   RMGUI_FIELD_GLYPHS_LAND_MS <= RMGUI_FIELD_GLYPHS_DURATION_MS &&
                   RMGUI_FIELD_GLYPHS_ERASE_MS <= RMGUI_FIELD_GLYPHS_DURATION_MS &&
                   RMGUI_FIELD_GLYPHS_DURATION_MS <= UINT16_MAX,
               "an insertion is recorded until every mode has settled it; ages fit uint16_t");

/* Ease-out quad of an edit's age over `duration_ms`: 0 at the edit, Q16
 * from the duration on. */
static int32_t glyph_progress(uint16_t age_ms, int duration_ms)
{
    int64_t left;

    if (age_ms >= duration_ms) return Q16;
    left = Q16 - (int64_t)age_ms * Q16 / duration_ms;
    return (int32_t)(Q16 - ((left * left) >> 16));
}

/* Width a deleted span still occupies: its glyphs' width shrinking to 0. */
static int ghost_gap(const rmgui_font_t *font, int font_px, const rmgui_field_glyph_t *glyph)
{
    int64_t width = rmgui_font_measure(font, glyph->ghost, glyph->ghost_length, font_px);
    return (int)((width * (Q16 - glyph_progress(glyph->age_ms, RMGUI_FIELD_GLYPHS_ERASE_MS)) +
                  Q16 / 2) >> 16);
}

/* A ghost belongs to the retained row that holds its byte. */
static int ghost_on_row(const rmgui_field_layout_t *layout, const rmgui_field_glyph_t *glyph,
                        int local)
{
    return glyph->ghost_length > 0 && retained_row_of(layout, glyph->at) == local;
}

static int insertion_on_row(const rmgui_field_row_t *row, const rmgui_field_glyph_t *glyph)
{
    return glyph->length > 0 && glyph->at < row->end && glyph->at + glyph->length > row->start;
}

static int row_animated(const rmgui_field_glyphs_t *g, const rmgui_field_layout_t *layout,
                        int local)
{
    unsigned i;

    for (i = 0; i < g->count; ++i)
        if (ghost_on_row(layout, &g->glyph[i], local) ||
            insertion_on_row(&layout->row[local], &g->glyph[i]))
            return 1;
    return 0;
}

/* Width the row's ghosts occupy left of `byte`; a ghost at `byte` itself
 * counts when `at_too`. A ghost past the row's ink sits at its end. */
static int ghost_shift(const rmgui_field_glyphs_t *g, const rmgui_field_layout_t *layout,
                       const rmgui_font_t *font, int local, uint32_t byte, int at_too)
{
    uint32_t end = layout->row[local].end;
    int shift = 0;
    unsigned i;

    for (i = 0; i < g->count; ++i) {
        const rmgui_field_glyph_t *r = &g->glyph[i];
        uint32_t at = r->at < end ? r->at : end;
        if (ghost_on_row(layout, r, local) && (at < byte || (at_too && at == byte)))
            shift += ghost_gap(font, layout->metrics.font_px, r);
    }
    return shift;
}

/* The colours bytes paint in: runs[0, run_count) in order from byte 0,
 * then `color`; or, when `bytes` is not NULL, bytes[i] for byte i. */
typedef struct {
    const rmgui_label_run_t *runs;
    uint32_t run_count;
    const rmgui_color_t *bytes;
    rmgui_color_t color;
} glyph_ink_t;

/* A forward walk over an ink's runs: bytes before `end` belong to the run
 * at `run` (run_count: past the runs, where end is UINT64_MAX). */
typedef struct {
    const glyph_ink_t *ink;
    uint32_t run;
    uint64_t end;
} ink_walk_t;

static void walk_start(ink_walk_t *w, const glyph_ink_t *ink, uint32_t at)
{
    w->ink = ink;
    w->run = 0;
    w->end = 0;
    if (ink->bytes != NULL) {
        w->end = (uint64_t)at + 1u;
        return;
    }
    while (w->run < ink->run_count && (w->end += ink->runs[w->run].length) <= at) ++w->run;
    if (w->run == ink->run_count) w->end = UINT64_MAX;
}

static void walk_next(ink_walk_t *w)
{
    const glyph_ink_t *ink = w->ink;

    if (ink->bytes != NULL) {
        ++w->end;
        return;
    }
    do ++w->run;
    while (w->run < ink->run_count && ink->runs[w->run].length == 0);
    w->end = w->run < ink->run_count ? w->end + ink->runs[w->run].length : UINT64_MAX;
}

static rmgui_color_t walk_color(const ink_walk_t *w)
{
    const glyph_ink_t *ink = w->ink;

    if (ink->bytes != NULL) return ink->bytes[w->end - 1u];
    return w->run < ink->run_count ? ink->runs[w->run].color : ink->color;
}

static int same_color(rmgui_color_t a, rmgui_color_t b)
{
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

/*
 * Draw text[from, to) with its pen starting at (x, y): each longest span of
 * one colour of `ink` at x plus the width of the bytes before it. With
 * fade_den > 0 every colour's alpha is scaled by fade_num / fade_den
 * (rounded) and a span whose alpha scales to 0 is skipped.
 */
static void draw_inked(rmgui_target_t *fb, rmgui_font_t *font, rmgui_rect_t clip, int x, int y,
                       const char *text, uint32_t from, uint32_t to, int font_px,
                       const glyph_ink_t *ink, int64_t fade_num, int64_t fade_den)
{
    ink_walk_t w;
    uint32_t at = from;

    walk_start(&w, ink, from);
    while (at < to) {
        rmgui_color_t color = walk_color(&w);
        uint32_t end;
        while (w.end < to) {
            ink_walk_t next = w;
            walk_next(&next);
            if (!same_color(walk_color(&next), color)) break;
            w = next;
        }
        end = w.end < to ? (uint32_t)w.end : to;
        if (fade_den > 0) color.a = (uint8_t)((color.a * fade_num + fade_den / 2) / fade_den);
        if (fade_den <= 0 || color.a > 0)
            rmgui_font_draw_to(font, fb, clip,
                            at == from ? x : x + rmgui_font_measure(font, text + from, at - from,
                                                                     font_px),
                            y, text + at, end - at, font_px, color);
        at = end;
        walk_next(&w);
    }
}

/*
 * WIPE's reveal of text[from, to), `width` wide at (x, y): an edge
 * `feather` px wide (half the font size) sweeps from x to x + width +
 * feather. Each column is drawn at the ink's alpha scaled by how far the
 * sweep has passed its centre, over `feather` px: nothing before the edge
 * reaches it, the ink's own alpha once the edge has passed it.
 */
static void paint_wipe(rmgui_target_t *fb, rmgui_font_t *font, const glyph_ink_t *ink,
                       rmgui_rect_t clip, int x, int y, int width, const char *text, uint32_t from,
                       uint32_t to, int font_px, uint16_t age_ms)
{
    int64_t feather = font_px / 2 > 1 ? font_px / 2 : 1;
    int64_t front = (width + feather) * (int64_t)glyph_progress(age_ms, RMGUI_FIELD_GLYPHS_WIPE_MS);
    int64_t lead = front - feather * Q16 - Q16 / 2;
    int solid = lead < 0 ? 0 : (int)(lead / Q16) + 1;
    int column;

    if (solid > width) solid = width;
    if (solid > 0) {
        rmgui_rect_t shown = {x, clip.y, solid, clip.h};
        draw_inked(fb, font, rmgui_rect_intersect(shown, clip), x, y, text, from, to, font_px, ink,
                   0, 0);
    }
    for (column = solid; column < width; ++column) {
        int64_t passed = front - ((int64_t)column * Q16 + Q16 / 2);
        rmgui_rect_t shown = {x + column, clip.y, 1, clip.h};
        if (passed <= 0) break;
        draw_inked(fb, font, rmgui_rect_intersect(shown, clip), x, y, text, from, to, font_px, ink,
                   passed, feather * Q16);
    }
}

/* Inserted bytes text[from, to), `width` wide at (x, y), at the stage of
 * an edit `age_ms` old: WIPE fades them in behind an edge moving right,
 * LAND draws them larger about their own centre. */
static void paint_insertion(rmgui_target_t *fb, rmgui_font_t *font, const glyph_ink_t *ink,
                            rmgui_rect_t clip, int x, int y, int width, const char *text,
                            uint32_t from, uint32_t to, int font_px, uint16_t age_ms,
                            rmgui_field_glyphs_mode_t mode)
{
    if (mode == RMGUI_FIELD_GLYPHS_WIPE) {
        paint_wipe(fb, font, ink, clip, x, y, width, text, from, to, font_px, age_ms);
    } else {
        int32_t progress = glyph_progress(age_ms, RMGUI_FIELD_GLYPHS_LAND_MS);
        int big = font_px + (int)(((int64_t)font_px * LAND_GROW_PCT * (Q16 - progress) / 100 +
                                   Q16 / 2) >> 16);
        int big_w = rmgui_font_measure(font, text + from, to - from, big);
        int lift = (rmgui_font_line_height(big) - rmgui_font_line_height(font_px)) / 2;
        draw_inked(fb, font, clip, x + (width - big_w) / 2, y - lift, text, from, to, big, ink, 0,
                   0);
    }
}

/* Sort the row's breakpoints and drop duplicates; returns how many remain. */
static unsigned sort_points(uint32_t *point, unsigned n)
{
    unsigned i, j, kept = 0;

    for (i = 1; i < n; ++i)
        for (j = i; j > 0 && point[j - 1] > point[j]; --j) {
            uint32_t swap = point[j];
            point[j] = point[j - 1];
            point[j - 1] = swap;
        }
    for (i = 0; i < n; ++i)
        if (kept == 0 || point[kept - 1] != point[i]) point[kept++] = point[i];
    return kept;
}

/* What one animated paint draws: the text, its ink, the recorded edits and
 * (for a label) the colours of each edit's ghost bytes. */
typedef struct {
    rmgui_target_t *fb;
    rmgui_font_t *font;
    rmgui_rect_t clip;
    const char *text;
    uint32_t length;
    int font_px;
    const rmgui_field_glyph_t *glyph;
    const rmgui_color_t (*ghost_color)[RMGUI_FIELD_GLYPHS_GHOST_CAP]; /* NULL: ghosts in ink.color */
    unsigned count;
    glyph_ink_t ink;
    rmgui_field_glyphs_mode_t mode;
} glyph_paint_t;

_Static_assert(RMGUI_FIELD_GLYPHS_CAP <= 32, "a row's ghosts fit one uint32_t mask");

/*
 * The row text[start, end) with its pen at (x, y), holding animating
 * glyphs; bit i of `ghosts` is set when edit i's ghost lies on the row. The
 * row splits at every edit boundary; each ghost opens a gap of its current
 * width at its byte (a ghost past the row's ink at its end) and draws its
 * deleted glyphs inside that gap only, every later glyph moving right by
 * the gaps before it. 0 with *shift the width of all the row's gaps; -1,
 * nothing drawn, when measuring the row failed.
 */
static int paint_glyph_row(const glyph_paint_t *p, uint32_t start, uint32_t end, uint32_t ghosts,
                           int x, int y, int *shift_out)
{
    rmgui_text_prefix_cursor_t cursor;
    uint32_t point[ROW_POINTS];
    int x_of[ROW_POINTS];
    int shift = 0;
    unsigned n = 0, k, i;

    point[n++] = start;
    point[n++] = end;
    for (i = 0; i < p->count; ++i) {
        const rmgui_field_glyph_t *r = &p->glyph[i];
        if ((ghosts >> i) & 1u) {
            point[n++] = r->at < end ? r->at : end;
        } else if (r->length > 0 && r->at < end && r->at + r->length > start) {
            point[n++] = r->at > start ? r->at : start;
            point[n++] = r->at + r->length < end ? r->at + r->length : end;
        }
    }
    n = sort_points(point, n);
    memset(&cursor, 0, sizeof cursor);
    for (k = 0; k < n; ++k)
        if (measure_span(p->font, p->font_px, p->text, p->length, start, point[k], cursor.bytes,
                         &x_of[k]) != 0)
            return -1;
    for (k = 0; k < n; ++k) {
        for (i = 0; i < p->count; ++i) {
            const rmgui_field_glyph_t *r = &p->glyph[i];
            glyph_ink_t ink = {NULL, 0, p->ghost_color != NULL ? p->ghost_color[i] : NULL,
                               p->ink.color};
            int at_x = x + x_of[k] + shift, gap;
            rmgui_rect_t inside;
            if (!((ghosts >> i) & 1u) || (r->at < end ? r->at : end) != point[k]) continue;
            gap = ghost_gap(p->font, p->font_px, r);
            inside = rmgui_rect_intersect((rmgui_rect_t){at_x, p->clip.y, gap, p->clip.h}, p->clip);
            draw_inked(p->fb, p->font, inside, at_x, y, r->ghost, 0, r->ghost_length, p->font_px,
                       &ink, 0, 0);
            shift += gap;
        }
        if (k + 1 == n) break;
        for (i = 0; i < p->count; ++i)
            if (p->glyph[i].length > 0 && p->glyph[i].at <= point[k] &&
                point[k + 1] <= p->glyph[i].at + p->glyph[i].length)
                break;
        if (i < p->count)
            paint_insertion(p->fb, p->font, &p->ink, p->clip, x + x_of[k] + shift, y,
                            x_of[k + 1] - x_of[k], p->text, point[k], point[k + 1], p->font_px,
                            p->glyph[i].age_ms, p->mode);
        else
            draw_inked(p->fb, p->font, p->clip, x + x_of[k] + shift, y, p->text, point[k],
                       point[k + 1], p->font_px, &p->ink, 0, 0);
    }
    *shift_out = shift;
    return 0;
}

/*
 * paint_row for a row holding animating glyphs: paint_glyph_row in the
 * field's text colour, the selection and the caret moving right by the
 * gaps before them.
 */
static void paint_row_glyphs(rmgui_target_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                             const rmgui_field_t *self, const rmgui_field_layout_t *layout,
                             unsigned index, rmgui_rect_t clip, const rmgui_field_glyphs_t *g,
                             rmgui_field_glyphs_mode_t mode)
{
    int local = (int)(index - layout->base);
    const rmgui_field_row_t *row = &layout->row[local];
    glyph_paint_t p = {fb,       font, clip, self->text, self->length, layout->metrics.font_px,
                       g->glyph, NULL, g->count, {NULL, 0, NULL, rs->text}, mode};
    uint32_t start = row->start, end = row->end, ghosts = 0;
    uint32_t a = layout->caret < layout->anchor ? layout->caret : layout->anchor;
    uint32_t b = layout->caret < layout->anchor ? layout->anchor : layout->caret;
    int line_height = layout->metrics.line_height;
    int y = layout->content.y + (int)(index - layout->first) * line_height;
    int shift = 0;
    unsigned i;

    for (i = 0; i < g->count; ++i)
        if (ghost_on_row(layout, &g->glyph[i], local)) ghosts |= (uint32_t)1u << i;
    if (paint_glyph_row(&p, start, end, ghosts, layout->content.x, y, &shift) != 0) {
        paint_row(fb, font, rs, layout, index, clip);
        return;
    }
    if ((a > start ? a : start) < (b < end ? b : end)) {
        int x0 = a > start ? layout->sel_x0 + ghost_shift(g, layout, font, local, a, 1) : 0;
        int x1 = b < end ? layout->sel_x1 + ghost_shift(g, layout, font, local, b, 0)
                         : row->width + shift;
        rmgui_rect_t box = {layout->content.x + x0, y, x1 - x0, line_height};
        invert(fb, rmgui_rect_intersect(box, clip));
    }
}

/* The existing actions: each outlined in the border colour, filled with it
 * while pressed with the pointer over it, its label centred in the text
 * colour. */
static void paint_actions(rmgui_target_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                          const rmgui_field_t *self, const rmgui_field_layout_t *layout,
                          rmgui_rect_t visible)
{
    unsigned i, count = self->actions != NULL ? self->actions->count : 0;

    for (i = 0; i < count && i < RMGUI_FIELD_ACTION_MAX; ++i) {
        rmgui_rect_t r = layout->action[i];
        rmgui_rect_t clip = rmgui_rect_intersect(r, visible);
        const char *label = self->actions->action[i].label;
        size_t length;
        int width;
        rmgui_style_states_t states = rs->states &
            ~(RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED);
        if (self->states & RMGUI_STYLE_STATE_DISABLED)
            states |= RMGUI_STYLE_STATE_DISABLED;
        if (self->capture == CAPTURE_ACTION && self->action == i &&
            (self->states & RMGUI_STYLE_STATE_PRESSED))
            states |= RMGUI_STYLE_STATE_PRESSED;
        if (clip.w <= 0 || clip.h <= 0) continue;
        if (!rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE,
            states, r, clip, rs->skin_origin_x, rs->skin_origin_y)) {
            if (self->capture == CAPTURE_ACTION && self->action == i &&
                (self->states & RMGUI_STYLE_STATE_PRESSED))
                rmgui__paint_rule_to(fb, r.x, r.y, r.w, r.h, clip, rs->border);
            paint_outline(fb, r, clip, rs->border);
        }
        length = strlen(label);
        width = rmgui_font_measure(font, label, length, layout->metrics.font_px);
        rmgui_font_draw_to(font, fb, clip, r.x + (r.w - width) / 2, r.y, label, length,
                        layout->metrics.font_px, rs->text);
    }
}

static int shows_hint(const rmgui_field_t *self)
{
    return self->length == 0 && self->hint != NULL && self->preedit_length == 0;
}

static unsigned visible_end(const rmgui_field_layout_t *layout)
{
    unsigned end = (unsigned)layout->first + layout->visible;
    unsigned retained_end = (unsigned)layout->base + layout->count;
    return end < retained_end ? end : retained_end;
}

/* rmgui_field_paint, animating the rows `glyphs` (when not NULL) touches. */
static void field_paint(rmgui_target_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                        const rmgui_field_layout_t *layout, rmgui_field_caret_t caret,
                        const rmgui_field_glyphs_t *glyphs, rmgui_field_glyphs_mode_t mode)
{
    rmgui_rect_t surface, visible, text_clip;
    unsigned index, end;
    int caret_x;

    if (fb == NULL || rs == NULL ||
        (fb->kind == RMGUI_TARGET_CPU &&
         (fb->destination.cpu == NULL || fb->destination.cpu->pixels == NULL))) return;
    surface.x = surface.y = 0;
    surface.w = fb->width;
    surface.h = fb->height;
    visible = rmgui_rect_intersect(rmgui_rect_intersect(rect, clip), surface);
    if (visible.w <= 0 || visible.h <= 0) return;
    paint_face(fb, rs, rect, visible);
    if (self == NULL || layout == NULL || self->text == NULL || !layout_current(layout, self) ||
        font != layout->metrics.font)
        return;
    if (self->actions != NULL && actions_valid(self->actions))
        paint_actions(fb, font, rs, self, layout, visible);
    text_clip = rmgui_rect_intersect(layout->content, visible);
    if (text_clip.w <= 0 || text_clip.h <= 0) return;
    if (self->text_options != NULL || self->mask.codepoint != 0) glyphs = NULL;
    if (shows_hint(self)) {
        if (self->text_options != NULL) {
            if (layout->shaped_aux.length != 0)
                rmgui_text_shape_draw_to(&layout->shaped_aux, fb, text_clip,
                    layout->content.x, layout->content.y, rs->text_placeholder);
        } else rmgui_font_draw_to(font, fb, text_clip, layout->content.x, layout->content.y,
            self->hint, strlen(self->hint), layout->metrics.font_px, rs->text_placeholder);
    }
    end = visible_end(layout);
    for (index = layout->first; index < end; ++index) {
        if (self->text_options != NULL)
            paint_shaped_row(fb, rs, self, layout, index, text_clip);
        else if (self->preedit_length != 0 && index == layout->caret_row)
            paint_preedit_row(fb, font, rs, self, layout, index, text_clip);
        else if (glyphs != NULL && row_animated(glyphs, layout, (int)(index - layout->base)))
            paint_row_glyphs(fb, font, rs, self, layout, index, text_clip, glyphs, mode);
        else
            paint_row(fb, font, rs, layout, index, text_clip);
    }
    caret_x = layout->caret_x;
    if (self->preedit_length != 0)
        caret_x += preedit_offset(self, layout);
    else if (glyphs != NULL && layout->caret_in_view)
        caret_x += ghost_shift(glyphs, layout, font, (int)(layout->caret_row - layout->base),
                               layout->caret, glyphs->caret_after_ghost);
    if (caret == RMGUI_FIELD_CARET_SHOWN && layout->caret_in_view)
        rmgui__paint_rule_to(fb, layout->content.x + caret_x, layout->content.y + layout->caret_y, 1,
                          layout->metrics.line_height, text_clip, rs->text);
    if (layout->has_bar) {
        rmgui_style_resolved_t bar;
        if (rmgui_style_resolve(layout->metrics.style != NULL ? layout->metrics.style : rmgui_style_builtin(),
            RMGUI_STYLE_CLASS_SCROLLBAR,
            RMGUI_STYLE_STATE_NORMAL, layout->metrics.font_px,
            layout->bar.scale_percent, &bar) == 0) {
            bar.background = rs->background;
            bar.border = rs->border;
            bar.thumb = bar.thumb_hover = bar.thumb_pressed = bar.thumb_disabled = rs->text_disabled;
            bar.skin = rs->skin;
            bar.skin_colors = rs->skin_colors;
            bar.skin_origin_x = rs->skin_origin_x;
            bar.skin_origin_y = rs->skin_origin_y;
            rmgui_scroll_paint_styled_to(fb, &layout->bar, visible, &bar);
        }
    }
}

void rmgui_field_paint_to(rmgui_target_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                       const rmgui_field_layout_t *layout, rmgui_field_caret_t caret)
{
    field_paint(fb, font, rs, rect, clip, self, layout, caret, NULL, RMGUI_FIELD_GLYPHS_WIPE);
}

static int field_ready(const rmgui_ui_t *ui, const rmgui_field_t *self,
                       const rmgui_field_layout_t *layout)
{
    if (self->text == NULL || !layout_current(layout, self) ||
        ui->font == NULL || ui->font != layout->metrics.font)
        return 0;
    if (self->mask.codepoint == 0)
        return 1;
    /* Do not stage a retained run unless it came from the masked display. */
    if (layout->mask_bytes == 0 || layout->text != self->mask.utf8)
        return 0;
    if (self->text_options == NULL)
        return 1;
    if (layout->shaped.text != layout->text)
        return 0;
    if (self->preedit_length != 0)
        return layout->shaped_aux.text == display_preedit(self, layout);
    return !shows_hint(self) || layout->shaped_aux.length == 0 ||
           layout->shaped_aux.text == self->hint;
}

static int prepare_shaped(const rmgui_ui_t *ui, const rmgui_field_t *self,
                           const rmgui_field_layout_t *layout, unsigned end)
{
    if (((shows_hint(self) && layout->shaped_aux.length != 0) ||
         (self->preedit_length != 0 && layout->caret_row >= layout->first &&
          layout->caret_row < end)) &&
        rmgui_text_shape_prepare_to(&layout->shaped_aux, ui->target) != 0)
        return -1;
    if (layout->first >= end)
        return 0;
    rmgui_text_shaped_t visible = shaped_rows(layout, layout->first, end);
    return rmgui_text_shape_prepare_to(&visible, ui->target);
}

static int prepare_row(const rmgui_ui_t *ui, const rmgui_field_t *self,
                        const rmgui_field_layout_t *layout, unsigned index)
{
    const rmgui_field_row_t *row = &layout->row[index - layout->base];
    uint32_t from = display_byte(layout, row->start), to = display_byte(layout, row->end);
    int px = layout->metrics.font_px;
    if (self->preedit_length != 0 && index == layout->caret_row) {
        uint32_t at = preedit_byte(self, layout, row);
        if (rmgui__ui_prepare_text(ui, layout->text + from, at - from, px) != 0 ||
            rmgui__ui_prepare_text(ui, display_preedit(self, layout),
                                   display_preedit_length(self, layout), px) != 0)
            return -1;
        from = at;
    }
    return rmgui__ui_prepare_text(ui, layout->text + from, to - from, px);
}

int rmgui_field_prepare(const rmgui_ui_t *ui, const rmgui_field_t *field,
                         const rmgui_field_layout_t *layout)
{
    if (ui == NULL || ui->target == NULL || field == NULL || layout == NULL)
        return -1;
    int cpu = ui->target->kind == RMGUI_TARGET_CPU;
    if (cpu && field->text_options == NULL)
        return 0;
    if (!field_ready(ui, field, layout) || !actions_valid(field->actions))
        return -1;
    int px = layout->metrics.font_px;
    if (!cpu && field->actions != NULL) {
        for (unsigned i = 0; i < field->actions->count; ++i) {
            if (layout->action[i].w <= 0 || layout->action[i].h <= 0) continue;
            const char *label = field->actions->action[i].label;
            if (rmgui__ui_prepare_text(ui, label, strlen(label), px) != 0)
                return -1;
        }
    }
    if (layout->content.w <= 0 || layout->content.h <= 0)
        return 0;
    if (field->text_options != NULL)
        return prepare_shaped(ui, field, layout, visible_end(layout));
    if (shows_hint(field) && rmgui__ui_prepare_text(ui, field->hint, strlen(field->hint), px) != 0)
        return -1;
    unsigned end = visible_end(layout);
    for (unsigned index = layout->first; index < end; ++index)
        if (prepare_row(ui, field, layout, index) != 0)
            return -1;
    return 0;
}

int rmgui_field_draw(const rmgui_ui_t *ui, const rmgui_field_t *field,
                      const rmgui_field_layout_t *layout, rmgui_rect_t box,
                      rmgui_field_caret_t caret)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL || field == NULL || layout == NULL ||
        (caret != RMGUI_FIELD_CARET_HIDDEN && caret != RMGUI_FIELD_CARET_SHOWN) ||
        !field_ready(ui, field, layout) ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_TEXT_FIELD, field->states, &style) != 0)
        return -1;
    rmgui_field_paint_to(ui->target, ui->font, &style, box, ui->clip, field, layout, caret);
    return 0;
}

void rmgui_field_glyphs_paint_to(rmgui_target_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                              rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                              const rmgui_field_layout_t *layout, rmgui_field_caret_t caret,
                              const rmgui_field_glyphs_t *glyphs, rmgui_field_glyphs_mode_t mode)
{
    if (glyphs == NULL || self == NULL || glyphs->count == 0 || !glyphs_current(glyphs, self) ||
        (mode != RMGUI_FIELD_GLYPHS_WIPE && mode != RMGUI_FIELD_GLYPHS_LAND))
        glyphs = NULL;
    field_paint(fb, font, rs, rect, clip, self, layout, caret, glyphs, mode);
}

void rmgui_field_paint(rmgui_fb_t *fb, rmgui_font_t *font, const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_field_t *self,
                       const rmgui_field_layout_t *layout, rmgui_field_caret_t caret)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_field_paint_to(&target, font, rs, rect, clip, self, layout, caret);
}

void rmgui_field_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                              const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                              rmgui_rect_t clip, const rmgui_field_t *self,
                              const rmgui_field_layout_t *layout, rmgui_field_caret_t caret,
                              const rmgui_field_glyphs_t *glyphs, rmgui_field_glyphs_mode_t mode)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_field_glyphs_paint_to(&target, font, rs, rect, clip, self, layout, caret, glyphs, mode);
}

/* ------------------------------------------------------------------ input */

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && (int64_t)x < (int64_t)r.x + r.w &&
           (int64_t)y < (int64_t)r.y + r.h;
}

static int64_t floor_div(int value, int divisor)
{
    return value >= 0 ? value / divisor : -((-(int64_t)value + divisor - 1) / divisor);
}

/* Byte boundary of `row` nearest to `dx` pixels from the text column's left
 * edge. */
static uint32_t row_byte_at(const field_flow_t *f, const rmgui_field_row_t *row, int dx)
{
    rmgui_text_prefix_cursor_t cursor;
    int previous = 0;
    uint32_t start, end;

    if (dx <= 0) return row->start;
    start = display_byte(f->layout, row->start);
    end = display_byte(f->layout, row->end);
    memset(&cursor, 0, sizeof cursor);
    for (uint32_t at = start; at < end;) {
        uint32_t next = next_boundary(f->text, end, at);
        int width = 0;
        if (measure_span(f->metrics->font, f->metrics->font_px, f->text, f->length,
                         start, next, cursor.bytes, &width) != 0 ||
            dx < previous + (width - previous) / 2)
            return source_byte(f->layout, at);
        previous = width;
        at = next;
    }
    return row->end;
}

/* Byte boundary nearest to the point, on a retained row of the window (one row
 * above or below it lets a drag pull the window along). */
static uint32_t byte_at(const rmgui_field_layout_t *layout, rmgui_field_t *self,
                        int x, int y)
{
    field_flow_t f = flow_of(layout, self);
    int64_t index = (int64_t)layout->first +
                    floor_div(y - layout->content.y, layout->metrics.line_height);
    int64_t last = (int64_t)layout->base + layout->count - 1;

    if (index < layout->base) index = layout->base;
    if (index > last) index = last;
    if (self->text_options != NULL) {
        size_t offset = display_byte(layout, self->caret);
        (void)rmgui_text_hit(&layout->shaped, x - layout->content.x,
            layout->shaped.lines[index].y, &offset, &self->affinity);
        return source_byte(layout, offset);
    }
    return row_byte_at(&f, &layout->row[index - layout->base], x - layout->content.x);
}

/* Row `index` (< rows) of the wrapped text: the retained copy, else flowed
 * forward from the nearest known row start. */
static int row_of(const rmgui_field_layout_t *layout, const field_flow_t *f, unsigned index,
                  rmgui_field_row_t *out)
{
    uint32_t start, next;
    unsigned at;

    if (index >= layout->base && index < (unsigned)layout->base + layout->count) {
        *out = layout->row[index - layout->base];
        return 0;
    }
    known_start(layout, index, &start, &at);
    for (; at < layout->rows; ++at) {
        if (start == NO_ROW || flow_row(f, start, out, &next) != 0) return -1;
        if (at == index) return 0;
        start = next;
    }
    return -1;
}

/* Index of the existing action under (x, y) in a current layout, or -1. */
static int action_at(const rmgui_field_t *self, const rmgui_field_layout_t *layout, int x, int y)
{
    unsigned i;

    if (self->actions == NULL || !actions_valid(self->actions)) return -1;
    for (i = 0; i < self->actions->count; ++i)
        if (layout->action[i].w > 0 && contains(layout->action[i], x, y)) return (int)i;
    return -1;
}

static void set_state(rmgui_field_t *self, unsigned bit, int on, rmgui_input_result_t *result)
{
    uint8_t before = self->states;

    if (on) self->states = (uint8_t)(self->states | bit);
    else self->states = (uint8_t)(self->states & ~bit);
    if (self->states != before) result->repaint = 1;
}

static void end_capture(rmgui_field_t *self, rmgui_field_layout_t *layout,
                        rmgui_input_result_t *result)
{
    if (self->capture == CAPTURE_BAR) {
        rmgui_input_t leave = {0};
        rmgui_input_result_t bar;
        leave.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
        bar = rmgui_scroll_input(&layout->bar, &leave);
        result->repaint |= bar.repaint;
    }
    self->capture = CAPTURE_NONE;
    set_state(self, RMGUI_STYLE_STATE_PRESSED, 0, result);
}

/* Pin the window at `row` (clamped); 1 when the window moved. */
static int scroll_to(rmgui_field_t *self, rmgui_field_layout_t *layout, int64_t row)
{
    int64_t max_first = layout->rows > layout->visible ? layout->rows - layout->visible : 0;

    if (row < 0) row = 0;
    if (row > max_first) row = max_first;
    if (row == layout->first) return 0;
    self->view_row = (uint32_t)row;
    self->view_explicit = 1;
    layout_after_move(layout, self);
    return 1;
}

/* Whole rows one arrow step moved the bar by `delta` pixels: at least one, and
 * exact when several repeats were caught up at once. */
static int arrow_rows(const rmgui_field_layout_t *layout, int delta)
{
    rmgui_style_resolved_t rs;
    int64_t step = 1, magnitude = delta < 0 ? -(int64_t)delta : delta;

    if (rmgui_style_resolve(layout->metrics.style != NULL ? layout->metrics.style : rmgui_style_builtin(),
                            RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_STATE_NORMAL, 14,
                            layout->bar.scale_percent, &rs) == 0 && rs.step_size > 0)
        step = rs.step_size;
    return (int)((magnitude + step - 1) / step);
}

/* Move the window by what the bar did: an arrow moves rows, any other part
 * names the offset it wants. */
static int bar_moved(rmgui_field_t *self, rmgui_field_layout_t *layout, int before, int value)
{
    int line_height = layout->metrics.line_height;
    uint8_t pressed = layout->bar.vertical.pressed;

    if (pressed == RMGUI_SCROLL_PART_DECREMENT || pressed == RMGUI_SCROLL_PART_INCREMENT) {
        int rows = arrow_rows(layout, value - before);
        return scroll_to(self, layout,
                         (int64_t)layout->first + (pressed == RMGUI_SCROLL_PART_DECREMENT ? -rows : rows));
    }
    return scroll_to(self, layout, ((int64_t)value + line_height / 2) / line_height);
}

static void bar_event(rmgui_field_t *self, rmgui_field_layout_t *layout,
                      const rmgui_input_t *in, rmgui_input_result_t *result)
{
    int before = layout->bar.offset_y;
    rmgui_input_result_t bar = rmgui_scroll_input(&layout->bar, in);

    if (bar.kind == RMGUI_INPUT_RESULT_CHANGE && bar_moved(self, layout, before, bar.value))
        result->repaint = 1;
}

int rmgui_field_step(rmgui_field_t *self, rmgui_field_layout_t *layout, uint16_t dt_ms)
{
    int before;

    if (self == NULL || layout == NULL || dt_ms == 0 || !layout_current(layout, self) ||
        !layout->has_bar || self->capture != CAPTURE_BAR)
        return 0;
    before = layout->bar.offset_y;
    if (!rmgui_scroll_step(&layout->bar, dt_ms) || layout->bar.offset_y == before)
        return 0;
    return bar_moved(self, layout, before, layout->bar.offset_y);
}

static void pointer_press(rmgui_field_t *self, rmgui_field_layout_t *layout, rmgui_rect_t rect,
                          const rmgui_input_t *in, rmgui_input_result_t *result)
{
    int x = in->u.pointer.x, y = in->u.pointer.y;
    rmgui_rect_t bar = layout->bar.vertical.track;
    int current = layout_current(layout, self), action;

    if (!contains(rect, x, y)) return;
    result->consumed = 1;
    set_state(self, RMGUI_STYLE_STATE_HOVER, 1, result);
    if (self->states & RMGUI_STYLE_STATE_DISABLED) {
        result->kind = RMGUI_INPUT_RESULT_REFUSED;
        return;
    }
    set_state(self, RMGUI_STYLE_STATE_PRESSED, 1, result);
    result->captured = 1;
    action = current ? action_at(self, layout, x, y) : -1;
    if (action >= 0) {
        self->capture = CAPTURE_ACTION;
        self->action = (uint8_t)action;
        result->repaint = 1;
        return;
    }
    if (current && layout->has_bar &&
        (contains(bar, x, y) || contains(layout->bar.vertical.decrement, x, y) ||
         contains(layout->bar.vertical.increment, x, y))) {
        self->capture = CAPTURE_BAR;
        bar_event(self, layout, in, result);
        return;
    }
    self->capture = CAPTURE_TEXT;
    if (!current) return;
    history_break(self);
    self->preedit_length = 0;
    self->caret = byte_at(layout, self, x, y);
    if (!(in->u.pointer.mods & RMGUI_INPUT_MOD_SHIFT)) self->anchor = self->caret;
    if (self->mask.codepoint != 0 && in->u.pointer.clicks >= 2) {
        if (in->u.pointer.clicks >= 3) {
            self->anchor = 0;
            self->caret = self->length;
        } else {
            uint32_t at = self->caret;
            if (at == self->length) at = prev_boundary(self->text, at);
            self->anchor = at;
            self->caret = next_boundary(self->text, self->length, at);
        }
    } else if (in->u.pointer.clicks >= 3) {
        self->anchor = self->caret;
        while (self->anchor > 0 && self->text[self->anchor - 1] != '\n') --self->anchor;
        while (self->caret < self->length && self->text[self->caret] != '\n') ++self->caret;
    } else if (in->u.pointer.clicks == 2) {
        unsigned c;
        uint32_t before;
        if (self->caret == self->length && self->caret != 0)
            self->caret = prev_boundary(self->text, self->caret);
        c = word_class(self->text, self->length, self->caret);
        self->anchor = self->caret;
        while (c != 4 && self->anchor > 0) {
            before = prev_boundary(self->text, self->anchor);
            if (word_class(self->text, self->length, before) != c) break;
            self->anchor = before;
        }
        if (self->caret < self->length)
            self->caret = next_boundary(self->text, self->length, self->caret);
        while (c != 4 && self->caret < self->length &&
               word_class(self->text, self->length, self->caret) == c)
            self->caret = next_boundary(self->text, self->length, self->caret);
    }
    self->view_explicit = 0;
    self->nav_set = 0;
    layout_after_move(layout, self);
    result->repaint = 1;
}

static void pointer_move(rmgui_field_t *self, rmgui_field_layout_t *layout, rmgui_rect_t rect,
                         const rmgui_input_t *in, rmgui_input_result_t *result)
{
    int x = in->u.pointer.x, y = in->u.pointer.y;
    int inside = contains(rect, x, y);

    set_state(self, RMGUI_STYLE_STATE_HOVER, inside, result);
    if (self->capture == CAPTURE_NONE) return;
    result->consumed = result->captured = 1;
    if (self->capture == CAPTURE_ACTION) {
        set_state(self, RMGUI_STYLE_STATE_PRESSED,
                  layout_current(layout, self) && action_at(self, layout, x, y) == self->action,
                  result);
        return;
    }
    set_state(self, RMGUI_STYLE_STATE_PRESSED, inside, result);
    if (self->capture == CAPTURE_BAR) {
        bar_event(self, layout, in, result);
        return;
    }
    if (!layout_current(layout, self)) return;
    rmgui_text_affinity_t affinity = self->affinity;
    uint32_t caret = byte_at(layout, self, x, y);
    if (caret == self->caret && affinity == self->affinity) return;
    self->caret = caret;
    self->view_explicit = 0;
    self->nav_set = 0;
    layout_after_move(layout, self);
    result->repaint = 1;
}

static void wheel(rmgui_field_t *self, rmgui_field_layout_t *layout, const rmgui_input_t *in,
                  rmgui_rect_t rect, rmgui_input_result_t *result)
{
    if (!contains(rect, in->u.wheel.x, in->u.wheel.y) || !layout_current(layout, self))
        return;
    if (scroll_to(self, layout, (int64_t)layout->first + in->u.wheel.notches_y))
        result->consumed = result->repaint = 1;
}

/* Caret key: codepoint or edge motion; SHIFT keeps the anchor. */
static void move_caret(rmgui_field_t *self, const rmgui_field_layout_t *layout,
                       rmgui_input_key_t key, unsigned mods)
{
    uint32_t low = self->caret < self->anchor ? self->caret : self->anchor;
    uint32_t high = self->caret < self->anchor ? self->anchor : self->caret;
    int extend = (mods & RMGUI_INPUT_MOD_SHIFT) != 0;
    uint32_t caret = self->caret;
    history_break(self);
    self->preedit_length = 0;

    if (self->text_options != NULL &&
        (key == RMGUI_INPUT_KEY_LEFT || key == RMGUI_INPUT_KEY_RIGHT) &&
        !(mods & (RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_ALT))) {
        if (!layout_current(layout, self)) return;
        if (!extend && low != high) {
            caret = key == RMGUI_INPUT_KEY_LEFT ? low : high;
            self->affinity = caret == low ? RMGUI_TEXT_AFFINITY_AFTER : RMGUI_TEXT_AFFINITY_BEFORE;
            if (self->text_options->caret_policy != RMGUI_TEXT_CARET_LOGICAL) {
                int lx, ly, hx, hy;
                if (rmgui_text_caret(&layout->shaped, display_byte(layout, low),
                    RMGUI_TEXT_AFFINITY_AFTER, &lx, &ly) != 0 ||
                    rmgui_text_caret(&layout->shaped, display_byte(layout, high),
                    RMGUI_TEXT_AFFINITY_BEFORE, &hx, &hy) != 0) return;
                int low_left = ly < hy || (ly == hy && lx <= hx);
                int choose_low = key == RMGUI_INPUT_KEY_LEFT ? low_left : !low_left;
                caret = choose_low ? low : high;
                self->affinity = choose_low ? RMGUI_TEXT_AFFINITY_AFTER : RMGUI_TEXT_AFFINITY_BEFORE;
            }
        } else {
            size_t offset;
            if (rmgui_text_move(&layout->shaped, display_byte(layout, caret), self->affinity,
                key == RMGUI_INPUT_KEY_LEFT ? -1 : 1, self->text_options->caret_policy,
                &offset, &self->affinity) != 0) return;
            caret = source_byte(layout, offset);
        }
        self->caret = caret;
        if (!extend) self->anchor = caret;
        self->view_explicit = self->nav_set = 0;
        return;
    }
    if (self->text_options != NULL) self->affinity = RMGUI_TEXT_AFFINITY_AFTER;
    if (key == RMGUI_INPUT_KEY_HOME) {
        if ((mods & RMGUI_INPUT_MOD_ALT) && self->mask.codepoint == 0)
            while (caret > 0 && self->text[caret - 1] != '\n') --caret;
        else caret = 0;
    } else if (key == RMGUI_INPUT_KEY_END) {
        if ((mods & RMGUI_INPUT_MOD_ALT) && self->mask.codepoint == 0)
            while (caret < self->length && self->text[caret] != '\n') ++caret;
        else caret = self->length;
    } else if (!extend && low != high) caret = key == RMGUI_INPUT_KEY_LEFT ? low : high;
    else if (mods & (RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_ALT))
        caret = word_edge(self, caret, key == RMGUI_INPUT_KEY_RIGHT);
    else if (key == RMGUI_INPUT_KEY_LEFT) caret = prev_boundary(self->text, caret);
    else caret = next_boundary(self->text, self->length, caret);
    self->caret = caret;
    if (!extend) self->anchor = caret;
    self->view_explicit = 0;
    self->nav_set = 0;
}

/* UP/DOWN of a multiline field over a current layout: the caret moves to the
 * boundary nearest the kept column on the row above or below, to the text
 * start from the first row and its end from the last; SHIFT keeps the
 * anchor. The column is taken from the caret when no vertical move kept one.
 * -1, field unchanged, when a row cannot be measured. */
static int move_row(rmgui_field_t *self, const rmgui_field_layout_t *layout, int down,
                    unsigned mods)
{
    field_flow_t f = flow_of(layout, self);
    rmgui_field_row_t row;
    unsigned index;
    uint32_t caret;

    if (self->text_options != NULL) {
        int x, y;
        size_t offset;
        if (rmgui_text_caret(&layout->shaped, display_byte(layout, self->caret),
                             self->affinity, &x, &y) != 0)
            return -1;
        index = (unsigned)(y / (layout->metrics.font_px + 2));
        if (!self->nav_set) { self->nav_x = x; self->nav_set = 1; }
        if (!down && index == 0) {
            offset = 0; self->affinity = RMGUI_TEXT_AFFINITY_AFTER;
        } else if (down && index + 1u >= layout->rows) {
            offset = layout->shaped.length; self->affinity = RMGUI_TEXT_AFFINITY_BEFORE;
        } else if (rmgui_text_hit(&layout->shaped, self->nav_x,
            layout->shaped.lines[down ? index + 1u : index - 1u].y,
            &offset, &self->affinity) != 0) return -1;
        self->caret = source_byte(layout, offset);
        if (!(mods & RMGUI_INPUT_MOD_SHIFT)) self->anchor = self->caret;
        self->view_explicit = 0;
        return 0;
    }
    if (locate(layout, &f, self->caret, &index) != 0 || row_of(layout, &f, index, &row) != 0)
        return -1;
    if (!self->nav_set) {
        rmgui_text_prefix_cursor_t cursor;
        int x = 0;
        memset(&cursor, 0, sizeof cursor);
        if (span_width(&f, row.start, self->caret < row.end ? self->caret : row.end,
                       cursor.bytes, &x) != 0)
            return -1;
        self->nav_x = x;
        self->nav_set = 1;
    }
    if (!down && index == 0) {
        caret = 0;
    } else if (down && index + 1u >= layout->rows) {
        caret = self->length;
    } else {
        if (row_of(layout, &f, down ? index + 1u : index - 1u, &row) != 0) return -1;
        caret = row_byte_at(&f, &row, self->nav_x);
    }
    self->caret = caret;
    if (!(mods & RMGUI_INPUT_MOD_SHIFT)) self->anchor = caret;
    self->view_explicit = 0;
    return 0;
}

static void edited(rmgui_field_layout_t *layout, const rmgui_field_t *self, field_edit_t edit,
                   int was_current, rmgui_input_result_t *result)
{
    layout_after_edit(layout, self, edit, was_current);
    result->kind = RMGUI_INPUT_RESULT_CHANGE;
    result->value = 0;
    result->repaint = 1;
}

static void key(rmgui_field_t *self, rmgui_field_layout_t *layout, const rmgui_input_t *in,
                rmgui_input_result_t *result, rmgui_field_glyphs_t *glyphs)
{
    rmgui_input_key_t k = in->u.key.key;
    int current = layout_current(layout, self);
    field_edit_t edit;

    result->consumed = 1;
    switch (k) {
    case RMGUI_INPUT_KEY_CHAR: {
        rmgui_field_command_t command;
        uint32_t cp = in->u.key.codepoint;
        uint8_t revision = self->revision;
        if (!(in->u.key.mods & (RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_META))) {
            result->consumed = 0;
            return;
        }
        if (cp >= 'A' && cp <= 'Z') cp += 'a' - 'A';
        switch (cp) {
        case 'a': command = RMGUI_FIELD_COMMAND_SELECT_ALL; break;
        case 'c': command = RMGUI_FIELD_COMMAND_COPY; break;
        case 'x': command = RMGUI_FIELD_COMMAND_CUT; break;
        case 'v': command = RMGUI_FIELD_COMMAND_PASTE; break;
        case 'y': command = RMGUI_FIELD_COMMAND_REDO; break;
        case 'z': command = in->u.key.mods & RMGUI_INPUT_MOD_SHIFT ?
                          RMGUI_FIELD_COMMAND_REDO : RMGUI_FIELD_COMMAND_UNDO; break;
        default: result->consumed = 0; return;
        }
        if (field_command(self, command, glyphs) != 0) {
            if (self->mask.codepoint != 0 &&
                (command == RMGUI_FIELD_COMMAND_COPY || command == RMGUI_FIELD_COMMAND_CUT))
                result->kind = RMGUI_INPUT_RESULT_REFUSED;
            return;
        }
        if (revision != self->revision) {
            rmgui_field_metrics_t metrics = layout->metrics;
            rmgui_rect_t box = layout->box;
            if (rmgui_field_layout(self, &metrics, box, layout) != 0) layout->valid = 0;
            result->kind = RMGUI_INPUT_RESULT_CHANGE;
        } else layout_after_move(layout, self);
        result->repaint = 1;
        return;
    }
    case RMGUI_INPUT_KEY_LEFT:
    case RMGUI_INPUT_KEY_RIGHT:
    case RMGUI_INPUT_KEY_HOME:
    case RMGUI_INPUT_KEY_END:
        move_caret(self, layout, k, in->u.key.mods);
        layout_after_move(layout, self);
        result->repaint = 1;
        return;
    case RMGUI_INPUT_KEY_SPACE:
        if (field_insert(self, " ", 1, &edit, glyphs))
            edited(layout, self, edit, current, result);
        return;
    case RMGUI_INPUT_KEY_BACKSPACE:
    case RMGUI_INPUT_KEY_DELETE:
        if ((in->u.key.mods & (RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_ALT)) &&
            self->anchor == self->caret) {
            uint32_t edge = word_edge(self, self->caret, k == RMGUI_INPUT_KEY_DELETE);
            uint32_t a = edge < self->caret ? edge : self->caret;
            uint32_t b = edge < self->caret ? self->caret : edge;
            history_break(self);
            if (a != b) {
                edit = field_replace(self, a, b - a, NULL, 0, glyphs);
                edited(layout, self, edit, current, result);
            }
            history_break(self);
            return;
        }
        if (field_erase(self, k == RMGUI_INPUT_KEY_BACKSPACE, &edit, glyphs))
            edited(layout, self, edit, current, result);
        return;
    case RMGUI_INPUT_KEY_UP:
    case RMGUI_INPUT_KEY_DOWN:
        history_break(self);
        self->preedit_length = 0;
        if (!self->multiline) {
            result->consumed = 0;
            return;
        }
        if (current && move_row(self, layout, k == RMGUI_INPUT_KEY_DOWN, in->u.key.mods) == 0) {
            layout_after_move(layout, self);
            result->repaint = 1;
        }
        return;
    case RMGUI_INPUT_KEY_ENTER:
        if (!self->multiline) {
            result->kind = RMGUI_INPUT_RESULT_SUBMIT;
            return;
        }
        if (field_insert(self, "\n", 1, &edit, glyphs))
            edited(layout, self, edit, current, result);
        return;
    case RMGUI_INPUT_KEY_ESCAPE:
        history_break(self);
        if (self->preedit_length != 0) {
            self->preedit_length = 0;
            result->repaint = 1;
        }
        if (self->anchor != self->caret) {
            self->anchor = self->caret;
            layout_after_move(layout, self);
            result->repaint = 1;
        }
        result->kind = RMGUI_INPUT_RESULT_CANCEL;
        return;
    default:
        result->consumed = 0;
        return;
    }
}

/* rmgui_field_input, recording each byte edit in `glyphs` when not NULL. */
static rmgui_input_result_t field_input(rmgui_field_t *self, rmgui_field_layout_t *layout,
                                        rmgui_rect_t rect, const rmgui_input_t *in,
                                        rmgui_field_glyphs_t *glyphs)
{
    rmgui_input_result_t result = {0};
    int disabled;
    field_edit_t edit;

    if (self == NULL || layout == NULL || in == NULL || self->text == NULL) return result;
    disabled = (self->states & RMGUI_STYLE_STATE_DISABLED) != 0;
    if (disabled && self->capture != CAPTURE_NONE) end_capture(self, layout, &result);
    switch (in->kind) {
    case RMGUI_INPUT_KIND_FOCUS_IN:
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        result.consumed = 1;
        history_break(self);
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT && self->preedit_length != 0) {
            self->preedit_length = 0;
            result.repaint = 1;
        }
        set_state(self, RMGUI_STYLE_STATE_FOCUSED, in->kind == RMGUI_INPUT_KIND_FOCUS_IN,
                  &result);
        if (in->kind == RMGUI_INPUT_KIND_FOCUS_OUT) end_capture(self, layout, &result);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        set_state(self, RMGUI_STYLE_STATE_HOVER, 0, &result);
        end_capture(self, layout, &result);
        break;
    case RMGUI_INPUT_KIND_POINTER_MOVE:
        pointer_move(self, layout, rect, in, &result);
        break;
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        pointer_press(self, layout, rect, in, &result);
        break;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (self->capture == CAPTURE_NONE) break;
        result.consumed = 1;
        if (self->capture == CAPTURE_BAR) bar_event(self, layout, in, &result);
        if (self->capture == CAPTURE_ACTION && layout_current(layout, self) &&
            action_at(self, layout, in->u.pointer.x, in->u.pointer.y) == self->action) {
            result.kind = RMGUI_INPUT_RESULT_ACTION;
            result.value = self->action;
        }
        end_capture(self, layout, &result);
        break;
    case RMGUI_INPUT_KIND_WHEEL:
        wheel(self, layout, in, rect, &result);
        break;
    case RMGUI_INPUT_KIND_KEY:
        if (!disabled) key(self, layout, in, &result, glyphs);
        break;
    case RMGUI_INPUT_KIND_COMPOSITION: {
        size_t n = in->u.composition.length;
        size_t cursor = in->u.composition.cursor;
        size_t a = in->u.composition.selection_start, b = in->u.composition.selection_end;
        const char *text = in->u.composition.utf8;
        if (disabled || n > self->preedit_capacity || cursor > n || a > b || b > n ||
            (n != 0 && (text == NULL || self->preedit == NULL)) ||
            (n != 0 && utf8_prefix(text, n, n) != n) ||
            (cursor < n && is_continuation((unsigned char)text[cursor])) ||
            (a < n && is_continuation((unsigned char)text[a])) ||
            (b < n && is_continuation((unsigned char)text[b]))) break;
        if (n != 0 && (self->text_options != NULL || self->mask.codepoint != 0) &&
            !layout_current(layout, self)) break;
        if (self->text_options != NULL && n != 0 &&
            (self->auxiliary_text_options == NULL ||
             self->auxiliary_text_options->storage == self->text_options->storage)) break;
        if (self->mask.codepoint != 0 && n != 0 && mask_preedit(layout, text, n, cursor, a, b) != 0)
            break;
        if (self->text_options != NULL && n != 0) {
            rmgui_text_shaped_t shaped;
            const char *display = layout->mask_bytes ? display_preedit(self, layout) : text;
            size_t length = layout->mask_bytes ? layout->mask_preedit_length : n;
            if (rmgui_text_shape(layout->metrics.font, display, length, layout->metrics.font_px, 0,
                self->auxiliary_text_options, &shaped) != 0) {
                layout->valid = 0;
                break;
            }
            shaped.text = display_preedit(self, layout);
            layout->shaped_aux = shaped;
            layout->auxiliary_text_options = self->auxiliary_text_options;
        }
        if (n != 0) memmove(self->preedit, text, n);
        self->preedit_length = n;
        self->preedit_cursor = cursor;
        self->preedit_start = a; self->preedit_end = b;
        history_break(self);
        if (self->text_options != NULL && sync(layout, self) != 0) layout->valid = 0;
        result.consumed = result.repaint = 1;
        break;
    }
    case RMGUI_INPUT_KIND_TEXT: {
        int current = layout_current(layout, self);
        int committing = self->preedit_length != 0;
        if (disabled) break;
        result.consumed = 1;
        if (self->preedit_length != 0) {
            self->preedit_length = 0;
            history_break(self);
            result.repaint = 1;
        }
        if (field_insert(self, in->u.text.utf8, in->u.text.length, &edit, glyphs))
            edited(layout, self, edit, current, &result);
        if (committing) history_break(self);
        break;
    }
    default:
        break;
    }
    if (self->text_options != NULL && layout_current(layout, self) &&
        self->preedit_length == 0 && layout->shaped_aux.text == display_preedit(self, layout) &&
        layout->shaped_aux.length != 0 && sync(layout, self) != 0)
        layout->valid = 0;
    result.captured = self->capture != CAPTURE_NONE;
    if ((in->kind == RMGUI_INPUT_KIND_POINTER_MOVE ||
         in->kind == RMGUI_INPUT_KIND_POINTER_PRESS ||
         in->kind == RMGUI_INPUT_KIND_POINTER_RELEASE) && !disabled &&
        layout_current(layout, self) &&
        contains((rmgui_rect_t){layout->content.x, layout->content.y,
                 layout->wrap_w, layout->content.h}, in->u.pointer.x, in->u.pointer.y))
        result.cursor = RMGUI_CURSOR_TEXT;
    if (self->host != NULL) {
        if (result.cursor != RMGUI_CURSOR_NONE && self->host->request_cursor != NULL)
            self->host->request_cursor(self->host->context, result.cursor);
        if (layout_current(layout, self) && layout->caret_in_view &&
            self->host->text_input_rect != NULL) {
            rmgui_rect_t caret_rect = {layout->content.x + layout->caret_x,
                layout->content.y + layout->caret_y, 1, layout->metrics.line_height};
            if (self->preedit_length != 0)
                caret_rect.x += preedit_offset(self, layout);
            self->host->text_input_rect(self->host->context, caret_rect);
        }
    }
    return result;
}

rmgui_input_result_t rmgui_field_input(rmgui_field_t *self, rmgui_field_layout_t *layout,
                                       rmgui_rect_t rect, const rmgui_input_t *in)
{
    return field_input(self, layout, rect, in, NULL);
}

rmgui_input_result_t rmgui_field_glyphs_input(rmgui_field_glyphs_t *glyphs, rmgui_field_t *self,
                                              rmgui_field_layout_t *layout, rmgui_rect_t rect,
                                              const rmgui_input_t *in)
{
    rmgui_input_result_t result = {0};

    if (glyphs == NULL || self == NULL || layout == NULL || in == NULL || self->text == NULL)
        return result;
    if (self->mask.codepoint != 0) {
        if (glyphs->text != NULL) memset(glyphs, 0, sizeof *glyphs);
        return field_input(self, layout, rect, in, NULL);
    }
    if (!glyphs_current(glyphs, self)) {
        glyphs->count = 0;
        glyphs_stamp(glyphs, self);
    }
    result = field_input(self, layout, rect, in, glyphs);
    glyphs_stamp(glyphs, self);
    return result;
}

int rmgui_field_glyphs_step(rmgui_field_glyphs_t *glyphs, uint32_t dt_ms)
{
    glyph_store_t s;

    if (glyphs == NULL) return 0;
    s = field_store(glyphs);
    return glyphs_age(&s, dt_ms);
}

int rmgui_field_glyphs_is_moving(const rmgui_field_glyphs_t *glyphs)
{
    return glyphs != NULL && glyphs->count > 0;
}

/* ------------------------------------------------------ animated label */

static int label_valid(const rmgui_label_text_t *label)
{
    return label != NULL && (label->text != NULL || label->length == 0) &&
           (label->runs != NULL || label->run_count == 0);
}

static glyph_store_t label_store(rmgui_label_glyphs_t *g)
{
    glyph_store_t s = {g->glyph, g->ghost_color, &g->count};
    return s;
}

/* 1 when byte `at` of the label continues a UTF-8 sequence. */
static int continues_at(const rmgui_label_text_t *label, uint32_t at)
{
    return at < label->length && is_continuation((unsigned char)label->text[at]);
}

int rmgui_label_glyphs_note(rmgui_label_glyphs_t *glyphs, const rmgui_label_text_t *before,
                            const rmgui_label_text_t *after)
{
    rmgui_color_t gone_color[RMGUI_FIELD_GLYPHS_GHOST_CAP];
    glyph_ink_t ink;
    ink_walk_t w;
    glyph_store_t s;
    uint32_t shared, prefix = 0, suffix = 0, removed, inserted, i;

    if (glyphs == NULL || !label_valid(before) || !label_valid(after)) return -1;
    if (glyphs->length != before->length) glyphs->count = 0;
    glyphs->length = after->length;
    shared = before->length < after->length ? before->length : after->length;
    while (prefix < shared && before->text[prefix] == after->text[prefix]) ++prefix;
    while (prefix > 0 && (continues_at(before, prefix) || continues_at(after, prefix))) --prefix;
    while (suffix < shared - prefix &&
           before->text[before->length - 1u - suffix] == after->text[after->length - 1u - suffix])
        ++suffix;
    while (suffix > 0 && (continues_at(before, before->length - suffix) ||
                          continues_at(after, after->length - suffix)))
        --suffix;
    removed = before->length - prefix - suffix;
    inserted = after->length - prefix - suffix;
    if (removed == 0 && inserted == 0) return 0;
    ink.runs = before->runs;
    ink.run_count = before->run_count;
    ink.bytes = NULL;
    ink.color = before->color;
    walk_start(&w, &ink, prefix);
    for (i = 0; i < removed && i < RMGUI_FIELD_GLYPHS_GHOST_CAP; ++i) {
        while (w.end <= prefix + i) walk_next(&w);
        gone_color[i] = walk_color(&w);
    }
    s = label_store(glyphs);
    (void)glyphs_note(&s, prefix, removed, before->text + prefix, gone_color, inserted);
    return 0;
}

int rmgui_label_glyphs_step(rmgui_label_glyphs_t *glyphs, uint32_t dt_ms)
{
    glyph_store_t s;

    if (glyphs == NULL) return 0;
    s = label_store(glyphs);
    return glyphs_age(&s, dt_ms);
}

int rmgui_label_glyphs_is_moving(const rmgui_label_glyphs_t *glyphs)
{
    return glyphs != NULL && glyphs->count > 0;
}

/* Bits of the ghosts of `p` on this row; the last row includes its end. */
static uint32_t label_row_ghosts(const glyph_paint_t *p, size_t start,
                                size_t next, int more)
{
    uint32_t ghosts = 0;
    unsigned i;

    for (i = 0; i < p->count; ++i)
        if (p->glyph[i].ghost_length > 0 && p->glyph[i].at >= start &&
            (!more || p->glyph[i].at < next))
            ghosts |= (uint32_t)1u << i;
    return ghosts;
}

static int label_row_inserts(const glyph_paint_t *p, size_t start, size_t end)
{
    unsigned i;

    for (i = 0; i < p->count; ++i)
        if (p->glyph[i].length > 0 && p->glyph[i].at < end &&
            (uint64_t)p->glyph[i].at + p->glyph[i].length > start)
            return 1;
    return 0;
}

void rmgui_label_glyphs_paint_to(rmgui_target_t *fb, rmgui_font_t *font, rmgui_rect_t rect,
                              rmgui_rect_t clip, int font_px, int wrap_w,
                              const rmgui_label_text_t *label, const rmgui_label_glyphs_t *glyphs,
                              rmgui_field_glyphs_mode_t mode)
{
    glyph_paint_t p;
    rmgui_text_line_t row;
    rmgui_rect_t visible;
    size_t start = 0, next;
    int64_t y, bottom;
    int more = 1;
    int line_height, shift;

    if (fb == NULL || font == NULL || font_px < 1 || !label_valid(label)) return;
    visible = rmgui_rect_intersect(rect, clip);
    line_height = rmgui_font_line_height(font_px);
    if (visible.w <= 0 || visible.h <= 0) return;
    memset(&p, 0, sizeof p);
    p.fb = fb;
    p.font = font;
    p.clip = visible;
    p.text = label->text;
    p.length = label->length;
    p.font_px = font_px;
    p.ink.runs = label->runs;
    p.ink.run_count = label->run_count;
    p.ink.color = label->color;
    p.mode = mode;
    if (glyphs != NULL && glyphs->length == label->length &&
        (mode == RMGUI_FIELD_GLYPHS_WIPE || mode == RMGUI_FIELD_GLYPHS_LAND)) {
        p.glyph = glyphs->glyph;
        p.ghost_color = glyphs->ghost_color;
        p.count = glyphs->count;
    }
    bottom = (int64_t)visible.y + visible.h;
    for (y = rect.y; more && y < bottom; y += line_height, start = next) {
        uint32_t ghosts;
        if (rmgui_text_flow_line_prefix(label->text ? label->text : "",
                label->length, start, font_px, wrap_w,
                rmgui_font_measure_layout, rmgui_font_measure_prefix,
                font, NULL, 0, &row) != 0)
            return;
        next = row.next;
        more = next > start && (next < label->length ||
            (label->length > 0 && label->text[label->length - 1u] == '\n'));
        if (y + line_height <= visible.y) continue;
        ghosts = label_row_ghosts(&p, start, next, more);
        if ((ghosts != 0 || label_row_inserts(&p, start, row.end)) &&
            paint_glyph_row(&p, (uint32_t)start, (uint32_t)row.end, ghosts,
                            rect.x, (int)y, &shift) == 0)
            continue;
        if (row.end > start)
            draw_inked(fb, font, visible, rect.x, (int)y, label->text,
                       (uint32_t)start, (uint32_t)row.end, font_px,
                       &p.ink, 0, 0);
    }
}

void rmgui_label_glyphs_paint(rmgui_fb_t *fb, rmgui_font_t *font, rmgui_rect_t rect,
                              rmgui_rect_t clip, int font_px, int wrap_w,
                              const rmgui_label_text_t *label, const rmgui_label_glyphs_t *glyphs,
                              rmgui_field_glyphs_mode_t mode)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_label_glyphs_paint_to(&target, font, rect, clip, font_px, wrap_w, label, glyphs, mode);
}
