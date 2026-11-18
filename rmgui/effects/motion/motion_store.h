#ifndef RMGUI_MOTION_STORE_H
#define RMGUI_MOTION_STORE_H

#include <stddef.h>
#include <stdint.h>

#include "element_motion.h"
#include "style.h"

typedef struct {
    rmgui_element_motion_t motion;
    uint64_t id;
    uint32_t painted_at;
    unsigned style_key;
    uint8_t painted;
} rmgui_motion_slot_t;

typedef struct {
    rmgui_motion_slot_t *slots;
    int capacity;
    uint32_t generation;
    uint32_t sweeps;
} rmgui_motion_store_t;

void rmgui_motion_store_init(rmgui_motion_store_t *s, rmgui_motion_slot_t *slots,
                             size_t capacity);

int rmgui_motion_store_find(const rmgui_motion_store_t *s, uint64_t id);

int rmgui_motion_store_claim(rmgui_motion_store_t *s, uint64_t id, unsigned style_key,
                             const rmgui_style_motion_resolved_t *style);

void rmgui_motion_store_release(rmgui_motion_store_t *s, int index);

uint64_t rmgui_motion_store_id(const rmgui_motion_store_t *s, int index);

unsigned rmgui_motion_store_style_key(const rmgui_motion_store_t *s, int index);

const rmgui_element_motion_t *rmgui_motion_store_motion(const rmgui_motion_store_t *s,
                                                        int index);

int rmgui_motion_store_set_levels(rmgui_motion_store_t *s, int index, unsigned levels);

int rmgui_motion_store_refuse(rmgui_motion_store_t *s, int index,
                              const rmgui_style_motion_resolved_t *style, uint32_t seed);

int rmgui_motion_store_step(rmgui_motion_store_t *s, const rmgui_style_motion_resolved_t *styles,
                            size_t style_count, uint16_t dt_ms);

void rmgui_motion_store_mark_painted(rmgui_motion_store_t *s, int index);

int rmgui_motion_store_sweep(rmgui_motion_store_t *s);

int rmgui_motion_store_is_moving(const rmgui_motion_store_t *s);

uint32_t rmgui_motion_store_generation(const rmgui_motion_store_t *s);

#endif /* RMGUI_MOTION_STORE_H */
