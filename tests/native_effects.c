#include "gpu_harness.c"
#include "native_gpu.h"
#include "target_native_effects.h"
#include "native_fixtures.c"
#include "native_effects.h"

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
static size_t effect_buffer_writes;
static size_t effect_consumed_frames,effect_consumed_instances;
static size_t effect_consumed_root_copies,effect_consumed_capture_copies,effect_consumed_copied_pixels;
static size_t effect_consumed_readbacks,effect_consumed_readback_bytes;
static size_t effect_readback_fail_at;
static const rmgui_rect_t *effect_damage;
static int effect_standalone, effect_gpu_only, effect_cancel, effect_no_initial;
static const rmgui_native_external_t *effect_external;
static rmgui_native_stats_t effect_stats;

typedef struct {
    sg_view attachment;
    sg_load_action load;
    rmgui_rect_t viewport, scissor;
    size_t scissors,draws;
} effect_pass_trace;
static effect_pass_trace effect_root_trace[1024];
static size_t effect_root_trace_count;
static int effect_trace_root;

static void effect_trace_pass(const sg_pass *pass,void *user)
{
    trace_pass(pass,user);
    if (!effect_trace_root) return;
    CHECK(effect_root_trace_count<1024);
    effect_root_trace[effect_root_trace_count++]=(effect_pass_trace){
        .attachment=pass->attachments.colors[0],.load=pass->action.colors[0].load_action};
}

static void effect_trace_viewport(int x,int y,int width,int height,bool top,void *user)
{
    (void)user;
    if (!effect_trace_root) return;
    CHECK(top && effect_root_trace_count);
    effect_root_trace[effect_root_trace_count-1].viewport=(rmgui_rect_t){x,y,width,height};
}

static void effect_trace_scissor(int x,int y,int width,int height,bool top,void *user)
{
    (void)user;
    if (!effect_trace_root) return;
    CHECK(top && effect_root_trace_count);
    effect_pass_trace *p=&effect_root_trace[effect_root_trace_count-1];
    p->scissor=(rmgui_rect_t){x,y,width,height};
    ++p->scissors;
}

static void effect_trace_draw(int base,int count,int instances,void *user)
{
    trace_draw(base,count,instances,user);
    if (effect_trace_root) {
        CHECK(effect_root_trace_count);
        ++effect_root_trace[effect_root_trace_count-1].draws;
    }
}

static void effect_trace_draw_ex(int base,int count,int instances,int vertex,int instance,void *user)
{
    (void)vertex; (void)instance;
    effect_trace_draw(base,count,instances,user);
}

static void effect_trace_buffer_write(const sg_write_buffer_desc *desc,void *user)
{
    (void)desc; (void)user;
    ++effect_buffer_writes;
}

static rmgui_native_result_t effect_readback(void *user, sg_image image,
    rmgui_rect_t region, void *pixels, size_t stride)
{
    (void)user;
    ++effect_readback_calls;
    if (effect_readback_fail_at==effect_readback_calls) {
        memset(pixels,0xEF,stride*(size_t)region.h);
        return RMGUI_NATIVE_BACKEND;
    }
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
    return RMGUI_NATIVE_OK;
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
    if (f->opaque && !effect_standalone && !effect_no_initial) {
        initial=sg_make_image(&(sg_image_desc){.width=width,.height=height,
            .pixel_format=SG_PIXELFORMAT_RGBA8,.data={f->initial,bytes}});
        initial_view=sg_make_view(&(sg_view_desc){.texture.image=initial});
    }
    rmgui_rect_t damage=fixture_clip(f,-1);
    const rmgui_fb_t *gpu_only[]={&effect_capture};
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=effect_damage ? effect_damage : f->variant==2 ? &damage : NULL,.initial=initial,.initial_view=initial_view,
        .transparent_initial=!f->opaque || effect_standalone,
        .gpu_only_captures=effect_gpu_only ? gpu_only : NULL,
        .gpu_only_capture_count=effect_gpu_only ? 1 : 0,
        .external_resources=effect_external,.external_resource_count=effect_external ? 1 : 0};
    size_t before=traced_passes, readbacks=effect_readback_calls;
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=1;
#endif
    rmgui_native_result_t result=rmgui_native_prepare(native,&effect_record.stream,&frame);
    if (result!=RMGUI_NATIVE_OK) {
        rmgui_native_status_t status=rmgui_native_status(native);
        fprintf(stderr,"native-effects prepare result=%d op=%u command=%zu capacity=%d\n",
            result,status.opcode,status.command_index,status.capacity);
    }
    CHECK(result==RMGUI_NATIVE_OK);
    if (f->op==NATIVE_CAPTURE) CHECK(effect_sentinel());
    if (effect_cancel) {
        rmgui_native_stats_t committed=rmgui_native_stats(native);
        rmgui_native_cancel(native);
        rmgui_native_stats_t cancelled=rmgui_native_stats(native);
        CHECK(effect_sentinel() && memcmp(&committed,&cancelled,sizeof committed)==0);
    } else {
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
            .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
        if (f->opaque && !effect_standalone && !effect_no_initial)
            for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                const uint8_t *p=f->initial+row*(size_t)y+4*(size_t)x;
                sg_apply_scissor_rect(x,y,1,1,true);
                glClearColor(p[0]/255.0f,p[1]/255.0f,p[2]/255.0f,p[3]/255.0f);
                glClear(GL_COLOR_BUFFER_BIT);
            }
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,effect_bottom);
        sg_end_pass();
        for (int y=0;y<height;++y)
            memcpy(effect_pixels+row*(size_t)y,effect_bottom+row*(size_t)(height-1-y),row);
        effect_stats=rmgui_native_stats(native);
        ++effect_consumed_frames;
        effect_consumed_instances+=effect_stats.instances;
        effect_consumed_root_copies+=effect_stats.root_copies;
        effect_consumed_capture_copies+=effect_stats.capture_copies;
        effect_consumed_copied_pixels+=effect_stats.copied_pixels;
        effect_consumed_readbacks+=effect_stats.readbacks;
        effect_consumed_readback_bytes+=effect_stats.readback_bytes;
        CHECK(effect_stats.allocations==0 && effect_stats.recreations==0 && effect_stats.cpu_fallbacks==0);
        if (effect_gpu_only) CHECK(effect_readback_calls==readbacks && effect_stats.readbacks==0);
    }
#ifdef GPU_WRAP_ALLOC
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
    printf("%s native-effects case=%s class=%s scale=%d opaque=%d variant=%d negative=%d metric=%s value=%.9g limit=%.9g margin=%.9g omitted_support=%.9g legacy_edge_max=%.9g legacy_edge_mae=%.9g legacy_edge_pixels=%zu centroid=%.9g alpha-energy-error-percent=%.9g reference-alpha-energy=%.9g candidate-alpha-energy=%.9g reference-alpha-max=%.9g candidate-alpha-max=%.9g contract=display-unorm-v1\n",
        good ? "PASS" : "FAIL",name,native_tolerances[effect_fixture.op].name,
        effect_fixture.scale,effect_fixture.opaque,effect_fixture.variant,negative,
        report.failed_metric ? report.failed_metric : "none",report.failed_value,report.failed_threshold,
        report.failed_metric && strcmp(report.failed_metric,"fractional_pixels")==0 ?
            report.failed_threshold-report.failed_value : report.failed_value-report.failed_threshold,
        report.omitted_support,report.legacy_edge_max,report.legacy_edge_mae,report.legacy_edge_pixels,
        report.centroid_shift,report.alpha_energy_error_percent,report.reference_alpha_energy,
        report.candidate_alpha_energy,report.reference_alpha_max,report.candidate_alpha_max);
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

static void effect_particle_band(const rmgui_particle_t *pool,size_t count,uint16_t streak_ms)
{
    native_fixture *f=&effect_fixture;
    int width=f->reference.width,height=f->reference.height;
    rmgui_rect_t clip=fixture_clip(f,-1);
    native_rect roi=f->meta.roi;
    rmgui_rect_t expanded=rmgui_rect_intersect(clip,
        (rmgui_rect_t){roi.x-1,roi.y-1,roi.w+2,roi.h+2});
    f->meta.roi=(native_rect){expanded.x,expanded.y,expanded.w,expanded.h};
    f->meta.require_fractional=1;
    for (size_t i=0;i<count;++i) {
        const rmgui_particle_t *p=&pool[i];
        if (!p->life_ms || p->shape!=RMGUI_PARTICLE_SHAPE_STREAK) continue;
        double x0=floor((double)p->x_q16/Q)+.5,y0=floor((double)p->y_q16/Q)+.5;
        int64_t bx=((int64_t)p->vx_q16*streak_ms+500)/1000;
        int64_t by=((int64_t)p->vy_q16*streak_ms+500)/1000;
        double x1=floor((double)((int64_t)p->x_q16-bx)/Q)+.5;
        double y1=floor((double)((int64_t)p->y_q16-by)/Q)+.5;
        double dx=x1-x0,dy=y1-y0,den=dx*dx+dy*dy;
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            if (!contains(clip,x,y)) continue;
            double position=den>0 ? ((x+.5-x0)*dx+(y+.5-y0)*dy)/den : 0;
            if (position<0) position=0;
            if (position>1) position=1;
            if (fabs(hypot(x+.5-x0-dx*position,y+.5-y0-dy*position)-.5)<=1)
                f->regions[y*width+x]|=NATIVE_REGION_EDGE|NATIVE_REGION_LEGACY_STREAK;
        }
    }
}

static void effect_particle_edges(void)
{
    native_fixture *f=&effect_fixture;
    if (f->op!=NATIVE_PARTICLES) return;
    int s=f->scale;
    rmgui_particle_t streak={.x_q16=30*s*Q,.y_q16=27*s*Q,
        .vx_q16=73*s*Q,.vy_q16=37*s*Q,.life_ms=900,.shape=RMGUI_PARTICLE_SHAPE_STREAK};
    effect_particle_band(&streak,1,137);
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
    rmgui_rect_t clip=effect_damage ? *effect_damage : fixture_clip(f,-1);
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
    rmgui_rect_t clip=effect_damage ? *effect_damage : fixture_clip(f,-1);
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
enum { EFFECT_PARTICLE_NO_AA=100, EFFECT_PARTICLE_WRONG_COUNT,
    EFFECT_PARTICLE_MISSING, EFFECT_PARTICLE_WRONG_BLEND };

static void effect_particle_pool(rmgui_particle_t pool[3])
{
    int s=effect_fixture.scale;
    memset(pool,0,3*sizeof *pool);
    for (int i=0;i<3;++i) {
        pool[i].life_ms=900;
        pool[i].shape=(uint8_t)i;
    }
    pool[0].x_q16=28*s*Q; pool[0].y_q16=35*s*Q;
    pool[0].w=(uint8_t)(14*s); pool[0].h=(uint8_t)(12*s);
    pool[0].color=(rmgui_color_t){239,29,51,149};
    pool[1].x_q16=40*s*Q; pool[1].y_q16=18*s*Q;
    pool[1].vx_q16=120*s*Q; pool[1].vy_q16=55*s*Q;
    pool[1].color=(rmgui_color_t){255,255,255,255};
    pool[2].x_q16=33*s*Q; pool[2].y_q16=36*s*Q;
    pool[2].w=(uint8_t)(12*s); pool[2].h=(uint8_t)(10*s);
    pool[2].color=(rmgui_color_t){31,71,239,173};
}

static void effect_particle_paint(rmgui_target_t *target,int fault)
{
    rmgui_particle_t pool[3];
    effect_particle_pool(pool);
    rmgui_rect_t clip=fixture_clip(&effect_fixture,-1);
    if (fault==EFFECT_PARTICLE_MISSING) pool[0].life_ms=0;
    if (fault!=EFFECT_PARTICLE_NO_AA) {
        rmgui_particle_paint_to(target,clip,pool,fault==EFFECT_PARTICLE_WRONG_COUNT ? 2 : 3,
            fault==EFFECT_PARTICLE_WRONG_BLEND ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD,
            RMGUI_MOTION_EASE_IN_OUT_QUAD,137);
        return;
    }
    rmgui_particle_paint_to(target,clip,pool,1,RMGUI_DRAW_MODE_ADD,RMGUI_MOTION_EASE_IN_OUT_QUAD,137);
    rmgui_fb_t grid={target->width,target->height,effect_child_pixels[0]};
    memset(grid.pixels,0,(size_t)grid.width*(size_t)grid.height*4);
    rmgui_particle_paint(&grid,clip,pool+1,1,RMGUI_DRAW_MODE_ADD,RMGUI_MOTION_EASE_IN_OUT_QUAD,137);
    for (int y=0;y<grid.height;++y) for (int x=0;x<grid.width;++x)
        if (grid.pixels[4*(y*grid.width+x)+3])
            rmgui_draw_pixel_to(target,x,y,pool[1].color);
    rmgui_particle_paint_to(target,clip,pool+2,1,RMGUI_DRAW_MODE_ADD,RMGUI_MOTION_EASE_IN_OUT_QUAD,137);
}

static void effect_particle_controls(rmgui_native_t *native)
{
    const char *names[]={"particle-native-binary-grid-no-aa","particle-native-wrong-count",
        "particle-native-missing-particle","particle-native-wrong-blend-over-instead-of-add"};
    for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque) {
        effect_custom_begin(NATIVE_PARTICLES,scale,opaque,0);
        effect_custom_reference(effect_particle_paint,fixture_clip(&effect_fixture,-1),0);
        rmgui_particle_t pool[3];
        effect_particle_pool(pool); effect_particle_band(pool,3,137);
        effect_custom_frame(native,effect_particle_paint,-1);
        CHECK(effect_stats.instances==3);
        effect_result("particle-streak-aa-strict-rect-dot-additive-overlap",0);
        for (int fault=EFFECT_PARTICLE_NO_AA;fault<=EFFECT_PARTICLE_WRONG_BLEND;++fault) {
            effect_custom_frame(native,effect_particle_paint,fault);
            if (fault==EFFECT_PARTICLE_WRONG_COUNT || fault==EFFECT_PARTICLE_MISSING)
                CHECK(effect_stats.instances==2);
            if (fault==EFFECT_PARTICLE_NO_AA) {
                native_report report;
                CHECK(!effect_compare(&report) && report.failed_metric &&
                    strcmp(report.failed_metric,"fractional_pixels")==0);
            }
            effect_result(names[fault-EFFECT_PARTICLE_NO_AA],1);
        }
    }
}

