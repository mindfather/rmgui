#include "../showcase/rmgui_showcase_internal.h"
#include "../showcase/rmgui_showcase_chrome.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define QUERY_CAP 1024
static struct query { unsigned target, part, states; rmgui_rect_t rect; int painted; } queries[QUERY_CAP];
static size_t query_count;
static int recording, failures;
static const char *scene_skin = "none";
static int scene_settings;
int __real_rmgui_skin_paint(rmgui_fb_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
int __wrap_rmgui_skin_paint(rmgui_fb_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
int __real_rmgui_skin_paint_to(rmgui_target_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
int __wrap_rmgui_skin_paint_to(rmgui_target_t *, const rmgui_style_resolved_t *,
    rmgui_skin_target_t, rmgui_skin_part_t, rmgui_style_states_t,
    rmgui_rect_t, rmgui_rect_t, int, int);
static void require(int ok, const char *what)
{
    if (!ok) { fprintf(stderr, "skin-arrange: FAIL %s settings=%d: %s\n", scene_skin, scene_settings, what); ++failures; }
}
int __wrap_rmgui_skin_paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part, rmgui_style_states_t states,
    rmgui_rect_t rect, rmgui_rect_t clip, int ox, int oy)
{
    int result = __real_rmgui_skin_paint(fb, rs, target, part, states, rect, clip, ox, oy);
    if (recording && (target == RMGUI_SKIN_TARGET_WINDOW || target == RMGUI_SKIN_TARGET_SCROLLBAR)) {
        require(query_count < QUERY_CAP, "paint query capacity");
        if (query_count < QUERY_CAP)
            queries[query_count++] = (struct query){target, part, states, rect, result};
    }
    return result;
}
int __wrap_rmgui_skin_paint_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part, rmgui_style_states_t states,
    rmgui_rect_t rect, rmgui_rect_t clip, int ox, int oy)
{
    if (fb != NULL && fb->kind == RMGUI_TARGET_CPU)
        return __wrap_rmgui_skin_paint(fb->destination.cpu, rs, target, part,
                                      states, rect, clip, ox, oy);
    return __real_rmgui_skin_paint_to(fb, rs, target, part, states, rect, clip, ox, oy);
}
static int same_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
static const struct query *query(unsigned part, rmgui_rect_t rect)
{
    size_t i;
    for (i = 0; i < query_count; ++i)
        if (queries[i].target == RMGUI_SKIN_TARGET_WINDOW && queries[i].part == part &&
            same_rect(queries[i].rect, rect)) return &queries[i];
    return NULL;
}
static uint32_t hash_rect(const rmgui_fb_t *fb, rmgui_rect_t rect)
{
    uint32_t hash = 2166136261u;
    int x, y, channel;
    rect = rmgui_rect_intersect(rect, (rmgui_rect_t){0, 0, fb->width, fb->height});
    for (y = rect.y; y < rect.y + rect.h; ++y)
        for (x = rect.x; x < rect.x + rect.w; ++x)
            for (channel = 0; channel < 4; ++channel)
                hash = (hash ^ fb->pixels[((size_t)y * (size_t)fb->width + (size_t)x) * 4u + (size_t)channel]) * 16777619u;
    return hash;
}
static int hotspot(const char *name, int *x, int *y)
{
    int i;
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        const char *center = strstr(line, "center=");
        char found[128];
        if (sscanf(line, "hotspot=%127s", found) == 1 && strcmp(found, name) == 0 &&
            center != NULL && sscanf(center + 7, "%d,%d", x, y) == 2) return 0;
    }
    return -1;
}
static int click(const char *name)
{
    int x, y;
    if (hotspot(name, &x, &y) != 0) return -1;
    rmgui_showcase_pointer_move(x, y);
    if (rmgui_showcase_frame() != 0) return -1;
    rmgui_showcase_pointer_button(x, y, 1);
    rmgui_showcase_pointer_button(x, y, 0);
    return rmgui_showcase_frame();
}
static int scene(const char *skin, int page, int settings)
{
    scene_skin = skin;
    scene_settings = settings;
    if (rmgui_showcase_init(1180, 760, 100) != 0 ||
        rmgui_showcase_select_page(6) != 0 ||
        rmgui_showcase_select_skin(skin) != 0 ||
        rmgui_showcase_frame() != 0) return -1;
    if (settings_is_open() && click("settings") != 0) return -1;
    if (click("desk-legacy") != 0 || rmgui_showcase_select_page(page) != 0) return -1;
    if (settings && click("settings") != 0) return -1;
    rmgui_showcase_pointer_leave();
    (void)rmgui_showcase_advance(2000);
    return rmgui_showcase_frame();
}
static void repaint(void)
{
    query_count = 0;
    recording = 1;
    require(rmgui_showcase_repaint() == 0, "whole repaint");
    recording = 0;
}
static int hotspot_rect(const char *name, const char *label, rmgui_rect_t *out)
{
    int i;
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        const char *rect = strstr(line, "rect=");
        const char *caption = strstr(line, "label=\"");
        char found[128], text[128];
        if (sscanf(line, "hotspot=%127s", found) != 1 || strcmp(found, name) != 0 ||
            rect == NULL || (label != NULL &&
                (caption == NULL || sscanf(caption + 7, "%127[^\"]", text) != 1 ||
                 strcmp(text, label) != 0))) continue;
        return sscanf(rect + 5, "%d,%d,%d,%d", &out->x, &out->y, &out->w, &out->h) == 4 ? 0 : -1;
    }
    return -1;
}

static int caption_px(int logical, int scale)
{
    return (logical * scale + 50) / 100;
}

static int vista_signature(const rmgui_window_frame_window_t *w, int scale)
{
    const rmgui_rect_t buttons[] = {w->close_button, w->maximize_button, w->minimize_button};
    const rmgui_rect_t faces[] = {w->close_face, w->maximize_face, w->minimize_face};
    const unsigned flags[] = {RMGUI_WINDOW_FRAME_CLOSE, RMGUI_WINDOW_FRAME_MAXIMIZABLE,
                              RMGUI_WINDOW_FRAME_MINIMIZE};
    int i, total = 0, right = w->frame.x + w->frame.w - caption_px(6, scale);
    int height = caption_px(18, scale);
    for (i = 0; i < 3; ++i) {
        int width = caption_px(i == 0 ? 42 : 24, scale);
        if (!(w->flags & flags[i])) {
            if (buttons[i].w || buttons[i].h || faces[i].w || faces[i].h) return 0;
            continue;
        }
        right -= width;
        if (!same_rect(buttons[i], (rmgui_rect_t){right, w->frame.y, width, height}) ||
            !same_rect(buttons[i], faces[i]) || !rect_inside(buttons[i], w->frame)) return 0;
        total += width;
    }
    if (total && !same_rect(w->control_group,
        (rmgui_rect_t){right, w->frame.y, total, height})) return 0;
    if (!total && (w->control_group.w || w->control_group.h)) return 0;
    return w->title_label.x >= w->frame.x &&
        w->title_label.x + w->title_label.w <= right - (total ? caption_px(6, scale) : 0) &&
        w->min_frame_w >= total + caption_px(12, scale) + (total ? caption_px(6, scale) : 0);
}

static int vista_hit_signature(const rmgui_window_frame_window_t *w, int scale)
{
    const unsigned bits[] = {RMGUI_WINDOW_FRAME_CLOSE, RMGUI_WINDOW_FRAME_MAXIMIZABLE,
                             RMGUI_WINDOW_FRAME_MINIMIZE};
    const unsigned ids[] = {RMGUI_WINDOW_FRAME_CONTROL_CLOSE,
        w->maximized ? RMGUI_WINDOW_FRAME_CONTROL_RESTORE : RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE,
        RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE};
    int i, corner, right = w->frame.x + w->frame.w - caption_px(6, scale);
    for (i = 0; i < 3; ++i) {
        int width = caption_px(i == 0 ? 42 : 24, scale);
        if (!(w->flags & bits[i])) continue;
        right -= width;
        for (corner = 0; corner < 4; ++corner) {
            rmgui_window_frame_t input = {0};
            rmgui_input_t move = {0};
            move.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
            move.u.pointer.x = right + (corner & 1 ? width - 1 : 0);
            move.u.pointer.y = w->frame.y + (corner & 2 ? caption_px(18, scale) - 1 : 0);
            (void)rmgui_window_frame_input(&input, w, &move);
            if (input.hover != ids[i]) return 0;
            move.u.pointer.y = w->frame.y + caption_px(18, scale);
            (void)rmgui_window_frame_input(&input, w, &move);
            if (input.hover != RMGUI_WINDOW_FRAME_CONTROL_NONE) return 0;
        }
    }
    return 1;
}

