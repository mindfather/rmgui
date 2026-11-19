#include <rmgui/a11y_shaped_text.h>
#include <rmgui/richtext.h>

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CAP 64
static uint32_t digest=UINT32_C(2166136261);
static rmgui_font_t regular, mono;
static const rmgui_richtext_fonts_t fonts={.regular=&regular,.mono=&mono};
static const rmgui_richtext_style_t style={.font_px=16,.line_gap=2,
    .text={10,20,30,255},.background={240,240,240,255},.selection={20,200,80,255},.link={30,60,200,255}};
static uint32_t codepoints[CAP];
static size_t offsets[CAP+1], clusters[CAP+1], visual[CAP];
static uint8_t levels[CAP];
static rmgui_bidi_work_t bidi[CAP];
static const rmgui_font_t *fallback_fonts[CAP];
static rmgui_fallback_run_t runs[CAP];
static rmgui_shaped_glyph_t shaped[CAP], scratch[CAP];
static rmgui_text_glyph_t glyphs[CAP];
static rmgui_text_shaped_line_t shaped_lines[CAP];
static rmgui_text_shape_storage_t storage={.codepoints=codepoints,.offsets=offsets,
    .clusters=clusters,.visual=visual,.levels=levels,.bidi=bidi,.fonts=fallback_fonts,.runs=runs,
    .capacity=CAP,.shaped=shaped,.scratch=scratch,.glyphs=glyphs,.glyph_capacity=CAP,
    .lines=shaped_lines,.line_capacity=CAP};

static unsigned char *load(rmgui_font_t *font,const char *path)
{
    FILE *f=fopen(path,"rb");
    assert(f && !fseek(f,0,SEEK_END));
    long length=ftell(f);
    assert(length>0 && !fseek(f,0,SEEK_SET));
    unsigned char *bytes=malloc((size_t)length);
    assert(bytes && fread(bytes,1,(size_t)length,f)==(size_t)length && !fclose(f));
    assert(!rmgui_font_init(font,bytes,(size_t)length));
    return bytes;
}

static int host_shape(void *user,const rmgui_shaper_run_t *run,
    rmgui_shaped_glyph_t *out,size_t capacity,size_t *count)
{
    const char *language=user;
    assert(run->script==42 && run->language==language);
    if(run->direction==RMGUI_SHAPER_RTL && run->text[0]==(char)0xd7){
        if(run->text[1]==(char)0x90 || run->text[1]==(char)0x91)assert(run->font_px==24);
    }
    if(run->length>=2 && !memcmp(run->text,"fi",2)){
        rmgui_shaper_run_t replacement=*run;
        replacement.text="W";replacement.length=1;
        if(rmgui_shaper_simple(NULL,&replacement,out,capacity,count))return -1;
        if(out){out[0].advance_x=30;out[0].end=2;}
        if(run->length==2)return 0;
        size_t rest;
        replacement.text=run->text+2;replacement.length=run->length-2;
        if(rmgui_shaper_simple(NULL,&replacement,out?out+1:NULL,out?capacity-1:0,&rest))return -1;
        if(out)for(size_t i=1;i<=rest;i++){
            out[i].cluster+=2;out[i].end+=2;out[i].advance_x=10;
        }
        *count+=rest;
    }else{
        if(rmgui_shaper_simple(NULL,run,out,capacity,count))return -1;
        if(out)for(size_t i=0;i<*count;i++)out[i].advance_x=10;
    }
    return 0;
}

static const char text[]="fi \xd7\x90\xd7\x91\xd7\x92\xd7\x93 abc xyz\nQ\xef\xbf\xbcR";
static const rmgui_richtext_span_t spans[]={
    {.start=0,.length=3},
    {.start=3,.length=4,.font_px=24,.link_id=17},
    {.start=7,.length=4,.flags=RMGUI_RICHTEXT_BACKGROUND|RMGUI_RICHTEXT_STRIKE,.background={90,160,220,255}},
    {.start=11,.length=10},
    {.start=21,.length=3,.inline_width=19,.inline_height=30,.glyph=8},
    {.start=24,.length=1,.flags=RMGUI_RICHTEXT_MONO}
};
static const rmgui_richtext_paragraph_t paragraphs[]={
    {.start=0,.end=20,.align=RMGUI_RICHTEXT_CENTER,.indent=3,.bullet=1},
    {.start=20,.end=25,.align=RMGUI_RICHTEXT_RIGHT,.indent=4}
};
static const rmgui_richtext_document_t doc={text,sizeof text-1,spans,6,paragraphs,2};
static const rmgui_rect_t box={0,0,110,100};

static void geometry(rmgui_richtext_t *widget,const rmgui_richtext_layout_t *layout)
{
    const rmgui_richtext_line_t *row=layout->lines;
    assert(layout->count==3);
    assert(row[0].start==0 && row[0].end==11 && row[0].next==12 && row[0].width==80);
    assert(row[0].x==19 && row[0].height==rmgui_font_line_height(24));
    assert(row[1].start==12 && row[1].end==19 && row[1].next==20 && row[1].width==70 && row[1].x==24);
    assert(row[2].start==20 && row[2].end==25 && row[2].x==60 && row[2].height==30);
    assert(glyphs[0].glyph.cluster==0 && glyphs[0].glyph.end==2 && glyphs[0].glyph.codepoint=='W');
    assert(glyphs[2].glyph.cluster==9 && glyphs[3].glyph.cluster==7 &&
        glyphs[4].glyph.cluster==5 && glyphs[5].glyph.cluster==3);

    rmgui_richtext_hit_t left,right;
    assert(!rmgui_richtext_hit(layout,row[0].x+61,1,&left));
    assert(!rmgui_richtext_hit(layout,row[0].x+69,1,&right));
    assert(left.offset==7 && left.affinity==RMGUI_TEXT_AFFINITY_BEFORE && left.span==1 && left.link_id==17);
    assert(right.offset==5 && right.affinity==RMGUI_TEXT_AFFINITY_AFTER && right.span==1 && right.link_id==17);
    size_t offset;
    rmgui_text_affinity_t affinity;
    assert(!rmgui_a11y_text_offset(&layout->shaped,61,1,&offset,&affinity));
    assert(offset==left.offset && affinity==left.affinity);
    assert(!rmgui_richtext_select(widget,left.offset,right.offset));
    assert(rmgui_richtext_select(widget,6,7)==-1 && widget->anchor==7 && widget->caret==5);
    char copy[16];
    size_t length;
    assert(!rmgui_richtext_copy(widget,copy,sizeof copy,&length));
    assert(length==2 && !strcmp(copy,"\xd7\x91"));

    rmgui_rect_t pieces[4];
    size_t count=99;
    assert(!rmgui_a11y_richtext_selection(widget,5,7,pieces,4,&count));
    assert(count==1 && pieces[0].x==79 && pieces[0].w==10 && pieces[0].h==row[0].height);
    assert(!rmgui_a11y_richtext_selection(widget,2,5,NULL,0,&count) && count==2);
    pieces[0]=(rmgui_rect_t){123,0,0,0};
    assert(rmgui_a11y_richtext_selection(widget,2,5,pieces,1,&count)==-1);
    assert(rmgui_a11y_richtext_selection(widget,2,4,pieces,4,&count)==-1);
    assert(count==2 && pieces[0].x==123);
    assert(!rmgui_a11y_richtext_selection(widget,2,5,pieces,4,&count));
    assert(count==2 && pieces[0].x==49 && pieces[0].w==10 && pieces[1].x==89 && pieces[1].w==10);
    assert(!rmgui_a11y_richtext_selection(widget,1,2,pieces,4,&count));
    assert(count==1 && pieces[0].x==19 && pieces[0].w==30);
    assert(!rmgui_a11y_richtext_selection(widget,1,1,pieces,4,&count) && count==0);

    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_POINTER_PRESS,.u.pointer={.x=row[0].x+61,.y=1}};
    rmgui_input_result_t result=rmgui_richtext_input(widget,box,&in);
    assert(result.captured && widget->caret==7 && widget->affinity==left.affinity);
    in.kind=RMGUI_INPUT_KIND_POINTER_RELEASE;
    result=rmgui_richtext_input(widget,box,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_ACTIVATE && result.value==17);
    rmgui_a11y_record_t link;
    assert(!rmgui_a11y_from_richtext(widget,left.span,"link",&link) && link.role==RMGUI_A11Y_ROLE_LINK);
    assert(!rmgui_richtext_a11y_action(widget,left.span,&result) && result.value==17);
    in=(rmgui_input_t){.kind=RMGUI_INPUT_KIND_KEY,.u.key={.key=RMGUI_INPUT_KEY_RIGHT}};
    result=rmgui_richtext_input(widget,box,&in);
    assert(result.consumed && widget->caret==5);
}

static void paint_inline(void *user,rmgui_target_t *target,rmgui_rect_t rect,rmgui_rect_t clip,unsigned glyph)
{
    unsigned *count=user;
    (*count)++;
    assert(glyph==8 && rect.x==70 && rect.w==19 && rect.h==30);
    rmgui_draw_fill_rect_to(target,rmgui_rect_intersect(rect,clip),(rmgui_color_t){80,40,210,255});
}

static void rendering(rmgui_richtext_t *widget)
{
    static unsigned char pixels[110*100*4], replay[sizeof pixels];
    static rmgui_draw_command_t commands[128];
    static rmgui_draw_resource_t resources[64];
    static union {max_align_t align;unsigned char bytes[65536];} payload;
    rmgui_draw_stream_t stream={.commands=commands,.command_capacity=128,.resources=resources,
        .resource_capacity=64,.payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
    rmgui_fb_t cpu_fb={110,100,pixels}, replay_fb={110,100,replay};
    rmgui_target_t cpu=rmgui_target_cpu(&cpu_fb), record=rmgui_target_record(&stream,110,100);
    const rmgui_rect_t clip={7,1,94,98};
    unsigned hooks=0;
    assert(!rmgui_richtext_select(widget,2,5));
    assert(!rmgui_richtext_prepare_to(widget,&cpu) && !rmgui_richtext_prepare_to(widget,&record));
    rmgui_richtext_paint_to(&cpu,widget,box,clip,paint_inline,&hooks);
    rmgui_richtext_paint_to(&record,widget,box,clip,paint_inline,&hooks);
    assert(hooks==2 && rmgui_target_submit(&stream,&replay_fb,NULL,0)==RMGUI_TARGET_OK);
    assert(!memcmp(pixels,replay,sizeof pixels));
    const unsigned char *bottom=pixels+(size_t)(widget->layout->lines[0].height-1)*110*4;
    assert(bottom[4*49+1]==200 && bottom[4*89+1]==200);
    assert(bottom[4*65+1]!=200 && bottom[4*85+1]!=200);
    for(size_t i=0;i<sizeof pixels;++i) digest=(digest^pixels[i])*UINT32_C(16777619);
}

static void refusal_and_null(void)
{
    rmgui_richtext_line_t a[16]={0},b[16]={0};
    rmgui_richtext_layout_t plain={.lines=a,.capacity=16},other={.lines=b,.capacity=16};
    rmgui_richtext_t widget={.shape_workspace=&storage};
    assert(!rmgui_richtext_layout(NULL,&doc,&fonts,&style,99,&plain));
    assert(!rmgui_richtext_layout(&widget,&doc,&fonts,&style,99,&other));
    assert(!other.text_options && !other.shape_workspace && !other.shaped.glyph_count);
    assert(plain.count==other.count && plain.height==other.height);
    for(size_t i=0;i<plain.count;i++){
        assert(a[i].start==b[i].start && a[i].end==b[i].end && a[i].next==b[i].next);
        assert(a[i].x==b[i].x && a[i].y==b[i].y && a[i].width==b[i].width && a[i].height==b[i].height);
    }
    rmgui_richtext_hit_t hit;
    assert(!rmgui_richtext_hit(&plain,plain.lines[0].x+1,1,&hit) && hit.offset==0);
    const rmgui_text_options_t options={0};
    widget.text_options=&options;
    unsigned char saved[sizeof other], lines[sizeof b];
    memcpy(saved,&other,sizeof saved);memcpy(lines,b,sizeof lines);
    widget.shape_workspace=NULL;
    assert(rmgui_richtext_layout(&widget,&doc,&fonts,&style,99,&other)==-1);
    widget.shape_workspace=&storage;
    size_t capacity=storage.line_capacity;
    storage.line_capacity=1;
    assert(rmgui_richtext_layout(&widget,&doc,&fonts,&style,99,&other)==-1);
    storage.line_capacity=capacity;
    assert(!memcmp(saved,&other,sizeof saved) && !memcmp(lines,b,sizeof lines));
    other.capacity=1;
    memcpy(saved,&other,sizeof saved);
    assert(rmgui_richtext_layout(&widget,&doc,&fonts,&style,99,&other)==-1);
    assert(!memcmp(saved,&other,sizeof saved) && !memcmp(lines,b,sizeof lines));
}

static void fallback(void)
{
    if(rmgui_font_covers(&regular,0x2190,16))return;
    const rmgui_font_t *const choices[]={&mono};
    const rmgui_fallback_request_t request={.fonts=choices,.font_count=1,.sticky=1};
    const rmgui_text_options_t options={.fallback=&request,.storage=&storage};
    const char mixed[]="\xe2\x86\x90" "A";
    const rmgui_richtext_span_t span={.length=sizeof mixed-1};
    const rmgui_richtext_paragraph_t paragraph={.end=sizeof mixed-1};
    const rmgui_richtext_document_t document={mixed,sizeof mixed-1,&span,1,&paragraph,1};
    rmgui_richtext_line_t lines[2];
    rmgui_richtext_layout_t layout={.lines=lines,.capacity=2};
    rmgui_richtext_t widget={.text_options=&options};
    assert(!rmgui_richtext_layout(&widget,&document,&fonts,&style,100,&layout));
    assert(layout.shaped.glyph_count==2 && glyphs[0].font==&mono && glyphs[1].font==&regular);
}

int main(int argc,char **argv)
{
    char language[]="und";
    const rmgui_shaper_t shaper={.shape=host_shape,.user=language};
    const rmgui_text_options_t options={.shaper=&shaper,.script=42,.language=language,.caret_policy=RMGUI_TEXT_CARET_VISUAL};
    int digest_mode=argc>1 && !strcmp(argv[1],"--digest");
    unsigned char *a=load(&regular,argc>1+digest_mode?argv[1+digest_mode]:"assets/fonts/NotoSans-Regular.ttf");
    unsigned char *b=load(&mono,"assets/fonts/NotoSansMono-Regular.ttf");
    rmgui_richtext_line_t lines[8];
    rmgui_richtext_layout_t layout={.lines=lines,.capacity=8};
    rmgui_richtext_t widget={.text_options=&options,.shape_workspace=&storage};
    assert(!rmgui_richtext_layout(&widget,&doc,&fonts,&style,99,&layout));
    assert(!rmgui_richtext_init(&widget,&layout) && widget.text_options==&options && widget.shape_workspace==&storage);
    geometry(&widget,&layout);
    rendering(&widget);
    refusal_and_null();
    fallback();
    rmgui_font_fini(&mono);rmgui_font_fini(&regular);free(b);free(a);
    if(digest_mode) printf("digest=%08x\n",(unsigned)digest);
    else puts("PASS richtext_shaped");
    return 0;
}
