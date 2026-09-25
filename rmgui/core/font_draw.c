/* uifont_draw.c — uifont family glyph cache and painters (#782).
 *
 * Responsibility: the bounded glyph cache (512 entries, four 512x256 atlas
 * pages, standalone storage with the 16 MiB oversize bound, LRU eviction and
 * the open-addressed glyph index), deterministic rasterization including the
 * supersample/downfilter policy and the tofu fallback, the alpha blending
 * painters behind rmgui_font_draw/rmgui_font_draw_scaled_clipped, and cache_reset.
 * Raster output, eviction order and error outcomes are byte-preserved from
 * the pre-split unit; all state lives in the shared family state (uifont.c)
 * accessed through uifont_internal.h. */
#include "font_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static uint64_t font_glyph_hash(unsigned int codepoint, int size,
                                  unsigned char style, uint16_t weight,
                                  unsigned char supersample)
{
    uint64_t hash = (uint64_t)codepoint * UINT64_C(11400714819323198485);
    hash ^= (uint32_t)size;
    hash *= UINT64_C(1099511628211);
    hash ^= (uint64_t)style << 32;
    hash ^= (uint64_t)weight << 40;
    hash ^= (uint64_t)supersample << 56;
    return hash;
}

static int font_glyph_key_equal(const rmgui_font_glyph_t *glyph,
                                  unsigned int codepoint, int size,
                                  unsigned char style, uint16_t weight,
                                  unsigned char supersample)
{
    return glyph->valid && glyph->codepoint == codepoint &&
           glyph->size == size && glyph->style == style &&
           glyph->weight == weight && glyph->supersample == supersample;
}

static void font_lru_remove(int index)
{
    rmgui_font_glyph_t *glyph = &g_font.glyphs[index];
    if (glyph->lru_previous >= 0)
        g_font.glyphs[glyph->lru_previous].lru_next = glyph->lru_next;
    else
        g_font.lru_head = glyph->lru_next;
    if (glyph->lru_next >= 0)
        g_font.glyphs[glyph->lru_next].lru_previous =
            glyph->lru_previous;
    else
        g_font.lru_tail = glyph->lru_previous;
    glyph->lru_previous = glyph->lru_next = -1;
}

static void font_lru_push_front(int index)
{
    rmgui_font_glyph_t *glyph = &g_font.glyphs[index];
    glyph->lru_previous = -1;
    glyph->lru_next = g_font.lru_head;
    if (g_font.lru_head >= 0)
        g_font.glyphs[g_font.lru_head].lru_previous = index;
    else
        g_font.lru_tail = index;
    g_font.lru_head = index;
}

static void font_lru_touch(int index)
{
    if (g_font.lru_head == index)
        return;
    font_lru_remove(index);
    font_lru_push_front(index);
}

static int font_glyph_index_lookup(unsigned int codepoint, int size,
                                     unsigned char style, uint16_t weight,
                                     unsigned char supersample)
{
    size_t mask = RMGUI_FONT_GLYPH_INDEX_CAP - 1u;
    size_t slot = (size_t)font_glyph_hash(codepoint, size, style, weight,
                                            supersample) & mask;
    for (size_t probe = 0; probe <= RMGUI_FONT_MAX_GLYPHS; ++probe) {
        rmgui__font_raster_work(12);
        uint16_t stored = g_font.glyph_index[slot];
        if (!stored)
            return -1;
        int index = (int)stored - 1;
        if (font_glyph_key_equal(&g_font.glyphs[index], codepoint, size,
                                   style, weight, supersample))
            return index;
        slot = (slot + 1u) & mask;
    }
    return -1;
}

static int font_glyph_index_insert(int index)
{
    const rmgui_font_glyph_t *glyph = &g_font.glyphs[index];
    size_t mask = RMGUI_FONT_GLYPH_INDEX_CAP - 1u;
    size_t slot = (size_t)font_glyph_hash(
        glyph->codepoint, glyph->size, glyph->style, glyph->weight,
        glyph->supersample) & mask;
    for (size_t probe = 0; probe <= RMGUI_FONT_MAX_GLYPHS; ++probe) {
        if (!g_font.glyph_index[slot]) {
            g_font.glyph_index[slot] = (uint16_t)(index + 1);
            return 1;
        }
        slot = (slot + 1u) & mask;
    }
    return 0;
}

