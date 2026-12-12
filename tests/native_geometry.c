#include "gpu_harness.c"
#include "native_frame.h"
#include "target_native_geometry.h"
#include "native_fixtures.c"
#include "draw_internal.h"
#include "target_clip.h"
#include <limits.h>

static native_fixture ng;
static recording ng_record, ng_child;
enum { NG_PAGE_WIDTH=1180, NG_PAGE_HEIGHT=760, NG_PAGE_PIXELS=NG_PAGE_WIDTH*NG_PAGE_HEIGHT,
    NG_PAGE_BYTES=4*NG_PAGE_PIXELS };
static uint8_t ng_pixels[NG_PAGE_BYTES], ng_standalone[NG_PAGE_BYTES], ng_readback[NG_PAGE_BYTES];
static uint8_t ng_coverage[NG_PAGE_PIXELS], ng_cpu_standalone[NG_PAGE_BYTES];
static uint8_t ng_page_reference[NG_PAGE_BYTES], ng_page_coverage[NG_PAGE_PIXELS], ng_page_regions[NG_PAGE_PIXELS];
static size_t ng_pipeline_creates, ng_buffer_writes, ng_frames, ng_failures;
static size_t ng_bytes;
static int ng_add_part=-1;
static int ng_line_shift, ng_opaque_ink, ng_page;
static size_t ng_instances, ng_draws, ng_passes;

static void ng_pipeline(const sg_pipeline_desc *desc, sg_pipeline pipeline, void *user)
{
    (void)desc; (void)pipeline; (void)user;
    ++ng_pipeline_creates;
}

static void ng_write(const sg_write_buffer_desc *desc, void *user)
{
    (void)user;
    ng_bytes+=desc->src.data.size;
    ++ng_buffer_writes;
}

static void ng_guard(int enabled)
{
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=enabled;
#else
    (void)enabled;
#endif
}

static void ng_render(rmgui_native_t *native, uint8_t *pixels, int standalone)
{
    int width=ng.reference.width, height=ng.reference.height;
    size_t row=(size_t)width*4;
    sg_image image=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    rmgui_rect_t damage=fixture_clip(&ng,-1);
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=ng.variant==2 ? &damage : NULL,.transparent_initial=standalone || !ng.opaque};
    size_t draws=traced_draws, pass_count=traced_passes;
    size_t pipelines=ng_pipeline_creates, writes=ng_buffer_writes;
    size_t bytes=ng_bytes;
    rmgui_native_stats_t before=rmgui_native_stats(native);
    int retained=native->plan_instances_valid;
    int retained_polygons=native->plan_polygons_valid;
    ng_guard(1);
    CHECK(rmgui_native_prepare(native,&ng_record.stream,&frame)==RMGUI_NATIVE_OK);
    size_t expected_writes=(size_t)(native->writer.instance_count!=0 && !(native->plan_reused && retained))+
        (native->plan_reused && retained_polygons ? 0u :
            (size_t)(native->writer.vertex_count!=0)+(size_t)(native->writer.index_count!=0));
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,
            .clear_value={ng_page && !standalone ? 9/255.0f : 0,
                ng_page && !standalone ? 11/255.0f : 0,
                ng_page && !standalone ? 16/255.0f : 0,
                ng_page && !standalone ? 1 : 0}}});
    if (!standalone && ng.opaque && !ng_page) {
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const uint8_t *p=ng.initial+row*(size_t)y+4*(size_t)x;
            sg_apply_scissor_rect(x,y,1,1,true);
            glClearColor(p[0]/255.0f,p[1]/255.0f,p[2]/255.0f,p[3]/255.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    }
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    ng_guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,ng_readback);
    sg_end_pass();
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(traced_passes-pass_count==1 && ng_pipeline_creates==pipelines);
    CHECK(ng_buffer_writes-writes==expected_writes);
    CHECK(ng_bytes-bytes==stats.staging_upload_bytes+stats.instance_upload_bytes+stats.index_upload_bytes);
    CHECK(stats.draws-before.draws==traced_draws-draws);
    CHECK(stats.instance_upload_bytes==(native->plan_reused && retained ? 0 :
        rmgui__native_instance_bytes(&native->writer)));
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    for (int y=0;y<height;++y)
        memcpy(pixels+row*(size_t)y,ng_readback+row*(size_t)(height-1-y),row);
    ++ng_frames;
    ng_instances+=stats.instances;
    ng_draws+=stats.draws-before.draws;
    ng_passes+=traced_passes-pass_count;
    sg_commit();
    sg_destroy_view(attachment); sg_destroy_image(image);
}

static int ng_compare(const uint8_t *pixels, const uint8_t *coverage,
    int fractional, native_report *report)
{
    native_image candidate={pixels,ng.reference.width,ng.reference.height,ng.reference.stride};
    native_roi meta=ng.meta;
    meta.candidate_coverage=coverage;
    meta.require_fractional=fractional;
    /* Sources use tint alpha 181 unless the scenario paints opaque page ink. */
    meta.hardware_translucent=!ng_opaque_ink;
    if (ng_page) {
        enum { WIDTH=226, HEIGHT=100 };
        static uint8_t regions[WIDTH*HEIGHT],reference_coverage[WIDTH*HEIGHT],candidate_coverage[WIDTH*HEIGHT];
        native_report aggregate;
        native_roi frame={.roi={0,0,0,0}};
        int frame_good=native_compare(NATIVE_REPLACE,ng.reference,candidate,&frame,&aggregate);
        for (int y=0;y<HEIGHT;++y) for (int x=0;x<WIDTH;++x) {
            size_t from=(size_t)(120+y)*NG_PAGE_WIDTH+946+x,to=(size_t)y*WIDTH+x;
            regions[to]=ng_page_regions[from];
            reference_coverage[to]=ng_page_coverage[from];
            candidate_coverage[to]=coverage[from];
        }
        size_t offset=4*((size_t)120*NG_PAGE_WIDTH+946);
        native_image reference={ng.reference.rgba+offset,WIDTH,HEIGHT,ng.reference.stride};
        candidate=(native_image){pixels+offset,WIDTH,HEIGHT,ng.reference.stride};
        meta=(native_roi){.roi={0,0,WIDTH,HEIGHT},.regions=regions,
            .reference_coverage=reference_coverage,.candidate_coverage=candidate_coverage,
            .require_fractional=fractional,.crop=1};
        int local_good=native_compare(NATIVE_LINE,reference,candidate,&meta,report);
        if (local_good && !frame_good) *report=aggregate;
        return local_good && frame_good;
    }
    return native_compare(ng.op,ng.reference,candidate,&meta,report);
}

static void ng_result(const char *name, int fractional)
{
    native_report report;
    int good=ng_compare(ng_pixels,ng_coverage,fractional,&report);
    if (!good) {
        native_report_print(stderr,ng.op,&report); fputc('\n',stderr);
        ++ng_failures;
    }
    printf("%s native-geometry scenario=%s class=%s scale=%d opaque=%d variant=%d fractional=%.0f filtered-mae=%.9f\n",
        good ? "PASS" : "FAIL",name,native_tolerances[ng.op].name,
        ng.scale,ng.opaque,ng.variant,report.fractional_pixels,report.roi_filtered_mae);
}

static void ng_baseline_record(int standalone)
{
    rmgui_target_t target=record_begin(&ng_record,ng.reference.width,ng.reference.height);
    if (ng.op==NATIVE_AA_ELLIPSE) {
        int s=ng.scale;
        rmgui_draw_aa_ellipse_to(&target,(rmgui_rect_t){0,0,target.width,target.height},
            (rmgui_draw_point_t){31*s*Q+Q/4,27*s*Q+Q/2},12*s*Q+Q/4,8*s*Q+Q/4,
            (rmgui_color_t){239,61,173,(uint8_t)(standalone ? 255 : 181)},RMGUI_DRAW_MODE_OVER);
    } else CHECK(scene(&ng,-1,standalone,&target,&ng_child,NULL,NULL,NULL,NULL,NULL));
    rmgui_rect_t clip=fixture_clip(&ng,-1);
    for (size_t i=0;i<ng_record.stream.command_count;++i)
        ng_record.commands[i].clip=rmgui_rect_intersect(ng_record.commands[i].clip,clip);
    CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
}