static int expected_frame(rmgui_rect_t outer, const char *title, int skin,
                          rmgui_window_frame_window_t *out)
{
    rmgui_style_resolved_t rs;
    if (rmgui_style_resolve(&g.style, RMGUI_STYLE_CLASS_WINDOW, 0, SHEET_FONT_PX,
                             g.scale_percent, &rs) != 0) return -1;
    showcase_chrome_spec_t spec = {
        skin == 1 ? SHOWCASE_CHROME_VISTA : skin == 2 ? SHOWCASE_CHROME_TIGER : SHOWCASE_CHROME_LEGACY,
        g.scale_percent, 0, 0, 0
    };
    int result = showcase_chrome_arrange(&rs, &spec, outer,
        rmgui_font_measure(&g.font, title, strlen(title), rs.font_px),
        FRAME_FLAGS_STANDARD, 0, out, NULL);
    if (result == 0 && skin == 1) {
        require(vista_signature(out, g.scale_percent), "independent Vista 42x18/24x18 attached caption specification");
        require(vista_hit_signature(out, g.scale_percent), "Vista painted corners and input share rectangular bounds");
    }
    return result;
}

static rmgui_rect_t expected_probe(const rmgui_window_frame_window_t *window,
                                  rmgui_window_frame_part_t part, rmgui_rect_t grip)
{
    int i;
    if (rmgui_window_frame_part_at(window, grip.x + grip.w / 2, grip.y + grip.h / 2) == part)
        return grip;
    for (i = 0; i < 4; ++i) {
        int x = grip.x + (i & 1 ? grip.w - 1 : 0);
        int y = grip.y + (i & 2 ? grip.h - 1 : 0);
        if (rmgui_window_frame_part_at(window, x, y) == part)
            return (rmgui_rect_t){x, y, 1, 1};
    }
    return grip;
}
static struct { rmgui_rect_t rect; int axis; } expected_thumbs[2 * SHOWCASE_SCROLL_CAPACITY + 3];
static size_t expected_thumb_count;

static void remember_thumb(rmgui_rect_t rect, int axis)
{
    if (rect.w <= 0 || rect.h <= 0) return;
    require(expected_thumb_count < sizeof expected_thumbs / sizeof expected_thumbs[0], "thumb oracle capacity");
    if (expected_thumb_count < sizeof expected_thumbs / sizeof expected_thumbs[0]) {
        expected_thumbs[expected_thumb_count].rect = rect;
        expected_thumbs[expected_thumb_count++].axis = axis;
    }
}

static void bar_geometry(const rmgui_scroll_bar_t *actual, const rmgui_scroll_bar_t *expected)
{
    require(same_rect(actual->track, expected->track), "track equals independent END/JUMP layout");
    require(same_rect(actual->thumb, expected->thumb), "thumb equals independent END/JUMP layout");
    require(same_rect(actual->decrement, expected->decrement) &&
        same_rect(actual->increment, expected->increment), "arrows equal independent END/JUMP layout");
}

static int scroll_painted(unsigned part, rmgui_rect_t rect)
{
    size_t i;
    for (i = 0; i < query_count; ++i)
        if (queries[i].target == RMGUI_SKIN_TARGET_SCROLLBAR && queries[i].part == part &&
            same_rect(queries[i].rect, rect)) return 1;
    return 0;
}

static void owned_scroll_geometry(const char *name, int installed)
{
    rmgui_style_snapshot_t style = installed ? g.style : *rmgui_style_builtin();
    rmgui_scroll_t expected = {0};
    rmgui_rect_t outer;
    int i, offset = 0, maximum = 0;
    if (hotspot_rect(name, NULL, &outer) != 0) return;
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line(i);
        const char *off = strstr(line, "offset=");
        const char *max = strstr(line, "max=");
        char found[128];
        int x;
        if (sscanf(line, "hotspot=%127s", found) != 1 || strcmp(found, name) != 0 ||
            off == NULL || max == NULL) continue;
        if (installed) {
            require(sscanf(off + 7, "%d,%d", &x, &offset) == 2 &&
                sscanf(max + 4, "%d,%d", &x, &maximum) == 2, "owned scroll source extents");
        } else {
            require(sscanf(off + 7, "%d", &offset) == 1 &&
                sscanf(max + 4, "%d", &maximum) == 1, "document scroll source extents");
        }
        break;
    }
    require(i < rmgui_showcase_hotspot_count(), "owned scroll source receipt");
    style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_END;
    style.scrollbar.track_action = RMGUI_SCROLL_TRACK_JUMP;
    expected.axes = RMGUI_SCROLL_AXES_Y;
    expected.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    expected.scale_percent = g.scale_percent;
    expected.offset_y = offset;
    expected.style = &style;
    rmgui_scroll_layout(&expected, outer.w, outer.h + maximum, outer);
    remember_thumb(expected.vertical.thumb, RMGUI_SCROLL_AXES_Y);
    if (expected.vertical.track.h > 0) {
        require(scroll_painted(RMGUI_SKIN_PART_TRACK, expected.vertical.track),
            "owned painted track equals independent END/JUMP layout");
        require(scroll_painted(RMGUI_SKIN_PART_THUMB, expected.vertical.thumb),
            "owned painted thumb equals independent END/JUMP layout");
    }
}

static void scroll_geometry(void)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t i;
    if (strcmp(scene_skin, "lion") != 0) return;
    expected_thumb_count = 0;
    repaint();
    for (i = 0; i < snapshot->node_count; ++i) {
        rmgui_layout_node_t declared = node_declared(i);
        rmgui_scroll_t *actual;
        rmgui_scroll_t expected;
        rmgui_style_snapshot_t style;
        if (declared.scroll == 0) continue;
        actual = rmgui_layout_scroll_state(&g.kernel, declared.scroll);
        if (actual == NULL) continue;
        style = actual->style == &g.scroll_styles[1] ? g.style : *rmgui_style_builtin();
        style.scrollbar.arrow_layout = RMGUI_SCROLL_ARROWS_END;
        style.scrollbar.track_action = RMGUI_SCROLL_TRACK_JUMP;
        expected = *actual;
        expected.style = &style;
        rmgui_scroll_layout(&expected, actual->content_w, actual->content_h, snapshot->nodes[i].rect);
        bar_geometry(&actual->horizontal, &expected.horizontal);
        bar_geometry(&actual->vertical, &expected.vertical);
        remember_thumb(expected.horizontal.thumb, RMGUI_SCROLL_AXES_X);
        remember_thumb(expected.vertical.thumb, RMGUI_SCROLL_AXES_Y);
        if (expected.horizontal.track.w > 0 && expected.horizontal.thumb.w > 0) {
            require(scroll_painted(RMGUI_SKIN_PART_TRACK_HORIZONTAL, expected.horizontal.track),
                "horizontal material track paints the actual horizontal hit geometry");
            require(scroll_painted(RMGUI_SKIN_PART_THUMB_HORIZONTAL, expected.horizontal.thumb),
                "horizontal material thumb paints the actual horizontal hit geometry");
        }
    }
    owned_scroll_geometry("scroll-pane", 1);
    owned_scroll_geometry("doc-prose", 0);
    owned_scroll_geometry("doc-code", 0);
    for (i = 0; i < (size_t)rmgui_showcase_hotspot_count(); ++i) {
        const char *line = rmgui_showcase_hotspot_line((int)i);
        const char *box = strstr(line, "rect=");
        rmgui_rect_t actual;
        char name[128];
        int axis;
        size_t j;
        if (sscanf(line, "hotspot=%127s", name) != 1) continue;
        if (strcmp(name, "scroll-thumb-x") == 0) axis = RMGUI_SCROLL_AXES_X;
        else if (strcmp(name, "scroll-thumb-y") == 0 || strcmp(name, "doc-thumb") == 0) axis = RMGUI_SCROLL_AXES_Y;
        else continue;
        require(box != NULL && sscanf(box + 5, "%d,%d,%d,%d", &actual.x, &actual.y, &actual.w, &actual.h) == 4,
            "thumb hotspot rectangle");
        for (j = 0; j < expected_thumb_count; ++j)
            if (expected_thumbs[j].axis == axis && same_rect(actual, expected_thumbs[j].rect)) break;
        require(j < expected_thumb_count, "thumb hotspot equals independent END/JUMP layout");
    }
}


