#include "gui_compare_fixture.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static size_t checks,failures;
static void assertion(int condition, const char *name)
{
    ++checks;
    if (!condition) { ++failures; fprintf(stderr,"FAIL gui compare fixture: %s\n",name); }
}

/* Independent fixed external census, not queried expected values. */
static const struct {
    gui_fixture_scene scene;
    gui_fixture_epoch epoch;
    size_t total,primary,seat,protocol;
} census[]={
    {GUI_FIXTURE_CONTROLS,GUI_FIXTURE_CONTROLS_HOVER,200,110,320,520},
    {GUI_FIXTURE_CONTROLS,GUI_FIXTURE_CONTROLS_EDIT,230,200,530,660},
    {GUI_FIXTURE_DOCUMENT,GUI_FIXTURE_DOCUMENT_SCROLL,100,100,100,300},
    {GUI_FIXTURE_DENSE,GUI_FIXTURE_DENSE_HOVER,80,20,80,160},
    {GUI_FIXTURE_DENSE,GUI_FIXTURE_DENSE_DRAG,240,200,240,480},
    {GUI_FIXTURE_DENSE,GUI_FIXTURE_DENSE_RESIZE,240,200,240,480},
    {GUI_FIXTURE_DENSE,GUI_FIXTURE_DENSE_ANIMATION,600,600,0,0}
};

static int primary_at(gui_fixture_epoch epoch, const gui_fixture_event *e)
{
    unsigned ms=(unsigned)(e->offset_ns/UINT64_C(1000000)%1000);
    switch (epoch) {
    case GUI_FIXTURE_CONTROLS_HOVER:
        return ms==70 || ms==170 || ms==240 || ms==280 || ms==320 ||
            ms==470 || ms==510 || ms==550 || ms==590 || ms==800 || ms==840;
    case GUI_FIXTURE_CONTROLS_EDIT: return e->kind==GUI_FIXTURE_KEYTAP;
    case GUI_FIXTURE_DENSE_HOVER: return ms==40 || ms==540;
    case GUI_FIXTURE_DENSE_DRAG: case GUI_FIXTURE_DENSE_RESIZE:
        return ms>=40 && ms<=420 && e->kind==GUI_FIXTURE_MOVE;
    case GUI_FIXTURE_DOCUMENT_SCROLL: case GUI_FIXTURE_DENSE_ANIMATION: return 1;
    case GUI_FIXTURE_IDLE: return 0;
    }
    return 0;
}

