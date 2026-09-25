/* uifont.c — uifont family core: stb_truetype plumbing, shared state, the
 * bytes-in lifecycle and the retained owner protocol (#782).
 *
 * Responsibility: the single definitions of the shared family state (host
 * state, active-owner pointer, stb implementation) and the lifecycle rules —
 * face installation from caller-supplied bytes (borrowed, immutable, no path
 * search, no file I/O), the side-effect-free readiness query, the diagnostic
 * counter and the owner allocator/work-charge protocol. Repertoire, measure
 * and draw live in uifont_text.c / uifont_measure.c / uifont_draw.c and reach
 * this state only through uifont_internal.h. */
#include "font.h"
#include <limits.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* Must precede the first stb include (inside uifont_internal.h): the whole
 * stb implementation below gets internal linkage, so no stbtt_ symbol
 * leaves this unit or the archive. */
#define STBTT_STATIC
#include "font_internal.h"

/* The STBTT_* hooks and the implementation flag must precede the stb include;
 * the declaration section has already been pulled in once through
 * uifont_internal.h, so this include expands only the implementation
 * section, every function of it with internal linkage. */
static void *font_raster_copy(void *to, const void *from, size_t bytes);
static void *font_raster_zero(void *to, int value, size_t bytes);
#define STBTT_WORK(units) rmgui__font_raster_work(units)
#define STBTT_memcpy(to, from, bytes) font_raster_copy((to), (from), (bytes))
#define STBTT_memset(to, value, bytes) font_raster_zero((to), (value), (bytes))
#define STBTT_malloc(bytes, userdata) rmgui__font_raster_allocate((bytes), 0)
#define STBTT_free(allocation, userdata) rmgui__font_raster_release(allocation)

#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>

rmgui_font_state_t rmgui__font_host;
_Thread_local rmgui_font_owner_t *rmgui__font_owner_active;

float rmgui__font_face_scale(float pixel_height)
{
    return stbtt_ScaleForPixelHeight(&g_font.font, pixel_height);
}

void rmgui__font_face_vmetrics(int *ascent, int *descent, int *line_gap)
{
    stbtt_GetFontVMetrics(&g_font.font, ascent, descent, line_gap);
}

int rmgui__font_face_glyph_index(int codepoint)
{
    return stbtt_FindGlyphIndex(&g_font.font, codepoint);
}

void rmgui__font_face_hmetrics(int codepoint, int *advance, int *left_bearing)
{
    stbtt_GetCodepointHMetrics(&g_font.font, codepoint, advance,
                               left_bearing);
}

int rmgui__font_face_kern_advance(int codepoint, int next_codepoint)
{
    return stbtt_GetCodepointKernAdvance(&g_font.font, codepoint,
                                         next_codepoint);
}

void rmgui__font_face_bitmap_box(int codepoint, float scale_x, float scale_y,
                            int *x0, int *y0, int *x1, int *y1)
{
    stbtt_GetCodepointBitmapBox(&g_font.font, codepoint, scale_x, scale_y,
                                x0, y0, x1, y1);
}

void rmgui__font_face_render(unsigned char *out, int width, int height, int stride,
                        float scale_x, float scale_y, int codepoint)
{
    stbtt_MakeCodepointBitmap(&g_font.font, out, width, height, stride,
                              scale_x, scale_y, codepoint);
}

void rmgui__font_raster_work(size_t units)
{
    rmgui_font_owner_t *owner = rmgui__font_owner_active;
    if (owner) {
        if (units > owner->glyph_units_left)
            longjmp(owner->failure, 1);
        owner->glyph_units_left -= units;
        if (!owner->allocator.charge(owner->allocator.userdata, units))
            longjmp(owner->failure, 1);
    }
}

