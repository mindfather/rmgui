# Front-end-neutral style snapshots, schema, resolution, schemes and palettes.
RMGUI_MODULES += style
RMGUI_MOD_style_SRCS = \
    rmgui/core/style/style.c rmgui/core/style/style_builtin.c rmgui/core/style/style_resolve.c \
    rmgui/core/style/style_schema.c rmgui/core/style/style_scheme.c \
    rmgui/core/style/style_palette.c rmgui/core/style/style_ext.c rmgui/core/style/style_skin_data.c
RMGUI_MOD_style_HEADERS = \
    rmgui/core/style/style.h rmgui/core/style/style_schema.h rmgui/core/style/style_palette.h \
    rmgui/core/style/style_ext.h
RMGUI_MOD_style_PRIVATE = rmgui/core/style/style_internal.h
RMGUI_MOD_style_DEPS = base text
