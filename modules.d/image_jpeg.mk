# Optional baseline/progressive JPEG decoder, with private vendor symbols.
RMGUI_MODULES += image_jpeg
RMGUI_MOD_image_jpeg_SRCS = rmgui/codecs/image_jpeg.c
RMGUI_MOD_image_jpeg_HEADERS = rmgui/codecs/image_jpeg.h
RMGUI_MOD_image_jpeg_PRIVATE =
RMGUI_MOD_image_jpeg_DEPS = image