static void *font_raster_copy(void *to, const void *from, size_t bytes)
{
    if (!rmgui__font_owner_active)
        return memcpy(to, from, bytes);
    for (size_t offset = 0; offset < bytes;) {
        size_t count = bytes - offset;
        if (count > 4088)
            count = 4088;
        rmgui__font_raster_work(count + 8);
        memcpy((unsigned char *)to + offset,
               (const unsigned char *)from + offset, count);
        offset += count;
    }
    return to;
}

static void *font_raster_zero(void *to, int value, size_t bytes)
{
    if (!rmgui__font_owner_active)
        return memset(to, value, bytes);
    for (size_t offset = 0; offset < bytes;) {
        size_t count = bytes - offset;
        if (count > 4088)
            count = 4088;
        rmgui__font_raster_work(count + 8);
        memset((unsigned char *)to + offset, value, count);
        offset += count;
    }
    return to;
}

void *rmgui__font_raster_allocate(size_t bytes, int pixels)
{
    rmgui_font_owner_t *owner = rmgui__font_owner_active;
    if (!owner)
        return pixels ? calloc(bytes, 1) : malloc(bytes);
    /* Include list insertion and its eventual unlink/abort cleanup. */
    rmgui__font_raster_work(sizeof(rmgui_font_allocation_t) + 48);
    rmgui_font_allocation_t *block = bytes > SIZE_MAX - sizeof(*block) ? NULL :
        owner->allocator.allocate(owner->allocator.userdata,
                                  sizeof(*block) + bytes, pixels);
    if (!block)
        longjmp(owner->failure, 1);
    block->links.previous = NULL;
    block->links.next = owner->allocations;
    if (owner->allocations)
        owner->allocations->links.previous = block;
    owner->allocations = block;
    void *result = block + 1;
    if (pixels)
        font_raster_zero(result, 0, bytes);
    return result;
}

void rmgui__font_raster_release(void *allocation)
{
    if (!allocation)
        return;
    rmgui_font_owner_t *owner = rmgui__font_owner_active;
    if (!owner) {
        free(allocation);
        return;
    }
    rmgui_font_allocation_t *block = (rmgui_font_allocation_t *)allocation - 1;
    if (block->links.previous)
        block->links.previous->links.next = block->links.next;
    else
        owner->allocations = block->links.next;
    if (block->links.next)
        block->links.next->links.previous = block->links.previous;
    owner->allocator.release(owner->allocator.userdata, block);
}

void rmgui__font_owner_clear(rmgui_font_owner_t *owner)
{
    while (owner->allocations) {
        rmgui_font_allocation_t *block = owner->allocations;
        owner->allocations = block->links.next;
        owner->allocator.release(owner->allocator.userdata, block);
    }
    owner->state.glyph_count = 0;
    owner->state.standalone_bytes = 0;
}

int rmgui_font_init(const unsigned char *bytes, size_t length)
{
    if (bytes == NULL || length == 0)
        return 0;
    if (g_font.ready)
        return g_font.font_data == bytes &&
               g_font.font_length == length;
    if (length > RMGUI_FONT_MAX_STANDALONE_BYTES)
        return 0;
    int offset = stbtt_GetFontOffsetForIndex((unsigned char *)bytes, 0);
    if (offset < 0 ||
        !stbtt_InitFont(&g_font.font, (unsigned char *)bytes, offset))
        return 0;
    g_font.font_data = bytes;
    g_font.font_length = length;
    g_font.font_epoch = 1;
    g_font.lru_head = -1;
    g_font.lru_tail = -1;
    g_font.ready = 1;
    return 1;
}

int rmgui_font_is_ready(void)
{
    return g_font.ready;
}

void rmgui__font_diagnostic(const char *message, int size)
{
    (void)message;
    (void)size;
    ++g_font.diagnostic_count;
}

uint64_t rmgui_font_diagnostic_count(void)
{
    return g_font.diagnostic_count;
}

int rmgui__font_valid_size(int size)
{
    if (size > 0)
        return 1;
    rmgui__font_diagnostic("invalid final device-pixel size", size);
    return 0;
}

