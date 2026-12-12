#include "rmgui_showcase_internal.h"
#include <rmgui/combo.h>
#include <rmgui/datepicker.h>
#include <rmgui/colorpicker.h>
#include <rmgui/toast.h>
#include <rmgui/richtext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { COMBO, DATE, COLOUR, HELP, EDITOR, NOTICES, FIRST_BUTTON=16, VIEWPORT=48, BUTTON_COUNT=19 };
static const char *const months[]={"January","February","March","April","May","June","July","August","September","October","November","December"};
static const char *const weekdays[]={"Sun","Mon","Tue","Wed","Thu","Fri","Sat"};
static const char *const buttons[]={"Info toast","Success toast","Warning toast","Error toast","Free text","Prefix / contains","Complete inline","Revert draft","Calendar zoom","Single / range","Remember colour","Select help","Copy help","Stack corner","Reduced motion","A11y hue +","A11y month +","A11y link","Help styles"};
static const rmgui_color_t palette[]={{245,100,85,255},{250,195,65,255},{80,190,140,255},{75,145,230,255},{170,110,230,255}};
static const named_t vocabulary[]={
    NAMED(RMGUI_COMBO_NONE),NAMED(RMGUI_COMBO_PREFIX),NAMED(RMGUI_COMBO_SUBSTRING),
    NAMED(RMGUI_COMBO_FREE_TEXT),NAMED(RMGUI_COMBO_AUTOCOMPLETE),
    NAMED(RMGUI_DATEPICKER_ALIGN_START),NAMED(RMGUI_DATEPICKER_ALIGN_CENTER),NAMED(RMGUI_DATEPICKER_SINGLE),NAMED(RMGUI_DATEPICKER_RANGE),NAMED(RMGUI_DATEPICKER_MONTH),
    NAMED(RMGUI_DATEPICKER_YEAR),NAMED(RMGUI_DATEPICKER_DECADE),NAMED(RMGUI_DATEPICKER_GRID),
    NAMED(RMGUI_DATEPICKER_STYLE_PROPERTIES),NAMED(RMGUI_COLORPICKER_HUE),
    NAMED(RMGUI_COLORPICKER_SATURATION),NAMED(RMGUI_COLORPICKER_VALUE),NAMED(RMGUI_COLORPICKER_ALPHA),
    NAMED(RMGUI_COLORPICKER_EYEDROPPER),NAMED(RMGUI_COLORPICKER_SWATCH_BASE),NAMED(RMGUI_COLORPICKER_NONE),
    NAMED(RMGUI_COLORPICKER_ACTION_EYEDROPPER),NAMED(RMGUI_COLORPICKER_FIELD_HEX),
    NAMED(RMGUI_COLORPICKER_FIELD_R),NAMED(RMGUI_COLORPICKER_FIELD_G),NAMED(RMGUI_COLORPICKER_FIELD_B),
    NAMED(RMGUI_COLORPICKER_FIELD_H),NAMED(RMGUI_COLORPICKER_FIELD_S),NAMED(RMGUI_COLORPICKER_FIELD_V),
    NAMED(RMGUI_COLORPICKER_FIELD_A),NAMED(RMGUI_COLORPICKER_FIELD_COUNT),NAMED(RMGUI_COLORPICKER_STYLE_PROPERTIES),
    NAMED(RMGUI_TOAST_INFO),NAMED(RMGUI_TOAST_SUCCESS),NAMED(RMGUI_TOAST_WARNING),NAMED(RMGUI_TOAST_ERROR),
    NAMED(RMGUI_TOAST_TOP_LEFT),NAMED(RMGUI_TOAST_TOP_RIGHT),NAMED(RMGUI_TOAST_BOTTOM_LEFT),NAMED(RMGUI_TOAST_BOTTOM_RIGHT),
    NAMED(RMGUI_RICHTEXT_BOLD),NAMED(RMGUI_RICHTEXT_ITALIC),NAMED(RMGUI_RICHTEXT_MONO),
    NAMED(RMGUI_RICHTEXT_UNDERLINE),NAMED(RMGUI_RICHTEXT_STRIKE),NAMED(RMGUI_RICHTEXT_COLOR),
    NAMED(RMGUI_RICHTEXT_BACKGROUND),NAMED(RMGUI_RICHTEXT_LEFT),NAMED(RMGUI_RICHTEXT_CENTER),
    NAMED(RMGUI_RICHTEXT_RIGHT),NAMED(RMGUI_RICHTEXT_COPY),
    NAMED(RMGUI_RICHTEXT_MARKDOWN_STRICT_LINKS),NAMED(RMGUI_RICHTEXT_MARKDOWN_LABEL_STYLES),
    NAMED(RMGUI_RICHTEXT_MARKDOWN_LITERAL_BULLETS),NAMED(RMGUI_RICHTEXT_MARKDOWN_HEADING_TEXT),
    NAMED(RMGUI_RICHTEXT_MARKDOWN_CHAT_INLINE),NAMED(RMGUI_RICHTEXT_MARKDOWN_MARKER_TEXT),
    NAMED(RMGUI_RICHTEXT_MARKDOWN_FLAGS)
};
static struct {
    rmgui_combo_view_t combo;
    rmgui_field_layout_t combo_layout, editor_layout;
    rmgui_field_t editor;
    char entries[5000][24], draft[65], committed[65], source[2049], plain[2049], clipboard[2049];
    const char *entry_ptrs[5000]; size_t matches[5000], clipboard_length;
    rmgui_datepicker_t date;
    rmgui_datepicker_layout_t calendar;
    rmgui_datepicker_zoom_t calendar_zoom;
    int calendar_iso_weeks, calendar_time_row;
    rmgui_colorpicker_view_t colour;
    rmgui_colorpicker_fields_t colour_fields;
    char colour_bytes[8][16];
    rmgui_rect_t colour_rects[8];
    rmgui_color_t recent[12];
    rmgui_toast_t toast;
    rmgui_toast_item_t notifications[16];
    rmgui_button_t button[BUTTON_COUNT];
    rmgui_richtext_view_t rich;
    rmgui_richtext_span_t spans[256];
    rmgui_richtext_paragraph_t paragraphs[128];
    rmgui_richtext_line_t lines[256];
    rmgui_richtext_markdown_t markdown;
    size_t markdown_runs, compat_runs;
    rmgui_richtext_layout_t rich_layout;
    rmgui_font_t bold, italic, mono;
    rmgui_layer_t preview;
    rmgui_host_t host;
    rmgui_style_ext_t extensions;
    rmgui_style_ext_class_t classes[5];
    rmgui_style_ext_slot_t properties[40];
    size_t class_ids[5];
    rmgui_style_ext_resolved_property_t resolved_properties[5][9];
    rmgui_style_ext_resolved_t resolved[5];
    rmgui_style_resolved_t field_style, normal_style, active_style, toast_styles[4];
    uint64_t style_generation, rich_style_generation;
    rmgui_style_states_t style_states[3];
    int style_scale, rich_width, rich_scale;
    font_class_t font_class;
    size_t nodes[64], viewport;
    uint32_t scroll, next_toast;
    char vocabulary_lines[(NAMES_COUNT(vocabulary)+2)/3][192];
    rmgui_datepicker_cell_t calendar_cells[42];
    int entered, rc, font_live, last_link;
    unsigned font_generation, rich_mode, toast_keyboard, sample_requested;
} widgets;
static rmgui_richtext_markdown_run_t markdown_runs[sizeof widgets.source-1];
static char compat_text[sizeof widgets.plain*3];
static rmgui_richtext_span_t compat_spans[256];
static rmgui_richtext_paragraph_t compat_paragraphs[128];
static rmgui_richtext_markdown_run_t compat_map[sizeof widgets.source-1];

