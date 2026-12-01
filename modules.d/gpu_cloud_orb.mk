RMGUI_MODULES += gpu_cloud_orb
RMGUI_MOD_gpu_cloud_orb_SRCS = rmgui/gpu/sokol/gpu_cloud_orb.c
RMGUI_MOD_gpu_cloud_orb_HEADERS = rmgui/gpu/sokol/gpu_cloud_orb.h
RMGUI_MOD_gpu_cloud_orb_PRIVATE = \
    rmgui/gpu/sokol/gpu_cloud_orb_glsl430_300es.h rmgui/gpu/sokol/gpu_cloud_orb_glsl410_300es.h
RMGUI_MOD_gpu_cloud_orb_DEPS = base