static void vista_cases(void)
{
    int scale, mask, variant;
    int square_rejections[3] = {0}, hitbox_rejections[3] = {0};
    rmgui_fb_t fb = {0};
    rmgui_rect_t clip = {0, 0, 800, 440};
    scene_skin = "experience";
    scene_settings = 0;
    if (rmgui_showcase_init(1180, 760, 100) != 0 ||
        rmgui_showcase_select_skin("experience") != 0 ||
        rmgui_fb_alloc(&fb, clip.w, clip.h) != 0) {
        require(0, "Vista caption matrix setup");
        rmgui_showcase_shutdown();
        return;
    }
    for (scale = 100; scale <= 200; scale += 50)
        for (mask = 0; mask < 8; ++mask)
            for (variant = 0; variant < 4; ++variant) {
                rmgui_style_resolved_t rs;
                rmgui_window_frame_window_t w, wrong;
                showcase_chrome_spec_t spec = {SHOWCASE_CHROME_VISTA, scale, 0, 0, 0};
                unsigned flags = (mask & 1 ? RMGUI_WINDOW_FRAME_CLOSE : 0) |
                    (mask & 2 ? RMGUI_WINDOW_FRAME_MINIMIZE : 0) |
                    (mask & 4 ? RMGUI_WINDOW_FRAME_MAXIMIZABLE : 0);
                int maximized = variant == 2 && (mask & 4);
                int width = caption_px(variant == 3 ? 120 : 360, scale);
                if (variant != 1) flags |= RMGUI_WINDOW_FRAME_RESIZABLE;
                if (rmgui_style_resolve_with_skins(&g.style, &g.assets.binding,
                    RMGUI_STYLE_CLASS_WINDOW, variant == 3 ? RMGUI_STYLE_STATE_INACTIVE : 0,
                    14, scale, &rs) != 0) {
                    require(0, "Vista matrix style");
                    continue;
                }
                if (showcase_chrome_arrange(&rs, &spec, (rmgui_rect_t){20, 20, width, caption_px(180, scale)},
                    caption_px(80, scale), flags, maximized, &w, NULL) != 0) {
                    require(0, "Vista absent/disabled/restore/narrow arrangement");
                    continue;
                }
                require(vista_signature(&w, scale), "independent Vista matrix geometry");
                require(vista_hit_signature(&w, scale), "Vista matrix hit corners including wide close");
                {
                    const rmgui_rect_t buttons[] = {w.close_button, w.maximize_button, w.minimize_button};
                    const unsigned bits[] = {RMGUI_WINDOW_FRAME_CLOSE, RMGUI_WINDOW_FRAME_MAXIMIZABLE,
                                             RMGUI_WINDOW_FRAME_MINIMIZE};
                    const unsigned parts[] = {RMGUI_SKIN_PART_CLOSE,
                        maximized ? RMGUI_SKIN_PART_RESTORE : RMGUI_SKIN_PART_MAXIMIZE,
                        RMGUI_SKIN_PART_MINIMIZE};
                    const unsigned glyphs[] = {RMGUI_SKIN_PART_CLOSE_GLYPH,
                        maximized ? RMGUI_SKIN_PART_RESTORE_GLYPH : RMGUI_SKIN_PART_MAXIMIZE_GLYPH,
                        RMGUI_SKIN_PART_MINIMIZE_GLYPH};
                    int interaction, control;
                    for (interaction = 0; interaction < 3; ++interaction) {
                        rmgui_window_frame_t input = {0};
                        input.hover = interaction ? RMGUI_WINDOW_FRAME_CONTROL_CLOSE : RMGUI_WINDOW_FRAME_CONTROL_NONE;
                        input.pressed = interaction == 2 ? RMGUI_WINDOW_FRAME_CONTROL_CLOSE : RMGUI_WINDOW_FRAME_CONTROL_NONE;
                        input.capture = interaction == 2;
                        rmgui_fb_clear(&fb, g.style.colors.background);
                        query_count = 0;
                        recording = 1;
                        rmgui_window_frame_paint(&fb, &g.font, &rs, &w, clip, "", &input);
                        recording = 0;
                        for (control = 0; control < 3; ++control) {
                            const struct query *face = query(parts[control], buttons[control]);
                            const struct query *glyph = query(glyphs[control], buttons[control]);
                            if (!(flags & bits[control])) {
                                require(face == NULL && glyph == NULL, "absent caption never painted");
                                continue;
                            }
                            require(face && face->painted == 1 && glyph && glyph->painted == 1,
                                "Vista face/glyph paint uses independently specified input bounds");
                            if (face) {
                                require(!!(face->states & RMGUI_STYLE_STATE_INACTIVE) == (variant == 3),
                                    "Vista inactive caption paint preserved");
                                if (control == 0)
                                    require(!!(face->states & RMGUI_STYLE_STATE_HOVER) == (interaction != 0) &&
                                        !!(face->states & RMGUI_STYLE_STATE_PRESSED) == (interaction == 2),
                                        "Vista hover/pressed art matches input state");
                                if (control == 1)
                                    require(!!(face->states & RMGUI_STYLE_STATE_DISABLED) == (variant == 1),
                                        "Vista disabled maximize art matches capability");
                            }
                        }
                    }
                }
                if (mask & 1) {
                    int rejected;
                    wrong = w;
                    wrong.close_button.h = wrong.close_face.h = caption_px(42, scale);
                    rejected = !vista_signature(&wrong, scale) && !vista_hit_signature(&wrong, scale);
                    require(rejected, "negative 42x42 square signature explicitly rejected");
                    square_rejections[(scale - 100) / 50] += rejected;
                    wrong = w;
                    wrong.close_button.w = caption_px(24, scale);
                    rejected = !vista_signature(&wrong, scale) && !vista_hit_signature(&wrong, scale);
                    require(rejected, "negative 42px face over 24px hitbox signature explicitly rejected");
                    hitbox_rejections[(scale - 100) / 50] += rejected;
                }
                if ((mask & 4) && variant == 1) {
                    rmgui_window_frame_t input = {0};
                    rmgui_input_t event = {0};
                    rmgui_input_result_t result;
                    event.u.pointer.x = w.maximize_button.x + w.maximize_button.w / 2;
                    event.u.pointer.y = w.maximize_button.y + w.maximize_button.h / 2;
                    event.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
                    result = rmgui_window_frame_input(&input, &w, &event);
                    require(result.kind == RMGUI_INPUT_RESULT_REFUSED && !input.capture,
                        "disabled maximize refuses press");
                    event.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
                    result = rmgui_window_frame_input(&input, &w, &event);
                    require(result.kind != RMGUI_INPUT_RESULT_ACTION, "disabled maximize cannot activate");
                }
                wrong = w;
                require(showcase_chrome_arrange(&rs, &spec, (rmgui_rect_t){20, 20, 1, 1},
                    0, flags, maximized, &wrong, NULL) != 0 &&
                    memcmp(&wrong, &w, sizeof w) == 0, "nonfitting caption fails transactionally");
            }
    for (scale = 100; scale <= 200; scale += 50) {
        int index = (scale - 100) / 50;
        printf("NEGATIVE signature=42x42-caption scale=%d verdict=%s rejected=%d/16\n",
            scale, square_rejections[index] == 16 ? "FAIL" : "NOT-REJECTED", square_rejections[index]);
        printf("NEGATIVE signature=42px-face-over-24px-hitbox scale=%d verdict=%s rejected=%d/16\n",
            scale, hitbox_rejections[index] == 16 ? "FAIL" : "NOT-REJECTED", hitbox_rejections[index]);
    }
    rmgui_fb_free(&fb);
    rmgui_showcase_shutdown();
}

