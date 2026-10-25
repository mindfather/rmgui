#include "../showcase/rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

static int read_rect(const char *line, const char *key, rmgui_rect_t *rect)
{
    const char *value = strstr(line, key);
    return value && sscanf(value + strlen(key), "%d,%d,%d,%d",
                            &rect->x, &rect->y, &rect->w, &rect->h) == 4;
}

static int click_size(int size)
{
    char name[64];
    int i;
    (void)snprintf(name, sizeof name, "hotspot=taskbar-size-%d ", size);
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        rmgui_rect_t rect;
        if (strstr(line, name) == NULL || !read_rect(line, "rect=", &rect))
            continue;
        rmgui_showcase_pointer_button(rect.x + rect.w / 2, rect.y + rect.h / 2, 1);
        rmgui_showcase_pointer_button(rect.x + rect.w / 2, rect.y + rect.h / 2, 0);
        rmgui_showcase_pointer_leave();
        return rmgui_showcase_frame();
    }
    return -1;
}

static const uint8_t *pixel(const rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
}

static int oracle(int size, int scale)
{
    rmgui_fb_t expected = {0};
    rmgui_style_resolved_t window;
    rmgui_desktop_style_resolved_t shell;
    rmgui_rect_t bar, desktop, tray, clock;
    int i, result = -1;
    const char *line = rmgui_showcase_desktop_line(0);
    const char *skin = rmgui_showcase_skin_name(g.skin);
    int panel_band = skin != NULL && strcmp(skin, "bevel-classic") == 0;
    if (!read_rect(line, "taskbar=", &bar) || !read_rect(line, "desktop=", &desktop) ||
        !read_rect(line, "tray=", &tray) || !read_rect(line, "clock=", &clock) ||
        bar.h != size * scale / 100 || tray.w != 4 * bar.h || tray.h != bar.h ||
        !rect_inside(tray, bar) || !rect_inside(clock, bar) ||
        clock.x != tray.x + tray.w || rmgui_showcase_mesh_item_count() != 5 ||
        resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &window) != 0 ||
        rmgui_style_resolve_desktop(&g.style, scale, &shell) != 0 ||
        rmgui_fb_alloc(&expected, g.fb.width, g.fb.height) != 0)
        return -1;
    if (rmgui_skin_paint(&expected, &window, RMGUI_SKIN_TARGET_BACKDROP,
            RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL, desktop, desktop,
            window.skin_origin_x, window.skin_origin_y) != 1) {
        rmgui_color_t background = shell.background;
        background.a = 255;
        rmgui_draw_fill_rect(&expected, desktop, background);
    }
    if (rmgui_skin_paint(&expected, &window,
            panel_band ? RMGUI_SKIN_TARGET_PANEL : RMGUI_SKIN_TARGET_WINDOW,
            panel_band ? RMGUI_SKIN_PART_FACE : RMGUI_SKIN_PART_TITLE,
            RMGUI_STYLE_STATE_NORMAL, bar, bar,
            window.skin_origin_x, window.skin_origin_y) != 1) {
        rmgui_draw_vgrad_stop_t stops[] = {
            {0, shell.taskbar_highlight}, {1, shell.taskbar_top},
            {bar.h / 2, shell.taskbar_middle}, {bar.h - 1, shell.taskbar_bottom}
        };
        rmgui_draw_vgrad(&expected, bar, stops, 4);
    }
    for (i = 0; i < 4; ++i) {
        rmgui_showcase_mesh_item_t item;
        rmgui_rect_t slot;
        int x, y;
        if (rmgui_showcase_mesh_item(i, &item) != 0 || item.icon != i + 1 ||
            !read_rect(rmgui_showcase_desktop_line(i + 1), "tray=", &slot) ||
            slot.x != tray.x + i * bar.h || slot.y != tray.y ||
            slot.w != bar.h || slot.h != bar.h ||
            memcmp(&slot, &item.rect, sizeof slot) != 0 ||
            memcmp(&slot, &item.clip, sizeof slot) != 0 ||
            item.notification_count != 12)
            goto done;
        for (y = 0; y < slot.h; ++y)
            for (x = 0; x < slot.w; ++x)
                if (memcmp(pixel(item.underlay, x, y),
                           pixel(&expected, slot.x + x, slot.y + y), 4) != 0) {
                    fprintf(stderr, "tray-icons: icon=%d underlay differs at %d,%d\n", item.icon, x, y);
                    goto done;
                }
        if (item.icon == 2) {
            int red = 0, white = 0;
            for (y = 0; y < slot.h / 2; ++y)
                for (x = slot.w / 2; x < slot.w; ++x) {
                    const uint8_t *p = pixel(&g.fb, slot.x + x, slot.y + y);
                    red += p[0] > 160 && p[1] < 80 && p[2] < 80 && p[3] == 255;
                    white += p[0] > 240 && p[1] > 240 && p[2] > 240 && p[3] == 255;
                }
            if (red < 10 || white == 0) {
                fprintf(stderr, "tray-icons: bell badge lacks red face or white count ink\n");
                goto done;
            }
        }
    }
    result = 0;
done:
    rmgui_fb_free(&expected);
    return result;
}

int main(void)
{
    static const char *const skins[] = {
        "none", "bevel-classic", "flat-hairline", "pixel-retro", "experience", "lion"
    };
    static const char *const schemes[] = {"default", "catppuccin-latte"};
    int skin, scheme, size, scale, cases = 0;
    for (skin = 0; skin < 6; ++skin)
        for (scheme = 0; scheme < 2; ++scheme)
            for (size = 48; size <= 64; size += 8)
                for (scale = 100; scale <= 400; scale += 100) {
                    if (rmgui_showcase_init(720 * scale / 100, 520 * scale / 100, scale) != 0 ||
                        rmgui_showcase_select_page(23) != 0 ||
                        rmgui_showcase_select_scheme(schemes[scheme]) != 0 ||
                        rmgui_showcase_select_skin(skins[skin]) != 0 ||
                        rmgui_showcase_frame() != 0 || click_size(size) != 0)
                        return 1;
                    rmgui_showcase_mesh_presenter(1);
                    if (rmgui_showcase_repaint() != 0 || oracle(size, scale) != 0) {
                        fprintf(stderr, "tray-icons: FAIL skin=%s scheme=%s size=%d scale=%d\n",
                                skins[skin], schemes[scheme], size, scale);
                        return 1;
                    }
                    rmgui_showcase_shutdown();
                    ++cases;
                }
    printf("tray-icons: PASS %d minimum-sheet cases; four contained persistent tray squares, far-right clock, badge count 12 and every underlay pixel equals the independently painted band\n", cases);
    return 0;
}
