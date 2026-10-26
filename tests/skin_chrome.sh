#!/bin/sh
set -eu
# Material generators own palette composition; ordinary painters request roles.
guard()
{
    awk '
    FNR == 1 { specimen = 0; statement = "" }
    FILENAME ~ /\/rmgui_showcase_(skin_(bevel_classic|flat_hairline|pixel_retro|lion|experience|remix)|desktop_art)\.c$/ { next }
    FILENAME ~ /\/rmgui_showcase_paint\.c$/ && /^void paint_pattern\(void\)/ { specimen = 1 }
    specimen { if (/^}/) specimen = 0; next }
    {
        statement = statement " " $0
        literal = ($0 ~ /\(rmgui_color_t\)[[:space:]]*\{[[:space:]]*[0-9]/ ||
                   $0 ~ /rmgui_color_t[[:space:]]+[^;]*=[[:space:]]*\{[[:space:]]*[0-9]/)
        diagnostic = (FILENAME ~ /\/rmgui_showcase_paint\.c$/ &&
                      $0 ~ /\(rmgui_color_t\)\{150, 36, 44, 255\}/)
        identity = (statement ~ /showcase_rmgui_fb_(blit|composite)/ &&
                    $0 ~ /\(rmgui_color_t\)\{255,[[:space:]]*255,[[:space:]]*255,[[:space:]]*255\}/)
        if (literal && !diagnostic && !identity) {
            print "skin-chrome: forbidden content/chrome colour literal at " FILENAME ":" FNR > "/dev/stderr"
            bad = 1
        }
        if ($0 ~ /;/) statement = ""
    }
    END { exit bad }
    ' "$@"
}
if [ "$#" -gt 0 ]; then
    guard "$@"
    exit
fi
guard showcase/rmgui_showcase_paint.c showcase/rmgui_showcase.c \
  showcase/rmgui_showcase_pages.c showcase/rmgui_showcase_settings.c \
  showcase/rmgui_showcase_classes.c showcase/rmgui_showcase_exhibit.c \
  showcase/rmgui_showcase_inspector.c showcase/rmgui_showcase_topics.c \
  showcase/rmgui_showcase_desktop.c showcase/rmgui_showcase_desktop_tiger.c \
  showcase/rmgui_showcase_desktop_vista.c
if printf '%s\n' 'void content(void) {' \
    'rmgui_draw_fill_rect(fb, client, (rmgui_color_t){12, 34, 56, 255});' \
    '}' | guard; then
    echo 'skin-chrome: negative content-literal fixture was accepted' >&2
    exit 1
fi
echo 'NEGATIVE signature=ordinary-content-colour-literal verdict=FAIL'
