#include "../showcase/rmgui_showcase_internal.h"
#include "../showcase/rmgui_showcase_desktop_shell.h"
#include <rmgui/mesh_large_paint.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned surface_paints;
#define SOURCE_CAPACITY 5
#define SOURCE_SIDE 384
static struct {
    rmgui_rect_t visible;
    unsigned char pixels[SOURCE_SIDE * SOURCE_SIDE * 4];
} sources[SOURCE_CAPACITY];
static int capturing_sources, source_count, source_error;
static int force_shell_refusal, forced_refusals;

int __real_desktop_tiger_arrange(const desktop_shell_frame_t *, desktop_shell_layout_t *);
int __real_desktop_vista_arrange(const desktop_shell_frame_t *, desktop_shell_layout_t *);
int __wrap_desktop_tiger_arrange(const desktop_shell_frame_t *, desktop_shell_layout_t *);
int __wrap_desktop_vista_arrange(const desktop_shell_frame_t *, desktop_shell_layout_t *);
int __wrap_desktop_tiger_arrange(const desktop_shell_frame_t *frame, desktop_shell_layout_t *out)
{
    if (force_shell_refusal) { ++forced_refusals; return -1; }
    return __real_desktop_tiger_arrange(frame, out);
}
int __wrap_desktop_vista_arrange(const desktop_shell_frame_t *frame, desktop_shell_layout_t *out)
{
    if (force_shell_refusal) { ++forced_refusals; return -1; }
    return __real_desktop_vista_arrange(frame, out);
}


void __real_rmgui_fb_fill_rect(rmgui_fb_t *, rmgui_rect_t, rmgui_color_t);
void __wrap_rmgui_fb_fill_rect(rmgui_fb_t *, rmgui_rect_t, rmgui_color_t);
void __wrap_rmgui_fb_fill_rect(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_color_t color)
{
    int count = rmgui_showcase_mesh_item_count();
    if (capturing_sources && fb == &g.fb && color.a == 0 && count > source_count) {
        int x, y;
        if (count != source_count + 1 || count > SOURCE_CAPACITY ||
            rect.w > SOURCE_SIDE || rect.h > SOURCE_SIDE) {
            source_error = 1;
        } else {
            sources[source_count].visible = rect;
            for (y = 0; y < rect.h; ++y)
                for (x = 0; x < rect.w; ++x) {
                    const unsigned char *src = fb->pixels +
                        ((size_t)(rect.y + y) * (size_t)fb->width + (size_t)(rect.x + x)) * 4;
                    unsigned char *dst = sources[source_count].pixels +
                        ((size_t)y * (size_t)rect.w + (size_t)x) * 4;
                    int channel;
                    dst[3] = src[3];
                    for (channel = 0; channel < 3; ++channel) {
                        unsigned value = src[3] ? ((unsigned)src[channel] * 255u + src[3] / 2u) / src[3] : 0;
                        dst[channel] = (uint8_t)(value > 255u ? 255u : value);
                    }
                }
        }
        source_count = count;
    }
    __real_rmgui_fb_fill_rect(fb, rect, color);
}

