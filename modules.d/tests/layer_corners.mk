FX_TESTS += layer_corners
ifeq ($(RMGUI_NATIVE_GPU),1)
FX_TESTS += native_layer_corners
$(N)/tests/native_layer_corners.o $(W)/tests/native_layer_corners.o \
$(E)/tests/native_layer_corners.o $(S)/tests/native_layer_corners.o: \
    private RMGUI_CFLAGS += $(RMGUI_CPPFLAGS) -isystem vendor/sokol
$(N)/test-native_layer_corners $(W)/test-native_layer_corners.js \
$(E)/test-native_layer_corners.js $(S)/test-native_layer_corners: \
    private FX_LDFLAGS = -Wl,--gc-sections \
    -Wl,--wrap=rmgui__native_blur_layer_shadow,--wrap=rmgui__native_surface_shadow,--wrap=rmgui__native_surface_affine,--wrap=sg_query_features
endif