static int effect_particle_inventory_components;

static void effect_particle_rect_dot_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_particle_t pool[3];
    effect_particle_pool(pool);
    if (effect_particle_inventory_components) {
        int s=effect_fixture.scale;
        for (int i=0;i<3;++i) {
            pool[i].x_q16=(23+7*i)*s*Q; pool[i].y_q16=(21+6*i)*s*Q;
            pool[i].vx_q16=73*s*Q; pool[i].vy_q16=37*s*Q;
            pool[i].age_ms=100; pool[i].life_ms=900;
            pool[i].w=(uint8_t)(7*s); pool[i].h=(uint8_t)(5*s);
            pool[i].color=(rmgui_color_t){239,61,173,(uint8_t)(effect_standalone ? 255 : 181)};
        }
    }
    pool[1].life_ms=0;
    rmgui_particle_paint_to(target,fixture_clip(&effect_fixture,-1),pool,3,RMGUI_DRAW_MODE_ADD,
        RMGUI_MOTION_EASE_IN_OUT_QUAD,137);
}

static void effect_particle_components(rmgui_native_t *native)
{
    for (effect_particle_inventory_components=0;effect_particle_inventory_components<=1;
        ++effect_particle_inventory_components)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<(effect_particle_inventory_components ? 3 : 1);++variant) {
                effect_custom_begin(NATIVE_PARTICLES,scale,opaque,variant);
                effect_custom_reference(effect_particle_rect_dot_paint,fixture_clip(&effect_fixture,-1),0);
                effect_custom_frame(native,effect_particle_rect_dot_paint,-1);
                CHECK(effect_stats.instances==2);
                native_report report;
                CHECK(effect_compare(&report) && report.edge_pixels==0 && report.legacy_edge_pixels==0);
                effect_result(effect_particle_inventory_components ? "inventory-rect-dot-only-strict-relief" :
                    "overlapping-rect-dot-only-strict-relief",0);
            }
}

static void effect_cropped_child_paint(rmgui_target_t *parent,int fault)
{
    (void)fault;
    rmgui_fb_t fb={64,56,effect_child_pixels[0]};
    memset(fb.pixels,0,64u*56u*4u);
    rmgui_target_t child=parent->kind==RMGUI_TARGET_CPU ? rmgui_target_cpu(&fb) :
        record_begin(&effect_child,64,56);
    rmgui_fb_fill_rect_to(&child,(rmgui_rect_t){0,0,64,56},(rmgui_color_t){17,251,31,255});
    rmgui_fb_fill_rect_to(&child,(rmgui_rect_t){0,0,32,28},(rmgui_color_t){211,37,151,255});
    rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
    transform.filter=RMGUI_LAYER_FILTER_BILINEAR;
    transform.offset_x_q16=Q/4; transform.offset_y_q16=Q/4;
    CHECK(rmgui_layer_composite_to(parent,&child,(rmgui_rect_t){16,13,32,28},
        fixture_clip(&effect_fixture,-1),&transform,NULL)==0);
}

static void effect_cropped_children(rmgui_native_t *native)
{
    for (int opaque=0;opaque<=1;++opaque) {
        effect_custom_begin(NATIVE_LAYER,1,opaque,0);
        effect_custom_reference(effect_cropped_child_paint,fixture_clip(&effect_fixture,-1),0);
        effect_custom_frame(native,effect_cropped_child_paint,-1);
        CHECK(effect_stats.layers_rendered==1 && effect_stats.root_copies==0 && effect_stats.readbacks==0);
        effect_result("child-larger-than-declared-layer-source-crop",0);
    }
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

enum { EFFECT_SHIFT_BLUR=200 };

static void effect_blur_paint(rmgui_target_t *target,int fault)
{
    native_fixture *f=&effect_fixture;
    rmgui_rect_t roi=effect_blur_roi(),clip=fixture_clip(f,-1);
    int s=f->scale;
    rmgui_rect_t ink={27*s,21*s,10*s,10*s};
    rmgui_blur_desc_t desc={.source_rect=roi,.rect=roi,.clip=clip,.mask=roi,
        .shape_rect=roi,.sigma=effect_sigma,.tint={255,255,255,255}};
    if (fault==NATIVE_OMIT_APRON) desc.clip=rmgui_rect_intersect(clip,ink);
    if (fault==EFFECT_SHIFT_BLUR) desc.rect.x+=2*s;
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
        while (effect_sigma/(double)(1u<<levels)>4) ++levels;
        double working_sigma=effect_sigma/(double)(1u<<levels);
        double ratio=working_sigma/(8.0/3.0);
        size_t stages=(size_t)ceil(ratio*ratio);
        CHECK(effect_stats.blur_chains==1 && effect_stats.blur_levels==levels);
        CHECK(effect_stats.blur_taps<=18*stages && effect_stats.blur_taps>0);
        CHECK(effect_stats.blur_working_pixels>0 && effect_stats.dependency_pixels>=area);
        CHECK(effect_frame_passes<=8+levels+2*(stages-1)+(size_t)effect_blur_child);
    }
    CHECK(effect_stats.readbacks==0);
    if (effect_fixture.op==NATIVE_IMAGE_BLUR)
        CHECK(effect_stats.root_copies==0 && effect_stats.copied_pixels==0);
}

