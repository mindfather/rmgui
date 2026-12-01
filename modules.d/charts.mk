RMGUI_MODULES += charts
RMGUI_MOD_charts_SRCS = \
    rmgui/elements/chart/chart_series.c rmgui/elements/chart/chart_axis.c \
    rmgui/elements/chart/chart_candles.c rmgui/elements/chart/chart_plot.c \
    rmgui/elements/chart/chart_spark.c rmgui/elements/chart/chart_bars.c \
    rmgui/elements/chart/chart_flame.c rmgui/elements/chart/chart_heat.c
RMGUI_MOD_charts_HEADERS = \
    rmgui/elements/chart/chart_series.h rmgui/elements/chart/chart_axis.h \
    rmgui/elements/chart/chart_candles.h rmgui/elements/chart/chart_bars.h \
    rmgui/elements/chart/chart_flame.h rmgui/elements/chart/chart_heat.h \
    rmgui/elements/chart/chart_plot.h rmgui/elements/chart/chart_spark.h
RMGUI_MOD_charts_DEPS = $(RMGUI_ELEMENT_DEPS)
