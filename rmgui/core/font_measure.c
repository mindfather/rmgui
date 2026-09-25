/* uifont_measure.c — uifont family measurement (#782).
 *
 * Responsibility: every text-width entry point (measure, measure_n, scaled
 * measure, fit/tail/hit offsets, the retained layout callback with its
 * production word-wrap policy and the incremental prefix provider) plus the
 * bounded four-way measure cache they share. Cache bounds and keying are
 * unchanged: 128 entries, text/size/operation/width keyed with the font
 * epoch. All state lives in the shared family state (uifont.c) accessed
 * through uifont_internal.h. */
#include "font_internal.h"

#include <limits.h>
#include <string.h>

static uint64_t font_measure_hash(const unsigned char *text, size_t length,
                                    int pixel_size, int operation,
                                    int available_w)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < length; ++i) {
        rmgui__font_raster_work(1);
        hash ^= text[i];
        hash *= UINT64_C(1099511628211);
    }
    hash ^= (uint32_t)pixel_size;
    hash *= UINT64_C(1099511628211);
    hash ^= (uint32_t)operation;
    hash *= UINT64_C(1099511628211);
    hash ^= (uint32_t)available_w;
    hash *= UINT64_C(1099511628211);
    return hash;
}

static int font_measure_cached(const char *text, size_t length,
                                 int pixel_size, int operation,
                                 int available_w, size_t *primary,
                                 int *secondary)
{
    if (length > RMGUI_FONT_MEASURE_TEXT_CAP)
        return 0;
    const unsigned char *bytes = (const unsigned char *)text;
    uint64_t hash = font_measure_hash(bytes, length, pixel_size, operation,
                                        available_w);
    size_t set = (size_t)(hash %
        (RMGUI_FONT_MEASURE_CAP / RMGUI_FONT_MEASURE_WAYS));
    size_t base = set * RMGUI_FONT_MEASURE_WAYS;
    for (size_t way = 0; way < RMGUI_FONT_MEASURE_WAYS; ++way) {
        rmgui_font_measure_entry_t *entry = &g_font.measurements[base + way];
        rmgui__font_raster_work(16);
        if (!entry->valid || entry->hash != hash ||
            entry->font_epoch != g_font.font_epoch ||
            entry->length != length || entry->font_px != pixel_size ||
            entry->operation != operation ||
            entry->available_w != available_w)
            continue;
        rmgui__font_raster_work(length);
        if (length != 0 && memcmp(entry->text, bytes, length) != 0)
            continue;
        *primary = entry->primary;
        if (secondary)
            *secondary = entry->secondary;
        return 1;
    }
    return 0;
}

static void font_measure_store(const char *text, size_t length,
                                 int pixel_size, int operation,
                                 int available_w, size_t primary,
                                 int secondary)
{
    if (length > RMGUI_FONT_MEASURE_TEXT_CAP)
        return;
    const unsigned char *bytes = (const unsigned char *)text;
    uint64_t hash = font_measure_hash(bytes, length, pixel_size, operation,
                                        available_w);
    size_t set = (size_t)(hash %
        (RMGUI_FONT_MEASURE_CAP / RMGUI_FONT_MEASURE_WAYS));
    size_t way = g_font.measurement_next[set]++ % RMGUI_FONT_MEASURE_WAYS;
    rmgui_font_measure_entry_t *entry =
        &g_font.measurements[set * RMGUI_FONT_MEASURE_WAYS + way];
    entry->valid = 0;
    entry->hash = hash;
    entry->font_epoch = g_font.font_epoch;
    entry->length = length;
    entry->font_px = pixel_size;
    entry->operation = (unsigned char)operation;
    entry->available_w = available_w;
    entry->primary = primary;
    entry->secondary = secondary;
    if (length != 0)
        memcpy(entry->text, bytes, length);
    entry->valid = 1;
}

typedef struct {
    const char *text;
    size_t length;
    size_t start;
    size_t offset;
    uint64_t before_prior;
    unsigned int prior;
    int font_px;
    unsigned int active;
} font_prefix_state_t;

_Static_assert(sizeof(font_prefix_state_t) <= RMGUI_FONT_PREFIX_CURSOR_BYTES,
               "RMGUI_FONT_PREFIX_CURSOR_BYTES is too small");

