#include "spinbox.h"
#include <limits.h>
#include <string.h>
#include "paint_internal.h"
#include "ui_internal.h"

static int config_valid(const rmgui_spinbox_config_t *c)
{
    return c && c->minimum <= c->maximum && c->step > 0 && c->page_step > 0 &&
        c->decimals <= 9 && c->repeat_interval_ms && c->fast_interval_ms;
}
static size_t format_value(char text[24], int64_t value, unsigned decimals)
{
    char reverse[24];
    uint64_t n=value < 0 ? UINT64_C(0)-(uint64_t)value : (uint64_t)value;
    size_t digits=0, at=0;
    do { reverse[digits++]=(char)('0'+n%10); n/=10; } while (n);
    while (digits <= decimals) reverse[digits++]='0';
    if (value < 0) text[at++]='-';
    while (digits) {
        text[at++]=reverse[--digits];
        if (decimals && digits == decimals) text[at++]='.';
    }
    text[at]=0; return at;
}
static int state_valid(const rmgui_spinbox_t *s)
{
    return s && config_valid(&s->config) && s->field.text &&
        s->field.capacity > 0 && s->field.capacity <= RMGUI_FIELD_CAPACITY_MAX &&
        s->field.length <= s->field.capacity &&
        s->value >= s->config.minimum && s->value <= s->config.maximum;
}
int rmgui_spinbox_init(rmgui_spinbox_t *s, char *storage, size_t capacity,
    const rmgui_spinbox_config_t *config, int64_t value)
{
    rmgui_spinbox_t result={0};
    char text[24], bound[24];
    size_t length;
    if (!s || !storage || !config_valid(config) || capacity > RMGUI_FIELD_CAPACITY_MAX ||
        value < config->minimum || value > config->maximum ||
        capacity < format_value(bound,config->minimum,config->decimals) ||
        capacity < format_value(bound,config->maximum,config->decimals)) return -1;
    length=format_value(text,value,config->decimals);
    result.config=*config; result.value=value;
    /* Bind a valid local string first: failure cannot touch caller storage. */
    if (rmgui_field_bind(&result.field,text,sizeof text-1) != 0) return -1;
    result.field.text=storage; result.field.capacity=(uint32_t)capacity;
    memcpy(storage,text,length+1); *s=result; return 0;
}
int rmgui_spinbox_set(rmgui_spinbox_t *s, int64_t value)
{
    char text[24]; size_t length;
    if (!state_valid(s) || value < s->config.minimum || value > s->config.maximum) return -1;
    length=format_value(text,value,s->config.decimals);
    if (rmgui_field_adopt(&s->field,text,length) != 0) return -1;
    s->value=value; return 0;
}
static int parse_value(const rmgui_spinbox_t *s, int64_t *out)
{
    const char *text=s->field.text;
    size_t i=0, length=s->field.length;
    uint64_t n=0, limit;
    unsigned fraction=0;
    int negative=0, point=0, digits=0;
    if (i < length && text[i]=='-') { negative=1; ++i; }
    limit=negative ? UINT64_C(9223372036854775808) : UINT64_C(9223372036854775807);
    for (; i<length; ++i) {
        unsigned char ch=(unsigned char)text[i];
        if (ch=='.' && !point && digits && s->config.decimals) { point=1; continue; }
        if (ch<'0' || ch>'9' || (point && fraction>=s->config.decimals)) return -1;
        if (n > (limit-(uint64_t)(ch-'0'))/10) return -1;
        n=n*10+(uint64_t)(ch-'0'); ++digits;
        if (point) ++fraction;
    }
    if (!digits || (point && !fraction)) return -1;
    while (fraction < s->config.decimals) {
        if (n > limit/10) return -1;
        n*=10; ++fraction;
    }
    {
        int64_t value=negative ? (int64_t)(UINT64_C(0)-n) : (int64_t)n;
        if (value < s->config.minimum || value > s->config.maximum) return -1;
        *out=value;
    }
    return 0;
}
int rmgui_spinbox_commit(rmgui_spinbox_t *s)
{
    int64_t value;
    if (!state_valid(s) || parse_value(s,&value) != 0) return -1;
    return rmgui_spinbox_set(s,value);
}
int rmgui_spinbox_revert(rmgui_spinbox_t *s)
{ return state_valid(s) ? rmgui_spinbox_set(s,s->value) : -1; }
static const rmgui_style_ext_resolved_property_t *property(
    const rmgui_style_ext_resolved_t *ext, const char *name, rmgui_style_ext_kind_t kind)
{
    const rmgui_style_ext_resolved_property_t *p=rmgui_style_ext_get_name(ext,name);
    return p && p->kind==kind ? p : NULL;
}
int rmgui_spinbox_geometry(rmgui_rect_t rect, const rmgui_style_ext_resolved_t *ext,
    rmgui_spinbox_geometry_t *out)
{
    const rmgui_style_ext_resolved_property_t *button=property(ext,"button-width",RMGUI_STYLE_EXT_LENGTH),
        *suffix=property(ext,"suffix-width",RMGUI_STYLE_EXT_LENGTH);
    rmgui_spinbox_geometry_t g;
    int bw, sw;
    if (!out || !button || !suffix || button->integer < 0 || suffix->integer < 0 ||
        !property(ext,"background",RMGUI_STYLE_EXT_COLOR) ||
        !property(ext,"border",RMGUI_STYLE_EXT_COLOR) ||
        !property(ext,"text",RMGUI_STYLE_EXT_COLOR) || rect.w <= 0 || rect.h <= 0 ||
        (int64_t)rect.x+rect.w > INT_MAX || (int64_t)rect.y+rect.h > INT_MAX) return -1;
    bw=button->integer < rect.w ? button->integer : rect.w;
    sw=suffix->integer < rect.w-bw ? suffix->integer : rect.w-bw;
    g.field=(rmgui_rect_t){rect.x,rect.y,rect.w-bw-sw,rect.h};
    g.suffix=(rmgui_rect_t){rect.x+g.field.w,rect.y,sw,rect.h};
    g.increment=(rmgui_rect_t){rect.x+rect.w-bw,rect.y,bw,rect.h/2};
    g.decrement=(rmgui_rect_t){g.increment.x,rect.y+rect.h/2,bw,rect.h-rect.h/2};
    *out=g; return 0;
}
int rmgui_spinbox_layout(const rmgui_spinbox_t *s, const rmgui_style_resolved_t *style,
    const rmgui_style_ext_resolved_t *ext, const rmgui_field_metrics_t *metrics,
    rmgui_rect_t rect, rmgui_field_layout_t *layout)
{
    rmgui_spinbox_geometry_t g;
    if (!state_valid(s) || !style || !metrics || !layout ||
        rmgui_spinbox_geometry(rect,ext,&g) != 0) return -1;
    return rmgui_field_layout(&s->field,metrics,rmgui_paint_content_box(g.field,
        rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD,style)),layout);
}
static int adjust(rmgui_spinbox_t *s, int direction, int64_t amount, uint64_t count)
{
    uint64_t distance=direction>0 ? (uint64_t)s->config.maximum-(uint64_t)s->value :
        (uint64_t)s->value-(uint64_t)s->config.minimum;
    uint64_t step=(uint64_t)amount;
    uint64_t needed=distance/step+(distance%step!=0);
    int64_t value;
    uint64_t revision=s->field.revision;
    int64_t before=s->value;
    if (count >= needed) value=direction>0 ? s->config.maximum : s->config.minimum;
    else {
        /* count < needed, so count * step < distance: exact in uint64. */
        uint64_t moved=count*step;
        value=direction>0 ? (int64_t)((uint64_t)s->value+moved) :
            (int64_t)((uint64_t)s->value-moved);
    }
    (void)rmgui_spinbox_set(s,value);
    return before != s->value || revision != s->field.revision;
}
int rmgui_spinbox_action(rmgui_spinbox_t *s, int direction, int64_t value)
{
    if (!state_valid(s) || direction < -1 || direction > 1 ||
        (s->field.states & RMGUI_STYLE_STATE_DISABLED)) return -1;
    if (!direction) return rmgui_spinbox_set(s,value);
    (void)adjust(s,direction,s->config.step,1); return 0;
}
static void stop_hold(rmgui_spinbox_t *s)
{ s->hold=0; s->held_ms=s->next_repeat_ms=0; }
int rmgui_spinbox_step(rmgui_spinbox_t *s, uint32_t dt)
{
    uint64_t end, count=0, next, acceleration;
    uint32_t slow, fast;
    if (!state_valid(s)) return -1;
    if (!s->hold || !dt) return 0;
    if (s->field.states & RMGUI_STYLE_STATE_DISABLED) { stop_hold(s); return 0; }
    end=s->held_ms+dt;
    next=s->next_repeat_ms; acceleration=s->config.accelerate_ms;
    slow=s->config.repeat_interval_ms; fast=s->config.fast_interval_ms;
    /* Count whole intervals arithmetically, never one loop per repeat. A
     * repeat chooses its next interval by its own elapsed timestamp. */
    if (next <= end && next < acceleration) {
        uint64_t last=end < acceleration-1 ? end : acceleration-1;
        uint64_t n=(last-next)/slow+1;
        count+=n; next+=n*slow;
    }
    if (next <= end) {
        uint64_t n=(end-next)/fast+1;
        count+=n; next+=n*fast;
    }
    s->held_ms=end; s->next_repeat_ms=next;
    return count ? adjust(s,s->hold,s->config.step,count) : 0;
}
rmgui_input_result_t rmgui_spinbox_input(rmgui_spinbox_t *s,
    rmgui_field_layout_t *layout, rmgui_rect_t rect,
    const rmgui_style_ext_resolved_t *ext, const rmgui_input_t *in)
{
    rmgui_input_result_t result={0};
    rmgui_spinbox_geometry_t g;
    int64_t before;
    uint64_t revision;
    int direction=0, page=0, enabled, handled=0;
    if (!state_valid(s) || !layout || !in || rmgui_spinbox_geometry(rect,ext,&g)!=0) return result;
    before=s->value; revision=s->field.revision;
    enabled=!(s->field.states & RMGUI_STYLE_STATE_DISABLED);
    if (!enabled) stop_hold(s);
    if (in->kind==RMGUI_INPUT_KIND_POINTER_RELEASE || in->kind==RMGUI_INPUT_KIND_POINTER_LEAVE ||
        in->kind==RMGUI_INPUT_KIND_FOCUS_OUT) stop_hold(s);
    if (in->kind==RMGUI_INPUT_KIND_POINTER_MOVE && s->hold &&
        !rmgui__paint_contains(s->hold>0?g.increment:g.decrement,in->u.pointer.x,in->u.pointer.y))
        stop_hold(s);
    if (!enabled && in->kind==RMGUI_INPUT_KIND_POINTER_PRESS &&
        rmgui__paint_contains(rect,in->u.pointer.x,in->u.pointer.y)) {
        result.kind=RMGUI_INPUT_RESULT_REFUSED; result.consumed=1; return result;
    }
    if (enabled && in->kind==RMGUI_INPUT_KIND_POINTER_PRESS) {
        if (rmgui__paint_contains(g.increment,in->u.pointer.x,in->u.pointer.y)) direction=1;
        if (rmgui__paint_contains(g.decrement,in->u.pointer.x,in->u.pointer.y)) direction=-1;
        if (direction) {
            s->hold=(int8_t)direction; s->held_ms=0;
            s->next_repeat_ms=s->config.repeat_delay_ms;
        }
    }
    if (enabled && in->kind==RMGUI_INPUT_KIND_KEY) {
        switch (in->u.key.key) {
        case RMGUI_INPUT_KEY_UP: direction=1; break;
        case RMGUI_INPUT_KEY_DOWN: direction=-1; break;
        case RMGUI_INPUT_KEY_PAGE_UP: direction=1; page=1; break;
        case RMGUI_INPUT_KEY_PAGE_DOWN: direction=-1; page=1; break;
        case RMGUI_INPUT_KEY_ENTER:
            if (rmgui_spinbox_commit(s)!=0) { (void)rmgui_spinbox_revert(s); result.kind=RMGUI_INPUT_RESULT_CANCEL; }
            else result.kind=RMGUI_INPUT_RESULT_SUBMIT;
            handled=1; break;
        case RMGUI_INPUT_KEY_ESCAPE:
            (void)rmgui_field_input(&s->field,layout,g.field,in);
            (void)rmgui_spinbox_revert(s); result.kind=RMGUI_INPUT_RESULT_CANCEL; handled=1; break;
        default: break;
        }
    }
    if (enabled && in->kind==RMGUI_INPUT_KIND_WHEEL && in->u.wheel.notches_y &&
        rmgui__paint_contains(rect,in->u.wheel.x,in->u.wheel.y)) {
        int64_t n=in->u.wheel.notches_y;
        (void)adjust(s,n>0?-1:1,s->config.step,(uint64_t)(n<0?-n:n)); handled=1;
    }
    if (direction) { (void)adjust(s,direction,page?s->config.page_step:s->config.step,1); handled=1; }
    if (handled) result.consumed=1;
    else result=rmgui_field_input(&s->field,layout,g.field,in);
    if (enabled && in->kind==RMGUI_INPUT_KIND_FOCUS_OUT) {
        if (rmgui_spinbox_commit(s)!=0) {
            (void)rmgui_spinbox_revert(s); result.kind=RMGUI_INPUT_RESULT_CANCEL;
        }
    }
    if (s->value != before && result.kind!=RMGUI_INPUT_RESULT_SUBMIT) result.kind=RMGUI_INPUT_RESULT_CHANGE;
    result.value=s->value;
    result.captured=(uint8_t)(s->hold || s->field.capture);
    result.repaint=(uint8_t)(result.repaint || before!=s->value || revision!=s->field.revision);
    return result;
}
int rmgui_spinbox_a11y(const rmgui_spinbox_t *s, const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t record={0}; int64_t parsed;
    if (!state_valid(s) || !out) return -1;
    record.role=RMGUI_A11Y_ROLE_SPINBUTTON; record.name=name;
    record.value_text=s->field.text; record.value=s->value;
    record.minimum=s->config.minimum; record.maximum=s->config.maximum;
    record.step=s->config.step; record.has_numeric=1; record.states=RMGUI_A11Y_STATE_FOCUSABLE;
    if (s->field.states & RMGUI_STYLE_STATE_FOCUSED) record.states|=RMGUI_A11Y_STATE_FOCUSED;
    if (s->field.states & RMGUI_STYLE_STATE_DISABLED) record.states|=RMGUI_A11Y_STATE_DISABLED;
    if (parse_value(s,&parsed)!=0) record.states|=RMGUI_A11Y_STATE_INVALID;
    *out=record; return 0;
}
static int paint_spinbox(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, const rmgui_style_ext_resolved_t *ext,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_spinbox_t *s,
    const rmgui_field_layout_t *layout, rmgui_field_caret_t caret)
{
    rmgui_spinbox_geometry_t g;
    rmgui_style_resolved_t chrome={0};
    rmgui_color_t ink;
    if (!target || !font || !style || !layout || !state_valid(s) ||
        rmgui_spinbox_geometry(rect,ext,&g)!=0) return -1;
    chrome.background=property(ext,"background",RMGUI_STYLE_EXT_COLOR)->color;
    chrome.border=property(ext,"border",RMGUI_STYLE_EXT_COLOR)->color;
    chrome.border_width=1;
    ink=property(ext,"text",RMGUI_STYLE_EXT_COLOR)->color;
    rmgui_field_paint_to(target,font,style,g.field,clip,&s->field,layout,caret);
    rmgui_paint_box_clipped_to(target,g.suffix,clip,&chrome);
    if (s->suffix) {
        int64_t y=(int64_t)g.suffix.y+((int64_t)g.suffix.h-style->line_height)/2;
        int text_y=y<INT_MIN?INT_MIN:y>INT_MAX?INT_MAX:(int)y;
        rmgui_paint_text_to(target,font,g.suffix,clip,g.suffix.x,text_y,
            s->suffix,strlen(s->suffix),style->font_px,ink);
    }
    for (int i=0; i<2; ++i) {
        rmgui_rect_t button=i?g.decrement:g.increment;
        int size=button.w < button.h ? button.w : button.h;
        int cx=button.x+button.w/2, cy=button.y+button.h/2;
        rmgui_paint_box_clipped_to(target,button,clip,&chrome);
        size=size>8?3:size/3;
        for (int row=0; row<size; ++row) {
            int half=i?size-1-row:row;
            rmgui__paint_rule_to(target,cx-half,cy-size/2+row,half*2+1,1,
                rmgui_rect_intersect(button,clip),ink);
        }
    }
    return 0;
}

