/* font_draw.c — the glyph cache and the painters.
 *
 * The cache holds at most GLYPHS_MAX rasterized (glyph, size) pairs. Glyphs
 * live in up to PAGES_MAX lazily allocated PAGE_W x PAGE_H atlas pages, or,
 * when a glyph cannot fit its size's atlas cell, in a standalone bitmap under
 * a STANDALONE_MAX_BYTES budget. Each page is a vertical stack of bands; a
 * band holds glyphs of one size in fixed cells as wide as the widest glyph
 * of that size and is freed, and merged with free neighbours, when its last
 * glyph leaves. Evicting a glyph therefore frees exactly its cell, and
 * evicting every glyph restores every page whole, so a glyph whose cell fits
 * a page is always placed once a page exists. Recency is a stamp per glyph
 * and per band; eviction takes the least recently used glyph of the size
 * being placed or the least recently used band of another size, whichever
 * is older. */
#include "font_internal.h"
#include "font_cache_internal.h"
#include "draw_math.h"
#include "target_font.h"
#include "target_composite.h"

#include <limits.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

/* Record-target glyph seams of draw_target.c: whether a resource index is a
 * glyph, lookup verifying a resource index hint first, and capture after a
 * failed lookup. */
int rmgui__target_glyph_at(const rmgui_target_t *, uint64_t, int, int, uint32_t);
uint32_t rmgui__target_find_glyph_hint(const rmgui_target_t *, uint64_t, int, int, uint32_t);
uint32_t rmgui__target_glyph_capture(rmgui_target_t *, uint64_t, int, int,
    const unsigned char *, int, int, int, int, int);

_Static_assert(sizeof(font_state_t) <= RMGUI_FONT_BYTES,
               "font state must fit RMGUI_FONT_BYTES");
_Static_assert(_Alignof(font_state_t) <= _Alignof(rmgui_font_t),
               "rmgui_font_t storage must align the font state");

/* ---- recency ---- */

static uint32_t cache_tick(glyph_cache_t *cache)
{
    if (++cache->clock != 0)
        return cache->clock;
    for (int i = 0; i < GLYPHS_MAX; ++i)
        cache->glyphs[i].stamp = 0;
    for (int i = 0; i < BANDS_MAX; ++i)
        cache->bands[i].stamp = 0;
    return cache->clock = 1;
}

static void glyph_touch(glyph_cache_t *cache, cached_glyph_t *glyph)
{
    glyph->stamp = cache_tick(cache);
    if (glyph->band != NO_BAND)
        cache->bands[glyph->band].stamp = glyph->stamp;
}

/* ---- index: open addressing, linear probing, backward-shift delete ---- */

static size_t index_home(uint16_t glyph, int32_t size)
{
    uint32_t hash = (uint32_t)size * 0x9e3779b1u ^ (uint32_t)glyph * 0x85ebca77u;
    hash ^= hash >> 15;
    hash *= 0x2c1b3c6du;
    hash ^= hash >> 12;
    return hash & (INDEX_CAP - 1u);
}

static int index_find(glyph_cache_t *cache, uint16_t glyph, int32_t size)
{
    size_t at = index_home(glyph, size);
    for (int probe = 0; probe < INDEX_CAP; ++probe) {
        unsigned stored = cache->index[at];
        if (stored == 0)
            return -1;
        const cached_glyph_t *candidate = &cache->glyphs[stored - 1u];
        if (candidate->glyph == glyph && candidate->size == size)
            return (int)stored - 1;
        at = (at + 1u) & (INDEX_CAP - 1u);
    }
    return -1;
}

/* At most GLYPHS_MAX < INDEX_CAP slots are occupied, so every probe
 * sequence meets an empty slot within INDEX_CAP steps. */
static void index_insert(glyph_cache_t *cache, int record)
{
    const cached_glyph_t *glyph = &cache->glyphs[record];
    size_t at = index_home(glyph->glyph, glyph->size);
    for (int probe = 0; probe < INDEX_CAP && cache->index[at] != 0; ++probe)
        at = (at + 1u) & (INDEX_CAP - 1u);
    cache->index[at] = (uint16_t)(record + 1);
}

/* `record` must be indexed. */
static void index_delete(glyph_cache_t *cache, int record)
{
    const cached_glyph_t *glyph = &cache->glyphs[record];
    size_t hole = index_home(glyph->glyph, glyph->size);
    for (int probe = 0; probe < INDEX_CAP &&
         cache->index[hole] != (uint16_t)(record + 1); ++probe)
        hole = (hole + 1u) & (INDEX_CAP - 1u);
    size_t scan = (hole + 1u) & (INDEX_CAP - 1u);
    for (int probe = 0; probe < INDEX_CAP && cache->index[scan] != 0; ++probe) {
        const cached_glyph_t *moved = &cache->glyphs[cache->index[scan] - 1u];
        size_t home = index_home(moved->glyph, moved->size);
        if (((hole - home) & (INDEX_CAP - 1u)) <
            ((scan - home) & (INDEX_CAP - 1u))) {
            cache->index[hole] = cache->index[scan];
            hole = scan;
        }
        scan = (scan + 1u) & (INDEX_CAP - 1u);
    }
    cache->index[hole] = 0;
}

/* ---- bands ---- */

static uint64_t band_full(const band_t *band)
{
    return band->slots == 64 ? ~UINT64_C(0) :
                               (UINT64_C(1) << band->slots) - 1u;
}

/* Frees `band` and merges it with its free neighbours on the page. */
static void band_free(glyph_cache_t *cache, band_t *band)
{
    band->size = 0;
    band->used = 0;
    for (int i = 0; i < BANDS_MAX; ++i) {
        band_t *other = &cache->bands[i];
        if (other == band || other->h == 0 || other->size != 0 ||
            other->page != band->page)
            continue;
        if (other->y + other->h == band->y) {
            band->y = other->y;
            band->h = (uint16_t)(band->h + other->h);
            other->h = 0;
        } else if (band->y + band->h == other->y) {
            band->h = (uint16_t)(band->h + other->h);
            other->h = 0;
        }
    }
}

static int band_open(glyph_cache_t *cache, int32_t size)
{
    for (int i = 0; i < BANDS_MAX; ++i) {
        const band_t *band = &cache->bands[i];
        if (band->h != 0 && band->size == size && band->used != band_full(band))
            return i;
    }
    return -1;
}

static int band_unused(glyph_cache_t *cache)
{
    for (int i = 0; i < BANDS_MAX; ++i)
        if (cache->bands[i].h == 0)
            return i;
    return -1;
}

/* A new page as one free band, or -1 when every page exists or the heap is
 * exhausted. */
static int band_new_page(glyph_cache_t *cache)
{
    int record = band_unused(cache);
    if (cache->page_count >= PAGES_MAX || record < 0)
        return -1;
    unsigned char *pixels = malloc((size_t)PAGE_W * PAGE_H);
    if (pixels == NULL)
        return -1;
    cache->pages[cache->page_count] = pixels;
    cache->bands[record] = (band_t){
        .y = 0, .h = PAGE_H, .page = (uint8_t)cache->page_count++
    };
    return record;
}

/* Carves a band of height >= band_h for `size` out of the smallest free
 * band that holds it (or a new page); -1 when none does. */
static int band_carve(glyph_cache_t *cache, int32_t size, int cell_w, int band_h)
{
    int best = -1;
    for (int i = 0; i < BANDS_MAX; ++i) {
        const band_t *band = &cache->bands[i];
        if (band->h == 0 || band->size != 0 || band->h < band_h)
            continue;
        if (best < 0 || band->h < cache->bands[best].h)
            best = i;
    }
    if (best < 0 && (best = band_new_page(cache)) < 0)
        return -1;
    band_t *band = &cache->bands[best];
    int rest = band->h - band_h;
    int record = rest >= BAND_MIN_H ? band_unused(cache) : -1;
    if (record >= 0) {
        cache->bands[record] = (band_t){
            .y = (uint16_t)(band->y + band_h), .h = (uint16_t)rest,
            .page = band->page
        };
        band->h = (uint16_t)band_h;
    }
    band->size = size;
    band->cell_w = (uint16_t)cell_w;
    band->slots = (uint8_t)(PAGE_W / cell_w);
    band->used = 0;
    band->stamp = cache->clock;
    return best;
}

