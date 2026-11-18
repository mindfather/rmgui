/*
 * motion_store.c — the keyed slots of motion_store.h: linear scans over a
 * caller-owned array, eviction order by the sweep count of each slot's
 * claim or last paint mark.
 */
#include "motion_store.h"

#include <limits.h>
#include <string.h>

/* The live slot at `index`, or NULL. */
static rmgui_motion_slot_t *live_slot(const rmgui_motion_store_t *s, int index)
{
    if (s == NULL || index < 0 || index >= s->capacity || s->slots[index].id == 0)
        return NULL;
    return &s->slots[index];
}

static void slot_free(rmgui_motion_slot_t *slot)
{
    memset(slot, 0, sizeof *slot);
}

void rmgui_motion_store_init(rmgui_motion_store_t *s, rmgui_motion_slot_t *slots,
                             size_t capacity)
{
    int i;
    if (s == NULL)
        return;
    s->slots = slots;
    s->capacity = slots == NULL ? 0 : capacity > INT_MAX ? INT_MAX : (int)capacity;
    s->generation = 0;
    s->sweeps = 0;
    for (i = 0; i < s->capacity; ++i)
        slot_free(&s->slots[i]);
}

int rmgui_motion_store_find(const rmgui_motion_store_t *s, uint64_t id)
{
    int i;
    if (s == NULL || id == 0)
        return -1;
    for (i = 0; i < s->capacity; ++i) {
        if (s->slots[i].id == id)
            return i;
    }
    return -1;
}

/* The slot a claim takes: the lowest free one, else the resting one
 * painted longest ago (lowest index among equals), else -1. */
static int claimable(const rmgui_motion_store_t *s)
{
    int oldest = -1;
    uint32_t oldest_age = 0;
    int i;
    for (i = 0; i < s->capacity; ++i) {
        const rmgui_motion_slot_t *slot = &s->slots[i];
        uint32_t age;
        if (slot->id == 0)
            return i;
        if (!rmgui_element_motion_is_at_rest(&slot->motion))
            continue;
        age = s->sweeps - slot->painted_at;
        if (oldest < 0 || age > oldest_age) {
            oldest = i;
            oldest_age = age;
        }
    }
    return oldest;
}

int rmgui_motion_store_claim(rmgui_motion_store_t *s, uint64_t id, unsigned style_key,
                             const rmgui_style_motion_resolved_t *style)
{
    rmgui_motion_slot_t *slot;
    int index = rmgui_motion_store_find(s, id);
    if (index >= 0)
        return index;
    if (s == NULL || id == 0 || style == NULL || (index = claimable(s)) < 0)
        return -1;
    slot = &s->slots[index];
    slot_free(slot);
    rmgui_element_motion_init(&slot->motion, style);
    slot->id = id;
    slot->style_key = style_key;
    slot->painted_at = s->sweeps;
    return index;
}

void rmgui_motion_store_release(rmgui_motion_store_t *s, int index)
{
    rmgui_motion_slot_t *slot = live_slot(s, index);
    if (slot == NULL)
        return;
    if (!rmgui_element_motion_is_at_rest(&slot->motion))
        ++s->generation;
    slot_free(slot);
}

uint64_t rmgui_motion_store_id(const rmgui_motion_store_t *s, int index)
{
    const rmgui_motion_slot_t *slot = live_slot(s, index);
    return slot != NULL ? slot->id : 0;
}

unsigned rmgui_motion_store_style_key(const rmgui_motion_store_t *s, int index)
{
    const rmgui_motion_slot_t *slot = live_slot(s, index);
    return slot != NULL ? slot->style_key : 0u;
}

const rmgui_element_motion_t *rmgui_motion_store_motion(const rmgui_motion_store_t *s,
                                                        int index)
{
    const rmgui_motion_slot_t *slot = live_slot(s, index);
    return slot != NULL ? &slot->motion : NULL;
}

int rmgui_motion_store_set_levels(rmgui_motion_store_t *s, int index, unsigned levels)
{
    rmgui_motion_slot_t *slot = live_slot(s, index);
    if (slot == NULL || !rmgui_element_motion_set_levels(&slot->motion, levels))
        return 0;
    ++s->generation;
    return 1;
}

int rmgui_motion_store_refuse(rmgui_motion_store_t *s, int index,
                              const rmgui_style_motion_resolved_t *style, uint32_t seed)
{
    rmgui_motion_slot_t *slot = live_slot(s, index);
    if (slot == NULL || !rmgui_element_motion_refuse(&slot->motion, style, seed))
        return 0;
    ++s->generation;
    return 1;
}

int rmgui_motion_store_step(rmgui_motion_store_t *s, const rmgui_style_motion_resolved_t *styles,
                            size_t style_count, uint16_t dt_ms)
{
    int changed = 0;
    int i;
    if (s == NULL || styles == NULL)
        return 0;
    for (i = 0; i < s->capacity; ++i) {
        rmgui_motion_slot_t *slot = &s->slots[i];
        if (slot->id != 0 && slot->style_key < style_count)
            changed |= rmgui_element_motion_step(&slot->motion, &styles[slot->style_key], dt_ms);
    }
    if (changed)
        ++s->generation;
    return changed;
}

void rmgui_motion_store_mark_painted(rmgui_motion_store_t *s, int index)
{
    rmgui_motion_slot_t *slot = live_slot(s, index);
    if (slot == NULL)
        return;
    slot->painted = 1;
    slot->painted_at = s->sweeps;
}

int rmgui_motion_store_sweep(rmgui_motion_store_t *s)
{
    int freed = 0;
    int i;
    if (s == NULL)
        return 0;
    for (i = 0; i < s->capacity; ++i) {
        rmgui_motion_slot_t *slot = &s->slots[i];
        if (slot->id != 0 && !slot->painted && rmgui_element_motion_is_at_rest(&slot->motion)) {
            slot_free(slot);
            ++freed;
        }
        slot->painted = 0;
    }
    ++s->sweeps;
    return freed;
}

int rmgui_motion_store_is_moving(const rmgui_motion_store_t *s)
{
    int i;
    if (s == NULL)
        return 0;
    for (i = 0; i < s->capacity; ++i) {
        if (s->slots[i].id != 0 && rmgui_element_motion_is_moving(&s->slots[i].motion))
            return 1;
    }
    return 0;
}

uint32_t rmgui_motion_store_generation(const rmgui_motion_store_t *s)
{
    return s != NULL ? s->generation : 0u;
}