static void lion_caption_geometry(void)
{
    scene_skin = "lion";
    for (int scale = 100; scale <= 200; scale += 50) {
        rmgui_style_resolved_t rs;
        rmgui_window_frame_window_t w;
        showcase_chrome_spec_t spec = {SHOWCASE_CHROME_TIGER, scale, 0, 0, 0};
        int ready = rmgui_showcase_init(1180, 760, scale) == 0 &&
            rmgui_showcase_select_skin("lion") == 0 &&
            rmgui_style_resolve(&g.style, RMGUI_STYLE_CLASS_WINDOW, 0, SHEET_FONT_PX,
                scale, &rs) == 0 &&
            showcase_chrome_arrange(&rs, &spec, (rmgui_rect_t){20, 20, 600, 400},
                80, FRAME_FLAGS_STANDARD | RMGUI_WINDOW_FRAME_MAXIMIZABLE, 0, &w, NULL) == 0;
        require(ready, "Lion caption contract setup");
        if (!ready) { rmgui_showcase_shutdown(); continue; }
        const rmgui_rect_t controls[] = {w.close_button, w.minimize_button, w.maximize_button};
        int strip = w.content.y - w.frame.y;
        require(strip == caption_px(24, scale), "Lion visible title strip is 24 logical pixels");
        for (int i = 0; i < 3; ++i) {
            int offset = 2 * (controls[i].y - w.frame.y) + controls[i].h - strip;
            printf("LION_CAPTION scale=%d control=%d strip=%d size=%d twice_offset=%d\n",
                scale, i, strip, controls[i].h, offset);
            require(abs(offset) <= 1, "Lion caption control centred by its own height");
            require(controls[i].w == caption_px(14, scale) &&
                controls[i].h == caption_px(14, scale), "Lion caption diameter is 14 logical pixels");
        }
        require(w.close_button.x - w.frame.x == caption_px(8, scale),
            "Lion caption edge margin is 8 logical pixels");
        require(w.minimize_button.x - w.close_button.x - w.close_button.w == caption_px(7, scale) &&
            w.maximize_button.x - w.minimize_button.x - w.minimize_button.w == caption_px(7, scale),
            "Lion caption gaps are 7 logical pixels");
        rmgui_showcase_shutdown();
    }
}

static void caption_geometry(void)
{
    const char *skins[] = {"none", "experience", "lion"};
    int skin, page;
    for (skin = 0; skin < 3; ++skin) {
        rmgui_window_frame_window_t expected;
        rmgui_rect_t actual;
        if (scene(skins[skin], 6, 0) != 0) { require(0, "live geometry scene"); return; }
        require(expected_frame(g.frame_chrome.frame, "Example window", skin, &expected) == 0,
            "independent live preset arrangement");
        require(hotspot_rect("window-close", NULL, &actual) == 0 &&
            same_rect(actual, expected.close_button), "live close hotspot equals expected preset rect");
        require(hotspot_rect("window-minimize", NULL, &actual) == 0 &&
            same_rect(actual, expected.minimize_button), "live minimize hotspot equals expected preset rect");
        rmgui_showcase_shutdown();
        for (page = 0; page < RMGUI_SHOWCASE_PAGE_COUNT; ++page) {
            const rmgui_layout_snapshot_t *snapshot;
            rmgui_rect_t outer = {0};
            size_t i;
            if (scene(skins[skin], page, 1) != 0) { require(0, "Settings geometry scene"); return; }
            snapshot = rmgui_layout_snapshot(&g.kernel);
            for (i = 0; i < snapshot->node_count; ++i)
                if (g.roles[i].role == ROLE_SETTINGS && snapshot->nodes[i].visible)
                    outer = snapshot->nodes[i].rect;
            require(outer.w > 0 && expected_frame(outer, "Settings", skin, &expected) == 0,
                "independent Settings preset arrangement");
            require(hotspot_rect("settings-close", NULL, &actual) == 0 &&
                same_rect(actual, expected.close_button), "Settings close hotspot equals expected preset rect");
            require(hotspot_rect("settings-minimize", NULL, &actual) == 0 &&
                same_rect(actual, expected.minimize_button), "Settings minimize hotspot equals expected preset rect");
            require(hotspot_rect("settings-part", "RESIZE_LT", &actual) == 0 &&
                same_rect(actual, expected_probe(&expected, RMGUI_WINDOW_FRAME_PART_RESIZE_LT, expected.resize_lt)),
                "Settings top-left probe equals expected control-aware hit point");
            require(hotspot_rect("settings-part", "RESIZE_RT", &actual) == 0 &&
                same_rect(actual, expected_probe(&expected, RMGUI_WINDOW_FRAME_PART_RESIZE_RT, expected.resize_rt)),
                "Settings top-right probe equals expected control-aware hit point");
            scroll_geometry();
            rmgui_showcase_shutdown();
        }
    }
}

