#ifndef RMGUI_FALLBACK_INTERNAL_H
#define RMGUI_FALLBACK_INTERNAL_H
#include "fallback.h"

int rmgui__fallback_covers(const rmgui_font_t *, const uint32_t *, size_t, int);
const rmgui_font_t *rmgui__fallback_choose(const rmgui_fallback_request_t *,
    const rmgui_font_t *previous, const uint32_t *, size_t, int);

#endif
