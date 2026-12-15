FX_TESTS += skin_pack
$(N)/test-skin_pack $(W)/test-skin_pack.js \
$(E)/test-skin_pack.js $(S)/test-skin_pack: private FX_LDFLAGS = \
    -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=free
