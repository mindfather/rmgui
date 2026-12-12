#include "draw_target.h"
#include "target_font.h"
#include "mask.h"
#include "target_glyph_internal.h"
#include "target_composite.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int allocation_guard;
static size_t allocation_calls, allocation_bytes;
void *__real_malloc(size_t);
void *__real_calloc(size_t,size_t);
void *__real_realloc(void *,size_t);
void *__wrap_malloc(size_t n)
{
    if (allocation_guard) { fputs("allocation while recording\n",stderr); abort(); }
    ++allocation_calls; allocation_bytes+=n; return __real_malloc(n);
}
void *__wrap_calloc(size_t n,size_t m)
{
    if (allocation_guard) { fputs("allocation while recording\n",stderr); abort(); }
    ++allocation_calls; allocation_bytes+=n*m; return __real_calloc(n,m);
}
void *__wrap_realloc(void *p,size_t n)
{
    if (allocation_guard) { fputs("allocation while recording\n",stderr); abort(); }
    ++allocation_calls; allocation_bytes+=n; return __real_realloc(p,n);
}

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
#define W 96
#define H 80
static rmgui_draw_command_t commands[8192];
static rmgui_draw_resource_t resources[4096];
static union { max_align_t align; unsigned char bytes[16*1024*1024]; } payload;
static rmgui_draw_stream_t stream;