static int source_repaint(void)
{
    int result;
    source_count = source_error = 0;
    capturing_sources = 1;
    result = rmgui_showcase_repaint();
    capturing_sources = 0;
    return result;
}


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
                    white += p[0] > 210 && p[1] > 150 && p[2] > 150 && p[3] == 255;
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
        int hover = rmgui_mesh_large_clip_find(model, "Hover");
        if (hover < 0 || model->clips[hover].duration != 4.0f) {
            fprintf(stderr, "tray-icons: globe needs a unique four-second Hover clip\n");
            goto done;
        }
        if (model->triangle_count != 48612 || model->vertex_count != 88435 ||
            model->atlas.width != 512 || model->atlas.height != 256 ||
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

static int underlay_matches(const rmgui_showcase_mesh_item_t *item, int index)
{
    rmgui_rect_t visible;
    int x, y;
    if (source_error || index < 0 || index >= SOURCE_CAPACITY || index >= source_count) return 0;
    visible = sources[index].visible;
    if (memcmp(&visible, &item->clip, sizeof visible) != 0) return 0;
    for (y = 0; y < visible.h; ++y)
        for (x = 0; x < visible.w; ++x)
            if (memcmp(pixel(item->underlay, visible.x - item->rect.x + x,
                    visible.y - item->rect.y + y),
                sources[index].pixels + ((size_t)y * (size_t)visible.w + (size_t)x) * 4, 4) != 0)
                return 0;
    return 1;
}

static rmgui_color_t glass_stop(const desktop_art_t *art, desktop_chrome_role_t role, unsigned weight)
{
    rmgui_color_t a = art->chrome[role], b = g.style.colors.text;
    if ((unsigned)b.r + b.g + b.b > (unsigned)g.style.colors.background.r +
        g.style.colors.background.g + g.style.colors.background.b) b = g.style.colors.background;
    return (rmgui_color_t){(uint8_t)(((256 - weight) * a.r + weight * b.r) / 256),
        (uint8_t)(((256 - weight) * a.g + weight * b.g) / 256),
        (uint8_t)(((256 - weight) * a.b + weight * b.b) / 256), a.a};
}


static int period_underlays(const char *skin, rmgui_rect_t desktop, rmgui_rect_t bar)
{
    const desktop_art_t *art = desktop_art_current();
    rmgui_fb_t expected = {0};
    rmgui_rect_t track = {0};
    int i, result = -1, globe_count = 0, client_count = 0;
    int negative_rejections = 0;
    if (source_error || source_count != rmgui_showcase_mesh_item_count() ||
        source_count > SOURCE_CAPACITY || !art || !art->wallpaper) {
        fprintf(stderr, "tray-icons: %s source capture error=%d captured=%d insertions=%d art=%d wallpaper=%d\n",
            skin, source_error, source_count, rmgui_showcase_mesh_item_count(), art != NULL,
            art != NULL && art->wallpaper != NULL);
        return -1;
    }
    if (rmgui_fb_alloc(&expected, g.fb.width, g.fb.height) != 0) return -1;
    rmgui_fb_clear(&expected, g.style.colors.background);
    if (strcmp(skin, "experience") == 0) {
        rmgui_draw_vgrad_stop_t stops[] = {
            {0, glass_stop(art, DESKTOP_CHROME_NAV_TOP, 112)},
            {bar.h / 2 - 1, glass_stop(art, DESKTOP_CHROME_NAV_MIDDLE, 192)},
            {bar.h / 2, glass_stop(art, DESKTOP_CHROME_NAV_BOTTOM, 224)},
            {bar.h - 1, glass_stop(art, DESKTOP_CHROME_NAV_BOTTOM, 224)}
        };
        rmgui_fb_blit_filtered(&expected, art->wallpaper,
            (rmgui_rect_t){0, 0, art->wallpaper->width, art->wallpaper->height}, desktop, desktop);
        for (int y = 0; y < bar.h; ++y) {
            rmgui_color_t color = rmgui_draw_vgrad_color(stops, 4, y);
            color.a = (uint8_t)(176 + 48 * y / (bar.h - 1));
            rmgui_draw_fill_rect(&expected, (rmgui_rect_t){bar.x, bar.y + y, bar.w, 1}, color);
        }
        {
            rmgui_color_t top = glass_stop(art, DESKTOP_CHROME_NAV_TOP, 112);
            rmgui_color_t light = art->chrome[DESKTOP_CHROME_HIGHLIGHT];
            rmgui_color_t edge = {
                (uint8_t)((208u * top.r + 48u * light.r) / 256u),
                (uint8_t)((208u * top.g + 48u * light.g) / 256u),
                (uint8_t)((208u * top.b + 48u * light.b) / 256u), 208
            };
            rmgui_fb_blit_filtered(&expected, art->wallpaper,
                (rmgui_rect_t){0, 0, art->wallpaper->width, art->wallpaper->height},
                desktop, (rmgui_rect_t){bar.x, bar.y, bar.w, 1});
            rmgui_draw_fill_rect(&expected, (rmgui_rect_t){bar.x, bar.y, bar.w, 1}, edge);
        }
    }
    if (strcmp(skin, "lion") == 0) {
        rmgui_style_resolved_t rs;
        for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
            const char *line = rmgui_showcase_desktop_line(i);
            if (strncmp(line, "shell_window=4 ", 15) == 0)
                (void)read_rect(line, "client=", &track);
        }
        if (track.w > 0 && track.h > 0 &&
            (resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) != 0 ||
             rmgui_skin_paint(&expected, &rs, RMGUI_SKIN_TARGET_WINDOW, RMGUI_SKIN_PART_BODY,
                0, track, track, track.x, track.y) != 1)) goto done;
    }
    for (i = 0; i < rmgui_showcase_mesh_item_count(); ++i) {
        rmgui_showcase_mesh_item_t item;
        int x, y;
        if (rmgui_showcase_mesh_item(i, &item) != 0 || !underlay_matches(&item, i)) {
            fprintf(stderr, "tray-icons: %s insertion %d underlay differs from actual pre-clear source\n", skin, i);
            goto done;
        }
        if (item.clip.w <= 0 || item.clip.h <= 0) continue;
        if (item.icon == 0) {
            ++globe_count;
            if (strcmp(skin, "experience") != 0 || item.rect.w != (10 * bar.h + 4) / 9 ||
                item.rect.h != item.rect.w || item.style.start_orb || item.style.outline_width != 0 ||
                item.style.supersample != 2) goto done;
        } else {
            ++client_count;
        }
        for (y = item.clip.y; y < item.clip.y + item.clip.h; ++y)
            for (x = item.clip.x; x < item.clip.x + item.clip.w; ++x) {
                const uint8_t *actual = pixel(item.underlay, x - item.rect.x, y - item.rect.y);
                const uint8_t *wanted = pixel(&expected, x, y);
                rmgui_color_t background = g.style.colors.background;
                if (strcmp(skin, "experience") == 0) {
                    if (item.icon != 1 && item.icon != 2) continue;
                } else if (item.icon != 0 &&
                    !(strcmp(skin, "lion") == 0 && item.icon == 1 && rect_contains(track, x, y)))
                    wanted = (const uint8_t *)&background;
                if (strcmp(skin, "experience") == 0 && !rect_inside(item.rect, bar)) goto done;
                if (memcmp(actual, wanted, 4) != 0) {
                    fprintf(stderr, "tray-icons: %s icon=%d dirty %s underlay at %d,%d\n",
                        skin, item.icon, item.icon ? "client material" : "wallpaper/taskbar", x, y);
                    goto done;
                }
            }
        {
            unsigned char wrong_pixels[SOURCE_SIDE * SOURCE_SIDE * 4];
            rmgui_fb_t wrong;
            rmgui_showcase_mesh_item_t plated = item;
            size_t bytes = (size_t)item.underlay->width * (size_t)item.underlay->height * 4;
            int x = item.clip.x - item.rect.x, y = item.clip.y - item.rect.y;
            if (bytes > sizeof wrong_pixels) goto done;
            memcpy(wrong_pixels, item.underlay->pixels, bytes);
            wrong = (rmgui_fb_t){item.underlay->width, item.underlay->height, wrong_pixels};
            rmgui_draw_fill_rect(&wrong, (rmgui_rect_t){x, y, item.clip.w, item.clip.h}, g.style.colors.raised);
            wrong.pixels[((size_t)y * (size_t)wrong.width + (size_t)x) * 4] =
                pixel(item.underlay, x, y)[0] ^ 255u;
            plated.underlay = &wrong;
            if (underlay_matches(&plated, i)) {
                fprintf(stderr, "tray-icons: negative button-plate underlay signature accepted\n");
                goto done;
            }
            ++negative_rejections;
        }
    }
    if ((strcmp(skin, "experience") == 0 ? globe_count != 1 || client_count == 0 : globe_count != 0) ||
        rmgui_showcase_mesh_item_count() == 0) {
        fprintf(stderr, "tray-icons: %s native insertions=%d visible-globes=%d visible-clients=%d\n",
            skin, rmgui_showcase_mesh_item_count(), globe_count, client_count);
        goto done;
    }
    printf("SHELL-MESH skin=%s insertions=%d visible-client-evidence=%d clipped-only=%d\n",
        skin, rmgui_showcase_mesh_item_count(), client_count, negative_rejections == 0);
    printf("NEGATIVE signature=button-plated-mesh-underlay skin=%s scale=%d verdict=%s rejected=%d\n",
        skin, g.scale_percent, negative_rejections ? "FAIL" : "NOT-EXERCISED", negative_rejections);
    result = 0;
