#define main rmgui_effect_fields_exact_fixture_main
#include "gpu_replay.c"
#undef main
#include "native_effects.h"
#include "native_frame.h"
#include "native_fixtures.c"
#include <limits.h>
#include <math.h>

static native_fixture ef_fixture;
static recording ef_record,ef_child;
static uint8_t ef_pixels[BYTES],ef_standalone[BYTES],ef_readback[BYTES],ef_coverage[PIXELS];
static uint8_t ef_source_bytes[18*18*4];
static rmgui_fb_t ef_source={18,18,ef_source_bytes};
static rmgui_mask_t ef_mask;
static size_t ef_frames,ef_failures,ef_pipeline_creates;

static void ef_pipeline(const sg_pipeline_desc *desc,sg_pipeline pipeline,void *user)
{ (void)desc; (void)pipeline; (void)user; ++ef_pipeline_creates; }

static void ef_guard(int enabled)
{
#ifdef REPLAY_WRAP_ALLOC
    consume_allocation_guard=enabled;
#else
    (void)enabled;
#endif
}

static void ef_resources(void)
{
    for (int y=0;y<18;++y) for (int x=0;x<18;++x) {
        uint8_t *p=ef_source_bytes+4*(y*18+x);
        p[0]=(uint8_t)(((x+y)&1) ? 241 : 13);
        p[1]=(uint8_t)(y<9 ? 37 : 223);
        p[2]=(uint8_t)(x<9 ? 71 : 197);
        p[3]=(uint8_t)((x%5==0 || y%7==0) ? 83 : 255);
        if (ef_fixture.op==NATIVE_BACKDROP_TILE)
            for (unsigned c=0;c<3;++c) p[c]=(uint8_t)((p[c]*p[3]+127)/255);
    }
    if (ef_fixture.op==NATIVE_EMBOSS || ef_fixture.op==NATIVE_MASK_FILL) {
        CHECK(rmgui_mask_alloc(&ef_mask,32*ef_fixture.scale,28*ef_fixture.scale)==0);
        CHECK(rmgui_mask_rounded_rect(&ef_mask,9*ef_fixture.scale)==0);
    }
}

static void ef_record_fixture(int standalone)
{
    rmgui_target_t target=record_begin(&ef_record,ef_fixture.reference.width,
        ef_fixture.reference.height);
    CHECK(scene(&ef_fixture,-1,standalone,&target,&ef_child,NULL,&ef_source,&ef_mask,NULL,NULL));
    rmgui_rect_t clip=fixture_clip(&ef_fixture,-1);
    for (size_t i=0;i<ef_record.stream.command_count;++i)
        ef_record.commands[i].clip=rmgui_rect_intersect(ef_record.commands[i].clip,clip);
    CHECK(rmgui_target_finish(&ef_record.stream)==RMGUI_TARGET_OK);
}

static void ef_render(rmgui_native_t *native,uint8_t *pixels,int standalone)
{
    int width=ef_fixture.reference.width,height=ef_fixture.reference.height;
    size_t row=(size_t)width*4;
    sg_image image=sg_make_image(&(sg_image_desc){.width=width,.height=height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    rmgui_rect_t damage=fixture_clip(&ef_fixture,-1);
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=ef_fixture.variant==2 ? &damage : NULL,.transparent_initial=standalone || !ef_fixture.opaque};
    size_t draws=traced_draws,passes=traced_passes,pipelines=ef_pipeline_creates;
    rmgui_native_stats_t before=rmgui_native_stats(native);
    int retained=native->plan_instances_valid;
    ef_guard(1);
    CHECK(rmgui_native_prepare(native,&ef_record.stream,&frame)==RMGUI_REPLAY_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    if (!standalone && ef_fixture.opaque) {
        for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
            const uint8_t *p=ef_fixture.initial+row*(size_t)y+4*(size_t)x;
            sg_apply_scissor_rect(x,y,1,1,true);
            glClearColor(p[0]/255.0f,p[1]/255.0f,p[2]/255.0f,p[3]/255.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }
    }
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_OK);
    ef_guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,ef_readback);
    sg_end_pass();
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(traced_passes-passes==1 && ef_pipeline_creates==pipelines);
    CHECK(stats.draws-before.draws==traced_draws-draws);
    CHECK(stats.instance_upload_bytes==(native->plan_reused && retained ? 0 : stats.instances*96));
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    CHECK(stats.root_copies==0 && stats.readbacks==0);
    for (int y=0;y<height;++y)
        memcpy(pixels+row*(size_t)y,ef_readback+row*(size_t)(height-1-y),row);
    ++ef_frames;
    sg_commit();
    sg_destroy_view(attachment); sg_destroy_image(image);
}

