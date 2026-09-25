/*
 * Validation: the schema rows are the only range authority.
 */
#include "style.h"

#include "style_internal.h"

#include <stdio.h>

void rmgui__style_copy_error(char *error, size_t cap, const char *message)
{
    if (error != NULL && cap != 0)
        (void)snprintf(error, cap, "%s", message);
}

int rmgui_style_validate(const rmgui_style_snapshot_t *style,
                         char *error, size_t error_cap)
{
    const rmgui_style_spacing_t *spacing;
    size_t i;
    if (style == NULL) {
        rmgui__style_copy_error(error, error_cap, "style snapshot is null");
        return -1;
    }
    for (i = 0; i < (size_t)STYLE_ROW_COUNT; ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        int value;
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
            continue;
        value = rmgui_style_field_int(style, row);
        if (value >= row->min && value <= row->max)
            continue;
        if (error != NULL && error_cap != 0)
            (void)snprintf(error, error_cap, "%s.%s %d is outside %d..%d",
                           rmgui_style_schema_section_name(
                               (rmgui_style_section_t)row->section),
                           rmgui_style_field_name(row), value, row->min,
                           row->max);
        return -1;
    }
    spacing = &style->spacing;
    if (spacing->xs > spacing->sm || spacing->sm > spacing->md ||
        spacing->md > spacing->lg || spacing->lg > spacing->xl) {
        rmgui__style_copy_error(error, error_cap,
                                "spacing tokens must be ordered "
                                "xs <= sm <= md <= lg <= xl");
        return -1;
    }
    rmgui__style_copy_error(error, error_cap, "");
    return 0;
}
