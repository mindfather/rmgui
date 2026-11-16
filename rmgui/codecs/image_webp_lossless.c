/* WebP lossless, implemented from the WebP Lossless Bitstream Specification
 * (Google, 2023-03-09): canonical prefix codes, spatial code groups, LZ77,
 * color cache and the four reversible transforms. No vendor implementation. */
#include "image_webp_lossless.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    const uint8_t *bytes;
    size_t length, offset;
    uint64_t value;
    unsigned available;
    int error;
} webp_bits_t;

typedef struct { int child[2], symbol; } webp_node_t;
typedef struct { webp_node_t *nodes; int count; } webp_tree_t;
typedef struct { webp_tree_t tree[5]; } webp_group_t;
typedef struct {
    int type, bits, width, colors;
    uint32_t *data;
} webp_transform_t;

static unsigned webp_read(webp_bits_t *b, unsigned count)
{
    unsigned result;
    if (b->error) return 0;
    while (b->available < count) {
        if (b->offset == b->length) { b->error = 1; return 0; }
        b->value |= (uint64_t)b->bytes[b->offset++] << b->available;
        b->available += 8;
    }
    result = (unsigned)(b->value & ((UINT64_C(1) << count) - 1));
    b->value >>= count;
    b->available -= count;
    return result;
}

static uint32_t *webp_pixels(int width, int height)
{
    size_t count;
    if (width <= 0 || height <= 0 ||
        (size_t)width > SIZE_MAX / (size_t)height) return NULL;
    count = (size_t)width * (size_t)height;
    if (count > SIZE_MAX / sizeof(uint32_t)) return NULL;
    return malloc(count * sizeof(uint32_t));
}

static int webp_tree_build(webp_tree_t *t, const uint8_t *lengths, int size)
{
    int counts[16] = {0}, next[16] = {0};
    int used = 0, remaining = 1, code = 0, capacity;
    for (int i = 0; i < size; ++i) {
        if (lengths[i] > 15) return -1;
        if (lengths[i]) { ++counts[lengths[i]]; ++used; }
    }
    if (!used) return -1;
    for (int i = 1; i <= 15; ++i) {
        remaining = remaining * 2 - counts[i];
        if (remaining < 0) return -1;
        code = (code + counts[i - 1]) * 2;
        next[i] = code;
    }
    if (used != 1 && remaining != 0) return -1;
    if (used == 1 && counts[1] != 1) return -1;
    capacity = used == 1 ? 1 : 2 * used - 1;
    t->nodes = malloc((size_t)capacity * sizeof(*t->nodes));
    if (!t->nodes) return -1;
    for (int i = 0; i < capacity; ++i) {
        t->nodes[i].child[0] = t->nodes[i].child[1] = -1;
        t->nodes[i].symbol = -1;
    }
    t->count = 1;
    for (int i = 0; i < size; ++i) {
        int n = 0, len = lengths[i], c;
        if (!len) continue;
        if (used == 1) { t->nodes[0].symbol = i; break; }
        c = next[len]++;
        for (int j = len - 1; j >= 0; --j) {
            int bit = (c >> j) & 1;
            int child = t->nodes[n].child[bit];
            if (child < 0) {
                if (t->count >= capacity) { free(t->nodes); t->nodes = NULL; return -1; }
                child = t->count++;
                t->nodes[n].child[bit] = child;
            }
            n = child;
        }
        t->nodes[n].symbol = i;
    }
    return 0;
}

static int webp_symbol(webp_bits_t *b, const webp_tree_t *t)
{
    int node = 0;
    if (!t->nodes) { b->error = 1; return 0; }
    while (t->nodes[node].symbol < 0) {
        unsigned bit = webp_read(b, 1);
        if (b->error) return 0;
        node = t->nodes[node].child[bit];
        if (node < 0 || node >= t->count) { b->error = 1; return 0; }
    }
    return t->nodes[node].symbol;
}

