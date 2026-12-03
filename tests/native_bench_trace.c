#include "native_bench_trace.h"
#include "target_composite.h"
#include "../showcase/gpu/rmgui_showcase_native.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct { unsigned min, max, partial; } alpha_range;

static void alpha_add(alpha_range *range, unsigned alpha)
{
    if (alpha < range->min) range->min = alpha;
    if (alpha > range->max) range->max = alpha;
    if (alpha > 0 && alpha < 255) range->partial = 1;
}

static alpha_range resource_alpha(const rmgui_draw_stream_t *s,
    const rmgui_draw_resource_t *r, rmgui_rect_t crop)
{
    alpha_range range = {255, 0, 0};
    const unsigned char *pixels;
    size_t stride, channels;
    switch (r->kind) {
    case RMGUI_RESOURCE_SUBSTREAM: case RMGUI_RESOURCE_CAPTURE_RGBA:
        /* Their pixels do not exist yet at sealed-stream census time. */
        return (alpha_range){0, 255, 1};
    case RMGUI_RESOURCE_PINNED_RGBA: {
        const rmgui_fb_t *fb = r->borrowed;
        pixels = fb->pixels; channels = 4; stride = (size_t)r->width * 4;
        break;
    }
    case RMGUI_RESOURCE_PINNED_MASK: {
        const rmgui_mask_t *mask = r->borrowed;
        pixels = mask->coverage; channels = 1; stride = (size_t)r->width;
        break;
    }
    case RMGUI_RESOURCE_GLYPH:
        pixels = s->payload + r->offset; channels = 1; stride = (size_t)r->stride;
        break;
    case RMGUI_RESOURCE_SNAPSHOT_RGBA:
        pixels = s->payload + r->offset; channels = 4; stride = (size_t)r->width * 4;
        break;
    default: return (alpha_range){0, 0, 0};
    }
    int64_t left = crop.x, top = crop.y, right = left + crop.w, bottom = top + crop.h;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > r->width) right = r->width;
    if (bottom > r->height) bottom = r->height;
    for (int64_t y = top; y < bottom; ++y)
        for (int64_t x = left; x < right; ++x)
            alpha_add(&range, pixels[(size_t)y * stride + (size_t)x * channels + channels - 1]);
    return range.max ? range : (alpha_range){0, 0, 0};
}

typedef struct {
    uint32_t resource;
    rmgui_rect_t crop;
    alpha_range alpha;
    int occupied;
} alpha_entry;

typedef struct {
    const rmgui_draw_stream_t *stream;
    alpha_entry *entries;
    size_t capacity;
} alpha_cache;

static alpha_range source_alpha(alpha_cache *cache, uint32_t resource, rmgui_rect_t crop)
{
    const uint32_t key[] = {resource, (uint32_t)crop.x, (uint32_t)crop.y,
        (uint32_t)crop.w, (uint32_t)crop.h};
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < sizeof key / sizeof *key; ++i)
        hash = (hash ^ key[i]) * UINT64_C(1099511628211);
    for (size_t probes = 0; probes < cache->capacity; ++probes) {
        alpha_entry *entry = &cache->entries[(size_t)(hash + probes) & (cache->capacity - 1)];
        if (!entry->occupied) {
            entry->resource = resource; entry->crop = crop;
            entry->alpha = resource_alpha(cache->stream, &cache->stream->resources[resource], crop);
            entry->occupied = 1;
            return entry->alpha;
        }
        if (entry->resource == resource && entry->crop.x == crop.x && entry->crop.y == crop.y &&
            entry->crop.w == crop.w && entry->crop.h == crop.h) return entry->alpha;
    }
    abort(); /* At most two source queries per command; table is sized at <=1/2 load. */
}

static alpha_range full_alpha(alpha_cache *cache, uint32_t resource)
{
    const rmgui_draw_resource_t *r = &cache->stream->resources[resource];
    return source_alpha(cache, resource, (rmgui_rect_t){0, 0, r->width, r->height});
}

static alpha_range alpha_product(alpha_range a, alpha_range b)
{
    unsigned min = (a.min * b.min + 127) / 255, max = (a.max * b.max + 127) / 255;
    return (alpha_range){min, max, max > 0 && (max < 255 || a.partial || b.partial)};
}

static int partial_alpha(alpha_range a)
{
    return a.partial != 0;
}

static const unsigned char *command_payload(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c)
{
    rmgui_target_array_args_t a;
    memcpy(&a, c->data, sizeof a);
    return s->payload + a.offset;
}

