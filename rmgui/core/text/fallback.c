/* fallback.c — ordered complete-cluster coverage, with atomic preflight. */
#include "fallback_internal.h"

int rmgui__fallback_covers(const rmgui_font_t *font, const uint32_t *codepoints,
                          size_t count, int font_px)
{
    if (!font) return 0;
    for (size_t i = 0; i < count; ++i)
        if (!rmgui_font_covers(font, codepoints[i], font_px)) return 0;
    return 1;
}

const rmgui_font_t *rmgui__fallback_choose(const rmgui_fallback_request_t *request,
    const rmgui_font_t *previous, const uint32_t *codepoints,
    size_t count, int font_px)
{
    if (request->sticky &&
        rmgui__fallback_covers(previous, codepoints, count, font_px)) return previous;
    for (size_t i = 0; i < request->font_count; ++i) {
        const rmgui_font_t *font = request->fonts[i];
        if (request->sticky && font == previous) continue;
        if (rmgui__fallback_covers(font, codepoints, count, font_px)) return font;
    }
    if (request->resolver) {
        const rmgui_font_t *font = request->resolver(request->user,
            codepoints, count, font_px);
        if (rmgui__fallback_covers(font, codepoints, count, font_px)) return font;
    }
    return NULL;
}

int rmgui_fallback_resolve(const rmgui_fallback_request_t *request,
    const uint32_t *codepoints, size_t codepoint_count,
    const size_t *cluster_starts, size_t cluster_count, int font_px,
    const rmgui_font_t **out_fonts, size_t font_capacity,
    rmgui_fallback_run_t *runs, size_t run_capacity, size_t *out_run_count)
{
    if (!request || !out_run_count || font_px < 1 ||
        (request->font_count && !request->fonts)) return -1;
    for (size_t i = 0; i < request->font_count; ++i)
        if (!request->fonts[i]) return -1;
    if (!codepoint_count) {
        if (cluster_count) return -1;
        *out_run_count = 0;
        return 0;
    }
    if (!codepoints || !cluster_starts || !out_fonts || !runs ||
        !cluster_count || cluster_count > codepoint_count ||
        font_capacity < codepoint_count || !run_capacity ||
        cluster_starts[0] != 0 ||
        cluster_starts[cluster_count] != codepoint_count) return -1;
    for (size_t i = 0; i < cluster_count; ++i)
        if (cluster_starts[i] >= cluster_starts[i + 1] ||
            cluster_starts[i + 1] > codepoint_count) return -1;
    for (size_t i = 0; i < codepoint_count; ++i)
        if (codepoints[i] > 0x10ffffu ||
            (codepoints[i] >= 0xd800u && codepoints[i] <= 0xdfffu)) return -1;

    size_t needed = 0;
    const rmgui_font_t *previous = request->preferred_font;
    for (size_t i = 0; i < cluster_count; ++i) {
        size_t start = cluster_starts[i];
        const rmgui_font_t *font = rmgui__fallback_choose(request, previous,
            codepoints + start, cluster_starts[i + 1] - start, font_px);
        if (!font) return -1;
        if (!i || font != previous) {
            if (needed == run_capacity) return -1;
            ++needed;
        }
        previous = font;
    }

    /* Purity is a caller contract: after preflight this pass cannot refuse. */
    previous = request->preferred_font;
    size_t written = 0;
    for (size_t i = 0; i < cluster_count; ++i) {
        size_t start = cluster_starts[i];
        size_t count = cluster_starts[i + 1] - start;
        const rmgui_font_t *font = rmgui__fallback_choose(request, previous,
            codepoints + start, count, font_px);
        if (!i || font != previous) {
            runs[written].start = start;
            runs[written].count = count;
            runs[written].font = font;
            ++written;
        } else {
            runs[written - 1].count += count;
        }
        for (size_t j = start; j < cluster_starts[i + 1]; ++j)
            out_fonts[j] = font;
        previous = font;
    }
    *out_run_count = needed;
    return 0;
}
