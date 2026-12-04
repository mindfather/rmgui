#include "native_controls.h"
#include "draw_target.h"
#include "target_composite.h"
#include "target_effects.h"
#include "target_font.h"
#include "target_layer.h"
#include "skin.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PIXELS NATIVE_FIXTURE_MAX_PIXELS
#define BYTES (PIXELS * 4)
#define Q 65536

typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[256];
    rmgui_draw_resource_t resources[32];
    union { max_align_t alignment; unsigned char bytes[131072]; } payload;
} recording;

static rmgui_target_t record_begin(recording *r, int w, int h)
{
    memset(r, 0, sizeof *r);
    r->stream.commands = r->commands;
    r->stream.command_capacity = 256;
    r->stream.resources = r->resources;
    r->stream.resource_capacity = 32;
    r->stream.payload = r->payload.bytes;
    r->stream.payload_capacity = sizeof r->payload.bytes;
    return rmgui_target_record(&r->stream, w, h);
}

static rmgui_rect_t fixture_clip(const native_fixture *f, int fault)
{
    int s = f->scale;
    rmgui_rect_t clip = {0, 0, f->reference.width, f->reference.height};
    if (f->op == NATIVE_NINE)
        clip = (rmgui_rect_t){12*s, 10*s, 36*s, 34*s};
    if (f->variant == 1)
        clip = rmgui_rect_intersect(clip, (rmgui_rect_t){17*s, 13*s, 29*s, 27*s});
    if (f->variant == 2)
        clip = rmgui_rect_intersect(clip, (rmgui_rect_t){21*s, 17*s, 23*s, 21*s});
    if (fault == NATIVE_SHIFT_CLIP) ++clip.x;
    return clip;
}

static int contains(rmgui_rect_t r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x+r.w && y < r.y+r.h;
}

static int rounded_contains(rmgui_rect_t rect, int64_t x, int64_t y)
{
    return rect.w>0 && rect.h>0 && x>=rect.x && y>=rect.y &&
        x<(int64_t)rect.x+rect.w && y<(int64_t)rect.y+rect.h;
}

static double rounded_distance(rmgui_rect_t rect, double radius,
    int64_t x, int64_t y, int *corner)
{
    double px=(double)x+.5,py=(double)y+.5;
    double cx=rect.x+rect.w/2.0,cy=rect.y+rect.h/2.0;
    double dx=px<cx ? rect.x+radius+.5-px :
        px-((double)rect.x+rect.w-radius-.5);
    double dy=py<cy ? rect.y+radius+.5-py :
        py-((double)rect.y+rect.h-radius-.5);
    if (corner) *corner=dx>0 && dy>0;
    return hypot(fmax(dx,0),fmax(dy,0))-radius;
}

static double rounded_coverage(rmgui_rect_t rect, double radius,
    int height, int64_t x, int64_t y)
{
    int corner;
    if (!rounded_contains(rect,x,y)) return 0;
    if (radius<=0) return 1;
    double distance=rounded_distance(rect,radius,x,y,&corner);
    if (!corner) return 1;
    int64_t left=x-(x%2+2)%2;
    int64_t gl_y=(int64_t)height-1-y;
    int64_t lower=gl_y-(gl_y%2+2)%2;
    int64_t top=(int64_t)height-2-lower;
    double dx=rounded_distance(rect,radius,left+1,y,NULL)-
        rounded_distance(rect,radius,left,y,NULL);
    double dy=rounded_distance(rect,radius,x,top+1,NULL)-
        rounded_distance(rect,radius,x,top,NULL);
    return fmin(1,fmax(0,.5-distance/fmax(hypot(dx,dy),.0001)));
}

static int rounded_overlap(const void *a, size_t a_size,
    const void *b, size_t b_size)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    if (!a || !b) return 0;
    return x<=y ? y-x<a_size : x-y<b_size;
}

int native_rounded_reference(rmgui_fb_t *destination, rmgui_rect_t rect,
    int radius, rmgui_rect_t clip, rmgui_color_t tint, uint8_t *coverage,
    uint8_t *regions)
{
    if (!destination || destination->width<0 || destination->height<0) return 0;
    size_t width=(size_t)destination->width,height=(size_t)destination->height;
    if (height && width>SIZE_MAX/height/4) return 0;
    size_t pixels=width*height,bytes=pixels*4;
    if (pixels && (!destination->pixels ||
        rounded_overlap(destination->pixels,bytes,coverage,pixels) ||
        rounded_overlap(destination->pixels,bytes,regions,pixels) ||
        rounded_overlap(coverage,pixels,regions,pixels))) return 0;
    double r=fmin(fmax(radius,0),fmin(rect.w,rect.h)/2.0);
    for (int y=0;y<destination->height;++y) for (int x=0;x<destination->width;++x) {
        size_t p=(size_t)y*width+(size_t)x;
        if (coverage) coverage[p]=0;
        if (!rounded_contains(clip,x,y)) {
            if (regions) regions[p]=NATIVE_REGION_LOCK|NATIVE_REGION_UNTOUCHED;
            continue;
        }
        double c=rounded_coverage(rect,r,destination->height,x,y);
        if (regions) {
            int edge=c>0 && c<1;
            for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx)
                if ((rounded_coverage(rect,r,destination->height,
                    (int64_t)x+dx,(int64_t)y+dy)>0)!=(c>0)) edge=1;
            regions[p]=(uint8_t)(edge ? NATIVE_REGION_EDGE : 0);
        }
        if (coverage) coverage[p]=(uint8_t)lround(255*c);
        if (c<=0) continue;
        double alpha=tint.a/255.0*c;
        uint8_t *out=destination->pixels+4*p;
        out[0]=(uint8_t)lround(tint.r*alpha+out[0]*(1-alpha));
        out[1]=(uint8_t)lround(tint.g*alpha+out[1]*(1-alpha));
        out[2]=(uint8_t)lround(tint.b*alpha+out[2]*(1-alpha));
        out[3]=(uint8_t)lround(255*alpha+out[3]*(1-alpha));
    }
    return 1;
}

