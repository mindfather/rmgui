#include "native_controls.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static int agreement;
static size_t cases, failures;
static native_fixture fixture;
static uint8_t candidate[NATIVE_FIXTURE_MAX_PIXELS*4];
static uint8_t candidate_coverage[NATIVE_FIXTURE_MAX_PIXELS];

static void hex(const uint8_t *p, size_t n)
{
    static const char digits[]="0123456789abcdef";
    if (!p) { fputs("null",stdout); return; }
    putchar('"');
    for (size_t i=0;i<n;++i) { putchar(digits[p[i]>>4]); putchar(digits[p[i]&15]); }
    putchar('"');
}
static void image_json(native_image im)
{
    printf("{\"width\":%d,\"height\":%d,\"stride\":%zu,\"rgba\":",im.width,im.height,im.stride);
    hex(im.rgba,im.width>0 && im.height>0 ? im.stride*(size_t)im.height : 0);
    putchar('}');
}
static void emit(const char *name, native_class op, native_image a, native_image b,
    const native_roi *m, const native_report *r)
{
    printf("{\"name\":\"%s\",\"class\":%d,\"reference\":",name,op);
    image_json(a); fputs(",\"candidate\":",stdout); image_json(b);
    if (!m) fputs(",\"meta\":null",stdout);
    else {
        size_t n=a.width>0 && a.height>0 ? (size_t)a.width*(size_t)a.height : 0;
        printf(",\"meta\":{\"roi\":{\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d},\"regions\":",m->roi.x,m->roi.y,m->roi.w,m->roi.h);
        hex(m->regions,n); fputs(",\"reference_coverage\":",stdout); hex(m->reference_coverage,n);
        fputs(",\"candidate_coverage\":",stdout); hex(m->candidate_coverage,n);
        printf(",\"require_fractional\":%d,\"grayscale\":%d,\"hardware_translucent\":%d,\"crop\":%d}",
            m->require_fractional,m->grayscale,m->hardware_translucent,m->crop);
    }
    fputs(",\"report\":",stdout); native_report_print(stdout,op,r); puts("}");
}
static native_report compare_case(const char *name, native_class op, native_image a,
    native_image b, const native_roi *m, int expected)
{
    native_report r;
    int pass=native_compare(op,a,b,m,&r);
    ++cases;
    if (pass!=expected) {
        ++failures;
        fprintf(stderr,"FAIL %s class=%s expected=%d actual=%d metric=%s value=%.17g threshold=%.17g\n",
            name,op>=0 && op<NATIVE_CLASS_COUNT ? native_tolerances[op].name : "INVALID",
            expected,pass,r.failed_metric,r.failed_value,r.failed_threshold);
    }
    if (agreement) emit(name,op,a,b,m,&r);
    return r;
}
static void assertion(int condition, const char *name)
{
    if (!condition) { ++failures; fprintf(stderr,"FAIL analytic metric %s\n",name); }
}

static void line_roi_limits(void)
{
    uint8_t a[9*9*4]={0},b[9*9*4]={0},regions[9*9]={0};
    uint8_t reference_coverage[9*9]={0},candidate_coverage[9*9]={0};
    native_image reference={a,9,9,9*4},candidate_image={b,9,9,9*4};
    size_t centre=4*9+4;
    regions[centre]=NATIVE_REGION_EDGE|NATIVE_REGION_EFFECT;
    reference_coverage[centre]=255; candidate_coverage[centre]=128;
    native_roi meta={.roi={0,0,9,9},.regions=regions,
        .reference_coverage=reference_coverage,.candidate_coverage=candidate_coverage,
        .require_fractional=1};
    for (int y=3;y<=5;++y) for (int x=3;x<=5;++x)
        memset(b+4*(y*9+x),5,4);
    native_report report=compare_case("line-filtered-roi-at-five",NATIVE_LINE,
        reference,candidate_image,&meta,1);
    assertion(report.roi_filtered_mae==5,"LINE inclusive filtered ROI 5");
    compare_case("rounded-filtered-roi-stays-three",NATIVE_ROUNDED,
        reference,candidate_image,&meta,0);
    ++b[4*centre];
    report=compare_case("line-filtered-roi-over-five",NATIVE_LINE,
        reference,candidate_image,&meta,0);
    assertion(strcmp(report.failed_metric,"roi_filtered_mae")==0 &&
        report.roi_filtered_mae==5.0625,"LINE filtered ROI over 5 rejects");
    --b[4*centre];
    candidate_coverage[centre]=255;
    report=compare_case("line-no-aa-still-rejected",NATIVE_LINE,
        reference,candidate_image,&meta,0);
    assertion(strcmp(report.failed_metric,"fractional_pixels")==0,"LINE requires fractional coverage");
}