/* ---- records ---- */

/* Returns the storage `glyph` holds: its standalone bitmap or its cell. */
static void storage_release(glyph_cache_t *cache, cached_glyph_t *glyph)
{
    if (glyph->standalone != NULL) {
        cache->standalone_bytes -= (size_t)glyph->width * glyph->height;
        free(glyph->standalone);
    } else if (glyph->band != NO_BAND) {
        band_t *band = &cache->bands[glyph->band];
        band->used &= ~(UINT64_C(1) << glyph->slot);
        if (band->used == 0)
            band_free(cache, band);
    }
}

static void glyph_evict(glyph_cache_t *cache, int record)
{
    index_delete(cache, record);
    storage_release(cache, &cache->glyphs[record]);
    memset(&cache->glyphs[record], 0, sizeof(cache->glyphs[record]));
    --cache->glyph_count;
}

/* The least recently used glyph matching `size` (any size when 0) and
 * `placement` (1 atlas, 2 standalone, 0 either); -1 when none. */
static int glyph_oldest(glyph_cache_t *cache, int32_t size, int placement)
{
    int oldest = -1;
    for (int i = 0; i < GLYPHS_MAX; ++i) {
        const cached_glyph_t *glyph = &cache->glyphs[i];
        if (glyph->size == 0 || (size != 0 && glyph->size != size) ||
            (placement == 1 && glyph->band == NO_BAND) ||
            (placement == 2 && glyph->standalone == NULL))
            continue;
        if (oldest < 0 || glyph->stamp < cache->glyphs[oldest].stamp)
            oldest = i;
    }
    return oldest;
}

/* Evicts toward room for a cell of `size`: the least recently used glyph
 * of that size or every glyph of the least recently used band of another
 * size, whichever is older. 0 when the atlas holds nothing to evict. */
static int atlas_make_room(glyph_cache_t *cache, int32_t size)
{
    int own = glyph_oldest(cache, size, 1);
    int band = -1;
    for (int i = 0; i < BANDS_MAX; ++i) {
        const band_t *other = &cache->bands[i];
        if (other->h == 0 || other->size == 0 || other->size == size)
            continue;
        if (band < 0 || other->stamp < cache->bands[band].stamp)
            band = i;
    }
    if (band >= 0 &&
        (own < 0 || cache->bands[band].stamp < cache->glyphs[own].stamp)) {
        for (int i = 0; i < GLYPHS_MAX; ++i)
            if (cache->glyphs[i].size != 0 && cache->glyphs[i].band == band)
                glyph_evict(cache, i);
        return 1;
    }
    if (own < 0)
        return 0;
    glyph_evict(cache, own);
    return 1;
}

/* ---- rasterization ---- */

static int floor_half(int value)
{
    return value >= 0 ? value / 2 : -(int)((1 - (long long)value) / 2);
}

static int ceil_half(int value)
{
    return value >= 0 ? (int)(((long long)value + 1) / 2) :
                        -(int)(-(long long)value / 2);
}

static int is_supersampled(int size)
{
    return size < SUPERSAMPLE_BELOW;
}

/* The raster box of `glyph` (0: the tofu box) at `size`, at the supersample
 * resolution when the size is supersampled. */
static int glyph_raster_box(const rmgui_font_face_t *face, int glyph,
                             int size, int *x0, int *y0, int *x1, int *y1)
{
    int factor = is_supersampled(size) ? SUPERSAMPLE_SCALE : 1;
    if (glyph != 0) {
        return rmgui__font_face_glyph_box(face, glyph,
            rmgui__font_face_scale(face, (float)size * factor),
            x0, y0, x1, y1);
    }
    int advance = rmgui__font_tofu_advance(face, size);
    *x0 = factor;
    *x1 = advance * factor - factor;
    if (*x1 <= *x0)
        *x1 = *x0 + 1;
    *y0 = -size * factor + factor;
    *y1 = -factor;
    if (*y1 <= *y0)
        *y1 = *y0 + 1;
    return 1;
}

static void downsample_box(int size, int *x0, int *y0, int *x1, int *y1)
{
    if (!is_supersampled(size))
        return;
    *x0 = floor_half(*x0);
    *y0 = floor_half(*y0);
    *x1 = ceil_half(*x1);
    *y1 = ceil_half(*y1);
}

/* The atlas cell of `size`: wide and tall enough for every glyph the face
 * draws at that size, padding included. */
static int atlas_cell(const rmgui_font_face_t *face, int size, int *cell_w,
                       int *band_h)
{
    int factor = is_supersampled(size) ? SUPERSAMPLE_SCALE : 1;
    int x0, y0, x1, y1, tx0, ty0, tx1, ty1;
    if (!rmgui__font_face_repertoire_box(face,
            rmgui__font_face_scale(face, (float)size * factor),
            &x0, &y0, &x1, &y1))
        return 0;
    downsample_box(size, &x0, &y0, &x1, &y1);
    if (!glyph_raster_box(face, 0, size, &tx0, &ty0, &tx1, &ty1))
        return 0;
    downsample_box(size, &tx0, &ty0, &tx1, &ty1);
    long long w = (long long)x1 - x0 > (long long)tx1 - tx0 ?
                  (long long)x1 - x0 : (long long)tx1 - tx0;
    long long h = (long long)y1 - y0 > (long long)ty1 - ty0 ?
                  (long long)y1 - y0 : (long long)ty1 - ty0;
    w += ATLAS_PAD;
    h += ATLAS_PAD;
    *cell_w = w < CELL_MIN_W ? CELL_MIN_W : w > INT_MAX ? INT_MAX : (int)w;
    *band_h = h < BAND_MIN_H ? BAND_MIN_H : h > INT_MAX ? INT_MAX : (int)h;
    return 1;
}

static void tofu_bitmap(unsigned char *bitmap, int width, int height,
                        int stride, int stroke)
{
    for (int row = 0; row < height; ++row)
        for (int col = 0; col < width; ++col)
            if (row < stroke || row >= height - stroke ||
                col < stroke || col >= width - stroke)
                bitmap[row * stride + col] = 255;
}

/* Rasterizes `glyph` into the zeroed bitmap; 0 on heap exhaustion. */
static int glyph_render(const rmgui_font_face_t *face,
                        const cached_glyph_t *glyph, unsigned char *bitmap,
                        int stride, int high_x0, int high_y0,
                        int high_x1, int high_y1)
{
    int factor = is_supersampled(glyph->size) ? SUPERSAMPLE_SCALE : 1;
    int size = glyph->size;
    if (factor == 1) {
        if (glyph->glyph == 0)
            tofu_bitmap(bitmap, glyph->width, glyph->height, stride, 1);
        else
            return rmgui__font_face_render(face, bitmap, glyph->width,
                                    glyph->height, stride,
                                    rmgui__font_face_scale(face, (float)size),
                                    glyph->glyph);
        return 1;
    }
    int high_width = high_x1 - high_x0;
    int high_height = high_y1 - high_y0;
    unsigned char *high = calloc((size_t)high_width * (size_t)high_height, 1);
    if (high == NULL)
        return 0;
    if (glyph->glyph == 0)
        tofu_bitmap(high, high_width, high_height, high_width, factor);
    else if (!rmgui__font_face_render(face, high, high_width, high_height,
                 high_width, rmgui__font_face_scale(face, (float)size * factor),
                 glyph->glyph)) {
        free(high);
        return 0;
    }
    for (int row = 0; row < glyph->height; ++row) {
        for (int col = 0; col < glyph->width; ++col) {
            int sum = 0;
            for (int sy = 0; sy < factor; ++sy) {
                int source_y = (glyph->yoff + row) * factor + sy - high_y0;
                for (int sx = 0; sx < factor; ++sx) {
                    int source_x = (glyph->xoff + col) * factor + sx - high_x0;
                    if (source_x >= 0 && source_x < high_width &&
                        source_y >= 0 && source_y < high_height)
                        sum += high[source_y * high_width + source_x];
                }
            }
            bitmap[row * stride + col] = (unsigned char)
                ((sum + factor * factor / 2) / (factor * factor));
        }
    }
    free(high);
    return 1;
}