done:
    rmgui_fb_free(&expected);
    return result;
}

static int period_oracle(const char *skin)
{
    unsigned vista_icons = 0;
    int ids[DESKTOP_SHELL_MAX_HITS];
    uint8_t exposed[DESKTOP_SHELL_MAX_HITS] = {0};
    rmgui_rect_t rects[DESKTOP_SHELL_MAX_HITS];
    rmgui_rect_t frame = {0, 0, g.fb.width, g.fb.height};
    int i, count = 0;
    rmgui_rect_t desktop = {0}, bar = {0}, menu_bar = {0};
    const char *summary = rmgui_showcase_desktop_line(0);
    if (!read_rect(summary, "desktop=", &desktop)) return globe_failure("missing desktop extent");
    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        if (strncmp(line, "shell=", 6) != 0) continue;
        if (!read_rect(line, "taskbar=", &bar) || !read_rect(line, "menu_bar=", &menu_bar))
            return globe_failure("missing named shell bands");
        if (strcmp(skin, "experience") == 0) {
            if (strncmp(line, "shell=vista ", 12) != 0 ||
                bar.h != (24 * g.scale_percent + 50) / 100) return globe_failure("Vista fixed 24px taskbar");
        } else if (strncmp(line, "shell=tiger ", 12) != 0 ||
            menu_bar.h != (22 * g.scale_percent + 50) / 100 || bar.h != 0)
            return globe_failure("Tiger fixed menu and absent legacy taskbar");
        break;
    }
    if (i == rmgui_showcase_desktop_count()) return globe_failure("missing named shell receipt");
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
            item.icon < 0 || item.icon >= 5 || !rect_inside(item.clip, item.rect) ||
            !rect_inside(item.clip, frame) || !item.underlay || !item.underlay->pixels) {
            fprintf(stderr, "tray-icons: invalid %s mesh insertion %d\n", skin, i);
            return -1;
        }
        if (strcmp(skin, "experience") == 0) {
            unsigned bit = 1u << (unsigned)item.icon;
            int j, task = item.icon >= 3 ? item.icon + 19 : -1;
            int tray = item.icon == 0 ? 1 : item.icon + 29;
            for (j = 0; j < count && ids[j] != task; ++j) {}
            if (j < count) {
                rmgui_rect_t expected = {
                    rects[j].x + (6 * g.scale_percent + 50) / 100,
                    rects[j].y + (4 * g.scale_percent + 50) / 100,
                    (16 * g.scale_percent + 50) / 100,
                    (16 * g.scale_percent + 50) / 100
                };
                if (memcmp(&expected, &item.rect, sizeof expected) != 0)
                    return globe_failure("Vista real task mesh is not in its own task hit");
            } else {
                for (j = 0; j < count && ids[j] != tray; ++j) {}
                if (j == count || memcmp(&rects[j], &item.rect, sizeof item.rect) != 0)
                    return globe_failure("Vista tray/orb mesh is not in its matching hit");
            }
            if ((vista_icons & bit) != 0)
                return globe_failure("duplicate Vista icon exceeds unique mesh contract");
            vista_icons |= bit;
        }
    }
    if (strcmp(skin, "experience") == 0) {
        int x;
        if (vista_icons != 31u || rmgui_showcase_mesh_item_count() != 5)
            return globe_failure("Vista must retain exactly globe, volume, bell, bug and gear");
        for (x = bar.x + (64 * g.scale_percent + 50) / 100; x < bar.x + bar.w; ++x) {
            const uint8_t *p = pixel(&g.fb, x, bar.y);
            if (p[0] >= 235 && p[1] >= 235 && p[2] >= 235 && p[3] == 255)
                return globe_failure("near-white Vista taskbar top row");
        }
        for (i = 0; i < count; ++i) {
            if (ids[i] == 1 && (rects[i].w != (10 * bar.h + 4) / 9 ||
                rects[i].y + rects[i].h != bar.y + bar.h))
                return globe_failure("Vista orb must be bottom-aligned with only its top tenth above taskbar");
            if ((ids[i] >= 10 && ids[i] <= 12) || ids[i] == 21 || ids[i] == 24)
                return globe_failure("undefined quick-launch or popup task entry");
        }
    }
    return period_underlays(skin, desktop, bar);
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
    float rest[32][16];
    size_t rest_bytes;
    unsigned before;
    int x, y;
    if (rmgui_showcase_init(1180, 760, 100) != 0 ||
        rmgui_showcase_select_skin("none") != 0 ||
        rmgui_showcase_select_page(23) != 0 || rmgui_showcase_frame() != 0)
        return globe_failure("initial Desktop Environment frame");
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
    rest_bytes = item.instance->model->node_count * sizeof rest[0];
    if (rest_bytes > sizeof rest) return globe_failure("fixture node capacity");
    memcpy(rest, item.instance->world, rest_bytes);
    rmgui_showcase_pointer_move(x, y);
    if (rmgui_showcase_frame() != 0 || rmgui_showcase_advance(1000) != 1 ||
        rmgui_showcase_frame() != 0 || rmgui_showcase_mesh_item(4, &item) != 0 ||
        memcmp(rest, item.instance->world, rest_bytes) == 0)
        return globe_failure("one-second Hover changes pose");
    rmgui_showcase_advance(3000);
    if (rmgui_showcase_frame() != 0 || rmgui_showcase_mesh_item(4, &item) != 0 ||
        memcmp(rest, item.instance->world, rest_bytes) != 0)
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
        rmgui_showcase_mesh_item_count() != 0)
        return globe_failure("WINDOW page retains a Desktop Environment mesh insertion");
    rmgui_showcase_shutdown();
    return 0;
}

typedef struct {
    rmgui_rect_t desktop, area, dock, frames[DESKTOP_SHELL_MAX_WINDOWS];
    unsigned long dock_progress;
} fit_snapshot_t;

