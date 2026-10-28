#include "rmgui_showcase_desktop_art.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static rmgui_color_t blend(rmgui_color_t a, rmgui_color_t b, int t)
{
    rmgui_color_t c;
    t = t < 0 ? 0 : t > 256 ? 256 : t;
    c.r = (uint8_t)((a.r * (256 - t) + b.r * t + 128) / 256);
    c.g = (uint8_t)((a.g * (256 - t) + b.g * t + 128) / 256);
    c.b = (uint8_t)((a.b * (256 - t) + b.b * t + 128) / 256);
    c.a = (uint8_t)((a.a * (256 - t) + b.a * t + 128) / 256);
    return c;
}

static int luminance(rmgui_color_t c)
{
    return (c.r * 54 + c.g * 183 + c.b * 19) / 256;
}

static rmgui_color_t light(const sk_material_palette_t *p)
{
    return luminance(p->background) > luminance(p->foreground) ? p->background : p->foreground;
}

static rmgui_color_t grain_shift(rmgui_color_t c, rmgui_color_t endpoint, int amplitude)
{
    int dr = (int)c.r - endpoint.r, dg = (int)c.g - endpoint.g, db = (int)c.b - endpoint.b;
    int distance = dr < 0 ? -dr : dr;
    if (dg < 0) dg = -dg;
    if (db < 0) db = -db;
    if (dg > distance) distance = dg;
    if (db > distance) distance = db;
    return distance ? blend(c, endpoint, amplitude * 256 / distance) : c;
}

static void pixel(rmgui_fb_t *fb, int x, int y, rmgui_color_t c)
{
    uint8_t *out = fb->pixels + ((size_t)y * (size_t)fb->width + (size_t)x) * 4;
    out[0] = c.r; out[1] = c.g; out[2] = c.b; out[3] = c.a;
}

static int rounded(int x, int y, int w, int h, int radius, unsigned corners)
{
    int right = x >= w / 2, bottom = y >= h / 2;
    int bit = bottom ? (right ? 8 : 4) : (right ? 2 : 1);
    int dx = right ? w - 1 - x : x, dy = bottom ? h - 1 - y : y;
    int hit = 0, sx, sy;
    if (!(corners & (unsigned)bit) || dx >= radius || dy >= radius) return 255;
    {
        int64_t a = radius - dx, b = radius - dy, rr = (int64_t)radius * radius;
        if (a * a + b * b <= rr) return 255;
        if ((a - 1) * (a - 1) + (b - 1) * (b - 1) >= rr) return 0;
    }
    for (sy = 0; sy < 8; ++sy)
        for (sx = 0; sx < 8; ++sx) {
            int64_t a = 16 * (int64_t)(radius - dx) - 1 - 2 * sx;
            int64_t b = 16 * (int64_t)(radius - dy) - 1 - 2 * sy;
            hit += a * a + b * b <= 256 * (int64_t)radius * radius;
        }
    return (hit * 255 + 32) / 64;
}

static int material(rmgui_fb_t *fb, rmgui_rect_t r, const sk_material_palette_t *p,
                    const desktop_material_spec_t *s, desktop_material_id_t id)
{
    int x, y, radius, gloss_scale;
    rmgui_color_t hi, base;
    if (!fb || !fb->pixels || !p || !s || r.x < 0 || r.y < 0 || r.w <= 0 || r.h <= 0 ||
        r.x > fb->width - r.w || r.y > fb->height - r.h || s->scale_percent <= 0 ||
        s->scale_percent > 400 || s->radius_px < 0 || s->border_px < 0 || s->pitch_px <= 0)
        return -1;
    radius = s->radius_px;
    if (radius > r.w / 2) radius = r.w / 2;
    if (radius > r.h / 2) radius = r.h / 2;
    hi = light(p);
    gloss_scale = id == DESKTOP_MATERIAL_AQUA_CAPSULE &&
        luminance(p->background) < luminance(p->foreground) ? 192 : 256;
    base = p->base;
    if ((s->states & (GS | GA)) && !(s->states & (GD | GI))) base = p->accent;
    if (s->states & GD) base = blend(p->panel, p->surface, 128);
    if (s->states & GI) base = blend(base, p->panel, 205);
    if (!(s->states & GD)) {
        if (s->states & GP) base = blend(base, p->shadow, 31);
        else if (s->states & GH) base = blend(base, hi, 20);
    }
    for (y = 0; y < r.h; ++y) {
        for (x = 0; x < r.w; ++x) {
            int alpha = rounded(x, y, r.w, r.h, radius, s->rounded_corners);
            int axis = s->vertical ? x : y, span = s->vertical ? r.w : r.h;
            int t = span > 1 ? axis * 256 / (span - 1) : 128;
            int joined_left = id == DESKTOP_MATERIAL_AQUA_CAPSULE &&
                !(s->rounded_corners & (DESKTOP_MATERIAL_CORNER_TL | DESKTOP_MATERIAL_CORNER_BL));
            int inset = s->border_px, inner = 0;
            if (inset <= r.w / 2 && inset <= r.h / 2 &&
                (joined_left || x >= inset) && y >= inset && x < r.w - inset && y < r.h - inset)
                inner = joined_left && x < inset ? 255 :
                    rounded(x-inset, y-inset, r.w-2*inset, r.h-2*inset,
                        radius > inset ? radius-inset : 0, s->rounded_corners);
            rmgui_color_t c = base;
            if (id == DESKTOP_MATERIAL_METAL) {
                uint32_t row = (uint32_t)(((int64_t)y + s->phase_y) * 100 / s->scale_percent);
                uint32_t col = (uint32_t)(((int64_t)x + s->phase_x) * 100 / s->scale_percent / 24);
                uint32_t hash = (row * 747796405u + col * 2891336453u + 277803737u);
                int grain = (int)((hash ^ (hash >> 16)) % 7u) - 3;
                c = blend(base, hi, 28 - t / 16);
                c = grain < 0 ? grain_shift(c, p->shadow, -grain) : grain_shift(c, hi, grain);
            } else if (id == DESKTOP_MATERIAL_PINSTRIPE) {
                int phase = (int)(((int64_t)y + s->phase_y) % s->pitch_px);
                c = blend(base, phase < s->pitch_px / 2 ? hi : p->shadow, 12);
            } else if (id == DESKTOP_MATERIAL_GLASS) {
                int streak = (x * 256 / r.w + y * 128 / r.h) % 384;
                c = blend(blend(base, p->accent, s->states & (GD | GI) ? 0 : 40), p->shadow, t / 5);
                if (t < 112) c = blend(c, hi, (65 - t / 3) / (s->states & GI ? 2 : 1));
                if (streak > 104 && streak < 151) c = blend(c, hi, s->states & GI ? 17 : 35);
            } else {
                c = blend(base, p->shadow, t / 6);
                if (id == DESKTOP_MATERIAL_AQUA_CAPSULE) {
                    int selected = (s->states & (GS | GA)) != 0;
                    int sphere = r.w == r.h && radius == r.h / 2;
                    int segmented = s->rounded_corners != DESKTOP_MATERIAL_CORNERS_ALL;
                    int band = t < 112 ? 190 - t * 3 / 4 :
                        t > 176 ? (t - 176) * 3 / 2 : 0;
                    c = blend(base, p->shadow, t / (selected ? 8 : 3));
                    if (segmented) {
                        band = selected ? (t < 112 ? 100 - t / 3 : 0) :
                            (t < 112 ? 60 - t / 2 : 0);
                        c = selected ? blend(base, p->focus, t / 3) :
                            blend(blend(hi, base, 16 + t / 2), p->shadow, t / 4);
                    }
                    if (sphere) {
                        int u = (2 * x + 1 - r.w) * 256 / r.w;
                        int v = (2 * y + 1 - r.h) * 256 / r.h;
                        int glow = 256 - (u * u + (v - 128) * (v - 128) * 4) / 256;
                        band = 256 - (u * u * 3 + (v + 128) * (v + 128) * 12) / 256;
                        band = band > 0 ? band * 7 / 8 : 0;
                        c = blend(base, hi, 32);
                        if (glow > 0) c = blend(c, hi, glow / 2);
                    }
                    if (s->states & GD) band /= 4;
                    c = blend(c, hi, band * gloss_scale / 256);
                    if (s->vertical) {
                        int row = (int)(((int64_t)y + s->phase_y) * 100 / s->scale_percent);
                        if (row % 4 == 0) c = blend(c, hi, 32);
                    }
                } else if (t < 120) {
                    c = blend(c, hi, 110 - t / 2);
                } else if (t > 208) c = blend(c, hi, (t - 208) / 2);
            }
            if (y == inset || (x == inset && !joined_left)) c = blend(c, hi, 100);
            if (alpha && inner < alpha) c = blend(p->border, c, inner * 256 / alpha);
            c.a = (uint8_t)(c.a * alpha / 255);
            pixel(fb, r.x + x, r.y + y, c);
        }
    }
    return 0;
}

#define MATERIAL(name, id) \
int desktop_material_##name(rmgui_fb_t *fb, rmgui_rect_t r, const sk_material_palette_t *p, \
                            const desktop_material_spec_t *s) \
{ return material(fb, r, p, s, id); }
MATERIAL(metal, DESKTOP_MATERIAL_METAL)
MATERIAL(glass, DESKTOP_MATERIAL_GLASS)
MATERIAL(gel, DESKTOP_MATERIAL_GEL)
MATERIAL(pinstripe, DESKTOP_MATERIAL_PINSTRIPE)
MATERIAL(aqua_capsule, DESKTOP_MATERIAL_AQUA_CAPSULE)
#undef MATERIAL

static struct {
    desktop_art_t art;
    rmgui_fb_t atlas, wallpaper;
    sk_material_palette_t palette;
} cache;

static int source_index(desktop_icon_size_t size)
{
    switch (size) {
    case DESKTOP_ICON_SIZE_16: return 0;
    case DESKTOP_ICON_SIZE_24: return 1;
    case DESKTOP_ICON_SIZE_32: return 2;
    case DESKTOP_ICON_SIZE_48: return 3;
    default: return -1;
    }
}

rmgui_rect_t desktop_art_icon(const desktop_art_t *art, desktop_icon_id_t icon, desktop_icon_size_t size)
{
    int i = source_index(size);
    return art && (unsigned)icon < DESKTOP_ICON_COUNT && i >= 0 ? art->icons[icon][i] : (rmgui_rect_t){0};
}

rmgui_rect_t desktop_art_mask(const desktop_art_t *art, desktop_mask_id_t mask, desktop_icon_size_t size)
{
    int i = source_index(size);
    return art && (unsigned)mask < DESKTOP_MASK_COUNT && i >= 0 ? art->masks[mask][i] : (rmgui_rect_t){0};
}

static int box(float x, float y, int l, int t, int r, int b)
{
    return x >= l && x <= r && y >= t && y <= b;
}

static int disk(float x, float y, int cx, int cy, int radius)
{
    return (x - cx) * (x - cx) + (y - cy) * (y - cy) <= radius * radius;
}

static int stroke(float x, float y, int ax, int ay, int bx, int by, int width)
{
    float dx = (float)(bx - ax), dy = (float)(by - ay), px = x - ax, py = y - ay;
    float dot = px * dx + py * dy, len = dx * dx + dy * dy, cross = px * dy - py * dx;
    if (dot <= 0) return disk(x, y, ax, ay, width);
    if (dot >= len) return disk(x, y, bx, by, width);
    return cross * cross <= width * width * len;
}

/* Independent source rasterization retains fine silhouettes at tray sizes. */
static rmgui_color_t icon_sample(float u, float v, int id, const sk_material_palette_t *p)
{
        rmgui_color_t hi = light(p);
        int face = 0, mark = 0, rim = 0;
        rmgui_color_t c = blend(p->accent, p->surface, id * 11 % 97);
        switch (id) {
        case DESKTOP_ICON_FINDER:
            face = box(u,v,6,8,41,39); mark = box(u,v,8,15,18,37) || box(u,v,8,10,39,12);
            rim = box(u,v,23,18,27,22) || box(u,v,32,18,36,22) ||
                  stroke(u,v,23,28,36,28,1) || stroke(u,v,23,33,34,33,1);
            break;
        case DESKTOP_ICON_DISK:
            face = box(u,v,8,6,39,40); mark = box(u,v,11,9,36,22);
            rim = stroke(u,v,13,32,34,32,1) || disk(u,v,33,36,1); c = p->surface; break;
        case DESKTOP_ICON_DOCUMENTS: case DESKTOP_ICON_PICTURES: case DESKTOP_ICON_MUSIC:
            face = box(u,v,5,15,42,39) || box(u,v,7,10,23,16);
            mark = stroke(u,v,7,19,40,19,1);
            if (id == DESKTOP_ICON_PICTURES) {
                mark |= box(u,v,19,22,38,35); rim = disk(u,v,33,26,2) || stroke(u,v,22,33,28,28,2);
            } else if (id == DESKTOP_ICON_MUSIC) {
                rim = stroke(u,v,30,21,30,33,1) || stroke(u,v,30,21,37,19,1) || disk(u,v,27,34,3);
            } break;
        case DESKTOP_ICON_COMPUTER:
            face = box(u,v,5,7,42,32) || box(u,v,21,33,26,39) || box(u,v,13,40,35,42);
            mark = box(u,v,8,10,39,28); c = p->border; break;
        case DESKTOP_ICON_NETWORK:
            face = disk(u,v,24,24,18); rim = stroke(u,v,8,24,40,24,1) || stroke(u,v,24,7,24,41,1);
            mark = disk(u,v,22,24,12) && !disk(u,v,27,24,12); break;
        case DESKTOP_ICON_MAIL:
            face = box(u,v,5,12,42,37); mark = stroke(u,v,7,14,24,27,1) || stroke(u,v,24,27,40,14,1);
            rim = stroke(u,v,6,35,18,25,1) || stroke(u,v,41,35,30,25,1); break;
        case DESKTOP_ICON_BROWSER:
            face = disk(u,v,24,24,19); mark = disk(u,v,24,24,16);
            rim = stroke(u,v,17,32,30,15,2) || stroke(u,v,10,24,13,24,1) || stroke(u,v,24,10,24,13,1); break;
        case DESKTOP_ICON_VOLUME:
            face = box(u,v,8,20,17,30) || (u >= 16 && u <= 27 && v >= 36-u/2 && v <= 14+u/2);
            rim = disk(u,v,25,25,15) && !disk(u,v,25,25,12) && u > 31; break;
        case DESKTOP_ICON_NOTIFICATIONS:
            face = (disk(u,v,24,22,12) && v <= 27) || box(u,v,11,23,37,33) || disk(u,v,24,37,3);
            mark = stroke(u,v,17,18,17,28,1); break;
        case DESKTOP_ICON_DIAGNOSTICS:
            face = disk(u,v,24,27,11) || disk(u,v,24,14,6);
            rim = stroke(u,v,24,19,24,37,1) || stroke(u,v,8,19,14,23,1) || stroke(u,v,34,23,40,19,1) ||
                  stroke(u,v,8,35,14,31,1) || stroke(u,v,34,31,40,35,1); break;
        case DESKTOP_ICON_SETTINGS:
            face = disk(u,v,24,24,15) || box(u,v,20,5,28,42) || box(u,v,5,20,42,28) ||
                   stroke(u,v,11,11,37,37,4) || stroke(u,v,11,37,37,11,4);
            mark = disk(u,v,24,24,8); rim = disk(u,v,24,24,4); c = p->surface; break;
        case DESKTOP_ICON_USER:
            face = box(u,v,6,6,41,41); mark = disk(u,v,24,18,7) || (disk(u,v,24,37,12) && v < 39); break;
        case DESKTOP_ICON_TRASH:
            face = (v >= 13 && v <= 40 && u >= 8+(v-13)/8 && u <= 39-(v-13)/8) || box(u,v,7,9,40,12);
            mark = stroke(u,v,17,17,19,35,1) || stroke(u,v,24,17,24,35,1) || stroke(u,v,31,17,29,35,1);
            c = p->surface; break;
        default: break;
        }
        if (!face && !rim) return (rmgui_color_t){0};
        if (face) {
            c = blend(c, p->shadow, (int)(v * 0.9f));
            if (v < 24) c = blend(c, hi, (int)((24 - v) * 5));
            if (v > 35) c = blend(c, hi, (int)((v - 35) * 3));
        }
        if (mark) c = blend(hi, p->accent, 48);
        if (rim) c = p->foreground;
        c.a = 255;
        return c;
}

static void icon_paint(rmgui_fb_t *fb, rmgui_rect_t r, int id, const sk_material_palette_t *p)
{
    int x, y, sx, sy;
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        unsigned red = 0, green = 0, blue = 0, alpha = 0;
        for (sy = 0; sy < 2; ++sy) for (sx = 0; sx < 2; ++sx) {
            float u = ((float)x + 0.25f + sx * 0.5f) * 48 / r.w;
            float v = ((float)y + 0.25f + sy * 0.5f) * 48 / r.h;
            rmgui_color_t c = icon_sample(u, v, id, p);
            if (c.a) {
                if (!icon_sample(u - 0.8f, v - 0.8f, id, p).a)
                    c = blend(c, light(p), 110);
                else if (!icon_sample(u + 0.8f, v + 0.8f, id, p).a)
                    c = blend(c, p->shadow, 110);
            } else if (icon_sample(u - 1, v - 2, id, p).a) {
                c = p->shadow;
                c.a = 65;
            }
            red += c.r * c.a; green += c.g * c.a; blue += c.b * c.a; alpha += c.a;
        }
        if (alpha) pixel(fb, r.x + x, r.y + y, (rmgui_color_t){
            (uint8_t)(red / alpha), (uint8_t)(green / alpha), (uint8_t)(blue / alpha),
            (uint8_t)((alpha + 2) / 4)});
    }
}

static void mask_paint(rmgui_fb_t *fb, rmgui_rect_t r, int id, rmgui_color_t ink)
{
    int x, y, sx, sy;
    for (y = 0; y < r.h; ++y) for (x = 0; x < r.w; ++x) {
        int coverage = 0;
        rmgui_color_t c = ink;
        for (sy = 0; sy < 2; ++sy) for (sx = 0; sx < 2; ++sx) {
            float u = ((float)x + 0.25f + sx * 0.5f) * 48 / r.w;
            float v = ((float)y + 0.25f + sy * 0.5f) * 48 / r.h;
            int hit;
            if (id == DESKTOP_MASK_MAGNIFIER)
                hit = (disk(u,v,20,20,11) && !disk(u,v,20,20,8)) || stroke(u,v,28,28,39,39,2);
            else if (id == DESKTOP_MASK_POWER)
                hit = (disk(u,v,24,25,14) && !disk(u,v,24,25,11) && !(v<21 && u>18 && u<30)) || stroke(u,v,24,8,24,24,2);
            else if (id == DESKTOP_MASK_DISCLOSURE)
                hit = v>=18 && v<=31 && u>=12+(v-18) && u<=36-(v-18);
            else {
                if (id == DESKTOP_MASK_FORWARD) u = 48-u;
                hit = stroke(u,v,27,12,15,24,2) || stroke(u,v,15,24,27,36,2);
            }
            coverage += hit;
        }
        c.a = (uint8_t)(ink.a * coverage / 4);
        pixel(fb, r.x+x, r.y+y, c);
    }
}

