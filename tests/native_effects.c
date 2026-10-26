#define main rmgui_exact_effect_fixture_main
#include "gpu_replay.c"
#undef main
#include "native_gpu.h"
#include "target_native_effects.h"
#include "native_fixtures.c"

static native_fixture effect_fixture;
static recording effect_record, effect_child, effect_nested[32];
static uint8_t effect_pixels[BYTES], effect_bottom[BYTES], effect_saved[BYTES];
static uint8_t effect_coverage[PIXELS], effect_child_pixels[32][BYTES];
static uint8_t effect_source_pixels[BYTES], effect_cpu_scratch[BYTES*24];
static uint8_t effect_capture_pixels[16*16*4], effect_capture_expected[16*16*4];
static rmgui_fb_t effect_source, effect_capture={16,16,effect_capture_pixels};
static rmgui_mask_t effect_mask;
static GLuint effect_readback_fbo;
static size_t effect_readback_calls, effect_frames, effect_cases, effect_controls, effect_failures;
static size_t effect_frame_passes;
static int effect_standalone, effect_gpu_only, effect_cancel;
static const rmgui_native_external_t *effect_external;
static rmgui_native_stats_t effect_stats;

static rmgui_replay_result_t effect_readback(void *user, sg_image image,
    rmgui_rect_t region, void *pixels, size_t stride)
{
    (void)user;
    ++effect_readback_calls;
    CHECK(region.w>0 && region.h>0 && (size_t)region.w*(size_t)region.h<=PIXELS);
    sg_gl_image_info info=sg_gl_query_image_info(image);
    sg_image_desc desc=sg_query_image_desc(image);
    GLint previous;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING,&previous);
    glBindFramebuffer(GL_FRAMEBUFFER,effect_readback_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,
        info.tex[info.active_slot],0);
    CHECK(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(region.x,desc.height-region.y-region.h,region.w,region.h,
        GL_RGBA,GL_UNSIGNED_BYTE,effect_bottom);
    for (int y=0;y<region.h;++y)
        memcpy((uint8_t *)pixels+(size_t)y*stride,
            effect_bottom+(size_t)(region.h-1-y)*(size_t)region.w*4,(size_t)region.w*4);
    glBindFramebuffer(GL_FRAMEBUFFER,(GLuint)previous);
    sg_reset_state_cache();
    return RMGUI_REPLAY_OK;
}

static int effect_sentinel(void)
{
    for (size_t i=0;i<sizeof effect_capture_pixels;++i)
        if (effect_capture_pixels[i]!=0xA7) return 0;
    return 1;
}

static void effect_render(rmgui_native_t *native)
{
    native_fixture *f=&effect_fixture;
    int width=f->reference.width,height=f->reference.height;
    size_t row=(size_t)width*4, bytes=row*(size_t)height;
    sg_image output=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=output});
    sg_image initial={0}; sg_view initial_view={0};
    if (f->opaque && !effect_standalone) {
        initial=sg_make_image(&(sg_image_desc){.width=width,.height=height,
            .pixel_format=SG_PIXELFORMAT_RGBA8,.data.mip_levels[0]={f->initial,bytes}});
        initial_view=sg_make_view(&(sg_view_desc){.texture.image=initial});
    }
    rmgui_rect_t damage=fixture_clip(f,-1);
    const rmgui_fb_t *gpu_only[]={&effect_capture};
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=f->variant==2 ? &damage : NULL,.initial=initial,.initial_view=initial_view,
        .transparent_initial=!f->opaque || effect_standalone,
        .gpu_only_captures=effect_gpu_only ? gpu_only : NULL,
        .gpu_only_capture_count=effect_gpu_only ? 1 : 0,
        .external_resources=effect_external,.external_resource_count=effect_external ? 1 : 0};
    size_t before=traced_passes, readbacks=effect_readback_calls;
#ifdef REPLAY_WRAP_ALLOC
    consume_allocation_guard=1;
#endif
    rmgui_replay_result_t result=rmgui_native_prepare(native,&effect_record.stream,&frame);
    if (result!=RMGUI_REPLAY_OK) {
        rmgui_replay_status_t status=rmgui_native_status(native);
        fprintf(stderr,"native-effects prepare result=%d op=%u command=%zu capacity=%d\n",
            result,status.opcode,status.command_index,status.capacity);
    }
    CHECK(result==RMGUI_REPLAY_OK);
    if (f->op==NATIVE_CAPTURE) CHECK(effect_sentinel());
    if (effect_cancel) {
        rmgui_native_stats_t committed=rmgui_native_stats(native);
        rmgui_native_cancel(native);
        rmgui_native_stats_t cancelled=rmgui_native_stats(native);
        CHECK(effect_sentinel() && memcmp(&committed,&cancelled,sizeof committed)==0);
    } else {
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
            .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
        if (f->opaque && !effect_standalone)
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                const uint8_t *p=f->initial+row*(size_t)y+4*(size_t)x;
                sg_apply_scissor_rect(x,y,1,1,true);
                glClearColor(p[0]/255.0f,p[1]/255.0f,p[2]/255.0f,p[3]/255.0f);
                glClear(GL_COLOR_BUFFER_BIT);
            }
        CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_OK);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,effect_bottom);
        sg_end_pass();
        for (int y=0;y<height;++y)
            memcpy(effect_pixels+row*(size_t)y,effect_bottom+row*(size_t)(height-1-y),row);
        effect_stats=rmgui_native_stats(native);
        CHECK(effect_stats.allocations==0 && effect_stats.recreations==0 && effect_stats.cpu_fallbacks==0);
        if (effect_gpu_only) CHECK(effect_readback_calls==readbacks && effect_stats.readbacks==0);
    }
#ifdef REPLAY_WRAP_ALLOC
    consume_allocation_guard=0;
#endif
    effect_frame_passes=traced_passes-before;
    ++effect_frames;
    sg_commit();
    if (initial_view.id) sg_destroy_view(initial_view);
    if (initial.id) sg_destroy_image(initial);
    sg_destroy_view(attachment); sg_destroy_image(output);
}

static int effect_compare(native_report *report)
{
    native_fixture *f=&effect_fixture;
    native_image candidate={effect_pixels,f->reference.width,f->reference.height,f->reference.stride};
    native_roi meta=f->meta;
    meta.candidate_coverage=effect_coverage;
    return native_compare(f->op,f->reference,candidate,&meta,report);
}

static void effect_result(const char *name, int negative)
{
    native_report report;
    int accepted=effect_compare(&report), good=negative ? !accepted : accepted;
    if (!good) {
        native_report_print(stderr,effect_fixture.op,&report); fputc('\n',stderr);
        ++effect_failures;
    }
    if (negative) ++effect_controls; else ++effect_cases;
    printf("%s native-effects case=%s class=%s scale=%d opaque=%d variant=%d negative=%d metric=%s value=%.9g limit=%.9g\n",
        good ? "PASS" : "FAIL",name,native_tolerances[effect_fixture.op].name,
        effect_fixture.scale,effect_fixture.opaque,effect_fixture.variant,negative,
        report.failed_metric ? report.failed_metric : "none",report.failed_value,report.failed_threshold);
}

static void effect_resources(void)
{
    native_fixture *f=&effect_fixture;
    effect_source=(rmgui_fb_t){18,18,effect_source_pixels};
    for (int y=0;y<18;++y) for (int x=0;x<18;++x) {
        uint8_t *p=effect_source_pixels+4*(y*18+x);
        p[0]=(uint8_t)(((x+y)&1) ? 241 : 13); p[1]=(uint8_t)(y<9 ? 37 : 223);
        p[2]=(uint8_t)(x<9 ? 71 : 197); p[3]=(uint8_t)((x%5==0 || y%7==0) ? 83 : 255);
        if (f->op==NATIVE_BACKDROP_TILE)
            for (int c=0;c<3;++c) p[c]=(uint8_t)((p[c]*p[3]+127)/255);
    }
    if (f->op==NATIVE_EMBOSS || f->op==NATIVE_MASK_FILL || f->op==NATIVE_BACKDROP_TILE) {
        CHECK(rmgui_mask_alloc(&effect_mask,32*f->scale,28*f->scale)==0);
        CHECK(rmgui_mask_rounded_rect(&effect_mask,9*f->scale)==0);
    }
}

static void effect_inventory_record(int fault)
{
    native_fixture *f=&effect_fixture;
    rmgui_target_t target=record_begin(&effect_record,f->reference.width,f->reference.height);
    CHECK(scene(f,fault,effect_standalone,&target,&effect_child,NULL,
        &effect_source,&effect_mask,NULL,&effect_capture));
    rmgui_rect_t clip=fixture_clip(f,fault);
    for (size_t i=0;i<effect_record.stream.command_count;++i)
        effect_record.commands[i].clip=rmgui_rect_intersect(effect_record.commands[i].clip,clip);
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    memset(effect_capture_pixels,0xA7,sizeof effect_capture_pixels);
}