static void ng_binary_control(rmgui_native_t *native, rmgui_color_t ink)
{
    size_t count=(size_t)ng.reference.width*(size_t)ng.reference.height;
    for (size_t i=0;i<count;++i) ng_coverage[i]=ng_standalone[4*i+3]>=128 ? 255 : 0;
    for (int standalone=0;standalone<=1;++standalone) {
        rmgui_target_t target=record_begin(&ng_record,ng.reference.width,ng.reference.height);
        for (int y=0;y<ng.reference.height;++y) {
            for (int x=0;x<ng.reference.width;) {
                if (!ng_coverage[y*ng.reference.width+x]) { ++x; continue; }
                int first=x++;
                while (x<ng.reference.width && ng_coverage[y*ng.reference.width+x]) ++x;
                rmgui_color_t tint=ink;
                if (standalone) tint.a=255;
                rmgui_draw_hline_to(&target,first,y,x-first,tint);
            }
        }
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        ng_render(native,standalone ? ng_standalone : ng_pixels,standalone);
    }
    for (size_t i=0;i<count;++i) ng_coverage[i]=ng_standalone[4*i+3];
    native_report report;
    CHECK(!ng_compare(ng_pixels,ng_coverage,1,&report));
    CHECK(report.edge_pixels>0 && report.fractional_pixels==0);
    printf("PASS native-geometry binary-aa-control class=%s opaque=%d variant=%d rejected=%s\n",
        native_tolerances[ng.op].name,ng.opaque,ng.variant,report.failed_metric);
}

static void ng_matrix(rmgui_native_t *native)
{
    static const native_class classes[]={NATIVE_LINE,NATIVE_ROUNDED,NATIVE_AA_DISC,NATIVE_AA_RING,
        NATIVE_AA_LINE,NATIVE_AA_POLYGON,NATIVE_STROKE_ROUNDED,NATIVE_GLOW_ROUNDED,NATIVE_AA_ELLIPSE};
    for (size_t o=0;o<sizeof classes/sizeof classes[0];++o)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<3;++variant) {
                CHECK(native_fixture_build(&ng,classes[o],scale,opaque,variant));
                ng_baseline_record(0); ng_render(native,ng_pixels,0);
                ng_baseline_record(1); ng_render(native,ng_standalone,1);
                for (int i=0;i<ng.reference.width*ng.reference.height;++i)
                    ng_coverage[i]=ng_standalone[4*i+3];
                int fractional=native_tolerances[ng.op].policy==NATIVE_AA || ng.op==NATIVE_LINE || ng.op==NATIVE_ROUNDED;
                ng_result("fixture",fractional);
                if (fractional && scale==1) ng_binary_control(native,(rmgui_color_t){239,61,173,181});
            }
}

static void ng_quad_draw(rmgui_target_t *target, native_class op,
    rmgui_rect_t rect, int radius, int standalone)
{
    rmgui_color_t ink={239,61,173,(uint8_t)(standalone ? 255 : 181)};
    if (op==NATIVE_RECT) rmgui_draw_fill_rect_to(target,rect,ink);
    else if (op==NATIVE_OUTLINE) rmgui_draw_rect_to(target,rect,ink);
    else rmgui_draw_fill_rounded_to(target,rect,radius,ink);
}

static void ng_quad_case(rmgui_native_t *native, native_class op,
    rmgui_rect_t rect, int radius, rmgui_rect_t clip, int width, int height,
    int opaque, const char *name)
{
    CHECK(native_fixture_build(&ng,op,1,opaque,0));
    ng.reference=(native_image){ng.rgba,width,height,(size_t)width*4};
    ng.meta.reference_contract=NATIVE_REFERENCE_CPU_PUBLIC;
    size_t bytes=ng.reference.stride*(size_t)height;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        uint8_t *p=ng.initial+4*(y*width+x);
        p[0]=(uint8_t)(opaque ? 21+x%7 : 0);
        p[1]=(uint8_t)(opaque ? 31+y%11 : 0);
        p[2]=(uint8_t)(opaque ? 53+(x+y)%13 : 0);
        p[3]=(uint8_t)(opaque ? 255 : 0);
    }
    memcpy(ng.rgba,ng.initial,bytes);
    memset(ng_cpu_standalone,0,bytes);
    for (int standalone=0;standalone<=1;++standalone) {
        uint8_t *direct=standalone ? ng_cpu_standalone : ng.rgba;
        rmgui_fb_t fb={width,height,direct};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        rmgui_target_t gpu=record_begin(&ng_record,width,height);
        ng_quad_draw(&cpu,op,rect,radius,standalone);
        ng_quad_draw(&gpu,op,rect,radius,standalone);
        for (size_t i=0;i<ng_record.stream.command_count;++i)
            ng_record.commands[i].clip=clip;
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        for (int y=0;y<height;++y) for (int x=0;x<width;++x)
            if (!rounded_contains(clip,x,y)) {
                size_t p=4*((size_t)y*(size_t)width+(size_t)x);
                if (standalone) memset(direct+p,0,4);
                else memcpy(direct+p,ng.initial+p,4);
            }
        if (standalone) memset(ng_readback,0,bytes);
        else memcpy(ng_readback,ng.initial,bytes);
        rmgui_fb_t replay={width,height,ng_readback};
        CHECK(rmgui_target_submit(&ng_record.stream,&replay,NULL,0)==RMGUI_TARGET_OK);
        CHECK(!memcmp(direct,ng_readback,bytes));
    }
    /* Both binary CPU replay comparisons precede the separate AA reference. */
    if (op==NATIVE_ROUNDED) {
        rmgui_fb_t fb={width,height,ng.rgba};
        memcpy(ng.rgba,ng.initial,bytes);
        CHECK(native_rounded_reference(&fb,rect,radius,clip,
            (rmgui_color_t){239,61,173,181},ng.coverage,ng.regions));
        ng.meta.reference_contract=NATIVE_REFERENCE_ROUNDED_AA;
    } else {
        for (int i=0;i<width*height;++i) ng.coverage[i]=ng_cpu_standalone[4*i+3];
    }
    metadata(&ng);
    int fractional=0;
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        size_t p=(size_t)y*(size_t)width+(size_t)x;
        if (!rounded_contains(clip,x,y))
            ng.regions[p]|=NATIVE_REGION_LOCK|NATIVE_REGION_UNTOUCHED;
        fractional|=ng.coverage[p]>0 && ng.coverage[p]<255 &&
            (ng.regions[p]&NATIVE_REGION_EDGE)!=0;
    }
    for (int standalone=0;standalone<=1;++standalone) {
        rmgui_target_t target=record_begin(&ng_record,width,height);
        ng_quad_draw(&target,op,rect,radius,standalone);
        for (size_t i=0;i<ng_record.stream.command_count;++i) ng_record.commands[i].clip=clip;
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        ng_render(native,standalone ? ng_standalone : ng_pixels,standalone);
    }
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        size_t p=(size_t)y*(size_t)width+(size_t)x;
        ng_coverage[p]=ng_standalone[4*p+3];
        if (!rounded_contains(clip,x,y)) {
            CHECK(!memcmp(ng_pixels+4*p,ng.initial+4*p,4));
            CHECK(!memcmp(ng_standalone+4*p,(uint8_t[4]){0,0,0,0},4));
        }
    }
    ng_result(name,op==NATIVE_ROUNDED && fractional);
    if (op==NATIVE_ROUNDED && clip.x==15 && clip.y==6 && clip.w==1 && clip.h==2) {
        for (int standalone=0;standalone<=1;++standalone) {
            rmgui_target_t target=record_begin(&ng_record,width,height);
            ng_quad_draw(&target,op,rect,radius,standalone);
            CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
            ng_render(native,standalone ? ng_standalone : ng_pixels,standalone);
        }
        for (int i=0;i<width*height;++i) ng_coverage[i]=ng_standalone[4*i+3];
        native_report report;
        CHECK(!ng_compare(ng_pixels,ng_coverage,fractional,&report));
        CHECK(report.locked_max>0 && report.untouched_max>0);
        printf("PASS native-geometry rounded-clip-leak opaque=%d rejected=%s value=%.9g limit=%.9g\n",
            opaque,report.failed_metric,report.failed_value,report.failed_threshold);
    }
}

