#include "gpu_harness.c"
#include "native_image.h"
#include "native_fixtures.c"

static native_fixture image_fixture;
static recording image_record,image_child;
static uint8_t image_pixels[BYTES],image_readback[BYTES];
static uint8_t image_source_pixels[18*18*4];
static rmgui_fb_t image_source={18,18,image_source_pixels};
static rmgui_mask_t image_mask;
static size_t image_failures,image_frames,image_instances,image_draws;
static uint8_t image_saved[BYTES],image_coverage[PIXELS];
static int image_standalone;
static const rmgui_native_external_t *image_external;
static const rmgui_fb_t *image_capture;
static const rmgui_rect_t *image_damage;

static void image_scene(int fault)
{
    native_fixture *f=&image_fixture;
    for (int y=0;y<18;++y) for (int x=0;x<18;++x) {
        uint8_t *p=image_source_pixels+4*(y*18+x);
        p[0]=(uint8_t)(((x+y)&1) ? 241 : 13); p[1]=(uint8_t)(y<9 ? 37 : 223);
        p[2]=(uint8_t)(x<9 ? 71 : 197); p[3]=(uint8_t)((x%5==0 || y%7==0) ? 83 : 255);
        if (image_standalone && (f->op==NATIVE_BLIT_MASKED || f->op==NATIVE_BLIT_SHAPED)) p[3]=255;
    }
    if (f->op==NATIVE_BLIT_SHAPED) {
        CHECK(rmgui_mask_alloc(&image_mask,32*f->scale,28*f->scale)==0);
        CHECK(rmgui_mask_rounded_rect(&image_mask,9*f->scale)==0);
    }
    rmgui_target_t t=record_begin(&image_record,f->reference.width,f->reference.height);
    CHECK(scene(f,fault,image_standalone,&t,&image_child,NULL,&image_source,&image_mask,NULL,NULL));
    rmgui_rect_t clip=fixture_clip(f,fault);
    for (size_t i=0;i<image_record.stream.command_count;++i)
        image_record.commands[i].clip=rmgui_rect_intersect(image_record.commands[i].clip,clip);
    CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
}

static void image_render(rmgui_native_t *native,int fault)
{
    native_fixture *f=&image_fixture;
    int width=f->reference.width,height=f->reference.height;
    size_t row=(size_t)width*4;
    sg_image image=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    rmgui_rect_t damage=fixture_clip(f,-1);
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=f->variant==2 ? &damage : NULL,.transparent_initial=!f->opaque};
    frame.external_resources=image_external; frame.external_resource_count=image_external ? 1 : 0;
    if (image_damage) frame.damage=image_damage;
    frame.gpu_only_captures=&image_capture; frame.gpu_only_capture_count=image_capture ? 1 : 0;
    size_t draws=traced_draws;
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=1;
#endif
    rmgui_native_result_t result=rmgui_native_prepare(native,&image_record.stream,&frame);
    if (result!=RMGUI_NATIVE_OK) {
        rmgui_native_status_t status=rmgui_native_status(native);
        fprintf(stderr,"native image prepare result=%d op=%u command=%zu capacity=%d\n",result,status.opcode,status.command_index,status.capacity);
    }
    CHECK(result==RMGUI_NATIVE_OK);
    if (fault==NATIVE_WRONG_BLEND) for (size_t i=0;i<native->writer.run_count;++i)
        native->writer.runs[i].key.blend=RMGUI_NATIVE_BLEND_PREMULTIPLIED;
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    if (f->opaque && !image_standalone) for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        const uint8_t *p=f->initial+row*(size_t)y+4*(size_t)x;
        sg_apply_scissor_rect(x,y,1,1,true);
        glClearColor(p[0]/255.0f,p[1]/255.0f,p[2]/255.0f,p[3]/255.0f); glClear(GL_COLOR_BUFFER_BIT);
    }
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=0;
#endif
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,image_readback);
    sg_end_pass();
    for (int y=0;y<height;++y) memcpy(image_pixels+row*(size_t)y,image_readback+row*(size_t)(height-1-y),row);
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(stats.runs<=24 && stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    ++image_frames; image_instances+=stats.instances; image_draws+=traced_draws-draws;
    sg_commit(); sg_destroy_view(attachment); sg_destroy_image(image);
    rmgui_mask_free(&image_mask);
}

static void image_geometry(rmgui_native_t *native,int fault)
{
    native_fixture *f=&image_fixture;
    memcpy(image_saved,image_pixels,sizeof image_saved);
    image_standalone=1; image_scene(fault); image_render(native,fault); image_standalone=0;
    for (int i=0;i<f->reference.width*f->reference.height;++i) image_coverage[i]=image_pixels[4*i+3];
    memcpy(image_pixels,image_saved,sizeof image_saved);
}

static int image_compare(native_report *report)
{
    native_fixture *f=&image_fixture;
    native_image candidate={image_pixels,f->reference.width,f->reference.height,f->reference.stride};
    native_roi meta=f->meta;
    meta.candidate_coverage=image_coverage;
    meta.hardware_translucent=f->op==NATIVE_NINE || f->op==NATIVE_TILE;
    return native_compare(f->op,f->reference,candidate,&meta,report);
}