static int webp_tree_read(webp_bits_t *b, webp_tree_t *t, int alphabet)
{
    static const uint8_t order[19] = {17,18,0,1,2,3,4,5,16,6,7,8,9,10,11,12,13,14,15};
    uint8_t lengths[2328] = {0};
    if (alphabet > (int)sizeof(lengths)) return -1;
    if (webp_read(b, 1)) {
        int count = (int)webp_read(b, 1) + 1;
        unsigned bits = webp_read(b, 1) ? 8u : 1u;
        unsigned first = webp_read(b, bits);
        if (first >= (unsigned)alphabet) return -1;
        lengths[first] = 1;
        if (count == 2) {
            unsigned second = webp_read(b, 8);
            if (second >= (unsigned)alphabet) return -1;
            lengths[second] = 1;
        }
    } else {
        uint8_t code_lengths[19] = {0};
        webp_tree_t codes = {0};
        int count = 4 + (int)webp_read(b, 4), maximum = alphabet;
        int position = 0, previous = 8;
        for (int i = 0; i < count; ++i) code_lengths[order[i]] = (uint8_t)webp_read(b, 3);
        if (b->error || webp_tree_build(&codes, code_lengths, 19)) return -1;
        if (webp_read(b, 1)) {
            unsigned bits = 2 + 2 * webp_read(b, 3);
            maximum = 2 + (int)webp_read(b, bits);
        }
        if (maximum > alphabet) { free(codes.nodes); return -1; }
        while (position < alphabet && maximum-- > 0 && !b->error) {
            int symbol = webp_symbol(b, &codes);
            int repeat = 1, value = symbol;
            if (symbol == 16) { repeat = 3 + (int)webp_read(b, 2); value = previous; }
            else if (symbol == 17) { repeat = 3 + (int)webp_read(b, 3); value = 0; }
            else if (symbol == 18) { repeat = 11 + (int)webp_read(b, 7); value = 0; }
            if (repeat > alphabet - position) { free(codes.nodes); return -1; }
            if (value) previous = value;
            memset(lengths + position, value, (size_t)repeat);
            position += repeat;
        }
        free(codes.nodes);
    }
    if (b->error) return -1;
    return webp_tree_build(t, lengths, alphabet);
}

static unsigned webp_prefix(webp_bits_t *b, unsigned code)
{
    unsigned extra, offset;
    if (code < 4) return code + 1;
    extra = (code - 2) >> 1;
    offset = (2 + (code & 1)) << extra;
    return offset + webp_read(b, extra) + 1;
}

static size_t webp_distance(unsigned code, int width)
{
    static const int8_t xy[120][2] = {
        {0,1},{1,0},{1,1},{-1,1},{0,2},{2,0},{1,2},{-1,2},
        {2,1},{-2,1},{2,2},{-2,2},{0,3},{3,0},{1,3},{-1,3},
        {3,1},{-3,1},{2,3},{-2,3},{3,2},{-3,2},{0,4},{4,0},
        {1,4},{-1,4},{4,1},{-4,1},{3,3},{-3,3},{2,4},{-2,4},
        {4,2},{-4,2},{0,5},{3,4},{-3,4},{4,3},{-4,3},{5,0},
        {1,5},{-1,5},{5,1},{-5,1},{2,5},{-2,5},{5,2},{-5,2},
        {4,4},{-4,4},{3,5},{-3,5},{5,3},{-5,3},{0,6},{6,0},
        {1,6},{-1,6},{6,1},{-6,1},{2,6},{-2,6},{6,2},{-6,2},
        {4,5},{-4,5},{5,4},{-5,4},{3,6},{-3,6},{6,3},{-6,3},
        {0,7},{7,0},{1,7},{-1,7},{5,5},{-5,5},{7,1},{-7,1},
        {4,6},{-4,6},{6,4},{-6,4},{2,7},{-2,7},{7,2},{-7,2},
        {3,7},{-3,7},{7,3},{-7,3},{5,6},{-5,6},{6,5},{-6,5},
        {8,0},{4,7},{-4,7},{7,4},{-7,4},{8,1},{8,2},{6,6},
        {-6,6},{8,3},{5,7},{-5,7},{7,5},{-7,5},{8,4},{6,7},
        {-6,7},{7,6},{-7,6},{8,5},{7,7},{-7,7},{8,6},{8,7}
    };
    int distance;
    if (code > 120) return (size_t)(code - 120);
    if (!code) return 0;
    distance = xy[code - 1][0] + xy[code - 1][1] * width;
    return distance > 0 ? (size_t)distance : 1;
}

