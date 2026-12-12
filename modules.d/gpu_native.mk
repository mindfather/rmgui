RMGUI_MODULES += gpu_native
RMGUI_MOD_gpu_native_HEADERS = rmgui/gpu/native/native_gpu.h
RMGUI_MOD_gpu_native_DEPS = base motion render gpu_resources
ifeq ($(RMGUI_NATIVE_GPU),1)
RMGUI_MOD_gpu_native_SRCS = \
    rmgui/gpu/native/native_gpu.c rmgui/gpu/native/native_registry.c \
    rmgui/gpu/native/native_frame.c rmgui/gpu/native/native_batch.c \
    rmgui/gpu/native/native_backend.c rmgui/gpu/native/native_text.c \
    rmgui/gpu/native/native_gradient.c rmgui/gpu/native/native_image.c \
    rmgui/gpu/native/native_sprites.c rmgui/gpu/native/native_geometry.c \
    rmgui/gpu/native/native_effects.c rmgui/gpu/native/native_blur.c \
    rmgui/gpu/native/native_layer.c
RMGUI_MOD_gpu_native_PRIVATE = \
    rmgui/gpu/native/native_internal.h rmgui/gpu/native/native_frame.h \
    rmgui/gpu/native/native_image.h rmgui/gpu/native/native_effects.h \
    rmgui/gpu/native/native_blur.h rmgui/gpu/native/native_solid.h
else
RMGUI_MOD_gpu_native_SRCS =
RMGUI_MOD_gpu_native_PRIVATE =
endif