static void font_glyph_index_delete(int index)
{
    size_t mask = RMGUI_FONT_GLYPH_INDEX_CAP - 1u;
    size_t hole = 0;
    int found = 0;
    for (size_t slot = 0; slot < RMGUI_FONT_GLYPH_INDEX_CAP; ++slot) {
        if (g_font.glyph_index[slot] == (uint16_t)(index + 1)) {
            hole = slot;
            found = 1;
            break;
        }
    }
    if (!found)
        return;
    size_t scan = (hole + 1u) & mask;
    for (size_t probe = 0; probe < RMGUI_FONT_GLYPH_INDEX_CAP; ++probe) {
        uint16_t stored = g_font.glyph_index[scan];
        if (!stored)
            break;
        const rmgui_font_glyph_t *glyph = &g_font.glyphs[stored - 1u];
        size_t home = (size_t)font_glyph_hash(
            glyph->codepoint, glyph->size, glyph->style, glyph->weight,
            glyph->supersample) & mask;
        size_t scan_distance = (scan - home) & mask;
        size_t hole_distance = (hole - home) & mask;
        if (hole_distance < scan_distance) {
            g_font.glyph_index[hole] = stored;
            hole = scan;
        }
        scan = (scan + 1u) & mask;
    }
    g_font.glyph_index[hole] = 0;
}

static int font_free_rect_add(unsigned char page, int x, int y,
                                int width, int height)
{
    if (width <= 0 || height <= 0)
        return 1;
    for (int pass = 0; pass < RMGUI_FONT_MAX_FREE_RECTS; ++pass) {
        int merged = 0;
        for (int i = 0; i < RMGUI_FONT_MAX_FREE_RECTS; ++i) {
            rmgui_font_free_rect_t *other = &g_font.free_rects[i];
            if (!other->valid || other->page != page)
                continue;
            if (other->y == y && other->h == height &&
                (other->x + other->w == x || x + width == other->x)) {
                int left = other->x < x ? other->x : x;
                width += other->w;
                x = left;
            } else if (other->x == x && other->w == width &&
                       (other->y + other->h == y ||
                        y + height == other->y)) {
                int top = other->y < y ? other->y : y;
                height += other->h;
                y = top;
            } else {
                continue;
            }
            other->valid = 0;
            --g_font.free_rect_count;
            merged = 1;
            break;
        }
        if (!merged)
            break;
    }
    for (int i = 0; i < RMGUI_FONT_MAX_FREE_RECTS; ++i) {
        if (!g_font.free_rects[i].valid) {
            g_font.free_rects[i] = (rmgui_font_free_rect_t){
                x, y, width, height, page, 1
            };
            ++g_font.free_rect_count;
            return 1;
        }
    }
    return 0;
}

static int font_atlas_place(rmgui_font_glyph_t *glyph)
{
    int padded_w = glyph->width + RMGUI_FONT_ATLAS_PAD;
    int padded_h = glyph->height + RMGUI_FONT_ATLAS_PAD;
    int best = -1;
    long long best_area = LLONG_MAX;
    for (int i = 0; i < RMGUI_FONT_MAX_FREE_RECTS; ++i) {
        const rmgui_font_free_rect_t *rect = &g_font.free_rects[i];
        if (!rect->valid || rect->w < padded_w || rect->h < padded_h)
            continue;
        int pieces = (rect->w > padded_w) + (rect->h > padded_h);
        if (g_font.free_rect_count - 1 + pieces >
            RMGUI_FONT_MAX_FREE_RECTS)
            continue;
        long long area = (long long)rect->w * rect->h;
        if (area < best_area ||
            (area == best_area &&
             (best < 0 || rect->page < g_font.free_rects[best].page ||
              (rect->page == g_font.free_rects[best].page &&
               (rect->y < g_font.free_rects[best].y ||
                (rect->y == g_font.free_rects[best].y &&
                 rect->x < g_font.free_rects[best].x)))))) {
            best = i;
            best_area = area;
        }
    }
    if (best < 0)
        return 0;
    rmgui_font_free_rect_t chosen = g_font.free_rects[best];
    g_font.free_rects[best].valid = 0;
    --g_font.free_rect_count;
    if (!font_free_rect_add(chosen.page, chosen.x + padded_w, chosen.y,
                              chosen.w - padded_w, padded_h) ||
        !font_free_rect_add(chosen.page, chosen.x, chosen.y + padded_h,
                              chosen.w, chosen.h - padded_h))
        return 0;
    glyph->page = chosen.page;
    glyph->atlas_x = chosen.x;
    glyph->atlas_y = chosen.y;
    glyph->allocation_w = padded_w;
    glyph->allocation_h = padded_h;
    glyph->stride = RMGUI_FONT_PAGE_W;
    unsigned char *pixels = g_font.pages[glyph->page].pixels +
        glyph->atlas_y * RMGUI_FONT_PAGE_W + glyph->atlas_x;
    for (int row = 0; row < padded_h; ++row)
        memset(pixels + (size_t)row * RMGUI_FONT_PAGE_W, 0, (size_t)padded_w);
    return 1;
}

