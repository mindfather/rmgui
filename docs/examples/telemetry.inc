if (rmgui_chart_series_push(history, now_ms, sample) != 0)
    return -1;

const rmgui_chart_view_t view = {
    .t0 = now_ms - 6000, .t1 = now_ms, .v0 = 0, .v1 = 100,
};
rmgui_chart_plot_samples(fb, plot, clip, &view, chart_style, history, 0,
                         RMGUI_CHART_PLOT_AREA);
rmgui_chart_axis_paint(fb, plot, clip, &view, chart_style, font, 13);
rmgui_richtext_paint(fb, note, note_box, clip, NULL, NULL);
