# Optional logical UTF-8 selection and hit mapping for shaped text.
RMGUI_MODULES += a11y_text
RMGUI_MOD_a11y_text_SRCS = rmgui/core/a11y/a11y_shaped_text.c
RMGUI_MOD_a11y_text_HEADERS = rmgui/core/a11y/a11y_shaped_text.h
RMGUI_MOD_a11y_text_PRIVATE =
RMGUI_MOD_a11y_text_DEPS = a11y shaping