static int settings_frame(rmgui_window_frame_window_t *out)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_style_resolved_t rs;
    size_t i;
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_FOCUSED, &rs) != 0) return -1;
    for (i = 0; i < snapshot->node_count; ++i)
        if (g.roles[i].role == ROLE_SETTINGS && snapshot->nodes[i].visible)
            return showcase_window_arrange(&rs, snapshot->nodes[i].rect,
                rmgui_font_measure(&g.font, "Settings", 8, rs.font_px), FRAME_FLAGS_STANDARD, 0, out);
    return -1;
}
static void control_hover(rmgui_window_frame_window_t *window, int settings)
{
    rmgui_rect_t controls[2] = {window->close_button, window->minimize_button};
    unsigned parts[2] = {RMGUI_SKIN_PART_CLOSE, RMGUI_SKIN_PART_MINIMIZE};
    unsigned ids[2] = {RMGUI_WINDOW_FRAME_CONTROL_CLOSE, RMGUI_WINDOW_FRAME_CONTROL_MINIMIZE};
    int i, j;
    for (i = 0; i < 2; ++i) {
        uint32_t before[2];
        const struct query *paint;
        rmgui_showcase_pointer_leave();
        require(rmgui_showcase_frame() == 0, "leave frame");
        for (j = 0; j < 2; ++j) before[j] = hash_rect(&g.fb, controls[j]);
        rmgui_showcase_pointer_move(controls[i].x + controls[i].w / 2, controls[i].y + controls[i].h / 2);
        require(rmgui_showcase_frame() == 0, "control hover frame");
        repaint();
        if (!settings) require(g.frame.hover == ids[i], "live hit-test selects painted control");
        for (j = 0; j < 2; ++j) {
            paint = query(parts[j], controls[j]);
            require(paint != NULL, "control paint query uses arranged hit rect");
            if (paint) require(!!(paint->states & RMGUI_STYLE_STATE_HOVER) == (j == i), "face hover is per control");
            if (j == i) require(before[j] != hash_rect(&g.fb, controls[j]), "hover changes control pixels");
        }
        rmgui_showcase_pointer_button(controls[i].x + controls[i].w / 2, controls[i].y + controls[i].h / 2, 1);
        require(rmgui_showcase_frame() == 0, "control pressed frame");
        repaint();
        paint = query(parts[i], controls[i]);
        require(paint && (paint->states & RMGUI_STYLE_STATE_PRESSED), "held control receives PRESSED");
        rmgui_showcase_pointer_move(window->content.x + 2, window->content.y + 2);
        rmgui_showcase_pointer_button(window->content.x + 2, window->content.y + 2, 0);
        require(rmgui_showcase_frame() == 0, "cancel control action");
    }
}
static void window_scenes(void)
{
    const char *skins[] = {"experience", "lion"};
    int skin, settings;
    for (skin = 0; skin < 2; ++skin)
        for (settings = 0; settings < 2; ++settings) {
            rmgui_style_resolved_t rs;
            rmgui_window_frame_window_t frame;
            const struct query *paint;
            require(scene(skins[skin], 6, settings) == 0, "window scene setup");
            require(resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0, "window effective resolve");
            require(rs.controls_side == skin && rs.controls_order == (skin ? 0 : 1) &&
                rs.glyph_hover_only == skin, "active skin selects effective arrangement");
            if (settings) require(settings_frame(&frame) == 0, "settings effective arrange");
            else frame = g.frame_chrome;
            require(skin ? frame.close_button.x < frame.frame.x + frame.frame.w / 2 :
                           frame.close_button.x > frame.frame.x + frame.frame.w / 2, "controls use preset side");
            repaint();
            paint = query(RMGUI_SKIN_PART_CLOSE, g.frame_chrome.close_button);
            require(paint && (!settings || (paint->states & RMGUI_STYLE_STATE_INACTIVE)), "live window inactive behind Settings");
            if (settings) {
                paint = query(RMGUI_SKIN_PART_CLOSE, frame.close_button);
                require(paint && !(paint->states & RMGUI_STYLE_STATE_INACTIVE), "foreground Settings active");
                {
                    size_t i;
                    for (i = 0; i < query_count; ++i)
                        if (queries[i].target == RMGUI_SKIN_TARGET_WINDOW &&
                            queries[i].part == RMGUI_SKIN_PART_CLOSE &&
                            !same_rect(queries[i].rect, frame.close_button))
                            require(queries[i].states & RMGUI_STYLE_STATE_INACTIVE, "all desktop frames inactive behind Settings");
                }
            }
            control_hover(&frame, settings);
            if (!settings) {
                require(click(skin ? "desk-experience" : "desk-lion") == 0, "explicit preset selection");
                {
                    rmgui_rect_t demo_frame = {0}, demo_close = {0};
                    int i;
                    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
                        const char *line = rmgui_showcase_desktop_line(i);
                        const char *bounds = strstr(line, "frame=");
                        if (strncmp(line, "window=notes ", 13) == 0 && bounds != NULL)
                            require(sscanf(bounds + 6, "%d,%d,%d,%d", &demo_frame.x,
                                &demo_frame.y, &demo_frame.w, &demo_frame.h) == 4,
                                "WINDOW geometry-demo frame receipt");
                    }
                    require(demo_frame.w > 0 && hotspot_rect("desk-close-notes", NULL, &demo_close) == 0 &&
                        (demo_close.x < demo_frame.x + demo_frame.w / 2) == !skin,
                        "WINDOW explicit selector reflows its desktop geometry exhibit");
                    require((g.frame_chrome.close_button.x < g.frame_chrome.frame.x +
                        g.frame_chrome.frame.w / 2) == skin,
                        "WINDOW live class specimen retains active skin geometry");
                }
                require(rmgui_showcase_select_page(23) == 0 && rmgui_showcase_frame() == 0 &&
                    resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) == 0 &&
                    rs.controls_side == skin && rs.glyph_hover_only == skin,
                    "Desktop Environment ignores stale WINDOW geometry demo");
                require(click("settings") == 0 && settings_frame(&frame) == 0 &&
                    (frame.close_button.x < frame.frame.x + frame.frame.w / 2) == skin,
                    "Settings follows skin after WINDOW demo change");
            }
            rmgui_showcase_shutdown();
        }
}
static void group_hover(void)
{
    rmgui_style_resolved_t rs;
    rmgui_window_frame_window_t window;
    rmgui_window_frame_t self = {0};
    rmgui_fb_t fb = {0};
    rmgui_rect_t all = {0, 0, 400, 200}, controls[3];
    rmgui_input_t move = {0};
    unsigned faces[3] = {RMGUI_SKIN_PART_CLOSE, RMGUI_SKIN_PART_MINIMIZE, RMGUI_SKIN_PART_MAXIMIZE};
    unsigned glyphs[3] = {RMGUI_SKIN_PART_CLOSE_GLYPH, RMGUI_SKIN_PART_MINIMIZE_GLYPH, RMGUI_SKIN_PART_MAXIMIZE_GLYPH};
    uint32_t before[3];
    int i;
    require(scene("lion", 6, 0) == 0, "group-hover setup");
    require(resolve(RMGUI_STYLE_CLASS_WINDOW, 0, &rs) == 0, "group-hover resolve");
    rs.states = RMGUI_STYLE_STATE_NORMAL;
    require(showcase_window_arrange(&rs, (rmgui_rect_t){20, 20, 350, 150}, 40,
        FRAME_FLAGS_STANDARD | RMGUI_WINDOW_FRAME_MAXIMIZABLE, 0, &window) == 0, "three-control arrangement");
    require(rmgui_fb_alloc(&fb, all.w, all.h) == 0, "group framebuffer");
    controls[0] = window.close_button; controls[1] = window.minimize_button; controls[2] = window.maximize_button;
    rmgui_fb_clear(&fb, g.style.colors.background);
    rmgui_window_frame_paint(&fb, &g.font, &rs, &window, all, "Group", &self);
    for (i = 0; i < 3; ++i) before[i] = hash_rect(&fb, controls[i]);
    move.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
    move.u.pointer.x = controls[0].x + controls[0].w / 2;
    move.u.pointer.y = controls[0].y + controls[0].h / 2;
    (void)rmgui_window_frame_input(&self, &window, &move);
    require(self.group_hover && self.hover == RMGUI_WINDOW_FRAME_CONTROL_CLOSE, "group hover from real control hit-test");
    query_count = 0; recording = 1;
    rmgui_fb_clear(&fb, g.style.colors.background);
    rmgui_window_frame_paint(&fb, &g.font, &rs, &window, all, "Group", &self);
    recording = 0;
    for (i = 0; i < 3; ++i) {
        const struct query *glyph = query(glyphs[i], controls[i]);
        const struct query *face = query(faces[i], controls[i]);
        require(glyph && (glyph->states & RMGUI_STYLE_STATE_HOVER), "all three glyph queries reveal on group hover");
        require(face && !!(face->states & RMGUI_STYLE_STATE_HOVER) == (i == 0), "group hover does not hover other faces");
        require(before[i] != hash_rect(&fb, controls[i]), "all three traffic lights change pixels");
    }
    rmgui_fb_free(&fb);
    rmgui_showcase_shutdown();
}
static void scroll_scenes(void)
{
    const char *skins[] = {"none", "lion"};
    int skin, arrows;
    size_t i;
    for (skin = 0; skin < 2; ++skin) {
        require(scene(skins[skin], 11, 0) == 0, "scroll scene setup");
        scroll_geometry();
        arrows = 0;
        for (i = 0; i < g.kernel.scroll_count; ++i) {
            rmgui_scroll_t *state = rmgui_layout_scroll_state(&g.kernel, (uint16_t)(i + 1));
            rmgui_scroll_t probe;
            const rmgui_scroll_bar_t *bar;
            rmgui_style_resolved_t rs;
            rmgui_input_t move = {0};
            if (state == NULL) continue;
            probe = *state;
            bar = &probe.vertical;
            require(rmgui_style_resolve(probe.style, RMGUI_STYLE_CLASS_SCROLLBAR, 0, 14, 100, &rs) == 0, "scroll model resolve");
            require(rs.arrow_layout == (skin ? RMGUI_SCROLL_ARROWS_END : RMGUI_SCROLL_ARROWS_NONE), "effective arrows reach model metrics");
            if (bar->track.w <= 0 || probe.scrollbar == RMGUI_SCROLL_VISIBILITY_HIDDEN) continue;
            if (!skin) { require(bar->decrement.h == 0 && bar->increment.h == 0, "none has no arrow hit rects"); continue; }
            require(bar->decrement.h > 0 && bar->increment.h > 0 &&
                bar->decrement.y >= bar->track.y + bar->track.h && bar->increment.y > bar->decrement.y,
                "Tiger arrows share bottom end");
            move.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
            move.u.pointer.x = bar->decrement.x + bar->decrement.w / 2;
            move.u.pointer.y = bar->decrement.y + bar->decrement.h / 2;
            (void)rmgui_scroll_input(&probe, &move);
            require(probe.vertical.hover == RMGUI_SCROLL_PART_DECREMENT, "decrement painted rect is hit-testable");
            move.u.pointer.y = bar->increment.y + bar->increment.h / 2;
            (void)rmgui_scroll_input(&probe, &move);
            require(probe.vertical.hover == RMGUI_SCROLL_PART_INCREMENT, "increment painted rect is hit-testable");
            ++arrows;
        }
        if (skin) require(arrows > 0, "lion scroll pane has arrow controls");
        repaint();
        arrows = 0;
        for (i = 0; i < query_count; ++i)
            if (queries[i].target == RMGUI_SKIN_TARGET_SCROLLBAR &&
                (queries[i].part == RMGUI_SKIN_PART_DECREMENT || queries[i].part == RMGUI_SKIN_PART_INCREMENT) &&
                queries[i].rect.w > 0 && queries[i].rect.h > 0 && queries[i].painted == 1) ++arrows;
        require(skin ? arrows > 0 : arrows == 0, "arrow art agrees with layout");
        rmgui_showcase_shutdown();
    }
}
static void glass_pattern(rmgui_fb_t *fb)
{
    for (int y = 0; y < fb->height; ++y)
        for (int x = 0; x < fb->width; ++x) {
            uint8_t *p = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
            p[0] = p[1] = p[2] = (uint8_t)((x + y) % 2 ? 224 : 32);
            p[3] = 255;
        }
}