static void ng_quad_clip_edges(rmgui_native_t *native)
{
    static const native_class ops[]={NATIVE_RECT,NATIVE_OUTLINE,NATIVE_ROUNDED};
    static const rmgui_rect_t clips[]={
        {1,1,15,13},{15,6,1,2},{4,13,5,1},{16,1,1,11},
        {1,14,13,1},{1,1,0,11},{15,6,1,1},{15,7,1,1}};
    for (size_t op=0;op<sizeof ops/sizeof ops[0];++op)
        for (size_t edge=0;edge<sizeof clips/sizeof clips[0];++edge)
            for (int opaque=0;opaque<=1;++opaque) {
                char name[64];
                snprintf(name,sizeof name,"quad-clip-edge-%zu",edge);
                ng_quad_case(native,ops[op],(rmgui_rect_t){-3,-1,19,15},7,
                    clips[edge],64,56,opaque,name);
            }
}

static void ng_rounded_boundaries(rmgui_native_t *native)
{
    static const rmgui_rect_t boxes[]={{10,8,1,1},{10,8,1,7},{10,8,2,2},
        {10,8,3,3},{10,8,19,15},{10,8,0,7},{10,8,7,0},{10,8,-1,7}};
    static const int radii[]={-1,0,1,7,INT_MAX};
    for (int opaque=0;opaque<=1;++opaque) {
        for (int odd=0;odd<=1;++odd) for (int dy=0;dy<=1;++dy)
            for (int dx=0;dx<=1;++dx)
                ng_quad_case(native,NATIVE_ROUNDED,(rmgui_rect_t){10+dx,8+dy,19,15},7,
                    (rmgui_rect_t){0,0,65,57},64+odd,56+odd,opaque,"rounded-phase");
        for (size_t b=0;b<sizeof boxes/sizeof boxes[0];++b)
            for (size_t r=0;r<sizeof radii/sizeof radii[0];++r)
                ng_quad_case(native,NATIVE_ROUNDED,boxes[b],radii[r],
                    (rmgui_rect_t){0,0,64,56},64,56,opaque,"rounded-tiny-clamp-empty");
        static const rmgui_rect_t clips[]={{0,0,64,56},{15,6,1,1},{15,7,1,1}};
        for (size_t c=0;c<sizeof clips/sizeof clips[0];++c)
            ng_quad_case(native,NATIVE_ROUNDED,
                (rmgui_rect_t){-2456964,-2456964,16777200,16777200},8388600,
                clips[c],64,56,opaque,"rounded-large-negative");
    }
}

/* Both settings against native: OFF is the CPU legacy fill byte for byte.
 * ON agrees wherever the CPU coverage is settled (0 or whole, as are all
 * eight neighbours); the one-pixel ramp follows native's quad-derivative
 * width there and the exact gradient on the CPU. Radii whose square leaves
 * 32 bits refuse OFF, and an AA line_to records AA_LINE that replays as the
 * direct CPU draw. */
static void ng_antialias_setting(rmgui_native_t *native)
{
    static const rmgui_rect_t boxes[]={{10,8,19,15},{11,9,19,15},{10,8,1,7},
        {10,8,3,3},{-3,-1,19,15},{5,4,50,41},{10,8,40,9}};
    static const int radii[]={-1,0,1,4,7,13,INT_MAX};
    static const rmgui_rect_t clips[]={{0,0,64,56},{15,6,1,2},{4,13,5,1}};
    for (int on=0;on<=1;++on) {
    rmgui_antialias_t setting=on ? RMGUI_ANTIALIAS_ON : RMGUI_ANTIALIAS_OFF;
    size_t cases=0,failures=ng_failures;
    int worst=0;
    for (int opaque=0;opaque<=1;++opaque)
        for (size_t b=0;b<sizeof boxes/sizeof boxes[0];++b)
            for (size_t r=0;r<sizeof radii/sizeof radii[0];++r)
                for (size_t c=0;c<sizeof clips/sizeof clips[0];++c)
                    for (int standalone=0;standalone<=1;++standalone) {
        CHECK(native_fixture_build(&ng,NATIVE_ROUNDED,1,opaque,0));
        size_t bytes=ng.reference.stride*(size_t)ng.reference.height;
        rmgui_color_t ink={239,61,173,(uint8_t)(standalone ? 255 : 181)};
        uint8_t *direct=ng_cpu_standalone;
        if (standalone || !opaque) memset(direct,0,bytes);
        else memcpy(direct,ng.initial,bytes);
        rmgui_fb_t fb={ng.reference.width,ng.reference.height,direct};
        rmgui__target_rounded_clip(&fb,clips[c],boxes[b],radii[r],ink,setting);
        rmgui_fb_t coverage={fb.width,fb.height,ng_standalone};
        memset(ng_standalone,0,bytes);
        rmgui__target_rounded_clip(&coverage,clips[c],boxes[b],radii[r],
            (rmgui_color_t){255,255,255,255},setting);
        rmgui_target_t target=record_begin(&ng_record,ng.reference.width,ng.reference.height);
        target.antialias=setting;
        rmgui_draw_fill_rounded_to(&target,boxes[b],radii[r],ink);
        for (size_t i=0;i<ng_record.stream.command_count;++i) ng_record.commands[i].clip=clips[c];
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        ng_render(native,ng_pixels,standalone);
        ++cases;
        /* OFF coverage is exact: the same pixels change, and only translucent
         * ink over an opaque page may round by the hardware blend row. */
        int limit=opaque && !standalone ? 2 : 0,good=1;
        for (size_t p=0;p<bytes;p+=4) {
            int x=(int)(p/4%(size_t)fb.width),y=(int)(p/4/(size_t)fb.width);
            uint8_t settled=ng_standalone[p+3];
            if (on && settled!=0 && settled!=255) continue;
            int skip=0;
            if (on) for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx)
                if (x+dx>=0 && x+dx<fb.width && y+dy>=0 && y+dy<fb.height &&
                    ng_standalone[4*((size_t)(y+dy)*(size_t)fb.width+(size_t)(x+dx))+3]!=settled)
                    skip=1;
            if (skip) continue;
            int changed_cpu=memcmp(direct+p,ng.initial+p,4)!=0;
            int changed_gpu=memcmp(ng_pixels+p,ng.initial+p,4)!=0;
            if (opaque && !standalone && changed_cpu!=changed_gpu) good=0;
            for (int k=0;k<4;++k) {
                int difference=abs(ng_pixels[p+(size_t)k]-direct[p+(size_t)k]);
                if (difference>worst) worst=difference;
                if (difference>limit) good=0;
            }
        }
        if (!good) {
            fprintf(stderr,"FAIL native-geometry antialias=%s rounded box=%d,%d,%d,%d radius=%d clip=%zu opaque=%d standalone=%d\n",
                on ? "ON" : "OFF",boxes[b].x,boxes[b].y,boxes[b].w,boxes[b].h,radii[r],c,opaque,standalone);
            ++ng_failures;
        }
    }
    printf("%s native-geometry antialias=%s rounded cases=%zu settled-max-difference=%d\n",
        ng_failures==failures ? "PASS" : "FAIL",on ? "ON" : "OFF",cases,worst);
    }
    rmgui_target_t target=record_begin(&ng_record,64,56);
    target.antialias=RMGUI_ANTIALIAS_OFF;
    rmgui_draw_fill_rounded_to(&target,(rmgui_rect_t){-50000,-50000,100064,100056},
        50000,(rmgui_color_t){239,61,173,181});
    CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_prepare_desc_t frame={.width=64,.height=56,.transparent_initial=1};
    CHECK(rmgui_native_prepare(native,&ng_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
    printf("PASS native-geometry aliased-rounded radius-50000 refused\n");
    static const int lines[][4]={{8,25,54,25},{31,7,31,49},{23,5,37,50},{52,41,9,12},{31,27,31,27}};
    for (size_t l=0;l<sizeof lines/sizeof lines[0];++l) {
        rmgui_color_t ink={239,61,173,181};
        memset(ng_cpu_standalone,0,64*56*4); memset(ng_readback,0,64*56*4);
        rmgui_fb_t fb={64,56,ng_cpu_standalone},replay={64,56,ng_readback};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        cpu.antialias=RMGUI_ANTIALIAS_ON;
        rmgui_draw_line_to(&cpu,lines[l][0],lines[l][1],lines[l][2],lines[l][3],ink);
        rmgui_target_t gpu=record_begin(&ng_record,64,56);
        gpu.antialias=RMGUI_ANTIALIAS_ON;
        rmgui_draw_line_to(&gpu,lines[l][0],lines[l][1],lines[l][2],lines[l][3],ink);
        CHECK(ng_record.stream.command_count==1 && ng_record.commands[0].op==RMGUI_CMD_AA_LINE);
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui_target_submit(&ng_record.stream,&replay,NULL,0)==RMGUI_TARGET_OK);
        CHECK(!memcmp(ng_cpu_standalone,ng_readback,64*56*4));
        size_t covered=0;
        for (int i=0;i<64*56;++i) covered+=ng_cpu_standalone[4*i+3]!=0;
        CHECK(covered>0);
    }
    printf("PASS native-geometry antialiased line_to records AA_LINE and replays as direct CPU\n");
}

