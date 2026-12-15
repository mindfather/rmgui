# The bytes-in font, measuring and the bounded paragraph line breaker.
RMGUI_MODULES += text
RMGUI_MOD_text_SRCS = \
    rmgui/core/text/font.c rmgui/core/text/font_text.c rmgui/core/text/font_measure.c \
    rmgui/core/text/text.c rmgui/core/text/ttf.c
RMGUI_MOD_text_HEADERS = rmgui/core/text/font.h rmgui/core/text/text.h
RMGUI_MOD_text_PRIVATE = rmgui/core/text/font_internal.h rmgui/core/text/font_cache_internal.h \
    rmgui/core/text/ttf_internal.h
RMGUI_MOD_text_DEPS = base
