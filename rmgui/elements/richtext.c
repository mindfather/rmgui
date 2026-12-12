#include "richtext.h"
#include "text_shape_internal.h"
#include "target_font.h"
#include <limits.h>
#include <string.h>

static int sat(int64_t x) { return x > INT_MAX ? INT_MAX : x < INT_MIN ? INT_MIN : (int)x; }
static size_t step(const char *s, size_t n, size_t p)
{
    unsigned char c; size_t k, i; uint32_t v;
    if (p >= n) return n;
    c = (unsigned char)s[p];
    if (c < 128) return p + 1;
    k = c >= 0xc2 && c <= 0xdf ? 2 : c >= 0xe0 && c <= 0xef ? 3 : c >= 0xf0 && c <= 0xf4 ? 4 : 0;
    if (!k || k > n-p) return p;
    v = c & (k == 2 ? 31u : k == 3 ? 15u : 7u);
    for (i=1;i<k;i++) { c=(unsigned char)s[p+i]; if ((c&192)!=128) return p; v=(v<<6)|(c&63); }
    if ((k==3 && v<2048) || (k==4 && v<65536) || v>0x10ffff || (v>=0xd800 && v<=0xdfff)) return p;
    return p+k;
}
static int utf8(const char *s,size_t n)
{
    size_t p=0,q; if (!s && n) return 0;
    while (p<n) { if (!s[p]) return 0; q=step(s,n,p); if(q==p)return 0; p=q; } return 1;
}
static int boundary(const rmgui_richtext_document_t *d,size_t p)
{ return p<=d->length && (p==d->length || ((unsigned char)d->text[p]&192)!=128); }
static size_t span_at(const rmgui_richtext_document_t *d,size_t p)
{
    size_t lo=0,hi=d->span_count;
    while(lo<hi){size_t m=lo+(hi-lo)/2; if(d->spans[m].start+d->spans[m].length<=p)lo=m+1;else hi=m;}
    return lo;
}
static rmgui_font_t *font_for(const rmgui_richtext_fonts_t *f,unsigned flags)
{
    rmgui_font_t *r=flags&RMGUI_RICHTEXT_MONO?f->mono:
        (flags&3)==3?f->bold_italic:flags&1?f->bold:flags&2?f->italic:f->regular;
    return r?r:f->regular;
}
static int px_for(const rmgui_richtext_span_t *s,const rmgui_richtext_style_t *st)
{ return s->font_px?s->font_px:st->font_px; }
static int inline_span(const rmgui_richtext_span_t *s) { return s->inline_width>0; }
static int valid(const rmgui_richtext_document_t *d)
{
    size_t i,p=0;
    if(!d || !utf8(d->text,d->length) || (d->span_count&&!d->spans) || (d->paragraph_count&&!d->paragraphs))return 0;
    for(i=0;i<d->span_count;i++){
        const rmgui_richtext_span_t *s=d->spans+i;
        if(s->start!=p || !s->length || s->length>d->length-p || s->font_px<0 || s->link_id<0 ||
           s->inline_width<0 || s->inline_height<0 || (!!s->inline_width != !!s->inline_height) ||
           (s->link_length&&!s->link_target) || (s->flags&~127u))return 0;
        p+=s->length;
        if(!boundary(d,p) || (inline_span(s)&&step(d->text,d->length,s->start)!=p))return 0;
    }
    if(p!=d->length)return 0;
    p=0;
    for(i=0;i<d->paragraph_count;i++){
        const rmgui_richtext_paragraph_t *q=d->paragraphs+i;
        if(q->start!=p || q->end<p || q->end>d->length || q->indent<0 || q->align>RMGUI_RICHTEXT_RIGHT ||
           !boundary(d,q->end) || (q->end<d->length && (!q->end || d->text[q->end-1]!='\n')) ||
           (q->end==p && (i+1!=d->paragraph_count || p!=d->length)))return 0;
        p=q->end;
    }
    return p==d->length && (!d->length || d->paragraph_count);
}
int rmgui_richtext_style(const rmgui_style_ext_resolved_t *r,const rmgui_richtext_style_t *d,rmgui_richtext_style_t *out)
{
    static const char *const names[]={"font-size","line-gap","text","background","selection","link"};
    rmgui_richtext_style_t v; size_t i;
    if(!r||!d||!out)return -1;
    v=*d;
    for(i=0;i<6;i++){
        const rmgui_style_ext_resolved_property_t *p=rmgui_style_ext_get_name(r,names[i]);
        if(!p)continue;
        if(i<2){if(p->kind!=RMGUI_STYLE_EXT_LENGTH || p->integer<(i?0:1))return -1; if(i)v.line_gap=p->integer;else v.font_px=p->integer;}
        else {if(p->kind!=RMGUI_STYLE_EXT_COLOR)return -1; if(i==2)v.text=p->color;else if(i==3)v.background=p->color;else if(i==4)v.selection=p->color;else v.link=p->color;}
    }
    if(v.font_px<1||v.line_gap<0)return -1;
    *out=v;return 0;
}
typedef struct {
    const rmgui_richtext_document_t *d;
    const rmgui_richtext_fonts_t *f;
    const rmgui_richtext_style_t *st;
    rmgui_text_prefix_cursor_t font_cursor;
    void *cursor_key;
} measure_t;
typedef struct { size_t span, start; int width, height; unsigned initialized; } styled_cursor_t;
_Static_assert(sizeof(styled_cursor_t)<=RMGUI_TEXT_PREFIX_CURSOR_BYTES,"styled prefix cursor");
/* A styled span is a kerning boundary. Keep the current span's uncommitted
 * suffix in the font cursor and add completed spans only once. */
static int measure_to(measure_t *m,styled_cursor_t *scan,size_t end,int *w,int *h)
{
    int64_t width=scan->width;
    int height=scan->height;
    while(scan->start<end&&scan->span<m->d->span_count){
        const rmgui_richtext_span_t *s=m->d->spans+scan->span;
        size_t limit=s->start+s->length,e=limit<end?limit:end;
        int chunk=0,hh;
        if(inline_span(s)){chunk=s->inline_width;hh=s->inline_height;}
        else if(rmgui_font_measure_prefix(font_for(m->f,s->flags),m->d->text,m->d->length,
            scan->start,e,px_for(s,m->st),m->font_cursor.bytes,&chunk,&hh))return -1;
        if(hh>height)height=hh;
        width=(int64_t)scan->width+chunk;if(width>INT_MAX)return -1;
        if(e<limit)break;
        scan->width=(int)width;scan->height=height;scan->start=e;scan->span++;
        memset(&m->font_cursor,0,sizeof m->font_cursor);
    }
    *w=(int)width;*h=height;return 0;
}
static int prefix(const void *ud,const char *text,size_t n,size_t start,size_t end,int px,void *cursor,int *w,int *h)
{
    measure_t *m=(measure_t *)ud;styled_cursor_t scan={0};
    (void)text;(void)n;(void)px;
    if(cursor)memcpy(&scan,cursor,sizeof scan);
    if(!scan.initialized){
        scan=(styled_cursor_t){span_at(m->d,start),start,0,rmgui_font_line_height(m->st->font_px),1};
        memset(&m->font_cursor,0,sizeof m->font_cursor);m->cursor_key=cursor;
    }else if(m->cursor_key!=cursor){
        memset(&m->font_cursor,0,sizeof m->font_cursor);m->cursor_key=cursor;
    }
    if(measure_to(m,&scan,end,w,h))return -1;
    if(cursor)memcpy(cursor,&scan,sizeof scan);
    return 0;
}
static int flow(const measure_t *m,int width,rmgui_richtext_line_t *lines,size_t *count,int *height)
{
    size_t pi,k=0;int64_t y=0;
    for(pi=0;pi<m->d->paragraph_count;pi++){
        const rmgui_richtext_paragraph_t *p=m->d->paragraphs+pi;size_t off=p->start;int64_t indent=(int64_t)p->indent+(p->bullet?m->st->font_px:0);
        int avail=width>indent?width-(int)indent:1;
        do{
            rmgui_text_line_t l; rmgui_richtext_line_t row;int extra;
            if(rmgui_text_flow_line_prefix(m->d->text?m->d->text:"",p->end,off,m->st->font_px,avail,NULL,prefix,m,NULL,0,&l))return -1;
            if(l.next<=off && off<p->end)return -1;
            extra=p->align==RMGUI_RICHTEXT_CENTER?(avail-l.width)/2:p->align==RMGUI_RICHTEXT_RIGHT?avail-l.width:0;
            row=(rmgui_richtext_line_t){off,l.end,l.next,span_at(m->d,off),pi,sat(indent+extra),(int)y,l.width,l.height};
            if(lines)lines[k]=row;
            if(k==SIZE_MAX)return -1;
            k++; y+=(int64_t)l.height+m->st->line_gap;if(y>INT_MAX)return -1;
            off=l.next;
        }while(off<p->end);
    }
    *count=k;*height=(int)y;return 0;
}
typedef struct {
    const rmgui_richtext_layout_t *layout;
    size_t start;
} shape_style_t;

