#include <rmgui/style_json.h>
#include <string.h>
int main(void)
{
    const char text[] = "{\"schema\":3,\"templates\":{\"button\":{\"padding-x\":12}}}";
    rmgui_style_snapshot_t style;
    char out[32768];
    return rmgui_style_decode_json(text, strlen(text), 0, &style, 0, 0) != 0 ||
           rmgui_style_encode_json(&style, out, sizeof out) == 0;
}