static int translucent_command(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, rmgui_rect_t covered, alpha_cache *cache)
{
    alpha_range color;
    switch (c->op) {
    case RMGUI_CMD_REPLACE: case RMGUI_CMD_VGRAD: case RMGUI_CMD_BLIT:
    case RMGUI_CMD_BLIT_SCALED: case RMGUI_CMD_BLIT_STRETCH:
    case RMGUI_CMD_BLIT_FILTERED: case RMGUI_CMD_CAPTURE: case RMGUI_CMD_INVERT:
        return 0; /* Copy/replace/read-only operations do not blend. */
    case RMGUI_CMD_RECT: case RMGUI_CMD_PIXEL: case RMGUI_CMD_HLINE:
    case RMGUI_CMD_VLINE: case RMGUI_CMD_OUTLINE: case RMGUI_CMD_ROUNDED:
    case RMGUI_CMD_LINE: {
        rmgui_target_basic_args_t a;
        memcpy(&a, c->data, sizeof a);
        return a.color.a > 0 && a.color.a < 255;
    }
    case RMGUI_CMD_GLYPH: case RMGUI_CMD_MASK_FILL: {
        rmgui_target_basic_args_t a;
        memcpy(&a, c->data, sizeof a);
        color = (alpha_range){a.color.a, a.color.a, a.color.a > 0 && a.color.a < 255};
        alpha_range coverage;
        if (c->op == RMGUI_CMD_GLYPH)
            coverage = source_alpha(cache, c->resource, (rmgui_rect_t){
                covered.x - c->rect.x, covered.y - c->rect.y, covered.w, covered.h});
        else coverage = full_alpha(cache, c->resource);
        return partial_alpha(alpha_product(color, coverage));
    }
    case RMGUI_CMD_AA_DISC: case RMGUI_CMD_AA_RING: case RMGUI_CMD_AA_LINE:
    case RMGUI_CMD_AA_ELLIPSE: {
        rmgui_target_aa_args_t a;
        memcpy(&a, c->data, sizeof a);
        return a.color.a != 0;
    }
    case RMGUI_CMD_AA_POLYGON: {
        rmgui_target_array_args_t a;
        memcpy(&a, c->data, sizeof a);
        return a.color.a != 0;
    }
    case RMGUI_CMD_BLIT_MASKED: case RMGUI_CMD_BLIT_SHAPED:
    case RMGUI_CMD_NINE: case RMGUI_CMD_TILE: case RMGUI_CMD_COMPOSITE:
    case RMGUI_CMD_NINE_SHADE: case RMGUI_CMD_TILE_SHADE: {
        rmgui_target_blit_args_t blit;
        memcpy(&blit, c->data, sizeof blit);
        alpha_range tint = {blit.tint.a, blit.tint.a, blit.tint.a > 0 && blit.tint.a < 255};
        if (c->op == RMGUI_CMD_NINE_SHADE || c->op == RMGUI_CMD_TILE_SHADE) {
            rmgui_target_shade_args_t a;
            memcpy(&a, s->payload + blit.extra, sizeof a);
            tint = (alpha_range){255, 0, 0};
            alpha_add(&tint, a.low.a);
            alpha_add(&tint, a.high.a);
            if (a.stops == 3) alpha_add(&tint, a.middle.a);
            if (tint.max && tint.min < 255) tint.partial = 1;
        }
        alpha_range source = source_alpha(cache, c->resource, blit.src);
        if (c->op == RMGUI_CMD_BLIT_MASKED || c->op == RMGUI_CMD_BLIT_SHAPED ||
            c->op == RMGUI_CMD_COMPOSITE)
            source.partial = source.max > 0 && source.min < 255;
        color = alpha_product(source, tint);
        if (c->op == RMGUI_CMD_BLIT_SHAPED)
            color = alpha_product(color, full_alpha(cache, blit.extra));
        if (c->op == RMGUI_CMD_COMPOSITE) {
            rmgui_target_composite_args_t a;
            memcpy(&a, s->payload + blit.extra, sizeof a);
            if (a.shape_resource != UINT32_MAX)
                color = alpha_product(color, full_alpha(cache, a.shape_resource));
        }
        if (c->op == RMGUI_CMD_BLIT_MASKED) {
            rmgui_target_mask_args_t a;
            memcpy(&a, s->payload + blit.extra, sizeof a);
            if (a.radius > 0 && color.max) color.partial = 1;
        } else if (c->op == RMGUI_CMD_COMPOSITE) {
            rmgui_target_composite_args_t a;
            memcpy(&a, s->payload + blit.extra, sizeof a);
            if (a.radius > 0 && color.max) color.partial = 1;
        }
        return partial_alpha(color);
    }
    case RMGUI_CMD_LAYER: case RMGUI_CMD_LAYER_SHADOW: {
        rmgui_target_layer_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        if (c->op == RMGUI_CMD_LAYER_SHADOW) {
            rmgui_target_layer_shadow_args_t shadow;
            memcpy(&shadow, command_payload(s, c), sizeof shadow);
            if (shadow.shadow.color.a) return 1;
        }
        return a.transform.opacity != 0;
    }
    case RMGUI_CMD_GRADIENT_LINEAR: case RMGUI_CMD_GRADIENT_RADIAL: {
        rmgui_target_gradient_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        color = (alpha_range){255, 0, 0};
        for (int i = 0; i < a.count; ++i) {
            rmgui_gradient_stop_t stop;
            memcpy(&stop, s->payload + a.stops_offset + (size_t)i * sizeof stop, sizeof stop);
            alpha_add(&color, stop.color.a);
        }
        if (color.max && color.min < 255) color.partial = 1;
        return partial_alpha(color);
    }
    case RMGUI_CMD_STROKE_ROUNDED: case RMGUI_CMD_GLOW_ROUNDED: {
        rmgui_target_rounded_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        return a.color.a != 0;
    }
    case RMGUI_CMD_FRAME_SHADOW: {
        rmgui_target_shadow_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        return a.color.a != 0;
    }
    case RMGUI_CMD_BACKDROP_RADIAL: case RMGUI_CMD_BACKDROP_NOISE: {
        rmgui_target_backdrop_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        color = (alpha_range){255, 0, 0};
        for (size_t i = 0; i < 256; ++i) {
            rmgui_color_t entry;
            memcpy(&entry, s->payload + a.palette_offset + i * sizeof entry, sizeof entry);
            alpha_add(&color, entry.a);
        }
        return partial_alpha(color);
    }
    case RMGUI_CMD_BACKDROP_TILE: {
        rmgui_target_backdrop_tile_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        color = full_alpha(cache, c->resource);
        if (a.shape_resource != UINT32_MAX)
            color = alpha_product(color, full_alpha(cache, a.shape_resource));
        return partial_alpha(color);
    }
    case RMGUI_CMD_EMBOSS: {
        rmgui_target_emboss_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        return full_alpha(cache, c->resource).max && (a.light.a || a.dark.a);
    }
    case RMGUI_CMD_PARTICLES: {
        rmgui_target_particles_args_t a;
        memcpy(&a, command_payload(s, c), sizeof a);
        for (size_t i = 0; i < a.count; ++i) {
            rmgui_particle_t particle;
            memcpy(&particle, s->payload + a.pool_offset + i * sizeof particle, sizeof particle);
            if (particle.life_ms && particle.age_ms < particle.life_ms && particle.color.a)
                return 1;
        }
        return 0;
    }
    default: return 0;
    }
}

static int64_t floor_divide(int64_t value, int64_t divisor)
{
    return value >= 0 ? value / divisor : -((-value + divisor - 1) / divisor);
}

static rmgui_rect_t aa_rect(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c)
{
    int64_t left, top, right, bottom;
    if (c->op == RMGUI_CMD_AA_POLYGON) {
        rmgui_target_array_args_t a;
        memcpy(&a, c->data, sizeof a);
        left = top = INT64_MAX; right = bottom = INT64_MIN;
        for (int i = 0; i < a.count; ++i) {
            rmgui_draw_point_t point;
            memcpy(&point, s->payload + a.offset + (size_t)i * sizeof point, sizeof point);
            int64_t x = floor_divide((int64_t)point.x_q16 + 128, 256);
            int64_t y = floor_divide((int64_t)point.y_q16 + 128, 256);
            if (x < left) left = x;
            if (x > right) right = x;
            if (y < top) top = y;
            if (y > bottom) bottom = y;
        }
    } else {
        rmgui_target_aa_args_t a;
        memcpy(&a, c->data, sizeof a);
        int64_t x = floor_divide((int64_t)a.from.x_q16 + 128, 256);
        int64_t y = floor_divide((int64_t)a.from.y_q16 + 128, 256);
        int64_t rx = floor_divide((int64_t)a.width + 128, 256), ry = rx;
        left = right = x; top = bottom = y;
        if (c->op == RMGUI_CMD_AA_LINE) {
            int64_t tx = floor_divide((int64_t)a.to.x_q16 + 128, 256);
            int64_t ty = floor_divide((int64_t)a.to.y_q16 + 128, 256);
            if (tx < left) left = tx;
            if (tx > right) right = tx;
            if (ty < top) top = ty;
            if (ty > bottom) bottom = ty;
            rx = ry = ((int64_t)a.width + 256) / 512;
        } else if (c->op == RMGUI_CMD_AA_ELLIPSE) {
            rx = floor_divide((int64_t)a.to.x_q16 + 128, 256);
            ry = floor_divide((int64_t)a.to.y_q16 + 128, 256);
        }
        if (rx <= 0 || ry <= 0) return (rmgui_rect_t){0, 0, 0, 0};
        left -= rx; right += rx; top -= ry; bottom += ry;
    }
    int64_t x = floor_divide(left, 256), y = floor_divide(top, 256);
    return (rmgui_rect_t){(int)x, (int)y,
        (int)(floor_divide(right, 256) - x + 1),
        (int)(floor_divide(bottom, 256) - y + 1)};
}

