#include <sokol_gfx.h>
#include <stdio.h>
#include <string.h>
#include RMGUI_GPU_SHADER_HEADER

int main(void)
{
    const sg_backend backends[] = {
        SG_BACKEND_GLCORE, SG_BACKEND_GLES3,
        SG_BACKEND_D3D11, SG_BACKEND_METAL_MACOS
    };
    const sg_backend unsupported[] = {
        SG_BACKEND_METAL_IOS, SG_BACKEND_METAL_SIMULATOR,
        SG_BACKEND_WGPU, SG_BACKEND_VULKAN, SG_BACKEND_DUMMY
    };
    const sg_shader_desc *descs[4];
    for (size_t i = 0; i < 4; ++i) {
        descs[i] = RMGUI_GPU_SHADER_DESC(backends[i]);
        if (!descs[i] || !descs[i]->vertex_func.source ||
            !descs[i]->vertex_func.source[0] || !descs[i]->fragment_func.source ||
            !descs[i]->fragment_func.source[0] ||
            descs[i]->vertex_func.bytecode.size || descs[i]->fragment_func.bytecode.size)
            return 1;
        for (size_t j = 0; j < i; ++j) {
            if (!strcmp(descs[i]->vertex_func.source, descs[j]->vertex_func.source) ||
                !strcmp(descs[i]->fragment_func.source, descs[j]->fragment_func.source))
                return 1;
        }
    }
    for (size_t i = 0; i < sizeof unsupported / sizeof unsupported[0]; ++i)
        if (RMGUI_GPU_SHADER_DESC(unsupported[i])) return 1;
    printf("PASS %s: four distinct source descriptor pairs; unsupported backends rejected\n",
           RMGUI_GPU_SHADER_HEADER);
    return 0;
}
