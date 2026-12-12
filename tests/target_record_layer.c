#include "rmgui/target_layer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define W 67
#define H 59
#define CW 29
#define CH 23

struct storage {
    rmgui_draw_command_t commands[32];
    rmgui_draw_resource_t resources[8];
    union { max_align_t alignment; unsigned char bytes[4096]; } payload;
    rmgui_draw_stream_t stream;
};

static rmgui_target_t record(struct storage *storage, int width, int height)
{
    memset(storage, 0, sizeof *storage);
    storage->stream = (rmgui_draw_stream_t){
        .commands = storage->commands, .command_capacity = 32,
        .resources = storage->resources, .resource_capacity = 8,
        .payload = storage->payload.bytes, .payload_capacity = sizeof storage->payload.bytes
    };
    return rmgui_target_record(&storage->stream, width, height);
}

static void initial(unsigned char *bytes, size_t count)
{
    for (size_t i = 0; i < count; ++i)
        bytes[i] = (unsigned char)(i * 37 + 19);
}

static void digest(const unsigned char *pixels,size_t bytes)
{
    uint64_t hash=UINT64_C(1469598103934665603);
    for (size_t i=0;i<bytes;++i)
        hash=(hash^pixels[i])*UINT64_C(1099511628211);
    printf("layer rgba=%016llx\n",(unsigned long long)hash);
}

static void paint_child(rmgui_target_t *target)
{
    rmgui_rect_t clip = {1, 2, CW - 3, CH - 4};
    rmgui_draw_fill_rect_to(target, (rmgui_rect_t){2, 3, 19, 15},
                            (rmgui_color_t){211, 73, 39, 183});
    rmgui_draw_line_to(target, -2, 3, 25, 21, (rmgui_color_t){27, 179, 121, 161});
    rmgui_draw_aa_disc_to(target, clip,
        (rmgui_draw_point_t){17 * 65536 + 1031, 11 * 65536 - 3127},
        7 * 65536 + 217, (rmgui_color_t){57, 133, 231, 157}, RMGUI_DRAW_MODE_OVER);
    rmgui_draw_aa_ring_to(target, clip,
        (rmgui_draw_point_t){11 * 65536, 13 * 65536}, 8 * 65536, 5 * 65536,
        (rmgui_color_t){173, 59, 91, 117}, RMGUI_DRAW_MODE_ADD);
}

