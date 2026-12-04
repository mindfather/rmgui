#include "native_metrics.h"
#include <math.h>
#include <string.h>
#include <limits.h>

static double maximum(double a, double b) { return a > b ? a : b; }
static int clamp(int x, int n) { return x < 0 ? 0 : x >= n ? n-1 : x; }
static uint8_t channel(native_image im, int x, int y, int c)
{ return im.rgba[(size_t)y*im.stride+(size_t)x*4+(size_t)c]; }
static double filtered(native_image im, int x, int y, int c)
{
    static const int weights[3]={1,2,1};
    double sum=0;
    for (int dy=-1;dy<=1;++dy)
        for (int dx=-1;dx<=1;++dx)
            sum+=weights[dy+1]*weights[dx+1]*channel(im,
                clamp(x+dx,im.width),clamp(y+dy,im.height),c);
    return sum/16;
}
static int coverage(native_image im, const uint8_t *a, int x, int y)
{ return a ? a[(size_t)y*(size_t)im.width+(size_t)x] : channel(im,x,y,3); }
static int in_rect(native_rect r, int x, int y)
{ return x>=r.x && y>=r.y && (int64_t)x<(int64_t)r.x+r.w && (int64_t)y<(int64_t)r.y+r.h; }
static int region(const native_roi *m, int w, int x, int y)
{ return m->regions ? m->regions[(size_t)y*(size_t)w+(size_t)x] : 0; }
static int selected(const native_roi *m, int w, int x, int y, int selection)
{ return in_rect(m->roi,x,y) && (!selection || (region(m,w,x,y)&selection)); }
static int valid(native_image a)
{
    return a.width>=0 && a.height>=0 && a.width<=INT_MAX/4 &&
        a.stride>=(size_t)a.width*4 &&
        (!a.width || !a.height || (a.rgba && a.stride<=SIZE_MAX/(size_t)a.height));
}
static double directed_distance(native_image a, native_image b,
    const uint8_t *ac, const uint8_t *bc, const native_roi *m, int selection)
{
    double result=0, absent=hypot(a.width,a.height);
    for (int y=0;y<a.height;++y) for (int x=0;x<a.width;++x) {
        if (!selected(m,a.width,x,y,selection) || coverage(a,ac,x,y)<128 || coverage(b,bc,x,y)>=128) continue;
        double best=absent*absent;
        for (int yy=0;yy<b.height;++yy) for (int xx=0;xx<b.width;++xx) {
            if (!selected(m,b.width,xx,yy,selection) || coverage(b,bc,xx,yy)<128) continue;
            double dx=(double)x-xx,dy=(double)y-yy;
            double d=dx*dx+dy*dy;
            if (d<best) best=d;
        }
        result=maximum(result,sqrt(best));
    }
    return result;
}
static int failure(native_report *r, const char *name, double value, double limit)
{
    if (limit<0 || value<=limit) return 0;
    r->pass=0; r->failed_metric=name; r->failed_value=value;
    r->failed_threshold=limit; return 1;
}
#define GATE(field,limit) do { if (failure(r,#field,r->field,(limit))) return 0; } while (0)
static int gates(native_class op, const native_roi *m, native_report *r,
    int coverage_max, int exact_coverage_max)
{
    const native_tolerance *t=m->reference_contract==NATIVE_REFERENCE_ROUNDED_AA ?
        &native_rounded_aa_tolerance : &native_tolerances[op];
    int hardware=m->hardware_translucent && native_hardware_blend_class(op);
    r->pass=1; r->failed_metric="none";
    if (t->policy==NATIVE_EFFECT && failure(r,"exact_coverage_max",exact_coverage_max,0)) return 0;
    GATE(untouched_max,0);
    GATE(locked_max,1);
    GATE(interior_max,hardware ? native_hardware_translucent.interior_max : t->interior_max);
    GATE(interior_mae,hardware ? native_hardware_translucent.interior_mae : t->interior_mae);
    GATE(edge_max,t->edge_max);
    GATE(edge_mae,t->edge_mae);
    GATE(edge_percent_gt64,t->edge_gt64);
    if (op==NATIVE_PARTICLES) {
        GATE(legacy_edge_max,native_tolerances[NATIVE_LINE].edge_max);
        GATE(legacy_edge_mae,native_tolerances[NATIVE_LINE].edge_mae);
    }
    GATE(interior_percent_gt8,t->source_gt8);
    GATE(interior_percent_gt16,t->source_gt16);
    GATE(alpha_interior_max,t->alpha_max);
    GATE(roi_filtered_mae,t->filtered_roi);
    GATE(boundary_displacement,t->displacement);
    if (t->coverage_percent>=0 && r->coverage_error_percent>t->coverage_percent &&
        r->coverage_error_pixels>t->coverage_pixels) {
        if (failure(r,"coverage_error_percent",r->coverage_error_percent,t->coverage_percent)) return 0;
    }
    /* One-code EFFECT coverage may bypass relative energy, but a centroid
     * defined by two nonzero masses remains subject to its spatial limit. */
    if (t->policy!=NATIVE_EFFECT || coverage_max>1 ||
        (r->reference_alpha_energy>0 && r->candidate_alpha_energy>0))
        GATE(centroid_shift,t->centroid);
    if (t->policy!=NATIVE_EFFECT || coverage_max>1)
        GATE(alpha_energy_error_percent,t->energy);
    if (t->policy==NATIVE_EFFECT) GATE(omitted_support,0);
    if (m->require_fractional && (r->edge_pixels || r->legacy_edge_pixels) && r->fractional_pixels==0) {
        r->pass=0; r->failed_metric="fractional_pixels";
        r->failed_value=0; r->failed_threshold=1; return 0;
    }
    if (m->grayscale) GATE(colored_fringe,2);
    if (op==NATIVE_GLYPH) { GATE(ink_max,32); GATE(ink_mae,4); }
    if (!m->crop) {
        GATE(mae,2);
        GATE(filtered_mae,1);
    }
    return 1;
}
#undef GATE

int native_compare(native_class op, native_image a, native_image b,
    const native_roi *meta, native_report *r)
{
    native_roi all={.roi={0,0,a.width,a.height}};
    const native_roi *m=meta ? meta : &all;
    memset(r,0,sizeof *r);
    r->failed_metric="invalid_input";
    if (op<0 || op>=NATIVE_CLASS_COUNT || !valid(a) || !valid(b) ||
        a.width!=b.width || a.height!=b.height || m->roi.w<0 || m->roi.h<0 ||
        m->filtered_support<0 ||
        (m->reference_contract!=NATIVE_REFERENCE_CPU_PUBLIC &&
         m->reference_contract!=NATIVE_REFERENCE_ROUNDED_AA) ||
        (m->reference_contract==NATIVE_REFERENCE_ROUNDED_AA && op!=NATIVE_ROUNDED)) return 0;
    if (op==NATIVE_ROUNDED)
        r->rounded_contract=m->reference_contract==NATIVE_REFERENCE_ROUNDED_AA ?
            "display-rounded-aa-v1" : "cpu-public-api";
    int selection=0;
    for (int y=0;y<a.height;++y) for (int x=0;x<a.width;++x) {
        if (!in_rect(m->roi,x,y)) continue;
        int flags=region(m,a.width,x,y);
        if (flags&NATIVE_REGION_INK) selection=NATIVE_REGION_INK;
        else if (!selection && (flags&NATIVE_REGION_EFFECT)) selection=NATIVE_REGION_EFFECT;
    }
    double sum=0, lp=0, lpa=0, insum=0, edgesum=0, roilp=0, inksum=0;
    double legacy_edgesum=0;
    double refsum=0,candsum=0,refx=0,refy=0,candx=0,candy=0,covdiff=0;
    int coverage_max=0,exact_coverage_max=0;
    size_t local_pixels=0, in_gt8=0,in_gt16=0,edge_gt64=0;
    size_t gt[4]={0,0,0,0};
    static const int levels[4]={4,8,16,64};
    for (int y=0;y<a.height;++y) for (int x=0;x<a.width;++x) {
        double e=0,pixel_sum=0,pixel_lp=0;
        for (int c=0;c<4;++c) {
            double d=fabs((double)channel(a,x,y,c)-channel(b,x,y,c));
            double ld=fabs(filtered(a,x,y,c)-filtered(b,x,y,c));
            r->max_channel[c]=maximum(r->max_channel[c],d);
            e=maximum(e,d); pixel_sum+=d; pixel_lp+=ld;
            if (c==3) lpa+=ld;
        }
        sum+=pixel_sum; lp+=pixel_lp; r->max_error=maximum(r->max_error,e);
        ++r->pixels;
        for (int j=0;j<4;++j) if (e>levels[j]) ++gt[j];
        int flags=region(m,a.width,x,y);
        if (flags&NATIVE_REGION_LOCK) r->locked_max=maximum(r->locked_max,e);
        if (flags&NATIVE_REGION_UNTOUCHED) r->untouched_max=maximum(r->untouched_max,e);
        if (!selected(m,a.width,x,y,selection)) continue;
        ++local_pixels; roilp+=pixel_lp;
        int ac=coverage(a,m->reference_coverage,x,y),bc=coverage(b,m->candidate_coverage,x,y);
        int difference=ac>bc ? ac-bc : bc-ac;
        if (difference>coverage_max) coverage_max=difference;
        if ((flags&NATIVE_REGION_COVERAGE_EXACT) && difference>exact_coverage_max)
            exact_coverage_max=difference;
        refsum+=ac; candsum+=bc;
        r->reference_alpha_max=maximum(r->reference_alpha_max,ac);
        r->candidate_alpha_max=maximum(r->candidate_alpha_max,bc);
        refx+=(double)x*ac; refy+=(double)y*ac;
        candx+=(double)x*bc; candy+=(double)y*bc;
        covdiff+=fabs((double)ac-bc);
        if ((flags&NATIVE_REGION_SUPPORT) && ac>=NATIVE_SUPPORT_ALPHA_MIN && !bc) ++r->omitted_support;
        if (flags&NATIVE_REGION_EFFECT) ++r->effect_pixels;
        if (flags&NATIVE_REGION_INK) {
            ++r->ink_pixels; inksum+=pixel_sum; r->ink_max=maximum(r->ink_max,e);
        }
        double rg=((double)channel(b,x,y,0)-channel(b,x,y,1))-
            ((double)channel(a,x,y,0)-channel(a,x,y,1));
        double gb=((double)channel(b,x,y,1)-channel(b,x,y,2))-
            ((double)channel(a,x,y,1)-channel(a,x,y,2));
        r->colored_fringe=maximum(r->colored_fringe,maximum(fabs(rg),fabs(gb)));
        if (flags&NATIVE_REGION_EDGE) {
            if (op==NATIVE_PARTICLES && (flags&NATIVE_REGION_LEGACY_STREAK)) {
                ++r->legacy_edge_pixels; legacy_edgesum+=pixel_sum;
                r->legacy_edge_max=maximum(r->legacy_edge_max,e);
            } else {
                ++r->edge_pixels; edgesum+=pixel_sum; r->edge_max=maximum(r->edge_max,e);
                if (e>64) ++edge_gt64;
            }
            if (bc>0 && bc<255) ++r->fractional_pixels;
        } else {
            ++r->interior_pixels; insum+=pixel_sum;
            r->interior_max=maximum(r->interior_max,e);
            r->alpha_interior_max=maximum(r->alpha_interior_max,
                fabs((double)channel(a,x,y,3)-channel(b,x,y,3)));
            if (e>8) ++in_gt8;
            if (e>16) ++in_gt16;
        }
    }
    if (r->pixels) {
        r->mae=sum/(4*(double)r->pixels); r->filtered_mae=lp/(4*(double)r->pixels);
        r->filtered_alpha_mae=lpa/r->pixels;
        for (int j=0;j<4;++j) r->percent_gt[j]=100.0*gt[j]/r->pixels;
    }
    if (r->interior_pixels) {
        r->interior_mae=insum/(4*(double)r->interior_pixels);
        r->interior_percent_gt8=100.0*in_gt8/r->interior_pixels;
        r->interior_percent_gt16=100.0*in_gt16/r->interior_pixels;
    }
    if (r->edge_pixels) {
        r->edge_mae=edgesum/(4*(double)r->edge_pixels);
        r->edge_percent_gt64=100.0*edge_gt64/r->edge_pixels;
    }
    if (r->legacy_edge_pixels) r->legacy_edge_mae=legacy_edgesum/(4*(double)r->legacy_edge_pixels);
    if (local_pixels) r->roi_filtered_mae=roilp/(4*(double)(local_pixels>(size_t)m->filtered_support ?
        local_pixels : (size_t)m->filtered_support));
    if (r->ink_pixels) r->ink_mae=inksum/(4*(double)r->ink_pixels);
    r->coverage_disagreement_pixels=covdiff/255;
    r->coverage_disagreement_percent=refsum ? 100*covdiff/refsum : (covdiff ? 100 : 0);
    r->coverage_error_pixels=fabs(refsum-candsum)/255;
    r->coverage_error_percent=refsum ? 100*fabs(refsum-candsum)/refsum : (candsum ? 100 : 0);
    r->reference_alpha_energy=refsum; r->candidate_alpha_energy=candsum;
    r->alpha_energy_error_percent=r->coverage_error_percent;
    if (refsum && candsum) r->centroid_shift=hypot(refx/refsum-candx/candsum,refy/refsum-candy/candsum);
    else if (refsum || candsum) r->centroid_shift=hypot(a.width,a.height);
    if (native_tolerances[op].displacement>=0)
        r->boundary_displacement=maximum(directed_distance(a,b,m->reference_coverage,m->candidate_coverage,m,selection),
            directed_distance(b,a,m->candidate_coverage,m->reference_coverage,m,selection));
    return gates(op,m,r,coverage_max,exact_coverage_max);
}

