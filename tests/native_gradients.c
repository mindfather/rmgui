#include "gpu_harness.c"
#include "native_image.h"
#include "native_fixtures.c"
#include <limits.h>

static native_fixture field_fixture;
static recording field_record,field_child;
static uint8_t field_pixels[BYTES],field_readback[BYTES];
static size_t field_frames,field_instances,field_draws,field_passes,field_failures;
static size_t field_pipeline_creates;
static sg_pipeline field_retained_pipeline;
static size_t field_retained_applies,field_last_passes;
static int field_allow_retained_pass;
static uint8_t field_uncached[BYTES],field_stale[BYTES];

static void field_trace_pipeline(const sg_pipeline_desc *desc,sg_pipeline pipeline,void *user)
{
    (void)user; ++field_pipeline_creates;
    if (desc->label && !strcmp(desc->label,"rmgui-native-field-retained"))
        field_retained_pipeline=pipeline;
}

static void field_trace_apply(sg_pipeline pipeline,void *user)
{
    (void)user;
    if (pipeline.id==field_retained_pipeline.id) ++field_retained_applies;
}

static void field_guard(int enabled)
{
#ifdef GPU_WRAP_ALLOC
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
    int retained=native->plan_instances_valid;
    field_guard(1);
    CHECK(rmgui_native_prepare(native,&field_record.stream,&frame)==RMGUI_NATIVE_OK);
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
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    field_guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,field_readback);
    sg_end_pass();
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    field_last_passes=traced_passes-before_passes;
    CHECK((field_last_passes==1 || (field_allow_retained_pass && field_last_passes==2)) &&
        field_pipeline_creates==pipelines);
    CHECK(stats.draws-before.draws==traced_draws-before_draws);
    CHECK(stats.instance_upload_bytes==(native->plan_reused && retained ? 0 : stats.instances*96));
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    for (int y=0;y<height;++y)
        memcpy(field_pixels+row*(size_t)y,field_readback+row*(size_t)(height-1-y),row);
    ++field_frames; field_instances+=stats.instances;
    field_draws+=stats.draws-before.draws;
    field_passes+=field_last_passes;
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

