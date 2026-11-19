#include <rmgui/rmgui.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint32_t digest=2166136261u;
static void hash(uint32_t n){for(int i=0;i<4;++i)digest=(digest^((n>>(8*i))&255))*16777619u;}
static rmgui_font_t font;
static unsigned char a[256*192*4],b[sizeof a];
static rmgui_draw_command_t commands[2048];
static rmgui_draw_resource_t resources[256];
static union { max_align_t alignment; unsigned char bytes[262144]; } payload;
static unsigned char *load(const char *path)
{
    FILE *f=fopen(path,"rb"); assert(f && fseek(f,0,SEEK_END)==0);
    long n=ftell(f); assert(n>0 && fseek(f,0,SEEK_SET)==0);
    unsigned char *bytes=malloc((size_t)n); assert(bytes);
    assert(fread(bytes,1,(size_t)n,f)==(size_t)n && fclose(f)==0);
    assert(rmgui_font_init(&font,bytes,(size_t)n)==0); return bytes;
}
static void parity(rmgui_combo_t *combo)
{
    rmgui_rect_t row={4,3,240,30},popup={4,33,240,90},clip={0,0,256,192};
    rmgui_style_resolved_t normal={0},active;
    normal.font_px=16; normal.padding_x=4; normal.padding_y=3;
    normal.background=(rmgui_color_t){20,30,40,255}; normal.text=(rmgui_color_t){230,235,240,255};
    normal.border=(rmgui_color_t){90,100,110,255}; active=normal; active.background.r=100;
    rmgui_field_layout_t layout={0};
    rmgui_field_metrics_t metrics={&font,16,20,1,100,1,NULL};
    assert(rmgui_field_layout(&combo->field,&metrics,(rmgui_rect_t){9,7,230,22},&layout)==0);
    rmgui_fb_t direct={256,192,a},recorded={256,192,b};
    rmgui_draw_stream_t stream={.commands=commands,.command_capacity=2048,
        .resources=resources,.resource_capacity=256,.payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
    rmgui_target_t target=rmgui_target_record(&stream,256,192);
    assert(rmgui_font_prepare_to(&font,&target,"AlphaAlpineBeta\xe2\x80\xa6\xef\xbf\xbd",21,16)==0);
    rmgui_combo_paint(&direct,&font,&normal,&normal,&active,row,popup,clip,combo,&layout,RMGUI_FIELD_CARET_SHOWN);
    rmgui_combo_paint_to(&target,&font,&normal,&normal,&active,row,popup,clip,combo,&layout,RMGUI_FIELD_CARET_SHOWN);
    assert(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream,&recorded,NULL,0)==RMGUI_TARGET_OK);
    assert(memcmp(a,b,sizeof a)==0);
    for(size_t i=0;i<sizeof a;++i)digest=(digest^a[i])*16777619u;
}
int main(int argc,char **argv)
{
    int digest_only=argc>1 && strcmp(argv[1],"--digest")==0;
    assert(argc>(digest_only?2:1));
    unsigned char *font_bytes=load(argv[digest_only?2:1]);
    const char *labels[]={"Alpha","Alpine","Beta"}; size_t matches[3];
    char draft[33]="Al",saved[33]; rmgui_field_t field={0}; rmgui_combo_t combo;
    assert(rmgui_field_bind(&field,draft,32)==0);
    assert(rmgui_combo_bind(&combo,&field,labels,3,matches,3,saved,sizeof saved,3)==0);
    combo.flags=RMGUI_COMBO_FREE_TEXT|RMGUI_COMBO_AUTOCOMPLETE;
    assert(rmgui_combo_open(&combo,1)==0); parity(&combo);
    const char *months[]={"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    const char *days[]={"Su","Mo","Tu","We","Th","Fr","Sa"};
    rmgui_datepicker_config_t config={.months=months,.weekdays=days,.month_count=12,.weekday_count=7,
        .minimum={1900,1,1},.maximum={2400,12,31},.initial={2024,2,29},.today={2024,2,29}};
    rmgui_datepicker_t calendar; assert(rmgui_datepicker_init(&calendar,&config)==0);
    rmgui_colorpicker_t colour; rmgui_color_t recent[2];
    assert(rmgui_colorpicker_init(&colour,(rmgui_color_t){90,130,200,255},NULL,0,recent,2)==0);
    rmgui_toast_t toast; rmgui_toast_item_t notices[2];
    assert(rmgui_toast_init(&toast,notices,2,1)==0);
    assert(rmgui_toast_enqueue(&toast,7,"Saved","Undo",RMGUI_TOAST_SUCCESS,100)==0);
    const char text[]="Help";
    rmgui_richtext_span_t span={.start=0,.length=4,.link_id=7};
    rmgui_richtext_paragraph_t paragraph={.start=0,.end=4};
    rmgui_richtext_document_t document={text,4,&span,1,&paragraph,1};
    rmgui_richtext_line_t lines[4]; rmgui_richtext_layout_t cache={.lines=lines,.capacity=4};
    rmgui_richtext_fonts_t fonts={.regular=&font};
    rmgui_richtext_style_t style={.font_px=16,.line_gap=2};
    assert(rmgui_richtext_layout(NULL,&document,&fonts,&style,100,&cache)==0);
    rmgui_richtext_t rich; assert(rmgui_richtext_init(&rich,&cache)==0);
    rmgui_a11y_binding_t bindings[]={
        {.id=1,.kind=RMGUI_A11Y_ELEMENT_COMBO,.element=&combo},
        {.id=2,.kind=RMGUI_A11Y_ELEMENT_DATEPICKER,.element=&calendar,.item=RMGUI_DATEPICKER_GRID},
        {.id=3,.kind=RMGUI_A11Y_ELEMENT_COLORPICKER,.element=&colour,.item=RMGUI_COLORPICKER_HUE},
        {.id=4,.kind=RMGUI_A11Y_ELEMENT_TOAST,.element=&toast},
        {.id=5,.kind=RMGUI_A11Y_ELEMENT_RICHTEXT,.element=&rich}
    };
    rmgui_a11y_action_t action={.kind=RMGUI_A11Y_ACTION_PRESS}; rmgui_input_result_t result;
    assert(rmgui_a11y_perform(NULL,bindings,5,1,&action,&result)==0 && combo.selected==0);
    action.kind=RMGUI_A11Y_ACTION_SET_VALUE; action.text="new"; action.length=3;
    assert(rmgui_a11y_perform(NULL,bindings,5,1,&action,&result)==0 && strcmp(draft,"new")==0);
    action.kind=RMGUI_A11Y_ACTION_SHOW_MENU;
    assert(rmgui_a11y_perform(NULL,bindings,5,1,&action,&result)==0 && combo.open);
    int serial; assert(rmgui_date_days_from_civil((rmgui_date_t){2024,3,1},&serial)==0);
    action.kind=RMGUI_A11Y_ACTION_SET_VALUE; action.value=serial;
    assert(rmgui_a11y_perform(NULL,bindings,5,2,&action,&result)==0 && calendar.first==serial);
    action.value=1234;
    assert(rmgui_a11y_perform(NULL,bindings,5,3,&action,&result)==0 && colour.hsva.h==1234);
    hash((uint32_t)calendar.first); hash(colour.hsva.h);
    action.kind=RMGUI_A11Y_ACTION_PRESS;
    assert(rmgui_a11y_perform(NULL,bindings,5,4,&action,&result)==0 && result.kind==RMGUI_INPUT_RESULT_ACTION && result.value==7);
    assert(rmgui_a11y_perform(NULL,bindings,5,5,&action,&result)==0 && result.kind==RMGUI_INPUT_RESULT_ACTIVATE && result.value==7);
    colour.states|=RMGUI_STYLE_STATE_DISABLED;
    action.kind=RMGUI_A11Y_ACTION_INCREMENT;
    assert(rmgui_a11y_perform(NULL,bindings,5,3,&action,&result)==0 && result.kind==RMGUI_INPUT_RESULT_REFUSED && colour.hsva.h==1234);
    rmgui_input_result_t before=result;
    assert(rmgui_a11y_perform(NULL,bindings,5,99,&action,&result)==-1 && memcmp(&before,&result,sizeof result)==0);
    rmgui_font_fini(&font); free(font_bytes);
    if(digest_only)printf("%08x\n",digest);else puts("widgets a11y: PASS");
    return 0;
}