static void ng_rounded_reference_edges(void)
{
    uint8_t pixels[4*4*4],before[sizeof pixels],coverage[4*4],regions[4*4];
    rmgui_fb_t fb={4,4,pixels};
    for (int i=0;i<16;++i) memcpy(pixels+4*i,(uint8_t[4]){10,20,30,40},4);
    memcpy(before,pixels,sizeof pixels);
    CHECK(native_rounded_reference(&fb,(rmgui_rect_t){-1,-1,3,3},0,
        (rmgui_rect_t){1,1,2,2},(rmgui_color_t){200,100,50,128},coverage,regions));
    for (int y=0;y<4;++y) for (int x=0;x<4;++x) {
        int p=y*4+x;
        CHECK(coverage[p]==(x==1 && y==1 ? 255 : 0));
        if (x==1 && y==1) CHECK(!memcmp(pixels+4*p,(uint8_t[4]){105,60,40,148},4));
        else CHECK(!memcmp(pixels+4*p,before+4*p,4));
        if (x<1 || y<1 || x>=3 || y>=3)
            CHECK(regions[p]==(NATIVE_REGION_LOCK|NATIVE_REGION_UNTOUCHED));
    }
    memcpy(before,pixels,sizeof pixels);
    CHECK(!native_rounded_reference(NULL,(rmgui_rect_t){0},0,
        (rmgui_rect_t){0},(rmgui_color_t){0},NULL,NULL));
    CHECK(!native_rounded_reference(&fb,(rmgui_rect_t){0,0,4,4},1,
        (rmgui_rect_t){0,0,4,4},(rmgui_color_t){255,255,255,255},pixels,NULL));
    CHECK(!native_rounded_reference(&fb,(rmgui_rect_t){0,0,4,4},1,
        (rmgui_rect_t){0,0,4,4},(rmgui_color_t){255,255,255,255},coverage,coverage+1));
    CHECK(!memcmp(pixels,before,sizeof pixels));
    rmgui_fb_t invalid={-1,4,pixels},missing={4,4,NULL},empty={0,4,NULL};
    CHECK(!native_rounded_reference(&invalid,(rmgui_rect_t){0},0,
        (rmgui_rect_t){0},(rmgui_color_t){0},NULL,NULL));
    CHECK(!native_rounded_reference(&missing,(rmgui_rect_t){0},0,
        (rmgui_rect_t){0},(rmgui_color_t){0},NULL,NULL));
    CHECK(native_rounded_reference(&empty,(rmgui_rect_t){0},0,
        (rmgui_rect_t){0},(rmgui_color_t){0},NULL,NULL));
    CHECK(native_rounded_reference(&fb,(rmgui_rect_t){INT_MAX,INT_MAX,INT_MAX,INT_MAX},
        INT_MAX,(rmgui_rect_t){0,0,4,4},(rmgui_color_t){255,255,255,255},coverage,regions));
    CHECK(!memcmp(pixels,before,sizeof pixels));
    for (int i=0;i<16;++i) CHECK(coverage[i]==0);
    uint8_t aa[16*11*4],a8[16*11],edges[16*11];
    for (int odd=0;odd<=1;++odd) for (int isolated=0;isolated<=1;++isolated) {
        memset(aa,0,sizeof aa);
        rmgui_fb_t target={16,10+odd,aa};
        rmgui_rect_t clip=isolated ? (rmgui_rect_t){15,7,1,1} : (rmgui_rect_t){0,0,16,11};
        CHECK(native_rounded_reference(&target,(rmgui_rect_t){-3,-1,19,15},7,clip,
            (rmgui_color_t){239,61,173,181},a8,edges));
        double distance=sqrt(50.0)-7;
        double vertical=odd ? sqrt(53.0)-sqrt(50.0) : distance;
        double c=.5-distance/hypot(sqrt(50.0)-sqrt(37.0),vertical);
        size_t p=7*16+15;
        CHECK(a8[p]==(uint8_t)lround(255*c));
        CHECK(aa[4*p]==(uint8_t)lround(239*181/255.0*c));
        CHECK(aa[4*p+1]==(uint8_t)lround(61*181/255.0*c));
        CHECK(aa[4*p+2]==(uint8_t)lround(173*181/255.0*c));
        CHECK(aa[4*p+3]==(uint8_t)lround(181*c));
        CHECK(edges[p]==NATIVE_REGION_EDGE);
        p=6*16+15;
        if (isolated) {
            CHECK(a8[p]==0 && edges[p]==(NATIVE_REGION_LOCK|NATIVE_REGION_UNTOUCHED));
            CHECK(!memcmp(aa+4*p,(uint8_t[4]){0,0,0,0},4));
        } else {
            CHECK(a8[p]==255 && aa[4*p+3]==181 && edges[p]==NATIVE_REGION_EDGE);
        }
    }
    puts("PASS native-geometry rounded-reference-storage-clipping-over");
}

typedef enum {
    NG_LINE_HORIZONTAL, NG_LINE_VERTICAL, NG_LINE_STEEP, NG_LINE_REVERSE,
    NG_LINE_POINT, NG_LINE_LARGE, NG_LINE_CURVES,
    NG_DISC_ZERO, NG_DISC_NEGATIVE, NG_DISC_TINY,
    NG_RING_THIN, NG_RING_EQUAL, NG_RING_REVERSED,
    NG_BUTT_HORIZONTAL, NG_BUTT_VERTICAL, NG_ROUND_STEEP, NG_ROUND_REVERSE,
    NG_BUTT_POINT, NG_ROUND_POINT, NG_LINE_ZERO_WIDTH, NG_AA_LINE_LARGE,
    NG_POLYGON_REVERSE, NG_POLYGON_COLLINEAR, NG_POLYGON_DUPLICATE, NG_POLYGON_LARGE,
    NG_STROKE_CORNERS, NG_STROKE_COLLAPSED,
    NG_GLOW_ONE, NG_GLOW_EIGHT,
    NG_ELLIPSE_VERTICAL, NG_ELLIPSE_THIN, NG_ELLIPSE_Q8_ROUNDING,
    NG_ELLIPSE_TRANSFORMED, NG_ELLIPSE_ZERO_X, NG_ELLIPSE_ZERO_Y,
    NG_ELLIPSE_NEGATIVE, NG_ELLIPSE_LARGE, NG_GEOMETRY_ADD
} ng_case;

typedef struct { const char *name; native_class op; ng_case id; int fractional; } ng_scenario;

