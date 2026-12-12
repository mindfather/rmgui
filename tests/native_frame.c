#include "gpu_harness.c"
#include "native_frame.h"
#include "target_native_effects.h"
#include "target_hsv.h"
#include <rmgui/colorpicker.h>
#include <limits.h>
#include "native_fixtures.c"

static native_fixture nf;
static recording nf_record, nf_child;
static uint8_t nf_pixels[BYTES], nf_standalone[BYTES], nf_coverage[PIXELS];
static uint8_t nf_readback[BYTES], nf_strict[BYTES];
static size_t nf_pipeline_creates, nf_buffer_writes;
static size_t nf_frames, nf_total_instances, nf_total_draws;
static size_t nf_metric_failures;

static void nf_create_pipeline(const sg_pipeline_desc *d, sg_pipeline p, void *u)
{
    (void)d; (void)p; (void)u; ++nf_pipeline_creates;
}
static void nf_write_buffer(const sg_write_buffer_desc *d, void *u)
{
    (void)d; (void)u; ++nf_buffer_writes;
}
static void nf_guard(int on)
{
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=on;
#else
    (void)on;
#endif
}

static void nf_record_fixture(int fault, int standalone)
{
    rmgui_target_t t=record_begin(&nf_record,nf.reference.width,nf.reference.height);
    CHECK(scene(&nf,fault,standalone,&t,&nf_child,NULL,NULL,NULL,NULL,NULL));
    rmgui_rect_t clip=fixture_clip(&nf,fault);
    for (size_t i=0;i<nf_record.stream.command_count;++i)
        nf_record.commands[i].clip=rmgui_rect_intersect(nf_record.commands[i].clip,clip);
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
}

static void nf_render(rmgui_native_t *native, uint8_t *pixels, int standalone,
    int wrong_blend)
{
    int width=nf.reference.width,height=nf.reference.height;
    size_t row=(size_t)width*4;
    sg_image image=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    rmgui_rect_t damage=fixture_clip(&nf,-1);
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=nf.variant==2 ? &damage : NULL,.transparent_initial=!nf.opaque};
    size_t draws=traced_draws,passes_before=traced_passes;
    size_t pipelines=nf_pipeline_creates,writes=nf_buffer_writes;
    rmgui_native_stats_t before=rmgui_native_stats(native);
    int retained=native->plan_instances_valid;
    nf_guard(1);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_OK);
    if (wrong_blend) native->plan_valid=0;
    if (wrong_blend)
        for (size_t i=0;i<native->writer.run_count;++i)
            native->writer.runs[i].key.blend=wrong_blend==2 ?
                RMGUI_NATIVE_BLEND_ADD : RMGUI_NATIVE_BLEND_PREMULTIPLIED;
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    if (!standalone && nf.opaque) {
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const uint8_t *p=nf.initial+row*(size_t)y+4*(size_t)x;
            sg_apply_scissor_rect(x,y,1,1,true);
            glClearColor(p[0]/255.0f,p[1]/255.0f,p[2]/255.0f,p[3]/255.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    }
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    nf_guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,nf_readback);
    sg_end_pass();
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(traced_passes-passes_before==1);
    CHECK(nf_pipeline_creates==pipelines);
    CHECK(nf_buffer_writes-writes==(stats.instance_upload_bytes ? 1u : 0u));
    CHECK(stats.draws-before.draws==traced_draws-draws);
    size_t expected_bytes=0;
    for (size_t i=0;i<native->writer.run_count;++i) {
        const rmgui__native_run_t *run=&native->writer.runs[i];
        CHECK(run->instance_offset==(int)expected_bytes);
        expected_bytes+=run->count*(rmgui__native_compact(run->key.program) ? 48 : 96);
    }
    CHECK(stats.instance_upload_bytes==(native->plan_reused && retained ? 0 : expected_bytes));
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    CHECK(stats.scissor_changes==(stats.instances ? 1u : 0u));
    for (int y=0;y<height;++y)
        memcpy(pixels+row*(size_t)y,nf_readback+row*(size_t)(height-1-y),row);
    ++nf_frames; nf_total_instances+=stats.instances; nf_total_draws+=stats.draws-before.draws;
    sg_commit();
    sg_destroy_view(attachment); sg_destroy_image(image);
}

static int nf_compare(const uint8_t *pixels, const uint8_t *coverage, native_report *report)
{
    native_image candidate={pixels,nf.reference.width,nf.reference.height,nf.reference.stride};
    native_roi meta=nf.meta;
    meta.candidate_coverage=coverage;
    meta.require_fractional=nf.meta.require_fractional;
    return native_compare(nf.op,nf.reference,candidate,&meta,report);
}

static void nf_matrix(rmgui_native_t *native)
{
    const native_class ops[]={NATIVE_REPLACE,NATIVE_RECT,NATIVE_PIXEL,NATIVE_HLINE,
        NATIVE_VLINE,NATIVE_OUTLINE,NATIVE_ROUNDED,NATIVE_INVERT};
    for (size_t o=0;o<sizeof ops/sizeof ops[0];++o)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<3;++variant) {
                CHECK(native_fixture_build(&nf,ops[o],scale,opaque,variant));
                nf_record_fixture(-1,0); nf_render(native,nf_pixels,0,0);
                if (nf.op!=NATIVE_INVERT) {
                    nf_record_fixture(-1,1); nf_render(native,nf_standalone,1,0);
                    for (int i=0;i<nf.reference.width*nf.reference.height;++i)
                        nf_coverage[i]=nf_standalone[4*i+3];
                    if (nf.op!=NATIVE_ROUNDED) {
                        CHECK(render_cpu(&nf,-1,1,0,nf_strict));
                        CHECK(!memcmp(nf_standalone,nf_strict,
                            nf.reference.stride*(size_t)nf.reference.height));
                    }
                } else memcpy(nf_coverage,nf.coverage,
                    (size_t)nf.reference.width*(size_t)nf.reference.height);
                native_report report;
                int good=nf_compare(nf_pixels,nf_coverage,&report);
                if (!good) {
                    native_report_print(stderr,nf.op,&report); fputc('\n',stderr);
                    ++nf_metric_failures;
                }
                printf("%s native-frame class=%s scale=%d opaque=%d variant=%d instances=%zu runs=%zu passes=1\n",
                    good ? "PASS" : "FAIL",native_tolerances[nf.op].name,scale,opaque,variant,
                    rmgui_native_stats(native).instances,rmgui_native_stats(native).runs);
            }
}