/* A cell's bytes: slot s of a band owns cell_w * h consecutive bytes of the
 * band's rows, so a glyph's coverage is stored contiguously with stride
 * glyph->width, as a standalone bitmap is, rather than one page row apart. */
static unsigned char *atlas_pixels(const glyph_cache_t *cache,
                                   const band_t *band, unsigned slot)
{
    return cache->pages[band->page] + (size_t)band->y * PAGE_W +
           (size_t)slot * band->cell_w * band->h;
}

/* Places `glyph` in an atlas cell of its size: 1 placed, 0 when the cell
 * would not fit a page (the caller stores it standalone), -1 when no page
 * can be allocated. */
static int atlas_place(font_state_t *font, cached_glyph_t *glyph)
{
    glyph_cache_t *cache = &font->cache;
    int cell_w, band_h;
    if (!atlas_cell(&font->face, glyph->size, &cell_w, &band_h) ||
        cell_w > PAGE_W || band_h > PAGE_H ||
        glyph->width + ATLAS_PAD > cell_w ||
        glyph->height + ATLAS_PAD > band_h)
        return 0;
    for (int round = 0; round <= GLYPHS_MAX; ++round) {
        int band = band_open(cache, glyph->size);
        if (band < 0)
            band = band_carve(cache, glyph->size, cell_w, band_h);
        if (band >= 0) {
            band_t *chosen = &cache->bands[band];
            unsigned slot = 0;
            while (chosen->used & (UINT64_C(1) << slot))
                ++slot;
            chosen->used |= UINT64_C(1) << slot;
            glyph->band = (uint8_t)band;
            glyph->slot = (uint8_t)slot;
            return 1;
        }
        if (!atlas_make_room(cache, glyph->size))
            break;
    }
    return -1;
}

/* A zeroed standalone bitmap for `glyph`, evicting standalone glyphs to
 * stay within the budget; NULL when the budget or the heap refuses. */
static unsigned char *standalone_place(glyph_cache_t *cache,
                                       cached_glyph_t *glyph)
{
    size_t bytes = (size_t)glyph->width * glyph->height;
    if (bytes > STANDALONE_MAX_BYTES)
        return NULL;
    while (bytes > STANDALONE_MAX_BYTES - cache->standalone_bytes) {
        int victim = glyph_oldest(cache, 0, 2);
        if (victim < 0)
            return NULL;
        glyph_evict(cache, victim);
    }
    glyph->standalone = calloc(bytes, 1);
    if (glyph->standalone != NULL)
        cache->standalone_bytes += bytes;
    return glyph->standalone;
}

/* Gives `glyph` storage and rasterizes it there; 0 on failure with nothing
 * held. An empty box needs no storage. */
static int glyph_store(font_state_t *font, cached_glyph_t *glyph,
                       int high_x0, int high_y0, int high_x1, int high_y1)
{
    glyph_cache_t *cache = &font->cache;
    if (glyph->width == 0 || glyph->height == 0)
        return 1;
    unsigned char *bitmap;
    int stride;
    int placed = atlas_place(font, glyph);
    if (placed < 0)
        return 0;
    if (placed) {
        bitmap = atlas_pixels(cache, &cache->bands[glyph->band], glyph->slot);
        stride = glyph->width;
        memset(bitmap, 0, (size_t)glyph->width * glyph->height);
    } else if ((bitmap = standalone_place(cache, glyph)) != NULL) {
        stride = glyph->width;
    } else {
        return 0;
    }
    if (glyph_render(&font->face, glyph, bitmap, stride, high_x0, high_y0,
                     high_x1, high_y1))
        return 1;
    storage_release(cache, glyph);
    return 0;
}

/* The cached raster of face glyph `glyph` (0: the tofu box) at `size`,
 * rasterizing it on a miss; NULL, counted as dropped, when it cannot be
 * stored. */
static const cached_glyph_t *glyph_get(font_state_t *font, uint16_t glyph,
                                       int size)
{
    glyph_cache_t *cache = &font->cache;
    if (cache->glyphs == NULL) {
        cache->glyphs = calloc(GLYPHS_MAX, sizeof *cache->glyphs);
        if (cache->glyphs == NULL) {
            ++cache->dropped;
            return NULL;
        }
    }
    int found = index_find(cache, glyph, size);
    if (found >= 0) {
        glyph_touch(cache, &cache->glyphs[found]);
        return &cache->glyphs[found];
    }
    int high_x0, high_y0, high_x1, high_y1;
    if (!glyph_raster_box(&font->face, glyph, size, &high_x0, &high_y0,
                          &high_x1, &high_y1)) {
        ++cache->dropped;
        return NULL;
    }
    int x0 = high_x0, y0 = high_y0, x1 = high_x1, y1 = high_y1;
    downsample_box(size, &x0, &y0, &x1, &y1);
    long long width = (long long)x1 - x0, height = (long long)y1 - y0;
    if (width < 0 || height < 0 || width > UINT16_MAX ||
        height > UINT16_MAX || x0 < INT16_MIN || x0 > INT16_MAX ||
        y0 < INT16_MIN || y0 > INT16_MAX) {
        ++cache->dropped;
        return NULL;
    }
    if (cache->glyph_count >= GLYPHS_MAX)
        glyph_evict(cache, glyph_oldest(cache, 0, 0));
    cached_glyph_t candidate = {
        .size = size, .glyph = glyph,
        .width = (uint16_t)width, .height = (uint16_t)height,
        .xoff = (int16_t)x0, .yoff = (int16_t)y0, .band = NO_BAND
    };
    if (!glyph_store(font, &candidate, high_x0, high_y0, high_x1, high_y1)) {
        ++cache->dropped;
        return NULL;
    }
    int record = 0;
    while (record < GLYPHS_MAX - 1 && cache->glyphs[record].size != 0)
        ++record;
    cache->glyphs[record] = candidate;
    index_insert(cache, record);
    ++cache->glyph_count;
    glyph_touch(cache, &cache->glyphs[record]);
    return &cache->glyphs[record];
}

/* ---- painters ---- */

/* A half-open framebuffer window, already intersected with the
 * framebuffer. */
typedef struct {
    int left, top, right, bottom;
} clip_t;

/* A draw's colour for glyph_blit: source[a] is spread_source of
 * (color.r, color.g, color.b, 255) at alpha a, for every alpha, once
 * `ready`. ink_fill runs at a draw's first visible glyph, so a draw that
 * blits nothing does not pay for the table. */
typedef struct {
    uint64_t source[256];
    rmgui_color_t color;
    int ready;
} ink_t;

static void ink_fill(ink_t *ink)
{
    const uint8_t rgba[RMGUI_FB_BYTES_PER_PIXEL] = {
        ink->color.r, ink->color.g, ink->color.b, 255};
    uint32_t pixel;
    memcpy(&pixel, rgba, sizeof pixel);
    uint64_t lanes = lanes_spread(pixel);
    /* source[a + 64 * k] = source[a] + k * 64 * lanes. */
    uint64_t quarter = lanes * 64u;
    uint64_t sum = spread_source(lanes, 0);
    for (unsigned a = 0; a < 64; ++a, sum += lanes) {
        ink->source[a] = sum;
        ink->source[a + 64] = sum + quarter;
        ink->source[a + 128] = sum + 2u * quarter;
        ink->source[a + 192] = sum + 3u * quarter;
    }
    ink->ready = 1;
}