static int fit_capture(fit_snapshot_t *out)
{
    int i, windows = 0, shell = 0;
    memset(out, 0, sizeof *out);
    if (!read_rect(rmgui_showcase_desktop_line(0), "desktop=", &out->desktop) ||
        !read_rect(rmgui_showcase_desktop_line(0), "area=", &out->area)) return -1;
    for (i = 1; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        if (strncmp(line, "window=", 7) == 0) {
            if (windows == DESKTOP_SHELL_MAX_WINDOWS) return -1;
            if (strstr(line, "state=open ") && !read_rect(line, "frame=", &out->frames[windows]))
                return -1;
            ++windows;
        } else if (strncmp(line, "shell=", 6) == 0) {
            const char *progress = strstr(line, "dock_progress_q16=");
            if (!read_rect(line, "dock=", &out->dock) || !progress ||
                sscanf(progress + strlen("dock_progress_q16="), "%lu", &out->dock_progress) != 1)
                return -1;
            shell = 1;
        }
    }
    return windows == DESKTOP_SHELL_MAX_WINDOWS && shell ? 0 : -1;
}

static int fit_valid(const fit_snapshot_t *fit, int tiger, int scale)
{
    int i, open = 0;
    int menu = tiger ? (22 * scale + 50) / 100 : 0;
    int bottom = ((tiger ? 71 : 24) * scale + 50) / 100;
    rmgui_rect_t area = {fit->desktop.x, fit->desktop.y + menu,
        fit->desktop.w, fit->desktop.h - menu - bottom};
    if (memcmp(&fit->area, &area, sizeof area) != 0 || area.w <= 0 || area.h <= 0) return 0;
    if (tiger && fit->dock.h != bottom) {
        fprintf(stderr, "tray-icons: Tiger Dock height=%d expected-rounded-71px=%d scale=%d\n",
            fit->dock.h, bottom, scale);
        return 0;
    }
    for (i = 0; i < DESKTOP_SHELL_MAX_WINDOWS; ++i) {
        if (fit->frames[i].w <= 0 || fit->frames[i].h <= 0) continue;
        ++open;
        if (!rect_inside(fit->frames[i], area)) return 0;
    }
    return open != 0;
}

static int frozen_fit(const fit_snapshot_t *a, const fit_snapshot_t *b)
{
    return memcmp(&a->desktop, &b->desktop, sizeof a->desktop) == 0 &&
        memcmp(&a->area, &b->area, sizeof a->area) == 0 &&
        memcmp(a->frames, b->frames, sizeof a->frames) == 0;
}

static int dock_fit(const fit_snapshot_t *hidden)
{
    fit_snapshot_t half, shown, left, wrong;
    int i;
    if (hidden->dock_progress != 0) return globe_failure("Dock did not start hidden");
    rmgui_showcase_pointer_move(hidden->dock.x + hidden->dock.w / 2,
        hidden->desktop.y + hidden->desktop.h - 1);
    if (rmgui_showcase_frame() != 0) return -1;
    (void)rmgui_showcase_advance(90);
    if (rmgui_showcase_frame() != 0 || fit_capture(&half) != 0 ||
        half.dock_progress == 0 || half.dock_progress >= 65536 || !frozen_fit(hidden, &half))
        return globe_failure("half-revealed Dock resized window work area or frames");
    (void)rmgui_showcase_advance(90);
    if (rmgui_showcase_frame() != 0 || fit_capture(&shown) != 0 ||
        shown.dock_progress != 65536 || !rect_inside(shown.dock, shown.desktop) ||
        !frozen_fit(hidden, &shown)) return globe_failure("shown Dock resized window work area or frames");
    rmgui_showcase_pointer_leave();
    if (rmgui_showcase_frame() != 0) return -1;
    (void)rmgui_showcase_advance(450);
    if (rmgui_showcase_frame() != 0 || fit_capture(&left) != 0 ||
        left.dock_progress != 0 || !frozen_fit(hidden, &left))
        return globe_failure("hidden Dock resized window work area or frames");
    wrong = shown;
    for (i = 0; i < DESKTOP_SHELL_MAX_WINDOWS && wrong.frames[i].w == 0; ++i) {}
    if (i == DESKTOP_SHELL_MAX_WINDOWS) return -1;
    ++wrong.frames[i].w;
    if (frozen_fit(hidden, &wrong)) return globe_failure("negative reveal-time window resize accepted");
    printf("NEGATIVE signature=dock-reveal-resizes-window scale=%d verdict=FAIL "
        "real-progress=0,partial,65536,0 reservation=71px frames=unchanged\n", g.scale_percent);
    return 0;
}

static int period_fit_case(const char *skin, int size, fit_snapshot_t *baseline)
{
    fit_snapshot_t current, wrong;
    int tiger = strcmp(skin, "lion") == 0, i;
    if (fit_capture(&current) != 0 || !fit_valid(&current, tiger, g.scale_percent))
        return globe_failure("period shell work-area reservation or window containment");
    if (size == 48) *baseline = current;
    else if (!frozen_fit(baseline, &current))
        return globe_failure("mesh-size specimen resized period shell work area or windows");
    wrong = current;
    wrong.area.h += ((tiger ? 69 : 24) * g.scale_percent + 50) / 100;
    if (fit_valid(&wrong, tiger, g.scale_percent))
        return globe_failure("negative unreserved shell band accepted");
    wrong = current;
    for (i = 0; i < DESKTOP_SHELL_MAX_WINDOWS && wrong.frames[i].w == 0; ++i) {}
    if (i == DESKTOP_SHELL_MAX_WINDOWS) return -1;
    wrong.frames[i].y = current.area.y + current.area.h - wrong.frames[i].h + 1;
    if (fit_valid(&wrong, tiger, g.scale_percent))
        return globe_failure("negative frame crossing reserved shell band accepted");
    printf("NEGATIVE signature=unreserved-%s-band skin=%s scale=%d mesh=%d verdict=FAIL\n",
        tiger ? "71px-dock" : "24px-taskbar", skin, g.scale_percent, size);
    printf("NEGATIVE signature=frame-outside-work-area skin=%s scale=%d mesh=%d verdict=FAIL\n",
        skin, g.scale_percent, size);
    return tiger ? dock_fit(&current) : 0;
}