static rmgui__text_run_style_t shape_style_at(const void *user,size_t offset)
{
    const shape_style_t *style=user;
    const rmgui_richtext_layout_t *l=style->layout;
    const rmgui_richtext_span_t *span=l->document->spans+span_at(l->document,style->start+offset);
    return (rmgui__text_run_style_t){font_for(&l->fonts,span->flags),
        span->start+span->length-style->start,px_for(span,&l->style),span->inline_width};
}

static int shaped_height(const rmgui_richtext_layout_t *l,size_t start,size_t end)
{
    int height=rmgui_font_line_height(l->style.font_px);
    for(size_t i=span_at(l->document,start);start<end;i++){
        const rmgui_richtext_span_t *s=l->document->spans+i;
        int h=inline_span(s)?s->inline_height:rmgui_font_line_height(px_for(s,&l->style));
        if(h>height)height=h;
        start=s->start+s->length;
    }
    return height;
}

static int64_t paragraph_indent(const rmgui_richtext_layout_t *l,const rmgui_richtext_paragraph_t *p)
{return (int64_t)p->indent+(p->bullet?l->style.font_px:0);}

static int paragraph_width(const rmgui_richtext_layout_t *l,int64_t indent)
{return l->width>indent?l->width-(int)indent:1;}

static const char bullet_text[]="\xe2\x80\xa2";

static int shape_bullet(rmgui_richtext_layout_t *l)
{
    rmgui_shaper_run_t run={.text=bullet_text,.length=sizeof bullet_text-1,
        .font=l->fonts.regular,.font_px=l->style.font_px,.direction=RMGUI_SHAPER_LTR};
    size_t count;
    return rmgui_shaper_simple(NULL,&run,&l->shaped_bullet,1,&count)||count!=1?-1:0;
}

static int shape_document(rmgui_richtext_layout_t *l)
{
    rmgui_text_shape_storage_t *work=l->shape_workspace;
    rmgui_text_options_t options=*l->text_options;
    const rmgui_richtext_document_t *d=l->document;
    const char *text=d->text?d->text:"";
    size_t lines=0,glyphs=0;
    int y=0,widest=0;
    if(!work||!work->glyphs||!work->lines||options.paragraph<RMGUI_BIDI_AUTO||
        options.paragraph>RMGUI_BIDI_RTL||options.caret_policy<RMGUI_TEXT_CARET_AUTO||
        options.caret_policy>RMGUI_TEXT_CARET_VISUAL||l->style.font_px>INT_MAX-2||
        work->glyph_capacity>SIZE_MAX/sizeof *work->glyphs||
        work->line_capacity>SIZE_MAX/sizeof *work->lines)return -1;
    for(size_t pi=0;pi<d->paragraph_count;pi++){
        const rmgui_richtext_paragraph_t *p=d->paragraphs+pi;
        if(p->bullet&&!l->shaped_bullet.end&&shape_bullet(l))return -1;
        rmgui_text_shape_storage_t chunk=*work;
        rmgui_text_shaped_t shaped;
        shape_style_t style={l,p->start};
        chunk.glyphs+=glyphs;chunk.glyph_capacity-=glyphs;
        chunk.lines+=lines;chunk.line_capacity-=lines;
        options.storage=&chunk;
        if(rmgui__text_shape_styled(l->fonts.regular,text+p->start,p->end-p->start,
            l->style.font_px,paragraph_width(l,paragraph_indent(l,p)),&options,
            shape_style_at,&style,&shaped))return -1;
        for(size_t i=0;i<shaped.line_count;i++){
            rmgui_text_shaped_line_t *line=chunk.lines+i;
            line->start+=p->start;line->end+=p->start;line->next+=p->start;
            int64_t next=(int64_t)y+shaped_height(l,line->start,line->end)+l->style.line_gap;
            if(next>INT_MAX)return -1;
            for(size_t j=line->first;j<line->first+line->count;j++){
                rmgui_text_glyph_t *g=chunk.glyphs+j;
                g->line+=lines;g->y=y;g->glyph.cluster+=p->start;g->glyph.end+=p->start;
            }
            line->first+=glyphs;line->y=y;y=(int)next;
        }
        lines+=shaped.line_count;glyphs+=shaped.glyph_count;
        if(shaped.width>widest)widest=shaped.width;
    }
    if(lines>l->capacity||(lines&&!l->lines))return -1;
    l->shaped=(rmgui_text_shaped_t){text,d->length,work->glyphs,glyphs,work->lines,lines,
        widest,y,l->style.font_px};
    l->count=lines;l->height=y;
    for(size_t i=0,pi=0;i<lines;i++){
        const rmgui_text_shaped_line_t *line=work->lines+i;
        while(pi+1<d->paragraph_count&&line->start>=d->paragraphs[pi].end)pi++;
        const rmgui_richtext_paragraph_t *p=d->paragraphs+pi;
        int64_t indent=paragraph_indent(l,p);
        int extra=paragraph_width(l,indent)-line->width;
        if(p->align==RMGUI_RICHTEXT_CENTER)extra/=2;
        else if(p->align==RMGUI_RICHTEXT_LEFT)extra=0;
        int next=i+1<lines?work->lines[i+1].y:y;
        l->lines[i]=(rmgui_richtext_line_t){line->start,line->end,line->next,
            span_at(d,line->start),pi,sat(indent+extra),line->y,line->width,next-line->y-l->style.line_gap};
    }
    return 0;
}

int rmgui_richtext_layout(const rmgui_richtext_t *s,const rmgui_richtext_document_t *d,
    const rmgui_richtext_fonts_t *f,const rmgui_richtext_style_t *st,int width,rmgui_richtext_layout_t *out)
{
    if(!out||!f||!f->regular||!st||st->font_px<1||st->line_gap<0||width<1||!valid(d))return -1;
    rmgui_richtext_layout_t v={.lines=out->lines,.capacity=out->capacity,
        .width=width,.document=d,.fonts=*f,.style=*st};
    if(s&&s->text_options){
        v.text_options=s->text_options;
        v.shape_workspace=s->shape_workspace?s->shape_workspace:s->text_options->storage;
        if(shape_document(&v))return -1;
    }else{
        measure_t m={.d=d,.f=f,.st=st};
        if(flow(&m,width,NULL,&v.count,&v.height)||v.count>v.capacity||(v.count&&!v.lines))return -1;
        if(flow(&m,width,v.lines,&v.count,&v.height))return -1;
    }
    *out=v;return 0;
}
int rmgui_richtext_init(rmgui_richtext_t *s,const rmgui_richtext_layout_t *l)
{
    if(!s||!l||!l->document||(l->count&&!l->lines))return -1;
    *s=(rmgui_richtext_t){.layout=l,.hover_span=SIZE_MAX,.pressed_span=SIZE_MAX,
        .text_options=l->text_options,.shape_workspace=l->shape_workspace};return 0;
}
static size_t line_y(const rmgui_richtext_layout_t *l,int y)
{
    size_t lo=0,hi=l->count;
    while(lo<hi){size_t m=lo+(hi-lo)/2;if((int64_t)l->lines[m].y+l->lines[m].height<=y)lo=m+1;else hi=m;}return lo;
}
static int range_width(const rmgui_richtext_layout_t *l,size_t a,size_t b)
{measure_t m={.d=l->document,.f=&l->fonts,.st=&l->style};int w=0,h;prefix(&m,NULL,0,a,b,0,NULL,&w,&h);return w;}