static rmgui_target_t reset(void)
{
    stream=(rmgui_draw_stream_t){.commands=commands,.command_capacity=8192,
        .resources=resources,.resource_capacity=4096,
        .payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
    return rmgui_target_record(&stream,W,H);
}

static void primitives(rmgui_target_t *t,const rmgui_fb_t *src,const rmgui_mask_t *mask)
{
    rmgui_color_t color={19,207,83,127}, tint={180,229,149,171};
    rmgui_rect_t clip={3,4,86,71}, rect={-5,8,34,27}, sr={0,0,8,7};
    rmgui_draw_vgrad_stop_t stops[]={{-3,{13,2,77,12}},{9,{233,99,1,3}},{31,{0,42,149,0}}};
    rmgui_draw_point_t points[]={{-10000,65536},{25*65536,2*65536},{21*65536,24*65536},{4*65536,29*65536}};
    rmgui_nine_patch_t nine={{2,1,2,2},1,1,0};
    rmgui_fb_fill_rect_to(t,(rmgui_rect_t){1,1,7,9},(rmgui_color_t){1,2,3,4});
    rmgui_draw_fill_rect_to(t,rect,color);
    rmgui_draw_pixel_to(t,42,19,color);
    rmgui_draw_hline_to(t,-8,15,58,color);
    rmgui_draw_vline_to(t,17,-9,61,color);
    rmgui_draw_rect_to(t,(rmgui_rect_t){4,12,31,21},color);
    rmgui_draw_fill_rounded_to(t,(rmgui_rect_t){8,19,37,33},9,color);
    rmgui_draw_line_to(t,-29,61,87,-17,color);
    rmgui_draw_vgrad_to(t,(rmgui_rect_t){57,-7,29,39},stops,3);
    rmgui_draw_bevel_raised_to(t,(rmgui_rect_t){5,3,23,17},color,tint);
    rmgui_draw_bevel_recessed_to(t,(rmgui_rect_t){31,23,15,29},color,tint);
    for (int mode=0;mode<2;++mode) {
        rmgui_draw_aa_disc_to(t,clip,(rmgui_draw_point_t){44*65536+128,39*65536-1000},8*65536+127,color,(rmgui_draw_mode_t)mode);
        rmgui_draw_aa_ring_to(t,clip,(rmgui_draw_point_t){55*65536,49*65536},11*65536,7*65536,color,(rmgui_draw_mode_t)mode);
        rmgui_draw_aa_line_to(t,clip,points[0],points[2],3*65536,RMGUI_DRAW_CAP_ROUND,color,(rmgui_draw_mode_t)mode);
        rmgui_draw_aa_polygon_to(t,clip,points,4,color,(rmgui_draw_mode_t)mode);
    }
    rmgui_fb_blit_to(t,src,2,51);
    rmgui_fb_blit_scaled_to(t,src,12,51,2);
    rmgui_fb_blit_stretch_to(t,src,(rmgui_rect_t){32,53,17,19});
    rmgui_fb_blit_filtered_to(t,src,sr,(rmgui_rect_t){51,55,13,17},clip);
    rmgui_fb_blit_masked_to(t,src,sr,(rmgui_rect_t){65,53,21,19},clip,(rmgui_rect_t){64,51,23,23},7,tint);
    rmgui_fb_blit_shaped_to(t,src,sr,(rmgui_rect_t){73,21,15,17},clip,mask,tint);
    CHECK(rmgui_draw_nine_patch_to(t,clip,(rmgui_rect_t){31,2,23,19},src,sr,&nine,125,tint)==0);
    CHECK(rmgui_draw_tile_to(t,clip,(rmgui_rect_t){11,35,28,23},src,sr,-5,13,150,tint)==0);
}

static void composites(void)
{
    unsigned char source_bytes[9*7*4], mask_bytes[5*6];
    for (size_t i=0;i<sizeof source_bytes;++i) source_bytes[i]=(unsigned char)(i*41+3);
    for (size_t i=0;i<sizeof mask_bytes;++i) mask_bytes[i]=(unsigned char)(i*29+11);
    rmgui_fb_t src={9,7,source_bytes};
    rmgui_mask_t shape={5,6,mask_bytes};
    for (int nearest=0;nearest<2;++nearest)
        for (int shaped=0;shaped<2;++shaped)
            for (int rounded=0;rounded<2;++rounded) {
                unsigned char a[W*H*4],b[W*H*4];
                for (size_t i=0;i<sizeof a;++i) a[i]=(unsigned char)(i*37+13);
                memcpy(b,a,sizeof a);
                rmgui_fb_t direct={W,H,a},dst={W,H,b};
                rmgui_target_t cpu=rmgui_target_cpu(&direct),t=reset();
                rmgui_rect_t sr={1,1,7,5},rect={-4,9,61,47};
                rmgui_rect_t clip={3,11,53,39},mask={-7,7,69,51};
                rmgui_rect_t shape_rect={-9,4,73,59};
                rmgui_color_t tint={137,231,53,173};
                rmgui_fb_composite_to(&cpu,&src,sr,rect,clip,mask,
                    rounded ? 17 : 0,shaped ? &shape : NULL,shape_rect,nearest,tint);
                allocation_guard=1;
                rmgui_fb_composite_to(&t,&src,sr,rect,clip,mask,
                    rounded ? 17 : 0,shaped ? &shape : NULL,shape_rect,nearest,tint);
                CHECK(stream.command_count==1 && commands[0].op==RMGUI_CMD_COMPOSITE);
                CHECK(stream.resource_count==(shaped ? 2u : 1u));
                CHECK(rmgui_target_submit(&stream,&dst,NULL,0)==RMGUI_TARGET_OK);
                allocation_guard=0;
                CHECK(memcmp(a,b,sizeof a)==0);
                CHECK(resources[0].borrowed==NULL);
                if (shaped) CHECK(resources[1].borrowed==NULL);
            }
    rmgui_target_t t=reset();
    unsigned char pixels[W*H*4],before[W*H*4];
    memset(pixels,47,sizeof pixels); memcpy(before,pixels,sizeof pixels);
    rmgui_fb_t dst={W,H,pixels};
    rmgui_draw_pixel_to(&t,0,0,(rmgui_color_t){1,2,3,255});
    rmgui_fb_composite_to(&t,&src,(rmgui_rect_t){0,0,9,7},
        (rmgui_rect_t){0,0,43,37},(rmgui_rect_t){0,0,W,H},
        (rmgui_rect_t){0,0,43,37},9,&shape,(rmgui_rect_t){0,0,43,37},0,
        (rmgui_color_t){255,255,255,255});
    mask_bytes[0]^=1;
    CHECK(rmgui_target_submit(&stream,&dst,NULL,0)==RMGUI_TARGET_RESOURCE_CHANGED);
    CHECK(memcmp(pixels,before,sizeof pixels)==0);
    CHECK(resources[0].borrowed==NULL && resources[1].borrowed==NULL);
    t=reset();
    rmgui_draw_pixel_to(&t,0,0,(rmgui_color_t){1,2,3,255});
    rmgui_fb_composite_to(&t,&src,(rmgui_rect_t){0,0,9,7},
        (rmgui_rect_t){0,0,43,37},(rmgui_rect_t){0,0,W,H},
        (rmgui_rect_t){0,0,43,37},9,NULL,(rmgui_rect_t){0,0,43,37},1,
        (rmgui_color_t){255,255,255,255});
    rmgui_target_blit_args_t args;
    memcpy(&args,commands[1].data,sizeof args);
    args.extra=UINT32_MAX;
    memcpy(commands[1].data,&args,sizeof args);
    CHECK(rmgui_target_submit(&stream,&dst,NULL,0)==RMGUI_TARGET_INVALID);
    CHECK(memcmp(pixels,before,sizeof pixels)==0);
    puts("COMPOSITE nearest/filter x shape x rounded (8 cases), mask mutation, malformed payload preflight PASS");
}

static void stamped_resources(void)
{
    unsigned char source[4]={127,63,31,255}, coverage[1]={191};
    rmgui_fb_t src={1,1,source}, same_pixels=src;
    rmgui_mask_t mask={1,1,coverage}, same_coverage=mask;
    rmgui_source_stamp_t stamp={1,1}, shape_stamp={2,1}, other_stamp=shape_stamp;
    rmgui_target_t t=reset();
    allocation_guard=1;
    CHECK(rmgui_target_source(&t,&src,1)==0);
    CHECK(rmgui_target_source_stamped(&t,&src,&stamp)==1);
    CHECK(rmgui_target_mask_stamped(&t,&mask,&shape_stamp)==2);
    CHECK(rmgui_target_source_stamped(&t,&same_pixels,&stamp)==3);
    CHECK(rmgui_target_mask_stamped(&t,&same_coverage,&shape_stamp)==4);
    stream.resource_capacity=stream.resource_count;
    CHECK(rmgui_target_source_stamped(&t,&src,&stamp)==1);
    CHECK(rmgui_target_mask_stamped(&t,&mask,&shape_stamp)==2);
    CHECK(rmgui_target_source(&t,&src,0)==1);
    CHECK(rmgui_target_mask(&t,&mask)==2);
    rmgui_draw_pixel_to(&t,0,0,(rmgui_color_t){255,255,255,255});
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
    unsigned char pixels[W*H*4]={0};
    rmgui_fb_t dst={W,H,pixels};
    ++stamp.generation;
    CHECK(rmgui_target_submit(&stream,&dst,NULL,0)==RMGUI_TARGET_RESOURCE_CHANGED);
    CHECK(pixels[0]==0 && pixels[3]==0);
    CHECK(resources[1].stamp==NULL && resources[2].stamp==NULL);
    --stamp.generation;

    t=reset();
    CHECK(rmgui_target_mask_stamped(&t,&mask,&shape_stamp)==0);
    CHECK(rmgui_target_mask_stamped(&t,&mask,&other_stamp)==UINT32_MAX);
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_INVALID);
    CHECK(strcmp(stream.operation,"source stamp conflict")==0);

    t=reset();
    rmgui_capture_to(&t,(rmgui_rect_t){0,0,1,1},&src);
    CHECK(rmgui_target_source(&t,&src,1)==0);
    CHECK(rmgui_target_source_stamped(&t,&src,&stamp)==UINT32_MAX);
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_INVALID);
    CHECK(strcmp(stream.operation,"source stamp kind")==0);
    allocation_guard=0;
}

static void preflight_failures(void)
{
    unsigned char pixels[W*H*4],before[W*H*4],source_pixels[16];
    memset(pixels,47,sizeof pixels); memcpy(before,pixels,sizeof pixels);
    memset(source_pixels,91,sizeof source_pixels);
    rmgui_fb_t dst={W,H,pixels},src={2,2,source_pixels};
    rmgui_rect_t rect={0,0,2,2},clip={0,0,W,H};
    rmgui_color_t tint={255,255,255,255};
    for (int invalid=0;invalid<5;++invalid) {
        rmgui_target_t t=reset();
        rmgui_draw_pixel_to(&t,0,0,(rmgui_color_t){1,2,3,255});
        if (invalid==4) {
            CHECK(rmgui_draw_tile_to(&t,clip,rect,&dst,rect,0,0,100,tint)==0);
        } else {
            uint32_t id=rmgui_target_source(&t,&src,0);
            CHECK(id!=UINT32_MAX);
            int nine=invalid==1 || invalid==3;
            size_t offset;
            if (nine) {
                rmgui_target_nine_args_t p={{{0,0,0,0},0,0,0},100};
                if (invalid==1) p.patch.insets.left=3;
                else p.scale=0;
                offset=rmgui_target_payload(&t,&p,sizeof p,_Alignof(rmgui_target_nine_args_t));
            } else {
                rmgui_target_tile_args_t p={0,0,invalid==0 ? 0 : 100};
                offset=rmgui_target_payload(&t,&p,sizeof p,_Alignof(rmgui_target_tile_args_t));
            }
            CHECK(offset!=SIZE_MAX);
            rmgui_draw_command_t *c=rmgui_target_command(&t,nine ? RMGUI_CMD_NINE : RMGUI_CMD_TILE);
            CHECK(c!=NULL);
            rmgui_target_blit_args_t a={rect,tint,(uint32_t)offset};
            if (invalid==2) a.src.x=-1;
            c->resource=id; c->rect=rect; c->clip=clip;
            memcpy(c->data,&a,sizeof a);
        }
        CHECK(rmgui_target_submit(&stream,&dst,NULL,0)==RMGUI_TARGET_INVALID);
        CHECK(memcmp(pixels,before,sizeof pixels)==0 && resources[0].borrowed==NULL);
    }
    for (int polygon=0;polygon<2;++polygon) {
        rmgui_target_t t=reset();
        rmgui_draw_pixel_to(&t,0,0,(rmgui_color_t){1,2,3,255});
        unsigned char pad=0;
        CHECK(rmgui_target_payload(&t,&pad,1,1)==0);
        rmgui_draw_vgrad_stop_t stops[2]={{0,{1,2,3,255}},{4,{7,8,9,255}}};
        rmgui_draw_point_t points[3]={{0,0},{65536,0},{0,65536}};
        size_t offset=rmgui_target_payload(&t,polygon ? (const void *)points : (const void *)stops,
            polygon ? sizeof points : sizeof stops,1);
        CHECK(offset==1);
        rmgui_draw_command_t *c=rmgui_target_command(&t,polygon ? RMGUI_CMD_AA_POLYGON : RMGUI_CMD_VGRAD);
        CHECK(c!=NULL);
        rmgui_target_array_args_t a={(uint32_t)offset,polygon ? 3 : 2,tint};
        c->rect=rect; c->clip=clip; memcpy(c->data,&a,sizeof a);
        CHECK(rmgui_target_submit(&stream,&dst,NULL,0)==RMGUI_TARGET_INVALID);
        CHECK(memcmp(pixels,before,sizeof pixels)==0);
    }
    puts("NINE/TILE invalid scale/insets/source/destination alias and misaligned arrays reject before prefix PASS");
}

