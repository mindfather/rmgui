# The retained layout kernel and keyboard focus over its published tree.
RMGUI_MODULES += layout
RMGUI_MOD_layout_SRCS = \
    rmgui/core/layout/layout.c rmgui/core/layout/layout_node.c rmgui/core/layout/layout_text.c \
    rmgui/core/layout/layout_measure.c rmgui/core/layout/layout_arrange.c \
    rmgui/core/layout/layout_snapshot.c rmgui/core/layout/layout_query.c rmgui/core/layout/focus.c
RMGUI_MOD_layout_HEADERS = rmgui/core/layout/layout.h rmgui/core/layout/focus.h rmgui/core/layout/a11y_types.h
RMGUI_MOD_layout_PRIVATE = rmgui/core/layout/layout_internal.h
RMGUI_MOD_layout_DEPS = base motion text render style skin ui
