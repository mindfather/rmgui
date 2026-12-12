#include "draw_target.h"
#include "mask.h"
#include "target_glyph_internal.h"
#include "target_source_internal.h"
#include "target_substream_internal.h"

#include <limits.h>
#include <string.h>

_Static_assert(sizeof(rmgui_draw_command_t) == 64, "command size");
_Static_assert(sizeof(rmgui_target_basic_args_t) == 24, "basic args");
_Static_assert(sizeof(rmgui_target_aa_args_t) == 24, "AA args");
_Static_assert(sizeof(rmgui_target_blit_args_t) == 24, "blit args");
/* Streams hash and compare resources as raw bytes: no padding may exist. */
_Static_assert(sizeof(rmgui_draw_resource_t) == 4 * sizeof(uint64_t) +
    4 * sizeof(void *) + 8 * sizeof(int), "resource has no padding");
_Static_assert(sizeof(rmgui_resource_kind_t) == sizeof(int), "resource kind is an int");

static void fail(rmgui_draw_stream_t *s, rmgui_target_status_t status,
                 const char *operation)
{
    if (s != NULL && s->status == RMGUI_TARGET_OK) {
        s->status = status;
        s->operation = operation;
    }
}

static rmgui_draw_stream_t *active(rmgui_target_t *t)
{
    if (t == NULL || t->kind != RMGUI_TARGET_RECORD)
        return NULL;
    rmgui_draw_stream_t *s = t->destination.record;
    if (s == NULL)
        return NULL;
    if (s->phase != 0)
        fail(s, RMGUI_TARGET_STATE, "record after finish");
    return s->phase == 0 && s->status == RMGUI_TARGET_OK ? s : NULL;
}

static uint64_t rotate(uint64_t value, int bits)
{
    return (value << bits) | (value >> (64 - bits));
}

static uint64_t load64(const unsigned char *p)
{
    uint64_t value;
    memcpy(&value, p, sizeof value);
    return value;
}

enum { HASH_P1 = 0, HASH_P2, HASH_P3, HASH_P4, HASH_P5 };
static const uint64_t hash_prime[5] = {
    UINT64_C(0x9E3779B185EBCA87), UINT64_C(0xC2B2AE3D27D4EB4F),
    UINT64_C(0x165667B19E3779F9), UINT64_C(0x85EBCA77C2B2AE63),
    UINT64_C(0x27D4EB2F165667C5)
};

static uint64_t hash_round(uint64_t accumulator, uint64_t lane)
{
    return rotate(accumulator + lane * hash_prime[HASH_P2], 31) * hash_prime[HASH_P1];
}

/* Process-local 64-bit content hash (xxHash64 rounds over native-order
 * words): four independent lanes keep pinned-source checks memory bound. */
uint64_t rmgui__target_content_hash(const void *bytes, size_t count)
{
    const unsigned char *p = bytes;
    size_t left = count;
    uint64_t hash;
    if (left >= 32) {
        uint64_t v[4] = {hash_prime[HASH_P1] + hash_prime[HASH_P2],
            hash_prime[HASH_P2], 0, 0 - hash_prime[HASH_P1]};
        for (; left >= 32; p += 32, left -= 32) {
            v[0] = hash_round(v[0], load64(p));
            v[1] = hash_round(v[1], load64(p + 8));
            v[2] = hash_round(v[2], load64(p + 16));
            v[3] = hash_round(v[3], load64(p + 24));
        }
        hash = rotate(v[0], 1) + rotate(v[1], 7) + rotate(v[2], 12) + rotate(v[3], 18);
        for (int i = 0; i < 4; ++i)
            hash = (hash ^ hash_round(0, v[i])) * hash_prime[HASH_P1] + hash_prime[HASH_P4];
    } else {
        hash = hash_prime[HASH_P5];
    }
    hash += (uint64_t)count;
    for (; left >= 8; p += 8, left -= 8)
        hash = rotate(hash ^ hash_round(0, load64(p)), 27) * hash_prime[HASH_P1] +
            hash_prime[HASH_P4];
    for (; left > 0; ++p, --left)
        hash = rotate(hash ^ (uint64_t)*p * hash_prime[HASH_P5], 11) * hash_prime[HASH_P1];
    hash ^= hash >> 33;
    hash *= hash_prime[HASH_P2];
    hash ^= hash >> 29;
    hash *= hash_prime[HASH_P3];
    return hash ^ (hash >> 32);
}

uint64_t rmgui__target_pinned_hash(const rmgui_draw_resource_t *r,
    const void *bytes, size_t *hashed_bytes)
{
    if (!rmgui__target_verify_pixels(r))
        return 0;
    if (hashed_bytes)
        *hashed_bytes=r->bytes>SIZE_MAX-*hashed_bytes ? SIZE_MAX : *hashed_bytes+r->bytes;
    return rmgui__target_content_hash(bytes, r->bytes);
}

/* The unoccupied tail of the resource arena can hold an index while
 * recording. It never reduces capacity: when the live prefix reaches the
 * tail, glyph lookup simply scans again. No part of the index is a resource
 * or included in the sealed stream. */
typedef struct {
    uintptr_t owner, arena;
    size_t capacity;
    uint32_t indexed, entries;
} glyph_index_t;

enum { GLYPH_INDEX_START = 16, GLYPH_INDEX_MIN_ARENA = 128, GLYPH_INDEX_MAX_SLOTS = 16384 };

static _Thread_local rmgui__target_glyph_probes_t *glyph_probes;

rmgui__target_glyph_probes_t *rmgui__target_glyph_probe_scope(
    rmgui__target_glyph_probes_t *probes)
{
    rmgui__target_glyph_probes_t *previous = glyph_probes;
    glyph_probes = probes;
    return previous;
}

static int glyph_index_overlaps(const void *a, size_t an, const void *b, size_t bn)
{
    uintptr_t x = (uintptr_t)a, y = (uintptr_t)b;
    return an && bn && (x <= y ? y - x < an : x - y < bn);
}

static unsigned char *glyph_index_storage(const rmgui_draw_stream_t *s, size_t *slots)
{
    if (s->resource_capacity < GLYPH_INDEX_MIN_ARENA || s->resources == NULL ||
        s->resource_capacity > SIZE_MAX / sizeof *s->resources ||
        s->command_capacity > SIZE_MAX / sizeof *s->commands)
        return NULL;
    size_t count = GLYPH_INDEX_MAX_SLOTS;
    while (count / 2 > s->resource_capacity)
        count /= 2;
    size_t bytes = sizeof(glyph_index_t) + count * sizeof(uint32_t);
    size_t reserve = (bytes + sizeof *s->resources - 1) / sizeof *s->resources;
    size_t first = s->resource_capacity - reserve;
    if (s->resource_count > first)
        return NULL;
    unsigned char *storage = (unsigned char *)(s->resources + first);
    /* Don't borrow the tail when another arena in this recording owns it. */
    if (glyph_index_overlaps(storage, bytes, s->commands,
            s->command_capacity * sizeof *s->commands) ||
        glyph_index_overlaps(storage, bytes, s->payload, s->payload_capacity) ||
        glyph_index_overlaps(storage, bytes, s, sizeof *s))
        return NULL;
    *slots = count;
    return storage;
}

static void glyph_index_reset(rmgui_draw_stream_t *s)
{
    size_t slots;
    unsigned char *storage = glyph_index_storage(s, &slots);
    if (storage == NULL)
        return;
    glyph_index_t index = {
        .owner = (uintptr_t)s, .arena = (uintptr_t)s->resources,
        .capacity = s->resource_capacity
    };
    memcpy(storage, &index, sizeof index);
}

rmgui_target_t rmgui_target_cpu(rmgui_fb_t *fb)
{
    rmgui_target_t t = {0};
    t.kind = RMGUI_TARGET_CPU;
    t.width = fb != NULL ? fb->width : 0;
    t.height = fb != NULL ? fb->height : 0;
    t.destination.cpu = fb;
    return t;
}

rmgui_target_t rmgui_target_record(rmgui_draw_stream_t *s, int w, int h)
{
    rmgui_target_t t = {0};
    t.kind = RMGUI_TARGET_RECORD;
    t.width = w;
    t.height = h;
    t.destination.record = s;
    if (s != NULL) {
        s->width = w;
        s->height = h;
    }
    if (w < 0 || h < 0 || s == NULL ||
        (s->command_capacity != 0 && s->commands == NULL) ||
        (s->payload_capacity != 0 && s->payload == NULL) ||
        (s->resource_capacity != 0 && s->resources == NULL) ||
        s->command_capacity > SIZE_MAX / sizeof *s->commands ||
        s->resource_capacity > SIZE_MAX / sizeof *s->resources ||
        (s != NULL && s->payload_capacity > UINT32_MAX))
        fail(s, RMGUI_TARGET_INVALID, "target storage");
    else if (s->resource_count != 0 && s->phase == 0 && s->status == RMGUI_TARGET_OK)
        glyph_index_reset(s);
    return t;
}

void rmgui_target_refuse(rmgui_target_t *t, const char *operation)
{
    if (t != NULL && t->kind == RMGUI_TARGET_RECORD)
        fail(t->destination.record, RMGUI_TARGET_REFUSED, operation);
}

rmgui_draw_command_t *rmgui_target_command(rmgui_target_t *t,
                                           rmgui_target_op_t op)
{
    rmgui_draw_stream_t *s = active(t);
    if (s == NULL)
        return NULL;
    if (s->command_count == s->command_capacity) {
        fail(s, RMGUI_TARGET_CAPACITY, "command capacity");
        return NULL;
    }
    rmgui_draw_command_t *c = &s->commands[s->command_count++];
    memset(c, 0, sizeof *c);
    c->op = (uint16_t)op;
    c->resource = UINT32_MAX;
    c->clip = (rmgui_rect_t){0, 0, t->width, t->height};
    return c;
}