static void trace_tests(void)
{
    size_t all=0,scored=0;
    for (size_t c=0;c<sizeof census/sizeof census[0];++c) {
        size_t total=0,primary=0,ordinal=0,seat=0,protocol=0;
        unsigned char seen[600]={0},keys[GUI_FIXTURE_KEY_SHIFT+1]={0};
        int held=0,shift=0,x=0,y=0;
        uint64_t previous=0;
        gui_fixture_scene scene=census[c].scene;
        gui_fixture_epoch epoch=census[c].epoch;
        assertion(gui_fixture_epoch_counts(scene,epoch,&total,&primary)==GUI_FIXTURE_OK,
            "valid ACTIVE epoch");
        assertion(total==census[c].total && primary==census[c].primary,"external census");
        for (size_t i=0;i<total;++i) {
            gui_fixture_event e;
            if (gui_fixture_event_at(scene,epoch,i,&e)!=GUI_FIXTURE_OK) {
                assertion(0,"all scheduled IDs expand");
                continue;
            }
            assertion(e.scene==scene && e.epoch==epoch && e.index==i,"event identity");
            assertion(e.offset_ns<UINT64_C(10000000000) &&
                (i==0 || e.offset_ns>previous),"bounded strictly monotonic offsets");
            previous=e.offset_ns;
            assertion((e.role==GUI_FIXTURE_PRIMARY)==primary_at(epoch,&e),
                "fixed prospective role, including semantic-only releases/blanks");
            if (e.role==GUI_FIXTURE_PRIMARY) {
                assertion(e.primary_ordinal==ordinal && e.primary_ordinal<primary,
                    "contiguous unique primary ordinal");
                if (e.primary_ordinal<sizeof seen) {
                    assertion(!seen[e.primary_ordinal],"no duplicate primary");
                    seen[e.primary_ordinal]=1;
                }
                ++ordinal;
            } else assertion(e.primary_ordinal==SIZE_MAX,"no routing primary ordinal");
            if (e.kind==GUI_FIXTURE_MOVE) {
                assertion(e.input.pointer.held_left==held,"MOVE preserves hold intent");
                x=e.input.pointer.x; y=e.input.pointer.y;
                if (x==1170 && y==12)
                    assertion(e.role==GUI_FIXTURE_ROUTING_ONLY,"blank is never primary");
            } else if (e.kind==GUI_FIXTURE_PRESS || e.kind==GUI_FIXTURE_RELEASE) {
                assertion(e.input.pointer.x==x && e.input.pointer.y==y,
                    "button uses current pointer, no hidden warp");
                assertion(e.input.pointer.held_left==held,"button pre-transition intent");
            } else if (e.kind==GUI_FIXTURE_WHEEL) {
                assertion(e.input.wheel.notches==(i<50?1:-1) &&
                    e.input.wheel.wire_q8==2560*e.input.wheel.notches,
                    "one discrete physical notch, exact wire units");
                assertion(e.offset_ns==(50+99*i)*UINT64_C(1000000),"wheel deadlines");
            } else if (e.kind==GUI_FIXTURE_TICK) {
                assertion(e.input.tick==i+1,"all tick identities, no skipped steps");
                assertion(e.offset_ns==i*UINT64_C(1000000000)/60,"absolute tick schedule");
            }
            size_t actions=0;
            assertion(gui_fixture_action_count(scene,epoch,i,&actions)==GUI_FIXTURE_OK &&
                actions>0 && actions<=6,"bounded real transaction expansion");
            for (size_t a=0;a<actions;++a) {
                gui_fixture_action action;
                if (gui_fixture_action_at(scene,epoch,i,a,&action)!=GUI_FIXTURE_OK) {
                    assertion(0,"all actions expand"); continue;
                }
                switch (action.kind) {
                case GUI_FIXTURE_ACTION_MOVE:
                    ++seat; protocol+=2;
                    assertion(action.input.move.x==x && action.input.move.y==y,
                        "pointer action is frozen intent");
                    break;
                case GUI_FIXTURE_ACTION_BUTTON:
                    ++seat; protocol+=2;
                    assertion(action.input.button_down!=held,"paired left button transition");
                    held=action.input.button_down;
                    break;
                case GUI_FIXTURE_ACTION_KEY: {
                    ++seat; ++protocol;
                    gui_fixture_key key=action.input.key.key;
                    assertion((unsigned)key<=GUI_FIXTURE_KEY_SHIFT,"bounded US key intent");
                    if ((unsigned)key<=GUI_FIXTURE_KEY_SHIFT) {
                        assertion(keys[key]!=action.input.key.down,"paired key down/up, no repeats");
                        if (key!=GUI_FIXTURE_KEY_SHIFT)
                            assertion(shift==e.input.keytap.shift,"key receives explicit shift intent");
                        keys[key]=(unsigned char)action.input.key.down;
                    }
                    break;
                }
                case GUI_FIXTURE_ACTION_MODIFIERS:
                    ++protocol;
                    assertion(action.input.depressed_shift!=shift,"paired modifier transition");
                    shift=action.input.depressed_shift;
                    assertion(shift==keys[GUI_FIXTURE_KEY_SHIFT],"physical shift precedes modifiers");
                    break;
                case GUI_FIXTURE_ACTION_WHEEL:
                    ++seat; protocol+=3;
                    assertion(action.input.wheel.notches==e.input.wheel.notches &&
                        action.input.wheel.wire_q8==e.input.wheel.wire_q8,"single wheel transaction");
                    break;
                case GUI_FIXTURE_ACTION_TICK:
                    assertion(action.input.tick==e.input.tick,"native tick is not seat input");
                    break;
                }
            }
            assertion(!shift,"every tap releases depressed modifiers");
            for (size_t k=0;k<sizeof keys;++k)
                assertion(!keys[k],"every tap releases all keys");
        }
        assertion(!held && !shift,"epoch ends without held input");
        assertion(ordinal==primary,"all fixed primary obligations retained");
        for (size_t i=0;i<primary;++i) assertion(seen[i],"complete ordinal set");
        assertion(seat==census[c].seat && protocol==census[c].protocol,
            "mandatory seat/protocol census including modifiers/releases");
        all+=total; scored+=primary;
    }
    assertion(all*2*12*3==121680 && scored*2*12*3==102960 &&
        (all-scored)*2*12*3==18720,"full fixed ACTIVE matrix aggregates");
}