static int font_open(rmgui_font_t *font, unsigned char **bytes)
{
    FILE *file = fopen("assets/fonts/NotoSans-Regular.ttf", "rb");
    long length;
    int ok;
    *bytes = NULL;
    if (file == NULL) return 0;
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) <= 0 ||
        length > 16*1024*1024 || fseek(file, 0, SEEK_SET) != 0) {
        (void)fclose(file);
        return 0;
    }
    *bytes = malloc((size_t)length);
    ok = *bytes != NULL && fread(*bytes, 1, (size_t)length, file) == (size_t)length;
    if (fclose(file) != 0) ok = 0;
    if (!ok || rmgui_font_init(font, *bytes, (size_t)length) != 0) {
        free(*bytes);
        *bytes = NULL;
        return 0;
    }
    return 1;
}

static void child_paint(rmgui_target_t *t, int s, int standalone, int opacity)
{
    rmgui_color_t a = {255, 31, 17, (uint8_t)(standalone ? 255 : 201)};
    rmgui_color_t b = {11, 37, 255, (uint8_t)(standalone ? 255 : 187)};
    a.a = (uint8_t)((a.a*opacity+127)/255);
    b.a = (uint8_t)((b.a*opacity+127)/255);
    rmgui_draw_fill_rect_to(t, (rmgui_rect_t){0, 0, 24*s, 25*s}, a);
    rmgui_draw_fill_rect_to(t, (rmgui_rect_t){10*s, 5*s, 22*s, 23*s}, b);
}