static unsigned char *load_font(size_t *bytes)
{
    FILE *f=fopen("assets/fonts/NotoSans-Regular.ttf","rb");
    CHECK(f!=NULL && fseek(f,0,SEEK_END)==0);
    long n=ftell(f); CHECK(n>0 && fseek(f,0,SEEK_SET)==0);
    unsigned char *data=malloc((size_t)n); CHECK(data!=NULL);
    CHECK(fread(data,1,(size_t)n,f)==(size_t)n && fclose(f)==0);
    *bytes=(size_t)n; return data;
}

static void glyphs(void)
{
    size_t font_bytes;
    unsigned char *font_data=load_font(&font_bytes);
    rmgui_font_t font;
    CHECK(rmgui_font_init(&font,font_data,font_bytes)==0);
    rmgui_target_t t=reset();
    char text[96];
    for (int i=0;i<95;++i) text[i]=(char)(32+i);
    text[95]='\0';
    size_t before_calls=allocation_calls,before_bytes=allocation_bytes;
    CHECK(rmgui_font_prepare_to(&font,&t,"W",1,24)==0);
    printf("cold_glyph size=24 allocations=%zu requested_bytes=%zu\n",allocation_calls-before_calls,allocation_bytes-before_bytes);
    before_calls=allocation_calls; before_bytes=allocation_bytes;
    CHECK(rmgui_font_prepare_to(&font,&t,"g",1,9)==0);
    printf("cold_glyph size=9 allocations=%zu requested_bytes=%zu\n",allocation_calls-before_calls,allocation_bytes-before_bytes);
    for (int size=12;size<33;++size)
        CHECK(rmgui_font_prepare_to(&font,&t,text,95,size)==0);
    before_calls=allocation_calls; before_bytes=allocation_bytes;
    CHECK(rmgui_font_prepare_to(&font,&t,"W",1,600)==0);
    printf("cold_glyph size=600 glyph=W allocations=%zu requested_bytes=%zu\n",allocation_calls-before_calls,allocation_bytes-before_bytes);
    before_calls=allocation_calls; before_bytes=allocation_bytes;
    CHECK(rmgui_font_prepare_to(&font,&t,"g",1,600)==0);
    printf("cold_glyph size=600 glyph=g allocations=%zu requested_bytes=%zu\n",allocation_calls-before_calls,allocation_bytes-before_bytes);
    size_t prepared=stream.resource_count;
    size_t prepared_bytes=stream.payload_bytes;
    CHECK(prepared>1536);
    /* The public capture path must find the font's original glyph even
     * after its raster is evicted, without copying the supplied coverage. */
    const rmgui_draw_resource_t *w=&resources[0];
    CHECK(rmgui_target_glyph(&t,w->identity,w->glyph,w->pixel_size,
        NULL,w->width,w->height,w->stride,w->xoff,w->yoff)==0);
    unsigned char a[W*H*4],b[W*H*4]; memset(a,43,sizeof a); memcpy(b,a,sizeof a);
    rmgui_fb_t direct={W,H,a},dest={W,H,b};
    rmgui_rect_t clip={0,0,W,H};
    for (int size=12;size<33;++size)
        for (int i=1;i<95;++i) {
            int x=(i*11)%70-5,y=(i*7)%58-2;
            rmgui_font_draw(&font,&direct,clip,x,y,text+i,1,size,(rmgui_color_t){151,31,213,151});
            allocation_guard=1;
            rmgui_font_draw_to(&font,&t,clip,x,y,text+i,1,size,(rmgui_color_t){151,31,213,151});
            allocation_guard=0;
        }
    for (int i=0;i<2;++i) {
        char oversize[2]={"Wg"[i],'\0'};
        rmgui_font_draw(&font,&direct,clip,-95,-185,oversize,1,600,(rmgui_color_t){213,99,47,193});
        allocation_guard=1;
        rmgui_font_draw_to(&font,&t,clip,-95,-185,oversize,1,600,(rmgui_color_t){213,99,47,193});
        allocation_guard=0;
    }
    rmgui_font_draw(&font,&direct,clip,3,4,"g",1,9,(rmgui_color_t){19,233,71,149});
    allocation_guard=1;
    rmgui_font_draw_to(&font,&t,clip,3,4,"g",1,9,(rmgui_color_t){19,233,71,149});
    allocation_guard=0;
    /* Drawing captures nothing: payload grows only by run placements. */
    size_t placement_bytes=stream.glyph_placements*sizeof(rmgui_target_glyph_t);
    CHECK(stream.resource_count==prepared && stream.payload_bytes>=prepared_bytes+placement_bytes &&
        stream.payload_bytes<prepared_bytes+placement_bytes+_Alignof(rmgui_target_glyph_t));
    unsigned oversize_seen=0,supersampled_seen=0;
    for (size_t i=0;i<stream.resource_count;++i) {
        if (resources[i].pixel_size!=600 && resources[i].pixel_size!=9) continue;
        int seen=0;
        for (size_t j=0;j<stream.command_count;++j) {
            if (commands[j].op!=RMGUI_CMD_GLYPH_RUN) continue;
            rmgui_target_array_args_t run;
            memcpy(&run,commands[j].data,sizeof run);
            const rmgui_target_glyph_t *glyphs=(const void *)(stream.payload+run.offset);
            for (int k=0;k<run.count;++k) if (glyphs[k].resource==i) seen=1;
        }
        if (resources[i].pixel_size==600) oversize_seen+=(unsigned)seen;
        else supersampled_seen+=(unsigned)seen;
    }
    CHECK(oversize_seen==2 && supersampled_seen==1);
    CHECK(stream.status==RMGUI_TARGET_OK);
    printf("glyphs commands=%zu command_bytes=%zu payload=%zu unique=%zu placements=%zu\n",stream.command_count,stream.command_count*sizeof *commands,stream.payload_bytes,prepared,stream.glyph_placements);
    rmgui_font_fini(&font);
    free(font_data);
    allocation_guard=1;
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_OK);
    allocation_guard=0;
    CHECK(memcmp(a,b,sizeof a)==0);

    font_data=load_font(&font_bytes);
    CHECK(rmgui_font_init(&font,font_data,font_bytes)==0);
    t=reset();
    CHECK(rmgui_font_prepare_to(&font,&t,"W",1,20)==0);
    uint64_t old=resources[0].identity;
    rmgui_font_fini(&font);
    CHECK(rmgui_font_init(&font,font_data,font_bytes)==0);
    CHECK(rmgui_font_prepare_to(&font,&t,"W",1,20)==0);
    CHECK(stream.resource_count==2 && old!=resources[1].identity);
    printf("face_address_reuse old=%llu new=%llu unique=2 PASS\n",(unsigned long long)old,(unsigned long long)resources[1].identity);
    rmgui_target_discard(&stream);
    t=reset();
    rmgui_font_draw_to(&font,&t,clip,0,0,"W",1,20,(rmgui_color_t){1,2,3,255});
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_REFUSED);
    CHECK(strcmp(stream.operation,"glyph coverage not prepared")==0);
    rmgui_target_discard(&stream);
    /* A run whose rect does not contain each placement is invalid. */
    t=reset();
    CHECK(rmgui_font_prepare_to(&font,&t,"Wg",2,20)==0);
    rmgui_font_draw_to(&font,&t,clip,3,4,"Wg",2,20,(rmgui_color_t){1,2,3,255});
    CHECK(stream.command_count==1 && commands[0].op==RMGUI_CMD_GLYPH_RUN);
    --commands[0].rect.w;
    memcpy(b,a,sizeof a);
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_INVALID);
    CHECK(memcmp(a,b,sizeof a)==0);
    puts("GLYPH_RUN placement outside rect rejects before prefix PASS");
    t=reset();
    rmgui_draw_pixel_to(&t,0,0,(rmgui_color_t){1,2,3,255});
    allocation_guard=1;
    CHECK(rmgui_font_prepare_to(&font,&t,"W",1,601)==-1);
    allocation_guard=0;
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_REFUSED);
    CHECK(strcmp(stream.operation,"glyph preparation after recording")==0);
    puts("glyph preparation after recorded prefix refuses without allocation PASS");
    rmgui_font_fini(&font); free(font_data);
}

