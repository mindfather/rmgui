RMGUI_MODULES += a11y
RMGUI_MOD_a11y_SRCS = rmgui/core/a11y/a11y.c rmgui/core/a11y/a11y_text.c \
    rmgui/core/a11y/a11y_elements.c rmgui/core/a11y/a11y_actions.c
RMGUI_MOD_a11y_HEADERS = rmgui/core/a11y/a11y.h
RMGUI_MOD_a11y_PRIVATE =
RMGUI_MOD_a11y_DEPS = base text layout ui button choice slider list_row dropdown \
    tab field progress context_menu section window_frame