static void nf_rounded_fault_record(int fault, int standalone)
{
    int s=nf.scale;
    rmgui_target_t target=record_begin(&nf_record,nf.reference.width,nf.reference.height);
    rmgui_rect_t rect={22*s,18*s,19*s,17*s};
    rmgui_color_t tint={239,61,173,(uint8_t)(standalone ? 255 : 181)};
    int radius=7*s;
    if (fault==0) radius=0;
    if (fault==1) radius=3*s;
    if (fault==2 && !standalone) tint.a=90;
    if (fault==3 && !standalone) { tint.r=173; tint.b=239; }
    if (fault==4) rect.x+=2*s;
    rmgui_draw_fill_rounded_to(&target,rect,radius,tint);
    for (size_t i=0;i<nf_record.stream.command_count;++i)
        nf_record.commands[i].clip=fixture_clip(&nf,-1);
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
}
static void nf_controls(rmgui_native_t *native)
{
    for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
        for (int variant=0;variant<3;++variant) {
            native_report report;
            CHECK(native_fixture_build(&nf,NATIVE_RECT,scale,opaque,variant));
            nf_record_fixture(NATIVE_SWAP_ORDER,0); nf_render(native,nf_pixels,0,0);
            CHECK(!nf_compare(nf_pixels,NULL,&report));
            printf("PASS native control swap-order rejected=%s value=%.9g limit=%.9g\n",
                report.failed_metric,report.failed_value,report.failed_threshold);
            nf_record_fixture(-1,0); nf_render(native,nf_pixels,0,1);
            CHECK(!nf_compare(nf_pixels,NULL,&report));
            printf("PASS native control wrong-blend rejected=%s value=%.9g limit=%.9g\n",
                report.failed_metric,report.failed_value,report.failed_threshold);
            CHECK(native_fixture_build(&nf,NATIVE_REPLACE,scale,opaque,variant));
            if (variant!=0) {
                nf_record_fixture(NATIVE_SHIFT_CLIP,0); nf_render(native,nf_pixels,0,0);
                CHECK(!nf_compare(nf_pixels,NULL,&report));
                printf("PASS native control shift-clip rejected=%s value=%.9g limit=%.9g\n",
                    report.failed_metric,report.failed_value,report.failed_threshold);
            }
            CHECK(native_fixture_build(&nf,NATIVE_ROUNDED,scale,opaque,variant));
            nf_record_fixture(-1,0); nf_render(native,nf_pixels,0,0);
            nf_record_fixture(-1,1); nf_render(native,nf_standalone,1,0);
            /* Threshold actual native coverage, then record the hard spans and
             * render those with the native solid pipeline. The wrong RGBA and
             * standalone coverage both originate at the renderer, not reports. */
            for (int i=0;i<nf.reference.width*nf.reference.height;++i)
                nf_coverage[i]=nf_standalone[4*i+3]>=128 ? 255 : 0;
            for (int standalone=0;standalone<=1;++standalone) {
                rmgui_target_t hard=record_begin(&nf_record,nf.reference.width,nf.reference.height);
                for (int y=0;y<nf.reference.height;++y) {
                    for (int x=0;x<nf.reference.width;) {
                        if (!nf_coverage[y*nf.reference.width+x]) { ++x; continue; }
                        int first=x++;
                        while (x<nf.reference.width && nf_coverage[y*nf.reference.width+x]) ++x;
                        rmgui_draw_hline_to(&hard,first,y,x-first,
                            (rmgui_color_t){239,61,173,(uint8_t)(standalone ? 255 : 181)});
                    }
                }
                CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
                nf_render(native,standalone ? nf_standalone : nf_pixels,standalone,0);
            }
            for (int i=0;i<nf.reference.width*nf.reference.height;++i)
                nf_coverage[i]=nf_standalone[4*i+3];
            CHECK(!nf_compare(nf_pixels,nf_coverage,&report));
            CHECK(report.edge_pixels>0 && report.fractional_pixels==0);
            printf("PASS native control remove-aa rejected=%s value=%.9g limit=%.9g\n",
                report.failed_metric,report.failed_value,report.failed_threshold);
            static const char *names[]={"radius-zero","wrong-radius","wrong-alpha",
                "wrong-colour","shift-rounded"};
            for (int fault=0;fault<5;++fault) {
                nf_rounded_fault_record(fault,0); nf_render(native,nf_pixels,0,0);
                nf_rounded_fault_record(fault,1); nf_render(native,nf_standalone,1,0);
                for (int i=0;i<nf.reference.width*nf.reference.height;++i)
                    nf_coverage[i]=nf_standalone[4*i+3];
                CHECK(!nf_compare(nf_pixels,nf_coverage,&report));
                printf("PASS native control %s rejected=%s value=%.9g limit=%.9g\n",
                    names[fault],report.failed_metric,report.failed_value,report.failed_threshold);
            }
        }
}

static void nf_widget_scene(rmgui_native_t *native)
{
    CHECK(native_fixture_build(&nf,NATIVE_RECT,2,1,0));
    rmgui_target_t t=record_begin(&nf_record,nf.reference.width,nf.reference.height);
    for (int i=0;i<40;++i) {
        int x=(i%8)*15,y=(i/8)*20;
        rmgui_draw_fill_rounded_to(&t,(rmgui_rect_t){x,y,14,18},4,
            (rmgui_color_t){39,89,149,211});
        rmgui_draw_rect_to(&t,(rmgui_rect_t){x+2,y+4,10,9},(rmgui_color_t){217,231,249,173});
    }
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
    nf_render(native,nf_pixels,0,0);
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(stats.runs==1 && stats.pipeline_changes==1);
    CHECK(stats.runs<=8);
    printf("PASS native widget-equivalent instances=%zu draws=%zu passes=1 bytes=%zu\n",
        stats.instances,stats.runs,stats.instance_upload_bytes);
}

