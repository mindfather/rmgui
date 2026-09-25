/*
 * rmgui_showcase_settings.c — the floating Settings window that hosts the
 * style inspector. Part of the showcase host; see rmgui_showcase_internal.h.
 *
 * Skeleton: the window never opens, so it declares no node, takes no pointer
 * event and publishes no hotspot; the top-bar button reaches settings_toggle,
 * which leaves it closed.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>

int settings_build(int root_layer)
{
    (void)root_layer;
    return 0;
}

int settings_pointer(const rmgui_input_t *in)
{
    (void)in;
    return 0;
}

void settings_paint(size_t index, const rmgui_layout_snapshot_node_t *node)
{
    (void)index;
    (void)node;
}

void settings_toggle(void)
{
}

void settings_clamp(int surface_w, int surface_h)
{
    (void)surface_w;
    (void)surface_h;
}

int settings_is_open(void)
{
    return 0;
}

int settings_is_shown(void)
{
    return 0;
}

int settings_hotspots(void)
{
    return 0;
}

const char *settings_line(void)
{
    (void)snprintf(g.line, sizeof g.line,
                   "open=0 minimized=0 frame=0,0,0,0 min=0,0 surface=%dx%d "
                   "layer=- part=- rows=0 focus=0",
                   g.fb.width, g.fb.height);
    return g.line;
}
