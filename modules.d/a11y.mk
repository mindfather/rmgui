RMGUI_MODULES += a11y
RMGUI_MOD_a11y_SRCS = rmgui/core/a11y/a11y.c rmgui/core/a11y/a11y_text.c \
    rmgui/core/a11y/a11y_elements.c rmgui/core/a11y/a11y_actions.c \
    rmgui/core/a11y/a11y_controls.c rmgui/core/a11y/a11y_models.c \
    rmgui/core/a11y/a11y_widgets.c
RMGUI_MOD_a11y_HEADERS = rmgui/core/a11y/a11y.h
RMGUI_MOD_a11y_PRIVATE = rmgui/core/a11y/a11y_controls_internal.h \
    rmgui/core/a11y/a11y_models_internal.h rmgui/core/a11y/a11y_widgets_internal.h
RMGUI_MOD_a11y_DEPS = base text layout ui button choice slider list_row dropdown \
    tab field progress context_menu section window_frame \
    splitter toggle spinbox toolbar menubar tooltip model tree table \
    combo datepicker colorpicker toast richtext