static rmgui_text_shaped_t shaped_row(const rmgui_richtext_layout_t *l,size_t i,
    rmgui_text_shaped_line_t *line)
{
    *line=l->shaped.lines[i];
    const rmgui_text_glyph_t *glyphs=l->shaped.glyphs+line->first;
    line->first=0;
    return (rmgui_text_shaped_t){.text=l->shaped.text,.length=l->shaped.length,
        .glyphs=glyphs,.glyph_count=line->count,.lines=line,.line_count=1,.font_px=l->shaped.font_px};
}

static int shaped_hit(const rmgui_richtext_layout_t *l,size_t i,int x,int y,rmgui_richtext_hit_t *out)
{
    rmgui_text_shaped_line_t line;
    rmgui_text_shaped_t shaped=shaped_row(l,i,&line);
    const rmgui_richtext_line_t *r=l->lines+i;
    int local=sat((int64_t)x-r->x);
    rmgui_richtext_hit_t hit={.line=i};
    if(rmgui_text_hit(&shaped,local,y,&hit.offset,&hit.affinity))return -1;
    size_t at=hit.offset-(hit.offset&&hit.affinity==RMGUI_TEXT_AFFINITY_BEFORE);
    if(local>=0&&local<r->width&&y>=r->y&&(int64_t)y<(int64_t)r->y+r->height){
        size_t lo=0,hi=shaped.glyph_count;
        while(lo<hi){
            size_t m=lo+(hi-lo)/2;
            const rmgui_text_glyph_t *g=shaped.glyphs+m;
            if(g->x+g->glyph.advance_x<=local)lo=m+1;
            else hi=m;
        }
        if(lo<shaped.glyph_count)at=shaped.glyphs[lo].glyph.cluster;
        hit.span=span_at(l->document,at);
        if(hit.span<l->document->span_count)hit.link_id=l->document->spans[hit.span].link_id;
    }else hit.span=span_at(l->document,at);
    *out=hit;return 0;
}
int rmgui_richtext_hit(const rmgui_richtext_layout_t *l,int x,int y,rmgui_richtext_hit_t *out)
{
    size_t i,p,q,sp;int last=0;const rmgui_richtext_line_t *r;rmgui_richtext_hit_t v;
    if(!l||!l->document||!out)return -1;
    if(!l->count){*out=(rmgui_richtext_hit_t){.span=SIZE_MAX};return 0;}
    i=line_y(l,y);if(i==l->count)i--;
    if(l->text_options)return shaped_hit(l,i,x,y,out);
    r=l->lines+i;p=r->start;sp=r->span;
    const int64_t local=(int64_t)x-r->x;
    measure_t m={.d=l->document,.f=&l->fonts,.st=&l->style};
    styled_cursor_t scan={.span=sp,.start=p,.height=rmgui_font_line_height(l->style.font_px)};
    while(p<r->end){
        int w,h;
        q=step(l->document->text,l->document->length,p);
        /* The hit belongs to this scalar's span even when its caret is after it. */
        sp=scan.span;
        if(measure_to(&m,&scan,q,&w,&h))w=0;
        if(local*2<(int64_t)last+w)break;
        p=q;
        if(local<w)break;
        last=w;
    }
    v=(rmgui_richtext_hit_t){.offset=p,.span=sp,.line=i};
    if(sp<l->document->span_count && local>=0 && local<r->width && y>=r->y && (int64_t)y<(int64_t)r->y+r->height)v.link_id=l->document->spans[sp].link_id;
    *out=v;return 0;
}
int rmgui_richtext_select(rmgui_richtext_t *s,size_t a,size_t c)
{
    if(!s||!s->layout||!boundary(s->layout->document,a)||!boundary(s->layout->document,c))return -1;
    s->anchor=a;s->caret=c;s->affinity=RMGUI_TEXT_AFFINITY_AFTER;return 0;
}
int rmgui_richtext_copy(const rmgui_richtext_t *s,char *dst,size_t cap,size_t *length)
{
    size_t a,b,n;if(!s||!s->layout||!dst||!length)return -1;
    a=s->anchor<s->caret?s->anchor:s->caret;b=s->anchor>s->caret?s->anchor:s->caret;n=b-a;
    if(!boundary(s->layout->document,a)||!boundary(s->layout->document,b)||n>=cap)return -1;
    if(n)memcpy(dst,s->layout->document->text+a,n);
    dst[n]=0;*length=n;return 0;
}
static int scroll_limit(const rmgui_richtext_layout_t *l,int h){return l->height>h?sat((int64_t)l->height-h):0;}
static int clamp_scroll(int64_t n,int max){return n<0?0:n>max?max:(int)n;}
static size_t caret_line(const rmgui_richtext_layout_t *l,size_t c,rmgui_text_affinity_t affinity)
{
    size_t lo=0,hi=l->count;
    while(lo<hi){size_t m=lo+(hi-lo)/2;if(l->lines[m].start<=c)lo=m+1;else hi=m;}
    size_t i=lo?lo-1:0;
    if(l->text_options&&affinity==RMGUI_TEXT_AFFINITY_BEFORE&&i&&
        l->lines[i].start==c&&l->lines[i-1].end==c)i--;
    return i;
}
static void reveal(rmgui_richtext_t *s,int h)
{
    const rmgui_richtext_layout_t *l=s->layout;const rmgui_richtext_line_t *r;if(!l->count)return;
    r=l->lines+caret_line(l,s->caret,s->affinity);
    if(r->y<s->scroll_y)s->scroll_y=r->y;
    if((int64_t)r->y+r->height>(int64_t)s->scroll_y+h)s->scroll_y=sat((int64_t)r->y+r->height-h);
    s->scroll_y=clamp_scroll(s->scroll_y,scroll_limit(l,h));
}
static int inside(rmgui_rect_t r,int x,int y){return x>=r.x&&y>=r.y&&(int64_t)x<(int64_t)r.x+r.w&&(int64_t)y<(int64_t)r.y+r.h;}
rmgui_input_result_t rmgui_richtext_input(rmgui_richtext_t *s,rmgui_rect_t rect,const rmgui_input_t *in)
{
    rmgui_input_result_t out={0};const rmgui_richtext_layout_t *l;const rmgui_richtext_document_t *d;size_t old_a,old_c,old_hover;int old_scroll;
    if(!s||!s->layout||!in)return out;
    l=s->layout;d=l->document;old_a=s->anchor;old_c=s->caret;old_hover=s->hover_span;old_scroll=s->scroll_y;
    if(in->kind==RMGUI_INPUT_KIND_FOCUS_IN){s->focused=1;out.repaint=1;}
    else if(in->kind==RMGUI_INPUT_KIND_FOCUS_OUT){s->focused=0;s->capture=0;s->pressed_span=SIZE_MAX;out.repaint=1;}
    else if(in->kind==RMGUI_INPUT_KIND_POINTER_LEAVE){s->hover_span=SIZE_MAX;s->capture=0;s->pressed_span=SIZE_MAX;out.cursor=RMGUI_CURSOR_ARROW;}
    else if(in->kind==RMGUI_INPUT_KIND_WHEEL && inside(rect,in->u.wheel.x,in->u.wheel.y) && !s->disabled){
        s->scroll_y=clamp_scroll((int64_t)s->scroll_y+(int64_t)in->u.wheel.notches_y*l->style.font_px*3,scroll_limit(l,rect.h));out.consumed=s->scroll_y!=old_scroll;
    }else if(in->kind==RMGUI_INPUT_KIND_POINTER_MOVE||in->kind==RMGUI_INPUT_KIND_POINTER_PRESS||in->kind==RMGUI_INPUT_KIND_POINTER_RELEASE){
        int hit=inside(rect,in->u.pointer.x,in->u.pointer.y);rmgui_richtext_hit_t h;
        if(rmgui_richtext_hit(l,sat((int64_t)in->u.pointer.x-rect.x),
            sat((int64_t)in->u.pointer.y-rect.y+s->scroll_y),&h)){
            out.kind=RMGUI_INPUT_RESULT_REFUSED;return out;
        }
        s->hover_span=hit?h.span:SIZE_MAX;out.cursor=hit?(h.link_id?RMGUI_CURSOR_POINTER:RMGUI_CURSOR_TEXT):RMGUI_CURSOR_ARROW;
        if(s->disabled){if(hit&&in->kind==RMGUI_INPUT_KIND_POINTER_PRESS){out.kind=RMGUI_INPUT_RESULT_REFUSED;out.consumed=1;}s->capture=0;}
        else if(hit&&in->kind==RMGUI_INPUT_KIND_POINTER_PRESS){s->capture=1;s->focused=1;s->pressed_span=h.link_id?h.span:SIZE_MAX;s->caret=h.offset;s->affinity=h.affinity;if(!(in->u.pointer.mods&RMGUI_INPUT_MOD_SHIFT))s->anchor=h.offset;out.consumed=1;out.repaint=1;}
        else if(s->capture){s->caret=h.offset;s->affinity=h.affinity;out.consumed=1;if(in->kind==RMGUI_INPUT_KIND_POINTER_RELEASE){s->capture=0;if(hit&&s->pressed_span==h.span&&h.link_id&&s->anchor==s->caret){out.kind=RMGUI_INPUT_RESULT_ACTIVATE;out.value=h.link_id;}s->pressed_span=SIZE_MAX;}reveal(s,rect.h);}
    }else if(in->kind==RMGUI_INPUT_KIND_KEY&&s->focused&&!s->disabled){
        unsigned mods=in->u.key.mods;size_t c=s->caret;int handled=1;int ctrl=!!(mods&(RMGUI_INPUT_MOD_CTRL|RMGUI_INPUT_MOD_META));
        rmgui_text_affinity_t affinity=s->affinity;
        if(ctrl&&in->u.key.key==RMGUI_INPUT_KEY_CHAR&&(in->u.key.codepoint=='c'||in->u.key.codepoint=='C')){
            size_t a=s->anchor<c?s->anchor:c,b=s->anchor>c?s->anchor:c;
            out.kind=RMGUI_INPUT_RESULT_ACTION;out.value=RMGUI_RICHTEXT_COPY;
            if(s->host&&s->host->clipboard_set&&s->host->clipboard_set(s->host->context,d->text?d->text+a:"",b-a)){
                out.kind=RMGUI_INPUT_RESULT_REFUSED;out.value=0;
            }
        }
        else if(ctrl&&in->u.key.key==RMGUI_INPUT_KEY_CHAR&&(in->u.key.codepoint=='a'||in->u.key.codepoint=='A')){s->anchor=0;c=d->length;affinity=RMGUI_TEXT_AFFINITY_BEFORE;mods|=RMGUI_INPUT_MOD_SHIFT;}
        else if(l->text_options&&l->count&&(in->u.key.key==RMGUI_INPUT_KEY_LEFT||in->u.key.key==RMGUI_INPUT_KEY_RIGHT)){
            handled=!rmgui_text_move(&l->shaped,c,affinity,in->u.key.key==RMGUI_INPUT_KEY_LEFT?-1:1,
                l->text_options->caret_policy,&c,&affinity);
        }
        else if(in->u.key.key==RMGUI_INPUT_KEY_LEFT){if(c){c--;while(c&&((unsigned char)d->text[c]&192)==128)c--;}}
        else if(in->u.key.key==RMGUI_INPUT_KEY_RIGHT){c=step(d->text,d->length,c);}
        else if(in->u.key.key==RMGUI_INPUT_KEY_HOME){c=ctrl?0:l->count?l->lines[caret_line(l,c,affinity)].start:0;affinity=RMGUI_TEXT_AFFINITY_AFTER;}
        else if(in->u.key.key==RMGUI_INPUT_KEY_END){c=ctrl?d->length:l->count?l->lines[caret_line(l,c,affinity)].end:0;affinity=RMGUI_TEXT_AFFINITY_BEFORE;}
        else if((in->u.key.key==RMGUI_INPUT_KEY_UP||in->u.key.key==RMGUI_INPUT_KEY_DOWN||in->u.key.key==RMGUI_INPUT_KEY_PAGE_UP||in->u.key.key==RMGUI_INPUT_KEY_PAGE_DOWN)&&l->count){
            size_t i=caret_line(l,c,affinity);const rmgui_richtext_line_t *r=l->lines+i;rmgui_richtext_hit_t h;
            int delta=in->u.key.key==RMGUI_INPUT_KEY_PAGE_UP?sat(-(int64_t)rect.h):rect.h;
            int y=in->u.key.key==RMGUI_INPUT_KEY_UP?(i?l->lines[i-1].y:r->y):in->u.key.key==RMGUI_INPUT_KEY_DOWN?(i+1<l->count?l->lines[i+1].y:r->y):sat((int64_t)r->y+delta);
            int x;
            if(l->text_options){
                rmgui_text_shaped_line_t line;
                rmgui_text_shaped_t shaped=shaped_row(l,i,&line);
                int caret_y;
                handled=!rmgui_text_caret(&shaped,c,affinity,&x,&caret_y);
            }else x=range_width(l,r->start,c<r->end?c:r->end);
            if(handled&&!rmgui_richtext_hit(l,sat((int64_t)r->x+x),y,&h)){c=h.offset;affinity=h.affinity;}
            else handled=0;
        }else if(in->u.key.key==RMGUI_INPUT_KEY_ENTER){size_t sp=span_at(d,c-(c&&l->text_options&&affinity==RMGUI_TEXT_AFFINITY_BEFORE));if(sp<d->span_count&&d->spans[sp].link_id){out.kind=RMGUI_INPUT_RESULT_ACTIVATE;out.value=d->spans[sp].link_id;}else handled=0;}
        else handled=0;
        if(handled){s->caret=c;if(l->text_options)s->affinity=affinity;if(!(mods&RMGUI_INPUT_MOD_SHIFT)&&out.kind==RMGUI_INPUT_RESULT_NONE)s->anchor=c;out.consumed=1;reveal(s,rect.h);}
    }
    out.captured=s->capture;
    out.repaint|=old_a!=s->anchor||old_c!=s->caret||old_hover!=s->hover_span||old_scroll!=s->scroll_y;
    if(out.kind==RMGUI_INPUT_RESULT_NONE&&(old_a!=s->anchor||old_c!=s->caret))out.kind=RMGUI_INPUT_RESULT_CHANGE;
    if(out.cursor!=RMGUI_CURSOR_NONE&&s->host&&s->host->request_cursor)
        s->host->request_cursor(s->host->context,out.cursor);
    return out;
}
static void fill(rmgui_target_t *t,rmgui_rect_t r,rmgui_rect_t clip,rmgui_color_t c)
{r=rmgui_rect_intersect(r,clip);if(r.w>0&&r.h>0&&c.a)rmgui_draw_fill_rect_to(t,r,c);}

