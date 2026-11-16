#include "rmgui_showcase_topics.h"

#include <stdio.h>
#include <string.h>

#define SKIN_CELLS 5
#define SKIN_VIEWPORT 16
#define SKIN_BODY 17
#define SKIN_GROUP 32

static const char *const LABELS[SKIN_CELLS] = {
    "Nine-patch: cycling glossy button", "3x1 progress strip: fixed end caps",
    "1x4 pinstripe: surface-anchored", "16x16 tile + tiled patch border",
    "Barbershop: animated surface origin"
};
static const rmgui_color_t WHITE = {255,255,255,255};
static struct {
    rmgui_fb_t sheets[SKIN_CELLS];
    size_t nodes[SKIN_CELLS], viewport;
    uint32_t scroll;
    int entered;
} sk;

static uint8_t *skin_pixel(rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
}

static void skin_leave(void)
{
    rmgui_scroll_t *scroll = sk.entered ? rmgui_layout_scroll_state(&g.kernel, sk.scroll) : NULL;
    if (scroll != NULL) {
        scroll->vertical.dragging = 0;
        scroll->offset_y = 0;
    }
    for (int i = 0; i < SKIN_CELLS; ++i)
        rmgui_fb_free(&sk.sheets[i]);
    memset(&sk, 0, sizeof sk);
}

static int skin_sheets(void)
{
    static const int widths[SKIN_CELLS] = {15,9,1,16,16};
    static const int heights[SKIN_CELLS] = {15,5,4,16,16};
    if (sk.entered)
        return 0;
    for (int i = 0; i < SKIN_CELLS; ++i) {
        if (rmgui_fb_alloc(&sk.sheets[i], widths[i], heights[i]) != 0) {
            skin_leave();
            return -1;
        }
        for (int y = 0; y < heights[i]; ++y) {
            for (int x = 0; x < widths[i]; ++x) {
                uint8_t *p = skin_pixel(&sk.sheets[i], x, y);
                rmgui_color_t c = WHITE;
                if (i == 0) {
                    int edge = x == 0 || y == 0 || x == 14 || y == 14;
                    int corner = (x < 2 || x > 12) && (y < 2 || y > 12);
                    c = (rmgui_color_t){(uint8_t)(y < 7 ? 142-y*8 : 46),
                        (uint8_t)(y < 7 ? 203-y*6 : 119+y*2),
                        (uint8_t)(y < 7 ? 255 : 214), (uint8_t)(corner ? 0 : 255)};
                    if (edge) { c.r = 28; c.g = 76; c.b = 136; }
                } else if (i == 1) {
                    int cap = x < 3 || x >= 6;
                    c = (rmgui_color_t){(uint8_t)(cap ? 40 : 70+y*12),
                        (uint8_t)(cap ? 71 : 170+y*12), (uint8_t)(cap ? 91 : 86+y*9),255};
                } else if (i == 2) {
                    c = y == 0 ? (rmgui_color_t){166,185,203,255} :
                                 (rmgui_color_t){229,237,244,255};
                } else if (i == 3) {
                    int dark = x == 0 || y == 0 || (x == 8 && y >= 8) || (y == 8 && x >= 8);
                    c = dark ? (rmgui_color_t){113,140,159,255} :
                               (rmgui_color_t){201,218,226,255};
                } else {
                    c = (x+y)%16 < 8 ? (rmgui_color_t){213,65,71,255} :
                                      (rmgui_color_t){255,239,223,255};
                }
                p[0] = c.r; p[1] = c.g; p[2] = c.b; p[3] = c.a;
            }
        }
    }
    sk.entered = 1;
    return 0;
}