static int scene(const native_fixture *f, int fault, int standalone,
    rmgui_target_t *t, recording *child_record, unsigned char *child_pixels,
    rmgui_fb_t *source, rmgui_mask_t *mask, rmgui_font_t *font,
    rmgui_fb_t *capture)
{
    int s = f->scale;
    rmgui_rect_t all = {0, 0, t->width, t->height};
    rmgui_rect_t clip = fixture_clip(f, fault);
    rmgui_rect_t rect = {8*s, 8*s, 46*s, 38*s};
    rmgui_rect_t src = {1, 1, 16, 16};
    rmgui_color_t color = {239, 61, 173, (uint8_t)(standalone ? 255 : 181)};
    rmgui_color_t white = {255, 255, 255, 255};
    rmgui_corner_radii_t radii = {9*s, 5*s, 11*s, 7*s};
    rmgui_draw_point_t a = {17*s*Q+Q/4, 15*s*Q+Q/4};
    rmgui_draw_point_t b = {47*s*Q+Q/4, 37*s*Q+Q/2};
    rmgui_draw_point_t centre = {31*s*Q+Q/4, 27*s*Q+Q/2};
    rmgui_draw_point_t points[4] = {{12*s*Q+Q/4, 17*s*Q},
        {39*s*Q, 10*s*Q+Q/4}, {51*s*Q+Q/2, 34*s*Q},
        {23*s*Q, 44*s*Q+Q/4}};
    rmgui_gradient_stop_t stops[4] = {{0,{255,17,3,255}},
        {32767,{255,217,11,255}}, {32767,{7,29,255,255}},
        {65535,{19,255,73,255}}};
    rmgui_nine_patch_t patch = {{3, 4, 5, 3}, 1, 1, 0};
    if (fault == NATIVE_SHIFT_UV) ++src.x;
    switch (f->op) {
    case NATIVE_REPLACE: rmgui_fb_fill_rect_to(t, rect, color); break;
    case NATIVE_RECT: {
        rmgui_rect_t r[2] = {{9*s, 11*s, 33*s, 27*s}, {23*s, 18*s, 29*s, 26*s}};
        rmgui_color_t c[2] = {{255,0,13,173}, {0,29,255,197}};
        if (standalone) c[0].a = c[1].a = 255;
        for (int n = 0; n < 2; ++n) {
            int k = fault == NATIVE_SWAP_ORDER ? 1-n : n;
            rmgui_draw_fill_rect_to(t, r[k], c[k]);
        }
        break;
    }
    case NATIVE_PIXEL:
        for (int y = 12*s; y < 42*s; y += 3*s)
            for (int x = 12*s; x < 50*s; x += 3*s) rmgui_draw_pixel_to(t,x,y,color);
        break;
    case NATIVE_HLINE: rmgui_draw_hline_to(t, 7*s, 23*s, 49*s, color); break;
    case NATIVE_VLINE: rmgui_draw_vline_to(t, 29*s, 7*s, 43*s, color); break;
    case NATIVE_OUTLINE:
        rmgui_draw_rect_to(t, (rmgui_rect_t){22*s,18*s,19*s,17*s}, color); break;
    case NATIVE_ROUNDED:
        rmgui_draw_fill_rounded_to(t, (rmgui_rect_t){22*s,18*s,19*s,17*s}, 7*s, color); break;
    case NATIVE_LINE: {
        /* The LINE class is the Bresenham line: antialias OFF. */
        rmgui_antialias_t antialias = t->antialias;
        t->antialias = RMGUI_ANTIALIAS_OFF;
        rmgui_draw_line_to(t, 9*s, 12*s, 52*s, 41*s, color);
        t->antialias = antialias;
        break;
    }
    case NATIVE_VGRAD: {
        rmgui_draw_vgrad_stop_t v[3] = {{0,{255,11,7,255}},
            {18*s,{13,211,31,255}}, {37*s,{17,31,255,255}}};
        rmgui_draw_vgrad_to(t, rect, v, 3); break;
    }
    case NATIVE_AA_DISC:
        rmgui_draw_aa_disc_to(t, all, centre, 11*s*Q+Q/4, color, RMGUI_DRAW_MODE_OVER); break;
    case NATIVE_AA_RING:
        rmgui_draw_aa_ring_to(t, all, centre, 13*s*Q+Q/4, 8*s*Q+Q/2, color, RMGUI_DRAW_MODE_OVER); break;
    case NATIVE_AA_LINE:
        rmgui_draw_aa_line_to(t, all, a, b, 5*s*Q+Q/4, RMGUI_DRAW_CAP_ROUND, color, RMGUI_DRAW_MODE_OVER); break;
    case NATIVE_AA_POLYGON:
        rmgui_draw_aa_polygon_to(t, all, points, 4, color, RMGUI_DRAW_MODE_OVER); break;
    case NATIVE_BLIT: rmgui_fb_blit_to(t, source, 20*s, 16*s); break;
    case NATIVE_BLIT_SCALED: rmgui_fb_blit_scaled_to(t,source,12*s,10*s,2*s); break;
    case NATIVE_BLIT_STRETCH: rmgui_fb_blit_stretch_to(t, source, rect); break;
    case NATIVE_BLIT_FILTERED:
        rmgui_fb_blit_filtered_to(t, source, src, rect, all);
        rmgui_fb_blit_filtered_to(t, source, src, (rmgui_rect_t){27*s,23*s,6*s,6*s}, all);
        break;
    case NATIVE_BLIT_MASKED:
        rmgui_fb_blit_masked_to(t,source,src,rect,all,rect,9*s,white); break;
    case NATIVE_BLIT_SHAPED:
        rmgui_fb_blit_shaped_to(t,source,src,rect,all,mask,white); break;
    case NATIVE_NINE:
        if (rmgui_draw_nine_patch_to(t,clip,rect,source,src,&patch,100*s,white) != 0) return 0;
        break;
    case NATIVE_TILE:
        if (rmgui_draw_tile_to(t,all,rect,source,src,-3*s+(fault==NATIVE_SHIFT_TILE),5*s,100*s,white) != 0) return 0;
        break;
    case NATIVE_GLYPH: {
        const char *text = "AgW";
        if (rmgui_font_prepare_to(font,t,text,3,20*s) != 0) return 0;
        rmgui_font_draw_to(font,t,all,12*s,17*s,text,3,20*s,
            (rmgui_color_t){255,255,255,255});
        if (rmgui_font_dropped_glyphs(font) != 0) return 0;
        break;
    }
    case NATIVE_LAYER: case NATIVE_LAYER_SHADOW: {
        rmgui_fb_t fb = {32*s, 28*s, child_pixels};
        rmgui_target_t child = t->kind == RMGUI_TARGET_CPU ? rmgui_target_cpu(&fb) :
            record_begin(child_record, fb.width, fb.height);
        rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
        rmgui_layer_shadow_t shadow = {3*s,4*s,{7*s,7*s,7*s,7*s},2*s,{131,53,211,157},RMGUI_DRAW_MODE_OVER};
        transform.opacity = 137;
        transform.filter = RMGUI_LAYER_FILTER_NEAREST;
        if (fault == NATIVE_OMIT_ISOLATION) {
            rmgui_color_t c[2] = {{255,31,17,108}, {11,37,255,100}};
            rmgui_draw_fill_rect_to(t,(rmgui_rect_t){16*s,13*s,24*s,25*s},c[0]);
            rmgui_draw_fill_rect_to(t,(rmgui_rect_t){26*s,18*s,22*s,23*s},c[1]);
            break;
        }
        child_paint(&child,s,standalone,255);
        if (rmgui_layer_composite_to(t,&child,(rmgui_rect_t){16*s,13*s,32*s,28*s},all,
            &transform,f->op==NATIVE_LAYER_SHADOW ? &shadow : NULL) != 0) return 0;
        break;
    }
    case NATIVE_COMPOSITE:
        if (fault != NATIVE_OMIT_TEXTURE)
            rmgui_fb_composite_to(t,source,src,rect,all,rect,0,NULL,rect,1,white);
        break;
    case NATIVE_GRADIENT_LINEAR:
        if (fault == NATIVE_REVERSE_GRADIENT) { rmgui_draw_point_t tmp=a; a=b; b=tmp; }
        if (fault == NATIVE_SHIFT_STOP) {
            stops[1].pos = stops[2].pos = 32767 + 65535/(30*s);
        }
        if (rmgui_gradient_linear_to(t,all,rect,a,b,stops,4,RMGUI_DRAW_MODE_OVER) != 0) return 0;
        break;
    case NATIVE_GRADIENT_RADIAL:
        if (rmgui_gradient_radial_to(t,all,rect,centre,23*s*Q,18*s*Q,stops,4,RMGUI_DRAW_MODE_OVER) != 0) return 0;
        break;
    case NATIVE_STROKE_ROUNDED:
        if (rmgui_draw_stroke_rounded_to(t,all,(rmgui_rect_t){22*s,18*s,19*s,17*s},
            radii,3*s*Q+Q/4,color,RMGUI_DRAW_MODE_OVER) != 0) return 0;
        break;
    case NATIVE_GLOW_ROUNDED:
        if (rmgui_draw_glow_rounded_to(t,all,(rmgui_rect_t){22*s,18*s,19*s,17*s},
            radii,2*s,color,RMGUI_DRAW_MODE_OVER) != 0) return 0;
        break;
    case NATIVE_FRAME_SHADOW:
        rmgui_draw_frame_shadow_to(t,rect,all,9*s,2*s,color); break;
    case NATIVE_BACKDROP_RADIAL: case NATIVE_BACKDROP_NOISE: {
        rmgui_backdrop_palette_t palette;
        for (int i=0;i<256;++i) palette.colors[i]=(rmgui_color_t){(uint8_t)i,
            (uint8_t)(255-i),(uint8_t)(i/2+37),255};
        if (f->op == NATIVE_BACKDROP_RADIAL)
            rmgui_backdrop_radial_to(t,rect,27*s,21*s,29*s,&palette,RMGUI_DRAW_MODE_OVER);
        else rmgui_backdrop_noise_to(t,rect,0x734fa219u,3,-7,11,&palette,RMGUI_DRAW_MODE_OVER);
        break;
    }
    case NATIVE_BACKDROP_TILE:
        if (fault == NATIVE_WRONG_BLEND) {
            if (rmgui_draw_tile_to(t,all,rect,source,(rmgui_rect_t){0,0,18,18},rect.x+3,rect.y-5,100,white) != 0) return 0;
        } else rmgui_backdrop_tile_to(t,rect,source,-3,5,RMGUI_DRAW_MODE_OVER);
        break;
    case NATIVE_EMBOSS:
        rmgui_draw_emboss_to(t,rect,mask,3*s,RMGUI_EMBOSS_LIGHT_NW,RMGUI_EMBOSS_RAISED,
            (rmgui_color_t){255,231,193,211},(rmgui_color_t){31,19,83,197},all);
        rmgui_draw_emboss_to(t,(rmgui_rect_t){30*s,16*s,23*s,27*s},mask,2*s,
            RMGUI_EMBOSS_LIGHT_SE,RMGUI_EMBOSS_RECESSED,color,(rmgui_color_t){7,29,51,223},all);
        break;
    case NATIVE_PARTICLES: {
        rmgui_particle_t pool[3] = {{0}};
        for (int i=0;i<3;++i) {
            pool[i].x_q16=(23+7*i)*s*Q; pool[i].y_q16=(21+6*i)*s*Q;
            pool[i].vx_q16=73*s*Q; pool[i].vy_q16=37*s*Q;
            pool[i].life_ms=900; pool[i].age_ms=100;
            pool[i].w=(uint8_t)(7*s); pool[i].h=(uint8_t)(5*s);
            pool[i].shape=(uint8_t)i; pool[i].color=color;
        }
        rmgui_particle_paint_to(t,all,pool,3,RMGUI_DRAW_MODE_ADD,RMGUI_MOTION_EASE_IN_OUT_QUAD,137);
        break;
    }
    case NATIVE_MASK_FILL: rmgui_mask_fill_to(t,rect,all,mask,color); break;
    case NATIVE_INVERT: rmgui_invert_to(t,rect,all); break;
    case NATIVE_CAPTURE: {
        rmgui_target_t cpu = rmgui_target_cpu(capture);
        rmgui_fb_clear_to(&cpu,(rmgui_color_t){173,91,37,211});
        if (t->kind == RMGUI_TARGET_RECORD) {
            recording cancelled;
            rmgui_target_t cancel_target=record_begin(&cancelled,t->width,t->height);
            rmgui_capture_to(&cancel_target,(rmgui_rect_t){-2,-2,16,16},capture);
            rmgui_target_discard(&cancelled.stream);
            for (size_t i=0;i<16u*16u;++i)
                if (memcmp(capture->pixels+4*i,&(rmgui_color_t){173,91,37,211},4)!=0) return 0;
        }
        rmgui_fb_fill_rect_to(t,(rmgui_rect_t){clip.x+2,clip.y+2,10,10},color);
        rmgui_capture_to(t,(rmgui_rect_t){clip.x-2,clip.y-2,16,16},capture);
        rmgui_fb_blit_to(t,capture,clip.x+4,clip.y+3);
        break;
    }
    case NATIVE_NINE_SHADE: case NATIVE_TILE_SHADE: {
        rmgui_skin_t skin = {.sheet="fixture", .source={1,1,16,16},
            .tier_percent=100, .target=RMGUI_SKIN_TARGET_BUTTON,
            .part=RMGUI_SKIN_PART_FACE, .tint_kind=RMGUI_SKIN_TINT_ROLE_BEVEL,
            .tint={RMGUI_STYLE_ROLE_PANEL,RMGUI_STYLE_ROLE_TEXT,0,255},
            .tint_role=RMGUI_STYLE_ROLE_ACCENT};
        rmgui_skin_set_t set={&skin,1};
        rmgui_skin_image_t image={"fixture",source};
        rmgui_skin_bound_t bound;
        rmgui_skin_binding_t binding;
        rmgui_style_resolved_t style;
        if (f->op==NATIVE_TILE_SHADE) skin.mode=RMGUI_SKIN_TILE;
        else {
            skin.mode=RMGUI_SKIN_NINE_PATCH;
            skin.left=3; skin.top=4; skin.right=5; skin.bottom=3;
            skin.tile_edges=1; skin.tile_center=1;
        }
        if (rmgui_skin_bind(&set,&image,1,&bound,1,&binding,NULL,0)!=0 ||
            rmgui_style_resolve_with_skins(rmgui_style_builtin(),&binding,
                RMGUI_STYLE_CLASS_BUTTON,0,14*s,100*s,&style)!=0) return 0;
        if (rmgui_skin_paint_to(t,&style,RMGUI_SKIN_TARGET_BUTTON,
            RMGUI_SKIN_PART_FACE,0,rect,all,-3*s,5*s)!=1) return 0;
        break;
    }
    default: return 0;
    }
    return 1;
}

static int render_cpu(const native_fixture *f, int fault, int standalone,
    int recorded, unsigned char *pixels)
{
    recording root, child;
    unsigned char child_pixels[BYTES] = {0}, scratch[BYTES*2];
    unsigned char source_pixels[18*18*4], capture_pixels[16*16*4];
    rmgui_fb_t source = {18,18,source_pixels}, capture = {16,16,capture_pixels};
    rmgui_fb_t fb = {f->reference.width,f->reference.height,pixels};
    rmgui_mask_t mask = {0};
    rmgui_font_t font = {0};
    unsigned char *font_bytes = NULL;
    size_t bytes = (size_t)fb.width*(size_t)fb.height*4;
    rmgui_target_t target;
    int ok;
    if (standalone) memset(pixels,0,bytes); else memcpy(pixels,f->initial,bytes);
    for (int y=0;y<18;++y) for (int x=0;x<18;++x) {
        int sy = fault == NATIVE_FLIP_TEXTURE ? 17-y : y;
        unsigned char *p=source_pixels+4*(y*18+x);
        int checker=(x+sy)&1;
        p[0]=(uint8_t)(checker ? 241 : 13);
        p[1]=(uint8_t)(sy<9 ? 37 : 223);
        p[2]=(uint8_t)(x<9 ? 71 : 197);
        p[3]=(uint8_t)((x%5==0 || sy%7==0) ? 83 : 255);
        if (standalone && (f->op==NATIVE_BLIT_MASKED || f->op==NATIVE_BLIT_SHAPED))
            p[3]=255;
        if (fault == NATIVE_STALE_SLOT) { p[0]^=255; p[1]^=255; p[2]^=255; }
        if (f->op == NATIVE_BACKDROP_TILE)
            for (int c=0;c<3;++c) p[c]=(uint8_t)((p[c]*p[3]+127)/255);
    }
    if (f->op==NATIVE_BLIT_SHAPED || f->op==NATIVE_MASK_FILL || f->op==NATIVE_EMBOSS) {
        if (rmgui_mask_alloc(&mask,32*f->scale,28*f->scale)!=0) return 0;
        if (rmgui_mask_rounded_rect(&mask,9*f->scale)!=0) {
            rmgui_mask_free(&mask); return 0;
        }
    }
    if (f->op==NATIVE_GLYPH && !font_open(&font,&font_bytes)) {
        rmgui_mask_free(&mask); return 0;
    }
    target=recorded ? record_begin(&root,fb.width,fb.height) : rmgui_target_cpu(&fb);
    ok=scene(f,fault,standalone,&target,&child,child_pixels,&source,&mask,&font,&capture);
    if (recorded) {
        if (fault==NATIVE_DROP_GLYPH) {
            /* Drop the second placement of the first glyph run. */
            int removed=0;
            for (size_t i=0;i<root.stream.command_count && !removed;++i) {
                if (root.commands[i].op!=RMGUI_CMD_GLYPH_RUN) continue;
                rmgui_target_array_args_t a;
                memcpy(&a,root.commands[i].data,sizeof a);
                if (a.count<2) continue;
                rmgui_target_glyph_t *run=(void *)(root.stream.payload+a.offset);
                memmove(run+1,run+2,(size_t)(a.count-2)*sizeof *run);
                --a.count;
                memcpy(root.commands[i].data,&a,sizeof a);
                --root.stream.glyph_placements;
                removed=1;
            }
            if (!removed) ok=0;
        }
        rmgui_rect_t clip=fixture_clip(f,fault);
        int has_requested_op=0;
        for (size_t i=0;i<root.stream.command_count;++i) {
            root.commands[i].clip=rmgui_rect_intersect(root.commands[i].clip,clip);
            if ((int)root.commands[i].op==(int)f->op ||
                (f->op==NATIVE_GLYPH && root.commands[i].op==RMGUI_CMD_GLYPH_RUN))
                has_requested_op=1;
        }
        if (!has_requested_op) ok=0;
        if (ok && rmgui_target_finish(&root.stream)==RMGUI_TARGET_OK)
            ok=rmgui_target_submit(&root.stream,&fb,scratch,sizeof scratch)==RMGUI_TARGET_OK;
        else { rmgui_target_discard(&root.stream); ok=0; }
    }
    rmgui_font_fini(&font);
    free(font_bytes);
    rmgui_mask_free(&mask);
    if (!ok) return 0;
    rmgui_rect_t clip=fixture_clip(f,fault);
    for (int y=0;y<fb.height;++y) for (int x=0;x<fb.width;++x)
        if (!contains(clip,x,y)) {
            size_t p=4*((size_t)y*(size_t)fb.width+(size_t)x);
            if (standalone) memset(pixels+p,0,4); else memcpy(pixels+p,f->initial+p,4);
        }
    return 1;
}