static void effect_blurs(rmgui_native_t *native)
{
    const float sigmas[]={0,2,4,6,14,20};
    const native_class ops[]={NATIVE_IMAGE_BLUR,NATIVE_BACKDROP_BLUR};
    for (size_t op=0;op<2;++op) for (size_t sigma=0;sigma<sizeof sigmas/sizeof sigmas[0];++sigma)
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

static void effect_ordered_blur_paint(rmgui_target_t *target,int phase)
{
    int s=effect_fixture.scale;
    rmgui_rect_t all={0,0,target->width,target->height};
    rmgui_fb_fill_rect_to(target,all,(rmgui_color_t){211,37,139,71});
    rmgui_draw_fill_rounded_to(target,(rmgui_rect_t){9*s,7*s,29*s,31*s},9*s,
        (rmgui_color_t){13,239,73,137});
    rmgui_draw_fill_rounded_to(target,(rmgui_rect_t){4*s,3*s,39*s,27*s},11*s,
        (rmgui_color_t){251,179,17,113});
    if (phase==0) {
        rmgui_capture_to(target,all,&effect_source);
        return;
    }
    rmgui_rect_t dst={25*s,24*s,29*s,21*s};
    rmgui_blur_desc_t desc={.source_rect={7*s,5*s,31*s,23*s},.rect=dst,
        .clip=all,.mask=dst,.shape_rect=dst,.sigma=effect_sigma,
        .tint={251,193,229,191}};
    if (phase==1)
        CHECK(rmgui_backdrop_blur_to(target,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
    else {
        rmgui_composite_source_t source={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_source};
        CHECK(rmgui_image_blur_to(target,&source,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
    }
    rmgui_fb_fill_rect_to(target,(rmgui_rect_t){8*s,6*s,9*s,7*s},(rmgui_color_t){239,17,53,193});
    rmgui_capture_to(target,(rmgui_rect_t){28*s,27*s,16,16},&effect_capture);
}

static void effect_ordered_blurs(rmgui_native_t *native)
{
    const float sigmas[]={0,4,12};
    for (size_t i=0;i<sizeof sigmas/sizeof sigmas[0];++i)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque) {
            effect_custom_begin(NATIVE_BACKDROP_BLUR,scale,opaque,0);
            int width=63*scale,height=55*scale;
            size_t bytes=(size_t)width*(size_t)height*4;
            effect_fixture.reference=(native_image){effect_fixture.rgba,width,height,(size_t)width*4};
            effect_source=(rmgui_fb_t){width,height,effect_source_pixels};
            effect_sigma=sigmas[i];
            rmgui_target_t target=record_begin(&effect_record,width,height);
            effect_ordered_blur_paint(&target,0);
            CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
            effect_render(native);
            /* Both readbacks are normalized top-left RGBA8, without unpremultiplication. */
            CHECK(memcmp(effect_source_pixels,effect_pixels,bytes)==0);
            sg_image image=sg_make_image(&(sg_image_desc){.width=width,.height=height,
                .pixel_format=SG_PIXELFORMAT_RGBA8,.data={effect_source_pixels,bytes}});
            sg_view view=sg_make_view(&(sg_view_desc){.texture.image=image});
            rmgui_native_external_t external={.binding={.source=&effect_source,.image=image,
                .view=view,.width=width,.height=height,.v_up=0},
                .representation=RMGUI_NATIVE_STRAIGHT_RGBA};
            for (int phase=1;phase<=2;++phase) {
                effect_external=phase==2 ? &external : NULL;
                memset(effect_capture_pixels,0xA7,sizeof effect_capture_pixels);
                target=record_begin(&effect_record,width,height);
                effect_ordered_blur_paint(&target,phase);
                CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
                effect_render(native);
                CHECK(effect_stats.readbacks==1 && effect_stats.capture_copies==1);
                if (phase==1) {
                    memcpy(effect_saved,effect_pixels,bytes);
                    memcpy(effect_capture_expected,effect_capture_pixels,sizeof effect_capture_expected);
                } else {
                    CHECK(memcmp(effect_saved,effect_pixels,bytes)==0);
                    CHECK(memcmp(effect_capture_expected,effect_capture_pixels,sizeof effect_capture_expected)==0);
                }
            }
            effect_external=NULL;
            sg_destroy_view(view); sg_destroy_image(image);
            ++effect_cases;
            printf("PASS native-effects case=ordered-backdrop-vs-straight-native-prefix sigma=%g scale=%d opaque=%d exact-output-bytes=%zu exact-capture-bytes=%zu contract=display-unorm-v1\n",
                (double)effect_sigma,scale,opaque,bytes,sizeof effect_capture_expected);
        }
}

static int effect_import_depth;

static void effect_import_paint(rmgui_target_t *target,int fault)
{
    rmgui_rect_t all={0,0,target->width,target->height};
    effect_source=(rmgui_fb_t){all.w,all.h,effect_source_pixels};
    if (fault==NATIVE_WRONG_EPOCH) rmgui_capture_to(target,all,&effect_source);
    rmgui_fb_fill_rect_to(target,all,(rmgui_color_t){17,43,139,255});
    rmgui_fb_fill_rect_to(target,(rmgui_rect_t){0,0,all.w/2,all.h},
        (rmgui_color_t){251,193,19,255});
    if (fault!=NATIVE_WRONG_EPOCH) rmgui_capture_to(target,all,&effect_source);
    rmgui_target_t child,outer;
    rmgui_fb_t surface={all.w,all.h,effect_child_pixels[0]};
    if (target->kind==RMGUI_TARGET_CPU) {
        memset(surface.pixels,0,(size_t)all.w*(size_t)all.h*4);
        child=rmgui_target_cpu(&surface);
    } else {
        child=record_begin(&effect_child,all.w,all.h);
        effect_child.resources[effect_child.stream.resource_count++]=
            target->destination.record->resources[0];
        effect_child.resources[0].offset=SIZE_MAX;
    }
    rmgui_composite_source_t source={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_source};
    rmgui_blur_desc_t blur={.source_rect=all,.rect=all,.clip=all,.mask=all,
        .sigma=3,.tint={255,255,255,255}};
    CHECK(rmgui_image_blur_to(&child,&source,&blur,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
    if (target->kind==RMGUI_TARGET_RECORD && effect_import_depth) {
        outer=record_begin(&effect_nested[0],all.w,all.h);
        rmgui_layer_transform_t identity=RMGUI_LAYER_IDENTITY;
        CHECK(rmgui_layer_composite_to(&outer,&child,all,all,&identity,NULL)==0);
        child=outer;
    }
    rmgui_fb_fill_rect_to(target,all,(rmgui_color_t){193,17,71,255});
    rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
    transform.scale_x_q16=transform.scale_y_q16=RMGUI_MOTION_ONE*106/100;
    if (target->kind==RMGUI_TARGET_RECORD) {
        CHECK(rmgui_layer_composite_to(target,&child,all,all,&transform,NULL)==0);
    } else {
        rmgui_layer_t layer={0};
        CHECK(rmgui_layer_composite(&layer,target->destination.cpu,&surface,all,all,
            &transform,NULL)==0);
    }
}

static void effect_imports(rmgui_native_t *native)
{
    for (effect_import_depth=0;effect_import_depth<2;++effect_import_depth)
      for (int variant=0;variant<=2;variant+=2) {
        effect_custom_begin(NATIVE_IMAGE_BLUR,1,1,variant);
        rmgui_rect_t all={0,0,64,56};
        effect_custom_reference(effect_import_paint,all,0);
        effect_custom_frame(native,effect_import_paint,-1);
        effect_result("ancestor-capture-lifted-glass",0);
        CHECK(effect_stats.capture_copies==1);
        effect_custom_frame(native,effect_import_paint,NATIVE_WRONG_EPOCH);
        effect_result("ancestor-capture-wrong-epoch",1);
    }
}

static void effect_ambiguous_imports(rmgui_native_t *native)
{
    const char *names[]={"ancestor-capture-nested-producers","ancestor-capture-sibling-producer"};
    rmgui_rect_t all={0,0,64,56};
    rmgui_layer_transform_t identity=RMGUI_LAYER_IDENTITY;
    for (int sibling=0;sibling<=1;++sibling) {
        effect_source=(rmgui_fb_t){all.w,all.h,effect_source_pixels};
        rmgui_target_t root=record_begin(&effect_record,all.w,all.h);
        rmgui_fb_fill_rect_to(&root,all,(rmgui_color_t){17,43,139,255});
        rmgui_capture_to(&root,all,&effect_source);
        rmgui_target_t producer=record_begin(&effect_nested[0],all.w,all.h);
        rmgui_fb_fill_rect_to(&producer,all,(rmgui_color_t){251,193,19,255});
        rmgui_capture_to(&producer,all,&effect_source);
        rmgui_target_t importer=record_begin(&effect_child,all.w,all.h);
        effect_child.resources[effect_child.stream.resource_count++]=effect_record.resources[0];
        effect_child.resources[0].offset=SIZE_MAX;
        rmgui_fb_blit_to(&importer,&effect_source,0,0);
        if (sibling) {
            CHECK(rmgui_layer_composite_to(&root,&producer,all,all,&identity,NULL)==0);
            CHECK(rmgui_layer_composite_to(&root,&importer,all,all,&identity,NULL)==0);
        } else {
            CHECK(rmgui_layer_composite_to(&producer,&importer,all,all,&identity,NULL)==0);
            CHECK(rmgui_layer_composite_to(&root,&producer,all,all,&identity,NULL)==0);
        }
        CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
        rmgui_native_prepare_desc_t frame={.width=all.w,.height=all.h,.transparent_initial=1};
        rmgui_native_result_t result=rmgui_native_prepare(native,&effect_record.stream,&frame);
        uint8_t sample[4]={0};
        if (result==RMGUI_NATIVE_OK) {
            sg_image output=sg_make_image(&(sg_image_desc){.width=all.w,.height=all.h,
                .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
            sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=output});
            sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
                .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
            CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
            glPixelStorei(GL_PACK_ALIGNMENT,1);
            glReadPixels(all.w/2,all.h/2,1,1,GL_RGBA,GL_UNSIGNED_BYTE,sample);
            sg_end_pass();
            sg_destroy_view(attachment); sg_destroy_image(output);
        }
        int good=result==RMGUI_NATIVE_INVALID;
        if (!good) ++effect_failures;
        ++effect_cases; ++effect_frames;
        printf("%s native-effects case=%s result=%d expected=%d sample=%u,%u,%u,%u contract=display-unorm-v1\n",
            good ? "PASS" : "FAIL",names[sibling],result,RMGUI_NATIVE_INVALID,
            (unsigned)sample[0],(unsigned)sample[1],(unsigned)sample[2],(unsigned)sample[3]);
        sg_commit();
    }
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
                puts("PASS native-effects case=cancel-cpu-capture-untouched contract=display-unorm-v1");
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
            .data={external_pixels,sizeof external_pixels}});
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

static uint8_t effect_wrong_kernel_pixels[BYTES];
static rmgui_fb_t effect_wrong_kernel;

static void effect_thin_source(int impulse)
{
    native_fixture *f=&effect_fixture;
    effect_source=(rmgui_fb_t){f->reference.width,f->reference.height,effect_source_pixels};
    memset(effect_source_pixels,0,sizeof effect_source_pixels);
    rmgui_target_t target=rmgui_target_cpu(&effect_source);
    rmgui_rect_t roi=effect_blur_roi();
    int s=f->scale;
    rmgui_rect_t ink=impulse ? (rmgui_rect_t){31*s,25*s,s,s} :
        (rmgui_rect_t){31*s,roi.y,s,roi.h};
    rmgui_fb_fill_rect_to(&target,ink,(rmgui_color_t){255,255,255,255});
}

/* Four bilinear fetches collapse nonadjacent groups; radius-eight uses true pairs. */
static void effect_grouped_kernel(int undersupport)
{
    native_fixture *f=&effect_fixture;
    rmgui_rect_t roi=effect_blur_roi();
    int radius=undersupport ? 8 : (int)ceil(3*(double)effect_sigma);
    int group=undersupport ? 2 : (radius+3)/4;
    double gaussian_weights[61],weights[121]={0},temporary[PIXELS];
    double normalization=1;
    gaussian_weights[0]=1;
    for (int k=1;k<=radius;++k) {
        gaussian_weights[k]=exp(-(double)(k*k)/(2*(double)effect_sigma*effect_sigma));
        normalization+=2*gaussian_weights[k];
    }
    weights[radius]=1/normalization;
    for (int first=1;first<=radius;first+=group) {
        double mass=0,moment=0;
        for (int k=first;k<first+group && k<=radius;++k) {
            mass+=gaussian_weights[k]; moment+=k*gaussian_weights[k];
        }
        double offset=moment/mass;
        int lower=(int)floor(offset);
        double fraction=offset-lower;
        for (int sign=-1;sign<=1;sign+=2) {
            weights[radius+sign*lower]+=mass*(1-fraction)/normalization;
            if (lower<radius) weights[radius+sign*(lower+1)]+=mass*fraction/normalization;
        }
    }
    int width=f->reference.width,height=f->reference.height;
    memset(effect_wrong_kernel_pixels,0,sizeof effect_wrong_kernel_pixels);
    for (int y=roi.y;y<roi.y+roi.h;++y) for (int x=roi.x;x<roi.x+roi.w;++x) {
        double alpha=0;
        for (int k=-radius;k<=radius;++k) {
            int sx=x+k;
            if (sx<roi.x) sx=roi.x;
            if (sx>=roi.x+roi.w) sx=roi.x+roi.w-1;
            alpha+=weights[k+radius]*effect_source_pixels[4*(y*width+sx)+3];
        }
        temporary[y*width+x]=alpha;
    }
    for (int y=roi.y;y<roi.y+roi.h;++y) for (int x=roi.x;x<roi.x+roi.w;++x) {
        double alpha=0;
        for (int k=-radius;k<=radius;++k) {
            int sy=y+k;
            if (sy<roi.y) sy=roi.y;
            if (sy>=roi.y+roi.h) sy=roi.y+roi.h-1;
            alpha+=weights[k+radius]*temporary[sy*width+x];
        }
        uint8_t *p=effect_wrong_kernel_pixels+4*(y*width+x);
        p[3]=rounded_byte(alpha);
        if (p[3]) p[0]=p[1]=p[2]=255;
    }
    effect_wrong_kernel=(rmgui_fb_t){width,height,effect_wrong_kernel_pixels};
}

static void effect_wrong_kernel_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_rect_t roi=effect_blur_roi();
    rmgui_fb_composite_to(target,&effect_wrong_kernel,roi,roi,
        fixture_clip(&effect_fixture,-1),roi,0,NULL,roi,1,(rmgui_color_t){255,255,255,255});
}

static void effect_thin_blurs(rmgui_native_t *native)
{
    const float sigmas[]={4,20};
    for (size_t sigma=0;sigma<2;++sigma) {
        effect_sigma=sigmas[sigma];
        for (int impulse=0;impulse<=1;++impulse) for (int scale=1;scale<=2;++scale)
            for (int opaque=0;opaque<=1;++opaque) for (int variant=0;variant<3;++variant) {
                effect_custom_begin(NATIVE_IMAGE_BLUR,scale,opaque,variant);
                effect_thin_source(impulse);
                effect_custom_reference(effect_blur_paint,effect_blur_roi(),0);
                effect_custom_frame(native,effect_blur_paint,-1); effect_blur_budget();
                effect_result(impulse ? sigma ? "sigma20-single-pixel-impulse" : "sigma4-single-pixel-impulse" :
                    sigma ? "sigma20-one-pixel-stripe" : "sigma4-one-pixel-stripe",0);
            }
        effect_custom_begin(NATIVE_IMAGE_BLUR,1,0,0); effect_thin_source(0);
        effect_custom_reference(effect_blur_paint,effect_blur_roi(),0);
        for (int control=0;control<3;++control) {
            if (control<2) {
                effect_grouped_kernel(control==1);
                effect_custom_frame(native,effect_wrong_kernel_paint,-1);
            } else effect_custom_frame(native,effect_blur_paint,NATIVE_OMIT_APRON);
            native_report report;
            CHECK(!effect_compare(&report) && report.omitted_support>0);
            printf("MEASURED native-effects sigma=%.0f control=%s omitted_support=%.9g\n",
                effect_sigma,control==0 ? "old-nonadjacent-grouped-kernel" :
                control==1 ? "single-fullres-radius8-ninefetch-undersupport" : "omitted-halo-apron",
                report.omitted_support);
            effect_result(control==0 ? "nonadjacent-grouped-kernel-omits-support" :
                control==1 ? "single-fullres-radius8-ninefetch-undersupport" : "thin-source-omitted-halo-apron",1);
        }
    }
    effect_custom_begin(NATIVE_IMAGE_BLUR,1,0,0); effect_sigma=4; effect_thin_source(0);
    effect_custom_reference(effect_blur_paint,effect_blur_roi(),0);
    effect_custom_frame(native,effect_blur_paint,-1);
    effect_result("visible-energy-blur-centroid-positive",0);
    effect_custom_frame(native,effect_blur_paint,EFFECT_SHIFT_BLUR);
    native_report shifted;
    CHECK(!effect_compare(&shifted) && shifted.centroid_shift>0.5);
    printf("MEASURED native-effects sigma=4 control=visible-energy-shift reference-alpha-energy=%.9g centroid=%.9g\n",
        shifted.reference_alpha_energy,shifted.centroid_shift);
    effect_result("visible-energy-blur-centroid-shift",1);
    effect_sigma=4;
    for (int opaque=0;opaque<=1;++opaque) {
        effect_custom_begin(NATIVE_IMAGE_BLUR,1,opaque,0); effect_thin_source(0);
        effect_custom_reference(effect_blur_paint,effect_blur_roi(),0);
        size_t quantized=0;
        memset(effect_wrong_kernel_pixels,0,sizeof effect_wrong_kernel_pixels);
        for (int i=0;i<effect_fixture.reference.width*effect_fixture.reference.height;++i) {
            uint8_t alpha=effect_fixture.coverage[i];
            if (alpha==1) { alpha=0; ++quantized; }
            uint8_t *p=effect_wrong_kernel_pixels+4*i;
            p[3]=alpha;
            if (alpha) p[0]=p[1]=p[2]=255;
        }
        CHECK(quantized>0);
        effect_wrong_kernel=(rmgui_fb_t){effect_fixture.reference.width,
            effect_fixture.reference.height,effect_wrong_kernel_pixels};
        effect_custom_frame(native,effect_wrong_kernel_paint,-1);
        native_report report;
        CHECK(effect_compare(&report) && report.omitted_support==0);
        printf("MEASURED native-effects sigma=4 control=positive-one-lsb-quantization alpha1_to_zero=%zu omitted_support=%.9g\n",
            quantized,report.omitted_support);
        effect_result("one-lsb-alpha1-rounding-to-zero-preserves-declared-support",0);
    }
}

static int effect_shape_mode;
static uint8_t effect_two_texels[]={0,255};
static rmgui_mask_t effect_two_texel_shape={2,1,effect_two_texels};
static rmgui_mask_t effect_empty_shape={0,1,NULL};

static void effect_sigma_zero_shape_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_rect_t destination={20,20,3,1};
    rmgui_rect_t source_rect=effect_fixture.op==NATIVE_BACKDROP_BLUR ?
        (rmgui_rect_t){4,4,3,1} : (rmgui_rect_t){0,0,3,1};
    rmgui_blur_desc_t desc={.source_rect=source_rect,.rect=destination,.clip={0,0,64,56},
        .mask=destination,.shape_rect=destination,.sigma=0,.shape=&effect_two_texel_shape,
        .tint={255,255,255,255}};
    if (effect_shape_mode==1) desc.shape=&effect_empty_shape;
    if (effect_shape_mode==2) desc.shape_rect.w=0;
    if (effect_fixture.op==NATIVE_BACKDROP_BLUR) {
        if (!effect_no_initial)
            rmgui_fb_fill_rect_to(target,source_rect,(rmgui_color_t){255,255,255,255});
        CHECK(rmgui_backdrop_blur_to(target,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
    } else {
        rmgui_composite_source_t input={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_source};
        CHECK(rmgui_image_blur_to(target,&input,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
    }
}

static void effect_sigma_zero_shapes(rmgui_native_t *native)
{
    const native_class ops[]={NATIVE_IMAGE_BLUR,NATIVE_BACKDROP_BLUR};
    effect_source=(rmgui_fb_t){3,1,effect_source_pixels};
    memset(effect_source_pixels,255,3*4);
    for (size_t op=0;op<2;++op) for (int opaque=0;opaque<=1;++opaque)
        for (effect_shape_mode=0;effect_shape_mode<3;++effect_shape_mode) {
            effect_custom_begin(ops[op],1,opaque,0);
            effect_custom_reference(effect_sigma_zero_shape_paint,(rmgui_rect_t){0,0,64,56},1);
            effect_custom_frame(native,effect_sigma_zero_shape_paint,-1);
            CHECK(effect_stats.blur_chains==0 && effect_stats.readbacks==0);
            if (effect_shape_mode) {
                CHECK(effect_stats.root_copies==0 && effect_stats.capture_copies==0);
                CHECK(effect_stats.blur_working_pixels==0 && effect_stats.blur_taps==0);
                if (ops[op]==NATIVE_IMAGE_BLUR) CHECK(effect_stats.instances==0 && effect_stats.runs==0);
            }
            else {
                for (int x=20;x<22;++x)
                    CHECK(memcmp(effect_pixels+4*(20*64+x),effect_fixture.initial+4*(20*64+x),4)==0);
                CHECK(memcmp(effect_pixels+4*(20*64+22),(const uint8_t[4]){255,255,255,255},4)==0);
            }
            effect_result(effect_shape_mode==0 ? "sigma0-shape-two-texels-over-three-pixels" :
                effect_shape_mode==1 ? "sigma0-empty-shape-no-op" : "sigma0-empty-shape-rect-no-op",0);
        }
    effect_no_initial=1;
    for (effect_shape_mode=1;effect_shape_mode<=2;++effect_shape_mode) {
        effect_custom_begin(NATIVE_BACKDROP_BLUR,1,1,0);
        memset(effect_fixture.initial,0,sizeof effect_fixture.initial);
        effect_custom_reference(effect_sigma_zero_shape_paint,(rmgui_rect_t){0,0,64,56},1);
        effect_custom_frame(native,effect_sigma_zero_shape_paint,-1);
        CHECK(effect_stats.root_copies==0 && effect_stats.capture_copies==0 && effect_stats.readbacks==0);
        CHECK(effect_stats.instances==0 && effect_stats.runs==0 && effect_stats.blur_working_pixels==0);
        effect_result(effect_shape_mode==1 ? "empty-shaped-backdrop-no-initial-required-no-op" :
            "empty-shape-rect-backdrop-no-initial-required-no-op",0);
    }
    effect_no_initial=0;
}

static void effect_outside_damage_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_rect_t source_rect={8,8,32,28},destination={24,24,8,8};
    rmgui_fb_fill_rect_to(target,(rmgui_rect_t){16,8,1,28},(rmgui_color_t){255,255,255,255});
    rmgui_blur_desc_t desc={.source_rect=source_rect,.rect=destination,.clip=destination,
        .mask=destination,.shape_rect=destination,.sigma=4,.tint={255,255,255,255}};
    CHECK(rmgui_backdrop_blur_to(target,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
}

static void effect_outside_damage(rmgui_native_t *native)
{
    rmgui_rect_t damage={24,24,8,8};
    for (int opaque=0;opaque<=1;++opaque) {
        effect_custom_begin(NATIVE_BACKDROP_BLUR,1,opaque,0); effect_damage=&damage;
        effect_custom_reference(effect_outside_damage_paint,damage,0);
        effect_custom_frame(native,effect_outside_damage_paint,-1);
        CHECK(effect_stats.damage_pixels==64 && effect_stats.dependency_pixels>=32u*28u);
        CHECK(effect_stats.readbacks==0);
        effect_result("ordered-root-source-outside-output-damage",0);
        effect_damage=NULL;
    }
}

static void effect_blur_pattern(void)
{
    effect_source=(rmgui_fb_t){effect_fixture.reference.width,
        effect_fixture.reference.height,effect_source_pixels};
    uint32_t value=UINT32_C(0x0d774ea5);
    for (int i=0;i<effect_source.width*effect_source.height*4;++i) {
        value=value*UINT32_C(1664525)+UINT32_C(1013904223);
        effect_source_pixels[i]=(uint8_t)(value>>24);
    }
}

static size_t effect_blur_pass_pixels(const rmgui_native_t *native,rmgui__native_pass_kind_t kind)
{
    size_t pixels=0;
    for (size_t i=0;i<native->writer.pass_count;++i) {
        const rmgui__native_pass_t *pass=&native->writer.passes[i];
        if (pass->kind==kind) pixels+=(size_t)pass->region.w*(size_t)pass->region.h;
    }
    return pixels;
}

static void effect_blur_crop_frame(rmgui_native_t *native,float sigma,int backdrop,rmgui_rect_t clip)
{
    rmgui_target_t target=record_begin(&effect_record,effect_source.width,effect_source.height);
    rmgui_blur_desc_t desc={.source_rect={6,7,49,43},.rect={-5,2,67,53},
        .clip=clip,.mask={1,4,60,44},.radius=4,.sigma=sigma,.tint={247,201,223,237}};
    if (backdrop) {
        rmgui_fb_blit_to(&target,&effect_source,0,0);
        CHECK(rmgui_backdrop_blur_to(&target,&desc,NULL,0)==0);
    } else {
        rmgui_composite_source_t source={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_source};
        CHECK(rmgui_image_blur_to(&target,&source,&desc,NULL,0)==0);
    }
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    effect_render(native);
}

static void effect_cropped_blur_work(rmgui_native_t *native)
{
    const struct { float sigma; size_t taps; } cases[]={
        {0,0}, {0.01f,2}, {0.2f,6}, {1.1f,10}, {20,18}
    };
    const rmgui_rect_t all={0,0,64,56},crop={2,8,2,3};
    for (int backdrop=0;backdrop<=1;++backdrop) for (size_t i=0;i<sizeof cases/sizeof cases[0];++i) {
        effect_custom_begin(backdrop ? NATIVE_BACKDROP_BLUR : NATIVE_IMAGE_BLUR,1,0,0);
        effect_blur_pattern();
        effect_blur_crop_frame(native,cases[i].sigma,backdrop,all);
        memcpy(effect_saved,effect_pixels,64*56*4);
        size_t copies=effect_blur_pass_pixels(native,RMGUI_NATIVE_PASS_COPY);
        size_t reductions=effect_blur_pass_pixels(native,RMGUI_NATIVE_PASS_DOWNSAMPLE);
        rmgui_native_stats_t full=effect_stats;
        for (int damage=0;damage<=1;++damage) {
            effect_damage=damage ? &crop : NULL;
            effect_blur_crop_frame(native,cases[i].sigma,backdrop,damage ? all : crop);
            for (int y=0;y<56;++y) for (int x=0;x<64;++x) {
                size_t p=4u*(y*64+x);
                if (contains(crop,x,y)) CHECK(memcmp(effect_pixels+p,effect_saved+p,4)==0);
                else if (damage) CHECK(memcmp(effect_pixels+p,effect_fixture.initial+p,4)==0);
            }
            CHECK(effect_blur_pass_pixels(native,RMGUI_NATIVE_PASS_COPY)<copies);
            CHECK(effect_stats.blur_taps==cases[i].taps);
            if (!backdrop && cases[i].sigma>0 && cases[i].sigma<=4) {
                size_t copy_passes=0;
                for (size_t p=0;p<native->writer.pass_count;++p)
                    copy_passes+=native->writer.passes[p].kind==RMGUI_NATIVE_PASS_COPY;
                CHECK(copy_passes==1);
            }
            if (cases[i].sigma>0) {
                CHECK(effect_stats.blur_working_pixels<full.blur_working_pixels);
                CHECK(effect_stats.dependency_pixels<full.dependency_pixels);
            }
            if (reductions>0) {
                size_t reduced=effect_blur_pass_pixels(native,RMGUI_NATIVE_PASS_DOWNSAMPLE);
                CHECK(reduced>0 && reduced<reductions);
            }
        }
        effect_damage=NULL;
        ++effect_cases;
        printf("PASS native-effects case=cropped-gaussian-work backdrop=%d sigma=%g taps=%zu\n",
            backdrop,(double)cases[i].sigma,cases[i].taps);
    }

    /* A backdrop outside damage and all reads must not require an initial view. */
    rmgui_rect_t outside={62,52,1,1};
    effect_custom_begin(NATIVE_BACKDROP_BLUR,1,1,0);
    effect_blur_pattern();
    effect_damage=&outside; effect_no_initial=1;
    effect_blur_crop_frame(native,20,1,all);
    effect_damage=NULL; effect_no_initial=0;
    CHECK(effect_stats.blur_chains==0 && effect_stats.dependency_pixels==1);
    ++effect_cases;
    printf("PASS native-effects case=unobserved-backdrop-does-not-require-initial-view\n");
}

static void effect_blur_frontier_frame(rmgui_native_t *native)
{
    const rmgui_rect_t all={0,0,64,56},far={40,28,19,21},near={3,5,18,14},late={48,38,8,8};
    rmgui_target_t target=record_begin(&effect_record,64,56);
    rmgui_composite_source_t source={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_source};
    rmgui_blur_desc_t desc={.source_rect={6,7,49,43},.rect=far,.clip=all,.mask=far,
        .sigma=0.2f,.tint={255,255,255,255}};
    CHECK(rmgui_image_blur_to(&target,&source,&desc,NULL,0)==0);
    desc.source_rect=(rmgui_rect_t){39,27,21,22}; desc.rect=desc.mask=near; desc.sigma=1.1f;
    CHECK(rmgui_backdrop_blur_to(&target,&desc,NULL,0)==0);
    rmgui_capture_to(&target,(rmgui_rect_t){42,30,16,16},&effect_capture);
    desc.source_rect=(rmgui_rect_t){2,3,49,43}; desc.rect=desc.mask=late; desc.sigma=20;
    CHECK(rmgui_image_blur_to(&target,&source,&desc,NULL,0)==0);
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    effect_render(native);
}

static void effect_blur_frontier(rmgui_native_t *native)
{
    const rmgui_rect_t damage={9,9,2,3};
    effect_custom_begin(NATIVE_BACKDROP_BLUR,1,1,0);
    effect_blur_pattern();
    effect_blur_frontier_frame(native);
    CHECK(effect_stats.blur_chains==3);
    memcpy(effect_saved,effect_pixels,64*56*4);
    memcpy(effect_capture_expected,effect_capture_pixels,sizeof effect_capture_expected);
    effect_damage=&damage;
    effect_blur_frontier_frame(native);
    effect_damage=NULL;
    CHECK(effect_stats.blur_chains==2 && effect_stats.readbacks==1);
    CHECK(memcmp(effect_capture_expected,effect_capture_pixels,sizeof effect_capture_expected)==0);
    for (int y=0;y<56;++y) for (int x=0;x<64;++x) {
        size_t p=4u*(y*64+x);
        CHECK(memcmp(effect_pixels+p,(contains(damage,x,y) ? effect_saved : effect_fixture.initial)+p,4)==0);
    }
    ++effect_cases;
    printf("PASS native-effects case=ordered-gaussian-frontier-retains-earlier-input-and-capture\n");
}

static rmgui_fb_t effect_zero_capture;
static int effect_zero_height;

static void effect_zero_capture_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_fb_fill_rect_to(target,(rmgui_rect_t){12,13,7,8},(rmgui_color_t){239,17,37,255});
    rmgui_capture_to(target,(rmgui_rect_t){2,3,effect_zero_capture.width,effect_zero_capture.height},
        &effect_zero_capture);
}

static void effect_zero_captures(rmgui_native_t *native)
{
    for (effect_zero_height=0;effect_zero_height<=1;++effect_zero_height)
        for (int opaque=0;opaque<=1;++opaque) {
            effect_custom_begin(NATIVE_CAPTURE,1,opaque,0);
            effect_zero_capture=(rmgui_fb_t){effect_zero_height ? 16 : 0,
                effect_zero_height ? 0 : 16,effect_capture_pixels};
            memset(effect_capture_pixels,0xA7,sizeof effect_capture_pixels);
            effect_custom_reference(effect_zero_capture_paint,(rmgui_rect_t){0,0,64,56},1);
            CHECK(effect_sentinel());
            size_t before=effect_readback_calls;
            effect_custom_frame(native,effect_zero_capture_paint,-1);
            CHECK(effect_sentinel() && effect_readback_calls==before);
            CHECK(effect_stats.root_copies==0 && effect_stats.capture_copies==0 && effect_stats.readbacks==0);
            effect_result(effect_zero_height ? "zero-height-capture-no-op" : "zero-width-capture-no-op",0);
        }
}

static void effect_capture_failures(rmgui_native_t *native)
{
    uint8_t second_pixels[16*16*4];
    rmgui_fb_t second={16,16,second_pixels};
    for (size_t failed_callback=1;failed_callback<=2;++failed_callback) {
        effect_custom_begin(NATIVE_CAPTURE,1,0,0);
        rmgui_target_t target=record_begin(&effect_record,64,56);
        rmgui_fb_fill_rect_to(&target,(rmgui_rect_t){0,0,24,24},(rmgui_color_t){239,17,37,191});
        rmgui_capture_to(&target,(rmgui_rect_t){0,0,16,16},&effect_capture);
        rmgui_fb_fill_rect_to(&target,(rmgui_rect_t){0,0,24,24},(rmgui_color_t){11,29,251,223});
        rmgui_capture_to(&target,(rmgui_rect_t){0,0,16,16},&second);
        CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
        CHECK(effect_record.commands[1].op==RMGUI_CMD_CAPTURE && effect_record.commands[3].op==RMGUI_CMD_CAPTURE);
        memset(effect_capture_pixels,0xA7,sizeof effect_capture_pixels);
        memset(second_pixels,0xA7,sizeof second_pixels);
        rmgui_native_stats_t before=rmgui_native_stats(native);
        effect_readback_fail_at=effect_readback_calls+failed_callback;
        rmgui_native_prepare_desc_t frame={.width=64,.height=56,.transparent_initial=1};
        CHECK(rmgui_native_prepare(native,&effect_record.stream,&frame)==RMGUI_NATIVE_BACKEND);
        rmgui_native_status_t status=rmgui_native_status(native);
        CHECK(status.opcode==RMGUI_CMD_CAPTURE && status.command_index==2*failed_callback-1);
        rmgui_native_stats_t after=rmgui_native_stats(native);
        CHECK(memcmp(&before,&after,sizeof before)==0 && effect_sentinel());
        for (size_t i=0;i<sizeof second_pixels;++i) CHECK(second_pixels[i]==0xA7);
        effect_readback_fail_at=0;
        sg_commit(); ++effect_cases; ++effect_frames;
        printf("PASS native-effects case=capture-callback-failure-original-index index=%zu contract=display-unorm-v1\n",status.command_index);
    }
}

static int effect_tiny_shadow;
static rmgui_draw_mode_t effect_shadow_mode;

static void effect_large_shadow_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_rect_t all={0,0,target->width,target->height};
    rmgui_rect_t rect=effect_tiny_shadow ? (rmgui_rect_t){31,27,1,1} :
        (rmgui_rect_t){12,12,104,88};
    rmgui_color_t color=effect_tiny_shadow ? (rmgui_color_t){255,255,255,255} :
        (rmgui_color_t){239,61,173,181};
    rmgui_corner_radii_t radii=effect_tiny_shadow ? (rmgui_corner_radii_t){0,0,0,0} :
        (rmgui_corner_radii_t){12,9,15,7};
    if (effect_fixture.op==NATIVE_GLOW_ROUNDED) {
        CHECK(rmgui_draw_glow_rounded_to(target,all,rect,radii,9,color,effect_shadow_mode)==0);
        if (!effect_tiny_shadow)
            CHECK(rmgui_draw_glow_rounded_to(target,all,(rmgui_rect_t){22,18,88,76},radii,9,
                (rmgui_color_t){31,197,251,157},effect_shadow_mode)==0);
    } else {
        rmgui_draw_frame_shadow_to(target,rect,all,effect_tiny_shadow ? 0 : 14,9,color);
    }
}

static void effect_large_shadows(rmgui_native_t *native)
{
    const native_class ops[]={NATIVE_GLOW_ROUNDED,NATIVE_FRAME_SHADOW};
    for (effect_tiny_shadow=0;effect_tiny_shadow<=1;++effect_tiny_shadow)
        for (size_t op=0;op<2;++op) for (int add=0;add<(op==0 ? 2 : 1);++add)
            for (int opaque=0;opaque<=1;++opaque) {
                effect_custom_begin(ops[op],effect_tiny_shadow ? 1 : 2,opaque,0);
                effect_shadow_mode=add ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
                rmgui_rect_t all={0,0,effect_fixture.reference.width,effect_fixture.reference.height};
                effect_custom_reference(effect_large_shadow_paint,all,0);
                effect_custom_frame(native,effect_large_shadow_paint,-1);
                CHECK(effect_stats.root_copies==0 && effect_stats.readbacks==0);
                CHECK(effect_stats.blur_chains==0 && effect_stats.blur_working_pixels==0);
                CHECK(effect_frame_passes==1 && effect_stats.instances==(size_t)(op==0 && !effect_tiny_shadow ? 2 : 1));
                effect_result(effect_tiny_shadow ? "one-pixel-silhouette-blur9-amplitude-row-ownership" :
                    op==0 ? "overlapping-large-glow-blur9-analytic-profile" : "large-frame-blur9-analytic-profile",0);
            }
}

static int effect_precision_radius;

static void effect_frame_precision_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    int radius=effect_precision_radius;
    rmgui_draw_frame_shadow_to(target,(rmgui_rect_t){-radius,8,2*radius,2*radius},
        (rmgui_rect_t){0,0,target->width,target->height},radius,0,(rmgui_color_t){255,255,255,255});
}

static void effect_frame_precision(rmgui_native_t *native)
{
    effect_precision_radius=2048;
    for (int opaque=0;opaque<=1;++opaque) {
        effect_custom_begin(NATIVE_FRAME_SHADOW,1,opaque,0);
        effect_custom_reference(effect_frame_precision_paint,(rmgui_rect_t){0,0,64,56},0);
        effect_custom_frame(native,effect_frame_precision_paint,-1);
        CHECK(effect_stats.blur_chains==0 && effect_stats.root_copies==0 && effect_stats.readbacks==0);
        CHECK(effect_frame_passes==1);
        effect_result("frame-radius2048-clipped-direct-float-boundary",0);
    }
    effect_precision_radius=2049;
    effect_custom_begin(NATIVE_FRAME_SHADOW,1,0,0);
    rmgui_target_t target=record_begin(&effect_record,64,56);
    rmgui_fb_fill_rect_to(&target,(rmgui_rect_t){0,0,64,56},(rmgui_color_t){239,17,37,255});
    effect_frame_precision_paint(&target,-1);
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    size_t draws=traced_draws,pass_count=traced_passes,uploads=traced_upload_copies;
    rmgui_native_stats_t before=rmgui_native_stats(native);
    rmgui_native_prepare_desc_t frame={.width=64,.height=56,.transparent_initial=1};
    CHECK(rmgui_native_prepare(native,&effect_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
    rmgui_native_status_t status=rmgui_native_status(native);
    CHECK(status.opcode==RMGUI_CMD_FRAME_SHADOW && status.command_index==1);
    CHECK(traced_draws==draws && traced_passes==pass_count && traced_upload_copies==uploads);
    rmgui_native_stats_t after=rmgui_native_stats(native);
    CHECK(memcmp(&before,&after,sizeof before)==0);
    ++effect_cases; ++effect_frames;
    puts("PASS native-effects case=frame-radius2049-refused-before-prefix-gpu-work contract=display-unorm-v1");
}

static int effect_black_case,effect_black_changed;
static const struct { int alpha,support,radius; rmgui_rect_t rect; } effect_black_cases[]={
    {0,12,6,{12,10,32,28}}, {1,1,0,{12,10,32,28}},
    {110,12,6,{12,10,32,28}}, {255,0,-7,{12,10,32,28}},
    {255,16384,1000,{31,27,1,1}}, {110,12,2048,{-2048,8,4096,4096}},
    {255,1,0,{-40,-30,1,1}}, {110,12,6,{-7,-5,32,28}}};

static rmgui_rect_t effect_black_rect(void)
{
    int s=effect_fixture.scale;
    rmgui_rect_t rect=effect_black_cases[effect_black_case].rect;
    if (effect_black_case!=5) {
        rect.x*=s; rect.y*=s; rect.w*=s; rect.h*=s;
    }
    return rect;
}

static rmgui_rect_t effect_black_clip(void)
{
    int s=effect_fixture.scale;
    return (rmgui_rect_t){(effect_black_changed ? 7 : 3)*s,5*s,49*s,43*s};
}

static void effect_frame_coverage_exact(rmgui_rect_t rect,rmgui_rect_t clip,int radius)
{
    native_fixture *f=&effect_fixture;
    if (radius>rect.w/2) radius=rect.w/2;
    if (radius>rect.h/2) radius=rect.h/2;
    if (radius<0) radius=0;
    clip=rmgui_rect_intersect(clip,fixture_clip(f,-1));
    for (int y=0;y<f->reference.height;++y) for (int x=0;x<f->reference.width;++x) {
        if (!contains(clip,x,y) || !contains(rect,x,y)) continue;
        int64_t row=(int64_t)y-rect.y,edge=rect.h-1-row;
        int64_t column=(int64_t)x-rect.x,near_x=rect.w-1-column;
        if (row<edge) edge=row;
        if (column<near_x) near_x=column;
        int64_t dx=radius-near_x,dy=radius-edge;
        if (edge>=radius || near_x>=radius || dx*dx+dy*dy<=(int64_t)radius*radius)
            f->regions[(size_t)y*(size_t)f->reference.width+(size_t)x]|=NATIVE_REGION_COVERAGE_EXACT;
    }
}

static void effect_black_frame_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    rmgui_color_t color={0,0,0,(uint8_t)effect_black_cases[effect_black_case].alpha};
    if (effect_black_changed) color.a=(uint8_t)(255-color.a);
    rmgui_draw_frame_shadow_to(target,effect_black_rect(),effect_black_clip(),
        effect_black_cases[effect_black_case].radius,effect_black_cases[effect_black_case].support,color);
}

static void effect_black_frames(rmgui_native_t *native)
{
    for (effect_black_case=0;effect_black_case<8;++effect_black_case)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int frame=0;frame<4;++frame) {
                effect_black_changed=frame==3;
                effect_custom_begin(NATIVE_FRAME_SHADOW,scale,opaque,0);
                rmgui_rect_t all={0,0,effect_fixture.reference.width,effect_fixture.reference.height};
                effect_custom_reference(effect_black_frame_paint,all,0);
                effect_frame_coverage_exact(effect_black_rect(),effect_black_clip(),
                    effect_black_cases[effect_black_case].radius);
                effect_custom_frame(native,effect_black_frame_paint,-1);
                effect_result("black-frame-alpha-support-radius-clip-fresh-frame",0);
                if (effect_black_case==1 && frame==0) for (int raised=0;raised<=1;++raised) {
                    effect_custom_frame(native,effect_black_frame_paint,-1);
                    size_t changed=0,retained=0;
                    int local_max=0,width=effect_fixture.reference.width;
                    rmgui_rect_t rect=effect_black_rect();
                    for (int y=0;y<effect_fixture.reference.height;++y) for (int x=0;x<width;++x) {
                        size_t p=(size_t)y*(size_t)width+(size_t)x;
                        if ((effect_fixture.regions[p]&NATIVE_REGION_COVERAGE_EXACT) &&
                            x<rect.x+rect.w/2) {
                            CHECK(effect_fixture.coverage[p]==1 && effect_coverage[p]==1);
                            effect_coverage[p]=(uint8_t)(raised ? 2 : 0);
                            ++changed;
                        } else if (effect_coverage[p]) ++retained;
                        int delta=abs((int)effect_fixture.coverage[p]-effect_coverage[p]);
                        if (delta>local_max) local_max=delta;
                    }
                    CHECK(changed>0 && retained>0 && local_max==1);
                    CHECK(memcmp(effect_pixels,effect_saved,effect_fixture.reference.stride*
                        (size_t)effect_fixture.reference.height)==0);
                    native_report report;
                    CHECK(!effect_compare(&report) && report.failed_metric &&
                        strcmp(report.failed_metric,"exact_coverage_max")==0 &&
                        report.failed_value==1 && report.failed_threshold==0);
                    effect_result(raised ? "standalone-exact-alpha1-interior-raised-to2" :
                        "standalone-exact-alpha1-interior-erased-other-coverage-retained",1);
                }
            }
}

static int effect_encoded_support,effect_encoded_changed;

static rmgui_rect_t effect_encoded_clip(void)
{
    int s=effect_fixture.scale;
    return (rmgui_rect_t){(effect_encoded_changed ? 7 : 3)*s,5*s,49*s,43*s};
}

static void effect_encoded_frame_paint(rmgui_target_t *target,int fault)
{
    (void)fault;
    int s=effect_fixture.scale;
    rmgui_draw_frame_shadow_to(target,(rmgui_rect_t){31*s,27*s,s,s},effect_encoded_clip(),0,64,
        (rmgui_color_t){0,0,0,255});
    rmgui_draw_command_t *command=&effect_record.commands[effect_record.stream.command_count-1];
    rmgui_target_array_args_t array;
    rmgui_target_shadow_args_t shadow;
    memcpy(&array,command->data,sizeof array);
    memcpy(&shadow,effect_record.payload.bytes+array.offset,sizeof shadow);
    shadow.blur=effect_encoded_support;
    memcpy(effect_record.payload.bytes+array.offset,&shadow,sizeof shadow);
}

static void effect_encoded_frames(rmgui_native_t *native)
{
    unsigned positive=0,negative=0,refused=0;
    for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
        for (int frame=0;frame<4;++frame) {
            effect_custom_begin(NATIVE_FRAME_SHADOW,scale,opaque,0);
            effect_encoded_changed=frame==3;
            int width=effect_fixture.reference.width,height=effect_fixture.reference.height;
            size_t pixels=(size_t)width*(size_t)height,bytes=pixels*4;
            memcpy(effect_fixture.rgba,effect_fixture.initial,bytes);
            rmgui_fb_t expected={width,height,effect_fixture.rgba};
            rmgui_target_t cpu=rmgui_target_cpu(&expected);
            rmgui_draw_fill_rect_to(&cpu,effect_encoded_clip(),(rmgui_color_t){0,0,0,255});
            for (int y=0;y<height;++y) for (int x=0;x<width;++x)
                effect_fixture.coverage[(size_t)y*(size_t)width+(size_t)x]=
                    contains(effect_encoded_clip(),x,y) ? 255 : 0;
            effect_custom_metadata((rmgui_rect_t){0,0,width,height},0);
            effect_frame_coverage_exact(effect_encoded_clip(),effect_encoded_clip(),0);
            effect_encoded_support=16384;
            effect_custom_frame(native,effect_encoded_frame_paint,-1);
            CHECK(memcmp(effect_pixels,effect_fixture.rgba,bytes)==0);
            CHECK(memcmp(effect_coverage,effect_fixture.coverage,pixels)==0);
            ++positive; effect_result("encoded-frame-support16384-authored-clip-coverage",0);
            effect_encoded_support=64;
            effect_custom_frame(native,effect_encoded_frame_paint,-1);
            CHECK(memcmp(effect_coverage,effect_fixture.coverage,pixels)!=0);
            ++negative; effect_result("encoded-frame-wrong-support64",1);
            for (int invalid=0;invalid<2;++invalid) {
                effect_encoded_support=invalid ? 16385 : -1;
                rmgui_target_t target=record_begin(&effect_record,width,height);
                rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){0,0,width,height},
                    (rmgui_color_t){239,17,37,255});
                effect_encoded_frame_paint(&target,-1);
                CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
                size_t draws=traced_draws,passes=traced_passes,uploads=traced_upload_copies;
                size_t writes=effect_buffer_writes;
                rmgui_native_prepare_desc_t f={.width=width,.height=height,.transparent_initial=1};
                CHECK(rmgui_native_prepare(native,&effect_record.stream,&f)==RMGUI_NATIVE_REFUSED);
                rmgui_native_status_t status=rmgui_native_status(native);
                CHECK(status.opcode==RMGUI_CMD_FRAME_SHADOW && status.command_index==1);
                CHECK(traced_draws==draws && traced_passes==passes && traced_upload_copies==uploads);
                CHECK(effect_buffer_writes==writes);
                ++refused; ++effect_cases; ++effect_frames;
            }
        }
    printf("PASS native-effects case=encoded-frame-support16384 exact-color-and-standalone-coverage=%u wrong-support64-rejected=%u invalid-minus1-and16385-refused-before-prefix=%u traced-buffer-writes=%zu contract=display-unorm-v1\n",
        positive,negative,refused,effect_buffer_writes);
}

static int effect_affine_shadow_kind,effect_affine_empty,effect_affine_identity;
static rmgui_layer_filter_t effect_affine_filter;
static uint8_t effect_hollow_geometry[BYTES];

static rmgui_layer_transform_t effect_affine_transform(void)
{
    rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
    int s=effect_fixture.scale;
    transform.opacity=137;
    transform.filter=effect_affine_filter;
    if (!effect_affine_identity) {
        transform.rotation_turns_q16=Q/16;
        transform.scale_x_q16=5*Q/4; transform.scale_y_q16=3*Q/4;
        transform.offset_x_q16=s*Q/4; transform.offset_y_q16=-s*Q/2;
        transform.pivot_x_q16=3*s*Q/2; transform.pivot_y_q16=-s*Q/4;
    }
    return transform;
}

static void effect_affine_layer_paint(rmgui_target_t *parent,int fault)
{
    native_fixture *f=&effect_fixture;
    int s=f->scale;
    rmgui_fb_t fb={32*s,28*s,effect_child_pixels[0]};
    memset(fb.pixels,0,(size_t)fb.width*(size_t)fb.height*4);
    rmgui_target_t child=parent->kind==RMGUI_TARGET_CPU ? rmgui_target_cpu(&fb) :
        record_begin(&effect_child,fb.width,fb.height);
    rmgui_layer_transform_t transform=effect_affine_transform();
    if (!effect_affine_empty)
        child_paint(&child,s,0,fault==NATIVE_OMIT_ISOLATION ? 137 : 255);
    if (fault==NATIVE_OMIT_ISOLATION) transform.opacity=255;
    rmgui_layer_shadow_t shadow={3*s,4*s,{7*s,7*s,7*s,7*s},2*s,{131,53,211,157},
        effect_affine_shadow_kind==2 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER};
    CHECK(rmgui_layer_composite_to(parent,&child,(rmgui_rect_t){16*s,13*s,32*s,28*s},
        fixture_clip(f,-1),&transform,effect_affine_shadow_kind ? &shadow : NULL)==0);
}

static void effect_hollow_provenance(void)
{
    native_fixture *f=&effect_fixture;
    int s=f->scale,width=f->reference.width,height=f->reference.height;
    rmgui_fb_t local={32*s,28*s,effect_child_pixels[1]};
    memset(local.pixels,0,(size_t)local.width*(size_t)local.height*4);
    rmgui_target_t shape=rmgui_target_cpu(&local);
    rmgui_draw_fill_rounded_to(&shape,(rmgui_rect_t){0,0,local.width,local.height},
        7*s,(rmgui_color_t){255,255,255,255});
    rmgui_fb_t geometry={width,height,effect_hollow_geometry};
    memset(geometry.pixels,0,(size_t)width*(size_t)height*4);
    rmgui_target_t target=rmgui_target_cpu(&geometry);
    rmgui_layer_transform_t transform=effect_affine_transform();
    transform.opacity=255;
    transform.offset_x_q16+=3*s*Q; transform.offset_y_q16+=4*s*Q;
    CHECK(rmgui_layer_composite_to(&target,&shape,(rmgui_rect_t){16*s,13*s,32*s,28*s},
        fixture_clip(f,-1),&transform,NULL)==0);
    size_t hollow_pixels=0,support=0;
    for (int i=0;i<width*height;++i) {
        support+=f->coverage[i];
        if (effect_hollow_geometry[4*i+3]==255) {
            CHECK(f->coverage[i]==0 && memcmp(f->rgba+4*i,f->initial+4*i,4)==0);
            f->regions[i]|=NATIVE_REGION_UNTOUCHED;
            ++hollow_pixels;
        }
    }
    CHECK(hollow_pixels>0 && support>0);
}

static void effect_affine_layers(rmgui_native_t *native)
{
    effect_affine_empty=0; effect_affine_identity=0;
    for (effect_affine_shadow_kind=0;effect_affine_shadow_kind<3;++effect_affine_shadow_kind)
        for (int filtered=0;filtered<=1;++filtered) for (int scale=1;scale<=2;++scale)
            for (int opaque=0;opaque<=1;++opaque) for (int variant=0;variant<3;++variant) {
                effect_affine_filter=filtered ? RMGUI_LAYER_FILTER_BILINEAR : RMGUI_LAYER_FILTER_NEAREST;
                native_class op=effect_affine_shadow_kind ? NATIVE_LAYER_SHADOW : NATIVE_LAYER;
                effect_custom_begin(op,scale,opaque,variant);
                effect_custom_reference(effect_affine_layer_paint,fixture_clip(&effect_fixture,-1),0);
                effect_custom_frame(native,effect_affine_layer_paint,-1);
                CHECK(effect_stats.layers_rendered==1 && effect_stats.root_copies==0 && effect_stats.readbacks==0);
                effect_result(effect_affine_shadow_kind==0 ? "affine-layer-rotation-scale-pivot-opacity-once" :
                    effect_affine_shadow_kind==1 ? "affine-layer-shadow-over" : "affine-layer-shadow-add",0);
            }
    effect_affine_shadow_kind=0; effect_affine_filter=RMGUI_LAYER_FILTER_BILINEAR;
    effect_custom_begin(NATIVE_LAYER,1,0,0);
    effect_custom_reference(effect_affine_layer_paint,fixture_clip(&effect_fixture,-1),0);
    effect_custom_frame(native,effect_affine_layer_paint,NATIVE_OMIT_ISOLATION);
    effect_result("affine-per-child-opacity-instead-of-group-opacity",1);
    effect_affine_empty=1; effect_affine_shadow_kind=2;
    for (effect_affine_identity=0;effect_affine_identity<=1;++effect_affine_identity)
        for (int filtered=0;filtered<=1;++filtered) for (int scale=1;scale<=2;++scale)
            for (int opaque=0;opaque<=1;++opaque) {
                effect_affine_filter=filtered ? RMGUI_LAYER_FILTER_BILINEAR : RMGUI_LAYER_FILTER_NEAREST;
                effect_custom_begin(NATIVE_LAYER_SHADOW,scale,opaque,0);
                effect_custom_reference(effect_affine_layer_paint,fixture_clip(&effect_fixture,-1),0);
                effect_hollow_provenance();
                effect_custom_frame(native,effect_affine_layer_paint,-1);
                CHECK(effect_stats.root_copies==0 && effect_stats.readbacks==0);
                size_t support=0;
                for (int i=0;i<effect_fixture.reference.width*effect_fixture.reference.height;++i)
                    support+=effect_coverage[i];
                CHECK(support>0);
                effect_result("empty-child-add-shadow-declared-silhouette-integer-hollow",0);
            }
    effect_affine_empty=0; effect_affine_identity=0;
}

typedef struct {
    const char *name;
    int width,height,scene;
    rmgui_rect_t damage,capture,root;
} effect_root_case;

static uint8_t effect_root_capture_pixels[BYTES],effect_root_capture_saved[BYTES];
static uint8_t effect_root_child_pixels[BYTES],effect_root_child_saved[BYTES];
static uint8_t effect_root_full_pixels[BYTES],effect_root_output_saved[BYTES];
static rmgui_fb_t effect_root_capture,effect_root_child_capture;

static void effect_root_blur(rmgui_target_t *target,rmgui_rect_t src,rmgui_rect_t dst,float sigma)
{
    rmgui_rect_t all={0,0,target->width,target->height};
    rmgui_blur_desc_t desc={.source_rect=src,.rect=dst,.clip=all,.mask=dst,
        .shape_rect=dst,.sigma=sigma,.tint={251,193,229,191}};
    CHECK(rmgui_backdrop_blur_to(target,&desc,effect_cpu_scratch,sizeof effect_cpu_scratch)==0);
}

enum { CAPTURE_NEAREST, CAPTURE_FILTERED, CAPTURE_GAUSSIAN, CAPTURE_ORDERED,
    CAPTURE_IMPORT, CAPTURE_TILE, CAPTURE_DEAD };

static rmgui_rect_t effect_capture_liveness_frame(rmgui_native_t *native,int scene)
{
    const rmgui_rect_t all={0,0,64,56},from={-3,5,16,16},local={0,0,16,16};
    const rmgui_color_t white={255,255,255,255};
    rmgui_target_t root=record_begin(&effect_record,64,56);
    rmgui_fb_blit_to(&root,&effect_source,0,0);
    size_t capture=effect_record.stream.resource_count;
    rmgui_capture_to(&root,from,&effect_capture);
    rmgui_fb_fill_rect_to(&root,from,(rmgui_color_t){213,16,19,255});
    switch (scene) {
    case CAPTURE_NEAREST:
        rmgui_fb_blit_to(&root,&effect_capture,38,28);
        rmgui_fb_blit_to(&root,&effect_capture,34,25);
        break;
    case CAPTURE_FILTERED:
        rmgui_fb_blit_filtered_to(&root,&effect_capture,(rmgui_rect_t){2,1,12,12},
            (rmgui_rect_t){40,30,24,24},all);
        break;
    case CAPTURE_GAUSSIAN: {
        rmgui_rect_t dst={37,28,16,16};
        rmgui_composite_source_t source={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_capture};
        rmgui_blur_desc_t desc={.source_rect=local,.rect=dst,.clip=all,.mask=dst,
            .sigma=1,.tint=white};
        CHECK(rmgui_image_blur_to(&root,&source,&desc,NULL,0)==0);
        break;
    }
    case CAPTURE_ORDERED:
        rmgui_fb_blit_to(&root,&effect_capture,24,13);
        effect_root_blur(&root,(rmgui_rect_t){30,19,2,2},*effect_damage,0.1f);
        break;
    case CAPTURE_IMPORT: {
        rmgui_target_t child=record_begin(&effect_child,16,16);
        effect_child.resources[effect_child.stream.resource_count++]=effect_record.resources[capture];
        effect_child.resources[0].offset=SIZE_MAX;
        rmgui_fb_blit_to(&child,&effect_capture,0,0);
        rmgui_layer_transform_t identity=RMGUI_LAYER_IDENTITY;
        CHECK(rmgui_layer_composite_to(&root,&child,(rmgui_rect_t){38,28,16,16},all,&identity,NULL)==0);
        break;
    }
    case CAPTURE_TILE:
        CHECK(rmgui_draw_tile_to(&root,all,(rmgui_rect_t){38,28,16,16},&effect_capture,
            local,38,28,100,white)==0);
        break;
    case CAPTURE_DEAD: {
        /* Neither this consumer nor the backdrop following it observes the
         * capture. An unrelated Gaussian still needs its no-root clip. */
        rmgui_fb_blit_to(&root,&effect_capture,24,13);
        effect_root_blur(&root,(rmgui_rect_t){27,16,8,8},(rmgui_rect_t){52,46,8,8},1);
        rmgui_composite_source_t source={.kind=RMGUI_COMPOSITE_IMAGE,.value.image=&effect_source};
        rmgui_blur_desc_t desc={.source_rect=all,.rect=all,.clip=*effect_damage,.mask=all,
            .sigma=0.1f,.tint=white};
        CHECK(rmgui_image_blur_to(&root,&source,&desc,NULL,0)==0);
        break;
    }
    }
    CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
    memset(effect_capture_pixels,0xA7,sizeof effect_capture_pixels);
    effect_render(native);
    rmgui__gpu_slot_id target=native->resource_map[capture];
    for (size_t i=0;i<native->writer.pass_count;++i) {
        const rmgui__native_pass_t *pass=&native->writer.passes[i];
        if (pass->kind==RMGUI_NATIVE_PASS_COPY && pass->target==target) return pass->region;
    }
    return (rmgui_rect_t){0};
}

static void effect_capture_liveness(rmgui_native_t *native)
{
    const char *names[]={"nearest-union","bilinear-halo","gaussian-halo","ordered-use","import","tile"};
    const rmgui_rect_t damage={42,33,2,2};
    effect_damage=&damage;
    effect_custom_begin(NATIVE_CAPTURE,1,1,0);
    effect_blur_pattern();
    for (int scene=CAPTURE_NEAREST;scene<CAPTURE_DEAD;++scene) {
        effect_gpu_only=0;
        rmgui_rect_t full=effect_capture_liveness_frame(native,scene);
        CHECK(full.w==16 && full.h==16 && effect_stats.readbacks==1);
        memcpy(effect_saved,effect_pixels,64*56*4);
        effect_gpu_only=1;
        rmgui_rect_t crop=effect_capture_liveness_frame(native,scene);
        CHECK(effect_stats.capture_copies==1 && effect_sentinel());
        CHECK(memcmp(effect_saved,effect_pixels,64*56*4)==0);
        if (scene==CAPTURE_NEAREST) {
            rmgui_rect_t expected={4,5,6,5};
            CHECK(memcmp(&crop,&expected,sizeof expected)==0 && effect_stats.copied_pixels==30);
            expected=(rmgui_rect_t){1,10,43,25};
            rmgui_rect_t region=rmgui__native_root_region(native);
            CHECK(memcmp(&region,&expected,sizeof expected)==0);
        } else if (scene==CAPTURE_FILTERED) {
            rmgui_rect_t expected={2,2,3,2};
            CHECK(memcmp(&crop,&expected,sizeof expected)==0 && effect_stats.copied_pixels==6);
        } else if (scene==CAPTURE_IMPORT || scene==CAPTURE_TILE) {
            CHECK(crop.w==16 && crop.h==16 && effect_stats.copied_pixels==256);
        } else {
            CHECK(crop.w>2 && crop.h>2 && (size_t)crop.w*crop.h<256);
            CHECK(effect_stats.blur_chains==1);
        }
        ++effect_cases;
        printf("PASS native-effects case=capture-liveness-%s crop=%d,%d,%d,%d\n",
            names[scene],crop.x,crop.y,crop.w,crop.h);
    }
    effect_gpu_only=0;
    (void)effect_capture_liveness_frame(native,CAPTURE_DEAD);
    memcpy(effect_saved,effect_pixels,64*56*4);
    effect_gpu_only=1;
    effect_no_initial=1;
    rmgui_rect_t crop=effect_capture_liveness_frame(native,CAPTURE_DEAD);
    CHECK(crop.w==0 && effect_stats.capture_copies==0 && effect_stats.root_copies==0 &&
        effect_stats.blur_chains==1 && effect_sentinel());
    CHECK(rmgui__native_root_target(native)==RMGUI_GPU_SLOT_INVALID);
    for (int y=damage.y;y<damage.y+damage.h;++y) {
        size_t pos=4u*(64*y+damage.x);
        CHECK(memcmp(effect_saved+pos,effect_pixels+pos,(size_t)damage.w*4)==0);
    }
    ++effect_cases;
    puts("PASS native-effects case=capture-liveness-dead-no-root");
    effect_no_initial=0; effect_gpu_only=0; effect_damage=NULL;
}

static rmgui_target_t effect_root_record(const effect_root_case *test)
{
    rmgui_target_t target=record_begin(&effect_record,test->width,test->height);
    rmgui_rect_t all={0,0,test->width,test->height};
    if (test->scene) {
        rmgui_fb_fill_rect_to(&target,all,(rmgui_color_t){211,37,139,71});
        rmgui_draw_fill_rounded_to(&target,(rmgui_rect_t){29,13,26,35},9,
            (rmgui_color_t){13,239,73,137});
        rmgui_draw_fill_rounded_to(&target,(rmgui_rect_t){4,3,39,32},11,
            (rmgui_color_t){251,179,17,113});
    }
    if (test->scene==2) {
        effect_root_blur(&target,(rmgui_rect_t){8,8,8,8},(rmgui_rect_t){40,20,8,8},0);
        effect_root_blur(&target,(rmgui_rect_t){40,20,8,8},(rmgui_rect_t){10,10,8,8},0);
    }
    if (test->scene==3 || test->scene==4) {
        effect_root_blur(&target,(rmgui_rect_t){8,8,48,36},(rmgui_rect_t){61,39,16,12},
            test->scene==3 ? 0 : 12);
        effect_root_blur(&target,(rmgui_rect_t){61,39,16,12},(rmgui_rect_t){13,17,12,14},4);
        effect_root_blur(&target,(rmgui_rect_t){13,17,12,14},(rmgui_rect_t){63,41,8,8},0);
    }
    if (test->scene==5) {
        rmgui_target_t child=record_begin(&effect_child,32,28);
        rmgui_fb_fill_rect_to(&child,(rmgui_rect_t){0,0,32,28},(rmgui_color_t){47,113,239,137});
        effect_root_blur(&child,(rmgui_rect_t){3,5,16,14},(rmgui_rect_t){11,9,16,14},4);
        rmgui_capture_to(&child,(rmgui_rect_t){2,3,16,16},&effect_root_child_capture);
        rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
        transform.rotation_turns_q16=Q/16;
        transform.scale_x_q16=5*Q/4; transform.scale_y_q16=3*Q/4;
        transform.opacity=173;
        CHECK(rmgui_layer_composite_to(&target,&child,(rmgui_rect_t){24,15,32,28},
            all,&transform,NULL)==0);
        effect_root_blur(&target,(rmgui_rect_t){17,9,48,40},(rmgui_rect_t){41,31,20,16},4);
    }
    rmgui_capture_to(&target,test->capture,&effect_root_capture);
    return target;
}

static size_t effect_root_scissors(rmgui_native_t *native,rmgui_rect_t expected_region,int opaque)
{
    rmgui__gpu_store_view_t view;
    CHECK(rmgui__gpu_store_view(native->store,rmgui__native_root_target(native),&view));
    size_t count=0,area=0,next=0;
    for (size_t i=0;i<effect_root_trace_count;++i) {
        const effect_pass_trace *p=&effect_root_trace[i];
        if (p->attachment.id!=view.attachment.id) continue;
        while (next<native->writer.pass_count &&
            native->writer.passes[next].target!=rmgui__native_root_target(native)) ++next;
        CHECK(next<native->writer.pass_count);
        const rmgui__native_pass_t *planned=&native->writer.passes[next++];
        CHECK(memcmp(&planned->region,&expected_region,sizeof expected_region)==0);
        if (planned->dependency_count ||
            (planned->run_count && expected_region.w>0 && expected_region.h>0)) {
            CHECK(p->scissors==1);
            CHECK(memcmp(&p->scissor,&expected_region,sizeof expected_region)==0);
            rmgui_rect_t viewport={0,0,effect_fixture.reference.width,effect_fixture.reference.height};
            CHECK(memcmp(&p->viewport,&viewport,sizeof viewport)==0);
        } else CHECK(p->scissors==0 && p->draws==0);
        CHECK(p->load==(count ? SG_LOADACTION_LOAD : SG_LOADACTION_CLEAR));
        area+=(size_t)p->scissor.w*(size_t)p->scissor.h;
        ++count;
    }
    CHECK(count>0);
    if (opaque) CHECK(native->writer.passes[0].kind==RMGUI_NATIVE_PASS_COPY);
    return area;
}

static void effect_bounded_roots(rmgui_native_t *native,const char *pool)
{
    const effect_root_case tests[]={
        {"identity",96,64,0,{48,40,1,1},{32,16,4,4},{32,16,17,25}},
        {"partial-offcanvas",96,64,0,{48,40,1,1},{-3,5,5,4},{0,5,49,36}},
        {"empty-observable",96,64,0,{48,40,0,1},{101,5,3,4},{0,0,0,0}},
        {"left-offcanvas",96,64,0,{0,0,0,0},{-9,5,3,4},{0,0,0,0}},
        {"top-offcanvas",96,64,0,{0,0,0,0},{5,-9,3,4},{0,0,0,0}},
        {"bottom-offcanvas",96,64,0,{0,0,0,0},{5,70,3,4},{0,0,0,0}},
        {"edge-right",96,64,0,{0,0,0,0},{94,5,5,4},{94,5,2,4}},
        {"edge-top",96,64,0,{0,0,0,0},{5,-2,3,4},{5,0,3,2}},
        {"edge-bottom",96,64,0,{0,0,0,0},{5,62,3,4},{5,62,3,2}},
        {"translucent-base",96,64,1,{48,40,1,1},{32,16,4,4},{32,16,17,25}},
        {"chain",96,64,2,{10,10,2,2},{10,10,8,8},{8,8,40,20}},
        {"displaced-sigma0",96,64,3,{63,41,1,1},{61,39,16,12},{8,8,69,43}},
        {"displaced-reduced",96,64,4,{63,41,1,1},{61,39,16,12},{8,8,69,43}},
        {"transformed-child",96,64,5,{47,37,1,1},{41,31,20,16},{17,9,48,40}},
        {"npot-aa",97,65,1,{49,41,1,1},{31,15,5,7},{31,15,19,27}},
        {"full-root",96,64,1,{0,0,96,64},{32,16,4,4},{0,0,96,64}},
        {"negative-width",96,64,1,{48,40,-2,1},{32,16,4,4},{32,16,4,4}},
        {"negative-height",96,64,1,{48,40,1,-2},{32,16,4,4},{32,16,4,4}},
        {"extreme-positive",96,64,1,{INT_MAX,INT_MAX,INT_MAX,INT_MAX},{32,16,4,4},{32,16,4,4}},
        {"extreme-negative",96,64,1,{INT_MIN,INT_MIN,INT_MAX,INT_MAX},{32,16,4,4},{32,16,4,4}},
        {"extreme-crossing",96,64,1,{-1,-1,INT_MAX,INT_MAX},{32,16,4,4},{0,0,96,64}},
    };
    for (size_t i=0;i<sizeof tests/sizeof tests[0];++i) for (int opaque=0;opaque<=1;++opaque) {
        const effect_root_case *test=&tests[i];
        effect_custom_begin(NATIVE_COMPOSITE,1,opaque,0);
        effect_fixture.reference=(native_image){effect_fixture.rgba,test->width,test->height,
            (size_t)test->width*4};
        size_t bytes=(size_t)test->width*(size_t)test->height*4;
        for (int y=0;y<test->height;++y) for (int x=0;x<test->width;++x) {
            uint8_t *p=effect_fixture.initial+4*(y*test->width+x);
            p[0]=(uint8_t)(x*17+y*3); p[1]=(uint8_t)(x*7+y*19);
            p[2]=(uint8_t)(x*11+y*5); p[3]=255;
            if (!opaque) memset(p,0,4);
        }
        effect_root_capture=(rmgui_fb_t){test->capture.w,test->capture.h,effect_root_capture_pixels};
        effect_root_child_capture=(rmgui_fb_t){16,16,effect_root_child_pixels};
        size_t capture_bytes=(size_t)test->capture.w*(size_t)test->capture.h*4;
        effect_damage=&test->damage;
        effect_trace_root=1; effect_root_trace_count=0;
        (void)effect_root_record(test);
        CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
        effect_render(native);
        effect_trace_root=0;
        rmgui_native_stats_t bounded=effect_stats;
        size_t bounded_area=effect_root_scissors(native,test->root,opaque);
        memcpy(effect_root_output_saved,effect_pixels,bytes);
        memcpy(effect_root_capture_saved,effect_root_capture_pixels,capture_bytes);
        memcpy(effect_root_child_saved,effect_root_child_pixels,16*16*4);
        if (i==0) for (int y=0;y<4;++y) for (int x=0;x<4;++x)
            CHECK(memcmp(effect_root_capture_pixels+4*(y*4+x),
                effect_fixture.initial+4*((y+16)*test->width+x+32),4)==0);
        if (i==1) for (int y=0;y<4;++y) for (int x=0;x<5;++x) {
            const uint8_t *expected_pixel=x<3 ? (const uint8_t[4]){0,0,0,0} :
                effect_fixture.initial+4*((y+5)*test->width+x-3);
            CHECK(memcmp(effect_root_capture_pixels+4*(y*5+x),expected_pixel,4)==0);
        }
        if (i>=2 && i<=5)
            for (size_t p=0;p<capture_bytes;++p) CHECK(effect_root_capture_pixels[p]==0);
        rmgui_target_t target=effect_root_record(test);
        rmgui_fb_t full={test->width,test->height,effect_root_full_pixels};
        /* The extra observation forces full root replay without changing any pixels. */
        rmgui_capture_to(&target,(rmgui_rect_t){0,0,test->width,test->height},&full);
        CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
        effect_trace_root=1; effect_root_trace_count=0;
        effect_render(native);
        effect_trace_root=0;
        rmgui_rect_t full_region={0,0,test->width,test->height};
        size_t full_area=effect_root_scissors(native,full_region,opaque);
        CHECK(memcmp(effect_root_output_saved,effect_pixels,bytes)==0);
        CHECK(memcmp(effect_root_capture_saved,effect_root_capture_pixels,capture_bytes)==0);
        if (test->scene==5) CHECK(memcmp(effect_root_child_saved,effect_root_child_pixels,16*16*4)==0);
        size_t canvas=(size_t)test->width*(size_t)test->height;
        size_t root=(size_t)test->root.w*(size_t)test->root.h;
        CHECK(effect_stats.dependency_pixels-bounded.dependency_pixels==canvas-root);
        CHECK(effect_stats.copied_pixels-bounded.copied_pixels==canvas);
        CHECK(effect_stats.capture_copies==bounded.capture_copies+1);
        CHECK(effect_stats.readbacks==bounded.readbacks+1);
        printf("PASS native-effects case=bounded-root-%s pool=%s opaque=%d exact-output-bytes=%zu exact-capture-bytes=%zu root=%d,%d,%d,%d root-scissor-area=%zu full-root-scissor-area=%zu dependency-pixels=%zu full-dependency-pixels=%zu contract=display-unorm-v1\n",
            test->name,pool,opaque,bytes,capture_bytes,test->root.x,test->root.y,test->root.w,
            test->root.h,bounded_area,full_area,bounded.dependency_pixels,effect_stats.dependency_pixels);
        ++effect_cases;
        effect_damage=NULL;
    }
}

static void effect_root_refusals(rmgui_native_t *native)
{
    const effect_root_case test={"missing-initial",96,64,0,{0,0,0,0},{101,5,3,4},{0,0,0,0}};
    effect_root_capture=(rmgui_fb_t){3,4,effect_root_capture_pixels};
    memset(effect_root_capture_pixels,0xA7,3*4*4);
    rmgui_native_status_t statuses[2];
    rmgui_native_stats_t before=rmgui_native_stats(native);
    size_t pass_count=traced_passes;
    for (int full=0;full<=1;++full) {
        rmgui_target_t target=effect_root_record(&test);
        rmgui_fb_t capture={96,64,effect_root_full_pixels};
        if (full) rmgui_capture_to(&target,(rmgui_rect_t){0,0,96,64},&capture);
        CHECK(rmgui_target_finish(&effect_record.stream)==RMGUI_TARGET_OK);
        rmgui_native_prepare_desc_t frame={.width=96,.height=64,.damage=&test.damage};
        CHECK(rmgui_native_prepare(native,&effect_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
        statuses[full]=rmgui_native_status(native);
        rmgui_native_stats_t after=rmgui_native_stats(native);
        CHECK(memcmp(&before,&after,sizeof before)==0 && traced_passes==pass_count);
        for (size_t p=0;p<3*4*4;++p) CHECK(effect_root_capture_pixels[p]==0xA7);
        ++effect_frames;
    }
    CHECK(statuses[0].result==statuses[1].result && statuses[0].opcode==statuses[1].opcode &&
        statuses[0].command_index==statuses[1].command_index && statuses[0].capacity==statuses[1].capacity);
    ++effect_cases;
    printf("PASS native-effects case=bounded-root-empty-missing-initial-preserves-refusal-and-capture contract=display-unorm-v1\n");
}

int main(void)
{
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=2048,.view_pool_size=4096,.buffer_pool_size=256});
    CHECK(sg_isvalid());
    glGenFramebuffers(1,&effect_readback_fbo);
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=effect_trace_draw,.draw_ex=effect_trace_draw_ex,
        .begin_pass=effect_trace_pass,.copy_buffer_to_image=trace_upload_copy,
        .write_buffer_transient=effect_trace_buffer_write,
        .apply_viewport=effect_trace_viewport,.apply_scissor_rect=effect_trace_scissor});
    rmgui_native_pool_t images[]={{128,128,8}},masks[]={{64,64,4}},surfaces[]={{256,256,48}};
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=128,.upload_bytes=4*1024*1024,
        .atlas_width=128,.atlas_height=128,.glyphs=16,.resource_width=256,.resource_height=256,
        .image_pools=images,.image_pool_count=1,.mask_pools=masks,.mask_pool_count=1,
        .surface_pools=surfaces,.surface_pool_count=1,.readback=effect_readback},
        .vertices=4096,.indices=8192,.parameters=16384,.runs=1024,.passes=1024,.dependencies=1024};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    size_t draws_before=traced_draws,passes_before=traced_passes;
    effect_inventory(native); effect_isolation(native); effect_blurs(native);
    effect_ordered_blurs(native);
    effect_imports(native); effect_ambiguous_imports(native);
    effect_particle_controls(native); effect_particle_components(native); effect_cropped_children(native);
    effect_captures(native); effect_external_minification(native);
    effect_thin_blurs(native); effect_sigma_zero_shapes(native); effect_outside_damage(native);
    effect_cropped_blur_work(native); effect_blur_frontier(native);
    effect_zero_captures(native); effect_capture_failures(native);
    effect_large_shadows(native);
    effect_frame_precision(native);
    effect_black_frames(native);
    effect_encoded_frames(native);
    effect_affine_layers(native);
    effect_bounded_roots(native,"oversized");
    effect_capture_liveness(native);
    effect_root_refusals(native);
    rmgui_native_release(native);
    rmgui_native_pool_t exact_surfaces[]={{96,64,48},{97,65,48},{256,256,48}};
    desc.storage.surface_pools=exact_surfaces; desc.storage.surface_pool_count=3;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    effect_bounded_roots(native,"exact");
    rmgui_native_release(native);
    glDeleteFramebuffers(1,&effect_readback_fbo);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-effects software acceptance cases=%zu negative-controls=%zu frames=%zu metric-failures=%zu contract=display-unorm-v1\n",
        effect_failures ? "FAIL" : "PASS",effect_cases,effect_controls,effect_frames,effect_failures);
    printf("MEASURED native-effects scope=consumed-including-standalone-coverage-and-controls frames=%zu instances=%zu root-copies=%zu capture-copies=%zu copied-pixels=%zu readbacks=%zu readback-bytes=%zu\n",
        effect_consumed_frames,effect_consumed_instances,effect_consumed_root_copies,
        effect_consumed_capture_copies,effect_consumed_copied_pixels,
        effect_consumed_readbacks,effect_consumed_readback_bytes);
    printf("MEASURED native-effects scope=all-frame-gpu-work-including-prepare-cancel-and-failure draws=%zu passes=%zu runtime-capture-callbacks=%zu\n",
        traced_draws-draws_before,traced_passes-passes_before,effect_readback_calls);
    sg_shutdown(); context_close();
    return effect_failures ? 1 : 0;
}
