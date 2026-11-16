#include <rmgui/style.h>
#include <rmgui/style_schema.h>
int main(void)
{
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_value_t value = {.kind = RMGUI_STYLE_VALUE_INT, .integer = 12};
    const rmgui_style_field_t *row = rmgui_style_schema_path("button.padding-x");
    return rmgui_style_value_set(&style, row, &value, 0, 0) != 0 ||
           rmgui_style_validate(&style, 0, 0) != 0;
}