int rmgui_font_measure_prefix(void *userdata, const char *text, size_t length,
                          size_t start, size_t end, int font_px, void *storage,
                          int *out_w, int *out_h)
{
    font_prefix_state_t *cursor = storage;
    (void)userdata;
    if (!text || !storage || !out_w || !out_h || start > end ||
        end > length || !rmgui__font_valid_size(font_px) || !rmgui_font_is_ready())
        return -1;
    if (!cursor->active) {
        memset(cursor, 0, sizeof(*cursor));
        cursor->text = text;
        cursor->length = length;
        cursor->start = start;
        cursor->offset = start;
        cursor->font_px = font_px;
        cursor->active = 1;
    } else if (cursor->text != text || cursor->length != length ||
               cursor->start != start || cursor->font_px != font_px ||
               end < cursor->offset) {
        return -1;
    }
    const unsigned char *bytes = (const unsigned char *)text;
    if (cursor->offset == cursor->start && cursor->offset < end) {
        rmgui_font_decoded_t first =
            rmgui__font_decode(bytes + cursor->offset, end - cursor->offset);
        cursor->prior = first.codepoint;
        cursor->offset += first.span;
    }
    while (cursor->offset < end) {
        rmgui_font_decoded_t next =
            rmgui__font_decode(bytes + cursor->offset, end - cursor->offset);
        int advance = rmgui__font_pair_advance(cursor->prior, next.codepoint, 1,
                                           font_px);
        if (cursor->before_prior > UINT64_MAX - (uint64_t)advance)
            return -1;
        cursor->before_prior += (uint64_t)advance;
        cursor->prior = next.codepoint;
        cursor->offset += next.span;
    }
    if (cursor->offset != end)
        return -1;
    uint64_t width = cursor->before_prior;
    if (end > start) {
        int terminal = rmgui__font_pair_advance(cursor->prior, 0, 0, font_px);
        if (width > UINT64_MAX - (uint64_t)terminal)
            return -1;
        width += (uint64_t)terminal;
    }
    *out_w = width > (uint64_t)INT_MAX ? INT_MAX : (int)width;
    *out_h = rmgui_font_line_height(font_px);
    return 0;
}


int rmgui_font_measure_n(const char *text, size_t len, int pixel_size)
{
    size_t cached = 0;
    if (text == NULL || len == 0 || !rmgui__font_valid_size(pixel_size) ||
        !rmgui_font_is_ready())
        return 0;
    if (font_measure_cached(text, len, pixel_size, RMGUI_FONT_OP_WIDTH, 0,
                              &cached, NULL))
        return (int)cached;
    const unsigned char *bytes = (const unsigned char *)text;
    int width = 0;
    size_t offset = 0;
    while (offset < len) {
        rmgui_font_decoded_t current = rmgui__font_decode(bytes + offset, len - offset);
        int advance = rmgui__font_advance_at(bytes + offset, len - offset,
                                        current, pixel_size);
        if (width > INT_MAX - advance) {
            width = INT_MAX;
            break;
        }
        width += advance;
        offset += current.span;
    }
    font_measure_store(text, len, pixel_size, RMGUI_FONT_OP_WIDTH, 0,
                         (size_t)width, 0);
    return width;
}

int rmgui_font_measure(const char *text, int pixel_size)
{
    return text == NULL ? 0 : rmgui_font_measure_n(text, strlen(text), pixel_size);
}
int rmgui_font_measure_scaled(const char *text, int pixel_size, double scale)
{
    int scaled_size = rmgui__font_scaled_px(pixel_size, scale);

    return scaled_size > 0 ? rmgui_font_measure(text, scaled_size) : 0;
}

size_t rmgui_font_fit(const char *text, size_t len, int pixel_size, int max_width)
{
    size_t cached = 0;
    if (text == NULL || len == 0 || max_width < 0 ||
        !rmgui__font_valid_size(pixel_size) || !rmgui_font_is_ready())
        return 0;
    if (font_measure_cached(text, len, pixel_size, RMGUI_FONT_OP_FIT,
                              max_width, &cached, NULL))
        return cached;
    const unsigned char *bytes = (const unsigned char *)text;
    int width = 0;
    size_t offset = 0;
    while (offset < len) {
        rmgui_font_decoded_t current = rmgui__font_decode(bytes + offset, len - offset);
        int advance = rmgui__font_advance_at(bytes + offset, len - offset,
                                        current, pixel_size);
        if (advance > max_width - width)
            break;
        width += advance;
        offset += current.span;
    }
    font_measure_store(text, len, pixel_size, RMGUI_FONT_OP_FIT, max_width,
                         offset, 0);
    return offset;
}

