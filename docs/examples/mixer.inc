rmgui_input_result_t input =
    rmgui_slider_input(gain, slider_style, slider_box, event);
if (!input.consumed &&
    rmgui_button_input(reset, reset_box, event).kind ==
        RMGUI_INPUT_RESULT_ACTIVATE)
    gain->value = 25;

if (rmgui_progress_set_value(meter, (uint32_t)gain->value) != 0)
    return -1;
rmgui_slider_paint(fb, slider_style, slider_box, clip, gain, NULL, 0);
rmgui_progress_paint(fb, font, meter_style, meter_box, clip, meter, NULL);

rmgui_style_resolved_t face;
if (rmgui_style_resolve(theme, RMGUI_STYLE_CLASS_BUTTON, reset->states,
                        16, 100, &face) != 0)
    return -1;
rmgui_button_paint(fb, font, &face, reset_box, clip, "Reset");
