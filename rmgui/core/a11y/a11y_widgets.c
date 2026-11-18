#include "a11y_widgets_internal.h"
#include "combo.h"
#include "datepicker.h"
#include "colorpicker.h"
#include "toast.h"
#include "richtext.h"
#include <string.h>

int rmgui__a11y_widget_record(const rmgui_a11y_binding_t *b,rmgui_a11y_record_t *out)
{
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_COMBO: return rmgui_a11y_from_combo(b->element,NULL,0,out);
    case RMGUI_A11Y_ELEMENT_DATEPICKER: return rmgui_a11y_from_datepicker(b->element,b->item,NULL,out);
    case RMGUI_A11Y_ELEMENT_COLORPICKER: return rmgui_a11y_from_colorpicker(b->element,b->item,NULL,out);
    case RMGUI_A11Y_ELEMENT_TOAST: return rmgui_a11y_from_toast(b->element,b->item,out);
    case RMGUI_A11Y_ELEMENT_RICHTEXT: return rmgui_a11y_from_richtext(b->element,b->item,NULL,out);
    default: return -1;
    }
}
rmgui_input_result_t rmgui__a11y_widget_focus(const rmgui_a11y_binding_t *b,const rmgui_input_t *in)
{
    rmgui_input_result_t r={0};
    uint8_t *states=NULL;
    int focus=in->kind==RMGUI_INPUT_KIND_FOCUS_IN;
    if (!b->element || (!focus && in->kind!=RMGUI_INPUT_KIND_FOCUS_OUT)) return r;
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_COMBO: states=&((rmgui_combo_t *)b->element)->field.states; break;
    case RMGUI_A11Y_ELEMENT_COLORPICKER: states=&((rmgui_colorpicker_t *)b->element)->states; break;
    case RMGUI_A11Y_ELEMENT_RICHTEXT:
        ((rmgui_richtext_t *)b->element)->focused=(unsigned char)focus;
        r.consumed=r.repaint=1; return r;
    case RMGUI_A11Y_ELEMENT_DATEPICKER: {
        rmgui_datepicker_t *s=b->element;
        if (focus) {
            if (rmgui_datepicker_a11y_action(s,b->item,3,0,&r)!=0) return (rmgui_input_result_t){0};
        } else s->states &= (rmgui_style_states_t)~RMGUI_STYLE_STATE_FOCUSED;
        r.consumed=r.repaint=1; return r;
    }
    default: return r;
    }
    if (focus) *states |= RMGUI_STYLE_STATE_FOCUSED;
    else *states &= (uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
    r.consumed=r.repaint=1; return r;
}
static int combo_action(rmgui_combo_t *s,const rmgui_a11y_action_t *a,rmgui_input_result_t *out)
{
    rmgui_input_result_t r={.consumed=1,.repaint=1};
    if (a->kind==RMGUI_A11Y_ACTION_SHOW_MENU || a->kind==RMGUI_A11Y_ACTION_EXPAND ||
        a->kind==RMGUI_A11Y_ACTION_COLLAPSE) {
        int open=a->kind!=RMGUI_A11Y_ACTION_COLLAPSE;
        if (rmgui_combo_open(s,open)!=0) return -1;
        r.kind=open?RMGUI_INPUT_RESULT_OPEN:RMGUI_INPUT_RESULT_CANCEL;
    } else if (a->kind==RMGUI_A11Y_ACTION_SET_VALUE) {
        size_t entry=RMGUI_COMBO_NONE;
        if (!a->text && a->length) return -1;
        for (size_t i=0;i<s->count;++i) if (strlen(s->entries[i])==a->length &&
            (!a->length || memcmp(s->entries[i],a->text,a->length)==0)) { entry=i; break; }
        if (entry==RMGUI_COMBO_NONE) {
            if (!(s->flags&RMGUI_COMBO_FREE_TEXT) || rmgui_field_adopt(&s->field,a->text,a->length)!=0) return -1;
        }
        if (rmgui_combo_commit(s,entry)!=0) return -1;
        r.kind=RMGUI_INPUT_RESULT_SUBMIT;
    } else if (a->kind==RMGUI_A11Y_ACTION_PRESS || a->kind==RMGUI_A11Y_ACTION_ACTIVATE) {
        size_t entry=s->open && s->active<s->match_count?s->matches[s->active]:RMGUI_COMBO_NONE;
        if (rmgui_combo_commit(s,entry)!=0) return -1;
        r.kind=RMGUI_INPUT_RESULT_SUBMIT;
    } else return 1;
    r.value=s->selected==RMGUI_COMBO_NONE?-1:(int)s->selected;
    *out=r; return 0;
}
int rmgui__a11y_widget_action(const rmgui_a11y_binding_t *b,
    const rmgui_a11y_action_t *a,rmgui_input_result_t *out)
{
    int operation;
    if (!b->element) return -1;
    if (b->kind==RMGUI_A11Y_ELEMENT_COMBO) return combo_action(b->element,a,out);
    if (a->kind==RMGUI_A11Y_ACTION_SET_VALUE) operation=0;
    else if (a->kind==RMGUI_A11Y_ACTION_INCREMENT) operation=1;
    else if (a->kind==RMGUI_A11Y_ACTION_DECREMENT) operation=-1;
    else if (a->kind==RMGUI_A11Y_ACTION_PRESS || a->kind==RMGUI_A11Y_ACTION_ACTIVATE) operation=2;
    else return 1;
    switch (b->kind) {
    case RMGUI_A11Y_ELEMENT_DATEPICKER:
        return rmgui_datepicker_a11y_action(b->element,b->item,operation,a->value,out);
    case RMGUI_A11Y_ELEMENT_COLORPICKER:
        return rmgui_colorpicker_accessibility_action(b->element,b->item,operation,a->value,out);
    case RMGUI_A11Y_ELEMENT_RICHTEXT:
        return operation==2?rmgui_richtext_a11y_action(b->element,b->item,out):1;
    case RMGUI_A11Y_ELEMENT_TOAST: {
        if (operation!=2) return 1;
        rmgui_input_t in={.kind=RMGUI_INPUT_KIND_KEY,.u.key={.key=RMGUI_INPUT_KEY_ENTER}};
        *out=rmgui_toast_input(b->element,b->item,&in); return 0;
    }
    default: return -1;
    }
}