static void field_vgrad_order(rmgui_native_t *native)
{
    static unsigned char coverage[8*10];
    for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque) {
        CHECK(native_fixture_build(&field_fixture,NATIVE_VGRAD,scale,opaque,0));
        int width=field_fixture.reference.width,height=field_fixture.reference.height;
        size_t bytes=field_fixture.reference.stride*(size_t)height;
        rmgui_fb_t fb={width,height,field_fixture.rgba};
        recording *records[]={&field_child,&field_record};
        rmgui_rect_t rect={8*scale,7*scale,41*scale,37*scale};
        rmgui_rect_t clip={13*scale,11*scale,27*scale,25*scale};
        rmgui_color_t gradient={73,111,193,255};
        for (int y=0;y<5*scale;++y) for (int x=0;x<4*scale;++x)
            coverage[y*4*scale+x]=(unsigned char)((x+y)%3 ? 231 : 17);
        for (int frame=0;frame<2;++frame) {
            memcpy(field_fixture.rgba,field_fixture.initial,bytes);
            for (unsigned t=0;t<2;++t) {
                rmgui_target_t target=record_begin(records[t],width,height);
                rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){9*scale,8*scale,36*scale,32*scale},
                    (rmgui_color_t){33,55,77,91});
                rmgui_draw_fill_rounded_to(&target,(rmgui_rect_t){11*scale,9*scale,18*scale,19*scale},
                    5*scale,(rmgui_color_t){193,17,113,137});
                rmgui_draw_rect_to(&target,(rmgui_rect_t){11*scale,10*scale,20*scale,20*scale},
                    (rmgui_color_t){31,193,47,201});
                captured_glyph(&target,105+(uint64_t)scale,coverage,
                    4*scale,5*scale,18*scale,13*scale);
                rmgui_draw_vgrad_stop_t stops[]={{0,{73,111,193,0}},
                    {13*scale+1,{73,111,193,7}},{32*scale+1,{73,111,193,131}}};
                rmgui_draw_vgrad_to(&target,rect,stops,3);
                captured_glyph(&target,105+(uint64_t)scale,coverage,
                    4*scale,5*scale,22*scale,19*scale);
                rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){26*scale,21*scale,8*scale,10*scale},
                    (rmgui_color_t){17,173,29,151});
                rmgui_draw_fill_rounded_to(&target,(rmgui_rect_t){34*scale,5*scale,12*scale,40*scale},
                    4*scale,(rmgui_color_t){193,17,113,137});
                rmgui_draw_rect_to(&target,(rmgui_rect_t){30*scale,20*scale,14*scale,19*scale},
                    (rmgui_color_t){31,193,47,201});
                for (size_t i=0;i<records[t]->stream.command_count;++i)
                    records[t]->commands[i].clip=clip;
                CHECK(rmgui_target_finish(&records[t]->stream)==RMGUI_TARGET_OK);
            }
            CHECK(rmgui_target_submit(&field_child.stream,&fb,NULL,0)==RMGUI_TARGET_OK);
            field_fixture.meta=(native_roi){.roi={0,0,width,height}};
            field_render(native); field_check("opaque-vgrad-clipped-glyph-shape-order");
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                size_t at=((size_t)y*(size_t)width+(size_t)x)*4;
                int inside=x>=clip.x && x<clip.x+clip.w && y>=clip.y && y<clip.y+clip.h;
                if (!inside) CHECK(!memcmp(field_pixels+at,field_fixture.initial+at,4));
                else {
                    CHECK(field_pixels[at+3]==255);
                    if (x<22*scale || (y<19*scale && x<34*scale))
                        CHECK(!memcmp(field_pixels+at,&gradient,4));
                }
            }
            if (frame) CHECK(!memcmp(field_uncached,field_pixels,bytes));
            else memcpy(field_uncached,field_pixels,bytes);
        }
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
        else CHECK(cold>4096 && stats.staging_upload_bytes==0);
        printf("PASS native-gradients cache frame=%d instances=%zu draws=%zu passes=1 staging=%zu\n",
            frame,stats.instances,stats.runs,stats.staging_upload_bytes);
    }
}

static void field_store_capacity(const rmgui_native_desc_t *desc)
{
    size_t image_bytes=sg_query_features().copy_buffer_to_image_relaxed_bytes_per_row ? 4 : 256;
    size_t glyph_bytes=(sg_query_features().copy_buffer_to_image_relaxed_bytes_per_row ?
        14u : 256u)*15;
    unsigned char pixels[2][4]={{11,71,193,255},{219,193,43,255}};
    rmgui_fb_t images[]={{1,1,pixels[0]},{1,1,pixels[1]}};
    unsigned char coverage[12*13];
    memset(coverage,255,sizeof coverage);
    for (int failure=0;failure<4;++failure) {
        rmgui_native_desc_t small=*desc;
        small.storage.resources=failure==3 ? 1 : 2;
        if (failure==0) small.storage.image_resources=1;
        if (failure==1) small.storage.upload_bytes=image_bytes;
        if (failure==2) {
            small.storage.atlas_width=14;
            small.storage.atlas_height=15;
        }
        rmgui_native_t *native=NULL;
        CHECK(rmgui_native_create(&native,&small)==RMGUI_NATIVE_OK);
        rmgui_target_t target=record_begin(&field_record,64,56);
        if (failure==2) {
            captured_glyph(&target,101,coverage,12,13,2,3);
            captured_glyph(&target,102,coverage,12,13,20,3);
        } else {
            rmgui_fb_blit_to(&target,&images[0],0,0);
            rmgui_fb_blit_to(&target,&images[1],1,0);
        }
        CHECK(field_record.stream.resource_count==2);
        CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
        rmgui_native_prepare_desc_t frame={.width=64,.height=56,.transparent_initial=1};
        rmgui_native_stats_t before=rmgui_native_stats(native);
        size_t draws=traced_draws,passes_before=traced_passes,copies=traced_upload_copies;
        field_guard(1);
        rmgui_native_result_t result_code=rmgui_native_prepare(native,&field_record.stream,&frame);
        field_guard(0);
        rmgui_native_status_t status=rmgui_native_status(native);
        CHECK(result_code==(failure==2 ? RMGUI_NATIVE_ATLAS_FULL : RMGUI_NATIVE_STORAGE_EXHAUSTED));
        CHECK(status.result==result_code);
        CHECK(status.capacity==(failure==0 ? RMGUI_NATIVE_CAPACITY_IMAGES :
            failure==1 ? RMGUI_NATIVE_CAPACITY_UPLOAD :
            failure==2 ? RMGUI_NATIVE_CAPACITY_ATLAS : RMGUI_NATIVE_CAPACITY_RESOURCES));
        CHECK(status.images==(failure==0 ? 1u : failure==1 ? 2u : 0u));
        CHECK(status.upload_bytes==(failure<2 ? image_bytes : failure==2 ? glyph_bytes : 0));
        CHECK(status.resources==(failure==3 ? 0u : 2u));
        CHECK(field_record.stream.phase==2 && !native->ready && !native->stream);
        CHECK(native->store->capacity==RMGUI_NATIVE_CAPACITY_NONE);
        CHECK(native->store->texture_count==2 && native->store->upload_used==0);
        rmgui_native_stats_t after=rmgui_native_stats(native);
        CHECK(memcmp(&before,&after,sizeof before)==0);
        CHECK(traced_draws==draws && traced_passes==passes_before && traced_upload_copies==copies);
        printf("PASS native-gradients store-capacity case=%d capacity=%u images=%zu upload=%zu\n",
            failure,(unsigned)status.capacity,status.images,status.upload_bytes);
        rmgui_native_release(native);
    }
}