static rmgui_rect_t coverage_rect(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c)
{
    int64_t x = c->rect.x, y = c->rect.y, w = c->rect.w, h = c->rect.h;
    switch (c->op) {
    case RMGUI_CMD_PIXEL: w = h = 1; break;
    case RMGUI_CMD_HLINE: h = 1; break;
    case RMGUI_CMD_VLINE: h = w; w = 1; break;
    case RMGUI_CMD_LINE:
        x = c->rect.x < c->rect.w ? c->rect.x : c->rect.w;
        y = c->rect.y < c->rect.h ? c->rect.y : c->rect.h;
        w = llabs((long long)c->rect.w - c->rect.x) + 1;
        h = llabs((long long)c->rect.h - c->rect.y) + 1;
        break;
    case RMGUI_CMD_GLYPH:
        w = s->resources[c->resource].width; h = s->resources[c->resource].height;
        break;
    case RMGUI_CMD_AA_DISC: case RMGUI_CMD_AA_RING: case RMGUI_CMD_AA_LINE:
    case RMGUI_CMD_AA_POLYGON: case RMGUI_CMD_AA_ELLIPSE: {
        rmgui_rect_t r = aa_rect(s, c);
        x = r.x; y = r.y; w = r.w; h = r.h;
        break;
    }
    case RMGUI_CMD_LAYER: case RMGUI_CMD_LAYER_SHADOW: {
        rmgui_target_layer_shadow_args_t a = {0};
        memcpy(&a, command_payload(s, c), c->op == RMGUI_CMD_LAYER ?
            sizeof(rmgui_target_layer_args_t) : sizeof a);
        rmgui_rect_t r = rmgui_layer_bounds(c->rect, &a.transform,
            c->op == RMGUI_CMD_LAYER_SHADOW ? &a.shadow : NULL, 400);
        x = r.x; y = r.y; w = r.w; h = r.h;
        break;
    }
    case RMGUI_CMD_FRAME_SHADOW: case RMGUI_CMD_GLOW_ROUNDED: {
        int blur;
        if (c->op == RMGUI_CMD_FRAME_SHADOW) {
            rmgui_target_shadow_args_t a;
            memcpy(&a, command_payload(s, c), sizeof a); blur = a.blur;
        } else {
            rmgui_target_rounded_args_t a;
            memcpy(&a, command_payload(s, c), sizeof a); blur = a.value;
        }
        int64_t halo = blur > 0 ? (int64_t)3 * blur : 0;
        x -= halo; y -= halo; w += 2 * halo; h += 2 * halo;
        break;
    }
    case RMGUI_CMD_PARTICLES:
        /* One pool command covers its recorded extent, constrained by clip. */
        x = c->clip.x; y = c->clip.y; w = c->clip.w; h = c->clip.h;
        break;
    default: break;
    }
    int64_t right = x + (w > 0 ? w : 0), bottom = y + (h > 0 ? h : 0);
    int64_t clip_right = (int64_t)c->clip.x + c->clip.w;
    int64_t clip_bottom = (int64_t)c->clip.y + c->clip.h;
    if (x < c->clip.x) x = c->clip.x;
    if (y < c->clip.y) y = c->clip.y;
    if (right > clip_right) right = clip_right;
    if (bottom > clip_bottom) bottom = clip_bottom;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > s->width) right = s->width;
    if (bottom > s->height) bottom = s->height;
    if (right <= x || bottom <= y) return (rmgui_rect_t){0, 0, 0, 0};
    return (rmgui_rect_t){(int)x, (int)y, (int)(right - x), (int)(bottom - y)};
}

/* Count one translucent command's coverage in the 2D difference array. */
static void depth_mark(const rmgui_draw_stream_t *s, const rmgui_draw_command_t *c,
    alpha_cache *cache, int64_t *difference, size_t stride)
{
    rmgui_rect_t r = coverage_rect(s, c);
    if (r.w <= 0 || r.h <= 0 || !translucent_command(s, c, r, cache)) return;
    size_t left = (size_t)r.x, right = left + (size_t)r.w;
    size_t top = (size_t)r.y * stride, bottom = ((size_t)r.y + (size_t)r.h) * stride;
    ++difference[top + left]; --difference[top + right];
    --difference[bottom + left]; ++difference[bottom + right];
}

static int scope_depth(const rmgui_draw_stream_t *s, unsigned nesting, size_t *maximum)
{
    if (!s || s->phase != 1 || s->status != RMGUI_TARGET_OK ||
        nesting >= RMGUI_TARGET_LAYER_DEPTH_MAX || s->width < 0 || s->height < 0 ||
        s->command_count > s->command_capacity || s->resource_count > s->resource_capacity ||
        (s->command_count && !s->commands) || (s->resource_count && !s->resources) ||
        s->command_count > (uint64_t)INT64_MAX / 4) return 0;
    if (!s->command_count) return 1;
    size_t stride = (size_t)s->width + 1, rows = (size_t)s->height + 1;
    if (stride > SIZE_MAX / rows / sizeof(int64_t)) return 0;
    size_t source_commands = 0, capacity = 0;
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        if (c->op == RMGUI_CMD_GLYPH_RUN) {
            rmgui_target_array_args_t a;
            memcpy(&a, c->data, sizeof a);
            source_commands += a.count > 0 ? (size_t)a.count : 0;
        } else if (c->resource < s->resource_count) ++source_commands;
    }
    if (source_commands) {
        if (source_commands > SIZE_MAX / 4) return 0;
        capacity = 1;
        while (capacity < source_commands * 4) {
            if (capacity > SIZE_MAX / 2) return 0;
            capacity *= 2;
        }
        if (capacity > SIZE_MAX / sizeof(alpha_entry)) return 0;
    }
    int64_t *difference = calloc(stride * rows, sizeof *difference);
    alpha_cache cache = {.stream = s, .capacity = capacity,
        .entries = capacity ? calloc(capacity, sizeof(alpha_entry)) : NULL};
    if (!difference || (capacity && !cache.entries)) {
        free(difference); free(cache.entries); return 0;
    }
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        if (c->op != RMGUI_CMD_GLYPH_RUN) {
            depth_mark(s, c, &cache, difference, stride);
            continue;
        }
        /* Each placement is the GLYPH it stands for. */
        rmgui_target_array_args_t a;
        memcpy(&a, c->data, sizeof a);
        const rmgui_target_glyph_t *run = (const void *)(s->payload + a.offset);
        rmgui_draw_command_t glyph = {.op = RMGUI_CMD_GLYPH, .clip = c->clip};
        rmgui_target_basic_args_t args = {.color = a.color};
        memcpy(glyph.data, &args, sizeof args);
        for (int j = 0; j < a.count; ++j) {
            glyph.resource = run[j].resource;
            glyph.rect = (rmgui_rect_t){run[j].x, run[j].y, 0, 0};
            depth_mark(s, &glyph, &cache, difference, stride);
        }
    }
    for (int y = 0; y < s->height; ++y) {
        int64_t row = 0;
        for (int x = 0; x < s->width; ++x) {
            size_t at = (size_t)y * stride + (size_t)x;
            row += difference[at];
            difference[at] = row + (y ? difference[at - stride] : 0);
            if ((size_t)difference[at] > *maximum) *maximum = (size_t)difference[at];
        }
    }
    free(difference); free(cache.entries);
    /* Offscreen scopes have independent destinations, not stacked parent draws. */
    for (size_t i = 0; i < s->command_count; ++i) {
        const rmgui_draw_command_t *c = &s->commands[i];
        if ((c->op == RMGUI_CMD_LAYER || c->op == RMGUI_CMD_LAYER_SHADOW ||
             c->op == RMGUI_CMD_COMPOSITE) && c->resource < s->resource_count &&
            s->resources[c->resource].kind == RMGUI_RESOURCE_SUBSTREAM &&
            !scope_depth(s->resources[c->resource].borrowed, nesting + 1, maximum)) return 0;
    }
    return 1;
}

static native_bench_aggregate aggregate_row(size_t depth)
{
    double increment = depth < 64 ? 0.0 : 0.5 * log2((double)depth / 32.0);
    if (increment > 2.0) increment = 2.0;
    return (native_bench_aggregate){depth, 2.0 + increment, 1.0 + increment};
}

int native_bench_aggregate_census(const rmgui_draw_stream_t *stream,
    native_bench_aggregate *aggregate)
{
    size_t depth = 0;
    if (!aggregate || !scope_depth(stream, 0, &depth)) return 0;
    *aggregate = aggregate_row(depth);
    return 1;
}

rmgui_native_stats_t native_bench_counters(rmgui_native_stats_t before,
    rmgui_native_stats_t after)
{
    after.draws -= before.draws;
    after.submissions -= before.submissions;
    return after;
}

static void array_print(FILE *out, const size_t *values, size_t count)
{
    fputc('[', out);
    for (size_t i = 0; i < count; ++i) fprintf(out, "%s%zu", i ? "," : "", values[i]);
    fputc(']', out);
}

