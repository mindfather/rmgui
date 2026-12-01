RMGUI_MODULES += gpu_mesh
RMGUI_MOD_gpu_mesh_SRCS = rmgui/gpu/sokol/gpu_mesh.c
RMGUI_MOD_gpu_mesh_HEADERS = rmgui/gpu/sokol/gpu_mesh.h
RMGUI_MOD_gpu_mesh_PRIVATE = \
    rmgui/gpu/sokol/gpu_mesh_glsl430_300es.h rmgui/gpu/sokol/gpu_mesh_glsl410_300es.h
RMGUI_MOD_gpu_mesh_DEPS = base