static void effect_inventory_frame(rmgui_native_t *native,int fault)
{
    effect_inventory_record(fault); effect_render(native);
    memcpy(effect_saved,effect_pixels,sizeof effect_saved);
    effect_standalone=1;
    effect_inventory_record(fault); effect_render(native);
    effect_standalone=0;
    for (int i=0;i<effect_fixture.reference.width*effect_fixture.reference.height;++i)
        effect_coverage[i]=effect_pixels[4*i+3];
    memcpy(effect_pixels,effect_saved,sizeof effect_saved);
}

static void effect_particle_edges(void)
{
    native_fixture *f=&effect_fixture;
    if (f->op!=NATIVE_PARTICLES) return;
    int s=f->scale,width=f->reference.width,height=f->reference.height;
    int64_t back_x=((int64_t)73*s*Q*137+500)/1000;
    int64_t back_y=((int64_t)37*s*Q*137+500)/1000;
    double x0=30*s+.5,y0=27*s+.5;
    double x1=floor((double)((int64_t)30*s*Q-back_x)/Q)+.5;
    double y1=floor((double)((int64_t)27*s*Q-back_y)/Q)+.5;
    double dx=x1-x0,dy=y1-y0,den=dx*dx+dy*dy;
    rmgui_rect_t clip=fixture_clip(f,-1);
    native_rect roi=f->meta.roi;
    rmgui_rect_t expanded=rmgui_rect_intersect(clip,
        (rmgui_rect_t){roi.x-1,roi.y-1,roi.w+2,roi.h+2});
    f->meta.roi=(native_rect){expanded.x,expanded.y,expanded.w,expanded.h};
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        if (!contains(clip,x,y)) continue;
        double position=den>0 ? ((x+.5-x0)*dx+(y+.5-y0)*dy)/den : 0;
        if (position<0) position=0;
        if (position>1) position=1;
        if (hypot(x+.5-x0-dx*position,y+.5-y0-dy*position)<=1.5)
            f->regions[y*width+x]|=NATIVE_REGION_EDGE;
    }
}

static void effect_inventory(rmgui_native_t *native)
{
    const native_class ops[]={NATIVE_LAYER,NATIVE_GLOW_ROUNDED,NATIVE_FRAME_SHADOW,
        NATIVE_LAYER_SHADOW,NATIVE_BACKDROP_TILE,NATIVE_EMBOSS,NATIVE_PARTICLES,
        NATIVE_MASK_FILL,NATIVE_INVERT,NATIVE_CAPTURE};
    for (size_t op=0;op<sizeof ops/sizeof ops[0];++op)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<3;++variant) {
                CHECK(native_fixture_build(&effect_fixture,ops[op],scale,opaque,variant));
                effect_particle_edges();
                effect_resources(); effect_gpu_only=ops[op]==NATIVE_CAPTURE;
                effect_inventory_frame(native,-1);
                if (ops[op]==NATIVE_PARTICLES) CHECK(effect_stats.instances==3);
                CHECK(effect_stats.readbacks==0);
                if (ops[op]!=NATIVE_CAPTURE) CHECK(effect_stats.root_copies==0);
                else CHECK(effect_stats.capture_copies==1 && effect_sentinel());
                effect_result("inventory",0);
                rmgui_mask_free(&effect_mask);
            }
    effect_gpu_only=0;
    CHECK(native_fixture_build(&effect_fixture,NATIVE_LAYER,1,0,0));
    effect_resources(); effect_inventory_frame(native,NATIVE_OMIT_ISOLATION);
    effect_result("omit-opacity-isolation",1);
    CHECK(effect_stats.root_copies==0);
    rmgui_mask_free(&effect_mask);
}

static void effect_custom_begin(native_class op,int scale,int opaque,int variant)
{
    native_fixture *f=&effect_fixture;
    memset(f,0,sizeof *f);
    f->op=op; f->scale=scale; f->opaque=opaque; f->variant=variant;
    f->reference=(native_image){f->rgba,64*scale,56*scale,(size_t)64*scale*4};
    if (opaque) for (int i=0;i<f->reference.width*f->reference.height;++i) {
        f->initial[4*i]=23; f->initial[4*i+1]=37; f->initial[4*i+2]=61; f->initial[4*i+3]=255;
    }
}