static void wallpaper_paint(rmgui_fb_t *fb, int vista, const sk_material_palette_t *p)
{
    int x,y;
    int light_scheme = luminance(p->background) > luminance(p->foreground);
    rmgui_color_t shade = light_scheme ? p->foreground : p->background;
    rmgui_color_t tint = blend(p->accent, p->focus, 64);
    rmgui_color_t field = blend(tint, p->background, light_scheme ? 32 : 160);
    rmgui_color_t tiger_top = blend(field, p->surface, 96);
    rmgui_color_t tiger_mid = blend(field, shade, 64);
    rmgui_color_t tiger_bottom = blend(field, shade, 112);
    rmgui_color_t tiger_sweep = blend(tiger_top, light_scheme ? p->background : p->accent, 128);
    rmgui_color_t vista_top = blend(tint, p->background, light_scheme ? 8 : 160);
    rmgui_color_t vista_green = blend(p->decorative_string, p->background, light_scheme ? 8 : 160);
    rmgui_color_t vista_flare = blend(p->decorative_number, p->background, light_scheme ? 8 : 192);
    for(y=0;y<fb->height;++y) {
        float v=(float)y/(float)fb->height;
        for(x=0;x<fb->width;++x) {
            float u=(float)x/(float)fb->width, d, strength;
            rmgui_color_t c;
            if(!vista) {
                c=v<0.5f?blend(tiger_top,tiger_mid,(int)(v*512)):blend(tiger_mid,tiger_bottom,(int)((v-0.5f)*512));
                d=v-(0.78f-0.47f*u-0.22f*u*u);
                if(d>0 && d<0.24f) c=blend(c,tiger_sweep,(int)((0.24f-d)*190));
                d=v-(0.34f-0.26f*u+0.08f*u*u);
                if(d>0 && d<0.19f) c=blend(c,tiger_sweep,(int)((0.19f-d)*245));
            } else {
                int brightness = (int)(155 + 65*v + 35*(1-u));
                int ribbon;
                c = blend(vista_top, vista_green, (int)((1-u)*v*200));
                c = blend(c, shade, 256-brightness);
                d = v-(0.20f+2.20f*u-1.90f*u*u);
                strength = 1.0f-fabsf(d)/0.22f;
                if (strength>0) c = blend(c, blend(vista_green, vista_flare, 72), (int)(strength*195));
                d = (v-0.86f)*(v-0.86f)*8+(u-0.46f)*(u-0.46f)*2;
                strength = 1-d/0.28f;
                if (strength>0) c = blend(c, vista_flare, (int)(strength*230));
                for (ribbon = 0; ribbon < 3; ++ribbon) {
                    d = v-(0.72f+0.35f*u-0.80f*u*u + ribbon*0.027f);
                    strength = 1-fabsf(d)/0.013f;
                    if (strength>0) c = blend(c, vista_flare, (int)(strength*(0.25f+u*0.75f)*110));
                }
                d = u-(0.32f+0.12f*v*v);
                if (fabsf(d)<0.025f) c = blend(c, vista_top, (int)((0.025f-fabsf(d))*2600*(1-v)));
            }
            pixel(fb,x,y,c);
        }
    }
}