static int clipboard_set(void *user, const char *text, size_t bytes)
{
    (void)user;
    if (bytes >= sizeof widgets.clipboard) return -1;
    memcpy(widgets.clipboard,text,bytes); widgets.clipboard[bytes]=0;
    widgets.clipboard_length=bytes; return 0;
}
static int clipboard_get(void *user, char *out, size_t capacity, size_t *length)
{
    (void)user;
    if (!out || !length || capacity<widgets.clipboard_length) return -1;
    memcpy(out,widgets.clipboard,widgets.clipboard_length); *length=widgets.clipboard_length; return 0;
}
static int weekends(void *user,rmgui_date_t date)
{
    int day; (void)user;
    if (SHOW(rmgui_date_days_from_civil)(date,&day)!=0) return 1;
    int weekday=(day+4)%7; if (weekday<0) weekday+=7;
    return weekday==0 || weekday==6;
}
static int init_font(rmgui_font_t *font,font_class_t cls,font_variant_t variant)
{
    size_t n; const unsigned char *bytes=class_font_bytes(cls,variant,&n);
    return bytes ? rmgui_font_init(font,bytes,n) : -1;
}
static int register_rich(void)
{
    static const rmgui_style_ext_property_t p[]={
        {.name="font-size",.kind=RMGUI_STYLE_EXT_LENGTH,.min=1,.max=128},
        {.name="line-gap",.kind=RMGUI_STYLE_EXT_LENGTH,.min=0,.max=128},
        {.name="text",.kind=RMGUI_STYLE_EXT_COLOR}, {.name="background",.kind=RMGUI_STYLE_EXT_COLOR},
        {.name="selection",.kind=RMGUI_STYLE_EXT_COLOR}, {.name="link",.kind=RMGUI_STYLE_EXT_COLOR}};
    static const rmgui_style_ext_value_t v[]={
        {.kind=RMGUI_STYLE_EXT_LENGTH,.integer=16},{.kind=RMGUI_STYLE_EXT_LENGTH,.integer=4},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={232,238,248,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={25,32,44,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={50,100,160,255}},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={100,195,250,255}}};
    return rmgui_style_ext_register(&widgets.extensions,"richtext",p,v,6,&widgets.class_ids[4]);
}
static int styles(void)
{
    const rmgui_style_states_t states[]={widgets.combo.state.field.states,widgets.date.states,widgets.colour.state.states};
    if (widgets.style_scale==g.scale_percent && widgets.style_generation==g.style_generation &&
        memcmp(widgets.style_states,states,sizeof states)==0) return 0;
    widgets.style_scale=0;
    int px=body_px();
    for (int i=0;i<5;++i) {
        widgets.resolved[i].properties=widgets.resolved_properties[i]; widgets.resolved[i].capacity=9;
        if (rmgui_style_resolve_class(&g.style,&widgets.extensions,widgets.class_ids[i],i<3?states[i]:0,
            px,g.scale_percent,&widgets.resolved[i])!=0) return -1;
    }
    memset(&widgets.field_style,0,sizeof widgets.field_style);
    widgets.field_style.font_px=px; widgets.field_style.padding_x=dpx(6);
    widgets.field_style.padding_y=dpx(5); widgets.field_style.min_height=dpx(32);
    widgets.field_style.background=widgets.resolved[0].properties[0].color;
    widgets.field_style.text=widgets.resolved[0].properties[1].color;
    widgets.field_style.border=widgets.resolved[0].properties[2].color;
    widgets.field_style.text_placeholder=(rmgui_color_t){145,160,180,255};
    widgets.normal_style=widgets.field_style; widgets.active_style=widgets.field_style;
    rmgui_style_ext_resolved_property_t selected_properties[3];
    rmgui_style_ext_resolved_t selected={.properties=selected_properties,.capacity=3};
    if (rmgui_style_resolve_class(&g.style,&widgets.extensions,widgets.class_ids[0],
        RMGUI_STYLE_STATE_SELECTED,px,g.scale_percent,&selected)!=0) return -1;
    widgets.active_style.background=selected.properties[0].color;
    widgets.active_style.text=selected.properties[1].color;
    widgets.active_style.border=selected.properties[2].color;
    widgets.active_style.states=RMGUI_STYLE_STATE_SELECTED;
    for (int i=0;i<4;++i) {
        widgets.toast_styles[i]=widgets.field_style;
        widgets.toast_styles[i].background=widgets.resolved[3].properties[0].color;
        widgets.toast_styles[i].text=widgets.resolved[3].properties[1].color;
        widgets.toast_styles[i].border=palette[i];
    }
    widgets.style_generation=g.style_generation;
    memcpy(widgets.style_states,states,sizeof states);
    widgets.style_scale=g.scale_percent;
    return 0;
}
static int rich_layout(int width)
{
    if (width>0 && widgets.rich_width==width && widgets.rich_scale==g.scale_percent &&
        widgets.rich_style_generation==g.style_generation) return 0;
    widgets.rich_width=0;
    rmgui_richtext_fonts_t fonts={&g.font,&widgets.bold,&widgets.italic,&widgets.bold,&widgets.mono};
    rmgui_richtext_style_t defaults={body_px(),dpx(4),g.style.colors.text,g.style.colors.background,
        g.style.colors.accent,g.style.colors.accent}, style;
    if (SHOW(rmgui_richtext_style)(&widgets.resolved[4],&defaults,&style)!=0) return -1;
    if (SHOW(rmgui_richtext_layout)(NULL,&widgets.markdown.document,&fonts,&style,width,&widgets.rich_layout)!=0) return -1;
    widgets.rich_style_generation=g.style_generation;
    widgets.rich_scale=g.scale_percent;
    widgets.rich_width=width;
    return 0;
}
static void inline_gem(void *user,rmgui_target_t *target,rmgui_rect_t box,rmgui_rect_t clip,unsigned glyph)
{
    (void)user;
    rmgui_draw_fill_rect_to(target,rmgui_rect_intersect(box,clip),palette[glyph%5]);
    box.x+=box.w/4; box.y+=box.h/4; box.w/=2; box.h/=2;
    rmgui_draw_fill_rect_to(target,rmgui_rect_intersect(box,clip),(rmgui_color_t){235,250,255,255});
}
static int parse(void)
{
    widgets.rich_width=0;
    if (widgets.entered) {
        rmgui_richtext_markdown_map_t map={.runs=markdown_runs,
            .capacity=sizeof markdown_runs/sizeof *markdown_runs};
        if (SHOW(rmgui_richtext_markdown_mapped)(widgets.editor.text,widgets.editor.length,
                                               body_px(),&widgets.markdown,&map)!=0) return -1;
        widgets.markdown_runs=map.count;
    } else if (SHOW(rmgui_richtext_markdown)(widgets.editor.text,widgets.editor.length,
                                            body_px(),&widgets.markdown)!=0) return -1;
    {
        const rmgui_richtext_markdown_options_t compat={RMGUI_RICHTEXT_MARKDOWN_FLAGS,3};
        rmgui_richtext_markdown_t out={.text=compat_text,.text_capacity=sizeof compat_text,
            .spans=compat_spans,.span_capacity=sizeof compat_spans/sizeof *compat_spans,
            .paragraphs=compat_paragraphs,.paragraph_capacity=sizeof compat_paragraphs/sizeof *compat_paragraphs};
        rmgui_richtext_markdown_map_t map={.runs=compat_map,.capacity=sizeof compat_map/sizeof *compat_map};
        widgets.compat_runs=SHOW(rmgui_richtext_markdown_mapped_ex)(widgets.editor.text,widgets.editor.length,
            body_px(),&compat,&out,&map)==0?map.count:0;
    }
    for (size_t i=0;i<widgets.markdown.document.span_count;++i) {
        rmgui_richtext_span_t *span=widgets.spans+i;
        if (span->length==3 && !memcmp(widgets.plain+span->start,"\xef\xbf\xbc",3)) {
            span->inline_width=dpx(16); span->inline_height=dpx(16); span->glyph=1;
        }
        if (widgets.rich_mode) {
            span->flags|=RMGUI_RICHTEXT_COLOR;
            span->color=span->flags&RMGUI_RICHTEXT_BOLD?palette[1]:(rmgui_color_t){210,235,250,255};
            if (span->flags&RMGUI_RICHTEXT_MONO) {
                span->flags|=RMGUI_RICHTEXT_BACKGROUND;
                span->background=(rmgui_color_t){50,75,105,255};
            }
            if (span->flags&RMGUI_RICHTEXT_BOLD) span->flags|=RMGUI_RICHTEXT_UNDERLINE;
            if (span->flags&RMGUI_RICHTEXT_ITALIC) span->flags|=RMGUI_RICHTEXT_STRIKE;
        }
    }
    for (size_t i=0;i<widgets.markdown.document.paragraph_count;++i)
        widgets.paragraphs[i].align=(rmgui_richtext_align_t)widgets.rich_mode;
    if (rich_layout(dpx(360))!=0 || SHOW(rmgui_richtext_init)(&widgets.rich.state,&widgets.rich_layout)!=0) return -1;
    widgets.rich.state.host=&widgets.host;
    widgets.rich.inline_paint=inline_gem;
    /* This page uses an unshaped layout. */
    (void)SHOW(rmgui_richtext_prepare_to); (void)SHOW(rmgui_a11y_richtext_selection);
    (void)SHOW(rmgui_backdrop_tile_clipped_to); (void)SHOW(rmgui_style_decode_with_assets_and_ext_kdl);
    return 0;
}
static int refresh_fonts(void)
{
    if (widgets.font_live==3 && widgets.font_generation==g.font_generation &&
        widgets.font_class==g.interface_class) return 0;
    if (widgets.font_live>=1) rmgui_font_fini(&widgets.bold);
    if (widgets.font_live>=2) rmgui_font_fini(&widgets.italic);
    if (widgets.font_live>=3) rmgui_font_fini(&widgets.mono);
    widgets.font_live=0;
    if (init_font(&widgets.bold,g.interface_class,FONT_VARIANT_BOLD)!=0) return -1;
    widgets.font_live=1;
    if (init_font(&widgets.italic,g.interface_class,FONT_VARIANT_ITALIC)!=0) return -1;
    widgets.font_live=2;
    if (init_font(&widgets.mono,FONT_CLASS_MONO,FONT_VARIANT_REGULAR)!=0) return -1;
    widgets.font_live=3; widgets.font_generation=g.font_generation;
    widgets.font_class=g.interface_class;
    widgets.rich_width=0;
    SHOW(rmgui_field_layout_invalidate)(&widgets.combo_layout);
    rmgui_field_layout_invalidate(&widgets.editor_layout);
    for (int i=0;i<RMGUI_COLORPICKER_FIELD_COUNT;++i)
        rmgui_field_layout_invalidate(&widgets.colour_fields.layout[i]);
    return 0;
}
static int enter(void)
{
    if (widgets.entered) return refresh_fonts()!=0?-1:styles();
    widgets.combo.field_style=&widgets.field_style;
    widgets.combo.row_style=&widgets.normal_style;
    widgets.combo.active_style=&widgets.active_style;
    widgets.colour.style=&widgets.resolved[2];
    widgets.colour.field_style=&widgets.field_style;
    widgets.host=(rmgui_host_t){.clipboard_get=clipboard_get,.clipboard_set=clipboard_set};
    if (rmgui_style_ext_init(&widgets.extensions,widgets.classes,5,widgets.properties,40)!=0 ||
        SHOW(rmgui_combo_style_register)(&widgets.extensions,&widgets.class_ids[0])!=0 ||
        SHOW(rmgui_datepicker_style_register)(&widgets.extensions,&widgets.class_ids[1])!=0 ||
        SHOW(rmgui_colorpicker_style_register)(&widgets.extensions,&widgets.class_ids[2])!=0 ||
        SHOW(rmgui_toast_style_register)(&widgets.extensions,&widgets.class_ids[3])!=0 || register_rich()!=0) return -1;
    rmgui_style_ext_value_t overlay={.kind=RMGUI_STYLE_EXT_COLOR,.color={45,95,145,255}};
    if (rmgui_style_ext_set(&widgets.extensions,widgets.class_ids[0],0,RMGUI_STYLE_STATE_SELECTED,&overlay)!=0) return -1;
    overlay.color=(rmgui_color_t){125,200,245,255};
    if (rmgui_style_ext_set(&widgets.extensions,widgets.class_ids[0],2,RMGUI_STYLE_STATE_FOCUSED,&overlay)!=0 ||
        styles()!=0) return -1;
    if (refresh_fonts()!=0) return -1;
    if (rmgui_layer_alloc(&widgets.preview,2048,1024,32)!=0) return -1;
    for (size_t i=0;i<5000;++i) {
        (void)snprintf(widgets.entries[i],sizeof widgets.entries[i],"Quest %04zu",i);
        widgets.entry_ptrs[i]=widgets.entries[i];
    }
    rmgui_field_t field={0}; field.host=&widgets.host;
    if (rmgui_field_bind(&field,widgets.draft,64)!=0 ||
        SHOW(rmgui_combo_bind)(&widgets.combo.state,&field,widgets.entry_ptrs,5000,widgets.matches,5000,
            widgets.committed,sizeof widgets.committed,5)!=0) return -1;
    widgets.combo.state.flags=RMGUI_COMBO_FREE_TEXT|RMGUI_COMBO_AUTOCOMPLETE;
    if (SHOW(rmgui_combo_commit)(&widgets.combo.state,42)!=0) return -1;
    rmgui_datepicker_config_t config={.months=months,.weekdays=weekdays,.month_count=12,.weekday_count=7,
        .week_start=1,.minimum={1900,1,1},.maximum={2400,12,31},.initial={2026,11,17},.today={2026,11,17},
        .disabled=weekends,.mode=RMGUI_DATEPICKER_RANGE,.show_today=1,.iso_weeks=1,.time_row=1,.seconds=12*3600};
    if (SHOW(rmgui_datepicker_init)(&widgets.date,&config)!=0 ||
        SHOW(rmgui_colorpicker_init)(&widgets.colour.state,palette[3],palette,5,widgets.recent,12)!=0) return -1;
    widgets.colour.state.host=&widgets.host;
    char *buffers[8]; size_t capacities[8];
    for (int i=0;i<8;++i) { buffers[i]=widgets.colour_bytes[i]; capacities[i]=15; }
    if (SHOW(rmgui_colorpicker_bind_fields)(&widgets.colour.state,&widgets.colour_fields,buffers,capacities)!=0 ||
        SHOW(rmgui_colorpicker_remember)(&widgets.colour.state)!=0 ||
        SHOW(rmgui_toast_init)(&widgets.toast,widgets.notifications,16,3)!=0) return -1;
    static const char help[]="# Quest briefing\n**Choose a quest** and *plan your dates*.\n- Tune the `RGBA` colour and save a swatch.\n- Gem `\xef\xbf\xbc` uses the inline glyph hook.\n- [Open help](help) or select and copy this text.\nEdit this Markdown below; the view updates live.";
    memcpy(widgets.source,help,sizeof help);
    widgets.editor.multiline=1; widgets.editor.host=&widgets.host;
    if (rmgui_field_bind(&widgets.editor,widgets.source,2048)!=0) return -1;
    widgets.markdown.text=widgets.plain; widgets.markdown.text_capacity=sizeof widgets.plain;
    widgets.markdown.spans=widgets.spans; widgets.markdown.span_capacity=256;
    widgets.markdown.paragraphs=widgets.paragraphs; widgets.markdown.paragraph_capacity=128;
    widgets.rich_layout.lines=widgets.lines; widgets.rich_layout.capacity=256;
    if (parse()!=0) return -1;
    widgets.entered=1; return 0;
}
static int panel(size_t parent,int cell,int height)
{
    rmgui_layout_node_t n;
    node_init(&n,node_id(TAG_EXHIBIT,(unsigned)cell),RMGUI_LAYOUT_NODE_KIND_FIXED);
    n.flex=1; n.preferred_h=dpx(height); n.focusable=1;
    return exhibit_node(&n,(int)parent,cell,&widgets.nodes[cell]);
}
static int build(int parent)
{
    rmgui_layout_node_t n; size_t body,row;
    if (enter()!=0 || add_paragraph(parent,"Filter 5,000 quests, schedule a range, tune its colour, and edit the live help below.",-1,1,0,0)!=0) return -1;
    rmgui_scroll_t scroll={0}; scroll.axes=RMGUI_SCROLL_AXES_Y; scroll.scrollbar=RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    node_init(&n,node_id(TAG_EXHIBIT,VIEWPORT),RMGUI_LAYOUT_NODE_KIND_SCROLL);
    if (rmgui_layout_scroll_declare(&g.kernel,n.id,&scroll,&widgets.scroll)!=0) return -1;
    n.scroll=widgets.scroll; n.overflow=RMGUI_LAYOUT_OVERFLOW_SCROLL_Y; n.flex=1; n.align=RMGUI_LAYOUT_ALIGN_STRETCH;
    if (exhibit_node(&n,parent,VIEWPORT,&widgets.viewport)!=0) return -1;
    node_init(&n,node_id(TAG_EXHIBIT,100),RMGUI_LAYOUT_NODE_KIND_VBOX); n.gap=dpx(8); n.align=RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&n,(int)widgets.viewport,&body)!=0) return -1;
    node_init(&n,node_id(TAG_EXHIBIT,101),RMGUI_LAYOUT_NODE_KIND_HBOX); n.gap=dpx(6); n.overflow=RMGUI_LAYOUT_OVERFLOW_WRAP;
    if (node_append(&n,(int)body,&row)!=0) return -1;
    for (int i=0;i<BUTTON_COUNT;++i) {
        node_init(&n,node_id(TAG_EXHIBIT,(unsigned)(FIRST_BUTTON+i)),RMGUI_LAYOUT_NODE_KIND_BUTTON);
        n.text=buttons[i]; n.font_px=body_px(); n.preferred_w=dpx(135); n.preferred_h=dpx(30); n.focusable=1;
        if (exhibit_node(&n,(int)row,FIRST_BUTTON+i,&widgets.nodes[FIRST_BUTTON+i])!=0) return -1;
    }
    for (int line=0;line<2;++line) {
        node_init(&n,node_id(TAG_EXHIBIT,(unsigned)(110+line)),RMGUI_LAYOUT_NODE_KIND_HBOX);
        n.gap=dpx(12); n.align=RMGUI_LAYOUT_ALIGN_STRETCH;
        if (node_append(&n,(int)body,&row)!=0 || panel(row,line?COLOUR:COMBO,line?340:300)!=0 ||
            panel(row,line?HELP:DATE,line?340:300)!=0) return -1;
    }
    if (panel(body,EDITOR,120)!=0 || panel(body,NOTICES,105)!=0) return -1;
    for (size_t first=0;first<NAMES_COUNT(vocabulary);first+=3) {
        char *line=widgets.vocabulary_lines[first/3]; size_t used=0;
        for (size_t i=first;i<first+3 && i<NAMES_COUNT(vocabulary);++i) {
            int n=snprintf(line+used,sizeof widgets.vocabulary_lines[0]-used,"%s%s=%d",
                i==first?"":" / ",exhibit(vocabulary[i].name)+6,vocabulary[i].value);
            if (n<0 || (size_t)n>=sizeof widgets.vocabulary_lines[0]-used) return -1;
            used+=(size_t)n;
        }
        if (add_paragraph((int)body,line,-1,0,0,0)!=0) return -1;
    }
    return 0;
}
static rmgui_rect_t content(rmgui_rect_t r)
{ r.x+=dpx(6); r.y+=dpx(28); r.w-=dpx(12); r.h-=dpx(34); return r; }
static rmgui_rect_t combo_row(rmgui_rect_t r)
{ r=content(r); r.h=dpx(34); return r; }
static rmgui_rect_t combo_popup(rmgui_rect_t r)
{ r=combo_row(r); r.y+=r.h; r.h=dpx(150); return r; }
static rmgui_rect_t toast_area(rmgui_rect_t r)
{ r=content(r); r.y+=dpx(72); r.h=dpx(130); return r; }
static rmgui_field_metrics_t metrics(void)
{ return (rmgui_field_metrics_t){&g.font,body_px(),dpx(22),1,g.scale_percent,1,&g.style}; }
static int field_layout(rmgui_field_t *field,rmgui_field_layout_t *layout,rmgui_rect_t r)
{
    rmgui_paint_inset_t inset={widgets.field_style.padding_x+1,widgets.field_style.padding_y+1};
    rmgui_rect_t box=rmgui_paint_content_box(r,inset);
    rmgui_field_metrics_t m=metrics();
    return rmgui_field_layout(field,&m,box,layout);
}
static int colour_layout(rmgui_rect_t r)
{
    rmgui_field_metrics_t m=metrics(); rmgui_rect_t box=content(r);
    int width=box.w/4, w=width-dpx(3), h=dpx(30);
    for (int row=0;row<2;++row) {
        int y=box.y+dpx(226+row*35);
        for (int col=0;col<4;++col)
            widgets.colour_rects[row*4+col]=(rmgui_rect_t){box.x+col*width,y,w,h};
    }
    return SHOW(rmgui_colorpicker_fields_layout)(&widgets.colour.state,&m,widgets.colour.field_style,widgets.colour_rects);
}
static rmgui_rect_t colour_area(rmgui_rect_t r)
{ r=content(r); r.h=dpx(178); r.w=r.w*2/3; return r; }
static int calendar_layout(rmgui_rect_t box)
{
    if (box.w>0 && box.h>0 && memcmp(&widgets.calendar.bounds,&box,sizeof box)==0 &&
        widgets.calendar_zoom==widgets.date.zoom &&
        widgets.calendar_iso_weeks==widgets.date.config.iso_weeks &&
        widgets.calendar_time_row==widgets.date.config.time_row) return 0;
    if (SHOW(rmgui_datepicker_layout)(&widgets.date,box,&widgets.calendar)!=0) return -1;
    widgets.calendar_zoom=widgets.date.zoom;
    widgets.calendar_iso_weeks=widgets.date.config.iso_weeks;
    widgets.calendar_time_row=widgets.date.config.time_row;
    return 0;
}
static void title(rmgui_target_t *target,int prepare,rmgui_rect_t r,rmgui_rect_t clip,const char *text)
{ showcase_rmgui_paint_text(target,prepare,&g.font,r,clip,r.x+dpx(6),r.y+dpx(4),text,strlen(text),body_px(),g.style.colors.text); }
static void paint_toasts(const rmgui_ui_t *ui,int prepare,rmgui_rect_t r)
{
    widgets.toast.width=r.w<dpx(440)?r.w:dpx(440);
    widgets.toast.height=dpx(38); widgets.toast.gap=dpx(4);
    if (SHOW(rmgui_toast_arrange)(&widgets.toast,r)!=0) return;
    if ((prepare || ui->target->kind==RMGUI_TARGET_CPU) &&
        SHOW(rmgui_toast_prepare)(ui,&widgets.toast,widgets.toast_styles)!=0) return;
    if (prepare) return;
    if (SHOW(rmgui_toast_draw)(ui,&widgets.toast,widgets.toast_styles)!=0) return;
    exhibit("rmgui_toast_paint_to");
    if (ui->target->kind==RMGUI_TARGET_CPU) exhibit("rmgui_toast_paint");
}
int widgets_clip_safe(int cell)
{
    return cell == VIEWPORT;
}

