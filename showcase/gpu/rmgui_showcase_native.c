#include "rmgui_showcase_native.h"
#include "../rmgui_showcase.h"
#include <string.h>
#include <stdlib.h>
#include <limits.h>
#include <math.h>
#include <rmgui/target_native_effects.h>
#include <rmgui/target_layer.h>
#include <rmgui/target_composite.h>

/* The inspection oracle does not consume or release the sealed source. */
extern int rmgui__target_replay_stream(const rmgui_draw_stream_t *stream,
    rmgui_fb_t *destination, void *scratch, size_t capacity);

static int inventory(showcase_native_capacity_t *c, const rmgui_draw_stream_t *s, unsigned depth)
{
    if (!s || depth == 32 || s->command_count > 65536) return 0;
    c->instances += s->command_count * 4;
    c->runs += s->command_count * 4;
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *command = &s->commands[i];
        unsigned op = command->op;
        if ((op >= RMGUI_CMD_BLIT && op <= RMGUI_CMD_TILE) || op == RMGUI_CMD_COMPOSITE ||
            op == RMGUI_CMD_NINE_SHADE || op == RMGUI_CMD_TILE_SHADE)
            c->parameters += 64;
        if (op == RMGUI_CMD_VGRAD || op == RMGUI_CMD_GRADIENT_LINEAR ||
            op == RMGUI_CMD_GRADIENT_RADIAL || op == RMGUI_CMD_BACKDROP_RADIAL ||
            op == RMGUI_CMD_BACKDROP_NOISE) c->parameters += 32;
        if (op == RMGUI_CMD_FRAME_SHADOW || op == RMGUI_CMD_LAYER_SHADOW ||
            op == RMGUI_CMD_IMAGE_BLUR || op == RMGUI_CMD_BACKDROP_BLUR) c->parameters += 64;
        if (op == RMGUI_CMD_AA_POLYGON) {
            rmgui_target_array_args_t args;
            memcpy(&args, command->data, sizeof args);
            if (args.count < 0 || args.count > 65536) return 0;
            c->vertices += (size_t)args.count * 2;
            c->indices += (size_t)args.count * 9;
        }
        /* One instance per placement: a run is one command for many glyphs. */
        if (op == RMGUI_CMD_GLYPH_RUN) {
            rmgui_target_array_args_t args;
            memcpy(&args, command->data, sizeof args);
            if (args.count < 0 || args.count > 65536) return 0;
            c->instances += (size_t)args.count;
        }
    }
    c->passes += s->resource_count * 4;
    c->dependencies += s->resource_count * 4;
    for (size_t i = 0; i < s->resource_count; ++i)
        if (s->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM &&
            !inventory(c, s->resources[i].borrowed, depth + 1)) return 0;
    return c->instances <= 524288 && c->runs <= 524288 && c->vertices <= 1048576 &&
        c->indices <= 4194304 && c->parameters <= 262144 &&
        c->passes <= 32768 && c->dependencies <= 32768;
}
static int surface(showcase_pools_t *p, int width, int height, size_t count)
{
    if (width <= 0 || height <= 0) return 1;
    rmgui_native_pool_t *tier = showcase_pool_tier(p, SHOWCASE_POOL_SURFACE, width, height);
    if (!tier || count > SIZE_MAX - tier->count) return 0;
    tier->count += count;
    return showcase_pools_bytes(p) <= SHOWCASE_POOL_BUDGET_BYTES;
}
static int payload(const rmgui_draw_stream_t *s, size_t offset, void *out, size_t bytes)
{
    if (offset > s->payload_bytes || bytes > s->payload_bytes - offset) return 0;
    memcpy(out, s->payload + offset, bytes); return 1;
}
static int effect_pools(showcase_pools_t *p, const rmgui_draw_stream_t *s,
    unsigned depth, int *scratch_width, int *scratch_height)
{
    if (!s || depth == 32) return 0;
    int ordered = 0;
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        if (!depth && !ordered && (c->op == RMGUI_CMD_CAPTURE || c->op == RMGUI_CMD_BACKDROP_BLUR)) {
            if (!surface(p, s->width, s->height, 1)) return 0;
            ordered = 1;
        }
        if (c->op == RMGUI_CMD_LAYER_SHADOW) {
            rmgui_target_array_args_t array;
            rmgui_target_layer_shadow_args_t a;
            memcpy(&array, c->data, sizeof array);
            if (!payload(s, array.offset, &a, sizeof a)) return 0;
            if (!a.transform.opacity || !a.shadow.color.a) continue;
            int64_t w = (int64_t)c->rect.w + 6 * (int64_t)a.shadow.blur_px;
            int64_t h = (int64_t)c->rect.h + 6 * (int64_t)a.shadow.blur_px;
            if (w > INT_MAX || h > INT_MAX || !surface(p, (int)w, (int)h, 1)) return 0;
        }
        if (c->op == RMGUI_CMD_IMAGE_BLUR || c->op == RMGUI_CMD_BACKDROP_BLUR) {
            rmgui_target_blit_args_t b;
            rmgui_target_blur_args_t a;
            memcpy(&b, c->data, sizeof b);
            if (!payload(s, b.extra, &a, sizeof a) || !isfinite(a.sigma) || a.sigma < 0 || a.sigma > 16384) return 0;
            if (c->rect.w <= 0 || c->rect.h <= 0 || !b.tint.a || a.mask.w <= 0 || a.mask.h <= 0) continue;
            unsigned factor = a.sigma <= 4 ? 1 : a.sigma <= 12 ? 2 : 4;
            while (a.sigma / factor > 4 && factor < 16384) factor *= 2;
            int pad = a.sigma > 0 ? (int)ceil(3.0 * a.sigma) + 2 * (int)factor : 0;
            int64_t w = (int64_t)b.src.w + 2 * pad, h = (int64_t)b.src.h + 2 * pad;
            if (w > INT_MAX || h > INT_MAX) return 0;
            if (a.sigma > 0) {
                if (w > *scratch_width) *scratch_width = (int)w;
                if (h > *scratch_height) *scratch_height = (int)h;
            }
            if (!surface(p, b.src.w, b.src.h, c->op == RMGUI_CMD_BACKDROP_BLUR ? 2 : 1)) return 0;
        }
        if (c->op == RMGUI_CMD_BLIT_FILTERED || c->op == RMGUI_CMD_BLIT_MASKED ||
            c->op == RMGUI_CMD_BLIT_SHAPED || c->op == RMGUI_CMD_COMPOSITE) {
            if (c->resource >= s->resource_count) return 0;
            unsigned kind = s->resources[c->resource].kind;
            if (kind != RMGUI_RESOURCE_SUBSTREAM && kind != RMGUI_RESOURCE_CAPTURE_RGBA) continue;
            rmgui_target_blit_args_t b; memcpy(&b, c->data, sizeof b);
            if (c->op == RMGUI_CMD_COMPOSITE) {
                rmgui_target_composite_args_t a;
                if (!payload(s, b.extra, &a, sizeof a)) return 0;
                if (a.nearest) continue;
            }
            if (c->rect.w <= 0 || c->rect.h <= 0 || b.src.w <= 0 || b.src.h <= 0 ||
                ((int64_t)b.src.w <= 2 * (int64_t)c->rect.w && (int64_t)b.src.h <= 2 * (int64_t)c->rect.h)) continue;
            int w = b.src.w, h = b.src.h;
            if (w > *scratch_width) *scratch_width = w;
            if (h > *scratch_height) *scratch_height = h;
            for (unsigned level = 0; level < 24 &&
                ((int64_t)w > 2 * (int64_t)c->rect.w || (int64_t)h > 2 * (int64_t)c->rect.h); ++level) {
                if ((int64_t)w > 2 * (int64_t)c->rect.w) w /= 2;
                if ((int64_t)h > 2 * (int64_t)c->rect.h) h /= 2;
            }
            if (!surface(p, w, h, 1)) return 0;
        }
    }
    for (size_t i = 0; i < s->resource_count; ++i)
        if (s->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM &&
            !effect_pools(p, s->resources[i].borrowed, depth + 1, scratch_width, scratch_height)) return 0;
    return 1;
}
int showcase_native_pools_require(showcase_pools_t *p, const rmgui_draw_stream_t *s,
    const rmgui_native_external_binding_t *external, size_t external_count, int width, int height)
{
    int scratch_width = 0, scratch_height = 0;
    if (!showcase_pools_require(p, s, external, external_count, width, height) ||
        !effect_pools(p, s, 0, &scratch_width, &scratch_height) ||
        (scratch_width && !surface(p, scratch_width, scratch_height, 2))) return 0;
    static showcase_pools_t rounded_pools;
    memset(&rounded_pools, 0, sizeof rounded_pools);
    rounded_pools.root_width = (p->root_width + 255) / 256 * 256;
    rounded_pools.root_height = (p->root_height + 255) / 256 * 256;
    rounded_pools.staging = p->staging;
    rounded_pools.ramp_rows = p->ramp_rows;
    for (int c = 0; c < SHOWCASE_POOL_CLASSES; ++c)
        for (size_t i = 0; i < p->count[c]; ++i) {
            const rmgui_native_pool_t *source = &p->tiers[c][i];
            rmgui_native_pool_t *tier = showcase_pool_tier(&rounded_pools, c,
                (source->width + 63) / 64 * 64, (source->height + 63) / 64 * 64);
            if (tier == NULL || source->count > SIZE_MAX - tier->count) return 0;
            tier->count += source->count;
        }
    if (showcase_pools_bytes(&rounded_pools) <= SHOWCASE_POOL_BUDGET_BYTES)
        *p = rounded_pools;
    return 1;
}
static size_t rounded(size_t n)
{
    size_t capacity = 256;
    while (capacity < n) capacity *= 2;
    return capacity;
}
int showcase_native_require(showcase_native_capacity_t *out, const rmgui_draw_stream_t *stream)
{
    showcase_native_capacity_t c = {0};
    if (!out || !inventory(&c, stream, 0)) return 0;
    c.instances = rounded(c.instances); c.vertices = rounded(c.vertices);
    c.indices = rounded(c.indices); c.parameters = rounded(c.parameters);
    c.runs = rounded(c.runs); c.passes = rounded(c.passes);
    c.dependencies = rounded(c.dependencies);
    *out = c;
    return 1;
}
int showcase_native_cover(const showcase_native_capacity_t *have, const showcase_native_capacity_t *need)
{
    return have->instances >= need->instances && have->vertices >= need->vertices &&
        have->indices >= need->indices && have->parameters >= need->parameters &&
        have->runs >= need->runs && have->passes >= need->passes &&
        have->dependencies >= need->dependencies;
}
rmgui_native_desc_t showcase_native_desc(const showcase_pools_t *pools,
    const showcase_native_capacity_t *capacity)
{
    rmgui_native_desc_t desc = {.storage = showcase_pools_desc(pools),
        .vertices = capacity->vertices, .indices = capacity->indices,
        .parameters = capacity->parameters, .runs = capacity->runs,
        .passes = capacity->passes, .dependencies = capacity->dependencies};
    desc.storage.instances = capacity->instances;
    return desc;
}
const char *showcase_native_op_name(unsigned opcode)
{
    static const char *const names[] = {
        "REPLACE", "RECT", "PIXEL", "HLINE", "VLINE", "OUTLINE", "ROUNDED", "LINE",
        "VGRAD", "AA_DISC", "AA_RING", "AA_LINE", "AA_POLYGON", "BLIT", "BLIT_SCALED",
        "BLIT_STRETCH", "BLIT_FILTERED", "BLIT_MASKED", "BLIT_SHAPED", "NINE", "TILE",
        "GLYPH", "LAYER", "COMPOSITE", "GRADIENT_LINEAR", "GRADIENT_RADIAL",
        "STROKE_ROUNDED", "GLOW_ROUNDED", "FRAME_SHADOW", "LAYER_SHADOW",
        "BACKDROP_RADIAL", "BACKDROP_NOISE", "BACKDROP_TILE", "EMBOSS", "PARTICLES",
        "MASK_FILL", "INVERT", "CAPTURE", "NINE_SHADE", "TILE_SHADE", "AA_ELLIPSE",
        "IMAGE_BLUR", "BACKDROP_BLUR", "PATH_FILL", "PATH_STROKE",
        "CONIC_GRADIENT", "FILL_ROUNDED_CORNERS", "RECT_BORDER",
        "NINE_FILTERED", "TILE_FILTERED", "GLYPH_RUN"
    };
    _Static_assert(sizeof names / sizeof names[0] == RMGUI_CMD_COUNT,
        "showcase native opcode names must cover the IR");
    return opcode < sizeof names / sizeof names[0] ? names[opcode] : "unknown";
}

