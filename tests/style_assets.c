#include <rmgui/style_kdl.h>
#include <rmgui/skin.h>
#include <rmgui/style_schema.h>
#include "style_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"style_assets:%d: %s\n",__LINE__,#x); exit(1); } } while (0)
static char text[RMGUI_STYLE_DEFAULT_MAX_BYTES+2],encoded[RMGUI_STYLE_DEFAULT_MAX_BYTES+1];
static rmgui_skin_t scratch[257],again[256];
static char names[RMGUI_STYLE_DEFAULT_MAX_BYTES], again_names[RMGUI_STYLE_DEFAULT_MAX_BYTES];
static int same_entries(const rmgui_skin_t *a, const rmgui_skin_t *b, size_t count)
{
    for (size_t i=0;i<count;++i) {
        rmgui_skin_t x=a[i], y=b[i];
        if (strcmp(x.sheet,y.sheet)!=0) return 0;
        y.sheet=x.sheet;
        if (memcmp(&x,&y,sizeof x)!=0) return 0;
    }
    return 1;
}
static const char *const state_names[]={"normal","hover","pressed","disabled","focused","selected","default","inactive"};
static const rmgui_style_field_t *field(rmgui_style_section_t section,const char *name)
{
    size_t i,n;
    const rmgui_style_field_t *rows=rmgui_style_schema_section_fields(section,&n);
    for(i=0;i<n;++i) if(strcmp(rmgui_style_field_name(&rows[i]),name)==0) return &rows[i];
    return NULL;
}
static int decode(const char *input,rmgui_style_snapshot_t *out,rmgui_skin_set_t *set,size_t capacity,char *error)
{
    return rmgui_style_decode_with_assets_kdl(input,strlen(input), 0,NULL,out,NULL,scratch,capacity,names,sizeof names,set,error,256);
}
static void reject(const char *input)
{
    rmgui_style_snapshot_t out,before;
    rmgui_style_palette_refs_t refs,refs_before;
    rmgui_skin_set_t set,set_before;
    char error[256];
    memset(&out,0xa5,sizeof out); before=out;
    memset(&refs,0xa5,sizeof refs); refs_before=refs;
    set=(rmgui_skin_set_t){again,17}; set_before=set;
    CHECK(rmgui_style_decode_with_assets_kdl(input,strlen(input), 0,NULL,&out,&refs,scratch,256,names,sizeof names,&set,error,sizeof error)==-1);
    CHECK(memcmp(&out,&before,sizeof out)==0 && memcmp(&refs,&refs_before,sizeof refs)==0);
    CHECK(set.entries==set_before.entries && set.count==set_before.count && error[0]);
}
typedef struct { const char *name; int lo,hi,value; } expected_t;
static const expected_t window_rows[]={
 {"title-height",0,128,0},{"controls-side",0,1,0},{"controls-order",0,5,0},
 {"close-size",0,48,0},{"minimize-size",0,48,0},{"maximize-size",0,48,0},
 {"close-gap",-1,16,-1},{"minimize-gap",-1,16,-1},{"maximize-gap",-1,16,-1},
 {"title-alignment",0,1,0},{"glyph-hover-only",0,1,0},{"shadow-offset-x",-64,64,0},
 {"shadow-offset-y",-64,64,0},{"shadow-blur",0,16,0},{"shadow-inset",-32,32,0},
 {"shadow-radius",0,64,0},{"frame-stroke-width",0,8,0},{"opening-radius",0,64,0},
 {"title-button-alignment",0,1,0}
};
static const expected_t progress_rows[]={
 {"min-length",1,1024,24},{"preferred-length",1,1024,160},{"min-thickness",1,128,4},
 {"preferred-thickness",1,128,16},{"border-width",0,8,1},{"radius",0,64,0},{"padding",0,32,2},
 {"chunk-length",1,64,8},{"chunk-gap",0,32,2},{"chunk-cross-size",1,128,12},
 {"indeterminate-size-pct",1,100,25},{"indeterminate-period-ms",1,4096,1200},
 {"stripe-period-ms",1,4096,600},{"fill-mode",0,2,0}
};
static const expected_t scrollbar_rows[]={
 {"min-thumb-length",1,256,18},{"arrow-layout",0,3,0},{"arrow-size",1,64,14},
 {"step-size",1,256,30},{"repeat-delay-ms",1,2000,400},{"repeat-interval-ms",1,1000,60},
 {"thumb-radius",0,64,0},{"grip-count",0,8,0},{"grip-length",1,32,6},
 {"grip-gap",0,16,2},{"track-action",0,1,0}
};
static const expected_t motion[]={
 {"press-shake-amplitude",0,32,0},{"press-shake-duration-ms",0,2000,0},
 {"refusal-shake-amplitude",0,32,0},{"refusal-shake-duration-ms",0,2000,0},
 {"press-pop-scale-pct",100,150,100},{"hover-glow-blur",0,16,0},
 {"lift-scale-pct",100,150,100},{"lift-shadow-blur",0,16,0},
 {"spring-preset",0,2,0}
};
static void numeric_rows(rmgui_style_section_t section,const expected_t *rows,size_t n)
{
    size_t i;
    char error[256];
    rmgui_style_snapshot_t out;
    for(i=0;i<n;++i) {
        const rmgui_style_field_t *f=field(section,rows[i].name);
        CHECK(f && f->min==rows[i].lo && f->max==rows[i].hi);
        CHECK(rmgui_style_field_int(rmgui_style_builtin(),f)==rows[i].value);
        snprintf(text,sizeof text,"%s { %s %d; }\nschema 2\n",rmgui_style_schema_section_name(section),rows[i].name,rows[i].value);
        reject(text);
        snprintf(text,sizeof text,"%s { %s %d; }\nschema 3\n",rmgui_style_schema_section_name(section),rows[i].name,rows[i].value);
        CHECK(rmgui_style_decode_kdl(text,strlen(text), 0,&out,error,sizeof error)==0);
    }
}
static void color_rows(rmgui_style_section_t section,const char *const *names,const char *const *roles,size_t n)
{
    size_t i;
    rmgui_color_t zero={0,0,0,0};
    for(i=0;i<n;++i) {
        const rmgui_style_field_t *f=field(section,names[i]);
        const rmgui_style_field_t *ref=roles[i]?field(RMGUI_STYLE_SECTION_COLORS,roles[i]):NULL;
        rmgui_color_t got,want;
        CHECK(f && f->kind==RMGUI_STYLE_FIELD_KIND_COLOR && f->min==0 && f->max==255);
        CHECK(rmgui_style_field_reference(rmgui_style_builtin(),f)==ref);
        got=rmgui_style_field_color(rmgui_style_builtin(),f);
        want=ref?rmgui_style_field_color(rmgui_style_builtin(),ref):zero;
        CHECK(memcmp(&got,&want,sizeof got)==0);
        snprintf(text,sizeof text,"schema 2\n%s { %s 0 0 0 0; }\n",rmgui_style_schema_section_name(section),names[i]); reject(text);
    }
}
static void schema(void)
{
    size_t i,j,total=0,n;
    unsigned char covered[sizeof(rmgui_style_snapshot_t)]={0};
    static const char *const wc[]={"shadow","title-button-hover","title-button-pressed","title-button-disabled","title-button-inactive"};
    static const char *const wr[]={NULL,"hover","hover","hover","hover"};
    static const char *const pc[]={"track","fill","fill-disabled","border","text"};
    static const char *const pr[]={"background","accent","border-strong","border","text"};
    static const char *const sc[]={"track","border","thumb","thumb-hover","thumb-pressed","thumb-disabled","arrow","arrow-hover","arrow-pressed","arrow-disabled","glyph","glyph-disabled","grip"};
    static const char *const sr[]={"panel","border","border-strong","border-strong","border-strong","border","raised","hover","pressed","panel","text","border-strong","text-muted"};
    CHECK(rmgui_style_schema_field_count()==381 && sizeof rmgui_style_builtin()->token_ref==384);
    CHECK(RMGUI_STYLE_CLASS_COUNT==12 && RMGUI_STYLE_SECTION_COUNT==16);
    for(i=0;i<RMGUI_STYLE_SECTION_COUNT;++i) {
        const rmgui_style_field_t *rows=rmgui_style_schema_section_fields((rmgui_style_section_t)i,&n);
        CHECK(rows==rmgui_style_schema_field(total)); total+=n;
        for(j=0;j<n;++j) {
            size_t k,width=rows[j].kind==RMGUI_STYLE_FIELD_KIND_COLOR?sizeof(rmgui_color_t):sizeof(int16_t);
            for(k=rows[j].offset;k<rows[j].offset+width;++k) { CHECK(!covered[k]); covered[k]=1; }
        }
    }
    CHECK(total==381);
    for(i=0;i<offsetof(rmgui_style_snapshot_t,token_ref);++i) CHECK(covered[i]);
    numeric_rows(RMGUI_STYLE_SECTION_WINDOW,window_rows,sizeof window_rows/sizeof window_rows[0]);
    numeric_rows(RMGUI_STYLE_SECTION_PROGRESS,progress_rows,sizeof progress_rows/sizeof progress_rows[0]);
    numeric_rows(RMGUI_STYLE_SECTION_SCROLLBAR,scrollbar_rows,sizeof scrollbar_rows/sizeof scrollbar_rows[0]);
    color_rows(RMGUI_STYLE_SECTION_WINDOW,wc,wr,5); color_rows(RMGUI_STYLE_SECTION_PROGRESS,pc,pr,5); color_rows(RMGUI_STYLE_SECTION_SCROLLBAR,sc,sr,13);
    CHECK(rmgui_style_field_int(rmgui_style_builtin(),field(RMGUI_STYLE_SECTION_PROGRESS,"text-style"))==RMGUI_STYLE_TEXT_CONTROL);
    {
        const rmgui_style_field_t *f=field(RMGUI_STYLE_SECTION_PROGRESS,"text-style");
        CHECK(f->kind==RMGUI_STYLE_FIELD_KIND_TEXT_STYLE && f->min==0 && f->max==RMGUI_STYLE_TEXT_COUNT-1);
        reject("schema 2\nprogress { text-style control; }\n");
    }
    for(i=0;i<RMGUI_STYLE_CLASS_COUNT;++i) {
        const rmgui_style_field_t *rows=rmgui_style_schema_section_fields(rmgui_style_schema_class_section((rmgui_style_class_t)i),&n);
        CHECK(n>=11);
        for(j=0;j<9;++j) {
            const rmgui_style_field_t *f=&rows[n-11+j];
            CHECK(strcmp(rmgui_style_field_name(f),motion[j].name)==0 && f->min==motion[j].lo && f->max==motion[j].hi);
            if(i>=RMGUI_STYLE_CLASS_PROGRESS) CHECK(rmgui_style_field_int(rmgui_style_builtin(),f)==motion[j].value);
        }
        CHECK(strcmp(rmgui_style_field_name(&rows[n-2]),"hover-glow")==0 && strcmp(rmgui_style_field_name(&rows[n-1]),"lift-shadow")==0);
        if(i>=RMGUI_STYLE_CLASS_PROGRESS) for(j=n-2;j<n;++j) {
            rmgui_color_t c=rmgui_style_field_color(rmgui_style_builtin(),&rows[j]);
            CHECK(c.r==0 && c.g==0 && c.b==0 && c.a==0 && rows[j].min==0 && rows[j].max==255);
            CHECK(rmgui_style_field_reference(rmgui_style_builtin(),&rows[j])==NULL);
        }
    }
}
static void versions(void)
{
    rmgui_style_snapshot_t a,b;
    char error[256];
    rmgui_style_palette_t palette;
    rmgui_style_palette_refs_t refs;
    size_t n;
    static const char *const old[]={"schema 2\n","button { background panel; padding 4; }\nschema 2\n","colors { accent 1 2 3 4; }\nschema 2\nscheme gruvbox-dark\n","schema 2\ndesktop { cursor-palette { \"0\" 1 2 3 4; } }\n"};
    size_t i;
    CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_DEFAULT,&palette)==0);
    for(i=0;i<sizeof old/sizeof old[0];++i) {
        CHECK(rmgui_style_decode_kdl(old[i],strlen(old[i]), 0,&a,error,sizeof error)==0);
        CHECK(rmgui_style_decode_with_assets_kdl(old[i],strlen(old[i]), 0,&palette,
            &b,&refs,NULL,0,NULL,0,NULL,error,sizeof error)==0);
        CHECK(b.scheme==a.scheme && memcmp(&a,&b,sizeof a)==0);
        n=rmgui_style_encode_kdl(&a,encoded,sizeof encoded);
        CHECK(n==strlen(encoded) && strncmp(encoded,"schema 3\n",9)==0);
        CHECK(rmgui_style_decode_kdl(encoded,n, 0,&b,error,sizeof error)==0);
        CHECK(rmgui_style_roundtrip_check(encoded,n, 0,&a,error,sizeof error)==0);
    }
    {
        static const char literal[]="schema 3\nscheme gruvbox-dark\ncolors { accent 1 2 3 4; }\nskins { skin button face normal sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n";
        rmgui_skin_set_t set;
        CHECK(rmgui_style_decode_with_assets_kdl(literal,strlen(literal), 0,NULL,
            &a,NULL,scratch,256,names,sizeof names,&set,error,sizeof error)==0);
        CHECK(rmgui_style_decode_with_assets_kdl(literal,strlen(literal), 0,&palette,
            &b,&refs,again,256,again_names,sizeof again_names,&set,error,sizeof error)==0);
        CHECK(a.scheme==RMGUI_STYLE_SCHEME_GRUVBOX_DARK && b.scheme==a.scheme);
        CHECK(memcmp(&a,&b,sizeof a)==0);
    }
    reject("schema 0\n"); reject("schema 1\n"); reject("schema 5\n"); reject("button {}\n");
    reject("schema 3\nschema 3\n"); reject("schema 2\nprogress {}\n"); reject("schema 2\nscrollbar {}\n");
    reject("schema 2\nskins {}\n"); reject("colors { background base00; }\nschema 2\n");
    reject("colors { panel role-panel; }\nschema 2\n");
    reject("schema 3\nprogress { preferred-length 1; }\n"); reject("schema 3\nprogress { preferred-thickness 1; }\n");
    reject("schema 3\nprogress { min-thickness 17; }\n"); reject("schema 3\nwindow { close-size 1; }\n");
    reject("schema 3\nwindow { title-height 1; }\n");
}
static void skins(void)
{
    static const char *const bad[]={
      "skin button face normal tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; }",
      "skin button face normal sheet=sheet tier=49 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet tier=401 { source 0 0 3 3; mode tile; }",
      "skin chart face normal sheet=sheet tier=100 { source 0 0 3 3; mode tile; }",
      "skin choice face normal sheet=sheet tier=100 { source 0 0 3 3; mode tile; }",
      "skin button thumb normal sheet=sheet tier=100 { source 0 0 3 3; mode tile; }",
      "skin progress stripes normal sheet=sheet tier=100 { source 0 0 3 3; mode nine-patch; }",
      "skin button face \"hover+focused\" sheet=sheet tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face \"inactive+hover\" sheet=sheet tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=Sheet tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=bad_name tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=\"a/b\" tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet sheet=sheet tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 tier=100 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 unknown=0 { source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; source 0 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; mode tile; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; mode bogus; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; insets 0 0 0 0; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; tile-center 0; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; tile-edges 0; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; skip-center 0; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; insets 2 2 2 2; mode nine-patch; }",
      "skin button face normal sheet=sheet tier=100 { source -1 0 3 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 0 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 4097 3; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; tint unknown; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; tint 0 0 0 256; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; extra 0; mode tile; }",
      "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; insets 1 0 2 0; tile-center 1; mode nine-patch; }"
    };
    const char *good="skins {\n"
      "skin window close-glyph \"hover+inactive\" tier=200 sheet=lion { source 2 3 20 18; insets 1 2 3 4; mode nine-patch; tile-edges 1; tile-center 1; skip-center 1; tint accent; }\n"
      "skin button face \"normal+inactive\" sheet=experience tier=150 { source 0 0 3 3; mode nine-patch; tint 7 8 9 10; }\n"
      "skin progress stripes normal sheet=pinstripe tier=100 { source 4096 4096 1 4; mode tile; tint none; }\n}\nschema 3\n";
    rmgui_style_snapshot_t a,b;
    rmgui_skin_set_t set,out;
    char error[256];
    size_t i,n;
    CHECK(decode(good,&a,&set,256,error)==0 && set.count==3);
    CHECK(set.entries[0].target==RMGUI_SKIN_TARGET_BUTTON && set.entries[0].states==RMGUI_STYLE_STATE_INACTIVE);
    CHECK(set.entries[1].part==RMGUI_SKIN_PART_CLOSE_GLYPH && set.entries[1].states==(RMGUI_STYLE_STATE_HOVER|RMGUI_STYLE_STATE_INACTIVE));
    CHECK(set.entries[1].tint_kind==RMGUI_SKIN_TINT_ROLE && set.entries[1].tint_role==RMGUI_STYLE_ROLE_ACCENT);
    n=rmgui_style_encode_with_assets_kdl(&a,NULL,&set,encoded,sizeof encoded); CHECK(n && n==strlen(encoded));
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&b,NULL,again,256,again_names,sizeof again_names,&out,error,sizeof error)==0);
    CHECK(out.count==set.count && same_entries(out.entries,set.entries,out.count));
    CHECK(rmgui_style_decode_kdl(good,strlen(good), 0,&b,error,sizeof error)==-1 && strstr(error,"rmgui_style_decode_with_assets_kdl"));
    for(i=0;i<sizeof bad/sizeof bad[0];++i) { snprintf(text,sizeof text,"schema 3\nskins { %s\n}\n",bad[i]); reject(text); }
    snprintf(text,sizeof text,"schema 3\nskins { %s\n%s\n}\n", "skin button face normal sheet=sheet tier=100 { source 0 0 3 3; mode tile; }", "skin button face normal sheet=other tier=100 { source 0 0 3 3; mode tile; }"); reject(text);
    reject("schema 3\nskins { skin button face inactive sheet=sheet tier=100 { source 0 0 1 1; mode tile; }\nskin button face \"normal+inactive\" sheet=sheet tier=100 { source 0 0 1 1; mode tile; }\n}\n");
    reject("schema 3\nskins {}\nskins {}\n");
    CHECK(rmgui_style_decode_with_assets_kdl("schema 3\nskins {}\n",18, 0,NULL,&b,NULL,NULL,0,NULL,0,&out,error,sizeof error)==0 && out.count==0);
    CHECK(decode(good,&b,&out,2,error)==-1);
    memcpy(scratch,again,3*sizeof *scratch);
    { rmgui_skin_t swap=scratch[0]; scratch[0]=scratch[1]; scratch[1]=swap; }
    CHECK(rmgui_style_encode_with_assets_kdl(&a,NULL,&set,encoded,sizeof encoded)==0);
}
static void grammar_matrix(void)
{
    static const struct { const char *target,*part; } tuples[]={
      {"button","face"},{"dropdown","face"},{"slider","track"},{"slider","fill"},{"slider","thumb"},
      {"choice","indicator"},{"list-row","face"},{"list-row","menu-item"},{"text-field","face"},{"tab","face"},
      {"choice","radio-indicator"},{"choice","check-mark"},{"choice","radio-mark"},
      {"window","face"},{"window","body"},{"window","card"},{"window","title"},
      {"window","close"},{"window","minimize"},{"window","maximize"},{"window","restore"},
      {"window","close-glyph"},{"window","minimize-glyph"},{"window","maximize-glyph"},{"window","restore-glyph"},
      {"window","shadow"},
      {"context-menu","face"},{"progress","track"},{"progress","fill"},{"progress","stripes"},
      {"scrollbar","track"},{"scrollbar","thumb"},{"scrollbar","decrement"},{"scrollbar","increment"},
      {"scrollbar","arrow-up"},{"scrollbar","arrow-down"},{"scrollbar","arrow-left"},{"scrollbar","arrow-right"},
      {"panel","face"},{"backdrop","face"}
    };
    static const unsigned bits[]={0,RMGUI_STYLE_STATE_HOVER,RMGUI_STYLE_STATE_PRESSED,RMGUI_STYLE_STATE_DISABLED,RMGUI_STYLE_STATE_FOCUSED,RMGUI_STYLE_STATE_SELECTED,RMGUI_STYLE_STATE_DEFAULT,RMGUI_STYLE_STATE_INACTIVE};
    size_t i,j,n;
    rmgui_style_snapshot_t a,b;
    rmgui_skin_set_t set,out;
    char error[256];
    for(i=0;i<sizeof tuples/sizeof tuples[0];++i) for(j=0;j<8;++j) {
        snprintf(text,sizeof text,"schema 3\nskins { skin %s %s \"%s\" sheet=abcdefghijklmnopqrstuvwxyz0123456789abc tier=%u { source 1 2 3 4; mode tile; } }\n",
            tuples[i].target,tuples[i].part,state_names[j],100+(unsigned)(j%3)*50);
        CHECK(decode(text,&a,&set,1,error)==0 && set.count==1 && set.entries[0].states==bits[j]);
        CHECK(strlen(set.entries[0].sheet)==39 && set.entries[0].tint_kind==RMGUI_SKIN_TINT_NONE);
        n=rmgui_style_encode_with_assets_kdl(&a,NULL,&set,encoded,sizeof encoded);
        CHECK(n && rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&b,NULL,again,1,again_names,sizeof again_names,&out,error,sizeof error)==0);
        CHECK(out.count==1 && same_entries(set.entries,out.entries,1));
    }
    CHECK(decode("schema 3\nskins { skin button face normal sheet=abcdefghijklmnopqrstuvwxyz0123456789abcd tier=100 { source 0 0 1 1; mode tile; } }\n",&a,&set,1,error)==0);
    CHECK(strlen(set.entries[0].sheet)==40);
    {
        rmgui_style_snapshot_t saved=a;
        rmgui_skin_set_t saved_set=set;
        char tiny[39];
        CHECK(rmgui_style_decode_with_assets_kdl(text,strlen(text), 0,NULL,&a,NULL,
            again,1,tiny,sizeof tiny,&set,error,sizeof error)==-1);
        CHECK(memcmp(&a,&saved,sizeof a)==0 && set.entries==saved_set.entries &&
            set.count==saved_set.count);
    }
    reject("schema 3\nskins { skin button shadow normal sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
    reject("schema 3\nskins { skin button radio-indicator normal sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
    reject("schema 3\nskins { skin button check-mark selected sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
    reject("schema 3\nskins { skin button radio-mark selected sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
    reject("schema 3\nskins { skin button arrow-up normal sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
    reject("schema 3\nskins { skin button arrow-down normal sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
    reject("schema 3\nskins { skin button arrow-left normal sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
    reject("schema 3\nskins { skin button arrow-right normal sheet=sheet tier=100 { source 0 0 1 1; mode tile; } }\n");
}
static size_t capacity_document(unsigned count, unsigned nine_patch)
{
    static const char *const targets[]={"button","dropdown","list-row","text-field","tab","context-menu","panel","backdrop","window"};
    unsigned i;
    size_t n=(size_t)snprintf(text,sizeof text,"%sskins {\n",
        nine_patch?"schema 3\nscheme gruvbox-dark\nspacing xs=3\ncolors { accent 1 2 3 255; }\nbutton { padding 7; }\ndesktop { cursor-palette { \"0\" 2 3 4 255; } }\n":"schema 3\n");
    for(i=0;i<count;++i) {
        unsigned target=i/24;
        static const char *const window_parts[]={"face","body","card","title"};
        const char *part=target>=8?window_parts[target-8]:"face";
        if(target>=8) target=8;
        n+=(size_t)snprintf(text+n,sizeof text-n,
            "skin %s %s %s sheet=%s tier=%u { source 0 0 4096 4096; %smode %s; %s}\n",
            targets[target],part,state_names[(i/3)%8],
            nine_patch?"abcdefghijklmnopqrstuvwxyz0123456789abc":"sheet",100+(i%3)*50,
            nine_patch?"insets 1 1 1 1; ":"",nine_patch?"nine-patch":"tile",
            nine_patch==2?"tile-edges 1; tile-center 1; skip-center 1; ":"");
    }
    n+=(size_t)snprintf(text+n,sizeof text-n,"}\n"); return n;
}
static void limits(void)
{
    rmgui_style_snapshot_t out;
    rmgui_skin_set_t set;
    char error[256];
    size_t n,i;
    capacity_document(256,0); CHECK(decode(text,&out,&set,256,error)==0 && set.count==256);
    for(unsigned flags=0;flags<2;++flags) {
        rmgui_style_snapshot_t roundtrip;
        rmgui_skin_set_t decoded;
        CHECK(capacity_document(256,flags+1)<=RMGUI_STYLE_DEFAULT_MAX_BYTES);
        CHECK(decode(text,&out,&set,256,error)==0);
        n=rmgui_style_encode_with_assets_kdl(&out,NULL,&set,encoded,sizeof encoded);
        CHECK(n>0 && n<=RMGUI_STYLE_DEFAULT_MAX_BYTES && n==strlen(encoded));
        CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&roundtrip,NULL,
            again,256,again_names,sizeof again_names,&decoded,error,sizeof error)==0);
        CHECK(decoded.count==256 && same_entries(decoded.entries,set.entries,256));
        CHECK(rmgui_style_encode_kdl(&out,text,sizeof text)>0);
        CHECK(rmgui_style_roundtrip_check(text,strlen(text), 0,&roundtrip,error,sizeof error)==0);
        if(flags) {
            for(i=0;i<set.count;++i) {
                scratch[i].tint_kind=RMGUI_SKIN_TINT_LITERAL;
                scratch[i].tint=(rmgui_color_t){255,255,255,255};
            }
            n=rmgui_style_encode_with_assets_kdl(&out,NULL,&set,NULL,0);
            CHECK(n>0 && n<=RMGUI_STYLE_DEFAULT_MAX_BYTES);
            CHECK(rmgui_style_encode_with_assets_kdl(&out,NULL,&set,encoded,sizeof encoded)==n);
            CHECK(n==strlen(encoded));
            CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&roundtrip,NULL,
                again,256,again_names,sizeof again_names,&decoded,error,sizeof error)==0);
            CHECK(decoded.count==256 && same_entries(decoded.entries,set.entries,256));
        }
    }
    capacity_document(257,0); reject(text);
    capacity_document(256,0); CHECK(decode(text,&out,&set,255,error)==-1);
    reject("schema 3\nskins { skin button face normal sheet=sheet tier=100 { source { x { y 1; } }; mode tile; } }\n");
    n=(size_t)snprintf(text,sizeof text,"schema 3\n");
    for(i=0;i<8193;++i) n+=(size_t)snprintf(text+n,sizeof text-n,"button {}\n");
    CHECK(rmgui_style_decode_kdl(text,n,0,&out,error,sizeof error)==0);
    n=(size_t)snprintf(text,sizeof text,"schema 3\n");
    for(i=0;i<=32768u/24u;++i) {
        unsigned j;
        n+=(size_t)snprintf(text+n,sizeof text-n,"spacing");
        for(j=0;j<24;++j) n+=(size_t)snprintf(text+n,sizeof text-n," xs=1");
        n+=(size_t)snprintf(text+n,sizeof text-n,"\n");
    }
    CHECK(n<RMGUI_STYLE_DEFAULT_MAX_BYTES);
    CHECK(rmgui_style_decode_kdl(text,n,0,&out,error,sizeof error)==0);
    memset(text,' ',RMGUI_STYLE_DEFAULT_MAX_BYTES+1); memcpy(text,"schema 3\n",9);
    text[RMGUI_STYLE_DEFAULT_MAX_BYTES+1]=0; reject(text);
    reject("schema 3\nspacing xs=4097\n");
    reject("schema 3\nbutton { padding 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1 1; }\n");
    reject("schema 3\nbutton { abcdefghijklmnopqrstuvwxyzabcdefghijklmnop 1; }\n");
    CHECK(rmgui_style_decode_with_assets_kdl("schema 3\n",9, 0,NULL,NULL,NULL,NULL,0,NULL,0,NULL,error,sizeof error)==-1);
    CHECK(rmgui_style_decode_with_assets_kdl("schema 3\n",9, 0,NULL,&out,NULL,NULL,1,NULL,0,&set,error,sizeof error)==-1);
    CHECK(rmgui_style_decode_with_assets_kdl("schema 3\n",9, 0,NULL,&out,NULL,scratch,1,names,sizeof names,NULL,error,sizeof error)==-1);
}
static void caller_storage(void)
{
    enum { COUNT=1302 };
    static rmgui_skin_t entries[COUNT], roundtrip[COUNT];
    static char entry_names[COUNT*6], roundtrip_names[COUNT*6];
    static const char *const parts[]={"face","body","card","title"};
    rmgui_style_snapshot_t style, copy, saved;
    rmgui_skin_set_t set, decoded, saved_set;
    char error[256];
    size_t n=(size_t)snprintf(text,sizeof text,"schema 3\nskins {\n"), bytes;
    for (unsigned i=0;i<COUNT;++i)
        n+=(size_t)snprintf(text+n,sizeof text-n,
            "skin window %s normal sheet=sheet tier=%u { source 0 0 1 1; mode tile; }\n",
            parts[i/351],50+i%351);
    n+=(size_t)snprintf(text+n,sizeof text-n,"}\n");
    CHECK(n<sizeof text);
    CHECK(rmgui_style_decode_with_assets_kdl(text,n, 0,NULL,&style,NULL,entries,COUNT,
        entry_names,sizeof entry_names,&set,error,sizeof error)==0 && set.count==COUNT);
    saved=style; saved_set=set;
    CHECK(rmgui_style_decode_with_assets_kdl(text,n, 0,NULL,&style,NULL,roundtrip,COUNT-1,
        roundtrip_names,sizeof roundtrip_names,&set,error,sizeof error)==-1);
    CHECK(memcmp(&style,&saved,sizeof style)==0 && set.entries==saved_set.entries &&
        set.count==saved_set.count);
    CHECK(rmgui_style_decode_with_assets_kdl(text,n, 0,NULL,&style,NULL,roundtrip,COUNT,
        roundtrip_names,sizeof roundtrip_names-1,&set,error,sizeof error)==-1);
    CHECK(memcmp(&style,&saved,sizeof style)==0 && set.entries==saved_set.entries &&
        set.count==saved_set.count);
    bytes=rmgui_style_encode_with_assets_kdl(&style,NULL,&set,encoded,sizeof encoded);
    CHECK(bytes>0 && bytes<sizeof encoded);
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,bytes, 0,NULL,&copy,NULL,roundtrip,COUNT,
        roundtrip_names,sizeof roundtrip_names,&decoded,error,sizeof error)==0);
    CHECK(decoded.count==COUNT && same_entries(entries,roundtrip,COUNT));
}

static void sheet_name_storage(void)
{
    char input[1024], long_name[257], storage[257], copied[257], error[256];
    rmgui_skin_t entry[1], restored[1];
    rmgui_skin_set_t set, roundtrip, saved_set;
    rmgui_style_snapshot_t style, copy, saved;
    size_t n;
    memset(long_name,'a',sizeof long_name-1);
    long_name[sizeof long_name-1]=0;
    n=(size_t)snprintf(input,sizeof input,
        "schema 3\nskins { skin button face normal sheet=\"\"\"\r\n \t\\u{61}%s\r\n \t\"\"\""
        " tier=1e2 { source 0 0 1 1; mode tile; } }\n",
        long_name+1);
    CHECK(n<sizeof input);
    CHECK(rmgui_style_decode_with_assets_kdl(input,n, 0,NULL,&style,NULL,entry,1,
        storage,sizeof storage,&set,error,sizeof error)==0);
    CHECK(entry[0].sheet==storage && strcmp(entry[0].sheet,long_name)==0);
    memset(input,' ',n);
    CHECK(strcmp(entry[0].sheet,long_name)==0);
    n=rmgui_style_encode_with_assets_kdl(&style,NULL,&set,encoded,sizeof encoded);
    CHECK(n>0);
    saved=style; saved_set=set;
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&style,NULL,restored,1,
        copied,sizeof copied-1,&set,error,sizeof error)==-1);
    CHECK(memcmp(&style,&saved,sizeof style)==0 && set.entries==saved_set.entries &&
        set.count==saved_set.count);
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&copy,NULL,restored,1,
        copied,sizeof copied,&roundtrip,error,sizeof error)==0);
    CHECK(roundtrip.count==1 && same_entries(entry,restored,1));
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&style,NULL,restored,1,
        NULL,0,&set,error,sizeof error)==-1);
    CHECK(memcmp(&style,&saved,sizeof style)==0 && set.entries==saved_set.entries &&
        set.count==saved_set.count);
}

static const rmgui_skin_t *find(const rmgui_skin_set_t *set, unsigned target, unsigned part,
                                unsigned states, unsigned tier)
{
    for (size_t i=0;i<set->count;++i) {
        const rmgui_skin_t *s=&set->entries[i];
        if (s->target==target && s->part==part && s->states==states && s->tier_percent==tier) return s;
    }
    CHECK(!"declaration present");
    return NULL;
}
/* A button face tile at x on sheet, tier and state, padding zeroed in place
 * because same_entries compares whole declarations. */
static void tile(rmgui_skin_t *s, const char *sheet, unsigned tier, unsigned states, int x)
{
    memset(s,0,sizeof *s);
    s->sheet=sheet; s->tier_percent=(uint16_t)tier; s->states=(uint8_t)states;
    s->target=RMGUI_SKIN_TARGET_BUTTON; s->part=RMGUI_SKIN_PART_FACE; s->mode=RMGUI_SKIN_TILE;
    s->source=(rmgui_rect_t){x,0,4,4};
}
/* Encode, decode and compare; report whether any skin rows were needed. */
static int roundtrip_rows(const rmgui_skin_t *entries, size_t count)
{
    rmgui_style_snapshot_t style=*rmgui_style_builtin(), out;
    rmgui_skin_set_t set={entries,count}, back;
    char error[256];
    size_t n=rmgui_style_encode_with_assets_kdl(&style,NULL,&set,encoded,sizeof encoded);
    CHECK(n>0 && strncmp(encoded,"schema 4\n",9)==0);
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,NULL,&out,NULL,again,256,
        again_names,sizeof again_names,&back,error,sizeof error)==0);
    CHECK(back.count==count && same_entries(entries,back.entries,count));
    return strstr(encoded,"\n    skin ")!=NULL;
}
/* Schema 4: one object per target and part, one row per state and one
 * source position per sheet, sizes and insets scaled from the first sheet
 * unless listed per sheet, tints per state, and skin rows for the rest. */