static void effect_custom_metadata(rmgui_rect_t roi,int exact)
{
    native_fixture *f=&effect_fixture;
    rmgui_rect_t clip=fixture_clip(f,-1);
    int width=f->reference.width,height=f->reference.height;
    f->meta=(native_roi){.roi={roi.x,roi.y,roi.w,roi.h},.regions=f->regions,
        .reference_coverage=f->coverage};
    for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
        size_t p=(size_t)y*(size_t)width+(size_t)x;
        unsigned flags=0;
        if (!contains(clip,x,y)) flags|=NATIVE_REGION_UNTOUCHED;
        if (exact) flags|=NATIVE_REGION_UNTOUCHED;
        if (native_tolerances[f->op].policy==NATIVE_EFFECT && contains(roi,x,y)) {
            flags|=NATIVE_REGION_EFFECT;
            if (f->coverage[p]) flags|=NATIVE_REGION_SUPPORT;
        }
        f->regions[p]=(uint8_t)flags;
    }
}

/* CPU and recorder execute the same scene; only the manufactured wrong stream differs. */
typedef void (*effect_paint_fn)(rmgui_target_t *,int);

static void effect_restore_clip(uint8_t *pixels,int standalone)
{
    native_fixture *f=&effect_fixture;
    rmgui_rect_t clip=fixture_clip(f,-1);
    for (int y=0;y<f->reference.height;++y) for (int x=0;x<f->reference.width;++x)
        if (!contains(clip,x,y)) {
            size_t p=4*((size_t)y*(size_t)f->reference.width+(size_t)x);
            if (standalone) memset(pixels+p,0,4); else memcpy(pixels+p,f->initial+p,4);
        }
}

static void effect_custom_reference(effect_paint_fn paint,rmgui_rect_t roi,int exact)
{
    native_fixture *f=&effect_fixture;
    int width=f->reference.width,height=f->reference.height;
    size_t bytes=f->reference.stride*(size_t)height;
    rmgui_fb_t fb={width,height,f->rgba};
    memcpy(f->rgba,f->initial,bytes);
    rmgui_target_t target=rmgui_target_cpu(&fb);
    paint(&target,-1);
    effect_restore_clip(f->rgba,0);
    memset(effect_saved,0,bytes); fb.pixels=effect_saved; target=rmgui_target_cpu(&fb);
    effect_standalone=1; paint(&target,-1); effect_standalone=0;
    effect_restore_clip(effect_saved,1);
    for (int i=0;i<width*height;++i) f->coverage[i]=effect_saved[4*i+3];
    rmgui_target_t recorded=record_begin(&effect_record,width,height);
    paint(&recorded,-1);
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    memcpy(effect_saved,f->initial,bytes); fb.pixels=effect_saved;
    CHECK(rmgui_target_submit(&effect_record.stream,&fb,effect_cpu_scratch,
        sizeof effect_cpu_scratch)==RMGUI_TARGET_OK);
    effect_restore_clip(effect_saved,0);
    CHECK(memcmp(effect_saved,f->rgba,bytes)==0);
    effect_custom_metadata(roi,exact);
}

static void effect_custom_frame(rmgui_native_t *native,effect_paint_fn paint,int fault)
{
    native_fixture *f=&effect_fixture;
    rmgui_target_t recorded=record_begin(&effect_record,f->reference.width,f->reference.height);
    paint(&recorded,fault);
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    effect_render(native);
    memcpy(effect_saved,effect_pixels,sizeof effect_saved);
    effect_standalone=1;
    recorded=record_begin(&effect_record,f->reference.width,f->reference.height);
    paint(&recorded,fault);
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    effect_render(native); effect_standalone=0;
    for (int i=0;i<f->reference.width*f->reference.height;++i)
        effect_coverage[i]=effect_pixels[4*i+3];
    memcpy(effect_pixels,effect_saved,sizeof effect_saved);
}

