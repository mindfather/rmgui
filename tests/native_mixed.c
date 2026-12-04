#include "gpu_harness.c"
#include "native_internal.h"
#include "native_fixtures.c"

#define MW 240
#define MH 180
#define MIXED_PIXELS (MW*MH*4)
#define MIXED_BYTES (MIXED_PIXELS*4)

enum { MIXED_ITEMS=21, MIXED_QUAD_FIRST=6, MIXED_QUAD_SECOND=7 };
static const native_class mixed_classes[MIXED_ITEMS]={
    NATIVE_RECT,NATIVE_GRADIENT_LINEAR,
    NATIVE_ROUNDED,NATIVE_ROUNDED,NATIVE_ROUNDED,NATIVE_ROUNDED,
    NATIVE_RECT,NATIVE_RECT,NATIVE_NINE,NATIVE_NINE,NATIVE_TILE,
    NATIVE_AA_DISC,NATIVE_AA_RING,NATIVE_AA_LINE,
    NATIVE_GLYPH,NATIVE_GLYPH,NATIVE_GLYPH,NATIVE_GLYPH,
    NATIVE_GLYPH,NATIVE_GLYPH,NATIVE_GLYPH
};
static recording_t mixed_record;
static uint8_t mixed_cpu[MIXED_BYTES],mixed_gpu[MIXED_BYTES];
static uint8_t mixed_raw[MIXED_BYTES],mixed_single[MIXED_BYTES];
static uint8_t mixed_replayed[MIXED_BYTES],mixed_geometry[MIXED_BYTES];
static uint8_t mixed_reference_coverage[MIXED_PIXELS],mixed_candidate_coverage[MIXED_PIXELS];
static uint8_t mixed_owner[MIXED_PIXELS],mixed_edge[MIXED_PIXELS],mixed_regions[MIXED_PIXELS];
static uint8_t mixed_sheet_pixels[12*12*4];
static rmgui_fb_t mixed_sheet={12,12,mixed_sheet_pixels};
static rmgui_skin_t mixed_skins[2];
static rmgui_skin_bound_t mixed_bound[2];
static rmgui_skin_binding_t mixed_binding;
static rmgui_style_resolved_t mixed_style;
static rmgui_font_t mixed_font;
static unsigned char *mixed_font_bytes;
static int mixed_scale,mixed_width,mixed_height;
static size_t mixed_quad_indices[2],mixed_frames,mixed_draws,mixed_instances;
static const struct { int x,y,size; const char *text; } labels[]={
    {12,6,18,"Account"},{21,48,12,"Apply"},{90,48,12,"Cancel"},
    {21,86,12,"Name"},{21,120,12,"native@example"},
    {178,99,12,"Save"},{174,129,12,"Reset"}
};

static int mixed_is_geometry(int item)
{
    return mixed_classes[item]==NATIVE_ROUNDED ||
        native_tolerances[mixed_classes[item]].policy==NATIVE_AA;
}

static rmgui_rect_t mixed_box(int x,int y,int w,int h)
{
    return (rmgui_rect_t){x*mixed_scale,y*mixed_scale,w*mixed_scale,h*mixed_scale};
}

static void mixed_assets(void)
{
    for (int y=0;y<12;++y) for (int x=0;x<12;++x) {
        int border=x<2 || y<2 || x>=10 || y>=10;
        uint8_t *p=mixed_sheet_pixels+4*(y*12+x);
        p[0]=(uint8_t)(border ? 117 : ((x+y)&1) ? 43 : 49);
        p[1]=(uint8_t)(border ? 158 : ((x+y)&1) ? 79 : 87);
        p[2]=(uint8_t)(border ? 196 : ((x+y)&1) ? 111 : 119);
        p[3]=255;
    }
    mixed_skins[0]=(rmgui_skin_t){.sheet="widgets",.source={0,0,12,12},
        .left=2,.top=2,.right=2,.bottom=2,.tier_percent=100,
        .target=RMGUI_SKIN_TARGET_BUTTON,.part=RMGUI_SKIN_PART_FACE,
        .mode=RMGUI_SKIN_NINE_PATCH,.tile_edges=1,.tile_center=1};
    mixed_skins[1]=(rmgui_skin_t){.sheet="widgets",.source={2,2,8,8},
        .tier_percent=100,.target=RMGUI_SKIN_TARGET_PROGRESS,
        .part=RMGUI_SKIN_PART_STRIPES,.mode=RMGUI_SKIN_TILE};
    rmgui_skin_set_t set={mixed_skins,2};
    rmgui_skin_image_t image={"widgets",&mixed_sheet};
    char error[128];
    CHECK(rmgui_skin_bind(&set,&image,1,mixed_bound,2,&mixed_binding,error,sizeof error)==0);
}