static int font_add_page(int size)
{
    if (g_font.page_count >= RMGUI_FONT_MAX_PAGES)
        return -1;
    unsigned char *pixels =
        (unsigned char *)calloc((size_t)RMGUI_FONT_PAGE_W,
                                (size_t)RMGUI_FONT_PAGE_H);
    if (pixels == NULL) {
        rmgui__font_diagnostic("could not allocate glyph-atlas page", size);
        return -1;
    }
    int page = g_font.page_count;
    g_font.pages[page].pixels = pixels;
    if (!font_free_rect_add((unsigned char)page, 0, 0,
                              RMGUI_FONT_PAGE_W, RMGUI_FONT_PAGE_H)) {
        free(pixels);
        g_font.pages[page].pixels = NULL;
        return -1;
    }
    ++g_font.page_count;
    return page;
}

static void font_glyph_storage_release(rmgui_font_glyph_t *glyph)
{
    if (glyph->standalone) {
        size_t bytes = (size_t)glyph->width * (size_t)glyph->height;
        g_font.standalone_bytes -= bytes;
        free(glyph->standalone);
        glyph->standalone = NULL;
    } else if (glyph->page != UCHAR_MAX && glyph->allocation_w > 0 &&
               glyph->allocation_h > 0) {
        if (!font_free_rect_add(glyph->page, glyph->atlas_x, glyph->atlas_y,
                                  glyph->allocation_w,
                                  glyph->allocation_h))
            rmgui__font_diagnostic("glyph-atlas metadata exhausted", glyph->size);
    }
}

static void font_host_evict(int index)
{
    rmgui_font_glyph_t *glyph = &g_font.glyphs[index];
    if (!glyph->valid)
        return;
    font_glyph_index_delete(index);
    font_lru_remove(index);
    font_glyph_storage_release(glyph);
    memset(glyph, 0, sizeof(*glyph));
    --g_font.glyph_count;
}

static void font_cache_clear(void)
{
    for (int i = 0; i < RMGUI_FONT_MAX_GLYPHS; ++i)
        if (g_font.glyphs[i].valid)
            free(g_font.glyphs[i].standalone);
    for (int i = 0; i < g_font.page_count; ++i)
        free(g_font.pages[i].pixels);
    memset(g_font.pages, 0, sizeof(g_font.pages));
    memset(g_font.free_rects, 0, sizeof(g_font.free_rects));
    memset(g_font.glyphs, 0, sizeof(g_font.glyphs));
    memset(g_font.glyph_index, 0, sizeof(g_font.glyph_index));
    g_font.page_count = 0;
    g_font.free_rect_count = 0;
    g_font.glyph_count = 0;
    g_font.lru_head = -1;
    g_font.lru_tail = -1;
    g_font.standalone_bytes = 0;
}

void rmgui_font_cache_reset(void)
{
    font_cache_clear();
}

static int font_floor_half(int value)
{
    return value >= 0 ? value / 2 : -((1 - (long long)value) / 2);
}

static int font_ceil_half(int value)
{
    return value >= 0 ? (int)(((long long)value + 1) / 2) :
                        -(int)(-(long long)value / 2);
}