static void nf_opaque_replace_batch(rmgui_native_t *native)
{
    const unsigned alphas[]={255,127,0};
    for (size_t variant=0;variant<sizeof alphas/sizeof *alphas;++variant) {
        CHECK(native_fixture_build(&nf,NATIVE_RECT,1,0,0));
        memset(nf.rgba,0,nf.reference.stride*(size_t)nf.reference.height);
        rmgui_fb_t fb={nf.reference.width,nf.reference.height,nf.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        rmgui_target_t target=record_begin(&nf_record,fb.width,fb.height);
        rmgui_target_t *targets[]={&cpu,&target};
        for (size_t i=0;i<2;++i) {
            rmgui_draw_fill_rect_to(targets[i],(rmgui_rect_t){0,0,fb.width,fb.height},
                (rmgui_color_t){29,71,113,255});
            rmgui_fb_fill_rect_to(targets[i],(rmgui_rect_t){5,6,17,15},
                (rmgui_color_t){231,17,193,(uint8_t)alphas[variant]});
            rmgui_draw_fill_rect_to(targets[i],(rmgui_rect_t){9,10,8,8},
                (rmgui_color_t){31,223,41,173});
        }
        CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
        nf_render(native,nf_pixels,0,0);
        CHECK(rmgui_native_stats(native).runs==(alphas[variant]==255 ? 1u : 3u));
        for (size_t i=0;i<nf.reference.stride*(size_t)fb.height;++i)
            CHECK(abs((int)nf_pixels[i]-nf.rgba[i])<=1);
        size_t unchanged=4*((size_t)6*fb.width+5);
        CHECK(!memcmp(nf_pixels+unchanged,nf.rgba+unchanged,4));
    }
    puts("PASS native opaque REPLACE/OVER coalescing preserves partial-alpha and hidden-RGB copy");
}

static void nf_quad_diagonal(rmgui_native_t *native)
{
    CHECK(native_fixture_build(&nf,NATIVE_RECT,1,0,0));
    int width=nf.reference.width,height=nf.reference.height;
    rmgui_rect_t clip={2,1,26,12};
    const rmgui_rect_t boxes[]={{-3,-2,17,17},{14,-2,17,17}};
    const rmgui_color_t colors[]={{231,17,193,153},{31,223,41,102}};
    rmgui_target_t target=record_begin(&nf_record,width,height);
    rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){0,0,width,height},
        (rmgui_color_t){0,0,0,85});
    for (size_t i=0;i<2;++i) {
        rmgui_draw_fill_rect_to(&target,boxes[i],colors[i]);
        nf_record.commands[nf_record.stream.command_count-1].clip=clip;
    }
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
    nf_render(native,nf_pixels,0,0);
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        unsigned expected[4]={0,0,0,85};
        int interior=0;
        for (size_t i=0;i<2;++i) if (contains(clip,x,y) && contains(boxes[i],x,y)) {
            const unsigned source[4]={colors[i].r,colors[i].g,colors[i].b,colors[i].a};
            for (unsigned c=0;c<4;++c)
                expected[c]=(source[c]*(c==3 ? 255 : source[3])+
                    expected[c]*(255-source[3])+127)/255;
            interior=1;
        }
        size_t p=4*((size_t)y*(size_t)width+(size_t)x);
        for (unsigned c=0;c<4;++c)
            CHECK(abs((int)nf_pixels[p+c]-(int)expected[c])<=(interior && c!=3 ? 1 : 0));
    }
    puts("PASS native adjacent clipped odd translucent quads preserve diagonal OVER RGBA and exterior");
}

static void nf_render_tiles(rmgui_native_t *native)
{
    int width=nf.reference.width,height=nf.reference.height;
    sg_image image=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,.transparent_initial=1};
    nf_guard(1);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0].load_action=SG_LOADACTION_CLEAR});
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    nf_guard(0);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,nf_readback);
    sg_end_pass();
    size_t row=(size_t)width*4;
    for (int y=0;y<height;++y)
        memcpy(nf_pixels+row*(size_t)y,nf_readback+row*(size_t)(height-1-y),row);
    CHECK(rmgui_native_stats(native).allocations==0 && rmgui_native_stats(native).readbacks==0);
    sg_commit(); sg_destroy_view(attachment); sg_destroy_image(image);
}

static void nf_tile_pair(const rmgui_native_desc_t *desc)
{
    rmgui_native_desc_t storage=*desc;
    storage.storage.image_resources=2;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&storage)==RMGUI_NATIVE_OK);
    uint8_t pixels[2][16]={
        {17,31,47,97, 23,59,83,127, 71,113,151,193, 0,0,0,0},
        {13,23,31,67, 31,47,61,101, 53,71,89,137, 97,127,173,255}};
    rmgui_fb_t images[]={{2,2,pixels[0]},{2,2,pixels[1]}};
    for (int add=0;add<2;++add) for (int split=0;split<2;++split) {
        CHECK(native_fixture_build(&nf,NATIVE_BACKDROP_TILE,1,0,0));
        memset(nf.rgba,0,nf.reference.stride*(size_t)nf.reference.height);
        rmgui_fb_t fb={nf.reference.width,nf.reference.height,nf.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        rmgui_target_t target=record_begin(&nf_record,fb.width,fb.height);
        rmgui_target_t *targets[]={&cpu,&target};
        for (size_t t=0;t<2;++t) for (int layer=0;layer<2;++layer)
            rmgui_backdrop_tile_to(targets[t],(rmgui_rect_t){split*layer,0,
                fb.width-split*layer,fb.height},&images[layer],-3+layer*5,5-layer*7,
                add ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER);
        CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
        nf.meta=(native_roi){.roi={0,0,fb.width,fb.height},.hardware_translucent=1};
        nf_render_tiles(native);
        CHECK(rmgui_native_stats(native).instances==(!split && add ? 1u : 2u));
        native_report report;
        CHECK(nf_compare(nf_pixels,NULL,&report));
    }
    CHECK(native_fixture_build(&nf,NATIVE_BACKDROP_TILE,1,0,0));
    memset(nf.rgba,0,nf.reference.stride*(size_t)nf.reference.height);
    rmgui_fb_t chain_fb={nf.reference.width,nf.reference.height,nf.rgba};
    rmgui_target_t chain_cpu=rmgui_target_cpu(&chain_fb);
    rmgui_target_t chain_target=record_begin(&nf_record,chain_fb.width,chain_fb.height);
    rmgui_target_t *chains[]={&chain_cpu,&chain_target};
    for (unsigned t=0;t<2;++t) for (unsigned box=0;box<2;++box) {
        rmgui_rect_t rect={(int)box*32,0,32,chain_fb.height};
        for (unsigned layer=0;layer<2;++layer) {
            rmgui_backdrop_palette_t palette;
            for (unsigned i=0;i<256;++i)
                palette.colors[i]=layer ? (rmgui_color_t){173,31,59,97} :
                    (rmgui_color_t){31,71,113,255};
            rmgui_backdrop_radial_to(chains[t],rect,17,23,53,&palette,RMGUI_DRAW_MODE_OVER);
        }
        for (unsigned layer=0;layer<2;++layer)
            rmgui_backdrop_tile_to(chains[t],rect,&images[(box+layer)%2],
                (int)box*3-(int)layer*5,7-(int)layer*3,RMGUI_DRAW_MODE_OVER);
    }
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
    nf_render_tiles(native);
    CHECK(rmgui_native_stats(native).instances==2 && rmgui_native_stats(native).runs==2);
    nf.meta=(native_roi){.roi={0,0,chain_fb.width,chain_fb.height},.hardware_translucent=1};
    native_report chain_report;
    CHECK(nf_compare(nf_pixels,NULL,&chain_report));
    CHECK(native_fixture_build(&nf,NATIVE_BACKDROP_TILE,1,0,0));
    rmgui_fb_t fb={nf.reference.width,nf.reference.height,nf.rgba};
    rmgui_target_t cpu=rmgui_target_cpu(&fb);
    rmgui_target_t target=record_begin(&nf_record,fb.width,fb.height);
    for (unsigned i=0;i<4;++i) memcpy(pixels[0]+i*4,(uint8_t[]){1,0,0,1},4);
    rmgui_target_t *targets[]={&cpu,&target};
    for (unsigned t=0;t<2;++t) {
        rmgui_draw_fill_rect_to(targets[t],(rmgui_rect_t){0,0,fb.width,fb.height},
            (rmgui_color_t){128,0,0,255});
        for (unsigned layer=0;layer<12;++layer)
            rmgui_backdrop_tile_to(targets[t],(rmgui_rect_t){0,0,fb.width,fb.height},
                &images[0],0,0,RMGUI_DRAW_MODE_OVER);
    }
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
    nf_render_tiles(native);
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    fprintf(stderr,"native ordered OVER reference_rgba=%u,%u,%u,%u native_rgba=%u,%u,%u,%u instances=%zu runs=%zu\n",
        nf.rgba[0],nf.rgba[1],nf.rgba[2],nf.rgba[3],
        nf_pixels[0],nf_pixels[1],nf_pixels[2],nf_pixels[3],stats.instances,stats.runs);
    nf.meta=(native_roi){.roi={0,0,fb.width,fb.height},.hardware_translucent=1};
    native_report report;
    int good=nf_compare(nf_pixels,NULL,&report);
    if (!good) {
        native_report_print(stderr,nf.op,&report); fputc('\n',stderr);
    }
    CHECK(good);
    rmgui_fb_t collapsed={fb.width,fb.height,nf_standalone};
    memset(nf_standalone,0,nf.reference.stride*(size_t)fb.height);
    rmgui_target_t collapsed_cpu=rmgui_target_cpu(&collapsed);
    for (unsigned layer=0;layer<12;++layer)
        rmgui_backdrop_tile_to(&collapsed_cpu,(rmgui_rect_t){0,0,fb.width,fb.height},
            &images[0],0,0,RMGUI_DRAW_MODE_OVER);
    target=record_begin(&nf_record,fb.width,fb.height);
    rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){0,0,fb.width,fb.height},
        (rmgui_color_t){128,0,0,255});
    rmgui_backdrop_tile_to(&target,(rmgui_rect_t){0,0,fb.width,fb.height},
        &collapsed,0,0,RMGUI_DRAW_MODE_OVER);
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
    nf_render_tiles(native);
    stats=rmgui_native_stats(native);
    fprintf(stderr,"native collapsed OVER reference_rgba=%u,%u,%u,%u native_rgba=%u,%u,%u,%u instances=%zu runs=%zu\n",
        nf.rgba[0],nf.rgba[1],nf.rgba[2],nf.rgba[3],
        nf_pixels[0],nf_pixels[1],nf_pixels[2],nf_pixels[3],stats.instances,stats.runs);
    CHECK(!nf_compare(nf_pixels,NULL,&report));
    printf("PASS native control collapsed-over-quantization rejected=%s value=%.9g limit=%.9g\n",
        report.failed_metric,report.failed_value,report.failed_threshold);
    rmgui_native_release(native);
    puts("PASS native ADD pair/opaque-anchor chains; translucent OVER rounding and distinct bindings preserved");
}

