/*
 * A WINDOW style's opening-radius rounds the content opening: the frame
 * re-lays its bands around each content corner and
 * rmgui_window_frame_paint_opening lays the same corners over content. For
 * the procedural frame and every builtin skin at 100, 150 and 200%:
 *  - pixels outside the corner regions are the square opening's paint
 *    (wrong: a band slab painted twice or dropped, a joint over the band);
 *  - the frame leaves every pixel the rounded content rect covers whole
 *    untouched, and the opening pass writes nothing outside the content
 *    (wrong: joints painting into the opening, or the band twice);
 *  - where the rounded rect covers nothing, the opening pass over square
 *    content of the backdrop's colour paints exactly the frame's pixels
 *    (wrong: the two passes computing different corners);
 *  - where the frame's corner is opaque, square content plus the opening
 *    pass equals content composited through rmgui_fb_composite_to's rounded
 *    mask within 1 (wrong: an inner edge other than the mask's complement);
 *  - the procedural frame's bottom corners mirror each other (wrong: a sign
 *    slip in one side's geometry);
 *  - recorded streams replay byte-identically to the CPU paints, and no
 *    paint allocates.
 * Resolution scales the radius and arrangement clamps it to half the
 * content's smaller side.
 */
#include <rmgui/rmgui.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "window-opening: FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define W 360
#define H 260
#define BYTES ((size_t)W * H * 4)

static const rmgui_rect_t all = {0, 0, W, H};
static const rmgui_rect_t frame_rect = {20, 20, 320, 220};
static const rmgui_color_t backdrop = {40, 70, 120, 255}, other = {200, 30, 90, 255};
static const rmgui_color_t content = {230, 228, 214, 255}, sentinel = {1, 2, 3, 255};
static const rmgui_color_t plain_tint = {255, 255, 255, 255};
static int allocation_guard;
static uint32_t digest = 2166136261u;
static unsigned char square[BYTES], untouched[BYTES], framed[BYTES], framed_other[BYTES];
static unsigned char overlay[BYTES], composite[BYTES], scratch[BYTES];
static unsigned char content_pixels[BYTES];
static rmgui_fb_t content_source = {1, 1, content_pixels};
static rmgui_draw_command_t commands[4096];
static rmgui_draw_resource_t resources[1024];
static union { max_align_t align; unsigned char bytes[4 << 20]; } payload;

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);

void *__wrap_malloc(size_t n)
{
    CHECK(!allocation_guard);
    return __real_malloc(n);
}

void *__wrap_calloc(size_t n, size_t size)
{
    CHECK(!allocation_guard);
    return __real_calloc(n, size);
}

void *__wrap_realloc(void *p, size_t n)
{
    CHECK(!allocation_guard);
    return __real_realloc(p, n);
}

static uint32_t hash_bytes(uint32_t hash, const unsigned char *p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
        hash = (hash ^ p[i]) * 16777619u;
    return hash;
}

static void fill(unsigned char *pixels, rmgui_rect_t r, rmgui_color_t c)
{
    for (int y = r.y; y < r.y + r.h; ++y)
        for (int x = r.x; x < r.x + r.w; ++x) {
            unsigned char *p = pixels + ((size_t)y * W + (size_t)x) * 4;
            p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = c.a;
        }
}

static const unsigned char *at(const unsigned char *pixels, int x, int y)
{
    return pixels + ((size_t)y * W + (size_t)x) * 4;
}

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

static rmgui_fb_t view(unsigned char *pixels)
{
    return (rmgui_fb_t){W, H, pixels};
}

/* Samples of pixel (x, y), 16 x 16 at Q8 offsets 16i + 8, strictly inside
 * rect c with its corners rounded by r: draw.h's coverage, counted here
 * sample by sample. */
static int rounded_samples(rmgui_rect_t c, int r, int x, int y)
{
    const int64_t x0 = (int64_t)c.x * 256, y0 = (int64_t)c.y * 256;
    const int64_t x1 = ((int64_t)c.x + c.w) * 256, y1 = ((int64_t)c.y + c.h) * 256;
    const int64_t q = (int64_t)r * 256;
    int n = 0;
    for (int j = 0; j < 16; ++j)
        for (int i = 0; i < 16; ++i) {
            const int64_t sx = (int64_t)x * 256 + 16 * i + 8, sy = (int64_t)y * 256 + 16 * j + 8;
            int64_t cx = sx, cy = sy;
            if (sx <= x0 || sx >= x1 || sy <= y0 || sy >= y1)
                continue;
            if (sx < x0 + q) cx = x0 + q;
            if (sx > x1 - q) cx = x1 - q;
            if (sy < y0 + q) cy = y0 + q;
            if (sy > y1 - q) cy = y1 - q;
            if ((sx - cx) * (sx - cx) + (sy - cy) * (sy - cy) < q * q)
                ++n;
        }
    return n;
}