static void paint(rmgui_target_t *target,int prepare,size_t index,const rmgui_layout_snapshot_node_t *node,int cell)
{
    (void)index; rmgui_rect_t r=node->rect,clip=node->clip;
    if (cell==VIEWPORT) {
        if (styles()!=0) { note_diagnostic("Widgets extension resolution refused"); return; }
        paint_scroll_default(target,prepare,rmgui_layout_scroll_state(&g.kernel,widgets.scroll),clip,&g.style); return;
    }
    /* Siblings share the viewport clip. Skip untouched cells before a
     * direct layer can blend its rounded face over the retained pixels. */
    rmgui_rect_t visible=rmgui_rect_intersect(r,clip);
    if (visible.w<=0 || visible.h<=0) return;
    if (cell>=FIRST_BUTTON && cell<FIRST_BUTTON+BUTTON_COUNT) {
        rmgui_style_resolved_t rs; int b=cell-FIRST_BUTTON;
        if (resolve(RMGUI_STYLE_CLASS_BUTTON,widgets.button[b].states,&rs)==0)
            showcase_rmgui_button_paint(target,prepare,&g.font,&rs,r,clip,buttons[b]);
        return;
    }
    showcase_rmgui_draw_fill_rect(target,prepare,visible,g.style.colors.panel);
    const rmgui_ui_t ui={.target=target,.font=&g.font,.clip=clip,.theme=&g.style,
        .font_px=SHEET_FONT_PX,.scale_percent=g.scale_percent};
    if (cell==COMBO) {
        title(target,prepare,r,clip,"Quest / type to filter; arrows and Enter commit");
        rmgui_combo_t *combo=&widgets.combo.state;
        rmgui_rect_t row=combo_row(r),popup=combo_popup(r);
        rmgui_field_caret_t caret=combo->field.states&RMGUI_STYLE_STATE_FOCUSED?
            RMGUI_FIELD_CARET_SHOWN:RMGUI_FIELD_CARET_HIDDEN;
        if (field_layout(&combo->field,&widgets.combo_layout,row)!=0) return;
        if ((prepare || target->kind==RMGUI_TARGET_CPU) &&
            SHOW(rmgui_combo_prepare)(&ui,&widgets.combo,&widgets.combo_layout)!=0) return;
        if (!prepare) {
            if (SHOW(rmgui_combo_draw)(&ui,&widgets.combo,row,popup,&widgets.combo_layout,caret)!=0) return;
            exhibit("rmgui_combo_paint_to");
            exhibit("rmgui_combo_suggestion");
            if (target->kind==RMGUI_TARGET_CPU) exhibit("rmgui_combo_paint");
        }
        char status[128]; (void)snprintf(status,sizeof status,"%zu matches / %s / %s",combo->match_count,
            combo->flags&RMGUI_COMBO_FREE_TEXT?"free text":"restricted",combo->mode==RMGUI_COMBO_PREFIX?"prefix":"substring");
        rmgui_rect_t status_rect=r; status_rect.y+=dpx(230); title(target,prepare,status_rect,clip,status);
        if (!combo->open) paint_toasts(&ui,prepare,toast_area(r));
    } else if (cell==DATE) {
        rmgui_date_t civil; rmgui_iso_week_t week; char caption[128];
        if (SHOW(rmgui_date_civil_from_days)(widgets.date.focus,&civil)!=0 ||
            !SHOW(rmgui_date_valid)(civil) || SHOW(rmgui_date_iso_week)(civil,&week)!=0) return;
        (void)snprintf(caption,sizeof caption,"Calendar / %04d-%02d-%02d / ISO %d W%02d; weekends disabled",
            civil.year,civil.month,civil.day,week.year,week.week);
        title(target,prepare,r,clip,caption);
        if (calendar_layout(content(r))!=0) return;
        if ((prepare || target->kind==RMGUI_TARGET_CPU) &&
            SHOW(rmgui_datepicker_prepare)(&ui,&widgets.date)!=0) return;
        if (!prepare) {
            if (SHOW(rmgui_datepicker_draw)(&ui,&widgets.date,&widgets.resolved[1],&widgets.calendar)!=0) return;
            exhibit("rmgui_datepicker_paint_to");
            if (target->kind==RMGUI_TARGET_CPU) exhibit("rmgui_datepicker_paint");
        }
    } else if (cell==COLOUR) {
        title(target,prepare,r,clip,widgets.sample_requested?
            "Eyedropper armed / click a pixel in this panel; Escape cancels":
            "Colour / SV, hue, alpha; HEX R G B / H S V A");
        if (colour_layout(r)!=0) return;
        if ((prepare || target->kind==RMGUI_TARGET_CPU) &&
            SHOW(rmgui_colorpicker_fields_prepare)(&ui,&widgets.colour)!=0) return;
        if (!prepare) {
            if (SHOW(rmgui_colorpicker_draw)(&ui,&widgets.colour,colour_area(r))==0) {
                exhibit("rmgui_colorpicker_paint_to");
                if (target->kind==RMGUI_TARGET_CPU) exhibit("rmgui_colorpicker_paint");
            }
            if (SHOW(rmgui_colorpicker_fields_draw)(&ui,&widgets.colour,widgets.colour_rects,
                    RMGUI_FIELD_CARET_SHOWN)==0) {
                exhibit("rmgui_colorpicker_fields_paint_to");
                if (target->kind==RMGUI_TARGET_CPU) exhibit("rmgui_colorpicker_fields_paint");
            }
        }
        const rmgui_colorpicker_t *colour=&widgets.colour.state;
        rmgui_colorpicker_hsva_t hsv; rmgui_color_t roundtrip,newest; char values[160];
        if (SHOW(rmgui_colorpicker_rgb_to_hsv)(colour->rgba,&hsv)!=0 ||
            SHOW(rmgui_colorpicker_hsv_to_rgb)(hsv,&roundtrip)!=0 ||
            SHOW(rmgui_colorpicker_recent)(colour,0,&newest)!=0) return;
        int error=abs((int)roundtrip.r-colour->rgba.r)+abs((int)roundtrip.g-colour->rgba.g)+
            abs((int)roundtrip.b-colour->rgba.b);
        (void)snprintf(values,sizeof values,"H %u / S %u / V %u; round-trip sum error %d; recent #%02x%02x%02x",
            hsv.h,hsv.s,hsv.v,error,newest.r,newest.g,newest.b);
        rmgui_rect_t telemetry=r; telemetry.y+=dpx(207); title(target,prepare,telemetry,clip,values);
        rmgui_rect_t card=content(r); card.x+=card.w*2/3+dpx(12); card.w=card.w/3-dpx(18); card.y+=dpx(20); card.h=dpx(130);
        if (!prepare) {
            rmgui_layer_shadow_t shadow={0};
            shadow.color=(rmgui_color_t){0,0,0,120}; shadow.offset_x=dpx(3); shadow.offset_y=dpx(5);
            shadow.blur_px=dpx(5); shadow.radii=(rmgui_corner_radii_t){dpx(12),dpx(12),dpx(12),dpx(12)};
            rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
            /* rmgui_layer_begin paints an identity transform directly, the
             * shadow first; the record scope takes the same direct path so
             * anti-aliased edges blend once, as on the CPU. */
            if (target->kind==RMGUI_TARGET_RECORD) {
                if (show_scope_begin(target,card,clip,&transform,&shadow)==0) {
                    rmgui_draw_fill_rounded_to(target,show_local_rect(target,card),dpx(12),colour->rgba);
                    show_scope_end(target);
                }
            } else {
                rmgui_layer_target_t out;
                if (rmgui_layer_begin(&widgets.preview,target->destination.cpu,card,clip,&transform,&shadow,&out)==0) {
                    rmgui_target_t layer=rmgui_target_cpu(out.fb);
                    layer.antialias=target->antialias;
                    rmgui_draw_fill_rounded_to(&layer,out.rect,dpx(12),colour->rgba);
                    rmgui_layer_end(&widgets.preview);
                }
            }
        }
        title(target,prepare,card,clip,"Preview");
    } else if (cell==HELP) {
        title(target,prepare,r,clip,"Live help / select, copy, and activate links");
        rmgui_rect_t box=content(r);
        if (rich_layout(box.w)!=0) return;
        if ((prepare || target->kind==RMGUI_TARGET_CPU) &&
            SHOW(rmgui_richtext_prepare)(&ui,&widgets.rich)!=0) return;
        if (!prepare) {
            if (SHOW(rmgui_richtext_draw)(&ui,&widgets.rich,box)!=0) return;
            exhibit("rmgui_richtext_paint_to");
            if (target->kind==RMGUI_TARGET_CPU) exhibit("rmgui_richtext_paint");
        }
    } else if (cell==EDITOR) {
        title(target,prepare,r,clip,"Markdown editor / **bold**, *italic*, `mono`, [link](id), lists and headings");
        rmgui_rect_t box=content(r);
        if (field_layout(&widgets.editor,&widgets.editor_layout,box)==0)
            showcase_rmgui_field_paint(target,prepare,&g.font,&widgets.field_style,box,clip,&widgets.editor,&widgets.editor_layout,
                widgets.editor.states&RMGUI_STYLE_STATE_FOCUSED?RMGUI_FIELD_CARET_SHOWN:RMGUI_FIELD_CARET_HIDDEN);
    } else if (cell==NOTICES) {
        title(target,prepare,r,clip,"Notifications / top quest panel: hover pauses; Undo is an action; x dismisses");
        char status[160];
        (void)snprintf(status,sizeof status,"Queue %zu / %zu slots; %zu visible; clipboard %zu bytes; link %d; rc %d",
            widgets.toast.count,widgets.toast.capacity,widgets.toast.max_visible,widgets.clipboard_length,widgets.last_link,widgets.rc);
        r.y+=dpx(28); title(target,prepare,r,clip,status);
    }
}
static void trigger(int button)
{
    widgets.rc=0;
    rmgui_combo_t *combo=&widgets.combo.state;
    if (button<4) {
        widgets.rc=SHOW(rmgui_combo_open)(combo,0);
        if (!widgets.rc) widgets.rc=SHOW(rmgui_toast_enqueue)(&widgets.toast,++widgets.next_toast,
            buttons[button],button==1?"Undo":NULL,(rmgui_toast_severity_t)button,4000);
    }
    else if (button==4) combo->flags^=RMGUI_COMBO_FREE_TEXT;
    else if (button==5) { combo->mode=combo->mode==RMGUI_COMBO_PREFIX?RMGUI_COMBO_SUBSTRING:RMGUI_COMBO_PREFIX;
        widgets.rc=SHOW(rmgui_combo_filter)(combo); }
    else if (button==6) combo->flags^=RMGUI_COMBO_AUTOCOMPLETE;
    else if (button==7) widgets.rc=SHOW(rmgui_combo_revert)(combo);
    else if (button==8) widgets.rc=SHOW(rmgui_datepicker_zoom)(&widgets.date,(rmgui_datepicker_zoom_t)((widgets.date.zoom+1)%3));
    else if (button==9) { widgets.date.config.mode=widgets.date.config.mode==RMGUI_DATEPICKER_RANGE?RMGUI_DATEPICKER_SINGLE:RMGUI_DATEPICKER_RANGE; widgets.date.pending=0; }
    else if (button==10) widgets.rc=SHOW(rmgui_colorpicker_remember)(&widgets.colour.state);
    else if (button==11) widgets.rc=SHOW(rmgui_richtext_select)(&widgets.rich.state,0,widgets.markdown.document.length);
    else if (button==12) {
        size_t bytes;
        widgets.rc=SHOW(rmgui_richtext_copy)(&widgets.rich.state,widgets.clipboard,sizeof widgets.clipboard,&bytes);
        if (!widgets.rc) widgets.clipboard_length=bytes;
    } else if (button==13) widgets.toast.corner=(rmgui_toast_corner_t)((widgets.toast.corner+1)%4);
    else if (button==14) widgets.toast.reduced_motion^=1;
    else if (button==15) {
        rmgui_input_result_t result;
        widgets.rc=SHOW(rmgui_colorpicker_accessibility_action)(&widgets.colour.state,RMGUI_COLORPICKER_HUE,1,0,&result);
    } else if (button==16) {
        rmgui_input_result_t result;
        widgets.rc=SHOW(rmgui_datepicker_a11y_action)(&widgets.date,RMGUI_DATEPICKER_GRID,1,0,&result);
    } else if (button==17) {
        rmgui_input_result_t result;
        for (size_t i=0;i<widgets.markdown.document.span_count;++i) if (widgets.spans[i].link_id) {
            widgets.rc=SHOW(rmgui_richtext_a11y_action)(&widgets.rich.state,i,&result);
            if (!widgets.rc) widgets.last_link=result.value;
            break;
        }
    }
    else { widgets.rich_mode=(widgets.rich_mode+1)%3; widgets.rc=parse(); }
}
static int inside(rmgui_rect_t r,int x,int y)
{ return x>=r.x && y>=r.y && (int64_t)x<(int64_t)r.x+r.w && (int64_t)y<(int64_t)r.y+r.h; }
static void damage_widget(size_t index)
{
    damage_rect(rmgui_rect_intersect(node_rect(index), node_clip(index)));
}