static void image_matrix(rmgui_native_t *native)
{
    const native_class ops[]={NATIVE_BLIT,NATIVE_BLIT_SCALED,NATIVE_BLIT_STRETCH,
        NATIVE_BLIT_FILTERED,NATIVE_BLIT_MASKED,NATIVE_BLIT_SHAPED,NATIVE_NINE,NATIVE_TILE,
        NATIVE_COMPOSITE,NATIVE_NINE_SHADE,NATIVE_TILE_SHADE};
    for (size_t i=0;i<sizeof ops/sizeof ops[0];++i)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<3;++variant) {
                CHECK(native_fixture_build(&image_fixture,ops[i],scale,opaque,variant));
                image_scene(-1); image_render(native,-1);
                image_geometry(native,-1);
                native_report report; int good=image_compare(&report);
                if (!good) { native_report_print(stderr,ops[i],&report); fputc('\n',stderr); ++image_failures; }
                printf("%s native-images class=%s scale=%d opaque=%d variant=%d instances=%zu draws=%zu passes=1\n",
                    good ? "PASS" : "FAIL",native_tolerances[ops[i]].name,scale,opaque,variant,
                    rmgui_native_stats(native).instances,rmgui_native_stats(native).runs);
            }
}

static void image_controls(rmgui_native_t *native)
{
    const int faults[]={NATIVE_SHIFT_CLIP,NATIVE_SHIFT_UV,NATIVE_SHIFT_TILE,NATIVE_WRONG_BLEND};
    const native_class ops[]={NATIVE_NINE,NATIVE_TILE,NATIVE_TILE,NATIVE_COMPOSITE};
    for (size_t i=0;i<sizeof faults/sizeof faults[0];++i) {
        CHECK(native_fixture_build(&image_fixture,ops[i],1,0,1));
        image_scene(faults[i]); image_render(native,faults[i]);
        image_geometry(native,faults[i]);
        native_report report;
        CHECK(!image_compare(&report));
        printf("PASS native-images negative-control=%d rejected=%s value=%.9g limit=%.9g\n",
            faults[i],report.failed_metric,report.failed_value,report.failed_threshold);
    }
}

static void image_skins(rmgui_native_t *native)
{
    CHECK(native_fixture_build(&image_fixture,NATIVE_TILE,2,0,0));
    image_scene(-1); image_render(native,-1);
    for (int frame=0;frame<2;++frame) {
        rmgui_target_t t=record_begin(&image_record,image_fixture.reference.width,image_fixture.reference.height);
        rmgui_nine_patch_t patch={{2,3,4,2},1,1,0};
        for (int i=0;i<100;++i) {
            rmgui_rect_t dst={(i%10)*12,(i/10)*9,12,9};
            if (i%2) CHECK(rmgui_draw_nine_patch_to(&t,(rmgui_rect_t){0,0,128,104},dst,&image_source,
                (rmgui_rect_t){1,1,16,16},&patch,125,(rmgui_color_t){255,255,255,255})==0);
            else CHECK(rmgui_draw_tile_to(&t,(rmgui_rect_t){0,0,128,104},dst,&image_source,
                (rmgui_rect_t){1,1,16,16},-7,3,150,(rmgui_color_t){255,255,255,255})==0);
        }
        CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
        image_render(native,-1);
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        CHECK(stats.instances==100 && stats.runs==1 && stats.image_upload_bytes==0);
        CHECK(native->writer.parameter_count==700);
        printf("PASS native-images skins frame=%d instances=%zu draws=%zu passes=1 image-upload=%zu parameter-rows=%zu\n",
            frame,stats.instances,stats.runs,stats.image_upload_bytes,native->writer.parameter_count);
    }
}

static void image_custom_paint(rmgui_target_t *t,int test)
{
    rmgui_rect_t clip={5,6,45,39},src={1,1,16,16};
    rmgui_color_t white={255,255,255,255};
    if (test<5) {
        const rmgui_nine_patch_t patches[]={
            {{7,8,9,8},1,1,0}, {{3,4,5,3},1,1,0}, {{0,4,0,3},0,0,0},
            {{3,0,5,0},1,0,0}, {{3,4,5,3},0,0,1}};
        rmgui_rect_t dst=test==1 ? (rmgui_rect_t){7,9,5,4} : (rmgui_rect_t){2,3,55,45};
        CHECK(rmgui_draw_nine_patch_to(t,clip,dst,&image_source,src,&patches[test],150,white)==0);
    } else if (test==5) rmgui_fb_blit_to(t,&image_source,12,11);
    else if (test>=10) {
        rmgui_rect_t dst={11,12,34,34};
        rmgui_fb_composite_to(t,&image_source,src,dst,(rmgui_rect_t){0,0,t->width,t->height},
            dst,test==10 ? 5 : 0,test==10 ? &image_mask : NULL,
            (rmgui_rect_t){9,10,38,38},0,white);
    }
    else {
        int extent=test==6 ? 34 : test==7 ? 6 : 1;
        rmgui_fb_blit_filtered_to(t,&image_source,src,(rmgui_rect_t){11,12,extent,extent},
            (rmgui_rect_t){0,0,t->width,t->height});
    }
}