/* The regions the contract lets a rounded opening change: each bottom
 * corner out to the frame's edges, each top corner's content and the title
 * rows above it. */
static int corner_region(const rmgui_window_frame_window_t *w, int r, int x, int y)
{
    const rmgui_rect_t c = w->content;
    if (y >= c.y + c.h - r)
        return x < c.x + r || x >= c.x + c.w - r;
    return y >= c.y - r && y < c.y + r &&
           ((x >= c.x && x < c.x + r) || (x >= c.x + c.w - r && x < c.x + c.w));
}

static void canvas(unsigned char *pixels, rmgui_color_t base, rmgui_color_t inside,
                   const rmgui_window_frame_window_t *w)
{
    fill(pixels, all, base);
    fill(pixels, w->content, inside);
}

static void paint_frame(unsigned char *pixels, const rmgui_style_resolved_t *rs,
                        const rmgui_window_frame_window_t *w)
{
    rmgui_fb_t fb = view(pixels);
    allocation_guard = 1;
    rmgui_window_frame_paint(&fb, NULL, rs, w, all, NULL, NULL);
    allocation_guard = 0;
}

static void content_to(rmgui_target_t *target, const rmgui_window_frame_window_t *w, int radius)
{
    content_source = (rmgui_fb_t){w->content.w, w->content.h, content_pixels};
    rmgui_fb_composite_to(target, &content_source, (rmgui_rect_t){0, 0, w->content.w, w->content.h},
        w->content, all, w->content, radius, NULL, w->content, 1, plain_tint);
}

/* Frame, square content, opening: on CPU or recorded and replayed. */
static void overlay_route(unsigned char *pixels, int record, const rmgui_style_resolved_t *rs,
                          const rmgui_window_frame_window_t *w)
{
    rmgui_fb_t fb = view(pixels);
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 4096,
        .resources = resources, .resource_capacity = 1024,
        .payload = payload.bytes, .payload_capacity = sizeof payload.bytes};
    rmgui_target_t target = record ? rmgui_target_record(&stream, W, H) : rmgui_target_cpu(&fb);
    canvas(pixels, backdrop, backdrop, w);
    allocation_guard = 1;
    rmgui_window_frame_paint_to(&target, NULL, rs, w, all, NULL, NULL);
    content_to(&target, w, 0);
    rmgui_window_frame_paint_opening_to(&target, rs, w, all);
    if (record) {
        CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
        CHECK(rmgui_target_submit(&stream, &fb, NULL, 0) == RMGUI_TARGET_OK);
    }
    allocation_guard = 0;
}

static void arrange(const rmgui_style_snapshot_t *style, const rmgui_skin_binding_t *binding,
                    int scale, rmgui_style_resolved_t *rs, rmgui_window_frame_window_t *w)
{
    CHECK(rmgui_style_resolve_with_skins(style, binding, RMGUI_STYLE_CLASS_WINDOW,
        RMGUI_STYLE_STATE_FOCUSED, 16, scale, rs) == 0);
    CHECK(rmgui_window_frame_arrange(rs, frame_rect, 80, RMGUI_WINDOW_FRAME_FLAGS_ALL, 0, w) == 0);
}