static unsigned char rounded_byte(double value)
{
    if (value <= 0) return 0;
    if (value >= 255) return 255;
    return (unsigned char)floor(value+0.5);
}

static void gaussian(const unsigned char *source, unsigned char *out,
    int w, int h, double sigma)
{
    double weights[25], temporary[BYTES];
    int radius=(int)ceil(3*sigma);
    double sum=0;
    if (sigma==0) { memcpy(out,source,(size_t)w*(size_t)h*4); return; }
    for (int k=-radius;k<=radius;++k) {
        weights[k+radius]=exp(-(double)(k*k)/(2*sigma*sigma));
        sum+=weights[k+radius];
    }
    for (int k=0;k<=2*radius;++k) weights[k]/=sum;
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) for (int c=0;c<4;++c) {
        double value=0;
        for (int k=-radius;k<=radius;++k) {
            int sx=x+k; if (sx<0) sx=0; if (sx>=w) sx=w-1;
            value+=weights[k+radius]*source[4*(y*w+sx)+c];
        }
        temporary[4*(y*w+x)+c]=value;
    }
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) for (int c=0;c<4;++c) {
        double value=0;
        for (int k=-radius;k<=radius;++k) {
            int sy=y+k; if (sy<0) sy=0; if (sy>=h) sy=h-1;
            value+=weights[k+radius]*temporary[4*(sy*w+x)+c];
        }
        out[4*(y*w+x)+c]=rounded_byte(value);
    }
}

