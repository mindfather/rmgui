RMGUI_MODULES += gpu_resources
RMGUI_MOD_gpu_resources_SRCS = \
    rmgui/gpu/native/native_resources.c rmgui/gpu/native/native_atlas.c
RMGUI_MOD_gpu_resources_HEADERS =
RMGUI_MOD_gpu_resources_PRIVATE = rmgui/gpu/native/native_resources.h
RMGUI_MOD_gpu_resources_DEPS = base render
