RMGUI_MODULES += shaping
RMGUI_MOD_shaping_SRCS = rmgui/core/shaper.c rmgui/core/text_shape.c rmgui/core/text_caret.c rmgui/core/text_shape_draw.c
RMGUI_MOD_shaping_HEADERS = rmgui/core/shaper.h rmgui/core/text_shape.h
RMGUI_MOD_shaping_PRIVATE =
RMGUI_MOD_shaping_DEPS = base text bidi fallback render
RMGUI_MOD_field_DEPS += shaping
$(N)/obj/rmgui/core/shaper.o $(W)/obj/rmgui/core/shaper.o $(E)/obj/rmgui/core/shaper.o $(S)/obj/rmgui/core/shaper.o \
$(N)/obj/rmgui/core/text_shape.o $(W)/obj/rmgui/core/text_shape.o $(E)/obj/rmgui/core/text_shape.o $(S)/obj/rmgui/core/text_shape.o: private RMGUI_CFLAGS += -isystem vendor/stb