static void motion_tests(void)
{
    for (int resize=0;resize<2;++resize) {
        gui_fixture_epoch epoch=resize?GUI_FIXTURE_DENSE_RESIZE:GUI_FIXTURE_DENSE_DRAG;
        for (size_t cycle=0;cycle<10;++cycle) {
            int last_x=resize?322:64,last_y=resize?240:42;
            int frame_x=24,frame_y=32,width=300,height=210;
            for (size_t j=0;j<20;++j) {
                gui_fixture_event e;
                assertion(gui_fixture_event_at(GUI_FIXTURE_DENSE,epoch,cycle*24+j+2,&e)==
                    GUI_FIXTURE_OK,"held motion expands");
                int dx=e.input.pointer.x-last_x,dy=e.input.pointer.y-last_y;
                assertion(dx==(j<10?8:-8) && dy==(j<10?4:-4),
                    "every primary pose changes both axes, including first inverse");
                if (resize) { width+=dx; height+=dy; }
                else { frame_x+=dx; frame_y+=dy; }
                assertion(width>=220 && height>=160,"motion never clamps at minimum");
                if (j==9) assertion(resize?(width==380 && height==250):
                    (frame_x==104 && frame_y==72),"held apex is reached");
                last_x=e.input.pointer.x; last_y=e.input.pointer.y;
            }
            assertion(frame_x==24 && frame_y==32 && width==300 && height==210,
                "inverse returns geometry without resets or cumulative drift");
        }
    }
}

/* Independent small ASCII selection interpreter: tests the emitted US key
 * transactions, not native toolkit behavior or eligibility. */
static void edit_key(char *text, size_t *caret, size_t *anchor,
    gui_fixture_key key, int shift)
{
    size_t length=strlen(text),lo=*caret<*anchor?*caret:*anchor;
    size_t hi=*caret>*anchor?*caret:*anchor;
    if (key==GUI_FIXTURE_KEY_HOME) *caret=0;
    else if (key==GUI_FIXTURE_KEY_END) *caret=length;
    else if (key==GUI_FIXTURE_KEY_LEFT) {
        if (*caret) --*caret;
    } else {
        char ch=0;
        switch (key) {
        case GUI_FIXTURE_KEY_N: ch='n'; break;
        case GUI_FIXTURE_KEY_O: ch='o'; break;
        case GUI_FIXTURE_KEY_T: ch='t'; break;
        case GUI_FIXTURE_KEY_E: ch='e'; break;
        case GUI_FIXTURE_KEY_SPACE: ch=' '; break;
        case GUI_FIXTURE_KEY_0: ch='0'; break;
        case GUI_FIXTURE_KEY_1: ch='1'; break;
        case GUI_FIXTURE_KEY_2: ch='2'; break;
        case GUI_FIXTURE_KEY_3: ch='3'; break;
        case GUI_FIXTURE_KEY_9: ch='9'; break;
        case GUI_FIXTURE_KEY_BACKSPACE: break;
        default: assertion(0,"only contracted edit US keys"); return;
        }
        if (!ch && lo==hi && lo) --lo;
        size_t insert=ch?1:0;
        if (length-(hi-lo)+insert>=256) {
            assertion(0,"edit model storage bound"); return;
        }
        memmove(text+lo+insert,text+hi,length-hi+1);
        if (ch) text[lo]=ch;
        *caret=lo+insert;
    }
    if (!shift) *anchor=*caret;
}