static void ef_particle_edges(void)
{
    int s=ef_fixture.scale,w=ef_fixture.reference.width,h=ef_fixture.reference.height;
    double x0=30*s+.5,y0=27*s+.5;
    double x1=floor((30.0*s*Q-((int64_t)73*s*Q*137+500)/1000)/Q)+.5;
    double y1=floor((27.0*s*Q-((int64_t)37*s*Q*137+500)/1000)/Q)+.5;
    double dx=x1-x0,dy=y1-y0,den=dx*dx+dy*dy;
    rmgui_rect_t clip=fixture_clip(&ef_fixture,-1);
    for (int y=0;y<h;++y) for (int x=0;x<w;++x) if (contains(clip,x,y)) {
        double t=den>0 ? ((x+.5-x0)*dx+(y+.5-y0)*dy)/den : 0;
        if (t<0) t=0;
        if (t>1) t=1;
        double distance=hypot(x+.5-x0-dx*t,y+.5-y0-dy*t);
        if (fabs(distance-.5)<=1)
            ef_fixture.regions[y*w+x]|=NATIVE_REGION_EDGE|NATIVE_REGION_LEGACY_STREAK;
    }
}

static void ef_matrix(rmgui_native_t *native)
{
    static const native_class classes[]={NATIVE_BACKDROP_TILE,NATIVE_EMBOSS,NATIVE_PARTICLES,NATIVE_MASK_FILL};
    for (size_t op=0;op<sizeof classes/sizeof classes[0];++op)
        for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque)
            for (int variant=0;variant<3;++variant) {
                CHECK(native_fixture_build(&ef_fixture,classes[op],scale,opaque,variant));
                ef_resources();
                ef_record_fixture(0); ef_render(native,ef_pixels,0);
                ef_record_fixture(1); ef_render(native,ef_standalone,1);
                for (int i=0;i<ef_fixture.reference.width*ef_fixture.reference.height;++i)
                    ef_coverage[i]=ef_standalone[4*i+3];
                if (ef_fixture.op==NATIVE_PARTICLES) ef_particle_edges();
                native_roi meta=ef_fixture.meta;
                meta.candidate_coverage=ef_coverage;
                meta.hardware_translucent=1;
                meta.require_fractional=ef_fixture.op==NATIVE_PARTICLES;
                native_image candidate={ef_pixels,ef_fixture.reference.width,ef_fixture.reference.height,
                    ef_fixture.reference.stride};
                native_report report;
                int good=native_compare(ef_fixture.op,ef_fixture.reference,candidate,&meta,&report);
                if (!good) { native_report_print(stderr,ef_fixture.op,&report); fputc('\n',stderr); ++ef_failures; }
                printf("%s native-effect-fields class=%s scale=%d opaque=%d variant=%d\n",
                    good ? "PASS" : "FAIL",native_tolerances[ef_fixture.op].name,scale,opaque,variant);
                rmgui_mask_free(&ef_mask);
            }
}

static void ef_shaped_tiles(rmgui_native_t *native)
{
    CHECK(native_fixture_build(&ef_fixture,NATIVE_BACKDROP_TILE,1,0,0));
    ef_resources();
    CHECK(rmgui_mask_alloc(&ef_mask,18,18)==0);
    for (int y=0;y<18;++y) for (int x=0;x<18;++x)
        ef_mask.coverage[y*18+x]=(uint8_t)((x*11+y*7)%256);
    const rmgui_rect_t rect={-7,-5,59,43},clip={3,7,49,31};
    for (int add=0;add<2;++add) for (int shaped=0;shaped<2;++shaped) {
        memset(ef_fixture.rgba,0,64*56*4);
        rmgui_fb_t reference={64,56,ef_fixture.rgba};
        rmgui_target_t cpu=rmgui_target_cpu(&reference);
        rmgui_target_t target=record_begin(&ef_record,64,56);
        rmgui_draw_mode_t mode=add ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
        for (int side=0;side<2;++side) {
            rmgui_target_t *t=side ? &target : &cpu;
            if (shaped) rmgui_backdrop_tile_shaped_to(t,rect,&ef_source,
                INT_MIN,INT_MAX,&ef_mask,mode);
            else rmgui_backdrop_tile_to(t,rect,&ef_source,INT_MIN,INT_MAX,mode);
        }
        ef_record.commands[0].clip=clip;
        for (int y=0;y<56;++y) for (int x=0;x<64;++x)
            if (!contains(clip,x,y)) memset(reference.pixels+4*(y*64+x),0,4);
        CHECK(rmgui_target_finish(&ef_record.stream)==RMGUI_TARGET_OK);
        ef_render(native,ef_pixels,0);
        CHECK(rmgui_native_stats(native).instances==1);
        native_roi meta={.roi={clip.x,clip.y,clip.w,clip.h},.hardware_translucent=1};
        native_image candidate={ef_pixels,64,56,64*4};
        native_report report;
        int good=native_compare(NATIVE_BACKDROP_TILE,ef_fixture.reference,candidate,&meta,&report);
        if (!good) { native_report_print(stderr,NATIVE_BACKDROP_TILE,&report); fputc('\n',stderr); ++ef_failures; }
        printf("%s native-effect-fields tile shaped=%d add=%d extreme-offsets instances=1\n",
            good ? "PASS" : "FAIL",shaped,add);
    }
    rmgui_mask_free(&ef_mask);
}

