/* Colour images for codepoints: rmgui_font_set_images replaces a codepoint's
 * glyph with the host's image in the CPU and record painters, keeping every
 * advance, scaling the image into the glyph's em box and ignoring the ink
 * colour. Argument: a TrueType face (the digest mode ignores it). */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "font_image: FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define W 120
#define H 48
#define SIZE 24
#define GRIN "\xF0\x9F\x98\x80"      /* U+1F600: the wide sprite */
#define BEAMING "\xF0\x9F\x98\x81"   /* U+1F601: the square sprite */

static const rmgui_color_t white = {255, 255, 255, 255};
static const rmgui_color_t blue = {0, 0, 255, 255};
static const rmgui_color_t red = {255, 0, 0, 255};

static unsigned char wide_pixels[8 * 4 * 4], square_pixels[4 * 4 * 4];
static rmgui_fb_t wide = {8, 4, wide_pixels}, square = {4, 4, square_pixels};
static int calls;
static uint32_t last_codepoint;

static void paint_sprite(unsigned char *pixels, int count, rmgui_color_t c)
{
    for (int i = 0; i < count; ++i) {
        pixels[4 * i] = c.r; pixels[4 * i + 1] = c.g; pixels[4 * i + 2] = c.b; pixels[4 * i + 3] = c.a;
    }
}

static const rmgui_fb_t *images(void *user, uint32_t codepoint, int font_px)
{
    CHECK(user == &calls && font_px == SIZE);
    ++calls;
    last_codepoint = codepoint;
    return codepoint == 0x1F600u ? &wide : codepoint == 0x1F601u ? &square : NULL;
}

static unsigned char *load(const char *path, size_t *length)
{
    FILE *f = fopen(path, "rb");
    unsigned char *bytes;
    long size;
    CHECK(f != NULL && fseek(f, 0, SEEK_END) == 0);
    size = ftell(f);
    CHECK(size > 0 && fseek(f, 0, SEEK_SET) == 0);
    bytes = malloc((size_t)size);
    CHECK(bytes != NULL && fread(bytes, 1, (size_t)size, f) == (size_t)size);
    fclose(f);
    *length = (size_t)size;
    return bytes;
}

static void blank(rmgui_fb_t *fb)
{
    rmgui_fb_fill_rect(fb, (rmgui_rect_t){0, 0, fb->width, fb->height}, white);
}

static const unsigned char *at(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4u;
}

/* The bounding box of the pixels in columns [x0, x1) that are not the
 * background. Empty: w == 0. */
static rmgui_rect_t ink_box(const rmgui_fb_t *fb, int x0, int x1)
{
    int left = x1, right = x0 - 1, top = fb->height, bottom = -1;
    for (int y = 0; y < fb->height; ++y)
        for (int x = x0; x < x1; ++x)
            if (memcmp(at(fb, x, y), &white, 4) != 0) {
                if (x < left) left = x;
                if (x > right) right = x;
                if (y < top) top = y;
                if (y > bottom) bottom = y;
            }
    if (right < left) return (rmgui_rect_t){0, 0, 0, 0};
    return (rmgui_rect_t){left, top, right - left + 1, bottom - top + 1};
}

static int columns_equal(const rmgui_fb_t *a, const rmgui_fb_t *b, int x0, int x1)
{
    for (int y = 0; y < a->height; ++y)
        for (int x = x0; x < x1; ++x)
            if (memcmp(at(a, x, y), at(b, x, y), 4) != 0) return 0;
    return 1;
}

static unsigned char control_pixels[W * H * 4], hooked_pixels[W * H * 4], recorded_pixels[W * H * 4];
static rmgui_fb_t control = {W, H, control_pixels}, hooked = {W, H, hooked_pixels},
                  recorded = {W, H, recorded_pixels};
static rmgui_draw_command_t commands[512];
static rmgui_draw_resource_t resources[128];
static union { max_align_t align; unsigned char bytes[1u << 20]; } payload;

static uint32_t digest(const unsigned char *bytes, size_t count)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < count; ++i) hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