static void image_external_case(rmgui_native_t *native,int test)
{
    uint8_t flipped[18*18*4];
    native_fixture *f=&image_fixture;
    for (int variant=0;variant<((test==7 || test==11) ? 4 : 2);++variant) {
        int up=variant%2,premultiplied=variant>=2;
        for (int y=0;y<18;++y) {
            memcpy(flipped+18*4*y,image_source_pixels+18*4*(up ? 17-y : y),18*4);
            if (premultiplied) for (int x=0;x<18;++x) for (int ch=0;ch<3;++ch) {
                uint8_t *p=flipped+4*(18*y+x);
                p[ch]=(uint8_t)(((unsigned)p[ch]*p[3]+127)/255);
            }
        }
        sg_image image=sg_make_image(&(sg_image_desc){.width=18,.height=18,.pixel_format=SG_PIXELFORMAT_RGBA8,
            .data={flipped,sizeof flipped}});
        sg_view view=sg_make_view(&(sg_view_desc){.texture.image=image});
        rmgui_native_external_t external={.binding={.source=&image_source,.image=image,.view=view,
            .width=18,.height=18,.v_up=up},.representation=premultiplied ? RMGUI_NATIVE_PREMULTIPLIED_RGBA : RMGUI_NATIVE_STRAIGHT_RGBA};
        image_external=&external;
        rmgui_target_t t=record_begin(&image_record,64,56); image_custom_paint(&t,test);
        CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
        image_render(native,-1);
        native_image candidate={image_pixels,64,56,64*4};
        native_report report;
        CHECK(native_compare(f->op,f->reference,candidate,&f->meta,&report));
        CHECK(rmgui_native_stats(native).image_upload_bytes==0);
        CHECK(rmgui_native_stats(native).root_copies==0);
        printf("PASS native-images external test=%d v-up=%d max=%.9g mae=%.9g image-upload=0\n",
            test,up,report.interior_max,report.interior_mae);
        image_external=NULL; sg_destroy_view(view); sg_destroy_image(image);
    }
}

static void image_custom(rmgui_native_t *native)
{
    for (int test=0;test<12;++test) {
        native_fixture *f=&image_fixture;
        memset(f,0,sizeof *f); f->scale=1;
        f->op=test<5 ? NATIVE_NINE : test==5 ? NATIVE_BLIT : test>=10 ? NATIVE_COMPOSITE : NATIVE_BLIT_FILTERED;
        f->reference=(native_image){f->rgba,64,56,64*4};
        f->meta.roi=(native_rect){0,0,64,56};
        for (int y=0;y<18;++y) for (int x=0;x<18;++x) {
            uint8_t *p=image_source_pixels+4*(y*18+x);
            p[0]=(uint8_t)(test<5 ? x*13 : ((x+y)&1) ? 255 : 0);
            p[1]=(uint8_t)(test<5 ? y*13 : 0);
            p[2]=(uint8_t)(test<5 ? (x^y)*7 : ((x+y)&1) ? 0 : 255);
            p[3]=(uint8_t)(test<5 ? 255 : ((x+y)&1) ? 0 : 255);
            if (test==9) {
                int inside=x>=1 && y>=1 && x<17 && y<17;
                p[0]=(uint8_t)(inside ? 30 : 255); p[1]=(uint8_t)(inside ? 130 : 0);
                p[2]=(uint8_t)(inside ? 230 : 0); p[3]=255;
            }
        }
        if (test==10) {
            CHECK(rmgui_mask_alloc(&image_mask,8,8)==0);
            CHECK(rmgui_mask_rounded_rect(&image_mask,2)==0);
        }
        rmgui_fb_t cpu={64,56,f->rgba};
        rmgui_target_t target=rmgui_target_cpu(&cpu);
        image_custom_paint(&target,test);
        target=record_begin(&image_record,64,56); image_custom_paint(&target,test);
        CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
        image_render(native,-1);
        native_image candidate={image_pixels,64,56,64*4};
        native_report report;
        int good=native_compare(f->op,f->reference,candidate,&f->meta,&report);
        if (test==7 || test==8) CHECK(rmgui_native_stats(native).image_upload_bytes==0);
        if (!good) { native_report_print(stderr,f->op,&report); fputc('\n',stderr); ++image_failures; }
        printf("%s native-images boundary=%d max=%.9g mae=%.9g instances=1 draws=1 passes=1\n",
            good ? "PASS" : "FAIL",test,report.interior_max,report.interior_mae);
        if ((test>=5 && test<=7) || test==11) image_external_case(native,test);
    }
}

static void image_multiple_filtered(rmgui_native_t *native)
{
    uint8_t pixels[2][18*18*4];
    rmgui_fb_t sources[]={{18,18,pixels[0]},{13,9,pixels[1]}};
    const rmgui_rect_t destinations[]={{2,3,24,24},{34,9,26,34}};
    native_fixture *f=&image_fixture;
    memset(f,0,sizeof *f); f->scale=1; f->op=NATIVE_BLIT_FILTERED;
    f->reference=(native_image){f->rgba,64,56,64*4};
    rmgui_fb_t cpu={64,56,f->rgba};
    rmgui_target_t target=rmgui_target_cpu(&cpu);
    for (size_t i=0;i<2;++i) {
        for (int y=0;y<sources[i].height;++y) for (int x=0;x<sources[i].width;++x) {
            uint8_t *p=pixels[i]+4*(y*sources[i].width+x);
            p[0]=(uint8_t)(i ? 19 : 180+3*x);
            p[1]=(uint8_t)(i ? 100+5*x : 20+4*y);
            p[2]=(uint8_t)(i ? 160+7*y : 41);
            p[3]=(uint8_t)(i ? 211 : 173);
        }
        rmgui_rect_t src={0,0,sources[i].width,sources[i].height},clip={0,0,64,56};
        rmgui_fb_blit_filtered_to(&target,&sources[i],src,destinations[i],clip);
    }
    for (int frame=0;frame<2;++frame) {
        rmgui_target_t recorded=record_begin(&image_record,64,56);
        for (size_t i=0;i<2;++i)
            rmgui_fb_blit_filtered_to(&recorded,&sources[i],
                (rmgui_rect_t){0,0,sources[i].width,sources[i].height},destinations[i],(rmgui_rect_t){0,0,64,56});
        CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
        CHECK(image_record.stream.resource_count==2 && image_record.stream.command_count==2);
        unsigned errors=log_errors;
        image_render(native,-1);
        CHECK(log_errors==errors);
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        CHECK(stats.instances==2 && stats.runs==1);
        CHECK(native->writer.parameter_count==6);
        if (frame) CHECK(stats.image_upload_bytes==0);
        else {
            /* Two logical RGBA8 sources and their guarded half-float copies,
             * never the entire backing slots. */
            size_t straight=sg_query_features().copy_buffer_to_image_relaxed_bytes_per_row ?
                (18*18+13*9)*4 : (18+9)*256;
            CHECK(stats.image_upload_bytes==straight+(19+10)*256);
        }
        native_image candidate={image_pixels,64,56,64*4};
        for (size_t i=0;i<2;++i) {
            rmgui_rect_t dst=destinations[i];
            native_roi meta={.roi={dst.x,dst.y,dst.w,dst.h}};
            native_report report;
            int good=native_compare(NATIVE_BLIT_FILTERED,f->reference,candidate,&meta,&report);
            if (!good) { native_report_print(stderr,NATIVE_BLIT_FILTERED,&report); fputc('\n',stderr); ++image_failures; }
            printf("%s native-images multiple-filtered frame=%d source=%zu max=%.9g mae=%.9g image-upload=%zu\n",
                good ? "PASS" : "FAIL",frame,i,report.interior_max,report.interior_mae,stats.image_upload_bytes);
        }
    }
}

