#include "datepicker.h"
#include "paint_internal.h"
#include "ui_internal.h"
#include <limits.h>
#include <string.h>

static int leap(int y) { return y % 4 == 0 && (y % 100 != 0 || y % 400 == 0); }
static int month_days(int y, int m)
{
    static const unsigned char days[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
    return days[m - 1] + (m == 2 && leap(y));
}
int rmgui_date_valid(rmgui_date_t d)
{
    return d.year >= 1 && d.year <= 9999 && d.month >= 1 && d.month <= 12 &&
           d.day >= 1 && d.day <= month_days(d.year, d.month);
}
/* March-based 400-year eras; this domain keeps all divisions nonnegative. */
static int serial(rmgui_date_t d)
{
    int y = d.year - (d.month <= 2), era = y / 400;
    int yoe = y - era * 400, m = d.month + (d.month > 2 ? -3 : 9);
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 +
           (153 * m + 2) / 5 + d.day - 1 - 719468;
}
int rmgui_date_days_from_civil(rmgui_date_t d, int *out)
{
    if (!out || !rmgui_date_valid(d)) return -1;
    *out = serial(d);
    return 0;
}
int rmgui_date_civil_from_days(int z, rmgui_date_t *out)
{
    int era, doe, yoe, y, doy, mp;
    rmgui_date_t d;
    if (!out || z < -719162 || z > 2932896) return -1;
    z += 719468;
    era = z / 146097; doe = z - era * 146097;
    yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = yoe + era * 400;
    doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    mp = (5 * doy + 2) / 153;
    d.day = doy - (153 * mp + 2) / 5 + 1;
    d.month = mp + (mp < 10 ? 3 : -9);
    d.year = y + (d.month <= 2);
    *out = d;
    return 0;
}
static int weekday(int z) { int n = (z + 4) % 7; return n < 0 ? n + 7 : n; }
int rmgui_date_iso_week(rmgui_date_t d, rmgui_iso_week_t *out)
{
    rmgui_iso_week_t w;
    int z, thursday, jan4;
    if (!out || !rmgui_date_valid(d)) return -1;
    z = serial(d); w.weekday = (weekday(z) + 6) % 7 + 1;
    thursday = z + 4 - w.weekday;
    w.year = d.year;
    if (thursday < serial((rmgui_date_t){d.year,1,1})) --w.year;
    else if (d.year < 9999 && thursday >= serial((rmgui_date_t){d.year+1,1,1})) ++w.year;
    jan4 = serial((rmgui_date_t){w.year,1,4});
    w.week = (thursday - (jan4 + 3 - (weekday(jan4) + 6) % 7)) / 7 + 1;
    *out = w;
    return 0;
}
static int enabled(const rmgui_datepicker_t *s, int day)
{
    rmgui_date_t d;
    if (day < s->minimum || day > s->maximum) return 0;
    if (!s->config.disabled) return 1;
    rmgui_date_civil_from_days(day, &d);
    return !s->config.disabled(s->config.user, d);
}
int rmgui_datepicker_init(rmgui_datepicker_t *s, const rmgui_datepicker_config_t *c)
{
    rmgui_datepicker_t n = {0};
    size_t i;
    if (!s || !c || !c->months || !c->weekdays || c->month_count < 12 ||
        c->weekday_count < 7 || c->week_start < 0 || c->week_start > 6 ||
        !rmgui_date_valid(c->minimum) || !rmgui_date_valid(c->maximum) ||
        !rmgui_date_valid(c->initial) || (c->show_today && !rmgui_date_valid(c->today)) ||
        c->mode > RMGUI_DATEPICKER_RANGE || c->mode < RMGUI_DATEPICKER_SINGLE ||
        c->seconds < 0 || c->seconds > 86399 ||
        c->align < RMGUI_DATEPICKER_ALIGN_START || c->align > RMGUI_DATEPICKER_ALIGN_CENTER) return -1;
    for (i = 0; i < 12; ++i) if (!c->months[i]) return -1;
    for (i = 0; i < 7; ++i) if (!c->weekdays[i]) return -1;
    n.config = *c; n.minimum = serial(c->minimum); n.maximum = serial(c->maximum);
    n.focus = serial(c->initial);
    if (n.minimum > n.maximum || !enabled(&n, n.focus)) return -1;
    n.year = c->initial.year; n.month = c->initial.month;
    n.seconds = c->seconds; n.hover = n.pressed = -1;
    *s = n;
    return 0;
}
static int cell_day(const rmgui_datepicker_t *s, size_t i)
{
    int first = serial((rmgui_date_t){s->year,s->month,1});
    return first - (weekday(first) - s->config.week_start + 7) % 7 + (int)i;
}
static int zoom_year(const rmgui_datepicker_t *s, size_t i)
{ return s->year / 10 * 10 - 1 + (int)i; }
static int zoom_enabled(const rmgui_datepicker_t *s, size_t i)
{
    int y = s->zoom == RMGUI_DATEPICKER_YEAR ? s->year : zoom_year(s, i);
    int m = s->zoom == RMGUI_DATEPICKER_YEAR ? (int)i + 1 : 1;
    int endm = s->zoom == RMGUI_DATEPICKER_YEAR ? m : 12;
    int a, b, z;
    if (y < 1 || y > 9999) return 0;
    a = serial((rmgui_date_t){y,m,1});
    b = serial((rmgui_date_t){y,endm,month_days(y,endm)});
    if (a < s->minimum) a = s->minimum;
    if (b > s->maximum) b = s->maximum;
    if (!s->config.disabled) return a <= b;
    for (z = a; z <= b; ++z) if (enabled(s,z)) return 1;
    return 0;
}
int rmgui_datepicker_cells(const rmgui_datepicker_t *s, rmgui_datepicker_cell_t *out, size_t cap)
{
    size_t i;
    if (!s || !out || cap < 42) return -1;
    for (i = 0; i < 42; ++i) {
        rmgui_datepicker_cell_t c = {0};
        c.serial = cell_day(s,i);
        c.valid = rmgui_date_civil_from_days(c.serial,&c.date) == 0;
        if (c.valid) {
            c.in_month = c.date.month == s->month && c.date.year == s->year;
            c.disabled = !enabled(s,c.serial);
            c.selected = s->selected && c.serial >= s->first && c.serial <= s->last;
            c.today = s->config.show_today && c.serial == serial(s->config.today);
            c.focused = c.serial == s->focus;
        }
        out[i] = c;
    }
    return 0;
}
static rmgui_rect_t tile(rmgui_rect_t r, int col, int row, int cols, int rows)
{
    int x = (int)((int64_t)r.w * col / cols), y = (int)((int64_t)r.h * row / rows);
    int right = (int)((int64_t)r.w * (col + 1) / cols);
    int bottom = (int)((int64_t)r.h * (row + 1) / rows);
    return (rmgui_rect_t){r.x+x,r.y+y,right-x,bottom-y};
}
int rmgui_datepicker_layout(const rmgui_datepicker_t *s, rmgui_rect_t r, rmgui_datepicker_layout_t *out)
{
    rmgui_datepicker_layout_t l = {0};
    rmgui_rect_t grid, header, names, time;
    int rows, i, week;
    if (!s || !out || r.w <= 0 || r.h <= 0 ||
        (int64_t)r.x+r.w > INT_MAX || (int64_t)r.y+r.h > INT_MAX) return -1;
    l.bounds = r; rows = 8 + !!s->config.time_row;
    header = tile(r,0,0,1,rows); names = tile(r,0,1,1,rows);
    l.previous = tile(header,0,0,7,1); l.next = tile(header,6,0,7,1);
    l.title = (rmgui_rect_t){l.previous.x+l.previous.w,header.y,
                           l.next.x-l.previous.x-l.previous.w,header.h};
    grid = r; grid.y = names.y+names.h;
    time = tile(r,0,rows-1,1,rows);
    grid.h = (s->config.time_row ? time.y : r.y+r.h) - grid.y;
    week = !!s->config.iso_weeks && s->zoom == RMGUI_DATEPICKER_MONTH;
    for (i=0;i<7;++i) l.weekdays[i] = tile(names,i+week,0,7+week,1);
    if (s->zoom == RMGUI_DATEPICKER_MONTH) {
        for(i=0;i<42;++i) l.cells[i] = tile(grid,i%7+week,i/7,7+week,6);
        if(week) for(i=0;i<6;++i) l.weeks[i] = tile(grid,0,i,8,6);
    } else {
        grid.y = names.y; grid.h = (s->config.time_row ? time.y : r.y+r.h)-grid.y;
        for(i=0;i<12;++i) l.cells[i] = tile(grid,i%3,i/3,3,4);
    }
    if(s->config.time_row) for(i=0;i<6;++i) l.time[i] = tile(time,i,0,6,1);
    *out = l;
    return 0;
}
static void follow(rmgui_datepicker_t *s, int day)
{
    rmgui_date_t d;
    rmgui_date_civil_from_days(day,&d);
    s->focus = day; s->year = d.year; s->month = d.month;
}
int rmgui_datepicker_select(rmgui_datepicker_t *s, rmgui_date_t d)
{
    int z, a, b, i;
    if (!s || !rmgui_date_valid(d) || (s->states & RMGUI_STYLE_STATE_DISABLED)) return -1;
    z = serial(d);
    if (!enabled(s,z)) return -1;
    a = b = z;
    if(s->config.mode == RMGUI_DATEPICKER_RANGE && s->pending) {
        a = z < s->anchor ? z : s->anchor;
        b = z > s->anchor ? z : s->anchor;
        if(s->config.disabled) for(i=a;i<=b;++i) if(!enabled(s,i)) return -1;
    }
    s->first=a; s->last=b; s->selected=1;
    if(s->config.mode == RMGUI_DATEPICKER_RANGE) {
        if(!s->pending) s->anchor=z;
        s->pending = !s->pending;
    }
    follow(s,z); s->time_part=0;
    return 0;
}
int rmgui_datepicker_navigate(rmgui_datepicker_t *s, int steps)
{
    rmgui_date_t d;
    int64_t index;
    int y,m,day,a,b,z;
    if(!s || (s->states & RMGUI_STYLE_STATE_DISABLED)) return -1;
    index = (int64_t)(s->year-1)*12+s->month-1;
    index += (int64_t)steps*(s->zoom == RMGUI_DATEPICKER_MONTH ? 1 :
                              s->zoom == RMGUI_DATEPICKER_YEAR ? 12 : 120);
    if(index<0 || index>=9999*12) return -1;
    y=(int)(index/12)+1; m=(int)(index%12)+1;
    rmgui_date_civil_from_days(s->focus,&d);
    day=d.day; if(day>month_days(y,m)) day=month_days(y,m);
    a=serial((rmgui_date_t){y,m,1}); b=a+month_days(y,m)-1;
    if(s->zoom != RMGUI_DATEPICKER_MONTH) {
        a=serial((rmgui_date_t){y,1,1}); b=serial((rmgui_date_t){y,12,31});
        if(s->zoom == RMGUI_DATEPICKER_DECADE) {
            int end=y/10*10+9, start=y/10*10;
            if(start<1) start=1;
            if(end>9999) end=9999;
            a=serial((rmgui_date_t){start,1,1}); b=serial((rmgui_date_t){end,12,31});
        }
    }
    if(a<s->minimum) a=s->minimum;
    if(b>s->maximum) b=s->maximum;
    z=serial((rmgui_date_t){y,m,day});
    if(z<a) z=a;
    if(z>b) z=b;
    if(a>b) return -1;
    if(!enabled(s,z)) {
        int found=0, distance;
        for(distance=1; z-distance>=a || z+distance<=b; ++distance) {
            if(z+distance<=b && enabled(s,z+distance)) { z+=distance; found=1; break; }
            if(z-distance>=a && enabled(s,z-distance)) { z-=distance; found=1; break; }
        }
        if(!found) return -1;
    }
    follow(s,z);
    return 0;
}
int rmgui_datepicker_zoom(rmgui_datepicker_t *s, rmgui_datepicker_zoom_t z)
{
    if(!s || z<RMGUI_DATEPICKER_MONTH || z>RMGUI_DATEPICKER_DECADE ||
       (s->states & RMGUI_STYLE_STATE_DISABLED)) return -1;
    s->zoom=z; s->hover=s->pressed=-1;
    return 0;
}
int rmgui_datepicker_time(rmgui_datepicker_t *s, int part, int steps)
{
    int value,unit,mod,next;
    if(!s || !s->config.time_row || part<1 || part>3 ||
       (s->states & RMGUI_STYLE_STATE_DISABLED)) return -1;
    unit=part==1?3600:part==2?60:1; mod=part==1?24:60;
    value=s->seconds/unit%mod; next=(value+steps%mod+mod)%mod;
    s->seconds+=(next-value)*unit;
    return 0;
}
static int activate(rmgui_datepicker_t *s, size_t item)
{
    if(item<42) {
        if(s->zoom == RMGUI_DATEPICKER_MONTH) {
            rmgui_date_t d;
            if(rmgui_date_civil_from_days(cell_day(s,item),&d)) return -1;
            return rmgui_datepicker_select(s,d);
        } else {
            int y,m,a,b,z;
            if(item>=12 || !zoom_enabled(s,item)) return -1;
            y=s->zoom==RMGUI_DATEPICKER_YEAR?s->year:zoom_year(s,item);
            m=s->zoom==RMGUI_DATEPICKER_YEAR?(int)item+1:s->month;
            a=serial((rmgui_date_t){y,m,1}); b=a+month_days(y,m)-1;
            if(a<s->minimum) a=s->minimum;
            if(b>s->maximum) b=s->maximum;
            for(z=a;z<=b;++z) if(enabled(s,z)) break;
            if(z>b && s->zoom==RMGUI_DATEPICKER_DECADE) {
                a=serial((rmgui_date_t){y,1,1}); b=serial((rmgui_date_t){y,12,31});
                if(a<s->minimum) a=s->minimum;
                if(b>s->maximum) b=s->maximum;
                for(z=a;z<=b;++z) if(enabled(s,z)) break;
            }
            if(z>b) return -1;
            follow(s,z); --s->zoom;
            return 0;
        }
    }
    if(item==42 || item==44) return rmgui_datepicker_navigate(s,item==42?-1:1);
    if(item==43) return rmgui_datepicker_zoom(s,s->zoom<RMGUI_DATEPICKER_DECADE?s->zoom+1:s->zoom);
    if(item<=50 && item>=45) {
        int part=(int)(item-45)/2+1;
        int ok=rmgui_datepicker_time(s,part,(item-45)%2?1:-1);
        if(!ok) s->time_part=(unsigned char)part;
        return ok;
    }
    return -1;
}
static int hit(rmgui_rect_t r,int x,int y)
{ return r.w>0 && r.h>0 && x>=r.x && y>=r.y && (int64_t)x-r.x<r.w && (int64_t)y-r.y<r.h; }
static int item_at(const rmgui_datepicker_t *s,const rmgui_datepicker_layout_t *l,int x,int y)
{
    int i,n=s->zoom==RMGUI_DATEPICKER_MONTH?42:12;
    if(hit(l->previous,x,y)) return 42;
    if(hit(l->title,x,y)) return 43;
    if(hit(l->next,x,y)) return 44;
    for(i=0;i<n;++i) if(hit(l->cells[i],x,y)) return i;
    if(s->config.time_row) for(i=0;i<6;++i) if(hit(l->time[i],x,y)) return 45+i;
    return -1;
}
static void changed(rmgui_input_result_t *r, int ok, int value)
{
    r->consumed=1; r->repaint=ok==0;
    r->kind=ok?RMGUI_INPUT_RESULT_REFUSED:RMGUI_INPUT_RESULT_CHANGE;
    r->value=ok?0:value;
}
static int move_focus(rmgui_datepicker_t *s,int target,int direction)
{
    if(target<s->minimum || target>s->maximum) return -1;
    while(!enabled(s,target)) {
        target+=direction;
        if(target<s->minimum || target>s->maximum) return -1;
    }
    follow(s,target);
    return 0;
}
static void key_input(rmgui_datepicker_t *s,const rmgui_input_t *in,rmgui_input_result_t *r)
{
    rmgui_input_key_t key=in->u.key.key;
    unsigned mods=in->u.key.mods;
    int delta=0,target,ok=0;
    rmgui_date_t d;
    if(key==RMGUI_INPUT_KEY_TAB && s->config.time_row) {
        s->time_part=(unsigned char)((s->time_part+((mods&RMGUI_INPUT_MOD_SHIFT)?3:1))%4);
        r->consumed=r->repaint=1; return;
    }
    if((mods&RMGUI_INPUT_MOD_CTRL) && (key==RMGUI_INPUT_KEY_UP || key==RMGUI_INPUT_KEY_DOWN)) {
        int zoom=s->zoom+(key==RMGUI_INPUT_KEY_UP?1:-1);
        if(zoom>=0 && zoom<=2) rmgui_datepicker_zoom(s,(rmgui_datepicker_zoom_t)zoom);
        r->consumed=r->repaint=1; return;
    }
    if(s->time_part && s->config.time_row) {
        if(key==RMGUI_INPUT_KEY_UP || key==RMGUI_INPUT_KEY_DOWN) {
            ok=rmgui_datepicker_time(s,s->time_part,key==RMGUI_INPUT_KEY_UP?1:-1);
            changed(r,ok,s->seconds); return;
        }
        if(key==RMGUI_INPUT_KEY_LEFT || key==RMGUI_INPUT_KEY_RIGHT) {
            s->time_part=(unsigned char)(1+(s->time_part-1+(key==RMGUI_INPUT_KEY_LEFT?2:1))%3);
            r->consumed=r->repaint=1; return;
        }
    }
    if(key==RMGUI_INPUT_KEY_ESCAPE) {
        if(s->pending) { s->pending=0; s->selected=0; r->kind=RMGUI_INPUT_RESULT_CANCEL; }
        else if(s->zoom>RMGUI_DATEPICKER_MONTH) --s->zoom;
        r->consumed=r->repaint=1; return;
    }
    if(key==RMGUI_INPUT_KEY_ENTER || key==RMGUI_INPUT_KEY_SPACE) {
        size_t item;
        if(s->zoom==RMGUI_DATEPICKER_MONTH) {
            rmgui_date_civil_from_days(s->focus,&d);
            ok=rmgui_datepicker_select(s,d);
        } else {
            item=s->zoom==RMGUI_DATEPICKER_YEAR?(size_t)(s->month-1):(size_t)(s->year%10+1);
            ok=activate(s,item);
        }
        changed(r,ok,s->focus); return;
    }
    if(key==RMGUI_INPUT_KEY_PAGE_UP || key==RMGUI_INPUT_KEY_PAGE_DOWN) {
        int steps=key==RMGUI_INPUT_KEY_PAGE_UP?-1:1;
        if(s->zoom==RMGUI_DATEPICKER_MONTH && (mods&(RMGUI_INPUT_MOD_SHIFT|RMGUI_INPUT_MOD_CTRL))) steps*=12;
        ok=rmgui_datepicker_navigate(s,steps); r->consumed=1; r->repaint=!ok; return;
    }
    if(key==RMGUI_INPUT_KEY_LEFT) delta=-1;
    if(key==RMGUI_INPUT_KEY_RIGHT) delta=1;
    if(key==RMGUI_INPUT_KEY_UP) delta=s->zoom==RMGUI_DATEPICKER_MONTH?-7:-3;
    if(key==RMGUI_INPUT_KEY_DOWN) delta=s->zoom==RMGUI_DATEPICKER_MONTH?7:3;
    if(s->zoom!=RMGUI_DATEPICKER_MONTH) {
        if(delta) {
            rmgui_datepicker_zoom_t zoom=s->zoom;
            s->zoom=zoom==RMGUI_DATEPICKER_YEAR?RMGUI_DATEPICKER_MONTH:RMGUI_DATEPICKER_YEAR;
            ok=rmgui_datepicker_navigate(s,delta); s->zoom=zoom;
            r->consumed=1; r->repaint=!ok;
        }
        return;
    }
    target=s->focus+delta;
    if(key==RMGUI_INPUT_KEY_HOME || key==RMGUI_INPUT_KEY_END) {
        if(mods&RMGUI_INPUT_MOD_CTRL) {
            target=serial((rmgui_date_t){s->year,s->month,key==RMGUI_INPUT_KEY_HOME?1:month_days(s->year,s->month)});
        } else {
            target=s->focus-(weekday(s->focus)-s->config.week_start+7)%7;
            if(key==RMGUI_INPUT_KEY_END) target+=6;
        }
        delta=key==RMGUI_INPUT_KEY_HOME?-1:1;
    }
    if(delta) { ok=move_focus(s,target,delta<0?-1:1); r->consumed=1; r->repaint=!ok; }
}
rmgui_input_result_t rmgui_datepicker_input(rmgui_datepicker_t *s,
    const rmgui_datepicker_layout_t *l,const rmgui_input_t *in)
{
    rmgui_input_result_t r={0};
    int oldhover,oldpressed,item,disabled;
    if(!s || !l || !in) return r;
    oldhover=s->hover; oldpressed=s->pressed;
    disabled=!!(s->states&RMGUI_STYLE_STATE_DISABLED);
    if(disabled) s->pressed=-1;
    switch(in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        item=item_at(s,l,in->u.pointer.x,in->u.pointer.y); s->hover=item;
        if(item>=0) r.cursor=RMGUI_CURSOR_POINTER;
        if(in->kind==RMGUI_INPUT_KIND_POINTER_PRESS && item>=0) {
            r.consumed=1;
            if(disabled || (item<42 && (s->zoom==RMGUI_DATEPICKER_MONTH?!enabled(s,cell_day(s,(size_t)item)):!zoom_enabled(s,(size_t)item))))
                r.kind=RMGUI_INPUT_RESULT_REFUSED;
            else s->pressed=item;
        }
        if(in->kind==RMGUI_INPUT_KIND_POINTER_RELEASE && s->pressed>=0) {
            int pressed=s->pressed;
            s->pressed=-1; r.consumed=1;
            if(item==pressed) {
                int ok=activate(s,(size_t)item);
                changed(&r,ok,item>=45?s->seconds:s->focus);
            }
        }
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE: s->hover=s->pressed=-1; break;
    case RMGUI_INPUT_KIND_KEY: if(!disabled) key_input(s,in,&r); break;
    case RMGUI_INPUT_KIND_FOCUS_IN:
        s->states|=RMGUI_STYLE_STATE_FOCUSED; r.consumed=r.repaint=1; break;
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        s->states&=~RMGUI_STYLE_STATE_FOCUSED; s->pressed=-1; r.consumed=r.repaint=1; break;
    default: break;
    }
    r.captured=s->pressed>=0;
    r.repaint|=oldhover!=s->hover || oldpressed!=s->pressed;
    return r;
}

int rmgui_datepicker_style_register(rmgui_style_ext_t *ext,size_t *id)
{
    static const char *const names[9]={"background","text","selection","selection-text","disabled","today","focus","border","muted"};
    static const rmgui_color_t colors[9]={{32,36,42,255},{232,235,239,255},
        {53,111,196,255},{255,255,255,255},{102,106,112,255},{231,174,67,255},
        {255,255,255,255},{98,104,112,255},{146,153,163,255}};
    rmgui_style_ext_property_t props[9];
    rmgui_style_ext_value_t values[9];
    size_t i;
    if(!ext || !id) return -1;
    memset(props,0,sizeof(props)); memset(values,0,sizeof(values));
    for(i=0;i<9;++i) { props[i].name=names[i]; props[i].kind=RMGUI_STYLE_EXT_COLOR;
        values[i].kind=RMGUI_STYLE_EXT_COLOR; values[i].color=colors[i]; }
    return rmgui_style_ext_register(ext,"datepicker",props,values,9,id);
}
static void number(char *buf,int n,int digits)
{
    char rev[12]; int i=0,j=0;
    do { rev[i++]=(char)('0'+n%10); n/=10; } while(n);
    while(i<digits) rev[i++]='0';
    while(i) buf[j++]=rev[--i];
    buf[j]='\0';
}

static void title_number(const rmgui_datepicker_t *s, char *buf)
{
    if (s->zoom != RMGUI_DATEPICKER_DECADE) {
        number(buf, s->year, 4);
        return;
    }
    int base = s->year / 10 * 10;
    number(buf, base, 4);
    buf[4] = '-';
    number(buf + 5, base + 9, 4);
}

static const char *weekday_label(const rmgui_datepicker_t *s, size_t col)
{ return s->config.weekdays[(col + (size_t)s->config.week_start) % 7]; }

static int week_label(const rmgui_datepicker_t *s, size_t row, char *buf)
{
    rmgui_iso_week_t w;
    rmgui_date_t d;
    /* The ISO row label belongs to its Thursday, even in Sunday-first rows. */
    int z = cell_day(s, row * 7), offset = (4 - weekday(z) + 7) % 7;
    if (rmgui_date_civil_from_days(z + offset, &d) || rmgui_date_iso_week(d, &w))
        return -1;
    number(buf, w.week, 2);
    return 0;
}

static void time_label(const rmgui_datepicker_t *s, size_t i, char *buf)
{
    int part = (int)i / 2 + 1, unit = part == 1 ? 3600 : part == 2 ? 60 : 1;
    buf[0] = i % 2 ? '+' : '-';
    number(buf + 1, s->seconds / unit % (part == 1 ? 24 : 60), 2);
}

static int calendar_font_px(const rmgui_ui_t *ui, const rmgui_datepicker_t *s)
{
    int scale = rmgui__ui_scale(ui), logical = rmgui__ui_font_px(ui);
    if (!s || s->year < 1 || s->year > 9999 || s->month < 1 || s->month > 12 ||
        (unsigned)s->zoom > RMGUI_DATEPICKER_DECADE ||
        !s->config.months || s->config.month_count < 12 ||
        !s->config.weekdays || s->config.weekday_count < 7 ||
        (unsigned)s->config.week_start > 6 || (unsigned)s->seconds > 86399 ||
        scale < 1 || scale > 400 || logical < 1)
        return -1;
    int64_t device = ((int64_t)logical * scale + 50) / 100;
    return device >= 1 && device <= 512 ? (int)device : -1;
}

static int prepare_label(const rmgui_ui_t *ui, const char *label, int px)
{ return label ? rmgui__ui_prepare_text(ui, label, strlen(label), px) : 0; }

static int prepare_days(const rmgui_ui_t *ui, const rmgui_datepicker_t *s, int px)
{
    char buf[12];
    int first = cell_day(s, 0);
    for (int i = 0; i < 42; ++i) {
        rmgui_date_t day;
        if (rmgui_date_civil_from_days(first + i, &day)) continue;
        number(buf, day.day, 1);
        if (prepare_label(ui, buf, px)) return -1;
    }
    if (s->config.iso_weeks)
        for (size_t i = 0; i < 6; ++i)
            if (week_label(s, i, buf) == 0 && prepare_label(ui, buf, px)) return -1;
    return 0;
}

int rmgui_datepicker_prepare(const rmgui_ui_t *ui, const rmgui_datepicker_t *s)
{
    char buf[12];
    if (!ui || !ui->target) return -1;
    int px = calendar_font_px(ui, s);
    if (px < 0) return -1;
    if (!rmgui__ui_has_record_font(ui)) return 0;
    title_number(s, buf);
    if (prepare_label(ui, "<", px) || prepare_label(ui, ">", px) ||
        prepare_label(ui, buf, px)) return -1;
    if (s->zoom == RMGUI_DATEPICKER_MONTH) {
        if (prepare_label(ui, s->config.months[s->month - 1], px)) return -1;
        for (size_t i = 0; i < 7; ++i)
            if (prepare_label(ui, weekday_label(s, i), px)) return -1;
        if (prepare_days(ui, s, px)) return -1;
    } else for (size_t i = 0; i < 12; ++i) {
        const char *label = s->config.months[i];
        if (s->zoom == RMGUI_DATEPICKER_DECADE) {
            int year = zoom_year(s, i);
            if (year < 1 || year > 9999) continue;
            number(buf, year, 4);
            label = buf;
        }
        if (prepare_label(ui, label, px)) return -1;
    }
    if (s->config.time_row) for (size_t i = 0; i < 6; ++i) {
        time_label(s, i, buf);
        if (prepare_label(ui, buf, px)) return -1;
    }
    return 0;
}

static void fill(rmgui_target_t *t,rmgui_rect_t r,rmgui_rect_t clip,rmgui_color_t c)
{ rmgui_draw_fill_rect_to(t,rmgui_rect_intersect(r,clip),c); }
static void outline(rmgui_target_t *t,rmgui_rect_t r,rmgui_rect_t clip,rmgui_color_t c)
{
    if(r.w<=0 || r.h<=0) return;
    fill(t,(rmgui_rect_t){r.x,r.y,r.w,1},clip,c);
    fill(t,(rmgui_rect_t){r.x,r.y+r.h-1,r.w,1},clip,c);
    fill(t,(rmgui_rect_t){r.x,r.y,1,r.h},clip,c);
    fill(t,(rmgui_rect_t){r.x+r.w-1,r.y,1,r.h},clip,c);
}
static void text(rmgui_target_t *t,rmgui_font_t *f,rmgui_rect_t r,rmgui_rect_t clip,
                 const char *str,int px,rmgui_color_t c,rmgui_datepicker_align_t align)
{
    int64_t x, y;
    size_t len;
    if(!f || !str || r.w<=0 || r.h<=0) return;
    x=(int64_t)r.x+2; y=(int64_t)r.y+(r.h-px)/2;
    if(y<INT_MIN) y=INT_MIN;
    len=strlen(str);
    if(align==RMGUI_DATEPICKER_ALIGN_CENTER) {
        rmgui__font_draw_centered_to(f,t,rmgui_rect_intersect(r,clip),r.x,r.w,(int)y,str,len,px,c);
        return;
    }
    if(x>INT_MAX) x=INT_MAX;
    rmgui_paint_text_to(t,f,r,clip,(int)x,(int)y,str,len,px,c);
}
static int calendar_paint(rmgui_target_t *t,rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style,int px,const rmgui_datepicker_t *s,
    const rmgui_datepicker_layout_t *l,rmgui_rect_t clip)
{
    rmgui_color_t c[9]; size_t i,n;
    rmgui_datepicker_cell_t cells[42];
    char buf[12];
    if(!t || !style || !s || !l || px<1 || px>512) return -1;
    for(i=0;i<9;++i) {
        const rmgui_style_ext_resolved_property_t *p=rmgui_style_ext_get(style,i);
        if(!p || p->kind!=RMGUI_STYLE_EXT_COLOR) return -1;
        c[i]=p->color;
    }
    clip=rmgui_rect_intersect(l->bounds,clip);
    fill(t,l->bounds,clip,c[0]); outline(t,l->bounds,clip,c[7]);
    text(t,font,l->previous,clip,"<",px,c[1],s->config.align); text(t,font,l->next,clip,">",px,c[1],s->config.align);
    title_number(s,buf);
    if(s->zoom==RMGUI_DATEPICKER_MONTH) {
        rmgui_rect_t left=l->title, right=l->title;
        int split=(int)((int64_t)left.w*2/3);
        left.w=split; right.x+=split; right.w-=split;
        text(t,font,left,clip,s->config.months[s->month-1],px,c[1],s->config.align);
        text(t,font,right,clip,buf,px,c[1],s->config.align);
        for(i=0;i<7;++i) text(t,font,l->weekdays[i],clip,weekday_label(s,i),px,c[8],s->config.align);
    } else text(t,font,l->title,clip,buf,px,c[1],s->config.align);
    if(s->zoom==RMGUI_DATEPICKER_MONTH) rmgui_datepicker_cells(s,cells,42);
    n=s->zoom==RMGUI_DATEPICKER_MONTH?42:12;
    for(i=0;i<n;++i) {
        rmgui_rect_t r=l->cells[i];
        int selected,disabled,focused,valid=1;
        const char *label=buf;
        if(s->zoom==RMGUI_DATEPICKER_MONTH) {
            valid=cells[i].valid; selected=cells[i].selected; disabled=cells[i].disabled;
            focused=cells[i].focused; number(buf,cells[i].date.day,1);
        } else {
            int y=zoom_year(s,i);
            selected=s->zoom==RMGUI_DATEPICKER_YEAR?(int)i+1==s->month:y==s->year;
            focused=selected; disabled=!zoom_enabled(s,i);
            if(s->zoom==RMGUI_DATEPICKER_YEAR) label=s->config.months[i];
            else { valid=y>=1 && y<=9999; if(valid) number(buf,y,4); }
        }
        if(!valid) continue;
        disabled|=!!(s->states&RMGUI_STYLE_STATE_DISABLED);
        if(selected) fill(t,r,clip,c[2]);
        if((int)i==s->hover) outline(t,r,clip,c[7]);
        if(s->zoom==RMGUI_DATEPICKER_MONTH && cells[i].today && r.h>1)
            fill(t,(rmgui_rect_t){r.x,r.y+r.h-2,r.w,2},clip,c[5]);
        if(focused && !s->time_part && (s->states&RMGUI_STYLE_STATE_FOCUSED)) outline(t,r,clip,c[6]);
        text(t,font,r,clip,label,px,disabled?c[4]:selected?c[3]:
            s->zoom==RMGUI_DATEPICKER_MONTH && !cells[i].in_month?c[8]:c[1],s->config.align);
    }
    if(s->config.iso_weeks && s->zoom==RMGUI_DATEPICKER_MONTH) for(i=0;i<6;++i)
        if(week_label(s,i,buf)==0) text(t,font,l->weeks[i],clip,buf,px,c[8],s->config.align);
    if(s->config.time_row) for(i=0;i<6;++i) {
        int part=(int)i/2+1;
        time_label(s,i,buf);
        text(t,font,l->time[i],clip,buf,px,(s->states&RMGUI_STYLE_STATE_DISABLED)?c[4]:c[1],s->config.align);
        if(s->time_part==part && (s->states&RMGUI_STYLE_STATE_FOCUSED)) outline(t,l->time[i],clip,c[6]);
    }
    return 0;
}
void rmgui_datepicker_paint_to(rmgui_target_t *t,rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style,int px,const rmgui_datepicker_t *s,
    const rmgui_datepicker_layout_t *l,rmgui_rect_t clip)
{
    (void)calendar_paint(t,font,style,px,s,l,clip);
}

int rmgui_datepicker_draw(const rmgui_ui_t *ui, const rmgui_datepicker_t *s,
    const rmgui_style_ext_resolved_t *style, const rmgui_datepicker_layout_t *layout)
{
    if (!ui) return -1;
    return calendar_paint(ui->target, ui->font, style, calendar_font_px(ui, s), s, layout, ui->clip);
}

void rmgui_datepicker_paint(rmgui_fb_t *fb,rmgui_font_t *font,
    const rmgui_style_ext_resolved_t *style,int px,const rmgui_datepicker_t *s,
    const rmgui_datepicker_layout_t *l,rmgui_rect_t clip)
{
    rmgui_target_t t;
    if(!fb) return;
    t=rmgui_target_cpu(fb);
    rmgui_datepicker_paint_to(&t,font,style,px,s,l,clip);
}
int rmgui_a11y_from_datepicker(const rmgui_datepicker_t *s,size_t item,
    const char *name,rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t r={0};
    if(!s || !out) return -1;
    r.name=name; r.states=RMGUI_A11Y_STATE_FOCUSABLE;
    if(s->states&RMGUI_STYLE_STATE_DISABLED) r.states|=RMGUI_A11Y_STATE_DISABLED;
    if(item==RMGUI_DATEPICKER_GRID) {
        r.role=RMGUI_A11Y_ROLE_GRID;
        if(s->states&RMGUI_STYLE_STATE_FOCUSED) r.states|=RMGUI_A11Y_STATE_FOCUSED;
        r.has_numeric=1; r.minimum=s->minimum; r.maximum=s->maximum; r.value=s->focus; r.step=1;
    } else if(item<42) {
        int selected,focused,disabled;
        r.role=RMGUI_A11Y_ROLE_CELL;
        if(s->zoom==RMGUI_DATEPICKER_MONTH) {
            int z=cell_day(s,item);
            if(z < -719162 || z > 2932896) return -1;
            selected=s->selected && z>=s->first && z<=s->last;
            focused=z==s->focus && !s->time_part; disabled=!enabled(s,z);
            r.value=z;
        } else {
            if(item>=12 || (s->zoom==RMGUI_DATEPICKER_DECADE &&
               (zoom_year(s,item)<1 || zoom_year(s,item)>9999))) return -1;
            selected=s->zoom==RMGUI_DATEPICKER_YEAR?(int)item+1==s->month:zoom_year(s,item)==s->year;
            focused=selected && !s->time_part; disabled=!zoom_enabled(s,item);
        }
        r.pos_in_set=(uint32_t)item+1; r.set_size=s->zoom==RMGUI_DATEPICKER_MONTH?42:12;
        if(selected) r.states|=RMGUI_A11Y_STATE_SELECTED;
        if(focused && (s->states&RMGUI_STYLE_STATE_FOCUSED)) r.states|=RMGUI_A11Y_STATE_FOCUSED;
        if(disabled) r.states|=RMGUI_A11Y_STATE_DISABLED;
    } else if(item>=42 && item<=44) r.role=RMGUI_A11Y_ROLE_BUTTON;
    else if(item>=45 && item<=50 && s->config.time_row) {
        int part=(int)(item-45)/2+1, unit=part==1?3600:part==2?60:1;
        r.role=RMGUI_A11Y_ROLE_SPINBUTTON; r.has_numeric=1; r.minimum=0;
        r.maximum=part==1?23:59; r.value=s->seconds/unit%(part==1?24:60); r.step=1;
        if(s->time_part==part && (s->states&RMGUI_STYLE_STATE_FOCUSED)) r.states|=RMGUI_A11Y_STATE_FOCUSED;
    } else return -1;
    *out=r; return 0;
}
int rmgui_datepicker_a11y_action(rmgui_datepicker_t *s,size_t item,
    int operation,int64_t value,rmgui_input_result_t *out)
{
    rmgui_input_result_t r={0};
    rmgui_a11y_record_t record;
    int ok;
    if(!s || !out || rmgui_a11y_from_datepicker(s,item,NULL,&record)) return -1;
    if(operation < -1 || operation > 3) return 1;
    if(s->states&RMGUI_STYLE_STATE_DISABLED) { changed(&r,-1,0); *out=r; return 0; }
    if(operation==3) {
        if(item==RMGUI_DATEPICKER_GRID) s->time_part=0;
        else if(item<42) {
            if(record.states&RMGUI_A11Y_STATE_DISABLED) { changed(&r,-1,0); *out=r; return 0; }
            if(s->zoom!=RMGUI_DATEPICKER_MONTH) return 1;
            s->focus=(int)record.value; s->time_part=0;
        } else if(item>=45) s->time_part=(unsigned char)((item-45)/2+1);
        else return 1;
        s->states|=RMGUI_STYLE_STATE_FOCUSED; r.consumed=r.repaint=1; *out=r; return 0;
    }
    if(operation==2) {
        if(item==RMGUI_DATEPICKER_GRID) {
            rmgui_date_t d; rmgui_date_civil_from_days(s->focus,&d); ok=rmgui_datepicker_select(s,d);
        } else ok=activate(s,item);
    } else if(operation==0) {
        if(item==RMGUI_DATEPICKER_GRID) {
            rmgui_date_t d;
            if(value<INT_MIN || value>INT_MAX || rmgui_date_civil_from_days((int)value,&d)) return -1;
            ok=rmgui_datepicker_select(s,d);
        } else if(item>=45 && item<=50) {
            int part=(int)(item-45)/2+1,unit=part==1?3600:part==2?60:1;
            if(value<0 || value>(part==1?23:59)) return -1;
            ok=rmgui_datepicker_time(s,part,(int)value-s->seconds/unit%(part==1?24:60));
        } else return 1;
    } else {
        if(item==RMGUI_DATEPICKER_GRID) ok=rmgui_datepicker_navigate(s,operation);
        else if(item>=45 && item<=50) ok=rmgui_datepicker_time(s,(int)(item-45)/2+1,operation);
        else return 1;
    }
    changed(&r,ok,item>=45 && item<=50?s->seconds:s->focus); *out=r; return 0;
}