static void ng_draw_case(rmgui_target_t *target, ng_case id, int standalone)
{
    rmgui_rect_t clip={0,0,target->width,target->height};
    rmgui_color_t c={239,61,173,(uint8_t)(standalone ? 255 : 181)};
    rmgui_draw_point_t a={17*Q+Q/4,15*Q+Q/4}, b={47*Q+Q/4,37*Q+Q/2};
    rmgui_draw_point_t center={31*Q+Q/4,27*Q+Q/2};
    rmgui_corner_radii_t corners={2,9,13,5};
    rmgui_rect_t box={15,12,33,29};
    rmgui_draw_point_t polygon[4]={{12*Q+Q/4,17*Q},{39*Q,10*Q+Q/4},
        {51*Q+Q/2,34*Q},{23*Q,44*Q+Q/4}};
    /* The LINE scenarios are the Bresenham line: antialias OFF. */
    if (id>=NG_LINE_HORIZONTAL && id<=NG_LINE_CURVES) target->antialias=RMGUI_ANTIALIAS_OFF;
    switch (id) {
    case NG_GEOMETRY_ADD:
        if (ng_add_part<0 || ng_add_part==0) rmgui_draw_aa_disc_to(target,clip,center,9*Q,c,RMGUI_DRAW_MODE_ADD);
        if (ng_add_part<0 || ng_add_part==1) rmgui_draw_aa_ring_to(target,clip,center,13*Q,10*Q,c,RMGUI_DRAW_MODE_ADD);
        if (ng_add_part<0 || ng_add_part==2) rmgui_draw_aa_line_to(target,clip,a,b,2*Q,RMGUI_DRAW_CAP_ROUND,c,RMGUI_DRAW_MODE_ADD);
        if (ng_add_part<0 || ng_add_part==3) rmgui_draw_aa_polygon_to(target,clip,polygon,4,c,RMGUI_DRAW_MODE_ADD);
        if (ng_add_part<0 || ng_add_part==4) rmgui_draw_aa_ellipse_to(target,clip,center,16*Q,5*Q,c,RMGUI_DRAW_MODE_ADD);
        if (ng_add_part<0 || ng_add_part==5) CHECK(rmgui_draw_stroke_rounded_to(target,clip,box,corners,Q,c,RMGUI_DRAW_MODE_ADD)==0);
        break;
    case NG_LINE_HORIZONTAL: rmgui_draw_line_to(target,8,25,54,25,c); break;
    case NG_LINE_VERTICAL: rmgui_draw_line_to(target,31,7,31,49,c); break;
    case NG_LINE_STEEP: rmgui_draw_line_to(target,23,5,37,50,c); break;
    case NG_LINE_REVERSE: rmgui_draw_line_to(target,52,41,9,12,c); break;
    case NG_LINE_POINT: rmgui_draw_line_to(target,31,27,31,27,c); break;
    case NG_LINE_LARGE: rmgui_draw_line_to(target,-30000,-29995,30000,30005,c); break;
    case NG_LINE_CURVES: {
        /* MOTION plot_curve shape: one segment per device column, opaque ink. */
        rmgui_color_t ink={231,235,240,255};
        int ease_previous=0, spring_previous=0;
        for (int x=0;x<48;++x) {
            double t=x/47.0, e=t<0.5 ? 2*t*t : 1-2*(1-t)*(1-t);
            int ease=26-(int)lround(20*e);
            int spring=52-(int)lround(14*(1-exp(-x/12.0)*cos(0.35*x)));
            int x0=8+x-1+ng_line_shift;
            if (x) {
                rmgui_draw_line_to(target,x0,ease_previous,x0+1,ease,ink);
                rmgui_draw_line_to(target,x0,spring_previous,x0+1,spring,ink);
            }
            ease_previous=ease; spring_previous=spring;
        }
        break;
    }
    case NG_DISC_ZERO: case NG_DISC_NEGATIVE: case NG_DISC_TINY:
        rmgui_draw_aa_disc_to(target,clip,center,id==NG_DISC_ZERO ? 0 :
            id==NG_DISC_NEGATIVE ? -Q : 127,c,RMGUI_DRAW_MODE_OVER); break;
    case NG_RING_THIN: case NG_RING_EQUAL: case NG_RING_REVERSED:
        rmgui_draw_aa_ring_to(target,clip,center,12*Q+Q/4,
            id==NG_RING_THIN ? 11*Q+7*Q/8 : id==NG_RING_EQUAL ? 12*Q+Q/4 : 13*Q,
            c,RMGUI_DRAW_MODE_OVER); break;
    case NG_BUTT_HORIZONTAL: case NG_BUTT_VERTICAL: case NG_ROUND_STEEP:
    case NG_ROUND_REVERSE: case NG_BUTT_POINT: case NG_ROUND_POINT:
    case NG_LINE_ZERO_WIDTH: case NG_AA_LINE_LARGE: {
        rmgui_draw_cap_t cap=RMGUI_DRAW_CAP_ROUND;
        if (id==NG_BUTT_HORIZONTAL) { b.y_q16=a.y_q16; cap=RMGUI_DRAW_CAP_BUTT; }
        if (id==NG_BUTT_VERTICAL) { b.x_q16=a.x_q16; cap=RMGUI_DRAW_CAP_BUTT; }
        if (id==NG_ROUND_STEEP) { a=(rmgui_draw_point_t){23*Q,6*Q}; b=(rmgui_draw_point_t){37*Q,49*Q}; }
        if (id==NG_ROUND_REVERSE) { rmgui_draw_point_t tmp=a; a=b; b=tmp; }
        if (id==NG_BUTT_POINT || id==NG_ROUND_POINT) b=a;
        if (id==NG_BUTT_POINT) cap=RMGUI_DRAW_CAP_BUTT;
        if (id==NG_AA_LINE_LARGE) { a=(rmgui_draw_point_t){-30000*Q,-29995*Q}; b=(rmgui_draw_point_t){30000*Q,30005*Q}; }
        rmgui_draw_aa_line_to(target,clip,a,b,id==NG_LINE_ZERO_WIDTH ? 0 : 5*Q+Q/4,
            cap,c,RMGUI_DRAW_MODE_OVER); break;
    }
    case NG_POLYGON_REVERSE: case NG_POLYGON_COLLINEAR:
    case NG_POLYGON_DUPLICATE: case NG_POLYGON_LARGE:
        if (id==NG_POLYGON_REVERSE) {
            for (int i=0;i<2;++i) { rmgui_draw_point_t tmp=polygon[i]; polygon[i]=polygon[3-i]; polygon[3-i]=tmp; }
        }
        if (id==NG_POLYGON_COLLINEAR)
            for (int i=0;i<4;++i) polygon[i]=(rmgui_draw_point_t){(12+10*i)*Q,(12+10*i)*Q};
        if (id==NG_POLYGON_DUPLICATE) polygon[2]=polygon[1];
        if (id==NG_POLYGON_LARGE) {
            polygon[0]=(rmgui_draw_point_t){-30000*Q,20*Q+Q/4};
            polygon[1]=(rmgui_draw_point_t){30000*Q,20*Q+Q/4};
            polygon[2]=(rmgui_draw_point_t){30000*Q,35*Q+Q/2};
            polygon[3]=(rmgui_draw_point_t){-30000*Q,35*Q+Q/2};
        }
        rmgui_draw_aa_polygon_to(target,clip,polygon,4,c,RMGUI_DRAW_MODE_OVER); break;
    case NG_STROKE_CORNERS: case NG_STROKE_COLLAPSED:
        if (id==NG_STROKE_COLLAPSED) box.h=28;
        CHECK(rmgui_draw_stroke_rounded_to(target,clip,box,corners,
            id==NG_STROKE_COLLAPSED ? 14*Q : 2*Q+Q/4,
            c,RMGUI_DRAW_MODE_OVER)==0); break;
    case NG_GLOW_ONE: case NG_GLOW_EIGHT:
        CHECK(rmgui_draw_glow_rounded_to(target,clip,box,corners,
            id==NG_GLOW_ONE ? 1 : 8,c,RMGUI_DRAW_MODE_OVER)==0); break;
    case NG_ELLIPSE_VERTICAL: case NG_ELLIPSE_THIN: case NG_ELLIPSE_Q8_ROUNDING:
    case NG_ELLIPSE_TRANSFORMED: case NG_ELLIPSE_ZERO_X: case NG_ELLIPSE_ZERO_Y:
    case NG_ELLIPSE_NEGATIVE: case NG_ELLIPSE_LARGE: {
        int32_t rx=12*Q+Q/4, ry=8*Q+Q/4;
        if (id==NG_ELLIPSE_VERTICAL) { rx=8*Q+Q/4; ry=18*Q+Q/4; }
        if (id==NG_ELLIPSE_THIN) rx=3*Q/8;
        if (id==NG_ELLIPSE_Q8_ROUNDING) { center.x_q16+=127; center.y_q16+=128; rx+=128; ry+=127; }
        if (id==NG_ELLIPSE_TRANSFORMED) {
            rmgui_draw_point_t local={10*Q+Q/4,12*Q+Q/2};
            center=(rmgui_draw_point_t){2*local.x_q16+9*Q,local.y_q16+11*Q};
            rx=2*(7*Q+Q/4); ry=5*Q+Q/2;
        }
        if (id==NG_ELLIPSE_ZERO_X) rx=0;
        if (id==NG_ELLIPSE_ZERO_Y) ry=0;
        if (id==NG_ELLIPSE_NEGATIVE) rx=-Q;
        if (id==NG_ELLIPSE_LARGE) { center.x_q16=-29970*Q; rx=30000*Q; ry=20*Q; }
        rmgui_draw_aa_ellipse_to(target,clip,center,rx,ry,c,RMGUI_DRAW_MODE_OVER); break;
    }
    }
}