static void image_filtered_footprints(rmgui_native_t *native)
{
    static const struct {
        const char *name;
        int sw,sh,dw,dh;
    } cases[]={
        {"half",12,10,24,20}, {"one",12,10,12,10}, {"two",16,12,8,6},
        {"above-two-x",17,12,8,6}, {"above-two-y",16,13,8,6},
        {"anisotropic-x",17,10,8,20}, {"anisotropic-y",12,13,24,6},
        {"area-x",18,10,6,20}, {"area-y",12,15,24,5},
        {"area-both",19,17,7,5}, {"multilevel-both",19,17,3,2},
        {"destination-one",19,17,1,1}, {"single-row",19,1,3,1},
        {"single-column",1,17,1,2}, {"border-crop",20,17,3,2}
    };
    uint8_t pixels[23*19*4],external_pixels[sizeof pixels],captured[sizeof pixels];
    uint8_t full_pixels[64*56*4],partial_pixels[64*56*4];
    rmgui_fb_t source={23,19,pixels};
    native_fixture *f=&image_fixture;
    const rmgui_color_t background={43,97,151,255},white={255,255,255,255};
    for (size_t test=0;test<sizeof cases/sizeof cases[0];++test)
        for (int mode=0;mode<((test==5 || test==6 || test>=9) ? 7 : 5);++mode) {
        int external_source=mode>0 && mode<5,premultiplied=mode==3 || mode==4;
        int up=external_source ? (mode-1)%2 : 0;
        rmgui_rect_t src={3,2,cases[test].sw,cases[test].sh};
        rmgui_rect_t dst={7,9,cases[test].dw,cases[test].dh},clip={0,0,64,56};
        if (test==14) clip=(rmgui_rect_t){dst.x+1,dst.y,dst.w-1,dst.h-1};
        memset(f,0,sizeof *f); f->scale=1; f->op=NATIVE_COMPOSITE;
        f->reference=(native_image){f->rgba,64,56,64*4};
        rmgui_rect_t visible=rmgui_rect_intersect(dst,clip);
        f->meta.roi=(native_rect){visible.x,visible.y,visible.w,visible.h};
        for (int y=0;y<19;++y) for (int x=0;x<23;++x) {
            uint8_t *p=pixels+4*(y*23+x);
            uint32_t noise=(uint32_t)(x+23*y+1)*2654435761u;
            noise^=noise>>13; noise*=2246822519u; noise^=noise>>16;
            p[0]=(noise&1) ? 255 : 0;
            p[1]=(noise&2) ? 255 : 0;
            p[2]=(noise&4) ? 255 : 0;
            p[3]=(uint8_t)(((noise>>3)%4)*85);
            if (!contains(src,x,y)) { p[0]=255; p[1]=0; p[2]=255; p[3]=255; }
            if ((x==src.x && y==src.y) || (x==src.x+src.w-1 && y==src.y+src.h-1)) {
                p[0]=255; p[1]=255; p[2]=0; p[3]=0;
            }
            if (premultiplied && !p[3]) p[0]=p[1]=p[2]=0;
        }
        rmgui_fb_t cpu={64,56,f->rgba};
        rmgui_target_t target=rmgui_target_cpu(&cpu);
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){0,0,64,56},background);
        rmgui_fb_composite_to(&target,&source,src,dst,clip,dst,0,NULL,dst,0,white);
        sg_image image={0};
        sg_view view={0};
        rmgui_native_external_t external={0};
        if (external_source) {
            for (int y=0;y<19;++y) {
                memcpy(external_pixels+23*4*y,pixels+23*4*(up ? 18-y : y),23*4);
                if (premultiplied) for (int x=0;x<23;++x) for (int ch=0;ch<3;++ch) {
                    uint8_t *p=external_pixels+4*(23*y+x);
                    p[ch]=(uint8_t)(((unsigned)p[ch]*p[3]+127)/255);
                }
            }
            image=sg_make_image(&(sg_image_desc){.width=23,.height=19,.pixel_format=SG_PIXELFORMAT_RGBA8,
                .data={external_pixels,sizeof external_pixels}});
            view=sg_make_view(&(sg_view_desc){.texture.image=image});
            external=(rmgui_native_external_t){.binding={.source=&source,.image=image,.view=view,
                .width=23,.height=19,.v_up=up},
                .representation=premultiplied ? RMGUI_NATIVE_PREMULTIPLIED_RGBA : RMGUI_NATIVE_STRAIGHT_RGBA};
            image_external=&external;
        }
        int controls=test==0 && (mode==0 || mode==4);
        for (int control=0;control<=controls;++control) {
          for (int partial=0;partial<=(!control && test==10);++partial) {
            int fault=control ? (external_source ? NATIVE_FLIP_TEXTURE : NATIVE_SHIFT_UV) : -1;
            rmgui_rect_t sampled=src;
            if (fault==NATIVE_SHIFT_UV) ++sampled.x;
            if (external_source) external.binding.v_up=fault==NATIVE_FLIP_TEXTURE ? !up : up;
            rmgui_rect_t damage={dst.x+1,dst.y,dst.w-1,dst.h};
            image_damage=partial ? &damage : NULL;
            if (partial) f->meta.roi=(native_rect){damage.x,damage.y,damage.w,damage.h};
            target=record_begin(&image_record,64,56);
            rmgui_fb_t capture={23,19,captured};
            if (mode==6) {
                memset(captured,0xA7,sizeof captured);
                rmgui_fb_blit_to(&target,&source,0,0);
                rmgui_capture_to(&target,(rmgui_rect_t){0,0,23,19},&capture);
                image_capture=&capture;
            }
            rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){0,0,64,56},background);
            if (mode==5) {
                rmgui_target_t child=record_begin(&image_child,23,19);
                rmgui_fb_blit_to(&child,&source,0,0);
                CHECK(rmgui_fb_composite_stream_to(&target,&child,sampled,dst,clip,
                    dst,0,NULL,dst,0,white)==0);
            } else rmgui_fb_composite_to(&target,mode==6 ? &capture : &source,
                sampled,dst,clip,dst,0,NULL,dst,0,white);
            CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
            image_render(native,-1);
            image_capture=NULL; image_damage=NULL;
            if (mode==6) {
                CHECK(rmgui_native_stats(native).capture_copies==1);
                CHECK(rmgui_native_stats(native).readbacks==0);
                for (size_t i=0;i<sizeof captured;++i) CHECK(captured[i]==0xA7);
            }
            if (partial) {
                for (int y=damage.y;y<damage.y+damage.h;++y)
                    CHECK(memcmp(image_pixels+4*(64*y+damage.x),
                        full_pixels+4*(64*y+damage.x),(size_t)damage.w*4)==0);
                memset(partial_pixels,0,sizeof partial_pixels);
                for (int y=damage.y;y<damage.y+damage.h;++y)
                    memcpy(partial_pixels+4*(64*y+damage.x),
                        f->rgba+4*(64*y+damage.x),(size_t)damage.w*4);
            } else memcpy(full_pixels,image_pixels,sizeof full_pixels);
            native_image candidate={image_pixels,64,56,64*4};
            native_report report;
            native_image reference=partial ? (native_image){partial_pixels,64,56,64*4} : f->reference;
            int good=native_compare(NATIVE_COMPOSITE,reference,candidate,&f->meta,&report);
            if (control) {
                CHECK(!good);
                printf("PASS native-images filtered-footprint negative-control=%d rejected=%s value=%.9g limit=%.9g\n",
                    fault,report.failed_metric,report.failed_value,report.failed_threshold);
                continue;
            }
            if (!good) { native_report_print(stderr,NATIVE_COMPOSITE,&report); fputc('\n',stderr); ++image_failures; }
            if (external_source) CHECK(rmgui_native_stats(native).image_upload_bytes==0);
            printf("%s native-images filtered-footprint=%s source=%s v-up=%d ratio=%d/%d,%d/%d max=%.9g mae=%.9g partial=%d\n",
                good ? "PASS" : "FAIL",cases[test].name,
                mode==5 ? "substream" : mode==6 ? "capture" :
                external_source ? (premultiplied ? "external-premultiplied" : "external-straight") : "uploaded",
                up,src.w,dst.w,src.h,dst.h,report.interior_max,report.interior_mae,partial);
          }
        }
        image_external=NULL;
        if (external_source) { sg_destroy_view(view); sg_destroy_image(image); }
    }
}