void native_bench_counters_print(FILE *out, const rmgui_native_stats_t *s)
{
    fputs("{\"commands\":", out);
    array_print(out, s->commands, RMGUI_NATIVE_OPCODE_CAPACITY);
#define FIELD(name) fprintf(out, ",\"" #name "\":%zu", s->name)
    FIELD(culled_commands); FIELD(instances); FIELD(triangles); FIELD(fringe_vertices);
    FIELD(runs); FIELD(draws); FIELD(submissions);
    FIELD(pipeline_changes); FIELD(binding_changes); FIELD(scissor_changes);
    fputs(",\"flushes\":", out); array_print(out, s->flushes, RMGUI_NATIVE_FLUSH_REASONS);
    FIELD(glyph_hits); FIELD(glyph_misses); FIELD(image_hits); FIELD(image_misses);
    FIELD(compared_bytes); FIELD(hashed_bytes); FIELD(glyph_upload_bytes);
    FIELD(image_upload_bytes); FIELD(staging_upload_bytes); FIELD(instance_upload_bytes);
    FIELD(index_upload_bytes); FIELD(retained_geometry_hits);
    fputs(",\"gpu_bytes\":", out); array_print(out, s->gpu_bytes, RMGUI_NATIVE_MEMORY_CLASSES);
    fputs(",\"peak_gpu_bytes\":", out); array_print(out, s->peak_gpu_bytes, RMGUI_NATIVE_MEMORY_CLASSES);
    FIELD(pool_slots); FIELD(pool_slots_used); FIELD(allocations); FIELD(recreations);
    FIELD(root_copies); FIELD(capture_copies); FIELD(copied_pixels);
    FIELD(layers_rendered); FIELD(layers_reused);
    FIELD(blur_chains); FIELD(blur_levels); FIELD(blur_taps); FIELD(blur_working_pixels);
    FIELD(damage_pixels); FIELD(dependency_pixels); FIELD(readbacks); FIELD(readback_bytes);
    FIELD(cpu_fallbacks); FIELD(mesh_preparations); FIELD(mesh_draws); FIELD(present_draws);
#undef FIELD
    fputc('}', out);
}

native_class native_bench_compare(const size_t *ops, size_t count,
    const native_bench_aggregate *aggregate, native_image reference,
    native_image candidate, native_report *report)
{
    native_class selected = NATIVE_CLASS_COUNT;
    for (size_t i = 0; i < count; ++i) {
        if (!ops[i]) continue;
        /* A glyph run is compared as the glyphs it places. */
        size_t op = i == RMGUI_CMD_GLYPH_RUN ? NATIVE_GLYPH : i;
        if (op >= NATIVE_CLASS_COUNT) { selected = NATIVE_CLASS_COUNT; break; }
        native_policy p = native_tolerances[op].policy;
        if (p == NATIVE_AA || p == NATIVE_LEGACY || p == NATIVE_EFFECT ||
            p == NATIVE_RELIEF || p == NATIVE_SAMPLED) {
            selected = NATIVE_CLASS_COUNT;
            break;
        }
        if (selected == NATIVE_CLASS_COUNT) selected = (native_class)op;
        else if (native_tolerances[selected].policy != p) {
            selected = NATIVE_CLASS_COUNT;
            break;
        }
    }
    /* No synthetic geometry masks or changes to frozen class/local limits. */
    (void)native_compare(selected == NATIVE_CLASS_COUNT ? NATIVE_REPLACE : selected,
        reference, candidate, NULL, report);
    if (selected == NATIVE_CLASS_COUNT) {
        double mae = aggregate->mae_ceiling, filtered = aggregate->filtered_mae_ceiling;
        report->pass = report->pixels != 0 && report->mae <= mae && report->filtered_mae <= filtered;
        report->failed_metric = report->mae > mae ? "mae" :
            report->filtered_mae > filtered ? "filtered_mae" : report->pixels ? "" : "input";
        report->failed_value = report->mae > mae ? report->mae : report->filtered_mae;
        report->failed_threshold = report->mae > mae ? mae : filtered;
    }
    return selected;
}

enum { BENCH_MESH_COUNT = 5, BENCH_MESH_SIDE = 384,
    BENCH_MESH_PIXELS = BENCH_MESH_SIDE * BENCH_MESH_SIDE };
typedef struct {
    int icon;
    rmgui_rect_t rect, region;
    uint8_t underlay[BENCH_MESH_PIXELS * 4];
    uint8_t overlay[BENCH_MESH_PIXELS], edges[BENCH_MESH_PIXELS];
    uint8_t final_over[BENCH_MESH_PIXELS], mesh_epoch[BENCH_MESH_PIXELS];
} bench_mesh_oracle;
static bench_mesh_oracle mesh_oracles[BENCH_MESH_COUNT];
static size_t mesh_oracle_count;
static int mesh_oracle_width, mesh_oracle_height, mesh_oracle_valid, mesh_provenance_valid;

/* Linked test-only reference rasterizer; no candidate pixels enter it. */
int rmgui_test_mesh_edges(int index, unsigned char *out, size_t capacity, int bits);

static int mesh_image_valid(native_image image)
{
    return image.rgba && image.width > 0 && image.height > 0 &&
        (size_t)image.width <= SIZE_MAX / 4 &&
        image.stride >= (size_t)image.width * 4 &&
        (size_t)image.height <= SIZE_MAX / image.stride;
}

static rmgui_rect_t mesh_clip(rmgui_rect_t rect, rmgui_rect_t clip, native_image sheet)
{
    int64_t x = rect.x, y = rect.y;
    int64_t right = x + rect.w, bottom = y + rect.h;
    if (x < clip.x) x = clip.x;
    if (y < clip.y) y = clip.y;
    if (right > (int64_t)clip.x + clip.w) right = (int64_t)clip.x + clip.w;
    if (bottom > (int64_t)clip.y + clip.h) bottom = (int64_t)clip.y + clip.h;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (right > sheet.width) right = sheet.width;
    if (bottom > sheet.height) bottom = sheet.height;
    if (right <= x || bottom <= y) return (rmgui_rect_t){0};
    return (rmgui_rect_t){(int)x, (int)y, (int)(right - x), (int)(bottom - y)};
}

int native_bench_mesh_oracle(const rmgui_showcase_mesh_item_t *items,
    size_t count, native_image sheet, int subpixel_bits)
{
    mesh_oracle_valid = 0; mesh_oracle_count = 0; mesh_provenance_valid = 0;
    if (count > BENCH_MESH_COUNT || subpixel_bits < 4 || subpixel_bits > 16 ||
        !mesh_image_valid(sheet) || (count && !items)) return 0;
    for (size_t i = 0; i < count; ++i) {
        const rmgui_showcase_mesh_item_t *item = &items[i];
        bench_mesh_oracle *o = &mesh_oracles[i];
        const rmgui_fb_t *underlay = item->underlay;
        if (item->rect.w <= 0 || item->rect.h <= 0 ||
            item->rect.w > BENCH_MESH_SIDE || item->rect.h > BENCH_MESH_SIDE ||
            item->clip.w <= 0 || item->clip.h <= 0 || !underlay || !underlay->pixels ||
            underlay->width != item->rect.w || underlay->height != item->rect.h) return 0;
        o->icon = item->icon; o->rect = item->rect;
        o->region = mesh_clip(item->rect, item->clip, sheet);
        size_t pixels = (size_t)o->rect.w * (size_t)o->rect.h;
        memcpy(o->underlay, underlay->pixels, pixels * 4);
        memset(o->overlay, 0, pixels);
        memset(o->edges, 0, pixels);
        memset(o->final_over, 0, pixels);
        memset(o->mesh_epoch, 0, pixels);
        for (int y = o->region.y; y < o->region.y + o->region.h; ++y)
            for (int x = o->region.x; x < o->region.x + o->region.w; ++x) {
                size_t local = (size_t)(y - o->rect.y) * (size_t)o->rect.w +
                    (size_t)(x - o->rect.x);
                o->overlay[local] = sheet.rgba[(size_t)y * sheet.stride + (size_t)x * 4 + 3];
            }
        if (o->icon == 0 &&
            rmgui_test_mesh_edges((int)i, o->edges, pixels, subpixel_bits) != 0) return 0;
    }
    mesh_oracle_count = count; mesh_oracle_width = sheet.width;
    mesh_oracle_height = sheet.height; mesh_oracle_valid = 1;
    return 1;
}
int native_bench_mesh_provenance(const rmgui_draw_stream_t *stream)
{
    mesh_provenance_valid = 0;
    if (!mesh_oracle_valid || !stream || stream->phase != 1 ||
        stream->status != RMGUI_TARGET_OK || stream->width != mesh_oracle_width ||
        stream->height != mesh_oracle_height ||
        rmgui_showcase_mesh_item_count() != (int)mesh_oracle_count) return 0;
    showcase_native_provenance_t *p = showcase_native_provenance_create(
        stream->width, stream->height);
    if (!p) return 0;
    int good = showcase_native_provenance_build(p, stream, coverage_rect);
    for (size_t i = 0; good && i < mesh_oracle_count; ++i) {
        bench_mesh_oracle *o = &mesh_oracles[i];
        rmgui_showcase_mesh_item_t item;
        if (rmgui_showcase_mesh_item((int)i, &item) != 0 ||
            item.icon != o->icon || item.rect.x != o->rect.x || item.rect.y != o->rect.y ||
            item.rect.w != o->rect.w || item.rect.h != o->rect.h) { good = 0; break; }
        for (int y = o->region.y; y < o->region.y + o->region.h; ++y)
            for (int x = o->region.x; x < o->region.x + o->region.w; ++x) {
                size_t local = (size_t)(y - o->rect.y) * (size_t)o->rect.w +
                    (size_t)(x - o->rect.x);
                uint64_t tag = p->sets[p->pixels[(size_t)y * (size_t)p->width + (size_t)x]][3];
                o->final_over[local] = (uint8_t)((tag & 2048u) != 0);
                o->mesh_epoch[local] = (uint8_t)((tag & 1024u) != 0);
            }
    }
    showcase_native_provenance_release(p);
    mesh_provenance_valid = good;
    return good;
}