static int glyph_right(const rmgui_text_glyph_t *g)
{return g->x+g->glyph.advance_x;}

static const rmgui_richtext_span_t *glyph_run(const rmgui_richtext_layout_t *l,
    size_t first,size_t limit,size_t *next)
{
    const rmgui_text_glyph_t *g=l->shaped.glyphs;
    const rmgui_richtext_span_t *s=l->document->spans+span_at(l->document,g[first].glyph.cluster);
    size_t end=s->start+s->length,i=first+1;
    while(i<limit&&g[i].glyph.cluster>=s->start&&g[i].glyph.cluster<end)i++;
    *next=i;return s;
}

static int prepare_glyph(rmgui_font_t *font,rmgui_target_t *t,const rmgui_shaped_glyph_t *g,
    int px,int verify)
{
    if(!g->advance_x&&!g->glyph)return 0;
    return verify?!rmgui__font_glyph_ready(font,t,g->glyph,px):
        rmgui__font_prepare_glyph(font,t,g->glyph,px);
}

static int prepare_shaped(const rmgui_richtext_layout_t *l,rmgui_target_t *t,int verify)
{
    size_t limit=l->shaped.glyph_count;
    if(l->shaped_bullet.end&&prepare_glyph(l->fonts.regular,t,&l->shaped_bullet,l->style.font_px,verify))
        return -1;
    for(size_t i=0,next;i<limit;i=next){
        const rmgui_richtext_span_t *s=glyph_run(l,i,limit,&next);
        if(inline_span(s))continue;
        int px=px_for(s,&l->style);
        for(size_t j=i;j<next;j++){
            const rmgui_text_glyph_t *g=l->shaped.glyphs+j;
            if(prepare_glyph((rmgui_font_t *)(void *)g->font,t,&g->glyph,px,verify))return -1;
        }
    }
    return 0;
}

int rmgui_richtext_prepare_to(const rmgui_richtext_t *s,rmgui_target_t *t)
{
    if(!s||!s->layout||!s->layout->text_options||!t)return -1;
    return prepare_shaped(s->layout,t,0)||(t->kind==RMGUI_TARGET_CPU&&prepare_shaped(s->layout,t,1))?-1:0;
}

static int prepare_unshaped(const rmgui_richtext_layout_t *layout, rmgui_target_t *target)
{
    const rmgui_richtext_document_t *doc = layout->document;
    int bullet_ready = 0;
    for (size_t i = 0; i < layout->count; ++i) {
        const rmgui_richtext_line_t *line = &layout->lines[i];
        const rmgui_richtext_paragraph_t *para = &doc->paragraphs[line->paragraph];
        if (!bullet_ready && para->bullet && line->start == para->start) {
            if (rmgui_font_prepare_to(layout->fonts.regular, target,
                    bullet_text, sizeof bullet_text - 1, layout->style.font_px)) return -1;
            bullet_ready = 1;
        }
        size_t start = line->start;
        for (size_t sp = line->span; start < line->end && sp < doc->span_count; ++sp) {
            const rmgui_richtext_span_t *span = &doc->spans[sp];
            size_t end = span->start + span->length;
            if (end > line->end) end = line->end;
            if (!inline_span(span) &&
                rmgui_font_prepare_to(font_for(&layout->fonts, span->flags), target,
                    doc->text + start, end - start, px_for(span, &layout->style))) return -1;
            start = end;
        }
    }
    return 0;
}

static int layout_ready(const rmgui_richtext_layout_t *layout)
{ return layout && layout->document && (!layout->count || layout->lines); }

int rmgui_richtext_prepare(const rmgui_ui_t *ui, const rmgui_richtext_view_t *view)
{
    if (!ui || !ui->target || !view || !layout_ready(view->state.layout)) return -1;
    if (ui->target->kind == RMGUI_TARGET_CPU) return 0;
    const rmgui_richtext_layout_t *layout = view->state.layout;
    if (layout->text_options) return rmgui_richtext_prepare_to(&view->state, ui->target);
    return prepare_unshaped(layout, ui->target);
}

int rmgui_richtext_draw(const rmgui_ui_t *ui, const rmgui_richtext_view_t *view, rmgui_rect_t rect)
{
    if (!ui || !ui->target || !view || !layout_ready(view->state.layout)) return -1;
    rmgui_richtext_paint_to(ui->target, &view->state, rect, ui->clip, view->inline_paint, view->inline_user);
    return 0;
}

static int intersects(const rmgui_text_glyph_t *g,size_t a,size_t b)
{return g->glyph.cluster<b&&g->glyph.end>a;}

static int selection_piece(const rmgui_text_glyph_t *g,size_t *i,size_t limit,size_t a,size_t b,
    int *left,int *width)
{
    while(*i<limit){
        while(*i<limit&&!intersects(g+*i,a,b))++*i;
        if(*i==limit)break;
        *left=g[*i].x;
        do{++*i;}while(*i<limit&&intersects(g+*i,a,b));
        *width=glyph_right(g+(*i-1))-*left;
        if(*width)return 1;
    }
    return 0;
}

static size_t selection_boxes(const rmgui_richtext_layout_t *l,size_t a,size_t b,rmgui_rect_t *rects)
{
    size_t count=0;
    if(a==b)return 0;
    for(size_t i=caret_line(l,a,RMGUI_TEXT_AFFINITY_AFTER);i<l->count&&l->lines[i].start<b;i++){
        const rmgui_richtext_line_t *r=l->lines+i;
        if(a>=r->end)continue;
        if(l->text_options){
            const rmgui_text_shaped_line_t *line=l->shaped.lines+i;
            size_t j=line->first,limit=j+line->count;
            int x,w;
            while(selection_piece(l->shaped.glyphs,&j,limit,a,b,&x,&w)){
                if(rects)rects[count]=(rmgui_rect_t){sat((int64_t)r->x+x),r->y,w,r->height};
                count++;
            }
        }else{
            int x=range_width(l,r->start,a>r->start?a:r->start);
            int w=range_width(l,r->start,b<r->end?b:r->end)-x;
            if(w<=0)continue;
            if(rects)rects[count]=(rmgui_rect_t){sat((int64_t)r->x+x),r->y,w,r->height};
            count++;
        }
    }
    return count;
}

int rmgui_a11y_richtext_selection(const rmgui_richtext_t *s,size_t start,size_t end,
    rmgui_rect_t *rects,size_t capacity,size_t *count)
{
    if(!s||!s->layout||!count||start>end||!boundary(s->layout->document,start)||
        !boundary(s->layout->document,end))return -1;
    size_t n=selection_boxes(s->layout,start,end,NULL);
    if(rects&&capacity<n)return -1;
    if(rects&&n)selection_boxes(s->layout,start,end,rects);
    *count=n;return 0;
}

static void paint_shaped_row(rmgui_target_t *t,const rmgui_richtext_layout_t *l,size_t row,
    int x,int y,int origin_y,rmgui_rect_t clip,size_t a,size_t b,rmgui_richtext_inline_fn hook,void *ud)
{
    const rmgui_richtext_line_t *r=l->lines+row;
    const rmgui_text_shaped_line_t *line=l->shaped.lines+row;
    const rmgui_text_glyph_t *g=l->shaped.glyphs;
    size_t first=line->first,limit=first+line->count;
    for(size_t i=first,next;i<limit;i=next){
        const rmgui_richtext_span_t *s=glyph_run(l,i,limit,&next);
        if(s->flags&RMGUI_RICHTEXT_BACKGROUND)
            fill(t,(rmgui_rect_t){sat((int64_t)x+g[i].x),y,glyph_right(g+next-1)-g[i].x,r->height},clip,s->background);
    }
    if(a<b&&a<r->end&&b>r->start){
        size_t i=first;
        int left,w;
        while(selection_piece(g,&i,limit,a,b,&left,&w))
            fill(t,(rmgui_rect_t){sat((int64_t)x+left),y,w,r->height},clip,l->style.selection);
    }
    for(size_t i=first,next;i<limit;i=next){
        const rmgui_richtext_span_t *s=glyph_run(l,i,limit,&next);
        int left=sat((int64_t)x+g[i].x),w=glyph_right(g+next-1)-g[i].x;
        rmgui_color_t color=s->flags&RMGUI_RICHTEXT_COLOR?s->color:s->link_id?l->style.link:l->style.text;
        if(inline_span(s)){
            if(hook)hook(ud,t,(rmgui_rect_t){left,y,s->inline_width,s->inline_height},clip,s->glyph);
        }else{
            rmgui_text_shaped_t run={.glyphs=g+i,.glyph_count=next-i,.font_px=px_for(s,&l->style)};
            rmgui_text_shape_draw_to(&run,t,clip,x,origin_y,color);
        }
        if((s->flags&RMGUI_RICHTEXT_UNDERLINE)||s->link_id)fill(t,(rmgui_rect_t){left,sat((int64_t)y+r->height-2),w,1},clip,color);
        if(s->flags&RMGUI_RICHTEXT_STRIKE)fill(t,(rmgui_rect_t){left,sat((int64_t)y+r->height/2),w,1},clip,color);
    }
}

static void paint_shaped_bullet(rmgui_target_t *t,const rmgui_richtext_layout_t *l,
    rmgui_rect_t clip,int x,int y)
{
    rmgui_text_glyph_t g={.glyph=l->shaped_bullet,.font=l->fonts.regular};
    rmgui_text_shaped_t run={.glyphs=&g,.glyph_count=1,.font_px=l->style.font_px};
    rmgui_text_shape_draw_to(&run,t,clip,x,y,l->style.text);
}

void rmgui_richtext_paint_to(rmgui_target_t *t,const rmgui_richtext_t *s,rmgui_rect_t rect,rmgui_rect_t clip,rmgui_richtext_inline_fn hook,void *ud)
{
    const rmgui_richtext_layout_t *l;const rmgui_richtext_document_t *d;size_t i,a,b;int scroll;
    if(!t||!s||!s->layout)return;
    l=s->layout;d=l->document;clip=rmgui_rect_intersect(rect,clip);if(clip.w<=0||clip.h<=0)return;
    scroll=clamp_scroll(s->scroll_y,scroll_limit(l,rect.h));fill(t,rect,clip,l->style.background);
    a=s->anchor<s->caret?s->anchor:s->caret;b=s->anchor>s->caret?s->anchor:s->caret;
    i=line_y(l,sat((int64_t)clip.y-rect.y+scroll));
    for(;i<l->count;i++){
        const rmgui_richtext_line_t *r=l->lines+i;int y=sat((int64_t)rect.y+r->y-scroll);size_t sp=r->span,p=r->start;int x=sat((int64_t)rect.x+r->x);
        const rmgui_richtext_paragraph_t *para=d->paragraphs+r->paragraph;
        if(y>=(int64_t)clip.y+clip.h)break;
        if(l->text_options){
            if(para->bullet&&r->start==para->start)
                paint_shaped_bullet(t,l,clip,sat((int64_t)rect.x+para->indent),y);
            paint_shaped_row(t,l,i,x,y,sat((int64_t)rect.y-scroll),clip,a,b,hook,ud);
            continue;
        }
        if(para->bullet&&r->start==para->start)rmgui_font_draw_to(l->fonts.regular,t,clip,sat((int64_t)rect.x+para->indent),y,bullet_text,sizeof bullet_text-1,l->style.font_px,l->style.text);
        while(p<r->end&&sp<d->span_count){
            const rmgui_richtext_span_t *v=d->spans+sp;size_t e=v->start+v->length;int w; rmgui_color_t color;
            if(e>r->end)e=r->end;
            w=range_width(l,p,e);color=v->flags&RMGUI_RICHTEXT_COLOR?v->color:v->link_id?l->style.link:l->style.text;
            if(v->flags&RMGUI_RICHTEXT_BACKGROUND)fill(t,(rmgui_rect_t){x,y,w,r->height},clip,v->background);
            if(a<e&&b>p){size_t aa=a>p?a:p,bb=b<e?b:e;int left=range_width(l,p,aa),right=range_width(l,p,bb);fill(t,(rmgui_rect_t){sat((int64_t)x+left),y,right-left,r->height},clip,l->style.selection);}
            if(inline_span(v)){if(hook)hook(ud,t,(rmgui_rect_t){x,y,v->inline_width,v->inline_height},clip,v->glyph);}
            else rmgui_font_draw_to(font_for(&l->fonts,v->flags),t,clip,x,y,d->text+p,e-p,px_for(v,&l->style),color);
            if((v->flags&RMGUI_RICHTEXT_UNDERLINE)||v->link_id)fill(t,(rmgui_rect_t){x,sat((int64_t)y+r->height-2),w,1},clip,color);
            if(v->flags&RMGUI_RICHTEXT_STRIKE)fill(t,(rmgui_rect_t){x,sat((int64_t)y+r->height/2),w,1},clip,color);
            x=sat((int64_t)x+w);p=e;sp++;
        }
    }
}
void rmgui_richtext_paint(rmgui_fb_t *fb,const rmgui_richtext_t *s,rmgui_rect_t r,rmgui_rect_t c,rmgui_richtext_inline_fn h,void *u)
{rmgui_target_t t;if(!fb)return;t=rmgui_target_cpu(fb);rmgui_richtext_paint_to(&t,s,r,c,h,u);}
int rmgui_a11y_from_richtext(const rmgui_richtext_t *s,size_t span,const char *name,rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t r={0};if(!s||!s->layout||!out)return -1;
    if(span!=SIZE_MAX&&(span>=s->layout->document->span_count||!s->layout->document->spans[span].link_id))return -1;
    r.role=span==SIZE_MAX?RMGUI_A11Y_ROLE_TEXT:RMGUI_A11Y_ROLE_LINK;r.name=name;
    r.states=RMGUI_A11Y_STATE_READONLY|RMGUI_A11Y_STATE_FOCUSABLE;
    if(span==SIZE_MAX)r.states|=RMGUI_A11Y_STATE_MULTILINE;
    if(s->focused)r.states|=RMGUI_A11Y_STATE_FOCUSED;
    if(s->disabled)r.states|=RMGUI_A11Y_STATE_DISABLED;
    if(s->anchor!=s->caret)r.states|=RMGUI_A11Y_STATE_SELECTED;
    *out=r;return 0;
}
int rmgui_richtext_a11y_action(rmgui_richtext_t *s,size_t span,rmgui_input_result_t *out)
{
    rmgui_input_result_t r={0};if(!s||!s->layout||!out||span>=s->layout->document->span_count||!s->layout->document->spans[span].link_id)return -1;
    r.kind=s->disabled?RMGUI_INPUT_RESULT_REFUSED:RMGUI_INPUT_RESULT_ACTIVATE;r.value=s->disabled?0:s->layout->document->spans[span].link_id;r.consumed=1;*out=r;return 0;
}

typedef struct {
    rmgui_richtext_markdown_t *out;
    size_t bytes, spans, paragraphs;
    rmgui_richtext_span_t last;
    const rmgui_richtext_markdown_map_t *map;
    size_t runs, source_end;
    int write;
    unsigned flags;
    int max_heading;
} md_sink_t;

static void md_map_visible(md_sink_t *s,size_t end)
{
    size_t n=end-s->source_end;
    if(!n)return;
    if(s->write)s->map->runs[s->runs]=(rmgui_richtext_markdown_run_t){
        s->source_end,n,s->bytes-n,n};
    s->runs++;
}

/* Between skipped ranges, every emitted byte is copied verbatim. */
static void md_map_skip(md_sink_t *s,size_t start,size_t n)
{
    if(!s->map)return;
    if(start==s->source_end&&s->runs){
        if(s->write)s->map->runs[s->runs-1].source_length+=n;
    }else{
        md_map_visible(s,start);
        if(s->write)s->map->runs[s->runs]=(rmgui_richtext_markdown_run_t){
            start,n,s->bytes,0};
        s->runs++;
    }
    s->source_end=start+n;
}
static int md_emit(md_sink_t *s,const char *text,size_t n,unsigned flags,int px,int link,const char *target,size_t target_n)
{
    int same;
    if(!n)return 0;
    if(n>SIZE_MAX-s->bytes)return -1;
    same=s->spans&&s->last.flags==flags&&s->last.font_px==px&&s->last.link_id==link&&s->last.link_target==target;
    if(!same){
        if(s->spans==SIZE_MAX)return -1;
        s->last=(rmgui_richtext_span_t){.start=s->bytes,.flags=flags,.font_px=px,.link_id=link,.link_target=target,.link_length=target_n};
        s->spans++;
    }
    s->last.length+=n;
    if(s->write){memcpy(s->out->text+s->bytes,text,n);s->out->spans[s->spans-1]=s->last;}
    s->bytes+=n;return 0;
}
static size_t md_find(const char *s,size_t a,size_t end,const char *mark,size_t n)
{
    size_t i;
    for(i=a;i<end;i++){
        if(s[i]=='\\'&&i+1<end){i++;continue;}
        if(n<=end-i&&!memcmp(s+i,mark,n))return i;
    }
    return end;
}
typedef struct {int id;const char *target;size_t target_n;} md_link_t;
static int md_put(md_sink_t *s,const md_link_t *lk,const char *text,size_t n,unsigned flags,int px)
{
    if(!lk)return md_emit(s,text,n,flags,px,0,NULL,0);
    return md_emit(s,text,n,flags|RMGUI_RICHTEXT_UNDERLINE,px,lk->id,lk->target,lk->target_n);
}
/* Strict destination: ends at the first unescaped ')' that balances the opening
 * one. A byte of ASCII 32 or below, escaped or not, rejects it; `end` means none. */
static size_t md_dest(const char *s,size_t a,size_t end)
{
    size_t i;int depth=1;
    for(i=a;i<end;i++){
        unsigned char c=(unsigned char)s[i];
        if(c=='\\'&&i+1<end){c=(unsigned char)s[++i];if(c<=32)return end;continue;}
        if(c<=32)return end;
        if(c=='(')depth++;
        else if(c==')'&&!--depth)return i;
    }
    return end;
}

/* CHAT_INLINE grammar. A scan never crosses a carriage return or the end of the
 * segment (the line, or a link label), and a carriage return drops every open
 * emphasis frame. Emphasis is a stack of at most two frames (bold = bit 1,
 * italic = bit 2) whose bits never overlap, with a floor that a '[' without a
 * closing ']' raises so later runs cannot close frames beneath it; `outer`
 * carries the open bits of the text around a link label. A frame that nothing
 * closes is literal, found by replaying the same decisions forward. */
typedef struct {unsigned bits;int id,resolved;} chat_frame_t;
typedef struct {chat_frame_t f[2];int depth,floor,pending,next_id;unsigned outer;} chat_stack_t;
typedef struct {unsigned closed,opened,literal;int id,popped[2],npopped;} chat_step_t;
enum {CHAT_TEXT,CHAT_ESC,CHAT_CODE,CHAT_STARS,CHAT_LINK,CHAT_VERB,CHAT_OPEN};
/* TEXT/ESC/STARS/VERB/OPEN: len bytes. CODE: content [a,b). LINK: label [a,b), target [c,d). */
typedef struct {int kind;size_t len,a,b,c,d;} chat_tok_t;

static int chat_escapable(char c)
{
    return c=='*'||c=='`'||c=='['||c==']'||c=='\\'||c=='#'||c=='-'||c=='('||c==')';
}
static size_t chat_run(const char *s,size_t p,size_t end,char c)
{
    size_t n=0;
    while(p+n<end&&s[p+n]==c)n++;
    return n;
}
static size_t chat_lim(const char *s,size_t p,size_t end)
{
    while(p<end&&s[p]!='\r')p++;
    return p;
}
/* The closing single backtick for the single backtick at p, or SIZE_MAX. */
static size_t chat_code_close(const char *s,size_t p,size_t lim)
{
    size_t i=p+1;
    while(i<lim){
        if(s[i]=='`'){size_t n=chat_run(s,i,lim,'`');if(n==1)return i;i+=n;}
        else i++;
    }
    return SIZE_MAX;
}
/* The first unescaped ']' after the '[' at p that is not inside a code fence. */
static size_t chat_label_end(const char *s,size_t p,size_t lim)
{
    size_t i=p+1;
    while(i<lim){
        if(s[i]=='\\'&&i+1<lim&&chat_escapable(s[i+1])){i+=2;continue;}
        if(s[i]=='`'){
            size_t n=chat_run(s,i,lim,'`'),close;
            if(n==1){
                close=chat_code_close(s,i,lim);
                if(close==SIZE_MAX)return SIZE_MAX;
                i=close+1;
            }else i+=n;
            continue;
        }
        if(s[i]==']')return i;
        i++;
    }
    return SIZE_MAX;
}
/* Scans a destination from a: parentheses balance, only the escapable bytes can
 * be escaped, and a byte of ASCII 32 or below makes it invalid but the scan goes
 * on. `stop` is just past the closing ')' or at lim. Returns the end of the
 * target, or SIZE_MAX when it is empty, invalid or unclosed. */
static size_t chat_dest(const char *s,size_t a,size_t lim,size_t *stop)
{
    size_t i;int depth=1,bad=0;
    for(i=a;i<lim;i++){
        unsigned char c=(unsigned char)s[i];
        if(c=='\\'&&i+1<lim&&chat_escapable(s[i+1])){i++;continue;}
        if(c<=32)bad=1;
        else if(c=='(')depth++;
        else if(c==')'&&!--depth){*stop=i+1;return bad||i==a?SIZE_MAX:i;}
    }
    *stop=lim;return SIZE_MAX;
}
static void chat_next(const char *s,size_t p,size_t end,int in_label,chat_tok_t *t)
{
    *t=(chat_tok_t){CHAT_TEXT,1,0,0,0,0};
    switch(s[p]){
    case '\\':
        if(p+1<end&&chat_escapable(s[p+1]))*t=(chat_tok_t){CHAT_ESC,2,0,0,0,0};
        return;
    case '`':{
        size_t lim=chat_lim(s,p,end),n=chat_run(s,p,end,'`'),close=n==1?chat_code_close(s,p,lim):SIZE_MAX;
        if(close!=SIZE_MAX)*t=(chat_tok_t){CHAT_CODE,close+1-p,p+1,close,0,0};
        else t->len=n==1?lim-p:n;
        return;}
    case '*':{
        size_t n=chat_run(s,p,end,'*');
        *t=(chat_tok_t){n<=3?CHAT_STARS:CHAT_TEXT,n,0,0,0,0};
        return;}
    case '[':
        if(!in_label){
            size_t lim=chat_lim(s,p,end),q=chat_label_end(s,p,lim),stop=0,to;
            if(q==SIZE_MAX){t->kind=CHAT_OPEN;return;}
            if(q+1>=lim||s[q+1]!='('){*t=(chat_tok_t){CHAT_VERB,q+1-p,0,0,0,0};return;}
            to=chat_dest(s,q+2,lim,&stop);
            if(to!=SIZE_MAX&&q>p+1)*t=(chat_tok_t){CHAT_LINK,stop-p,p+1,q,q+2,to};
            else *t=(chat_tok_t){CHAT_VERB,stop-p,0,0,0,0};
        }
        return;
    default:
        t->len=step(s,end,p)-p;return;
    }
}
/* Stars per frame: bold is two, italic one, both three. */
static unsigned chat_stars(unsigned bits){return bits==3?3u:bits==1?2u:1u;}
static unsigned chat_open_bits(const chat_stack_t *st)
{
    unsigned open=st->outer;int i;
    for(i=0;i<st->depth;i++)open|=st->f[i].bits;
    return open;
}
/* A run of n stars first closes frames (only when the byte before the run is
 * not a space): the topmost frame above the floor that the run covers closes
 * and every frame above it is dropped, repeating for what the run still
 * covers. Any leftover bits then open a frame when the next byte is not a
 * space and no open frame, including those outside a link label, shares a
 * style bit; otherwise the leftover stars are literal. */
static void chat_step(chat_stack_t *st,unsigned n,int prev_space,int next_space,chat_step_t *r)
{
    unsigned rem=n==1?2u:n==2?1u:3u;
    *r=(chat_step_t){0};
    while(rem&&!prev_space){
        int k=-1,i;
        for(i=st->depth-1;i>=st->floor;i--)if(!(st->f[i].bits&~rem)){k=i;break;}
        if(k<0)break;
        rem&=~st->f[k].bits;r->closed|=st->f[k].bits;r->popped[r->npopped++]=st->f[k].id;
        st->depth=k;
    }
    if(rem&&!next_space&&!(rem&chat_open_bits(st))){
        st->f[st->depth++]=(chat_frame_t){rem,++st->next_id,0};
        r->opened=rem;r->id=st->next_id;
    }else r->literal=rem;
}
/* Whether the frame `id`, already on `st`, is closed by the text from p to end. */
static int chat_resolves(const char *s,size_t p,size_t lo,size_t end,int in_label,chat_stack_t st,int id)
{
    chat_tok_t t;
    while(p<end){
        if(s[p]=='\r')return 0;
        chat_next(s,p,end,in_label,&t);
        if(t.kind==CHAT_OPEN&&!st.pending){st.floor=st.depth;st.pending=1;}
        if(t.kind==CHAT_STARS){
            chat_step_t r;int i;
            chat_step(&st,(unsigned)t.len,p==lo||(unsigned char)s[p-1]<=32,
                p+t.len>=end||(unsigned char)s[p+t.len]<=32,&r);
            for(i=0;i<r.npopped;i++)if(r.popped[i]==id)return 1;
        }
        p+=t.len;
    }
    return 0;
}
static unsigned chat_flags(const chat_stack_t *st)
{
    unsigned f=0;int i;
    for(i=0;i<st->depth;i++)if(st->f[i].resolved)
        f|=(st->f[i].bits&1u?RMGUI_RICHTEXT_BOLD:0u)|(st->f[i].bits&2u?RMGUI_RICHTEXT_ITALIC:0u);
    return f;
}
static int chat_content(md_sink_t *sink,const char *s,size_t a,size_t end,int px,int *links,unsigned base,unsigned outer,const md_link_t *lk)
{
    chat_stack_t st={0};size_t p=a;
    st.outer=outer;
    while(p<end){
        chat_tok_t t;unsigned fl=base|chat_flags(&st);
        chat_next(s,p,end,lk!=NULL,&t);
        switch(t.kind){
        case CHAT_ESC:
            md_map_skip(sink,p,1);
            if(md_put(sink,lk,s+p+1,1,fl,px))return -1;
            break;
        case CHAT_CODE:
            md_map_skip(sink,p,1);
            if(md_put(sink,lk,s+t.a,t.b-t.a,fl|RMGUI_RICHTEXT_MONO,px))return -1;
            md_map_skip(sink,t.b,1);
            break;
        case CHAT_STARS:{
            chat_step_t r;unsigned hidden,n=(unsigned)t.len;
            chat_step(&st,n,p==a||(unsigned char)s[p-1]<=32,p+n>=end||(unsigned char)s[p+n]<=32,&r);
            hidden=r.closed?chat_stars(r.closed):0;
            if(r.opened){
                chat_frame_t *f=&st.f[st.depth-1];
                f->resolved=chat_resolves(s,p+n,a,end,lk!=NULL,st,r.id);
                if(f->resolved)hidden+=chat_stars(r.opened);
            }
            if(hidden)md_map_skip(sink,p,hidden);
            if(hidden<n&&md_put(sink,lk,s+p+hidden,n-hidden,base|chat_flags(&st),px))return -1;
            break;}
        case CHAT_LINK:{
            md_link_t link;
            if(*links==INT_MAX)return -1;
            link=(md_link_t){++*links,s+t.c,t.d-t.c};
            md_map_skip(sink,p,1);
            if(chat_content(sink,s,t.a,t.b,px,links,fl,chat_open_bits(&st),&link))return -1;
            md_map_skip(sink,t.b,p+t.len-t.b);
            break;}
        case CHAT_OPEN:
            if(!st.pending){st.floor=st.depth;st.pending=1;}
            if(md_put(sink,lk,s+p,1,fl,px))return -1;
            break;
        default:
            if(s[p]=='\r'){st.depth=0;st.floor=0;st.pending=0;}
            if(md_put(sink,lk,s+p,t.len,fl,px))return -1;
        }
        p+=t.len;
    }
    return 0;
}