/* Blends `span` pixels from `px` at alpha (coverage * color_alpha + 127) /
 * 255, coverage read from `src`, by the straight-over rule. Zero coverage
 * is skipped; alpha 0 and 255 need no case of their own, as blend_spread
 * returns the pixel unchanged and the ink exactly. */
static inline void glyph_row(uint8_t *px, const unsigned char *src,
                             size_t span, const uint64_t *source,
                             unsigned color_alpha)
{
    const unsigned char *end = src + span;
    for (; src != end; ++src, px += RMGUI_FB_BYTES_PER_PIXEL) {
        unsigned coverage = *src;
        if (coverage == 0)
            continue;
        /* (coverage * 255 + 127) / 255 == coverage. */
        unsigned alpha = color_alpha == 255
                             ? coverage
                             : (coverage * color_alpha + 127u) / 255u;
        uint32_t d;
        memcpy(&d, px, sizeof d);
        d = blend_spread(d, source[alpha], alpha);
        memcpy(px, &d, sizeof d);
    }
}

/* glyph_row over `rows` >= 1 rows, the fb and coverage rows `fb_stride`
 * and `stride` bytes apart. Pointers advance only between rows, so none
 * passes the end of either buffer. */
static inline void glyph_rows(uint8_t *px, size_t fb_stride,
                              const unsigned char *src, size_t stride,
                              int rows, size_t span, const uint64_t *source,
                              unsigned color_alpha)
{
    for (;;) {
        glyph_row(px, src, span, source, color_alpha);
        if (--rows == 0)
            return;
        px += fb_stride;
        src += stride;
    }
}

/* Blends the glyph's coverage mask, scaled by the ink's alpha, in the ink
 * with its top-left at (x, y), over the part of the framebuffer inside
 * `clip`. */
static void glyph_blit(const glyph_cache_t *cache, rmgui_fb_t *fb,
                       const cached_glyph_t *glyph, long long x, long long y,
                       clip_t clip, ink_t *ink)
{
    const unsigned char *pixels = glyph->standalone != NULL ? glyph->standalone :
        atlas_pixels(cache, &cache->bands[glyph->band], glyph->slot);
    size_t stride = glyph->width;
    int c0, c1, r0, r1;
    if (!clip_span((int64_t)clip.left - x, (int64_t)clip.right - x,
                   glyph->width, &c0, &c1) ||
        !clip_span((int64_t)clip.top - y, (int64_t)clip.bottom - y,
                   glyph->height, &r0, &r1))
        return;
    if (!ink->ready)
        ink_fill(ink);
    const uint64_t *source = ink->source;
    size_t span = (size_t)(c1 - c0);
    size_t fb_stride = (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL;
    const unsigned char *src = pixels + (size_t)r0 * stride + (size_t)c0;
    uint8_t *px = fb->pixels +
        ((size_t)(y + r0) * (size_t)fb->width + (size_t)(x + c0)) *
            RMGUI_FB_BYTES_PER_PIXEL;
    if (ink->color.a == 255)
        glyph_rows(px, fb_stride, src, stride, r1 - r0, span, source, 255);
    else
        glyph_rows(px, fb_stride, src, stride, r1 - r0, span, source,
                   ink->color.a);
}

/* The stream resource of a prepared glyph, or UINT32_MAX. The cached
 * glyph's record hint makes repeated lookups O(1); the cache itself is
 * neither filled nor reordered. */
static uint32_t recorded_glyph(font_state_t *state, const rmgui_target_t *target,
                               uint16_t glyph, int size)
{
    int cached = index_find(&state->cache, glyph, size);
    uint32_t id = rmgui__target_find_glyph_hint(target, state->generation, glyph, size,
        cached >= 0 ? state->cache.glyphs[cached].record : UINT32_MAX);
    if (cached >= 0 && id != UINT32_MAX)
        state->cache.glyphs[cached].record = id;
    return id;
}

enum { RECORD_GLYPH_HINTS = 64 };

/* Reuse resolved glyph IDs within the shaped run, even if their rasters
 * have been evicted. A collision only replaces the verified hint. */
static uint32_t recorded_glyph_local(font_state_t *state, const rmgui_target_t *target,
    uint16_t glyph, int size, uint32_t hints[static RECORD_GLYPH_HINTS])
{
    uint32_t *hint = &hints[glyph & (RECORD_GLYPH_HINTS - 1u)];
    if (!rmgui__target_glyph_at(target, state->generation, glyph, size, *hint))
        *hint = recorded_glyph(state, target, glyph, size);
    return *hint;
}

static const rmgui_fb_t *image_for_step(const font_state_t *, const unsigned char *,
    const rmgui_font_step_t *, int font_px, int face_height, rmgui_rect_t *fit);

static int ink_column(const unsigned char *coverage, size_t stride, int height)
{
    for (int row = 0; row < height; ++row)
        if (coverage[(size_t)row * stride] != 0)
            return 1;
    return 0;
}

/* Boxes include zero-coverage edge columns. Only examine columns that
 * could enlarge the run's half-open ink interval. */
static void grow_ink(long long x, const unsigned char *coverage, int width,
    int height, size_t stride, long long *left, long long *right)
{
    for (int col = 0; col < width && x + col < *left; ++col)
        if (ink_column(coverage + col, stride, height)) {
            *left = x + col;
            break;
        }
    for (int col = width; col > 0 && x + col > *right; --col)
        if (ink_column(coverage + col - 1, stride, height)) {
            *right = x + col;
            break;
        }
}

static uint16_t step_glyph(const rmgui_font_face_t *face, unsigned slot)
{
    return slot >= RMGUI_FONT_GLYPH_TOKEN ?
        (uint16_t)(slot - RMGUI_FONT_GLYPH_TOKEN) : face->slots[slot].glyph;
}

static int centered_pen(font_state_t *state, rmgui_target_t *target,
    rmgui_font_shaper_t shaper, int px, int face_height, int cell_x, int cell_w,
    long long *origin, uint32_t hints[static RECORD_GLYPH_HINTS])
{
    long long pen = 0, left = LLONG_MAX, right = LLONG_MIN;
    rmgui_font_step_t step;
    while (rmgui__font_shaper_step(&shaper, &step)) {
        if (step.slot == RMGUI_FONT_ZERO_TOKEN)
            continue;
        rmgui_rect_t fit;
        if (state->image && image_for_step(state, shaper.bytes, &step, px, face_height, &fit)) {
            long long x = pen + fit.x;
            if (x < left) left = x;
            if (x + fit.w > right) right = x + fit.w;
        } else if (target->kind == RMGUI_TARGET_CPU) {
            const cached_glyph_t *g = glyph_get(state, step_glyph(shaper.face, step.slot), px);
            if (g != NULL && g->width && g->height) {
                const unsigned char *coverage = g->standalone ? g->standalone :
                    atlas_pixels(&state->cache, &state->cache.bands[g->band], g->slot);
                grow_ink(pen + g->xoff, coverage, g->width, g->height,
                    g->width, &left, &right);
            }
        } else {
            uint32_t id = recorded_glyph_local(state, target,
                step_glyph(shaper.face, step.slot), px, hints);
            if (id == UINT32_MAX) {
                rmgui_target_refuse(target, "glyph coverage not prepared");
                return 0;
            }
            const rmgui_draw_stream_t *s = target->destination.record;
            const rmgui_draw_resource_t *g = &s->resources[id];
            if (g->width && g->height)
                grow_ink(pen + g->xoff, s->payload + g->offset, g->width, g->height,
                    (size_t)g->stride, &left, &right);
        }
        if (pen > LLONG_MAX / 2 - step.advance)
            break;
        pen += step.advance;
    }
    if (left != LLONG_MAX) {
        long long slack = cell_w - (right - left);
        *origin = cell_x + (slack - (slack % 2 < 0)) / 2 - left;
    }
    return 1;
}

static int paint_image(const font_state_t *state, rmgui_target_t *target, clip_t window,
                       const unsigned char *text, const rmgui_font_step_t *step,
                       int font_px, long long pen, long long top, int face_height, uint8_t alpha);

/* Placements of one recorded GLYPH_RUN, flushed every RUN_GLYPHS. count and
 * the bounds share no type with a placement field: storing one reloads neither. */
#define RUN_GLYPHS 128
typedef struct {
    rmgui_target_t *target;
    rmgui_rect_t clip;
    rmgui_color_t color;
    size_t count;
    long long left, top, right, bottom;
    rmgui_target_glyph_t glyphs[RUN_GLYPHS];
} glyph_run_t;

static void run_begin(glyph_run_t *run, rmgui_target_t *target, clip_t window,
                      rmgui_color_t color)
{
    run->target = target;
    run->clip = (rmgui_rect_t){(int)window.left, (int)window.top,
        (int)(window.right - window.left), (int)(window.bottom - window.top)};
    run->color = color;
    run->count = 0;
}

/* Record the pending placements as one command; 0 once the stream failed. */
static int run_flush(glyph_run_t *run)
{
    if (run->count == 0)
        return 1;
    size_t at = rmgui_target_payload(run->target, run->glyphs,
        run->count * sizeof run->glyphs[0], _Alignof(rmgui_target_glyph_t));
    if (at == SIZE_MAX)
        return 0;
    if (at > UINT32_MAX) {
        rmgui_target_refuse(run->target, "glyph run payload offset");
        return 0;
    }
    rmgui_draw_command_t *command = rmgui_target_command(run->target, RMGUI_CMD_GLYPH_RUN);
    if (command == NULL)
        return 0;
    rmgui_target_array_args_t args = {(uint32_t)at, (int32_t)run->count, run->color};
    memcpy(command->data, &args, sizeof args);
    command->rect = (rmgui_rect_t){(int)run->left, (int)run->top,
        (int)(run->right - run->left), (int)(run->bottom - run->top)};
    command->clip = run->clip;
    run->target->destination.record->glyph_placements += run->count;
    run->count = 0;
    return 1;
}

static int run_add(glyph_run_t *run, uint32_t id, long long x, long long y,
                   int width, int height)
{
    if (run->count == RUN_GLYPHS && !run_flush(run))
        return 0;
    if (run->count == 0) {
        run->left = x; run->top = y;
        run->right = x + width; run->bottom = y + height;
    } else {
        run->left = x < run->left ? x : run->left;
        run->top = y < run->top ? y : run->top;
        run->right = x + width > run->right ? x + width : run->right;
        run->bottom = y + height > run->bottom ? y + height : run->bottom;
    }
    run->glyphs[run->count++] = (rmgui_target_glyph_t){id, (int32_t)x, (int32_t)y};
    return 1;
}

/* The ASCII table at `font_px`, cached round robin on first use; NULL when
 * an advance does not fit it. */
static rmgui_font_advances_t *advances_fill(font_state_t *state, int font_px, float scale)
{
    for (unsigned i = 0; i < RMGUI_FONT_ADVANCE_SIZES; ++i)
        if (state->advances[i].font_px == font_px)
            return &state->advances[i];
    rmgui_font_advances_t *table =
        &state->advances[state->advance_next++ % RMGUI_FONT_ADVANCE_SIZES];
    table->font_px = 0;
    for (unsigned slot = 0; slot < RMGUI_FONT_SLOT_LATIN; ++slot) {
        int px = rmgui__font_round_float((float)state->face.slots[slot].advance * scale);
        if (px > UINT16_MAX)
            return NULL;
        table->px[slot] = (uint16_t)(px > 0 ? px : 1);
    }
    memset(table->ids, 0xff, sizeof table->ids);
    /* Every slot glyph lies in the repertoire box, and glyph boxes round
     * monotonically: its left edge bounds theirs. The tofu box starts right
     * of the pen. A provider's repertoire box is an estimate. */
    table->ink_left = INT_MIN;
    int factor = is_supersampled(font_px) ? SUPERSAMPLE_SCALE : 1, x0, y0, x1, y1;
    if (!state->face.is_provider &&
        rmgui__font_face_repertoire_box(&state->face,
            rmgui__font_face_scale(&state->face, (float)font_px * factor),
            &x0, &y0, &x1, &y1)) {
        downsample_box(font_px, &x0, &y0, &x1, &y1);
        table->ink_left = x0 < 0 ? x0 : 0;
    }
    table->font_px = font_px;
    return table;
}

/* One ASCII glyph of a draw call: its coverage relative to the pen when
 * inked inside the clip's rows (width 0: never placed). */
typedef struct {
    int xoff, width, y, height;
} ascii_glyph_t;

/* The ASCII glyphs of one draw call: each slot's resource (UINT32_MAX until
 * resolved) and coverage, and the left, top and bottom of the resolved inked
 * boxes, left relative to the pen, which bound every placement of the call. */
typedef struct {
    uint32_t ids[RMGUI_FONT_SLOT_LATIN];
    ascii_glyph_t glyphs[RMGUI_FONT_SLOT_LATIN];
    long long left, top, bottom;
} ascii_call_t;

/* Resolves ASCII `slot` into `call`, trying the size's hint first; 0,
 * refused, when it was not prepared. */
static int ascii_resolve(font_state_t *state, rmgui_target_t *target,
                         rmgui_font_advances_t *table, ascii_call_t *call,
                         unsigned slot, int font_px, long long baseline, clip_t window)
{
    uint16_t glyph = state->face.slots[slot].glyph;
    uint32_t id = table != NULL ? table->ids[slot] : UINT32_MAX;
    if (!rmgui__target_glyph_at(target, state->generation, glyph, font_px, id)) {
        id = recorded_glyph(state, target, glyph, font_px);
        if (id == UINT32_MAX) {
            rmgui_target_refuse(target, "glyph coverage not prepared");
            return 0;
        }
        if (table != NULL)
            table->ids[slot] = id;
    }
    const rmgui_draw_resource_t *r = &target->destination.record->resources[id];
    long long y = baseline + r->yoff;
    int inked = r->width > 0 && r->height > 0 && y < window.bottom && y + r->height > window.top;
    call->glyphs[slot] = (ascii_glyph_t){r->xoff, inked ? r->width : 0,
        inked ? (int)y : 0, r->height};
    call->ids[slot] = id;
    if (inked) {
        call->left = r->xoff < call->left ? r->xoff : call->left;
        call->top = y < call->top ? y : call->top;
        call->bottom = y + r->height > call->bottom ? y + r->height : call->bottom;
    }
    return 1;
}

/* The pending placements of `run`, the first at pen `first`, lie in the
 * call's box and end by `right`. */
static void ascii_bound(glyph_run_t *run, const ascii_call_t *call,
                        long long first, long long right)
{
    run->left = first + call->left;
    run->right = right;
    run->top = call->top;
    run->bottom = call->bottom;
}

/* The printable-ASCII codepoints at the shaper's offset whose successor is
 * printable ASCII or the end, into a recording: the shaper's advances
 * without decoding, each glyph's resource found once per call. Past the
 * clip's right edge only preparation is checked. Returns the offset the
 * shaper continues from with *pen, or SIZE_MAX once the target failed. */
static size_t ascii_to(font_state_t *state, glyph_run_t *run, rmgui_font_shaper_t *shaper,
                       rmgui_font_advances_t *table, int font_px, long long *pen_at,
                       long long baseline, clip_t window)
{
    const unsigned char *text = shaper->bytes;
    size_t length = shaper->limit, i = shaper->offset, done = length;
    ascii_call_t call;
    memset(call.ids, 0xff, sizeof call.ids);
    call.left = call.top = LLONG_MAX;
    call.bottom = LLONG_MIN;
    long long pen = *pen_at, first = 0, edge = 0;
    long long right = table != NULL && table->ink_left != INT_MIN
        ? window.right - table->ink_left : LLONG_MAX;
    for (; i < length && pen < right; ++i) {
        unsigned slot = text[i] - 0x20u;
        int next = -1;
        if (slot > 0x7eu - 0x20u ||
            (i + 1 < length && (unsigned)(next = text[i + 1] - 0x20) > 0x7eu - 0x20u)) {
            done = i;
            break;
        }
        if (call.ids[slot] == UINT32_MAX &&
            !ascii_resolve(state, run->target, table, &call, slot, font_px, baseline, window))
            return SIZE_MAX;
        const ascii_glyph_t *g = &call.glyphs[slot];
        long long gx = pen + g->xoff;
        if (g->width > 0 && gx < window.right && gx + g->width > window.left) {
            if (run->count == RUN_GLYPHS) {
                ascii_bound(run, &call, first, edge);
                if (!run_flush(run))
                    return SIZE_MAX;
            }
            if (run->count == 0) {
                first = pen;
                edge = gx + g->width;
            }
            edge = gx + g->width > edge ? gx + g->width : edge;
            run->glyphs[run->count++] =
                (rmgui_target_glyph_t){call.ids[slot], (int32_t)gx, g->y};
        }
        int advance = table != NULL && rmgui__font_pair_kern(&state->face, slot, next) == 0
            ? table->px[slot] : rmgui__font_shaper_advance_uncached(shaper, slot, next);
        if (pen > LLONG_MAX - advance) {
            i = length;
            break;
        }
        pen += advance;
    }
    /* Glyphs from here on start right of the clip, wherever they are. */
    for (; done == length && i < length; ++i) {
        unsigned slot = text[i] - 0x20u;
        if (slot > 0x7eu - 0x20u)
            done = i;
        else if (call.ids[slot] == UINT32_MAX &&
                 !ascii_resolve(state, run->target, table, &call, slot, font_px, baseline, window))
            return SIZE_MAX;
    }
    if (run->count != 0)
        ascii_bound(run, &call, first, edge);
    *pen_at = pen;
    return done;
}

static void draw_to(rmgui_font_t *font, rmgui_font_metrics_t *metrics,
                    rmgui_target_t *target, rmgui_rect_t clip,
                    int x, int y, const char *text, size_t length,
                    int font_px, rmgui_color_t color, int center_w)
{
    rmgui_fb_t *fb = target != NULL && target->kind == RMGUI_TARGET_CPU
                         ? target->destination.cpu : NULL;
    if (font == NULL || target == NULL || text == NULL ||
        (target->kind == RMGUI_TARGET_CPU && (fb == NULL || fb->pixels == NULL)) ||
        color.a == 0 || font_px < 1 || clip.w <= 0 || clip.h <= 0)
        return;
    font_state_t *state = (font_state_t *)(void *)font->bytes;
    const rmgui_font_face_t *face = &state->face;
    if (!rmgui__font_has_face(face))
        return;
    clip_t window = {
        clip.x > 0 ? clip.x : 0, clip.y > 0 ? clip.y : 0,
        (long long)clip.x + clip.w < target->width ? clip.x + clip.w : target->width,
        (long long)clip.y + clip.h < target->height ? clip.y + clip.h : target->height
    };
    if (window.right <= window.left || window.bottom <= window.top)
        return;
    rmgui__font_metrics_bind(metrics, font, face, font_px);
    float scale = rmgui__font_face_scale(face, (float)font_px);
    int face_height =
        rmgui__font_round_float((float)(face->ascent - face->descent) * scale);
    int top_pad = (rmgui_font_line_height(font_px) - face_height) / 2;
    long long baseline = (long long)y + top_pad +
                         rmgui__font_round_float((float)face->ascent * scale);
    long long pen = x;
    ink_t ink;
    ink.color = color;
    ink.ready = 0;
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    glyph_run_t run;
    uint32_t hints[RECORD_GLYPH_HINTS];
    if (target->kind != RMGUI_TARGET_CPU)
        run_begin(&run, target, window, color);
    rmgui__font_shaper_init(&shaper, face, text, 0, length, scale);
    shaper.metrics = metrics;
    rmgui_font_advances_t *advances = advances_fill(state, font_px, scale);
    shaper.advances = advances != NULL ? advances->px : NULL;
    if (center_w > 0) {
        if (target->kind != RMGUI_TARGET_CPU)
            memset(hints, 0xff, sizeof hints);
        if (!centered_pen(state, target, shaper, font_px, face_height, x, center_w, &pen, hints))
            return;
    }
    if (target->kind != RMGUI_TARGET_CPU && state->image == NULL) {
        size_t offset = ascii_to(state, &run, &shaper, advances, font_px, &pen, baseline, window);
        if (offset == SIZE_MAX)
            return;
        if (offset == length) {
            (void)run_flush(&run);
            return;
        }
        shaper.offset = offset;
    }
    if (target->kind != RMGUI_TARGET_CPU && center_w <= 0)
        memset(hints, 0xff, sizeof hints);
    while (rmgui__font_shaper_step(&shaper, &step)) {
        if (step.slot == RMGUI_FONT_ZERO_TOKEN)
            continue;
        uint16_t glyph_index = step_glyph(face, step.slot);
        if (state->image != NULL &&
            (target->kind == RMGUI_TARGET_CPU || step.next - step.offset == 1 ||
             run_flush(&run)) &&
            paint_image(state, target, window, (const unsigned char *)text, &step, font_px,
                        pen, baseline - rmgui__font_round_float((float)face->ascent * scale),
                        face_height, color.a)) {
            if (pen > LLONG_MAX - step.advance)
                break;
            pen += step.advance;
            continue;
        }
        if (target->kind == RMGUI_TARGET_CPU) {
            const cached_glyph_t *glyph = glyph_get(state, glyph_index, font_px);
            if (glyph != NULL && glyph->width > 0 && glyph->height > 0)
                glyph_blit(&state->cache, fb, glyph, pen + glyph->xoff,
                           baseline + glyph->yoff, window, &ink);
        } else {
            uint32_t id = recorded_glyph_local(state, target, glyph_index, font_px, hints);
            if (id == UINT32_MAX) {
                rmgui_target_refuse(target, "glyph coverage not prepared");
                return;
            }
            rmgui_draw_stream_t *stream = target->destination.record;
            const rmgui_draw_resource_t *g = &stream->resources[id];
            long long gx = pen + g->xoff, gy = baseline + g->yoff;
            if (g->width > 0 && g->height > 0 &&
                gx < window.right && gy < window.bottom &&
                gx + g->width > window.left && gy + g->height > window.top &&
                !run_add(&run, id, gx, gy, g->width, g->height))
                return;
        }
        if (pen > LLONG_MAX - step.advance)
            break;
        pen += step.advance;
    }
    if (target->kind != RMGUI_TARGET_CPU)
        (void)run_flush(&run);
}

void rmgui_font_draw_to(rmgui_font_t *font, rmgui_target_t *target,
                        rmgui_rect_t clip, int x, int y, const char *text,
                        size_t length, int font_px, rmgui_color_t color)
{
    draw_to(font, NULL, target, clip, x, y, text, length, font_px, color, 0);
}

void rmgui__font_draw_centered_to(rmgui_font_t *font, rmgui_target_t *target,
    rmgui_rect_t clip, int cell_x, int cell_w, int y, const char *text,
    size_t length, int font_px, rmgui_color_t color)
{
    draw_to(font, NULL, target, clip, cell_x, y, text, length, font_px, color, cell_w);
}

void rmgui_font_draw_with_metrics_to(rmgui_font_t *font,
    rmgui_font_metrics_t *metrics, rmgui_target_t *target, rmgui_rect_t clip,
    int x, int y, const char *text, size_t length, int font_px,
    rmgui_color_t color)
{
    draw_to(font, metrics, target, clip, x, y, text, length, font_px, color, 0);
}

void rmgui_font_draw(rmgui_font_t *font, rmgui_fb_t *fb, rmgui_rect_t clip,
                     int x, int y, const char *text, size_t length,
                     int font_px, rmgui_color_t color)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_font_draw_to(font, &target, clip, x, y, text, length, font_px, color);
}