typedef struct {
    unsigned max[3], masked_max[3], overlay_max, overlay_strict_max;
    size_t candidates, excluded, interiors, occluded, intersection, union_count, overlay_selected;
    double mae, limit, interior_mae, iou, minimum_iou, support_loss, negative_mae[4], overlay_mae;
    int skipped, provenance_ok;
} bench_mesh_metrics;

static size_t mesh_local(const bench_mesh_oracle *o, int x, int y)
{
    return (size_t)(y - o->rect.y) * (size_t)o->rect.w + (size_t)(x - o->rect.x);
}

static int mesh_inside(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y &&
        (int64_t)x < (int64_t)r.x + r.w && (int64_t)y < (int64_t)r.y + r.h;
}

static int mesh_ink(const uint8_t *pixel, const uint8_t *underlay)
{
    for (int c = 0; c < 3; ++c)
        if (abs((int)pixel[c] - underlay[c]) > 8) return 1;
    return 0;
}

/* Control colour transforms preserve independent underlay and overlay pixels. */
static void mesh_control_pixel(const bench_mesh_oracle *o, native_image reference,
    int x, int y, int kind, int mesh_only, uint8_t pixel[4])
{
    const uint8_t *cpu = reference.rgba + (size_t)y * reference.stride + (size_t)x * 4;
    size_t local = mesh_local(o, x, y);
    const uint8_t *underlay = o->underlay + local * 4;
    memcpy(pixel, cpu, 4);
    if (o->overlay[local] || (mesh_only && !o->mesh_epoch[local])) return;
    int sx = kind == 2 ? o->rect.x +
        (int)(((int64_t)x - o->rect.x + o->rect.w / 2) % o->rect.w) : x;
    int64_t flipped_y = (int64_t)o->rect.y + o->rect.h - 1 - ((int64_t)y - o->rect.y);
    int eligible = flipped_y >= INT_MIN && flipped_y <= INT_MAX;
    int sy = kind == 1 && eligible ? (int)flipped_y : y;
    eligible = eligible && mesh_inside(o->region, sx, sy) && !o->overlay[mesh_local(o, sx, sy)] &&
        (!mesh_only || o->mesh_epoch[mesh_local(o, sx, sy)]);
    const uint8_t *source = eligible ?
        reference.rgba + (size_t)sy * reference.stride + (size_t)sx * 4 : NULL;
    const uint8_t *source_underlay = eligible ? o->underlay + mesh_local(o, sx, sy) * 4 : NULL;
    static const uint8_t texture[3] = {255, 0, 255};
    int ink = mesh_ink(cpu, underlay);
    for (int c = 0; c < 3; ++c) {
        int value = kind == 0 ? underlay[c] : kind == 3 ? (ink ? texture[c] : cpu[c]) :
            underlay[c] + (eligible ? (int)source[c] - source_underlay[c] : 0);
        pixel[c] = (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
    }
}

static bench_mesh_metrics mesh_measure(const bench_mesh_oracle *o,
    native_image reference, native_image candidate, int native_overlay)
{
    bench_mesh_metrics m = {0};
    rmgui_rect_t r = o->region;
    double sum = 0, interior_sum = 0, overlay_sum = 0, negatives[4] = {0};
    for (int y = r.y; y < r.y + r.h; ++y) for (int x = r.x; x < r.x + r.w; ++x) {
        size_t local = mesh_local(o, x, y);
        const uint8_t *cpu = reference.rgba + (size_t)y * reference.stride + (size_t)x * 4;
        const uint8_t *gpu = candidate.rgba + (size_t)y * candidate.stride + (size_t)x * 4;
        const uint8_t *underlay = o->underlay + local * 4;
        int unoccluded = !o->overlay[local];
        int cpu_ink = unoccluded && mesh_ink(cpu, underlay);
        int gpu_ink = unoccluded && mesh_ink(gpu, underlay);
        m.occluded += !unoccluded;
        m.union_count += cpu_ink || gpu_ink; m.intersection += cpu_ink && gpu_ink;
        int flat = cpu_ink && x - r.x >= 2 && y - r.y >= 2 &&
            x - r.x < r.w - 2 && y - r.y < r.h - 2;
        for (int dy = -2; flat && dy <= 2; ++dy) for (int dx = -2; flat && dx <= 2; ++dx) {
            const uint8_t *q = reference.rgba + (size_t)(y + dy) * reference.stride +
                (size_t)(x + dx) * 4;
            if (o->overlay[mesh_local(o, x + dx, y + dy)]) flat = 0;
            for (int c = 0; c < 3; ++c) if (abs((int)q[c] - cpu[c]) > 2) flat = 0;
        }
        if (flat) { ++m.candidates; if (o->edges[local]) { ++m.excluded; flat = 0; } }
        if (flat) ++m.interiors;
        int relaxed = native_overlay && o->overlay[local] == 255 && o->final_over[local];
        m.overlay_selected += relaxed;
        for (int c = 0; c < 4; ++c) {
            unsigned delta = (unsigned)abs((int)cpu[c] - gpu[c]);
            if (o->overlay[local] == 255) {
                unsigned *maximum = relaxed ? &m.overlay_max : &m.overlay_strict_max;
                if (delta > *maximum) *maximum = delta;
                if (relaxed) overlay_sum += delta;
            }
            if (c == 3) continue;
            unsigned *maximum = o->edges[local] ? &m.masked_max[c] : &m.max[c];
            if (delta > *maximum) *maximum = delta;
            sum += delta;
            if (!flat) continue;
            interior_sum += delta; negatives[0] += abs((int)cpu[c] - underlay[c]);
            if (o->icon == 0) {
                int64_t sy = (int64_t)o->rect.y + o->rect.h - 1 - ((int64_t)y - o->rect.y);
                int64_t sx = (int64_t)o->rect.x +
                    ((int64_t)x - o->rect.x + o->rect.w / 2) % o->rect.w;
                if (sy >= 0 && sy < reference.height)
                    negatives[1] += abs((int)cpu[c] - reference.rgba[(size_t)sy * reference.stride + (size_t)x * 4 + (size_t)c]);
                else negatives[1] = NAN;
                if (sx >= 0 && sx < reference.width)
                    negatives[2] += abs((int)cpu[c] - reference.rgba[(size_t)y * reference.stride + (size_t)sx * 4 + (size_t)c]);
                else negatives[2] = NAN;
                negatives[3] += abs((int)cpu[c] - (c == 1 ? 0 : 255));
            }
        }
    }
    double small = fmin(1, fmax(0, (o->rect.w - 48.0) / 16));
    double large = fmin(1, fmax(0, (o->rect.w - 64.0) / 192));
    double area = (2.8 / 2.2) * (2.8 / 2.2), pixels = (double)r.w * r.h;
    m.limit = (o->rect.w <= 64 ? 8.5 + (6.3 - 8.5) * small : 6.3 + (2.0 - 6.3) * large) * area;
    m.minimum_iou = 1 - (1 - (o->rect.w <= 64 ? .90 + (.925 - .90) * small :
        .925 + (.975 - .925) * large)) * area;
    m.mae = pixels ? sum / (pixels * 3) : 0;
    m.overlay_mae = m.overlay_selected ? overlay_sum / ((double)m.overlay_selected * 4) : 0;
    m.interior_mae = m.interiors ? interior_sum / ((double)m.interiors * 3) : 0;
    m.iou = m.union_count ? (double)m.intersection / (double)m.union_count : 0;
    m.support_loss = pixels ? (double)(m.union_count - m.intersection) / pixels : 0;
    m.skipped = o->icon == 0 && m.candidates < 32;
    m.provenance_ok = o->icon != 0 || m.skipped || m.excluded * 2 <= m.candidates;
    for (int k = 0; k < 4; ++k) {
        m.negative_mae[k] = m.interiors ? negatives[k] / ((double)m.interiors * 3) : 0;
        if (o->icon == 0 && m.candidates && !m.skipped && !(m.negative_mae[k] > .1))
            m.provenance_ok = 0;
    }
    return m;
}
static const char *mesh_failure(const bench_mesh_metrics *m)
{
    if (m->overlay_strict_max > 1) return "overlay_strict_max";
    if (m->overlay_max > 2) return "overlay_max";
    if (m->overlay_mae > .50) return "overlay_mae";
    if (m->max[0] > 205) return "max_r";
    if (m->max[1] > 200) return "max_g";
    if (m->max[2] > 215) return "max_b";
    if (m->mae > m->limit) return "mae";
    if (!m->skipped && m->interior_mae > .1) return "interior_mae";
    if (m->occluded ? m->support_loss > 1 - m->minimum_iou : m->iou < m->minimum_iou)
        return m->occluded ? "support_loss" : "iou";
    if (!m->provenance_ok) return "provenance";
    return "";
}

static void mesh_margins(const bench_mesh_metrics *m)
{
    printf(" overlay_selected=%zu overlay_max=%u/2 overlay_mae=%.9g/.50 strict_max=%u/1 margins=overlay_max:%.9g,overlay_mae:%.9g,strict_max:%.9g,max_r:%.9g,max_g:%.9g,max_b:%.9g,mae:%.9g,interior:%.9g,support:%.9g",
        m->overlay_selected, m->overlay_max, m->overlay_mae, m->overlay_strict_max,
        2.0 - m->overlay_max, .50 - m->overlay_mae, 1.0 - m->overlay_strict_max,
        205.0 - m->max[0], 200.0 - m->max[1], 215.0 - m->max[2],
        m->limit - m->mae, .1 - m->interior_mae,
        m->occluded ? 1 - m->minimum_iou - m->support_loss : m->iou - m->minimum_iou);
}

static size_t mesh_control_image(const bench_mesh_oracle *o, native_image reference,
    native_image corrupted, int kind, int badge_controls)
{
    memcpy((uint8_t *)corrupted.rgba, reference.rgba, reference.stride * (size_t)reference.height);
    int residual[3] = {0}, strongest = 0;
    rmgui_rect_t r = o->region;
    if (badge_controls && kind == 3)
        for (int y = r.y; y < r.y + r.h; ++y) for (int x = r.x; x < r.x + r.w; ++x) {
            size_t local = mesh_local(o, x, y);
            if (o->overlay[local] || !o->mesh_epoch[local]) continue;
            const uint8_t *p = reference.rgba + (size_t)y * reference.stride + (size_t)x * 4;
            const uint8_t *u = o->underlay + local * 4;
            int score = abs((int)p[0] - u[0]) + abs((int)p[1] - u[1]) + abs((int)p[2] - u[2]);
            if (score > strongest) {
                strongest = score;
                for (int c = 0; c < 3; ++c) residual[c] = (int)p[c] - u[c];
            }
        }
    size_t changed = 0;
    for (int y = r.y; y < r.y + r.h; ++y) for (int x = r.x; x < r.x + r.w; ++x) {
        size_t local = mesh_local(o, x, y);
        uint8_t *pixel = (uint8_t *)corrupted.rgba + (size_t)y * corrupted.stride + (size_t)x * 4;
        const uint8_t *cpu = reference.rgba + (size_t)y * reference.stride + (size_t)x * 4;
        const uint8_t *underlay = o->underlay + local * 4;
        if (!badge_controls) mesh_control_pixel(o, reference, x, y, kind, 0, pixel);
        else if (kind >= 4) {
            if (!o->mesh_epoch[local] || o->overlay[local]) continue;
            mesh_control_pixel(o, reference, x, y, kind == 4 ? 3 : 1, 1, pixel);
        } else {
            if (o->overlay[local] != 255 || !o->final_over[local]) continue;
            int sx = o->rect.x + (x - o->rect.x + o->rect.w / 2) % o->rect.w;
            int source_badge = mesh_inside(r, sx, y) &&
                o->overlay[mesh_local(o, sx, y)] == 255 && o->final_over[mesh_local(o, sx, y)];
            const uint8_t *source = source_badge ?
                reference.rgba + (size_t)y * reference.stride + (size_t)sx * 4 : underlay;
            for (int c = 0; c < 3; ++c) {
                int value = kind == 0 ? underlay[c] : kind == 1 ? 255 - cpu[c] :
                    kind == 2 ? source[c] : (int)cpu[c] + residual[c];
                pixel[c] = (uint8_t)(value < 0 ? 0 : value > 255 ? 255 : value);
            }
        }
        changed += memcmp(pixel, cpu, 4) != 0;
    }
    return changed;
}


static int mesh_isolated_control(const bench_mesh_oracle *o, size_t index, int kind,
    size_t *changed, bench_mesh_metrics *metrics)
{
    static bench_mesh_oracle isolated;
    rmgui_showcase_mesh_item_t item;
    if (rmgui_showcase_mesh_item((int)index, &item) != 0) return 0;
    size_t pixels = (size_t)o->rect.w * (size_t)o->rect.h, bytes = pixels * 4;
    size_t scratch_bytes = rmgui_mesh_large_scratch_size(item.instance->model,
        o->rect.w, o->rect.h, item.style.supersample);
    uint8_t *images = malloc(bytes * 2);
    void *scratch = malloc(scratch_bytes);
    if (!images || !scratch) { free(images); free(scratch); return 0; }
    isolated.icon = o->icon;
    isolated.rect = isolated.region = (rmgui_rect_t){0, 0, o->rect.w, o->rect.h};
    memcpy(isolated.underlay, o->underlay, bytes);
    memcpy(isolated.edges, o->edges, pixels);
    memset(isolated.overlay, 0, pixels);
    memset(isolated.final_over, 0, pixels);
    memset(isolated.mesh_epoch, 1, pixels);
    memcpy(images, o->underlay, bytes);
    rmgui_fb_t fb = {o->rect.w, o->rect.h, images};
    int painted = rmgui_mesh_large_paint(&fb, isolated.rect, isolated.rect, item.instance,
        &item.camera, &item.style, scratch, scratch_bytes) == RMGUI_MESH_OK;
    if (painted) {
        native_image reference = {images, fb.width, fb.height, (size_t)fb.width * 4};
        native_image corrupted = reference;
        corrupted.rgba = images + bytes;
        *changed = mesh_control_image(&isolated, reference, corrupted, kind == 5 ? 1 : 3, 0);
        *metrics = mesh_measure(&isolated, reference, corrupted, 0);
    }
    free(scratch); free(images);
    return painted;
}

int native_bench_mesh_compare(native_image reference, native_image candidate, int native_overlay)
{
    if (!mesh_oracle_valid || (native_overlay && !mesh_provenance_valid) ||
        !mesh_image_valid(reference) || !mesh_image_valid(candidate) ||
        reference.width != mesh_oracle_width || reference.height != mesh_oracle_height ||
        candidate.width != reference.width || candidate.height != reference.height) return 0;
    int good = 1;
    uint8_t *control_pixels = NULL;
    static const char *const control_names[] = {"omit", "flip", "shift", "texture"};
    static const char *const badge_names[] = {"omit-badge", "wrong-badge-colour",
        "badge-position-shift", "swap-order", "drop-texture", "orientation-flip"};
    for (size_t i = 0; i < mesh_oracle_count; ++i) {
        const bench_mesh_oracle *o = &mesh_oracles[i];
        if (!o->region.w || !o->region.h) continue;
        bench_mesh_metrics m = mesh_measure(o, reference, candidate, native_overlay);
        int controls_ok = 1;
        if ((m.skipped || m.overlay_selected) && !control_pixels) {
            control_pixels = malloc(reference.stride * (size_t)reference.height);
            if (!control_pixels) return 0;
        }
        native_image corrupted = reference;
        corrupted.rgba = control_pixels;
        for (int badge = 0; badge < 2; ++badge) {
            int applicable = badge ? m.overlay_selected != 0 : m.skipped;
            if (!applicable) continue;
            for (int k = 0; k < (badge ? 6 : 4); ++k) {
                size_t changed = mesh_control_image(o, reference, corrupted, k, badge);
                bench_mesh_metrics control = mesh_measure(o, reference, corrupted, native_overlay);
                const char *failure = mesh_failure(&control);
                int rejected = changed && failure[0];
                const char *domain = "composed";
                if (!rejected && badge && k >= 4 && m.occluded &&
                    mesh_isolated_control(o, i, k, &changed, &control)) {
                    failure = mesh_failure(&control);
                    rejected = changed && failure[0];
                    domain = "isolated-before-overlay";
                }
                controls_ok &= rejected;
                printf("NATIVE_MESH_CONTROL domain=%s item=%zu kind=%s applicable=1 changed=%zu rejected=%d metric=%s max=%u,%u,%u mae=%.9g/%.9g iou=%.9g/%.9g loss=%.9g",
                    domain, i, badge ? badge_names[k] : control_names[k], changed, rejected,
                    failure[0] ? failure : "none", control.max[0], control.max[1], control.max[2],
                    control.mae, control.limit, control.iou, control.minimum_iou, control.support_loss);
                mesh_margins(&control);
                putchar('\n');
            }
        }
        int pass = !mesh_failure(&m)[0] && controls_ok;
        good &= pass;
        printf("NATIVE_MESH_CHECK pass=%d item=%zu icon=%d size=%d region=%d,%d,%d,%d max=%u,%u,%u masked=%u,%u,%u mae=%.9g/%.9g interior=%.9g/.1 flat=%zu excluded=%zu/%zu strict_skipped=%d iou=%.9g/%.9g loss=%.9g occluded=%zu negative=%.9g,%.9g,%.9g,%.9g provenance=geometry controls=%d overlay_controls_applicable=%d metric=%s",
            pass, i, o->icon, o->rect.w, o->region.x, o->region.y, o->region.w, o->region.h,
            m.max[0], m.max[1], m.max[2], m.masked_max[0], m.masked_max[1], m.masked_max[2],
            m.mae, m.limit, m.interior_mae, m.interiors, m.excluded, m.candidates,
            m.skipped, m.iou, m.minimum_iou, m.support_loss, m.occluded,
            m.negative_mae[0], m.negative_mae[1], m.negative_mae[2], m.negative_mae[3],
            controls_ok, m.overlay_selected != 0, mesh_failure(&m));
        mesh_margins(&m);
        putchar('\n');
    }
    free(control_pixels);
    /* Match the browser takeover mask, including overlay pixels inside it. */
    for (size_t i = 0; i < mesh_oracle_count; ++i) {
        rmgui_rect_t r = mesh_oracles[i].region;
        for (int y = r.y; y < r.y + r.h; ++y)
            memcpy((uint8_t *)candidate.rgba + (size_t)y * candidate.stride + (size_t)r.x * 4,
                reference.rgba + (size_t)y * reference.stride + (size_t)r.x * 4, (size_t)r.w * 4);
    }
    return good;
}

static int overdraw_render(const rmgui_draw_stream_t *source, uint8_t *pixels, int corruption)
{
    rmgui_draw_command_t commands[130];
    rmgui_draw_resource_t resource = source->resources[0];
    rmgui_draw_stream_t stream = *source;
    if (source->command_count > sizeof commands / sizeof *commands) return 0;
    memcpy(commands, source->commands, source->command_count * sizeof *commands);
    stream.commands = commands; stream.command_capacity = source->command_count;
    stream.resources = &resource; stream.resource_capacity = 1;
    for (size_t i = 0; i < stream.command_count; ++i) {
        rmgui_target_basic_args_t a;
        memcpy(&a, commands[i].data, sizeof a);
        if (corruption == 1 && commands[i].op == RMGUI_CMD_RECT) a.color.a = 255;
        if (corruption == 2 && commands[i].op == RMGUI_CMD_GLYPH) a.color.a = 0;
        memcpy(commands[i].data, &a, sizeof a);
    }
    memset(pixels, 0, 16 * 16 * 4);
    rmgui_fb_t fb = {16, 16, pixels};
    return rmgui_target_submit(&stream, &fb, NULL, 0) == RMGUI_TARGET_OK;
}

static int overdraw_self_check(void)
{
    rmgui_draw_command_t commands[1026] = {0};
    unsigned char coverage[64 + sizeof(rmgui_target_tile_args_t)];
    memset(coverage, 128, sizeof coverage);
    rmgui_draw_resource_t resource = {.kind = RMGUI_RESOURCE_GLYPH,
        .offset = 0, .bytes = 64, .width = 8, .height = 8, .stride = 8};
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 1026,
        .payload = coverage, .payload_bytes = sizeof coverage, .payload_capacity = sizeof coverage,
        .resources = &resource, .resource_count = 1, .resource_capacity = 1,
        .phase = 1, .status = RMGUI_TARGET_OK, .width = 16, .height = 16};
    rmgui_target_basic_args_t a = {.color = {64, 128, 192, 7}};
    for (size_t i = 0; i < 1026; ++i) {
        commands[i] = (rmgui_draw_command_t){.op = RMGUI_CMD_RECT,
            .rect = {0, 0, 16, 16}, .clip = {0, 0, 16, 16}};
        memcpy(commands[i].data, &a, sizeof a);
    }
    commands[0].op = RMGUI_CMD_REPLACE;
    a.color = (rmgui_color_t){0, 0, 0, 255};
    memcpy(commands[0].data, &a, sizeof a);
    native_bench_aggregate row;
    const struct { size_t depth; double filtered; } cases[] = {
        {0, 1}, {1, 1}, {32, 1}, {63, 1}, {64, 1.5},
        {65, 1 + 0.5 * log2(65.0 / 32)}, {128, 2}, {256, 2.5}, {512, 3}, {1024, 3}};
    for (size_t i = 0; i < sizeof cases / sizeof *cases; ++i) {
        stream.command_count = cases[i].depth + 1;
        if (!native_bench_aggregate_census(&stream, &row) ||
            row.translucent_overdraw_depth != cases[i].depth ||
            fabs(row.mae_ceiling - (cases[i].filtered + 1)) > 1e-12 ||
            fabs(row.filtered_mae_ceiling - cases[i].filtered) > 1e-12) return 0;
    }
    stream.command_count = 65;
    commands[64].clip.x = 16;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 63) return 0;
    commands[64].clip.x = 0;
    a.color = (rmgui_color_t){64, 128, 192, 255};
    memcpy(commands[64].data, &a, sizeof a);
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 63) return 0;
    a.color.a = 7;
    memcpy(commands[64].data, &a, sizeof a);
    commands[64].rect.x = 16;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 63) return 0;
    commands[64].rect.x = 0;
    for (size_t i = 1; i <= 64; ++i)
        commands[i].rect = (rmgui_rect_t){(int)(i % 2) * 8, (int)((i / 2) % 2) * 8, 8, 8};
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 16) return 0;
    for (size_t i = 1; i <= 64; ++i) commands[i].rect = (rmgui_rect_t){0, 0, 16, 16};
    stream.command_count = 66;
    commands[65].op = RMGUI_CMD_GLYPH;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 65) return 0;
    memset(coverage, 0, sizeof coverage);
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 64) return 0;
    memset(coverage, 128, sizeof coverage);
    rmgui_draw_command_t saved_glyph = commands[65];
    rmgui_draw_resource_t saved_resource = resource;
    a.color = (rmgui_color_t){255, 255, 255, 255};
    memcpy(commands[65].data, &a, sizeof a);
    memset(coverage, 255, 64);
    coverage[0] = 0; /* Binary coverage is not a translucent blend. */
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 64) return 0;
    coverage[0] = 128;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 65) return 0;
    a.color.a = 1;
    memcpy(commands[65].data, &a, sizeof a);
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 65) return 0;

    resource = (rmgui_draw_resource_t){.kind = RMGUI_RESOURCE_SNAPSHOT_RGBA,
        .offset = 0, .bytes = 64, .width = 4, .height = 4, .stride = 16};
    commands[65].op = RMGUI_CMD_TILE;
    rmgui_target_blit_args_t image = {.src = {0, 0, 4, 4},
        .tint = {255, 255, 255, 255}, .extra = 64};
    rmgui_target_tile_args_t tile = {.scale = 100};
    memcpy(coverage + 64, &tile, sizeof tile);
    memcpy(commands[65].data, &image, sizeof image);
    memset(coverage, 255, 64);
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 64) return 0;
    coverage[3] = 128;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 65) return 0;
    image.src = (rmgui_rect_t){2, 0, 2, 4};
    memcpy(commands[65].data, &image, sizeof image);
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 64) return 0;
    coverage[2 * 4 + 3] = 128;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 65) return 0;
    coverage[2 * 4 + 3] = 255;
    image.src = (rmgui_rect_t){0, 0, 4, 4};
    memcpy(commands[65].data, &image, sizeof image);
    coverage[3] = 0;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 64) return 0;
    image.tint.a = 64;
    memcpy(commands[65].data, &image, sizeof image);
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 65) return 0;
    commands[65] = saved_glyph; resource = saved_resource;
    memset(coverage, 128, 64);

    stream.command_count = 65;
    rmgui_draw_resource_t child = {.kind = RMGUI_RESOURCE_SUBSTREAM, .borrowed = &stream,
        .width = 16, .height = 16};
    rmgui_draw_command_t composite = {.op = RMGUI_CMD_COMPOSITE,
        .rect = {0, 0, 16, 16}, .clip = {0, 0, 16, 16}};
    rmgui_target_composite_args_t mask = {.mask = {0, 0, 16, 16}, .shape_resource = UINT32_MAX};
    rmgui_target_blit_args_t blit = {.src = {0, 0, 16, 16}, .tint = {255, 255, 255, 255}};
    memcpy(composite.data, &blit, sizeof blit);
    rmgui_draw_stream_t parent = {.commands = &composite, .command_count = 1, .command_capacity = 1,
        .payload = (unsigned char *)&mask, .payload_bytes = sizeof mask, .payload_capacity = sizeof mask,
        .resources = &child, .resource_count = 1, .resource_capacity = 1,
        .phase = 1, .status = RMGUI_TARGET_OK, .width = 16, .height = 16};
    if (!native_bench_aggregate_census(&parent, &row) ||
        row.translucent_overdraw_depth != 64) return 0;
    stream.command_count = 33;
    if (!native_bench_aggregate_census(&parent, &row) ||
        row.translucent_overdraw_depth != 32) return 0;

    uint8_t reference[16 * 16 * 4] = {0}, candidate[16 * 16 * 4];
    native_image ref = {reference, 16, 16, 64}, got = {candidate, 16, 16, 64};
    size_t ops[NATIVE_CLASS_COUNT] = {[NATIVE_REPLACE] = 1, [NATIVE_RECT] = 64};
    native_report report;
    for (size_t i = 0; i < sizeof candidate; ++i) candidate[i] = i % 4 == 3 ? 0 : 2;
    stream.command_count = 64;
    if (!native_bench_aggregate_census(&stream, &row)) return 0;
    (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, &row, ref, got, &report);
    if (report.pass || strcmp(report.failed_metric, "filtered_mae") ||
        report.failed_threshold != 1) return 0;
    stream.command_count = 65;
    if (!native_bench_aggregate_census(&stream, &row)) return 0;
    (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, &row, ref, got, &report);
    if (!report.pass || row.filtered_mae_ceiling != 1.5 || row.mae_ceiling != 2.5) return 0;
    ops[NATIVE_RECT] = 0;
    if (native_bench_compare(ops, NATIVE_CLASS_COUNT, &row, ref, got, &report) != NATIVE_REPLACE ||
        report.pass) return 0;

    stream.command_count = 130;
    commands[65].op = RMGUI_CMD_RECT;
    commands[129].op = RMGUI_CMD_GLYPH;
    commands[129].rect = (rmgui_rect_t){4, 4, 8, 8};
    a.color = (rmgui_color_t){255, 255, 255, 255};
    memcpy(commands[129].data, &a, sizeof a);
    ops[NATIVE_RECT] = 128; ops[NATIVE_GLYPH] = 1;
    if (!native_bench_aggregate_census(&stream, &row) ||
        row.translucent_overdraw_depth != 129 || !overdraw_render(&stream, reference, 0) ||
        !overdraw_render(&stream, candidate, 0)) return 0;
    (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, &row, ref, got, &report);
    if (!report.pass) return 0;
    /* Corrupt the recorded source, then rasterize: no verdict/metric mutation. */
    for (int corruption = 1; corruption <= 2; ++corruption) {
        if (!overdraw_render(&stream, candidate, corruption)) return 0;
        (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, &row, ref, got, &report);
        if (report.pass) return 0;
    }
    puts("NATIVE_OVERDRAW_CONTROL PASS strict=63 boundary=64 cap=512 census_edits=clip,rect,alpha,coverage,source_crop isolated_scopes=max rejected=wrong_blend,dropped_glyph");
    return 1;
}

