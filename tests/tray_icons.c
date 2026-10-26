#include "../showcase/rmgui_showcase_internal.h"
#include "../showcase/rmgui_showcase_desktop_shell.h"
#include <rmgui/mesh_large_paint.h>

#include <stdio.h>
#include <string.h>

static unsigned surface_paints;

rmgui_mesh_result_t __real_rmgui_mesh_large_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_large_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t bytes);

rmgui_mesh_result_t __wrap_rmgui_mesh_large_paint(rmgui_fb_t *fb, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_mesh_large_instance_t *instance,
    const rmgui_mesh_camera_t *camera, const rmgui_mesh_style_t *style,
    void *scratch, size_t bytes)
{
    ++surface_paints;
    return __real_rmgui_mesh_large_paint(fb, rect, clip, instance, camera, style, scratch, bytes);
}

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
        if (rmgui_showcase_frame() != 0 || taskbar_icon_size() != size) {
            fprintf(stderr, "tray-icons: taskbar-size-%d selection failed\n", size);
            return -1;
        }
        return 0;
    }
    fprintf(stderr, "tray-icons: missing taskbar-size-%d hotspot\n", size);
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
            RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_TITLE,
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
    {
        rmgui_showcase_mesh_item_t globe;
        const rmgui_mesh_large_model_t *model;
        unsigned material;
        if (rmgui_showcase_mesh_item(4, &globe) != 0 || globe.icon != 0 ||
            globe.style.start_orb != 0 || globe.style.outline_width != 0 ||
            globe.style.supersample != 1) {
            fprintf(stderr, "tray-icons: globe insertion is not single-sample ordinary cel without outline\n");
            goto done;
        }
        model = globe.instance->model;
        if (model->triangle_count != 48612 || model->vertex_count != 88435 ||
            model->duration != 4.0f || model->atlas.width != 512 || model->atlas.height != 256 ||
            model->primitive_count != 2 || model->material_count != 2 || model->draw_count != 2 ||
            !model->materials[0].textured || model->materials[1].textured) {
            fprintf(stderr, "tray-icons: globe geometry, atlas or surface/recess materials differ from delivered GLB\n");
            goto done;
        }
        for (material = 0; material < model->material_count; ++material)
            if (model->materials[material].blend || model->materials[material].color[3] != 1.0f) {
                fprintf(stderr, "tray-icons: globe material %u is not opaque\n", material);
                goto done;
            }
    }
    result = 0;
done:
    rmgui_fb_free(&expected);
    return result;
}

static int globe_failure(const char *reason)
{
    fprintf(stderr, "tray-icons: globe state: %s\n", reason);
    return -1;
}

static int period_oracle(const char *skin)
{
    int ids[DESKTOP_SHELL_MAX_HITS];
    uint8_t exposed[DESKTOP_SHELL_MAX_HITS] = {0};
    rmgui_rect_t rects[DESKTOP_SHELL_MAX_HITS];
    rmgui_rect_t frame = {0, 0, g.fb.width, g.fb.height};
    int i, count = 0;
    if (!desktop_period_active())
        return globe_failure("period skin did not select its shell");
    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        int id, j;
        if (sscanf(line, "shell_hit=%d", &id) != 1)
            continue;
        if (count == DESKTOP_SHELL_MAX_HITS || id < 0 ||
            !read_rect(line, "rect=", &rects[count]))
            return globe_failure("invalid period shell hit receipt");
        for (j = 0; j < count; ++j)
            if (ids[j] == id)
                return globe_failure("duplicate period shell hit id");
        ids[count++] = id;
    }
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        const char *hit = strstr(line, "hotspot=shell-hit-");
        rmgui_rect_t rect;
        int id, j;
        if (!hit)
            continue;
        if (sscanf(hit, "hotspot=shell-hit-%d", &id) != 1 ||
            !read_rect(line, "rect=", &rect))
            return globe_failure("invalid period shell hotspot");
        for (j = 0; j < count && ids[j] != id; ++j) {}
        if (j == count || memcmp(&rect, &rects[j], sizeof rect) != 0)
            return globe_failure("stale period shell hotspot");
        if (exposed[j])
            return globe_failure("duplicate period shell hotspot id");
        exposed[j] = 1;
    }
    for (i = 0; i < rmgui_showcase_mesh_item_count(); ++i) {
        rmgui_showcase_mesh_item_t item;
        if (rmgui_showcase_mesh_item(i, &item) != 0 ||
            item.rect.w <= 0 || item.rect.h <= 0 ||
            !rect_inside(item.rect, frame) || !rect_inside(item.clip, item.rect) ||
            !rect_inside(item.clip, frame) || !item.underlay || !item.underlay->pixels) {
            fprintf(stderr, "tray-icons: invalid %s mesh insertion %d\n", skin, i);
            return -1;
        }
    }
    return 0;
}

