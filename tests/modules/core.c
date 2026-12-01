/* An application-defined tile, painted into a layout node without a widget. */
#include <rmgui/rmgui.h>
#include <string.h>

static rmgui_layout_t layout;
static RMGUI_LAYOUT_STORAGE(storage, 1, 0, 0, 0, 3, 0, 1);

int main(void)
{
    uint8_t pixels[] = {255, 0, 0, 255, 0, 0, 255, 255};
    const rmgui_fb_t tile = {2, 1, pixels};
    rmgui_layout_node_t node = {.id = 1, .kind = RMGUI_LAYOUT_NODE_KIND_FIXED};
    const rmgui_layout_snapshot_node_t *placed;
    rmgui_fb_t fb = {0};
    size_t root;
    int ok;

    if (rmgui_layout_init(&layout, &storage.storage) != 0 ||
        rmgui_layout_add_root(&layout, &node, &root) != 0 ||
        rmgui_layout_arrange(&layout, root, (rmgui_rect_t){1, 0, 4, 1}) != 0)
        return 1;
    placed = rmgui_layout_snapshot_node(&layout, root);
    if (!placed || rmgui_fb_alloc(&fb, 5, 1) != 0)
        return 1;
    rmgui_fb_clear(&fb, (rmgui_color_t){0});
    rmgui_backdrop_tile(&fb, placed->rect, &tile, 0, 0, RMGUI_DRAW_MODE_OVER);
    ok = fb.pixels[3] == 0 && memcmp(fb.pixels + 4, pixels, sizeof pixels) == 0 &&
         memcmp(fb.pixels + 12, pixels, sizeof pixels) == 0;
    rmgui_fb_free(&fb);
    return ok ? 0 : 1;
}
