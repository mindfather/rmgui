RMGUI_MODULES += field
RMGUI_MOD_field_SRCS = rmgui/elements/field.c rmgui/elements/glyph_motion.c \
    rmgui/elements/label_glyphs.c
RMGUI_MOD_field_HEADERS = rmgui/elements/field.h
RMGUI_MOD_field_DEPS = $(RMGUI_ELEMENT_DEPS) host shaping