static void transformed_layers(void)
{
    for (int filter = 0; filter < 2; ++filter) {
        struct storage parent_storage, child_storage;
        rmgui_target_t parent = record(&parent_storage, W, H);
        rmgui_target_t child = record(&child_storage, CW, CH);
        unsigned char direct_bytes[W * H * 4], replay_bytes[W * H * 4];
        unsigned char wrapper_bytes[W * H * 4], child_bytes[CW * CH * 4] = {0};
        unsigned char scratch[CW * CH * 4];
        initial(direct_bytes, sizeof direct_bytes);
        memcpy(replay_bytes, direct_bytes, sizeof direct_bytes);
        memcpy(wrapper_bytes, direct_bytes, sizeof direct_bytes);
        memset(scratch, 0xa7, sizeof scratch);
        rmgui_fb_t direct = {W, H, direct_bytes}, replay = {W, H, replay_bytes};
        rmgui_fb_t wrapper = {W, H, wrapper_bytes}, surface = {CW, CH, child_bytes};
        rmgui_target_t cpu_child = rmgui_target_cpu(&surface);
        rmgui_target_t cpu_parent = rmgui_target_cpu(&wrapper);
        paint_child(&cpu_child);
        paint_child(&child);
        rmgui_rect_t rect = {15, 12, CW - 2, CH - 1}, clip = {5, 7, W - 13, H - 16};
        rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
        transform.scale_x_q16 = 65536 + 19371;
        transform.scale_y_q16 = 65536 - 16231;
        transform.rotation_turns_q16 = filter == 0 ? 7139 : -11917;
        transform.offset_x_q16 = 65536 + 9713;
        transform.offset_y_q16 = -39131;
        transform.pivot_x_q16 = 3 * 65536 + 5001;
        transform.pivot_y_q16 = -2 * 65536 + 719;
        transform.opacity = 139;
        transform.filter = (rmgui_layer_filter_t)filter;
        rmgui_layer_t layer = {0};
        CHECK(rmgui_layer_composite(&layer, &direct, &surface, rect, clip, &transform, NULL) == 0);
        CHECK(rmgui_layer_composite_to(&cpu_parent, &cpu_child, rect, clip, &transform, NULL) == 0);
        CHECK(memcmp(direct_bytes, wrapper_bytes, sizeof direct_bytes) == 0);
        CHECK(rmgui_layer_composite_to(&parent, &child, rect, clip, &transform, NULL) == 0);
        CHECK(child_storage.stream.phase == 1);
        CHECK(parent_storage.stream.command_count == 1 && parent_storage.stream.resource_count == 1);
        CHECK(parent_storage.resources[0].kind == RMGUI_RESOURCE_SUBSTREAM);
        CHECK(parent_storage.resources[0].borrowed == &child_storage.stream);
        CHECK(parent_storage.resources[0].identity == 0);
        CHECK(parent_storage.resources[0].width == CW && parent_storage.resources[0].height == CH);
        CHECK(parent_storage.commands[0].op == RMGUI_CMD_LAYER);
        rmgui_target_array_args_t array;
        rmgui_target_layer_args_t arguments;
        memcpy(&array, parent_storage.commands[0].data, sizeof array);
        memcpy(&arguments, parent_storage.stream.payload + array.offset, sizeof arguments);
        CHECK(arguments.transform.rotation_turns_q16 == transform.rotation_turns_q16);
        CHECK(arguments.transform.pivot_x_q16 == transform.pivot_x_q16);
        CHECK(arguments.transform.opacity == transform.opacity);
        CHECK(rmgui_target_submit(&parent_storage.stream, &replay, scratch, sizeof scratch) == RMGUI_TARGET_OK);
        CHECK(memcmp(direct_bytes, replay_bytes, sizeof direct_bytes) == 0);
        digest(replay_bytes,sizeof replay_bytes);
        CHECK(child_storage.stream.phase == 2 && parent_storage.stream.phase == 2);
        CHECK(parent_storage.resources[0].borrowed == NULL);
        CHECK(rmgui_target_submit(&child_storage.stream, &surface, NULL, 0) == RMGUI_TARGET_STATE);
    }
}