static void nf_sprite_bridge(const rmgui_native_desc_t *desc)
{
    rmgui_native_desc_t storage=*desc;
    storage.storage.image_resources=1;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&storage)==RMGUI_NATIVE_OK);
    uint8_t pixels[]={17,31,47,255, 23,59,83,127, 71,113,151,193, 0,0,0,0};
    rmgui_fb_t image={2,2,pixels};
    CHECK(native_fixture_build(&nf,NATIVE_TILE,1,0,0));
    memset(nf.rgba,0,nf.reference.stride*(size_t)nf.reference.height);
    rmgui_fb_t fb={nf.reference.width,nf.reference.height,nf.rgba};
    rmgui_target_t cpu=rmgui_target_cpu(&fb);
    rmgui_target_t target=record_begin(&nf_record,fb.width,fb.height);
    rmgui_target_t *targets[]={&cpu,&target};
    for (unsigned t=0;t<2;++t) for (int i=0;i<8;++i) {
        rmgui_rect_t rect={i*7,4,6,40};
        rmgui_draw_fill_rounded_to(targets[t],rect,0,(rmgui_color_t){29,71,113,181});
        CHECK(rmgui_draw_tile_to(targets[t],(rmgui_rect_t){0,0,fb.width,fb.height},rect,
            &image,(rmgui_rect_t){0,0,2,2},i-3,5-i,100,(rmgui_color_t){255,255,255,255})==0);
        rmgui_draw_rect_to(targets[t],rect,(rmgui_color_t){193,71,29,173});
    }
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
    nf_render_tiles(native);
    CHECK(rmgui_native_stats(native).runs==1);
    CHECK(rmgui_native_stats(native).instance_upload_bytes==native->writer.instance_count*48);
    nf.meta=(native_roi){.roi={0,0,fb.width,fb.height},.hardware_translucent=1};
    native_report report;
    CHECK(nf_compare(nf_pixels,NULL,&report));
    rmgui__native_instance_t instances[2]={0};
    rmgui__native_quad_t large={.rect={0,0,512,512},.clip={0,0,512,512}};
    memcpy(instances,&large,sizeof large);
    rmgui__native_run_t runs[2];
    rmgui__native_writer_t writer={.instances=instances,.instance_count=2,.runs=runs,.run_capacity=2};
    rmgui__native_context_t context={.native=native,.writer=&writer};
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_CHEAP,.blend=RMGUI_NATIVE_BLEND_OVER};
    CHECK(rmgui__native_batch_append(&context,&key,0,1,1)==RMGUI_NATIVE_OK);
    key.program=RMGUI_NATIVE_PROGRAM_PAINT;
    CHECK(rmgui__native_batch_append(&context,&key,1,1,2)==RMGUI_NATIVE_OK);
    CHECK(writer.run_count==2 && runs[1].instance_offset==48);
    const rmgui__native_program_t carriers[]={RMGUI_NATIVE_PROGRAM_FIELD,RMGUI_NATIVE_PROGRAM_GEOMETRY};
    for (size_t carrier=0;carrier<sizeof carriers/sizeof carriers[0];++carrier) {
        rmgui__native_instance_t cheap[3]={0};
        rmgui__native_quad_t glyph={.rect={0,0,2,3},.clip={0,0,64,64},.flags=3};
        rmgui__native_quad_t rounded={.rect={8,0,2,3},.clip={0,0,64,64},.flags=2};
        rmgui__native_instance_t rich={.rect={4,0,2,3},.clip={0,0,64,64}};
        memcpy(cheap,&glyph,sizeof glyph);
        memcpy((unsigned char *)cheap+sizeof glyph,&rich,sizeof rich);
        writer=(rmgui__native_writer_t){.instances=cheap,.instance_count=3,.runs=runs,.run_capacity=2};
        context.writer=&writer;
        key.program=RMGUI_NATIVE_PROGRAM_CHEAP;
        CHECK(rmgui__native_batch_append(&context,&key,0,1,1)==RMGUI_NATIVE_OK);
        key.program=carriers[carrier];
        CHECK(rmgui__native_batch_append(&context,&key,1,1,2)==RMGUI_NATIVE_OK);
        memcpy(&cheap[2],&rounded,sizeof rounded);
        key.program=RMGUI_NATIVE_PROGRAM_CHEAP;
        CHECK(rmgui__native_batch_append(&context,&key,2,1,1)==RMGUI_NATIVE_OK);
        CHECK(writer.run_count==1 && runs[0].count==3 && runs[0].key.program==carriers[carrier]);
        CHECK(cheap[0].flags==11 && cheap[2].flags==10);
        CHECK(cheap[1].rect[0]==4 && writer.compact_count==0);
        CHECK(cheap[0].p1[2]==2 && cheap[0].p1[3]==3);
    }
    rmgui_native_release(native);
    puts("PASS native image/field/geometry cheap painter-order bridge; large cheap regions retain the cheap program");
}