static void ng_add_provenance(void)
{
    int width=ng.reference.width,height=ng.reference.height;
    rmgui_rect_t clip=fixture_clip(&ng,-1);
    rmgui_fb_t fb={width,height,ng_cpu_standalone};
    rmgui_target_t target=rmgui_target_cpu(&fb);
    for (ng_add_part=0;ng_add_part<6;++ng_add_part) {
        memset(ng_cpu_standalone,0,ng.reference.stride*(size_t)height);
        ng_draw_case(&target,NG_GEOMETRY_ADD,1);
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            if (!contains(clip,x,y)) continue;
            int index=y*width+x,alpha=ng_cpu_standalone[4*index+3];
            int edge=alpha>0 && alpha<255;
            for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
                int nx=x+dx,ny=y+dy;
                if (!contains(clip,nx,ny)) continue;
                int occupied=nx>=0 && ny>=0 && nx<width && ny<height &&
                    ng_cpu_standalone[4*(ny*width+nx)+3]!=0;
                if (occupied!=(alpha!=0)) edge=1;
            }
            if (edge) ng.regions[index]|=NATIVE_REGION_EDGE;
        }
    }
    ng_add_part=-1;
}

/* The browser native gate's LINE provenance: CPU line pixels plus their
 * one-pixel band are the selected group, so empty canvas cannot dilute it. */
static void ng_line_band(void)
{
    int width=ng.reference.width, height=ng.reference.height;
    rmgui_rect_t clip=fixture_clip(&ng,-1);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        if (!contains(clip,x,y)) continue;
        int band=0;
        for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx)
            if (contains(clip,x+dx,y+dy) && ng.coverage[(y+dy)*width+x+dx]) band=1;
        ng.regions[y*width+x]=(uint8_t)(band ? NATIVE_REGION_EFFECT|NATIVE_REGION_EDGE : 0);
    }
}

static void ng_custom_oracle(const ng_scenario *scenario, int opaque, int variant)
{
    CHECK(native_fixture_build(&ng,scenario->op,1,opaque,variant));
    size_t bytes=ng.reference.stride*(size_t)ng.reference.height;
    memcpy(ng.rgba,ng.initial,bytes); memset(ng_cpu_standalone,0,bytes);
    rmgui_fb_t fb={ng.reference.width,ng.reference.height,ng.rgba};
    rmgui_fb_t standalone={ng.reference.width,ng.reference.height,ng_cpu_standalone};
    rmgui_target_t target=rmgui_target_cpu(&fb), coverage=rmgui_target_cpu(&standalone);
    ng_draw_case(&target,scenario->id,0); ng_draw_case(&coverage,scenario->id,1);
    rmgui_rect_t clip=fixture_clip(&ng,-1);
    for (int y=0;y<ng.reference.height;++y) for (int x=0;x<ng.reference.width;++x) {
        size_t p=(size_t)y*(size_t)ng.reference.width+(size_t)x;
        if (!contains(clip,x,y)) {
            memcpy(ng.rgba+4*p,ng.initial+4*p,4); memset(ng_cpu_standalone+4*p,0,4);
        }
        ng.coverage[p]=ng_cpu_standalone[4*p+3];
    }
    metadata(&ng);
    if (scenario->id==NG_GEOMETRY_ADD) ng_add_provenance();
    if (scenario->id==NG_LINE_CURVES) ng_line_band();
}

static void ng_custom_record(ng_case id, int standalone)
{
    rmgui_target_t target=record_begin(&ng_record,ng.reference.width,ng.reference.height);
    ng_draw_case(&target,id,standalone);
    rmgui_rect_t clip=fixture_clip(&ng,-1);
    for (size_t i=0;i<ng_record.stream.command_count;++i)
        ng_record.commands[i].clip=rmgui_rect_intersect(ng_record.commands[i].clip,clip);
    CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
}

static void ng_line_shift_control(rmgui_native_t *native, ng_case id)
{
    ng_line_shift=1;
    ng_custom_record(id,0); ng_render(native,ng_pixels,0);
    ng_custom_record(id,1); ng_render(native,ng_standalone,1);
    ng_line_shift=0;
    for (int p=0;p<ng.reference.width*ng.reference.height;++p)
        ng_coverage[p]=ng_standalone[4*p+3];
    native_report report;
    CHECK(!ng_compare(ng_pixels,ng_coverage,1,&report));
    printf("PASS native-geometry shift-1px-control class=%s opaque=%d variant=%d rejected=%s\n",
        native_tolerances[ng.op].name,ng.opaque,ng.variant,report.failed_metric);
}