static void effect_child_composite(rmgui_target_t *parent,int fault)
{
    (void)fault;
    native_fixture *f=&effect_fixture;
    int s=f->scale;
    rmgui_rect_t clip=fixture_clip(f,-1),dst={16*s,13*s,32*s,28*s};
    rmgui_fb_t fb={32*s,28*s,effect_child_pixels[0]};
    memset(fb.pixels,0,(size_t)fb.width*(size_t)fb.height*4);
    rmgui_target_t child=parent->kind==RMGUI_TARGET_CPU ? rmgui_target_cpu(&fb) :
        record_begin(&effect_child,fb.width,fb.height);
    child_paint(&child,s,0,255);
    CHECK(rmgui_fb_composite_stream_to(parent,&child,(rmgui_rect_t){0,0,fb.width,fb.height},
        dst,clip,dst,0,NULL,dst,1,(rmgui_color_t){231,197,255,137})==0);
}

static void effect_masked_tile(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_rect_t rect={8*effect_fixture.scale,8*effect_fixture.scale,
        46*effect_fixture.scale,38*effect_fixture.scale};
    rmgui_rect_t clipped=rmgui_rect_intersect(rect,fixture_clip(&effect_fixture,-1));
    rmgui_backdrop_tile_shaped_to(target,rect,&effect_source,-3,5,&effect_mask,RMGUI_DRAW_MODE_ADD);
    if (target->kind==RMGUI_TARGET_RECORD)
        effect_record.commands[effect_record.stream.command_count-1].clip=clipped;
}

static void effect_nested_paint(rmgui_target_t *root,int fault)
{
    (void)fault;
    rmgui_target_t targets[32]; rmgui_fb_t buffers[32];
    targets[0]=*root;
    for (int i=1;i<32;++i) {
        buffers[i]=(rmgui_fb_t){32,28,effect_child_pixels[i]};
        memset(buffers[i].pixels,0,32u*28u*4u);
        targets[i]=root->kind==RMGUI_TARGET_CPU ? rmgui_target_cpu(&buffers[i]) :
            record_begin(&effect_nested[i],32,28);
    }
    child_paint(&targets[31],1,0,255);
    for (int i=31;i>0;--i) {
        rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
        transform.opacity=i==1 ? 137 : 255;
        transform.filter=RMGUI_LAYER_FILTER_NEAREST;
        rmgui_rect_t dst=i==1 ? (rmgui_rect_t){16,13,32,28} : (rmgui_rect_t){0,0,32,28};
        rmgui_rect_t clip=i==1 ? fixture_clip(&effect_fixture,-1) : (rmgui_rect_t){0,0,32,28};
        CHECK(rmgui_layer_composite_to(&targets[i-1],&targets[i],dst,clip,&transform,NULL)==0);
    }
}

static void effect_isolation(rmgui_native_t *native)
{
    for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
        for (int variant=0;variant<3;++variant) {
            effect_custom_begin(NATIVE_COMPOSITE,scale,opaque,variant);
            effect_custom_reference(effect_child_composite,fixture_clip(&effect_fixture,-1),0);
            effect_custom_frame(native,effect_child_composite,-1);
            CHECK(effect_stats.layers_rendered==1 && effect_stats.root_copies==0 && effect_stats.readbacks==0);
            effect_result("isolated-child-composite",0);
            effect_custom_begin(NATIVE_BACKDROP_TILE,scale,opaque,variant); effect_resources();
            effect_custom_reference(effect_masked_tile,fixture_clip(&effect_fixture,-1),0);
            effect_custom_frame(native,effect_masked_tile,-1);
            CHECK(effect_stats.root_copies==0 && effect_stats.readbacks==0);
            effect_result("masked-additive-backdrop-tile",0); rmgui_mask_free(&effect_mask);
        }
    for (int opaque=0;opaque<=1;++opaque) for (int variant=0;variant<3;++variant) {
        effect_custom_begin(NATIVE_LAYER,1,opaque,variant);
        effect_custom_reference(effect_nested_paint,fixture_clip(&effect_fixture,-1),0);
        effect_custom_frame(native,effect_nested_paint,-1);
        CHECK(effect_stats.layers_rendered==31 && effect_stats.root_copies==0 && effect_stats.readbacks==0);
        effect_result("nested32-isolated-scopes",0);
    }
}

static float effect_sigma;
static int effect_blur_child;

static rmgui_rect_t effect_blur_roi(void)
{
    int s=effect_fixture.scale;
    return (rmgui_rect_t){16*s,12*s,32*s,28*s};
}