static void font_tofu_bitmap(unsigned char *bitmap, int width, int height,
                               int stride, int stroke)
{
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            rmgui__font_raster_work(16);
            if (row < stroke || row >= height - stroke ||
                col < stroke || col >= width - stroke)
                bitmap[row * stride + col] = 255;
        }
    }
}

static unsigned char *font_glyph_storage(rmgui_font_glyph_t *glyph, int size)
{
    size_t width = (size_t)glyph->width;
    size_t height = (size_t)glyph->height;
    if (height != 0 && width > SIZE_MAX / height) {
        rmgui__font_diagnostic("glyph bitmap dimensions overflow", size);
        return NULL;
    }
    size_t bytes = width * height;
    if (rmgui__font_owner_active) {
        glyph->standalone = rmgui__font_raster_allocate(bytes, 1);
        glyph->page = UCHAR_MAX;
        glyph->stride = glyph->width;
        g_font.standalone_bytes += bytes;
        return glyph->standalone;
    }

    if (glyph->width <= RMGUI_FONT_PAGE_W - RMGUI_FONT_ATLAS_PAD &&
        glyph->height <= RMGUI_FONT_PAGE_H - RMGUI_FONT_ATLAS_PAD) {
        if (font_atlas_place(glyph))
            return g_font.pages[glyph->page].pixels +
                   glyph->atlas_y * RMGUI_FONT_PAGE_W + glyph->atlas_x;
        if (g_font.page_count < RMGUI_FONT_MAX_PAGES) {
            if (font_add_page(size) >= 0 && font_atlas_place(glyph))
                return g_font.pages[glyph->page].pixels +
                       glyph->atlas_y * RMGUI_FONT_PAGE_W + glyph->atlas_x;
        }
        for (int evictions = 0;
             evictions < RMGUI_FONT_MAX_GLYPHS && g_font.lru_tail >= 0;
             ++evictions) {
            font_host_evict(g_font.lru_tail);
            if (font_atlas_place(glyph))
                return g_font.pages[glyph->page].pixels +
                       glyph->atlas_y * RMGUI_FONT_PAGE_W + glyph->atlas_x;
        }
        rmgui__font_diagnostic("could not place glyph in bounded atlas", size);
        return NULL;
    }

    if (bytes > RMGUI_FONT_MAX_STANDALONE_BYTES) {
        rmgui__font_diagnostic("oversize glyph exceeds bounded cache", size);
        return NULL;
    }
    for (int evictions = 0;
         bytes > RMGUI_FONT_MAX_STANDALONE_BYTES - g_font.standalone_bytes &&
         evictions < RMGUI_FONT_MAX_GLYPHS;
         ++evictions) {
        int victim = g_font.lru_tail;
        for (int scanned = 0; victim >= 0 && scanned < RMGUI_FONT_MAX_GLYPHS;
             ++scanned)
            if (g_font.glyphs[victim].standalone)
                break;
            else
                victim = g_font.glyphs[victim].lru_previous;
        if (victim < 0)
            break;
        font_host_evict(victim);
    }
    if (bytes > RMGUI_FONT_MAX_STANDALONE_BYTES - g_font.standalone_bytes) {
        rmgui__font_diagnostic("standalone glyph cache is full", size);
        return NULL;
    }
    glyph->standalone = (unsigned char *)calloc(bytes, 1);
    if (glyph->standalone == NULL) {
        rmgui__font_diagnostic("could not allocate oversize glyph", size);
        return NULL;
    }
    g_font.standalone_bytes += bytes;
    glyph->page = UCHAR_MAX;
    glyph->stride = glyph->width;
    return glyph->standalone;
}

static void font_glyph_box(unsigned int face_codepoint, int tofu, int size,
                             int supersample, int *x0, int *y0,
                             int *x1, int *y1)
{
    int factor = supersample ? RMGUI_FONT_SUPERSAMPLE_SCALE : 1;
    if (tofu) {
        int advance = rmgui__font_codepoint_advance(face_codepoint, size);
        *x0 = factor;
        *x1 = advance * factor - factor;
        if (*x1 <= *x0)
            *x1 = *x0 + 1;
        *y0 = -size * factor + factor;
        *y1 = -factor;
        if (*y1 <= *y0)
            *y1 = *y0 + 1;
    } else {
        float scale = rmgui__font_face_scale((float)size * factor);
        rmgui__font_face_bitmap_box((int)face_codepoint, scale, scale,
                               x0, y0, x1, y1);
    }
}

