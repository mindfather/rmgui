#ifndef RMGUI_BIDI_H
#define RMGUI_BIDI_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    RMGUI_BIDI_AUTO = 0,
    RMGUI_BIDI_LTR,
    RMGUI_BIDI_RTL
} rmgui_bidi_paragraph_t;

typedef struct {
    size_t next, match, link, pair;
    uint8_t original, type, level, line_level;
} rmgui_bidi_work_t;

int rmgui_bidi_resolve(const uint32_t *codepoints, size_t count,
                       rmgui_bidi_paragraph_t paragraph,
                       rmgui_bidi_work_t *work, size_t work_capacity,
                       uint8_t *levels, size_t level_capacity,
                       uint8_t *out_paragraph_level);

int rmgui_bidi_reorder(rmgui_bidi_work_t *work, const uint8_t *levels,
                       size_t count, uint8_t paragraph_level,
                       size_t *visual_indices, size_t visual_capacity);

uint32_t rmgui_bidi_mirror(uint32_t codepoint);

#endif /* RMGUI_BIDI_H */