static void effect_blur_paint(rmgui_target_t *target,int fault)
{
    native_fixture *f=&effect_fixture;
    rmgui_rect_t roi=effect_blur_roi(),clip=fixture_clip(f,-1);
    int s=f->scale;
    rmgui_rect_t ink={27*s,21*s,10*s,10*s};
    rmgui_blur_desc_t desc={.source_rect=roi,.rect=roi,.clip=clip,.mask=roi,
        .shape_rect=roi,.sigma=effect_sigma,.tint={255,255,255,255}};
    if (fault==NATIVE_OMIT_APRON) desc.clip=rmgui_rect_intersect(clip,ink);
    if (f->op==NATIVE_BACKDROP_BLUR) {
        rmgui_fb_fill_rect_to(target,rmgui_rect_intersect(roi,clip),(rmgui_color_t){17,43,139,255});
        if (fault!=NATIVE_WRONG_EPOCH)
            rmgui_fb_fill_rect_to(target,rmgui_rect_intersect(ink,clip),(rmgui_color_t){251,193,19,255});
        CHECK(rmgui_backdrop_blur_to(target,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
        if (fault==NATIVE_WRONG_EPOCH)
            rmgui_fb_fill_rect_to(target,rmgui_rect_intersect(ink,clip),(rmgui_color_t){251,193,19,255});
    } else {
        rmgui_composite_source_t source_desc={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_source};
        rmgui_target_t child; rmgui_fb_t fb={f->reference.width,f->reference.height,effect_child_pixels[0]};
        if (effect_blur_child) {
            memset(fb.pixels,0,(size_t)fb.width*(size_t)fb.height*4);
            child=target->kind==RMGUI_TARGET_CPU ? rmgui_target_cpu(&fb) : record_begin(&effect_child,fb.width,fb.height);
            rmgui_fb_blit_to(&child,&effect_source,0,0);
            source_desc.kind=RMGUI_COMPOSITE_SUBSTREAM; source_desc.value.stream=&child;
        }
        CHECK(rmgui_image_blur_to(target,&source_desc,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
    }
}

static void effect_blur_source(void)
{
    native_fixture *f=&effect_fixture;
    effect_source=(rmgui_fb_t){f->reference.width,f->reference.height,effect_source_pixels};
    memset(effect_source_pixels,0,sizeof effect_source_pixels);
    rmgui_target_t target=rmgui_target_cpu(&effect_source);
    int s=f->scale;
    if (effect_sigma==0) {
        rmgui_fb_fill_rect_to(&target,effect_blur_roi(),(rmgui_color_t){219,53,151,255});
    } else {
        /* Saturated hidden green must not contaminate the premultiplied fringe. */
        for (int i=0;i<effect_source.width*effect_source.height;++i) effect_source_pixels[4*i+1]=255;
        rmgui_fb_fill_rect_to(&target,(rmgui_rect_t){27*s,21*s,10*s,10*s},(rmgui_color_t){239,17,151,223});
    }
}

static void effect_blur_budget(void)
{
    size_t area=(size_t)effect_blur_roi().w*(size_t)effect_blur_roi().h;
    if (effect_sigma==0) {
        CHECK(effect_stats.blur_chains==0 && effect_stats.blur_taps==0);
        CHECK(effect_frame_passes<=5+(size_t)effect_blur_child);
    } else {
        size_t levels=effect_sigma<=4 ? 0 : effect_sigma<=12 ? 1 : 2;
        CHECK(effect_stats.blur_chains==1 && effect_stats.blur_levels==levels);
        CHECK(effect_stats.blur_taps<=18 && effect_stats.blur_taps>0);
        CHECK(effect_stats.blur_working_pixels>0 && effect_stats.dependency_pixels>=area);
        CHECK(effect_frame_passes<=8+levels+(size_t)effect_blur_child);
    }
    CHECK(effect_stats.readbacks==0);
    if (effect_fixture.op==NATIVE_BACKDROP_BLUR)
        CHECK(effect_stats.root_copies==1 && effect_stats.copied_pixels==area);
    else CHECK(effect_stats.root_copies==0 && effect_stats.copied_pixels==0);
}

static void effect_blurs(rmgui_native_t *native)
{
    const float sigmas[]={0,2,6,14};
    const native_class ops[]={NATIVE_IMAGE_BLUR,NATIVE_BACKDROP_BLUR};
    for (size_t op=0;op<2;++op) for (size_t sigma=0;sigma<4;++sigma)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<3;++variant) {
                effect_custom_begin(ops[op],scale,opaque,variant);
                effect_sigma=sigmas[sigma]; effect_blur_source();
                effect_custom_reference(effect_blur_paint,effect_blur_roi(),effect_sigma==0);
                effect_custom_frame(native,effect_blur_paint,-1); effect_blur_budget();
                effect_result("gaussian-full-half-quarter-zero",0);
            }
    effect_custom_begin(NATIVE_IMAGE_BLUR,1,0,0); effect_sigma=2; effect_blur_source();
    effect_custom_reference(effect_blur_paint,effect_blur_roi(),0);
    effect_custom_frame(native,effect_blur_paint,NATIVE_OMIT_APRON);
    effect_result("omitted-halo-apron",1);
    effect_custom_begin(NATIVE_BACKDROP_BLUR,1,0,0); effect_blur_source();
    effect_custom_reference(effect_blur_paint,effect_blur_roi(),0);
    effect_custom_frame(native,effect_blur_paint,NATIVE_WRONG_EPOCH);
    effect_result("wrong-backdrop-epoch",1);
    effect_custom_begin(NATIVE_IMAGE_BLUR,1,0,0); effect_sigma=6; effect_blur_source(); effect_blur_child=1;
    effect_custom_reference(effect_blur_paint,effect_blur_roi(),0);
    effect_custom_frame(native,effect_blur_paint,-1); effect_blur_budget();
    CHECK(effect_stats.layers_rendered==1); effect_result("isolated-image-blur-source",0);
    effect_blur_child=0;
}

static void effect_capture_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_rect_t roi={-2,-3,16,16};
    rmgui_fb_fill_rect_to(target,(rmgui_rect_t){0,0,24,24},(rmgui_color_t){239,17,37,191});
    rmgui_capture_to(target,roi,&effect_capture);
    rmgui_fb_fill_rect_to(target,(rmgui_rect_t){0,0,24,24},(rmgui_color_t){11,29,251,223});
    rmgui_fb_blit_to(target,&effect_capture,32,28);
}

static void effect_captures(rmgui_native_t *native)
{
    for (int opaque=0;opaque<=1;++opaque) {
        effect_custom_begin(NATIVE_CAPTURE,1,opaque,0);
        effect_custom_reference(effect_capture_paint,(rmgui_rect_t){0,0,64,56},1);
        /* The CPU recording oracle publishes the ordered snapshot. */
        memcpy(effect_capture_expected,effect_capture_pixels,sizeof effect_capture_expected);
        for (int mode=0;mode<3;++mode) {
            effect_gpu_only=mode==0; effect_cancel=mode==2;
            rmgui_target_t recorded=record_begin(&effect_record,64,56);
            effect_capture_paint(&recorded,-1);
            CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
            memset(effect_capture_pixels,0xA7,sizeof effect_capture_pixels);
            size_t readbacks=effect_readback_calls;
            effect_render(native);
            if (mode==1) {
                CHECK(memcmp(effect_capture_pixels,effect_capture_expected,sizeof effect_capture_pixels)==0);
                CHECK(effect_readback_calls==readbacks+1 && effect_stats.readbacks==1);
                CHECK(effect_stats.readback_bytes==sizeof effect_capture_pixels);
            } else CHECK(effect_sentinel());
            if (mode!=2) {
                for (int i=0;i<64*56;++i) effect_coverage[i]=effect_fixture.coverage[i];
                CHECK(effect_stats.capture_copies==1);
                effect_result(mode ? "cpu-capture-publication-order-oob-alpha" : "gpu-only-capture-order-zero-readback",0);
            } else {
                ++effect_cases;
                puts("PASS native-effects case=cancel-cpu-capture-untouched");
            }
        }
    }
    effect_gpu_only=0; effect_cancel=0;
}

static void effect_external_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_fb_blit_filtered_to(target,&effect_source,(rmgui_rect_t){0,0,32,32},
        (rmgui_rect_t){19,17,6,6},(rmgui_rect_t){0,0,64,56});
}

static void effect_external_minification(rmgui_native_t *native)
{
    uint8_t external_pixels[32*32*4];
    effect_custom_begin(NATIVE_BLIT_FILTERED,1,0,0);
    effect_source=(rmgui_fb_t){32,32,effect_source_pixels};
    for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
        uint8_t *p=effect_source_pixels+4*(y*32+x);
        p[0]=(uint8_t)(73+3*x); p[1]=(uint8_t)(37+2*y); p[2]=191;
        p[3]=(uint8_t)(137+2*x);
    }
    effect_custom_reference(effect_external_paint,(rmgui_rect_t){19,17,6,6},0);
    for (int representation=0;representation<2;++representation) for (int up=0;up<2;++up) {
        for (int y=0;y<32;++y) for (int x=0;x<32;++x) {
            const uint8_t *src=effect_source_pixels+4*((up ? 31-y : y)*32+x);
            uint8_t *dst=external_pixels+4*(y*32+x); memcpy(dst,src,4);
            if (representation) for (int c=0;c<3;++c) dst[c]=(uint8_t)((src[c]*src[3]+127)/255);
        }
        sg_image image=sg_make_image(&(sg_image_desc){.width=32,.height=32,.pixel_format=SG_PIXELFORMAT_RGBA8,
            .data.mip_levels[0]={external_pixels,sizeof external_pixels}});
        sg_view view=sg_make_view(&(sg_view_desc){.texture.image=image});
        rmgui_native_external_t external={.binding={.source=&effect_source,.image=image,.view=view,
            .width=32,.height=32,.v_up=up},.representation=representation ?
                RMGUI_NATIVE_PREMULTIPLIED_RGBA : RMGUI_NATIVE_STRAIGHT_RGBA};
        effect_external=&external;
        effect_custom_frame(native,effect_external_paint,-1);
        CHECK(effect_stats.image_upload_bytes==0 && effect_stats.root_copies==0 && effect_stats.readbacks==0);
        effect_result("external-filtered-over-2x-reduction",0);
        effect_external=NULL; sg_destroy_view(view); sg_destroy_image(image);
    }
}

