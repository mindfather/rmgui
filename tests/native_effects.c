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
static size_t effect_consumed_frames,effect_consumed_instances;
static size_t effect_consumed_root_copies,effect_consumed_capture_copies,effect_consumed_copied_pixels;
static size_t effect_consumed_readbacks,effect_consumed_readback_bytes;
static size_t effect_readback_fail_at;
static const rmgui_rect_t *effect_damage;
static int effect_standalone, effect_gpu_only, effect_cancel, effect_no_initial;
static const rmgui_native_external_t *effect_external;
static rmgui_native_stats_t effect_stats;

static rmgui_replay_result_t effect_readback(void *user, sg_image image,
    rmgui_rect_t region, void *pixels, size_t stride)
{
    (void)user;
    ++effect_readback_calls;
    if (effect_readback_fail_at==effect_readback_calls) {
        memset(pixels,0xEF,stride*(size_t)region.h);
        return RMGUI_REPLAY_BACKEND;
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
    if (f->opaque && !effect_standalone && !effect_no_initial) {
        initial=sg_make_image(&(sg_image_desc){.width=width,.height=height,
            .pixel_format=SG_PIXELFORMAT_RGBA8,.data.mip_levels[0]={f->initial,bytes}});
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
        if (f->opaque && !effect_standalone && !effect_no_initial)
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
    printf("%s native-effects case=%s class=%s scale=%d opaque=%d variant=%d negative=%d metric=%s value=%.9g limit=%.9g margin=%.9g omitted_support=%.9g legacy_edge_max=%.9g legacy_edge_mae=%.9g legacy_edge_pixels=%zu centroid=%.9g alpha-energy-error-percent=%.9g reference-alpha-energy=%.9g candidate-alpha-energy=%.9g reference-alpha-max=%.9g candidate-alpha-max=%.9g\n",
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
    if (effect_fixture.op==NATIVE_BACKDROP_BLUR)
        CHECK(effect_stats.root_copies==1 && effect_stats.copied_pixels==area);
    else CHECK(effect_stats.root_copies==0 && effect_stats.copied_pixels==0);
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
    double visible_energy=0;
    for (int i=0;i<effect_fixture.reference.width*effect_fixture.reference.height;++i)
        visible_energy+=effect_fixture.coverage[i];
    CHECK(visible_energy>=255);
    effect_custom_frame(native,effect_blur_paint,EFFECT_SHIFT_BLUR);
    native_report shifted;
    CHECK(!effect_compare(&shifted) && shifted.centroid_shift>0.5);
    printf("MEASURED native-effects sigma=4 control=visible-energy-shift reference-alpha-energy=%.9g centroid=%.9g\n",
        visible_energy,shifted.centroid_shift);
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
        CHECK(effect_stats.root_copies==1 && effect_stats.copied_pixels==32u*28u);
        CHECK(effect_stats.damage_pixels==64 && effect_stats.dependency_pixels>=32u*28u);
        CHECK(effect_stats.readbacks==0);
        effect_result("ordered-root-source-outside-output-damage",0);
        effect_damage=NULL;
    }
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
        CHECK(rmgui_native_prepare(native,&effect_record.stream,&frame)==RMGUI_REPLAY_BACKEND);
        rmgui_replay_status_t status=rmgui_native_status(native);
        CHECK(status.opcode==RMGUI_CMD_CAPTURE && status.command_index==2*failed_callback-1);
        rmgui_native_stats_t after=rmgui_native_stats(native);
        CHECK(memcmp(&before,&after,sizeof before)==0 && effect_sentinel());
        for (size_t i=0;i<sizeof second_pixels;++i) CHECK(second_pixels[i]==0xA7);
        effect_readback_fail_at=0;
        sg_commit(); ++effect_cases; ++effect_frames;
        printf("PASS native-effects case=capture-callback-failure-original-index index=%zu\n",status.command_index);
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
    CHECK(rmgui_native_prepare(native,&effect_record.stream,&frame)==RMGUI_REPLAY_REFUSED);
    rmgui_replay_status_t status=rmgui_native_status(native);
    CHECK(status.opcode==RMGUI_CMD_FRAME_SHADOW && status.command_index==1);
    CHECK(traced_draws==draws && traced_passes==pass_count && traced_upload_copies==uploads);
    rmgui_native_stats_t after=rmgui_native_stats(native);
    CHECK(memcmp(&before,&after,sizeof before)==0);
    ++effect_cases; ++effect_frames;
    puts("PASS native-effects case=frame-radius2049-refused-before-prefix-gpu-work");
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
    rmgui_layer_shadow_t shadow={3*s,4*s,7*s,2*s,{131,53,211,157},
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
    size_t draws_before=traced_draws,passes_before=traced_passes;
    effect_inventory(native); effect_isolation(native); effect_blurs(native);
    effect_particle_controls(native); effect_particle_components(native); effect_cropped_children(native);
    effect_captures(native); effect_external_minification(native);
    effect_exact_blur_refusals(&desc.storage);
    effect_thin_blurs(native); effect_sigma_zero_shapes(native); effect_outside_damage(native);
    effect_zero_captures(native); effect_capture_failures(native);
    effect_large_shadows(native);
    effect_frame_precision(native);
    effect_affine_layers(native);
    CHECK(effect_cases==505 && effect_controls==27 && effect_frames==1051);
    rmgui_native_release(native);
    glDeleteFramebuffers(1,&effect_readback_fbo);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-effects software acceptance cases=%zu negative-controls=%zu frames=%zu metric-failures=%zu\n",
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
