FX_TESTS += datepicker
FX_ARGS_datepicker = $(RMGUI_TEST_FONT)
$(N)/test-datepicker $(W)/test-datepicker.js $(S)/test-datepicker: private FX_LDFLAGS = \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free
