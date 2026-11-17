#include <rmgui/toggle.h>
#include <rmgui/target_font.h>
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static rmgui_style_ext_resolved_property_t properties[] = {
    {.id = 0, .name = "track-width", .kind = RMGUI_STYLE_EXT_LENGTH, .integer = 40},
    {.id = 1, .name = "track-height", .kind = RMGUI_STYLE_EXT_LENGTH, .integer = 20},
    {.id = 2, .name = "knob-inset", .kind = RMGUI_STYLE_EXT_LENGTH, .integer = 2},
    {.id = 3, .name = "label-gap", .kind = RMGUI_STYLE_EXT_LENGTH, .integer = 6},
    {.id = 4, .name = "font-px", .kind = RMGUI_STYLE_EXT_INT, .integer = 14},
    {.id = 5, .name = "transition-ms", .kind = RMGUI_STYLE_EXT_INT, .integer = 100},
    {.id = 6, .name = "off", .kind = RMGUI_STYLE_EXT_COLOR, .color = {70, 80, 90, 180}},
    {.id = 7, .name = "on", .kind = RMGUI_STYLE_EXT_COLOR, .color = {20, 180, 90, 160}},
    {.id = 8, .name = "mixed", .kind = RMGUI_STYLE_EXT_COLOR, .color = {180, 140, 30, 150}},
    {.id = 9, .name = "knob", .kind = RMGUI_STYLE_EXT_COLOR, .color = {220, 230, 240, 170}},
    {.id = 10, .name = "border", .kind = RMGUI_STYLE_EXT_COLOR, .color = {20, 30, 50, 190}},
    {.id = 11, .name = "text", .kind = RMGUI_STYLE_EXT_COLOR, .color = {255, 255, 255, 255}},
    {.id = 12, .name = "focus", .kind = RMGUI_STYLE_EXT_COLOR, .color = {80, 150, 240, 180}}
};
static rmgui_style_ext_resolved_t style = {.properties = properties, .count = 13, .capacity = 13};

static rmgui_input_result_t key(rmgui_toggle_t *s, rmgui_input_key_t keycode, int reduced)
{
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_KEY, .u.key = {.key = keycode}};
    return rmgui_toggle_input(s, &style, (rmgui_rect_t){0, 0, 100, 30}, &in, reduced);
}

static void refusal(void)
{
    rmgui_toggle_t s, before;
    memset(&s, 0x5a, sizeof s); before = s;
    assert(rmgui_toggle_init(&s, RMGUI_TOGGLE_MIXED, 0, RMGUI_TOGGLE_LABEL_RIGHT) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_toggle_init(&s, RMGUI_TOGGLE_OFF, 2, RMGUI_TOGGLE_LABEL_RIGHT) == -1);
    assert(memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_toggle_init(&s, RMGUI_TOGGLE_OFF, 0, RMGUI_TOGGLE_LABEL_RIGHT) == 0);
    before = s;
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_MIXED, 100, 0) == -1 && memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_toggle_set(&s, (rmgui_toggle_value_t)9, 100, 0) == -1 && memcmp(&s, &before, sizeof s) == 0);
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS, .u.pointer = {.x = 10, .y = 10}};
    properties[0].integer = 19;
    assert(!rmgui_toggle_input(&s, &style, (rmgui_rect_t){0, 0, 100, 30}, &in, 0).consumed);
    assert(memcmp(&s, &before, sizeof s) == 0);
    assert(rmgui_toggle_measure(NULL, &style, NULL).w == 0);
    properties[0].integer = 40;
    assert(rmgui_toggle_knob_rect(&s, &style, (rmgui_rect_t){0, 0, 39, 30}).w == 0);
    assert(rmgui_toggle_track_rect(&s, &style, (rmgui_rect_t){INT_MAX, 0, 100, 30}).w == 0);
    assert(!rmgui_toggle_input(NULL, &style, (rmgui_rect_t){0, 0, 100, 30}, &in, 0).consumed);
    assert(!rmgui_toggle_tick(NULL, UINT32_MAX, 1));
}

static void animation(void)
{
    rmgui_toggle_t s, partition;
    assert(rmgui_toggle_init(&s, RMGUI_TOGGLE_OFF, 1, RMGUI_TOGGLE_LABEL_RIGHT) == 0);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_ON, 100, 0) == 0 && s.position == 0);
    partition = s;
    assert(rmgui_toggle_tick(&s, 50, 0) == 1 && s.position > 0 && s.position < 65535);
    assert(rmgui_toggle_tick(&partition, 20, 0) == 1);
    assert(rmgui_toggle_tick(&partition, 30, 0) == 1);
    assert(partition.position == s.position && partition.spring.position == s.spring.position);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_ON, 100, 0) == 0 && s.elapsed_ms == 50);
    assert(rmgui_toggle_tick(&s, 0, 0) == 0);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_OFF, 100, 0) == 0);
    int halfway = s.position;
    assert(rmgui_toggle_tick(&s, 50, 0) == 1 && s.position > 0 && s.position < halfway);
    assert(rmgui_toggle_tick(&s, UINT32_MAX, 0) == 1 && s.position == 0);
    assert(!rmgui_toggle_tick(&s, UINT32_MAX, 0));
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_MIXED, 0, 0) == 0 && s.position == 32768);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_ON, UINT32_MAX, 0) == 0);
    assert(rmgui_toggle_tick(&s, UINT32_MAX - 1, 0) == 1 && s.position > 32768);
    assert(rmgui_toggle_tick(&s, 1, 0) >= 0 && s.position == 65535);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_OFF, 100, 1) == 0 && s.position == 0);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_ON, 100, 0) == 0);
    assert(rmgui_toggle_tick(&s, 0, 1) == 1 && s.position == 65535);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_OFF, 100, 0) == 0);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_OFF, 100, 1) == 0 && s.position == 0);
}

static void geometry(void)
{
    rmgui_toggle_t s;
    assert(rmgui_toggle_init(&s, RMGUI_TOGGLE_OFF, 1, RMGUI_TOGGLE_LABEL_RIGHT) == 0);
    rmgui_rect_t box = {10, 20, 100, 30};
    rmgui_rect_t track = rmgui_toggle_track_rect(&s, &style, box);
    rmgui_rect_t knob = rmgui_toggle_knob_rect(&s, &style, box);
    assert(track.x == 10 && track.y == 25 && track.w == 40 && track.h == 20);
    assert(knob.x == 12 && knob.y == 27 && knob.w == 16 && knob.h == 16);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_ON, 0, 0) == 0);
    knob = rmgui_toggle_knob_rect(&s, &style, box);
    assert(knob.x == 32);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_MIXED, 0, 0) == 0);
    knob = rmgui_toggle_knob_rect(&s, &style, box);
    assert(knob.x == 22);
    s.label_side = RMGUI_TOGGLE_LABEL_LEFT;
    track = rmgui_toggle_track_rect(&s, &style, box);
    assert(track.x == 70 && track.y == 25);
    rmgui_size_t size = rmgui_toggle_measure(NULL, &style, NULL);
    assert(size.w == 40 && size.h == 20);
}

static void interaction(void)
{
    rmgui_toggle_t s;
    rmgui_rect_t box = {0, 0, 100, 30};
    assert(rmgui_toggle_init(&s, RMGUI_TOGGLE_MIXED, 1, RMGUI_TOGGLE_LABEL_LEFT) == 0);
    assert(key(&s, RMGUI_INPUT_KEY_SPACE, 1).kind == RMGUI_INPUT_RESULT_CHANGE && s.value == RMGUI_TOGGLE_ON && s.position == 65535);
    assert(key(&s, RMGUI_INPUT_KEY_ENTER, 0).kind == RMGUI_INPUT_RESULT_CHANGE && s.value == RMGUI_TOGGLE_OFF && s.position == 65535);
    assert(!key(&s, RMGUI_INPUT_KEY_LEFT, 0).consumed);
    assert(rmgui_toggle_tick(&s, 100, 0) && s.position == 0);
    /* The label region is clickable, independently of track side. */
    rmgui_input_t in = {.kind = RMGUI_INPUT_KIND_POINTER_PRESS, .u.pointer = {.x = 10, .y = 15}};
    rmgui_input_result_t result = rmgui_toggle_input(&s, &style, box, &in, 1);
    assert(result.captured && result.cursor == RMGUI_CURSOR_POINTER && s.value == RMGUI_TOGGLE_OFF);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
    result = rmgui_toggle_input(&s, &style, box, &in, 1);
    assert(result.kind == RMGUI_INPUT_RESULT_CHANGE && result.value == RMGUI_TOGGLE_ON && !result.captured);
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_OFF, 0, 0) == 0);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE; in.u.pointer.y = 80;
    assert(rmgui_toggle_input(&s, &style, box, &in, 1).kind == RMGUI_INPUT_RESULT_NONE && s.value == RMGUI_TOGGLE_OFF);
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.y = 15;
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 24;
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).repaint && s.position > 32768 && s.value == RMGUI_TOGGLE_OFF);
    assert(!rmgui_toggle_tick(&s, 100, 0));
    in.kind = RMGUI_INPUT_KIND_POINTER_RELEASE; in.u.pointer.y = 80;
    assert(rmgui_toggle_input(&s, &style, box, &in, 1).kind == RMGUI_INPUT_RESULT_CHANGE && s.value == RMGUI_TOGGLE_ON);
    /* Disabled press refuses, keys cannot change state. */
    s.states |= RMGUI_STYLE_STATE_DISABLED;
    in.kind = RMGUI_INPUT_KIND_POINTER_PRESS; in.u.pointer.y = 15;
    result = rmgui_toggle_input(&s, &style, box, &in, 0);
    assert(result.kind == RMGUI_INPUT_RESULT_REFUSED && result.consumed && !result.captured);
    assert(!key(&s, RMGUI_INPUT_KEY_SPACE, 0).consumed && s.value == RMGUI_TOGGLE_ON);
    s.states &= (unsigned char)~RMGUI_STYLE_STATE_DISABLED;
    assert(rmgui_toggle_set(&s, RMGUI_TOGGLE_OFF, 0, 0) == 0);
    in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_TOUCH_DOWN, .u.touch = {.id = 3, .x = 10, .y = 15}};
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).captured);
    in.kind = RMGUI_INPUT_KIND_TOUCH_UP; in.u.touch.id = 4;
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).captured && s.value == RMGUI_TOGGLE_OFF);
    in.kind = RMGUI_INPUT_KIND_TOUCH_MOVE; in.u.touch.id = 3; in.u.touch.x = INT_MAX;
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).captured && s.position == 65535);
    in.kind = RMGUI_INPUT_KIND_TOUCH_CANCEL;
    assert(!rmgui_toggle_input(&s, &style, box, &in, 1).captured && s.position == 0 && s.value == RMGUI_TOGGLE_OFF);
    in = (rmgui_input_t){.kind = RMGUI_INPUT_KIND_POINTER_PRESS, .u.pointer = {.x = 20, .y = 15}};
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).captured);
    in.kind = RMGUI_INPUT_KIND_POINTER_MOVE; in.u.pointer.x = 50;
    assert(rmgui_toggle_input(&s, &style, box, &in, 0).captured);
    in.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
    assert(!rmgui_toggle_input(&s, &style, box, &in, 1).captured && s.position == 0);
}

static uint32_t paint(rmgui_font_t *font)
{
    unsigned char direct[100 * 30 * 4], replay[sizeof direct], original[sizeof direct], scratch[64];
    rmgui_fb_t a = {100, 30, direct}, b = {100, 30, replay};
    rmgui_draw_command_t commands[64];
    static unsigned char payload[65536];
    rmgui_draw_resource_t resources[16];
    rmgui_draw_stream_t stream = {.commands = commands, .command_capacity = 64,
        .resources = resources, .resource_capacity = 16,
        .payload = payload, .payload_capacity = sizeof payload};
    rmgui_target_t record = rmgui_target_record(&stream, 100, 30);
    rmgui_toggle_t s;
    rmgui_rect_t box = {0, 0, 100, 30}, clip = {3, 2, 91, 25};
    assert(rmgui_font_prepare_to(font, &record, "label", 5, 14) == 0);
    rmgui_size_t measured = rmgui_toggle_measure(font, &style, "label");
    assert(measured.w == 46 + rmgui_font_measure(font, "label", 5, 14));
    assert(measured.h == 20);
    for (size_t i = 0; i < sizeof direct; ++i) direct[i] = (unsigned char)(i * 23 + i / 11);
    memcpy(replay, direct, sizeof direct); memcpy(original, direct, sizeof direct);
    for (int value = 0; value < 3; ++value) {
        assert(rmgui_toggle_init(&s, (rmgui_toggle_value_t)value, 1,
            value == 1 ? RMGUI_TOGGLE_LABEL_LEFT : RMGUI_TOGGLE_LABEL_RIGHT) == 0);
        s.states = RMGUI_STYLE_STATE_FOCUSED;
        rmgui_toggle_paint(&a, font, &style, box, clip, &s, "label");
        rmgui_toggle_paint_to(&record, font, &style, box, clip, &s, "label");
    }
    assert(rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    assert(rmgui_target_submit(&stream, &b, scratch, sizeof scratch) == RMGUI_TARGET_OK);
    assert(memcmp(direct, replay, sizeof direct) == 0 && memcmp(direct, original, sizeof direct) != 0);
    uint32_t hash = UINT32_C(2166136261);
    for (int y = 0; y < 30; ++y) for (int x = 0; x < 100; ++x) {
        size_t offset = (size_t)(y * 100 + x) * 4;
        if (x < 3 || x >= 94 || y < 2 || y >= 27) assert(memcmp(direct + offset, original + offset, 4) == 0);
        for (size_t c = 0; c < 4; ++c) hash = (hash ^ direct[offset + c]) * UINT32_C(16777619);
    }
    return hash;
}

int main(int argc, char **argv)
{
    static rmgui_font_t font;
    int digest = argc > 1 && strcmp(argv[1], "--digest") == 0;
    const char *path = argc > 1 + digest ? argv[1 + digest] : "assets/fonts/NotoSans-Regular.ttf";
    FILE *file = fopen(path, "rb");
    long length;
    assert(file != NULL && fseek(file, 0, SEEK_END) == 0);
    length = ftell(file);
    assert(length > 0 && fseek(file, 0, SEEK_SET) == 0);
    unsigned char *bytes = malloc((size_t)length);
    assert(bytes != NULL && fread(bytes, 1, (size_t)length, file) == (size_t)length);
    assert(fclose(file) == 0 && rmgui_font_init(&font, bytes, (size_t)length) == 0);
    refusal(); animation(); geometry(); interaction();
    uint32_t hash = paint(&font);
    if (digest) printf("digest=%08x\n", (unsigned)hash);
    else puts("toggle: PASS");
    rmgui_font_fini(&font);
    free(bytes);
    return 0;
}
