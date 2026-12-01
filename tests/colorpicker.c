#include <rmgui/colorpicker.h>
#include <rmgui/target_font.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t digest=2166136261u;
static void hash(const void *bytes,size_t n)
{ const unsigned char *p=bytes;while(n--) {digest^=*p++;digest*=16777619u;} }
static void number(unsigned n)
{ unsigned char bytes[4]={(unsigned char)n,(unsigned char)(n>>8),(unsigned char)(n>>16),(unsigned char)(n>>24)};hash(bytes,4); }
static int equal(rmgui_color_t a,rmgui_color_t b)
{ return a.r==b.r&&a.g==b.g&&a.b==b.b&&a.a==b.a; }
static rmgui_style_ext_class_t classes[1];
static rmgui_style_ext_slot_t slots[9];
static rmgui_style_ext_t ext;
static rmgui_style_ext_resolved_property_t props[9];
static rmgui_style_ext_resolved_t resolved={props,0,9,0};
static size_t class_id;
static rmgui_color_t palette[]={{255,0,0,255},{0,255,0,128},{0,0,255,0},{35,68,192,255}};
static rmgui_color_t recent[3];
static rmgui_colorpicker_t picker;
static rmgui_colorpicker_fields_t fields;
static char storage[8][16];
static rmgui_rect_t rects[8];
static rmgui_font_t font;
static rmgui_style_resolved_t field_style;
static rmgui_field_metrics_t metrics;
static const rmgui_rect_t box={3,4,146,154};