static int render_analytic(const native_fixture *f,int fault,int standalone,
    unsigned char *pixels)
{
    int w=f->reference.width,h=f->reference.height,s=f->scale;
    size_t bytes=(size_t)w*(size_t)h*4;
    rmgui_rect_t clip=fixture_clip(f,fault);
    unsigned char source[BYTES]={0}, blurred[BYTES];
    rmgui_fb_t source_fb={w,h,source}, dst={w,h,pixels};
    rmgui_target_t target=rmgui_target_cpu(&source_fb), out=rmgui_target_cpu(&dst);
    if (standalone) memset(pixels,0,bytes); else memcpy(pixels,f->initial,bytes);
    if (f->op==NATIVE_AA_ELLIPSE) {
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
            unsigned hits=0;
            for (int j=0;j<16;++j) for (int i=0;i<16;++i) {
                double dx=(x+(i+.5)/16.0-(31*s+.25))/(12*s+.25);
                double dy=(y+(j+.5)/16.0-(27*s+.5))/(8*s+.25);
                hits+=(unsigned)(dx*dx+dy*dy<1);
            }
            unsigned char a=(unsigned char)((hits*255+128)/256);
            if (contains(clip,x,y)) rmgui_draw_pixel_to(&out,x,y,
                (rmgui_color_t){239,61,173,(uint8_t)(standalone ? a : (a*181+127)/255)});
        }
        return 1;
    }
    if (f->op==NATIVE_BACKDROP_BLUR) {
        unsigned char preceding_epoch[BYTES];
        if (!standalone) memcpy(source,f->initial,bytes);
        rmgui_fb_fill_rect_to(&target,(rmgui_rect_t){8*s,9*s,43*s,35*s},
            (rmgui_color_t){17,43,139,255});
        memcpy(preceding_epoch,source,bytes);
        rmgui_fb_fill_rect_to(&target,(rmgui_rect_t){25*s,15*s,17*s,26*s},
            (rmgui_color_t){251,193,19,255});
        gaussian(fault==NATIVE_WRONG_EPOCH ? preceding_epoch : source,
            blurred,w,h,1.5*s);
        for (int y=0;y<h;++y) for (int x=0;x<w;++x) if (contains(clip,x,y)) {
            size_t p=4*((size_t)y*(size_t)w+(size_t)x);
            const unsigned char *sample=contains((rmgui_rect_t){18*s,14*s,28*s,28*s},x,y) ?
                blurred+p : source+p;
            memcpy(pixels+p,sample,4);
        }
        return 1;
    }
    rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){23*s,19*s,17*s,18*s},
        (rmgui_color_t){239,53,151,223});
    gaussian(source,blurred,w,h,1.5*s);
    if (f->op==NATIVE_IMAGE_BLUR) {
        unsigned char zero[BYTES];
        gaussian(source,zero,w,h,0);
        if (memcmp(source,zero,bytes)!=0) return 0;
    }
    if (fault==NATIVE_OMIT_APRON)
        for (int y=0;y<h;++y) for (int x=0;x<w;++x)
            if (!contains((rmgui_rect_t){23*s,19*s,17*s,18*s},x,y))
                memset(blurred+4*(y*w+x),0,4);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) if (contains(clip,x,y)) {
        size_t p=4*((size_t)y*(size_t)w+(size_t)x);
        for (int c=0;c<4;++c) pixels[p+(size_t)c]=(uint8_t)(blurred[p+(size_t)c]+
            (pixels[p+(size_t)c]*(255-blurred[p+3])+127)/255);
    }
    return 1;
}

