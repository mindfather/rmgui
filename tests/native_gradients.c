#define main rmgui_exact_gradient_fixture_main
#include "gpu_replay.c"
#undef main
#include "native_frame.h"
#include "native_fixtures.c"
#include <limits.h>

static native_fixture field_fixture;
static recording field_record,field_child;
static uint8_t field_pixels[BYTES],field_readback[BYTES];
static size_t field_frames,field_instances,field_draws,field_failures;
static size_t field_pipeline_creates;

static void field_trace_pipeline(const sg_pipeline_desc *desc,sg_pipeline pipeline,void *user)
{
    (void)desc; (void)pipeline; (void)user; ++field_pipeline_creates;
}

static void field_guard(int enabled)
{
#ifdef REPLAY_WRAP_ALLOC
    consume_allocation_guard=enabled;
#else
    (void)enabled;
#endif
}

static void field_record_fixture(int fault)
{
    rmgui_target_t target=record_begin(&field_record,field_fixture.reference.width,
        field_fixture.reference.height);
    CHECK(scene(&field_fixture,fault,0,&target,&field_child,NULL,NULL,NULL,NULL,NULL));
    rmgui_rect_t clip=fixture_clip(&field_fixture,fault);
    for (size_t i=0;i<field_record.stream.command_count;++i)
        field_record.commands[i].clip=rmgui_rect_intersect(field_record.commands[i].clip,clip);
    CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
}

static void field_render(rmgui_native_t *native)
{
    int width=field_fixture.reference.width,height=field_fixture.reference.height;
    size_t row=(size_t)width*4;
    sg_image image=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    rmgui_rect_t damage=fixture_clip(&field_fixture,-1);
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=field_fixture.variant==2 ? &damage : NULL,
        .transparent_initial=!field_fixture.opaque};
    size_t before_draws=traced_draws,before_passes=traced_passes;
    size_t pipelines=field_pipeline_creates;
    rmgui_native_stats_t before=rmgui_native_stats(native);
    field_guard(1);
    CHECK(rmgui_native_prepare(native,&field_record.stream,&frame)==RMGUI_REPLAY_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    if (field_fixture.opaque) {
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const uint8_t *pixel=field_fixture.initial+row*(size_t)y+4*(size_t)x;
            sg_apply_scissor_rect(x,y,1,1,true);
            glClearColor(pixel[0]/255.0f,pixel[1]/255.0f,pixel[2]/255.0f,pixel[3]/255.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    }
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_OK);
    field_guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,field_readback);
    sg_end_pass();
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(traced_passes-before_passes==1 && field_pipeline_creates==pipelines);
    CHECK(stats.draws-before.draws==traced_draws-before_draws);
    CHECK(stats.instance_upload_bytes==stats.instances*96);
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    for (int y=0;y<height;++y)
        memcpy(field_pixels+row*(size_t)y,field_readback+row*(size_t)(height-1-y),row);
    ++field_frames; field_instances+=stats.instances;
    field_draws+=stats.draws-before.draws;
    sg_commit();
    sg_destroy_view(attachment); sg_destroy_image(image);
}

static int field_compare(native_report *report)
{
    native_image candidate={field_pixels,field_fixture.reference.width,
        field_fixture.reference.height,field_fixture.reference.stride};
    return native_compare(field_fixture.op,field_fixture.reference,candidate,&field_fixture.meta,report);
}

static void field_check(const char *label)
{
    native_report report;
    int good=field_compare(&report);
    if (!good) {
        native_report_print(stderr,field_fixture.op,&report); fputc('\n',stderr);
        ++field_failures;
    }
    printf("%s native-gradients %s class=%s scale=%d opaque=%d variant=%d\n",
        good ? "PASS" : "FAIL",label,native_tolerances[field_fixture.op].name,
        field_fixture.scale,field_fixture.opaque,field_fixture.variant);
}

static void field_matrix(rmgui_native_t *native)
{
    const native_class classes[]={NATIVE_VGRAD,NATIVE_GRADIENT_LINEAR,
        NATIVE_GRADIENT_RADIAL,NATIVE_BACKDROP_RADIAL,NATIVE_BACKDROP_NOISE};
    for (size_t op=0;op<sizeof classes/sizeof classes[0];++op)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<3;++variant) {
                CHECK(native_fixture_build(&field_fixture,classes[op],scale,opaque,variant));
                field_record_fixture(-1); field_render(native); field_check("fixture");
            }
    for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
        for (int variant=0;variant<3;++variant) {
            CHECK(native_fixture_build(&field_fixture,NATIVE_GRADIENT_LINEAR,scale,opaque,variant));
            for (int control=0;control<2;++control) {
                field_record_fixture(control ? NATIVE_SHIFT_STOP : NATIVE_REVERSE_GRADIENT);
                field_render(native);
                native_report report;
                CHECK(!field_compare(&report));
                printf("PASS native-gradients control=%s rejected=%s value=%.9g limit=%.9g\n",
                    control ? "shift-hard-stop" : "reverse-direction",report.failed_metric,
                    report.failed_value,report.failed_threshold);
            }
        }
}