static void scratch_and_lifetime(void)
{
    for (int action = 0; action < 4; ++action) {
        struct storage parent_storage, child_storage, leaf_storage;
        rmgui_target_t parent = record(&parent_storage, W, H);
        rmgui_target_t child = record(&child_storage, CW, CH);
        rmgui_target_t leaf = record(&leaf_storage, 5, 7);
        unsigned char destination_bytes[W * H * 4], before[W * H * 4];
        unsigned char scratch[CW * CH * 4 + 5 * 7 * 4];
        unsigned char source_bytes[2 * 2 * 4] = {17, 31, 9, 127};
        rmgui_fb_t destination = {W, H, destination_bytes}, source = {2, 2, source_bytes};
        initial(destination_bytes, sizeof destination_bytes);
        memcpy(before, destination_bytes, sizeof before);
        rmgui_fb_blit_to(&leaf, &source, 1, 2);
        rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
        CHECK(rmgui_layer_composite_to(&child, &leaf, (rmgui_rect_t){3, 4, 5, 7},
            (rmgui_rect_t){0, 0, CW, CH}, &transform, NULL) == 0);
        rmgui_draw_fill_rect_to(&parent, (rmgui_rect_t){0, 0, W, H},
                                (rmgui_color_t){47, 23, 193, 255});
        CHECK(rmgui_layer_composite_to(&parent, &child, (rmgui_rect_t){8, 9, CW, CH},
            (rmgui_rect_t){0, 0, W, H}, &transform, NULL) == 0);
        CHECK(leaf_storage.resources[0].borrowed == &source);
        if (action == 0) {
            CHECK(rmgui_target_submit(&parent_storage.stream, &destination, scratch,
                sizeof scratch - 1) == RMGUI_TARGET_CAPACITY);
            CHECK(memcmp(before, destination_bytes, sizeof before) == 0);
        } else if (action == 1) {
            source_bytes[0] ^= 1;
            CHECK(rmgui_target_submit(&parent_storage.stream, &destination, scratch,
                sizeof scratch) == RMGUI_TARGET_RESOURCE_CHANGED);
            CHECK(memcmp(before, destination_bytes, sizeof before) == 0);
        } else if (action == 2) {
            rmgui_target_discard(&parent_storage.stream);
            CHECK(memcmp(before, destination_bytes, sizeof before) == 0);
        } else {
            CHECK(rmgui_target_submit(&parent_storage.stream, &destination, scratch,
                sizeof scratch) == RMGUI_TARGET_OK);
            CHECK(memcmp(before, destination_bytes, sizeof before) != 0);
        }
        CHECK(child_storage.stream.phase == 2 && leaf_storage.stream.phase == 2);
        CHECK(parent_storage.resources[0].borrowed == NULL);
        CHECK(child_storage.resources[0].borrowed == NULL);
        CHECK(leaf_storage.resources[0].borrowed == NULL);
        rmgui_target_discard(&child_storage.stream);
        rmgui_target_discard(&leaf_storage.stream);
        CHECK(child_storage.stream.phase == 0 && leaf_storage.stream.phase == 0);
    }
}

static void refusals(void)
{
    struct storage parent_storage, child_storage;
    rmgui_rect_t rect = {0, 0, 5, 7}, clip = {0, 0, W, H};
    rmgui_layer_transform_t identity = RMGUI_LAYER_IDENTITY;
    for (int invalid = 0; invalid < 4; ++invalid) {
        rmgui_target_t parent = record(&parent_storage, W, H);
        rmgui_target_t child = record(&child_storage, CW, CH);
        rmgui_layer_transform_t transform = identity;
        if (invalid == 0) transform.scale_x_q16 = 0;
        if (invalid == 1) transform.filter = (rmgui_layer_filter_t)99;
        if (invalid == 2) transform.scale_y_q16 = 64 * 65536 + 1;
        CHECK(rmgui_layer_composite_to(&parent, &child, rect, clip,
            invalid == 3 ? NULL : &transform, NULL) == -1);
        CHECK(parent_storage.stream.status == RMGUI_TARGET_REFUSED);
        CHECK(strcmp(parent_storage.stream.operation, invalid == 3 ?
            "layer transform" : "layer geometry or transform") == 0);
        CHECK(parent_storage.stream.command_count == 0 && child_storage.stream.phase == 0);
        rmgui_target_discard(&parent_storage.stream);
    }
    rmgui_target_t parent = record(&parent_storage, W, H);
    rmgui_target_t child = record(&child_storage, CW, CH);
    CHECK(rmgui_layer_composite_to(&parent, &parent, rect, clip, &identity, NULL) == -1);
    CHECK(strcmp(parent_storage.stream.operation, "layer substream cycle") == 0);
    CHECK(parent_storage.stream.phase == 0);
    parent = record(&parent_storage, W, H);
    rmgui_target_refuse(&child, "child kernel unsupported");
    CHECK(rmgui_layer_composite_to(&parent, &child, rect, clip, &identity, NULL) == -1);
    CHECK(strcmp(parent_storage.stream.operation, "layer child state") == 0);
    CHECK(child_storage.stream.phase == 2);
    parent = record(&parent_storage, W, H);
    child = record(&child_storage, CW, CH);
    unsigned char child_bytes[CW * CH * 4] = {0};
    rmgui_fb_t child_destination = {CW, CH, child_bytes};
    CHECK(rmgui_target_submit(&child_storage.stream, &child_destination, NULL, 0) == RMGUI_TARGET_OK);
    CHECK(rmgui_layer_composite_to(&parent, &child, rect, clip, &identity, NULL) == -1);
    CHECK(strcmp(parent_storage.stream.operation, "layer child state") == 0);
    parent = record(&parent_storage, W, H);
    unsigned char bytes[W * H * 4] = {0};
    rmgui_fb_t framebuffer = {W, H, bytes};
    rmgui_target_t cpu = rmgui_target_cpu(&framebuffer);
    CHECK(rmgui_layer_composite_to(&parent, &cpu, rect, clip, &identity, NULL) == -1);
    CHECK(strcmp(parent_storage.stream.operation, "layer target kind") == 0);
    CHECK(rmgui_layer_composite_to(&cpu, &parent, rect, clip, &identity, NULL) == -1);
}

static void capacities(void)
{
    for (int capacity = 0; capacity < 3; ++capacity) {
        struct storage parent_storage, child_storage;
        rmgui_target_t parent = record(&parent_storage, W, H);
        rmgui_target_t child = record(&child_storage, CW, CH);
        if (capacity == 0) parent_storage.stream.resource_capacity = 0;
        if (capacity == 1) parent_storage.stream.command_capacity = 0;
        if (capacity == 2) parent_storage.stream.payload_capacity = 0;
        rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
        CHECK(rmgui_layer_composite_to(&parent, &child, (rmgui_rect_t){0, 0, CW, CH},
            (rmgui_rect_t){0, 0, W, H}, &transform, NULL) == -1);
        CHECK(parent_storage.stream.status == RMGUI_TARGET_CAPACITY);
        CHECK(parent_storage.stream.resource_count == 0 && parent_storage.stream.command_count == 0);
        if (capacity == 0)
            CHECK(strcmp(parent_storage.stream.operation, "layer resource capacity") == 0);
        rmgui_target_discard(&parent_storage.stream);
        rmgui_target_discard(&child_storage.stream);
    }
}

static void cycles_and_depth(void)
{
    struct storage a, b;
    rmgui_target_t parent = record(&a, W, H), child = record(&b, CW, CH);
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    b.resources[0] = (rmgui_draw_resource_t){.kind = RMGUI_RESOURCE_SUBSTREAM,
        .borrowed = &a.stream, .width = W, .height = H};
    b.stream.resource_count = 1;
    CHECK(rmgui_layer_composite_to(&parent, &child, (rmgui_rect_t){0, 0, CW, CH},
        (rmgui_rect_t){0, 0, W, H}, &transform, NULL) == -1);
    CHECK(strcmp(a.stream.operation, "layer substream cycle") == 0);
    CHECK(a.stream.resource_count == 0);
    rmgui_target_discard(&b.stream);
    rmgui_target_discard(&a.stream);

    static struct storage chain[33];
    rmgui_target_t targets[33];
    for (size_t i = 0; i < 33; ++i)
        targets[i] = record(&chain[i], 1, 1);
    for (size_t i = 1; i < 32; ++i)
        CHECK(rmgui_layer_composite_to(&targets[i], &targets[i - 1],
            (rmgui_rect_t){0, 0, 1, 1}, (rmgui_rect_t){0, 0, 1, 1}, &transform, NULL) == 0);
    CHECK(rmgui_layer_composite_to(&targets[32], &targets[31],
        (rmgui_rect_t){0, 0, 1, 1}, (rmgui_rect_t){0, 0, 1, 1}, &transform, NULL) == -1);
    CHECK(strcmp(chain[32].stream.operation, "layer substream depth") == 0);
    CHECK(chain[32].stream.resource_count == 0);
    rmgui_target_discard(&chain[31].stream);
    rmgui_target_discard(&chain[32].stream);
}