static void effect_exact_blur_refusals(const rmgui_replay_desc_t *storage)
{
    rmgui_replay_t *exact=NULL;
    CHECK(rmgui_replay_create(&exact,storage)==RMGUI_REPLAY_OK);
    const native_class ops[]={NATIVE_IMAGE_BLUR,NATIVE_BACKDROP_BLUR};
    for (size_t i=0;i<2;++i) {
        effect_custom_begin(ops[i],1,0,0); effect_sigma=2; effect_blur_source();
        rmgui_target_t recorded=record_begin(&effect_record,64,56);
        effect_blur_paint(&recorded,-1);
        CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
        size_t draws=traced_draws, pass_count=traced_passes, uploads=traced_upload_copies;
        rmgui_replay_prepare_desc_t frame={.width=64,.height=56,.transparent_initial=1};
        CHECK(rmgui_replay_prepare(exact,&effect_record.stream,&frame)==RMGUI_REPLAY_REFUSED);
        rmgui_replay_status_t status=rmgui_replay_status(exact);
        CHECK(status.opcode==(uint32_t)ops[i]);
        CHECK(traced_draws==draws && traced_passes==pass_count && traced_upload_copies==uploads);
        ++effect_cases;
        printf("PASS native-effects case=exact-new-blur-refused-before-gpu op=%u\n",status.opcode);
    }
    rmgui_replay_release(exact);
}