/* Private cross-file renderer: faults alter drawing semantics, never reports. */
int native_fixture_render_fault(const native_fixture *f,int fault,
    uint8_t *rgba,uint8_t *coverage)
{
    unsigned char standalone[BYTES];
    int ok;
    if (f->op>=NATIVE_AA_ELLIPSE) {
        ok=render_analytic(f,fault,0,rgba) && render_analytic(f,fault,1,standalone);
    } else {
        int recorded=fault==NATIVE_DROP_GLYPH;
        ok=render_cpu(f,fault,0,recorded,rgba) && render_cpu(f,fault,1,recorded,standalone);
    }
    if (!ok) return 0;
    for (int i=0;i<f->reference.width*f->reference.height;++i) coverage[i]=standalone[4*i+3];
    return 1;
}

static int smooth_class(native_class op)
{
    return native_tolerances[op].policy==NATIVE_AA || op==NATIVE_ROUNDED || op==NATIVE_LINE;
}

static void metadata(native_fixture *f)
{
    int w=f->reference.width,h=f->reference.height;
    int minx=w,miny=h,maxx=-1,maxy=-1;
    rmgui_rect_t clip=fixture_clip(f,-1);
    int effect=native_tolerances[f->op].policy==NATIVE_EFFECT;
    int smooth=smooth_class(f->op) || f->op==NATIVE_GLYPH || f->op==NATIVE_MASK_FILL ||
        f->op==NATIVE_BLIT_MASKED || f->op==NATIVE_BLIT_SHAPED;
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        int p=y*w+x;
        unsigned flags=f->meta.reference_contract==NATIVE_REFERENCE_ROUNDED_AA ?
            f->regions[p] : 0;
        int occupied=f->coverage[p]!=0;
        if (occupied) {
            if (x<minx) minx=x;
            if (y<miny) miny=y;
            if (x>maxx) maxx=x;
            if (y>maxy) maxy=y;
            if (f->op==NATIVE_GLYPH) flags|=NATIVE_REGION_INK;
            if (effect) flags|=NATIVE_REGION_SUPPORT;
        }
        if (smooth && f->meta.reference_contract!=NATIVE_REFERENCE_ROUNDED_AA && contains(clip,x,y)) {
            int edge=f->coverage[p]>0 && f->coverage[p]<255;
            for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
                int nx=x+dx,ny=y+dy;
                if (!contains(clip,nx,ny)) continue;
                int neighbour=nx>=0 && ny>=0 && nx<w && ny<h && f->coverage[ny*w+nx]!=0;
                if (neighbour!=occupied) edge=1;
            }
            if (edge && f->op!=NATIVE_GLYPH) flags|=NATIVE_REGION_EDGE;
            if (f->op==NATIVE_GLYPH && edge) flags|=NATIVE_REGION_INK;
        }
        if (!contains(clip,x,y)) flags|=NATIVE_REGION_LOCK|NATIVE_REGION_UNTOUCHED;
        if (f->op==NATIVE_GRADIENT_LINEAR && contains(clip,x,y)) {
            double ax=17*f->scale+.25,ay=15*f->scale+.25;
            double bx=47*f->scale+.25,by=37*f->scale+.5;
            double position=((x+.5-ax)*(bx-ax)+(y+.5-ay)*(by-ay))/
                ((bx-ax)*(bx-ax)+(by-ay)*(by-ay));
            if (fabs(position-.5)<=1.0/(30*f->scale)) flags|=NATIVE_REGION_LOCK;
        }
        f->regions[p]=(uint8_t)flags;
    }
    /* Destination reads/copy hidden RGB can contribute with zero output alpha. */
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        size_t p=(size_t)y*(size_t)w+(size_t)x;
        if (memcmp(f->rgba+4*p,f->initial+4*p,4)!=0) {
            if (x<minx) minx=x;
            if (y<miny) miny=y;
            if (x>maxx) maxx=x;
            if (y>maxy) maxy=y;
        }
    }
    if (maxx<minx || maxy<miny) f->meta.roi=(native_rect){clip.x,clip.y,clip.w,clip.h};
    else {
        if (smooth && minx>clip.x) --minx;
        if (smooth && miny>clip.y) --miny;
        if (smooth && maxx+1<clip.x+clip.w) ++maxx;
        if (smooth && maxy+1<clip.y+clip.h) ++maxy;
        f->meta.roi=(native_rect){minx,miny,maxx-minx+1,maxy-miny+1};
    }
    if (f->op==NATIVE_BACKDROP_BLUR) {
        rmgui_rect_t effect_rect=rmgui_rect_intersect(clip,
            (rmgui_rect_t){18*f->scale,14*f->scale,28*f->scale,28*f->scale});
        f->meta.roi=(native_rect){effect_rect.x,effect_rect.y,effect_rect.w,effect_rect.h};
        for (int y=0;y<h;++y) for (int x=0;x<w;++x)
            if (!contains(effect_rect,x,y)) f->regions[y*w+x]|=NATIVE_REGION_LOCK;
    }
    if (effect)
        for (int y=f->meta.roi.y;y<f->meta.roi.y+f->meta.roi.h;++y)
            for (int x=f->meta.roi.x;x<f->meta.roi.x+f->meta.roi.w;++x)
                f->regions[y*w+x]|=NATIVE_REGION_EFFECT;
    f->meta.regions=f->regions;
    f->meta.reference_coverage=f->coverage;
    f->meta.candidate_coverage=NULL;
    f->meta.require_fractional=0;
    if (f->meta.reference_contract==NATIVE_REFERENCE_ROUNDED_AA)
        for (int i=0;i<w*h;++i)
            if ((f->regions[i]&NATIVE_REGION_EDGE) && f->coverage[i]>0 && f->coverage[i]<255)
                f->meta.require_fractional=1;
    f->meta.grayscale=f->op==NATIVE_GLYPH;
    /* These fixtures declare uniform tint alpha 181, or RECT's 173/197. */
    f->meta.hardware_translucent=f->op==NATIVE_RECT || f->op==NATIVE_PIXEL ||
        f->op==NATIVE_HLINE || f->op==NATIVE_VLINE || f->op==NATIVE_OUTLINE ||
        f->op==NATIVE_ROUNDED || f->op==NATIVE_MASK_FILL ||
        native_tolerances[f->op].policy==NATIVE_AA;
}