static void edit_intent_tests(void)
{
    static const unsigned offsets_ms[]={
        0,20,40,80,120,160,180,200,220,240,260,280,300,320,360,380,400,
        500,540,640,760,800,840
    };
    gui_fixture_point pointer=gui_fixture_common_data()->idle_pointer;
    char text[256]="note 0123";
    size_t caret=0,anchor=0,phases=0,moves=0,primary=0;
    int shift=0;
    for (size_t i=0;i<230;++i) {
        gui_fixture_event e;
        size_t actions;
        if (gui_fixture_event_at(GUI_FIXTURE_CONTROLS,GUI_FIXTURE_CONTROLS_EDIT,i,&e)!=
            GUI_FIXTURE_OK || gui_fixture_action_count(GUI_FIXTURE_CONTROLS,
                GUI_FIXTURE_CONTROLS_EDIT,i,&actions)!=GUI_FIXTURE_OK) {
            assertion(0,"edit intent expands"); return;
        }
        size_t step=i%23;
        assertion(e.offset_ns==(1000*(i/23)+offsets_ms[step])*UINT64_C(1000000),
            "edit event deadlines are unchanged");
        if (step<3) {
            gui_fixture_event_kind kind=step==0?GUI_FIXTURE_MOVE:
                (step==1?GUI_FIXTURE_PRESS:GUI_FIXTURE_RELEASE);
            assertion(e.kind==kind && e.input.pointer.held_left==(step==2),
                "edit cycle starts with an unheld move and paired button transitions");
            assertion(e.role==GUI_FIXTURE_ROUTING_ONLY && e.primary_ordinal==SIZE_MAX,
                "edit pointer triplet remains routing-only");
            if (!step) {
                assertion(e.input.pointer.x!=pointer.x || e.input.pointer.y!=pointer.y,
                    "every edit cycle-start move changes the current pointer position");
                pointer=(gui_fixture_point){e.input.pointer.x,e.input.pointer.y};
                ++moves;
            } else assertion(e.input.pointer.x==pointer.x && e.input.pointer.y==pointer.y,
                "edit press and release use the cycle-start move position");
        } else {
            assertion(e.kind==GUI_FIXTURE_KEYTAP && e.role==GUI_FIXTURE_PRIMARY &&
                e.primary_ordinal==primary,"edit key population and primary ordinals are unchanged");
            ++primary;
        }
        for (size_t j=0;j<actions;++j) {
            gui_fixture_action a;
            if (gui_fixture_action_at(GUI_FIXTURE_CONTROLS,GUI_FIXTURE_CONTROLS_EDIT,i,j,&a)!=
                GUI_FIXTURE_OK) { assertion(0,"edit action expands"); return; }
            if (a.kind==GUI_FIXTURE_ACTION_MODIFIERS) shift=a.input.depressed_shift;
            else if (a.kind==GUI_FIXTURE_ACTION_KEY && a.input.key.down &&
                a.input.key.key!=GUI_FIXTURE_KEY_SHIFT)
                edit_key(text,&caret,&anchor,a.input.key.key,shift);
        }
        unsigned ms=(unsigned)(e.offset_ns/UINT64_C(1000000)%1000);
        if (ms==120 || ms==400 || ms==540 || ms==640 || ms==840) {
            const char *expected=(ms==540 || ms==640)?"note 09":"note 0123";
            size_t expected_caret=ms==120?9:(ms==400?6:(ms==540?7:(ms==640?6:9)));
            size_t expected_anchor=ms==120?0:(ms==400?9:(ms==640?7:expected_caret));
            assertion(strcmp(text,expected)==0 && caret==expected_caret &&
                anchor==expected_anchor,"key intents preserve all intermediate edit phases");
            ++phases;
        }
    }
    assertion(moves==10 && primary==200,"ten edit cycles retain every move and primary keytap");
    assertion(phases==50 && strcmp(text,"note 0123")==0 && caret==9 && anchor==9,
        "ten cycles restore text through actual key intent, no reset setter");
}