static rmgui_rect_t mixed_rounded_box(int item)
{
    static const rmgui_rect_t boxes[]={{12,44,60,26},{82,44,66,26},
        {12,82,136,26},{12,116,136,26}};
    rmgui_rect_t box=boxes[item-2];
    return mixed_box(box.x,box.y,box.w,box.h);
}

static rmgui_color_t mixed_rounded_tint(int item, int coverage)
{
    return coverage ? (rmgui_color_t){255,255,255,255} : item==2 ?
        (rmgui_color_t){35,101,173,255} : (rmgui_color_t){48,60,76,255};
}
static void mixed_item(rmgui_target_t *target,int item,int coverage)
{
    int s=mixed_scale;
    rmgui_rect_t all={0,0,mixed_width,mixed_height};
    rmgui_color_t white={255,255,255,255};
    rmgui_color_t ink=coverage ? white : (rmgui_color_t){231,239,247,255};
    if (item==0) {
        rmgui_draw_fill_rect_to(target,all,(rmgui_color_t){23,31,43,255});
    } else if (item==1) {
        rmgui_gradient_stop_t stops[3]={{0,{37,61,91,255}},
            {32768,{47,79,111,255}},{65535,{61,93,125,255}}};
        CHECK(rmgui_gradient_linear_to(target,all,mixed_box(0,0,240,34),
            (rmgui_draw_point_t){0,0},(rmgui_draw_point_t){240*s*Q,0},
            stops,3,RMGUI_DRAW_MODE_OVER)==0);
    } else if (item>=2 && item<=5) {
        /* These items measure the display AA contract. */
        rmgui_antialias_t antialias=target->antialias;
        target->antialias=RMGUI_ANTIALIAS_ON;
        rmgui_draw_fill_rounded_to(target,mixed_rounded_box(item),6*s,
            mixed_rounded_tint(item,coverage));
        target->antialias=antialias;
    } else if (item==MIXED_QUAD_FIRST || item==MIXED_QUAD_SECOND) {
        rmgui_rect_t box=item==MIXED_QUAD_FIRST ? mixed_box(162,43,42,31) : mixed_box(181,58,43,30);
        rmgui_color_t fill=item==MIXED_QUAD_FIRST ?
            (rmgui_color_t){255,0,13,173} : (rmgui_color_t){0,29,255,197};
        rmgui_draw_fill_rect_to(target,box,coverage ? white : fill);
    } else if (item>=8 && item<=10) {
        int tile=item==10;
        rmgui_rect_t box=tile ? mixed_box(12,154,216,14) : mixed_box(160,item==8 ? 96 : 126,68,22);
        CHECK(rmgui_skin_paint_to(target,&mixed_style,
            tile ? RMGUI_SKIN_TARGET_PROGRESS : RMGUI_SKIN_TARGET_BUTTON,
            tile ? RMGUI_SKIN_PART_STRIPES : RMGUI_SKIN_PART_FACE,0,
            box,all,-3*s,5*s)==1);
    } else if (item==11) {
        rmgui_draw_aa_disc_to(target,all,(rmgui_draw_point_t){220*s*Q,17*s*Q},
            6*s*Q,coverage ? white : (rmgui_color_t){73,211,139,255},RMGUI_DRAW_MODE_OVER);
    } else if (item==12) {
        rmgui_draw_aa_ring_to(target,all,(rmgui_draw_point_t){204*s*Q,84*s*Q},
            6*s*Q,4*s*Q,coverage ? white : (rmgui_color_t){97,185,239,255},RMGUI_DRAW_MODE_OVER);
    } else if (item==13) {
        rmgui_draw_aa_line_to(target,all,(rmgui_draw_point_t){161*s*Q,82*s*Q},
            (rmgui_draw_point_t){185*s*Q,89*s*Q},2*s*Q,RMGUI_DRAW_CAP_ROUND,
            coverage ? white : (rmgui_color_t){97,185,239,255},RMGUI_DRAW_MODE_OVER);
    } else {
        size_t index=(size_t)(item-14),length=strlen(labels[index].text);
        rmgui_font_draw_to(&mixed_font,target,all,labels[index].x*s,labels[index].y*s,
            labels[index].text,length,labels[index].size*s,ink);
        CHECK(rmgui_font_dropped_glyphs(&mixed_font)==0);
    }
}