int desktop_art_prepare(int skin, const sk_material_palette_t *p, int scale, int width, int height,
                        char *error, size_t cap)
{
    static const int sizes[4]={16,24,32,48};
    desktop_art_t next={0};
    rmgui_fb_t atlas={0}, wallpaper={0};
    int row, col, x, y=0, pitch, atlas_width=0, atlas_changed, wallpaper_changed;
    if(error && cap) error[0]='\0';
    if(!p || (skin!=SK_LION && skin!=SK_EXPERIENCE) || scale<1 || scale>400 || width<=0 || height<=0 ||
       width>INT_MAX/4/height) goto fail;
    atlas_changed=!cache.atlas.pixels || cache.art.skin!=skin || cache.art.scale_percent!=scale || memcmp(&cache.palette,p,sizeof *p)!=0;
    wallpaper_changed=!cache.wallpaper.pixels || cache.art.skin!=skin ||
                      memcmp(&cache.palette,p,sizeof *p)!=0;
    if(!atlas_changed && !wallpaper_changed) return 0;
    next=cache.art;
    next.skin=skin; next.scale_percent=scale;
    next.wallpaper_id=skin==SK_LION?DESKTOP_WALLPAPER_TIGER:DESKTOP_WALLPAPER_VISTA;
    if(atlas_changed) {
        pitch = (48*scale+99)/100 + 2*((scale+99)/100);
        for (col = 0; col < 4; ++col)
            atlas_width += (sizes[col]*scale+99)/100 + (scale+99)/100;
        if(rmgui_fb_alloc(&atlas,atlas_width,pitch*(DESKTOP_ICON_COUNT+DESKTOP_MASK_COUNT+1))!=0) goto fail;
        memset(atlas.pixels,0,(size_t)atlas.width*(size_t)atlas.height*4);
        for(row=0;row<DESKTOP_ICON_COUNT+DESKTOP_MASK_COUNT;++row) {
            x=0;
            for(col=0;col<4;++col) {
                int side=(sizes[col]*scale+99)/100;
                rmgui_rect_t r={x,y,side,side};
                if(row<DESKTOP_ICON_COUNT) { next.icons[row][col]=r; icon_paint(&atlas,r,row,p); }
                else { next.masks[row-DESKTOP_ICON_COUNT][col]=r; mask_paint(&atlas,r,row-DESKTOP_ICON_COUNT,p->foreground); }
                x+=side+(scale+99)/100;
            }
            y+=pitch;
        }
        next.globe_menu=(rmgui_rect_t){0,y,(16*scale+99)/100,(16*scale+99)/100};
        next.globe_orb=(rmgui_rect_t){next.globe_menu.w+1,y,(36*scale+99)/100,(36*scale+99)/100};
        if (cache.atlas.pixels && cache.art.scale_percent == scale) {
            memcpy(atlas.pixels + (size_t)y * (size_t)atlas.width * 4,
                   cache.atlas.pixels + (size_t)cache.art.globe_menu.y * (size_t)cache.atlas.width * 4,
                   (size_t)pitch * (size_t)atlas.width * 4);
        } else if(taskbar_globe_bake(&atlas,next.globe_menu)!=0 ||
                  taskbar_globe_bake(&atlas,next.globe_orb)!=0) goto fail;
        next.chrome[DESKTOP_CHROME_INK]=p->foreground;
        next.chrome[DESKTOP_CHROME_INACTIVE_INK]=p->muted;
        next.chrome[DESKTOP_CHROME_LIGHT_INK]=light(p);
        next.chrome[DESKTOP_CHROME_SHADOW]=p->shadow;
        next.chrome[DESKTOP_CHROME_TOP]=blend(p->base,light(p),40);
        next.chrome[DESKTOP_CHROME_MIDDLE]=p->base;
        next.chrome[DESKTOP_CHROME_BOTTOM]=blend(p->base,p->shadow,24);
        next.chrome[DESKTOP_CHROME_EDGE]=p->border;
        next.chrome[DESKTOP_CHROME_HIGHLIGHT]=light(p);
        if (skin == SK_LION) {
            next.chrome[DESKTOP_CHROME_TOP]=blend(p->panel,light(p),192);
            next.chrome[DESKTOP_CHROME_MIDDLE]=blend(p->panel,p->border,32);
            next.chrome[DESKTOP_CHROME_BOTTOM]=p->panel;
        }
        next.chrome[DESKTOP_CHROME_NAV_TOP]=blend(p->surface,p->accent,32);
        next.chrome[DESKTOP_CHROME_NAV_MIDDLE]=blend(p->surface,p->shadow,80);
        next.chrome[DESKTOP_CHROME_NAV_BOTTOM]=blend(p->surface,p->shadow,144);
    }
    if(wallpaper_changed) {
        if(rmgui_fb_alloc(&wallpaper,2048,1024)!=0) goto fail;
        wallpaper_paint(&wallpaper,skin==SK_EXPERIENCE,p);
    }
    skins_cache_clear();
    if(atlas_changed) { rmgui_fb_free(&cache.atlas); cache.atlas=atlas; cache.palette=*p; }
    if(wallpaper_changed) { rmgui_fb_free(&cache.wallpaper); cache.wallpaper=wallpaper; }
    next.generation=cache.art.generation+1;
    next.atlas=&cache.atlas; next.wallpaper=&cache.wallpaper; cache.art=next;
    return 0;
fail:
    rmgui_fb_free(&atlas); rmgui_fb_free(&wallpaper);
    if(error && cap) (void)snprintf(error,cap,"desktop art preparation failed");
    return -1;
}

const desktop_art_t *desktop_art_current(void)
{
    return cache.atlas.pixels ? &cache.art : NULL;
}

void desktop_art_shutdown(void)
{
    rmgui_fb_free(&cache.atlas); rmgui_fb_free(&cache.wallpaper);
    memset(&cache,0,sizeof cache);
}
