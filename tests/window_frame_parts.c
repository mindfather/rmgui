/* Window caption geometry, activation, procedural pixels and shadow ordering. */
#include "rmgui/rmgui.h"
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LEGACY (RMGUI_WINDOW_FRAME_CLOSE | RMGUI_WINDOW_FRAME_MINIMIZE | RMGUI_WINDOW_FRAME_RESIZABLE)
static uint32_t digest = 2166136261u;
static const rmgui_color_t BG = {43, 71, 107, 255};
static const rmgui_rect_t CLIP = {0, 0, 900, 600};
static rmgui_font_t font;
static rmgui_style_snapshot_t style;
static rmgui_fb_t actual, expected;

static void hash(const void *data, size_t n)
{
    const unsigned char *p = data;
    while (n--) digest = (digest ^ *p++) * 16777619u;
}
static int equal_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
static void rect(rmgui_rect_t a, int x, int y, int w, int h)
{
    assert(equal_rect(a, (rmgui_rect_t){x, y, w, h}));
}
static unsigned char *pixel(rmgui_fb_t *fb, int x, int y)
{
    return fb->pixels + 4 * ((size_t)y * (size_t)fb->width + (size_t)x);
}
static void reset(void)
{
    rmgui_fb_clear(&actual, BG);
    rmgui_fb_clear(&expected, BG);
}
static void same(void)
{
    assert(memcmp(actual.pixels, expected.pixels, 900u * 600u * 4u) == 0);
    hash(actual.pixels, 900u * 600u * 4u);
}
static rmgui_style_resolved_t resolve(int scale, unsigned states)
{
    rmgui_style_resolved_t rs;
    assert(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_WINDOW,
        (rmgui_style_states_t)states, 14 * scale / 100, scale, &rs) == 0);
    return rs;
}
static rmgui_window_frame_window_t arrange(rmgui_style_resolved_t *rs, unsigned flags, int max)
{
    rmgui_window_frame_window_t w;
    assert(rmgui_window_frame_arrange(rs, (rmgui_rect_t){50, 50, 700, 400}, 100,
                                     flags, max, &w) == 0);
    return w;
}
static rmgui_input_result_t pointer(rmgui_window_frame_t *s,
    const rmgui_window_frame_window_t *w, rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = kind; in.u.pointer.x = x; in.u.pointer.y = y;
    return rmgui_window_frame_input(s, w, &in);
}
static void bevel(rmgui_rect_t r, rmgui_color_t light, rmgui_color_t dark)
{
    light.a = dark.a = 255;
    rmgui_draw_hline(&expected, r.x, r.y, r.w, light);
    rmgui_draw_hline(&expected, r.x, r.y + r.h - 1, r.w, dark);
    rmgui_draw_vline(&expected, r.x, r.y + 1, r.h - 2, light);
    rmgui_draw_vline(&expected, r.x + r.w - 1, r.y + 1, r.h - 2, dark);
}
static void legacy_pixels(const rmgui_style_resolved_t *rs,
                          const rmgui_window_frame_window_t *w)
{
    rmgui_draw_vgrad_stop_t stops[3] = {{0, rs->title_highlight},
        {1, rs->title_top}, {w->title.h - 1, rs->title_bottom}};
    rmgui_rect_t c = w->close_button, m = w->minimize_face;
    rmgui_color_t ink = rs->text, face = rs->title_button;
    ink.a = face.a = 255;
    bevel(w->frame, rs->border, rs->border);
    bevel(w->frame_inner, rs->inner_border, rs->inner_border);
    rmgui_draw_vgrad(&expected, w->title, stops, 3);
    rmgui_fb_fill_rect(&expected, w->close_face, face);
    bevel(c, rs->bevel_light, rs->bevel_dark);
    rmgui_draw_line(&expected, c.x + c.w / 4, c.y + c.h / 4,
        c.x + 3 * c.w / 4, c.y + 3 * c.h / 4, ink);
    rmgui_draw_line(&expected, c.x + 3 * c.w / 4, c.y + c.h / 4,
        c.x + c.w / 4, c.y + 3 * c.h / 4, ink);
    rmgui_fb_fill_rect(&expected, m, face);
    bevel(w->minimize_button, rs->bevel_light, rs->bevel_dark);
    rmgui_draw_hline(&expected, m.x + m.w / 4, m.y + 3 * m.h / 4,
        3 * m.w / 4 - m.w / 4 + 1, ink);
}
static void legacy(int scale)
{
    rmgui_style_resolved_t rs = resolve(scale, 0);
    rmgui_window_frame_window_t w, long_title;
    int top = 50 + rs.border_width + (rs.min_height - rs.line_height) / 2;
    int x = 750 - rs.border_width - rs.title_button_margin_right - rs.title_button_size;
    assert(rmgui_window_frame_arrange(&rs, (rmgui_rect_t){50, 50, 700, 400}, scale,
                                     LEGACY, 0, &w) == 0);
    rect(w.close_button, x, top, rs.title_button_size, rs.title_button_size);
    rect(w.minimize_button, x - rs.title_button_size - rs.title_button_gap,
         top, rs.title_button_size, rs.title_button_size);
    rect(w.title, 50 + rs.border_width, 50 + rs.border_width,
         700 - 2 * rs.border_width, rs.min_height);
    assert(w.title_label.x == 400 - scale / 2);
    assert(rmgui_window_frame_arrange(&rs, w.frame, 5000, LEGACY, 0, &long_title) == 0);
    assert(long_title.title_label.x == w.title.x);
    assert(long_title.title_label.x + long_title.title_label.w == w.minimize_button.x);
    reset();
    legacy_pixels(&rs, &w);
    rmgui_window_frame_paint(&actual, NULL, &rs, &w, CLIP, NULL, NULL);
    same();
    /* Whole title uses the font at exactly the arranged baseline. */
    reset();
    legacy_pixels(&rs, &w);
    rmgui_font_draw(&font, &expected, w.title, w.title_label.x, w.title_label.y,
                    "Notes", 5, rs.font_px, rs.text);
    rmgui_window_frame_paint(&actual, &font, &rs, &w, CLIP, "Notes", NULL);
    same();
    assert(rmgui_window_frame_shadow_bounds(&rs, &w).w == 0);
    rmgui_window_frame_paint_shadow(&actual, &rs, &w, CLIP);
    same();
    {
        char text[256];
        int dots, prefix;
        size_t take;
        rmgui_rect_t cut = long_title.title;
        memset(text,'W',sizeof text-1);
        text[sizeof text-1] = '\0';
        dots = rmgui_font_measure(&font,"...",3,rs.font_px);
        take = rmgui_font_fit(&font,text,strlen(text),rs.font_px,
                              long_title.title_label.w-dots);
        prefix = rmgui_font_measure(&font,text,take,rs.font_px);
        reset();
        legacy_pixels(&rs,&long_title);
        cut.w = long_title.title_label.x + prefix - cut.x;
        rmgui_font_draw(&font,&expected,cut,long_title.title_label.x,
            long_title.title_label.y,text,strlen(text),rs.font_px,rs.text);
        cut.w = long_title.title_label.w;
        rmgui_font_draw(&font,&expected,cut,long_title.title_label.x+prefix,
            long_title.title_label.y,"...",3,rs.font_px,rs.text);
        rmgui_window_frame_paint(&actual,&font,&rs,&long_title,CLIP,text,NULL);
        same();
    }
}
static void layouts(int scale)
{
    static const unsigned order[6][3] = {{1,2,8},{1,8,2},{2,8,1},{2,1,8},{8,2,1},{8,1,2}};
    rmgui_style_resolved_t rs = resolve(scale, 0);
    unsigned mask;
    int side, o;
    rs.close_size = 12 * scale / 100;
    rs.minimize_size = 16 * scale / 100;
    rs.maximize_size = 20 * scale / 100;
    rs.close_gap = 1 * scale / 100;
    rs.minimize_gap = 3 * scale / 100;
    rs.maximize_gap = 5 * scale / 100;
    for (side = 0; side < 2; ++side) for (o = 0; o < 6; ++o) {
        rs.controls_side = side; rs.controls_order = o;
        for (mask = 0; mask <= RMGUI_WINDOW_FRAME_FLAGS_ALL; ++mask) {
            rmgui_window_frame_window_t w = arrange(&rs, mask, 0);
            rmgui_rect_t buttons[3] = {w.close_button,w.minimize_button,w.maximize_button};
            int sizes[3] = {rs.close_size,rs.minimize_size,rs.maximize_size};
            int gaps[3] = {rs.close_gap,rs.minimize_gap,rs.maximize_gap};
            int x = side ? 50 + rs.border_width + rs.title_button_margin_right :
                           750 - rs.border_width - rs.title_button_margin_right;
            int gap = 0, i;
            for (i = 0; i < 3; ++i) {
                unsigned bit = order[o][i];
                int index = bit == 1 ? 0 : bit == 2 ? 1 : 2;
                rmgui_rect_t b = buttons[index];
                rmgui_window_frame_t s = {0};
                if (!(mask & bit)) { assert(b.w == 0); continue; }
                x += side ? gap : -gap - sizes[index];
                assert(b.x == x && b.w == sizes[index] && b.h == sizes[index]);
                assert(rmgui_window_frame_part_at(&w,b.x,b.y) == RMGUI_WINDOW_FRAME_PART_NONE);
                (void)pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_MOVE,b.x,b.y);
                assert(s.hover == index + 1);
                (void)pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_MOVE,b.x+b.w,b.y+b.h);
                assert(s.hover != index + 1);
                if (side) x += sizes[index];
                gap = gaps[index];
            }
            {
                rmgui_size_t size = rmgui_window_frame_measure(&rs, 100,
                                                              (rmgui_size_t){80,60}, mask);
                rmgui_window_frame_window_t min;
                assert(rmgui_window_frame_arrange(&rs,(rmgui_rect_t){0,0,size.w,size.h},
                    100,mask,0,&min) == 0);
                assert(min.content.w >= 80 && min.content.h >= 60 && min.title_label.w == 100);
            }
            assert(!!w.resize_lt.w == !!(mask & RMGUI_WINDOW_FRAME_RESIZABLE));
        }
    }
    rs.controls_side = 1; rs.controls_order = 0; rs.title_alignment = 1;
    {
        rmgui_window_frame_window_t w = arrange(&rs,RMGUI_WINDOW_FRAME_FLAGS_ALL,0);
        rmgui_window_frame_window_t max = arrange(&rs,RMGUI_WINDOW_FRAME_FLAGS_ALL,1);
        assert(w.title_label.x == w.control_group.x + w.control_group.w);
        assert(equal_rect(w.maximize_button,max.maximize_button));
        assert(!max.resize_lt.w);
        assert(rmgui_window_frame_part_at(&max,60,60) == RMGUI_WINDOW_FRAME_PART_NONE);
    }
}
/* title-button-alignment 1 centres the band of the style's tallest control in
 * the title bar, insets the group from the control-side edge by the same
 * distance plus the margin, and ends the title's free interval at the group.
 * sized 1 omits the tallest control, which still sets the band; sized 2 is
 * taller than the bar and sits at its top. */
static void centred(int scale)
{
    rmgui_style_resolved_t rs = resolve(scale, 0);
    int side, sized;
    rs.title_button_alignment = 1;
    for (sized = 0; sized < 3; ++sized) for (side = 0; side < 2; ++side) {
        rmgui_window_frame_window_t w, long_title, min;
        rmgui_size_t size;
        rmgui_rect_t g;
        int band = rs.title_button_size, inset;
        rs.controls_side = side;
        if (sized == 1) {
            rs.close_size = 12 * scale / 100;
            rs.minimize_size = 16 * scale / 100;
            rs.maximize_size = band = 20 * scale / 100;
        } else if (sized == 2) {
            rs.close_size = rs.minimize_size = rs.maximize_size = band = rs.min_height + 4;
        }
        inset = band > rs.min_height ? 0 : (rs.min_height - band) / 2;
        w = arrange(&rs, LEGACY, 0);
        g = w.control_group;
        assert(g.y == w.title.y + inset && w.close_button.y == g.y);
        if (side)
            assert(g.x == w.title.x + inset + rs.title_button_margin_right);
        else
            assert(g.x + g.w == w.title.x + w.title.w - inset - rs.title_button_margin_right);
        assert(rmgui_window_frame_arrange(&rs, w.frame, 5000, LEGACY, 0, &long_title) == 0);
        if (side)
            assert(long_title.title_label.x == g.x + g.w);
        else
            assert(long_title.title_label.x + long_title.title_label.w == g.x);
        size = rmgui_window_frame_measure(&rs, 100, (rmgui_size_t){80, 60}, LEGACY);
        assert(rmgui_window_frame_arrange(&rs, (rmgui_rect_t){0, 0, size.w, size.h},
                                         100, LEGACY, 0, &min) == 0);
        assert(min.content.w >= 80 && min.content.h >= 60 && min.title_label.w == 100);
    }
}
static void activation(void)
{
    rmgui_style_resolved_t rs = resolve(100,0);
    rmgui_window_frame_window_t w = arrange(&rs,RMGUI_WINDOW_FRAME_FLAGS_ALL,0);
    rmgui_window_frame_t s = {0};
    rmgui_input_result_t r;
    int x = w.maximize_button.x, y = w.maximize_button.y;
    r = pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_PRESS,x,y);
    assert(r.captured && r.consumed);
    r = pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_RELEASE,x,y);
    assert(r.kind == RMGUI_INPUT_RESULT_ACTION && r.value == RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE);
    w.maximized = 1;
    r = pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_PRESS,x,y);
    assert(r.captured);
    r = pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_RELEASE,x,y);
    assert(r.value == RMGUI_WINDOW_FRAME_CONTROL_RESTORE);
    s.states = RMGUI_STYLE_STATE_INACTIVE;
    assert(rmgui_window_frame_activate(&s,&w,RMGUI_WINDOW_FRAME_CONTROL_MAXIMIZE).value == RMGUI_WINDOW_FRAME_CONTROL_RESTORE);
    s.states = RMGUI_STYLE_STATE_DISABLED;
    r = rmgui_window_frame_activate(&s,&w,RMGUI_WINDOW_FRAME_CONTROL_CLOSE);
    assert(r.kind == RMGUI_INPUT_RESULT_REFUSED && r.consumed && !r.captured);
    s.states = 0;
    w = arrange(&rs,RMGUI_WINDOW_FRAME_MAXIMIZABLE,0);
    r = pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_PRESS,w.maximize_button.x,w.maximize_button.y);
    assert(r.kind == RMGUI_INPUT_RESULT_REFUSED && !r.captured);
    w = arrange(&rs,RMGUI_WINDOW_FRAME_FLAGS_ALL,0);
    (void)pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_PRESS,w.close_button.x,w.close_button.y);
    w = arrange(&rs,RMGUI_WINDOW_FRAME_MINIMIZE,0);
    r = pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_RELEASE,w.minimize_button.x,w.minimize_button.y);
    assert(r.kind == RMGUI_INPUT_RESULT_NONE && !r.captured);
    assert(rmgui_window_frame_activate(NULL,&w,RMGUI_WINDOW_FRAME_CONTROL_CLOSE).kind == RMGUI_INPUT_RESULT_NONE);
    assert(rmgui_window_frame_activate(NULL,&w,RMGUI_WINDOW_FRAME_CONTROL_NONE).kind == RMGUI_INPUT_RESULT_NONE);
    assert(rmgui_window_frame_activate(NULL,NULL,RMGUI_WINDOW_FRAME_CONTROL_CLOSE).kind == RMGUI_INPUT_RESULT_NONE);
    {
        rmgui_input_t key = {0};
        key.kind = RMGUI_INPUT_KIND_KEY;
        key.u.key.key = RMGUI_INPUT_KEY_ENTER;
        r = rmgui_window_frame_input(&s,&w,&key);
        assert(!r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE);
        key.u.key.key = RMGUI_INPUT_KEY_SPACE;
        r = rmgui_window_frame_input(&s,&w,&key);
        assert(!r.consumed && r.kind == RMGUI_INPUT_RESULT_NONE);
    }
    {
        rmgui_window_frame_window_t before = w;
        assert(rmgui_window_frame_arrange(&rs,w.frame,100,16,0,&w) == -1);
        assert(memcmp(&w,&before,sizeof w) == 0);
        assert(rmgui_window_frame_arrange(&rs,w.frame,100,LEGACY,1,&w) == -1);
        assert(memcmp(&w,&before,sizeof w) == 0);
    }
}
static void painting(void)
{
    rmgui_style_resolved_t rs = resolve(100,0);
    rmgui_window_frame_window_t w = arrange(&rs,RMGUI_WINDOW_FRAME_FLAGS_ALL,0);
    rmgui_window_frame_t s = {0};
    int x,y;
    rs.shadow = (rmgui_color_t){7,13,19,128};
    rs.shadow_offset_x = 8; rs.shadow_offset_y = 9; rs.shadow_inset = 2;
    rs.shadow_blur = 4; rs.shadow_radius = 7;
    rect(rmgui_window_frame_shadow_bounds(&rs,&w),56,57,704,404);
    reset();
    rmgui_draw_fill_rounded(&expected,(rmgui_rect_t){60,61,696,396},7,rs.shadow);
    assert(rmgui_draw_glow_rounded(&expected,CLIP,(rmgui_rect_t){60,61,696,396},
        (rmgui_corner_radii_t){7,7,7,7},4,rs.shadow,RMGUI_DRAW_MODE_OVER) == 0);
    rmgui_window_frame_paint_shadow(&actual,&rs,&w,CLIP);
    same();
    rmgui_fb_clear(&actual,BG);
    rmgui_window_frame_paint_shadow(&actual,&rs,&w,(rmgui_rect_t){58,59,13,11});
    for(y=0;y<600;++y) for(x=0;x<900;++x) {
        const void *want = x>=58 && x<71 && y>=59 && y<70 ?
            (const void *)pixel(&expected,x,y) : (const void *)&BG;
        assert(memcmp(pixel(&actual,x,y),want,4)==0);
    }
    rmgui_window_frame_paint_shadow(&actual,&rs,&w,CLIP);
    /* A host body occludes the shadow's interior before chrome paints. */
    rmgui_fb_fill_rect(&actual,w.frame,BG);
    assert(memcmp(pixel(&actual,400,300),&BG,4) == 0);
    reset();
    rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,NULL);
    for(y=0;y<600;++y) for(x=0;x<900;++x)
        if(x<50 || x>=750 || y<50 || y>=450)
            assert(memcmp(pixel(&actual,x,y),&BG,4)==0);
    (void)pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_MOVE,
                  w.minimize_button.x+w.minimize_button.w,w.minimize_button.y);
    assert(s.group_hover && s.hover == RMGUI_WINDOW_FRAME_CONTROL_NONE);
    (void)pointer(&s,&w,RMGUI_INPUT_KIND_POINTER_MOVE,w.frame.x,w.frame.y);
    assert(!s.group_hover);
    rs.glyph_hover_only = 1;
    reset();
    rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
    s.group_hover = 1;
    rmgui_window_frame_paint(&expected,NULL,&rs,&w,CLIP,NULL,&s);
    assert(memcmp(actual.pixels,expected.pixels,900u*600u*4u)!=0);
    rs.states = RMGUI_STYLE_STATE_FOCUSED;
    rmgui_fb_clear(&actual,BG);
    s.group_hover = 0;
    rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
    same();
    rs = resolve(100,0);
    rs.title_button_hover = (rmgui_color_t){101,1,2,255};
    rs.title_button_pressed = (rmgui_color_t){102,1,2,255};
    rs.title_button_disabled = (rmgui_color_t){103,1,2,255};
    rs.title_button_inactive = (rmgui_color_t){104,1,2,255};
    s.hover = RMGUI_WINDOW_FRAME_CONTROL_CLOSE;
    reset(); rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
    assert(pixel(&actual,w.close_face.x,w.close_face.y)[0] == 101);
    s.pressed = s.hover; s.capture = 1;
    reset(); rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
    assert(pixel(&actual,w.close_face.x,w.close_face.y)[0] == 102);
    rs.states = RMGUI_STYLE_STATE_DISABLED;
    reset(); rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
    assert(pixel(&actual,w.close_face.x,w.close_face.y)[0] == 103);
    rs.states = RMGUI_STYLE_STATE_INACTIVE; memset(&s,0,sizeof s);
    reset(); rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
    assert(pixel(&actual,w.close_face.x,w.close_face.y)[0] == 104);
    hash(actual.pixels,900u*600u*4u);
}
static void skins(void)
{
    unsigned char pixels[16] = {11,21,31,255, 51,61,71,255,
                                91,101,111,255, 0,0,0,0};
    rmgui_fb_t sheet = {0};
    rmgui_skin_t entries[4];
    rmgui_skin_bound_t bound[4];
    rmgui_skin_binding_t binding;
    rmgui_skin_set_t set = {entries,4};
    rmgui_skin_image_t image = {"caption",&sheet};
    rmgui_style_resolved_t rs = resolve(100,0);
    rmgui_window_frame_window_t w = arrange(&rs,RMGUI_WINDOW_FRAME_FLAGS_ALL,0);
    rmgui_window_frame_t s = {0};
    char error[128];
    int i;
    sheet.pixels = pixels; sheet.width = 4; sheet.height = 1;
    memset(entries,0,sizeof entries);
    for (i=0;i<4;++i) {
        entries[i].sheet = "caption";
        entries[i].source = (rmgui_rect_t){i,0,1,1};
        entries[i].tier_percent = 100;
        entries[i].target = RMGUI_SKIN_TARGET_WINDOW;
        entries[i].part = i == 3 ? RMGUI_SKIN_PART_CLOSE_GLYPH : RMGUI_SKIN_PART_CLOSE;
        entries[i].mode = RMGUI_SKIN_TILE;
    }
    entries[1].states = RMGUI_STYLE_STATE_HOVER;
    entries[2].states = RMGUI_STYLE_STATE_PRESSED;
    assert(rmgui_skin_bind(&set,&image,1,bound,4,&binding,error,sizeof error)==0);
    rs.skin = &binding;
    rs.skin_colors = &style.colors;
    for (i=0;i<3;++i) {
        s.hover = i ? RMGUI_WINDOW_FRAME_CONTROL_CLOSE : RMGUI_WINDOW_FRAME_CONTROL_NONE;
        s.pressed = i == 2 ? RMGUI_WINDOW_FRAME_CONTROL_CLOSE : RMGUI_WINDOW_FRAME_CONTROL_NONE;
        s.capture = i == 2;
        reset();
        rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
        assert(memcmp(pixel(&actual,w.close_face.x,w.close_face.y),pixels+4*i,4)==0);
        hash(actual.pixels,900u*600u*4u);
    }
    /* No disabled art exists: normal art must not inherit into that state. */
    rs.states = RMGUI_STYLE_STATE_DISABLED;
    reset();
    rmgui_window_frame_paint(&actual,NULL,&rs,&w,CLIP,NULL,&s);
    rs.skin = NULL;
    rmgui_window_frame_paint(&expected,NULL,&rs,&w,CLIP,NULL,&s);
    same();
    assert(pixels[0] == 11 && pixels[15] == 0);
}