static void mixed_scene(rmgui_target_t *target,int geometry)
{
    for (int item=0;item<MIXED_ITEMS;++item) {
        if (geometry && !mixed_is_geometry(item)) continue;
        if (!geometry && target->kind==RMGUI_TARGET_RECORD &&
            (item==MIXED_QUAD_FIRST || item==MIXED_QUAD_SECOND))
            mixed_quad_indices[item-MIXED_QUAD_FIRST]=mixed_record.stream.command_count;
        mixed_item(target,item,geometry);
    }
}

static void mixed_record_scene(int geometry,int fault)
{
    rmgui_target_t target=reset(&mixed_record,mixed_width,mixed_height);
    if (!geometry) for (size_t i=0;i<sizeof labels/sizeof labels[0];++i)
        CHECK(rmgui_font_prepare_to(&mixed_font,&target,labels[i].text,
            strlen(labels[i].text),labels[i].size*mixed_scale)==0);
    mixed_scene(&target,geometry);
    if (fault) {
        size_t a=mixed_quad_indices[0],b=mixed_quad_indices[1];
        CHECK(a<b && b<mixed_record.stream.command_count);
        CHECK(mixed_record.commands[a].op==RMGUI_CMD_RECT && mixed_record.commands[b].op==RMGUI_CMD_RECT);
        if (fault==1) {
            rmgui_draw_command_t command=mixed_record.commands[a];
            mixed_record.commands[a]=mixed_record.commands[b];
            mixed_record.commands[b]=command;
        } else {
            memmove(mixed_record.commands+a,mixed_record.commands+a+1,
                (mixed_record.stream.command_count-a-1)*sizeof mixed_record.commands[0]);
            --mixed_record.stream.command_count;
        }
    }
    CHECK(rmgui_target_finish(&mixed_record.stream)==RMGUI_TARGET_OK);
}

static void mixed_reference_item(rmgui_fb_t *fb, int item, int coverage,
    uint8_t *regions)
{
    if (mixed_classes[item]==NATIVE_ROUNDED) {
        CHECK(native_rounded_reference(fb,mixed_rounded_box(item),6*mixed_scale,
            (rmgui_rect_t){0,0,mixed_width,mixed_height},
            mixed_rounded_tint(item,coverage),NULL,regions));
    } else {
        rmgui_target_t target=rmgui_target_cpu(fb);
        mixed_item(&target,item,coverage);
    }
}

static void mixed_oracle(void)
{
    size_t bytes=(size_t)mixed_width*(size_t)mixed_height*4;
    memset(mixed_cpu,0,bytes);
    memset(mixed_geometry,0,bytes);
    rmgui_fb_t fb={mixed_width,mixed_height,mixed_cpu};
    rmgui_target_t target=rmgui_target_cpu(&fb);
    mixed_scene(&target,0);
    mixed_record_scene(0,0);
    memset(mixed_replayed,0,bytes);
    rmgui_fb_t replayed={mixed_width,mixed_height,mixed_replayed};
    CHECK(rmgui_target_submit(&mixed_record.stream,&replayed,NULL,0)==RMGUI_TARGET_OK);
    CHECK(memcmp(mixed_cpu,mixed_replayed,bytes)==0);
    memset(mixed_cpu,0,bytes);
    for (int item=0;item<MIXED_ITEMS;++item)
        mixed_reference_item(&fb,item,0,NULL);
    fb.pixels=mixed_geometry;
    for (int item=0;item<MIXED_ITEMS;++item)
        if (mixed_is_geometry(item)) mixed_reference_item(&fb,item,1,NULL);
    for (int i=0;i<mixed_width*mixed_height;++i)
        mixed_reference_coverage[i]=mixed_geometry[4*i+3];
    for (int item=0;item<MIXED_ITEMS;++item) {
        memset(mixed_single,0,bytes);
        fb.pixels=mixed_single;
        mixed_reference_item(&fb,item,1,mixed_regions);
        for (int y=0;y<mixed_height;++y) for (int x=0;x<mixed_width;++x) {
            int index=y*mixed_width+x,alpha=mixed_single[4*index+3],edge=0;
            if (mixed_is_geometry(item)) {
                if (mixed_classes[item]==NATIVE_ROUNDED)
                    edge=(mixed_regions[index]&NATIVE_REGION_EDGE)!=0;
                else {
                    edge=alpha>0 && alpha<255;
                    for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
                        int nx=x+dx,ny=y+dy;
                        int occupied=nx>=0 && nx<mixed_width && ny>=0 && ny<mixed_height &&
                            mixed_single[4*(ny*mixed_width+nx)+3]!=0;
                        if (occupied!=(alpha!=0)) edge=1;
                    }
                }
            }
            if (alpha || edge) {
                mixed_owner[index]=(uint8_t)item;
                mixed_edge[index]=(uint8_t)edge;
            }
        }
    }
}

