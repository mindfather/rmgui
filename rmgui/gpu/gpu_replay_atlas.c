#include "gpu_replay_internal.h"

#include <string.h>

static uint64_t coverage_hash(const unsigned char *bytes, size_t count)
{
    uint64_t hash = UINT64_C(1469598103934665603);
    for (size_t i = 0; i < count; ++i)
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

static size_t oldest_unpinned(const rmgui_replay_t *g)
{
    size_t oldest = g->desc.glyphs;
    for (size_t i = 0; i < g->desc.glyphs; ++i) {
        const replay_glyph_t *entry = &g->glyphs[i];
        if (entry->occupied && !entry->pinned &&
            (oldest == g->desc.glyphs || entry->age < g->glyphs[oldest].age))
            oldest = i;
    }
    return oldest;
}

static int rectangle_free(const rmgui_replay_t *g, int x, int y, int w, int h)
{
    for (size_t i = 0; i < g->desc.glyphs; ++i) {
        const replay_glyph_t *entry = &g->glyphs[i];
        if (entry->occupied && x < entry->x + entry->width + 1 &&
            x + w > entry->x - 1 && y < entry->y + entry->height + 1 &&
            y + h > entry->y - 1)
            return 0;
    }
    return 1;
}

static int find_rectangle(const rmgui_replay_t *g, int w, int h, int *x, int *y)
{
    /* A bottom-left placement touches an atlas edge or an occupied padded edge. */
    for (size_t row = 0; row <= g->desc.glyphs; ++row) {
        if (row != 0 && !g->glyphs[row - 1].occupied) continue;
        int top = row == 0 ? 0 : g->glyphs[row - 1].y + g->glyphs[row - 1].height + 1;
        if (top > g->desc.atlas_height - h) continue;
        for (size_t col = 0; col <= g->desc.glyphs; ++col) {
            if (col != 0 && !g->glyphs[col - 1].occupied) continue;
            int left = col == 0 ? 0 : g->glyphs[col - 1].x + g->glyphs[col - 1].width + 1;
            if (left > g->desc.atlas_width - w) continue;
            if (rectangle_free(g, left, top, w, h)) {
                *x = left;
                *y = top;
                return 1;
            }
        }
    }
    return 0;
}

/* Plans validated, tightly packed glyph coverage in working metadata and staging.
 * Returns atlas/size/storage failure without touching resident state or the GPU. */
rmgui_replay_result_t rmgui__replay_atlas_glyph(rmgui_replay_t *g,
    const rmgui_draw_stream_t *s, const rmgui_draw_resource_t *r, unsigned *out)
{
    if ((int64_t)r->width + 2 > g->desc.atlas_width ||
        (int64_t)r->height + 2 > g->desc.atlas_height)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_ATLAS,RMGUI_REPLAY_GLYPH_TOO_LARGE);
    uint64_t hash = coverage_hash(s->payload + r->offset, r->bytes);
    size_t slot = g->desc.glyphs;
    for (size_t i = 0; i < g->desc.glyphs; ++i) {
        replay_glyph_t *entry = &g->glyphs[i];
        if (entry->occupied && entry->identity == r->identity &&
            entry->glyph == r->glyph && entry->size == r->pixel_size &&
            entry->width == r->width && entry->height == r->height && entry->hash == hash) {
            entry->pinned = 1;
            entry->age = g->atlas_age + 1;
            *out = 0x80000000u | (unsigned)i;
            return RMGUI_REPLAY_OK;
        }
        if (!entry->occupied && slot == g->desc.glyphs) slot = i;
    }
    if (slot == g->desc.glyphs) slot = oldest_unpinned(g);
    if (slot == g->desc.glyphs)
        return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_ATLAS,RMGUI_REPLAY_STORAGE_EXHAUSTED);
    g->glyphs[slot].occupied = 0;
    int width = r->width + 2, height = r->height + 2;
    for (size_t attempt = 0; attempt < g->desc.glyphs; ++attempt) {
        int x, y;
        if (find_rectangle(g, width, height, &x, &y)) {
            rmgui_replay_result_t status = rmgui__replay_stage(g, 1, x, y, width, height, 1, NULL);
            if (status != RMGUI_REPLAY_OK) return status;
            const replay_upload_t *upload = &g->uploads[g->upload_count - 1];
            for (int row = 0; row < r->height; ++row)
                memcpy(g->upload + upload->offset + (size_t)(row + 1) * upload->pitch + 1,
                    s->payload + r->offset + (size_t)row * (size_t)r->width, (size_t)r->width);
            g->glyphs[slot] = (replay_glyph_t){
                .identity = r->identity, .hash = hash, .age = g->atlas_age + 1,
                .glyph = r->glyph, .size = r->pixel_size,
                .width = r->width, .height = r->height,
                .occupied = 2, .pinned = 1, .x = x + 1, .y = y + 1
            };
            g->glyph_upload_bytes += r->bytes;
            *out = 0x80000000u | (unsigned)slot;
            return RMGUI_REPLAY_OK;
        }
        size_t victim = oldest_unpinned(g);
        if (victim == g->desc.glyphs)
            return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_ATLAS,RMGUI_REPLAY_ATLAS_FULL);
        g->glyphs[victim].occupied = 0;
    }
    return rmgui__replay_capacity(g,RMGUI_REPLAY_CAPACITY_ATLAS,RMGUI_REPLAY_ATLAS_FULL);
}