int main(int argc, char **argv)
{
    int quiet = argc == 3 && (strcmp(argv[1],"--digest") == 0 ||
                             strcmp(argv[2],"--digest") == 0);
    FILE *fp;
    unsigned char *bytes;
    long length;
    assert(argc == 2 || quiet);
    fp = fopen(argv[argc == 3 && strcmp(argv[1],"--digest") == 0 ? 2 : 1], "rb");
    assert(fp && fseek(fp,0,SEEK_END) == 0);
    length = ftell(fp);
    assert(length > 0 && fseek(fp,0,SEEK_SET) == 0);
    bytes = malloc((size_t)length);
    assert(bytes && fread(bytes,1,(size_t)length,fp) == (size_t)length);
    assert(fclose(fp) == 0);
    assert(rmgui_font_init(&font,bytes,(size_t)length) == 0);
    assert(rmgui_fb_alloc(&actual,900,600) == 0);
    assert(rmgui_fb_alloc(&expected,900,600) == 0);
    style = *rmgui_style_builtin();
    legacy(100); legacy(200);
    layouts(100); layouts(200);
    centred(100); centred(200);
    activation(); painting(); skins();
    rmgui_fb_free(&actual); rmgui_fb_free(&expected); rmgui_font_fini(&font);
    free(bytes);
    if (quiet) printf("digest=%08lx\n",(unsigned long)digest);
    else puts("window_frame_parts: legacy pixels, caption layouts, activation and shadows PASS");
    return 0;
}