static void nf_transactions(rmgui_native_t *native)
{
    CHECK(native_fixture_build(&nf,NATIVE_RECT,1,0,0));
    nf_record_fixture(-1,0);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    rmgui_native_stats_t before=rmgui_native_stats(native);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_OK);
    size_t draws=traced_draws;
    rmgui_native_cancel(native);
    CHECK(nf_record.stream.phase==2);
    rmgui_native_stats_t after=rmgui_native_stats(native);
    CHECK(!memcmp(&before,&after,sizeof before) && traced_draws==draws);
    nf_record_fixture(-1,0);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_STATE);
    sg_commit();
    nf_record_fixture(-1,0);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_OK);
    sg_commit();
    sg_image output_image=sg_make_image(&(sg_image_desc){.width=W,.height=H,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    output_attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=output_image});
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_STATE && traced_draws==draws);
    sg_end_pass(); rmgui_native_cancel(native); sg_commit();
    sg_destroy_view(output_attachment); sg_destroy_image(output_image);
    puts("PASS native frame cancel/commit transaction");
}

static void nf_blend_variants(rmgui_native_t *native)
{
    for (int mode=1;mode<=2;++mode) for (int scale=1;scale<=2;++scale)
        for (int opaque=0;opaque<=1;++opaque) {
            CHECK(native_fixture_build(&nf,NATIVE_RECT,scale,opaque,0));
            rmgui_target_t t=record_begin(&nf_record,nf.reference.width,nf.reference.height);
            rmgui_draw_fill_rect_to(&t,(rmgui_rect_t){5,6,16,14},(rmgui_color_t){77,33,19,127});
            CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
            memcpy(nf.rgba,nf.initial,nf.reference.stride*(size_t)nf.reference.height);
            const unsigned source_color[4]={77,33,19,127};
            for (int y=6;y<20;++y) for (int x=5;x<21;++x) {
                size_t p=4*((size_t)y*(size_t)nf.reference.width+(size_t)x);
                for (unsigned c=0;c<4;++c) {
                    unsigned source_factor=c==3 || mode==1 ? 255 : source_color[3];
                    unsigned destination_factor=mode==2 ? 255 : 255-source_color[3];
                    unsigned value=(source_color[c]*source_factor+
                        nf.initial[p+c]*destination_factor+127)/255;
                    nf.rgba[p+c]=(uint8_t)(value>255 ? 255 : value);
                }
            }
            nf.meta=(native_roi){.roi={5,6,16,14},.hardware_translucent=1};
            nf_render(native,nf_pixels,0,mode);
            native_report report;
            CHECK(nf_compare(nf_pixels,NULL,&report));
            printf("PASS native fixed blend=%s scale=%d opaque=%d\n",
                mode==1 ? "premultiplied-over" : "add",scale,opaque);
        }
}

static void nf_boundary_pattern(rmgui_target_t *t, int replace)
{
    if (replace) {
        rmgui_fb_fill_rect_to(t,(rmgui_rect_t){3,4,17,15},(rmgui_color_t){231,17,193,0});
        rmgui_fb_fill_rect_to(t,(rmgui_rect_t){11,9,9,7},(rmgui_color_t){31,223,41,255});
        return;
    }
    const rmgui_rect_t boxes[]={{-3,2,8,1},{12,3,1,13},{19,4,2,2},
        {26,4,9,2},{39,4,2,14},{8,24,0,7},{8,35,7,0},{21,23,13,19}};
    for (size_t i=0;i<sizeof boxes/sizeof boxes[0];++i)
        rmgui_draw_rect_to(t,boxes[i],(rmgui_color_t){173,71,229,181});
}

