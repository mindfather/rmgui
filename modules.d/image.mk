# PNG decoding and painting a decoded image the way the layout kernel placed
# its node.
RMGUI_MODULES += image
RMGUI_MOD_image_SRCS = rmgui/core/image/image.c rmgui/core/image/png.c
RMGUI_MOD_image_HEADERS = rmgui/core/image/image.h
RMGUI_MOD_image_PRIVATE =
RMGUI_MOD_image_DEPS = base render layout
