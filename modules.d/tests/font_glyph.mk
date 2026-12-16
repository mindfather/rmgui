FX_TESTS += font_glyph
FX_ARGS_font_glyph = $(RMGUI_TEST_FONT) assets/fonts/NotoSerif-Italic.ttf
$(N)/test-font_glyph $(W)/test-font_glyph.js \
$(E)/test-font_glyph.js $(S)/test-font_glyph: private FX_LDFLAGS = \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc
