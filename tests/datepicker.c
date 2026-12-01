#include <rmgui/datepicker.h>
#include <rmgui/target_font.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"datepicker:%d: %s\n",__LINE__,#x); exit(1); } } while(0)
static uint32_t digest=2166136261u;
static void hash(unsigned n) { for(int i=0;i<4;++i) { digest=(digest^(n&255))*16777619u; n>>=8; } }
static int guard;
void *__real_malloc(size_t); void *__real_calloc(size_t,size_t); void *__real_realloc(void *,size_t); void __real_free(void *);
void *__wrap_malloc(size_t n) { CHECK(!guard); return __real_malloc(n); }
void *__wrap_calloc(size_t n,size_t m) { CHECK(!guard); return __real_calloc(n,m); }
void *__wrap_realloc(void *p,size_t n) { CHECK(!guard); return __real_realloc(p,n); }
void __wrap_free(void *p) { CHECK(!guard); __real_free(p); }
static const char *const months[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
static const char *const weekdays[]={"Su","Mo","Tu","We","Th","Fr","Sa"};
/* Independent January-based ordinal reference, not the implementation's
 * March eras. ISO reference uses ordinal week arithmetic and Jan-1 rules. */
static int ref_leap(int y) { return y%400==0 || (y%4==0 && y%100!=0); }
static int ref_len(int y,int m) { static const int a[]={31,28,31,30,31,30,31,31,30,31,30,31}; return a[m-1]+(m==2&&ref_leap(y)); }
static int ref_ordinal(rmgui_date_t d) { int n=d.day; for(int m=1;m<d.month;++m) n+=ref_len(d.year,m); return n; }
static int ref_serial(rmgui_date_t d) { int y=d.year-1; return y*365+y/4-y/100+y/400+ref_ordinal(d)-1-719162; }
static int ref_weekday(int z) { int w=(z+3)%7; return (w<0?w+7:w)+1; }
static int ref_weeks(int y) { int w=ref_weekday(ref_serial((rmgui_date_t){y,1,1})); return w==4 || (w==3&&ref_leap(y))?53:52; }
static rmgui_iso_week_t ref_iso(rmgui_date_t d) {
    rmgui_iso_week_t w={d.year,0,ref_weekday(ref_serial(d))};
    w.week=(ref_ordinal(d)-w.weekday+10)/7;
    if(w.week<1) { --w.year; w.week=ref_weeks(w.year); }
    else if(w.week>ref_weeks(w.year)) { ++w.year; w.week=1; }
    return w;
}
static rmgui_datepicker_config_t config(void) {
    rmgui_datepicker_config_t c={0};
    c.months=months; c.weekdays=weekdays; c.month_count=12; c.weekday_count=7;
    c.minimum=(rmgui_date_t){1,1,1}; c.maximum=(rmgui_date_t){9999,12,31};
    c.initial=(rmgui_date_t){2024,2,15}; c.today=(rmgui_date_t){2024,2,29};
    c.show_today=c.iso_weeks=c.time_row=1;
    return c;
}
static void exhaustive(void) {
    int days=0;
    guard=1;
    for(int y=1900;y<=2400;++y) for(int m=1;m<=12;++m) for(int d=1;d<=ref_len(y,m);++d) {
        rmgui_date_t date={y,m,d},back; rmgui_iso_week_t w,ref=ref_iso(date); int z;
        CHECK(rmgui_date_valid(date)); CHECK(!rmgui_date_days_from_civil(date,&z));
        CHECK(z==ref_serial(date)); CHECK(!rmgui_date_civil_from_days(z,&back));
        CHECK(back.year==y && back.month==m && back.day==d);
        CHECK(!rmgui_date_iso_week(date,&w));
        CHECK(w.year==ref.year && w.week==ref.week && w.weekday==ref.weekday);
        hash((unsigned)z); hash((unsigned)(w.year*100+w.week)); ++days;
    }
    for(int y=1900;y<=2400;++y) for(int m=1;m<=12;++m)
        for(int d=ref_len(y,m)+1;d<=32;++d)
            CHECK(!rmgui_date_valid((rmgui_date_t){y,m,d}));
    for(int y=1900;y<=2400;++y) for(int m=1;m<=12;++m) for(int start=0;start<7;++start) {
        rmgui_datepicker_t s; static rmgui_datepicker_cell_t cells[42]; rmgui_datepicker_config_t c=config();
        c.initial=(rmgui_date_t){y,m,1}; c.week_start=start;
        CHECK(!rmgui_datepicker_init(&s,&c)); CHECK(!rmgui_datepicker_cells(&s,cells,42));
        int sunday=ref_weekday(ref_serial(c.initial))%7;
        int first=ref_serial(c.initial)-(sunday-start+7)%7;
        for(int i=0;i<42;++i) {
            CHECK(cells[i].valid && cells[i].serial==first+i);
            CHECK(ref_serial(cells[i].date)==first+i);
            CHECK(cells[i].in_month==(cells[i].date.month==m && cells[i].date.year==y));
            CHECK(!cells[i].disabled && !cells[i].selected);
            CHECK(cells[i].today==(first+i==ref_serial(c.today)));
        }
    }
    guard=0; CHECK(days==182987); hash((unsigned)days);
}
static rmgui_input_result_t key(rmgui_datepicker_t *s,const rmgui_datepicker_layout_t *l,rmgui_input_key_t k,unsigned mods) {
    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_KEY}; in.u.key.key=k; in.u.key.mods=mods;
    return rmgui_datepicker_input(s,l,&in);
}
static rmgui_input_result_t pointer(rmgui_datepicker_t *s,const rmgui_datepicker_layout_t *l,rmgui_input_kind_t k,rmgui_rect_t r) {
    rmgui_input_t in={.kind=k}; in.u.pointer.x=r.x+r.w/2; in.u.pointer.y=r.y+r.h/2;
    return rmgui_datepicker_input(s,l,&in);
}
static int disabled(void *user,rmgui_date_t d) { return d.year==2024 && d.month==2 && d.day==*(int *)user; }
static void refusals(void) {
    rmgui_datepicker_t s,before; rmgui_datepicker_config_t c=config(),bad;
    static rmgui_datepicker_cell_t cells[42],old[42]; static rmgui_datepicker_layout_t l,lb;
    rmgui_date_t d={5,6,7},db=d; rmgui_iso_week_t w={5,6,7},wb=w; int z=123;
    CHECK(!rmgui_datepicker_init(&s,&c)); before=s;
    CHECK(rmgui_date_days_from_civil((rmgui_date_t){1900,2,29},&z)==-1 && z==123);
    CHECK(rmgui_date_days_from_civil((rmgui_date_t){2000,2,29},NULL)==-1);
    CHECK(rmgui_date_civil_from_days(INT_MIN,&d)==-1 && !memcmp(&d,&db,sizeof d));
    CHECK(rmgui_date_civil_from_days(INT_MAX,&d)==-1);
    CHECK(rmgui_date_civil_from_days(0,NULL)==-1);
    CHECK(rmgui_date_iso_week((rmgui_date_t){0,1,1},&w)==-1 && !memcmp(&w,&wb,sizeof w));
    CHECK(rmgui_date_iso_week(c.initial,NULL)==-1);
    bad=c; bad.month_count=11; CHECK(rmgui_datepicker_init(&s,&bad)==-1);
    bad=c; bad.weekday_count=6; CHECK(rmgui_datepicker_init(&s,&bad)==-1);
    bad=c; bad.months=NULL; CHECK(rmgui_datepicker_init(&s,&bad)==-1);
    bad=c; bad.week_start=7; CHECK(rmgui_datepicker_init(&s,&bad)==-1);
    bad=c; bad.minimum=c.maximum; CHECK(rmgui_datepicker_init(&s,&bad)==-1);
    bad=c; bad.seconds=86400; CHECK(rmgui_datepicker_init(&s,&bad)==-1);
    CHECK(rmgui_datepicker_init(NULL,&c)==-1 && rmgui_datepicker_init(&s,NULL)==-1);
    CHECK(!memcmp(&s,&before,sizeof s));
    memset(cells,0xa5,sizeof cells); memcpy(old,cells,sizeof cells);
    CHECK(rmgui_datepicker_cells(&s,cells,41)==-1 && !memcmp(cells,old,sizeof cells));
    CHECK(rmgui_datepicker_cells(NULL,cells,42)==-1 && rmgui_datepicker_cells(&s,NULL,42)==-1);
    memset(&l,0x55,sizeof l); lb=l;
    CHECK(rmgui_datepicker_layout(&s,(rmgui_rect_t){INT_MAX,0,1,1},&l)==-1 && !memcmp(&l,&lb,sizeof l));
    CHECK(rmgui_datepicker_layout(&s,(rmgui_rect_t){0,0,0,1},&l)==-1);
    CHECK(rmgui_datepicker_zoom(&s,(rmgui_datepicker_zoom_t)3)==-1);
    CHECK(rmgui_datepicker_navigate(&s,INT_MAX)==-1);
    CHECK(rmgui_datepicker_time(&s,0,1)==-1);
    CHECK(rmgui_datepicker_select(NULL,c.initial)==-1);
    CHECK(rmgui_datepicker_navigate(NULL,1)==-1 && rmgui_datepicker_zoom(NULL,RMGUI_DATEPICKER_YEAR)==-1);
    CHECK(rmgui_datepicker_time(NULL,1,1)==-1);
    CHECK(rmgui_datepicker_layout(NULL,(rmgui_rect_t){0,0,10,10},&l)==-1);
    CHECK(rmgui_datepicker_input(NULL,&l,NULL).kind==RMGUI_INPUT_RESULT_NONE);
    CHECK(!memcmp(&s,&before,sizeof s));
    CHECK(!rmgui_date_days_from_civil((rmgui_date_t){1,1,1},&z) && z==-719162);
    CHECK(!rmgui_date_civil_from_days(z,&d) && d.year==1 && d.day==1);
    CHECK(!rmgui_date_days_from_civil((rmgui_date_t){9999,12,31},&z) && z==2932896);
    CHECK(!rmgui_date_civil_from_days(z,&d) && d.year==9999 && d.month==12 && d.day==31);
    c.initial=c.minimum; CHECK(!rmgui_datepicker_init(&s,&c));
    CHECK(!rmgui_datepicker_cells(&s,cells,42)); CHECK(!cells[0].valid && cells[1].valid);
    CHECK(rmgui_datepicker_navigate(&s,-1)==-1);
    c.initial=c.maximum; CHECK(!rmgui_datepicker_init(&s,&c)); CHECK(rmgui_datepicker_navigate(&s,1)==-1);
    CHECK(!rmgui_datepicker_cells(&s,cells,42) && !cells[41].valid);
    c.minimum=(rmgui_date_t){2024,2,10}; c.maximum=(rmgui_date_t){2024,2,20}; c.initial=c.minimum;
    CHECK(!rmgui_datepicker_init(&s,&c)); before=s;
    CHECK(rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,9})==-1 && !memcmp(&s,&before,sizeof s));
    CHECK(rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,21})==-1 && !memcmp(&s,&before,sizeof s));
    CHECK(rmgui_datepicker_navigate(&s,-1)==-1 && rmgui_datepicker_navigate(&s,1)==-1);
    CHECK(!rmgui_datepicker_zoom(&s,RMGUI_DATEPICKER_YEAR));
    CHECK(rmgui_datepicker_navigate(&s,-1)==-1 && rmgui_datepicker_navigate(&s,1)==-1);
    CHECK(!rmgui_datepicker_zoom(&s,RMGUI_DATEPICKER_DECADE));
    CHECK(rmgui_datepicker_navigate(&s,-1)==-1 && rmgui_datepicker_navigate(&s,1)==-1);
    CHECK(!rmgui_datepicker_layout(&s,(rmgui_rect_t){INT_MIN,INT_MIN,1,1},&l));
}
static void interactions(void) {
    rmgui_datepicker_t s,before; rmgui_datepicker_config_t c=config(); static rmgui_datepicker_layout_t l;
    static rmgui_datepicker_cell_t cells[42]; rmgui_input_result_t r; int blocked=16;
    c.minimum=(rmgui_date_t){2023,1,1}; c.maximum=(rmgui_date_t){2025,12,31};
    c.disabled=disabled; c.user=&blocked;
    CHECK(!rmgui_datepicker_init(&s,&c)); CHECK(!rmgui_datepicker_layout(&s,(rmgui_rect_t){2,3,351,297},&l));
    guard=1;
    r=key(&s,&l,RMGUI_INPUT_KEY_RIGHT,0); CHECK(r.consumed && s.focus==ref_serial((rmgui_date_t){2024,2,17}));
    key(&s,&l,RMGUI_INPUT_KEY_LEFT,0); CHECK(s.focus==ref_serial(c.initial));
    key(&s,&l,RMGUI_INPUT_KEY_DOWN,0); CHECK(s.focus==ref_serial((rmgui_date_t){2024,2,22}));
    key(&s,&l,RMGUI_INPUT_KEY_HOME,0); CHECK(s.focus==ref_serial((rmgui_date_t){2024,2,18}));
    key(&s,&l,RMGUI_INPUT_KEY_END,0); CHECK(s.focus==ref_serial((rmgui_date_t){2024,2,24}));
    key(&s,&l,RMGUI_INPUT_KEY_HOME,RMGUI_INPUT_MOD_CTRL); CHECK(s.focus==ref_serial((rmgui_date_t){2024,2,1}));
    key(&s,&l,RMGUI_INPUT_KEY_END,RMGUI_INPUT_MOD_CTRL); CHECK(s.focus==ref_serial((rmgui_date_t){2024,2,29}));
    key(&s,&l,RMGUI_INPUT_KEY_PAGE_UP,RMGUI_INPUT_MOD_SHIFT); CHECK(s.focus==ref_serial((rmgui_date_t){2023,2,28}));
    key(&s,&l,RMGUI_INPUT_KEY_PAGE_DOWN,0); CHECK(s.month==3 && s.year==2023);
    CHECK(!rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,15}));
    CHECK(s.selected && s.first==s.last);
    CHECK(!rmgui_datepicker_cells(&s,cells,42)); int idx=0; while(cells[idx].date.day!=15 || !cells[idx].in_month) ++idx;
    r=pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_PRESS,l.cells[idx+1]); CHECK(r.kind==RMGUI_INPUT_RESULT_REFUSED && !r.captured);
    r=pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_PRESS,l.cells[idx+2]); CHECK(r.captured);
    r=pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_RELEASE,l.cells[idx+3]); CHECK(!r.captured && s.first==ref_serial(c.initial));
    pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_PRESS,l.cells[idx+2]);
    r=pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_RELEASE,l.cells[idx+2]); CHECK(r.kind==RMGUI_INPUT_RESULT_CHANGE && s.first==ref_serial((rmgui_date_t){2024,2,17}));
    key(&s,&l,RMGUI_INPUT_KEY_UP,RMGUI_INPUT_MOD_CTRL); CHECK(s.zoom==RMGUI_DATEPICKER_YEAR);
    CHECK(!rmgui_datepicker_layout(&s,l.bounds,&l));
    pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_PRESS,l.cells[3]); pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_RELEASE,l.cells[3]);
    CHECK(s.month==4 && s.zoom==RMGUI_DATEPICKER_MONTH);
    CHECK(!rmgui_datepicker_zoom(&s,RMGUI_DATEPICKER_DECADE));
    CHECK(!rmgui_datepicker_layout(&s,l.bounds,&l));
    pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_PRESS,l.cells[6]); pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_RELEASE,l.cells[6]);
    CHECK(s.year==2025 && s.zoom==RMGUI_DATEPICKER_YEAR);
    key(&s,&l,RMGUI_INPUT_KEY_DOWN,RMGUI_INPUT_MOD_CTRL); CHECK(s.zoom==RMGUI_DATEPICKER_MONTH);
    key(&s,&l,RMGUI_INPUT_KEY_TAB,0); CHECK(s.time_part==1);
    key(&s,&l,RMGUI_INPUT_KEY_DOWN,0); CHECK(s.seconds==23*3600);
    key(&s,&l,RMGUI_INPUT_KEY_RIGHT,0); key(&s,&l,RMGUI_INPUT_KEY_DOWN,0); CHECK(s.seconds==23*3600+59*60);
    CHECK(!rmgui_datepicker_time(&s,3,INT_MIN)); CHECK(s.seconds==23*3600+59*60+52);
    s.states|=RMGUI_STYLE_STATE_DISABLED; before=s;
    r=pointer(&s,&l,RMGUI_INPUT_KIND_POINTER_PRESS,l.title); CHECK(r.kind==RMGUI_INPUT_RESULT_REFUSED && !r.captured);
    CHECK(rmgui_datepicker_select(&s,c.initial)==-1 && rmgui_datepicker_navigate(&s,1)==-1);
    CHECK(rmgui_datepicker_zoom(&s,RMGUI_DATEPICKER_YEAR)==-1 && rmgui_datepicker_time(&s,1,1)==-1);
    CHECK(s.focus==before.focus && s.seconds==before.seconds);
    guard=0;
    c.mode=RMGUI_DATEPICKER_RANGE; CHECK(!rmgui_datepicker_init(&s,&c));
    CHECK(!rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,15}) && s.pending);
    before=s; CHECK(rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,17})==-1 && !memcmp(&s,&before,sizeof s));
    CHECK(!rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,10}) && !s.pending);
    CHECK(s.first==ref_serial((rmgui_date_t){2024,2,10}) && s.last==ref_serial((rmgui_date_t){2024,2,15}));
    CHECK(!rmgui_datepicker_cells(&s,cells,42)); int count=0; for(int i=0;i<42;++i) count+=cells[i].selected; CHECK(count==6);
    CHECK(!rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,20}));
    r=key(&s,&l,RMGUI_INPUT_KEY_ESCAPE,0); CHECK(r.kind==RMGUI_INPUT_RESULT_CANCEL && !s.pending && !s.selected);
    hash((unsigned)s.focus); hash((unsigned)s.seconds);
}
static void accessibility(void) {
    rmgui_datepicker_t s; rmgui_datepicker_config_t c=config(); rmgui_a11y_record_t rec,before;
    rmgui_input_result_t r={0},old;
    static rmgui_datepicker_layout_t l;
    CHECK(!rmgui_datepicker_init(&s,&c));
    CHECK(!rmgui_a11y_from_datepicker(&s,RMGUI_DATEPICKER_GRID,"Calendar",&rec) && rec.role==RMGUI_A11Y_ROLE_GRID);
    CHECK(!rmgui_datepicker_a11y_action(&s,RMGUI_DATEPICKER_GRID,0,ref_serial((rmgui_date_t){2024,2,29}),&r) && r.kind==RMGUI_INPUT_RESULT_CHANGE);
    static rmgui_datepicker_cell_t cells[42]; CHECK(!rmgui_datepicker_cells(&s,cells,42));
    int idx=0; while(!cells[idx].selected) ++idx;
    CHECK(!rmgui_a11y_from_datepicker(&s,(size_t)idx,"Leap day",&rec) && rec.role==RMGUI_A11Y_ROLE_CELL && (rec.states&RMGUI_A11Y_STATE_SELECTED));
    CHECK(!rmgui_datepicker_a11y_action(&s,45,3,0,&r));
    CHECK(!rmgui_a11y_from_datepicker(&s,45,NULL,&rec) && (rec.states&RMGUI_A11Y_STATE_FOCUSED));
    CHECK(!rmgui_datepicker_a11y_action(&s,(size_t)idx,3,0,&r));
    CHECK(!rmgui_a11y_from_datepicker(&s,(size_t)idx,NULL,&rec) && (rec.states&RMGUI_A11Y_STATE_FOCUSED));
    CHECK(!rmgui_a11y_from_datepicker(&s,45,NULL,&rec) && !(rec.states&RMGUI_A11Y_STATE_FOCUSED));
    CHECK(!rmgui_datepicker_layout(&s,(rmgui_rect_t){2,3,351,297},&l));
    r=key(&s,&l,RMGUI_INPUT_KEY_UP,0); CHECK(r.consumed && r.repaint);
    CHECK(idx>=7 && !rmgui_a11y_from_datepicker(&s,(size_t)(idx-7),NULL,&rec) &&
          (rec.states&RMGUI_A11Y_STATE_FOCUSED) && rec.value==ref_serial((rmgui_date_t){2024,2,22}));
    CHECK(!rmgui_a11y_from_datepicker(&s,45,NULL,&rec) && rec.value==0);
    CHECK(!rmgui_datepicker_a11y_action(&s,RMGUI_DATEPICKER_GRID,1,0,&r) && s.month==3);
    CHECK(!rmgui_datepicker_a11y_action(&s,45,-1,0,&r) && s.seconds==23*3600);
    old=r;
    CHECK(rmgui_datepicker_a11y_action(&s,45,0,25,&r)==-1 && !memcmp(&r,&old,sizeof r));
    CHECK(rmgui_datepicker_a11y_action(&s,45,99,0,&r)==1 && !memcmp(&r,&old,sizeof r));
    before=rec; CHECK(rmgui_a11y_from_datepicker(&s,51,NULL,&rec)==-1 && !memcmp(&rec,&before,sizeof rec));
    s.states|=RMGUI_STYLE_STATE_DISABLED;
    CHECK(!rmgui_datepicker_a11y_action(&s,RMGUI_DATEPICKER_GRID,2,0,&r) && r.kind==RMGUI_INPUT_RESULT_REFUSED);
    old=r;
    CHECK(rmgui_datepicker_a11y_action(NULL,RMGUI_DATEPICKER_GRID,2,0,&r)==-1 && !memcmp(&r,&old,sizeof r));
    CHECK(rmgui_a11y_from_datepicker(NULL,RMGUI_DATEPICKER_GRID,NULL,&rec)==-1);
    CHECK(rmgui_a11y_from_datepicker(&s,RMGUI_DATEPICKER_GRID,NULL,NULL)==-1);
    hash((unsigned)s.focus);
}
static rmgui_draw_command_t commands[8192];
static rmgui_draw_resource_t resources[128];
static union { max_align_t align; unsigned char bytes[1024*1024]; } payload;