size_t rmgui_target_payload(rmgui_target_t *t, const void *bytes,
                            size_t size, size_t alignment)
{
    rmgui_draw_stream_t *s = active(t);
    if (s == NULL)
        return SIZE_MAX;
    if (alignment == 0 || (alignment & (alignment - 1)) != 0 ||
        s->payload_bytes > SIZE_MAX - (alignment - 1)) {
        fail(s, RMGUI_TARGET_INVALID, "payload alignment");
        return SIZE_MAX;
    }
    size_t padding = (alignment - (((uintptr_t)s->payload + s->payload_bytes) &
                                   (alignment - 1))) & (alignment - 1);
    size_t at = s->payload_bytes + padding;
    if (at > s->payload_capacity || size > s->payload_capacity - at) {
        fail(s, RMGUI_TARGET_CAPACITY, "payload capacity");
        return SIZE_MAX;
    }
    if (size != 0) {
        if (bytes != NULL)
            memcpy(s->payload + at, bytes, size);
        else
            memset(s->payload + at, 0, size);
    }
    s->payload_bytes = at + size;
    return at;
}

static uint32_t resource(rmgui_draw_stream_t *s, rmgui_draw_resource_t value)
{
    if (s->resource_count == s->resource_capacity ||
        s->resource_count >= UINT32_MAX) {
        fail(s, RMGUI_TARGET_CAPACITY, "resource capacity");
        return UINT32_MAX;
    }
    /* The first append also covers a caller replacing an empty record
     * in place while reusing its backing arenas. */
    if (s->resource_count == 0)
        glyph_index_reset(s);
    uint32_t id = (uint32_t)s->resource_count++;
    s->resources[id] = value;
    return id;
}

static const char *child_tree(const rmgui_draw_stream_t *stream,
    const rmgui_draw_stream_t **ancestors, unsigned depth)
{
    if (stream == NULL)
        return "layer child state";
    for (unsigned i = 0; i < depth; ++i)
        if (ancestors[i] == stream)
            return "layer substream cycle";
    if (depth == RMGUI_TARGET_LAYER_DEPTH_MAX)
        return "layer substream depth";
    if (stream->status != RMGUI_TARGET_OK || stream->phase != 1 ||
        stream->resource_count > stream->resource_capacity ||
        (stream->resource_count != 0 && stream->resources == NULL))
        return "layer child state";
    ancestors[depth] = stream;
    for (size_t i = 0; i < stream->resource_count; ++i) {
        const rmgui_draw_resource_t *entry = &stream->resources[i];
        if (entry->kind == RMGUI_RESOURCE_SUBSTREAM) {
            const char *error = child_tree(entry->borrowed, ancestors, depth + 1);
            if (error != NULL)
                return error;
        }
    }
    return NULL;
}

uint32_t rmgui__target_substream(rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_draw_resource_t *entry)
{
    rmgui_draw_stream_t *stream = active(parent);
    if (stream == NULL)
        return UINT32_MAX;
    if (child == NULL || child->kind != RMGUI_TARGET_RECORD ||
        child->destination.record == NULL) {
        fail(stream, RMGUI_TARGET_REFUSED, "layer child state");
        return UINT32_MAX;
    }
    rmgui_draw_stream_t *substream = child->destination.record;
    if (substream == stream) {
        fail(stream, RMGUI_TARGET_REFUSED, "layer substream cycle");
        return UINT32_MAX;
    }
    if (stream->resource_count >= stream->resource_capacity ||
        stream->resource_count >= UINT32_MAX) {
        fail(stream, RMGUI_TARGET_CAPACITY, "layer resource capacity");
        return UINT32_MAX;
    }
    if (child->width != substream->width || child->height != substream->height ||
        child->width < 0 || child->height < 0 ||
        (child->width != 0 &&
         (size_t)child->height > SIZE_MAX / (size_t)child->width / 4)) {
        fail(stream, RMGUI_TARGET_REFUSED, "substream extent");
        return UINT32_MAX;
    }
    if (substream->phase == 0 && rmgui_target_finish(substream) != RMGUI_TARGET_OK) {
        fail(stream, RMGUI_TARGET_REFUSED, "layer child state");
        return UINT32_MAX;
    }
    const rmgui_draw_stream_t *ancestors[RMGUI_TARGET_LAYER_DEPTH_MAX];
    ancestors[0] = stream;
    const char *error = child_tree(substream, ancestors, 1);
    if (error != NULL) {
        fail(stream, RMGUI_TARGET_REFUSED, error);
        return UINT32_MAX;
    }
    if (stream->resource_count == 0)
        glyph_index_reset(stream);
    *entry = (rmgui_draw_resource_t){0};
    entry->kind = RMGUI_RESOURCE_SUBSTREAM;
    entry->borrowed = substream;
    entry->width = child->width;
    entry->height = child->height;
    return (uint32_t)stream->resource_count;
}

static int dimensions(int w, int h, size_t channels, size_t *bytes)
{
    if (w < 0 || h < 0 || (w != 0 && (size_t)h > SIZE_MAX / (size_t)w / channels))
        return 0;
    *bytes = (size_t)w * (size_t)h * channels;
    return 1;
}

static int source_bytes(rmgui_draw_stream_t *s, const rmgui_fb_t *src, size_t *bytes)
{
    if (src != NULL && dimensions(src->width, src->height, 4, bytes) &&
        (*bytes == 0 || src->pixels != NULL))
        return 1;
    fail(s, RMGUI_TARGET_INVALID, "source framebuffer");
    return 0;
}

static int mask_bytes(rmgui_draw_stream_t *s, const rmgui_mask_t *mask, size_t *bytes)
{
    if (mask != NULL && dimensions(mask->width, mask->height, 1, bytes) &&
        (*bytes == 0 || mask->coverage != NULL))
        return 1;
    fail(s, RMGUI_TARGET_INVALID, "source mask");
    return 0;
}

static uint32_t pin(rmgui_draw_stream_t *s, rmgui_resource_kind_t kind,
    const void *source, const unsigned char *pixels, int w, int h, size_t bytes,
    const rmgui_source_stamp_t *stamp, int owned)
{
    rmgui_draw_resource_t r = {0};
    r.kind = kind;
    r.borrowed = source;
    r.identity = (uint64_t)(uintptr_t)pixels;
    r.width = w;
    r.height = h;
    r.bytes = bytes;
    r.offset = (size_t)owned;
    r.hash = rmgui__target_pinned_hash(&r, pixels, NULL);
    if (stamp != NULL) {
        r.stamp = stamp;
        r.source_identity = stamp->identity;
        r.generation = stamp->generation;
    }
    return resource(s, r);
}

uint32_t rmgui_target_source(rmgui_target_t *t, const rmgui_fb_t *src,
    int snapshot)
{
    rmgui_draw_stream_t *s = active(t);
    size_t bytes;
    if (s == NULL || !source_bytes(s, src, &bytes))
        return UINT32_MAX;
    for (size_t i = 0; i < s->resource_count; ++i)
        if ((s->resources[i].kind == RMGUI_RESOURCE_CAPTURE_RGBA ||
             (!snapshot && s->resources[i].kind == RMGUI_RESOURCE_PINNED_RGBA)) &&
            s->resources[i].borrowed == src)
            return (uint32_t)i;
    if (!snapshot)
        return pin(s, RMGUI_RESOURCE_PINNED_RGBA, src, src->pixels,
            src->width, src->height, bytes, NULL, 0);

    size_t offset = rmgui_target_payload(t, src->pixels, bytes, 1);
    if (offset == SIZE_MAX)
        return UINT32_MAX;
    return resource(s, (rmgui_draw_resource_t){.kind = RMGUI_RESOURCE_SNAPSHOT_RGBA,
        .width = src->width, .height = src->height, .bytes = bytes, .offset = offset});
}

void rmgui_capture_to(rmgui_target_t *t, rmgui_rect_t rect, rmgui_fb_t *out)
{
    size_t bytes;
    if (t == NULL)
        return;
    if (out == NULL || rect.w < 0 || rect.h < 0 ||
        out->width != rect.w || out->height != rect.h ||
        !dimensions(rect.w, rect.h, 4, &bytes) ||
        (bytes != 0 && out->pixels == NULL)) {
        if (t->kind == RMGUI_TARGET_RECORD)
            fail(t->destination.record, RMGUI_TARGET_INVALID, "capture output");
        return;
    }
    if (t->kind == RMGUI_TARGET_CPU) {
        const rmgui_fb_t *src = t->destination.cpu;
        if (src == NULL || src == out || src->pixels == out->pixels)
            return;
        for (int y = 0; y < rect.h; ++y) {
            int64_t sy = (int64_t)rect.y + y;
            for (int x = 0; x < rect.w; ++x) {
                int64_t sx = (int64_t)rect.x + x;
                unsigned char *p = out->pixels + ((size_t)y * rect.w + x) * 4;
                if (sx < 0 || sy < 0 || sx >= src->width || sy >= src->height)
                    memset(p, 0, 4);
                else
                    memcpy(p, src->pixels + ((size_t)sy * src->width + (size_t)sx) * 4, 4);
            }
        }
        return;
    }
    rmgui_draw_stream_t *s = active(t);
    if (s == NULL)
        return;
    for (size_t i = 0; i < s->resource_count; ++i)
        if (s->resources[i].borrowed == out) {
            fail(s, RMGUI_TARGET_INVALID, "capture output already referenced");
            return;
        }
    rmgui_draw_resource_t r = {0};
    r.kind = RMGUI_RESOURCE_CAPTURE_RGBA;
    r.borrowed = out;
    r.width = out->width;
    r.height = out->height;
    r.bytes = bytes;
    r.offset = s->command_count;
    r.identity = (uint64_t)(uintptr_t)out->pixels;
    uint32_t id = resource(s, r);
    if (id == UINT32_MAX)
        return;
    rmgui_draw_command_t *c = rmgui_target_command(t, RMGUI_CMD_CAPTURE);
    if (c == NULL)
        return;
    c->rect = rect;
    c->resource = id;
}

uint32_t rmgui_target_mask(rmgui_target_t *t, const rmgui_mask_t *mask)
{
    rmgui_draw_stream_t *s = active(t);
    size_t bytes;
    if (s == NULL || !mask_bytes(s, mask, &bytes))
        return UINT32_MAX;
    for (size_t i = 0; i < s->resource_count; ++i)
        if (s->resources[i].kind == RMGUI_RESOURCE_PINNED_MASK &&
            s->resources[i].borrowed == mask)
            return (uint32_t)i;
    return pin(s, RMGUI_RESOURCE_PINNED_MASK, mask, mask->coverage,
        mask->width, mask->height, bytes, NULL, 0);
}