static void image_uploaded_without_surfaces(const rmgui_native_desc_t *base)
{
    rmgui_native_pool_t images[]={{16,16,1}},empty[]={{0,0,0}};
    rmgui_native_desc_t desc=*base;
    desc.storage.instances=32; desc.storage.resources=4; desc.storage.upload_bytes=16384;
    desc.storage.atlas_width=desc.storage.atlas_height=8; desc.storage.glyphs=1;
    desc.storage.root_width=64; desc.storage.root_height=56;
    desc.storage.image_pools=images; desc.storage.image_pool_count=1;
    desc.storage.mask_pools=empty; desc.storage.mask_pool_count=1;
    desc.storage.surface_pools=empty; desc.storage.surface_pool_count=1;
    desc.vertices=64; desc.indices=96; desc.parameters=64;
    desc.runs=16; desc.passes=8; desc.dependencies=8;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    uint8_t pixels[16*16*4];
    rmgui_fb_t source={16,16,pixels};
    for (int y=0;y<16;++y) for (int x=0;x<16;++x) {
        uint32_t noise=(uint32_t)(x+16*y+1)*2654435761u;
        noise^=noise>>13; noise*=2246822519u; noise^=noise>>16;
        uint8_t *p=pixels+4*(16*y+x);
        p[0]=(noise&1) ? 255 : 0; p[1]=(noise&2) ? 255 : 0;
        p[2]=(noise&4) ? 255 : 0; p[3]=(uint8_t)(((noise>>3)%4)*85);
    }
    native_fixture *f=&image_fixture;
    memset(f,0,sizeof *f); f->scale=1; f->op=NATIVE_COMPOSITE;
    f->reference=(native_image){f->rgba,64,56,64*4};
    rmgui_rect_t src={0,0,16,16},dst={7,9,3,3},clip={0,0,64,56};
    f->meta.roi=(native_rect){dst.x,dst.y,dst.w,dst.h};
    rmgui_fb_t cpu={64,56,f->rgba};
    rmgui_target_t targets[]={rmgui_target_cpu(&cpu),record_begin(&image_record,64,56)};
    for (size_t t=0;t<2;++t) {
        rmgui_draw_fill_rect_to(&targets[t],clip,(rmgui_color_t){43,97,151,255});
        rmgui_fb_composite_to(&targets[t],&source,src,dst,clip,dst,0,NULL,dst,0,
            (rmgui_color_t){255,255,255,255});
    }
    CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
    image_render(native,-1);
    native_image candidate={image_pixels,64,56,64*4};
    native_report report;
    int good=native_compare(NATIVE_COMPOSITE,f->reference,candidate,&f->meta,&report);
    if (!good) { native_report_print(stderr,NATIVE_COMPOSITE,&report); fputc('\n',stderr); ++image_failures; }
    printf("%s native-images filtered-footprint=aligned-nonintegral source=uploaded ratio=16/3,16/3 surface-slots=0 max=%.9g mae=%.9g partial=0\n",
        good ? "PASS" : "FAIL",report.interior_max,report.interior_mae);
    rmgui_native_release(native);
}

