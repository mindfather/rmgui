#include <rmgui/style_kdl.h>
#include <rmgui/style_palette.h>
#include <rmgui/skin.h>
#include <rmgui/style_schema.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"style_palette:%d: %s\n",__LINE__,#x); exit(1); } } while (0)
static char text[65537], encoded[65537];
static int eq(rmgui_color_t a,rmgui_color_t b) { return memcmp(&a,&b,sizeof a)==0; }
static const rmgui_style_field_t *field(rmgui_style_section_t section, const char *name)
{
    size_t i,n;
    const rmgui_style_field_t *rows=rmgui_style_schema_section_fields(section,&n);
    for(i=0;i<n;++i) if(strcmp(rmgui_style_field_name(&rows[i]),name)==0) return &rows[i];
    return NULL;
}
static size_t palette_text(const char *extra, unsigned count)
{
    size_t n=(size_t)snprintf(text,sizeof text,"palette {\n");
    unsigned i;
    for(i=0;i<count;++i) n+=(size_t)snprintf(text+n,sizeof text-n,"base%02x \"#%02x0203%02x\"\n",i,i+1,i+16);
    n+=(size_t)snprintf(text+n,sizeof text-n,"%s\n}\nschema 3\n",extra);
    return n;
}
static void reject(const char *input)
{
    rmgui_style_palette_t p,before;
    char error[256];
    memset(&p,0xa5,sizeof p); before=p;
    CHECK(rmgui_style_palette_decode_kdl(input,strlen(input), 0,&p,error,sizeof error)==-1);
    CHECK(memcmp(&p,&before,sizeof p)==0); CHECK(error[0]);
}
static void palette_codec(void)
{
    rmgui_style_palette_t p,q;
    size_t n=palette_text("roles { panel 0x5b 0o134 9_3 9.4e1; text #\"#aabbccdd\"#; }\n"
                          "syntax { keyword \"\"\"\n  #123456\n  \"\"\"; }",16);
    char error[256],tiny[5];
    CHECK(rmgui_style_palette_decode_kdl(text,n, 0,&p,error,sizeof error)==0);
    CHECK(p.base[0].r==1 && p.base[15].r==16 && p.base[15].a==31);
    CHECK(p.roles.panel.r==91 && p.roles.text.a==221 && p.syntax[1].a==255);
    CHECK(p.role_mask==((1u<<RMGUI_STYLE_ROLE_PANEL)|(1u<<RMGUI_STYLE_ROLE_TEXT)));
    CHECK(p.syntax_mask==(1u<<RMGUI_STYLE_SYNTAX_KEYWORD));
    n=rmgui_style_palette_encode_kdl(&p,encoded,sizeof encoded);
    CHECK(n==strlen(encoded) && n>0 && strncmp(encoded,"schema 3\n",9)==0);
    CHECK(rmgui_style_palette_encode_kdl(&p,NULL,0)==n);
    CHECK(rmgui_style_palette_encode_kdl(&p,tiny,sizeof tiny)==n && tiny[4]==0);
    CHECK(rmgui_style_palette_decode_kdl(encoded,n, 0,&q,error,sizeof error)==0);
    CHECK(memcmp(p.base,q.base,sizeof p.base)==0 && p.role_mask==q.role_mask && p.syntax_mask==q.syntax_mask);
    CHECK(eq(p.roles.panel,q.roles.panel) && eq(p.roles.text,q.roles.text) && eq(p.syntax[1],q.syntax[1]));
    palette_text("base00 1 2 3 4",16); reject(text);
    palette_text("",15); reject(text);
    palette_text("base10 1 2 3 4",16); reject(text);
    palette_text("roles { mystery 1 2 3 4; }",16); reject(text);
    palette_text("roles { panel base01; }",16); reject(text);
    palette_text("roles { panel 1 2 3 4; panel 5 6 7 8; }",16); reject(text);
    palette_text("roles {}; roles {}",16); reject(text);
    palette_text("syntax { plain 1 2 3 4; }",16); reject(text);
    palette_text("syntax { keyword 1 2 3 4; keyword 1 2 3 4; }",16); reject(text);
    palette_text("syntax {}; syntax {}",16); reject(text);
    palette_text("roles { panel \"#xyzxyz\"; }",16); reject(text);
    palette_text("roles { panel \"#12345\"; }",16); reject(text);
    palette_text("roles { panel 256 0 0 255; }",16); reject(text);
    palette_text("roles { panel -1 0 0 255; }",16); reject(text);
    palette_text("roles { panel 0 0 0; }",16); reject(text);
    palette_text("roles { panel 1.5 0 0 255; }",16); reject(text);
    palette_text("",16); strcat(text,"palette {}\n"); reject(text);
    reject("schema 2\npalette {}\n"); reject("schema 4\npalette {}\n");
    reject("schema 3\nscheme default\npalette {}\n");
    reject("palette {}\n"); reject("schema 3\npalette x {}\n");
    CHECK(rmgui_style_palette_decode_kdl(NULL,0, 0,&p,NULL,0)==-1);
    CHECK(rmgui_style_palette_decode_kdl("schema 3",8, 0,NULL,NULL,0)==-1);
    p.role_mask=0x8000; CHECK(rmgui_style_palette_encode_kdl(&p,encoded,sizeof encoded)==0);
}
static void builtin_overlays(void)
{
    unsigned s,i;
    static const char *const slots[]={
      "090b10" "1e2530" "2b3543" "4c5669" "748497" "e7ebf0" "abb5c2" "e7ebf0" "e0a3dc" "b7a4f7" "5fcfc8" "8fd6a8" "5fcfc8" "419fce" "9ab8ff" "e0a3dc",
      "282828" "32302f" "3c3836" "665c54" "7c6f64" "ebdbb2" "a89984" "ebdbb2" "fb4934" "d79921" "fabd2f" "b8bb26" "8ec07c" "83a598" "d3869b" "d79921",
      "fbf1c7" "f2e5bc" "ebdbb2" "bdae93" "928374" "3c3836" "665c54" "3c3836" "9d0006" "b57614" "b57614" "79740e" "427b58" "076678" "8f3f71" "b57614",
      "002b36" "073642" "586e75" "657b83" "839496" "93a1a1" "eee8d5" "fdf6e3" "cb4b16" "cb4b16" "b58900" "859900" "2aa198" "268bd2" "6c71c4" "6c71c4",
      "fdf6e3" "eee8d5" "93a1a1" "839496" "657b83" "586e75" "073642" "002b36" "cb4b16" "cb4b16" "b58900" "859900" "2aa198" "268bd2" "6c71c4" "6c71c4",
      "1a1b26" "16161e" "292e42" "414868" "545c7e" "c0caf5" "a9b1d6" "c0caf5" "ff9e64" "ff9e64" "2ac3de" "9ece6a" "7dcfff" "7aa2f7" "9d7cd8" "ff9e64",
      "2e3440" "3b4252" "434c5e" "4c566a" "d8dee9" "eceff4" "eceff4" "88c0d0" "81a1c1" "b48ead" "a3be8c" "a3be8c" "88c0d0" "81a1c1" "b48ead" "5e81ac",
      "282a36" "44475a" "6272a4" "6272a4" "6272a4" "f8f8f2" "f8f8f2" "f8f8f2" "ff79c6" "ffb86c" "f1fa8c" "50fa7b" "8be9fd" "bd93f9" "ff79c6" "ffb86c",
      "1e1e2e" "181825" "313244" "585b70" "6c7086" "cdd6f4" "a6adc8" "cdd6f4" "f5e0dc" "fab387" "f9e2af" "a6e3a1" "b4befe" "89b4fa" "cba6f7" "f5e0dc",
      "eff1f5" "e6e9ef" "dce0e8" "acb0be" "8c8fa1" "4c4f69" "5c5f77" "4c4f69" "dc8a78" "fe640b" "df8e1d" "40a02b" "1e66f5" "1e66f5" "8839ef" "dc8a78",
      "ffffff" "ececec" "c7c7c7" "bfbfbf" "9e9e9e" "202020" "686868" "202020" "64b4ec" "64b4ec" "3a75d4" "64b4ec" "3a75d4" "64b4ec" "64b4ec" "3a75d4",
      "ffffff" "efefef" "d5dadb" "8fa3aa" "a7b5ba" "202020" "3f6675" "202020" "137b91" "d7f589" "107990" "30783c" "107990" "137b91" "137b91" "107990"
    };
    for(s=0;s<RMGUI_STYLE_SCHEME_COUNT;++s) {
        rmgui_style_palette_t p;
        rmgui_style_snapshot_t snapshot=*rmgui_style_builtin();
        rmgui_color_t a,b;
        CHECK(rmgui_style_palette_builtin((rmgui_style_scheme_t)s,&p)==0);
        CHECK(p.role_mask==0x7ff && p.syntax_mask==0x1fe);
        for(i=0;i<16;++i) {
            unsigned rgb;
            CHECK(sscanf(slots[s]+i*6,"%6x",&rgb)==1);
            CHECK(((unsigned)p.base[i].r<<16 | (unsigned)p.base[i].g<<8 | p.base[i].b)==rgb && p.base[i].a==255);
        }
        CHECK(rmgui_style_scheme_apply(&snapshot,(rmgui_style_scheme_t)s)==0);
        CHECK(memcmp(&p.roles,&snapshot.colors,sizeof p.roles)==0);
        for(i=0;i<RMGUI_STYLE_SYNTAX_COUNT;++i) {
            CHECK(rmgui_style_palette_syntax(&p,(rmgui_style_syntax_t)i,&a)==0);
            CHECK(rmgui_style_scheme_syntax((rmgui_style_scheme_t)s,(rmgui_style_syntax_t)i,&b)==0);
            CHECK(eq(a,b));
        }
    }
}
static void bindings(void)
{
    const char *interface="colors { background base00; panel role-panel; accent base0d; focus 7 8 9 10; }\nbutton { background panel; }\nschema 3\n";
    rmgui_style_snapshot_t a,b,before;
    rmgui_style_palette_t p,q;
    rmgui_style_palette_refs_t refs,again,bad;
    rmgui_color_t color;
    char error[256];
    size_t n;
    unsigned i;
    CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_GRUVBOX_DARK,&p)==0);
    CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_DRACULA,&q)==0);
    p.base[0]=(rmgui_color_t){1,2,3,4}; p.roles.background=(rmgui_color_t){201,202,203,204};
    p.base[1]=(rmgui_color_t){5,6,7,8}; p.roles.panel=(rmgui_color_t){91,92,93,94};
    n=rmgui_style_palette_encode_kdl(&p,text,sizeof text);
    CHECK(rmgui_style_palette_decode_kdl(text,n, 0,&p,error,sizeof error)==0);
    n=rmgui_style_palette_encode_kdl(&q,text,sizeof text);
    CHECK(rmgui_style_palette_decode_kdl(text,n, 0,&q,error,sizeof error)==0);
    CHECK(rmgui_style_decode_with_assets_kdl(interface,strlen(interface), 0,&p,&a,&refs,NULL,0,NULL,0,NULL,error,sizeof error)==0);
    CHECK(eq(a.colors.background,p.base[0]) && eq(a.colors.panel,p.roles.panel));
    CHECK(eq(a.colors.accent,p.base[13]) && a.colors.focus.a==10);
    CHECK(refs.roles[0].kind==RMGUI_STYLE_PALETTE_SLOT && refs.roles[1].kind==RMGUI_STYLE_PALETTE_ROLE);
    CHECK(refs.roles[9].slot==13 && refs.roles[10].kind==RMGUI_STYLE_PALETTE_LITERAL);
    CHECK(rmgui_style_field_reference(&a,field(RMGUI_STYLE_SECTION_BUTTON,"background"))!=NULL);
    b=a; CHECK(rmgui_style_palette_apply(&b,&q,&refs)==0);
    CHECK(eq(b.colors.background,q.base[0]) && eq(b.colors.panel,q.roles.panel) && eq(b.colors.focus,a.colors.focus));
    CHECK(memcmp(a.token_ref,b.token_ref,sizeof a.token_ref)==0 && memcmp(&a.button,&b.button,sizeof a.button)==0);
    n=rmgui_style_encode_with_assets_kdl(&a,&refs,NULL,encoded,sizeof encoded);
    CHECK(n && strstr(encoded,"background base00") && strstr(encoded,"panel role-panel") && strstr(encoded,"accent base0d"));
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,&p,&b,&again,NULL,0,NULL,0,NULL,error,sizeof error)==0);
    CHECK(memcmp(&refs,&again,sizeof refs)==0 && memcmp(&a,&b,sizeof a)==0);
    CHECK(rmgui_style_decode_with_assets_kdl(encoded,n, 0,&q,&b,&again,NULL,0,NULL,0,NULL,error,sizeof error)==0);
    CHECK(eq(b.colors.background,q.base[0]) && eq(b.colors.panel,q.roles.panel) && memcmp(&refs,&again,sizeof refs)==0);
    before=b;
    for(i=0;i<4;++i) {
        bad=refs;
        if(i==0) bad.roles[0].kind=3;
        if(i==1) bad.roles[0].slot=16;
        if(i==2) bad.roles[1].slot=1;
        if(i==3) { bad.roles[0].kind=RMGUI_STYLE_PALETTE_LITERAL; bad.roles[0].slot=1; }
        CHECK(rmgui_style_palette_apply(&b,&p,&bad)==-1 && memcmp(&b,&before,sizeof b)==0);
        CHECK(rmgui_style_encode_with_assets_kdl(&b,&bad,NULL,encoded,sizeof encoded)==0);
    }
    q.role_mask=0x8000; CHECK(rmgui_style_palette_apply(&b,&q,&refs)==-1 && memcmp(&b,&before,sizeof b)==0);
    q=p; q.syntax_mask=1; color=(rmgui_color_t){1,2,3,4};
    CHECK(rmgui_style_palette_syntax(&q,RMGUI_STYLE_SYNTAX_PLAIN,&color)==-1 && color.r==1);
    q=p; q.role_mask=0; q.syntax_mask=0;
    CHECK(rmgui_style_palette_apply(&b,&q,&refs)==0 && eq(b.colors.panel,q.base[1]));
    CHECK(rmgui_style_palette_syntax(&q,RMGUI_STYLE_SYNTAX_PLAIN,&color)==0 && eq(color,q.base[5]));
    CHECK(rmgui_style_palette_syntax(&q,RMGUI_STYLE_SYNTAX_KEYWORD,&color)==0 && eq(color,q.base[14]));
    CHECK(rmgui_style_palette_syntax(&q,RMGUI_STYLE_SYNTAX_COUNT,&color)==-1);
    CHECK(rmgui_style_palette_apply(NULL,&p,&refs)==-1 && rmgui_style_palette_apply(&b,NULL,&refs)==-1 && rmgui_style_palette_apply(&b,&p,NULL)==-1);
    CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_COUNT,&q)==-1 && rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_DEFAULT,NULL)==-1);
    CHECK(rmgui_style_decode_kdl(interface,strlen(interface), 0,&b,error,sizeof error)==-1 && strstr(error,"rmgui_style_decode_with_assets_kdl"));
}
static void fallback_and_failures(void)
{
    static const char *const roles[]={"background","panel","raised","hover","pressed","text","text-muted","border","border-strong","accent","focus"};
    static const unsigned slots[]={0,1,2,2,1,5,4,3,4,13,12};
    static const unsigned syntax[]={5,14,10,13,11,9,3,15,5};
    static const char *const bad_text[]={
        "schema 2\ncolors { background base00; }\n",
        "schema 2\ncolors { panel role-panel; }\n",
        "schema 3\ncolors { panel role-background; }\n",
        "schema 3\ncolors { panel role-unknown; }\n",
        "schema 3\ncolors { panel base10; }\n",
        "schema 3\ncolors { panel base0g; }\n",
        "schema 3\ncolors { panel base0A; }\n"
    };
    rmgui_style_palette_t p;
    rmgui_style_palette_refs_t refs,refs_before;
    rmgui_style_snapshot_t a,before;
    rmgui_skin_set_t set,set_before;
    rmgui_color_t color;
    char error[256];
    size_t i,n=0;
    CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_DEFAULT,&p)==0);
    p.role_mask=0; p.syntax_mask=0;
    for(i=0;i<16;++i) p.base[i]=(rmgui_color_t){(uint8_t)i,2,3,(uint8_t)(100+i)};
    a=*rmgui_style_builtin();
    memset(&refs,0,sizeof refs);
    for(i=0;i<RMGUI_STYLE_ROLE_COUNT;++i) refs.roles[i].kind=RMGUI_STYLE_PALETTE_ROLE;
    CHECK(rmgui_style_palette_apply(&a,&p,&refs)==0);
    for(i=0;i<RMGUI_STYLE_ROLE_COUNT;++i)
        CHECK(eq(rmgui_style_field_color(&a,field(RMGUI_STYLE_SECTION_COLORS,roles[i])),p.base[slots[i]]));
    for(i=0;i<RMGUI_STYLE_SYNTAX_COUNT;++i) {
        CHECK(rmgui_style_palette_syntax(&p,(rmgui_style_syntax_t)i,&color)==0 && eq(color,p.base[syntax[i]]));
    }
    p.roles.text=(rmgui_color_t){91,92,93,94}; p.role_mask=1u<<RMGUI_STYLE_ROLE_TEXT;
    CHECK(rmgui_style_palette_syntax(&p,RMGUI_STYLE_SYNTAX_PLAIN,&color)==0 && eq(color,p.roles.text));
    before=a; refs_before=refs; set=(rmgui_skin_set_t){NULL,17}; set_before=set;
    for(i=0;i<sizeof bad_text/sizeof bad_text[0];++i) {
        CHECK(rmgui_style_decode_with_assets_kdl(bad_text[i],strlen(bad_text[i]), 0,&p,&a,&refs,NULL,0,NULL,0,&set,error,sizeof error)==-1);
        CHECK(memcmp(&a,&before,sizeof a)==0 && memcmp(&refs,&refs_before,sizeof refs)==0 && set.count==set_before.count && set.entries==set_before.entries);
    }
    CHECK(rmgui_style_decode_with_assets_kdl("schema 3\n",9, 0,&p,&a,NULL,NULL,0,NULL,0,NULL,error,sizeof error)==-1);
    CHECK(memcmp(&a,&before,sizeof a)==0);
    n=(size_t)snprintf(text,sizeof text,"scheme gruvbox-dark\ncolors { panel base01; raised panel; }\nschema 3\n");
    CHECK(rmgui_style_decode_with_assets_kdl(text,n, 0,&p,&a,&refs,NULL,0,NULL,0,NULL,error,sizeof error)==0);
    CHECK(eq(a.colors.panel,p.base[1]) && eq(a.colors.raised,p.base[1]));
    CHECK(refs.roles[RMGUI_STYLE_ROLE_RAISED].kind==RMGUI_STYLE_PALETTE_LITERAL && a.scheme==RMGUI_STYLE_SCHEME_DEFAULT);
}
int main(int argc, char **argv)
{
    palette_codec(); builtin_overlays(); bindings(); fallback_and_failures();
    if(argc==2 && strcmp(argv[1],"--digest")==0) {
        rmgui_style_palette_t palette;
        uint32_t hash=2166136261u;
        unsigned scheme;
        size_t i,n;
        for(scheme=0;scheme<RMGUI_STYLE_SCHEME_COUNT;++scheme) {
            CHECK(rmgui_style_palette_builtin((rmgui_style_scheme_t)scheme,&palette)==0);
            n=rmgui_style_palette_encode_kdl(&palette,encoded,sizeof encoded);
            CHECK(n>0 && n<sizeof encoded && n==strlen(encoded));
            for(i=0;i<n;++i) hash=(hash^(unsigned char)encoded[i])*16777619u;
        }
        printf("digest=%08x\n",(unsigned)hash);
    } else puts("style palette: ok");
    return 0;
}
