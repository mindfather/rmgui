RMGUI_MODULES += gpu_sokol
RMGUI_MOD_gpu_sokol_SRCS = rmgui/gpu/sokol/gpu_sokol.c
RMGUI_MOD_gpu_sokol_HEADERS = rmgui/gpu/sokol/gpu_sokol.h
RMGUI_MOD_gpu_sokol_PRIVATE = \
    rmgui/gpu/sokol/gpu_sokol_glsl430_300es.h rmgui/gpu/sokol/gpu_sokol_glsl410_300es.h
RMGUI_MOD_gpu_sokol_DEPS = base