static int idle_frames(int items)
{
    unsigned before;
    int frame, settled = 0;
    for (frame = 0; frame < 128 && !settled; ++frame) {
        unsigned wake = rmgui_showcase_advance(16);
        if (rmgui_showcase_frame() != 0)
            return globe_failure("settling frame");
        settled = wake == 0 && rmgui_showcase_damage(NULL, NULL, NULL, NULL) == 0;
    }
    if (!settled)
        return globe_failure("desktop motion or damage never settles");
    if (items < 0)
        items = rmgui_showcase_mesh_item_count();
    before = surface_paints;
    for (frame = 0; frame < 8; ++frame) {
        if (rmgui_showcase_advance(16) != 0 || rmgui_showcase_frame() != 0 ||
            rmgui_showcase_damage(NULL, NULL, NULL, NULL) != 0 ||
            rmgui_showcase_mesh_item_count() != items || surface_paints != before)
            return globe_failure("idle clock damages sheet or loses retained presenter items");
    }
    return 0;
}

static int globe_state(void)
{
    rmgui_rect_t globe;
    rmgui_showcase_mesh_item_t item;
    float rest[RMGUI_MESH_MAX_NODES][16];
    unsigned before;
    int x, y;
    if (rmgui_showcase_init(1180, 760, 100) != 0 ||
        rmgui_showcase_select_page(23) != 0 || rmgui_showcase_frame() != 0)
        return globe_failure("initial TASKBAR frame");
    rmgui_showcase_pointer_leave();
    if (rmgui_showcase_frame() != 0)
        return globe_failure("initial pointer leave frame");
    before = surface_paints;
    if (rmgui_showcase_repaint() != 0 || surface_paints != before ||
        !read_rect(rmgui_showcase_desktop_line(0), "start=", &globe))
        return globe_failure("initial rest sprite reused");
    if (idle_frames(0) != 0)
        return -1;
    x = globe.x + globe.w / 2;
    y = globe.y + globe.h / 2;
    rmgui_showcase_pointer_move(x, y);
    if (rmgui_showcase_frame() != 0)
        return globe_failure("hover entry frame");
    rmgui_showcase_advance(1000);
    if (rmgui_showcase_frame() != 0 || surface_paints <= before)
        return globe_failure("hover invalidates cached pixels");
    rmgui_showcase_pointer_leave();
    if (rmgui_showcase_frame() != 0)
        return globe_failure("return-to-rest frame");
    before = surface_paints;
    if (rmgui_showcase_repaint() != 0 || surface_paints != before)
        return globe_failure("returned rest sprite reused");
    rmgui_showcase_mesh_presenter(1);
    if (rmgui_showcase_repaint() != 0 || rmgui_showcase_mesh_item(4, &item) != 0)
        return globe_failure("presenter globe insertion");
    memcpy(rest, item.instance->world, sizeof rest);
    rmgui_showcase_pointer_move(x, y);
    if (rmgui_showcase_frame() != 0 || rmgui_showcase_advance(1000) != 1 ||
        rmgui_showcase_frame() != 0 || rmgui_showcase_mesh_item(4, &item) != 0 ||
        memcmp(rest, item.instance->world, sizeof rest) == 0)
        return globe_failure("one-second Hover changes pose");
    rmgui_showcase_advance(3000);
    if (rmgui_showcase_frame() != 0 || rmgui_showcase_mesh_item(4, &item) != 0 ||
        memcmp(rest, item.instance->world, sizeof rest) != 0)
        return globe_failure("four-second Hover wraps to rest");
    rmgui_showcase_pointer_button(x, y, 1);
    if (rmgui_showcase_frame() != 0 || rmgui_showcase_mesh_item(4, &item) != 0 ||
        item.camera.scale != 2.3f)
        return globe_failure("pressed globe camera scale");
    rmgui_showcase_pointer_button(x, y, 0);
    rmgui_showcase_pointer_leave();
    if (rmgui_showcase_frame() != 0 || rmgui_showcase_advance(0) != 1)
        return globe_failure("clicked globe retains keyboard-focus animation");
    rmgui_showcase_key(RMGUI_SHOWCASE_KEY_DOWN, 0);
    if (rmgui_showcase_frame() != 0 || rmgui_showcase_advance(0) != 0)
        return globe_failure("window-control focus returns globe to idle");
    if (idle_frames(5) != 0)
        return -1;
    if (rmgui_showcase_select_page(6) != 0 || rmgui_showcase_frame() != 0 ||
        rmgui_showcase_mesh_item_count() != 1 || rmgui_showcase_mesh_item(0, &item) != 0 ||
        item.icon != 0 || item.instance->model->triangle_count != 48612)
        return globe_failure("WINDOW desktop globe insertion");
    rmgui_showcase_shutdown();
    return 0;
}

