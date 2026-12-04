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
        printf(",\"require_fractional\":%d,\"grayscale\":%d,\"hardware_translucent\":%d,\"crop\":%d,\"filtered_support\":%d,\"reference_contract\":%d}",
            m->require_fractional,m->grayscale,m->hardware_translucent,m->crop,m->filtered_support,
            (int)m->reference_contract);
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

static native_report rounded_case(const char *name, native_image a, native_image b,
    const native_roi *meta, const char *failure)
{
    native_report r=compare_case(name,NATIVE_ROUNDED,a,b,meta,failure==NULL);
    assertion(strcmp(r.failed_metric,failure ? failure : "none")==0,name);
    assertion(r.rounded_contract && strcmp(r.rounded_contract,"display-rounded-aa-v1")==0,
        "rounded AA report identifies authored reference");
    return r;
}

static void rounded_contract_limits(void)
{
    enum { W=100 };
    uint8_t a[W*4],b[W*4],regions[W],ac[W],bc[W];
    memset(a,100,sizeof a); memcpy(b,a,sizeof b);
    memset(regions,0,sizeof regions); memset(ac,128,sizeof ac); memcpy(bc,ac,sizeof bc);
    native_image ia={a,W,1,W*4},ib={b,W,1,W*4};
    native_roi m={.roi={0,0,W,1},.regions=regions,.reference_coverage=ac,
        .candidate_coverage=bc,.crop=1,.reference_contract=NATIVE_REFERENCE_ROUNDED_AA};
    b[4*50]=103;
    native_report r=rounded_case("rounded-aa-interior-max-at",ia,ib,&m,NULL);
    assertion(r.interior_max==3,"rounded AA interior max inclusive");
    b[4*50]=104;
    rounded_case("rounded-aa-interior-max-over",ia,ib,&m,"interior_max");
    memcpy(b,a,sizeof b);
    for (int x=0;x<80;++x) ++b[x*4];
    r=rounded_case("rounded-aa-interior-mae-at",ia,ib,&m,NULL);
    assertion(r.interior_mae==.20,"rounded AA interior MAE inclusive");
    ++b[80*4];
    rounded_case("rounded-aa-interior-mae-over",ia,ib,&m,"interior_mae");

    memcpy(b,a,sizeof b); memset(regions,NATIVE_REGION_EDGE,sizeof regions);
    b[4*50]=196;
    r=rounded_case("rounded-aa-edge-max-at",ia,ib,&m,NULL);
    assertion(r.edge_max==96,"rounded AA edge max inclusive");
    ++b[4*50];
    rounded_case("rounded-aa-edge-max-over",ia,ib,&m,"edge_max");
    for (int x=0;x<W;++x) memset(b+x*4,x%2 ? 84 : 116,4);
    r=rounded_case("rounded-aa-edge-mae-at",ia,ib,&m,NULL);
    assertion(r.edge_mae==16,"rounded AA edge MAE inclusive");
    for (int x=0;x<W;++x) memset(b+x*4,x%2 ? 83 : 117,4);
    rounded_case("rounded-aa-edge-mae-over",ia,ib,&m,"edge_mae");
    memcpy(b,a,sizeof b);
    for (int x=10;x<15;++x) b[x*4]=165;
    r=rounded_case("rounded-aa-edge-percent-at",ia,ib,&m,NULL);
    assertion(r.edge_percent_gt64==5,"rounded AA edge percent inclusive");
    b[15*4]=165;
    rounded_case("rounded-aa-edge-percent-over",ia,ib,&m,"edge_percent_gt64");
    memset(b,102,sizeof b);
    r=rounded_case("rounded-aa-filtered-roi-at",ia,ib,&m,NULL);
    assertion(r.roi_filtered_mae==2,"rounded AA filtered ROI inclusive");
    ++b[50*4];
    rounded_case("rounded-aa-filtered-roi-over",ia,ib,&m,"roi_filtered_mae");
    memset(b,103,sizeof b); m.reference_contract=NATIVE_REFERENCE_CPU_PUBLIC;
    r=compare_case("rounded-cpu-filtered-roi-at-three",NATIVE_ROUNDED,ia,ib,&m,1);
    assertion(r.roi_filtered_mae==3 && r.rounded_contract &&
        strcmp(r.rounded_contract,"cpu-public-api")==0,"CPU rounded retains legacy ROI and identity");
    m.reference_contract=NATIVE_REFERENCE_ROUNDED_AA;
    rounded_case("rounded-aa-rejects-legacy-roi-three",ia,ib,&m,"roi_filtered_mae");

    memcpy(b,a,sizeof b); memset(ac,0,sizeof ac); memset(bc,0,sizeof bc);
    ac[50]=128; bc[51]=128;
    r=rounded_case("rounded-aa-boundary-at",ia,ib,&m,NULL);
    assertion(r.boundary_displacement==1,"rounded AA boundary inclusive");
    bc[51]=0; bc[52]=128;
    rounded_case("rounded-aa-boundary-over",ia,ib,&m,"boundary_displacement");
    memset(ac,255,sizeof ac); memset(bc,250,sizeof bc);
    for (int x=0;x<10;++x) --bc[x];
    r=rounded_case("rounded-aa-coverage-percent-at",ia,ib,&m,NULL);
    assertion(r.coverage_error_percent==2 && r.coverage_error_pixels==2,
        "rounded AA coverage percent alternative inclusive");
    --bc[10];
    rounded_case("rounded-aa-coverage-percent-over",ia,ib,&m,"coverage_error_percent");
    memset(ac,127,sizeof ac); memcpy(bc,ac,sizeof bc);
    memset(regions,0,sizeof regions); m.roi.w=4;
    bc[0]=bc[1]=0; bc[2]=126;
    r=rounded_case("rounded-aa-coverage-pixel-at",ia,ib,&m,NULL);
    assertion(r.coverage_error_pixels==1 && r.coverage_error_percent>2,
        "rounded AA one-pixel coverage alternative inclusive");
    bc[2]=125;
    rounded_case("rounded-aa-coverage-pixel-over",ia,ib,&m,"coverage_error_percent");

    m.roi.w=W; memcpy(bc,ac,sizeof bc); m.require_fractional=1;
    memset(regions,NATIVE_REGION_EDGE,sizeof regions); memset(bc,255,sizeof bc);
    /* Keep equal integrated coverage so missing fractional support is isolated. */
    memset(ac,255,sizeof ac);
    rounded_case("rounded-aa-no-fractional",ia,ib,&m,"fractional_pixels");
    m.require_fractional=0;
    b[0]=101; regions[0]=NATIVE_REGION_LOCK|NATIVE_REGION_EDGE;
    rounded_case("rounded-aa-lock-at",ia,ib,&m,NULL);
    b[0]=102;
    rounded_case("rounded-aa-lock-over",ia,ib,&m,"locked_max");
    b[0]=101; regions[0]=NATIVE_REGION_UNTOUCHED;
    rounded_case("rounded-aa-clip-leak",ia,ib,&m,"untouched_max");
    memset(regions,NATIVE_REGION_EDGE,sizeof regions); memset(b,102,sizeof b);
    m.crop=0;
    rounded_case("rounded-aa-preserves-aggregate-filter",ia,ib,&m,"filtered_mae");
    /* Alternating signed errors keep the local filtered gate below two. */
    for (int x=0;x<W;++x) memset(b+x*4,x%2 ? 97 : 103,4);
    rounded_case("rounded-aa-preserves-aggregate-mae",ia,ib,&m,"mae");
    m.crop=1;
    memcpy(b,a,sizeof b); memset(regions,0,sizeof regions);
    for (int op=0;op<NATIVE_CLASS_COUNT;++op) {
        if (op==NATIVE_ROUNDED) continue;
        char name[96];
        snprintf(name,sizeof name,"rounded-aa-forbidden-%s",native_tolerances[op].name);
        r=compare_case(name,(native_class)op,ia,ib,&m,0);
        assertion(strcmp(r.failed_metric,"invalid_input")==0 && !r.rounded_contract,
            "AA reference forbidden for other classes");
    }
    for (int invalid=-1;invalid<=2;invalid+=3) {
        char name[64];
        snprintf(name,sizeof name,"rounded-invalid-contract-%d",invalid);
        m.reference_contract=(native_reference_contract)invalid;
        r=compare_case(name,NATIVE_ROUNDED,ia,ib,&m,0);
        assertion(strcmp(r.failed_metric,"invalid_input")==0 && !r.rounded_contract,
            "unknown reference contract malformed");
    }
    r=compare_case("rounded-default-contract",NATIVE_ROUNDED,ia,ib,NULL,1);
    assertion(r.rounded_contract && strcmp(r.rounded_contract,"cpu-public-api")==0,
        "missing metadata defaults CPU reference");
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

/* Two 33-code vertex pixels in a 16-pixel all-edge AA group pass every edge
 * gate but fail the ROI mean; a 64-pixel support judges them as sparse, while
 * a fault spread over the group and a negative support still reject. */
static void filtered_support_limits(void)
{
    enum { W=16 };
    uint8_t a[W*4],b[W*4],regions[W],ac[W],bc[W];
    memset(a,100,sizeof a); memcpy(b,a,sizeof b);
    memset(regions,NATIVE_REGION_EDGE|NATIVE_REGION_EFFECT,sizeof regions);
    memset(ac,128,sizeof ac); memcpy(bc,ac,sizeof bc);
    native_image ia={a,W,1,W*4},ib={b,W,1,W*4};
    native_roi m={.roi={0,0,W,1},.regions=regions,.reference_coverage=ac,
        .candidate_coverage=bc,.crop=1};
    memset(b,133,4); memset(b+4*(W-1),133,4);
    native_report r=compare_case("filtered-support-sparse-unsupported",NATIVE_AA_POLYGON,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"roi_filtered_mae")==0 && r.roi_filtered_mae==4.125 &&
        r.edge_max==33,"sparse vertex pixels fail the unsupported ROI mean");
    m.filtered_support=64;
    r=compare_case("filtered-support-sparse-supported",NATIVE_AA_POLYGON,ia,ib,&m,1);
    assertion(r.roi_filtered_mae==1.03125 && r.edge_mae==4.125,
        "support divides only the ROI mean");
    memset(b,109,sizeof b);
    r=compare_case("filtered-support-spread-fault",NATIVE_AA_POLYGON,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"roi_filtered_mae")==0 && r.roi_filtered_mae==2.25,
        "group-wide fault exceeds the supported mean");
    m.filtered_support=-1;
    r=compare_case("filtered-support-negative",NATIVE_AA_POLYGON,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"invalid_input")==0,"negative support is invalid");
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
static void display_effect_coverage(void)
{
    enum { W=128 };
    uint8_t a[W*4]={0},b[W*4]={0},regions[W]={0};
    native_image ia={a,W,1,W*4},ib={b,W,1,W*4};
    native_roi m={.roi={0,0,W,1},.regions=regions};
    for (int x=0;x<W;++x) regions[x]=NATIVE_REGION_EFFECT|NATIVE_REGION_SUPPORT;
    for (int area=4;area<=32;area*=8) {
        memset(a,0,sizeof a); memset(b,0,sizeof b);
        for (int x=1;x<=3*area;++x) a[x*4+3]=1;
        for (int x=area+1;x<=2*area;++x) { a[x*4+3]=2; b[x*4+3]=1; }
        for (int op=0;op<NATIVE_CLASS_COUNT;++op) {
            if (native_tolerances[op].policy!=NATIVE_EFFECT) continue;
            char name[96];
            snprintf(name,sizeof name,"effect-one-code-falloff-%d-%s",area,native_tolerances[op].name);
            native_report r=compare_case(name,(native_class)op,ia,ib,&m,1);
            assertion(r.reference_alpha_energy==4*area && r.candidate_alpha_energy==area &&
                r.alpha_energy_error_percent==75 && r.coverage_error_percent==75 &&
                r.coverage_disagreement_percent==75 && r.centroid_shift==0 &&
                r.max_error==1 && r.omitted_support==0,
                "one-code falloff preserves raw energy and spatial diagnostics across footprint areas");
        }
    }
    uint8_t ac[9],bc[9];
    uint8_t exact_regions[9];
    memset(ac,1,sizeof ac); memset(bc,1,sizeof bc);
    memset(exact_regions,NATIVE_REGION_EFFECT|NATIVE_REGION_EDGE,sizeof exact_regions);
    exact_regions[4]=NATIVE_REGION_EFFECT|NATIVE_REGION_COVERAGE_EXACT;
    ia=(native_image){a,3,3,12}; ib=(native_image){b,3,3,12};
    m=(native_roi){.roi={0,0,3,3},.regions=exact_regions};
    memset(a,0,sizeof a); memset(b,0,sizeof b);
    for (int p=0;p<9;++p) a[p*4+3]=b[p*4+3]=1;
    b[4*4+3]=0;
    native_report r=compare_case("effect-exact-alpha-one-omitted",NATIVE_FRAME_SHADOW,ia,ib,&m,0);
    assertion(r.fractional_pixels==8 && r.reference_alpha_energy==9 &&
        r.candidate_alpha_energy==8 && r.failed_value==1 && r.failed_threshold==0,
        "authored alpha one interior omission rejects with fractional perimeter retained");
    b[4*4+3]=2;
    r=compare_case("effect-exact-alpha-one-raised",NATIVE_FRAME_SHADOW,ia,ib,&m,0);
    assertion(r.fractional_pixels==8 && r.candidate_alpha_energy==10 &&
        r.alpha_energy_error_percent==100.0/9,
        "authored alpha one interior increase rejects and reports raw energy");
    memset(a,255,sizeof a); memcpy(b,a,sizeof b);
    bc[4]=0;
    m.reference_coverage=ac; m.candidate_coverage=bc;
    r=compare_case("effect-opaque-root-exact-standalone",NATIVE_FRAME_SHADOW,ia,ib,&m,0);
    assertion(r.max_error==0 && r.mae==0 && r.reference_alpha_energy==9 &&
        r.candidate_alpha_energy==8 && r.fractional_pixels==8,
        "opaque identical framebuffer cannot hide wrong exact standalone opacity");
}
static void effect_large_differences(void)
{
    enum { W=32 };
    uint8_t a[W*4]={0},b[W*4]={0},regions[W]={0};
    native_image ia={a,W,1,W*4},ib={b,W,1,W*4};
    native_roi m={.roi={0,0,W,1},.regions=regions};
    for (int x=0;x<W;++x) regions[x]=NATIVE_REGION_EFFECT;
    for (int x=5;x<=12;++x) { a[x*4+3]=1; b[(x+10)*4+3]=1; }
    native_report r=compare_case("effect-one-code-bar-shift",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"centroid_shift")==0 && r.centroid_shift==10 &&
        r.reference_alpha_energy==8 && r.candidate_alpha_energy==8 &&
        r.alpha_energy_error_percent==0 && r.max_error==1,
        "one-code translation with two nonzero masses rejects centroid");
    memset(b,0,sizeof b);
    r=compare_case("effect-one-code-disappearance",NATIVE_IMAGE_BLUR,ia,ib,&m,1);
    assertion(r.reference_alpha_energy==8 && r.candidate_alpha_energy==0 &&
        r.alpha_energy_error_percent==100 && r.centroid_shift==hypot(W,1) &&
        r.max_error==1,"one-code disappearance retains raw energy and undefined centroid");
    r=compare_case("effect-one-code-appearance",NATIVE_IMAGE_BLUR,ib,ia,&m,1);
    assertion(r.reference_alpha_energy==0 && r.candidate_alpha_energy==8 &&
        r.alpha_energy_error_percent==100 && r.centroid_shift==hypot(W,1) &&
        r.max_error==1,"one-code appearance retains raw energy and undefined centroid");
    for (int x=5;x<=12;++x) a[x*4+3]=2;
    r=compare_case("effect-two-code-disappearance",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(strcmp(r.failed_metric,"centroid_shift")==0 && r.centroid_shift==hypot(W,1) &&
        r.reference_alpha_energy==16 && r.candidate_alpha_energy==0 &&
        r.alpha_energy_error_percent==100 && r.max_error==2,
        "two-code disappearance cannot bypass undefined centroid");
    r=compare_case("effect-two-code-appearance",NATIVE_IMAGE_BLUR,ib,ia,&m,0);
    assertion(strcmp(r.failed_metric,"centroid_shift")==0 && r.centroid_shift==hypot(W,1) &&
        r.reference_alpha_energy==0 && r.candidate_alpha_energy==16 &&
        r.alpha_energy_error_percent==100 && r.max_error==2,
        "two-code appearance cannot bypass undefined centroid");
    memset(a,0,sizeof a);
    for (int x=1;x<=8;++x) { a[x*4+3]=2; b[(x+1)*4+3]=2; }
    r=compare_case("effect-two-code-bar-shift",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.reference_alpha_energy==16 && r.candidate_alpha_energy==16 &&
        r.centroid_shift==1 && r.alpha_energy_error_percent==0,
        "two-code bar translation retains centroid rejection");
    memset(a,0,sizeof a); memset(b,0,sizeof b);
    a[10*4+3]=3; b[11*4+3]=3;
    r=compare_case("effect-peak-three-shift",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.centroid_shift==1 && r.reference_alpha_energy==3 &&
        r.candidate_alpha_energy==3,"peak three translation still rejects");
    b[11*4+3]=0; b[10*4+3]=6;
    r=compare_case("effect-peak-three-doubling",NATIVE_IMAGE_BLUR,ia,ib,&m,0);
    assertion(r.centroid_shift==0 && r.alpha_energy_error_percent==100 &&
        r.reference_alpha_energy==3 && r.candidate_alpha_energy==6,
        "peak three opacity doubling retains relative-energy rejection");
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
    native_reference_contract contracts[NATIVE_CLASS_COUNT]={0};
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
                    contracts[op]=m.reference_contract;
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
        const native_tolerance *t=op==NATIVE_ROUNDED &&
            contracts[op]==NATIVE_REFERENCE_ROUNDED_AA ?
            &native_rounded_aa_tolerance : &native_tolerances[op];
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
    synthetic(); line_roi_limits(); crop_limits(); filtered_support_limits(); rounded_contract_limits();
    support_quantization(); display_effect_coverage(); effect_large_differences();
    legacy_particle_streak(); fixtures();
    fprintf(agreement ? stderr : stdout,"native metrics: %zu cases, %zu failures; frozen rows, explicit blend provenance\n",cases,failures);
    return failures ? 1 : 0;
}
