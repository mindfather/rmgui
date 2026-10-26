#include "native_bench_trace.h"
#include "target_composite.h"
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
    for (size_t i = 0; i < s->command_count; ++i)
        if (s->commands[i].resource < s->resource_count) ++source_commands;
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
        rmgui_rect_t r = coverage_rect(s, c);
        if (r.w <= 0 || r.h <= 0) continue;
        if (!translucent_command(s, c, r, &cache)) continue;
        size_t left = (size_t)r.x, right = left + (size_t)r.w;
        size_t top = (size_t)r.y * stride, bottom = ((size_t)r.y + (size_t)r.h) * stride;
        ++difference[top + left]; --difference[top + right];
        --difference[bottom + left]; ++difference[bottom + right];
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
        if (i >= NATIVE_CLASS_COUNT) { selected = NATIVE_CLASS_COUNT; break; }
        native_policy p = native_tolerances[i].policy;
        if (p == NATIVE_AA || p == NATIVE_LEGACY || p == NATIVE_EFFECT ||
            p == NATIVE_RELIEF || p == NATIVE_SAMPLED) {
            selected = NATIVE_CLASS_COUNT;
            break;
        }
        if (selected == NATIVE_CLASS_COUNT) selected = (native_class)i;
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
