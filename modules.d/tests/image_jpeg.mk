FX_TESTS += image_jpeg
$(N)/tests/image_jpeg.o $(W)/tests/image_jpeg.o \
$(E)/tests/image_jpeg.o $(S)/tests/image_jpeg.o: $(GEN)/image_jpeg_fixtures.h

$(GEN)/image_jpeg_fixtures.h: $(GEN)/bin2c \
        tests/fixtures/image_jpeg_baseline.jpg tests/fixtures/image_jpeg_progressive.jpg
	$(GEN)/bin2c tests/fixtures/image_jpeg_baseline.jpg \
	    tests/fixtures/image_jpeg_progressive.jpg > $@

# libjpeg-turbo is only linked into the optional native benchmark.
$(N)/tests/image_jpeg_perf.o: private RMGUI_CFLAGS += -isystem vendor/stb
$(N)/tests/image_jpeg_perf.o: $(GEN)/image_jpeg_fixtures.h vendor/stb/stb_image.h
-include $(N)/tests/image_jpeg_perf.d

$(N)/test-image_jpeg_perf: $(N)/tests/image_jpeg_perf.o $(N)/librmgui.a
	$(NATIVE_CC) -o $@ $< $(N_LINK) -ljpeg

.PHONY: bench-jpeg
bench-jpeg: $(N)/test-image_jpeg_perf
	$< $(JPEG_FILES)