static void image_area_quotient(const rmgui_native_desc_t *base)
{
    int limit=sg_query_limits().max_image_size_2d;
    if (limit<8193)
        fprintf(stderr,"native-images area-quotient prerequisite: max-image-size=%d, required=8193\n",limit);
    CHECK(limit>=8193);
    rmgui_native_pool_t images[]={{1,1,1}},surfaces[]={{4096,1,1},{1,4096,1}},empty[]={{0,0,0}};
    rmgui_native_desc_t desc=*base;
    desc.storage.instances=32; desc.storage.resources=4; desc.storage.upload_bytes=16384;
    desc.storage.atlas_width=desc.storage.atlas_height=8; desc.storage.glyphs=1;
    desc.storage.root_width=desc.storage.root_height=1;
    desc.storage.image_pools=images; desc.storage.image_pool_count=1;
    desc.storage.mask_pools=empty; desc.storage.mask_pool_count=1;
    desc.storage.surface_pools=surfaces; desc.storage.surface_pool_count=2;
    desc.vertices=64; desc.indices=96; desc.parameters=64;
    desc.runs=16; desc.passes=8; desc.dependencies=8;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    static uint8_t pixels[8193*4],external_pixels[sizeof pixels];
    for (int variant=0;variant<3;++variant) {
        int vertical=variant>0,up=variant==2,premultiplied=variant==2;
        rmgui_fb_t source={vertical ? 1 : 8193,vertical ? 8193 : 1,pixels};
        memset(pixels,0,sizeof pixels);
        const uint8_t last[][4]={{0,255,0,255},{255,0,0,vertical ? 85 : 255},{0,0,255,255}};
        memcpy(pixels+8190*4,last,sizeof last);
        for (int i=0;i<8193;++i) {
            uint8_t *p=external_pixels+4*i;
            memcpy(p,pixels+4*(up ? 8192-i : i),4);
            if (premultiplied) for (int ch=0;ch<3;++ch)
                p[ch]=(uint8_t)(((unsigned)p[ch]*p[3]+127)/255);
        }
        native_fixture *f=&image_fixture;
        memset(f,0,sizeof *f); f->scale=1; f->op=NATIVE_BLIT_FILTERED;
        f->reference=(native_image){f->rgba,1,1,4};
        f->meta.roi=(native_rect){0,0,1,1};
        /* The final footprint has exact integer overlap weights 1,4096,4096. */
        uint64_t alpha=0,color[3]={0,0,0};
        for (int i=0;i<3;++i) {
            uint64_t weighted=(uint64_t)(i ? 4096 : 1)*last[i][3];
            alpha+=weighted;
            for (int ch=0;ch<3;++ch) color[ch]+=weighted*last[i][ch];
        }
        for (int ch=0;ch<3;++ch)
            f->rgba[ch]=(uint8_t)((2*color[ch]+alpha)/(2*alpha));
        f->rgba[3]=(uint8_t)((2*alpha+8193)/(2*8193));
        sg_image image=sg_make_image(&(sg_image_desc){.width=source.width,.height=source.height,
            .pixel_format=SG_PIXELFORMAT_RGBA8,.data={external_pixels,sizeof external_pixels}});
        sg_view view=sg_make_view(&(sg_view_desc){.texture.image=image});
        rmgui_native_external_t external={.binding={.source=&source,.image=image,.view=view,
            .width=source.width,.height=source.height,.v_up=up},
            .representation=premultiplied ? RMGUI_NATIVE_PREMULTIPLIED_RGBA : RMGUI_NATIVE_STRAIGHT_RGBA};
        image_external=&external;
        rmgui_target_t target=record_begin(&image_record,1,1);
        rmgui_fb_blit_filtered_to(&target,&source,(rmgui_rect_t){0,0,source.width,source.height},
            vertical ? (rmgui_rect_t){0,-4095,1,4096} : (rmgui_rect_t){-4095,0,4096,1},
            (rmgui_rect_t){0,0,1,1});
        CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
        image_render(native,-1);
        native_image candidate={image_pixels,1,1,4};
        native_report report;
        int good=native_compare(NATIVE_BLIT_FILTERED,f->reference,candidate,&f->meta,&report);
        if (!good) { native_report_print(stderr,NATIVE_BLIT_FILTERED,&report); fputc('\n',stderr); ++image_failures; }
        CHECK(rmgui_native_stats(native).image_upload_bytes==0);
        CHECK(rmgui_native_stats(native).readbacks==0);
        printf("%s native-images area-quotient source=external-%s axis=%c v-up=%d alpha=%s ratio=8193/4096 index=4095 max=%.9g mae=%.9g\n",
            good ? "PASS" : "FAIL",premultiplied ? "premultiplied" : "straight",
            vertical ? 'y' : 'x',up,vertical ? "varying" : "opaque",report.interior_max,report.interior_mae);
        image_external=NULL; sg_destroy_view(view); sg_destroy_image(image);
    }
    rmgui_native_release(native);
}