size_t rmgui_font_tail(const char *text, size_t len, int pixel_size, int max_width)
{
    if (text == NULL || len == 0 || max_width < 0 ||
        !rmgui__font_valid_size(pixel_size) || !rmgui_font_is_ready())
        return len;
    const unsigned char *bytes = (const unsigned char *)text;
    uint64_t width = 0;
    size_t start = 0;
    size_t offset = 0;
    while (offset < len) {
        rmgui_font_decoded_t current = rmgui__font_decode(bytes + offset, len - offset);
        int advance = rmgui__font_advance_at(bytes + offset, len - offset,
                                        current, pixel_size);
        while (start < offset &&
               width + (uint64_t)advance > (uint64_t)max_width) {
            rmgui_font_decoded_t first = rmgui__font_decode(bytes + start, len - start);
            int first_advance = rmgui__font_advance_at(bytes + start, len - start,
                                                  first, pixel_size);
            width -= (uint64_t)first_advance;
            start += first.span;
        }
        if (width + (uint64_t)advance > (uint64_t)max_width) {
            start = offset + current.span;
            width = 0;
        } else {
            width += (uint64_t)advance;
        }
        offset += current.span;
    }
    return start;
}

size_t rmgui_font_hit(const char *text, size_t len, int pixel_size, int x)
{
    if (text == NULL || len == 0 || x <= 0 ||
        !rmgui__font_valid_size(pixel_size) || !rmgui_font_is_ready())
        return 0;
    const unsigned char *bytes = (const unsigned char *)text;
    int width = 0;
    size_t offset = 0;
    while (offset < len) {
        rmgui_font_decoded_t current = rmgui__font_decode(bytes + offset, len - offset);
        int advance = rmgui__font_advance_at(bytes + offset, len - offset,
                                        current, pixel_size);
        if (x <= width ||
            (long long)x - width < ((long long)advance + 1) / 2)
            return offset;
        if (width > INT_MAX - advance)
            return len;
        width += advance;
        offset += current.span;
    }
    return len;
}

int rmgui_font_measure_layout(void *userdata, const char *text,
                          int font_px, int max_w,
                          int *out_w, int *out_h)
{
    const char *cursor;
    int line_h;
    int widest = 0;
    int lines = 0;
    size_t length;
    size_t cached_width = 0;
    int cached_height = 0;
    int cache_width;
    (void)userdata;
    if (text == NULL || out_w == NULL || out_h == NULL || font_px <= 0 ||
        !rmgui_font_is_ready())
        return -1;
    line_h = rmgui_font_line_height(font_px);
    if (line_h < 1)
        return -1;
    length = strlen(text);
    cache_width = max_w > 0 ? max_w : 0;
    if (font_measure_cached(text, length, font_px, RMGUI_FONT_OP_LAYOUT,
                              cache_width, &cached_width, &cached_height)) {
        *out_w = (int)cached_width;
        *out_h = cached_height;
        return 0;
    }
    if (max_w <= 0) {
        *out_w = rmgui_font_measure_n(text, length, font_px);
        *out_h = line_h;
        font_measure_store(text, length, font_px, RMGUI_FONT_OP_LAYOUT,
                             cache_width, (size_t)*out_w, *out_h);
        return 0;
    }
    cursor = text;
    do {
        const char *newline = strchr(cursor, '\n');
        size_t available = newline != NULL
            ? (size_t)(newline - cursor) : strlen(cursor);
        if (available == 0) {
            ++lines;
        } else {
            while (available != 0) {
                size_t take = rmgui_font_fit(cursor, available, font_px, max_w);
                size_t break_at;
                int measured;
                if (take == 0)
                    take = 1;
                if (take < available) {
                    break_at = take;
                    while (break_at > 0 && cursor[break_at - 1] != ' ')
                        --break_at;
                    if (break_at > 1)
                        take = break_at - 1;
                }
                measured = rmgui_font_measure_n(cursor, take, font_px);
                if (measured > max_w)
                    measured = max_w;
                if (measured > widest)
                    widest = measured;
                cursor += take;
                available -= take;
                while (available != 0 && *cursor == ' ') {
                    ++cursor;
                    --available;
                }
                ++lines;
            }
        }
        if (newline == NULL)
            break;
        cursor = newline + 1;
    } while (1);
    if (lines == 0)
        lines = 1;
    *out_w = widest;
    *out_h = lines * line_h;
    font_measure_store(text, length, font_px, RMGUI_FONT_OP_LAYOUT,
                         cache_width, (size_t)*out_w, *out_h);
    return 0;
}