static void ef_emboss_boundaries(rmgui_native_t *native)
{
    const rmgui_rect_t clip={3,4,49,43};
    const rmgui_color_t light={251,193,71,211},dark={31,53,229,197};
    CHECK(native_fixture_build(&ef_fixture,NATIVE_EMBOSS,1,0,0));
    CHECK(rmgui_mask_alloc(&ef_mask,32,28)==0);
    for (int y=0;y<28;++y) for (int x=0;x<32;++x)
        ef_mask.coverage[y*32+x]=(uint8_t)(x==0 || x==31 || y==0 || y==27 ||
            ((x+y)&1) ? 255 : 37);
    for (int negative=0;negative<2;++negative) for (int direction=0;direction<8;++direction)
        for (int relief=0;relief<2;++relief) {
            rmgui_rect_t rect=negative ? (rmgui_rect_t){-7,-5,23,27} :
                (rmgui_rect_t){7,8,23,27};
            memset(ef_fixture.rgba,0,64*56*4);
            rmgui_fb_t reference={64,56,ef_fixture.rgba};
            rmgui_target_t cpu=rmgui_target_cpu(&reference);
            rmgui_target_t target=record_begin(&ef_record,64,56);
            for (int side=0;side<2;++side)
                rmgui_draw_emboss_to(side ? &target : &cpu,rect,&ef_mask,3,
                    (rmgui_emboss_direction_t)direction,(rmgui_emboss_relief_t)relief,
                    light,dark,clip);
            CHECK(rmgui_target_finish(&ef_record.stream)==RMGUI_TARGET_OK);
            ef_render(native,ef_pixels,0);
            rmgui_rect_t area=rmgui_rect_intersect(rect,clip);
            native_roi meta={.roi={area.x,area.y,area.w,area.h},.hardware_translucent=1};
            native_image candidate={ef_pixels,64,56,64*4};
            native_report report;
            int good=native_compare(NATIVE_EMBOSS,ef_fixture.reference,candidate,&meta,&report);
            if (!good) { native_report_print(stderr,NATIVE_EMBOSS,&report); fputc('\n',stderr); ++ef_failures; }
            int sample=-1;
            for (int y=area.y;y<area.y+area.h;++y) for (int x=area.x;x<area.x+area.w;++x)
                if ((x==rect.x || x==rect.x+rect.w-1 || y==rect.y || y==rect.y+rect.h-1) &&
                    ef_fixture.rgba[4*(y*64+x)+3]>8)
                    sample=y*64+x;
            CHECK(sample>=0);
            ef_pixels[4*sample+3]=0;
            CHECK(!native_compare(NATIVE_EMBOSS,ef_fixture.reference,candidate,&meta,&report));
            printf("%s native-effect-fields emboss boundary negative-origin=%d direction=%d relief=%d omitted-sample=rejected\n",
                good ? "PASS" : "FAIL",negative,direction,relief);
        }
    rmgui_mask_free(&ef_mask);
}

