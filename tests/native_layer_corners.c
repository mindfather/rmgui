#include "native_blur.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)

/* Observe scheduling at the layer family's boundary, without a GPU context. */
static unsigned masks, shadows, faces;

sg_features __wrap_sg_query_features(void)
{
    CHECK(0); /* Layer capability checks must not query a graphics context. */
    return (sg_features){0};
}

rmgui_native_result_t __wrap_rmgui__native_blur_layer_shadow(rmgui__native_context_t *c,
    rmgui_rect_t rect, int radius, int blur, int hollow,
    rmgui__gpu_slot_id *slot, rmgui_rect_t *bounds)
{
    (void)c;
    CHECK(radius == 7 && blur == 3 && hollow == 0);
    ++masks;
    *slot = 31;
    *bounds = rect;
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t __wrap_rmgui__native_surface_shadow(rmgui__native_context_t *c,
    rmgui__gpu_slot_id slot, rmgui_rect_t local, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_layer_transform_t *t,
    const rmgui_layer_shadow_t *shadow)
{
    (void)c; (void)local; (void)rect; (void)clip; (void)t;
    CHECK(slot == 31 && shadow->radii.top_left == 7);
    ++shadows;
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t __wrap_rmgui__native_surface_affine(rmgui__native_context_t *c,
    rmgui__gpu_slot_id slot, int width, int height, rmgui_rect_t rect,
    rmgui_rect_t clip, const rmgui_layer_transform_t *t)
{
    (void)c; (void)slot; (void)width; (void)height; (void)rect; (void)clip; (void)t;
    ++faces;
    return RMGUI_NATIVE_OK;
}

int main(int argc, char **argv)
{
    rmgui_target_layer_shadow_args_t args = {
        .transform = RMGUI_LAYER_IDENTITY,
        .shadow = {0, 0, {7, 7, 7, 7}, 3, {0, 0, 0, 255}, RMGUI_DRAW_MODE_OVER}
    };
    rmgui_draw_command_t command = {.op = RMGUI_CMD_LAYER_SHADOW,
        .rect = {10, 10, 40, 30}, .clip = {0, 0, 80, 60}};
    rmgui_target_array_args_t array = {0};
    memcpy(command.data, &array, sizeof array);
    rmgui_draw_stream_t stream = {.payload = (unsigned char *)&args,
        .payload_bytes = sizeof args};
    rmgui__native_writer_t writer = {.counting = 1};
    rmgui__native_context_t context = {.writer = &writer, .stream = &stream,
        .command = &command};
    CHECK(rmgui__native_layer_preflight(&context) == RMGUI_NATIVE_OK);
    CHECK(masks == 1 && shadows == 1 && faces == 1);
    CHECK(rmgui__native_layer_encode(&context) == RMGUI_NATIVE_OK);
    CHECK(masks == 2 && shadows == 2 && faces == 2);
    for (unsigned corner = 0; corner < 4; ++corner) {
        args.shadow.radii = (rmgui_corner_radii_t){7, 7, 7, 7};
        if (corner == 0) args.shadow.radii.top_left = 1;
        if (corner == 1) args.shadow.radii.top_right = 1;
        if (corner == 2) args.shadow.radii.bottom_right = 1;
        if (corner == 3) args.shadow.radii.bottom_left = 1;
        rmgui__native_writer_t before = writer;
        rmgui_target_layer_shadow_args_t saved = args;
        CHECK(rmgui__native_layer_preflight(&context) == RMGUI_NATIVE_REFUSED);
        CHECK(rmgui__native_layer_encode(&context) == RMGUI_NATIVE_REFUSED);
        CHECK(memcmp(&before, &writer, sizeof before) == 0);
        CHECK(memcmp(&saved, &args, sizeof saved) == 0);
        CHECK(masks == 2 && shadows == 2 && faces == 2);
    }
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        puts("digest=uniform-2-asymmetric-0");
    else
        puts("native_layer_corners: uniform scheduling and atomic asymmetric refusal PASS (no GPU context)");
    return 0;
}