int native_fixture_build(native_fixture *f,native_class op,int scale,int opaque,int variant)
{
    unsigned char replayed[BYTES], standalone[BYTES];
    if (f==NULL || op<0 || op>=NATIVE_CLASS_COUNT || (scale!=1 && scale!=2) ||
        (opaque!=0 && opaque!=1) || variant<0 || variant>2) return 0;
    memset(f,0,sizeof *f);
    f->op=op; f->scale=scale; f->opaque=opaque; f->variant=variant;
    f->reference=(native_image){f->rgba,64*scale,56*scale,(size_t)64*scale*4};
    for (int y=0;y<f->reference.height;++y) for (int x=0;x<f->reference.width;++x) {
        size_t p=4*((size_t)y*(size_t)f->reference.width+(size_t)x);
        if (opaque) {
            f->initial[p]=(uint8_t)(21+(x%7));
            f->initial[p+1]=(uint8_t)(31+(y%11));
            f->initial[p+2]=(uint8_t)(53+((x+y)%13));
            f->initial[p+3]=255;
        }
    }
    if (!native_fixture_render_fault(f,-1,f->rgba,f->coverage)) return 0;
    if (memcmp(f->rgba,f->initial,f->reference.stride*(size_t)f->reference.height)==0) return 0;
    if (op!=NATIVE_INVERT) {
        unsigned occupied=0;
        for (int i=0;i<f->reference.width*f->reference.height;++i) occupied|=f->coverage[i];
        if (!occupied) return 0;
    }
    if (op<NATIVE_AA_ELLIPSE) {
        size_t bytes=f->reference.stride*(size_t)f->reference.height;
        if (!render_cpu(f,-1,0,1,replayed) || memcmp(replayed,f->rgba,bytes)!=0 ||
            !render_cpu(f,-1,1,1,standalone)) return 0;
        for (int i=0;i<f->reference.width*f->reference.height;++i)
            if (standalone[4*i+3]!=f->coverage[i]) return 0;
    }
    if (op==NATIVE_ROUNDED) {
        rmgui_fb_t fb={f->reference.width,f->reference.height,f->rgba};
        memcpy(f->rgba,f->initial,f->reference.stride*(size_t)f->reference.height);
        if (!native_rounded_reference(&fb,(rmgui_rect_t){22*scale,18*scale,19*scale,17*scale},
            7*scale,fixture_clip(f,-1),(rmgui_color_t){239,61,173,181},
            f->coverage,f->regions)) return 0;
        f->meta.reference_contract=NATIVE_REFERENCE_ROUNDED_AA;
    }
    metadata(f);
    return 1;
}
