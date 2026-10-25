#!/bin/sh
set -eu
# The procedural image-fit specimen below paint_pattern is not host chrome.
# The only permitted host RGB literal is the unskinned diagnostic status fill.
awk '
FNR == 1 { specimen = 0 }
/^void paint_pattern\(void\)/ { specimen = 1 }
specimen { next }
/\(rmgui_color_t\)[[:space:]]*\{[[:space:]]*[0-9]/ ||
/rmgui_color_t[[:space:]]+[^;]*=[[:space:]]*\{[[:space:]]*[0-9]/ {
    if ($0 !~ /\(rmgui_color_t\)\{150, 36, 44, 255\}/) {
        print "skin-chrome: forbidden chrome colour literal at " FILENAME ":" FNR > "/dev/stderr"
        bad = 1
    }
}
END { exit bad }
' showcase/rmgui_showcase_paint.c showcase/rmgui_showcase.c \
  showcase/rmgui_showcase_pages.c showcase/rmgui_showcase_settings.c \
  showcase/rmgui_showcase_classes.c showcase/rmgui_showcase_exhibit.c \
  showcase/rmgui_showcase_inspector.c showcase/rmgui_showcase_topics.c