static int utf8_valid(const char *text, size_t length)
{
    for (size_t i=0;i<length;) {
        unsigned c=(unsigned char)text[i++],n;
        uint32_t value,min;
        if (c<0x80) continue;
        if (c>=0xc2 && c<=0xdf) { n=1; value=c&31; min=0x80; }
        else if (c>=0xe0 && c<=0xef) { n=2; value=c&15; min=0x800; }
        else if (c>=0xf0 && c<=0xf4) { n=3; value=c&7; min=0x10000; }
        else return 0;
        if (n>length-i) return 0;
        for (unsigned j=0;j<n;++j) {
            unsigned next=(unsigned char)text[i++];
            if ((next&0xc0)!=0x80) return 0;
            value=(value<<6)|(next&63);
        }
        if (value<min || value>0x10ffff || (value>=0xd800 && value<=0xdfff)) return 0;
    }
    return 1;
}

static void data_tests(void)
{
    static const char lorem[]=
        "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do "
        "eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, "
        "quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. "
        "Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat "
        "nulla pariatur. Excepteur sint occaecat cupidatat non proident, sunt in culpa qui "
        "officia deserunt mollit anim id est laborum. 0123456789 WgQjy {}[]()<>|/\\?!@#$%^&*";
    const gui_fixture_common *common=gui_fixture_common_data();
    const gui_fixture_controls *controls=gui_fixture_controls_data();
    const gui_fixture_document *doc=gui_fixture_document_data();
    const gui_fixture_dense *dense=gui_fixture_dense_data();
    assertion(utf8_valid(common->glyph_sample,strlen(common->glyph_sample)),"valid glyph sample UTF8");
    assertion(controls->field_capacity>strlen(controls->field_text) &&
        controls->activation_count==0 && !controls->checked &&
        controls->slider_value>=controls->slider_min &&
        controls->slider_value<=controls->slider_max,"valid initial control backing storage");
    assertion(doc->rows*(unsigned)doc->line_advance==(unsigned)doc->content_height &&
        doc->content_height-doc->viewport.h==doc->max_offset &&
        doc->outer.w-doc->viewport.w==doc->gutter,"document layout has exact scroll extent");
    size_t size=gui_fixture_document_row_size();
    assertion(size<=256,"bounded document row storage");
    if (size>256) return;
    for (size_t r=0;r<120;++r) {
        char buffer[258],expected[256];
        memset(buffer,0xa5,sizeof buffer);
        gui_fixture_slice slice;
        assertion(gui_fixture_document_row_at(r,buffer+1,size,&slice)==GUI_FIXTURE_OK,
            "all document rows expand");
        int n=snprintf(expected,sizeof expected,
            "%03u | Café naïve résumé — WgQjy 0123456789 | The quick brown fox.",(unsigned)r);
        assertion(n>0 && (size_t)n==slice.length && slice.length+2==size &&
            memcmp(slice.data,expected,slice.length)==0,"exact row prefix and UTF8 bytes");
        assertion(slice.data==buffer+1 && buffer[size-1]=='\n' && buffer[size]=='\0' &&
            (unsigned char)buffer[0]==0xa5 && (unsigned char)buffer[size+1]==0xa5,
            "row LF/NUL and exact write extent");
        assertion(utf8_valid(slice.data,slice.length),"row is a complete UTF8 slice");
    }
    for (size_t r=0;r<dense->background_rows;++r) {
        gui_fixture_point point;
        gui_fixture_slice slice;
        assertion(gui_fixture_background_row_at(r,&point,&slice)==GUI_FIXTURE_OK,
            "background row expands");
        assertion(point.x==4 && point.y==2+18*(int)r && slice.length==180,
            "background fixed logical placement and length");
        for (size_t j=0;j<slice.length;++j)
            assertion(slice.data[j]==lorem[(37*r+j)%(sizeof lorem-1)],
                "background exact cyclic LOREM, including wrap");
    }
    for (size_t i=0;i<24;++i) {
        gui_fixture_window window;
        assertion(gui_fixture_window_at(i,&window)==GUI_FIXTURE_OK,"all initial panes");
        assertion(window.frame.x==24+160*(int)(i%6)+23*(int)(i/6) &&
            window.frame.y==32+145*(int)(i/6)+13*(int)(i%6),"fixed initial pane geometry");
        assertion(window.text_clip.x>=window.frame.x && window.text_clip.y>=window.frame.y &&
            window.text_clip.x+window.text_clip.w<=window.frame.x+window.frame.w &&
            window.text_clip.y+window.text_clip.h<=window.frame.y+window.frame.h,
            "body clip is bounded by frame");
        char title[32];
        int n=snprintf(title,sizeof title,"Window %02u translucent",(unsigned)i);
        assertion(n>0 && strcmp(title,window.title)==0,"unique exact pane labels");
        for (size_t r=0;r<12;++r) {
            gui_fixture_point point;
            gui_fixture_slice slice;
            assertion(gui_fixture_body_row_at(i,r,&point,&slice)==GUI_FIXTURE_OK,
                "all body rows expand");
            assertion(point.x==window.frame.x+7 && point.y==window.frame.y+38+18*(int)r &&
                slice.length==120,"body fixed origins and byte length");
            assertion(memcmp(slice.data,lorem+(11*i+29*r)%200,120)==0,
                "body exact LOREM source offset");
            assertion(utf8_valid(slice.data,slice.length),"body slice never splits UTF8");
        }
    }
}