/* Inline content of s[a,end). Inside a link label `lk` is set: styles carry the
 * link, and a '[' is literal, so links never nest. */
static int md_content(md_sink_t *sink,const char *s,size_t a,size_t end,int px,int *links,const md_link_t *lk)
{
    size_t p=a;
    int strict=(sink->flags&RMGUI_RICHTEXT_MARKDOWN_STRICT_LINKS)!=0;
    if(sink->flags&RMGUI_RICHTEXT_MARKDOWN_CHAT_INLINE)return chat_content(sink,s,a,end,px,links,0,0,lk);
    while(p<end){
        size_t close=end,open=0,after=0;unsigned flags=0;
        if(s[p]=='\\'&&p+1<end){
            size_t q=step(s,end,p+1);
            md_map_skip(sink,p,1);
            if(md_put(sink,lk,s+p+1,q-p-1,0,px))return -1;
            p=q;continue;
        }
        if(s[p]=='`'){open=1;flags=RMGUI_RICHTEXT_MONO;}
        else if(s[p]=='*'){open=p+1<end&&s[p+1]=='*'?2:1;flags=open==2?RMGUI_RICHTEXT_BOLD:RMGUI_RICHTEXT_ITALIC;}
        if(open && (p+open>=end || s[p+open]==' ' || s[p+open]=='\t'))open=0;
        if(open){
            close=md_find(s,p+open,end,s+p,open);
            while(close<end && (s[close-1]==' ' || s[close-1]=='\t'))
                close=md_find(s,close+open,end,s+p,open);
        }
        if(open&&close<end&&close>p+open){
            md_map_skip(sink,p,open);
            if(md_put(sink,lk,s+p+open,close-p-open,flags,px))return -1;
            md_map_skip(sink,close,open);
            p=close+open;continue;
        }
        if(s[p]=='['&&!lk){
            size_t bound=end;
            if(strict)for(bound=p;bound<end&&s[bound]!='\r';bound++);
            close=md_find(s,p+1,bound,"](",2);
            if(strict)after=close<bound?md_dest(s,close+2,bound):bound;
            else after=close<end?md_find(s,close+2,end,")",1):end;
            if(close>p+1&&close<bound&&after>close+2&&after<bound){
                md_link_t link;
                if(*links==INT_MAX)return -1;
                link=(md_link_t){++*links,s+close+2,after-close-2};
                md_map_skip(sink,p,1);
                if(sink->flags&RMGUI_RICHTEXT_MARKDOWN_LABEL_STYLES){
                    if(md_content(sink,s,p+1,close,px,links,&link))return -1;
                }else if(md_put(sink,&link,s+p+1,close-p-1,0,px))return -1;
                md_map_skip(sink,close,after-close+1);
                p=after+1;continue;
            }
        }
        {size_t q=step(s,end,p);if(md_put(sink,lk,s+p,q-p,0,px))return -1;p=q;}
    }
    return 0;
}
static int md_parse(const char *s,size_t n,int base,md_sink_t *sink)
{
    size_t p=0;int links=0;
    do{
        size_t end=p,start=sink->bytes,content=p,level=0;int px=base;unsigned bullet=0,literal=0;
        while(end<n&&s[end]!='\n')end++;
        while(content<end&&s[content]=='#'&&level<6){content++;level++;}
        if(level&&(int)level<=sink->max_heading&&content<end&&s[content]==' '&&
           (!(sink->flags&RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT)||content+1<end)&&
           (!(sink->flags&RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT)||(content+1<end&&s[content+1]!='\r'))){
            content++;if(base>INT_MAX-(int)(7-level)*2)return -1;px=base+(int)(7-level)*2;}
        else content=p;
        if(content==p&&end-p>=2&&(s[p]=='-'||s[p]=='*')&&s[p+1]==' '&&
           (!(sink->flags&RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT)||(p+2<end&&s[p+2]!='\r'))){
            if(sink->flags&RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS)literal=1;else bullet=1;
            content=p+2;
        }
        if(content!=p)md_map_skip(sink,p,content-p);
        if(literal&&md_emit(sink,"\xe2\x80\xa2 ",4,0,px,0,NULL,0))return -1;
        if(px!=base&&(sink->flags&RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT)){
            size_t cr=content;
            while(cr<end&&s[cr]!='\r')cr++;
            if(md_content(sink,s,content,cr,px,&links,NULL)||md_content(sink,s,cr,end,base,&links,NULL))return -1;
        }else if(md_content(sink,s,content,end,px,&links,NULL))return -1;
        if(end<n&&md_emit(sink,"\n",1,0,px,0,NULL,0))return -1;
        if(sink->paragraphs==SIZE_MAX)return -1;
        if(sink->write)sink->out->paragraphs[sink->paragraphs]=(rmgui_richtext_paragraph_t){start,sink->bytes,RMGUI_RICHTEXT_LEFT,0,bullet};
        sink->paragraphs++;
        if(end==n)break;
        p=end+1;
    }while(p<=n);
    if(sink->map)md_map_visible(sink,n);
    return 0;
}
int rmgui_richtext_markdown_mapped_ex(const char *s,size_t n,int base,
    const rmgui_richtext_markdown_options_t *o,
    rmgui_richtext_markdown_t *out,rmgui_richtext_markdown_map_t *map)
{
    md_sink_t dry={.map=map,.flags=o?o->flags:0,.max_heading=o&&o->max_heading?o->max_heading:6};
    md_sink_t live={.out=out,.map=map,.write=1,.flags=dry.flags,.max_heading=dry.max_heading};
    if(o&&((o->flags&~RMGUI_RICHTEXT_MARKDOWN_FLAGS)||o->max_heading<0||o->max_heading>6))return -1;
    if(!s||!out||base<1||!utf8(s,n)||md_parse(s,n,base,&dry))return -1;
    if(dry.bytes>=out->text_capacity||dry.spans>out->span_capacity||dry.paragraphs>out->paragraph_capacity||
       !out->text||(dry.spans&&!out->spans)||(dry.paragraphs&&!out->paragraphs))return -1;
    if(map&&(dry.runs>map->capacity||(dry.runs&&!map->runs)))return -1;
    if(md_parse(s,n,base,&live))return -1;
    out->text[live.bytes]=0;
    out->document=(rmgui_richtext_document_t){out->text,live.bytes,out->spans,live.spans,out->paragraphs,live.paragraphs};
    if(map)map->count=live.runs;
    return 0;
}

int rmgui_richtext_markdown_mapped(const char *s,size_t n,int base,
    rmgui_richtext_markdown_t *out,rmgui_richtext_markdown_map_t *map)
{
    return rmgui_richtext_markdown_mapped_ex(s,n,base,NULL,out,map);
}

int rmgui_richtext_markdown(const char *s,size_t n,int base,rmgui_richtext_markdown_t *out)
{
    return rmgui_richtext_markdown_mapped(s,n,base,out,NULL);
}
