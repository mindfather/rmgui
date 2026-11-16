FX_TESTS += image_jpeg
$(N)/tests/image_jpeg.o $(W)/tests/image_jpeg.o \
$(E)/tests/image_jpeg.o $(S)/tests/image_jpeg.o: $(GEN)/image_jpeg_fixtures.h

$(GEN)/image_jpeg_fixtures.h: $(GEN)/bin2c \
        tests/fixtures/image_jpeg_baseline.jpg tests/fixtures/image_jpeg_progressive.jpg
	$(GEN)/bin2c tests/fixtures/image_jpeg_baseline.jpg \
	    tests/fixtures/image_jpeg_progressive.jpg > $@
