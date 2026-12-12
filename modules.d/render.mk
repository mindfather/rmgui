# The paint-target IR and everything it replays: record and CPU targets,
# glyph drawing, image fills, layers, particles, backdrops, emboss. These
# are one module because replay calls each painter and the painters draw
# through targets.
RMGUI_MODULES += render
RMGUI_MOD_render_SRCS = \
    rmgui/gpu/target/draw_target.c rmgui/gpu/target/draw_target_primitives.c \
    rmgui/gpu/target/draw_target_replay.c rmgui/gpu/target/target_composite.c \
    rmgui/gpu/target/target_layer.c rmgui/gpu/target/target_effects.c \
    rmgui/gpu/target/target_clip.c rmgui/gpu/target/target_shade.c \
    rmgui/gpu/target/target_native_geometry.c rmgui/gpu/target/target_native_effects.c \
    rmgui/gpu/target/target_contours.c \
    rmgui/core/image/image_fill.c rmgui/core/text/font_draw.c \
    rmgui/effects/layer.c rmgui/effects/particle.c rmgui/effects/backdrop.c \
    rmgui/effects/emboss.c
RMGUI_MOD_render_HEADERS = \
    rmgui/gpu/target/draw_target.h rmgui/gpu/target/target_font.h \
    rmgui/gpu/target/target_composite.h rmgui/gpu/target/target_layer.h \
    rmgui/gpu/target/target_scroll.h rmgui/gpu/target/target_effects.h \
    rmgui/gpu/target/target_native_geometry.h rmgui/gpu/target/target_native_effects.h \
    rmgui/core/image/image_fill.h rmgui/effects/layer.h rmgui/effects/particle.h \
    rmgui/effects/backdrop.h rmgui/effects/emboss.h
RMGUI_MOD_render_PRIVATE = \
    rmgui/core/image/image_fill_internal.h rmgui/effects/backdrop_internal.h \
    rmgui/gpu/target/target_clip.h rmgui/gpu/target/target_shade.h \
    rmgui/gpu/target/target_hsv.h \
    rmgui/gpu/target/target_glyph_internal.h \
    rmgui/gpu/target/target_source_internal.h \
    rmgui/gpu/target/target_substream_internal.h \
    rmgui/gpu/target/target_contours.h \
    rmgui/gpu/target/target_native_effects_internal.h
RMGUI_MOD_render_DEPS = base motion text
