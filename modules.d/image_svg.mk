RMGUI_MODULES += image_svg
RMGUI_MOD_image_svg_SRCS = rmgui/codecs/image_svg.c \
    rmgui/codecs/image_svg_parse.c rmgui/codecs/image_svg_geometry.c
RMGUI_MOD_image_svg_HEADERS = rmgui/codecs/image_svg.h
RMGUI_MOD_image_svg_PRIVATE = rmgui/codecs/image_svg_internal.h
RMGUI_MOD_image_svg_DEPS = image path base render
