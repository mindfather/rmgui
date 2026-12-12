#include "gpu_harness.c"
#include "native_frame.h"
#include "native_fixtures.c"

#define TW 192
#define TH 112
static recording_t text_record;
static uint8_t text_cpu[TW*TH*4],text_gpu[TW*TH*4],text_raw[TW*TH*4];
static uint8_t text_regions[TW*TH];
static size_t text_frames,text_instances,text_draws;
static rmgui_font_t text_font;
static unsigned char *text_font_bytes;
static const char text_line[]="Native GPU 0123";
static int text_width=TW,text_height=TH,text_translucent;
static int text_sampling_active,text_sampling_reused;
static rmgui__native_program_t text_sampling_program;
static rmgui__native_sampler_t text_sampling_sampler;

static void text_guard(int on)
{
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=on;
#else
    (void)on;
#endif
}

static void text_render(rmgui_native_t *native, int fault, float dx, float dy)
{
    sg_image image=sg_make_image(&(sg_image_desc){.width=text_width,.height=text_height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    size_t draws=traced_draws,pass_start=traced_passes;
    int retained=native->plan_instances_valid;
    sg_buffer control={0};
    if (fault || dx || dy)
        control=sg_make_buffer(&(sg_buffer_desc){
            .size=native->desc.storage.instances*sizeof(rmgui__native_instance_t),
            .usage={.staging_buffer=true,.write_transient=true,.copy_src=true}});
    text_guard(1);
    CHECK(rmgui_native_prepare(native,&text_record.stream,&(rmgui_native_prepare_desc_t){
        .width=text_width,.height=text_height,.transparent_initial=1})==RMGUI_NATIVE_OK);
    if (text_sampling_active) {
        CHECK(native->writer.run_count==1 &&
            native->writer.runs[0].key.program==text_sampling_program);
        CHECK(native->plan_reused==text_sampling_reused);
        if (text_sampling_program==RMGUI_NATIVE_PROGRAM_PAINT)
            CHECK(native->writer.runs[0].key.sampler==text_sampling_sampler);
        size_t glyphs=0;
        for (size_t i=0;i<native->writer.instance_count;++i) {
            const rmgui__native_run_t *run=&native->writer.runs[0];
            const rmgui__native_quad_t *q=(void *)native->writer.instances;
            if (run->key.program==RMGUI_NATIVE_PROGRAM_PAINT && (q[i].flags&RMGUI_NATIVE_PAINT_IMAGE)) continue;
            rmgui__native_instance_t value=rmgui__native_compact(run->key.program) ? rmgui__native_expand_quad(q[i]) :
                native->writer.instances[i];
            const rmgui__native_instance_t *v=&value;
            unsigned kind=v->flags&RMGUI_NATIVE_KIND_MASK;
            if (text_sampling_program==RMGUI_NATIVE_PROGRAM_FIELD ||
                text_sampling_program==RMGUI_NATIVE_PROGRAM_GEOMETRY)
                glyphs+=kind==RMGUI_NATIVE_QUAD_GLYPH+8;
            else if (kind==RMGUI_NATIVE_QUAD_GLYPH) {
                ++glyphs;
            }
        }
        CHECK(glyphs==2);
    }
    if (fault || dx || dy) {
        unsigned glyphs=0;
        float *first_uv=NULL;
        for (size_t r=0;r<native->writer.run_count;++r) {
            const rmgui__native_run_t *run=&native->writer.runs[r];
            int compact=rmgui__native_compact(run->key.program);
            rmgui__native_quad_t *q=rmgui__native_data(&native->writer,run->instance_offset);
            rmgui__native_instance_t *v=rmgui__native_full(&native->writer,run);
            for (size_t i=0;i<run->count;++i) {
                if (run->key.program==RMGUI_NATIVE_PROGRAM_PAINT && (q[i].flags&RMGUI_NATIVE_PAINT_IMAGE)) continue;
                unsigned kind=(compact ? q[i].flags : v[i].flags)&RMGUI_NATIVE_KIND_MASK;
                if (kind!=RMGUI_NATIVE_QUAD_GLYPH &&
                    !(text_sampling_active && kind==RMGUI_NATIVE_QUAD_GLYPH+8)) continue;
                float *rect=compact ? q[i].rect : v[i].rect;
                float *uv=compact ? q[i].data : v[i].uv;
                rect[0]+=dx; rect[1]+=dy;
                if (!glyphs) {
                    first_uv=uv;
                    if (fault==1) {
                        if (compact) q[i].tint=0;
                        else v[i].tint=0;
                    }
                } else if (glyphs==1 && fault==2) memcpy(first_uv,uv,2*sizeof(float));
                ++glyphs;
            }
        }
        CHECK(glyphs>=2);
        native->plan_valid=0;
        native->plan_reused=0;
        native->instance_buffer=native->instance_retained;
        size_t bytes=rmgui__native_instance_bytes(&native->writer);
        sg_write_buffer_transient(&(sg_write_buffer_desc){
            .src.data={native->writer.instances,bytes},.dst.buffer=control});
        sg_copy_buffer_to_buffer(&(sg_copy_buffer_to_buffer_desc){
            .src.buffer=control,.dst.buffer=native->instance_buffer,.size=bytes});
        native->pending_stats.instance_upload_bytes=bytes;
    }
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    text_guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,text_width,text_height,GL_RGBA,GL_UNSIGNED_BYTE,text_raw);
    sg_end_pass();
    size_t row=(size_t)text_width*4;
    for (int y=0;y<text_height;++y)
        memcpy(text_gpu+row*(size_t)y,text_raw+row*(size_t)(text_height-1-y),row);
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    CHECK(traced_passes-pass_start==1 && traced_draws-draws==stats.runs);
    CHECK(stats.instance_upload_bytes==(native->plan_reused && retained ? 0 :
        rmgui__native_instance_bytes(&native->writer)));
    ++text_frames; text_instances+=stats.instances; text_draws+=stats.runs;
    sg_commit(); sg_destroy_view(attachment); sg_destroy_image(image);
    if (control.id) sg_destroy_buffer(control);
}

static int text_compare(int fractional, native_report *report)
{
    for (int i=0;i<text_width*text_height;++i)
        text_regions[i]=text_cpu[4*i+3] ? NATIVE_REGION_INK |
            (fractional ? NATIVE_REGION_EDGE : 0) : 0;
    native_roi meta={.roi={0,0,text_width,text_height},.regions=text_regions,
        .grayscale=1,.hardware_translucent=text_translucent};
    native_image a={text_cpu,text_width,text_height,(size_t)text_width*4};
    native_image b={text_gpu,text_width,text_height,(size_t)text_width*4};
    return native_compare(NATIVE_GLYPH,a,b,&meta,report);
}

static void text_dense(int size, int clipped, int alpha)
{
    text_width=TW; text_height=TH; text_translucent=alpha<255;
    memset(text_cpu,0,sizeof text_cpu);
    rmgui_fb_t fb={TW,TH,text_cpu};
    rmgui_target_t cpu=rmgui_target_cpu(&fb), gpu=reset(&text_record,TW,TH);
    rmgui_rect_t clip=clipped ? (rmgui_rect_t){17,9,137,86} : (rmgui_rect_t){0,0,TW,TH};
    CHECK(rmgui_font_prepare_to(&text_font,&gpu,text_line,strlen(text_line),size)==0);
    for (int y=-2;y<TH;y+=size+2) {
        rmgui_color_t ink={255,255,255,(uint8_t)alpha};
        /* Solids bracket every text row without becoming separate runs. */
        rmgui_draw_fill_rect_to(&cpu,(rmgui_rect_t){1,y+4,2,2},ink);
        rmgui_draw_fill_rect_to(&gpu,(rmgui_rect_t){1,y+4,2,2},ink);
        rmgui_font_draw_to(&text_font,&cpu,clip,5,y,text_line,strlen(text_line),size,ink);
        rmgui_font_draw_to(&text_font,&gpu,clip,5,y,text_line,strlen(text_line),size,ink);
        rmgui_draw_fill_rect_to(&cpu,(rmgui_rect_t){182,y+4,2,2},ink);
        rmgui_draw_fill_rect_to(&gpu,(rmgui_rect_t){182,y+4,2,2},ink);
    }
    CHECK(rmgui_font_dropped_glyphs(&text_font)==0);
    CHECK(rmgui_target_finish(&text_record.stream)==RMGUI_TARGET_OK);
}

static size_t text_visible_box(rmgui_rect_t box, rmgui_rect_t clip)
{
    box=rmgui_rect_intersect(box,clip);
    box=rmgui_rect_intersect(box,(rmgui_rect_t){0,0,TW,TH});
    return box.w>0 && box.h>0;
}

static size_t text_visible_commands(void)
{
    size_t count=0;
    for (size_t i=0;i<text_record.stream.command_count;++i) {
        const rmgui_draw_command_t *c=&text_record.commands[i];
        if (c->op==RMGUI_CMD_GLYPH_RUN) {
            rmgui_target_array_args_t a;
            memcpy(&a,c->data,sizeof a);
            const rmgui_target_glyph_t *run=(const void *)(text_record.stream.payload+a.offset);
            for (int j=0;j<a.count;++j) {
                const rmgui_draw_resource_t *r=&text_record.resources[run[j].resource];
                count+=text_visible_box((rmgui_rect_t){run[j].x,run[j].y,r->width,r->height},c->clip);
            }
            continue;
        }
        rmgui_rect_t box=c->rect;
        if (c->op==RMGUI_CMD_GLYPH) {
            box.w=text_record.resources[c->resource].width;
            box.h=text_record.resources[c->resource].height;
        }
        count+=text_visible_box(box,c->clip);
    }
    return count;
}

static void text_dense_matrix(rmgui_native_t *native)
{
    for (int size=8;size<=24;size+=8) for (int clipped=0;clipped<=1;++clipped)
        for (int alpha=181;alpha<=255;alpha+=74) {
            size_t upload=0;
            for (int frame=0;frame<2;++frame) {
                text_dense(size,clipped,alpha);
                size_t visible=text_visible_commands();
                text_render(native,0,0,0);
                rmgui_native_stats_t stats=rmgui_native_stats(native);
                CHECK(stats.instances==visible && stats.runs==1);
                CHECK(native->writer.compact_count==visible);
                if (!frame) CHECK(stats.instance_upload_bytes==visible*48);
                CHECK(stats.commands[RMGUI_CMD_GLYPH_RUN]>2 && stats.commands[RMGUI_CMD_GLYPH]==0);
                if (!frame) upload=stats.glyph_upload_bytes;
                else CHECK(stats.glyph_upload_bytes==0 && stats.glyph_misses==0);
                native_report report;
                int good=text_compare(0,&report);
                if (!good) { native_report_print(stderr,NATIVE_GLYPH,&report); fputc('\n',stderr); }
                CHECK(good);
                printf("PASS native-text dense size=%d clip=%d alpha=%d frame=%d instances=%zu draws=%zu passes=1 glyph-bytes=%zu ink-mae=%.9g ink-max=%.9g\n",
                    size,clipped,alpha,frame,stats.instances,stats.runs,
                    stats.glyph_upload_bytes,report.ink_mae,report.ink_max);
            }
            if (!clipped && alpha==181) CHECK(upload>0);
        }
    text_dense(16,0,255);
    text_render(native,1,0,0);
    native_report report;
    CHECK(!text_compare(0,&report));
    printf("PASS native-text drop-glyph rejected=%s\n",report.failed_metric);
    text_dense(16,0,255);
    text_render(native,2,0,0);
    CHECK(!text_compare(0,&report));
    printf("PASS native-text stale-atlas-uv rejected=%s\n",report.failed_metric);
}

static void text_pair(int which, uint64_t generation, int changed, int clipped)
{
    text_width=W; text_height=H; text_translucent=1;
    memset(text_cpu,0,sizeof text_cpu);
    rmgui_fb_t fb={W,H,text_cpu};
    rmgui_target_t cpu=rmgui_target_cpu(&fb),gpu=reset(&text_record,W,H);
    fixture_glyph_variant=clipped;
    captured_glyph(&cpu,generation,glyph_pixels[which],12,13,14,16);
    captured_glyph(&cpu,generation,glyph_pixels[which],12,13,32,18);
    captured_glyph(&gpu,generation,glyph_pixels[changed ? !which : which],12,13,14,16);
    captured_glyph(&gpu,generation,glyph_pixels[changed ? !which : which],12,13,32,18);
    /* Grayscale fixture permits an independent no-colored-fringe assertion. */
    for (size_t i=0;i<text_record.stream.command_count;++i) {
        rmgui_target_basic_args_t a={.color={255,255,255,211}};
        memcpy(text_record.commands[i].data,&a,sizeof a);
        if (clipped) text_record.commands[i].clip=i ?
            (rmgui_rect_t){35,21,5,6} : (rmgui_rect_t){18,20,4,5};
    }
    for (int i=0;i<W*H;++i) text_cpu[4*i]=text_cpu[4*i+1]=text_cpu[4*i+2]=text_cpu[4*i+3];
    CHECK(rmgui_target_finish(&text_record.stream)==RMGUI_TARGET_OK);
}

static void text_gutters(rmgui_native_t *native)
{
    const rmgui__gpu_store_t *s=native->store;
    for (size_t i=0;i<native->desc.storage.glyphs;++i) {
        const rmgui__gpu_glyph_t *g=&s->resident_glyphs[i];
        if (!g->occupied) continue;
        int pitch=native->desc.storage.atlas_width;
        CHECK(g->x>0 && g->y>0 && g->x+g->width<pitch &&
            g->y+g->height<native->desc.storage.atlas_height);
        for (int x=g->x-1;x<=g->x+g->width;++x) {
            CHECK(s->atlas_pixels[(g->y-1)*pitch+x]==0);
            CHECK(s->atlas_pixels[(g->y+g->height)*pitch+x]==0);
        }
        for (int y=g->y-1;y<=g->y+g->height;++y) {
            CHECK(s->atlas_pixels[y*pitch+g->x-1]==0);
            CHECK(s->atlas_pixels[y*pitch+g->x+g->width]==0);
        }
    }
}

static void text_transactions(const rmgui_native_desc_t *large)
{
    rmgui_native_desc_t desc=*large;
    desc.storage.glyphs=1; desc.storage.atlas_width=desc.storage.atlas_height=32;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    const int sequence[]={0,0,1,1,0,1,0};
    for (size_t i=0;i<sizeof sequence/sizeof sequence[0];++i) {
        text_pair(sequence[i],(uint64_t)(101+sequence[i]),0,(int)(i%2));
        text_render(native,0,0,0);
        native_report report;
        CHECK(text_compare(0,&report));
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        CHECK(stats.glyph_upload_bytes==(!i || sequence[i]!=sequence[i-1] ? 12u*13u : 0));
        text_gutters(native);
    }
    rmgui__gpu_glyph_t resident=native->store->resident_glyphs[0];
    uint8_t mirror[32*32]; memcpy(mirror,native->store->atlas_pixels,sizeof mirror);
    rmgui_native_stats_t before=rmgui_native_stats(native);
    text_pair(1,102,0,0);
    size_t draws=traced_draws;
    CHECK(rmgui_native_prepare(native,&text_record.stream,&(rmgui_native_prepare_desc_t){
        .width=W,.height=H})==RMGUI_NATIVE_OK);
    CHECK(rmgui__gpu_store_stats(native->store).glyph_upload_bytes==12*13);
    rmgui_native_cancel(native);
    CHECK(traced_draws==draws && !memcmp(&resident,&native->store->resident_glyphs[0],sizeof resident));
    CHECK(!memcmp(mirror,native->store->atlas_pixels,sizeof mirror));
    rmgui_native_stats_t after=rmgui_native_stats(native);
    CHECK(!memcmp(&before,&after,sizeof before));
    sg_commit();
    text_pair(0,101,0,0); text_render(native,0,0,0);
    CHECK(rmgui_native_stats(native).glyph_upload_bytes==0);
    native_report report; CHECK(text_compare(0,&report));
    /* Same font address/glyph/size but new face generation cannot hit A. */
    text_pair(1,103,0,0); text_render(native,0,0,0);
    CHECK(rmgui_native_stats(native).glyph_upload_bytes==12*13 && text_compare(0,&report));
    /* Equal identity with replaced bytes must not silently reuse stale coverage. */
    text_pair(0,103,0,0); text_render(native,0,0,0);
    CHECK(rmgui_native_stats(native).glyph_upload_bytes==12*13 && text_compare(0,&report));
    text_pair(0,103,1,0); text_render(native,0,0,0);
    CHECK(!text_compare(0,&report));
    printf("PASS native-text stale-source rejected=%s eviction/cancel/generation/gutters\n",report.failed_metric);
    rmgui_native_release(native);
}

static void text_filter_half(const uint8_t *integer)
{
    for (int y=0;y<text_height;++y) for (int x=0;x<text_width;++x) for (int c=0;c<4;++c) {
        unsigned sum=integer[4*(y*text_width+x)+c];
        if (x) sum+=integer[4*(y*text_width+x-1)+c];
        if (y) sum+=integer[4*((y-1)*text_width+x)+c];
        if (x && y) sum+=integer[4*((y-1)*text_width+x-1)+c];
        text_cpu[4*(y*text_width+x)+c]=(uint8_t)((sum+2)/4);
    }
}

static void text_fractional(rmgui_native_t *native)
{
    /* The recorder is integer-positioned and LAYER remains a declared refusal.
     * Exercise the float placement/sampling kernel before the bounded upload. */
    text_pair(0,101,0,0);
    uint8_t integer[W*H*4]; memcpy(integer,text_cpu,sizeof integer);
    text_filter_half(integer);
    text_render(native,0,.5f,.5f);
    native_report report;
    CHECK(text_compare(1,&report));
    printf("PASS native-text subpixel-kernel offset=.5,.5 ink-mae=%.9g ink-max=%.9g\n",
        report.ink_mae,report.ink_max);
}

static void text_sampling_carriers(const rmgui_native_desc_t *large)
{
    static const uint8_t coverage[2][5*3]={
        {255,0,192,0,64, 32,0,0,160,255, 128,0,240,48,192},
        {0,255,0,192,32, 224,0,160,16,255, 32,192,64,240,0}};
    static const int origins[2][2]={{-2,2},{10,6}};
    static const rmgui_rect_t clips[2]={{0,3,6,3},{11,7,5,3}};
    static const rmgui__native_program_t programs[]={RMGUI_NATIVE_PROGRAM_CHEAP,
        RMGUI_NATIVE_PROGRAM_FIELD,RMGUI_NATIVE_PROGRAM_GEOMETRY,
        RMGUI_NATIVE_PROGRAM_PAINT,RMGUI_NATIVE_PROGRAM_PAINT};
    uint8_t integer[32*24*4],regions[20*12];
    uint8_t source_pixels[2*2*4]={255,31,17,255, 11,255,37,255,
        53,19,255,255, 211,173,7,255};
    rmgui_fb_t source={2,2,source_pixels};
    rmgui_native_desc_t desc=*large;
    desc.storage.atlas_width=250; desc.storage.atlas_height=190;
    text_width=32; text_height=24; text_translucent=0;
    for (size_t carrier=0;carrier<sizeof programs/sizeof programs[0];++carrier) {
        rmgui_native_t *native=NULL;
        CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
        rmgui__gpu_store_view_t atlas;
        CHECK(rmgui__gpu_store_view(native->store,RMGUI_GPU_SLOT_GLYPH,&atlas));
        CHECK(atlas.width==250 && atlas.height==190 &&
            atlas.allocated_width==250 && atlas.allocated_height==190);
        sg_image_desc atlas_image=sg_query_image_desc(atlas.image);
        CHECK(atlas_image.width==250 && atlas_image.height==190 &&
            atlas_image.pixel_format==SG_PIXELFORMAT_R8);
        memset(integer,0,sizeof integer);
        for (int glyph=0;glyph<2;++glyph) for (int y=0;y<3;++y) for (int x=0;x<5;++x) {
            int column=origins[glyph][0]+x,row=origins[glyph][1]+y;
            if (column<0 || column>=text_width) continue;
            memset(integer+4*(row*text_width+column),coverage[glyph][y*5+x],4);
        }
        text_sampling_active=1; text_sampling_program=programs[carrier];
        text_sampling_sampler=carrier==4 ? RMGUI_NATIVE_LINEAR : RMGUI_NATIVE_NEAREST;
        for (int frame=0;frame<3;++frame) {
            int fractional=frame==2;
            rmgui_target_t gpu=reset(&text_record,text_width,text_height);
            for (int glyph=0;glyph<2;++glyph) {
                if (glyph) {
                    rmgui_rect_t rect={24,16,4,4},all={0,0,text_width,text_height};
                    if (carrier==1) {
                        rmgui_gradient_stop_t stops[2]={{0,{255,31,17,255}},{65535,{11,53,255,255}}};
                        CHECK(rmgui_gradient_linear_to(&gpu,all,rect,
                            (rmgui_draw_point_t){24*Q,16*Q},(rmgui_draw_point_t){28*Q,16*Q},
                            stops,2,RMGUI_DRAW_MODE_OVER)==0);
                    } else if (carrier==2) {
                        rmgui_draw_point_t points[3]={{24*Q,16*Q},{28*Q,16*Q},{24*Q,20*Q}};
                        rmgui_draw_aa_polygon_to(&gpu,all,points,3,
                            (rmgui_color_t){255,31,17,255},RMGUI_DRAW_MODE_OVER);
                    } else if (carrier>=3)
                        rmgui_fb_composite_to(&gpu,&source,(rmgui_rect_t){0,0,2,2},
                            rect,all,rect,0,NULL,rect,carrier==3,
                            (rmgui_color_t){255,255,255,255});
                }
                uint32_t id=rmgui_target_glyph(&gpu,UINT64_C(1130),51+glyph,3,
                    coverage[glyph],5,3,5,0,0);
                CHECK(id!=UINT32_MAX);
                rmgui_draw_command_t *command=rmgui_target_command(&gpu,RMGUI_CMD_GLYPH);
                CHECK(command!=NULL);
                command->resource=id;
                command->rect=(rmgui_rect_t){origins[glyph][0],origins[glyph][1],19,11};
                command->clip=clips[glyph];
                rmgui_target_basic_args_t args={.color={255,255,255,255}};
                memcpy(command->data,&args,sizeof args);
                ++text_record.stream.glyph_placements;
            }
            CHECK(rmgui_target_finish(&text_record.stream)==RMGUI_TARGET_OK);
            memcpy(text_cpu,integer,sizeof integer);
            if (fractional) text_filter_half(integer);
            for (int y=0;y<text_height;++y) for (int x=0;x<text_width;++x)
                if (!contains(clips[0],x,y) && !contains(clips[1],x,y))
                    memset(text_cpu+4*(y*text_width+x),0,4);
            text_sampling_reused=frame!=0;
            text_render(native,0,fractional ? .5f : 0,fractional ? .5f : 0);
            for (int y=0;y<12;++y) for (int x=0;x<20;++x)
                regions[y*20+x]=text_cpu[4*(y*text_width+x)+3] ?
                    NATIVE_REGION_INK | (fractional ? NATIVE_REGION_EDGE : 0) : 0;
            native_image expected={text_cpu,20,12,32*4},actual={text_gpu,20,12,32*4};
            native_roi meta={.roi={0,0,20,12},.regions=regions,.grayscale=1};
            native_report report;
            int good=native_compare(NATIVE_GLYPH,expected,actual,&meta,&report);
            if (!good) { native_report_print(stderr,NATIVE_GLYPH,&report); fputc('\n',stderr); }
            CHECK(good);
            CHECK(rmgui_native_stats(native).glyph_upload_bytes==(frame ? 0 : 2u*5u*3u));
            printf("PASS native-text sampling carrier=%zu phase=%s offset=%s atlas=250x190 ink-mae=%.9g ink-max=%.9g\n",
                carrier,frame==0 ? "cold" : frame==1 ? "retained-plan" : "fractional-atlas-warm",
                fractional ? ".5,.5" : "0,0",report.ink_mae,report.ink_max);
        }
        text_sampling_active=0;
        rmgui_native_release(native);
    }
}

static void text_zero_coverage(const rmgui_native_desc_t *desc)
{
    static const uint8_t levels[]={0,1,128,255};
    for (int scale=1;scale<=2;++scale) for (int opaque=0;opaque<=1;++opaque) {
        uint8_t coverage[8*4];
        int width=4*scale,height=2*scale;
        for (int y=0;y<height;++y) for (int x=0;x<width;++x)
            coverage[y*width+x]=levels[x/scale];
        rmgui_native_t *native=NULL;
        CHECK(rmgui_native_create(&native,desc)==RMGUI_NATIVE_OK);
        text_width=32*scale; text_height=24*scale; text_translucent=!opaque;
        uint8_t alpha=opaque ? 255 : 0;
        for (int frame=0;frame<3;++frame) {
            int x=(5+(frame==2 ? 3 : 0))*scale,y=(6+(frame==2 ? 2 : 0))*scale;
            rmgui_rect_t clip=frame==2 ? (rmgui_rect_t){x,y+scale,width,scale} :
                (rmgui_rect_t){0,0,text_width,text_height};
            rmgui_target_t gpu=reset(&text_record,text_width,text_height);
            uint32_t id=rmgui_target_glyph(&gpu,UINT64_C(1080)+(uint64_t)scale,42,height,
                coverage,width,height,width,0,0);
            CHECK(id!=UINT32_MAX);
            rmgui_fb_clear_to(&gpu,(rmgui_color_t){0,0,0,alpha});
            rmgui_fb_fill_rect_to(&gpu,(rmgui_rect_t){x,y,scale,height},
                (rmgui_color_t){17,31,53,alpha});
            rmgui_draw_command_t *c=rmgui_target_command(&gpu,RMGUI_CMD_GLYPH);
            CHECK(c!=NULL);
            c->resource=id;
            c->rect=(rmgui_rect_t){x,y,width,height};
            c->clip=clip;
            rmgui_target_basic_args_t args={.color={255,255,255,255}};
            memcpy(c->data,&args,sizeof args);
            ++text_record.stream.glyph_placements;
            CHECK(rmgui_target_finish(&text_record.stream)==RMGUI_TARGET_OK);
            memset(text_cpu,0,sizeof text_cpu);
            for (int row=0;row<text_height;++row) for (int column=0;column<text_width;++column) {
                uint8_t *pixel=text_cpu+4*(row*text_width+column);
                pixel[3]=alpha;
                if (column>=x && column<x+scale && row>=y && row<y+height) {
                    pixel[0]=17; pixel[1]=31; pixel[2]=53;
                }
                if (column>=x+scale && column<x+width && row>=y && row<y+height &&
                    contains(clip,column,row)) {
                    uint8_t value=levels[(column-x)/scale];
                    pixel[0]=pixel[1]=pixel[2]=value;
                    pixel[3]=opaque ? 255 : value;
                }
            }
            text_render(native,0,0,0);
            CHECK(!memcmp(text_cpu,text_gpu,(size_t)text_width*(size_t)text_height*4));
            printf("PASS native-text exact-zero coverage=0,1,128,255 background=%s dpr=%d frame=%s hidden-rgb/gutter/clip exact\n",
                opaque ? "opaque" : "transparent",scale,
                frame==0 ? "cold" : frame==1 ? "warm" : "changed-position-clip");
        }
        rmgui_native_release(native);
    }
}

int main(void)
{
    CHECK(context_open()); initialize_pixels();
    CHECK(font_open(&text_font,&text_font_bytes));
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256,.pipeline_pool_size=128});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,.begin_pass=trace_pass});
    rmgui_native_desc_t desc={.storage={.instances=8192,.resources=64,
        .upload_bytes=1024*1024,.atlas_width=256,.atlas_height=256,.glyphs=64,
        .resource_width=256,.resource_height=256},.vertices=1024,.indices=2048,
        .parameters=128,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    text_dense_matrix(native); text_transactions(&desc); text_fractional(native);
    text_zero_coverage(&desc);
    text_sampling_carriers(&desc);
    rmgui_native_release(native);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    rmgui_font_fini(&text_font); free(text_font_bytes);
    printf("PASS native-text software measured frames=%zu instances=%zu draws=%zu passes=%zu\n",
        text_frames,text_instances,text_draws,text_frames);
    sg_shutdown(); context_close(); return 0;
}
