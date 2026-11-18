# Dependency-free still WebP, selected independently of other image codecs.
RMGUI_MODULES += image_webp
RMGUI_MOD_image_webp_SRCS = \
    rmgui/codecs/webp/image_webp.c rmgui/codecs/webp/image_webp_lossless.c \
    rmgui/codecs/webp/image_webp_vp8.c
RMGUI_MOD_image_webp_HEADERS = rmgui/codecs/webp/image_webp.h
RMGUI_MOD_image_webp_PRIVATE = \
    rmgui/codecs/webp/image_webp_lossless.h rmgui/codecs/webp/image_webp_vp8.h
RMGUI_MOD_image_webp_DEPS = image base