/* Against black, the white text's nonzero coverage is visible directly. */
static rmgui_rect_t ink_span(const rmgui_fb_t *fb,rmgui_rect_t r) {
    int left=r.x+r.w,right=r.x;
    for(int y=r.y;y<r.y+r.h;++y) for(int x=r.x;x<r.x+r.w;++x) {
        if(!fb->pixels[((size_t)y*fb->width+x)*4]) continue;
        if(x<left) left=x;
        if(x>=right) right=x+1;
    }
    return (rmgui_rect_t){left,r.y,right>left?right-left:0,r.h};
}
static int check_centered(const rmgui_fb_t *fb,rmgui_rect_t cell) {
    rmgui_rect_t ink=ink_span(fb,cell);
    if(ink.w<=0 || ink.x!=cell.x+(cell.w-ink.w)/2)
        fprintf(stderr,"datepicker: cell (%d, %d, %d, %d), ink [%d, %d)\n",
            cell.x,cell.y,cell.w,cell.h,ink.x,ink.x+ink.w);
    CHECK(ink.w>0 && ink.x==cell.x+(cell.w-ink.w)/2);
    return ink.w;
}
static void centered_painting(rmgui_font_t *font,rmgui_style_ext_resolved_t *style,
    rmgui_fb_t *cpu,rmgui_fb_t *target,rmgui_fb_t *replay,const char *ascii) {
    static const char overhang[]="j   ";
    static const char *const days[]={"Su","Mo",overhang,"We","Th","Fr","Sa"};
    const rmgui_color_t black={0,0,0,255},white={255,255,255,255};
    const int scale=125,px=(16*scale+50)/100,pen=100;
    rmgui_rect_t canvas={0,0,cpu->width,cpu->height};
    rmgui_rect_t bounds={5,5,(273*scale+50)/100,(229*scale+50)/100};
    rmgui_datepicker_config_t c=config();
    rmgui_datepicker_t s;
    rmgui_datepicker_layout_t l;
    size_t bytes=(size_t)canvas.w*canvas.h*4;
    for(size_t i=0;i<9;++i) style->properties[i].color=
        i==1 || i==3 || i==4 || i==8 ? white : black;
    c.align=RMGUI_DATEPICKER_ALIGN_CENTER;
    c.weekdays=days;
    CHECK(!rmgui_datepicker_init(&s,&c));
    rmgui_fb_clear(cpu,black);
    rmgui_font_draw(font,cpu,canvas,pen,0,overhang,sizeof overhang-1,px,white);
    rmgui_rect_t reference=ink_span(cpu,canvas);
    CHECK(reference.w>0 && reference.x<pen);

    for(int zoom=0;zoom<3;++zoom) {
        CHECK(!rmgui_datepicker_zoom(&s,(rmgui_datepicker_zoom_t)zoom));
        CHECK(!rmgui_datepicker_layout(&s,bounds,&l));
        rmgui_fb_clear(cpu,black);
        rmgui_datepicker_paint(cpu,font,style,px,&s,&l,canvas);
        check_centered(cpu,l.previous);
        check_centered(cpu,l.next);
        for(int i=0;i<6;++i) check_centered(cpu,l.time[i]);
        for(int i=0;i<(zoom==RMGUI_DATEPICKER_MONTH?42:12);++i)
            check_centered(cpu,l.cells[i]);
        if(zoom==RMGUI_DATEPICKER_MONTH) {
            rmgui_rect_t month=l.title,year=l.title;
            month.w=l.title.w*2/3; year.x+=month.w; year.w-=month.w;
            check_centered(cpu,month);
            check_centered(cpu,year);
            for(int i=0;i<6;++i) check_centered(cpu,l.weeks[i]);
            for(int i=0;i<7;++i) check_centered(cpu,l.weekdays[i]);
            rmgui_rect_t w=l.weekdays[2];
            CHECK(w.w%2 && check_centered(cpu,w)==reference.w);
            rmgui_fb_clear(target,black); rmgui_fb_clear(replay,black);
            s.config.align=RMGUI_DATEPICKER_ALIGN_START;
            rmgui_datepicker_paint(target,font,style,px,&s,&l,w);
            rmgui_font_draw(font,replay,w,w.x+2,w.y+(w.h-px)/2,
                overhang,sizeof overhang-1,px,white);
            CHECK(!memcmp(target->pixels,replay->pixels,bytes));
            s.config.align=RMGUI_DATEPICKER_ALIGN_CENTER;
        } else {
            check_centered(cpu,l.title);
        }
        rmgui_rect_t clips[]={canvas,{l.previous.x+l.previous.w/2,bounds.y+4,bounds.w-60,bounds.h-29}};
        for(size_t i=0;i<sizeof clips/sizeof clips[0];++i) {
            rmgui_draw_stream_t stream={.commands=commands,.command_capacity=8192,
                .resources=resources,.resource_capacity=128,.payload=payload.bytes,
                .payload_capacity=sizeof payload.bytes};
            rmgui_target_t t=rmgui_target_record(&stream,canvas.w,canvas.h),ct=rmgui_target_cpu(target);
            if(zoom==RMGUI_DATEPICKER_MONTH && i==0) {
                guard=1;
                rmgui_datepicker_paint_to(&t,font,style,px,&s,&l,canvas);
                CHECK(stream.status==RMGUI_TARGET_REFUSED);
                CHECK(!strcmp(stream.operation,"glyph coverage not prepared"));
                rmgui_target_discard(&stream);
                guard=0;
                t=rmgui_target_record(&stream,canvas.w,canvas.h);
            }
            CHECK(!rmgui_font_prepare_to(font,&t,ascii,95,px));
            rmgui_fb_clear(target,black); rmgui_fb_clear(replay,black);
            guard=1;
            rmgui_datepicker_paint_to(&ct,font,style,px,&s,&l,clips[i]);
            rmgui_datepicker_paint_to(&t,font,style,px,&s,&l,clips[i]);
            CHECK(stream.status==RMGUI_TARGET_OK);
            CHECK(rmgui_target_submit(&stream,replay,NULL,0)==RMGUI_TARGET_OK);
            guard=0;
            CHECK(!memcmp(target->pixels,replay->pixels,bytes));
            if(i==0) {
                CHECK(!memcmp(cpu->pixels,target->pixels,bytes));
            } else {
                for(int y=0;y<canvas.h;++y) for(int x=0;x<canvas.w;++x) {
                    size_t off=((size_t)y*canvas.w+x)*4;
                    int inside=x>=clips[i].x && x<clips[i].x+clips[i].w &&
                        y>=clips[i].y && y<clips[i].y+clips[i].h;
                    const void *expected=inside ? (const void *)(cpu->pixels+off) : &black;
                    CHECK(!memcmp(target->pixels+off,expected,4));
                }
            }
        }
    }
}