static uint32_t stamped(rmgui_target_t *t, const void *source,
    const rmgui_source_stamp_t *stamp, rmgui_resource_kind_t kind, int owned)
{
    rmgui_draw_stream_t *s = active(t);
    if (s == NULL)
        return UINT32_MAX;
    if (stamp == NULL || !stamp->identity || !stamp->generation) {
        fail(s, RMGUI_TARGET_INVALID, "source stamp");
        return UINT32_MAX;
    }
    int capture = 0;
    for (size_t i = 0; i < s->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &s->resources[i];
        if (r->borrowed != source)
            continue;
        if (r->kind == kind) {
            if (r->stamp == stamp && r->source_identity == stamp->identity &&
                r->generation == stamp->generation && rmgui__target_owned_source(r) == owned)
                return (uint32_t)i;
            fail(s, RMGUI_TARGET_INVALID, "source stamp conflict");
            return UINT32_MAX;
        }
        if (kind == RMGUI_RESOURCE_PINNED_RGBA && r->kind == RMGUI_RESOURCE_CAPTURE_RGBA)
            capture = 1;
    }
    size_t bytes;
    if (kind == RMGUI_RESOURCE_PINNED_MASK) {
        const rmgui_mask_t *mask = source;
        if (!mask_bytes(s, mask, &bytes))
            return UINT32_MAX;
        return pin(s, kind, mask, mask->coverage, mask->width, mask->height, bytes, stamp, owned);
    }
    const rmgui_fb_t *src = source;
    if (!source_bytes(s, src, &bytes))
        return UINT32_MAX;
    if (capture) {
        fail(s, RMGUI_TARGET_INVALID, "source stamp kind");
        return UINT32_MAX;
    }
    return pin(s, kind, src, src->pixels, src->width, src->height, bytes, stamp, owned);
}

uint32_t rmgui_target_source_stamped(rmgui_target_t *t, const rmgui_fb_t *source,
    const rmgui_source_stamp_t *stamp)
{
    return stamped(t, source, stamp, RMGUI_RESOURCE_PINNED_RGBA, 0);
}

uint32_t rmgui__target_source_owned(rmgui_target_t *t, const rmgui_fb_t *source,
    const rmgui_source_stamp_t *stamp)
{
    return stamped(t, source, stamp, RMGUI_RESOURCE_PINNED_RGBA, 1);
}

uint32_t rmgui_target_mask_stamped(rmgui_target_t *t, const rmgui_mask_t *mask,
    const rmgui_source_stamp_t *stamp)
{
    return stamped(t, mask, stamp, RMGUI_RESOURCE_PINNED_MASK, 0);
}

static int glyph_matches(const rmgui_draw_resource_t *r, uint64_t face, int glyph, int size)
{
    return r->kind == RMGUI_RESOURCE_GLYPH && r->identity == face &&
        r->glyph == glyph && r->pixel_size == size;
}