static void scene(const char *skin, int scale, int radius, size_t *checked)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin(), plain;
    rmgui_skin_builtin_t *owner = NULL;
    const rmgui_skin_binding_t *binding = NULL;
    rmgui_style_resolved_t rs, rs0;
    rmgui_window_frame_window_t w, w0;
    rmgui_fb_t fb;
    rmgui_target_t target;
    int r;

    style.window.opening_radius = (int16_t)radius;
    plain = style;
    plain.window.opening_radius = 0;
    if (skin != NULL) {
        owner = rmgui_skin_builtin_create_scaled(skin, &style, scale, NULL, 0);
        CHECK(owner != NULL);
        binding = rmgui_skin_builtin_binding(owner);
    }
    arrange(&style, binding, scale, &rs, &w);
    arrange(&plain, binding, scale, &rs0, &w0);
    r = w.opening_radius;
    CHECK(r > 0 && r == rs.opening_radius && w0.opening_radius == 0);
    CHECK(memcmp(&w.content, &w0.content, sizeof w.content) == 0);
    for (size_t i = 0; i < (size_t)w.content.w * (size_t)w.content.h; ++i) {
        content_pixels[4 * i] = content.r;
        content_pixels[4 * i + 1] = content.g;
        content_pixels[4 * i + 2] = content.b;
        content_pixels[4 * i + 3] = content.a;
    }

    /* The frame alone: square and rounded over a sentinel opening, and
     * rounded over two backdrops. */
    canvas(square, backdrop, sentinel, &w);
    canvas(untouched, backdrop, sentinel, &w);
    canvas(framed, backdrop, backdrop, &w);
    canvas(framed_other, other, other, &w);
    paint_frame(square, &rs0, &w0);
    paint_frame(untouched, &rs, &w);
    paint_frame(framed, &rs, &w);
    paint_frame(framed_other, &rs, &w);

    overlay_route(overlay, 0, &rs, &w);
    overlay_route(scratch, 1, &rs, &w);
    CHECK(memcmp(overlay, scratch, BYTES) == 0);

    memcpy(composite, framed, BYTES);
    fb = view(composite);
    target = rmgui_target_cpu(&fb);
    content_to(&target, &w, r);

    /* Square content of the backdrop's colour under the opening pass. */
    canvas(scratch, backdrop, backdrop, &w);
    paint_frame(scratch, &rs, &w);
    fill(scratch, w.content, backdrop);
    fb = view(scratch);
    allocation_guard = 1;
    rmgui_window_frame_paint_opening(&fb, &rs, &w, all);
    allocation_guard = 0;

    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const int inside = contains(w.content, x, y);
            const int covered = inside ? rounded_samples(w.content, r, x, y) : 0;
            const unsigned char *f = at(framed, x, y);
            if (!corner_region(&w, r, x, y))
                CHECK(memcmp(at(untouched, x, y), at(square, x, y), 4) == 0);
            else if (covered == 256)
                CHECK(memcmp(at(untouched, x, y), &sentinel, 4) == 0);
            if (!inside)
                CHECK(memcmp(at(overlay, x, y), f, 4) == 0);
            if (covered == 0)
                CHECK(memcmp(at(scratch, x, y), f, 4) == 0);
            if (inside && f[3] == 255 && memcmp(f, at(framed_other, x, y), 4) == 0)
                for (int k = 0; k < 4; ++k) {
                    const int d = at(overlay, x, y)[k] - at(composite, x, y)[k];
                    CHECK(d >= -1 && d <= 1);
                }
            ++*checked;
        }

    if (skin == NULL)
        for (int y = w.content.y + w.content.h - r; y < w.frame.y + w.frame.h; ++y)
            for (int x = w.frame.x; x < w.content.x + r; ++x)
                CHECK(memcmp(at(framed, x, y),
                    at(framed, w.frame.x + w.frame.w - 1 - (x - w.frame.x), y), 4) == 0);

    digest = hash_bytes(digest, overlay, BYTES);
    digest = hash_bytes(digest, composite, BYTES);
    if (owner != NULL)
        rmgui_skin_builtin_destroy(owner);
}

static void clamps(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t w;
    style.window.opening_radius = 64;
    CHECK(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_WINDOW, 0, 16, 400, &rs) == 0);
    CHECK(rs.opening_radius == 256);
    CHECK(rmgui_window_frame_arrange(&rs, (rmgui_rect_t){0, 0, 900, 700}, 80,
        RMGUI_WINDOW_FRAME_FLAGS_ALL, 0, &w) == 0);
    CHECK(w.content.w > 512 && w.content.h > 512 && w.opening_radius == 256);
    style.window.opening_radius = 30;
    CHECK(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_WINDOW, 0, 16, 150, &rs) == 0);
    CHECK(rs.opening_radius == 45);
    CHECK(rmgui_window_frame_arrange(&rs, (rmgui_rect_t){0, 0, 220, 120}, 0,
        RMGUI_WINDOW_FRAME_FLAGS_ALL, 0, &w) == 0);
    CHECK(w.content.h < 90 && w.opening_radius == w.content.h / 2);
    CHECK(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_BUTTON, 0, 16, 100, &rs) == 0);
    CHECK(rs.opening_radius == 0);
}

int main(void)
{
    static const int scales[] = {100, 150, 200}, radii[] = {4, 12};
    size_t checked = 0, scenes = 0;
    clamps();
    for (size_t s = 0; s <= rmgui_skin_builtin_count(); ++s)
        for (size_t i = 0; i < sizeof scales / sizeof scales[0]; ++i)
            for (size_t k = 0; k < sizeof radii / sizeof radii[0]; ++k) {
                scene(s == 0 ? NULL : rmgui_skin_builtin_name(s - 1), scales[i], radii[k], &checked);
                ++scenes;
            }
    printf("window-opening: %zu scenes (procedural and %zu skins at 100-200%%), %zu pixel checks: "
           "untouched opening, square-opening band, pass parity, mask complement, "
           "mirror, record replay and no allocation PASS digest=%08x\n",
           scenes, rmgui_skin_builtin_count(), checked, (unsigned)digest);
    return 0;
}