static int click_hotspot(const char *name)
{
    char prefix[96];
    int i;
    (void)snprintf(prefix, sizeof prefix, "hotspot=%s ", name);
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        rmgui_rect_t rect;
        int x, y;
        if (strncmp(line, prefix, strlen(prefix)) != 0 || !read_rect(line, "rect=", &rect)) continue;
        x = rect.x + rect.w / 2; y = rect.y + rect.h / 2;
        rmgui_showcase_pointer_move(x, y);
        if (rmgui_showcase_frame() != 0) return -1;
        rmgui_showcase_pointer_button(x, y, 1);
        rmgui_showcase_pointer_button(x, y, 0);
        rmgui_showcase_pointer_leave();
        return rmgui_showcase_frame();
    }
    return -1;
}

static int page_named(const char *name)
{
    for (int page = 0; page < rmgui_showcase_page_count(); ++page)
        if (strcmp(rmgui_showcase_page_label(page), name) == 0)
            return page;
    return -1;
}

static int shell_hit_rect(int wanted, rmgui_rect_t *rect, int global)
{
    int i;
    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        int id, window;
        if (sscanf(line, "shell_hit=%d window_id=%d", &id, &window) == 2 && id == wanted)
            return (!global || window == -1) && read_rect(line, "rect=", rect);
    }
    return 0;
}

static int vista_menu_rect(rmgui_rect_t *rect, int open)
{
    int i;
    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        int actual;
        if (sscanf(line, "shell=vista menu_open=%d", &actual) == 1)
            return actual == open && read_rect(line, "menu=", rect);
    }
    return 0;
}

static int vista_popup_valid(int tray, int control)
{
    rmgui_rect_t menu, anchor, hit, bar, desktop;
    int i;
    if (!vista_menu_rect(&menu, 1) || !shell_hit_rect(tray, &anchor, 1) ||
        !shell_hit_rect(control, &hit, 1) || !rect_inside(hit, menu) ||
        !read_rect(rmgui_showcase_desktop_line(0), "taskbar=", &bar) ||
        !read_rect(rmgui_showcase_desktop_line(0), "desktop=", &desktop) ||
        !rect_inside(menu, desktop) || menu.y + menu.h != bar.y - (6 * g.scale_percent + 50) / 100 ||
        anchor.x + anchor.w / 2 < menu.x || anchor.x + anchor.w / 2 >= menu.x + menu.w ||
        menu.w > (260 * g.scale_percent + 50) / 100 ||
        menu.h > (224 * g.scale_percent + 50) / 100)
        return globe_failure("Vista popup is not compact, shell-owned and anchored to its tray hit");
    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        int id;
        rmgui_rect_t client;
        if (sscanf(line, "shell_window=%d", &id) == 1 && (id == 1 || id == 4) &&
            read_rect(line, "client=", &client) && client.w > 0 && !rect_inside(client, menu))
            return globe_failure("Vista tray popup retains a regular window client");
    }
    if (source_repaint() != 0 || period_oracle("experience") != 0) return -1;
    return 0;
}

static int vista_popup_replay(void)
{
    rmgui_draw_stream_t stream = {0};
    rmgui_target_t target;
    size_t bytes = (size_t)g.fb.width * (size_t)g.fb.height * 4;
    size_t scratch_bytes = 64u * 1024u * 1024u;
    void *scratch = malloc(scratch_bytes);
    uint8_t *reference = malloc(bytes);
    int failed = 1;
    stream.command_capacity = 32768;
    stream.payload_capacity = 16u * 1024u * 1024u;
    stream.resource_capacity = 8192;
    stream.commands = malloc(stream.command_capacity * sizeof *stream.commands);
    stream.payload = malloc(stream.payload_capacity);
    stream.resources = calloc(stream.resource_capacity, sizeof *stream.resources);
    if (scratch == NULL || reference == NULL || stream.commands == NULL ||
        stream.payload == NULL || stream.resources == NULL) goto done;
    rmgui_showcase_mesh_presenter(0);
    if (rmgui_showcase_repaint() != 0) goto done;
    memcpy(reference, g.fb.pixels, bytes);
    target = rmgui_target_record(&stream, g.fb.width, g.fb.height);
    if (rmgui_showcase_target_prepare(&target) != 0) goto done;
    memset(g.fb.pixels, 0xa5, bytes);
    if (rmgui_showcase_target_frame(&target, scratch, scratch_bytes) != 0) goto done;
    if (memcmp(reference, g.fb.pixels, bytes) != 0) {
        size_t at = 0;
        while (at < bytes && reference[at] == g.fb.pixels[at]) ++at;
        fprintf(stderr, "tray-icons: popup replay first=%zu,%zu channel=%zu direct=%u replay=%u\n",
            at / 4 % (size_t)g.fb.width, at / 4 / (size_t)g.fb.width, at % 4,
            (unsigned)reference[at], (unsigned)g.fb.pixels[at]);
        goto done;
    }
    failed = 0;
done:
    if (failed)
        fprintf(stderr, "tray-icons: popup record status=%d operation=%s commands=%zu\n",
            (int)stream.status, stream.operation ? stream.operation : "-", stream.command_count);
    rmgui_target_discard(&stream);
    free(stream.commands); free(stream.payload); free(stream.resources);
    free(reference); free(scratch);
    rmgui_showcase_mesh_presenter(1);
    if (source_repaint() != 0) failed = 1;
    return failed ? globe_failure("Vista popup CPU record/replay differs from direct paint") : 0;
}

