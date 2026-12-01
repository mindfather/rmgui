#include <rmgui/combo.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint32_t digest = 2166136261u;
static void hash(size_t n) { for (int i=0;i<4;++i) digest=(digest^((n>>(8*i))&255))*16777619u; }
static int custom(const char *label, const char *query, size_t n, void *user)
{ (void)query; (void)n; return strlen(label)==*(size_t *)user; }
static void popup_edges(const char *const *labels)
{
    char text[16]="", saved[16]; size_t matches[5];
    rmgui_field_t field={0}; rmgui_combo_t combo;
    rmgui_field_layout_t layout={0};
    rmgui_rect_t row={0,0,3,4}, popup={0,4,3,188}, clip={1,0,1,192};
    rmgui_fb_t fb={0};
    rmgui_style_resolved_t normal={.background={20,0,0,255}},
        active={.background={100,0,0,255}};
    assert(rmgui_fb_alloc(&fb,3,192)==0);
    rmgui_fb_clear(&fb,(rmgui_color_t){0});
    assert(rmgui_field_bind(&field,text,sizeof text-1)==0);
    assert(rmgui_combo_bind(&combo,&field,labels,5,matches,5,saved,sizeof saved,5)==0);
    assert(rmgui_combo_open(&combo,1)==0);
    rmgui_combo_paint(&fb,NULL,&normal,&normal,&active,row,popup,clip,&combo,&layout,
        RMGUI_FIELD_CARET_HIDDEN);
    size_t before=((popup.y+36)*fb.width+1)*4, edge=before+fb.width*4;
    assert(fb.pixels[before]==active.background.r && fb.pixels[edge]==normal.background.r);
    assert(fb.pixels[edge-4]==0);

    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_POINTER_MOVE,.u.pointer={.x=1,.y=popup.y+36}};
    assert(rmgui_combo_input(&combo,&layout,row,popup,&in).consumed && combo.active==0);
    ++in.u.pointer.y;
    assert(rmgui_combo_input(&combo,&layout,row,popup,&in).consumed && combo.active==1);
    in.kind=RMGUI_INPUT_KIND_POINTER_PRESS;
    rmgui_input_result_t result=rmgui_combo_input(&combo,&layout,row,popup,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_SUBMIT && result.value==1);

    assert(rmgui_combo_open(&combo,1)==0);
    rmgui_fb_clear(&fb,(rmgui_color_t){0});
    rmgui_combo_paint(&fb,NULL,&normal,&normal,&active,row,popup,clip,&combo,&layout,
        RMGUI_FIELD_CARET_HIDDEN);
    assert(fb.pixels[before]==active.background.r && fb.pixels[edge]==0);
    result=rmgui_combo_input(&combo,&layout,row,popup,&in);
    assert(result.consumed && result.kind!=RMGUI_INPUT_RESULT_SUBMIT && combo.open);
    rmgui_fb_free(&fb);
}
int main(int argc, char **argv)
{
    static const char *const labels[]={"Apple","Apricot","Banana","Blueberry","Cherry"};
    char bytes[65]="Ap", saved[65]; size_t indices[5];
    rmgui_field_t field={0}; rmgui_combo_t combo={0}, before;
    rmgui_field_layout_t layout={0};
    rmgui_rect_t row={0,0,200,30}, popup={0,30,200,90};
    assert(rmgui_field_bind(&field,bytes,64)==0);
    before=combo;
    memset(saved,42,sizeof saved);
    assert(rmgui_combo_bind(&combo,&field,labels,5,indices,4,saved,sizeof saved,3)==-1);
    assert(memcmp(&combo,&before,sizeof combo)==0 && saved[0]==42);
    char mask_bytes[64];
    uint16_t mask_offsets[65];
    field.mask = (rmgui_field_mask_t){'*', mask_bytes, sizeof mask_bytes, mask_offsets, 65};
    indices[0] = 42;
    assert(rmgui_combo_bind(&combo,&field,labels,5,indices,5,saved,sizeof saved,3)==-1);
    assert(memcmp(&combo,&before,sizeof combo)==0 && saved[0]==42 && indices[0]==42);
    field.mask.codepoint = 0;
    assert(rmgui_combo_bind(&combo,&field,labels,5,indices,5,saved,sizeof saved,3)==0);
    assert(combo.match_count==2 && indices[0]==0 && indices[1]==1);
    combo.flags=RMGUI_COMBO_AUTOCOMPLETE;
    assert(rmgui_combo_open(&combo,1)==0);
    assert(strcmp(rmgui_combo_suggestion(&combo),"ple")==0);
    combo.field.states |= RMGUI_STYLE_STATE_FOCUSED;
    rmgui_input_t in={.kind=RMGUI_INPUT_KIND_KEY,.u.key={.key=RMGUI_INPUT_KEY_DOWN}};
    rmgui_input_result_t result=rmgui_combo_input(&combo,&layout,row,popup,&in);
    assert(result.consumed && combo.active==1);
    in.u.key.key=RMGUI_INPUT_KEY_ENTER;
    result=rmgui_combo_input(&combo,&layout,row,popup,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_SUBMIT && result.value==1);
    assert(strcmp(bytes,"Apricot")==0 && !combo.open);
    assert(rmgui_field_adopt(&combo.field,"Other",5)==0);
    assert(rmgui_combo_commit(&combo,RMGUI_COMBO_NONE)==-1);
    assert(rmgui_combo_revert(&combo)==0 && strcmp(bytes,"Apricot")==0);
    combo.flags|=RMGUI_COMBO_FREE_TEXT;
    assert(rmgui_field_adopt(&combo.field,"Other",5)==0);
    assert(rmgui_combo_commit(&combo,RMGUI_COMBO_NONE)==0 && combo.selected==RMGUI_COMBO_NONE);
    assert(rmgui_field_adopt(&combo.field,"err",3)==0);
    combo.mode=RMGUI_COMBO_SUBSTRING;
    assert(rmgui_combo_filter(&combo)==0 && combo.match_count==2);
    hash(combo.match_count); hash(indices[0]); hash(indices[1]);
    size_t length=6; combo.matcher=custom; combo.matcher_user=&length;
    assert(rmgui_combo_filter(&combo)==0 && combo.match_count==2);
    hash(indices[0]); hash(indices[1]);
    combo.matcher=NULL;
    assert(rmgui_field_adopt(&combo.field,"",0)==0);
    assert(rmgui_combo_filter(&combo)==0 && combo.match_count==5);
    assert(rmgui_combo_open(&combo,1)==0);
    for (int i=0;i<10;++i) { in.u.key.key=RMGUI_INPUT_KEY_DOWN;
        result=rmgui_combo_input(&combo,&layout,row,popup,&in); hash(result.kind); }
    assert(combo.active==4 && combo.first==2);
    rmgui_a11y_record_t a11y;
    assert(rmgui_a11y_from_combo(&combo,"Fruit",77,&a11y)==0);
    assert(a11y.role==RMGUI_A11Y_ROLE_COMBOBOX && a11y.active_descendant==77);
    hash(a11y.states); hash(combo.first);
    in.u.key.key=RMGUI_INPUT_KEY_ESCAPE;
    result=rmgui_combo_input(&combo,&layout,row,popup,&in);
    assert(result.kind==RMGUI_INPUT_RESULT_CANCEL && strcmp(bytes,"Other")==0);
    assert(rmgui_field_adopt(&combo.field,"Apple",5)==0);
    assert(rmgui_combo_commit(&combo,RMGUI_COMBO_NONE)==0 && combo.selected==0);
    combo.mode=(rmgui_combo_match_t)-1;
    before=combo;
    assert(rmgui_combo_filter(&combo)==-1 && memcmp(&before,&combo,sizeof combo)==0);
    combo.mode=RMGUI_COMBO_PREFIX;
    combo.field.states |= RMGUI_STYLE_STATE_DISABLED;
    before=combo;
    assert(rmgui_combo_commit(&combo,99)==-1 && memcmp(&before,&combo,sizeof combo)==0);
    popup_edges(labels);
    if (argc>1 && strcmp(argv[1],"--digest")==0) printf("%08x\n",digest);
    else puts("combo: PASS");
    return 0;
}