static size_t glyph_home(uint64_t face, int glyph, int size, size_t slots)
{
    uint64_t key = face * UINT64_C(0x9e3779b97f4a7c15) ^
        ((uint64_t)(uint32_t)glyph << 32 | (uint32_t)size);
    key = (key ^ (key >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    key = (key ^ (key >> 27)) * UINT64_C(0x94d049bb133111eb);
    return (size_t)(key ^ (key >> 31)) & (slots - 1);
}

static unsigned char *glyph_index_load(const rmgui_draw_stream_t *s, size_t *slots,
    glyph_index_t *index)
{
    unsigned char *storage = glyph_index_storage(s, slots);
    if (storage == NULL)
        return NULL;
    memcpy(index, storage, sizeof *index);
    return index->owner == (uintptr_t)s && index->arena == (uintptr_t)s->resources &&
        index->capacity == s->resource_capacity && index->indexed <= s->resource_count &&
        index->entries <= *slots / 2 ? storage : NULL;
}

/* Keep a contiguous prefix indexed. A non-glyph append requires no work;
 * after the next glyph append we visit such intervening entries only once. */
static void glyph_index_extend(rmgui_draw_stream_t *s)
{
    rmgui__target_glyph_probes_t *probes = glyph_probes;
    if (s->resource_count < GLYPH_INDEX_START || (probes != NULL && probes->linear))
        return;
    size_t slots;
    glyph_index_t index;
    unsigned char *storage = glyph_index_load(s, &slots, &index);
    if (storage == NULL || index.entries == slots / 2)
        return;
    unsigned char *table = storage + sizeof index;
    if (index.indexed == 0)
        memset(table, 0, slots * sizeof(uint32_t));
    size_t builds = 0;
    size_t first = index.indexed;
    for (; index.indexed < s->resource_count && index.entries < slots / 2; ++index.indexed) {
        const rmgui_draw_resource_t *r = &s->resources[index.indexed];
        if (r->kind != RMGUI_RESOURCE_GLYPH)
            continue;
        size_t slot = glyph_home(r->identity, r->glyph, r->pixel_size, slots);
        /* The table has at least half its slots free. */
        size_t step = 0;
        for (; step < slots; ++step) {
            uint32_t id;
            memcpy(&id, table + slot * sizeof id, sizeof id);
            ++builds;
            if (id == 0) {
                id = index.indexed + 1;
                memcpy(table + slot * sizeof id, &id, sizeof id);
                ++index.entries;
                break;
            }
            if (id > index.indexed) {
                glyph_index_reset(s);
                return;
            }
            if (glyph_matches(&s->resources[id - 1], r->identity, r->glyph, r->pixel_size))
                break;
            slot = (slot + 1) & (slots - 1);
        }
        if (step == slots) {
            glyph_index_reset(s);
            return;
        }
    }
    memcpy(storage, &index, sizeof index);
    if (probes != NULL) {
        probes->build_probes += builds;
        probes->indexed_resources += index.indexed - first;
    }
}

uint32_t rmgui_target_find_glyph(const rmgui_target_t *t, uint64_t face,
                                int glyph, int size)
{
    if (t == NULL || t->kind != RMGUI_TARGET_RECORD || t->destination.record == NULL)
        return UINT32_MAX;
    const rmgui_draw_stream_t *s = t->destination.record;
    rmgui__target_glyph_probes_t *probes = glyph_probes;
    if (probes != NULL)
        ++probes->searches;
    size_t first = 0;
    if (s->resource_count >= GLYPH_INDEX_START && s->phase == 0 &&
        (probes == NULL || !probes->linear)) {
        size_t slots;
        glyph_index_t index;
        const unsigned char *storage = glyph_index_load(s, &slots, &index);
        if (storage != NULL && index.indexed != 0) {
            const unsigned char *table = storage + sizeof index;
            size_t slot = glyph_home(face, glyph, size, slots);
            size_t examined = 0;
            for (; examined < slots; ++examined) {
                uint32_t id;
                memcpy(&id, table + slot * sizeof id, sizeof id);
                if (id == 0) {
                    first = index.indexed;
                    ++examined;
                    break;
                }
                if (id > index.indexed)
                    break;
                if (glyph_matches(&s->resources[id - 1], face, glyph, size)) {
                    if (probes != NULL)
                        probes->index_probes += examined + 1;
                    return id - 1;
                }
                slot = (slot + 1) & (slots - 1);
            }
            if (probes != NULL)
                probes->index_probes += examined;
        }
    }
    for (size_t i = first; i < s->resource_count; ++i) {
        if (glyph_matches(&s->resources[i], face, glyph, size)) {
            if (probes != NULL)
                probes->scan_probes += i - first + 1;
            return (uint32_t)i;
        }
    }
    if (probes != NULL)
        probes->scan_probes += s->resource_count - first;
    return UINT32_MAX;
}

/* 1 when resource `index` of the recording is the glyph (face, glyph, size). */
int rmgui__target_glyph_at(const rmgui_target_t *t, uint64_t face, int glyph, int size,
    uint32_t index)
{
    if (t == NULL || t->kind != RMGUI_TARGET_RECORD || t->destination.record == NULL ||
        index >= t->destination.record->resource_count)
        return 0;
    if (glyph_probes != NULL)
        ++glyph_probes->hint_probes;
    return glyph_matches(&t->destination.record->resources[index], face, glyph, size);
}

/* Glyph resources are unique per key within a stream, so a hint naming a
 * matching resource is the search result; any other hint searches. */
uint32_t rmgui__target_find_glyph_hint(const rmgui_target_t *t, uint64_t face,
    int glyph, int size, uint32_t hint)
{
    return rmgui__target_glyph_at(t, face, glyph, size, hint) ? hint :
        rmgui_target_find_glyph(t, face, glyph, size);
}

/* Capture a glyph the caller has just failed to find in this stream. */
uint32_t rmgui__target_glyph_capture(rmgui_target_t *t, uint64_t face, int glyph,
    int size, const unsigned char *coverage, int w, int h,
    int stride, int xoff, int yoff)
{
    rmgui_draw_stream_t *s = active(t);
    if (s == NULL)
        return UINT32_MAX;
    size_t bytes;
    if (face == 0 || !dimensions(w, h, 1, &bytes) || stride < w ||
        (bytes != 0 && coverage == NULL)) {
        fail(s, RMGUI_TARGET_INVALID, "glyph coverage");
        return UINT32_MAX;
    }
    rmgui_draw_resource_t r = {0};
    r.kind = RMGUI_RESOURCE_GLYPH;
    r.identity = face;
    r.glyph = glyph;
    r.pixel_size = size;
    r.width = w;
    r.height = h;
    r.stride = w;
    r.xoff = xoff;
    r.yoff = yoff;
    r.bytes = bytes;
    r.offset = rmgui_target_payload(t, NULL, bytes, 1);
    if (r.offset == SIZE_MAX)
        return UINT32_MAX;
    for (int row = 0; row < h; ++row)
        memcpy(s->payload + r.offset + (size_t)row * (size_t)w,
               coverage + (size_t)row * (size_t)stride, (size_t)w);
    uint32_t id = resource(s, r);
    if (id != UINT32_MAX)
        glyph_index_extend(s);
    return id;
}

uint32_t rmgui_target_glyph(rmgui_target_t *t, uint64_t face, int glyph,
    int size, const unsigned char *coverage, int w, int h,
    int stride, int xoff, int yoff)
{
    if (active(t) == NULL)
        return UINT32_MAX;
    uint32_t found = rmgui_target_find_glyph(t, face, glyph, size);
    if (found != UINT32_MAX)
        return found;
    return rmgui__target_glyph_capture(t, face, glyph, size, coverage, w, h,
                                       stride, xoff, yoff);
}

static void release_depth(rmgui_draw_stream_t *s, unsigned depth)
{
    if (s == NULL || depth > 32)
        return;
    s->phase = 2;
    for (size_t i = 0; i < s->resource_count; ++i) {
        rmgui_draw_resource_t *r = &s->resources[i];
        if (r->kind == RMGUI_RESOURCE_SUBSTREAM && r->borrowed != NULL) {
            rmgui_draw_stream_t *child = (rmgui_draw_stream_t *)(void *)r->borrowed;
            if (child->phase != 2)
                release_depth(child, depth + 1);
        }
        memset(r, 0, sizeof *r);
    }
}

void rmgui_target_discard(rmgui_draw_stream_t *s)
{
    if (s == NULL)
        return;
    release_depth(s, 0);
    s->command_count = 0;
    s->payload_bytes = 0;
    s->resource_count = 0;
    s->glyph_placements = 0;
    s->status = RMGUI_TARGET_OK;
    s->operation = NULL;
    s->phase = 0;
}

rmgui_target_status_t rmgui_target_finish(rmgui_draw_stream_t *s)
{
    if (s == NULL || s->phase != 0)
        return RMGUI_TARGET_STATE;
    rmgui_target_status_t status = s->status;
    if (status != RMGUI_TARGET_OK)
        release_depth(s, 0);
    else
        s->phase = 1;
    return status;
}

static int capture_import_valid(const rmgui_draw_stream_t *s,
    const rmgui_draw_resource_t *r, const rmgui_draw_stream_t **ancestors, unsigned depth)
{
    const rmgui_draw_stream_t *child = s;
    for (unsigned level = depth; level != 0; --level) {
        const rmgui_draw_stream_t *parent = ancestors[level - 1];
        for (size_t i = 0; i < parent->resource_count; ++i) {
            const rmgui_draw_resource_t *producer = &parent->resources[i];
            if (producer->kind != RMGUI_RESOURCE_CAPTURE_RGBA ||
                producer->offset == SIZE_MAX || producer->borrowed != r->borrowed)
                continue;
            for (size_t j = 0; j < parent->command_count; ++j) {
                const rmgui_draw_command_t *c = &parent->commands[j];
                if (c->resource < parent->resource_count &&
                    parent->resources[c->resource].kind == RMGUI_RESOURCE_SUBSTREAM &&
                    parent->resources[c->resource].borrowed == child &&
                    j <= producer->offset)
                    return 0;
            }
            return 1;
        }
        child = parent;
    }
    return 0;
}

static rmgui_target_status_t validate(const rmgui_draw_stream_t *s,
    const rmgui_draw_stream_t **ancestors, unsigned depth, size_t *hashed_bytes)
{
    if (s == NULL || depth == RMGUI_TARGET_LAYER_DEPTH_MAX ||
        s->status != RMGUI_TARGET_OK || s->phase != 1)
        return RMGUI_TARGET_STATE;
    if (s->command_count > s->command_capacity ||
        s->payload_bytes > s->payload_capacity ||
        s->resource_count > s->resource_capacity ||
        s->command_capacity > SIZE_MAX / sizeof *s->commands ||
        s->resource_capacity > SIZE_MAX / sizeof *s->resources ||
        (s->command_count != 0 && s->commands == NULL) ||
        (s->payload_bytes != 0 && s->payload == NULL) ||
        (s->resource_count != 0 && s->resources == NULL))
        return RMGUI_TARGET_INVALID;
    for (unsigned i = 0; i < depth; ++i)
        if (ancestors[i] == s)
            return RMGUI_TARGET_INVALID;
    ancestors[depth] = s;
    for (size_t i = 0; i < s->resource_count; ++i) {
        const rmgui_draw_resource_t *r = &s->resources[i];
        if ((unsigned)r->kind > RMGUI_RESOURCE_CAPTURE_RGBA)
            return RMGUI_TARGET_INVALID;
        if (rmgui__target_owned_source(r) && !r->stamp)
            return RMGUI_TARGET_INVALID;
        if (r->stamp && (!r->source_identity || !r->generation ||
            r->stamp->identity != r->source_identity ||
            r->stamp->generation != r->generation))
            return RMGUI_TARGET_RESOURCE_CHANGED;
        if (r->kind != RMGUI_RESOURCE_SUBSTREAM) {
            size_t bytes;
            size_t channels = r->kind == RMGUI_RESOURCE_PINNED_MASK ||
                r->kind == RMGUI_RESOURCE_GLYPH ? 1 : 4;
            if (!dimensions(r->width, r->height, channels, &bytes) ||
                bytes != r->bytes)
                return RMGUI_TARGET_INVALID;
        }
        if (r->kind == RMGUI_RESOURCE_PINNED_RGBA) {
            const rmgui_fb_t *fb = r->borrowed;
            if (fb == NULL || fb->width != r->width || fb->height != r->height ||
                (r->bytes != 0 && fb->pixels == NULL) ||
                (uint64_t)(uintptr_t)fb->pixels != r->identity ||
                rmgui__target_pinned_hash(r, fb->pixels, hashed_bytes) != r->hash)
                return RMGUI_TARGET_RESOURCE_CHANGED;
        } else if (r->kind == RMGUI_RESOURCE_PINNED_MASK) {
            const rmgui_mask_t *m = r->borrowed;
            if (m == NULL || m->width != r->width || m->height != r->height ||
                (r->bytes != 0 && m->coverage == NULL) ||
                (uint64_t)(uintptr_t)m->coverage != r->identity ||
                rmgui__target_pinned_hash(r, m->coverage, hashed_bytes) != r->hash)
                return RMGUI_TARGET_RESOURCE_CHANGED;
        } else if (r->kind == RMGUI_RESOURCE_SUBSTREAM) {
            const rmgui_draw_stream_t *child = r->borrowed;
            size_t bytes;
            if (child == NULL || r->width != child->width ||
                r->height != child->height ||
                !dimensions(r->width, r->height, 4, &bytes))
                return RMGUI_TARGET_INVALID;
            rmgui_target_status_t status = validate(r->borrowed, ancestors, depth + 1, hashed_bytes);
            if (status != RMGUI_TARGET_OK)
                return status;
        } else if (r->kind == RMGUI_RESOURCE_CAPTURE_RGBA) {
            const rmgui_fb_t *fb = r->borrowed;
            size_t bytes;
            if (fb == NULL || fb->width != r->width || fb->height != r->height ||
                !dimensions(fb->width, fb->height, 4, &bytes) || bytes != r->bytes ||
                (bytes != 0 && fb->pixels == NULL) ||
                (uint64_t)(uintptr_t)fb->pixels != r->identity)
                return RMGUI_TARGET_RESOURCE_CHANGED;
            if (r->offset == SIZE_MAX) {
                if (!capture_import_valid(s, r, ancestors, depth))
                    return RMGUI_TARGET_INVALID;
            } else if (r->offset >= s->command_count ||
                s->commands[r->offset].op != RMGUI_CMD_CAPTURE ||
                s->commands[r->offset].resource != i)
                return RMGUI_TARGET_INVALID;
        } else if ((r->kind != RMGUI_RESOURCE_SNAPSHOT_RGBA &&
                    r->kind != RMGUI_RESOURCE_GLYPH) ||
                   r->offset > s->payload_bytes ||
                   r->bytes > s->payload_bytes - r->offset) {
            return RMGUI_TARGET_INVALID;
        }
    }
    return RMGUI_TARGET_OK;
}

/* Shared sealed-tree boundary; command payload validation remains separate.
 * Optional object-owned accumulator counts only hashes executed by this call. */
rmgui_target_status_t rmgui__target_validate_stream_counted(
    const rmgui_draw_stream_t *s, size_t *hashed_bytes)
{
    const rmgui_draw_stream_t *ancestors[RMGUI_TARGET_LAYER_DEPTH_MAX];
    return validate(s, ancestors, 0, hashed_bytes);
}

rmgui_target_status_t rmgui__target_validate_stream(const rmgui_draw_stream_t *s)
{
    return rmgui__target_validate_stream_counted(s, NULL);
}

/* The replay module validates command payloads and computes layer scratch. */
int rmgui__target_replay_valid(const rmgui_draw_stream_t *);
size_t rmgui__target_replay_scratch(const rmgui_draw_stream_t *);
int rmgui__target_replay_stream(const rmgui_draw_stream_t *, rmgui_fb_t *, void *, size_t);
/* Requires validated command metadata; checks actual destination/scratch aliases. */
int rmgui__target_replay_ready(const rmgui_draw_stream_t *,const rmgui_fb_t *,void *,size_t);

rmgui_target_status_t rmgui_target_submit(rmgui_draw_stream_t *s,
    rmgui_fb_t *dst, void *scratch, size_t capacity)
{
    if (s == NULL || s->phase == 2)
        return RMGUI_TARGET_STATE;
    if (s->phase == 0) {
        rmgui_target_status_t status = rmgui_target_finish(s);
        if (status != RMGUI_TARGET_OK)
            return status;
    }
    rmgui_target_status_t status = rmgui__target_validate_stream(s);
    if (status == RMGUI_TARGET_OK && !rmgui__target_replay_valid(s))
        status = RMGUI_TARGET_INVALID;
    size_t need = status == RMGUI_TARGET_OK ? rmgui__target_replay_scratch(s) : 0;
    if (status == RMGUI_TARGET_OK && (need == SIZE_MAX || need > capacity ||
        (need != 0 && scratch == NULL)))
        status = RMGUI_TARGET_CAPACITY;
    if (status == RMGUI_TARGET_OK && !rmgui__target_replay_ready(s,dst,scratch,capacity))
        status = RMGUI_TARGET_INVALID;
    if (status == RMGUI_TARGET_OK && rmgui__target_replay_stream(s, dst, scratch, capacity) != 0)
        status = RMGUI_TARGET_INVALID;
    if (status != RMGUI_TARGET_OK)
        fail(s, status, "submit preflight");
    release_depth(s, 0);
    return status;
}