static void crop_limits(void)
{
    uint8_t a[3*3*4]={0},b[3*3*4],regions[3*3];
    uint8_t reference_coverage[3*3],candidate_coverage[3*3];
    memset(b,4,sizeof b); memset(regions,NATIVE_REGION_EDGE|NATIVE_REGION_EFFECT,sizeof regions);
    memset(reference_coverage,128,sizeof reference_coverage);
    memset(candidate_coverage,128,sizeof candidate_coverage);
    native_image reference={a,3,3,12},candidate_image={b,3,3,12};
    native_roi meta={.roi={0,0,3,3},.regions=regions,.reference_coverage=reference_coverage,
        .candidate_coverage=candidate_coverage,.require_fractional=1};
    native_report full=compare_case("crop-full-frame-still-rejects",NATIVE_LINE,
        reference,candidate_image,&meta,0);
    assertion(strcmp(full.failed_metric,"mae")==0,"full-frame MAE ceiling remains two");
    meta.crop=1;
    native_report crop=compare_case("crop-class-local-pass",NATIVE_LINE,
        reference,candidate_image,&meta,1);
    assertion(memcmp(&full,&crop,offsetof(native_report,pass))==0,
        "crop retains every numeric measurement");
    memset(b,6,sizeof b);
    crop=compare_case("crop-class-local-corruption",NATIVE_LINE,
        reference,candidate_image,&meta,0);
    assertion(strcmp(crop.failed_metric,"roi_filtered_mae")==0,"crop preserves class-local gate");
    meta.crop=0; memset(b,2,sizeof b);
    full=compare_case("crop-full-frame-filter-still-rejects",NATIVE_LINE,
        reference,candidate_image,&meta,0);
    assertion(strcmp(full.failed_metric,"filtered_mae")==0,"full-frame filtered ceiling remains one");
}