static int collision_advance(void *user,uint32_t cp)
{
    (void)user; (void)cp;
    return 5;
}

static int collision_box(void *user,uint32_t cp,int size,int *x0,int *y0,int *x1,int *y1)
{
    (void)user; (void)cp; (void)size;
    *x0=0; *y0=-2; *x1=3; *y1=0;
    return 1;
}

static int collision_render(void *user,uint32_t cp,int size,unsigned char *out,
    int width,int height,int stride)
{
    (void)user; (void)size;
    for (int y=0;y<height;++y)
        memset(out+(size_t)y*stride,cp==0x100 ? 81 : 213,(size_t)width);
    return 1;
}

static void glyph_hint_collisions(void)
{
    /* The provider's face glyphs are the codepoints, so U+0100 and U+0140
     * collide in the run's bounded hint table despite different coverage. */
    const rmgui_font_provider_t provider={.ascent=15,.descent=-5,
        .advance=collision_advance,.glyph_box=collision_box,.render=collision_render};
    const char text[]="A\xc4\x80\xc4\x80\xc5\x80\xc5\x80\xc4\x80";
    rmgui_font_t font;
    CHECK(rmgui_font_init_provider(&font,&provider,NULL)==0);
    rmgui_rect_t clip={0,0,W,H};
    rmgui_color_t color={133,175,199,251};
    for (int reorder=0;reorder<2;++reorder) {
        rmgui_target_t t=reset();
        if (reorder)
            CHECK(rmgui_font_prepare_to(&font,&t,text+5,2,20)==0);
        CHECK(rmgui_font_prepare_to(&font,&t,text,sizeof text-1,20)==0);
        unsigned char a[W*H*4]={0},b[W*H*4]={0};
        rmgui_fb_t direct={W,H,a},dst={W,H,b};
        rmgui_font_draw(&font,&direct,clip,2,1,text,sizeof text-1,20,color);
        allocation_guard=1;
        rmgui_font_draw_to(&font,&t,clip,2,1,text,sizeof text-1,20,color);
        CHECK(stream.resource_count==3 && stream.glyph_placements==6);
        CHECK(rmgui_target_submit(&stream,&dst,NULL,0)==RMGUI_TARGET_OK);
        allocation_guard=0;
        CHECK(memcmp(a,b,sizeof a)==0);
    }
    rmgui_font_fini(&font);
}