static double reference_alpha(double x, double y)
{
    /* Distance to the central unit square, then the radius-six dilation;
     * interior distance is irrelevant because the alpha saturates. */
    double near_x=x<18?18:(x>19?19:x),near_y=y<18?18:(y>19?19:y);
    double d=sqrt((x-near_x)*(x-near_x)+(y-near_y)*(y-near_y))-6;
    if (d<=0) return 110;
    if (d>=12) return 0;
    double remaining=(12-d)/12;
    return 110*remaining*remaining*(3-2*remaining);
}

static unsigned reference_pixel(unsigned dpr, size_t x, size_t y)
{
    double sum=0;
    for (unsigned j=0;j<4;++j)
        for (unsigned i=0;i<4;++i)
            sum+=reference_alpha((8*(double)x+2*i+1)/(8*dpr),
                (8*(double)y+2*j+1)/(8*dpr));
    return (unsigned)(sum/16+0.5);
}

static void shadow_tests(void)
{
    uint8_t images[2][74*74*4+2];
    gui_fixture_shadow layouts[2];
    for (unsigned dpr=1;dpr<=2;++dpr) {
        gui_fixture_shadow layout;
        assertion(gui_fixture_shadow_layout(dpr,&layout)==GUI_FIXTURE_OK,"shadow layout");
        layouts[dpr-1]=layout;
        assertion(layout.width==37*dpr && layout.height==37*dpr &&
            layout.stride==4*layout.width && layout.bytes==layout.stride*layout.height &&
            layout.inset==18*dpr,"native density and nine-slice layout");
        memset(images[dpr-1],0xa5,sizeof images[0]);
        uint8_t *pixels=images[dpr-1]+1;
        assertion(gui_fixture_shadow_write(dpr,pixels,layout.bytes)==GUI_FIXTURE_OK,"shadow bytes");
        assertion(images[dpr-1][0]==0xa5 && pixels[layout.bytes]==0xa5,
            "shadow writes only exact queried extent");
        size_t aa=0;
        for (size_t y=0;y<layout.height;++y)
            for (size_t x=0;x<layout.width;++x) {
                size_t p=y*layout.stride+4*x;
                unsigned alpha=pixels[p+3],expected=reference_pixel(dpr,x,y);
                assertion(!pixels[p] && !pixels[p+1] && !pixels[p+2] && alpha<=110,
                    "straight black bounded alpha");
                assertion(alpha==pixels[y*layout.stride+4*(layout.width-1-x)+3] &&
                    alpha==pixels[(layout.height-1-y)*layout.stride+4*x+3] &&
                    alpha==pixels[x*layout.stride+4*y+3],"centered shadow axis/transpose symmetry");
                assertion(abs((int)alpha-(int)expected)<=1,"independent 4x4 smoothstep reference");
                if (!expected) assertion(!alpha,"no contribution beyond support");
                if (alpha && alpha<110) ++aa;
            }
        assertion(pixels[3]==0 && pixels[(layout.height/2)*layout.stride+
            4*(layout.width/2)+3]==110 && aa>layout.width,"zero corner, solid body, antialiased falloff");
        for (size_t x=1;x<=layout.width/2;++x)
            assertion(pixels[(layout.height/2)*layout.stride+4*x+3]>=
                pixels[(layout.height/2)*layout.stride+4*(x-1)+3],"monotonic outward support profile");
    }
    size_t nonreplicated=0;
    for (size_t y=0;y<37;++y)
        for (size_t x=0;x<37;++x) {
            unsigned sum=0;
            for (size_t j=0;j<2;++j)
                for (size_t i=0;i<2;++i) {
                    unsigned a=images[1][1+(2*y+j)*layouts[1].stride+4*(2*x+i)+3];
                    sum+=a;
                    if (a!=images[0][1+y*layouts[0].stride+4*x+3]) ++nonreplicated;
                }
            assertion(abs((int)((sum+2)/4)-(int)images[0][1+y*layouts[0].stride+4*x+3])<=2,
                "DPR coverage conserves logical density");
        }
    assertion(nonreplicated>100,"DPR2 is native coverage, not stretched DPR1");
}