static void scratch_alias(void)
{
    for (int offset=0;offset<2;++offset) {
        struct storage parent_storage,child_storage;
        rmgui_target_t parent=record(&parent_storage,W,H);
        rmgui_target_t child=record(&child_storage,CW,CH);
        unsigned char pixels[W*H*4],before[W*H*4];
        initial(pixels,sizeof pixels); memcpy(before,pixels,sizeof pixels);
        rmgui_fb_t destination={W,H,pixels};
        paint_child(&child);
        rmgui_draw_pixel_to(&parent,0,0,(rmgui_color_t){1,2,3,255});
        rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
        CHECK(rmgui_layer_composite_to(&parent,&child,(rmgui_rect_t){3,4,CW,CH},
            (rmgui_rect_t){0,0,W,H},&transform,NULL)==0);
        CHECK(rmgui_target_submit(&parent_storage.stream,&destination,pixels+offset*4,
            CW*CH*4)==RMGUI_TARGET_INVALID);
        CHECK(memcmp(pixels,before,sizeof pixels)==0);
        CHECK(child_storage.stream.phase==2 && parent_storage.resources[0].borrowed==NULL);
    }
}

static void shadow_layers(void)
{
    for (int mode=0;mode<4;++mode) {
        for (int filter=0;filter<2;++filter) {
            struct storage parent_storage,child_storage;
            rmgui_target_t parent=record(&parent_storage,W,H);
            rmgui_target_t child=record(&child_storage,CW,CH);
            unsigned char a[W*H*4],b[W*H*4],surface_bytes[CW*CH*4]={0};
            unsigned char scratch[CW*CH*4+64*64*4];
            initial(a,sizeof a); memcpy(b,a,sizeof a);
            rmgui_fb_t direct={W,H,a},destination={W,H,b};
            rmgui_fb_t surface={CW,CH,surface_bytes};
            rmgui_target_t cpu_child=rmgui_target_cpu(&surface);
            if (mode<2) { paint_child(&cpu_child); paint_child(&child); }
            rmgui_layer_t layer={0};
            CHECK(rmgui_layer_alloc(&layer,CW,CH,16)==0);
            rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
            transform.rotation_turns_q16=7913;
            transform.scale_x_q16=73931;
            transform.opacity=193;
            transform.filter=(rmgui_layer_filter_t)filter;
            rmgui_layer_shadow_t shadow={2,3,{7,7,7,7},4,{91,39,131,187},(rmgui_draw_mode_t)(mode&1)};
            rmgui_rect_t rect={17,11,CW,CH},clip={3,4,W-7,H-9};
            CHECK(rmgui_layer_composite(&layer,&direct,&surface,rect,clip,&transform,&shadow)==0);
            CHECK(rmgui_layer_composite_to(&parent,&child,rect,clip,&transform,&shadow)==0);
            CHECK(parent_storage.commands[0].op==RMGUI_CMD_LAYER_SHADOW);
            CHECK(parent_storage.commands[0].flags==(mode>=2));
            CHECK(rmgui_target_submit(&parent_storage.stream,&destination,scratch,
                mode>=2 ? 64*64*4 : sizeof scratch)==RMGUI_TARGET_OK);
            digest(b,sizeof b);
            CHECK(memcmp(a,b,sizeof a)==0);
            rmgui_layer_free(&layer);
        }
    }
    puts("empty/nonempty layer shadows/glows OVER/ADD x nearest/bilinear cached-mask oracle byte_exact PASS");
}