static int vista_popups(void)
{
    int scale, failed = 0;
    for (scale = 100; scale <= 200; scale += 50) {
        rmgui_rect_t menu, desktop, unused;
        int before;
        if (rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale) != 0 ||
            rmgui_showcase_select_page(page_named("Desktop Environment")) != 0 ||
            rmgui_showcase_select_skin("experience") != 0 ||
            rmgui_showcase_frame() != 0) {
            ++failed; rmgui_showcase_shutdown(); continue;
        }
        rmgui_showcase_mesh_presenter(1);
        before = taskbar_notification_count();
        if (click_hotspot("shell-hit-31") != 0 || vista_popup_valid(31, 305) != 0 ||
            vista_popup_replay() != 0 ||
            click_hotspot("shell-hit-305") != 0 || taskbar_notification_count() != before - 1 ||
            click_hotspot("shell-hit-30") != 0 || vista_popup_valid(30, 303) != 0 ||
            vista_popup_replay() != 0 || shell_hit_rect(305, &unused, 1) ||
            click_hotspot("shell-hit-300") != 0 ||
            !vista_menu_rect(&menu, 1)) {
            ++failed; rmgui_showcase_shutdown(); continue;
        }
        rmgui_showcase_key(RMGUI_SHOWCASE_KEY_ESCAPE, 0);
        if (rmgui_showcase_frame() != 0 || !vista_menu_rect(&menu, 0) ||
            shell_hit_rect(303, &unused, 1) || click_hotspot("shell-hit-31") != 0 ||
            vista_popup_valid(31, 305) != 0 ||
            !read_rect(rmgui_showcase_desktop_line(0), "desktop=", &desktop)) {
            ++failed; rmgui_showcase_shutdown(); continue;
        }
        rmgui_showcase_pointer_button(desktop.x + desktop.w - 2, desktop.y + 2, 1);
        rmgui_showcase_pointer_button(desktop.x + desktop.w - 2, desktop.y + 2, 0);
        if (rmgui_showcase_frame() != 0 || !vista_menu_rect(&menu, 0) ||
            click_hotspot("shell-hit-30") != 0 || vista_popup_valid(30, 303) != 0 ||
            click_hotspot("shell-hit-30") != 0 || !vista_menu_rect(&menu, 0) ||
            click_hotspot("shell-hit-1") != 0 || click_hotspot("shell-hit-102") != 0 ||
            vista_popup_valid(31, 305) != 0 || click_hotspot("shell-hit-1") != 0 ||
            click_hotspot("shell-hit-30") != 0 || vista_popup_valid(30, 303) != 0) {
            ++failed; rmgui_showcase_shutdown(); continue;
        }
        printf("VISTA-POPUP scale=%d anchors=volume,bell close=outside,escape,toggle "
            "replace=tray,start-menu source-exact-meshes=5 record-replay=byte-equal\n", scale);
        rmgui_showcase_shutdown();
    }
    if (failed) fprintf(stderr, "tray-icons: %d Vista popup cases failed\n", failed);
    return failed;
}

static int notification_state(const char *state)
{
    int i;
    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        if (strncmp(line, "window=bell ", 12) == 0) return strstr(line, state) != NULL;
    }
    return 0;
}

static int fallback_valid(int items)
{
    const char *line = rmgui_showcase_desktop_line(0);
    rmgui_rect_t desktop, bar;
    return !desktop_period_active() && items == 5 && strstr(line, "shell=legacy-fallback") &&
        read_rect(line, "desktop=", &desktop) && desktop.w > 0 && desktop.h > 0 &&
        read_rect(line, "taskbar=", &bar) && bar.w > 0 && bar.h > 0;
}

static int forced_fallback_cases(void)
{
    static const char *const skins[] = {"lion", "experience"};
    int skin, scale, size, failed = 0;
    for (skin = 0; skin < 2; ++skin)
        for (scale = 100; scale <= 200; scale += 50)
            for (size = 48; size <= 64; size += 8) {
                int previous_failures = failed;
                force_shell_refusal = 1;
                forced_refusals = 0;
                if (rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale) != 0 ||
                    rmgui_showcase_select_page(23) != 0 ||
                    rmgui_showcase_select_skin(skins[skin]) != 0 ||
                    rmgui_showcase_select_scheme("default") != 0 ||
                    rmgui_showcase_frame() != 0 || click_size(size) != 0) {
                    ++failed;
                } else {
                    rmgui_showcase_mesh_presenter(1);
                    if (source_repaint() != 0 || forced_refusals == 0 ||
                        !fallback_valid(rmgui_showcase_mesh_item_count()) || oracle(size, scale) != 0 ||
                        fallback_valid(0) || click_hotspot("taskbar-bell") != 0 ||
                        click_hotspot("desk-close-bell") != 0 ||
                        !notification_state("state=closed") || click_hotspot("taskbar-bell") != 0 ||
                        !notification_state("state=open")) {
                        ++failed;
                    } else {
                        printf("NEGATIVE signature=blank-desktop-after-forced-shell-refusal skin=%s "
                            "scale=%d mesh=%d verdict=FAIL real=legacy-fallback native-meshes=5 bell-action=restores\n",
                            skins[skin], scale, size);
                    }
                }
                if (failed != previous_failures)
                    fprintf(stderr, "tray-icons: forced-refusal case skin=%s scale=%d mesh=%d failures=%d\n",
                        skins[skin], scale, size, failed);
                rmgui_showcase_shutdown();
                force_shell_refusal = 0;
            }
    return failed;
}

static int notch_geometry(const rmgui_fb_t *fb, rmgui_rect_t bar, rmgui_rect_t orb, int percent)
{
    int cx = 2 * orb.x + orb.w, cy = 2 * orb.y + orb.h;
    int inner = orb.w - 2, outer = orb.w + (3 * percent + 99) / 100 + 3;
    int partial = 0, empty = 0, glass = 0;
    for (int y = orb.y - 2 * percent / 100; y < bar.y; ++y)
        for (int x = bar.x; x < orb.x + orb.w + 4 * percent / 100; ++x)
            if (pixel(fb, x, y)[3] != 0) return -1;
    for (int y = bar.y; y < bar.y + bar.h; ++y)
        for (int x = bar.x; x < bar.x + 100 * percent / 100; ++x) {
            int dx = 2 * x + 1 - cx, dy = 2 * y + 1 - cy;
            int distance = dx * dx + dy * dy;
            unsigned alpha = pixel(fb, x, y)[3];
            int mirror = cx - 1 - x;
            if (mirror >= bar.x && mirror < bar.x + bar.w &&
                alpha != pixel(fb, mirror, y)[3]) return -1;
            if (distance < inner * inner) {
                if (alpha != 0) return -1;
                ++empty;
            }
            if (distance > outer * outer) {
                if (alpha < 176) return -1;
                ++glass;
            }
            partial += alpha > 0 && alpha < 176;
        }
    return partial && empty && glass ? 0 : -1;
}