static void field_boundary_scene(rmgui_target_t *target,int variant,int scale)
{
    rmgui_rect_t all={0,0,64*scale,56*scale};
    rmgui_rect_t clip={7*scale,5*scale,43*scale,39*scale};
    rmgui_rect_t rect={-13*scale,-9*scale,83*scale,71*scale};
    rmgui_gradient_stop_t stops[16];
    for (unsigned i=0;i<16;++i) stops[i]=(rmgui_gradient_stop_t){(uint16_t)(i*4369),
        {(uint8_t)(i*13+11),(uint8_t)(239-i*11),(uint8_t)(i*7+31),(uint8_t)(47+i*13)}};
    if (variant==0) {
        rmgui_draw_vgrad_stop_t vertical[]={{INT_MIN,{11,31,51,7}},
            {9*scale,{73,111,193,0}},{9*scale,{211,43,71,13}},
            {31*scale,{29,193,67,255}},{INT_MAX,{47,83,139,0}}};
        rmgui_draw_vgrad_to(target,rect,vertical,5);
    } else if (variant==1) {
        CHECK(rmgui_gradient_linear_to(target,clip,rect,
            (rmgui_draw_point_t){INT_MIN,INT_MAX},(rmgui_draw_point_t){INT_MAX,INT_MIN},
            stops,16,RMGUI_DRAW_MODE_OVER)==0);
    } else if (variant==2) {
        CHECK(rmgui_gradient_radial_to(target,clip,rect,
            (rmgui_draw_point_t){INT_MIN,INT_MAX},INT_MAX,INT_MAX,
            stops,16,RMGUI_DRAW_MODE_ADD)==0);
    } else if (variant==3) {
        CHECK(rmgui_gradient_linear_to(target,clip,rect,
            (rmgui_draw_point_t){3*scale*Q,7*scale*Q},
            (rmgui_draw_point_t){57*scale*Q,43*scale*Q},stops,16,RMGUI_DRAW_MODE_OVER)==0);
    } else if (variant==4) {
        rmgui_backdrop_palette_t palette;
        for (unsigned i=0;i<256;++i)
            palette.colors[i]=(rmgui_color_t){(uint8_t)i,(uint8_t)(255-i),(uint8_t)(i/2),255};
        rmgui_backdrop_radial_to(target,all,INT_MAX,INT_MIN,INT_MAX,&palette,RMGUI_DRAW_MODE_OVER);
    } else {
        rmgui_backdrop_palette_t palette;
        for (unsigned i=0;i<256;++i)
            palette.colors[i]=(rmgui_color_t){(uint8_t)i,(uint8_t)(255-i),(uint8_t)(i/2),255};
        uint32_t seeds[]={0,UINT32_MAX,0x734fa219u};
        int log2=variant==5 ? 1 : variant==6 ? 8 : 3;
        rmgui_backdrop_noise_to(target,all,seeds[variant-5],log2,INT_MIN,INT_MAX,
            &palette,RMGUI_DRAW_MODE_OVER);
    }
}

static void field_boundaries(rmgui_native_t *native)
{
    for (int variant=0;variant<8;++variant) for (int scale=1;scale<=2;++scale) {
        native_class op=variant==0 ? NATIVE_VGRAD : variant==1 || variant==3 ?
            NATIVE_GRADIENT_LINEAR : variant==2 ? NATIVE_GRADIENT_RADIAL :
            variant==4 ? NATIVE_BACKDROP_RADIAL : NATIVE_BACKDROP_NOISE;
        CHECK(native_fixture_build(&field_fixture,op,scale,0,0));
        memset(field_fixture.rgba,0,field_fixture.reference.stride*(size_t)field_fixture.reference.height);
        rmgui_fb_t fb={field_fixture.reference.width,field_fixture.reference.height,field_fixture.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        rmgui_target_t target=record_begin(&field_record,fb.width,fb.height);
        field_boundary_scene(&cpu,variant,scale); field_boundary_scene(&target,variant,scale);
        CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
        field_fixture.meta=(native_roi){.roi={0,0,fb.width,fb.height}};
        field_render(native); field_check("extreme/lattice/16-stops");
    }
}

static void field_batch_and_cache(rmgui_native_t *native)
{
    size_t cold=0;
    for (int frame=0;frame<2;++frame) {
        CHECK(native_fixture_build(&field_fixture,NATIVE_GRADIENT_LINEAR,1,0,0));
        rmgui_target_t target=record_begin(&field_record,64,56);
        rmgui_gradient_stop_t stops[]={{0,{11,71,193,255}},{65535,{219,193,43,255}}};
        for (int i=0;i<20;++i)
            CHECK(rmgui_gradient_linear_to(&target,(rmgui_rect_t){0,0,64,56},
                (rmgui_rect_t){i*3,0,3,56},(rmgui_draw_point_t){0,0},
                (rmgui_draw_point_t){0,56*Q},stops,2,RMGUI_DRAW_MODE_OVER)==0);
        CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
        field_render(native);
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        CHECK(stats.instances==20 && stats.runs==1);
        if (frame==0) cold=stats.staging_upload_bytes;
        else CHECK(stats.staging_upload_bytes+4096==cold);
        printf("PASS native-gradients cache frame=%d instances=%zu draws=%zu passes=1 staging=%zu\n",
            frame,stats.instances,stats.runs,stats.staging_upload_bytes);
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
        .begin_pass=trace_pass,.make_pipeline=field_trace_pipeline});
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=64,
        .upload_bytes=1024*1024,.atlas_width=128,.atlas_height=128,.glyphs=16,
        .resource_width=128,.resource_height=128},.vertices=1024,.indices=2048,
        .parameters=1024,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_REPLAY_OK);
    field_matrix(native); field_boundaries(native); field_batch_and_cache(native);
    rmgui_native_release(native);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-gradients software measured frames=%zu instances=%zu draws=%zu passes=%zu metric-failures=%zu\n",
        field_failures ? "FAIL" : "PASS",field_frames,field_instances,field_draws,field_frames,field_failures);
    sg_shutdown(); context_close();
    return field_failures ? 1 : 0;
}
