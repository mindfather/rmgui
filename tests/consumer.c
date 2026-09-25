/*
 * A consumer that knows only the installed umbrella header and the link
 * contract `librmgui.a libckdl.a -lm`: the archive reports the version and
 * ABI generation of the headers it was staged with, the style engine keeps
 * its declaration contract (decode rejects unknown keys and out-of-range
 * values without touching the destination; a valid negative typography
 * delta resolves), and every framebuffer and draw primitive refuses a NULL
 * framebuffer without writing anything.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* Decoding `text` fails, names the failure, and leaves `*out` unchanged. */
static void expect_rejected(const char *text, const char *what)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t out;
    rmgui_style_snapshot_t sentinel;
    int rc;
    memset(&sentinel, 0x5a, sizeof sentinel);
    out = sentinel;
    rc = rmgui_style_decode_kdl(text, strlen(text), &out, error, sizeof error);
    expect(rc == -1 && error[0] != '\0' &&
               memcmp(&out, &sentinel, sizeof out) == 0,
           what, error);
}

/* Every draw.h primitive and fb.h function handed a NULL framebuffer (as
 * the target, or as either side of a blit) writes nothing and returns. */
static void check_null_fb(void)
{
    static const rmgui_draw_vgrad_stop_t stops[2] = {{0, {10, 20, 30, 255}},
                                                     {3, {200, 100, 50, 255}}};
    const rmgui_color_t ink = {255, 255, 255, 255};
    const rmgui_color_t dark = {0, 0, 0, 255};
    const rmgui_rect_t all = {0, 0, 4, 4};
    uint8_t pattern[4 * 4 * RMGUI_FB_BYTES_PER_PIXEL];
    rmgui_fb_t ref = {0, 0, NULL};
    size_t i;

    if (rmgui_fb_alloc(&ref, 4, 4) != 0) {
        expect(0, "a 4x4 reference framebuffer allocates", "");
        return;
    }
    for (i = 0; i < sizeof pattern; ++i)
        ref.pixels[i] = (uint8_t)(i * 7u + 3u);
    memcpy(pattern, ref.pixels, sizeof pattern);

    rmgui_draw_pixel(NULL, 1, 1, ink);
    rmgui_draw_hline(NULL, 0, 1, 4, ink);
    rmgui_draw_vline(NULL, 1, 0, 4, ink);
    rmgui_draw_rect(NULL, all, ink);
    rmgui_draw_fill_rect(NULL, all, ink);
    rmgui_draw_fill_rounded(NULL, all, 2, ink);
    rmgui_draw_line(NULL, 0, 0, 3, 3, ink);
    rmgui_draw_vgrad(NULL, all, stops, 2);
    rmgui_draw_bevel_raised(NULL, all, ink, dark);
    rmgui_draw_bevel_recessed(NULL, all, ink, dark);
    rmgui_fb_clear(NULL, ink);
    rmgui_fb_fill_rect(NULL, all, ink);
    rmgui_fb_blit(NULL, &ref, 0, 0);
    rmgui_fb_blit_scaled(NULL, &ref, 0, 0, 2);
    rmgui_fb_blit_stretch(NULL, &ref, all);
    rmgui_fb_blit(&ref, NULL, 0, 0);
    rmgui_fb_blit_scaled(&ref, NULL, 0, 0, 2);
    rmgui_fb_blit_stretch(&ref, NULL, all);
    expect(memcmp(ref.pixels, pattern, sizeof pattern) == 0,
           "blits from a NULL source leave the destination unchanged", "");
    expect(rmgui_fb_alloc(NULL, 4, 4) == -1, "rmgui_fb_alloc refuses NULL", "");
    expect(rmgui_fb_resize(NULL, 4, 4) == -1, "rmgui_fb_resize refuses NULL", "");
    rmgui_fb_free(NULL);
    rmgui_fb_free(&ref);
}

int main(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_resolved_t rs;

    expect(rmgui_abi_version() == RMGUI_ABI_VERSION,
           "archive ABI matches the headers", "");
    expect(strcmp(rmgui_version(), RMGUI_VERSION_STRING) == 0,
           "archive version matches the headers", rmgui_version());

    expect_rejected("schema 1\ntemplate button {\n    no-such-field 3\n}\n",
                    "an unknown template key is rejected");
    expect_rejected("schema 1\ntemplate button {\n    pad-x 1000\n}\n",
                    "a value outside its schema row is rejected");

    /* typography.button -2 is inside its row (-8..48): a 14 px button
     * resolves at 12 px. */
    style.typography.button = -2;
    expect(rmgui_style_validate(&style, error, sizeof error) == 0,
           "a negative typography delta validates", error);
    expect(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_BUTTON,
                               RMGUI_STYLE_STATE_NORMAL, 14, 100, &rs) == 0 &&
               rs.font_px == 12,
           "a negative typography delta resolves", "button at 14 px, delta -2");
    check_null_fb();

    if (failures != 0)
        return 1;
    printf("consumer: rmgui %s ABI %d via <rmgui/rmgui.h>; style contract "
           "PASS\n", rmgui_version(), rmgui_abi_version());
    return 0;
}