static int vista_notch(void)
{
    static const int scales[] = {100, 150, 200, 300, 400};
    int failed = 0;
    for (size_t index = 0; index < NAMES_COUNT(scales); ++index) {
        int scale = scales[index];
        desktop_shell_frame_t frame = {0};
        desktop_shell_layout_t layout;
        rmgui_fb_t surface = {0};
        rmgui_target_t target;
        rmgui_rect_t orb, expected;
        if (rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale) != 0 ||
            rmgui_showcase_select_page(23) != 0 ||
            rmgui_showcase_select_skin("experience") != 0 || rmgui_showcase_frame() != 0)
            return globe_failure("Vista notch setup");
        frame.desktop = (rmgui_rect_t){0, 0, 360 * scale / 100, 220 * scale / 100};
        frame.scale_percent = scale;
        frame.art = desktop_art_current();
        frame.skin = skins_art_context(g.skin);
        if (desktop_vista_arrange(&frame, &layout) != 0 ||
            rmgui_fb_alloc(&surface, frame.desktop.w, frame.desktop.h) != 0) return -1;
        orb = layout.hits[0].rect;
        int diameter = (10 * layout.taskbar.h + 4) / 9;
        expected = (rmgui_rect_t){4 * scale / 100, frame.desktop.h - diameter, diameter, diameter};
        rmgui_fb_clear(&surface, (rmgui_color_t){0, 0, 0, 0});
        target = rmgui_target_cpu(&surface);
        desktop_vista_paint_taskbar_glass(&target, 0, &frame, &layout, frame.desktop);
        if (layout.hits[0].id != 1 || memcmp(&orb, &expected, sizeof orb) != 0 ||
            notch_geometry(&surface, layout.taskbar, orb, scale) != 0) {
            fprintf(stderr, "tray-icons: Vista concave transparent AA notch scale=%d FAIL\n", scale);
            ++failed;
        }
        rmgui_draw_fill_rect(&surface, layout.taskbar, (rmgui_color_t){120, 124, 125, 255});
        if (notch_geometry(&surface, layout.taskbar, orb, scale) == 0)
            ++failed;
        else
            printf("NEGATIVE signature=straight-bar-grey-ring scale=%d verdict=FAIL\n", scale);
        printf("VISTA-NOTCH scale=%d radius=orb+1.5 gap=wallpaper-through edge=coverage-aa protrusion=%d/%d\n",
            scale, layout.taskbar.y - orb.y, orb.h);
        rmgui_fb_free(&surface);
        rmgui_showcase_shutdown();
    }
    return failed ? globe_failure("Vista notch reference geometry") : 0;
}

static int tiny_mesh_quality(void)
{
    static const int sizes[] = {16, 24, 32, 48};
    rmgui_fb_t outlined = {0}, plain = {0};
    int result = -1;
    if (rmgui_showcase_init(1180, 760, 100) != 0 ||
        rmgui_showcase_select_page(23) != 0 ||
        rmgui_showcase_select_skin("experience") != 0 || rmgui_showcase_frame() != 0)
        return globe_failure("tiny mesh setup");
    rmgui_showcase_mesh_presenter(1);
    if (source_repaint() != 0 || rmgui_showcase_mesh_item_count() != 5) goto done;
    for (int icon = 0; icon < 5; ++icon) {
        rmgui_showcase_mesh_item_t item;
        if (rmgui_showcase_mesh_item(icon, &item) != 0) goto done;
        for (size_t index = 0; index < NAMES_COUNT(sizes); ++index) {
            int side = sizes[index], fractional = 0;
            rmgui_rect_t rect = {0, 0, side, side};
            rmgui_mesh_style_t style = rmgui_mesh_style_default();
            size_t bytes = rmgui_mesh_large_scratch_size(item.instance->model, side, side, 2);
            void *scratch = malloc(bytes);
            if (!scratch || rmgui_fb_alloc(&outlined, side, side) != 0 ||
                rmgui_fb_alloc(&plain, side, side) != 0) {
                free(scratch);
                goto done;
            }
            rmgui_fb_clear(&outlined, (rmgui_color_t){0, 0, 0, 0});
            rmgui_fb_clear(&plain, (rmgui_color_t){0, 0, 0, 0});
            int a = rmgui_mesh_large_paint(&outlined, rect, rect, item.instance,
                &item.camera, &style, scratch, bytes);
            style.outline_width = 0;
            int b = rmgui_mesh_large_paint(&plain, rect, rect, item.instance,
                &item.camera, &style, scratch, bytes);
            free(scratch);
            if (a != RMGUI_MESH_OK || b != RMGUI_MESH_OK) goto done;
            int same = memcmp(outlined.pixels, plain.pixels, (size_t)side * (size_t)side * 4) == 0;
            for (int p = 0; p < side * side; ++p)
                fractional += outlined.pixels[4 * p + 3] > 0 && outlined.pixels[4 * p + 3] < 255;
            if (!fractional || same != (side <= 32)) goto done;
            printf("TINY-MESH icon=%d side=%d outline=%s fractional=%d\n",
                item.icon, side, same ? "subpixel-off" : "retained", fractional);
            rmgui_fb_free(&outlined);
            rmgui_fb_free(&plain);
        }
    }
    result = 0;
done:
    rmgui_fb_free(&outlined);
    rmgui_fb_free(&plain);
    rmgui_showcase_shutdown();
    return result ? globe_failure("tiny meshes must retain AA without added outline dots; 48px outlines retained") : 0;
}

