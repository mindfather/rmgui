RMGUI_MODULES += shaping
RMGUI_MOD_shaping_SRCS = rmgui/core/text/shaper.c rmgui/core/text/text_shape.c rmgui/core/text/text_caret.c rmgui/core/text/text_shape_draw.c
RMGUI_MOD_shaping_HEADERS = rmgui/core/text/shaper.h rmgui/core/text/text_shape.h
RMGUI_MOD_shaping_PRIVATE = rmgui/core/text/text_shape_internal.h
RMGUI_MOD_shaping_DEPS = base text bidi fallback render