static void image_sampler_order(rmgui_native_t *native)
{
    native_fixture *f=&image_fixture;
    const rmgui_rect_t destinations[]={{3,4,36,32},{20,12,34,34},{10,24,40,28}};
    for (int first=0;first<2;++first) for (int up=-1;up<2;++up) {
        memset(f,0,sizeof *f); f->scale=1; f->op=NATIVE_COMPOSITE;
        f->reference=(native_image){f->rgba,64,56,64*4};
        f->meta.roi=(native_rect){0,0,64,56};
        for (int y=0;y<18;++y) for (int x=0;x<18;++x) {
            uint8_t *p=image_source_pixels+4*(18*y+x);
            p[0]=(uint8_t)(((x+y)&1) ? 241 : 13);
            p[1]=(uint8_t)(y<9 ? 37 : 223);
            p[2]=(uint8_t)(x<9 ? 71 : 197); p[3]=255;
        }
        CHECK(rmgui_mask_alloc(&image_mask,8,8)==0);
        sg_image image={0};
        sg_view view={0};
        rmgui_native_external_t external={0};
        if (up>=0) {
            uint8_t pixels[18*18*4];
            for (int y=0;y<18;++y)
                memcpy(pixels+18*4*y,image_source_pixels+18*4*(up ? 17-y : y),18*4);
            image=sg_make_image(&(sg_image_desc){.width=18,.height=18,.pixel_format=SG_PIXELFORMAT_RGBA8,
                .data={pixels,sizeof pixels}});
            view=sg_make_view(&(sg_view_desc){.texture.image=image});
            external=(rmgui_native_external_t){.binding={.source=&image_source,.image=image,.view=view,
                .width=18,.height=18,.v_up=up},.representation=RMGUI_NATIVE_STRAIGHT_RGBA};
            image_external=&external;
        }
        CHECK(rmgui_mask_rounded_rect(&image_mask,2)==0);
        rmgui_fb_t cpu={64,56,f->rgba};
        rmgui_target_t targets[]={rmgui_target_cpu(&cpu),record_begin(&image_record,64,56)};
        for (unsigned t=0;t<2;++t) for (unsigned i=0;i<3;++i) {
            rmgui_rect_t dst=destinations[i],clip={5,6,53,45};
            rmgui_fb_composite_to(&targets[t],&image_source,(rmgui_rect_t){1,2,15,13},
                dst,clip,dst,5,&image_mask,dst,(first+(int)i)%2,
                (rmgui_color_t){255,255,255,181});
            rmgui_draw_fill_rect_to(&targets[t],(rmgui_rect_t){dst.x+4,dst.y+6,5,7},
                (rmgui_color_t){193,71,29,173});
        }
        CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
        image_render(native,-1);
        if (up>=0) {
            image_external=NULL;
            sg_destroy_view(view); sg_destroy_image(image);
        }
        native_image candidate={image_pixels,64,56,64*4};
        native_report report;
        int good=native_compare(NATIVE_COMPOSITE,f->reference,candidate,&f->meta,&report);
        if (!good) { native_report_print(stderr,NATIVE_COMPOSITE,&report); fputc('\n',stderr); ++image_failures; }
        CHECK(rmgui_native_stats(native).instances==6 && rmgui_native_stats(native).runs==3);
        printf("%s native-images alternating-sampler first-nearest=%d external-v-up=%d cropped rounded masked cheap-order\n",
            good ? "PASS" : "FAIL",first,up);
    }
}