static void mixed_render(rmgui_native_t *native,uint8_t *pixels)
{
    sg_image image=sg_make_image(&(sg_image_desc){.width=mixed_width,.height=mixed_height,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    size_t draws=traced_draws,pass_count=traced_passes;
    rmgui_native_stats_t before=rmgui_native_stats(native);
    int retained=native->plan_instances_valid;
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=1;
#endif
    rmgui_native_result_t prepared=rmgui_native_prepare(native,&mixed_record.stream,
        &(rmgui_native_prepare_desc_t){.width=mixed_width,.height=mixed_height,.transparent_initial=1});
    if (prepared!=RMGUI_NATIVE_OK) {
        rmgui_native_status_t status=rmgui_native_status(native);
        fprintf(stderr,"native-mixed prepare=%d opcode=%u command=%zu capacity=%d\n",
            prepared,status.opcode,status.command_index,status.capacity);
    }
    CHECK(prepared==RMGUI_NATIVE_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=0;
#endif
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,mixed_width,mixed_height,GL_RGBA,GL_UNSIGNED_BYTE,mixed_raw);
    sg_end_pass();
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    size_t actual_draws=traced_draws-draws;
    CHECK(traced_passes-pass_count==1);
    CHECK(actual_draws>0 && actual_draws<=8 && stats.runs==actual_draws);
    CHECK(stats.draws-before.draws==actual_draws);
    CHECK(stats.allocations==0 && stats.recreations==0 && stats.cpu_fallbacks==0);
    CHECK(stats.root_copies==0 && stats.readbacks==0 && stats.layers_rendered==0);
    CHECK(stats.instance_upload_bytes==(native->plan_reused && retained ? 0 : stats.instances*96));
    size_t row=(size_t)mixed_width*4;
    for (int y=0;y<mixed_height;++y)
        memcpy(pixels+row*(size_t)y,mixed_raw+row*(size_t)(mixed_height-1-y),row);
    ++mixed_frames; mixed_draws+=actual_draws; mixed_instances+=stats.instances;
    sg_commit(); sg_destroy_view(attachment); sg_destroy_image(image);
}

static int mixed_compare(int verbose)
{
    native_image reference={mixed_cpu,mixed_width,mixed_height,(size_t)mixed_width*4};
    native_image candidate={mixed_gpu,mixed_width,mixed_height,(size_t)mixed_width*4};
    int good=1;
    for (int item=0;item<MIXED_ITEMS;++item) {
        native_class op=mixed_classes[item];
        size_t selected=0;
        for (int i=0;i<mixed_width*mixed_height;++i) {
            int own=mixed_owner[i]==item;
            mixed_regions[i]=(uint8_t)(own ?
                (op==NATIVE_GLYPH ? NATIVE_REGION_INK : NATIVE_REGION_EFFECT) |
                (mixed_edge[i] ? NATIVE_REGION_EDGE : 0) : 0);
            selected+=(size_t)own;
        }
        CHECK(selected>0);
        int geometry=op==NATIVE_ROUNDED || native_tolerances[op].policy==NATIVE_AA;
        native_roi meta={.roi={0,0,mixed_width,mixed_height},.regions=mixed_regions,
            .reference_coverage=geometry ? mixed_reference_coverage : NULL,
            .candidate_coverage=geometry ? mixed_candidate_coverage : NULL,
            .require_fractional=geometry,
            .hardware_translucent=item==MIXED_QUAD_FIRST || item==MIXED_QUAD_SECOND,
            .reference_contract=op==NATIVE_ROUNDED ?
                NATIVE_REFERENCE_ROUNDED_AA : NATIVE_REFERENCE_CPU_PUBLIC};
        native_report report;
        int pass=native_compare(op,reference,candidate,&meta,&report);
        if (!pass) good=0;
        if (verbose || !pass) {
            printf("native-mixed scale=%d item=%d local-pixels=%zu ",mixed_scale,item,selected);
            native_report_print(stdout,op,&report); fputc('\n',stdout);
        }
    }
    return good;
}

int main(void)
{
    CHECK(context_open()); initialize_pixels();
    CHECK(font_open(&mixed_font,&mixed_font_bytes));
    mixed_assets();
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,.begin_pass=trace_pass});
    rmgui_native_desc_t desc={.storage={.instances=2048,.resources=64,
        .upload_bytes=1024*1024,.atlas_width=512,.atlas_height=512,.glyphs=128,
        .resource_width=512,.resource_height=512},.vertices=1024,.indices=2048,
        .parameters=256,.runs=64,.passes=8,.dependencies=8};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    for (mixed_scale=1;mixed_scale<=2;++mixed_scale) {
        mixed_width=MW*mixed_scale; mixed_height=MH*mixed_scale;
        mixed_style=(rmgui_style_resolved_t){.skin=&mixed_binding,.scale_percent=100*mixed_scale};
        mixed_oracle();
        mixed_record_scene(1,0); mixed_render(native,mixed_geometry);
        for (int i=0;i<mixed_width*mixed_height;++i)
            mixed_candidate_coverage[i]=mixed_geometry[4*i+3];
        for (int frame=0;frame<2;++frame) {
            mixed_record_scene(0,0); mixed_render(native,mixed_gpu);
            CHECK(mixed_compare(1));
            rmgui_native_stats_t stats=rmgui_native_stats(native);
            CHECK(stats.commands[RMGUI_CMD_RECT]>=3 && stats.commands[RMGUI_CMD_ROUNDED]==4);
            CHECK(stats.commands[RMGUI_CMD_GRADIENT_LINEAR]==1 && stats.commands[RMGUI_CMD_GLYPH]==0 &&
                stats.commands[RMGUI_CMD_GLYPH_RUN]==sizeof labels/sizeof labels[0]);
            CHECK(stats.commands[RMGUI_CMD_NINE]==2 && stats.commands[RMGUI_CMD_TILE]==1);
            CHECK(stats.commands[RMGUI_CMD_AA_DISC]==1 && stats.commands[RMGUI_CMD_AA_RING]==1 &&
                stats.commands[RMGUI_CMD_AA_LINE]==1);
            if (frame) CHECK(stats.glyph_upload_bytes==0 && stats.image_upload_bytes==0);
            printf("PASS native-mixed scale=%d frame=%d commands=%zu instances=%zu draws=%zu passes=1 glyph-bytes=%zu image-bytes=%zu\n",
                mixed_scale,frame,mixed_record.stream.command_count,stats.instances,stats.runs,
                stats.glyph_upload_bytes,stats.image_upload_bytes);
        }
        for (int fault=1;fault<=2;++fault) {
            mixed_record_scene(0,fault); mixed_render(native,mixed_gpu);
            CHECK(!mixed_compare(0));
            printf("PASS native-mixed scale=%d stream-control=%s rejected\n",
                mixed_scale,fault==1 ? "swap-overlapping-quads" : "drop-command");
        }
    }
    rmgui_native_release(native);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    rmgui_font_fini(&mixed_font); free(mixed_font_bytes);
    printf("PASS native-mixed measured frames=%zu instances=%zu draws=%zu passes=%zu\n",
        mixed_frames,mixed_instances,mixed_draws,mixed_frames);
    sg_shutdown(); context_close(); return 0;
}