static void field_mixed_parameters(const rmgui_native_desc_t *desc)
{
    size_t limit=(size_t)sg_query_limits().max_image_size_2d;
    size_t images=(2*limit+RMGUI_NATIVE_BLIT_ROWS-1)/RMGUI_NATIVE_BLIT_ROWS;
    rmgui_draw_command_t *commands=calloc(images+1,sizeof *commands);
    CHECK(commands);
    rmgui_native_desc_t mixed=*desc;
    mixed.storage.instances=images+1;
    mixed.parameters=images*RMGUI_NATIVE_BLIT_ROWS+4;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&mixed)==RMGUI_NATIVE_OK);
    unsigned char pixel[]={29,71,113,255};
    rmgui_fb_t image={1,1,pixel};
    for (int ramp=0;ramp<2;++ramp) {
        CHECK(native_fixture_build(&field_fixture,ramp ? NATIVE_GRADIENT_LINEAR :
            NATIVE_VGRAD,1,0,0));
        memset(field_fixture.rgba,0,64*56*4);
        rmgui_fb_t fb={64,56,field_fixture.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        rmgui_target_t target=record_begin(&field_record,64,56);
        field_record.stream.commands=commands;
        field_record.stream.command_capacity=images+1;
        for (size_t i=0;i<images;++i) rmgui_fb_blit_to(&target,&image,0,0);
        rmgui_fb_blit_to(&cpu,&image,0,0);
        rmgui_rect_t rect={0,0,64,56};
        if (ramp) {
            rmgui_gradient_stop_t stops[]={{0,{11,71,193,255}},{65535,{219,193,43,255}}};
            CHECK(rmgui_gradient_linear_to(&target,rect,rect,(rmgui_draw_point_t){0,0},
                (rmgui_draw_point_t){0,56*Q},stops,2,RMGUI_DRAW_MODE_OVER)==0);
            CHECK(rmgui_gradient_linear_to(&cpu,rect,rect,(rmgui_draw_point_t){0,0},
                (rmgui_draw_point_t){0,56*Q},stops,2,RMGUI_DRAW_MODE_OVER)==0);
        } else {
            rmgui_draw_vgrad_stop_t stops[]={{0,{11,71,193,255}},{55,{219,193,43,255}}};
            rmgui_draw_vgrad_to(&target,rect,stops,2);
            rmgui_draw_vgrad_to(&cpu,rect,stops,2);
        }
        CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
        field_fixture.meta=(native_roi){.roi={rect.x,rect.y,rect.w,rect.h}};
        field_render(native);
        CHECK(rmgui_native_stats(native).instances==images+1);
        CHECK(native->writer.parameter_count==mixed.parameters);
        CHECK(rmgui_native_status(native).images==1);
        field_check(ramp ? "mixed-image-ramp-parameters" : "mixed-image-vgrad-parameters");
    }
    rmgui_native_release(native);
    free(commands);
}