int native_bench_self_check(void)
{
    uint8_t reference[64] = {0}, candidate[64] = {0};
    size_t ops[NATIVE_CLASS_COUNT] = {0};
    native_report report;
    native_image a = {reference, 4, 4, 16}, b = {candidate, 4, 4, 16};
    ops[NATIVE_REPLACE] = 1;
    native_bench_aggregate aggregate = aggregate_row(0);
    if (native_bench_compare(ops, NATIVE_CLASS_COUNT, &aggregate, a, b, &report) != NATIVE_REPLACE ||
        !report.pass) return 0;
    candidate[0] = 2;
    (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, &aggregate, a, b, &report);
    if (report.pass) return 0;
    candidate[0] = 0;
    ops[NATIVE_GLYPH] = 1;
    if (native_bench_compare(ops, NATIVE_CLASS_COUNT, &aggregate, a, b, &report) != NATIVE_CLASS_COUNT ||
        !report.pass) return 0;
    for (size_t i = 0; i < sizeof candidate; ++i) candidate[i] = 16;
    (void)native_bench_compare(ops, NATIVE_CLASS_COUNT, &aggregate, a, b, &report);
    if (report.pass || !overdraw_self_check()) return 0;
    rmgui_native_stats_t before = {.draws = 7, .submissions = 2, .instances = 99};
    rmgui_native_stats_t after = {.draws = 12, .submissions = 3, .instances = 4};
    rmgui_native_stats_t delta = native_bench_counters(before, after);
    return delta.draws == 5 && delta.submissions == 1 && delta.instances == 4;
}