static void ng_boundaries(rmgui_native_t *native)
{
    static const ng_scenario scenarios[]={
        {"geometry-add-overlap",NATIVE_AA_POLYGON,NG_GEOMETRY_ADD,1},
        {"line-horizontal",NATIVE_LINE,NG_LINE_HORIZONTAL,0},
        {"line-vertical",NATIVE_LINE,NG_LINE_VERTICAL,0},
        {"line-steep",NATIVE_LINE,NG_LINE_STEEP,0},
        {"line-reversed",NATIVE_LINE,NG_LINE_REVERSE,0},
        {"line-point",NATIVE_LINE,NG_LINE_POINT,0},
        {"line-large-clipped",NATIVE_LINE,NG_LINE_LARGE,0},
        {"line-motion-curves",NATIVE_LINE,NG_LINE_CURVES,1},
        {"disc-zero",NATIVE_AA_DISC,NG_DISC_ZERO,0},
        {"disc-negative",NATIVE_AA_DISC,NG_DISC_NEGATIVE,0},
        {"disc-sub-q8",NATIVE_AA_DISC,NG_DISC_TINY,0},
        {"ring-three-eighth-pixel",NATIVE_AA_RING,NG_RING_THIN,1},
        {"ring-equal-radii",NATIVE_AA_RING,NG_RING_EQUAL,0},
        {"ring-inner-exceeds-outer",NATIVE_AA_RING,NG_RING_REVERSED,0},
        {"butt-horizontal",NATIVE_AA_LINE,NG_BUTT_HORIZONTAL,1},
        {"butt-vertical",NATIVE_AA_LINE,NG_BUTT_VERTICAL,1},
        {"round-steep",NATIVE_AA_LINE,NG_ROUND_STEEP,1},
        {"round-reversed",NATIVE_AA_LINE,NG_ROUND_REVERSE,1},
        {"butt-zero-length",NATIVE_AA_LINE,NG_BUTT_POINT,0},
        {"round-zero-length",NATIVE_AA_LINE,NG_ROUND_POINT,0},
        {"aa-line-zero-width",NATIVE_AA_LINE,NG_LINE_ZERO_WIDTH,0},
        {"aa-line-large-clipped",NATIVE_AA_LINE,NG_AA_LINE_LARGE,1},
        {"polygon-clockwise",NATIVE_AA_POLYGON,NG_POLYGON_REVERSE,1},
        {"polygon-collinear",NATIVE_AA_POLYGON,NG_POLYGON_COLLINEAR,0},
        {"polygon-duplicate-vertex",NATIVE_AA_POLYGON,NG_POLYGON_DUPLICATE,1},
        {"polygon-large-clipped",NATIVE_AA_POLYGON,NG_POLYGON_LARGE,1},
        {"stroke-distinct-corners",NATIVE_STROKE_ROUNDED,NG_STROKE_CORNERS,1},
        {"stroke-collapsed-inner",NATIVE_STROKE_ROUNDED,NG_STROKE_COLLAPSED,1},
        {"glow-one",NATIVE_GLOW_ROUNDED,NG_GLOW_ONE,0},
        {"glow-analytic-limit-eight",NATIVE_GLOW_ROUNDED,NG_GLOW_EIGHT,0},
        {"ellipse-vertical",NATIVE_AA_ELLIPSE,NG_ELLIPSE_VERTICAL,1},
        {"ellipse-subpixel-width",NATIVE_AA_ELLIPSE,NG_ELLIPSE_THIN,1},
        {"ellipse-q8-half-rounding",NATIVE_AA_ELLIPSE,NG_ELLIPSE_Q8_ROUNDING,1},
        {"ellipse-recorded-scale-translate",NATIVE_AA_ELLIPSE,NG_ELLIPSE_TRANSFORMED,1},
        {"ellipse-zero-rx",NATIVE_AA_ELLIPSE,NG_ELLIPSE_ZERO_X,0},
        {"ellipse-zero-ry",NATIVE_AA_ELLIPSE,NG_ELLIPSE_ZERO_Y,0},
        {"ellipse-negative-radius",NATIVE_AA_ELLIPSE,NG_ELLIPSE_NEGATIVE,0},
        {"ellipse-large-center-radius",NATIVE_AA_ELLIPSE,NG_ELLIPSE_LARGE,1}
    };
    for (size_t i=0;i<sizeof scenarios/sizeof scenarios[0];++i)
        for (int opaque=0;opaque<=1;++opaque) for (int variant=0;variant<3;++variant) {
            const ng_scenario *scenario=&scenarios[i];
            ng_opaque_ink=scenario->id==NG_LINE_CURVES;
            ng_custom_oracle(scenario,opaque,variant);
            ng_custom_record(scenario->id,0); ng_render(native,ng_pixels,0);
            ng_custom_record(scenario->id,1); ng_render(native,ng_standalone,1);
            for (int p=0;p<ng.reference.width*ng.reference.height;++p)
                ng_coverage[p]=ng_standalone[4*p+3];
            ng_result(scenario->name,scenario->fractional);
            if (scenario->id==NG_LINE_CURVES) {
                ng_binary_control(native,(rmgui_color_t){231,235,240,255});
                ng_line_shift_control(native,scenario->id);
            }
        }
    ng_opaque_ink=0;
}

static void ng_invalid_strokes(void)
{
    static const int32_t widths[]={0,40*Q};
    rmgui_rect_t clip={0,0,W,H}, box={15,12,33,28};
    rmgui_corner_radii_t corners={2,9,13,5};
    for (size_t i=0;i<sizeof widths/sizeof widths[0];++i) {
        memset(ng_pixels,37,(size_t)W*H*4);
        memcpy(ng_standalone,ng_pixels,(size_t)W*H*4);
        rmgui_fb_t fb={W,H,ng_pixels};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        CHECK(rmgui_draw_stroke_rounded_to(&cpu,clip,box,corners,widths[i],
            color,RMGUI_DRAW_MODE_OVER)==-1);
        CHECK(!memcmp(ng_pixels,ng_standalone,(size_t)W*H*4));
        rmgui_target_t target=record_begin(&ng_record,W,H);
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){1,1,20,20},color);
        CHECK(rmgui_draw_stroke_rounded_to(&target,clip,box,corners,widths[i],
            color,RMGUI_DRAW_MODE_OVER)==-1);
        CHECK(ng_record.stream.command_count==1);
        CHECK(ng_record.stream.status==RMGUI_TARGET_INVALID);
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_INVALID);
        rmgui_target_discard(&ng_record.stream);
        printf("PASS native-geometry invalid-stroke width-q16=%d cpu-unchanged record-invalid\n",
            (int)widths[i]);
    }
}


static void ng_cpu_ellipse_replay(void)
{
    for (int mode=0;mode<=1;++mode) for (int opaque=0;opaque<=1;++opaque)
        for (int variant=0;variant<3;++variant) {
            CHECK(native_fixture_build(&ng,NATIVE_AA_ELLIPSE,1,opaque,variant));
            memcpy(ng_pixels,ng.initial,BYTES); memcpy(ng_standalone,ng.initial,BYTES);
            rmgui_fb_t direct={ng.reference.width,ng.reference.height,ng_pixels};
            rmgui_fb_t replayed={ng.reference.width,ng.reference.height,ng_standalone};
            rmgui_target_t cpu=rmgui_target_cpu(&direct);
            rmgui_target_t record=record_begin(&ng_record,direct.width,direct.height);
            rmgui_rect_t clip=fixture_clip(&ng,-1);
            rmgui_draw_point_t center={31*Q+128,27*Q-128};
            rmgui_color_t ink={239,61,173,181};
            rmgui_draw_aa_ellipse_to(&cpu,clip,center,12*Q+127,8*Q+128,ink,(rmgui_draw_mode_t)mode);
            rmgui_draw_aa_ellipse_to(&record,clip,center,12*Q+127,8*Q+128,ink,(rmgui_draw_mode_t)mode);
            CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
            CHECK(rmgui_target_submit(&ng_record.stream,&replayed,NULL,0)==RMGUI_TARGET_OK);
            CHECK(!memcmp(ng_pixels,ng_standalone,ng.reference.stride*(size_t)direct.height));
        }
    puts("PASS native-geometry cpu-ellipse-record-replay byte-identical modes=OVER,ADD variants=full,clip,damage");
}

static void ng_invalid_polygons(rmgui_native_t *native)
{
    static const rmgui_draw_point_t polygons[2][4]={
        {{8*Q,8*Q},{50*Q,8*Q},{20*Q,20*Q},{8*Q,45*Q}},
        {{8*Q,8*Q},{50*Q,45*Q},{8*Q,45*Q},{50*Q,8*Q}}};
    for (size_t i=0;i<2;++i) {
        rmgui_target_t target=record_begin(&ng_record,W,H);
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){1,1,20,20},color);
        rmgui_draw_aa_polygon_to(&target,(rmgui_rect_t){0,0,W,H},polygons[i],4,color,RMGUI_DRAW_MODE_OVER);
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        size_t draws=traced_draws,passes=traced_passes,writes=ng_buffer_writes;
        ng_guard(1);
        CHECK(rmgui_native_prepare(native,&ng_record.stream,
            &(rmgui_native_prepare_desc_t){.width=W,.height=H,
                .damage=&(rmgui_rect_t){0,0,1,1}})==RMGUI_NATIVE_REFUSED);
        ng_guard(0);
        CHECK(rmgui_native_status(native).opcode==RMGUI_CMD_AA_POLYGON);
        CHECK(rmgui_native_status(native).command_index==1);
        CHECK(traced_draws==draws && traced_passes==passes && ng_buffer_writes==writes);
        printf("PASS native-geometry invalid-polygon case=%zu no-prefix-work\n",i);
        sg_commit();
    }
}

static void ng_retained_polygon(rmgui_native_t *native, int fits)
{
    CHECK(native_fixture_build(&ng,NATIVE_AA_POLYGON,1,0,0));
    for (int frame=0;frame<4;++frame) {
        rmgui_target_t t=record_begin(&ng_record,ng.reference.width,ng.reference.height);
        rmgui_draw_point_t p[]={{8*Q,8*Q},{48*Q,8*Q},{48*Q,40*Q},{8*Q,40*Q}};
        if (frame==3) p[0].x_q16+=12*Q;
        rmgui_draw_aa_polygon_to(&t,(rmgui_rect_t){0,0,t.width,t.height},p,4,color,RMGUI_DRAW_MODE_OVER);
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        ng_render(native,ng_pixels,1);
        size_t bytes=ng.reference.stride*(size_t)ng.reference.height;
        if (!frame) memcpy(ng_standalone,ng_pixels,bytes);
        else CHECK((memcmp(ng_standalone,ng_pixels,bytes)==0)==(frame<3));
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        CHECK(stats.retained_geometry_hits==(fits && frame==2));
        CHECK((stats.index_upload_bytes==0)==(fits && frame==2));
        CHECK((stats.staging_upload_bytes==0)==(fits && frame==2));
        CHECK((stats.instance_upload_bytes==0)==(frame==2));
    }
}