static void field_cache_lifecycle(const rmgui_native_desc_t *desc)
{
    rmgui_native_desc_t small=*desc;
    small.parameters=4;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&small)==RMGUI_NATIVE_OK);
    for (int frame=0;frame<8;++frame) {
        rmgui_color_t color={(uint8_t)(17+frame*23),71,193,255};
        for (int repeat=0;repeat<2;++repeat) {
            CHECK(native_fixture_build(&field_fixture,NATIVE_GRADIENT_LINEAR,1,0,0));
            rmgui_target_t target=record_begin(&field_record,64,56);
            rmgui_gradient_stop_t stops[]={{0,color},{65535,color}};
            rmgui_rect_t rect={0,0,64,56};
            CHECK(rmgui_gradient_linear_to(&target,rect,rect,
                (rmgui_draw_point_t){0,0},(rmgui_draw_point_t){0,56*Q},
                stops,2,RMGUI_DRAW_MODE_OVER)==0);
            CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
            if (!repeat && frame==3) {
                rmgui_native_prepare_desc_t prepare={.width=64,.height=56,.transparent_initial=1};
                CHECK(rmgui_native_prepare(native,&field_record.stream,&prepare)==RMGUI_NATIVE_OK);
                rmgui_native_cancel(native);
                sg_commit();
                continue;
            }
            field_render(native);
            if (repeat) CHECK(rmgui_native_stats(native).staging_upload_bytes==0);
            for (size_t i=0;i<64*56;++i)
                CHECK(!memcmp(field_pixels+i*4,&color,4));
        }
    }
    rmgui_native_release(native);
    puts("PASS native-gradients bounded ramp cache eviction/reuse/cancel pin lifetime");
}

static void field_radial_pair(rmgui_native_t *native)
{
    for (int split=0;split<2;++split) {
        CHECK(native_fixture_build(&field_fixture,NATIVE_BACKDROP_RADIAL,1,0,0));
        memset(field_fixture.rgba,0,64*56*4);
        rmgui_fb_t fb={64,56,field_fixture.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);
        rmgui_target_t target=record_begin(&field_record,64,56);
        rmgui_target_t *targets[]={&cpu,&target};
        for (size_t t=0;t<2;++t) for (int layer=0;layer<2;++layer) {
            rmgui_backdrop_palette_t palette;
            for (unsigned i=0;i<256;++i)
                palette.colors[i]=(rmgui_color_t){(uint8_t)(31+i/2),
                    (uint8_t)(193-i/3),(uint8_t)(71+i/4),(uint8_t)(layer ? 97 : 255)};
            rmgui_rect_t rect={split*layer,0,64-split*layer,56};
            rmgui_backdrop_radial_to(targets[t],rect,19+layer*17,13+layer*19,
                53-layer*11,&palette,RMGUI_DRAW_MODE_OVER);
        }
        CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
        field_fixture.meta=(native_roi){.roi={0,0,64,56},.hardware_translucent=1};
        field_render(native);
        CHECK(rmgui_native_stats(native).instances==(split ? 2u : 1u));
        field_check(split ? "radial-distinct-rect-no-fusion" : "radial-identical-rect-pair");
    }
}