void rmgui_spinbox_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, const rmgui_style_ext_resolved_t *ext,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_spinbox_t *s,
    const rmgui_field_layout_t *layout, rmgui_field_caret_t caret)
{
    (void)paint_spinbox(target, font, style, ext, rect, clip, s, layout, caret);
}
void rmgui_spinbox_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, const rmgui_style_ext_resolved_t *ext,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_spinbox_t *s,
    const rmgui_field_layout_t *layout, rmgui_field_caret_t caret)
{
    rmgui_target_t target=rmgui_target_cpu(fb);
    rmgui_spinbox_paint_to(&target,font,style,ext,rect,clip,s,layout,caret);
}

static int presentation_valid(const rmgui_ui_t *ui, const rmgui_spinbox_presentation_t *presentation)
{
    return ui && ui->target && ui->font && presentation && presentation->field_style &&
        presentation->style && presentation->layout && presentation->layout->valid &&
        presentation->layout->metrics.font == ui->font;
}

int rmgui_spinbox_prepare(const rmgui_ui_t *ui, const rmgui_spinbox_t *spinbox,
    const rmgui_spinbox_presentation_t *presentation)
{
    if (!ui || !ui->target || !spinbox || !presentation) return -1;
    if (ui->target->kind == RMGUI_TARGET_CPU) return 0;
    if (!presentation_valid(ui, presentation) || !state_valid(spinbox) ||
        rmgui_field_prepare(ui, &spinbox->field, presentation->layout) != 0) return -1;
    if (!spinbox->suffix) return 0;
    return rmgui__ui_prepare_text(ui, spinbox->suffix, strlen(spinbox->suffix),
        presentation->field_style->font_px);
}

int rmgui_spinbox_draw(const rmgui_ui_t *ui, const rmgui_spinbox_t *spinbox,
    const rmgui_spinbox_presentation_t *presentation, rmgui_rect_t box, rmgui_field_caret_t caret)
{
    if (!presentation_valid(ui, presentation) ||
        (caret != RMGUI_FIELD_CARET_HIDDEN && caret != RMGUI_FIELD_CARET_SHOWN)) return -1;
    return paint_spinbox(ui->target, ui->font, presentation->field_style, presentation->style,
        box, ui->clip, spinbox, presentation->layout, caret);
}
