# The built-in skins.
RMGUI_MODULES += skin_builtin
RMGUI_MOD_skin_builtin_SRCS = \
    rmgui/core/skin/skin_builtin.c rmgui/core/skin/skin_builtin_experience.c \
    rmgui/core/skin/skin_builtin_lion.c rmgui/core/skin/skin_builtin_flat_hairline.c \
    rmgui/core/skin/skin_builtin_remix.c
RMGUI_MOD_skin_builtin_HEADERS = rmgui/core/skin/skin_builtin.h
RMGUI_MOD_skin_builtin_PRIVATE = \
    rmgui/core/skin/skin_builtin_internal.h rmgui/core/skin/skin_art_internal.h
RMGUI_MOD_skin_builtin_DEPS = base skin style
