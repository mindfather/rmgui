#ifndef RMGUI_FALLBACK_H
#define RMGUI_FALLBACK_H

#include "font.h"
#include <stddef.h>
#include <stdint.h>

typedef const rmgui_font_t *(*rmgui_fallback_resolver_fn)(void *user,
    const uint32_t *codepoints, size_t count, int font_px);

typedef struct {
    const rmgui_font_t *const *fonts;
    size_t font_count;
    rmgui_fallback_resolver_fn resolver;
    void *user;
    const rmgui_font_t *preferred_font;
    int sticky;
} rmgui_fallback_request_t;

typedef struct {
    size_t start;
    size_t count;
    const rmgui_font_t *font;
} rmgui_fallback_run_t;

int rmgui_fallback_resolve(const rmgui_fallback_request_t *request,
    const uint32_t *codepoints, size_t codepoint_count,
    const size_t *cluster_starts, size_t cluster_count, int font_px,
    const rmgui_font_t **out_fonts, size_t font_capacity,
    rmgui_fallback_run_t *runs, size_t run_capacity, size_t *out_run_count);

#endif /* RMGUI_FALLBACK_H */