int main(void)
{
    static const char *const skins[] = {
        "none", "bevel-classic", "flat-hairline", "pixel-retro", "experience", "lion"
    };
    static const char *const schemes[] = {"default", "catppuccin-latte"};
    int skin, scheme, size, scale, cases = 0;
    if (globe_state() != 0) {
        fprintf(stderr, "tray-icons: FAIL globe mesh, Hover loop, pressed state or rest sprite cache\n");
        return 1;
    }
    for (skin = 0; skin < 6; ++skin)
        for (scheme = 0; scheme < 2; ++scheme)
            for (size = 48; size <= 64; size += 8)
                for (scale = 100; scale <= 400; scale += 100) {
                    if (rmgui_showcase_init(720 * scale / 100, 520 * scale / 100, scale) != 0 ||
                        rmgui_showcase_select_page(23) != 0 ||
                        rmgui_showcase_select_skin(skins[skin]) != 0 ||
                        rmgui_showcase_select_scheme(schemes[scheme]) != 0 ||
                        rmgui_showcase_frame() != 0 || click_size(size) != 0) {
                        fprintf(stderr, "tray-icons: setup failed skin=%s scheme=%s size=%d scale=%d: %s\n",
                                skins[skin], schemes[scheme], size, scale,
                                rmgui_showcase_desktop_line(0));
                        return 1;
                    }
                    rmgui_showcase_mesh_presenter(1);
                    if (rmgui_showcase_repaint() != 0 ||
                        (skin < 4 ? oracle(size, scale) : period_oracle(skins[skin])) != 0 ||
                        idle_frames(skin < 4 ? 5 : -1) != 0 ||
                        (skin >= 4 && period_oracle(skins[skin]) != 0)) {
                        fprintf(stderr, "tray-icons: FAIL skin=%s scheme=%s size=%d scale=%d\n",
                                skins[skin], schemes[scheme], size, scale);
                        return 1;
                    }
                    rmgui_showcase_shutdown();
                    ++cases;
                }
    printf("tray-icons: PASS globe Hover/cache/pressed/desktop state, %d legacy minimum-sheet cases and %d period shell safety cases; opaque textured globe, four contained persistent tray squares, far-right clock, badge count 12 and independent underlay oracle\n",
           cases * 4 / 6, cases * 2 / 6);
    return 0;
}