static void vista_glass(void)
{
    const char *schemes[] = {"aero", "nord"};
    const char title[] = "Welcome Center";
    for (int scale = 100; scale <= 200; scale += 100)
        for (int scheme = 0; scheme < 2; ++scheme)
            for (int inactive = 0; inactive < 2; ++inactive) {
                rmgui_style_resolved_t rs;
                rmgui_window_frame_window_t w;
                rmgui_fb_t live = {0}, flat = {0}, named = {0}, mask = {0};
                int width = caption_px(400, scale), height = caption_px(200, scale);
                rmgui_rect_t all = {0, 0, width, height}, sample;
                int changed = 0, halo_pixels = 0, wrong_halo = 0;
                int top = height, bottom = -1;
                rmgui_color_t ink;
                scene_skin = "experience";
                scene_settings = inactive;
                require(rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale) == 0 &&
                    rmgui_showcase_select_skin(scene_skin) == 0 &&
                    rmgui_showcase_select_scheme(schemes[scheme]) == 0 &&
                    rmgui_showcase_frame() == 0, "glass scene");
                require(resolve(RMGUI_STYLE_CLASS_WINDOW,
                    inactive ? RMGUI_STYLE_STATE_INACTIVE : RMGUI_STYLE_STATE_FOCUSED, &rs) == 0,
                    "glass style");
                require(showcase_window_arrange(&rs,
                    (rmgui_rect_t){caption_px(20, scale), caption_px(20, scale),
                        caption_px(350, scale), caption_px(150, scale)},
                    rmgui_font_measure(&g.font, title, sizeof title - 1, rs.font_px),
                    FRAME_FLAGS_STANDARD, 0, &w) == 0, "glass arrangement");
                require(rmgui_fb_alloc(&live, width, height) == 0 &&
                    rmgui_fb_alloc(&flat, width, height) == 0 &&
                    rmgui_fb_alloc(&named, width, height) == 0 &&
                    rmgui_fb_alloc(&mask, width, height) == 0, "glass framebuffers");
                glass_pattern(&live); glass_pattern(&flat); glass_pattern(&named);
                {
                    rmgui_target_t target = rmgui_target_cpu(&live);
                    showcase_rmgui_window_frame_paint(&target, 0, &g.font, &rs, &w, all, NULL, NULL);
                    target = rmgui_target_cpu(&named);
                    showcase_rmgui_window_frame_paint(&target, 0, &g.font, &rs, &w, all, title, NULL);
                }
                rmgui_window_frame_paint(&flat, &g.font, &rs, &w, all, NULL, NULL);
                sample = (rmgui_rect_t){w.title.x + caption_px(4, scale),
                    w.title.y + caption_px(2, scale), caption_px(100, scale), caption_px(15, scale)};
                for (int y = sample.y; y < sample.y + sample.h; ++y)
                    for (int x = sample.x; x < sample.x + sample.w; ++x) {
                        size_t offset = ((size_t)y * (size_t)width + (size_t)x) * 4;
                        changed += memcmp(live.pixels + offset, flat.pixels + offset, 3) != 0;
                    }
                require(changed > sample.w * sample.h * 3 / 4,
                    "live glass differs from a flat tint over high-frequency wallpaper");
                rmgui_fb_clear(&mask, (rmgui_color_t){0, 0, 0, 0});
                rmgui_font_draw(&g.font, &mask, all, w.title_label.x, w.title_label.y,
                    title, sizeof title - 1, rs.font_px, (rmgui_color_t){255, 255, 255, 255});
                ink = rs.text;
                require((54 * ink.r + 183 * ink.g + 19 * ink.b < 128 * 256) == !scheme,
                    "title schemes exercise both halo polarities");
                for (int y = w.frame.y; y < w.content.y; ++y)
                    for (int x = w.title_label.x - caption_px(3, scale);
                         x < w.title_label.x + w.title_label.w + caption_px(3, scale); ++x) {
                        size_t offset = ((size_t)y * (size_t)width + (size_t)x) * 4;
                        if (mask.pixels[offset + 3]) {
                            if (y < top) top = y;
                            if (y > bottom) bottom = y;
                        } else {
                            int delta = (int)named.pixels[offset] - live.pixels[offset] +
                                (int)named.pixels[offset + 1] - live.pixels[offset + 1] +
                                (int)named.pixels[offset + 2] - live.pixels[offset + 2];
                            int dark = 54 * ink.r + 183 * ink.g + 19 * ink.b < 128 * 256;
                            halo_pixels += dark ? delta > 0 : delta < 0;
                            wrong_halo += dark ? delta < 0 : delta > 0;
                        }
                    }
                require(bottom >= top &&
                    abs(top + bottom - (w.frame.y + w.content.y - 1)) <= 2,
                    "title ink vertically centered within one device pixel");
                require(halo_pixels > 0 && wrong_halo == 0,
                    "title halo exists only in the opposite ink luminance");
                printf("GLASS scale=%d scheme=%s inactive=%d ink_rows=%d..%d center_error_half_px=%d "
                    "halo_pixels=%d wrong_halo_pixels=%d backdrop_changed=%d/%d\n",
                    scale, schemes[scheme], inactive, top, bottom,
                    top + bottom - (w.frame.y + w.content.y - 1),
                    halo_pixels, wrong_halo, changed, sample.w * sample.h);
                rmgui_fb_free(&mask); rmgui_fb_free(&named);
                rmgui_fb_free(&flat); rmgui_fb_free(&live);
                rmgui_showcase_shutdown();
            }
}

static void vista_partial_equal(unsigned char *pixels, const char *step)
{
    size_t bytes = (size_t)g.fb.width * (size_t)g.fb.height * 4;
    require(rmgui_showcase_frame() == 0, "partial glass frame");
    memcpy(pixels, g.fb.pixels, bytes);
    damage_full();
    require(rmgui_showcase_frame() == 0, "full glass oracle");
    if (memcmp(pixels, g.fb.pixels, bytes) != 0) {
        size_t first = 0, changed = 0;
        for (size_t p = 0; p < bytes / 4; ++p)
            if (memcmp(pixels + p * 4, g.fb.pixels + p * 4, 4) != 0) {
                if (!changed) first = p;
                ++changed;
            }
        fprintf(stderr, "GLASS partial step=%s scale=%d changed=%zu first=%zu,%zu\n",
            step, g.scale_percent, changed, first % (size_t)g.fb.width,
            first / (size_t)g.fb.width);
        require(0, "partial-damage Aero paint equals full repaint byte-for-byte");
    }
}

