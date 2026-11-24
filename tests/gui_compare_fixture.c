#include "gui_compare_fixture.h"
#include "gui_compare_stats.h"
#include <math.h>
#include <string.h>

static const gui_fixture_common common={
    {0,0,1180,760},{0,0,1280,820},{1170,12},{32,24},
    {236,239,244,255},"assets/fonts/NotoSans-Regular.ttf",
    "7e04d18cdfae32a3e95748ee292f0227fb23260ef583954204e83eb3f7512ba9",
    "Glyphs: WgQjy 0123456789 é ñ ö — …",16,13,16,22,18
};
static const gui_fixture_controls controls={
    "Controls panel","Apply","Enabled","note 0123",
    {64,112,160,40},{260,112,128,40},{420,112,300,40},
    {64,188,656,44},{64,260,1000,22},{64,308,1000,22},
    0,0,0,100,25,256
};
static const gui_fixture_document document={
    "Scrollable document",{32,80,1116,632},{32,80,1102,632},{40,82},
    120,22,2640,0,2008,14,30
};
static const gui_fixture_dense dense={
    24,43,12,{980,4,160,24},"Animate",{31,35,41,255}
};
static const char document_suffix[]=
    "Café naïve résumé — WgQjy 0123456789 | The quick brown fox.";
#define FIXTURE_LOREM "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do " \
    "eiusmod tempor incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, " \
    "quis nostrud exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat. " \
    "Duis aute irure dolor in reprehenderit in voluptate velit esse cillum dolore eu fugiat " \
    "nulla pariatur. Excepteur sint occaecat cupidatat non proident, sunt in culpa qui " \
    "officia deserunt mollit anim id est laborum. 0123456789 WgQjy {}[]()<>|/\\?!@#$%^&*"
static const char lorem_twice[]=FIXTURE_LOREM FIXTURE_LOREM;
enum { LOREM_LENGTH=sizeof(FIXTURE_LOREM)-1 };
#undef FIXTURE_LOREM

const gui_fixture_common *gui_fixture_common_data(void) { return &common; }
const gui_fixture_controls *gui_fixture_controls_data(void) { return &controls; }
const gui_fixture_document *gui_fixture_document_data(void) { return &document; }
const gui_fixture_dense *gui_fixture_dense_data(void) { return &dense; }

gui_fixture_status gui_fixture_window_at(size_t index, gui_fixture_window *out)
{
    static const gui_fixture_color palette[]={
        {250,250,252,196},{224,240,255,196},{255,232,224,196}
    };
    if (!out) return GUI_FIXTURE_ARGUMENT;
    if (index>=dense.windows) return GUI_FIXTURE_RANGE;
    int i=(int)index, x=24+160*(i%6)+23*(i/6), y=32+145*(i/6)+13*(i%6);
    gui_fixture_window w={
        {x,y,300,210},{x+4,y+36,292,170},
        palette[index%3],{48,64,80,255},{42,84,132,255},
        {19,23,61,230},{32,128,224,200},"Window 00 translucent",
        32,6,220,160,8,8,{0,0}
    };
    w.title[7]=(char)('0'+i/10);
    w.title[8]=(char)('0'+i%10);
    int q=(7*i)%240, tri=q<=120?q:240-q;
    w.initial_marker=(gui_fixture_point){x+16+tri,y+70+22*(i%3)};
    *out=w;
    return GUI_FIXTURE_OK;
}

size_t gui_fixture_document_row_size(void)
{
    return 6+sizeof(document_suffix)+1;
}