uint64_t rmgui_font_owner_create_units(void)
{
    return sizeof(rmgui_font_owner_t) + ((sizeof(rmgui_font_owner_t) + 4087) / 4088) * 8;
}

rmgui_font_owner_t *rmgui_font_owner_create(const rmgui_font_owner_allocator_t *allocator)
{
    if (!allocator || !allocator->allocate || !allocator->release ||
        !allocator->charge || rmgui__font_owner_active || !rmgui_font_is_ready() ||
        rmgui__font_host.font.cff.size)
        return NULL;
    rmgui_font_owner_t *owner =
        allocator->allocate(allocator->userdata, sizeof(*owner), 0);
    if (!owner)
        return NULL;
    for (size_t offset = 0; offset < sizeof(*owner);) {
        size_t bytes = sizeof(*owner) - offset;
        if (bytes > 4088)
            bytes = 4088;
        if (!allocator->charge(allocator->userdata, bytes + 8)) {
            allocator->release(allocator->userdata, owner);
            return NULL;
        }
        memset((unsigned char *)owner + offset, 0, bytes);
        offset += bytes;
    }
    owner->allocator = *allocator;
    owner->state.ready = 1;
    owner->state.font = rmgui__font_host.font;
    owner->state.font_data = rmgui__font_host.font_data;
    owner->state.font_length = rmgui__font_host.font_length;
    owner->state.font_epoch = rmgui__font_host.font_epoch;
    return owner;
}

void rmgui_font_owner_release(rmgui_font_owner_t *owner)
{
    if (!owner)
        return;
    rmgui__font_owner_clear(owner);
    owner->allocator.release(owner->allocator.userdata, owner);
}

uint64_t rmgui_font_owner_glyph_units(int pixel_size)
{
    if (pixel_size < 1 || pixel_size > 4096)
        return 0;
    return UINT64_C(262144) + UINT64_C(32) * pixel_size * pixel_size;
}

int rmgui_font_owner_next(rmgui_font_owner_t *owner, const char *text, size_t bytes,
                      int pixel_size, rmgui_font_owner_glyph_t *out)
{
    if (out)
        memset(out, 0, sizeof(*out));
    if (!owner || owner->failed || !out || (!text && bytes) ||
        pixel_size < 1 || pixel_size > 4096 || rmgui__font_owner_active)
        return -1;
    if (!bytes)
        return 0;
    owner->glyph_units_left = rmgui_font_owner_glyph_units(pixel_size);
    rmgui__font_owner_active = owner;
    if (setjmp(owner->failure)) {
        rmgui__font_owner_active = NULL;
        owner->failed = 1;
        memset(out, 0, sizeof(*out));
        rmgui__font_owner_clear(owner);
        return -1;
    }
    rmgui__font_raster_work(512);
    const unsigned char *input = (const unsigned char *)text;
    rmgui_font_decoded_t decoded = rmgui__font_decode(input, bytes);
    rmgui_font_glyph_t *glyph = rmgui__font_glyph(decoded.codepoint, pixel_size,
        RMGUI_FONT_STYLE_REGULAR, RMGUI_FONT_WEIGHT_REGULAR);
    if (!glyph)
        longjmp(owner->failure, 1);
    int ascent, descent, gap;
    stbtt_GetFontVMetrics(&g_font.font, &ascent, &descent, &gap);
    float scale = rmgui__font_scale(pixel_size);
    int height = rmgui__font_round_float((float)(ascent - descent) * scale);
    int baseline = (rmgui_font_line_height(pixel_size) - height) / 2 +
                   rmgui__font_round_float((float)ascent * scale);
    *out = (rmgui_font_owner_glyph_t){
        .pixels = glyph->standalone,
        .width = glyph->width, .height = glyph->height, .stride = glyph->stride,
        .xoff = glyph->xoff, .yoff = baseline + glyph->yoff,
        .advance = rmgui__font_advance_at(input, bytes, decoded, pixel_size),
        .span = decoded.span
    };
    rmgui__font_owner_active = NULL;
    return 1;
}