static void vista_record_frame(const char *name, int lifted)
{
    const size_t scratch_capacity = 64u * 1024u * 1024u;
    size_t bytes = (size_t)g.fb.width * (size_t)g.fb.height * 4;
    rmgui_draw_stream_t stream = {0};
    void *scratch = malloc(scratch_capacity);
    unsigned char *reference = malloc(bytes);
    stream.command_capacity = 262144;
    stream.commands = malloc(stream.command_capacity * sizeof *stream.commands);
    stream.payload_capacity = 32u * 1024u * 1024u;
    stream.payload = malloc(stream.payload_capacity);
    stream.resource_capacity = 8192;
    stream.resources = calloc(stream.resource_capacity, sizeof *stream.resources);
    require(scratch && reference && stream.commands && stream.payload && stream.resources,
        "glass record storage");
    if (!scratch || !reference || !stream.commands || !stream.payload || !stream.resources)
        goto cleanup;
    memcpy(reference, g.fb.pixels, bytes);
    require(rmgui_showcase_repaint() == 0, "glass direct oracle");
    if (lifted)
        require(memcmp(reference, g.fb.pixels, bytes) == 0,
            "lifted glass partial damage equals full repaint byte-for-byte");
    memcpy(reference, g.fb.pixels, bytes);
    desktop_clients_invalidate();
    rmgui_target_t target = rmgui_target_record(&stream, g.fb.width, g.fb.height);
    require(rmgui_showcase_target_prepare(&target) == 0, "glass record preparation");
    showcase_target_record(&target);
    require(showcase_target_submit(&target, scratch, scratch_capacity) == 0,
        "glass recorded frame replay");
    int maximum = 0;
    if (lifted) {
        for (int x = 551; x < 590; ++x) {
            const unsigned char *p = g.fb.pixels + ((size_t)143 * (size_t)g.fb.width + (size_t)x) * 4;
            int delta = abs((54 * (int)p[0] + 183 * (int)p[1] + 19 * (int)p[2]) -
                (54 * (int)p[-4] + 183 * (int)p[-3] + 19 * (int)p[-2]));
            if (delta > maximum) maximum = delta;
        }
        printf("GLASS record_lifted_title_maximum_delta_q8=%d\n", maximum);
        require(maximum < 12 * 256, "recorded lifted title glass smooths the background edge");
    }
    printf("GLASS record_scene=%s direct_equal=%d hash=%08x\n", name,
        memcmp(reference, g.fb.pixels, bytes) == 0,
        hash_rect(&g.fb, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height}));
    if (memcmp(reference, g.fb.pixels, bytes) != 0) {
        size_t changed = 0, first = 0;
        int maximum_error = 0;
        for (size_t i = 0; i < bytes; ++i) {
            int error = abs((int)reference[i] - (int)g.fb.pixels[i]);
            if (error != 0) { if (!changed) first = i; ++changed; }
            if (error > maximum_error) maximum_error = error;
        }
        fprintf(stderr, "GLASS disagreement scene=%s changed_channels=%zu first=%zu,%zu channel=%zu maximum_error=%d direct=%u replay=%u\n",
            name, changed, first / 4 % (size_t)g.fb.width, first / 4 / (size_t)g.fb.width,
            first % 4, maximum_error, reference[first], g.fb.pixels[first]);
    }
    require(memcmp(reference, g.fb.pixels, bytes) == 0,
        "glass CPU record/replay byte equality");
    const char *prefix = getenv("GLASS_ARTIFACT_PREFIX");
    if (prefix != NULL) {
        char path[512];
        require(snprintf(path, sizeof path, "%s-%s.rgba", prefix, name) < (int)sizeof path,
            "glass artifact path");
        FILE *file = fopen(path, "wb");
        require(file != NULL, "glass artifact open");
        if (file != NULL) {
            require(fwrite(g.fb.pixels, 1, bytes, file) == bytes, "glass artifact pixels");
            require(fclose(file) == 0, "glass artifact close");
        }
        require(snprintf(path, sizeof path, "%s-%s-direct.rgba", prefix, name) < (int)sizeof path,
            "glass direct artifact path");
        file = fopen(path, "wb");
        require(file != NULL, "glass direct artifact open");
        if (file != NULL) {
            require(fwrite(reference, 1, bytes, file) == bytes, "glass direct artifact pixels");
            require(fclose(file) == 0, "glass direct artifact close");
        }
    }
cleanup:
    rmgui_target_discard(&stream);
    free(stream.commands); free(stream.payload); free(stream.resources);
    free(reference); free(scratch);
}

static void vista_lifted_glass(void)
{
    int maximum = 0;
    scene_skin = "experience";
    scene_settings = 1;
    require(rmgui_showcase_init(1180, 760, 100) == 0 &&
        rmgui_showcase_select_page(6) == 0 &&
        rmgui_showcase_select_skin(scene_skin) == 0, "lifted glass scene");
    rmgui_showcase_pointer_leave();
    (void)rmgui_showcase_advance(2000);
    require(rmgui_showcase_frame() == 0 && click("settings") == 0,
        "lifted glass Settings window");
    rmgui_showcase_pointer_leave();
    (void)rmgui_showcase_advance(2000);
    require(rmgui_showcase_frame() == 0, "settled Settings window");
    vista_record_frame("settings-rest", 0);
    rmgui_showcase_pointer_move(896, 62);
    require(rmgui_showcase_frame() == 0, "Settings title hover");
    rmgui_showcase_pointer_button(896, 62, 1);
    require(rmgui_showcase_frame() == 0, "Settings title press");
    rmgui_showcase_pointer_move(746, 122);
    require(rmgui_showcase_frame() == 0, "first title move");
    (void)rmgui_showcase_advance(400);
    require(rmgui_showcase_frame() == 0, "first lifted title drag");
    rmgui_showcase_pointer_move(596, 182);
    require(rmgui_showcase_frame() == 0, "second title move");
    (void)rmgui_showcase_advance(400);
    require(rmgui_showcase_frame() == 0, "held lifted title drag");
    for (int x = 551; x < 590; ++x) {
        const unsigned char *p = g.fb.pixels + ((size_t)143 * (size_t)g.fb.width + (size_t)x) * 4;
        int delta = abs((54 * (int)p[0] + 183 * (int)p[1] + 19 * (int)p[2]) -
            (54 * (int)p[-4] + 183 * (int)p[-3] + 19 * (int)p[-2]));
        if (delta > maximum) maximum = delta;
    }
    printf("GLASS lifted_title_maximum_delta_q8=%d\n", maximum);
    require(maximum < 12 * 256, "lifted title glass smooths the background edge");
    vista_record_frame("settings-held", 1);
    rmgui_showcase_pointer_button(596, 182, 0);
    (void)rmgui_showcase_advance(2000);
    require(rmgui_showcase_frame() == 0 && click("settings") == 0,
        "lifted glass Settings close");
    rmgui_showcase_shutdown();
    scene_settings = 0;
    require(rmgui_showcase_init(1180, 760, 100) == 0 &&
        rmgui_showcase_select_skin("experience") == 0 &&
        rmgui_showcase_select_page(23) == 0, "desktop record control");
    rmgui_showcase_pointer_leave();
    (void)rmgui_showcase_advance(2000);
    require(rmgui_showcase_frame() == 0, "desktop record settled");
    int x = 0, y = 0;
    require(hotspot("desk-title-volume", &x, &y) == 0, "desktop record title");
    rmgui_showcase_pointer_move(x, y);
    rmgui_showcase_pointer_button(x, y, 1);
    rmgui_showcase_pointer_move(x + 45, y + 20);
    (void)rmgui_showcase_advance(400);
    require(rmgui_showcase_frame() == 0, "desktop record held");
    vista_record_frame("desktop-held", 0);
    rmgui_showcase_shutdown();
}