static int webp_entropy(webp_bits_t *b, int width, int height, int main_image,
                        uint32_t **out)
{
    uint32_t *pixels = NULL, *meta = NULL, *cache = NULL;
    webp_group_t *groups = NULL;
    unsigned cache_bits = 0, cache_size = 0, meta_bits = 0;
    int meta_width = 0, group_count = 1, result = -1;
    size_t total = (size_t)width * (size_t)height, position = 0;
    if (webp_read(b, 1)) {
        cache_bits = webp_read(b, 4);
        if (cache_bits < 1 || cache_bits > 11) goto end;
        cache_size = 1u << cache_bits;
        cache = calloc(cache_size, sizeof(*cache));
        if (!cache) goto end;
    }
    if (main_image && webp_read(b, 1)) {
        int meta_height;
        meta_bits = 2 + webp_read(b, 3);
        meta_width = (width + (1 << meta_bits) - 1) >> meta_bits;
        meta_height = (height + (1 << meta_bits) - 1) >> meta_bits;
        if (webp_entropy(b, meta_width, meta_height, 0, &meta)) goto end;
        for (size_t i = 0; i < (size_t)meta_width * (size_t)meta_height; ++i) {
            int index = (int)((meta[i] >> 8) & 65535u);
            if (index >= group_count) group_count = index + 1;
        }
    }
    if (b->error) goto end;
    groups = calloc((size_t)group_count, sizeof(*groups));
    if (!groups) goto end;
    for (int i = 0; i < group_count; ++i)
        for (int j = 0; j < 5; ++j) {
            int alphabet = j == 0 ? 280 + (int)cache_size : j == 4 ? 40 : 256;
            if (webp_tree_read(b, &groups[i].tree[j], alphabet)) goto end;
        }
    pixels = webp_pixels(width, height);
    if (!pixels) goto end;
    while (position < total && !b->error) {
        int group = 0, symbol;
        size_t produced = 1;
        webp_tree_t *trees;
        if (meta) {
            size_t y = position / (size_t)width, x = position % (size_t)width;
            group = (int)((meta[(y >> meta_bits) * (size_t)meta_width +
                               (x >> meta_bits)] >> 8) & 65535u);
        }
        trees = groups[group].tree;
        symbol = webp_symbol(b, &trees[0]);
        if (symbol < 256) {
            unsigned red = (unsigned)webp_symbol(b, &trees[1]);
            unsigned blue = (unsigned)webp_symbol(b, &trees[2]);
            unsigned alpha = (unsigned)webp_symbol(b, &trees[3]);
            pixels[position] = (alpha << 24) | (red << 16) | ((unsigned)symbol << 8) | blue;
        } else if (symbol < 280) {
            unsigned length = webp_prefix(b, (unsigned)(symbol - 256));
            unsigned distance_code = (unsigned)webp_symbol(b, &trees[4]);
            size_t distance = webp_distance(webp_prefix(b, distance_code), width);
            if (!distance || distance > position || (size_t)length > total - position) goto end;
            produced = length;
            for (size_t i = 0; i < produced; ++i)
                pixels[position + i] = pixels[position + i - distance];
        } else {
            unsigned index = (unsigned)(symbol - 280);
            if (index >= cache_size) goto end;
            pixels[position] = cache[index];
        }
        if (cache)
            for (size_t i = 0; i < produced; ++i) {
                uint32_t color = pixels[position + i];
                cache[(UINT32_C(0x1e35a7bd) * color) >> (32 - cache_bits)] = color;
            }
        position += produced;
    }
    if (b->error) goto end;
    *out = pixels;
    pixels = NULL;
    result = 0;
end:
    if (groups)
        for (int i = 0; i < group_count; ++i)
            for (int j = 0; j < 5; ++j) free(groups[i].tree[j].nodes);
    free(groups);
    free(pixels);
    free(meta);
    free(cache);
    return result;
}