gui_fixture_status gui_fixture_document_row_at(size_t row, char *buffer,
    size_t capacity, gui_fixture_slice *out)
{
    if (!buffer || !out) return GUI_FIXTURE_ARGUMENT;
    if (row>=document.rows) return GUI_FIXTURE_RANGE;
    size_t size=gui_fixture_document_row_size();
    if (capacity<size) return GUI_FIXTURE_BUFFER;
    buffer[0]=(char)('0'+row/100);
    buffer[1]=(char)('0'+row/10%10);
    buffer[2]=(char)('0'+row%10);
    memcpy(buffer+3," | ",3);
    memcpy(buffer+6,document_suffix,sizeof(document_suffix)-1);
    buffer[size-2]='\n';
    buffer[size-1]='\0';
    *out=(gui_fixture_slice){buffer,size-2};
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_fixture_background_row_at(size_t row,
    gui_fixture_point *origin, gui_fixture_slice *out)
{
    if (!origin || !out) return GUI_FIXTURE_ARGUMENT;
    if (row>=dense.background_rows) return GUI_FIXTURE_RANGE;
    *origin=(gui_fixture_point){4,2+18*(int)row};
    *out=(gui_fixture_slice){lorem_twice+(37*row)%LOREM_LENGTH,180};
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_fixture_body_row_at(size_t window, size_t row,
    gui_fixture_point *origin, gui_fixture_slice *out)
{
    if (!origin || !out) return GUI_FIXTURE_ARGUMENT;
    if (window>=dense.windows || row>=dense.body_rows) return GUI_FIXTURE_RANGE;
    int i=(int)window;
    *origin=(gui_fixture_point){24+160*(i%6)+23*(i/6)+7,
        32+145*(i/6)+13*(i%6)+38+18*(int)row};
    *out=(gui_fixture_slice){lorem_twice+(11*window+29*row)%200,120};
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_fixture_epoch_counts(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t *total, size_t *primary)
{
    static const struct {
        gui_fixture_scene scene;
        uint16_t total,primary;
    } epochs[]={
        {GUI_FIXTURE_CONTROLS,200,GUI_COMPARE_PRIMARY_CONTROLS_HOVER},
        {GUI_FIXTURE_CONTROLS,230,GUI_COMPARE_PRIMARY_CONTROLS_EDIT},
        {GUI_FIXTURE_DOCUMENT,100,GUI_COMPARE_PRIMARY_DOCUMENT_SCROLL},
        {GUI_FIXTURE_DENSE,80,GUI_COMPARE_PRIMARY_DENSE_HOVER},
        {GUI_FIXTURE_DENSE,240,GUI_COMPARE_PRIMARY_DENSE_DRAG},
        {GUI_FIXTURE_DENSE,240,GUI_COMPARE_PRIMARY_DENSE_RESIZE},
        {GUI_FIXTURE_DENSE,600,GUI_COMPARE_PRIMARY_DENSE_ANIMATION}
    };
    if (!total || !primary) return GUI_FIXTURE_ARGUMENT;
    if ((unsigned)scene>GUI_FIXTURE_DENSE ||
        (unsigned)epoch>GUI_FIXTURE_DENSE_ANIMATION) return GUI_FIXTURE_RANGE;
    if (epoch==GUI_FIXTURE_IDLE) {
        *total=0; *primary=0;
        return GUI_FIXTURE_OK;
    }
    size_t e=(size_t)epoch-1;
    if (epochs[e].scene!=scene) return GUI_FIXTURE_RANGE;
    *total=epochs[e].total; *primary=epochs[e].primary;
    return GUI_FIXTURE_OK;
}

static void pointer_event(gui_fixture_event *e, gui_fixture_event_kind kind,
    unsigned ms, int x, int y, int held)
{
    e->kind=kind;
    e->offset_ns=(uint64_t)ms*UINT64_C(1000000);
    e->input.pointer.x=x; e->input.pointer.y=y; e->input.pointer.held_left=held;
}

static void key_event(gui_fixture_event *e, unsigned ms, gui_fixture_key key,
    int shift)
{
    e->kind=GUI_FIXTURE_KEYTAP;
    e->offset_ns=(uint64_t)ms*UINT64_C(1000000);
    e->input.keytap.key=key; e->input.keytap.shift=shift;
}

static void primary_event(gui_fixture_event *e, size_t ordinal)
{
    e->role=GUI_FIXTURE_PRIMARY;
    e->primary_ordinal=ordinal;
}

static void controls_hover_event(size_t index, gui_fixture_event *e)
{
    static const struct {
        unsigned ms;
        gui_fixture_event_kind kind;
        int x,y,held,ordinal;
    } trace[]={
        {0,GUI_FIXTURE_MOVE,144,132,0,-1},
        {40,GUI_FIXTURE_PRESS,144,132,0,-1},
        {70,GUI_FIXTURE_RELEASE,144,132,1,0},
        {110,GUI_FIXTURE_MOVE,300,132,0,-1},
        {140,GUI_FIXTURE_PRESS,300,132,0,-1},
        {170,GUI_FIXTURE_RELEASE,300,132,1,1},
        {210,GUI_FIXTURE_MOVE,422,132,0,-1},
        {240,GUI_FIXTURE_PRESS,422,132,0,2},
        {280,GUI_FIXTURE_MOVE,574,132,1,3},
        {320,GUI_FIXTURE_MOVE,718,132,1,4},
        {350,GUI_FIXTURE_RELEASE,718,132,1,-1},
        {470,GUI_FIXTURE_KEYTAP,0,0,0,5},
        {510,GUI_FIXTURE_KEYTAP,0,0,0,6},
        {550,GUI_FIXTURE_KEYTAP,0,0,0,7},
        {590,GUI_FIXTURE_KEYTAP,0,0,0,8},
        {630,GUI_FIXTURE_MOVE,1170,12,0,-1},
        {700,GUI_FIXTURE_MOVE,300,132,0,-1},
        {740,GUI_FIXTURE_MOVE,1170,12,0,-1},
        {800,GUI_FIXTURE_KEYTAP,0,0,0,9},
        {840,GUI_FIXTURE_KEYTAP,0,0,0,10}
    };
    size_t j=index%20;
    unsigned ms=1000*(unsigned)(index/20)+trace[j].ms;
    if (trace[j].kind==GUI_FIXTURE_KEYTAP)
        key_event(e,ms,GUI_FIXTURE_KEY_TAB,j==12 || j==14 || j==19);
    else pointer_event(e,trace[j].kind,ms,trace[j].x,trace[j].y,trace[j].held);
    if (trace[j].ordinal>=0)
        primary_event(e,11*(index/20)+(size_t)trace[j].ordinal);
}

static void controls_edit_event(size_t index, gui_fixture_event *e)
{
    static const struct { unsigned ms; gui_fixture_key key; int shift; } keys[]={
        {80,GUI_FIXTURE_KEY_HOME,0},{120,GUI_FIXTURE_KEY_END,1},
        {160,GUI_FIXTURE_KEY_N,0},{180,GUI_FIXTURE_KEY_O,0},
        {200,GUI_FIXTURE_KEY_T,0},{220,GUI_FIXTURE_KEY_E,0},
        {240,GUI_FIXTURE_KEY_SPACE,0},{260,GUI_FIXTURE_KEY_0,0},
        {280,GUI_FIXTURE_KEY_1,0},{300,GUI_FIXTURE_KEY_2,0},
        {320,GUI_FIXTURE_KEY_3,0},{360,GUI_FIXTURE_KEY_LEFT,1},
        {380,GUI_FIXTURE_KEY_LEFT,1},{400,GUI_FIXTURE_KEY_LEFT,1},
        {500,GUI_FIXTURE_KEY_BACKSPACE,0},{540,GUI_FIXTURE_KEY_9,0},
        {640,GUI_FIXTURE_KEY_LEFT,1},{760,GUI_FIXTURE_KEY_1,0},
        {800,GUI_FIXTURE_KEY_2,0},{840,GUI_FIXTURE_KEY_3,0}
    };
    size_t j=index%23;
    unsigned base=1000*(unsigned)(index/23);
    if (j<3) {
        gui_fixture_event_kind kind=j==0?GUI_FIXTURE_MOVE:
            (j==1?GUI_FIXTURE_PRESS:GUI_FIXTURE_RELEASE);
        pointer_event(e,kind,base+20*(unsigned)j,240+(int)(index/23%2),210,j==2);
    } else {
        size_t k=j-3;
        key_event(e,base+keys[k].ms,keys[k].key,keys[k].shift);
        primary_event(e,20*(index/23)+k);
    }
}

static void dense_hover_event(size_t index, gui_fixture_event *e)
{
    static const unsigned ms[]={0,40,80,250,500,540,580,800};
    size_t j=index%8;
    gui_fixture_event_kind kind=(j==1 || j==5)?GUI_FIXTURE_PRESS:
        ((j==2 || j==6)?GUI_FIXTURE_RELEASE:GUI_FIXTURE_MOVE);
    int x=j<3?340:((j==3 || j==7)?1170:64);
    int y=j<3?188:((j==3 || j==7)?12:42);
    pointer_event(e,kind,1000*(unsigned)(index/8)+ms[j],x,y,j==2 || j==6);
    if (j==1 || j==5) primary_event(e,2*(index/8)+(j==5));
}

static void dense_motion_event(size_t index, int resize, gui_fixture_event *e)
{
    size_t j=index%24;
    unsigned base=1000*(unsigned)(index/24);
    int x=resize?322:64, y=resize?240:42;
    if (j==0) pointer_event(e,GUI_FIXTURE_MOVE,base,x,y,0);
    else if (j==1) pointer_event(e,GUI_FIXTURE_PRESS,base+20,x,y,0);
    else if (j<22) {
        int n=(int)j-1;
        int pose=n<=10?n:20-n;
        pointer_event(e,GUI_FIXTURE_MOVE,base+40+20*(unsigned)(j-2),
            x+8*pose,y+4*pose,1);
        primary_event(e,20*(index/24)+j-2);
    } else if (j==22) pointer_event(e,GUI_FIXTURE_RELEASE,base+460,x,y,1);
    else pointer_event(e,GUI_FIXTURE_MOVE,base+500,1170,12,0);
}

gui_fixture_status gui_fixture_event_at(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t index, gui_fixture_event *out)
{
    if (!out) return GUI_FIXTURE_ARGUMENT;
    size_t total,primary;
    gui_fixture_status status=gui_fixture_epoch_counts(scene,epoch,&total,&primary);
    if (status!=GUI_FIXTURE_OK) return status;
    if (index>=total) return GUI_FIXTURE_RANGE;
    gui_fixture_event e={0};
    e.scene=scene; e.epoch=epoch; e.index=index;
    e.primary_ordinal=SIZE_MAX; e.role=GUI_FIXTURE_ROUTING_ONLY;
    switch (epoch) {
    case GUI_FIXTURE_CONTROLS_HOVER: controls_hover_event(index,&e); break;
    case GUI_FIXTURE_CONTROLS_EDIT: controls_edit_event(index,&e); break;
    case GUI_FIXTURE_DOCUMENT_SCROLL:
        e.kind=GUI_FIXTURE_WHEEL;
        e.offset_ns=(50+99*(uint64_t)index)*UINT64_C(1000000);
        e.input.wheel.notches=index<50?1:-1;
        e.input.wheel.wire_q8=2560*e.input.wheel.notches;
        primary_event(&e,index);
        break;
    case GUI_FIXTURE_DENSE_HOVER: dense_hover_event(index,&e); break;
    case GUI_FIXTURE_DENSE_DRAG: dense_motion_event(index,0,&e); break;
    case GUI_FIXTURE_DENSE_RESIZE: dense_motion_event(index,1,&e); break;
    case GUI_FIXTURE_DENSE_ANIMATION:
        e.kind=GUI_FIXTURE_TICK;
        e.offset_ns=(uint64_t)index*UINT64_C(1000000000)/60;
        e.input.tick=(unsigned)index+1;
        primary_event(&e,index);
        break;
    case GUI_FIXTURE_IDLE: return GUI_FIXTURE_RANGE;
    }
    *out=e;
    return GUI_FIXTURE_OK;
}

static size_t event_actions(const gui_fixture_event *e)
{
    return e->kind==GUI_FIXTURE_KEYTAP?(e->input.keytap.shift?6:2):1;
}

gui_fixture_status gui_fixture_action_count(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t index, size_t *count)
{
    if (!count) return GUI_FIXTURE_ARGUMENT;
    gui_fixture_event e;
    gui_fixture_status status=gui_fixture_event_at(scene,epoch,index,&e);
    if (status!=GUI_FIXTURE_OK) return status;
    *count=event_actions(&e);
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_fixture_action_at(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t index, size_t action_index,
    gui_fixture_action *out)
{
    if (!out) return GUI_FIXTURE_ARGUMENT;
    gui_fixture_event e;
    gui_fixture_status status=gui_fixture_event_at(scene,epoch,index,&e);
    if (status!=GUI_FIXTURE_OK) return status;
    if (action_index>=event_actions(&e)) return GUI_FIXTURE_RANGE;
    gui_fixture_action a={0};
    switch (e.kind) {
    case GUI_FIXTURE_MOVE:
        a.kind=GUI_FIXTURE_ACTION_MOVE;
        a.input.move.x=e.input.pointer.x; a.input.move.y=e.input.pointer.y;
        break;
    case GUI_FIXTURE_PRESS: case GUI_FIXTURE_RELEASE:
        a.kind=GUI_FIXTURE_ACTION_BUTTON;
        a.input.button_down=e.kind==GUI_FIXTURE_PRESS;
        break;
    case GUI_FIXTURE_KEYTAP:
        if (e.input.keytap.shift && (action_index==1 || action_index==5)) {
            a.kind=GUI_FIXTURE_ACTION_MODIFIERS;
            a.input.depressed_shift=action_index==1;
        } else {
            a.kind=GUI_FIXTURE_ACTION_KEY;
            if (e.input.keytap.shift) {
                a.input.key.key=(action_index==0 || action_index==4)?
                    GUI_FIXTURE_KEY_SHIFT:e.input.keytap.key;
                a.input.key.down=action_index==0 || action_index==2;
            } else {
                a.input.key.key=e.input.keytap.key;
                a.input.key.down=action_index==0;
            }
        }
        break;
    case GUI_FIXTURE_WHEEL:
        a.kind=GUI_FIXTURE_ACTION_WHEEL;
        a.input.wheel.notches=e.input.wheel.notches;
        a.input.wheel.wire_q8=e.input.wheel.wire_q8;
        break;
    case GUI_FIXTURE_TICK:
        a.kind=GUI_FIXTURE_ACTION_TICK; a.input.tick=e.input.tick;
        break;
    }
    *out=a;
    return GUI_FIXTURE_OK;
}

gui_fixture_status gui_fixture_shadow_layout(unsigned dpr, gui_fixture_shadow *out)
{
    if (!out) return GUI_FIXTURE_ARGUMENT;
    if (dpr!=1 && dpr!=2) return GUI_FIXTURE_RANGE;
    size_t side=37*dpr;
    *out=(gui_fixture_shadow){side,side,4*side,4*side*side,18*dpr};
    return GUI_FIXTURE_OK;
}

static double shadow_alpha(double x, double y)
{
    double dx=fabs(x-18.5)-0.5, dy=fabs(y-18.5)-0.5;
    double outside=hypot(fmax(dx,0.0),fmax(dy,0.0));
    double distance=outside+fmin(fmax(dx,dy),0.0)-6.0;
    if (distance<=0.0) return 110.0;
    if (distance>=12.0) return 0.0;
    double u=distance/12.0;
    return 110.0*(1.0-3.0*u*u+2.0*u*u*u);
}

gui_fixture_status gui_fixture_shadow_write(unsigned dpr, uint8_t *buffer,
    size_t capacity)
{
    if (!buffer) return GUI_FIXTURE_ARGUMENT;
    gui_fixture_shadow layout;
    gui_fixture_status status=gui_fixture_shadow_layout(dpr,&layout);
    if (status!=GUI_FIXTURE_OK) return status;
    if (capacity<layout.bytes) return GUI_FIXTURE_BUFFER;
    for (size_t y=0;y<layout.height;++y)
        for (size_t x=0;x<layout.width;++x) {
            double sum=0.0;
            for (unsigned sy=0;sy<4;++sy)
                for (unsigned sx=0;sx<4;++sx)
                    sum+=shadow_alpha(((double)x+((double)sx+0.5)/4)/dpr,
                        ((double)y+((double)sy+0.5)/4)/dpr);
            size_t p=y*layout.stride+4*x;
            buffer[p]=0; buffer[p+1]=0; buffer[p+2]=0;
            buffer[p+3]=(uint8_t)floor(sum/16.0+0.5);
        }
    return GUI_FIXTURE_OK;
}