static void synthetic(void)
{
    uint8_t a[36]={0},b[36]={0},regions[9]={0},ac[9]={0},bc[9]={0};
    native_image ia={a,1,1,4},ib={b,1,1,4};
    native_roi m={.roi={0,0,1,1}};
    native_report r=compare_case("one-pixel-self",NATIVE_REPLACE,ia,ib,&m,1);
    assertion(r.mae==0 && r.pixels==1,"self exact zero");
    b[3]=4;
    r=compare_case("alpha-only",NATIVE_RECT,ia,ib,&m,0);
    assertion(r.max_channel[0]==0 && r.max_channel[3]==4 && r.mae==1 &&
        r.filtered_alpha_mae==4 && r.filtered_mae==1,"alpha-only low-pass clamps");
    memset(b,255,4);
    r=compare_case("saturated",NATIVE_COMPOSITE,ia,ib,&m,0);
    assertion(r.max_error==255 && r.mae==255 && r.percent_gt[3]==100,"saturated channels");
    memset(b,0,sizeof b); m.roi.w=0;
    r=compare_case("empty-roi",NATIVE_AA_DISC,ia,ib,&m,1);
    assertion(r.interior_pixels==0 && r.edge_pixels==0 && r.roi_filtered_mae==0,"empty local ROI");
    b[0]=255;
    r=compare_case("empty-roi-nondilution",NATIVE_RECT,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"mae")==0,"empty ROI preserves aggregate ceiling");
    b[0]=0;
    native_image empty={NULL,0,0,0};
    compare_case("zero-image",NATIVE_REPLACE,empty,empty,NULL,1);
    native_image mismatch={b,2,1,8};
    compare_case("invalid-dimensions",NATIVE_RECT,ia,mismatch,NULL,0);
    m.roi=(native_rect){0,0,-1,1};
    compare_case("invalid-roi",NATIVE_RECT,ia,ib,&m,0);
    ia=(native_image){a,5,1,20}; ib=(native_image){b,5,1,20};
    b[0]=1;
    r=compare_case("exact-mae-at-limit",NATIVE_REPLACE,ia,ib,NULL,1);
    assertion(r.interior_mae==.05,"inclusive exact MAE threshold");
    b[1]=1;
    compare_case("exact-mae-over-limit",NATIVE_REPLACE,ia,ib,NULL,0);
    memset(b,0,sizeof b);
    ia=(native_image){a,1,1,4}; ib=(native_image){b,1,1,4};
    m=(native_roi){.roi={0,0,1,1},.hardware_translucent=1};
    b[0]=2;
    r=compare_case("hardware-translucent-at-limit",NATIVE_HLINE,ia,ib,&m,1);
    assertion(r.interior_max==2 && r.interior_mae==.5,"inclusive hardware rounding bound");
    b[1]=1;
    compare_case("hardware-translucent-over-limit",NATIVE_HLINE,ia,ib,&m,0);
    b[1]=0;
    compare_case("hardware-row-never-relaxes-replace",NATIVE_REPLACE,ia,ib,&m,0);
    compare_case("hardware-nine-at-limit",NATIVE_NINE,ia,ib,&m,1);
    compare_case("hardware-tile-at-limit",NATIVE_TILE,ia,ib,&m,1);
    compare_case("hardware-row-never-relaxes-blit",NATIVE_BLIT,ia,ib,&m,0);
    m.hardware_translucent=0;
    compare_case("opaque-source-retains-frozen-row",NATIVE_HLINE,ia,ib,&m,0);
    compare_case("opaque-nine-retains-strict-row",NATIVE_NINE,ia,ib,&m,0);
    compare_case("opaque-tile-retains-strict-row",NATIVE_TILE,ia,ib,&m,0);
    b[0]=3; m.hardware_translucent=1;
    compare_case("hardware-translucent-max-plus-one",NATIVE_RECT,ia,ib,&m,0);
    m.hardware_translucent=0;
    ia=(native_image){a,5,1,20}; ib=(native_image){b,5,1,20};
    memset(b,0,sizeof b);
    b[0]=4; b[4]=8; b[8]=16; b[12]=64; b[16]=65;
    r=compare_case("strict-percent-thresholds",NATIVE_GRADIENT_LINEAR,ia,ib,NULL,0);
    assertion(r.percent_gt[0]==80 && r.percent_gt[1]==60 &&
        r.percent_gt[2]==40 && r.percent_gt[3]==20,"strict greater-than percentages");
    memset(b,0,sizeof b);
    ia=(native_image){a,3,3,12}; ib=(native_image){b,3,3,12};
    m=(native_roi){.roi={0,0,3,3},.regions=regions,.reference_coverage=ac,.candidate_coverage=bc};
    a[16+3]=255; b[16+3]=255; ac[4]=255; bc[4]=255;
    b[16]=4;
    r=compare_case("filter-impulse",NATIVE_GRADIENT_LINEAR,ia,ib,&m,1);
    assertion(fabs(r.filtered_mae-1.0/9)<1e-12 && fabs(r.mae-1.0/9)<1e-12,"separable impulse integral");
    b[16]=5;
    compare_case("field-max-plus-one",NATIVE_GRADIENT_LINEAR,ia,ib,&m,0);
    b[16]=0; regions[4]=NATIVE_REGION_EDGE;
    bc[4]=254;
    r=compare_case("tiny-coverage-alternative",NATIVE_AA_DISC,ia,ib,&m,1);
    assertion(fabs(r.coverage_error_percent-100.0/255)<1e-12 &&
        fabs(r.coverage_error_pixels-1.0/255)<1e-12,"tiny area units");
    regions[4]=NATIVE_REGION_LOCK; b[16]=2;
    compare_case("locked-pixel",NATIVE_GRADIENT_LINEAR,ia,ib,&m,0);
    memset(b,0,sizeof b); bc[4]=0; bc[5]=255;
    memset(regions,0,sizeof regions); regions[4]=regions[5]=NATIVE_REGION_EFFECT;
    m.require_fractional=0;
    r=compare_case("effect-centroid-one-pixel",NATIVE_IMAGE_BLUR,ia,ia,&m,0);
    assertion(r.centroid_shift==1 && r.alpha_energy_error_percent==0 &&
        strcmp(r.failed_metric,"centroid_shift")==0,"centroid isolates translation");
    bc[5]=0; regions[4]=NATIVE_REGION_EFFECT|NATIVE_REGION_SUPPORT;
    r=compare_case("effect-empty-support",NATIVE_IMAGE_BLUR,ia,ia,&m,0);
    assertion(r.omitted_support==1 && r.alpha_energy_error_percent==100,"missing effect support");
    regions[3]=NATIVE_REGION_EFFECT; bc[3]=127; bc[5]=128;
    r=compare_case("effect-support-balanced-energy",NATIVE_IMAGE_BLUR,ia,ia,&m,0);
    assertion(r.alpha_energy_error_percent==0 && r.centroid_shift<.5 &&
        strcmp(r.failed_metric,"omitted_support")==0,"support detects compensated omission");
    memcpy(b,a,sizeof b); b[0]=1;
    memset(regions,0,sizeof regions); regions[0]=NATIVE_REGION_UNTOUCHED;
    r=compare_case("sigma-zero-copy",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"untouched_max")==0,"sigma-zero exact copy");
}
static void support_quantization(void)
{
    uint8_t a[20]={0},b[20]={0},regions[5]={0},ac[5]={0},bc[5]={0};
    native_image ia={a,5,1,20},ib={b,5,1,20};
    native_roi m={.roi={0,0,5,1},.regions=regions,
        .reference_coverage=ac,.candidate_coverage=bc};
    for (int x=0;x<5;++x) regions[x]=NATIVE_REGION_EFFECT|NATIVE_REGION_SUPPORT;
    ac[1]=ac[3]=1; ac[2]=200; bc[2]=202;
    ac[0]=ac[4]=bc[0]=bc[4]=30;
    for (int x=0;x<5;++x) { a[x*4+3]=ac[x]; b[x*4+3]=bc[x]; }
    native_report r=compare_case("support-alpha-one-balanced-quantization",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.omitted_support==0 && r.alpha_energy_error_percent==0 &&
        r.centroid_shift==0 && r.coverage_disagreement_pixels==4.0/255,
        "alpha one quantization preserves coverage accounting");
    ac[1]=ac[3]=NATIVE_SUPPORT_ALPHA_MIN; bc[2]=204;
    for (int x=0;x<5;++x) { a[x*4+3]=ac[x]; b[x*4+3]=bc[x]; }
    r=compare_case("support-alpha-two-compensated-energy",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.omitted_support==2 && r.alpha_energy_error_percent==0 &&
        r.centroid_shift==0 && strcmp(r.failed_metric,"omitted_support")==0,
        "alpha two compensated omission still rejects support");
    bc[2]=200; b[2*4+3]=bc[2];
    r=compare_case("support-alpha-two-uncompensated",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.omitted_support==2 && r.alpha_energy_error_percent<5 &&
        r.centroid_shift==0 && strcmp(r.failed_metric,"omitted_support")==0,
        "alpha two omission rejects below energy threshold");
}
static void low_energy_effects(void)
{
    enum { W=260 };
    uint8_t a[W*4]={0},b[W*4]={0},regions[W]={0};
    native_image ia={a,W,1,W*4},ib={b,W,1,W*4};
    native_roi m={.roi={0,0,W,1},.regions=regions};
    for (int x=0;x<W;++x) regions[x]=NATIVE_REGION_EFFECT|NATIVE_REGION_SUPPORT;
    a[10*4+3]=a[11*4+3]=a[13*4+3]=a[14*4+3]=1;
    b[11*4+3]=b[13*4+3]=2;
    for (int op=0;op<NATIVE_CLASS_COUNT;++op) {
        if (native_tolerances[op].policy!=NATIVE_EFFECT) continue;
        char name[96];
        snprintf(name,sizeof name,"subvisible-balanced-quantization-%s",native_tolerances[op].name);
        native_report r=compare_case(name,(native_class)op,ia,ib,&m,1);
        assertion(r.reference_alpha_energy==4 && r.candidate_alpha_energy==4 &&
            r.candidate_alpha_max==2 && r.centroid_shift==0 &&
            r.alpha_energy_error_percent==0,"subvisible balanced quantization reports standalone energy");
    }
    memset(a,0,sizeof a); memset(b,0,sizeof b);
    a[4+3]=1; b[(W-2)*4+3]=2;
    native_report r=compare_case("subvisible-extreme-centroid-bounded",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.centroid_shift==W-3 && r.alpha_energy_error_percent==100 &&
        r.reference_alpha_energy==1 && r.candidate_alpha_energy==2 &&
        r.candidate_alpha_max==2,"subvisible centroid and energy still reported");
    b[(W-2)*4+3]=3;
    r=compare_case("subvisible-alpha-three",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"candidate_alpha_max")==0 &&
        r.failed_value==3 && r.failed_threshold==2,"subvisible alpha maximum is absolute");
    memset(b,0,sizeof b);
    for (int x=100;x<132;++x) b[x*4+3]=2;
    r=compare_case("subvisible-spread-64-codevalues",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.candidate_alpha_energy==64 && r.centroid_shift>100,
        "subvisible spread retains energy and centroid evidence");
    b[132*4+3]=2;
    r=compare_case("subvisible-widened-spread",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.candidate_alpha_energy==66 && r.reference_alpha_max==1 &&
        r.candidate_alpha_max==2,"subvisible spread has no total-energy bound");
    memset(a,0,sizeof a); memset(b,0,sizeof b);
    for (int x=1;x<=40;++x) { a[x*4+3]=1; b[x*4+3]=2; }
    r=compare_case("subvisible-twofold-energy",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.reference_alpha_energy==40 && r.candidate_alpha_energy==80 &&
        r.alpha_energy_error_percent==100,"subvisible energy ratio remains reported");
    b[41*4+3]=2;
    r=compare_case("subvisible-more-than-twofold-energy",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.candidate_alpha_energy==82 && r.candidate_alpha_max==2,
        "subvisible twofold energy is not a visibility classifier");
    memset(a,0,sizeof a); memset(b,0,sizeof b);
    b[(W-2)*4+3]=1;
    r=compare_case("subvisible-zero-reference",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.reference_alpha_energy==0 && r.candidate_alpha_energy==1 &&
        r.centroid_shift==hypot(W,1) && r.alpha_energy_error_percent==100,
        "zero-reference tiny result retains missing-centroid report");
    a[4+3]=2; b[(W-2)*4+3]=2;
    r=compare_case("subvisible-undersupport",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.omitted_support==1 && strcmp(r.failed_metric,"omitted_support")==0,
        "subvisible classification never exempts support alpha two");
    uint8_t ac[W]={0},bc[W]={0};
    ac[1]=1; bc[W-2]=2;
    memset(a,255,sizeof a); memcpy(b,a,sizeof b);
    m.reference_coverage=ac; m.candidate_coverage=bc;
    r=compare_case("subvisible-opaque-root-standalone-energy",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.reference_alpha_energy==1 && r.candidate_alpha_energy==2 &&
        r.candidate_alpha_max==2 && r.max_error==0,
        "energy and maximum come from standalone coverage, not framebuffer alpha");
    bc[W-2]=3;
    r=compare_case("subvisible-opaque-root-standalone-alpha-three",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"candidate_alpha_max")==0,
        "opaque framebuffer cannot hide standalone alpha three");
}
static void visible_energy_effects(void)
{
    enum { W=260 };
    uint8_t a[W*4]={0},b[W*4]={0},regions[W]={0};
    native_image ia={a,W,1,W*4},ib={b,W,1,W*4};
    native_roi m={.roi={0,0,W,1},.regions=regions};
    for (int x=0;x<W;++x) regions[x]=NATIVE_REGION_EFFECT;
    for (int x=1;x<=127;++x) { a[x*4+3]=2; b[(x+1)*4+3]=2; }
    native_report r=compare_case("subvisible-boundary-254-shift",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.reference_alpha_energy==254 && r.candidate_alpha_energy==254 &&
        r.centroid_shift==1,"254 code values remain subvisible");
    a[128*4+3]=1; b[129*4+3]=1;
    r=compare_case("visible-boundary-255-self",NATIVE_IMAGE_BLUR,ia,ia,&m,1);
    assertion(r.reference_alpha_energy==255 && r.candidate_alpha_energy==255,
        "255 code values are visible inclusively");
    for (int op=0;op<NATIVE_CLASS_COUNT;++op) {
        if (native_tolerances[op].policy!=NATIVE_EFFECT) continue;
        char name[96];
        snprintf(name,sizeof name,"visible-boundary-255-shift-%s",native_tolerances[op].name);
        r=compare_case(name,(native_class)op,ia,ib,&m,0);
        assertion(r.reference_alpha_energy==255 && r.candidate_alpha_energy==255 &&
            r.candidate_alpha_max==2 && r.centroid_shift==1 && r.max_error==2 &&
            strcmp(r.failed_metric,"centroid_shift")==0,
            "genuine shifted visible image rejects despite subvisible per-pixel alpha");
    }
    for (int x=1;x<=128;++x) b[x*4+3]=1;
    b[129*4+3]=0;
    r=compare_case("visible-boundary-255-wrong-energy",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.reference_alpha_energy==255 && r.candidate_alpha_energy==128 &&
        r.centroid_shift<.5 && strcmp(r.failed_metric,"alpha_energy_error_percent")==0,
        "visible wrong energy rejects independently of centroid");
    a[128*4+3]=2; memset(b,0,sizeof b);
    for (int x=2;x<=129;++x) b[x*4+3]=2;
    r=compare_case("visible-above-boundary-shift",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.reference_alpha_energy==256 && r.candidate_alpha_energy==256 &&
        r.centroid_shift==1 && strcmp(r.failed_metric,"centroid_shift")==0,
        "above-boundary translation keeps frozen centroid bound");
    memset(b,0,sizeof b);
    for (int x=1;x<=128;++x) b[x*4+3]=1;
    r=compare_case("visible-above-boundary-wrong-energy",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.reference_alpha_energy==256 && r.candidate_alpha_energy==128 &&
        r.centroid_shift==0 && r.alpha_energy_error_percent==50 &&
        strcmp(r.failed_metric,"alpha_energy_error_percent")==0,
        "above-boundary wrong energy keeps frozen five-percent bound");
    memset(a,0,sizeof a); memset(b,0,sizeof b);
    a[10*4+3]=3; b[10*4+3]=3;
    r=compare_case("low-energy-bright-peak-self",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.reference_alpha_energy==3 && r.reference_alpha_max==3 &&
        r.candidate_alpha_max==3,"peak above two retains normal gates even below energy255");
    b[10*4+3]=0; b[11*4+3]=3;
    r=compare_case("low-energy-bright-peak-shift",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.centroid_shift==1 && strcmp(r.failed_metric,"centroid_shift")==0,
        "bright small effect shift still rejects");
    b[11*4+3]=0; b[10*4+3]=6;
    r=compare_case("low-energy-bright-peak-wrong-energy",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.alpha_energy_error_percent==100 && strcmp(r.failed_metric,"alpha_energy_error_percent")==0,
        "bright small effect relative energy still rejects");
}
static void legacy_particle_streak(void)
{
    enum { W=32, H=32, DOT=20*W+16, RECT=21*W+16, AA_EDGE=19*W+16 };
    uint8_t a[W*H*4]={0},b[W*H*4]={0},legal[W*H*4]={0},regions[W*H]={0};
    native_image ia={a,W,H,W*4},ib={b,W,H,W*4};
    native_roi m={.roi={8,8,16,16},.regions=regions,.require_fractional=1};
    for (int particle=0;particle<2;++particle) for (int i=0;i<4;++i) {
        int x=10+particle*8+i,y=10+i;
        a[(y*W+x)*4+3]=255;
        for (int dx=-1;dx<=1;++dx) {
            int p=y*W+x+dx;
            regions[p]=NATIVE_REGION_EDGE|NATIVE_REGION_LEGACY_STREAK;
            legal[p*4+3]=(uint8_t)(dx ? 56 : 143);
        }
    }
    a[DOT*4+3]=legal[DOT*4+3]=200;
    a[RECT*4+3]=legal[RECT*4+3]=200;
    regions[AA_EDGE]=NATIVE_REGION_EDGE;
    regions[AA_EDGE+1]=NATIVE_REGION_EDGE;
    memcpy(b,legal,sizeof b);
    native_report r=compare_case("legacy-particle-binary-streak-smoothed",NATIVE_PARTICLES,ia,ib,&m,1);
    assertion(r.legacy_edge_pixels==24 && r.edge_pixels==2 &&
        r.legacy_edge_max==112 && r.legacy_edge_mae>16 &&
        r.fractional_pixels==24 && r.coverage_error_pixels==0 &&
        r.boundary_displacement==0,"legacy streak has separate edge accounting");
    for (int p=0;p<W*H;++p) regions[p]&=(uint8_t)~NATIVE_REGION_LEGACY_STREAK;
    r=compare_case("untagged-particle-binary-streak",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(r.legacy_edge_pixels==0 && strcmp(r.failed_metric,"edge_max")==0,
        "untagged particle edge stays analytic AA");
    for (int particle=0;particle<2;++particle) for (int i=0;i<4;++i)
        for (int dx=-1;dx<=1;++dx)
            regions[(10+i)*W+10+particle*8+i+dx]|=NATIVE_REGION_LEGACY_STREAK;
    r=compare_case("legacy-streak-flag-never-relaxes-emboss",NATIVE_EMBOSS,ia,ib,&m,0);
    assertion(r.legacy_edge_pixels==0 && strcmp(r.failed_metric,"edge_max")==0,
        "legacy flag is particle-only");
    compare_case("legacy-streak-flag-never-relaxes-disc",NATIVE_AA_DISC,ia,ib,&m,0);
    memcpy(b,a,sizeof b);
    r=compare_case("legacy-particle-no-AA",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"fractional_pixels")==0 &&
        r.fractional_pixels==0,"binary particle control requires native fractional coverage");
    memset(b,0,sizeof b); b[DOT*4+3]=b[RECT*4+3]=200;
    r=compare_case("legacy-particle-dropped-streaks",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(r.coverage_error_pixels==8 &&
        r.boundary_displacement>native_tolerances[NATIVE_PARTICLES].displacement &&
        strcmp(r.failed_metric,"boundary_displacement")==0,"missing streaks fail spatial coverage");
    memcpy(b,legal,sizeof b);
    for (int i=0;i<4;++i) for (int dx=-1;dx<=1;++dx)
        b[((10+i)*W+18+i+dx)*4+3]=0;
    r=compare_case("legacy-particle-wrong-count",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(r.coverage_error_pixels==4 &&
        r.boundary_displacement>native_tolerances[NATIVE_PARTICLES].displacement &&
        strcmp(r.failed_metric,"boundary_displacement")==0,"one of two missing particles rejects spatial coverage");
    memcpy(b,legal,sizeof b); b[DOT*4]=32;
    r=compare_case("legacy-particle-wrong-blend",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"interior_max")==0,"wrong blend fails strict particle interior");
    memcpy(b,legal,sizeof b); b[DOT*4]=5;
    regions[DOT]=NATIVE_REGION_LEGACY_STREAK;
    r=compare_case("legacy-flag-without-edge-keeps-dot-strict",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(r.interior_max==5 && r.legacy_edge_pixels==24 &&
        strcmp(r.failed_metric,"interior_max")==0,"legacy tag alone never discounts interior");
    memcpy(b,legal,sizeof b); b[RECT*4]=5;
    r=compare_case("legacy-streak-keeps-rectangle-strict",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"interior_max")==0,"particle rectangle keeps relief interior");
    memcpy(b,legal,sizeof b); b[AA_EDGE*4+3]=112;
    r=compare_case("legacy-streak-keeps-other-edges-strict",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(r.edge_max==112 && strcmp(r.failed_metric,"edge_max")==0,
        "regular particle edge stays analytic AA");
    memcpy(b,legal,sizeof b); b[AA_EDGE*4+3]=80;
    r=compare_case("legacy-streak-never-dilutes-other-edge-percentage",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(r.edge_mae==10 && r.edge_percent_gt64==50 &&
        strcmp(r.failed_metric,"edge_percent_gt64")==0,"legacy count never dilutes strict edge denominator");
    memcpy(b,legal,sizeof b);
    for (int p=0;p<W*H;++p)
        if ((regions[p]&(NATIVE_REGION_EDGE|NATIVE_REGION_LEGACY_STREAK))==
            (NATIVE_REGION_EDGE|NATIVE_REGION_LEGACY_STREAK)) b[p*4]=255;
    r=compare_case("legacy-particle-edge-mae-over-limit",NATIVE_PARTICLES,ia,ib,&m,0);
    assertion(r.legacy_edge_max==255 && r.legacy_edge_mae>native_tolerances[NATIVE_LINE].edge_mae &&
        strcmp(r.failed_metric,"legacy_edge_mae")==0,"legacy edge MAE is independently bounded");
}
static int fractional_class(native_class op)
{
    native_policy p=native_tolerances[op].policy;
    return p==NATIVE_AA || p==NATIVE_LEGACY;
}
static void table(void)
{
    puts("class policy interior_max interior_mae edge_max edge_mae edge_gt64 source_gt8 source_gt16 filtered_roi alpha_max displacement coverage_percent coverage_pixels centroid energy");
    for (int i=0;i<NATIVE_CLASS_COUNT;++i) {
        const native_tolerance *t=&native_tolerances[i];
        printf("%s %d %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",
            t->name,t->policy,t->interior_max,t->interior_mae,t->edge_max,t->edge_mae,
            t->edge_gt64,t->source_gt8,t->source_gt16,t->filtered_roi,t->alpha_max,
            t->displacement,t->coverage_percent,t->coverage_pixels,t->centroid,t->energy);
    }
}
static void fixtures(void)
{
    native_report controls[NATIVE_CONTROL_COUNT];
    double control_margin[NATIVE_CONTROL_COUNT];
    double max_interior[NATIVE_CLASS_COUNT]={0},max_local_mae[NATIVE_CLASS_COUNT]={0};
    double max_mae[NATIVE_CLASS_COUNT]={0},max_filtered[NATIVE_CLASS_COUNT]={0};
    double max_edge[NATIVE_CLASS_COUNT]={0},max_edge_mae[NATIVE_CLASS_COUNT]={0};
    double max_local_filtered[NATIVE_CLASS_COUNT]={0};
    int hardware[NATIVE_CLASS_COUNT]={0};
    memset(controls,0,sizeof controls);
    for (int c=0;c<NATIVE_CONTROL_COUNT;++c) control_margin[c]=1e300;
    for (int op=0;op<NATIVE_CLASS_COUNT;++op)
        for (int scale=1;scale<=2;++scale)
            for (int opaque=0;opaque<=1;++opaque)
                for (int variant=0;variant<3;++variant) {
                    if (!native_fixture_build(&fixture,(native_class)op,scale,opaque,variant)) {
                        ++failures; fprintf(stderr,"FAIL fixture %s scale=%d opaque=%d variant=%d\n",native_tolerances[op].name,scale,opaque,variant); continue;
                    }
                    native_roi m=fixture.meta;
                    hardware[op]=m.hardware_translucent && native_hardware_blend_class((native_class)op);
                    m.require_fractional=0;
                    m.candidate_coverage=fixture.coverage;
                    char name[128];
                    snprintf(name,sizeof name,"self-%s-%dx-%d-%d",native_tolerances[op].name,scale,opaque,variant);
                    compare_case(name,(native_class)op,fixture.reference,fixture.reference,&m,1);
                    native_legal_standin(&fixture,candidate,candidate_coverage);
                    assertion(memcmp(candidate,fixture.rgba,
                        fixture.reference.stride*(size_t)fixture.reference.height)!=0,
                        "legal stand-in is nonidentical");
                    native_image b={candidate,fixture.reference.width,fixture.reference.height,fixture.reference.stride};
                    m.candidate_coverage=candidate_coverage;
                    m.require_fractional=fractional_class((native_class)op);
                    snprintf(name,sizeof name,"legal-%s-%dx-%d-%d",native_tolerances[op].name,scale,opaque,variant);
                    native_report legal=compare_case(name,(native_class)op,fixture.reference,b,&m,1);
                    max_interior[op]=fmax(max_interior[op],legal.interior_max);
                    max_local_mae[op]=fmax(max_local_mae[op],legal.interior_mae);
                    max_mae[op]=fmax(max_mae[op],legal.mae);
                    max_filtered[op]=fmax(max_filtered[op],legal.filtered_mae);
                    max_edge[op]=fmax(max_edge[op],legal.edge_max);
                    max_edge_mae[op]=fmax(max_edge_mae[op],legal.edge_mae);
                    max_local_filtered[op]=fmax(max_local_filtered[op],legal.roi_filtered_mae);
                    for (int c=0;c<NATIVE_CONTROL_COUNT;++c) {
                        if (native_control_class((native_control)c)!=(native_class)op) continue;
                        if (!native_control_apply((native_control)c,&fixture,candidate,candidate_coverage)) {
                            ++failures; fprintf(stderr,"FAIL constructing control %s\n",native_control_name((native_control)c)); continue;
                        }
                        snprintf(name,sizeof name,"control-%s-%dx-%d-%d",native_control_name((native_control)c),scale,opaque,variant);
                        native_report r=compare_case(name,(native_class)op,fixture.reference,b,&m,0);
                        double margin=strcmp(r.failed_metric,"fractional_pixels")==0 ?
                            r.failed_threshold-r.failed_value : r.failed_value-r.failed_threshold;
                        if (margin<control_margin[c]) { controls[c]=r; control_margin[c]=margin; }
                    }
                }
    if (agreement) return;
    puts("control class failing_metric value threshold rejection_margin (weakest of 12 variants)");
    for (int c=0;c<NATIVE_CONTROL_COUNT;++c) {
        native_report *r=&controls[c];
        if (!r->failed_metric) { ++failures; fprintf(stderr,"FAIL control not exercised %d\n",c); continue; }
        printf("%s %s %s %.9g %.9g %.9g\n",native_control_name((native_control)c),
            native_tolerances[native_control_class((native_control)c)].name,
            r->failed_metric,r->failed_value,r->failed_threshold,control_margin[c]);
    }
    puts("legal class max_interior margin_interior max_interior_mae margin_interior_mae max_frame_mae margin_frame_mae max_filtered margin_filtered max_edge margin_edge max_edge_mae margin_edge_mae max_roi_filtered margin_roi_filtered (worst of 12 variants)");
    for (int op=0;op<NATIVE_CLASS_COUNT;++op) {
        const native_tolerance *t=&native_tolerances[op];
        double interior=hardware[op] ? native_hardware_translucent.interior_max : t->interior_max;
        double local_mae=hardware[op] ? native_hardware_translucent.interior_mae : t->interior_mae;
        printf("legal %s %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n",t->name,
            max_interior[op],interior-max_interior[op],max_local_mae[op],
            local_mae<0 ? -1 : local_mae-max_local_mae[op],
            max_mae[op],2-max_mae[op],max_filtered[op],1-max_filtered[op],
            max_edge[op],t->edge_max-max_edge[op],max_edge_mae[op],t->edge_mae-max_edge_mae[op],
            max_local_filtered[op],t->filtered_roi<0 ? -1 : t->filtered_roi-max_local_filtered[op]);
    }
}
int main(int argc, char **argv)
{
    if (argc>1 && strcmp(argv[1],"--table")==0) { table(); return 0; }
    if (argc>1 && strcmp(argv[1],"--agreement")==0) agreement=1;
    else if (argc>1) { fprintf(stderr,"usage: %s [--table|--agreement]\n",argv[0]); return 2; }
    synthetic(); line_roi_limits(); crop_limits();
    support_quantization(); low_energy_effects(); visible_energy_effects();
    legacy_particle_streak(); fixtures();
    fprintf(agreement ? stderr : stdout,"native metrics: %zu cases, %zu failures; frozen rows, explicit blend provenance\n",cases,failures);
    return failures ? 1 : 0;
}