static uint32_t webp_add(uint32_t a, uint32_t b)
{
    return (((a & UINT32_C(0xff00ff)) + (b & UINT32_C(0xff00ff))) & UINT32_C(0xff00ff)) |
           (((a & UINT32_C(0xff00ff00)) + (b & UINT32_C(0xff00ff00))) & UINT32_C(0xff00ff00));
}

static uint32_t webp_average(uint32_t a, uint32_t b)
{
    return (a & b) + (((a ^ b) & UINT32_C(0xfefefefe)) >> 1);
}

static unsigned webp_clamp(int value)
{
    return value < 0 ? 0u : value > 255 ? 255u : (unsigned)value;
}

static uint32_t webp_predict(int mode, uint32_t l, uint32_t t,
                              uint32_t tl, uint32_t tr)
{
    uint32_t result = 0;
    switch (mode) {
    case 0: return UINT32_C(0xff000000);
    case 1: return l;
    case 2: return t;
    case 3: return tr;
    case 4: return tl;
    case 5: return webp_average(webp_average(l, tr), t);
    case 6: return webp_average(l, tl);
    case 7: return webp_average(l, t);
    case 8: return webp_average(tl, t);
    case 9: return webp_average(t, tr);
    case 10: return webp_average(webp_average(l, tl), webp_average(t, tr));
    case 11: {
        int dl = 0, dt = 0;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            int a = (int)((l >> shift) & 255u);
            int b = (int)((t >> shift) & 255u);
            int c = (int)((tl >> shift) & 255u);
            dl += abs(b - c);
            dt += abs(a - c);
        }
        return dl < dt ? l : t;
    }
    default:
        for (unsigned shift = 0; shift < 32; shift += 8) {
            int a = (int)((l >> shift) & 255u);
            int b = (int)((t >> shift) & 255u);
            int c = (int)((tl >> shift) & 255u);
            int average = (a + b) / 2;
            int value = mode == 12 ? a + b - c : average + (average - c) / 2;
            result |= webp_clamp(value) << shift;
        }
        return result;
    }
}

static int webp_signed(unsigned value)
{
    return value < 128 ? (int)value : (int)value - 256;
}

/* Floor division, explicitly portable for negative products. */
static int webp_delta(unsigned coefficient, unsigned channel)
{
    int product = webp_signed(coefficient) * webp_signed(channel);
    return product >= 0 ? product / 32 : -((-product + 31) / 32);
}