static int corner_badge(void)
{
    static const int sizes[] = {16, 24, 32, 48};
    for (int scale = 100; scale <= 200; scale += 100) {
        rmgui_style_resolved_t window;
        rmgui_desktop_style_resolved_t desktop;
        if (rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale) != 0 ||
            rmgui_showcase_select_page(23) != 0 ||
            rmgui_showcase_select_skin("experience") != 0 || rmgui_showcase_frame() != 0 ||
            resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &window) != 0 ||
            rmgui_style_resolve_desktop(&g.style, scale, &desktop) != 0)
            return globe_failure("corner badge setup");
        rmgui_showcase_mesh_presenter(1);
        rmgui_target_t target = rmgui_target_cpu(&g.fb);
        rmgui_rect_t clip = {0, 0, g.fb.width, g.fb.height};
        for (size_t index = 0; index < NAMES_COUNT(sizes); ++index) {
            int side = sizes[index] * scale / 100, ink = 0, white = 0;
            rmgui_rect_t icon = {32, 32, side, side};
            rmgui_fb_clear(&g.fb, (rmgui_color_t){0, 0, 0, 0});
            taskbar_mesh_frame_begin();
            taskbar_icon_paint(&target, 0, 2, icon, clip, 0, 0, 0, &window, &desktop);
            for (int y = 0; y < g.fb.height; ++y)
                for (int x = 0; x < g.fb.width; ++x) {
                    const uint8_t *p = pixel(&g.fb, x, y);
                    if (!p[3]) continue;
                    if (!rect_contains(icon, x, y) || x < icon.x + side * 2 / 5 ||
                        y >= icon.y + (side * 2 + 4) / 5) return globe_failure("badge escaped corner or damage bounds");
                    ++ink;
                    white += p[0] > 210 && p[1] > 150 && p[2] > 150;
                }
            if (!ink || ink * 10 > side * side * 3 ||
                (sizes[index] <= 32 ? white != 0 : white == 0))
                return globe_failure("badge dominates bell or illegible numeral was retained");
            printf("CORNER-BADGE scale=%d side=%d coverage=%d/%d numeral=%s\n",
                scale, side, ink, side * side, white ? "legible" : "omitted");
        }
        rmgui_showcase_shutdown();
    }
    return 0;
}

int main(int argc, char **argv)
{
    static const char *const skins[] = {
        "none", "bevel-classic", "flat-hairline", "pixel-retro", "remix", "experience", "lion"
    };
    static const char *const schemes[] = {"default", "catppuccin-latte"};
    int skin, scheme, size, scale, scale_index, extent, cases = 0, legacy_cases = 0, period_cases = 0, failures = 0;
    static const rmgui_size_t extents[] = {{1180, 760}, {720, 520}, {900, 600}, {1920, 1080}};
    static const int scales[] = {100, 150, 200, 300, 400};
    static fit_snapshot_t baseline[2][4][5][2];
    if (argc == 2 && strcmp(argv[1], "--popups") == 0) return vista_popups() != 0;
    if (argc == 2 && strcmp(argv[1], "--notch") == 0) return vista_notch() != 0;
    if (argc == 2 && strcmp(argv[1], "--tiny") == 0) return tiny_mesh_quality() != 0 || corner_badge() != 0;
    if (argc != 1) return 2;
    if (globe_state() != 0) {
        fprintf(stderr, "tray-icons: FAIL globe mesh, Hover loop, pressed state or rest sprite cache\n");
        return 1;
    }
    failures += tiny_mesh_quality() != 0;
    failures += corner_badge() != 0;
    failures += forced_fallback_cases();
    failures += vista_notch();
    failures += vista_popups();
    for (extent = 0; extent < (int)NAMES_COUNT(extents); ++extent)
      for (skin = 0; skin < (int)NAMES_COUNT(skins); ++skin)
        for (scheme = 0; scheme < 2; ++scheme)
            for (size = 48; size <= 64; size += 8)
                for (scale_index = 0; scale_index < (int)NAMES_COUNT(scales); ++scale_index) {
                    scale = scales[scale_index];
                    if (skin < 5 && (extent != 1 || scale == 150)) continue;
                    if (skin >= 5 && extent >= 2 && scale > 200) continue;
                    if (rmgui_showcase_init(extents[extent].w * scale / 100,
                            extents[extent].h * scale / 100, scale) != 0 ||
                        rmgui_showcase_select_page(23) != 0 ||
                        rmgui_showcase_select_skin(skins[skin]) != 0 ||
                        rmgui_showcase_select_scheme(schemes[scheme]) != 0 ||
                        rmgui_showcase_frame() != 0 || click_size(size) != 0) {
                        fprintf(stderr, "tray-icons: setup failed skin=%s scheme=%s size=%d scale=%d extent=%dx%d: %s\n",
                                skins[skin], schemes[scheme], size, scale,
                                extents[extent].w, extents[extent].h, rmgui_showcase_desktop_line(0));
                        ++failures;
                        rmgui_showcase_shutdown();
                        continue;
                    }
                    rmgui_showcase_mesh_presenter(1);
                    if (source_repaint() != 0 ||
                        (skin < 5 ? oracle(size, scale) : period_oracle(skins[skin])) != 0 ||
                        (skin >= 5 && period_fit_case(skins[skin], size,
                            &baseline[skin - 5][extent][scale_index][scheme]) != 0) ||
                        idle_frames(skin < 5 ? 5 : -1) != 0 ||
                        (skin >= 5 && source_repaint() != 0) ||
                        (skin >= 5 && period_oracle(skins[skin]) != 0)) {
                        fprintf(stderr, "tray-icons: FAIL skin=%s scheme=%s size=%d scale=%d extent=%dx%d\n",
                                skins[skin], schemes[scheme], size, scale, extents[extent].w, extents[extent].h);
                        ++failures;
                        rmgui_showcase_shutdown();
                        continue;
                    }
                    rmgui_showcase_shutdown();
                    ++cases;
                    if (skin < 5) ++legacy_cases;
                    else ++period_cases;
                    printf("MATRIX skin=%s logical=%dx%d scale=%d mesh=%d verdict=PASS "
                        "period=%s frames-contained=%s\n", skins[skin], extents[extent].w,
                        extents[extent].h, scale, size, skin >= 5 ? "yes" : "no",
                        skin >= 5 ? "yes" : "not-measured");
                }
    if (failures) {
        fprintf(stderr, "tray-icons: %d failed cases; %d passed legacy and %d passed independent period cases\n",
            failures, legacy_cases, period_cases);
        return 1;
    }
    printf("tray-icons: PASS globe Hover/cache/pressed/desktop state, %d cases (%d legacy and %d period); legacy five meshes/badge/unplated oracle retained; period named bands, source-exact clean shell/client underlays and negative plate rejection\n",
           cases, legacy_cases, period_cases);
    return 0;
}
