#include <rmgui/richtext.h>
#include <rmgui/target_font.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#define CHECK(x) do { if(!(x)){fprintf(stderr,"richtext:%d: %s\n",__LINE__,#x);exit(1);} }while(0)
static rmgui_font_t regular,bold,italic,mono;
static unsigned char *font_bytes[4];
static uint64_t digest=UINT64_C(1469598103934665603);
static void hash(const void *p,size_t n){const unsigned char *s=p;while(n--)digest=(digest^*s++)*UINT64_C(1099511628211);}
static void number(size_t n){unsigned char b[8];for(size_t i=0;i<8;i++)b[i]=(unsigned char)((uint64_t)n>>(i*8));hash(b,8);}
static void load(rmgui_font_t *f,const char *path,int i)
{
    FILE *fp=fopen(path,"rb");long n;CHECK(fp);CHECK(!fseek(fp,0,SEEK_END));n=ftell(fp);CHECK(n>0);rewind(fp);
    font_bytes[i]=malloc((size_t)n);CHECK(font_bytes[i]);CHECK(fread(font_bytes[i],1,(size_t)n,fp)==(size_t)n);CHECK(!fclose(fp));CHECK(!rmgui_font_init(f,font_bytes[i],(size_t)n));
}
static rmgui_richtext_fonts_t fonts(void){return (rmgui_richtext_fonts_t){&regular,&bold,&italic,&bold,&mono};}
static rmgui_richtext_style_t style(void){return (rmgui_richtext_style_t){16,2,{23,29,41,255},{240,241,245,255},{70,140,210,125},{20,80,180,255}};}
static char clipboard[512];static size_t clipboard_length;static int clipboard_refuse,cursor_calls;
static int clipboard_set(void *context,const char *text,size_t n)
{CHECK(context==clipboard);if(clipboard_refuse)return -1;CHECK(n<sizeof clipboard);memcpy(clipboard,text,n);clipboard[n]=0;clipboard_length=n;return 0;}
static void cursor_set(void *context,rmgui_cursor_t cursor)
{CHECK(context==clipboard&&cursor!=RMGUI_CURSOR_NONE);cursor_calls++;}
static void parser(void)
{
    static char text[256],before_text[256];static rmgui_richtext_span_t spans[32],before_spans[32];static rmgui_richtext_paragraph_t paras[16],before_paras[16];
    rmgui_richtext_markdown_t m={.text=text,.text_capacity=sizeof text,.spans=spans,.span_capacity=32,.paragraphs=paras,.paragraph_capacity=16},saved;
    const char *src="# Title\n- **bold** *ital* `mono` [go](topic-id)\n\\*literal* [bad]( unmatched ** tail\n";
    CHECK(!rmgui_richtext_markdown(src,strlen(src),16,&m));
    CHECK(!strcmp(text,"Title\nbold ital mono go\n*literal* [bad]( unmatched ** tail\n"));CHECK(m.document.paragraph_count==4);CHECK(paras[1].bullet==1);CHECK(spans[0].font_px==28);
    {unsigned found=0;for(size_t i=0;i<m.document.span_count;i++){found|=spans[i].flags;if(spans[i].link_id){CHECK(spans[i].link_id==1);CHECK(spans[i].link_length==8);CHECK(!memcmp(spans[i].link_target,"topic-id",8));}}CHECK((found&15)==15);}
    hash(text,m.document.length);number(m.document.span_count);
    saved=m;memcpy(before_text,text,sizeof text);memcpy(before_spans,spans,sizeof spans);memcpy(before_paras,paras,sizeof paras);
    m.text_capacity=m.document.length;{rmgui_richtext_markdown_t old=m;CHECK(rmgui_richtext_markdown(src,strlen(src),16,&m)==-1);CHECK(!memcmp(&old,&m,sizeof m));}
    CHECK(!memcmp(text,before_text,sizeof text));CHECK(!memcmp(spans,before_spans,sizeof spans));CHECK(!memcmp(paras,before_paras,sizeof paras));m=saved;
    m.span_capacity=1;CHECK(rmgui_richtext_markdown(src,strlen(src),16,&m)==-1);CHECK(!memcmp(text,before_text,sizeof text));m=saved;
    m.paragraph_capacity=1;CHECK(rmgui_richtext_markdown(src,strlen(src),16,&m)==-1);CHECK(!memcmp(text,before_text,sizeof text));m=saved;
    CHECK(rmgui_richtext_markdown("\xc0\x80",2,16,&m)==-1);CHECK(rmgui_richtext_markdown("a\0b",3,16,&m)==-1);CHECK(rmgui_richtext_markdown("# a",3,INT_MAX,&m)==-1);CHECK(!memcmp(text,before_text,sizeof text));
    CHECK(!rmgui_richtext_markdown("",0,16,&m));CHECK(!m.document.length&&m.document.paragraph_count==1&&m.document.span_count==0);
    CHECK(!rmgui_richtext_markdown("**unclosed * a ` b [x](\n## title\n* item\n",strlen("**unclosed * a ` b [x](\n## title\n* item\n"),16,&m));CHECK(paras[1].end>paras[1].start);CHECK(paras[2].bullet);
    CHECK(!rmgui_richtext_markdown("`**raw**` [x](1) [y](two) \\é",strlen("`**raw**` [x](1) [y](two) \\é"),16,&m));CHECK(!strcmp(text,"**raw** x y é"));CHECK(spans[0].flags==RMGUI_RICHTEXT_MONO);
    {int links=0;for(size_t i=0;i<m.document.span_count;i++)if(spans[i].link_id)CHECK(spans[i].link_id==++links);CHECK(links==2);}
}
static void parser_map(void)
{
    const char src[]="# **bold**\n- *it*`raw`[a](https://host/b)b \\é [bad](\n";
    const struct {const char *bytes;int hidden;} expected[]={
        {"# **",1},{"bold",0},{"**",1},{"\n",0},{"- *",1},{"it",0},
        {"*`",1},{"raw",0},{"`[",1},{"a",0},{"](https://host/b)",1},
        {"b ",0},{"\\",1},{"é [bad](\n",0},
    };
    char text[128];
    rmgui_richtext_span_t spans[16];
    rmgui_richtext_paragraph_t paras[8];
    rmgui_richtext_markdown_run_t runs[sizeof expected/sizeof *expected];
    rmgui_richtext_markdown_t m={
        .text=text,.text_capacity=sizeof text,.spans=spans,.span_capacity=16,
        .paragraphs=paras,.paragraph_capacity=8};
    rmgui_richtext_markdown_map_t map={.runs=runs,.capacity=sizeof runs/sizeof *runs};
    CHECK(!rmgui_richtext_markdown_mapped(src,sizeof src-1,16,&m,&map));
    CHECK(map.count==sizeof runs/sizeof *runs);
    CHECK(!strcmp(text,"bold\nitrawab é [bad](\n"));
    size_t source=0,display=0;
    for(size_t i=0;i<map.count;i++){
        size_t n=strlen(expected[i].bytes);
        CHECK(runs[i].source_start==source&&runs[i].source_length==n);
        CHECK(!memcmp(src+source,expected[i].bytes,n));
        CHECK(runs[i].display_start==display);
        CHECK(runs[i].display_length==(expected[i].hidden?0:n));
        if(!expected[i].hidden)CHECK(!memcmp(text+display,src+source,n));
        source+=n;display+=runs[i].display_length;
    }
    CHECK(source==sizeof src-1&&display==m.document.length);

    rmgui_richtext_markdown_run_t before[sizeof runs/sizeof *runs];
    memcpy(before,runs,sizeof runs);
    map.capacity=1;
    CHECK(rmgui_richtext_markdown_mapped("[x](y)",6,16,&m,&map)==-1);
    CHECK(map.count==sizeof runs/sizeof *runs&&!memcmp(runs,before,sizeof runs));
    CHECK(m.document.length==display&&!strcmp(text,"bold\nitrawab é [bad](\n"));
    CHECK(m.document.span_count>0&&spans[0].flags==RMGUI_RICHTEXT_BOLD);
    CHECK(paras[0].end==5);

    CHECK(!rmgui_richtext_markdown_mapped("# ",2,16,&m,&map));
    CHECK(!m.document.length&&map.count==1);
    CHECK(!runs[0].source_start&&runs[0].source_length==2);
    CHECK(!runs[0].display_start&&!runs[0].display_length);
    map=(rmgui_richtext_markdown_map_t){.count=99};
    CHECK(!rmgui_richtext_markdown_mapped("",0,16,&m,&map));
    CHECK(!m.document.length&&!map.count);
}
static void styling(void)
{
    rmgui_style_ext_resolved_property_t props[]={
        {.name="font-size",.kind=RMGUI_STYLE_EXT_LENGTH,.integer=19},
        {.name="line-gap",.kind=RMGUI_STYLE_EXT_LENGTH,.integer=4},
        {.name="selection",.kind=RMGUI_STYLE_EXT_COLOR,.color={1,2,3,99}}};
    rmgui_style_ext_resolved_t resolved={props,3,3,0};rmgui_richtext_style_t st=style(),out=st,old;
    CHECK(!rmgui_richtext_style(&resolved,&st,&out));CHECK(out.font_px==19&&out.line_gap==4&&out.selection.a==99);old=out;
    props[0].kind=RMGUI_STYLE_EXT_INT;CHECK(rmgui_richtext_style(&resolved,&st,&out)==-1);CHECK(!memcmp(&old,&out,sizeof out));
}
static void layout_input(void)
{
    const char *text="Aé link word wraps here\nsecond line\n";size_t n=strlen(text);
    rmgui_richtext_span_t spans[]={
        {.start=0,.length=4},
        {.start=4,.length=4,.flags=RMGUI_RICHTEXT_UNDERLINE,.link_id=42},
        {.start=8,.length=0,.flags=RMGUI_RICHTEXT_BOLD,.font_px=20}};
    rmgui_richtext_paragraph_t paras[]={{0,24,RMGUI_RICHTEXT_CENTER,3,1},{24,36,RMGUI_RICHTEXT_RIGHT,5,0},{36,36,RMGUI_RICHTEXT_LEFT,0,0}};
    rmgui_richtext_document_t d={text,n,spans,3,paras,3};rmgui_richtext_fonts_t f=fonts();rmgui_richtext_style_t st=style();static rmgui_richtext_line_t lines[64],before[64];
    rmgui_richtext_layout_t l={.lines=lines,.capacity=64},old;rmgui_richtext_t s;rmgui_richtext_hit_t h;rmgui_input_t in={0};rmgui_input_result_t result;
    /* Find paragraph byte boundaries rather than mixing Unicode character and byte counts. */
    paras[0].end=(size_t)(strchr(text,'\n')-text)+1;paras[1].start=paras[0].end;paras[1].end=n;paras[2].start=paras[2].end=n;spans[2].length=n-8;
    CHECK(!rmgui_richtext_layout(NULL,&d,&f,&st,105,&l));CHECK(l.count>=4);CHECK(l.lines[0].x>=19);CHECK(l.lines[l.count-1].start==n);CHECK(!rmgui_richtext_init(&s,&l));
    for(size_t i=0;i<l.count;i++){CHECK(lines[i].start<=lines[i].end);CHECK(lines[i].end<=lines[i].next);if(i)CHECK(lines[i].y>lines[i-1].y);number(lines[i].start);number((size_t)lines[i].width);number((size_t)lines[i].height);}
    old=l;memcpy(before,lines,sizeof lines);l.capacity=1;{rmgui_richtext_layout_t b=l;CHECK(rmgui_richtext_layout(NULL,&d,&f,&st,105,&l)==-1);CHECK(!memcmp(&b,&l,sizeof l));CHECK(!memcmp(before,lines,sizeof lines));}l=old;
    spans[0].length=2;CHECK(rmgui_richtext_layout(NULL,&d,&f,&st,105,&l)==-1);CHECK(!memcmp(before,lines,sizeof lines));spans[0].length=4;
    CHECK(!rmgui_richtext_select(&s,1,3));CHECK(rmgui_richtext_select(&s,2,3)==-1);CHECK(s.anchor==1&&s.caret==3);
    {char copy[64]="preserved";size_t len=123;CHECK(rmgui_richtext_copy(&s,copy,2,&len)==-1);CHECK(!strcmp(copy,"preserved")&&len==123);CHECK(!rmgui_richtext_copy(&s,copy,sizeof copy,&len));CHECK(len==2&&!strcmp(copy,"é"));}
    CHECK(!rmgui_richtext_hit(&l,INT_MIN,INT_MIN,&h));CHECK(h.offset==0&&!h.link_id);CHECK(!rmgui_richtext_hit(&l,INT_MAX,INT_MAX,&h));CHECK(h.offset==n);
    /* Dedicated unwrapped link line to exercise exact hit span and click. */
    paras[0].align=RMGUI_RICHTEXT_LEFT;paras[0].bullet=0;paras[0].indent=0;CHECK(!rmgui_richtext_layout(NULL,&d,&f,&st,500,&l));
    {int x=rmgui_font_measure(&regular,text,4,16)+1;CHECK(!rmgui_richtext_hit(&l,x,1,&h));CHECK(h.span==1&&h.link_id==42);
        in.kind=RMGUI_INPUT_KIND_POINTER_MOVE;in.u.pointer.x=x;in.u.pointer.y=1;result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,50},&in);CHECK(result.cursor==RMGUI_CURSOR_POINTER);
        in.kind=RMGUI_INPUT_KIND_POINTER_PRESS;result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,50},&in);CHECK(result.captured);
        in.kind=RMGUI_INPUT_KIND_POINTER_RELEASE;result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,50},&in);CHECK(result.kind==RMGUI_INPUT_RESULT_ACTIVATE&&result.value==42&&!result.captured);
    }
    CHECK(!rmgui_richtext_select(&s,0,0));in.kind=RMGUI_INPUT_KIND_KEY;in.u.key.key=RMGUI_INPUT_KEY_RIGHT;in.u.key.mods=RMGUI_INPUT_MOD_SHIFT;result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(s.anchor==0&&s.caret==1&&result.consumed);
    result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(s.caret==3);in.u.key.key=RMGUI_INPUT_KEY_CHAR;in.u.key.mods=RMGUI_INPUT_MOD_CTRL;in.u.key.codepoint='a';rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(s.anchor==0&&s.caret==n&&s.scroll_y>0);
    in.u.key.codepoint='c';result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(result.kind==RMGUI_INPUT_RESULT_ACTION&&result.value==RMGUI_RICHTEXT_COPY&&s.anchor==0&&s.caret==n);
    in.u.key.key=RMGUI_INPUT_KEY_HOME;rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(s.caret==0&&s.scroll_y==0);
    in.u.key.mods=0;in.u.key.key=RMGUI_INPUT_KEY_DOWN;rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(s.caret==paras[1].start);
    in.kind=RMGUI_INPUT_KIND_WHEEL;in.u.wheel.x=1;in.u.wheel.y=1;in.u.wheel.notches_y=INT_MAX;rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(s.scroll_y==l.height-25);
    s.disabled=1;in.kind=RMGUI_INPUT_KIND_POINTER_PRESS;in.u.pointer.x=1;in.u.pointer.y=1;result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(result.kind==RMGUI_INPUT_RESULT_REFUSED&&!result.captured);
    {rmgui_a11y_record_t a;CHECK(!rmgui_a11y_from_richtext(&s,SIZE_MAX,"document",&a));CHECK(a.role==RMGUI_A11Y_ROLE_TEXT&&(a.states&RMGUI_A11Y_STATE_READONLY));CHECK(!rmgui_a11y_from_richtext(&s,1,"link",&a));CHECK(a.role==RMGUI_A11Y_ROLE_LINK);CHECK(!rmgui_richtext_a11y_action(&s,1,&result));CHECK(result.kind==RMGUI_INPUT_RESULT_REFUSED);s.disabled=0;CHECK(!rmgui_richtext_a11y_action(&s,1,&result));CHECK(result.value==42);CHECK(rmgui_richtext_a11y_action(&s,0,&result)==-1);}
    {rmgui_host_t host={.context=clipboard,.clipboard_set=clipboard_set,.request_cursor=cursor_set};
        s.host=&host;in.kind=RMGUI_INPUT_KIND_KEY;in.u.key.key=RMGUI_INPUT_KEY_CHAR;in.u.key.mods=RMGUI_INPUT_MOD_META;in.u.key.codepoint='c';
        CHECK(!rmgui_richtext_select(&s,1,3));result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(result.kind==RMGUI_INPUT_RESULT_ACTION&&clipboard_length==2&&!strcmp(clipboard,"é"));
        clipboard_refuse=1;result=rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(result.kind==RMGUI_INPUT_RESULT_REFUSED&&s.anchor==1&&s.caret==3);clipboard_refuse=0;
        in.kind=RMGUI_INPUT_KIND_POINTER_MOVE;in.u.pointer.x=1;in.u.pointer.y=1;rmgui_richtext_input(&s,(rmgui_rect_t){0,0,500,25},&in);CHECK(cursor_calls>0);s.host=NULL;
    }
    CHECK(rmgui_richtext_layout(NULL,NULL,&f,&st,10,&l)==-1);CHECK(rmgui_richtext_select(NULL,0,0)==-1);
}
static int hit_advance(void *user,uint32_t cp)
{
    if(cp==0x2192)++*(unsigned *)user;
    return 8;
}
static int hit_kern(void *user,uint32_t left,uint32_t right)
{
    (void)user;
    return left=='A'&&right=='V'?-2:0;
}
static int hit_box(void *user,uint32_t cp,int px,int *x0,int *y0,int *x1,int *y1)
{
    (void)user;(void)cp;
    *x0=*y1=0;*y0=-px/2;*x1=px/2;
    return 1;
}
static int hit_render(void *user,uint32_t cp,int px,unsigned char *out,int w,int h,int stride)
{
    (void)user;(void)cp;(void)px;
    for(int y=0;y<h;y++)memset(out+(size_t)y*stride,255,(size_t)w);
    return 1;
}
static void hit_testing(void)
{
    static rmgui_font_t font;
    static const rmgui_font_provider_t provider={12,-4,hit_advance,hit_kern,hit_box,hit_render};
    unsigned advances=0;
    CHECK(!rmgui_font_init_provider(&font,&provider,&advances));
    const rmgui_richtext_fonts_t f={.regular=&font};
    rmgui_richtext_style_t st=style();
    rmgui_richtext_line_t lines[2];
    rmgui_richtext_layout_t l={.lines=lines,.capacity=2};
    rmgui_richtext_hit_t h;

    const char text[]="A\nAV\xc3\xa9\xe2\x80\x8d" "AV\xef\xbf\xbc" "AV";
    const rmgui_richtext_span_t spans[]={
        {.length=10,.link_id=1},
        {.start=10,.length=1,.font_px=24,.link_id=2},
        {.start=11,.length=3,.inline_width=10,.inline_height=24,.link_id=3},
        {.start=14,.length=2}
    };
    const rmgui_richtext_paragraph_t paragraphs[]={{.end=2},{.start=2,.end=16,.indent=5}};
    rmgui_richtext_document_t d={text,sizeof text-1,spans,4,paragraphs,2};
    /* Unkerned at each prefix end, kerned within (but never across) spans. */
    const struct {size_t end,span;int right;} edges[]={
        {3,0,8},{4,0,14},{6,0,22},{9,0,22},{10,0,30},{11,1,42},
        {14,2,52},{15,3,60},{16,3,66}
    };
    CHECK(!rmgui_richtext_layout(NULL,&d,&f,&st,100,&l));
    CHECK(l.count==2&&lines[1].width==66);
    size_t j=0;
    for(int x=-1;x<=67;x++){
        while(j+1<sizeof edges/sizeof *edges&&x>=edges[j].right)j++;
        int left=j?edges[j-1].right:0;
        size_t offset=2*x<left+edges[j].right?(j?edges[j-1].end:2):edges[j].end;
        int link=x>=0&&x<66?spans[edges[j].span].link_id:0;
        CHECK(!rmgui_richtext_hit(&l,lines[1].x+x,lines[1].y,&h));
        CHECK(h.line==1&&h.offset==offset&&h.span==edges[j].span&&h.link_id==link&&
            h.affinity==RMGUI_TEXT_AFFINITY_AFTER);
    }
    CHECK(!rmgui_richtext_hit(&l,lines[1].x+47,lines[1].y+lines[1].height,&h));
    CHECK(h.offset==14&&h.span==2&&!h.link_id);

    /* The arrow is outside the font's fixed glyph slots, making its
     * advance callback a deterministic measure of real glyph work. */
    enum { RUNS=16, RUN_LENGTH=64, GLYPHS=RUNS*RUN_LENGTH };
    char long_text[3*GLYPHS];
    rmgui_richtext_span_t long_spans[RUNS];
    for(size_t i=0;i<GLYPHS;i++)memcpy(long_text+3*i,"\xe2\x86\x92",3);
    for(size_t i=0;i<RUNS;i++)
        long_spans[i]=(rmgui_richtext_span_t){.start=3*i*RUN_LENGTH,.length=3*RUN_LENGTH,
            .link_id=(int)i+1};
    const rmgui_richtext_paragraph_t para={.end=sizeof long_text};
    d=(rmgui_richtext_document_t){long_text,sizeof long_text,long_spans,RUNS,&para,1};
    CHECK(!rmgui_richtext_layout(NULL,&d,&f,&st,8*GLYPHS+1,&l));
    CHECK(l.count==1&&lines[0].width==8*GLYPHS);
    advances=0;
    CHECK(!rmgui_richtext_hit(&l,8*GLYPHS-1,0,&h));
    CHECK(h.offset==sizeof long_text&&h.span==RUNS-1&&h.link_id==RUNS);
    CHECK(advances<=3*GLYPHS);
    rmgui_font_fini(&font);
}
static int hooks;
static void inline_paint(void *ud,rmgui_target_t *t,rmgui_rect_t r,rmgui_rect_t clip,unsigned glyph)
{CHECK(ud==&hooks&&glyph==7);hooks++;rmgui_draw_fill_rect_to(t,rmgui_rect_intersect(r,clip),(rmgui_color_t){200,40,80,255});}
static void painting(void)
{
    static char text[512];static rmgui_richtext_span_t spans[64];static rmgui_richtext_paragraph_t paras[32];rmgui_richtext_markdown_t m={.text=text,.text_capacity=sizeof text,.spans=spans,.span_capacity=64,.paragraphs=paras,.paragraph_capacity=32};
    const char *src="# Header\n- **Bold** *italic* `mono` [link](help)\nplain line wraps many words here\nlast";
    rmgui_richtext_fonts_t f=fonts();rmgui_richtext_style_t st=style();static rmgui_richtext_line_t lines[64];rmgui_richtext_layout_t l={.lines=lines,.capacity=64};rmgui_richtext_t s;
    static rmgui_draw_command_t cmds[4096];static rmgui_draw_resource_t resources[1024];static union{max_align_t a;unsigned char bytes[1048576];}payload;
    rmgui_draw_stream_t stream={.commands=cmds,.command_capacity=4096,.resources=resources,.resource_capacity=1024,.payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
    static unsigned char pixels[180*150*4],replay[sizeof pixels],wrapper[sizeof pixels];
    rmgui_fb_t fb={180,150,pixels},rf={180,150,replay},wf={180,150,wrapper};
    rmgui_rect_t rect={7,9,160,125},clip={11,13,150,116};rmgui_target_t record,cpu;
    CHECK(!rmgui_richtext_markdown(src,strlen(src),16,&m));
    for(size_t i=0;i<m.document.span_count;i++)if(spans[i].flags&RMGUI_RICHTEXT_BOLD){spans[i].flags|=RMGUI_RICHTEXT_STRIKE|RMGUI_RICHTEXT_BACKGROUND|RMGUI_RICHTEXT_COLOR;spans[i].color=(rmgui_color_t){180,60,10,255};spans[i].background=(rmgui_color_t){240,200,40,180};}
    paras[2].align=RMGUI_RICHTEXT_CENTER;paras[3].align=RMGUI_RICHTEXT_RIGHT;
    CHECK(!rmgui_richtext_layout(NULL,&m.document,&f,&st,160,&l));CHECK(!rmgui_richtext_init(&s,&l));CHECK(!rmgui_richtext_select(&s,3,m.document.length-4));s.scroll_y=5;
    memcpy(replay,pixels,sizeof pixels);memcpy(wrapper,pixels,sizeof pixels);record=rmgui_target_record(&stream,180,150);
    for(size_t i=0;i<m.document.span_count;i++){
        rmgui_font_t *font=spans[i].flags&RMGUI_RICHTEXT_MONO?&mono:spans[i].flags&RMGUI_RICHTEXT_BOLD?&bold:spans[i].flags&RMGUI_RICHTEXT_ITALIC?&italic:&regular;
        CHECK(!rmgui_font_prepare_to(font,&record,text+spans[i].start,spans[i].length,spans[i].font_px));
    }
    CHECK(!rmgui_font_prepare_to(&regular,&record,"\xe2\x80\xa2",3,16));
    rmgui_richtext_paint(&fb,&s,rect,clip,NULL,NULL);cpu=rmgui_target_cpu(&wf);rmgui_richtext_paint_to(&cpu,&s,rect,clip,NULL,NULL);CHECK(!memcmp(pixels,wrapper,sizeof pixels));
    rmgui_richtext_paint_to(&record,&s,rect,clip,NULL,NULL);CHECK(rmgui_target_submit(&stream,&rf,NULL,0)==RMGUI_TARGET_OK);CHECK(!memcmp(pixels,replay,sizeof pixels));hash(pixels,sizeof pixels);
    /* An inline replacement reserves exact dimensions; invisible lines never
     * invoke the host hook. */
    {const char replacement[]="\xef\xbf\xbc\n\xef\xbf\xbc\n\xef\xbf\xbc";rmgui_richtext_span_t v[5]={
        {.start=0,.length=3,.inline_width=31,.inline_height=24,.glyph=7},{.start=3,.length=1},
        {.start=4,.length=3,.inline_width=31,.inline_height=24,.glyph=7},{.start=7,.length=1},
        {.start=8,.length=3,.inline_width=31,.inline_height=24,.glyph=7}};
        rmgui_richtext_paragraph_t p[3]={{0,4,0,0,0},{4,8,0,0,0},{8,11,0,0,0}};rmgui_richtext_document_t d={replacement,11,v,5,p,3};
        CHECK(!rmgui_richtext_layout(NULL,&d,&f,&st,100,&l));CHECK(l.lines[0].width==31&&l.lines[0].height==24);CHECK(!rmgui_richtext_init(&s,&l));hooks=0;rmgui_richtext_paint(&fb,&s,(rmgui_rect_t){0,0,100,24},(rmgui_rect_t){0,0,100,24},inline_paint,&hooks);CHECK(hooks==1);
        s.scroll_y=26;hooks=0;rmgui_richtext_paint(&fb,&s,(rmgui_rect_t){0,0,100,24},(rmgui_rect_t){0,0,100,24},inline_paint,&hooks);CHECK(hooks==1);hash(pixels,sizeof pixels);
    }
}
static char xt[512];static rmgui_richtext_span_t xs[64];static rmgui_richtext_paragraph_t xp[32];static rmgui_richtext_markdown_run_t xr[256];
static rmgui_richtext_markdown_t xm;static rmgui_richtext_markdown_map_t xmap;
#include "richtext_chat_vectors.h"
static int mdx(const char *src,const rmgui_richtext_markdown_options_t *o)
{
    xm=(rmgui_richtext_markdown_t){.text=xt,.text_capacity=sizeof xt,.spans=xs,.span_capacity=64,.paragraphs=xp,.paragraph_capacity=32};
    xmap=(rmgui_richtext_markdown_map_t){.runs=xr,.capacity=256};
    return rmgui_richtext_markdown_mapped_ex(src,strlen(src),16,o,&xm,&xmap);
}
/* Runs cover the source in order; visible runs are verbatim at their display_start;
 * hidden runs add no display bytes; display bytes never overlap or run backwards. */
static void map_invariants(const char *src)
{
    size_t source=0,display=0;
    for(size_t i=0;i<xmap.count;i++){
        CHECK(xr[i].source_start==source&&xr[i].display_start>=display);
        if(xr[i].display_length){
            CHECK(xr[i].display_length==xr[i].source_length);
            CHECK(!memcmp(xt+xr[i].display_start,src+source,xr[i].source_length));
        }
        source+=xr[i].source_length;display=xr[i].display_start+xr[i].display_length;
    }
    CHECK(source==strlen(src)&&display<=xm.document.length);
}
/* Display byte of visible source byte p, or SIZE_MAX when hidden. */
static size_t project(size_t p)
{
    for(size_t i=0;i<xmap.count;i++)
        if(p>=xr[i].source_start&&p<xr[i].source_start+xr[i].source_length)
            return xr[i].display_length?xr[i].display_start+(p-xr[i].source_start):SIZE_MAX;
    return SIZE_MAX;
}
static size_t links_of(const char **target,size_t *length,unsigned *flags)
{
    size_t n=0;
    for(size_t i=0;i<xm.document.span_count;i++)if(xs[i].link_id){
        if(!n){*target=xs[i].link_target;*length=xs[i].link_length;*flags=xs[i].flags;}
        n++;
    }
    return n;
}
/* Per display byte: bold 1, italic 2, code 4, link 8, heading levels 1-3 as 16/32/64.
 * A line feed carries its line's size here and has no style in the client's output. */
static unsigned chat_flags_at(size_t byte)
{
    if(xt[byte]=='\n')return 0;
    for(size_t i=0;i<xm.document.span_count;i++)
        if(byte>=xs[i].start&&byte<xs[i].start+xs[i].length){
            unsigned f=0;
            f|=xs[i].flags&RMGUI_RICHTEXT_BOLD?1u:0u;
            f|=xs[i].flags&RMGUI_RICHTEXT_ITALIC?2u:0u;
            f|=xs[i].flags&RMGUI_RICHTEXT_MONO?4u:0u;
            f|=xs[i].link_id?8u:0u;
            f|=xs[i].font_px==28?16u:xs[i].font_px==26?32u:xs[i].font_px==24?64u:0u;
            return f;
        }
    return 0;
}
/* The client's differential vectors for its Chat grammar, byte for byte. */
static void chat_differential(void)
{
    const rmgui_richtext_markdown_options_t chat={RMGUI_RICHTEXT_MARKDOWN_CHAT_INLINE|RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS|RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT|RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT,3};
    for(size_t v=0;v<sizeof chat_vectors/sizeof *chat_vectors;v++){
        const chat_vector_t *c=&chat_vectors[v];
        unsigned want[256]={0};size_t length;
        int ok=!mdx(c->input,&chat)&&!strcmp(xt,c->display);
        if(!ok){fprintf(stderr,"chat vector \"%s\": display %s\n",c->name,mdx(c->input,&chat)?"refused":xt);}
        CHECK(ok);
        length=xm.document.length;CHECK(length<sizeof want/sizeof *want);
        for(int i=0;i<c->span_count;i++)
            for(unsigned b=c->spans[i][0];b<c->spans[i][1];b++)want[b]=c->spans[i][2];
        for(size_t b=0;b<length;b++)
            if(chat_flags_at(b)!=want[b]){fprintf(stderr,"chat vector \"%s\": byte %zu flags %u, want %u\n",c->name,b,chat_flags_at(b),want[b]);CHECK(0);}
        map_invariants(c->input);
    }
}
/* Minimal JSON reading for tests/data/chat_differences.jsonl, whose shape is
 * {"input":S,"display":S,"spans":[[a,b,f],...],"map":[[a,b,d],...]} per line. */
static const char *json_str(const char *p,char *out,size_t cap,size_t *len)
{
    size_t n=0;
    CHECK(*p=='"');p++;
    while(*p!='"'){
        CHECK(*p&&n+5<cap);
        if(*p!='\\'){out[n++]=*p++;continue;}
        p++;
        if(*p=='u'){
            unsigned u=(unsigned)strtoul((char[]){p[1],p[2],p[3],p[4],0},NULL,16);
            p+=5;
            if(u>=0xd800&&u<0xdc00){
                unsigned low;CHECK(p[0]=='\\'&&p[1]=='u');
                low=(unsigned)strtoul((char[]){p[2],p[3],p[4],p[5],0},NULL,16);p+=6;
                u=0x10000+((u-0xd800)<<10)+(low-0xdc00);
            }
            if(u<0x80)out[n++]=(char)u;
            else if(u<0x800){out[n++]=(char)(0xc0|u>>6);out[n++]=(char)(0x80|(u&63));}
            else if(u<0x10000){out[n++]=(char)(0xe0|u>>12);out[n++]=(char)(0x80|((u>>6)&63));out[n++]=(char)(0x80|(u&63));}
            else{out[n++]=(char)(0xf0|u>>18);out[n++]=(char)(0x80|((u>>12)&63));out[n++]=(char)(0x80|((u>>6)&63));out[n++]=(char)(0x80|(u&63));}
            continue;
        }
        switch(*p){
        case 'n':out[n++]='\n';break;
        case 'r':out[n++]='\r';break;
        case 't':out[n++]='\t';break;
        case 'b':out[n++]='\b';break;
        case 'f':out[n++]='\f';break;
        default:CHECK(*p=='"'||*p=='\\'||*p=='/');out[n++]=*p;
        }
        p++;
    }
    out[n]=0;*len=n;return p+1;
}
static const char *json_triples(const char *p,unsigned (*out)[3],size_t cap,size_t *count)
{
    size_t n=0;
    CHECK(*p=='[');p++;
    while(*p!=']'){
        char *e;
        CHECK(*p=='['&&n<cap);p++;
        for(int k=0;k<3;k++){out[n][k]=(unsigned)strtoul(p,&e,10);p=e;if(k<2){CHECK(*p==',');p++;}}
        CHECK(*p==']');p++;n++;
        if(*p==',')p++;
    }
    *count=n;return p+1;
}
/* The client's 889 differences against 0.14.1, produced by running its Luau module:
 * display text, per-byte styles and the visible source map, all byte for byte. */
static void chat_differences(void)
{
    const rmgui_richtext_markdown_options_t chat={RMGUI_RICHTEXT_MARKDOWN_CHAT_INLINE|RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS|RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT|RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT,3};
    static char line[16384];
    FILE *f=fopen("tests/data/chat_differences.jsonl","rb");
    size_t cases=0,failures=0;
    CHECK(f);
    while(fgets(line,sizeof line,f)){
        char input[512],display[512];size_t input_n,display_n,span_n,map_n;
        unsigned spans[64][3],map[64][3],want[512]={0};size_t want_proj[512];
        const char *p=line;int bad=0;
        CHECK(!strncmp(p,"{\"input\":",9));p=json_str(p+9,input,sizeof input,&input_n);
        CHECK(!strncmp(p,",\"display\":",11));p=json_str(p+11,display,sizeof display,&display_n);
        CHECK(!strncmp(p,",\"spans\":",9));p=json_triples(p+9,spans,64,&span_n);
        CHECK(!strncmp(p,",\"map\":",7));p=json_triples(p+7,map,64,&map_n);
        cases++;
        if(mdx(input,&chat)||strcmp(xt,display))bad=1;
        else{
            size_t length=xm.document.length;
            for(size_t i=0;i<span_n;i++)for(unsigned b=spans[i][0];b<spans[i][1]&&b<512;b++)want[b]=spans[i][2];
            for(size_t b=0;b<length;b++)if(chat_flags_at(b)!=want[b])bad=2;
            for(size_t i=0;i<input_n;i++)want_proj[i]=SIZE_MAX;
            for(size_t i=0;i<map_n;i++)for(unsigned b=map[i][0];b<map[i][1];b++)want_proj[b]=map[i][2]+(b-map[i][0]);
            for(size_t i=0;i<input_n;i++)if(project(i)!=want_proj[i])bad=3;
            map_invariants(input);
        }
        if(bad){
            if(++failures<=12)fprintf(stderr,"chat difference %zu (%s): input \"%s\" want display \"%s\"\n",cases,
                bad==1?"display":bad==2?"styles":"map",input,display);
        }
    }
    fclose(f);
    CHECK(cases==889);
    if(failures)fprintf(stderr,"chat differences: %zu of %zu failed\n",failures,cases);
    CHECK(!failures);
}
static void parser_options(void)
{
    const rmgui_richtext_markdown_options_t all={RMGUI_RICHTEXT_MARKDOWN_STRICT_LINKS|RMGUI_RICHTEXT_MARKDOWN_LABEL_STYLES|RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS|RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT,3};
    const rmgui_richtext_markdown_options_t strict={RMGUI_RICHTEXT_MARKDOWN_STRICT_LINKS,0};
    const rmgui_richtext_markdown_options_t labels={RMGUI_RICHTEXT_MARKDOWN_STRICT_LINKS|RMGUI_RICHTEXT_MARKDOWN_LABEL_STYLES,0};
    const char fixture[]="# **\xc3\x89** *\xc3\xa9* `\xf0\x9f\x98\x80` [**Go**](https://invalid/a(b))\n## second\n### third\n- item\n* next";
    const char *target=NULL;size_t length=0,at;unsigned flags=0;

    CHECK(!mdx(fixture,&all));map_invariants(fixture);
    CHECK(!strcmp(xt,"\xc3\x89 \xc3\xa9 \xf0\x9f\x98\x80 Go\nsecond\nthird\n\xe2\x80\xa2 item\n\xe2\x80\xa2 next"));
    CHECK(xm.document.paragraph_count==5&&xs[0].font_px==28);
    for(size_t i=0;i<5;i++)CHECK(!xp[i].bullet);
    CHECK(links_of(&target,&length,&flags)==1&&length==20&&!memcmp(target,"https://invalid/a(b)",20));
    CHECK(flags==(RMGUI_RICHTEXT_BOLD|RMGUI_RICHTEXT_UNDERLINE));
    at=(size_t)(strstr(fixture,"- item")-fixture)+2;
    CHECK(project(at)!=SIZE_MAX&&!strncmp(xt+project(at),"item",4)&&project(at)==(size_t)(strstr(xt,"item")-xt));
    at=(size_t)(strstr(fixture,"* next")-fixture)+2;
    CHECK(project(at)==(size_t)(strstr(xt,"next")-xt));
    at=(size_t)(strstr(fixture,"invalid")-fixture);
    CHECK(project(at)==SIZE_MAX);

    CHECK(!mdx("[x](a b)",&strict)&&!strcmp(xt,"[x](a b)")&&!links_of(&target,&length,&flags));
    CHECK(!mdx("[x](a b)",NULL)&&!strcmp(xt,"x")&&links_of(&target,&length,&flags)==1&&length==3);
    CHECK(!mdx("[x](a(b))",&strict)&&!strcmp(xt,"x")&&links_of(&target,&length,&flags)==1&&length==4&&!memcmp(target,"a(b)",4));
    CHECK(!mdx("[x](a(b))",NULL)&&!strcmp(xt,"x)")&&links_of(&target,&length,&flags)==1&&length==3);
    CHECK(!mdx("[x](a\\)b)",&strict)&&!strcmp(xt,"x")&&links_of(&target,&length,&flags)==1&&length==4&&!memcmp(target,"a\\)b",4));
    CHECK(!mdx("[x](a(b)",&strict)&&!strcmp(xt,"[x](a(b)")&&!links_of(&target,&length,&flags));
    CHECK(!mdx("[x]()",&strict)&&!strcmp(xt,"[x]()")&&!links_of(&target,&length,&flags));
    CHECK(!mdx("[](x)",&strict)&&!strcmp(xt,"[](x)")&&!links_of(&target,&length,&flags));
    CHECK(!mdx("[x](a\\ b)",&strict)&&!strcmp(xt,"[x](a b)")&&!links_of(&target,&length,&flags));
    CHECK(!mdx("[x](a\tb)",&strict)&&!strcmp(xt,"[x](a\tb)")&&!links_of(&target,&length,&flags));
    CHECK(!mdx("[x](a\rb)",&strict)&&!strcmp(xt,"[x](a\rb)")&&!links_of(&target,&length,&flags));
    CHECK(!mdx("[x](a)[y](b)",&strict)&&!strcmp(xt,"xy")&&links_of(&target,&length,&flags)==2);
    {
        const rmgui_richtext_markdown_options_t marker={RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT|RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS|RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT,0};
        const rmgui_richtext_markdown_options_t marker_only={RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT,0};
        /* A marker needs one byte after its space that is not CR or LF. */
        CHECK(!mdx("- \n* \r\n-  x\n- y\n# \n#\r\n# \rz",&marker)&&
              !strcmp(xt,"- \n* \r\n\xe2\x80\xa2  x\n\xe2\x80\xa2 y\n# \n#\r\n# \rz"));
        CHECK(!mdx("-  ",&marker)&&!strcmp(xt,"\xe2\x80\xa2  "));
        CHECK(!mdx("- ",&marker_only)&&!strcmp(xt,"- ")&&!xp[0].bullet);
        CHECK(!mdx("- x",&marker_only)&&!strcmp(xt,"x")&&xp[0].bullet);
        CHECK(!mdx("# \rz",&marker_only)&&!strcmp(xt,"# \rz"));
        CHECK(!mdx("# z",&marker_only)&&!strcmp(xt,"z"));
        CHECK(!mdx("- ",NULL)&&!xm.document.length&&xp[0].bullet);
    }

    CHECK(!mdx("\xc3\xa9 [**@mE#1**](@Me#1)",&strict)&&!strcmp(xt,"\xc3\xa9 **@mE#1**"));
    CHECK(project(6)==5);map_invariants("\xc3\xa9 [**@mE#1**](@Me#1)");
    CHECK(!mdx("\xc3\xa9 [**@mE#1**](@Me#1)",&labels)&&!strcmp(xt,"\xc3\xa9 @mE#1"));
    CHECK(project(6)==3&&project(10)==7&&project(11)==SIZE_MAX);map_invariants("\xc3\xa9 [**@mE#1**](@Me#1)");
    CHECK(links_of(&target,&length,&flags)==1&&length==5&&!memcmp(target,"@Me#1",5)&&flags==(RMGUI_RICHTEXT_BOLD|RMGUI_RICHTEXT_UNDERLINE));
    CHECK(!mdx("[a *b* \\[c](u)[[d](v)",&labels)&&!strcmp(xt,"a b [c[d"));
    {size_t n=0;for(size_t i=0;i<xm.document.span_count;i++)if(xs[i].link_id)n++;CHECK(n>=2);}
    CHECK(!mdx("[**x](y)",&labels)&&!strcmp(xt,"**x")&&links_of(&target,&length,&flags)==1&&flags==RMGUI_RICHTEXT_UNDERLINE);

    CHECK(!mdx("#### x",&all)&&!strcmp(xt,"#### x")&&xs[0].font_px==16);
    CHECK(!mdx("### x",&all)&&!strcmp(xt,"x")&&xs[0].font_px==24);
    CHECK(!mdx("#### x",NULL)&&!strcmp(xt,"x")&&xs[0].font_px==22);
    CHECK(!mdx("# ",&all)&&!strcmp(xt,"# "));
    CHECK(!mdx("# ",NULL)&&!xm.document.length);
    CHECK(!mdx("#x",&all)&&!strcmp(xt,"#x"));

    CHECK(!mdx("- a\n* b\n-c\n- ",&(rmgui_richtext_markdown_options_t){RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS,0}));
    CHECK(!strcmp(xt,"\xe2\x80\xa2 a\n\xe2\x80\xa2 b\n-c\n\xe2\x80\xa2 "));
    CHECK(project(2)==4&&project(6)==(size_t)(strstr(xt,"b")-xt)&&project(12)==SIZE_MAX);
    map_invariants("- a\n* b\n-c\n- ");
    for(size_t i=0;i<xm.document.paragraph_count;i++)CHECK(!xp[i].bullet);
    CHECK(!mdx("- a",NULL)&&!strcmp(xt,"a")&&xp[0].bullet);

    {
        const char sample[]="# **h** *i* `m` [a](b c)\n- x\n[d](e(f))";
        char text[256],base_text[256];rmgui_richtext_span_t s[32],base_spans[32];rmgui_richtext_paragraph_t p[8],base_paras[8];
        rmgui_richtext_markdown_run_t runs[64],base_runs[64];
        rmgui_richtext_markdown_t m={.text=text,.text_capacity=sizeof text,.spans=s,.span_capacity=32,.paragraphs=p,.paragraph_capacity=8};
        rmgui_richtext_markdown_t bm={.text=base_text,.text_capacity=sizeof base_text,.spans=base_spans,.span_capacity=32,.paragraphs=base_paras,.paragraph_capacity=8};
        rmgui_richtext_markdown_map_t map={runs,64,0},bmap={base_runs,64,0};
        const rmgui_richtext_markdown_options_t zero={0,0};
        CHECK(!rmgui_richtext_markdown_mapped(sample,strlen(sample),16,&bm,&bmap));
        CHECK(!rmgui_richtext_markdown_mapped_ex(sample,strlen(sample),16,&zero,&m,&map));
        CHECK(m.document.length==bm.document.length&&!strcmp(text,base_text));
        CHECK(m.document.span_count==bm.document.span_count&&!memcmp(s,base_spans,m.document.span_count*sizeof *s));
        CHECK(m.document.paragraph_count==bm.document.paragraph_count&&!memcmp(p,base_paras,m.document.paragraph_count*sizeof *p));
        CHECK(map.count==bmap.count&&!memcmp(runs,base_runs,map.count*sizeof *runs));
    }

    {
        rmgui_richtext_markdown_options_t bad[3]={{64u,0},{0,7},{0,-1}};
        for(size_t i=0;i<3;i++){CHECK(mdx("# a",&bad[i])==-1);}
        CHECK(mdx("# a",&(rmgui_richtext_markdown_options_t){0,1})==0);
        xm.text_capacity=3;xmap.capacity=256;
        CHECK(rmgui_richtext_markdown_mapped_ex("- ab",4,16,&(rmgui_richtext_markdown_options_t){RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS,0},&xm,&xmap)==-1);
    }
}
int main(int argc,char **argv)
{
    int only=argc>1&&!strcmp(argv[1],"--digest");const char *path=argc>1+only?argv[1+only]:"assets/fonts/NotoSans-Regular.ttf";
    load(&regular,path,0);load(&bold,"assets/fonts/NotoSans-Bold.ttf",1);load(&italic,"assets/fonts/NotoSans-Italic.ttf",2);load(&mono,"assets/fonts/NotoSansMono-Regular.ttf",3);
    parser();parser_map();parser_options();chat_differential();chat_differences();styling();layout_input();hit_testing();painting();
    if(!strcmp(path,"assets/fonts/NotoSans-Regular.ttf"))CHECK(digest==UINT64_C(0x07ba7244f7c0ab5e));
    rmgui_font_fini(&regular);rmgui_font_fini(&bold);rmgui_font_fini(&italic);rmgui_font_fini(&mono);for(int i=0;i<4;i++)free(font_bytes[i]);
    if(only)printf("richtext %016llx\n",(unsigned long long)digest);else puts("richtext: parser/layout/selection/input/a11y/target parity passed");return 0;
}
