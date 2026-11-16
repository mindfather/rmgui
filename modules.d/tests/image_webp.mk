FX_TESTS += image_webp
$(N)/tests/image_webp.o $(W)/tests/image_webp.o \
$(E)/tests/image_webp.o $(S)/tests/image_webp.o: \
    tests/fixtures/image_webp_data.h $(GEN)/image_webp_color.h

$(GEN)/image_webp_color.h: $(GEN)/bin2c \
        tests/fixtures/image_webp_color.webp tests/fixtures/image_webp_color.rgba
	$(GEN)/bin2c tests/fixtures/image_webp_color.webp \
	    tests/fixtures/image_webp_color.rgba > $@