static void ef_emboss_caps(rmgui_native_t *native)
{
    CHECK(rmgui_mask_alloc(&ef_mask,32,28)==0);
    rmgui_target_t target=record_begin(&ef_record,64,56);
    rmgui_draw_emboss_to(&target,(rmgui_rect_t){0,0,23,27},&ef_mask,INT_MAX,
        RMGUI_EMBOSS_LIGHT_NW,RMGUI_EMBOSS_RAISED,
        (rmgui_color_t){255,193,71,211},(rmgui_color_t){31,53,229,197},
        (rmgui_rect_t){0,0,64,56});
    CHECK(rmgui_target_finish(&ef_record.stream)==RMGUI_TARGET_OK);
    rmgui__gpu_slot_id map[32]={0};
    rmgui__native_writer_t writer={.instance_capacity=2,.counting=1};
    rmgui__native_context_t context={.native=native,.writer=&writer,.stream=&ef_record.stream,
        .command=&ef_record.commands[0],.resource_map=map,.width=64,.height=56};
    CHECK(rmgui__native_effects_preflight(&context)==RMGUI_REPLAY_OK);
    CHECK(writer.instance_count==2);
    ef_record.commands[0].rect.w=8388608;
    writer.instance_count=0;
    CHECK(rmgui__native_effects_preflight(&context)==RMGUI_REPLAY_REFUSED);
    CHECK(writer.instance_count==0);
    ef_record.commands[0].rect.w=8388607;
    ef_record.resources[ef_record.commands[0].resource].width=257;
    CHECK(rmgui__native_effects_preflight(&context)==RMGUI_REPLAY_REFUSED);
    CHECK(writer.instance_count==0);
    ef_record.resources[ef_record.commands[0].resource].width=256;
    CHECK(rmgui__native_effects_preflight(&context)==RMGUI_REPLAY_OK);
    CHECK(writer.instance_count==2);
    ef_record.resources[ef_record.commands[0].resource].width=32;
    rmgui_target_discard(&ef_record.stream);
    rmgui_mask_free(&ef_mask);
}

static void ef_counts(rmgui_native_t *native)
{
    rmgui_particle_t pool[8]={{0}};
    for (unsigned i=0;i<8;++i) {
        pool[i]=(rmgui_particle_t){.x_q16=(int32_t)(20+i)*Q,.y_q16=24*Q,
            .life_ms=1000,.age_ms=100,.w=5,.h=3,.shape=RMGUI_PARTICLE_SHAPE_DOT,
            .color={211,53,137,173}};
    }
    pool[0].life_ms=0; pool[1].color.a=0; pool[2].age_ms=1000;
    pool[3].w=0; pool[4].h=0; pool[5].x_q16=-20*Q;
    pool[6].shape=RMGUI_PARTICLE_SHAPE_RECT; pool[6].spin_turns_q16=16384;
    pool[7].shape=RMGUI_PARTICLE_SHAPE_STREAK;
    rmgui_target_t target=record_begin(&ef_record,64,56);
    rmgui_particle_paint_to(&target,(rmgui_rect_t){0,0,64,56},pool,8,
        RMGUI_DRAW_MODE_ADD,RMGUI_MOTION_EASE_LINEAR,137);
    CHECK(rmgui_target_finish(&ef_record.stream)==RMGUI_TARGET_OK);
    rmgui__native_writer_t writer={.instance_capacity=2,.counting=1};
    rmgui__native_context_t context={.native=native,.writer=&writer,.stream=&ef_record.stream,
        .command=&ef_record.commands[0],.width=64,.height=56};
    CHECK(rmgui__native_effects_preflight(&context)==RMGUI_REPLAY_OK);
    CHECK(writer.instance_count==2 && writer.parameter_count==0);
    writer.instance_count=0; writer.instance_capacity=1;
    CHECK(rmgui__native_effects_preflight(&context)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    CHECK(writer.instance_count==1);
    rmgui_draw_command_t command=ef_record.commands[0];
    context.command=&command;
    static const rmgui_target_op_t ops[]={RMGUI_CMD_BACKDROP_TILE,RMGUI_CMD_EMBOSS,
        RMGUI_CMD_PARTICLES,RMGUI_CMD_MASK_FILL};
    for (unsigned i=0;i<4;++i) {
        command.op=ops[i]; command.flags=128;
        writer.instance_count=0;
        CHECK(rmgui__native_effects_preflight(&context)==RMGUI_REPLAY_REFUSED);
        CHECK(writer.instance_count==0 && writer.parameter_count==0);
    }
    rmgui_target_discard(&ef_record.stream);
}

int main(void)
{
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .begin_pass=trace_pass,.make_pipeline=ef_pipeline,.copy_buffer_to_image=trace_upload_copy});
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=64,
        .upload_bytes=1024*1024,.atlas_width=128,.atlas_height=128,.glyphs=16,
        .resource_width=128,.resource_height=128},.vertices=1024,.indices=2048,
        .parameters=1024,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_REPLAY_OK);
    ef_counts(native); ef_matrix(native); ef_shaped_tiles(native);
    ef_emboss_boundaries(native); ef_emboss_caps(native);
    rmgui_native_release(native);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    printf("%s native-effect-fields frames=%zu metric-failures=%zu\n",
        ef_failures ? "FAIL" : "PASS",ef_frames,ef_failures);
    sg_shutdown(); context_close();
    return ef_failures ? 1 : 0;
}
