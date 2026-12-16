FX_TESTS += window_opening
$(N)/test-window_opening $(W)/test-window_opening.js \
$(E)/test-window_opening.js $(S)/test-window_opening: private FX_LDFLAGS = \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc
