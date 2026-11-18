#include "image_svg_internal.h"
#include <ctype.h>
#include <limits.h>

int rmgui__svg_issue(rmgui_svg_diagnostic_t *d, unsigned flag, size_t offset, const char *message)
{
    if (d != NULL) {
        if (d->count == 0) { d->offset = offset; d->message = message; }
        d->flags |= flag;
        if (d->count != SIZE_MAX) ++d->count;
    }
    return -1;
}
int rmgui__svg_equal(svg_span s, const char *text)
{
    return s.n == strlen(text) && memcmp(s.p, text, s.n) == 0;
}
static int space(char c) { return c==' ' || c=='\t' || c=='\r' || c=='\n'; }
svg_span rmgui__svg_trim(svg_span s)
{
    while (s.n && space(*s.p)) { ++s.p; --s.n; }
    while (s.n && space(s.p[s.n-1])) --s.n;
    return s;
}
static void separators(svg_span *s)
{
    while (s->n && (space(*s->p) || *s->p==',')) { ++s->p; --s->n; }
}
int rmgui__svg_number(svg_span *s, double *out)
{
    svg_span t=*s;
    separators(&t);
    int sign=1, digits=0, exponent=0, exponent_sign=1;
    double value=0, fraction=0.1;
    if (t.n && (*t.p=='+' || *t.p=='-')) { if (*t.p=='-') sign=-1; ++t.p; --t.n; }
    while (t.n && *t.p>='0' && *t.p<='9') {
        value=value*10+(*t.p-'0'); ++digits; ++t.p; --t.n;
        if (!isfinite(value)) return -1;
    }
    if (t.n && *t.p=='.') {
        ++t.p; --t.n;
        while (t.n && *t.p>='0' && *t.p<='9') {
            value+=(*t.p-'0')*fraction; fraction*=0.1; ++digits; ++t.p; --t.n;
        }
    }
    if (!digits) return -1;
    if (t.n && (*t.p=='e' || *t.p=='E')) {
        ++t.p; --t.n;
        if (t.n && (*t.p=='+' || *t.p=='-')) { if (*t.p=='-') exponent_sign=-1; ++t.p; --t.n; }
        if (!t.n || *t.p<'0' || *t.p>'9') return -1;
        while (t.n && *t.p>='0' && *t.p<='9') {
            if (exponent>308) return -1;
            exponent=exponent*10+(*t.p-'0'); ++t.p; --t.n;
        }
        if (exponent>308) return -1;
        /* Repeated decimal scaling is identical on native and wasm. */
        for (int i=0;i<exponent;++i) value=exponent_sign>0?value*10:value/10;
    }
    value*=sign;
    if (!isfinite(value)) return -1;
    *out=value; *s=t; return 0;
}
int rmgui__svg_scalar(svg_span s, double *out)
{
    double value;
    if (rmgui__svg_number(&s,&value)!=0) return -1;
    s=rmgui__svg_trim(s);
    if (s.n && !rmgui__svg_equal(s,"px")) return -1;
    *out=value; return 0;
}
static int xml_characters(const char *bytes, size_t length, size_t *bad)
{
    for (size_t i=0;i<length;) {
        size_t start=i;
        unsigned c=(unsigned char)bytes[i++],need=0,minimum=0;
        if (c>=0xc2 && c<=0xdf) { c&=31; need=1; minimum=0x80; }
        else if (c>=0xe0 && c<=0xef) { c&=15; need=2; minimum=0x800; }
        else if (c>=0xf0 && c<=0xf4) { c&=7; need=3; minimum=0x10000; }
        else if (c>=0x80) { *bad=start; return -1; }
        if (need>length-i) { *bad=start; return -1; }
        for (unsigned j=0;j<need;++j) {
            unsigned next=(unsigned char)bytes[i++];
            if ((next&0xc0)!=0x80) { *bad=start; return -1; }
            c=(c<<6)|(next&63);
        }
        if (c<minimum || c>0x10ffff || (c>=0xd800 && c<=0xdfff) ||
            (c<0x20 && c!=9 && c!=10 && c!=13) || c==0xfffe || c==0xffff) {
            *bad=start; return -1;
        }
    }
    return 0;
}
static int name_start(char c)
{
    return (c>='A'&&c<='Z') || (c>='a'&&c<='z') || c=='_' || c==':' ||
        (unsigned char)c>=0xc0;
}
static int name_char(char c)
{
    return (c>='A'&&c<='Z') || (c>='a'&&c<='z') ||
        (c>='0'&&c<='9') || c=='_' || c==':' || c=='-' || c=='.' || (unsigned char)c>=0x80;
}
static int attribute_next(svg_span *s, svg_span *name, svg_span *value)
{
    *s=rmgui__svg_trim(*s);
    if (!s->n) return 0;
    const char *p=s->p;
    size_t n=0;
    while (n<s->n && name_char(p[n])) ++n;
    if (!n || !name_start(p[0])) return -1;
    *name=(svg_span){p,n}; s->p+=n; s->n-=n; *s=rmgui__svg_trim(*s);
    if (!s->n || *s->p!='=') return -1;
    ++s->p; --s->n; *s=rmgui__svg_trim(*s);
    if (!s->n || (*s->p!='\'' && *s->p!='"')) return -1;
    char quote=*s->p; ++s->p; --s->n; p=s->p; n=0;
    while (n<s->n && p[n]!=quote) { if (p[n]=='<') return -1; ++n; }
    if (n==s->n) return -1;
    *value=(svg_span){p,n}; s->p+=n+1; s->n-=n+1;
    if (s->n && !space(*s->p)) return -1;
    return 1;
}
svg_span rmgui__svg_attribute(const svg_node *node, const char *key)
{
    svg_span s=node->attrs,name,value;
    while (attribute_next(&s,&name,&value)>0)
        if (rmgui__svg_equal(name,key)) return rmgui__svg_trim(value);
    return (svg_span){NULL,0};
}
svg_span rmgui__svg_property(const svg_node *node, const char *key)
{
    svg_span result=rmgui__svg_attribute(node,key), style=rmgui__svg_attribute(node,"style");
    while (style.n) {
        size_t n=0;
        while (n<style.n && style.p[n]!=';') ++n;
        svg_span item={style.p,n};
        size_t colon=0;
        while (colon<item.n && item.p[colon]!=':') ++colon;
        if (colon<item.n && rmgui__svg_equal(rmgui__svg_trim((svg_span){item.p,colon}),key))
            result=rmgui__svg_trim((svg_span){item.p+colon+1,item.n-colon-1});
        style.p+=n; style.n-=n;
        if (style.n) { ++style.p; --style.n; }
    }
    return result;
}
svg_matrix rmgui__svg_identity(void) { return (svg_matrix){1,0,0,1,0,0}; }
svg_matrix rmgui__svg_multiply(svg_matrix a, svg_matrix b)
{
    return (svg_matrix){a.a*b.a+a.c*b.b,a.b*b.a+a.d*b.b,
        a.a*b.c+a.c*b.d,a.b*b.c+a.d*b.d,
        a.a*b.e+a.c*b.f+a.e,a.b*b.e+a.d*b.f+a.f};
}
int rmgui__svg_transform(svg_span s, svg_matrix *out)
{
    svg_matrix matrix=rmgui__svg_identity();
    s=rmgui__svg_trim(s);
    while (s.n) {
        size_t n=0;
        while (n<s.n && isalpha((unsigned char)s.p[n])) ++n;
        svg_span name={s.p,n}; s.p+=n; s.n-=n; s=rmgui__svg_trim(s);
        if (!n || !s.n || *s.p!='(') return -1;
        ++s.p; --s.n;
        double v[6]; size_t count=0;
        separators(&s);
        while (s.n && *s.p!=')') {
            if (count==6 || rmgui__svg_number(&s,&v[count++])!=0) return -1;
            separators(&s);
        }
        if (!s.n) return -1;
        ++s.p; --s.n;
        svg_matrix next=rmgui__svg_identity();
        if (rmgui__svg_equal(name,"matrix") && count==6)
            next=(svg_matrix){v[0],v[1],v[2],v[3],v[4],v[5]};
        else if (rmgui__svg_equal(name,"translate") && (count==1 || count==2))
            { next.e=v[0]; next.f=count==2?v[1]:0; }
        else if (rmgui__svg_equal(name,"scale") && (count==1 || count==2))
            { next.a=v[0]; next.d=count==2?v[1]:v[0]; }
        else if (rmgui__svg_equal(name,"rotate") && (count==1 || count==3)) {
            double angle=v[0]*SVG_PI/180;
            next.a=next.d=cos(angle); next.b=sin(angle); next.c=-next.b;
            if (count==3) { next.e=v[1]-next.a*v[1]-next.c*v[2]; next.f=v[2]-next.b*v[1]-next.d*v[2]; }
        } else if (rmgui__svg_equal(name,"skewX") && count==1) next.c=tan(v[0]*SVG_PI/180);
        else if (rmgui__svg_equal(name,"skewY") && count==1) next.b=tan(v[0]*SVG_PI/180);
        else return -1;
        matrix=rmgui__svg_multiply(matrix,next);
        if (!isfinite(matrix.a) || !isfinite(matrix.b) || !isfinite(matrix.c) ||
            !isfinite(matrix.d) || !isfinite(matrix.e) || !isfinite(matrix.f) ||
            fabs(matrix.a)>1e12 || fabs(matrix.b)>1e12 || fabs(matrix.c)>1e12 ||
            fabs(matrix.d)>1e12 || fabs(matrix.e)>1e12 || fabs(matrix.f)>1e12) return -1;
        separators(&s);
    }
    *out=matrix; return 0;
}
static int hex_digit(char c)
{
    if (c>='0'&&c<='9') return c-'0';
    if (c>='a'&&c<='f') return c-'a'+10;
    if (c>='A'&&c<='F') return c-'A'+10;
    return -1;
}
int rmgui__svg_color(svg_span s, svg_span current, rmgui_color_t *out)
{
    s=rmgui__svg_trim(s);
    if (rmgui__svg_equal(s,"currentColor")) s=current;
    if (rmgui__svg_equal(s,"none") || rmgui__svg_equal(s,"transparent")) { *out=(rmgui_color_t){0,0,0,0}; return 0; }
    if (s.n && *s.p=='#') {
        uint8_t channels[4]={0,0,0,255};
        int short_hex=s.n==4 || s.n==5;
        if (!short_hex && s.n!=7 && s.n!=9) return -1;
        size_t count=short_hex?s.n-1:(s.n-1)/2;
        for (size_t i=0;i<count;++i) {
            int a=hex_digit(s.p[1+i*(short_hex?1:2)]);
            int b=short_hex?a:hex_digit(s.p[2+i*2]);
            if (a<0 || b<0) return -1;
            channels[i]=(uint8_t)(a*16+b);
        }
        *out=(rmgui_color_t){channels[0],channels[1],channels[2],channels[3]}; return 0;
    }
    if (s.n>=5 && memcmp(s.p,"rgb(",4)==0 && s.p[s.n-1]==')') {
        s.p+=4; s.n-=5; uint8_t channels[3];
        for (size_t i=0;i<3;++i) {
            double value;
            if (rmgui__svg_number(&s,&value)!=0) return -1;
            s=rmgui__svg_trim(s);
            if (s.n && *s.p=='%') { value=value*255/100; ++s.p; --s.n; }
            if (value<0) value=0;
            if (value>255) value=255;
            channels[i]=(uint8_t)floor(value+0.5);
        }
        s=rmgui__svg_trim(s); if (s.n) return -1;
        *out=(rmgui_color_t){channels[0],channels[1],channels[2],255}; return 0;
    }
    static const struct { const char *name; uint32_t rgb; } names[]={
        {"aliceblue",0xf0f8ff},{"antiquewhite",0xfaebd7},{"aqua",0x00ffff},{"aquamarine",0x7fffd4},
        {"azure",0xf0ffff},{"beige",0xf5f5dc},{"bisque",0xffe4c4},{"black",0},{"blanchedalmond",0xffebcd},
        {"blue",0x0000ff},{"blueviolet",0x8a2be2},{"brown",0xa52a2a},{"burlywood",0xdeb887},
        {"cadetblue",0x5f9ea0},{"chartreuse",0x7fff00},{"chocolate",0xd2691e},{"coral",0xff7f50},
        {"cornflowerblue",0x6495ed},{"cornsilk",0xfff8dc},{"crimson",0xdc143c},{"cyan",0x00ffff},
        {"darkblue",0x00008b},{"darkcyan",0x008b8b},{"darkgoldenrod",0xb8860b},{"darkgray",0xa9a9a9},
        {"darkgreen",0x006400},{"darkgrey",0xa9a9a9},{"darkkhaki",0xbdb76b},{"darkmagenta",0x8b008b},
        {"darkolivegreen",0x556b2f},{"darkorange",0xff8c00},{"darkorchid",0x9932cc},{"darkred",0x8b0000},
        {"darksalmon",0xe9967a},{"darkseagreen",0x8fbc8f},{"darkslateblue",0x483d8b},{"darkslategray",0x2f4f4f},
        {"darkslategrey",0x2f4f4f},{"darkturquoise",0x00ced1},{"darkviolet",0x9400d3},
        {"deeppink",0xff1493},{"deepskyblue",0x00bfff},{"dimgray",0x696969},{"dimgrey",0x696969},
        {"dodgerblue",0x1e90ff},{"firebrick",0xb22222},{"floralwhite",0xfffaf0},{"forestgreen",0x228b22},
        {"fuchsia",0xff00ff},{"gainsboro",0xdcdcdc},{"ghostwhite",0xf8f8ff},{"gold",0xffd700},
        {"goldenrod",0xdaa520},{"gray",0x808080},{"green",0x008000},{"greenyellow",0xadff2f},{"grey",0x808080},
        {"honeydew",0xf0fff0},{"hotpink",0xff69b4},{"indianred",0xcd5c5c},{"indigo",0x4b0082},
        {"ivory",0xfffff0},{"khaki",0xf0e68c},{"lavender",0xe6e6fa},{"lavenderblush",0xfff0f5},
        {"lawngreen",0x7cfc00},{"lemonchiffon",0xfffacd},{"lightblue",0xadd8e6},{"lightcoral",0xf08080},
        {"lightcyan",0xe0ffff},{"lightgoldenrodyellow",0xfafad2},{"lightgray",0xd3d3d3},{"lightgreen",0x90ee90},
        {"lightgrey",0xd3d3d3},{"lightpink",0xffb6c1},{"lightsalmon",0xffa07a},{"lightseagreen",0x20b2aa},
        {"lightskyblue",0x87cefa},{"lightslategray",0x778899},{"lightslategrey",0x778899},
        {"lightsteelblue",0xb0c4de},{"lightyellow",0xffffe0},{"lime",0x00ff00},{"limegreen",0x32cd32},
        {"linen",0xfaf0e6},{"magenta",0xff00ff},{"maroon",0x800000},{"mediumaquamarine",0x66cdaa},
        {"mediumblue",0x0000cd},{"mediumorchid",0xba55d3},{"mediumpurple",0x9370db},{"mediumseagreen",0x3cb371},
        {"mediumslateblue",0x7b68ee},{"mediumspringgreen",0x00fa9a},{"mediumturquoise",0x48d1cc},
        {"mediumvioletred",0xc71585},{"midnightblue",0x191970},{"mintcream",0xf5fffa},{"mistyrose",0xffe4e1},
        {"moccasin",0xffe4b5},{"navajowhite",0xffdead},{"navy",0x000080},{"oldlace",0xfdf5e6},
        {"olive",0x808000},{"olivedrab",0x6b8e23},{"orange",0xffa500},{"orangered",0xff4500},
        {"orchid",0xda70d6},{"palegoldenrod",0xeee8aa},{"palegreen",0x98fb98},{"paleturquoise",0xafeeee},
        {"palevioletred",0xdb7093},{"papayawhip",0xffefd5},{"peachpuff",0xffdab9},{"peru",0xcd853f},
        {"pink",0xffc0cb},{"plum",0xdda0dd},{"powderblue",0xb0e0e6},{"purple",0x800080},
        {"rebeccapurple",0x663399},{"red",0xff0000},{"rosybrown",0xbc8f8f},{"royalblue",0x4169e1},
        {"saddlebrown",0x8b4513},{"salmon",0xfa8072},{"sandybrown",0xf4a460},{"seagreen",0x2e8b57},
        {"seashell",0xfff5ee},{"sienna",0xa0522d},{"silver",0xc0c0c0},{"skyblue",0x87ceeb},
        {"slateblue",0x6a5acd},{"slategray",0x708090},{"slategrey",0x708090},{"snow",0xfffafa},
        {"springgreen",0x00ff7f},{"steelblue",0x4682b4},{"tan",0xd2b48c},{"teal",0x008080},
        {"thistle",0xd8bfd8},{"tomato",0xff6347},{"turquoise",0x40e0d0},{"violet",0xee82ee},
        {"wheat",0xf5deb3},{"white",0xffffff},{"whitesmoke",0xf5f5f5},{"yellow",0xffff00},{"yellowgreen",0x9acd32}
    };
    for (size_t i=0;i<sizeof names/sizeof names[0];++i) {
        size_t n=strlen(names[i].name);
        if (n!=s.n) continue;
        size_t j=0;
        for (;j<n;++j) if (tolower((unsigned char)s.p[j])!=names[i].name[j]) break;
        if (j==n) { uint32_t c=names[i].rgb; *out=(rmgui_color_t){(uint8_t)(c>>16),(uint8_t)(c>>8),(uint8_t)c,255}; return 0; }
    }
    return -1;
}
static svg_kind kind_for(svg_span name)
{
    static const char *const names[]={"svg","g","defs","use","rect","circle","ellipse","line",
        "polyline","polygon","path","linearGradient","radialGradient","stop"};
    for (size_t i=0;i<sizeof names/sizeof names[0];++i) if (rmgui__svg_equal(name,names[i])) return (svg_kind)i;
    return SVG_UNKNOWN;
}
static int presentation(svg_span name)
{
    static const char *const keys[]={"fill","stroke","color","stroke-width",
        "stroke-linecap","stroke-linejoin","stroke-miterlimit","stroke-dasharray",
        "stroke-dashoffset","opacity","fill-opacity","stroke-opacity","fill-rule",
        "transform","display","visibility"};
    for (size_t i=0;i<sizeof keys/sizeof keys[0];++i)
        if (rmgui__svg_equal(name,keys[i])) return 1;
    return 0;
}
static int supported_attribute(const svg_node *node, svg_span name, int style)
{
    if (presentation(name)) {
        if (node->kind!=SVG_LINEAR && node->kind!=SVG_RADIAL && node->kind!=SVG_STOP) return 1;
        return rmgui__svg_equal(name,"color");
    }
    if (rmgui__svg_equal(name,"stop-color") || rmgui__svg_equal(name,"stop-opacity"))
        return node->kind==SVG_STOP;
    if (style) return 0;
    if (rmgui__svg_equal(name,"id") || rmgui__svg_equal(name,"style")) return 1;
    const char *keys="";
    switch (node->kind) {
    case SVG_SVG: keys=" xmlns xmlns:xlink version viewBox width height preserveAspectRatio "; break;
    case SVG_USE: keys=" x y href xlink:href "; break;
    case SVG_RECT: keys=" x y width height rx ry "; break;
    case SVG_CIRCLE: keys=" cx cy r "; break;
    case SVG_ELLIPSE: keys=" cx cy rx ry "; break;
    case SVG_LINE: keys=" x1 y1 x2 y2 "; break;
    case SVG_POLYGON: case SVG_POLYLINE: keys=" points "; break;
    case SVG_PATH: keys=" d "; break;
    case SVG_LINEAR: keys=" x1 y1 x2 y2 gradientTransform gradientUnits spreadMethod "; break;
    case SVG_RADIAL: keys=" cx cy r fx fy gradientTransform gradientUnits spreadMethod "; break;
    case SVG_STOP: keys=" offset "; break;
    default: break;
    }
    for (const char *p=keys;*p;) {
        while (*p==' ') ++p;
        const char *start=p; while (*p && *p!=' ') ++p;
        if (name.n==(size_t)(p-start) && name.n && !memcmp(name.p,start,name.n)) return 1;
    }
    return 0;
}
static int check_attributes(const svg_node *node, rmgui_svg_diagnostic_t *d)
{
    svg_span s=node->attrs,name,value;
    int rc;
    while ((rc=attribute_next(&s,&name,&value))>0) {
        svg_span earlier={node->attrs.p,(size_t)(name.p-node->attrs.p)}, a,b;
        while (attribute_next(&earlier,&a,&b)>0)
            if (a.n==name.n && memcmp(a.p,name.p,a.n)==0)
                return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,node->offset,"Duplicate XML attribute");
        if (!supported_attribute(node,name,0)) rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,node->offset,"Unsupported SVG attribute or context");
        if (memchr(value.p,'&',value.n)!=NULL)
            rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,node->offset,"Entity references are unsupported");
        if (rmgui__svg_equal(name,"style")) {
            svg_span style=value;
            while (style.n) {
                size_t n=0,colon=0;
                while (n<style.n && style.p[n]!=';') ++n;
                while (colon<n && style.p[colon]!=':') ++colon;
                svg_span key=rmgui__svg_trim((svg_span){style.p,colon});
                if (key.n && colon==n) return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,node->offset,"Malformed inline style");
                if (key.n && !supported_attribute(node,key,1)) rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,node->offset,"Unsupported inline style property or context");
                style.p+=n; style.n-=n; if (style.n) { ++style.p; --style.n; }
            }
        }
    }
    return rc<0?rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,node->offset,"Malformed XML attribute"):0;
}
void *rmgui__svg_take(svg_arena *arena, size_t count, size_t size)
{
    size_t align=_Alignof(max_align_t);
    size_t padding=(align-(uintptr_t)arena->p%align)%align;
    if (padding>arena->n || (size && count>(arena->n-padding)/size)) return NULL;
    void *result=arena->p+padding;
    size_t bytes=count*size;
    arena->p+=padding+bytes; arena->n-=padding+bytes;
    return result;
}
int rmgui_svg_parse(rmgui_svg_t *out, const char *bytes, size_t length,
    void *storage, size_t capacity, int strict, rmgui_svg_diagnostic_t *diagnostic)
{
    rmgui_svg_diagnostic_t local={0};
    rmgui_svg_diagnostic_t *d=diagnostic?diagnostic:&local;
    *d=(rmgui_svg_diagnostic_t){0};
    if (!out || !bytes || !length || !storage || (uintptr_t)storage%_Alignof(max_align_t))
        return rmgui__svg_issue(d,RMGUI_SVG_STORAGE,0,"Missing or unaligned document storage");
    size_t bad=0;
    if (xml_characters(bytes,length,&bad)!=0)
        return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,bad,"Invalid UTF-8 or XML character");
    svg_node *nodes=storage;
    size_t count=0,parent=SIZE_MAX,pos=0;
    if (length>=3 && memcmp(bytes,"\xef\xbb\xbf",3)==0) pos=3;
    while (pos<length) {
        if (bytes[pos]!='<') {
            if (!space(bytes[pos])) {
                if (parent==SIZE_MAX) return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,pos,"Character content outside XML root");
                rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,pos,"SVG character content is unsupported");
            }
            ++pos; continue;
        }
        size_t offset=pos++;
        if (length-pos>=3 && memcmp(bytes+pos,"!--",3)==0) {
            pos+=3;
            while (length-pos>=3 && memcmp(bytes+pos,"-->",3)!=0) {
                if (bytes[pos]=='-' && bytes[pos+1]=='-')
                    return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,pos,"Double hyphen in XML comment");
                ++pos;
            }
            if (length-pos<3) return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,offset,"Unclosed XML comment");
            pos+=3; continue;
        }
        if (pos<length && bytes[pos]=='?') {
            ++pos;
            while (length-pos>=2 && memcmp(bytes+pos,"?>",2)!=0) ++pos;
            if (length-pos<2) return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,offset,"Unclosed XML instruction");
            svg_span instruction={bytes+offset+2,pos-offset-2};
            if (instruction.n<3 || memcmp(instruction.p,"xml",3)!=0)
                rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,offset,"XML processing instruction is unsupported");
            pos+=2; continue;
        }
        if (pos<length && bytes[pos]=='!')
            return rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,offset,"DTD and XML declarations are refused");
        int closing=pos<length && bytes[pos]=='/';
        if (closing) ++pos;
        size_t start=pos;
        while (pos<length && name_char(bytes[pos])) ++pos;
        if (pos==start || !name_start(bytes[start])) return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,offset,"Invalid XML element name");
        svg_span name={bytes+start,pos-start};
        if (closing) {
            while (pos<length && space(bytes[pos])) ++pos;
            if (pos==length || bytes[pos++]!='>' || parent==SIZE_MAX ||
                name.n!=nodes[parent].name.n || memcmp(name.p,nodes[parent].name.p,name.n)!=0)
                return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,offset,"Mismatched closing element");
            nodes[parent].end=count; parent=nodes[parent].parent; continue;
        }
        size_t attrs=pos;
        char quote=0;
        while (pos<length) {
            char c=bytes[pos];
            if (quote) { if (c==quote) quote=0; }
            else if (c=='\'' || c=='"') quote=c;
            else if (c=='>') break;
            ++pos;
        }
        if (pos==length) return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,offset,"Unclosed XML element");
        int self_closing=pos>attrs && bytes[pos-1]=='/';
        if (count>=capacity/sizeof *nodes) return rmgui__svg_issue(d,RMGUI_SVG_STORAGE,offset,"Document storage exhausted");
        if (count && parent==SIZE_MAX) return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,offset,"Multiple XML roots");
        svg_node node={name,{bytes+attrs,pos-attrs-(size_t)self_closing},parent,count+1,offset,kind_for(name)};
        if (node.kind==SVG_UNKNOWN) rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,offset,"Unsupported SVG element");
        if (parent!=SIZE_MAX && nodes[parent].kind!=SVG_SVG && nodes[parent].kind!=SVG_G &&
            nodes[parent].kind!=SVG_DEFS && nodes[parent].kind!=SVG_LINEAR &&
            nodes[parent].kind!=SVG_RADIAL && nodes[parent].kind!=SVG_UNKNOWN)
            rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,offset,"Unsupported SVG child context");
        if (node.kind==SVG_STOP && (parent==SIZE_MAX ||
            (nodes[parent].kind!=SVG_LINEAR && nodes[parent].kind!=SVG_RADIAL)))
            rmgui__svg_issue(d,RMGUI_SVG_UNSUPPORTED,offset,"Gradient stop outside gradient");
        if (check_attributes(&node,d)!=0) return -1;
        nodes[count]=node;
        if (!self_closing) parent=count;
        ++count; ++pos;
    }
    if (parent!=SIZE_MAX || !count || nodes[0].kind!=SVG_SVG)
        return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,length,"Incomplete SVG document");
    rmgui_svg_t doc={0};
    doc.bytes=bytes; doc.length=length; doc.nodes=nodes; doc.count=count;
    svg_span box=rmgui__svg_attribute(nodes,"viewBox");
    if (box.n) {
        for (size_t i=0;i<4;++i) if (rmgui__svg_number(&box,&doc.view_box[i])!=0)
            return rmgui__svg_issue(d,RMGUI_SVG_MALFORMED,0,"Invalid viewBox");
        if (rmgui__svg_trim(box).n || doc.view_box[2]<=0 || doc.view_box[3]<=0)
            return rmgui__svg_issue(d,RMGUI_SVG_RANGE,0,"Invalid viewBox extent");
    }
    svg_span w=rmgui__svg_attribute(nodes,"width"),h=rmgui__svg_attribute(nodes,"height");
    doc.width=box.p?doc.view_box[2]:300;
    doc.height=box.p?doc.view_box[3]:150;
    if ((w.n && rmgui__svg_scalar(w,&doc.width)!=0) || (h.n && rmgui__svg_scalar(h,&doc.height)!=0) ||
        doc.width<=0 || doc.height<=0)
        return rmgui__svg_issue(d,RMGUI_SVG_RANGE,0,"Invalid intrinsic SVG extent");
    if (!rmgui__svg_attribute(nodes,"viewBox").n) { doc.view_box[2]=doc.width; doc.view_box[3]=doc.height; }
    for (size_t i=0;i<count;++i) if (rmgui__svg_validate_node(&nodes[i],d)!=0) return -1;
    if (strict && d->flags) return -1;
    doc.warnings=d->flags;
    *out=doc; return 0;
}
