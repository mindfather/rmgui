# Geometry, input events, the CPU framebuffer, blended primitives, coverage
# masks, gradients and rounded strokes: everything that touches pixels
# without fonts, styles or layout.
RMGUI_MODULES += base
RMGUI_MOD_base_SRCS = \
    rmgui/core/version.c rmgui/core/geom.c rmgui/core/fb.c \
    rmgui/core/draw/mask.c rmgui/core/draw/gradient.c rmgui/core/draw/rounded.c \
    rmgui/core/draw/draw.c rmgui/core/draw/draw_shapes.c rmgui/core/draw/draw_ellipse.c \
    rmgui/core/draw/blur.c
RMGUI_MOD_base_HEADERS = \
    rmgui/core/geom.h rmgui/core/input.h rmgui/core/fb.h rmgui/core/draw/draw.h \
    rmgui/core/draw/mask.h rmgui/core/draw/gradient.h rmgui/core/draw/rounded.h
RMGUI_MOD_base_PRIVATE = \
    rmgui/core/fb_internal.h rmgui/core/draw/draw_math.h rmgui/core/draw/draw_internal.h \
    rmgui/core/draw/mask_sampler.h
RMGUI_MOD_base_DEPS =
