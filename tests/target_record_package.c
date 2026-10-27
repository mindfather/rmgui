#include <rmgui/rmgui.h>

#include <stddef.h>
#include <stdio.h>
#include <string.h>

struct framebuffer_abi6 {
    int width, height;
    unsigned char *pixels;
};

_Static_assert(RMGUI_ABI_VERSION == 6, "framebuffer ABI generation");
_Static_assert(sizeof(rmgui_draw_command_t) == 64, "bounded command size");
_Static_assert(sizeof(rmgui_fb_t) == sizeof(struct framebuffer_abi6), "framebuffer ABI size");
_Static_assert(offsetof(rmgui_fb_t, width) == offsetof(struct framebuffer_abi6, width), "width ABI offset");
_Static_assert(offsetof(rmgui_fb_t, height) == offsetof(struct framebuffer_abi6, height), "height ABI offset");
_Static_assert(offsetof(rmgui_fb_t, pixels) == offsetof(struct framebuffer_abi6, pixels), "pixels ABI offset");

static void paint(rmgui_target_t *target, const rmgui_fb_t *source)
{
    rmgui_fb_clear_to(target, (rmgui_color_t){13, 27, 91, 43});
    rmgui_draw_fill_rect_to(target, (rmgui_rect_t){-1, 1, 3, 2},
        (rmgui_color_t){201, 57, 9, 117});
    rmgui_fb_blit_to(target, source, 2, 0);
    rmgui_draw_pixel_to(target, 3, 2, (rmgui_color_t){31, 43, 59, 255});
}

int main(int argc, char **argv)
{
    rmgui_fb_t direct = {0}, cpu = {0}, replay = {0};
    unsigned char source_bytes[] = {1, 2, 3, 4, 211, 197, 181, 163};
    const rmgui_fb_t source = {2, 1, source_bytes};
    rmgui_draw_command_t commands[4];
    rmgui_draw_resource_t resources[1];
    rmgui_draw_stream_t stream = {
        .commands = commands, .command_capacity = 4,
        .resources = resources, .resource_capacity = 1
    };
    const unsigned char background[] = {13, 27, 91, 43};
    const unsigned char corner[] = {31, 43, 59, 255};
    unsigned char before[4 * 3 * RMGUI_FB_BYTES_PER_PIXEL];
    int result = 1;
    uint64_t digest = UINT64_C(1469598103934665603);

    if (rmgui_abi_version() != RMGUI_ABI_VERSION ||
        strcmp(rmgui_version(), RMGUI_VERSION_STRING) != 0 ||
        rmgui_fb_alloc(&direct, 4, 3) != 0 ||
        rmgui_fb_alloc(&cpu, 4, 3) != 0 ||
        rmgui_fb_alloc(&replay, 4, 3) != 0)
        goto done;

    rmgui_fb_clear(&direct, (rmgui_color_t){13, 27, 91, 43});
    rmgui_draw_fill_rect(&direct, (rmgui_rect_t){-1, 1, 3, 2},
        (rmgui_color_t){201, 57, 9, 117});
    rmgui_fb_blit(&direct, &source, 2, 0);
    rmgui_draw_pixel(&direct, 3, 2, (rmgui_color_t){31, 43, 59, 255});

    rmgui_target_t cpu_target = rmgui_target_cpu(&cpu);
    rmgui_target_t record_target = rmgui_target_record(&stream, 4, 3);
    memcpy(before, replay.pixels, sizeof before);
    paint(&cpu_target, &source);
    paint(&record_target, &source);
    if (stream.command_count != 4 || stream.resource_count != 1 ||
        stream.payload_bytes != 0 ||
        memcmp(before, replay.pixels, sizeof before) != 0 ||
        rmgui_target_finish(&stream) != RMGUI_TARGET_OK ||
        rmgui_target_submit(&stream, &replay, NULL, 0) != RMGUI_TARGET_OK ||
        resources[0].borrowed != NULL ||
        memcmp(direct.pixels, cpu.pixels, sizeof before) != 0 ||
        memcmp(direct.pixels, replay.pixels, sizeof before) != 0 ||
        memcmp(replay.pixels, background, sizeof background) != 0 ||
        memcmp(replay.pixels + 2 * RMGUI_FB_BYTES_PER_PIXEL,
            source_bytes, sizeof source_bytes) != 0 ||
        memcmp(replay.pixels + 11 * RMGUI_FB_BYTES_PER_PIXEL,
            corner, sizeof corner) != 0 ||
        rmgui_target_submit(&stream, &replay, NULL, 0) != RMGUI_TARGET_STATE)
        goto done;
    result = 0;
    for (size_t i = 0; i < sizeof before; ++i)
        digest = (digest ^ replay.pixels[i]) * UINT64_C(1099511628211);

done:
    rmgui_target_discard(&stream);
    rmgui_fb_free(&replay);
    rmgui_fb_free(&cpu);
    rmgui_fb_free(&direct);
    if (argc == 2 && strcmp(argv[1], "--digest") == 0)
        printf("record-consumer rgba=%016llx\n", (unsigned long long)digest);
    else
        printf("installed record consumer ABI=%d sizeof_fb=%zu sizeof_command=%zu "
            "legacy_CPU=explicit_CPU=record_replay %s\n",
            RMGUI_ABI_VERSION, sizeof(rmgui_fb_t), sizeof(rmgui_draw_command_t),
            result == 0 ? "PASS" : "FAIL");
    return result;
}
