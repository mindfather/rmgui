# Bounded GLB scenes and the CPU cel rasterizer.
RMGUI_MODULES += mesh
RMGUI_MOD_mesh_SRCS = \
    rmgui/mesh/mesh_load.c rmgui/mesh/mesh_scene.c rmgui/mesh/mesh_paint.c
RMGUI_MOD_mesh_HEADERS = \
    rmgui/mesh/mesh.h rmgui/mesh/mesh_paint.h \
    rmgui/mesh/mesh_large.h rmgui/mesh/mesh_large_paint.h
RMGUI_MOD_mesh_PRIVATE = rmgui/mesh/mesh_render.h
RMGUI_MOD_mesh_DEPS = base image