static void glyph_resource_index(void)
{
    enum { CAP = 128 };
    static rmgui_draw_resource_t expected[CAP];
    unsigned char expected_payload[2*CAP];
    unsigned char color[]={19,53,101,211};
    unsigned char coverage=91;
    rmgui_fb_t src={1,1,color};
    rmgui_target_t t=reset();
    stream.resource_capacity=CAP;
    t=rmgui_target_record(&stream,W,H);
    rmgui_target_t copy=t;
    rmgui__target_glyph_probes_t probes[2]={{.linear=1},{0}};
    size_t bytes=0;
    for (unsigned indexed=0;indexed<2;++indexed) {
        rmgui__target_glyph_probes_t *previous=rmgui__target_glyph_probe_scope(&probes[indexed]);
        allocation_guard=1;
        CHECK(rmgui_target_source(&t,&src,1)==0);
        /* Deliberately give two distinct triples the same hash. */
        CHECK(rmgui_target_glyph(&t,1,0,1,&coverage,1,1,1,0,0)==1);
        CHECK(rmgui_target_glyph(&copy,3,1150358677,43321387,&coverage,1,1,1,0,0)==2);
        for (int i=3;i<CAP;++i) {
            if (i%19==0)
                CHECK(rmgui_target_source(&copy,&src,1)==(uint32_t)i);
            else {
                CHECK(rmgui_target_glyph(&t,7,i,14,&coverage,1,1,1,i,-i)==(uint32_t)i);
                if (i%11==0)
                    CHECK(rmgui_target_glyph(&copy,7,i,14,NULL,1,1,1,0,0)==(uint32_t)i);
            }
            if (i==32 || i==CAP-1) {
                CHECK(rmgui__target_find_glyph_hint(&copy,1,0,1,2)==1);
                CHECK(rmgui__target_find_glyph_hint(&t,3,1150358677,43321387,1)==2);
                CHECK(rmgui_target_find_glyph(&t,7,19,14)==UINT32_MAX);
            }
        }
        CHECK(stream.resource_count==CAP && stream.payload_bytes<=sizeof expected_payload);
        if (indexed==0) {
            bytes=stream.payload_bytes;
            memcpy(expected_payload,payload.bytes,bytes);
            memcpy(expected,resources,sizeof expected);
        } else {
            CHECK(stream.payload_bytes==bytes && memcmp(expected_payload,payload.bytes,bytes)==0);
            CHECK(memcmp(expected,resources,sizeof expected)==0);
        }
        CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
        CHECK(memcmp(expected,resources,sizeof expected)==0);
        CHECK(rmgui_target_find_glyph(&t,7,127,14)==127);
        rmgui_target_discard(&stream);
        allocation_guard=0;
        (void)rmgui__target_glyph_probe_scope(previous);
    }
    CHECK(probes[0].searches==probes[1].searches && probes[1].index_probes>0);
    CHECK(probes[1].scan_probes+probes[1].index_probes+probes[1].build_probes<
        probes[0].scan_probes/2);

    /* Discard an indexed prefix and reuse the same stream and target IDs
     * with the same keys in a different order. */
    for (int i=0;i<32;++i)
        CHECK(rmgui_target_glyph(&t,9,i,14,&coverage,1,1,1,0,0)==(uint32_t)i);
    rmgui_target_discard(&stream);
    for (int i=0;i<32;++i)
        CHECK(rmgui_target_glyph(&copy,9,31-i,14,&coverage,1,1,1,0,0)==(uint32_t)i);
    CHECK(rmgui_target_find_glyph(&t,9,0,14)==31);
    CHECK(rmgui_target_find_glyph(&t,9,31,14)==0);
    rmgui_target_discard(&stream);

    /* Occupying the would-be index with a separately declared payload
     * region must not affect its bytes or glyph deduplication. */
    stream.payload=(unsigned char *)&resources[CAP-2];
    stream.payload_capacity=CAP/2;
    t=rmgui_target_record(&stream,W,H);
    for (int i=0;i<32;++i)
        CHECK(rmgui_target_glyph(&t,11,i,14,&coverage,1,1,1,0,0)==(uint32_t)i);
    for (int i=0;i<32;++i) {
        CHECK(rmgui_target_find_glyph(&t,11,i,14)==(uint32_t)i);
        CHECK(stream.payload[resources[i].offset]==coverage);
    }
    rmgui_target_discard(&stream);
}

