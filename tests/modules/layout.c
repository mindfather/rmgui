/* A program that uses style, layout and the button element: resolve the
 * button class, measure a label and arrange one node. */
#include <rmgui/button.h>
#include <rmgui/layout.h>
#include <rmgui/style.h>
#include <stdio.h>
#include <stdlib.h>

static rmgui_layout_t kernel;
static RMGUI_LAYOUT_STORAGE(storage, 1, 0, 0, 0, 64, 0, 4);

int main(int argc, char **argv)
{
    static rmgui_font_t font;
    rmgui_style_resolved_t rs;
    rmgui_layout_node_t node = {0};
    unsigned char *bytes;
    size_t length, index;
    FILE *f;
    rmgui_size_t size;

    if (argc != 2 || (f = fopen(argv[1], "rb")) == NULL)
        return 2;
    fseek(f, 0, SEEK_END);
    length = (size_t)ftell(f);
    fseek(f, 0, SEEK_SET);
    bytes = malloc(length);
    if (bytes == NULL || fread(bytes, 1, length, f) != length)
        return 2;
    fclose(f);
    if (rmgui_font_init(&font, bytes, length) != 0 ||
        rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_BUTTON, 0, 16, 100, &rs) != 0)
        return 1;
    size = rmgui_button_measure(&font, &rs, "OK", 0);
    if (rmgui_layout_init(&kernel, &storage.storage) != 0)
        return 1;
    node.id = 1;
    node.kind = RMGUI_LAYOUT_NODE_KIND_FIXED;
    node.preferred_w = size.w;
    node.preferred_h = size.h;
    if (rmgui_layout_add_root(&kernel, &node, &index) != 0 ||
        rmgui_layout_arrange(&kernel, index, (rmgui_rect_t){0, 0, 200, 100}) != 0)
        return 1;
    rmgui_font_fini(&font);
    free(bytes);
    return size.w > 0 ? 0 : 1;
}