showcase_native_provenance_t *showcase_native_provenance_create(int width, int height)
{
    showcase_native_provenance_t *p = calloc(1, sizeof *p);
    if (!p) return NULL;
    p->width = width; p->height = height;
    p->pixels = calloc((size_t)width * (size_t)height, sizeof *p->pixels);
    p->rgba = calloc((size_t)width * (size_t)height, 4);
    p->reference = calloc((size_t)width * (size_t)height, 4);
    p->scratch = malloc(32 * 1024 * 1024);
    if (!p->pixels || !p->rgba || !p->reference || !p->scratch) {
        showcase_native_provenance_release(p); return NULL;
    }
    return p;
}
void showcase_native_provenance_release(showcase_native_provenance_t *p)
{
    if (!p) return;
    free(p->pixels); free(p->rgba); free(p->reference); free(p->scratch);
    free(p->over_alpha); free(p);
}
static unsigned provenance_set(showcase_native_provenance_t *p, const uint64_t bits[4])
{
    uint64_t hash = bits[0] ^ (bits[1] * UINT64_C(11400714819323198485)) ^
        (bits[2] >> 13) ^ (bits[3] * UINT64_C(1099511628211));
    size_t at = (size_t)(hash ^ (hash >> 32)) & 8191;
    for (size_t i = 0; i < 8192; ++i, at = (at + 1) & 8191) {
        unsigned id = p->hash[at];
        if (id && memcmp(p->sets[id - 1], bits, sizeof p->sets[0]) == 0) return id - 1;
        if (!id) {
            if (p->count == 4096) return 4096;
            unsigned next = (unsigned)p->count++;
            memcpy(p->sets[next], bits, sizeof p->sets[0]);
            p->hash[at] = (uint16_t)(next + 1); return next;
        }
    }
    return 4096;
}
static unsigned authored_alpha(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    if ((c->op >= RMGUI_CMD_AA_DISC && c->op <= RMGUI_CMD_AA_LINE) || c->op == RMGUI_CMD_AA_ELLIPSE) {
        rmgui_target_aa_args_t a; memcpy(&a, c->data, sizeof a); return a.color.a;
    }
    if ((c->op >= RMGUI_CMD_BLIT && c->op <= RMGUI_CMD_TILE) || c->op == RMGUI_CMD_COMPOSITE ||
        c->op == RMGUI_CMD_NINE_SHADE || c->op == RMGUI_CMD_TILE_SHADE) {
        rmgui_target_blit_args_t a; memcpy(&a, c->data, sizeof a); return a.tint.a;
    }
    if (c->op == RMGUI_CMD_AA_POLYGON || c->op == RMGUI_CMD_GLYPH_RUN) {
        rmgui_target_array_args_t a; memcpy(&a, c->data, sizeof a); return a.color.a;
    }
    if (c->op <= RMGUI_CMD_LINE || c->op == RMGUI_CMD_GLYPH) return c->data[3];
    (void)s; return 255;
}
static int geometry(unsigned op)
{
    return op == RMGUI_CMD_ROUNDED || op == RMGUI_CMD_LINE ||
        (op >= RMGUI_CMD_AA_DISC && op <= RMGUI_CMD_AA_POLYGON) ||
        op == RMGUI_CMD_STROKE_ROUNDED || op == RMGUI_CMD_GLOW_ROUNDED || op == RMGUI_CMD_AA_ELLIPSE;
}
static unsigned alpha_at(const showcase_native_provenance_t *p, int x, int y)
{
    if (x < 0 || y < 0 || x >= p->width || y >= p->height) return 0;
    return p->rgba[((size_t)y * (size_t)p->width + (size_t)x) * 4 + 3];
}
static int mesh_insertion_command(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c)
{
    if (c->op != RMGUI_CMD_COMPOSITE || c->resource >= s->resource_count ||
        s->resources[c->resource].kind != RMGUI_RESOURCE_PINNED_RGBA) return 0;
    int count = rmgui_showcase_mesh_item_count();
    for (int i = 0; i < count; ++i) {
        rmgui_showcase_mesh_item_t item;
        if (rmgui_showcase_mesh_item(i, &item) == 0 &&
            s->resources[c->resource].borrowed == item.underlay) return 1;
    }
    return 0;
}
static int command_over(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    if (c->op == RMGUI_CMD_LAYER_SHADOW && c->flags == 1) {
        rmgui_target_array_args_t a;
        rmgui_target_layer_shadow_args_t layer;
        memcpy(&a, c->data, sizeof a);
        memcpy(&layer, s->payload + a.offset, sizeof layer);
        return layer.shadow.mode == RMGUI_DRAW_MODE_OVER;
    }
    return !(c->flags & 1) && c->op != RMGUI_CMD_INVERT;
}
int showcase_native_provenance_build(showcase_native_provenance_t *p,
    const rmgui_draw_stream_t *s,
    rmgui_rect_t (*bounds)(const rmgui_draw_stream_t *, const rmgui_draw_command_t *))
{
    if (!p || !s || !bounds) return 0;
    memset(p->pixels, 0, (size_t)p->width * (size_t)p->height * sizeof *p->pixels);
    memset(p->rgba, 0, (size_t)p->width * (size_t)p->height * 4);
    memset(p->hash, 0, sizeof p->hash); p->count = 0;
    const uint64_t empty[4] = {0}; (void)provenance_set(p, empty);
    rmgui_fb_t fb = {p->width, p->height, p->rgba};
    memset(p->reference, 0, (size_t)p->width * (size_t)p->height * 4);
    rmgui_fb_t reference = {p->width, p->height, p->reference};
    rmgui_rect_t sheet = {0, 0, p->width, p->height}, previous = {0};
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        if (c->op == RMGUI_CMD_CAPTURE) continue;
        if (((c->op >= RMGUI_CMD_BLIT && c->op <= RMGUI_CMD_TILE) || c->op == RMGUI_CMD_COMPOSITE) &&
            c->resource < s->resource_count && s->resources[c->resource].kind == RMGUI_RESOURCE_PINNED_RGBA) {
            const rmgui_fb_t *source = s->resources[c->resource].borrowed;
            if (source && !source->pixels) continue;
        }
        rmgui_rect_t r = bounds(s, c);
        if (c->op == RMGUI_CMD_AA_ELLIPSE) r = c->clip;
        r = rmgui_rect_intersect(r, sheet);
        for (int y = previous.y; y < previous.y + previous.h; ++y)
            memset(p->rgba + ((size_t)y * (size_t)p->width + (size_t)previous.x) * 4, 0, (size_t)previous.w * 4);
        rmgui_draw_stream_t one = *s;
        one.commands = (rmgui_draw_command_t *)(void *)c; one.command_count = 1;
        int mixed_shadow = 0;
        if (c->op == RMGUI_CMD_LAYER_SHADOW && c->flags == 0) {
            rmgui_target_array_args_t a;
            rmgui_target_layer_shadow_args_t layer;
            memcpy(&a, c->data, sizeof a);
            memcpy(&layer, s->payload + a.offset, sizeof layer);
            mixed_shadow = layer.shadow.mode != RMGUI_DRAW_MODE_OVER;
        }
        if (mixed_shadow) {
            if (!p->over_alpha) p->over_alpha = malloc((size_t)p->width * (size_t)p->height);
            if (!p->over_alpha) return 0;
            rmgui_draw_command_t layer = *c;
            layer.op = RMGUI_CMD_LAYER;
            one.commands = &layer;
            if (rmgui__target_replay_stream(&one, &fb, p->scratch, 32 * 1024 * 1024) != 0) return 0;
            for (int y = r.y; y < r.y + r.h; ++y) {
                for (int x = r.x; x < r.x + r.w; ++x)
                    p->over_alpha[(size_t)y * (size_t)p->width + (size_t)x] = (unsigned char)alpha_at(p, x, y);
                memset(p->rgba + ((size_t)y * (size_t)p->width + (size_t)r.x) * 4, 0, (size_t)r.w * 4);
            }
            one.commands = (rmgui_draw_command_t *)(void *)c;
        }
        if (rmgui__target_replay_stream(&one, &reference, p->scratch, 32 * 1024 * 1024) != 0) return 0;
        if (rmgui__target_replay_stream(&one, &fb, p->scratch, 32 * 1024 * 1024) != 0) return 0;
        previous = r;
        unsigned maximum = 0;
        for (int y = r.y; y < r.y + r.h; ++y) for (int x = r.x; x < r.x + r.w; ++x) {
            unsigned a = alpha_at(p, x, y); if (a > maximum) maximum = a;
        }
        /* A glyph run is judged as the glyphs it places. */
        unsigned op = c->op == RMGUI_CMD_GLYPH_RUN ? RMGUI_CMD_GLYPH : c->op;
        uint64_t bit = UINT64_C(1) << op;
        int translucent = authored_alpha(s, c) < 255;
        int copy = c->op == RMGUI_CMD_REPLACE ||
            (c->op >= RMGUI_CMD_BLIT && c->op <= RMGUI_CMD_BLIT_FILTERED);
        int insertion = mesh_insertion_command(s, c);
        int over = !copy && command_over(s, c);
        rmgui_rect_t expanded = {r.x - 1, r.y - 1, r.w + 2, r.h + 2};
        expanded = rmgui_rect_intersect(expanded, sheet);
        for (int y = expanded.y; y < expanded.y + expanded.h; ++y)
            for (int x = expanded.x; x < expanded.x + expanded.w; ++x) {
                unsigned alpha = alpha_at(p, x, y);
                int edge = geometry(c->op) && alpha > 0 && alpha < maximum;
                int geometric = geometry(c->op) || c->op == RMGUI_CMD_LAYER ||
                    c->op == RMGUI_CMD_LAYER_SHADOW || c->op == RMGUI_CMD_BLIT_MASKED ||
                    c->op == RMGUI_CMD_BLIT_SHAPED || c->op == RMGUI_CMD_COMPOSITE;
                if (geometric)
                    for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx)
                        if ((alpha_at(p, x + dx, y + dy) > 0) != (alpha > 0)) edge = 1;
                int inside = x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
                int copied = copy && inside;
                if (!alpha && !edge && !copied && !(insertion && inside) &&
                    !(c->op == RMGUI_CMD_INVERT && inside)) continue;
                size_t pixel = (size_t)y * (size_t)p->width + (size_t)x;
                uint64_t bits[4]; memcpy(bits, p->sets[p->pixels[pixel]], sizeof bits);
                uint64_t epoch = copied ? 0 : bits[3] & 1024u;
                if (insertion && inside) epoch = 1024u;
                int over_coverage = alpha && (!mixed_shadow || (inside && p->over_alpha[pixel]));
                uint64_t final_over = !insertion && over && over_coverage && epoch ? 2048u : 0;
                if (!alpha && !copied && !(insertion && inside)) final_over = bits[3] & 2048u;
                int reset = copied || (alpha == 255 && !(c->flags & 1) &&
                    c->op != RMGUI_CMD_INVERT && c->op != RMGUI_CMD_LAYER_SHADOW);
                if (reset) memset(bits, 0, sizeof bits);
                bits[0] |= bit;
                if (edge) bits[1] |= bit;
                int source_translucent = translucent || (alpha > 0 && alpha < 255);
                if (source_translucent) bits[2] |= bit;
                bits[3] = (uint64_t)op + 1 + (bits[1] ? 256u : 0u) +
                    (source_translucent ? 512u : 0u) + epoch + final_over;
                unsigned id = provenance_set(p, bits);
                if (id == 4096) return 0;
                p->pixels[pixel] = (uint16_t)id;
            }
    }
    return 1;
}