int main(int argc,char **argv)
{
    if (argc==2 && strcmp(argv[1],"borrowed-uaf")==0) {
        rmgui_target_t t=reset();
        unsigned char *dead=malloc(16); CHECK(dead!=NULL); memset(dead,17,16);
        rmgui_fb_t source={2,2,dead};
        rmgui_fb_blit_to(&t,&source,0,0);
        free(dead);
        unsigned char pixels[16]={0}; rmgui_fb_t destination={2,2,pixels};
        (void)rmgui_target_submit(&stream,&destination,NULL,0);
        return 0;
    }
    unsigned char a[W*H*4],b[W*H*4],source_bytes[8*7*4],coverage[6*5];
    for (size_t i=0;i<sizeof a;++i) a[i]=(unsigned char)(i*37+13);
    memcpy(b,a,sizeof a);
    for (size_t i=0;i<sizeof source_bytes;++i) source_bytes[i]=(unsigned char)(i*19+7);
    for (size_t i=0;i<sizeof coverage;++i) coverage[i]=(unsigned char)(i*13+3);
    rmgui_fb_t direct={W,H,a},dest={W,H,b},src={8,7,source_bytes};
    rmgui_mask_t mask={6,5,coverage};
    rmgui_target_t cpu=rmgui_target_cpu(&direct),record=reset();
    primitives(&cpu,&src,&mask);
    allocation_guard=1; primitives(&record,&src,&mask); allocation_guard=0;
    printf("primitives sizeof_command=%zu commands=%zu bytes=%zu payload=%zu resources=%zu plan_bytes=%zu\n",sizeof *commands,stream.command_count,stream.command_count*sizeof *commands,stream.payload_bytes,stream.resource_count,stream.resource_count*sizeof *resources);
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_OK);
    CHECK(memcmp(a,b,sizeof a)==0);
    CHECK(resources[0].borrowed==NULL);
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_STATE);

    record=reset(); stream.command_capacity=1;
    rmgui_draw_fill_rect_to(&record,(rmgui_rect_t){0,0,W,H},(rmgui_color_t){99,3,2,255});
    rmgui_fb_blit_to(&record,&src,0,0);
    unsigned char saved[sizeof b]; memcpy(saved,b,sizeof b);
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_CAPACITY);
    CHECK(memcmp(saved,b,sizeof b)==0 && resources[0].borrowed==NULL);
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_STATE);
    rmgui_target_discard(&stream);
    stream.command_capacity=8192;
    rmgui_draw_pixel_to(&record,0,0,(rmgui_color_t){1,2,3,255});
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_OK);
    CHECK(b[0]==1 && b[1]==2 && b[2]==3 && b[3]==255);

    record=reset();
    rmgui_fb_blit_to(&record,&src,0,0);
    rmgui_target_refuse(&record,"selection inversion");
    rmgui_target_refuse(&record,"emboss");
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_REFUSED);
    CHECK(strcmp(stream.operation,"selection inversion")==0 && resources[0].borrowed==NULL);
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_STATE);

    record=reset();
    rmgui_draw_pixel_to(&record,0,0,(rmgui_color_t){99,99,99,255});
    rmgui_fb_blit_to(&record,&src,0,0);
    source_bytes[0]^=1;
    memcpy(saved,b,sizeof b);
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_RESOURCE_CHANGED);
    CHECK(memcmp(saved,b,sizeof b)==0 && resources[0].borrowed==NULL);

    record=reset();
    rmgui_draw_pixel_to(&record,0,0,(rmgui_color_t){99,99,99,255});
    rmgui_fb_blit_to(&record,&src,0,0);
    unsigned char identical_source[sizeof source_bytes];
    memcpy(identical_source,source_bytes,sizeof source_bytes);
    src.pixels=identical_source;
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_RESOURCE_CHANGED);
    CHECK(memcmp(saved,b,sizeof b)==0 && resources[0].borrowed==NULL);
    src.pixels=source_bytes;

    record=reset();
    unsigned char *temporary=malloc(16); CHECK(temporary!=NULL); memset(temporary,123,16);
    rmgui_fb_t transient={2,2,temporary};
    uint32_t id=rmgui_target_source(&record,&transient,1);
    CHECK(id!=UINT32_MAX);
    rmgui_draw_command_t *c=rmgui_target_command(&record,RMGUI_CMD_BLIT);
    CHECK(c!=NULL); c->resource=id;
    free(temporary);
    CHECK(rmgui_target_submit(&stream,&dest,NULL,0)==RMGUI_TARGET_OK && b[0]==123);
    puts("core primitive oracle, prefix exhaustion, retry, refusal, release, mutation, freed snapshot PASS");
    composites();
    stamped_resources();
    preflight_failures();
    glyphs();
    glyph_hint_collisions();
    glyph_resource_index();
    puts("target_record_core PASS");
    return 0;
}