static void conversions(void)
{
    rmgui_colorpicker_hsva_t hsv={0},before;
    rmgui_color_t output={1,2,3,4},saved=output;
    unsigned worst=0;
    assert(rmgui_colorpicker_rgb_to_hsv(output,NULL)==-1);
    assert(rmgui_colorpicker_hsv_to_rgb(hsv,NULL)==-1);
    hsv.h=3600;assert(rmgui_colorpicker_hsv_to_rgb(hsv,&output)==-1&&equal(output,saved));
    hsv.h=0;hsv.s=1001;assert(rmgui_colorpicker_hsv_to_rgb(hsv,&output)==-1);
    hsv.s=0;hsv.v=1001;assert(rmgui_colorpicker_hsv_to_rgb(hsv,&output)==-1);
    for(unsigned r=0;r<256;++r) for(unsigned g=0;g<256;++g) for(unsigned b=0;b<256;++b) {
        rmgui_color_t input={(uint8_t)r,(uint8_t)g,(uint8_t)b,(uint8_t)(r^g^b)};
        assert(rmgui_colorpicker_rgb_to_hsv(input,&hsv)==0);
        assert(rmgui_colorpicker_hsv_to_rgb(hsv,&output)==0);
        unsigned error=(unsigned)abs((int)r-output.r);
        if((unsigned)abs((int)g-output.g)>error) error=(unsigned)abs((int)g-output.g);
        if((unsigned)abs((int)b-output.b)>error) error=(unsigned)abs((int)b-output.b);
        assert(error<=1&&input.a==output.a);
        if(error>worst)worst=error;
    }
    for(unsigned i=0;i<256;++i) {
        assert(rmgui_colorpicker_rgb_to_hsv((rmgui_color_t){(uint8_t)i,(uint8_t)i,(uint8_t)i,255},&before)==0);
        assert(before.h==0&&before.s==0);
    }
    for(unsigned h=0;h<3600;++h) {
        hsv=(rmgui_colorpicker_hsva_t){(uint16_t)h,1000,1000,73};
        assert(rmgui_colorpicker_hsv_to_rgb(hsv,&output)==0);
        hash(&output,sizeof output);
    }
    number(worst);
}
static void setup(void)
{
    assert(rmgui_style_ext_init(&ext,classes,1,slots,9)==0);
    assert(rmgui_colorpicker_style_register(&ext,&class_id)==0);
    assert(rmgui_style_resolve_class(rmgui_style_builtin(),&ext,class_id,0,14,100,&resolved)==0);
    assert(rmgui_colorpicker_init(&picker,(rmgui_color_t){192,58,131,173},palette,4,recent,3)==0);
    assert(rmgui_style_resolve(rmgui_style_builtin(),RMGUI_STYLE_CLASS_TEXT_FIELD,0,14,100,&field_style)==0);
    metrics=(rmgui_field_metrics_t){&font,14,18,1,100,0,NULL};
    for(size_t i=0;i<8;++i) rects[i]=(rmgui_rect_t){158+(int)(i%2)*76,4+(int)(i/2)*38,72,30};
}
static void refusals(void)
{
    rmgui_colorpicker_t saved=picker;
    rmgui_color_t c={11,12,13,14},saved_c=c;
    rmgui_colorpicker_geometry_t g={{1,2,3,4},{0},{0},{0},{0},{0}},before=g;
    size_t id=123;
    rmgui_style_ext_t small;
    rmgui_style_ext_class_t small_class[1];
    static rmgui_style_ext_slot_t small_slot[8];
    assert(rmgui_colorpicker_init(NULL,c,NULL,0,NULL,0)==-1);
    assert(rmgui_colorpicker_init(&picker,c,NULL,1,NULL,0)==-1);
    assert(rmgui_colorpicker_init(&picker,c,palette,4,NULL,1)==-1);
    assert(rmgui_colorpicker_init(&picker,c,palette,(size_t)INT_MAX,NULL,0)==-1);
    assert(memcmp(&saved,&picker,sizeof saved)==0);
    assert(rmgui_colorpicker_set_rgba(NULL,c)==-1);
    assert(rmgui_colorpicker_set_hsva(&picker,(rmgui_colorpicker_hsva_t){3600,0,0,0})==-1);
    assert(memcmp(&saved,&picker,sizeof saved)==0);
    assert(rmgui_colorpicker_recent(&picker,0,&c)==-1&&equal(c,saved_c));
    assert(rmgui_colorpicker_choose(&picker,0,4)==-1);
    assert(rmgui_colorpicker_choose(&picker,1,0)==-1);
    assert(rmgui_colorpicker_geometry(&resolved,(rmgui_rect_t){0,0,1,1},&g)==-1);
    assert(memcmp(&before,&g,sizeof g)==0);
    assert(rmgui_colorpicker_geometry(&resolved,(rmgui_rect_t){INT_MAX-5,0,100,100},&g)==-1);
    assert(rmgui_colorpicker_geometry(&resolved,(rmgui_rect_t){INT_MIN,INT_MIN,146,154},&g)==0);
    assert(rmgui_style_ext_init(&small,small_class,1,small_slot,8)==0);
    assert(rmgui_colorpicker_style_register(&small,&id)==-1&&id==123&&small.class_count==0&&small.property_count==0);
    assert(rmgui_colorpicker_style_register(&ext,&id)==-1&&id==123);
    assert(rmgui_colorpicker_style_register(&ext,NULL)==-1);
    rmgui_colorpicker_t empty;
    assert(rmgui_colorpicker_init(&empty,c,NULL,0,NULL,0)==0);
    assert(rmgui_colorpicker_remember(&empty)==-1);
}
static void ring(void)
{
    rmgui_color_t c;
    for(size_t i=0;i<4;++i) {
        assert(rmgui_colorpicker_choose(&picker,0,i)==0);
        assert(rmgui_colorpicker_remember(&picker)==0);
    }
    assert(picker.recent_count==3&&picker.recent_next==1);
    assert(rmgui_colorpicker_remember(&picker)==0&&picker.recent_next==1);
    for(size_t i=0;i<3;++i) {
        assert(rmgui_colorpicker_recent(&picker,i,&c)==0&&equal(c,palette[3-i]));
        hash(&c,sizeof c);
    }
    assert(rmgui_colorpicker_choose(&picker,1,2)==0&&equal(picker.rgba,palette[1]));
}
static unsigned cursor_calls;
static void request_cursor(void *context,rmgui_cursor_t cursor)
{ assert(context==&cursor_calls&&cursor==RMGUI_CURSOR_POINTER);++cursor_calls; }
static rmgui_input_result_t pointer(rmgui_input_kind_t kind,int x,int y)
{
    rmgui_input_t in={0};in.kind=kind;in.u.pointer.x=x;in.u.pointer.y=y;
    return rmgui_colorpicker_input(&picker,&resolved,box,&in);
}
static rmgui_input_result_t key(rmgui_input_key_t k,unsigned mods)
{
    rmgui_input_t in={0};in.kind=RMGUI_INPUT_KIND_KEY;in.u.key.key=k;in.u.key.mods=mods;
    return rmgui_colorpicker_input(&picker,&resolved,box,&in);
}
static void controls(void)
{
    rmgui_colorpicker_geometry_t g;
    rmgui_input_result_t r;
    rmgui_host_t host={.context=&cursor_calls,.request_cursor=request_cursor};
    rmgui_input_t in={0};
    assert(rmgui_colorpicker_geometry(&resolved,box,&g)==0);
    picker.host=&host;
    r=pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.sv.x,g.sv.y);
    assert(r.captured&&r.consumed&&picker.hsva.s==0&&picker.hsva.v==1000&&cursor_calls==1);
    r=pointer(RMGUI_INPUT_KIND_POINTER_MOVE,INT_MAX,INT_MAX);
    assert(r.captured&&picker.hsva.s==1000&&picker.hsva.v==0);
    r=pointer(RMGUI_INPUT_KIND_POINTER_RELEASE,g.sv.x+g.sv.w-1,g.sv.y);
    assert(!r.captured&&picker.hsva.s==1000&&picker.hsva.v==1000);
    r=pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.hue.x,g.hue.y+g.hue.h-1);
    assert(r.captured&&picker.hsva.h==3599);
    r=pointer(RMGUI_INPUT_KIND_POINTER_RELEASE,g.hue.x,g.hue.y);
    assert(!r.captured&&picker.hsva.h==0&&picker.rgba.r==255&&picker.rgba.g==0&&picker.rgba.b==0);
    assert(rmgui_colorpicker_set_rgba(&picker,(rmgui_color_t){192,58,131,173})==0);
    r=pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.alpha.x,g.alpha.y+g.alpha.h-1);
    assert(r.captured&&picker.rgba.a==0&&picker.rgba.r==192&&picker.rgba.g==58&&picker.rgba.b==131);
    r=pointer(RMGUI_INPUT_KIND_POINTER_RELEASE,INT_MIN,INT_MIN);
    assert(!r.captured&&picker.rgba.a==255&&picker.rgba.r==192);
    assert(key(RMGUI_INPUT_KEY_HOME,0).consumed&&picker.rgba.a==0);
    assert(key(RMGUI_INPUT_KEY_PAGE_UP,0).consumed&&picker.rgba.a==10);
    assert(key(RMGUI_INPUT_KEY_END,0).consumed&&picker.rgba.a==255);
    assert(key(RMGUI_INPUT_KEY_RIGHT,0).kind==RMGUI_INPUT_RESULT_NONE);
    assert(key(RMGUI_INPUT_KEY_TAB,0).consumed&&picker.focus==4);
    assert(key(RMGUI_INPUT_KEY_ENTER,0).kind==RMGUI_INPUT_RESULT_ACTION);
    r=pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.eyedropper.x,g.eyedropper.y);
    assert(r.captured);
    r=pointer(RMGUI_INPUT_KIND_POINTER_RELEASE,g.eyedropper.x,g.eyedropper.y);
    assert(r.kind==RMGUI_INPUT_RESULT_ACTION&&r.value==RMGUI_COLORPICKER_ACTION_EYEDROPPER);
    r=pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.palette.x+24,g.palette.y);
    assert(r.captured);
    r=pointer(RMGUI_INPUT_KIND_POINTER_RELEASE,g.palette.x+24,g.palette.y);
    assert(r.kind==RMGUI_INPUT_RESULT_CHANGE&&equal(picker.rgba,palette[1]));
    assert(key(RMGUI_INPUT_KEY_TAB,0).consumed);
    assert(key(RMGUI_INPUT_KEY_SPACE,0).kind==RMGUI_INPUT_RESULT_CHANGE&&equal(picker.rgba,palette[2]));
    r=pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.recent.x,g.recent.y);
    assert(r.captured);
    r=pointer(RMGUI_INPUT_KIND_POINTER_RELEASE,g.recent.x,g.recent.y);
    assert(!r.captured&&r.kind==RMGUI_INPUT_RESULT_CHANGE);
    pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.sv.x,g.sv.y);
    in.kind=RMGUI_INPUT_KIND_POINTER_LEAVE;
    r=rmgui_colorpicker_input(&picker,&resolved,box,&in);
    assert(!r.captured&&!(picker.states&RMGUI_STYLE_STATE_HOVER));
    pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.sv.x,g.sv.y);
    in.kind=RMGUI_INPUT_KIND_FOCUS_OUT;
    assert(!rmgui_colorpicker_input(&picker,&resolved,box,&in).captured);
    in.kind=RMGUI_INPUT_KIND_FOCUS_IN;
    assert(rmgui_colorpicker_input(&picker,&resolved,box,&in).consumed);
    assert(picker.states&RMGUI_STYLE_STATE_FOCUSED);
    picker.states|=RMGUI_STYLE_STATE_DISABLED;
    r=pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.sv.x,g.sv.y);
    assert(r.kind==RMGUI_INPUT_RESULT_REFUSED&&r.consumed&&!r.captured);
    assert(!key(RMGUI_INPUT_KEY_TAB,0).consumed);
    picker.states&=(uint8_t)~RMGUI_STYLE_STATE_DISABLED;
    pointer(RMGUI_INPUT_KIND_POINTER_PRESS,g.sv.x,g.sv.y);
    assert(key(RMGUI_INPUT_KEY_ESCAPE,0).kind==RMGUI_INPUT_RESULT_CANCEL);
    assert(key(RMGUI_INPUT_KEY_END,0).consumed&&picker.hsva.s==1000);
    assert(key(RMGUI_INPUT_KEY_HOME,RMGUI_INPUT_MOD_SHIFT).consumed&&picker.hsva.s==0);
    unsigned v=picker.hsva.v;
    assert(key(RMGUI_INPUT_KEY_DOWN,RMGUI_INPUT_MOD_SHIFT).consumed&&picker.hsva.v==(v?v-1:0));
    picker.host=NULL;
    number(cursor_calls);number(picker.hsva.v);
}
static void accessibility(void)
{
    rmgui_a11y_record_t record={0},saved;
    rmgui_input_result_t result={0},before;
    for(size_t i=0;i<5;++i) {
        assert(rmgui_a11y_from_colorpicker(&picker,i,"Colour",&record)==0);
        assert(record.role==(i==4?RMGUI_A11Y_ROLE_BUTTON:RMGUI_A11Y_ROLE_SLIDER));
        assert(record.has_numeric==(i<4));number((unsigned)record.maximum);
    }
    saved=record;
    assert(rmgui_a11y_from_colorpicker(&picker,5,NULL,&record)==-1&&memcmp(&record,&saved,sizeof record)==0);
    assert(rmgui_colorpicker_accessibility_action(&picker,0,0,1200,&result)==0&&picker.hsva.h==1200);
    assert(rmgui_colorpicker_accessibility_action(&picker,0,1,0,&result)==0&&picker.hsva.h==1201);
    assert(rmgui_colorpicker_accessibility_action(&picker,0,-1,0,&result)==0&&picker.hsva.h==1200);
    before=result;
    assert(rmgui_colorpicker_accessibility_action(&picker,0,0,INT64_MAX,&result)==-1&&memcmp(&result,&before,sizeof result)==0);
    assert(rmgui_colorpicker_accessibility_action(&picker,4,2,0,&result)==0&&result.kind==RMGUI_INPUT_RESULT_ACTION);
    picker.states|=RMGUI_STYLE_STATE_DISABLED;
    assert(rmgui_a11y_from_colorpicker(&picker,3,NULL,&record)==0&&(record.states&RMGUI_A11Y_STATE_DISABLED));
    assert(rmgui_colorpicker_accessibility_action(&picker,1,0,200,&result)==-1);
    picker.states&=(uint8_t)~RMGUI_STYLE_STATE_DISABLED;
}
static void field_controls(void)
{
    char *buffers[8];size_t capacities[8];
    rmgui_colorpicker_t saved=picker;
    rmgui_color_t before;
    rmgui_input_t in={0};
    rmgui_input_result_t r;
    for(size_t i=0;i<8;++i) {buffers[i]=storage[i];capacities[i]=sizeof storage[i]-1;storage[i][0]='x';storage[i][1]=0;}
    capacities[5]=3;
    assert(rmgui_colorpicker_bind_fields(&picker,&fields,buffers,capacities)==-1);
    assert(memcmp(&saved,&picker,sizeof saved)==0&&storage[0][0]=='x'&&fields.field[0].text==NULL);
    capacities[5]=15;
    assert(rmgui_colorpicker_bind_fields(&picker,&fields,buffers,capacities)==0);
    assert(storage[0][0]=='#'&&strlen(storage[0])==9);
    assert(rmgui_field_adopt(&fields.field[0],"#1234aB87",9)==0);
    assert(rmgui_colorpicker_field_commit(&picker,0)==0&&equal(picker.rgba,(rmgui_color_t){18,52,171,135}));
    assert(rmgui_field_adopt(&fields.field[0],"#abcdef",7)==0);
    assert(rmgui_colorpicker_field_commit(&picker,0)==0&&equal(picker.rgba,(rmgui_color_t){171,205,239,135}));
    assert(rmgui_field_adopt(&fields.field[0],"#abcdefg",8)==0);
    before=picker.rgba;
    assert(rmgui_colorpicker_field_commit(&picker,0)==-1&&equal(before,picker.rgba));
    assert(rmgui_field_adopt(&fields.field[1],"256",3)==0);
    assert(rmgui_colorpicker_field_commit(&picker,1)==-1&&equal(before,picker.rgba));
    assert(rmgui_field_adopt(&fields.field[1],"19",2)==0);
    assert(rmgui_colorpicker_field_commit(&picker,1)==0&&picker.rgba.r==19);
    assert(rmgui_field_adopt(&fields.field[4],"3599",4)==0);
    assert(rmgui_colorpicker_field_commit(&picker,4)==0&&picker.hsva.h==3599);
    assert(rmgui_field_adopt(&fields.field[5],"1000",4)==0);
    assert(rmgui_colorpicker_field_commit(&picker,5)==0&&picker.hsva.s==1000);
    assert(rmgui_field_adopt(&fields.field[6],"1000",4)==0);
    assert(rmgui_colorpicker_field_commit(&picker,6)==0&&picker.hsva.v==1000);
    assert(rmgui_field_adopt(&fields.field[7],"7",1)==0);
    before=picker.rgba;
    assert(rmgui_colorpicker_field_commit(&picker,7)==0&&picker.rgba.a==7&&picker.rgba.r==before.r&&picker.rgba.g==before.g&&picker.rgba.b==before.b);
    rmgui_field_select_all(&fields.field[2]);
    in.kind=RMGUI_INPUT_KIND_TEXT;in.u.text.utf8="77";in.u.text.length=2;
    r=rmgui_colorpicker_field_input(&picker,2,&metrics,&field_style,rects[2],&in);
    assert(r.kind==RMGUI_INPUT_RESULT_CHANGE);
    in.kind=RMGUI_INPUT_KIND_KEY;in.u.key.key=RMGUI_INPUT_KEY_ENTER;
    r=rmgui_colorpicker_field_input(&picker,2,&metrics,&field_style,rects[2],&in);
    assert(r.kind==RMGUI_INPUT_RESULT_CHANGE&&picker.rgba.g==77);
    assert(rmgui_field_adopt(&fields.field[3],"-1",2)==0);
    r=rmgui_colorpicker_field_input(&picker,3,&metrics,&field_style,rects[3],&in);
    assert(r.kind==RMGUI_INPUT_RESULT_REFUSED);
    assert(rmgui_colorpicker_fields_sync(&picker)==0);
    assert(rmgui_colorpicker_fields_layout(&picker,&metrics,&field_style,rects)==0);
    for(size_t i=0;i<8;++i) hash(storage[i],strlen(storage[i]));
}
static rmgui_draw_command_t commands[32768];
static rmgui_draw_resource_t resources[128];
static unsigned char payload[131072];
static rmgui_draw_stream_t stream;
static rmgui_target_t record(void)
{
    stream=(rmgui_draw_stream_t){.commands=commands,.command_capacity=32768,
        .resources=resources,.resource_capacity=128,.payload=payload,.payload_capacity=sizeof payload};
    return rmgui_target_record(&stream,320,180);
}
static void painters(void)
{
    rmgui_fb_t a={0},b={0};
    const rmgui_rect_t clips[]={{0,0,320,180},{19,25,150,90},{0,0,1,1},{-100,-100,1000,1000}};
    assert(rmgui_fb_alloc(&a,320,180)==0&&rmgui_fb_alloc(&b,320,180)==0);
    for(size_t i=0;i<4;++i) {
        rmgui_target_t target=record();
        rmgui_fb_clear(&a,(rmgui_color_t){81,38,92,117});
        rmgui_fb_clear(&b,(rmgui_color_t){81,38,92,117});
        for(size_t j=0;j<8;++j)
            assert(rmgui_font_prepare_to(&font,&target,fields.field[j].text,fields.field[j].length,14)==0);
        rmgui_colorpicker_paint(&a,&resolved,box,clips[i],&picker);
        rmgui_colorpicker_paint_to(&target,&resolved,box,clips[i],&picker);
        rmgui_colorpicker_fields_paint(&a,&font,&field_style,&picker,rects,clips[i],RMGUI_FIELD_CARET_SHOWN);
        rmgui_colorpicker_fields_paint_to(&target,&font,&field_style,&picker,rects,clips[i],RMGUI_FIELD_CARET_SHOWN);
        assert(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
        assert(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_OK);
        assert(memcmp(a.pixels,b.pixels,320*180*4)==0);
        hash(a.pixels,320*180*4);
    }
    for(size_t i=0;i<8;++i) fields.field[i].states&=(uint8_t)~RMGUI_STYLE_STATE_FOCUSED;
    rmgui_fb_clear(&a,(rmgui_color_t){0,0,0,0});rmgui_fb_clear(&b,(rmgui_color_t){0,0,0,0});
    rmgui_colorpicker_fields_paint(&a,&font,&field_style,&picker,rects,clips[0],RMGUI_FIELD_CARET_SHOWN);
    rmgui_colorpicker_fields_paint(&b,&font,&field_style,&picker,rects,clips[0],RMGUI_FIELD_CARET_HIDDEN);
    assert(memcmp(a.pixels,b.pixels,320*180*4)==0);
    fields.field[0].states|=RMGUI_STYLE_STATE_FOCUSED;
    rmgui_colorpicker_fields_paint(&a,&font,&field_style,&picker,rects,clips[0],RMGUI_FIELD_CARET_SHOWN);
    rmgui_colorpicker_fields_paint(&b,&font,&field_style,&picker,rects,clips[0],RMGUI_FIELD_CARET_HIDDEN);
    assert(memcmp(a.pixels,b.pixels,320*180*4)!=0);

    /* Recording a crop must sample it at the same offsets as a full paint. */
    rmgui_colorpicker_geometry_t g;
    assert(rmgui_colorpicker_geometry(&resolved,box,&g)==0);
    rmgui_rect_t crop={g.sv.x+g.sv.w/4,g.sv.y+g.sv.h/4,g.sv.w/8,g.sv.h/8};
    rmgui_target_t cropped=record();
    rmgui_colorpicker_paint(&a,&resolved,box,clips[0],&picker);
    rmgui_fb_clear(&b,(rmgui_color_t){0,0,0,0});
    rmgui_colorpicker_paint_to(&cropped,&resolved,box,crop,&picker);
    assert(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream,&b,NULL,0)==RMGUI_TARGET_OK);
    for(int y=crop.y;y<crop.y+crop.h;++y) {
        size_t at=4*((size_t)y*320+(size_t)crop.x);
        assert(memcmp(a.pixels+at,b.pixels+at,4*(size_t)crop.w)==0);
    }

    rmgui_target_t target=record();stream.command_capacity=1;
    rmgui_fb_clear(&b,(rmgui_color_t){1,2,3,4});
    rmgui_colorpicker_paint_to(&target,&resolved,box,clips[0],&picker);
    assert(rmgui_target_finish(&stream)!=RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream,&b,NULL,0)!=RMGUI_TARGET_OK);
    assert(b.pixels[0]==1&&b.pixels[1]==2&&b.pixels[2]==3&&b.pixels[3]==4);
    rmgui_target_discard(&stream);
    rmgui_fb_free(&a);rmgui_fb_free(&b);
}
int main(int argc,char **argv)
{
    int digest_mode=argc>1&&strcmp(argv[1],"--digest")==0;
    const char *path=argc>1+digest_mode?argv[1+digest_mode]:NULL;
    FILE *f=path?fopen(path,"rb"):NULL;
    long bytes;
    unsigned char *data;
    assert(f&&fseek(f,0,SEEK_END)==0&&(bytes=ftell(f))>0&&fseek(f,0,SEEK_SET)==0);
    data=malloc((size_t)bytes);assert(data&&fread(data,1,(size_t)bytes,f)==(size_t)bytes&&fclose(f)==0);
    assert(rmgui_font_init(&font,data,(size_t)bytes)==0);
    conversions();setup();refusals();ring();controls();accessibility();field_controls();painters();
    if(digest_mode)printf("colorpicker %08x\n",digest);
    else puts("colorpicker: exhaustive RGB roundtrip <=1, controls, fields, ring, a11y, capacities, CPU/record parity PASS");
    rmgui_font_fini(&font);free(data);return 0;
}