static int font_render_glyph(rmgui_font_glyph_t *glyph,
                               unsigned int face_codepoint, int tofu,
                               int high_x0, int high_y0,
                               int high_x1, int high_y1,
                               unsigned char *bitmap)
{
    int factor = glyph->supersample ? RMGUI_FONT_SUPERSAMPLE_SCALE : 1;
    int high_width = high_x1 - high_x0;
    int high_height = high_y1 - high_y0;
    if (factor == 1) {
        if (tofu) {
            font_tofu_bitmap(bitmap, glyph->width, glyph->height,
                               glyph->stride, 1);
        } else {
            float scale = rmgui__font_scale(glyph->size);
            rmgui__font_face_render(bitmap, glyph->width, glyph->height,
                               glyph->stride, scale, scale,
                               (int)face_codepoint);
        }
        return 1;
    }

    size_t high_bytes = (size_t)high_width * (size_t)high_height;
    unsigned char *high = rmgui__font_raster_allocate(high_bytes, 1);
    if (high == NULL) {
        rmgui__font_diagnostic("could not allocate supersample buffer",
                          glyph->size);
        return 0;
    }
    if (tofu) {
        font_tofu_bitmap(high, high_width, high_height, high_width, factor);
    } else {
        float scale = rmgui__font_face_scale((float)glyph->size * factor);
        rmgui__font_face_render(high, high_width, high_height, high_width,
                           scale, scale, (int)face_codepoint);
    }
    for (int row = 0; row < glyph->height; ++row) {
        for (int col = 0; col < glyph->width; ++col) {
            rmgui__font_raster_work(128);
            int sum = 0;
            for (int sy = 0; sy < factor; ++sy) {
                int source_y =
                    (glyph->yoff + row) * factor + sy - high_y0;
                for (int sx = 0; sx < factor; ++sx) {
                    int source_x =
                        (glyph->xoff + col) * factor + sx - high_x0;
                    if (source_x >= 0 && source_x < high_width &&
                        source_y >= 0 && source_y < high_height)
                        sum += high[source_y * high_width + source_x];
                }
            }
            bitmap[row * glyph->stride + col] =
                (unsigned char)((sum + factor * factor / 2) /
                                (factor * factor));
        }
    }
    rmgui__font_raster_release(high);
    return 1;
}