static void ng_line_control_result(const char *name, int fractional)
{
    native_report report;
    CHECK(!ng_compare(ng_pixels,ng_coverage,fractional,&report));
    double margin=strcmp(report.failed_metric,"fractional_pixels")==0 ?
        report.failed_threshold-report.failed_value : report.failed_value-report.failed_threshold;
    printf("PASS native-geometry line-control=%s rejected=%s value=%.9f threshold=%.9f margin=%.9f\n",
        name,report.failed_metric,report.failed_value,report.failed_threshold,margin);
}

static void ng_fan_record(int control)
{
    rmgui_target_t target=record_begin(&ng_record,NG_PAGE_WIDTH,NG_PAGE_HEIGHT);
    target.antialias=RMGUI_ANTIALIAS_OFF;
    int shift=control==1;
    for (int i=0;i<=8;++i) {
        rmgui_draw_line_to(&target,948+shift,217,948+shift+i*221/8,122,
            (rmgui_color_t){214,64,56,255});
        if (control==3 && i==1) continue;
        rmgui_draw_line_to(&target,948+shift,217,1169+shift,217-i*95/8,
            control==2 ? (rmgui_color_t){255,255,255,255} : (rmgui_color_t){56,104,214,255});
    }
    CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
}

static void ng_draw_fan(rmgui_native_t *native)
{
    ng.op=NATIVE_LINE; ng.scale=1; ng.opaque=1; ng.variant=0;
    ng_page=ng_opaque_ink=1;
    ng.reference=(native_image){ng_page_reference,NG_PAGE_WIDTH,NG_PAGE_HEIGHT,NG_PAGE_WIDTH*4};
    for (size_t p=0;p<NG_PAGE_PIXELS;++p)
        memcpy(ng_page_reference+4*p,(uint8_t[]){9,11,16,255},4);
    memset(ng_cpu_standalone,0,sizeof ng_cpu_standalone);
    ng_fan_record(0);
    rmgui_fb_t cpu={NG_PAGE_WIDTH,NG_PAGE_HEIGHT,ng_page_reference};
    rmgui_fb_t coverage={NG_PAGE_WIDTH,NG_PAGE_HEIGHT,ng_cpu_standalone};
    CHECK(rmgui_target_submit(&ng_record.stream,&cpu,NULL,0)==RMGUI_TARGET_OK);
    ng_fan_record(0);
    CHECK(rmgui_target_submit(&ng_record.stream,&coverage,NULL,0)==RMGUI_TARGET_OK);
    for (size_t p=0;p<NG_PAGE_PIXELS;++p) ng_page_coverage[p]=ng_cpu_standalone[4*p+3];
    memset(ng_page_regions,0,sizeof ng_page_regions);
    for (int y=121;y<=218;++y) for (int x=947;x<=1170;++x) {
        int band=0;
        for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx)
            if (ng_page_coverage[(y+dy)*NG_PAGE_WIDTH+x+dx]) band=1;
        if (band) ng_page_regions[y*NG_PAGE_WIDTH+x]=NATIVE_REGION_EFFECT|NATIVE_REGION_EDGE;
    }
    ng.meta=(native_roi){.roi={946,120,226,100},.regions=ng_page_regions,
        .reference_coverage=ng_page_coverage};
    ng_fan_record(0); ng_render(native,ng_pixels,0);
    ng_fan_record(0); ng_render(native,ng_standalone,1);
    for (size_t p=0;p<NG_PAGE_PIXELS;++p) ng_coverage[p]=ng_standalone[4*p+3];
    ng_result("line-draw-page-fan",1);
    for (int control=1;control<=3;++control) {
        ng_fan_record(control); ng_render(native,ng_pixels,0);
        ng_fan_record(control); ng_render(native,ng_standalone,1);
        for (size_t p=0;p<NG_PAGE_PIXELS;++p) ng_coverage[p]=ng_standalone[4*p+3];
        ng_line_control_result(control==1 ? "shift-1px" : control==2 ? "wrong-colour" : "dropped-line",1);
    }
    memcpy(ng_pixels,ng_page_reference,NG_PAGE_BYTES);
    memcpy(ng_coverage,ng_page_coverage,NG_PAGE_PIXELS);
    ng_line_control_result("no-aa",1);
    ng_page=ng_opaque_ink=0;
}

static void ng_doubled_endpoints(rmgui_native_t *native)
{
    CHECK(native_fixture_build(&ng,NATIVE_LINE,1,0,0));
    memset(ng.rgba,0,BYTES); memset(ng.coverage,0,PIXELS);
    rmgui_fb_t cpu={ng.reference.width,ng.reference.height,ng.rgba};
    rmgui_target_t target=rmgui_target_cpu(&cpu);
    target.antialias=RMGUI_ANTIALIAS_OFF;
    rmgui_color_t ink={255,255,255,128};
    rmgui_draw_line_to(&target,30,27,31,27,ink);
    ng.coverage[27*ng.reference.width+30]=ng.coverage[27*ng.reference.width+31]=255;
    metadata(&ng); ng_line_band();
    for (int doubled=0;doubled<=1;++doubled) {
        target=record_begin(&ng_record,ng.reference.width,ng.reference.height);
        target.antialias=RMGUI_ANTIALIAS_OFF;
        rmgui_draw_line_to(&target,30,27,31,27,ink);
        if (doubled) {
            rmgui_draw_pixel_to(&target,30,27,ink);
            rmgui_draw_pixel_to(&target,31,27,ink);
        }
        CHECK(rmgui_target_finish(&ng_record.stream)==RMGUI_TARGET_OK);
        ng_render(native,ng_pixels,0);
        memset(ng_coverage,0,PIXELS);
        ng_coverage[27*ng.reference.width+30]=ng_coverage[27*ng.reference.width+31]=255;
        if (doubled) ng_line_control_result("doubled-endpoints",0);
        else ng_result("line-inclusive-endpoints",0);
    }
}


int main(void)
{
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .begin_pass=trace_pass,.apply_pipeline=trace_pipeline,.make_pipeline=ng_pipeline,
        .write_buffer_transient=ng_write,.copy_buffer_to_image=trace_upload_copy});
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=64,
        .upload_bytes=1024*1024,.atlas_width=128,.atlas_height=128,.glyphs=16,
        .resource_width=128,.resource_height=128},.vertices=1024,.indices=2048,
        .parameters=128,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    ng_matrix(native); ng_quad_clip_edges(native); ng_boundaries(native); ng_invalid_strokes();
    ng_rounded_reference_edges();
    ng_rounded_boundaries(native);
    ng_antialias_setting(native);
    ng_cpu_ellipse_replay();
    ng_invalid_polygons(native);
    ng_retained_polygon(native,1);
    ng_draw_fan(native); ng_doubled_endpoints(native);
    rmgui_native_release(native);
    /* Derive exact budgets for the polygon alone, then undersize only indices. */
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    ng_retained_polygon(native,1);
    rmgui_native_high_water_t peak=rmgui_native_high_water(native);
    rmgui_native_release(native);
    CHECK(peak.retained_index_bytes>4);
    for (int fits=0;fits<=1;++fits) {
        rmgui_native_profile_t profile={.retained_vertex_bytes=peak.retained_vertex_bytes,
            .retained_index_bytes=peak.retained_index_bytes-(fits ? 0 : 4)};
        CHECK(rmgui_native_create_profile(&native,&desc,&profile)==RMGUI_NATIVE_OK);
        ng_retained_polygon(native,fits);
        rmgui_native_release(native);
    }
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-geometry software measured frames=%zu instances=%zu draws=%zu passes=%zu metric-failures=%zu\n",
        ng_failures ? "FAIL" : "PASS",ng_frames,ng_instances,ng_draws,ng_passes,ng_failures);
    sg_shutdown(); context_close();
    return ng_failures ? 1 : 0;
}