static void cached_shadow_layers(void)
{
    rmgui_fb_t surface = {0}, actual = {0}, expected = {0}, replay = {0};
    CHECK(rmgui_fb_alloc(&surface, 320, 220) == 0);
    CHECK(rmgui_fb_alloc(&actual, 420, 340) == 0);
    CHECK(rmgui_fb_alloc(&expected, 420, 340) == 0);
    CHECK(rmgui_fb_alloc(&replay, 420, 340) == 0);
    rmgui_target_t child = rmgui_target_cpu(&surface);
    paint_child(&child);
    rmgui_target_t parent = rmgui_target_cpu(&actual);
    rmgui_target_t oracle = rmgui_target_cpu(&expected);
    rmgui_rect_t clip = {7, 9, 403, 319};
    for (int size = 0; size < 2; ++size)
        for (int filter = 0; filter < 2; ++filter)
            for (int mode = 0; mode < 2; ++mode) {
                int w = size ? 320 : 192, h = size ? 220 : 112;
                rmgui_layer_t layer = {0};
                CHECK(rmgui_layer_alloc(&layer, w, h, 16) == 0);
                rmgui_rect_t rect = {48, 51, w, h};
                rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
                transform.filter = (rmgui_layer_filter_t)filter;
                rmgui_layer_shadow_t shadow =
                    {3, 5, {12, 12, 12, 12}, 12, {31, 47, 71, 173}, (rmgui_draw_mode_t)mode};
                for (int change = 0; change < 10; ++change) {
                    if (change == 1) {
                        rect.x += 2;
                        transform.offset_y_q16 = 17319;
                        transform.opacity = 193;
                        shadow.offset_x += 1;
                        shadow.color.r += 19;
                    }
                    if (change == 2) --rect.w;
                    if (change == 3) --rect.h;
                    if (change == 4) shadow.radii = rmgui_corner_radii_uniform(shadow.radii.top_left + 1);
                    if (change == 5) --shadow.blur_px;
                    if (change == 6)
                        shadow.mode = shadow.mode == RMGUI_DRAW_MODE_ADD ?
                            RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
                    if (change == 7) {
                        transform.rotation_turns_q16 = 1739;
                        transform.scale_x_q16 += 1731;
                    }
                    if (change == 8) {
                        transform.rotation_turns_q16 = 0;
                        transform.scale_x_q16 = RMGUI_MOTION_ONE;
                        transform.offset_x_q16 = -28173;
                    }
                    if (change == 9) {
                        transform.offset_y_q16 = 0;
                        shadow.radii.bottom_left += 5;
                    }
                    initial(actual.pixels, (size_t)420 * 340 * 4);
                    memcpy(expected.pixels, actual.pixels, (size_t)420 * 340 * 4);
                    /* A zero-alpha RGB marker detects rebuilds without affecting coverage. */
                    if (change != 0)
                        layer.mask.pixels[0] = 123;
                    CHECK(rmgui_layer_composite_cached_to(&layer, &parent, &child,
                        rect, clip, &transform, &shadow) == 0);
                    CHECK(layer.mask_w == rect.w && layer.mask_h == rect.h);
                    CHECK(layer.mask_radii.top_left == shadow.radii.top_left &&
                          layer.mask_radii.top_right == shadow.radii.top_right &&
                          layer.mask_radii.bottom_right == shadow.radii.bottom_right &&
                          layer.mask_radii.bottom_left == shadow.radii.bottom_left);
                    CHECK(layer.mask_blur == (shadow.mode == RMGUI_DRAW_MODE_ADD ?
                        ~shadow.blur_px : shadow.blur_px));
                    CHECK(layer.mask.pixels[0] ==
                          (change == 1 || change == 7 || change == 8 ? 123 : 0));
                    CHECK(rmgui_layer_composite_to(&oracle, &child, rect, clip,
                        &transform, &shadow) == 0);
                    CHECK(memcmp(actual.pixels, expected.pixels, (size_t)420 * 340 * 4) == 0);
                }
                rmgui_layer_shadow_t clipped = shadow;
                ++clipped.blur_px;
                CHECK(rmgui_layer_composite_cached_to(&layer, &parent, &child,
                    rect, (rmgui_rect_t){0, 0, 1, 1}, &transform, &clipped) == 0);
                CHECK(memcmp(actual.pixels, expected.pixels, (size_t)420 * 340 * 4) == 0);
                CHECK(layer.mask_blur == (shadow.mode == RMGUI_DRAW_MODE_ADD ?
                    ~shadow.blur_px : shadow.blur_px));
                if (shadow.mode == RMGUI_DRAW_MODE_ADD) {
                    /* Every tap is deep inside the hollow mask, including
                     * the apron despite the fractional horizontal shift. */
                    rmgui_rect_t inside = {rect.x + 80, rect.y + 65, 2, 3};
                    CHECK(rmgui_layer_composite_to(&parent, &child, rect, inside,
                        &transform, &shadow) == 0);
                    CHECK(rmgui_layer_composite_to(&oracle, &child, rect, inside,
                        &transform, NULL) == 0);
                    CHECK(memcmp(actual.pixels, expected.pixels, (size_t)420 * 340 * 4) == 0);
                }
                rmgui_layer_free(&layer);
            }
    rmgui_layer_t small = {0};
    CHECK(rmgui_layer_alloc(&small, 1, 1, 16) == 0);
    initial(actual.pixels, (size_t)420 * 340 * 4);
    memcpy(expected.pixels, actual.pixels, (size_t)420 * 340 * 4);
    rmgui_rect_t rect = {48, 51, 192, 112};
    rmgui_layer_transform_t transform = RMGUI_LAYER_IDENTITY;
    rmgui_layer_shadow_t shadow = {3, 5, {12, 12, 12, 12}, 12, {31, 47, 71, 173}, RMGUI_DRAW_MODE_OVER};
    CHECK(rmgui_layer_composite_cached_to(&small, &parent, &child,
        rect, clip, &transform, &shadow) == -1);
    CHECK(small.mask_w == 0);
    CHECK(memcmp(actual.pixels, expected.pixels, (size_t)420 * 340 * 4) == 0);
    CHECK(rmgui_layer_composite_cached_to(NULL, &parent, &child,
        rect, clip, &transform, &shadow) == -1);
    CHECK(memcmp(actual.pixels, expected.pixels, (size_t)420 * 340 * 4) == 0);
    CHECK(rmgui_layer_composite_cached_to(&small, &parent, &child,
        rect, clip, &transform, NULL) == 0);
    rmgui_layer_free(&small);
    struct storage parent_storage, child_storage;
    rmgui_target_t recorded_parent = record(&parent_storage, 420, 340);
    rmgui_target_t recorded_child = record(&child_storage, 320, 220);
    paint_child(&recorded_child);
    CHECK(rmgui_layer_composite_cached_to(NULL, &recorded_parent, &recorded_child,
        rect, clip, &transform, &shadow) == 0);
    memcpy(actual.pixels, expected.pixels, (size_t)420 * 340 * 4);
    memcpy(replay.pixels, expected.pixels, (size_t)420 * 340 * 4);
    rmgui_layer_t layer = {0};
    CHECK(rmgui_layer_alloc(&layer, 192, 112, 16) == 0);
    CHECK(rmgui_layer_composite_cached_to(&layer, &parent, &child,
        rect, clip, &transform, &shadow) == 0);
    /* Static: 298 KB exceeds the wasm harness's 256 KiB STACK_SIZE. */
    static unsigned char scratch[320 * 220 * 4 + 64 * 64 * 4];
    CHECK(rmgui_target_submit(&parent_storage.stream, &replay, scratch,
        sizeof scratch) == RMGUI_TARGET_OK);
    CHECK(memcmp(actual.pixels, replay.pixels, (size_t)420 * 340 * 4) == 0);
    rmgui_layer_free(&layer);
    rmgui_fb_free(&surface);
    rmgui_fb_free(&actual);
    rmgui_fb_free(&expected);
    rmgui_fb_free(&replay);
    puts("retained target shadows: cache hits, all key invalidations, tile parity, atomic capacity and record parity PASS");
}

int main(void)
{
    transformed_layers();
    scratch_and_lifetime();
    scratch_alias();
    refusals();
    capacities();
    cycles_and_depth();
    shadow_layers();
    cached_shadow_layers();
    puts("target_record_layer: transformed parity, recursive scratch, lifetime, refusals, capacities, cycles/depth PASS");
    return 0;
}