rmgui_font_glyph_t *rmgui__font_glyph(unsigned int codepoint, int size,
                             unsigned char style, uint16_t weight)
{
    unsigned char supersample = size < RMGUI_FONT_SUPERSAMPLE_BELOW;
    if (rmgui__font_owner_active) {
        for (int i = 0; i < g_font.glyph_count; ++i) {
            rmgui__font_raster_work(12);
            rmgui_font_glyph_t *cached = &g_font.glyphs[i];
            if (font_glyph_key_equal(cached, codepoint, size, style, weight,
                                       supersample))
                return cached;
        }
        if (g_font.glyph_count >= RMGUI_FONT_MAX_GLYPHS)
            longjmp(rmgui__font_owner_active->failure, 1);
    } else {
        int cached = font_glyph_index_lookup(codepoint, size, style, weight,
                                               supersample);
        if (cached >= 0) {
            font_lru_touch(cached);
            return &g_font.glyphs[cached];
        }
        if (g_font.glyph_count >= RMGUI_FONT_MAX_GLYPHS)
            font_host_evict(g_font.lru_tail);
    }

    unsigned int face_codepoint = rmgui__font_face_codepoint(codepoint);
    int tofu = face_codepoint == 0;
    int high_x0 = 0;
    int high_y0 = 0;
    int high_x1 = 0;
    int high_y1 = 0;
    font_glyph_box(face_codepoint, tofu, size, supersample,
                     &high_x0, &high_y0, &high_x1, &high_y1);

    int x0 = supersample ? font_floor_half(high_x0) : high_x0;
    int y0 = supersample ? font_floor_half(high_y0) : high_y0;
    int x1 = supersample ? font_ceil_half(high_x1) : high_x1;
    int y1 = supersample ? font_ceil_half(high_y1) : high_y1;
    long long width = (long long)x1 - x0;
    long long height = (long long)y1 - y0;
    if (width < 0 || height < 0 || width > INT_MAX || height > INT_MAX) {
        rmgui__font_diagnostic("invalid glyph bitmap dimensions", size);
        return NULL;
    }

    rmgui_font_glyph_t candidate;
    memset(&candidate, 0, sizeof(candidate));
    candidate.codepoint = codepoint;
    candidate.size = size;
    candidate.style = style;
    candidate.weight = weight;
    candidate.supersample = supersample;
    candidate.page = UCHAR_MAX;
    candidate.width = (int)width;
    candidate.height = (int)height;
    candidate.xoff = x0;
    candidate.yoff = y0;
    candidate.lru_previous = candidate.lru_next = -1;
    candidate.valid = 1;

    unsigned char *bitmap = NULL;
    if (candidate.width > 0 && candidate.height > 0) {
        bitmap = font_glyph_storage(&candidate, size);
        if (bitmap == NULL)
            return NULL;
        if (!font_render_glyph(&candidate, face_codepoint, tofu,
                                 high_x0, high_y0, high_x1, high_y1, bitmap)) {
            if (rmgui__font_owner_active) {
                g_font.standalone_bytes -=
                    (size_t)candidate.width * (size_t)candidate.height;
                rmgui__font_raster_release(candidate.standalone);
            } else {
                font_glyph_storage_release(&candidate);
            }
            return NULL;
        }
    }

    if (rmgui__font_owner_active) {
        rmgui_font_glyph_t *glyph = &g_font.glyphs[g_font.glyph_count++];
        *glyph = candidate;
        return glyph;
    }
    int index = -1;
    for (int i = 0; i < RMGUI_FONT_MAX_GLYPHS; ++i) {
        if (!g_font.glyphs[i].valid) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        font_glyph_storage_release(&candidate);
        return NULL;
    }
    g_font.glyphs[index] = candidate;
    if (!font_glyph_index_insert(index)) {
        font_glyph_storage_release(&g_font.glyphs[index]);
        memset(&g_font.glyphs[index], 0, sizeof(g_font.glyphs[index]));
        return NULL;
    }
    ++g_font.glyph_count;
    font_lru_push_front(index);
    return &g_font.glyphs[index];
}

static uint8_t font_blend_channel(uint8_t src, uint8_t dst, uint8_t alpha)
{
    int value = (int)alpha * (int)src +
                (255 - (int)alpha) * (int)dst + 127;
    return (uint8_t)(value / 255);
}

static void font_blend_pixel(rmgui_fb_t *fb, long long x, long long y,
                               long long clip_left, long long clip_top,
                               long long clip_right, long long clip_bottom,
                               uint8_t r, uint8_t g, uint8_t b, uint8_t alpha)
{
    if (x < clip_left || y < clip_top || x >= clip_right ||
        y >= clip_bottom || x < 0 || y < 0 ||
        x >= fb->width || y >= fb->height || alpha == 0)
        return;
    size_t base = ((size_t)y * (size_t)fb->width + (size_t)x) *
                  (size_t)RMGUI_FB_BYTES_PER_PIXEL;
    fb->pixels[base + 0] = font_blend_channel(r, fb->pixels[base + 0], alpha);
    fb->pixels[base + 1] = font_blend_channel(g, fb->pixels[base + 1], alpha);
    fb->pixels[base + 2] = font_blend_channel(b, fb->pixels[base + 2], alpha);
    uint8_t dst_alpha = fb->pixels[base + 3];
    int out_alpha = (int)alpha +
                    ((int)dst_alpha * (255 - (int)alpha) + 127) / 255;
    fb->pixels[base + 3] = (uint8_t)(out_alpha > 255 ? 255 : out_alpha);
}

static void font_draw_final_clipped(
    rmgui_fb_t *fb, int x, int y, const char *text, int pixel_size,
    long long clip_left, long long clip_top,
    long long clip_right, long long clip_bottom,
    uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    if (fb == NULL || fb->pixels == NULL || text == NULL || a == 0 ||
        clip_right <= clip_left || clip_bottom <= clip_top ||
        !rmgui__font_valid_size(pixel_size) || !rmgui_font_is_ready())
        return;

    int framebuffer_scale = RMGUI_FB_SCALE(fb);
    int ascent_units = 0;
    int descent_units = 0;
    int line_gap = 0;
    rmgui__font_face_vmetrics(&ascent_units, &descent_units, &line_gap);
    (void)line_gap;
    float scale = rmgui__font_scale(pixel_size);
    int face_height = rmgui__font_round_float((float)(ascent_units - descent_units) * scale);
    int top_pad = (rmgui_font_line_height(pixel_size) - face_height) / 2;
    long long baseline =
        (long long)y * framebuffer_scale + top_pad +
        rmgui__font_round_float((float)ascent_units * scale);
    long long pen = (long long)x * framebuffer_scale;
    size_t len = strlen(text);
    const unsigned char *bytes = (const unsigned char *)text;

    size_t offset = 0;
    while (offset < len) {
        rmgui_font_decoded_t current = rmgui__font_decode(bytes + offset, len - offset);
        rmgui_font_glyph_t *glyph =
            rmgui__font_glyph(current.codepoint, pixel_size, RMGUI_FONT_STYLE_REGULAR,
                         RMGUI_FONT_WEIGHT_REGULAR);
        if (glyph != NULL && glyph->width > 0 && glyph->height > 0) {
            long long dst_x = pen + glyph->xoff;
            long long dst_y = baseline + glyph->yoff;
            const unsigned char *pixels =
                glyph->standalone != NULL ?
                glyph->standalone :
                g_font.pages[glyph->page].pixels +
                glyph->atlas_y * RMGUI_FONT_PAGE_W + glyph->atlas_x;
            for (int row = 0; row < glyph->height; ++row) {
                const unsigned char *src =
                    pixels + (size_t)row * (size_t)glyph->stride;
                for (int col = 0; col < glyph->width; ++col) {
                    uint8_t alpha =
                        (uint8_t)(((int)src[col] * (int)a + 127) / 255);
                    font_blend_pixel(
                        fb, dst_x + col, dst_y + row,
                        clip_left, clip_top, clip_right, clip_bottom,
                        r, g, b, alpha);
                }
            }
        }
        int advance = rmgui__font_advance_at(bytes + offset, len - offset,
                                        current, pixel_size);
        if (pen > LLONG_MAX - advance)
            break;
        pen += advance;
        offset += current.span;
    }
}

void rmgui_font_draw(rmgui_fb_t *fb, int x, int y, const char *text,
                 int pixel_size, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    long long clip_right = fb != NULL ? fb->width : 0;
    long long clip_bottom = fb != NULL ? fb->height : 0;

    font_draw_final_clipped(fb, x, y, text, pixel_size, 0, 0,
                              clip_right, clip_bottom, r, g, b, a);
}

void rmgui_font_draw_scaled_clipped(
    rmgui_fb_t *fb, int x, int y, const char *text, int pixel_size,
    double scale, int clip_x, int clip_y, int clip_w, int clip_h,
    uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
    int scaled_size;
    int framebuffer_scale;
    long long clip_left;
    long long clip_top;
    long long clip_right;
    long long clip_bottom;

    if (fb == NULL || clip_w <= 0 || clip_h <= 0)
        return;
    scaled_size = rmgui__font_scaled_px(pixel_size, scale);
    if (scaled_size <= 0)
        return;
    framebuffer_scale = RMGUI_FB_SCALE(fb);
    clip_left = (long long)clip_x * framebuffer_scale;
    clip_top = (long long)clip_y * framebuffer_scale;
    clip_right =
        ((long long)clip_x + (long long)clip_w) * framebuffer_scale;
    clip_bottom =
        ((long long)clip_y + (long long)clip_h) * framebuffer_scale;
    font_draw_final_clipped(
        fb, x, y, text, scaled_size,
        clip_left, clip_top, clip_right, clip_bottom, r, g, b, a);
}