static rmgui_input_result_t colour_event(rmgui_rect_t r,const rmgui_input_t *in)
{
    rmgui_input_result_t result={0};
    rmgui_field_metrics_t m=metrics();
    if (widgets.sample_requested && in->kind==RMGUI_INPUT_KIND_KEY && in->u.key.key==RMGUI_INPUT_KEY_ESCAPE) {
        widgets.sample_requested=0;
        return (rmgui_input_result_t){.kind=RMGUI_INPUT_RESULT_CANCEL,.consumed=1,.repaint=1};
    }
    if (widgets.sample_requested && in->kind==RMGUI_INPUT_KIND_POINTER_PRESS) {
        int x=in->u.pointer.x,y=in->u.pointer.y;
        if (x<0 || y<0 || x>=g.fb.width || y>=g.fb.height) return result;
        const uint8_t *pixel=g.fb.pixels+((size_t)y*(size_t)g.fb.width+(size_t)x)*4;
        widgets.rc=SHOW(rmgui_colorpicker_set_rgba)(&widgets.colour.state,
            (rmgui_color_t){pixel[0],pixel[1],pixel[2],pixel[3]});
        widgets.sample_requested=0;
        return (rmgui_input_result_t){.kind=widgets.rc?RMGUI_INPUT_RESULT_REFUSED:RMGUI_INPUT_RESULT_CHANGE,
            .consumed=1,.repaint=1,.cursor=RMGUI_CURSOR_POINTER};
    }
    int focused=-1;
    for (int i=0;i<8;++i)
        if (widgets.colour_fields.field[i].states&RMGUI_STYLE_STATE_FOCUSED) focused=i;
    if (in->kind==RMGUI_INPUT_KIND_POINTER_PRESS) {
        int hit=-1;
        for (int i=0;i<8;++i)
            if (inside(widgets.colour_rects[i],in->u.pointer.x,in->u.pointer.y)) hit=i;
        if (focused>=0 && focused!=hit) {
            damage_widget(widgets.nodes[COLOUR]);
            rmgui_input_t out={.kind=RMGUI_INPUT_KIND_FOCUS_OUT};
            result=SHOW(rmgui_colorpicker_field_event)(&widgets.colour,(size_t)focused,&m,
                widgets.colour_rects[focused],&out);
            if (result.kind==RMGUI_INPUT_RESULT_CHANGE) exhibit("rmgui_colorpicker_field_commit");
        }
        if (hit>=0 && hit!=focused) {
            damage_widget(widgets.nodes[COLOUR]);
            rmgui_input_t focus={.kind=RMGUI_INPUT_KIND_FOCUS_IN};
            result=rmgui_field_input(&widgets.colour_fields.field[hit],&widgets.colour_fields.layout[hit],
                widgets.colour_rects[hit],&focus);
        }
        focused=hit;
    }
    if (focused>=0 && in->kind!=RMGUI_INPUT_KIND_FOCUS_IN) {
        result=SHOW(rmgui_colorpicker_field_event)(&widgets.colour,(size_t)focused,&m,
            widgets.colour_rects[focused],in);
        exhibit("rmgui_colorpicker_field_input");
        if (result.kind==RMGUI_INPUT_RESULT_CHANGE &&
            (in->kind==RMGUI_INPUT_KIND_FOCUS_OUT ||
             (in->kind==RMGUI_INPUT_KIND_KEY && in->u.key.key==RMGUI_INPUT_KEY_ENTER))) {
            exhibit("rmgui_colorpicker_field_commit"); exhibit("rmgui_colorpicker_fields_sync");
            if (focused>=RMGUI_COLORPICKER_FIELD_H) exhibit("rmgui_colorpicker_set_hsva");
            else exhibit("rmgui_colorpicker_set_rgba");
        }
        if (result.consumed) return result;
    }
    result=SHOW(rmgui_colorpicker_event)(&widgets.colour,colour_area(r),in);
    exhibit("rmgui_colorpicker_input");
    if (result.kind==RMGUI_INPUT_RESULT_CHANGE) {
        exhibit("rmgui_colorpicker_fields_sync");
        if (widgets.colour.state.focus>=RMGUI_COLORPICKER_SWATCH_BASE) {
            exhibit("rmgui_colorpicker_choose"); exhibit("rmgui_colorpicker_set_rgba");
        } else exhibit("rmgui_colorpicker_set_hsva");
    }
    if (result.kind==RMGUI_INPUT_RESULT_ACTION && result.value==RMGUI_COLORPICKER_ACTION_EYEDROPPER) {
        widgets.sample_requested=1; result.repaint=1;
    }
    if (widgets.sample_requested) result.cursor=RMGUI_CURSOR_POINTER;
    return result;
}
static int event(size_t index,int cell,const rmgui_input_t *in)
{
    rmgui_input_result_t result={0}; rmgui_rect_t r=node_rect(index);
    size_t count=widgets.toast.count, clipboard=widgets.clipboard_length;
    int last_link=widgets.last_link, rc=widgets.rc;
    if (cell==VIEWPORT) result=rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel,widgets.scroll),in);
    else if (cell>=FIRST_BUTTON && cell<FIRST_BUTTON+BUTTON_COUNT) {
        result=rmgui_button_input(&widgets.button[cell-FIRST_BUTTON],r,in);
        if (result.kind==RMGUI_INPUT_RESULT_ACTIVATE) trigger(cell-FIRST_BUTTON);
    } else if (cell==COMBO) {
        if (in->kind==RMGUI_INPUT_KIND_POINTER_PRESS)
            widgets.toast_keyboard=!inside(combo_row(r),in->u.pointer.x,in->u.pointer.y);
        if (!widgets.combo.state.open) result=SHOW(rmgui_toast_input)(&widgets.toast,
            widgets.toast_keyboard?0:SIZE_MAX,in);
        if (widgets.toast.count<count) exhibit("rmgui_toast_dismiss");
        if (!result.consumed) result=SHOW(rmgui_combo_input)(&widgets.combo.state,&widgets.combo_layout,combo_row(r),combo_popup(r),in);
        if (result.kind==RMGUI_INPUT_RESULT_SUBMIT) exhibit("rmgui_combo_commit");
    }
    else if (cell==DATE) {
        rmgui_datepicker_t before=widgets.date;
        result=SHOW(rmgui_datepicker_input)(&widgets.date,&widgets.calendar,in);
        if (before.year!=widgets.date.year || before.month!=widgets.date.month) exhibit("rmgui_datepicker_navigate");
        if (before.seconds!=widgets.date.seconds) exhibit("rmgui_datepicker_time");
        if (before.first!=widgets.date.first || before.last!=widgets.date.last || before.pending!=widgets.date.pending)
            exhibit("rmgui_datepicker_select");
    }
    else if (cell==COLOUR) {
        result=colour_event(r,in);
    } else if (cell==HELP) {
        result=SHOW(rmgui_richtext_input)(&widgets.rich.state,content(r),in);
        if (result.kind==RMGUI_INPUT_RESULT_ACTIVATE) widgets.last_link=result.value;
    } else if (cell==EDITOR) {
        result=rmgui_field_input(&widgets.editor,&widgets.editor_layout,content(r),in);
        if (result.kind==RMGUI_INPUT_RESULT_CHANGE) widgets.rc=parse();
    } else if (cell==NOTICES) result=SHOW(rmgui_toast_input)(&widgets.toast,0,in);
    if (in->kind==RMGUI_INPUT_KIND_WHEEL && !result.consumed)
        result=rmgui_scroll_input(rmgui_layout_scroll_state(&g.kernel,widgets.scroll),in);
    if (result.repaint || result.consumed) damage_widget(index);
    if (cell==EDITOR && result.kind==RMGUI_INPUT_RESULT_CHANGE)
        damage_widget(widgets.nodes[HELP]);
    if (cell>=FIRST_BUTTON && cell<FIRST_BUTTON+BUTTON_COUNT && result.kind==RMGUI_INPUT_RESULT_ACTIVATE) {
        int b=cell-FIRST_BUTTON;
        int affected=b<8 || b==13 || b==14?COMBO:b==8 || b==9 || b==16?DATE:
            b==10 || b==15?COLOUR:b==12?NOTICES:HELP;
        damage_widget(widgets.nodes[affected]);
    }
    if (widgets.toast.count!=count)
        damage_widget(widgets.nodes[COMBO]);
    if (widgets.toast.count!=count || widgets.clipboard_length!=clipboard ||
        widgets.last_link!=last_link || widgets.rc!=rc)
        damage_widget(widgets.nodes[NOTICES]);
    note_result("widgets",result); return result.consumed;
}
static int hotspots(void)
{
    static const char *const names[]={"widgets-combo","widgets-calendar","widgets-colour","widgets-help","widgets-editor","widgets-toasts"};
    static char state[256];
    rmgui_rect_t stack=toast_area(node_rect(widgets.nodes[COMBO]));
    widgets.toast.width=stack.w<dpx(440)?stack.w:dpx(440);
    widgets.toast.height=dpx(38); widgets.toast.gap=dpx(4);
    if (styles()!=0 || SHOW(rmgui_toast_arrange)(&widgets.toast,stack)!=0 ||
        calendar_layout(content(node_rect(widgets.nodes[DATE])))!=0 ||
        colour_layout(node_rect(widgets.nodes[COLOUR]))!=0 ||
        rich_layout(content(node_rect(widgets.nodes[HELP])).w)!=0) return -1;
    const rmgui_combo_t *combo=&widgets.combo.state;
    rmgui_color_t rgba=widgets.colour.state.rgba;
    (void)snprintf(state,sizeof state,"matches=%zu selected=%zu date=%d range=%d colour=#%02x%02x%02x%02x queue=%zu link=%d clipboard=%zu rc=%d help=%zu map=%zu compat=%zu draft=%.64s",
        combo->match_count,combo->selected,widgets.date.focus,widgets.date.pending,rgba.r,rgba.g,rgba.b,rgba.a,
        widgets.toast.count,widgets.last_link,widgets.clipboard_length,widgets.rc,widgets.markdown.document.length,
        widgets.markdown_runs,widgets.compat_runs,combo->field.text);
    if (push_hotspot("widgets-state",state,g.page,node_rect(widgets.nodes[COMBO]))!=0) return -1;
    for (int i=0;i<6;++i) {
        rmgui_rect_t rect=node_rect(widgets.nodes[i]);
        if (i==COMBO) rect=combo_row(rect);
        else if (i==EDITOR || i==HELP) rect=content(rect);
        if (push_hotspot(names[i],names[i],g.page,rect)!=0) return -1;
    }
    for (int i=0;i<BUTTON_COUNT;++i)
        if (push_hotspot("widgets-button",buttons[i],g.page,node_rect(widgets.nodes[FIRST_BUTTON+i]))!=0) return -1;
    if (SHOW(rmgui_datepicker_cells)(&widgets.date,widgets.calendar_cells,42)!=0) return -1;
    for (int i=0;i<51;++i) {
        rmgui_rect_t rect=i<42?widgets.calendar.cells[i]:i==42?widgets.calendar.previous:
            i==43?widgets.calendar.title:i==44?widgets.calendar.next:widgets.calendar.time[i-45];
        /* push_hotspot keeps the pointer: the labels live in static storage. */
        static char labels[51][32];
        char *label=labels[i];
        if (i<42) (void)snprintf(label,sizeof labels[0],"Calendar cell %d",i);
        else if (i<45) (void)snprintf(label,sizeof labels[0],"Calendar %s",i==42?"previous":i==43?"title":"next");
        else (void)snprintf(label,sizeof labels[0],"Calendar time stepper %d",i-45);
        if (push_hotspot("widgets-date",label,g.page,rect)!=0) return -1;
    }
    rmgui_colorpicker_geometry_t geometry;
    if (SHOW(rmgui_colorpicker_geometry)(widgets.colour.style,colour_area(node_rect(widgets.nodes[COLOUR])),&geometry)!=0) return -1;
    geometry.palette.w=geometry.recent.w=widgets.resolved[2].properties[2].integer;
    if (push_hotspot("widgets-sv","Saturation / value drag",g.page,geometry.sv)!=0 ||
        push_hotspot("widgets-hue","Hue strip",g.page,geometry.hue)!=0 ||
        push_hotspot("widgets-alpha","Alpha strip",g.page,geometry.alpha)!=0 ||
        push_hotspot("widgets-eyedropper","Request host sampling",g.page,geometry.eyedropper)!=0 ||
        push_hotspot("widgets-palette","Caller palette",g.page,geometry.palette)!=0 ||
        push_hotspot("widgets-recent","Recent colours",g.page,geometry.recent)!=0) return -1;
    for (int i=0;i<8;++i) {
        static const char *const field_names[8]={"HEX","R","G","B","H","S","V","A"};
        static char labels[8][16];
        (void)snprintf(labels[i],sizeof labels[0],"Colour field %s",field_names[i]);
        if (push_hotspot("widgets-field",labels[i],g.page,widgets.colour_rects[i])!=0) return -1;
    }
    for (size_t i=0;i<widgets.toast.count && i<3;++i) {
        rmgui_rect_t rect;
        if (SHOW(rmgui_toast_rect)(&widgets.toast,i,&rect)!=0) return -1;
        if (push_hotspot("widgets-toast",widgets.notifications[i].text,g.page,rect)!=0) return -1;
        rect.x+=rect.w-rect.h; rect.w=rect.h;
        static char labels[3][24];
        (void)snprintf(labels[i],sizeof labels[0],"Dismiss toast %zu",i);
        if (push_hotspot("widgets-close",labels[i],g.page,rect)!=0) return -1;
    }
    rmgui_rect_t help=content(node_rect(widgets.nodes[HELP]));
    for (size_t i=0;i<widgets.markdown.document.span_count;++i) if (widgets.spans[i].link_id) {
        const rmgui_richtext_span_t *s=widgets.spans+i;
        for (size_t n=0;n<widgets.rich_layout.count;++n) {
            const rmgui_richtext_line_t *line=widgets.lines+n;
            if (s->start<line->start || s->start>=line->end) continue;
            int prefix=rmgui_font_measure(&g.font,widgets.plain+line->start,s->start-line->start,body_px());
            rmgui_rect_t rect={help.x+line->x+prefix,help.y+line->y-widgets.rich.state.scroll_y,
                rmgui_font_measure(&g.font,widgets.plain+s->start,s->length,body_px()),line->height};
            rmgui_richtext_hit_t hit;
            if (SHOW(rmgui_richtext_hit)(&widgets.rich_layout,rect.x-help.x+1,line->y,&hit)!=0) return -1;
            if (push_hotspot("widgets-link","Activate help link",g.page,rect)!=0) return -1;
            break;
        }
        break;
    }
    return push_hotspot("widgets-scroll","Widgets viewport",g.page,node_rect(widgets.viewport));
}
static unsigned advance(uint16_t dt)
{
    if (!widgets.toast.count) return 0;
    if (dt) {
        size_t count=widgets.toast.count;
        int stepped=SHOW(rmgui_toast_step)(&widgets.toast,dt);
        if (stepped<0) widgets.rc=-1;
        if (stepped!=0) damage_widget(widgets.nodes[COMBO]);
        if (stepped<0 || widgets.toast.count!=count)
            damage_widget(widgets.nodes[NOTICES]);
    }
    return 1;
}
static int command(int action)
{
    size_t focused; rmgui_field_t *field=NULL;
    if (rmgui_focus_node(&g.kernel,&focused)!=0) return 0;
    if (focused==widgets.nodes[COMBO] && !widgets.toast_keyboard) field=&widgets.combo.state.field;
    else if (focused==widgets.nodes[EDITOR]) field=&widgets.editor;
    else if (focused==widgets.nodes[COLOUR]) {
        for (int i=0;i<8;++i)
            if (widgets.colour_fields.field[i].states&RMGUI_STYLE_STATE_FOCUSED) field=&widgets.colour_fields.field[i];
    }
    if (field) {
        if (action==RMGUI_SHOWCASE_COMMAND_SELECT_ALL) rmgui_field_select_all(field);
        else if (action==RMGUI_SHOWCASE_COMMAND_COPY) widgets.rc=rmgui_field_command(field,RMGUI_FIELD_COMMAND_COPY);
        else return 0;
        return 1;
    }
    if (focused!=widgets.nodes[HELP]) return 0;
    if (action==RMGUI_SHOWCASE_COMMAND_SELECT_ALL)
        widgets.rc=SHOW(rmgui_richtext_select)(&widgets.rich.state,0,widgets.markdown.document.length);
    else if (action==RMGUI_SHOWCASE_COMMAND_COPY) {
        rmgui_input_t in={.kind=RMGUI_INPUT_KIND_KEY,
            .u.key={.key=RMGUI_INPUT_KEY_CHAR,.mods=RMGUI_INPUT_MOD_CTRL,.codepoint='c'}};
        rmgui_input_result_t result=SHOW(rmgui_richtext_input)(&widgets.rich.state,content(node_rect(focused)),&in);
        note_result("widgets",result);
    } else return 0;
    return 1;
}
static void leave(void)
{
    if (widgets.font_live>=1) rmgui_font_fini(&widgets.bold);
    if (widgets.font_live>=2) rmgui_font_fini(&widgets.italic);
    if (widgets.font_live>=3) rmgui_font_fini(&widgets.mono);
    rmgui_layer_free(&widgets.preview);
    memset(&widgets,0,sizeof widgets);
}
const page_hooks_t WIDGETS_PAGE={build,paint,event,hotspots,leave,advance,NULL,command};