int main(int argc, char **argv)
{
    static rmgui_font_t font;
    const char *text = "a" GRIN "b" BEAMING "c";
    size_t length = strlen(text), face_bytes;
    unsigned char *face;
    int a_w, grin_w, beaming_w, x_grin, x_beaming;
    int print_digest = argc > 1 && strcmp(argv[1], "--digest") == 0;
    const char *path = argv[argc - 1];
    rmgui_rect_t box;
    rmgui_draw_stream_t stream;
    rmgui_target_t target;

    CHECK(argc >= 2);
    face = load(path, &face_bytes);
    CHECK(rmgui_font_init(&font, face, face_bytes) == 0);
    paint_sprite(wide_pixels, 8 * 4, red);
    paint_sprite(square_pixels, 4 * 4, (rmgui_color_t){0, 160, 0, 255});

    a_w = rmgui_font_measure(&font, "a", 1, SIZE);
    grin_w = rmgui_font_measure(&font, GRIN, 4, SIZE);
    beaming_w = rmgui_font_measure(&font, BEAMING, 4, SIZE);
    x_grin = a_w;
    x_beaming = a_w + grin_w + rmgui_font_measure(&font, "b", 1, SIZE);
    CHECK(grin_w > 3 && beaming_w > 3 && x_beaming + beaming_w < W);

    /* Without the hook: the face's own glyphs. */
    blank(&control);
    rmgui_font_draw(&font, &control, (rmgui_rect_t){0, 0, W, H}, 0, 4, text, length, SIZE, blue);

    /* With it: the sprites take the codepoints' boxes, nothing else moves. */
    rmgui_font_set_images(&font, images, &calls);
    blank(&hooked);
    rmgui_font_draw(&font, &hooked, (rmgui_rect_t){0, 0, W, H}, 0, 4, text, length, SIZE, blue);
    CHECK(calls == 2 && last_codepoint == 0x1F601u);
    CHECK(rmgui_font_measure(&font, text, length, SIZE) ==
          a_w + grin_w + rmgui_font_measure(&font, "b", 1, SIZE) + beaming_w +
          rmgui_font_measure(&font, "c", 1, SIZE));
    CHECK(columns_equal(&control, &hooked, 0, x_grin));
    CHECK(columns_equal(&control, &hooked, x_grin + grin_w, x_beaming));
    CHECK(columns_equal(&control, &hooked, x_beaming + beaming_w, W));
    box = ink_box(&hooked, x_grin, x_grin + grin_w);
    CHECK(box.w > 0 && box.w <= grin_w);
    /* 2:1 image, aspect kept: never taller than half its width plus rounding. */
    CHECK(box.h * 2 >= box.w - 1 && box.h * 2 <= box.w + 1);
    /* Centred in its advance, and only the image's own colour: not the ink. */
    CHECK(box.x - x_grin == (grin_w - box.w) / 2 || box.x - x_grin == (grin_w - box.w + 1) / 2);
    CHECK(memcmp(at(&hooked, box.x + box.w / 2, box.y + box.h / 2), &red, 4) == 0);
    for (int y = 0; y < H; ++y)
        for (int x = x_grin; x < x_grin + grin_w; ++x)
            CHECK(memcmp(at(&hooked, x, y), &blue, 4) != 0);
    box = ink_box(&hooked, x_beaming, x_beaming + beaming_w);
    CHECK(box.w > 0 && box.w == box.h);

    /* The text colour's alpha is the opacity. */
    blank(&hooked);
    rmgui_font_draw(&font, &hooked, (rmgui_rect_t){0, 0, W, H}, 0, 4, GRIN, 4, SIZE,
                    (rmgui_color_t){0, 0, 255, 128});
    box = ink_box(&hooked, 0, grin_w);
    CHECK(at(&hooked, box.x + box.w / 2, box.y + box.h / 2)[0] == 255 &&
          at(&hooked, box.x + box.w / 2, box.y + box.h / 2)[1] >= 125 &&
          at(&hooked, box.x + box.w / 2, box.y + box.h / 2)[1] <= 130);

    /* A clip outside the image paints none of it. */
    blank(&hooked);
    rmgui_font_draw(&font, &hooked, (rmgui_rect_t){0, 0, x_grin, H}, 0, 4, text, length, SIZE, blue);
    CHECK(ink_box(&hooked, x_grin, W).w == 0);

    /* Not asked for: ASCII, a zero-width joiner, an ill-formed subpart. */
    calls = 0;
    blank(&hooked);
    rmgui_font_draw(&font, &hooked, (rmgui_rect_t){0, 0, W, H}, 0, 4, "ab\xE2\x80\x8D\xF0\x9F", 8, SIZE, blue);
    CHECK(calls == 0);

    /* The field painter draws them too, caret and layout unchanged. */
    {
        rmgui_style_resolved_t rs;
        rmgui_field_t field = {0};
        rmgui_field_layout_t layout = {0};
        char storage[32];
        rmgui_field_metrics_t metrics = {&font, SIZE, rmgui_font_line_height(SIZE), 1, 100, 0, NULL};
        rmgui_rect_t rect = {0, 0, W, H}, content;
        int found = 0;

        CHECK(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_TEXT_FIELD,
                                  RMGUI_STYLE_STATE_NORMAL, SIZE, 100, &rs) == 0);
        content = rmgui_paint_content_box(rect, rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, &rs));
        snprintf(storage, sizeof storage, "a" GRIN "b");
        CHECK(rmgui_field_bind(&field, storage, sizeof storage - 1) == 0);
        CHECK(rmgui_field_layout(&field, &metrics, content, &layout) == 0);
        blank(&hooked);
        calls = 0;
        rmgui_field_paint(&hooked, &font, &rs, rect, rect, &field, &layout, RMGUI_FIELD_CARET_HIDDEN);
        CHECK(calls == 1);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                found |= memcmp(at(&hooked, x, y), &red, 4) == 0;
        CHECK(found);
    }

    /* The record painters draw the same pixels once the glyphs are prepared. */
    memset(&stream, 0, sizeof stream);
    stream.commands = commands; stream.command_capacity = 512;
    stream.resources = resources; stream.resource_capacity = 128;
    stream.payload = payload.bytes; stream.payload_capacity = sizeof payload.bytes;
    target = rmgui_target_record(&stream, W, H);
    CHECK(rmgui_font_prepare_to(&font, &target, text, length, SIZE) == 0);
    rmgui_font_draw_to(&font, &target, (rmgui_rect_t){0, 0, W, H}, 0, 4, text, length, SIZE, blue);
    CHECK(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    blank(&recorded);
    CHECK(rmgui_target_submit(&stream, &recorded, NULL, 0) == RMGUI_TARGET_OK);
    blank(&hooked);
    rmgui_font_draw(&font, &hooked, (rmgui_rect_t){0, 0, W, H}, 0, 4, text, length, SIZE, blue);
    CHECK(memcmp(hooked_pixels, recorded_pixels, sizeof hooked_pixels) == 0);

    /* NULL restores the glyphs; fini forgets the registration. */
    calls = 0;
    rmgui_font_set_images(&font, NULL, NULL);
    blank(&hooked);
    rmgui_font_draw(&font, &hooked, (rmgui_rect_t){0, 0, W, H}, 0, 4, text, length, SIZE, blue);
    CHECK(calls == 0 && memcmp(control_pixels, hooked_pixels, sizeof control_pixels) == 0);
    rmgui_font_set_images(&font, images, &calls);
    rmgui_font_fini(&font);
    CHECK(rmgui_font_init(&font, face, face_bytes) == 0);
    rmgui_font_draw(&font, &hooked, (rmgui_rect_t){0, 0, W, H}, 0, 4, text, length, SIZE, blue);
    CHECK(calls == 0);
    rmgui_font_set_images(NULL, images, &calls);
    rmgui_font_fini(&font);
    free(face);

    if (print_digest) {
        printf("font_image %08x\n", (unsigned)digest(recorded_pixels, sizeof recorded_pixels));
        return 0;
    }
    puts("font_image: colour images replace glyphs in CPU and record painters; advances, clip, alpha and record parity PASS");
    return 0;
}