static void image_adjacent_sources(const rmgui_native_desc_t *base)
{
    rmgui_native_pool_t pools[]={{32,32,2},{64,16,2}};
    rmgui_native_desc_t desc=*base;
    desc.storage.image_pools=pools; desc.storage.image_pool_count=2;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    uint8_t pixels[2][40*12*4];
    rmgui_fb_t sources[]={{18,18,pixels[0]},{40,12,pixels[1]}};
    const int origins[][2]={{3,4},{21,31}};
    const rmgui_draw_point_t points[]={{40*65536,3*65536},{59*65536,6*65536},
        {55*65536,22*65536},{33*65536,18*65536}};
    const rmgui_color_t ink={31,88,201,255};
    native_fixture *f=&image_fixture;
    for (size_t i=0;i<2;++i)
        for (int y=0;y<sources[i].height;++y) for (int x=0;x<sources[i].width;++x) {
            uint8_t *p=pixels[i]+4*(y*sources[i].width+x);
            p[0]=(uint8_t)(i ? 23+9*y : 200-5*x);
            p[1]=(uint8_t)(i ? 140+8*x : 30+6*y);
            p[2]=(uint8_t)(i ? 77 : 90+3*x);
            p[3]=255;
        }
    for (int between=0;between<2;++between) {
        memset(f,0,sizeof *f); f->scale=1; f->op=NATIVE_BLIT;
        f->reference=(native_image){f->rgba,64,56,64*4};
        rmgui_fb_t cpu={64,56,f->rgba};
        rmgui_target_t targets[]={rmgui_target_cpu(&cpu),record_begin(&image_record,64,56)};
        for (size_t t=0;t<2;++t) {
            rmgui_fb_blit_to(&targets[t],&sources[0],origins[0][0],origins[0][1]);
            if (between) rmgui_draw_aa_polygon_to(&targets[t],(rmgui_rect_t){0,0,64,56},
                points,4,ink,RMGUI_DRAW_MODE_OVER);
            rmgui_fb_blit_to(&targets[t],&sources[1],origins[1][0],origins[1][1]);
        }
        CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
        CHECK(image_record.stream.command_count==(size_t)(2+between));
        image_render(native,-1);
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        const rmgui__native_run_t *runs=native->writer.runs;
        size_t last=between ? 2 : 0;
        CHECK(stats.runs==last+1);
        CHECK(runs[0].key.program==RMGUI_NATIVE_PROGRAM_PAINT &&
            runs[last].key.program==RMGUI_NATIVE_PROGRAM_PAINT &&
            runs[0].key.blend==runs[last].key.blend);
        if (between) CHECK(runs[1].key.program!=RMGUI_NATIVE_PROGRAM_PAINT);
        else CHECK(runs[0].source_count==2);
        native_image candidate={image_pixels,64,56,64*4};
        for (size_t i=0;i<2;++i) {
            native_roi meta={.roi={origins[i][0],origins[i][1],sources[i].width,sources[i].height}};
            native_report report;
            int good=native_compare(NATIVE_BLIT,f->reference,candidate,&meta,&report);
            if (!good) { native_report_print(stderr,NATIVE_BLIT,&report); fputc('\n',stderr); ++image_failures; }
            printf("%s native-images adjacent-sources between=%d source=%zu max=%.9g mae=%.9g pipelines=%zu\n",
                good ? "PASS" : "FAIL",between,i,report.interior_max,report.interior_mae,stats.pipeline_changes);
        }
    }
    rmgui_native_release(native);
}

static void image_child_composite(rmgui_native_t *native)
{
    native_fixture *f=&image_fixture;
    memset(f,0,sizeof *f); f->scale=1; f->op=NATIVE_COMPOSITE;
    f->reference=(native_image){f->rgba,64,56,64*4};
    f->meta.roi=(native_rect){0,0,64,56};
    uint8_t child_pixels[16*16*4]={0};
    rmgui_fb_t source={16,16,child_pixels},destination={64,56,f->rgba};
    rmgui_draw_fill_rect(&source,(rmgui_rect_t){0,0,16,16},(rmgui_color_t){213,31,177,211});
    rmgui_target_t cpu=rmgui_target_cpu(&destination);
    rmgui_rect_t rect={4,5,24,24};
    rmgui_fb_composite_to(&cpu,&source,(rmgui_rect_t){0,0,16,16},rect,rect,rect,
        0,NULL,rect,1,(rmgui_color_t){255,255,255,255});
    rmgui_target_t child=record_begin(&image_child,16,16);
    rmgui_draw_fill_rect_to(&child,(rmgui_rect_t){0,0,16,16},(rmgui_color_t){213,31,177,211});
    rmgui_target_t parent=record_begin(&image_record,64,56);
    CHECK(rmgui_fb_composite_stream_to(&parent,&child,(rmgui_rect_t){0,0,16,16},rect,
        rect,rect,0,NULL,rect,1,(rmgui_color_t){255,255,255,255})==0);
    CHECK(rmgui_target_finish(&image_record.stream)==RMGUI_TARGET_OK);
    image_render(native,-1);
    native_image candidate={image_pixels,64,56,64*4};
    native_report report;
    CHECK(native_compare(NATIVE_COMPOSITE,f->reference,candidate,&f->meta,&report));
    CHECK(rmgui_native_stats(native).layers_rendered==1);
    CHECK(rmgui_native_stats(native).root_copies==0);
    CHECK(image_record.stream.phase==2 && image_child.stream.phase==2);
    puts("PASS native-images isolated-child COMPOSITE transparent isolation and straight-source semantics");
}

int main(void)
{
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,.begin_pass=trace_pass});
    rmgui_native_pool_t images[]={{32,32,4}},masks[]={{64,64,2}},surfaces[]={{128,128,4}};
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=64,.upload_bytes=1024*1024,
        .atlas_width=128,.atlas_height=128,.glyphs=16,.resource_width=128,.resource_height=128,
        .image_pools=images,.image_pool_count=1,.surface_pools=surfaces,.surface_pool_count=1},
        .vertices=1024,.indices=2048,.parameters=2048,.runs=128,.passes=32,.dependencies=32};
    desc.storage.mask_pools=masks; desc.storage.mask_pool_count=1;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    image_multiple_filtered(native);
    image_filtered_footprints(native);
    image_sampler_order(native);
    image_matrix(native); image_controls(native); image_skins(native); image_custom(native); image_child_composite(native);
    rmgui_native_release(native);
    image_adjacent_sources(&desc);
    image_uploaded_without_surfaces(&desc);
    image_area_quotient(&desc);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-images software measured frames=%zu instances=%zu draws=%zu passes=%zu metric-failures=%zu\n",
        image_failures ? "FAIL" : "PASS",image_frames,image_instances,image_draws,image_frames,image_failures);
    sg_shutdown(); context_close(); return image_failures ? 1 : 0;
}