static void schema4(void)
{
    static const char doc[]=
      "schema 4\nskins {\n"
      "    sheets { a tier=100; b tier=150; c tier=200; w tier=100; }\n"
      "    button {\n"
      "        face {\n"
      "            sheets a b c\n"
      "            draw nine-patch tile-edges\n"
      "            size 10 8\n"
      "            insets 3\n"
      "            tint accent\n"
      "            tints { hover none; pressed+inactive ramp panel accent; }\n"
      "            normal 0 0  1 1  2 2\n"
      "            hover 3 3  4 4  5 5\n"
      "            pressed+inactive 6 6  7 7  8 8\n"
      "        }\n"
      "        face { sheets a b c; draw tile; size 4 4  6 6  9 9; disabled 10 0  11 0  12 0; }\n"
      "    }\n"
      "    window { body { sheets w; draw nine-patch; size 8 8; insets 1 2 3 4; tint 1 2 3 4;"
      " normal 20 20; inactive 30 30; } }\n"
      "    dropdown { face { sheets a c; draw dropdown-patch skip-center; size 20 10;"
      " insets 2 1 6 1  4 2 12 2; default 40 0  50 0; } }\n"
      "    skin panel face normal sheet=a tier=100 { source 0 0 1 1; mode tile; }\n"
      "}\n";
    rmgui_style_snapshot_t a, b;
    rmgui_skin_set_t set, out;
    const rmgui_skin_t *s;
    rmgui_skin_t irregular[13];
    char error[256], tight[10];
    size_t n, i;
    CHECK(decode(doc,&a,&set,256,error)==0 && set.count==17);
    s=find(&set,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,0,150);
    CHECK(strcmp(s->sheet,"b")==0 && s->source.x==1 && s->source.w==15 && s->source.h==12);
    CHECK(s->left==5 && s->top==5 && s->right==5 && s->bottom==5 && s->tile_edges && !s->skip_center);
    CHECK(s->mode==RMGUI_SKIN_NINE_PATCH && s->tint_kind==RMGUI_SKIN_TINT_ROLE && s->tint_role==RMGUI_STYLE_ROLE_ACCENT);
    s=find(&set,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,0,200);
    CHECK(s->source.w==20 && s->source.h==16 && s->left==6);
    CHECK(find(&set,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,RMGUI_STYLE_STATE_HOVER,100)->tint_kind==RMGUI_SKIN_TINT_NONE);
    s=find(&set,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,RMGUI_STYLE_STATE_PRESSED|RMGUI_STYLE_STATE_INACTIVE,200);
    CHECK(s->source.x==8 && s->tint_kind==RMGUI_SKIN_TINT_ROLE_RAMP && s->tint_role==RMGUI_STYLE_ROLE_ACCENT && s->tint.r==RMGUI_STYLE_ROLE_PANEL);
    s=find(&set,RMGUI_SKIN_TARGET_BUTTON,RMGUI_SKIN_PART_FACE,RMGUI_STYLE_STATE_DISABLED,150);
    CHECK(s->mode==RMGUI_SKIN_TILE && s->source.x==11 && s->source.w==6 && s->tint_kind==RMGUI_SKIN_TINT_NONE);
    s=find(&set,RMGUI_SKIN_TARGET_WINDOW,RMGUI_SKIN_PART_BODY,RMGUI_STYLE_STATE_INACTIVE,100);
    CHECK(strcmp(s->sheet,"w")==0 && s->source.x==30 && s->source.w==8 && s->left==1 && s->top==2 && s->right==3 && s->bottom==4);
    CHECK(s->tint_kind==RMGUI_SKIN_TINT_LITERAL && s->tint.r==1 && s->tint.a==4);
    s=find(&set,RMGUI_SKIN_TARGET_DROPDOWN,RMGUI_SKIN_PART_FACE,RMGUI_STYLE_STATE_DEFAULT,200);
    CHECK(strcmp(s->sheet,"c")==0 && s->source.x==50 && s->source.w==40 && s->source.h==20);
    CHECK(s->mode==RMGUI_SKIN_DROPDOWN_PATCH && s->skip_center && s->left==4 && s->right==12);
    find(&set,RMGUI_SKIN_TARGET_PANEL,RMGUI_SKIN_PART_FACE,0,100);
    /* Each listed sheet's name is stored once: a, b, c, w and the row's a. */
    CHECK(rmgui_style_decode_with_assets_kdl(doc,sizeof doc-1, 0,NULL,&b,NULL,again,256,
        tight,sizeof tight,&out,error,sizeof error)==0);
    CHECK(rmgui_style_decode_with_assets_kdl(doc,sizeof doc-1, 0,NULL,&b,NULL,again,256,
        tight,sizeof tight-1,&out,error,sizeof error)==-1);
    CHECK(!roundtrip_rows(set.entries,set.count));
    n=strlen(encoded);
    CHECK(decode(encoded,&b,&out,256,error)==0 &&
        rmgui_style_encode_with_assets_kdl(&b,NULL,&out,text,sizeof text)==n && memcmp(text,encoded,n)==0);

    /* A state on fewer sheets is another object; the rest need skin rows. */
    tile(&irregular[0],"a",100,0,0); tile(&irregular[1],"b",150,0,1);
    tile(&irregular[2],"a",100,RMGUI_STYLE_STATE_HOVER,2);
    CHECK(!roundtrip_rows(irregular,3));
    irregular[1].tint_kind=RMGUI_SKIN_TINT_ROLE; irregular[1].tint_role=RMGUI_STYLE_ROLE_TEXT;
    CHECK(roundtrip_rows(irregular,3));
    tile(&irregular[1],"a",200,0,1);
    CHECK(roundtrip_rows(irregular,3));
    tile(&irregular[0],"null",100,0,0); tile(&irregular[1],"null",100,RMGUI_STYLE_STATE_HOVER,1);
    CHECK(!roundtrip_rows(irregular,2) && strstr(encoded,"\"null\" tier=100"));
    {
        static const char *const sheets13[]={"s0","s1","s2","s3","s4","s5","s6","s7","s8","s9","s10","s11","s12"};
        for (i=0;i<13;++i) tile(&irregular[i],sheets13[i],100+(unsigned)i,0,(int)i);
        CHECK(roundtrip_rows(irregular,13));
        CHECK(!roundtrip_rows(irregular,12));
        for (i=0;i<7;++i) {
            irregular[i].mode=RMGUI_SKIN_NINE_PATCH;
            irregular[i].left=(uint16_t)(i%2);
        }
        CHECK(!roundtrip_rows(irregular,6) && strstr(encoded,"insets 0 0 0 0  1 0 0 0"));
        CHECK(roundtrip_rows(irregular,7));
    }

    reject("schema 3\nskins { sheets { a tier=100; } }\n");
    reject("schema 4\nskins { button { face { draw tile; size 1 1; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; normal 0 0 1 1; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; tints { hover none; } normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; insets 0; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile tile-edges; size 1 1; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; normal 0 0; normal 1 1; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; normal 0 0; } face { draw tile; size 1 1; normal 1 1; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { sheets z; draw tile; size 1 1; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; normal 0 0; sheets a; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { size 1 1; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; } } }\n");
    reject("schema 4\nskins { sheets { a; } }\n");
    reject("schema 4\nskins { sheets { a tier=100; a tier=150; } }\n");
    reject("schema 4\nskins { sheets { a tier=49; } }\n");
    reject("schema 4\nskins { sheets { a 1 tier=100; } }\n");
    reject("schema 4\nskins { sheets { a tier=100; b tier=200; } button { face { draw tile; size 1 1 1; normal 0 0 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw nine-patch; size 4 4; insets 1 1; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } buton { face { draw tile; size 1 1; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { shadow { draw tile; size 1 1; normal 0 0; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; normal 0 0; color 1; } } }\n");
    reject("schema 4\nskins { sheets { a tier=100; } button { face { draw tile; size 1 1; normal 0 0; tints { hover { none; } } } } }\n");
}
static void unified_decode(void)
{
    static const char good[] =
        "schema 3\ncolors { background base00; }\n"
        "skins {\n"
        "  skin window title normal sheet=window tier=100 { source 0 0 1 1; mode tile; }\n"
        "  skin button face normal sheet=button tier=100 { source 0 0 1 1; mode tile; }\n"
        "}\nclass custom { width 11; }\n";
    static const struct { const char *input, *diagnostic; } bad[] = {
        { "schema 3\ncolors { background base01; }\nclass custom { width 9; }\n"
          "skins {\n"
          "  skin button face normal sheet=one tier=100 { source 0 0 1 1; mode tile; }\n"
          "  skin button face normal sheet=two tier=100 { source 0 0 1 1; mode tile; }\n"
          "}\n", "duplicate skin tuple" },
        { "schema 3\ncolors { background base01; }\n"
          "skins { skin button face normal sheet=one tier=100 { source 0 0 1 1; mode tile; } }\n"
          "class custom { width 9; width 65; }\n", "invalid extension value" }
    };
    static const rmgui_style_ext_property_t width = {"width", RMGUI_STYLE_EXT_INT, 0, 64, NULL, 0};
    static const rmgui_style_ext_value_t initial = {RMGUI_STYLE_EXT_INT, 4, {0,0,0,0}, NULL};
    rmgui_style_ext_class_t classes[1], work_classes[1], saved_classes[1];
    rmgui_style_ext_slot_t slots[1], work_slots[1], saved_slots[1];
    rmgui_style_ext_t ext, ext_work, saved_ext;
    rmgui_style_snapshot_t style, saved_style;
    rmgui_style_palette_t palette;
    rmgui_style_palette_refs_t refs, saved_refs;
    rmgui_skin_t entries[2], work_entries[2], saved_entries[2];
    rmgui_skin_set_t set, saved_set;
    char sheet_names[14], work_names[14], saved_names[14], error[256];
    const rmgui_style_kdl_skin_storage_t dst = {entries, 2, sheet_names, sizeof sheet_names};
    const rmgui_style_kdl_skin_storage_t work = {work_entries, 2, work_names, sizeof work_names};
    size_t class_id;

    CHECK(rmgui_style_ext_init(&ext, classes, 1, slots, 1) == 0);
    CHECK(rmgui_style_ext_init(&ext_work, work_classes, 1, work_slots, 1) == 0);
    CHECK(rmgui_style_ext_register(&ext, "custom", &width, &initial, 1, &class_id) == 0);
    CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_GRUVBOX_DARK, &palette) == 0);
    CHECK(rmgui_style_decode_with_assets_and_ext_kdl(good, sizeof good - 1, 0, &palette,
        &style, &refs, &dst, &work, &set, &ext, &ext_work, error, sizeof error) == 0);
    CHECK(memcmp(&style.colors.background, &palette.base[0], sizeof palette.base[0]) == 0);
    CHECK(refs.roles[0].kind == RMGUI_STYLE_PALETTE_SLOT && refs.roles[0].slot == 0);
    CHECK(set.entries == entries && set.count == 2);
    CHECK(entries[0].target == RMGUI_SKIN_TARGET_BUTTON && entries[0].sheet == sheet_names + 7);
    CHECK(entries[1].target == RMGUI_SKIN_TARGET_WINDOW && entries[1].sheet == sheet_names);
    CHECK(strcmp(entries[0].sheet, "button") == 0 && strcmp(entries[1].sheet, "window") == 0);
    CHECK(ext.class_count == 1 && ext.property_count == 1 && slots[0].values[0].integer == 11);
    saved_style = style;
    saved_refs = refs;
    saved_set = set;
    saved_ext = ext;
    memcpy(saved_entries, entries, sizeof entries);
    memcpy(saved_names, sheet_names, sizeof sheet_names);
    memcpy(saved_classes, classes, sizeof classes);
    memcpy(saved_slots, slots, sizeof slots);
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        CHECK(rmgui_style_decode_with_assets_and_ext_kdl(bad[i].input, strlen(bad[i].input), 0,
            &palette, &style, &refs, &dst, &work, &set, &ext, &ext_work, error, sizeof error) == -1);
        CHECK(strstr(error, bad[i].diagnostic) != NULL);
        CHECK(memcmp(&style, &saved_style, sizeof style) == 0);
        CHECK(memcmp(&refs, &saved_refs, sizeof refs) == 0);
        CHECK(set.entries == saved_set.entries && set.count == saved_set.count);
        CHECK(memcmp(entries, saved_entries, sizeof entries) == 0);
        CHECK(memcmp(sheet_names, saved_names, sizeof sheet_names) == 0);
        CHECK(ext.class_count == saved_ext.class_count && ext.property_count == saved_ext.property_count);
        CHECK(memcmp(classes, saved_classes, sizeof classes) == 0);
        CHECK(memcmp(slots, saved_slots, sizeof slots) == 0);
    }
}

int main(int argc, char **argv)
{
    schema(); limits(); versions(); skins(); grammar_matrix(); caller_storage(); sheet_name_storage();
    schema4();
    unified_decode();
    if(argc==2 && strcmp(argv[1],"--digest")==0) {
        rmgui_style_snapshot_t snapshot;
        rmgui_skin_set_t set;
        char error[256];
        size_t i,n;
        uint32_t hash=2166136261u;
        capacity_document(256,0);
        CHECK(decode(text,&snapshot,&set,256,error)==0);
        n=rmgui_style_encode_with_assets_kdl(&snapshot,NULL,&set,encoded,sizeof encoded);
        CHECK(n>0 && n<sizeof encoded && n==strlen(encoded));
        for(i=0;i<n;++i) hash=(hash^(unsigned char)encoded[i])*16777619u;
        printf("digest=%08x\n",(unsigned)hash);
    } else puts("style assets: ok");
    return 0;
}