static void nf_boundaries(rmgui_native_t *native)
{
    for (int replace=0;replace<=1;++replace) for (int opaque=0;opaque<=1;++opaque) {
        CHECK(native_fixture_build(&nf,replace ? NATIVE_REPLACE : NATIVE_OUTLINE,1,opaque,0));
        memcpy(nf.rgba,nf.initial,nf.reference.stride*(size_t)nf.reference.height);
        rmgui_fb_t fb={nf.reference.width,nf.reference.height,nf.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        rmgui_target_t record_target=record_begin(&nf_record,nf.reference.width,nf.reference.height);
        nf_boundary_pattern(&cpu,replace); nf_boundary_pattern(&record_target,replace);
        CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
        nf.meta=(native_roi){.roi={0,0,nf.reference.width,nf.reference.height},
            .hardware_translucent=!replace};
        nf_render(native,nf_pixels,0,0);
        native_report report;
        CHECK(nf_compare(nf_pixels,NULL,&report));
        printf("PASS native boundary %s opaque=%d\n",
            replace ? "replace-hidden-rgb" : "outline-thin-empty-clipped-corners",opaque);
    }
}

static void nf_batch_contract(rmgui_native_t *native)
{
    rmgui__native_run_t runs[16];
    rmgui__native_instance_t instances[10]={0};
    rmgui__native_quad_t large={.rect={0,0,512,512},.clip={0,0,512,512}};
    memcpy(instances,&large,sizeof large);
    rmgui__native_writer_t writer={.runs=runs,.run_capacity=16,.instances=instances};
    rmgui__native_context_t context={.native=native,.writer=&writer};
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_CHEAP,
        .blend=RMGUI_NATIVE_BLEND_OVER,.target=RMGUI_GPU_SLOT_INVALID,
        .source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
        .sampler=RMGUI_NATIVE_NEAREST,.mask_sampler=RMGUI_NATIVE_NEAREST,
        .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
    CHECK(rmgui__native_batch_append(&context,&key,0,1,1)==RMGUI_NATIVE_OK);
    CHECK(rmgui__native_batch_append(&context,&key,1,1,2)==RMGUI_NATIVE_OK);
    CHECK(writer.run_count==1 && runs[0].count==2 && runs[0].class_mask==3);
    for (unsigned i=0;i<8;++i) {
        rmgui__native_run_key_t next=key;
        switch (i) {
        case 0: next.program=RMGUI_NATIVE_PROGRAM_PAINT; break;
        case 1: next.blend=RMGUI_NATIVE_BLEND_ADD; break;
        case 2: next.target=3; break;
        case 3: next.source=4; break;
        case 4: next.mask=5; break;
        case 5: next.sampler=RMGUI_NATIVE_LINEAR; break;
        case 6: next.mask_sampler=RMGUI_NATIVE_LINEAR; break;
        case 7: next.alpha=RMGUI_NATIVE_PREMULTIPLIED_RGBA; break;
        }
        CHECK(rmgui__native_batch_append(&context,&next,2+i,1,1)==RMGUI_NATIVE_OK);
    }
    CHECK(writer.run_count==9);
    puts("PASS native run key program/blend/attachment/source/mask/samplers/alpha");
}

static void nf_carrier_pair_paint(rmgui_target_t *target,int kind,int neighbor,
    int reverse,int scale,int opaque,int changed)
{
    rmgui_rect_t all={0,0,target->width,target->height};
    if (opaque) rmgui_draw_fill_rect_to(target,all,(rmgui_color_t){23,37,61,255});
    for (int step=0;step<2;++step) {
        if (step==reverse) {
            if (kind==0) {
                rmgui_draw_vgrad_stop_t stops[]={{0,{239,17,71,0}},
                    {17*scale,{31,211,53,7}},{35*scale,{19,43,227,131}}};
                if (changed) stops[1].color=(rmgui_color_t){211,113,29,255};
                rmgui_draw_vgrad_to(target,(rmgui_rect_t){(6+changed)*scale,
                    7*scale,39*scale,35*scale},stops,3);
            } else {
                rmgui_draw_frame_shadow_to(target,(rmgui_rect_t){12*scale,10*scale,31*scale,28*scale},
                    (rmgui_rect_t){(3+changed)*scale,5*scale,49*scale,43*scale},6*scale,12*scale,
                    (rmgui_color_t){0,0,0,(uint8_t)(changed ? 197 : 110)});
            }
        } else if (neighbor==0) {
            rmgui_draw_fill_rect_to(target,(rmgui_rect_t){18*scale,16*scale,31*scale,27*scale},
                (rmgui_color_t){197,29,137,173});
        } else if (neighbor==1) {
            static uint8_t pixels[]={31,197,113,181, 211,71,19,127, 73,43,227,255, 17,113,193,211};
            static rmgui_fb_t image={2,2,pixels};
            rmgui_fb_blit_stretch_to(target,&image,(rmgui_rect_t){18*scale,16*scale,31*scale,27*scale});
        } else if (neighbor==2) {
            rmgui_gradient_stop_t stops[]={{0,{197,29,137,173}},{65535,{41,193,71,137}}};
            CHECK(rmgui_gradient_linear_to(target,all,
                (rmgui_rect_t){18*scale,16*scale,31*scale,27*scale},
                (rmgui_draw_point_t){0,0},(rmgui_draw_point_t){0,56*scale*Q},
                stops,2,RMGUI_DRAW_MODE_OVER)==0);
        } else {
            rmgui_draw_line_to(target,5*scale,30*scale,54*scale,30*scale,
                (rmgui_color_t){197,29,137,173});
        }
    }
}

static void nf_carrier_pairs(rmgui_native_t *native)
{
    for (int kind=0;kind<2;++kind) for (int neighbor=0;neighbor<4;++neighbor)
        for (int reverse=0;reverse<2;++reverse) for (int scale=1;scale<=2;++scale)
            for (int opaque=0;opaque<=1;++opaque) for (int frame=0;frame<4;++frame) {
                CHECK(native_fixture_build(&nf,NATIVE_RECT,scale,0,0));
                memset(nf.rgba,0,nf.reference.stride*(size_t)nf.reference.height);
                rmgui_fb_t fb={nf.reference.width,nf.reference.height,nf.rgba};
                rmgui_target_t cpu=rmgui_target_cpu(&fb);
                rmgui_target_t target=record_begin(&nf_record,fb.width,fb.height);
                nf_carrier_pair_paint(&cpu,kind,neighbor,reverse,scale,opaque,frame==3);
                nf_carrier_pair_paint(&target,kind,neighbor,reverse,scale,opaque,frame==3);
                CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
                nf_render_tiles(native);
                nf.meta=(native_roi){.roi={0,0,fb.width,fb.height},.hardware_translucent=1};
                native_report report;
                int good=nf_compare(nf_pixels,NULL,&report);
                if (!good) {
                    fprintf(stderr,"native carrier pair kind=%d neighbor=%d reverse=%d scale=%d opaque=%d frame=%d\n",
                        kind,neighbor,reverse,scale,opaque,frame);
                    native_report_print(stderr,nf.op,&report); fputc('\n',stderr);
                }
                CHECK(good);
            }
    puts("PASS native carrier painter order across cheap/paint/field/geometry fresh recordings");
}

static void nf_hsv_plane(rmgui_native_t *native)
{
    const rmgui_rect_t planes[]={
        {2,3,2,2}, {-5,4,43,43},
        {-(int)((INT64_C(2147483646)*999)/2000)+16,
         -685046040,INT_MAX,INT_MAX}
    };
    const rmgui_rect_t clips[]={{0,0,W,H},{3,8,22,17},{1,2,32,31}};
    nf.opaque=0;
    nf.variant=0;
    nf.reference=(native_image){nf_standalone,W,H,W*4};
    for (unsigned i=0;i<sizeof planes/sizeof planes[0];++i)
        for (unsigned sector=0;sector<6;++sector) {
            rmgui_rect_t rect=planes[i],clip=clips[i];
            unsigned hue=sector*600+293;
            rmgui_target_t target=record_begin(&nf_record,W,H);
            rmgui_draw_command_t *command=rmgui_target_command(&target,RMGUI_CMD_RECT);
            CHECK(command);
            const rmgui_target_basic_args_t args={.values={(int)hue}};
            command->rect=rect; command->clip=clip; command->flags=RMGUI__RECT_HSV;
            memcpy(command->data,&args,sizeof args);
            CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
            nf_render(native,nf_pixels,0,0);

            memset(nf_standalone,0,W*H*4);
            rmgui_fb_t reference={W,H,nf_standalone};
            rmgui_rect_t visible=rmgui_rect_intersect(rect,clip);
            int64_t d=rect.w-1;
            for (int y=visible.y;y<visible.y+visible.h;++y)
                for (int x=visible.x;x<visible.x+visible.w;++x) {
                    uint16_t s=(uint16_t)((((int64_t)x-rect.x)*1000+d/2)/d);
                    uint16_t v=(uint16_t)(1000-(((int64_t)y-rect.y)*1000+d/2)/d);
                    rmgui_color_t expected;
                    CHECK(rmgui_colorpicker_hsv_to_rgb(
                        (rmgui_colorpicker_hsva_t){(uint16_t)hue,s,v,255},&expected)==0);
                    rmgui_draw_pixel(&reference,x,y,expected);
                }
            CHECK(memcmp(nf_pixels,nf_standalone,W*H*4)==0);
        }
    puts("PASS native HSV plane exact pixels across hue sectors, clip and large sampling offsets");
}

static void nf_late_refusal(rmgui_native_t *native)
{
    rmgui_target_t t=record_begin(&nf_record,W,H);
    rmgui_draw_fill_rect_to(&t,(rmgui_rect_t){1,1,20,20},color);
    rmgui_draw_fill_rounded_to(&t,(rmgui_rect_t){3,4,21,19},9,color);
    rmgui_draw_fill_rect_to(&t,(rmgui_rect_t){-16777217,0,16777230,8},color);
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    size_t draws=traced_draws,passes_before=traced_passes,writes=nf_buffer_writes;
    nf_guard(1);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
    nf_guard(0);
    rmgui_native_status_t status=rmgui_native_status(native);
    CHECK(status.opcode==RMGUI_CMD_RECT && status.command_index==2);
    CHECK(traced_draws==draws && traced_passes==passes_before && nf_buffer_writes==writes);
    CHECK(nf_record.stream.phase==2);
    puts("PASS native mixed-stream refusal before every upload/draw");
}

static uint8_t nf_blur_source[BYTES], nf_blur_capture[BYTES];
static rmgui_fb_t nf_blur_image;
static rmgui_native_t *nf_blur_preparing;
static int nf_blur_reference,nf_blur_control,nf_blur_gaussian;
static size_t nf_blur_pass_index,nf_blur_area,nf_blur_full,nf_blur_scissor_area;

static void nf_blur_record(int width,int height,int backdrop,float sigma,int variant,
    rmgui_fb_t *capture)
{
    nf_blur_image=(rmgui_fb_t){width,height,nf_blur_source};
    rmgui_target_t target=record_begin(&nf_record,width,height);
    rmgui_rect_t all={0,0,width,height},dst={3,5,width-7,height-9};
    rmgui_rect_t src=variant ? (rmgui_rect_t){width-64,height-56,64,56} :
        (rmgui_rect_t){0,0,31,27};
    rmgui_fb_blit_to(&target,&nf_blur_image,0,0);
    rmgui_blur_desc_t blur={.source_rect=src,.rect=dst,.clip=all,.mask=dst,
        .shape_rect=dst,.sigma=sigma,.tint={251,193,229,191}};
    if (backdrop) CHECK(rmgui_backdrop_blur_to(&target,&blur,NULL,0)==0);
    else {
        rmgui_composite_source_t input={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&nf_blur_image};
        CHECK(rmgui_image_blur_to(&target,&input,&blur,NULL,0)==0);
    }
    rmgui_capture_to(&target,all,capture);
    rmgui_fb_fill_rect_to(&target,all,(rmgui_color_t){239,17,53,193});
    rmgui_fb_blit_to(&target,capture,0,0);
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
}

/* The first prepare-time pass begins after the entire writer is encoded, but
 * before its region is read for the actual scissor. No draw is replayed. */
static void nf_blur_trace_pass(const sg_pass *pass,void *user)
{
    trace_pass(pass,user);
    if (!nf_blur_preparing) return;
    rmgui__native_writer_t *w=&nf_blur_preparing->writer;
    if (!nf_blur_pass_index) {
        size_t last=SIZE_MAX;
        for (size_t i=0;i<w->pass_count;++i) {
            rmgui__native_pass_t *p=&w->passes[i];
            if (p->kind!=RMGUI_NATIVE_PASS_BLUR_H && p->kind!=RMGUI_NATIVE_PASS_BLUR_V) continue;
            CHECK(p->region.x>=0 && p->region.y>=0 && p->region.w>0 && p->region.h>0);
            CHECK(p->region.x+p->region.w<=p->width && p->region.y+p->region.h<=p->height);
            nf_blur_area+=(size_t)p->region.w*(size_t)p->region.h;
            nf_blur_full+=(size_t)p->width*(size_t)p->height;
            if (nf_blur_reference) p->region=(rmgui_rect_t){0,0,p->width,p->height};
            if ((nf_blur_control==1 && p->kind==RMGUI_NATIVE_PASS_BLUR_H) ||
                (nf_blur_control==2 && p->kind==RMGUI_NATIVE_PASS_BLUR_V)) last=i;
        }
        if (nf_blur_control) {
            CHECK(last!=SIZE_MAX);
            rmgui__native_pass_t *p=&w->passes[last];
            p->region=nf_blur_control==1 ? (rmgui_rect_t){p->width/2,0,1,p->height} :
                (rmgui_rect_t){0,p->height/2,p->width,1};
        }
    }
    while (nf_blur_pass_index<w->pass_count &&
        w->passes[nf_blur_pass_index].target==RMGUI_GPU_SLOT_INVALID) ++nf_blur_pass_index;
    CHECK(nf_blur_pass_index<w->pass_count);
    const rmgui__native_pass_t *p=&w->passes[nf_blur_pass_index++];
    rmgui__gpu_store_view_t view;
    CHECK(rmgui__gpu_store_view(nf_blur_preparing->store,p->target,&view));
    CHECK(view.attachment.id==pass->attachments.colors[0].id);
    nf_blur_gaussian=p->kind==RMGUI_NATIVE_PASS_BLUR_H || p->kind==RMGUI_NATIVE_PASS_BLUR_V;
}

static void nf_blur_trace_scissor(int x,int y,int width,int height,bool top,void *user)
{
    (void)x; (void)y; (void)user;
    if (!nf_blur_preparing || !nf_blur_gaussian) return;
    CHECK(top && width>0 && height>0);
    nf_blur_scissor_area+=(size_t)width*(size_t)height;
}

static size_t nf_blur_render(rmgui_native_t *native,rmgui_fb_t *capture,
    uint8_t *pixels,int reference,int control,size_t *full_area)
{
    int width=capture->width,height=capture->height;
    size_t row=(size_t)width*4;
    const rmgui_fb_t *gpu_only[]={capture};
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,.transparent_initial=1,
        .gpu_only_captures=gpu_only,.gpu_only_capture_count=1};
    sg_image output=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=output});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    native->plan_valid=0;
    native->plan_instances_valid=0;
    nf_blur_preparing=native;
    nf_blur_reference=reference; nf_blur_control=control; nf_blur_gaussian=0;
    nf_blur_pass_index=nf_blur_area=nf_blur_full=nf_blur_scissor_area=0;
    nf_guard(1);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_OK);
    CHECK(!native->plan_reused);
    nf_blur_preparing=NULL;
    *full_area=nf_blur_full;
    size_t area=nf_blur_area;
    CHECK(area==native->pending_stats.blur_working_pixels);
    if (control) CHECK(nf_blur_scissor_area<*full_area);
    else CHECK(nf_blur_scissor_area==(reference ? *full_area : area));
    while (nf_blur_pass_index<native->writer.pass_count &&
        native->writer.passes[nf_blur_pass_index].target==RMGUI_GPU_SLOT_INVALID) ++nf_blur_pass_index;
    CHECK(nf_blur_pass_index==native->writer.pass_count);
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    nf_guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,nf_readback);
    sg_end_pass();
    for (int y=0;y<height;++y)
        memcpy(pixels+row*(size_t)y,nf_readback+row*(size_t)(height-1-y),row);
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    CHECK(stats.capture_copies==1 && stats.readbacks==0);
    CHECK(stats.blur_working_pixels==area);
    for (size_t i=0;i<row*(size_t)height;++i) CHECK(nf_blur_capture[i]==0xA7);
    native->plan_valid=0;
    native->plan_instances_valid=0;
    sg_commit();
    sg_destroy_view(attachment); sg_destroy_image(output);
    return area;
}