int main(void)
{
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=2048,.view_pool_size=4096,.buffer_pool_size=256});
    CHECK(sg_isvalid());
    glGenFramebuffers(1,&effect_readback_fbo);
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .begin_pass=trace_pass,.copy_buffer_to_image=trace_upload_copy});
    rmgui_replay_pool_t images[]={{128,128,8}},masks[]={{64,64,4}},surfaces[]={{256,256,48}};
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=128,.upload_bytes=4*1024*1024,
        .atlas_width=128,.atlas_height=128,.glyphs=16,.resource_width=256,.resource_height=256,
        .image_pools=images,.image_pool_count=1,.mask_pools=masks,.mask_pool_count=1,
        .surface_pools=surfaces,.surface_pool_count=1,.readback=effect_readback},
        .vertices=4096,.indices=8192,.parameters=16384,.runs=1024,.passes=1024,.dependencies=1024};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_REPLAY_OK);
    effect_inventory(native); effect_isolation(native); effect_blurs(native);
    effect_captures(native); effect_external_minification(native);
    effect_exact_blur_refusals(&desc.storage);
    CHECK(effect_cases==259 && effect_controls==3 && effect_frames==514);
    rmgui_native_release(native);
    glDeleteFramebuffers(1,&effect_readback_fbo);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-effects software acceptance cases=%zu negative-controls=%zu frames=%zu metric-failures=%zu\n",
        effect_failures ? "FAIL" : "PASS",effect_cases,effect_controls,effect_frames,effect_failures);
    sg_shutdown(); context_close();
    return effect_failures ? 1 : 0;
}