void rmgui_font_draw_with_metrics(rmgui_font_t *font,
    rmgui_font_metrics_t *metrics, rmgui_fb_t *fb, rmgui_rect_t clip,
    int x, int y, const char *text, size_t length, int font_px,
    rmgui_color_t color)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_font_draw_with_metrics_to(font, metrics, &target, clip, x, y,
                                   text, length, font_px, color);
}

/* The stream resource of glyph `index` at font_px, captured on first use;
 * UINT32_MAX, refused, when its coverage cannot be made. */
static uint32_t prepare_glyph(font_state_t *state, rmgui_target_t *target, uint16_t index,
                              int font_px)
{
    uint32_t id = recorded_glyph(state, target, index, font_px);
    if (id != UINT32_MAX)
        return id;
    const cached_glyph_t *g = glyph_get(state, index, font_px);
    if (g == NULL) {
        rmgui_target_refuse(target, "glyph preparation raster failure");
        return UINT32_MAX;
    }
    const unsigned char *coverage = g->standalone;
    if (g->width != 0 && g->height != 0 && coverage == NULL)
        coverage = atlas_pixels(&state->cache, &state->cache.bands[g->band], g->slot);
    id = rmgui__target_glyph_capture(target, state->generation, index, font_px,
        coverage, g->width, g->height, g->width, g->xoff, g->yoff);
    if (id != UINT32_MAX)
        ((cached_glyph_t *)g)->record = id;
    return id;
}

