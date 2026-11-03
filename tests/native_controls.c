#include "native_controls.h"
#include "draw_target.h"
#include <string.h>

/* Private fixture painter shared only by these two test translation units. */
int native_fixture_render_fault(const native_fixture *,int,uint8_t *,uint8_t *);

static const struct {
    const char *name;
    native_class op;
} controls[NATIVE_CONTROL_COUNT] = {
    {"swap-order",NATIVE_RECT},
    {"wrong-blend",NATIVE_BACKDROP_TILE},
    {"no-aa-disc",NATIVE_AA_DISC},
    {"no-aa-ring",NATIVE_AA_RING},
    {"no-aa-line",NATIVE_AA_LINE},
    {"no-aa-polygon",NATIVE_AA_POLYGON},
    {"no-aa-rounded",NATIVE_ROUNDED},
    {"reverse-gradient",NATIVE_GRADIENT_LINEAR},
    {"shift-hard-stop",NATIVE_GRADIENT_LINEAR},
    {"shift-clip-1px",NATIVE_NINE},
    {"shift-uv-1px",NATIVE_BLIT_FILTERED},
    {"shift-tile-1px",NATIVE_TILE},
    {"drop-glyph",NATIVE_GLYPH},
    {"stale-source-slot",NATIVE_BLIT},
    {"wrong-blur-epoch",NATIVE_BACKDROP_BLUR},
    {"omit-blur-apron",NATIVE_IMAGE_BLUR},
    {"omit-opacity-isolation",NATIVE_LAYER},
    {"omit-insertion-texture",NATIVE_COMPOSITE},
    {"flip-insertion-texture",NATIVE_COMPOSITE}
};

const char *native_control_name(native_control control)
{
    return control>=0 && control<NATIVE_CONTROL_COUNT ? controls[control].name : "invalid";
}

native_class native_control_class(native_control control)
{
    return control>=0 && control<NATIVE_CONTROL_COUNT ? controls[control].op : NATIVE_CLASS_COUNT;
}

static void remove_aa(const native_fixture *f,uint8_t *rgba,uint8_t *coverage)
{
    int w=f->reference.width,h=f->reference.height;
    rmgui_fb_t framebuffer={w,h,rgba};
    rmgui_target_t target=rmgui_target_cpu(&framebuffer);
    memcpy(rgba,f->initial,(size_t)w*(size_t)h*4);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) {
        size_t p=(size_t)y*(size_t)w+(size_t)x;
        coverage[p]=f->coverage[p]>=128 ? 255 : 0;
        if (coverage[p]!=0)
            rmgui_draw_pixel_to(&target,x,y,(rmgui_color_t){239,61,173,181});
    }
}

int native_control_apply(native_control control,const native_fixture *fixture,
    uint8_t *rgba,uint8_t *coverage)
{
    if (fixture==NULL || rgba==NULL || coverage==NULL || control<0 ||
        control>=NATIVE_CONTROL_COUNT || fixture->op!=controls[control].op ||
        rgba==fixture->rgba || coverage==fixture->coverage) return 0;
    if (control>=NATIVE_NO_AA_DISC && control<=NATIVE_NO_AA_ROUNDED) {
        remove_aa(fixture,rgba,coverage);
        return 1;
    }
    return native_fixture_render_fault(fixture,(int)control,rgba,coverage);
}

static uint8_t perturb(uint8_t value,int magnitude,int sign)
{
    int next=(int)value+sign*magnitude;
    if (next<0 || next>255) next=(int)value-sign*magnitude;
    return (uint8_t)next;
}

static void composite_coverage(const native_fixture *f,uint8_t *rgba,size_t p,uint8_t coverage)
{
    rmgui_fb_t framebuffer={f->reference.width,f->reference.height,rgba};
    rmgui_target_t target=rmgui_target_cpu(&framebuffer);
    memcpy(rgba+4*p,f->initial+4*p,4);
    rmgui_draw_pixel_to(&target,(int)(p%(size_t)framebuffer.width),
        (int)(p/(size_t)framebuffer.width),
        (rmgui_color_t){239,61,173,(uint8_t)((coverage*181+127)/255)});
}

void native_legal_standin(const native_fixture *f,uint8_t *rgba,uint8_t *coverage)
{
    size_t pixels=(size_t)f->reference.width*(size_t)f->reference.height;
    native_policy policy=f->op==NATIVE_ROUNDED &&
        f->meta.reference_contract==NATIVE_REFERENCE_ROUNDED_AA ?
        NATIVE_AA : native_tolerances[f->op].policy;
    size_t interior_count=0,edge_count=0;
    size_t pending=SIZE_MAX;
    int made_fractional=0;
    memcpy(rgba,f->rgba,pixels*4);
    memcpy(coverage,f->coverage,pixels);
    for (int y=f->meta.roi.y;y<f->meta.roi.y+f->meta.roi.h;++y)
        for (int x=f->meta.roi.x;x<f->meta.roi.x+f->meta.roi.w;++x) {
            size_t p=(size_t)y*(size_t)f->reference.width+(size_t)x;
            unsigned flags=f->regions[p];
            if (flags&(NATIVE_REGION_LOCK|NATIVE_REGION_UNTOUCHED)) continue;
            if (flags&NATIVE_REGION_EDGE) {
                if (policy==NATIVE_AA && coverage[p]>8 && coverage[p]<247) {
                    if (pending==SIZE_MAX) pending=p;
                    else {
                        /* A balanced transfer preserves integrated coverage exactly. */
                        coverage[pending]=(uint8_t)(coverage[pending]+8);
                        coverage[p]=(uint8_t)(coverage[p]-8);
                        composite_coverage(f,rgba,pending,coverage[pending]);
                        composite_coverage(f,rgba,p,coverage[p]);
                        pending=SIZE_MAX;
                        made_fractional=1;
                    }
                } else if (coverage[p]!=0 && !made_fractional &&
                    (policy==NATIVE_LEGACY || policy==NATIVE_AA)) {
                    coverage[p]=(uint8_t)(coverage[p]==255 ? 253 : perturb(coverage[p],1,1));
                    composite_coverage(f,rgba,p,coverage[p]);
                    made_fractional=1;
                }
                if (edge_count++%97==0) rgba[4*p]=perturb(rgba[4*p],1,1);
            } else if (coverage[p]!=0 || f->op==NATIVE_INVERT || f->op==NATIVE_CAPTURE) {
                if (interior_count++%97==0) {
                    int magnitude=policy==NATIVE_EXACT ? 1 : 2;
                    rgba[4*p]=perturb(rgba[4*p],magnitude,1);
                }
            }
        }
}