static void nf_blur_scissors(const rmgui_native_desc_t *desc)
{
    rmgui_native_pool_t images[]={{128,128,4}},surfaces[]={{256,256,24}};
    rmgui_native_desc_t storage=*desc;
    storage.storage.image_pools=images; storage.storage.image_pool_count=1;
    storage.storage.surface_pools=surfaces; storage.storage.surface_pool_count=1;
    storage.storage.resource_width=256; storage.storage.resource_height=256;
    storage.parameters=512; storage.runs=128; storage.passes=64; storage.dependencies=64;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&storage)==RMGUI_NATIVE_OK);
    const float sigmas[]={0,2,4,6,14,20};
    size_t cases=0,reduced=0,controls=0;
    for (int backdrop=0;backdrop<2;++backdrop)
        for (size_t s=0;s<sizeof sigmas/sizeof sigmas[0];++s)
            for (int variant=0;variant<2;++variant) for (int reuse=0;reuse<2;++reuse) {
                int width=variant ? 128 : 63,height=variant ? 112 : 55;
                size_t bytes=(size_t)width*(size_t)height*4;
                uint32_t noise=UINT32_C(0xD61F29A3)+(uint32_t)(reuse+17*variant);
                for (size_t i=0;i<bytes;++i) {
                    noise=noise*UINT32_C(1664525)+UINT32_C(1013904223);
                    nf_blur_source[i]=(uint8_t)(noise>>24);
                }
                for (size_t i=0;i<bytes/4;i+=7) nf_blur_source[4*i+3]=i%2 ? 0 : 255;
                memset(nf_blur_capture,0xA7,bytes);
                rmgui_fb_t capture={width,height,nf_blur_capture};
                size_t full,reference_full;
                nf_blur_record(width,height,backdrop,sigmas[s],variant,&capture);
                size_t area=nf_blur_render(native,&capture,nf_pixels,0,0,&full);
                nf_blur_record(width,height,backdrop,sigmas[s],variant,&capture);
                CHECK(nf_blur_render(native,&capture,nf_standalone,1,0,&reference_full)==area);
                CHECK(full==reference_full);
                if (memcmp(nf_pixels,nf_standalone,bytes)) {
                    fprintf(stderr,"Gaussian scissor mismatch backdrop=%d sigma=%.0f variant=%d reuse=%d\n",
                        backdrop,sigmas[s],variant,reuse);
                    CHECK(!memcmp(nf_pixels,nf_standalone,bytes));
                }
                CHECK(sigmas[s]>0 ? area>0 : area==0);
                CHECK(area<=full);
                reduced+=area<full;
                ++cases;
                printf("PASS native Gaussian scissors backdrop=%d sigma=%.0f size=%dx%d reuse=%d exact-output-bytes=%zu gaussian-area=%zu full-gaussian-area=%zu gpu-capture=1\n",
                    backdrop,sigmas[s],width,height,reuse,bytes,area,full);
                if (!backdrop && sigmas[s]==4 && !variant && !reuse)
                    for (int control=1;control<=2;++control) {
                        nf_blur_record(width,height,backdrop,sigmas[s],variant,&capture);
                        (void)nf_blur_render(native,&capture,nf_standalone,1,control,&reference_full);
                        CHECK(memcmp(nf_pixels,nf_standalone,bytes)!=0);
                        ++controls;
                    }
            }
    CHECK(reduced>0);
    rmgui_native_release(native);
    printf("PASS native Gaussian scissor oracle cases=%zu reduced=%zu undersized-axis-controls=%zu\n",
        cases,reduced,controls);
}