int widgets_gallery_init(void) { return enter(); }
void widgets_gallery_leave(void) { leave(); }
void *widgets_gallery_object(unsigned kind)
{
    switch (kind) {
    case RMGUI_A11Y_ELEMENT_COMBO: return &widgets.combo.state;
    case RMGUI_A11Y_ELEMENT_DATEPICKER: return &widgets.date;
    case RMGUI_A11Y_ELEMENT_COLORPICKER: return &widgets.colour.state;
    case RMGUI_A11Y_ELEMENT_TOAST: return &widgets.toast;
    case RMGUI_A11Y_ELEMENT_RICHTEXT: return &widgets.rich.state;
    default: return NULL;
    }
}
int widgets_gallery_record(unsigned kind,const char *name,rmgui_a11y_record_t *out)
{
    switch (kind) {
    case RMGUI_A11Y_ELEMENT_COMBO:
        return SHOW(rmgui_a11y_from_combo)(&widgets.combo.state,name,0,out);
    case RMGUI_A11Y_ELEMENT_DATEPICKER:
        return SHOW(rmgui_a11y_from_datepicker)(&widgets.date,RMGUI_DATEPICKER_GRID,name,out);
    case RMGUI_A11Y_ELEMENT_COLORPICKER:
        return SHOW(rmgui_a11y_from_colorpicker)(&widgets.colour.state,RMGUI_COLORPICKER_HUE,name,out);
    case RMGUI_A11Y_ELEMENT_TOAST:
        if (!widgets.toast.count && SHOW(rmgui_toast_enqueue)(&widgets.toast,++widgets.next_toast,
            "Accessible status notification","Undo",RMGUI_TOAST_INFO,0)!=0) return -1;
        return SHOW(rmgui_a11y_from_toast)(&widgets.toast,0,out);
    case RMGUI_A11Y_ELEMENT_RICHTEXT:
        return SHOW(rmgui_a11y_from_richtext)(&widgets.rich.state,SIZE_MAX,name,out);
    default: return -1;
    }
}