int rmgui_font_prepare_to(rmgui_font_t *font, rmgui_target_t *target,
                          const char *text, size_t length, int font_px)
{
    static atomic_uint_fast64_t next_generation = ATOMIC_VAR_INIT(1);
    if (target != NULL && target->kind == RMGUI_TARGET_CPU)
        return 0;
    if (font == NULL || target == NULL || text == NULL || font_px < 1)
        return -1;
    rmgui_draw_stream_t *stream = target->destination.record;
    if (stream == NULL || stream->status != RMGUI_TARGET_OK)
        return -1;
    if (stream->phase != 0 || stream->command_count != 0) {
        rmgui_target_refuse(target, "glyph preparation after recording");
        return -1;
    }
    font_state_t *state = (font_state_t *)(void *)font->bytes;
    if (!rmgui__font_has_face(&state->face))
        return 0;
    if (state->generation == 0) {
        for (unsigned attempt = 0; attempt < 64 && state->generation == 0; ++attempt) {
            uint_fast64_t candidate = atomic_load(&next_generation);
            if (candidate == UINT64_MAX)
                break;
            if (atomic_compare_exchange_strong(&next_generation, &candidate,
                                               candidate + 1))
                state->generation = candidate;
        }
        if (state->generation == 0) {
            rmgui_target_refuse(target, "font generation unavailable");
            return -1;
        }
    }
    float scale = rmgui__font_face_scale(&state->face, (float)font_px);
    rmgui_font_shaper_t shaper;
    rmgui_font_step_t step;
    rmgui__font_shaper_init(&shaper, &state->face, text, 0, length, scale);
    rmgui_font_advances_t *advances = advances_fill(state, font_px, scale);
    shaper.advances = advances != NULL ? advances->px : NULL;
    /* Printable ASCII followed by printable ASCII or the end draws as its
     * slot's glyph (ascii_to()), so it is prepared without shaping; the
     * size's slot ids skip glyphs this stream already holds. */
    size_t i = 0;
    for (; state->image == NULL && i < length; ++i) {
        unsigned slot = (unsigned char)text[i] - 0x20u;
        if (slot > 0x7eu - 0x20u ||
            (i + 1 < length && (unsigned char)text[i + 1] - 0x20u > 0x7eu - 0x20u))
            break;
        uint16_t index = state->face.slots[slot].glyph;
        if (advances != NULL &&
            rmgui__target_glyph_at(target, state->generation, index, font_px, advances->ids[slot]))
            continue;
        uint32_t id = prepare_glyph(state, target, index, font_px);
        if (id == UINT32_MAX)
            return -1;
        if (advances != NULL)
            advances->ids[slot] = id;
    }
    shaper.offset = i;
    while (rmgui__font_shaper_step(&shaper, &step)) {
        if (step.slot == RMGUI_FONT_ZERO_TOKEN)
            continue;
        uint16_t index = step.slot >= RMGUI_FONT_GLYPH_TOKEN
            ? (uint16_t)(step.slot - RMGUI_FONT_GLYPH_TOKEN)
            : state->face.slots[step.slot].glyph;
        if (prepare_glyph(state, target, index, font_px) == UINT32_MAX)
            return -1;
    }
    return 0;
}

void rmgui__target_replay_glyph(rmgui_fb_t *fb, rmgui_rect_t clip, int x, int y,
    const unsigned char *coverage, int width, int height, rmgui_color_t color)
{
    if (fb == NULL || fb->pixels == NULL || coverage == NULL || color.a == 0 ||
        clip.w <= 0 || clip.h <= 0)
        return;
    int left = clip.x > 0 ? clip.x : 0;
    int top = clip.y > 0 ? clip.y : 0;
    int right = (int64_t)clip.x + clip.w < fb->width ? clip.x + clip.w : fb->width;
    int bottom = (int64_t)clip.y + clip.h < fb->height ? clip.y + clip.h : fb->height;
    int c0, c1, r0, r1;
    if (!clip_span((int64_t)left - x, (int64_t)right - x, width, &c0, &c1) ||
        !clip_span((int64_t)top - y, (int64_t)bottom - y, height, &r0, &r1))
        return;
    ink_t ink = {.color = color};
    ink_fill(&ink);
    uint8_t *pixels = fb->pixels +
        ((size_t)((int64_t)y + r0) * (size_t)fb->width +
         (size_t)((int64_t)x + c0)) * RMGUI_FB_BYTES_PER_PIXEL;
    glyph_rows(pixels, (size_t)fb->width * RMGUI_FB_BYTES_PER_PIXEL,
        coverage + (size_t)r0 * (size_t)width + (size_t)c0,
        (size_t)width, r1 - r0, (size_t)(c1 - c0), ink.source, color.a);
}

/* The codepoint of a well-formed non-ASCII sequence of the step, or 0: an
 * ill-formed subpart spans fewer bytes than its lead byte announces. */
static uint32_t step_codepoint(const unsigned char *text, const rmgui_font_step_t *step)
{
    const unsigned char *p = text + step->offset;
    size_t span = step->next - step->offset;
    if (span == 2 && p[0] >= 0xc2u && p[0] <= 0xdfu)
        return ((uint32_t)(p[0] & 0x1fu) << 6) | (p[1] & 0x3fu);
    if (span == 3 && p[0] >= 0xe0u && p[0] <= 0xefu)
        return ((uint32_t)(p[0] & 0x0fu) << 12) | ((uint32_t)(p[1] & 0x3fu) << 6) | (p[2] & 0x3fu);
    if (span == 4 && p[0] >= 0xf0u && p[0] <= 0xf4u)
        return ((uint32_t)(p[0] & 0x07u) << 18) | ((uint32_t)(p[1] & 0x3fu) << 12) |
               ((uint32_t)(p[2] & 0x3fu) << 6) | (p[3] & 0x3fu);
    return 0;
}

/* Fit a colour image inside the advance and ascent-to-descent height. */
static const rmgui_fb_t *image_for_step(const font_state_t *state,
    const unsigned char *text, const rmgui_font_step_t *step,
    int font_px, int face_height, rmgui_rect_t *fit)
{
    uint32_t codepoint = step_codepoint(text, step);
    const rmgui_fb_t *image;
    long long width, height, dest_w, dest_h;

    if (codepoint == 0)
        return NULL;
    image = state->image(state->image_user, codepoint, font_px);
    if (image == NULL || image->pixels == NULL || image->width <= 0 || image->height <= 0 ||
        step->advance <= 0 || face_height <= 0)
        return NULL;
    width = image->width;
    height = image->height;
    /* min(advance / width, face_height / height) as one cross-multiplied choice. */
    if ((long long)step->advance * height <= (long long)face_height * width) {
        dest_w = step->advance;
        dest_h = (height * step->advance + width / 2) / width;
    } else {
        dest_h = face_height;
        dest_w = (width * face_height + height / 2) / height;
    }
    if (dest_w < 1) dest_w = 1;
    if (dest_h < 1) dest_h = 1;
    *fit = (rmgui_rect_t){(step->advance - (int)dest_w) / 2,
        (face_height - (int)dest_h) / 2, (int)dest_w, (int)dest_h};
    return image;
}

