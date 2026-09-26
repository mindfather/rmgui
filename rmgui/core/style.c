/* The schema is the range authority for caller-owned style declarations. */
#include "style.h"
#include "style_internal.h"
#include <stdio.h>
#include <string.h>

void rmgui__style_copy_error(char *error, size_t cap, const char *message)
{
    if (error && cap) (void)snprintf(error, cap, "%s", message);
}
static int bad_row(const rmgui_style_field_t *row, int value,
                   char *error, size_t cap)
{
    if (error && cap)
        (void)snprintf(error,cap,"%s.%s %d is outside %d..%d",
                       rmgui_style_schema_section_name((rmgui_style_section_t)row->section),
                       rmgui_style_field_name(row),value,row->min,row->max);
    return -1;
}
int rmgui_style_validate(const rmgui_style_snapshot_t *style,
                         char *error, size_t error_cap)
{
    size_t i;
    if (!style) {
        rmgui__style_copy_error(error,error_cap,"style snapshot is null");
        return -1;
    }
    if (style->scheme >= RMGUI_STYLE_SCHEME_COUNT) {
        rmgui__style_copy_error(error,error_cap,"scheme is invalid");
        return -1;
    }
    for (i=0;i<STYLE_ROW_COUNT;++i) {
        const rmgui_style_field_t *row=rmgui_style_schema_field(i);
        const rmgui_style_field_t *token=NULL;
        unsigned ref=style->token_ref[i];
        int value;
        if (ref) {
            if (ref > STYLE_ROW_COUNT) {
                rmgui__style_copy_error(error,error_cap,"token reference is out of range");
                return -1;
            }
            token=rmgui_style_schema_field(ref-1u);
            if (row->section < RMGUI_STYLE_SECTION_BUTTON ||
                (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR
                 ? token->section != RMGUI_STYLE_SECTION_COLORS ||
                   token->kind != RMGUI_STYLE_FIELD_KIND_COLOR
                 : row->kind != RMGUI_STYLE_FIELD_KIND_INT ||
                   token->section != RMGUI_STYLE_SECTION_SPACING ||
                   token->kind != RMGUI_STYLE_FIELD_KIND_INT ||
                   (row->flags & RMGUI_STYLE_FIELD_LITERAL))) {
                if (error && error_cap)
                    (void)snprintf(error,error_cap,"%s.%s has incompatible token reference",
                                   rmgui_style_schema_section_name((rmgui_style_section_t)row->section),
                                   rmgui_style_field_name(row));
                return -1;
            }
        }
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR) continue;
        value=rmgui_style_field_int(style,row);
        if (value < row->min || value > row->max)
            return bad_row(row,value,error,error_cap);
    }
    for (;i<sizeof style->token_ref;++i) {
        if (style->token_ref[i]) {
            rmgui__style_copy_error(error,error_cap,"unused token reference is nonzero");
            return -1;
        }
    }
    if (style->spacing.xs > style->spacing.sm ||
        style->spacing.sm > style->spacing.md ||
        style->spacing.md > style->spacing.lg ||
        style->spacing.lg > style->spacing.xl) {
        rmgui__style_copy_error(error,error_cap,
            "spacing tokens must be ordered xs <= sm <= md <= lg <= xl");
        return -1;
    }
    for (i=RMGUI_STYLE_CLASS_BUTTON;i<RMGUI_STYLE_CLASS_COUNT;++i) {
        rmgui_style_section_t section=rmgui_style_schema_class_section((rmgui_style_class_t)i);
        const rmgui_style_field_t *fields;
        size_t count,j;
        int press_amp=-1,press_ms=-1,refusal_amp=-1,refusal_ms=-1;
        fields=rmgui_style_schema_section_fields(section,&count);
        for (j=0;j<count;++j) {
            const char *name=rmgui_style_field_name(&fields[j]);
            if (strcmp(name,"press-shake-amplitude")==0)
                press_amp=rmgui_style_field_int(style,&fields[j]);
            else if (strcmp(name,"press-shake-duration-ms")==0)
                press_ms=rmgui_style_field_int(style,&fields[j]);
            else if (strcmp(name,"refusal-shake-amplitude")==0)
                refusal_amp=rmgui_style_field_int(style,&fields[j]);
            else if (strcmp(name,"refusal-shake-duration-ms")==0)
                refusal_ms=rmgui_style_field_int(style,&fields[j]);
        }
        if ((press_amp==0)!=(press_ms==0) ||
            (refusal_amp==0)!=(refusal_ms==0)) {
            if (error && error_cap)
                (void)snprintf(error,error_cap,"%s shake amplitude and duration must both be zero or nonzero",
                               rmgui_style_schema_section_name(section));
            return -1;
        }
    }
    rmgui__style_copy_error(error,error_cap,"");
    return 0;
}