static void field_translucent_repeat(rmgui_native_t *native)
{
    CHECK(native_fixture_build(&field_fixture,NATIVE_BACKDROP_RADIAL,1,0,0));
    rmgui_fb_t fb={64,56,field_fixture.rgba};
    rmgui_target_t cpu=rmgui_target_cpu(&fb);
    rmgui_target_t target=record_begin(&field_record,64,56);
    rmgui_target_t *targets[]={&cpu,&target};
    rmgui_backdrop_palette_t palette;
    for (unsigned i=0;i<256;++i) palette.colors[i]=(rmgui_color_t){255,0,0,1};
    for (unsigned t=0;t<2;++t) {
        rmgui_draw_fill_rect_to(targets[t],(rmgui_rect_t){0,0,64,56},
            (rmgui_color_t){128,0,0,255});
        for (unsigned layer=0;layer<12;++layer)
            rmgui_backdrop_radial_to(targets[t],(rmgui_rect_t){0,0,64,56},
                19,23,53,&palette,RMGUI_DRAW_MODE_OVER);
    }
    CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
    field_render(native);
    CHECK(rmgui_native_stats(native).instances==13 && field_pixels[0]==128);
    field_fixture.meta=(native_roi){.roi={0,0,64,56},.hardware_translucent=1};
    field_check("translucent-radials-preserve-every-framebuffer-round");
}

static void field_retained_scene(rmgui_target_t *target,int variant)
{
    int scale=variant==10 ? 2 : 1;
    rmgui_rect_t rect={0,0,(variant==9 ? 64 : 48)*scale,40*scale};
    if (variant>=12) {
        rmgui_backdrop_palette_t palette;
        for (unsigned i=0;i<256;++i)
            palette.colors[i]=(rmgui_color_t){(uint8_t)(variant==16 ? 255-i : i),
                (uint8_t)(255-i),(uint8_t)(i/2),255};
        rmgui_backdrop_noise_to(target,rect,variant==13 ? 0x734fa219u : 0,
            variant==14 ? 2 : 4,variant==15 ? 23 : 0,-7,&palette,RMGUI_DRAW_MODE_OVER);
        return;
    }
    for (int layer=0;layer<2;++layer) {
        rmgui_backdrop_palette_t palette;
        for (unsigned i=0;i<256;++i) {
            unsigned value=((variant==3 && layer==0) || (variant==4 && layer==1)) ? 255-i : i;
            palette.colors[i]=(rmgui_color_t){(uint8_t)value,(uint8_t)(255-value),
                (uint8_t)(value/2),(uint8_t)(layer ? 151 : 255)};
        }
        rmgui_backdrop_radial_to(target,rect,(19+layer*17+(variant==1 ? 23 : 0))*scale,
            (13+layer*19+(variant==11 && layer ? 27 : 0))*scale,
            (53-layer*11-(variant==2 ? 29 : 0))*scale,&palette,RMGUI_DRAW_MODE_OVER);
    }
    static unsigned char tiles[2][8*8*4];
    static rmgui_fb_t tile[2]={{8,8,tiles[0]},{8,8,tiles[1]}};
    for (int layer=0;layer<2;++layer) {
        for (unsigned i=0;i<8*8;++i) {
            unsigned alpha=(i%3 ? 127u : 0u);
            unsigned color=((variant==7 && layer==0) || (variant==8 && layer==1)) ? 13 : 241;
            tiles[layer][i*4]=(unsigned char)(color*alpha/255);
            tiles[layer][i*4+1]=(unsigned char)((i%8)*alpha/8);
            tiles[layer][i*4+2]=(unsigned char)(71*alpha/255);
            tiles[layer][i*4+3]=(unsigned char)alpha;
        }
        rmgui_backdrop_tile_to(target,rect,&tile[layer],layer*3+
            ((variant==5 && layer==0) || (variant==6 && layer==1) ? 2 : 0),layer*2,
            RMGUI_DRAW_MODE_OVER);
    }
}

static void field_retained_frames(rmgui_native_t *native)
{
    field_allow_retained_pass=1;
    for (int variant=1;variant<17;++variant) {
        if (variant==12) continue;
        for (int changed=0;changed<2;++changed) {
            int input=changed ? variant : variant>=12 ? 12 : 0;
            size_t builds=0,hits=0;
            CHECK(native_fixture_build(&field_fixture,variant>=12 ? NATIVE_BACKDROP_NOISE :
                NATIVE_BACKDROP_RADIAL,input==10 ? 2 : 1,0,0));
            memset(field_fixture.rgba,0,field_fixture.reference.stride*(size_t)field_fixture.reference.height);
            rmgui_fb_t fb={field_fixture.reference.width,field_fixture.reference.height,field_fixture.rgba};
            rmgui_target_t cpu=rmgui_target_cpu(&fb);
            field_retained_scene(&cpu,input);
            field_fixture.meta=(native_roi){.roi={0,0,fb.width,fb.height},.hardware_translucent=1};
            for (int frame=0;frame<5;++frame) {
                rmgui_target_t target=record_begin(&field_record,fb.width,fb.height);
                field_retained_scene(&target,input);
                CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
                size_t before=field_retained_applies;
                field_render(native);
                field_check("retained-field-input");
                size_t applied=field_retained_applies-before;
                if (frame==0) {
                    if (changed) CHECK(applied==0 && field_last_passes==1);
                    memcpy(field_uncached,field_pixels,fb.height*fb.width*4);
                } else CHECK(!memcmp(field_uncached,field_pixels,fb.height*fb.width*4));
                builds+=field_last_passes==2;
                hits+=applied && field_last_passes==1;
            }
            CHECK(hits>=2);
            if (changed) {
                CHECK(builds==1);
                if (variant!=10) {
                    native_image stale={field_stale,fb.width,fb.height,fb.width*4};
                    native_report report;
                    CHECK(!native_compare(field_fixture.op,field_fixture.reference,stale,&field_fixture.meta,&report));
                }
                printf("PASS native-gradients retained variant=%d builds=%zu hits=%zu stale-control=%s\n",
                    variant,builds,hits,variant==10 ? "different-extent" : "rejected");
            } else memcpy(field_stale,field_pixels,fb.height*fb.width*4);
        }
    }
    for (int frame=0;frame<12;++frame) {
        CHECK(native_fixture_build(&field_fixture,NATIVE_BACKDROP_RADIAL,1,0,0));
        memset(field_fixture.rgba,0,field_fixture.reference.stride*(size_t)field_fixture.reference.height);
        rmgui_fb_t fb={field_fixture.reference.width,field_fixture.reference.height,field_fixture.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&fb),target=record_begin(&field_record,fb.width,fb.height);
        field_retained_scene(&cpu,frame%2);
        field_retained_scene(&target,frame%2);
        CHECK(rmgui_target_finish(&field_record.stream)==RMGUI_TARGET_OK);
        size_t before=field_retained_applies;
        field_render(native);
        CHECK(field_retained_applies==before && field_last_passes==1);
        field_fixture.meta=(native_roi){.roi={0,0,fb.width,fb.height},.hardware_translucent=1};
        field_check("animated-field-no-cache-pass");
    }
    field_allow_retained_pass=0;
}

int main(void)
{
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .begin_pass=trace_pass,.make_pipeline=field_trace_pipeline,.apply_pipeline=field_trace_apply,
        .copy_buffer_to_image=trace_upload_copy});
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=64,
        .upload_bytes=1024*1024,.atlas_width=128,.atlas_height=128,.glyphs=16,
        .resource_width=128,.resource_height=128},.vertices=1024,.indices=2048,
        .parameters=1024,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    field_matrix(native); field_boundaries(native); field_batch_and_cache(native);
    field_vgrad_order(native);
    field_radial_pair(native);
    field_retained_frames(native);
    field_translucent_repeat(native);
    rmgui_native_release(native);
    field_mixed_parameters(&desc);
    field_store_capacity(&desc);
    field_cache_lifecycle(&desc);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-gradients software measured frames=%zu instances=%zu draws=%zu passes=%zu metric-failures=%zu\n",
        field_failures ? "FAIL" : "PASS",field_frames,field_instances,field_draws,field_passes,field_failures);
    sg_shutdown(); context_close();
    return field_failures ? 1 : 0;
}