static void vista_partial(void)
{
    scene_skin = "experience";
    scene_settings = 0;
    const int pages[] = {6, 23};
    for (size_t page = 0; page < sizeof pages / sizeof pages[0]; ++page)
      for (int scale = 100; scale <= 200; scale += 100) {
        int x = 0, y = 0;
        require(rmgui_showcase_init(1180 * scale / 100, 760 * scale / 100, scale) == 0 &&
            rmgui_showcase_select_skin("experience") == 0 &&
            rmgui_showcase_select_page(pages[page]) == 0, "partial glass scene");
        rmgui_showcase_pointer_leave();
        (void)rmgui_showcase_advance(2000);
        require(rmgui_showcase_frame() == 0, "settled glass scene");
        unsigned char *pixels = malloc((size_t)g.fb.width * (size_t)g.fb.height * 4);
        require(pixels != NULL, "partial glass oracle storage");
        if (pixels == NULL) { rmgui_showcase_shutdown(); continue; }
        require(hotspot(pages[page] == 23 ? "desk-title-volume" : "desk-title-notes",
            &x, &y) == 0, "glass title hotspot");
        rmgui_showcase_pointer_move(x, y);
        vista_partial_equal(pixels, "title-hover");
        rmgui_showcase_pointer_button(x, y, 1);
        vista_partial_equal(pixels, "title-press");
        for (int i = 1; i <= 5; ++i) {
            rmgui_showcase_pointer_move(x + caption_px(i * 9, scale),
                y + caption_px(i * 4, scale));
            vista_partial_equal(pixels, "title-drag");
        }
        rmgui_showcase_pointer_button(x + caption_px(45, scale),
            y + caption_px(20, scale), 0);
        vista_partial_equal(pixels, "title-release");
        require(hotspot(pages[page] == 23 ? "desk-close-volume" : "desk-close-notes",
            &x, &y) == 0, "glass caption hotspot");
        rmgui_showcase_pointer_move(x, y);
        vista_partial_equal(pixels, "caption-hover");
        rmgui_showcase_pointer_leave();
        vista_partial_equal(pixels, "pointer-leave");
        require(hotspot(pages[page] == 23 ? "desk-resize-volume" : "desk-resize-notes",
            &x, &y) == 0, "glass resize hotspot");
        rmgui_showcase_pointer_move(x, y);
        rmgui_showcase_pointer_button(x, y, 1);
        vista_partial_equal(pixels, "resize-press");
        for (int i = 1; i <= 5; ++i) {
            rmgui_showcase_pointer_move(x + caption_px(i * 8, scale),
                y + caption_px(i * 5, scale));
            vista_partial_equal(pixels, "window-resize");
        }
        rmgui_showcase_pointer_button(x + caption_px(40, scale),
            y + caption_px(25, scale), 0);
        vista_partial_equal(pixels, "resize-release");
        if (pages[page] == 23) {
            require(hotspot("shell-hit-1", &x, &y) == 0, "Aero start hotspot");
            rmgui_showcase_pointer_move(x, y);
            vista_partial_equal(pixels, "start-hover");
            rmgui_showcase_pointer_leave();
            vista_partial_equal(pixels, "start-leave");
        }
        free(pixels);
        rmgui_showcase_shutdown();
    }
}

static void opaque_pixels(const rmgui_fb_t *fb, int page, const char *phase)
{
    for (size_t p = 0; p < (size_t)fb->width * (size_t)fb->height; ++p)
        if (fb->pixels[p * 4 + 3] != 255) {
            fprintf(stderr, "skin-arrange: nonopaque skin=%s settings=%d page=%d size=%dx%d "
                "phase=%s pixel=%zu,%zu alpha=%u\n", scene_skin, scene_settings, page,
                fb->width, fb->height, phase, p % (size_t)fb->width,
                p / (size_t)fb->width, fb->pixels[p * 4 + 3]);
            require(0, "every sheet pixel is opaque");
            return;
        }
}

static unsigned long long client_renders(void)
{
    unsigned long long total = 0;
    for (int i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        const char *line = rmgui_showcase_desktop_line(i);
        const char *count = strstr(line, " client_renders=");
        unsigned long long value = 0;
        if (count && sscanf(count, " client_renders=%llu", &value) == 1) total += value;
    }
    return total;
}

static void opaque_sheets(void)
{
    const char *skins[] = {"experience", "lion", "none"};
    rmgui_draw_stream_t stream = {0};
    const size_t scratch_capacity = 64u * 1024u * 1024u;
    int checked = 0, before = failures;
    void *scratch = malloc(scratch_capacity);
    unsigned char *reference = malloc(2360u * 1520u * 4u);
    stream.command_capacity = 262144;
    stream.commands = malloc(stream.command_capacity * sizeof *stream.commands);
    stream.payload_capacity = 32u * 1024u * 1024u;
    stream.payload = malloc(stream.payload_capacity);
    stream.resource_capacity = 8192;
    stream.resources = calloc(stream.resource_capacity, sizeof *stream.resources);
    require(scratch && reference && stream.commands && stream.payload && stream.resources,
        "opaque sheet replay storage");
    if (!scratch || !reference || !stream.commands || !stream.payload || !stream.resources)
        goto cleanup;
    for (size_t skin = 0; skin < sizeof skins / sizeof skins[0]; ++skin)
      for (int scale = 1; scale <= 2; ++scale) {
        scene_skin = skins[skin];
        scene_settings = 0;
        require(rmgui_showcase_init(1180 * scale, 760 * scale, 100 * scale) == 0 &&
            rmgui_showcase_select_skin(scene_skin) == 0, "opaque sheet setup");
        for (int page = 0; page < rmgui_showcase_page_count(); ++page) {
            require(rmgui_showcase_select_page(page) == 0, "opaque sheet page");
            rmgui_showcase_pointer_leave();
            (void)rmgui_showcase_advance(2000);
            require(rmgui_showcase_frame() == 0, "opaque sheet settled frame");
            for (scene_settings = 0; scene_settings < 2; ++scene_settings) {
                if (scene_settings) require(click("settings") == 0, "opaque sheet Settings");
                size_t bytes = (size_t)g.fb.width * (size_t)g.fb.height * 4;
                memset(g.fb.pixels, 0xa5, bytes);
                require(rmgui_showcase_repaint() == 0, "opaque sheet direct repaint");
                opaque_pixels(&g.fb, page, "direct");
                memcpy(reference, g.fb.pixels, bytes);
                memset(g.fb.pixels, 0xa5, bytes);
                unsigned long long renders = client_renders();
                desktop_clients_invalidate();
                rmgui_target_t target = rmgui_target_record(&stream, g.fb.width, g.fb.height);
                int prepared = rmgui_showcase_target_prepare(&target);
                require(prepared == 0, "opaque sheet record preparation");
                if (prepared == 0) {
                    showcase_target_record(&target);
                    require(showcase_target_submit(&target, scratch, scratch_capacity) == 0,
                        "opaque sheet record replay");
                    require(memcmp(reference, g.fb.pixels, bytes) == 0,
                        "opaque sheet CPU record/replay byte equality");
                    opaque_pixels(&g.fb, page, "replay");
                }
                rmgui_target_discard(&stream);
                require(client_renders() == renders, "record emits commands without CPU client snapshots");
                ++checked;
            }
            require(click("settings") == 0, "opaque sheet close Settings");
        }
        rmgui_showcase_shutdown();
      }
    printf("OPAQUE skins=3 pages=%d scales=100,200 settings=closed,open cases=%d "
        "cpu_record_replay=byte-equal verdict=%s\n", RMGUI_SHOWCASE_PAGE_COUNT,
        checked, failures == before ? "PASS" : "FAIL");
cleanup:
    rmgui_target_discard(&stream);
    free(stream.commands); free(stream.payload); free(stream.resources);
    free(reference); free(scratch);
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--lion-caption") == 0) {
        lion_caption_geometry();
        return failures ? 1 : 0;
    }
    if (argc == 2 && strcmp(argv[1], "--glass-record") == 0) {
        vista_lifted_glass();
        return failures ? 1 : 0;
    }
    if (argc != 1 && (argc != 2 || strcmp(argv[1], "--geometry") != 0)) return 2;
    lion_caption_geometry();
    caption_geometry();
    vista_cases();
    if (argc == 2) {
        if (failures) return 1;
        puts("skin-arrange: exact caption and resize-probe preset geometry passes on every page");
        return 0;
    }
    window_scenes();
    group_hover();
    scroll_scenes();
    vista_glass();
    vista_lifted_glass();
    vista_partial();
    opaque_sheets();
    if (failures) return 1;
    puts("skin-arrange: shared presets, per-control hover/press, inactive frames, group glyph reveal and Tiger arrow hit geometry pass");
    return 0;
}