static void nf_damage_encoding(rmgui_native_t *native)
{
    const rmgui_rect_t damage[]={{17,2,1,1},{64,0,1,2},{0,0,64,8}};
    for (size_t i=0;i<3;++i) {
        rmgui_target_t t=record_begin(&nf_record,64,8);
        for (int x=0;x<64;++x)
            rmgui_draw_fill_rect_to(&t,(rmgui_rect_t){x,0,1,8},(rmgui_color_t){211,71,9,255});
        CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui_native_prepare(native,&nf_record.stream,&(rmgui_native_prepare_desc_t){
            .width=64,.height=8,.damage=damage+i,.transparent_initial=1})==RMGUI_NATIVE_OK);
        size_t visible=i==0 ? 1 : i==1 ? 0 : 64;
        CHECK(native->writer.instance_count==visible && native->pending_stats.culled_commands==64-visible);
        CHECK(native->pending_stats.instance_upload_bytes==visible*48);
        rmgui_native_cancel(native);
        sg_commit();
    }
}

#include "native_surfaces.c"

int main(void)
{
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256,.pipeline_pool_size=128});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .begin_pass=nf_blur_trace_pass,.make_pipeline=nf_create_pipeline,
        .write_buffer_transient=nf_write_buffer,.apply_scissor_rect=nf_blur_trace_scissor});
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=64,
        .upload_bytes=1024*1024,.atlas_width=128,.atlas_height=128,.glyphs=16,
        .resource_width=128,.resource_height=128},.vertices=1024,.indices=2048,
        .parameters=128,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    nf_damage_encoding(native);
    nf_matrix(native); nf_controls(native); nf_widget_scene(native); nf_transactions(native);
    nf_batch_contract(native); nf_late_refusal(native);
    nf_blend_variants(native);
    nf_boundaries(native);
    nf_opaque_replace_batch(native);
    nf_quad_diagonal(native);
    nf_hsv_plane(native);
    nf_tile_pair(&desc);
    nf_sprite_bridge(&desc);
    nf_carrier_pairs(native);
    nf_blur_scissors(&desc);
    rmgui_native_release(native);
    nf_surface_reuse(&desc);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-frame software measured frames=%zu instances=%zu draws=%zu passes=%zu pipelines-created=%zu metric-failures=%zu\n",
        nf_metric_failures ? "FAIL" : "PASS",nf_frames,nf_total_instances,nf_total_draws,nf_frames,nf_pipeline_creates,nf_metric_failures);
    sg_shutdown(); context_close();
    return nf_metric_failures ? 1 : 0;
}
