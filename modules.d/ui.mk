# The element-agnostic painters (face box model, clipped text, paragraphs)
# and scroll state with its scrollbar.
RMGUI_MODULES += ui
RMGUI_MOD_ui_SRCS = rmgui/core/draw/paint.c rmgui/core/scroll.c
RMGUI_MOD_ui_HEADERS = rmgui/core/draw/paint.h rmgui/core/scroll.h rmgui/core/ui_context.h
RMGUI_MOD_ui_PRIVATE = rmgui/core/draw/paint_internal.h rmgui/core/ui_internal.h
RMGUI_MOD_ui_DEPS = base text render style skin