#define UNCHANGED(call,expected,object) do { \
    unsigned char saved[sizeof(object)]; \
    memcpy(saved,&(object),sizeof(object)); \
    assertion((call)==(expected),"explicit invalid-input status"); \
    assertion(memcmp(saved,&(object),sizeof(object))==0,"invalid input leaves output untouched"); \
} while (0)

static void rejection_tests(void)
{
    gui_fixture_event event;
    gui_fixture_action action;
    gui_fixture_window window;
    gui_fixture_shadow shadow;
    gui_fixture_point point={123,456};
    gui_fixture_slice slice={"sentinel",8};
    char buffer[256];
    memset(&event,0xa5,sizeof event); memset(&action,0xa5,sizeof action);
    memset(&window,0xa5,sizeof window); memset(&shadow,0xa5,sizeof shadow);
    memset(buffer,0xa5,sizeof buffer);
    size_t count=123,total=456,primary=789;
    for (unsigned scene=0;scene<3;++scene) {
        assertion(gui_fixture_epoch_counts((gui_fixture_scene)scene,GUI_FIXTURE_IDLE,
            &total,&primary)==GUI_FIXTURE_OK && !total && !primary,"idle has zero ACTIVE work");
        UNCHANGED(gui_fixture_event_at((gui_fixture_scene)scene,GUI_FIXTURE_IDLE,0,&event),
            GUI_FIXTURE_RANGE,event);
    }
    for (size_t c=0;c<sizeof census/sizeof census[0];++c) {
        UNCHANGED(gui_fixture_event_at(census[c].scene,census[c].epoch,census[c].total,&event),
            GUI_FIXTURE_RANGE,event);
        UNCHANGED(gui_fixture_action_at(census[c].scene,census[c].epoch,0,6,&action),
            GUI_FIXTURE_RANGE,action);
        UNCHANGED(gui_fixture_action_count(census[c].scene,census[c].epoch,SIZE_MAX,&count),
            GUI_FIXTURE_RANGE,count);
    }
    UNCHANGED(gui_fixture_event_at(GUI_FIXTURE_DOCUMENT,GUI_FIXTURE_CONTROLS_EDIT,0,&event),
        GUI_FIXTURE_RANGE,event);
    UNCHANGED(gui_fixture_epoch_counts((gui_fixture_scene)-1,GUI_FIXTURE_IDLE,&count,&primary),
        GUI_FIXTURE_RANGE,count);
    UNCHANGED(gui_fixture_epoch_counts(GUI_FIXTURE_CONTROLS,(gui_fixture_epoch)99,&count,&primary),
        GUI_FIXTURE_RANGE,count);
    UNCHANGED(gui_fixture_window_at(24,&window),GUI_FIXTURE_RANGE,window);
    UNCHANGED(gui_fixture_document_row_at(120,buffer,sizeof buffer,&slice),GUI_FIXTURE_RANGE,buffer);
    UNCHANGED(gui_fixture_document_row_at(0,buffer,gui_fixture_document_row_size()-1,&slice),
        GUI_FIXTURE_BUFFER,buffer);
    UNCHANGED(gui_fixture_document_row_at(0,buffer,0,&slice),GUI_FIXTURE_BUFFER,slice);
    UNCHANGED(gui_fixture_background_row_at(43,&point,&slice),GUI_FIXTURE_RANGE,point);
    UNCHANGED(gui_fixture_background_row_at(SIZE_MAX,&point,&slice),GUI_FIXTURE_RANGE,slice);
    UNCHANGED(gui_fixture_body_row_at(24,0,&point,&slice),GUI_FIXTURE_RANGE,point);
    UNCHANGED(gui_fixture_body_row_at(0,12,&point,&slice),GUI_FIXTURE_RANGE,slice);
    UNCHANGED(gui_fixture_shadow_layout(0,&shadow),GUI_FIXTURE_RANGE,shadow);
    UNCHANGED(gui_fixture_shadow_layout(3,&shadow),GUI_FIXTURE_RANGE,shadow);
    UNCHANGED(gui_fixture_shadow_write(1,(uint8_t *)buffer,sizeof buffer),GUI_FIXTURE_BUFFER,buffer);
    UNCHANGED(gui_fixture_shadow_write(0,(uint8_t *)buffer,sizeof buffer),GUI_FIXTURE_RANGE,buffer);
    for (unsigned dpr=1;dpr<=2;++dpr) {
        uint8_t pixels[74*74*4];
        memset(pixels,0xa5,sizeof pixels);
        assertion(gui_fixture_shadow_layout(dpr,&shadow)==GUI_FIXTURE_OK,"valid rejection-test layout");
        UNCHANGED(gui_fixture_shadow_write(dpr,pixels,shadow.bytes-1),GUI_FIXTURE_BUFFER,pixels);
    }
    assertion(gui_fixture_event_at(GUI_FIXTURE_CONTROLS,GUI_FIXTURE_CONTROLS_EDIT,0,NULL)==
        GUI_FIXTURE_ARGUMENT,"null event output");
    assertion(gui_fixture_epoch_counts(GUI_FIXTURE_CONTROLS,GUI_FIXTURE_IDLE,NULL,&primary)==
        GUI_FIXTURE_ARGUMENT,"null census output");
    assertion(gui_fixture_window_at(0,NULL)==GUI_FIXTURE_ARGUMENT,"null pane output");
    assertion(gui_fixture_document_row_at(0,NULL,256,&slice)==GUI_FIXTURE_ARGUMENT,
        "null row storage");
    UNCHANGED(gui_fixture_document_row_at(0,buffer,sizeof buffer,NULL),GUI_FIXTURE_ARGUMENT,buffer);
    UNCHANGED(gui_fixture_background_row_at(0,NULL,&slice),GUI_FIXTURE_ARGUMENT,slice);
    UNCHANGED(gui_fixture_body_row_at(0,0,&point,NULL),GUI_FIXTURE_ARGUMENT,point);
    assertion(gui_fixture_action_count(GUI_FIXTURE_CONTROLS,GUI_FIXTURE_CONTROLS_EDIT,0,NULL)==
        GUI_FIXTURE_ARGUMENT,"null action count");
    assertion(gui_fixture_action_at(GUI_FIXTURE_CONTROLS,GUI_FIXTURE_CONTROLS_EDIT,0,0,NULL)==
        GUI_FIXTURE_ARGUMENT,"null action output");
    assertion(gui_fixture_shadow_write(1,NULL,37*37*4)==GUI_FIXTURE_ARGUMENT,"null image storage");
    assertion(gui_fixture_shadow_layout(1,NULL)==GUI_FIXTURE_ARGUMENT,"null layout output");
}

int main(void)
{
    trace_tests(); motion_tests(); edit_intent_tests(); data_tests();
    shadow_tests(); rejection_tests();
    printf("gui compare fixture: %zu checks, %zu failures\n",checks,failures);
    return failures?1:0;
}