static int skin_build(int parent)
{
    rmgui_layout_node_t viewport = node_new(node_id(TAG_TOPIC_SKINFILL, SKIN_VIEWPORT),
                                            RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_layout_node_t row = node_new(node_id(TAG_TOPIC_SKINFILL, SKIN_BODY),
                                       RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_scroll_t scroll = {0};
    size_t body;
    if (skin_sheets() != 0)
        return -1;
    if (add_paragraph(parent,
        "Borrowed RGBA sheets, nearest sampling and straight-over tint. "
        "Button width cycles; stripe origin advances on the showcase clock.", -1, 1, 0, 0) != 0)
        return -1;
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &sk.scroll) != 0)
        return -1;
    viewport.scroll = sk.scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    row.gap = dpx(12);
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (exhibit_node(&viewport, parent, SKIN_VIEWPORT, &sk.viewport) != 0 ||
        node_append(&row, (int)sk.viewport, &body) != 0)
        return -1;
    for (int i = 0; i < SKIN_CELLS; ++i) {
        rmgui_layout_node_t group = node_new(node_id(TAG_TOPIC_SKINFILL, SKIN_GROUP+(unsigned)i),
                                             RMGUI_LAYOUT_NODE_KIND_VBOX);
        rmgui_layout_node_t canvas = node_new(node_id(TAG_TOPIC_SKINFILL, (unsigned)i),
                                              RMGUI_LAYOUT_NODE_KIND_FIXED);
        size_t column;
        group.preferred_w = dpx(272);
        group.gap = dpx(4);
        group.align = RMGUI_LAYOUT_ALIGN_STRETCH;
        canvas.preferred_h = dpx(144);
        if (node_append(&group, (int)body, &column) != 0 ||
            add_paragraph((int)column, LABELS[i], -1, 0, dpx(272), 0) != 0 ||
            exhibit_node(&canvas, (int)column, i, &sk.nodes[i]) != 0)
            return -1;
    }
    return 0;
}