void native_report_print(FILE *out, native_class op, const native_report *r)
{
    fprintf(out,"{\"class\":\"%s\",\"pass\":%s,\"failed_metric\":\"%s\",\"failed_value\":%.17g,\"failed_threshold\":%.17g",
        op>=0 && op<NATIVE_CLASS_COUNT ? native_tolerances[op].name : "INVALID",r->pass ? "true" : "false",r->failed_metric,r->failed_value,r->failed_threshold);
    fputs(",\"rounded_contract\":",out);
    if (r->rounded_contract) fprintf(out,"\"%s\"",r->rounded_contract);
    else fputs("null",out);
    fprintf(out,",\"max_channel\":[%.17g,%.17g,%.17g,%.17g],\"percent_gt\":[%.17g,%.17g,%.17g,%.17g]",
        r->max_channel[0],r->max_channel[1],r->max_channel[2],r->max_channel[3],
        r->percent_gt[0],r->percent_gt[1],r->percent_gt[2],r->percent_gt[3]);
#define PRINT(field) fprintf(out,",\"" #field "\":%.17g",(double)r->field)
    PRINT(max_error); PRINT(mae); PRINT(filtered_mae); PRINT(filtered_alpha_mae);
    PRINT(interior_max); PRINT(interior_mae); PRINT(interior_percent_gt8); PRINT(interior_percent_gt16);
    PRINT(edge_max); PRINT(edge_mae); PRINT(edge_percent_gt64); PRINT(roi_filtered_mae);
    PRINT(legacy_edge_max); PRINT(legacy_edge_mae); PRINT(legacy_edge_pixels);
    PRINT(alpha_interior_max); PRINT(boundary_displacement); PRINT(coverage_error_percent);
    PRINT(coverage_error_pixels); PRINT(centroid_shift); PRINT(alpha_energy_error_percent);
    PRINT(reference_alpha_energy); PRINT(candidate_alpha_energy);
    PRINT(reference_alpha_max); PRINT(candidate_alpha_max);
    PRINT(coverage_disagreement_percent); PRINT(coverage_disagreement_pixels);
    PRINT(ink_mae); PRINT(ink_max); PRINT(locked_max); PRINT(untouched_max); PRINT(omitted_support);
    PRINT(fractional_pixels); PRINT(colored_fringe); PRINT(pixels); PRINT(interior_pixels);
    PRINT(edge_pixels); PRINT(ink_pixels); PRINT(effect_pixels);
#undef PRINT
    fputs("}",out);
}