static int webp_inverse(uint32_t **pixels, int height, const webp_transform_t *tx)
{
    uint32_t *p = *pixels;
    int width = tx->width;
    if (tx->type == 3) {
        int packed_width = (width + (1 << tx->bits) - 1) >> tx->bits;
        unsigned bits = 8u >> tx->bits, mask = (1u << bits) - 1;
        uint32_t *expanded = webp_pixels(width, height);
        if (!expanded) return -1;
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                unsigned packed = (p[(size_t)y * (size_t)packed_width +
                                      (size_t)(x >> tx->bits)] >> 8) & 255u;
                unsigned index = (packed >> (((unsigned)x & ((1u << tx->bits) - 1)) * bits)) & mask;
                expanded[(size_t)y * (size_t)width + (size_t)x] =
                    index < (unsigned)tx->colors ? tx->data[index] : 0;
            }
        free(p);
        *pixels = expanded;
        return 0;
    }
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            size_t at = (size_t)y * (size_t)width + (size_t)x;
            uint32_t color = p[at];
            unsigned red = (color >> 16) & 255u, green = (color >> 8) & 255u, blue = color & 255u;
            if (tx->type == 2) {
                p[at] = (color & UINT32_C(0xff00ff00)) |
                        (((red + green) & 255u) << 16) | ((blue + green) & 255u);
            } else if (tx->type == 1) {
                int map_width = (width + (1 << tx->bits) - 1) >> tx->bits;
                uint32_t cte = tx->data[(size_t)(y >> tx->bits) * (size_t)map_width + (size_t)(x >> tx->bits)];
                red = (unsigned)((int)red + webp_delta(cte & 255u, green)) & 255u;
                blue = (unsigned)((int)blue + webp_delta((cte >> 8) & 255u, green) +
                                  webp_delta((cte >> 16) & 255u, red)) & 255u;
                p[at] = (color & UINT32_C(0xff00ff00)) | (red << 16) | blue;
            } else {
                uint32_t prediction;
                if (!y) prediction = x ? p[at - 1] : UINT32_C(0xff000000);
                else if (!x) prediction = p[at - (size_t)width];
                else {
                    int map_width = (width + (1 << tx->bits) - 1) >> tx->bits;
                    unsigned mode = (tx->data[(size_t)(y >> tx->bits) * (size_t)map_width +
                                               (size_t)(x >> tx->bits)] >> 8) & 255u;
                    uint32_t tr = p[at - (size_t)width + 1];
                    if (mode > 13) return -1;
                    prediction = webp_predict((int)mode, p[at - 1], p[at - (size_t)width],
                                               p[at - (size_t)width - 1], tr);
                }
                p[at] = webp_add(color, prediction);
            }
        }
    return 0;
}

int rmgui__webp_lossless(uint32_t **out, const uint8_t *bytes, size_t length,
                         int width, int height)
{
    webp_bits_t bits = {bytes, length, 0, 0, 0, 0};
    webp_transform_t transforms[4] = {{0}};
    uint32_t *pixels = NULL;
    unsigned seen = 0;
    int count = 0, coded_width = width, result = -1;
    if (!out || !bytes || width <= 0 || height <= 0) return -1;
    while (webp_read(&bits, 1)) {
        int type = (int)webp_read(&bits, 2);
        webp_transform_t *tx;
        if (bits.error || (seen & (1u << type))) goto end;
        seen |= 1u << type;
        tx = &transforms[count++];
        tx->type = type;
        tx->width = coded_width;
        if (type == 0 || type == 1) {
            int w, h;
            tx->bits = 2 + (int)webp_read(&bits, 3);
            w = (coded_width + (1 << tx->bits) - 1) >> tx->bits;
            h = (height + (1 << tx->bits) - 1) >> tx->bits;
            if (webp_entropy(&bits, w, h, 0, &tx->data)) goto end;
        } else if (type == 3) {
            tx->colors = 1 + (int)webp_read(&bits, 8);
            if (webp_entropy(&bits, tx->colors, 1, 0, &tx->data)) goto end;
            for (int i = 1; i < tx->colors; ++i) tx->data[i] = webp_add(tx->data[i], tx->data[i - 1]);
            tx->bits = tx->colors <= 2 ? 3 : tx->colors <= 4 ? 2 : tx->colors <= 16 ? 1 : 0;
            coded_width = (coded_width + (1 << tx->bits) - 1) >> tx->bits;
        }
        if (bits.error) goto end;
    }
    if (bits.error || webp_entropy(&bits, coded_width, height, 1, &pixels)) goto end;
    for (int i = count - 1; i >= 0; --i)
        if (webp_inverse(&pixels, height, &transforms[i])) goto end;
    *out = pixels;
    pixels = NULL;
    result = 0;
end:
    free(pixels);
    for (int i = 0; i < count; ++i) free(transforms[i].data);
    return result;
}