static void painting(const char *path) {
    FILE *fp=fopen(path,"rb"); CHECK(fp && !fseek(fp,0,SEEK_END)); long len=ftell(fp); CHECK(len>0 && !fseek(fp,0,SEEK_SET));
    unsigned char *data=malloc((size_t)len); CHECK(data && fread(data,1,(size_t)len,fp)==(size_t)len && !fclose(fp));
    static rmgui_font_t font; CHECK(!rmgui_font_init(&font,data,(size_t)len));
    rmgui_fb_t cpu={0},target={0},replay={0}; CHECK(!rmgui_fb_alloc(&cpu,351,297)); CHECK(!rmgui_fb_alloc(&target,351,297)); CHECK(!rmgui_fb_alloc(&replay,351,297));
    rmgui_style_ext_t ext; static rmgui_style_ext_class_t cls[1]; static rmgui_style_ext_slot_t slots[9]; size_t id=999;
    static rmgui_style_ext_resolved_property_t props[9]; rmgui_style_ext_resolved_t style={props,0,9,0};
    CHECK(!rmgui_style_ext_init(&ext,cls,1,slots,8)); CHECK(rmgui_datepicker_style_register(&ext,&id)==-1 && id==999 && !ext.class_count);
    CHECK(!rmgui_style_ext_init(&ext,cls,1,slots,9)); CHECK(!rmgui_datepicker_style_register(&ext,&id));
    CHECK(!rmgui_style_resolve_class(rmgui_style_builtin(),&ext,id,0,14,100,&style));
    rmgui_datepicker_t s; static rmgui_datepicker_layout_t l; rmgui_datepicker_config_t c=config(); c.mode=RMGUI_DATEPICKER_RANGE;
    CHECK(!rmgui_datepicker_init(&s,&c)); CHECK(!rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,10})); CHECK(!rmgui_datepicker_select(&s,(rmgui_date_t){2024,2,20}));
    s.states=RMGUI_STYLE_STATE_FOCUSED;
    char ascii[96]; for(int i=0;i<95;++i) ascii[i]=(char)(32+i); ascii[95]='\0';
    for(int zoom=0;zoom<3;++zoom) {
        CHECK(!rmgui_datepicker_zoom(&s,(rmgui_datepicker_zoom_t)zoom)); CHECK(!rmgui_datepicker_layout(&s,(rmgui_rect_t){0,0,351,297},&l));
        rmgui_draw_stream_t stream={.commands=commands,.command_capacity=8192,.resources=resources,.resource_capacity=128,.payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
        rmgui_target_t t=rmgui_target_record(&stream,351,297),ct=rmgui_target_cpu(&target);
        CHECK(!rmgui_font_prepare_to(&font,&t,ascii,95,14));
        rmgui_fb_clear(&cpu,(rmgui_color_t){1,2,3,255}); rmgui_fb_clear(&target,(rmgui_color_t){1,2,3,255}); rmgui_fb_clear(&replay,(rmgui_color_t){1,2,3,255});
        rmgui_rect_t clip={3,4,343,289};
        /* Warm the CPU glyph cache, then deny allocations for all variants. */
        rmgui_datepicker_paint(&cpu,&font,&style,14,&s,&l,clip);
        guard=1;
        rmgui_datepicker_paint(&cpu,&font,&style,14,&s,&l,clip);
        rmgui_datepicker_paint_to(&ct,&font,&style,14,&s,&l,clip);
        CHECK(!memcmp(cpu.pixels,target.pixels,351*297*4));
        rmgui_datepicker_paint_to(&t,&font,&style,14,&s,&l,clip); CHECK(stream.status==RMGUI_TARGET_OK);
        CHECK(rmgui_target_submit(&stream,&replay,NULL,0)==RMGUI_TARGET_OK);
        CHECK(!memcmp(cpu.pixels,replay.pixels,351*297*4));
        guard=0;
        for(size_t i=0;i<351*297*4;++i) digest=(digest^cpu.pixels[i])*16777619u;
    }
    centered_painting(&font,&style,&cpu,&target,&replay,ascii);
    /* Bounded target refusal is latched, not an allocation fallback. */
    rmgui_draw_stream_t small={0}; rmgui_target_t tiny=rmgui_target_record(&small,351,297);
    guard=1;
    rmgui_datepicker_paint_to(&tiny,NULL,&style,14,&s,&l,(rmgui_rect_t){0,0,351,297});
    CHECK(small.status!=RMGUI_TARGET_OK); rmgui_target_discard(&small);
    guard=0;
    rmgui_font_fini(&font); free(data); rmgui_fb_free(&cpu); rmgui_fb_free(&target); rmgui_fb_free(&replay);
}
int main(int argc,char **argv) {
    int dig=argc>1 && !strcmp(argv[1],"--digest"); const char *font=argc>1+dig?argv[1+dig]:"assets/fonts/NotoSans-Regular.ttf";
    exhaustive(); refusals(); interactions(); accessibility(); painting(font);
    if(dig) printf("digest=%08x\n",digest);
    else puts("datepicker: Gregorian/ISO 1900..2400, seven week starts, limits, ranges, disabled dates, zoom, input, time, accessibility, ink centering, allocation guards, CPU/target/record parity PASS");
    return 0;
}