/* Returns 1 when an image replaces the glyph, even if clipped or refused. */
static int paint_image(const font_state_t *state, rmgui_target_t *target, clip_t window,
                       const unsigned char *text, const rmgui_font_step_t *step,
                       int font_px, long long pen, long long top, int face_height, uint8_t alpha)
{
    rmgui_rect_t rect;
    const rmgui_fb_t *image = image_for_step(state, text, step, font_px, face_height, &rect);
    if (image == NULL)
        return 0;
    long long x = pen + rect.x, y = top + rect.y;
    if (x < INT_MIN / 2 || x > INT_MAX / 2 || y < INT_MIN / 2 || y > INT_MAX / 2 ||
        rect.w > INT_MAX / 2 || rect.h > INT_MAX / 2)
        return 1;
    rect.x = (int)x;
    rect.y = (int)y;
    rmgui_fb_composite_to(target, image, (rmgui_rect_t){0, 0, image->width, image->height},
        rect,
        (rmgui_rect_t){window.left, window.top, window.right - window.left,
                       window.bottom - window.top},
        rect, 0, NULL, rect, 0, (rmgui_color_t){255, 255, 255, alpha});
    return 1;
}

int rmgui__font_prepare_glyph(rmgui_font_t *font, rmgui_target_t *target,
    uint32_t index, int px)
{
    if (!font || !target || px < 1) return -1;
    font_state_t *state = (font_state_t *)(void *)font->bytes;
    if (!rmgui__font_has_face(&state->face) || index >= rmgui__font_glyph_limit(&state->face)) return -1;
    if (target->kind != RMGUI_TARGET_CPU &&
        rmgui_font_prepare_to(font, target, "", 0, px) != 0) return -1;
    if (target->kind != RMGUI_TARGET_CPU &&
        recorded_glyph(state, target, (uint16_t)index, px) != UINT32_MAX) return 0;
    const cached_glyph_t *g = glyph_get(state, (uint16_t)index, px);
    if (!g) { rmgui_target_refuse(target, "shaped glyph raster failure"); return -1; }
    if (target->kind == RMGUI_TARGET_CPU) return 0;
    const unsigned char *coverage = g->standalone;
    if (g->width && g->height && !coverage)
        coverage = atlas_pixels(&state->cache, &state->cache.bands[g->band], g->slot);
    uint32_t id = rmgui__target_glyph_capture(target, state->generation, (int)index, px,
        coverage, g->width, g->height, g->width, g->xoff, g->yoff);
    if (id == UINT32_MAX) return -1;
    ((cached_glyph_t *)g)->record = id;
    return 0;
}

int rmgui__font_glyph_ready(rmgui_font_t *font, const rmgui_target_t *target,
    uint32_t glyph, int px)
{
    if (!font || !target || px < 1 || glyph > UINT16_MAX) return 0;
    font_state_t *state = (font_state_t *)(void *)font->bytes;
    if (!rmgui__font_has_face(&state->face) || glyph >= rmgui__font_glyph_limit(&state->face)) return 0;
    if (target->kind != RMGUI_TARGET_CPU)
        return recorded_glyph(state, target, (uint16_t)glyph, px) != UINT32_MAX;
    return state->cache.glyphs != NULL &&
        index_find(&state->cache, (uint16_t)glyph, px) >= 0;
}

static size_t encode_codepoint(uint32_t cp, unsigned char bytes[4])
{
    if (cp < 128) { bytes[0] = (unsigned char)cp; return 1; }
    if (cp < 2048) {
        bytes[0] = (unsigned char)(192u | (cp >> 6));
        bytes[1] = (unsigned char)(128u | (cp & 63u)); return 2;
    }
    if (cp < 65536) {
        bytes[0] = (unsigned char)(224u | (cp >> 12));
        bytes[1] = (unsigned char)(128u | ((cp >> 6) & 63u));
        bytes[2] = (unsigned char)(128u | (cp & 63u)); return 3;
    }
    bytes[0] = (unsigned char)(240u | (cp >> 18));
    bytes[1] = (unsigned char)(128u | ((cp >> 12) & 63u));
    bytes[2] = (unsigned char)(128u | ((cp >> 6) & 63u));
    bytes[3] = (unsigned char)(128u | (cp & 63u)); return 4;
}

void rmgui__font_draw_glyph(rmgui_font_t *font, rmgui_target_t *target,
    rmgui_rect_t clip, int x, int y, uint32_t index, uint32_t cp, int px,
    int advance, rmgui_color_t color)
{
    if (!font || !target || px < 1 || !color.a || clip.w <= 0 || clip.h <= 0) return;
    font_state_t *state = (font_state_t *)(void *)font->bytes;
    if (!rmgui__font_has_face(&state->face) || index >= rmgui__font_glyph_limit(&state->face)) {
        rmgui_target_refuse(target, "invalid shaped glyph"); return;
    }
    clip_t window = {clip.x > 0 ? clip.x : 0, clip.y > 0 ? clip.y : 0,
        (long long)clip.x + clip.w < target->width ? clip.x + clip.w : target->width,
        (long long)clip.y + clip.h < target->height ? clip.y + clip.h : target->height};
    if (window.right <= window.left || window.bottom <= window.top) return;
    float scale = rmgui__font_face_scale(&state->face, (float)px);
    int height = rmgui__font_round_float((float)(state->face.ascent - state->face.descent) * scale);
    int ascent = rmgui__font_round_float((float)state->face.ascent * scale);
    long long top = (long long)y + (rmgui_font_line_height(px) - height) / 2;
    long long baseline = top + ascent;
    if (state->image && cp > 127) {
        unsigned char bytes[4];
        size_t span = encode_codepoint(cp, bytes);
        rmgui_font_step_t step = {0, span, 0, advance};
        if (paint_image(state, target, window, bytes, &step, px, x, top, height, color.a)) return;
    }
    if (target->kind == RMGUI_TARGET_CPU) {
        int slot = state->cache.glyphs ? index_find(&state->cache, (uint16_t)index, px) : -1;
        rmgui_fb_t *fb = target->destination.cpu;
        if (slot < 0 || !fb || !fb->pixels) {
            rmgui_target_refuse(target, "shaped glyph coverage not prepared"); return;
        }
        const cached_glyph_t *g = &state->cache.glyphs[slot];
        ink_t ink = {.color = color};
        if (g->width && g->height)
            glyph_blit(&state->cache, fb, g, (long long)x + g->xoff,
                baseline + g->yoff, window, &ink);
    } else {
        uint32_t id = recorded_glyph(state, target, (uint16_t)index, px);
        if (id == UINT32_MAX) {
            rmgui_target_refuse(target, "shaped glyph coverage not prepared"); return;
        }
        rmgui_draw_stream_t *stream = target->destination.record;
        const rmgui_draw_resource_t *g = &stream->resources[id];
        long long gx = (long long)x + g->xoff, gy = baseline + g->yoff;
        if (g->width && g->height && gx < window.right && gy < window.bottom &&
            gx + g->width > window.left && gy + g->height > window.top) {
            rmgui_draw_command_t *command = rmgui_target_command(target, RMGUI_CMD_GLYPH);
            if (!command) return;
            command->resource = id;
            command->rect = (rmgui_rect_t){(int)gx, (int)gy, g->width, g->height};
            command->clip = (rmgui_rect_t){window.left, window.top,
                window.right - window.left, window.bottom - window.top};
            memcpy(command->data + offsetof(rmgui_target_basic_args_t, color), &color, sizeof color);
            ++stream->glyph_placements;
        }
    }
}

