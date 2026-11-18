RMGUI_MODULES += style_kdl
RMGUI_MOD_style_kdl_SRCS = rmgui/core/style/style_decode.c rmgui/core/style/style_kdl.c \
    rmgui/core/style/style_encode.c rmgui/core/style/style_palette_kdl.c
RMGUI_MOD_style_kdl_HEADERS = rmgui/core/style/style_kdl.h
RMGUI_MOD_style_kdl_PRIVATE =
RMGUI_MOD_style_kdl_DEPS = style
RMGUI_MOD_style_kdl_EXTERNAL = ckdl