static void skin_paint(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t box, clip;
    rmgui_nine_patch_t patch = {{5,5,5,5},0,0,0};
    char readout[112];
    int result, origin = 0;
    (void)index;
    if (cell == SKIN_VIEWPORT) {
        rmgui_style_resolved_t rs;
        if (resolve(RMGUI_STYLE_CLASS_SCROLLBAR, RMGUI_STYLE_STATE_NORMAL, &rs) == 0 &&
            rs.skin != NULL)
            showcase_rmgui_scroll_paint_styled(target, prepare, rmgui_layout_scroll_state(&g.kernel, sk.scroll),
                                      node->clip, &rs);
        else
            ((void)SHOW(rmgui_scroll_paint), showcase_rmgui_scroll_paint)(target, prepare,rmgui_layout_scroll_state(&g.kernel,sk.scroll),node->clip);
        return;
    }
    if (cell < 0 || cell >= SKIN_CELLS || !sk.entered)
        return;
    clip = rmgui_rect_intersect(node->rect, node->clip);
    box = (rmgui_rect_t){node->rect.x+dpx(6),node->rect.y+dpx(6),
                         node->rect.w-dpx(12),dpx(100)};
    showcase_rmgui_draw_fill_rect(target, prepare, rmgui_rect_intersect(box, clip), g.style.colors.border);
    rmgui_fb_t *sheet = &sk.sheets[cell];
    rmgui_rect_t src = {0,0,sheet->width,sheet->height};
    if (cell == 0) {
        box.w = box.w * (int)(50 + (g.clock_ms / 700 % 4) * 15) / 100;
        box.h = dpx(48 + (int)(g.clock_ms / 700 % 4) * 12);
        result = ((void)SHOW(rmgui_draw_nine_patch), showcase_rmgui_draw_nine_patch)(target, prepare,clip,box,sheet,src,&patch,g.scale_percent,WHITE);
    } else if (cell == 1) {
        patch.insets = (rmgui_nine_insets_t){3,0,3,0};
        box.h = dpx(36);
        result = ((void)SHOW(rmgui_draw_nine_patch), showcase_rmgui_draw_nine_patch)(target, prepare,clip,box,sheet,src,&patch,g.scale_percent,WHITE);
    } else if (cell == 3) {
        patch.insets = (rmgui_nine_insets_t){2,2,2,2};
        patch.tile_edges = 1;
        patch.skip_center = 1;
        result = ((void)SHOW(rmgui_draw_tile), showcase_rmgui_draw_tile)(target, prepare,clip,box,sheet,src,0,0,g.scale_percent,WHITE);
        if (result == 0)
            result = ((void)SHOW(rmgui_draw_nine_patch), showcase_rmgui_draw_nine_patch)(target, prepare,clip,box,sheet,src,&patch,g.scale_percent,
                                                (rmgui_color_t){220,244,255,255});
    } else {
        if (cell == 4) origin = dpx((int)(g.clock_ms / 80 % 16));
        result = ((void)SHOW(rmgui_draw_tile), showcase_rmgui_draw_tile)(target, prepare,clip,box,sheet,src,origin,0,g.scale_percent,WHITE);
    }
    int x = box.x + box.w / 2, y = box.y + box.h / 2;
    unsigned r = 0, green = 0, b = 0;
    if (x >= 0 && y >= 0 && x < g.fb.width && y < g.fb.height &&
        x >= clip.x && y >= clip.y && (int64_t)x < (int64_t)clip.x + clip.w &&
        (int64_t)y < (int64_t)clip.y + clip.h) {
        if (!prepare && target->kind == RMGUI_TARGET_CPU) {
            const uint8_t *p = skin_pixel(target->destination.cpu, x, y);
            r = p[0]; green = p[1]; b = p[2];
        } else {
            unsigned char pixel[4] = {g.style.colors.border.r, g.style.colors.border.g,
                                      g.style.colors.border.b, g.style.colors.border.a};
            rmgui_fb_t fixture = {1, 1, pixel};
            rmgui_rect_t local = {box.x - x, box.y - y, box.w, box.h};
            rmgui_rect_t one = {0, 0, 1, 1};
            if (cell == 0 || cell == 1)
                (void)rmgui_draw_nine_patch(&fixture, one, local, sheet, src, &patch,
                                           g.scale_percent, WHITE);
            else {
                (void)rmgui_draw_tile(&fixture, one, local, sheet, src, origin - x, -y,
                                     g.scale_percent, WHITE);
                if (cell == 3)
                    (void)rmgui_draw_nine_patch(&fixture, one, local, sheet, src, &patch,
                        g.scale_percent, (rmgui_color_t){220,244,255,255});
            }
            r = pixel[0]; green = pixel[1]; b = pixel[2];
        }
    }
    (void)snprintf(readout,sizeof readout,"%d%% w=%d x=%d #%02x%02x%02x rc=%d",
        g.scale_percent,box.w,origin,r,green,b,result);
    showcase_rmgui_paint_text(target, prepare,&g.font,node->rect,clip,node->rect.x+dpx(4),
                     node->rect.y+dpx(116),readout,strlen(readout),body_px(),g.style.colors.text_muted);
}

static int skin_hotspots(void)
{
    for (int i = 0; i < SKIN_CELLS; ++i) {
        const rmgui_layout_snapshot_node_t *node = rmgui_layout_snapshot_node(&g.kernel,sk.nodes[i]);
        if (node != NULL && node->visible && push_hotspot("skin-fill",LABELS[i],g.page,
            rmgui_rect_intersect(node->rect,node->clip)) != 0)
            return -1;
    }
    return 0;
}

static int skin_event(size_t index, int cell, const rmgui_input_t *in)
{
    (void)index;
    if (in != NULL && (cell == SKIN_VIEWPORT || in->kind == RMGUI_INPUT_KIND_WHEEL)) {
        rmgui_input_result_t result = rmgui_scroll_input(
            rmgui_layout_scroll_state(&g.kernel,sk.scroll),in);
        note_result("skin-fill-scroll",result);
        return result.consumed;
    }
    return 0;
}

static unsigned skin_advance(uint16_t dt_ms)
{
    (void)dt_ms;
    unsigned stripe = 80u - g.clock_ms % 80u;
    unsigned size = 700u - g.clock_ms % 700u;
    return sk.entered ? (stripe < size ? stripe : size) : 0;
}

const page_hooks_t SKINFILL_TOPIC = {skin_build,skin_paint,skin_event,skin_hotspots,
                                     skin_leave,skin_advance,NULL,NULL};
