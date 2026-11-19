#include <rmgui/slider.h>
#include <rmgui/spinbox.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static rmgui_input_t pointer(rmgui_input_kind_t kind, int x, int y)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = kind; in.u.pointer.x = x; in.u.pointer.y = y;
    return in;
}
static rmgui_input_t key(rmgui_input_key_t k)
{
    rmgui_input_t in;
    memset(&in, 0, sizeof in);
    in.kind = RMGUI_INPUT_KIND_KEY; in.u.key.key = k;
    return in;
}
static rmgui_style_resolved_t slider_style(void)
{
    rmgui_style_resolved_t rs;
    assert(rmgui_style_resolve(rmgui_style_builtin(), RMGUI_STYLE_CLASS_SLIDER, 0, 14, 100, &rs) == 0);
    return rs;
}
static void slider_extremes(void)
{
    static const struct { int64_t lo, hi; } ranges[] = {
        {INT64_MIN, INT64_MAX}, {-INT64_MAX, INT64_MAX}, {0, INT64_MAX},
        {INT64_MIN, 0}, {0, (int64_t)1 << 53}, {INT64_MIN, INT64_MIN + 3},
        {INT64_MAX - 1, INT64_MAX}, {-5, 37}
    };
    rmgui_style_resolved_t rs = slider_style();
    const rmgui_rect_t rect = {10, 20, 400, 24};
    const int y = 32, last = rect.x + rect.w - 1;
    for (size_t i = 0; i < sizeof ranges / sizeof ranges[0]; ++i) {
        rmgui_slider_t s;
        rmgui_input_t in;
        rmgui_input_result_t r;
        rmgui_rect_t thumb;
        int track_x = rect.x + rs.thumb_width / 2, track_w = rect.w - rs.thumb_width;
        assert(rmgui_slider_init(&s, ranges[i].lo, ranges[i].hi, ranges[i].lo) == 0);
        thumb = rmgui_slider_thumb_rect(&s, &rs, rect);
        assert(thumb.x + rs.thumb_width / 2 == track_x);
        s.value = ranges[i].hi;
        thumb = rmgui_slider_thumb_rect(&s, &rs, rect);
        assert(thumb.x + rs.thumb_width / 2 == track_x + track_w);
        /* The pointer reaches both ends exactly and clamps past them. */
        in = pointer(RMGUI_INPUT_KIND_POINTER_PRESS, rect.x, y);
        r = rmgui_slider_input(&s, &rs, rect, &in);
        assert(s.value == ranges[i].lo && r.captured);
        in = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, last + 40, y);
        r = rmgui_slider_input(&s, &rs, rect, &in);
        assert(s.value == ranges[i].hi && r.kind == RMGUI_INPUT_RESULT_CHANGE && r.value == ranges[i].hi);
        in = pointer(RMGUI_INPUT_KIND_POINTER_MOVE, track_x + track_w / 2, y);
        r = rmgui_slider_input(&s, &rs, rect, &in);
        assert(s.value >= ranges[i].lo && s.value <= ranges[i].hi);
        in = pointer(RMGUI_INPUT_KIND_POINTER_RELEASE, track_x, y);
        (void)rmgui_slider_input(&s, &rs, rect, &in);
    }
}
static void slider_keys_saturate(void)
{
    rmgui_style_resolved_t rs = slider_style();
    const rmgui_rect_t rect = {0, 0, 200, 24};
    rmgui_slider_t s;
    rmgui_input_t in;
    rmgui_input_result_t r;
    assert(rmgui_slider_init(&s, INT64_MIN, INT64_MAX, INT64_MAX) == 0);
    in = key(RMGUI_INPUT_KEY_UP); r = rmgui_slider_input(&s, &rs, rect, &in);
    assert(s.value == INT64_MAX && r.kind == RMGUI_INPUT_RESULT_NONE && r.consumed);
    in = key(RMGUI_INPUT_KEY_PAGE_DOWN); r = rmgui_slider_input(&s, &rs, rect, &in);
    assert(s.value == INT64_MAX - (int64_t)(UINT64_MAX / 10) && r.value == s.value);
    in = key(RMGUI_INPUT_KEY_HOME); (void)rmgui_slider_input(&s, &rs, rect, &in);
    assert(s.value == INT64_MIN);
    in = key(RMGUI_INPUT_KEY_LEFT); r = rmgui_slider_input(&s, &rs, rect, &in);
    assert(s.value == INT64_MIN && r.kind == RMGUI_INPUT_RESULT_NONE);
    in = key(RMGUI_INPUT_KEY_PAGE_UP); (void)rmgui_slider_input(&s, &rs, rect, &in);
    assert(s.value == INT64_MIN + (int64_t)(UINT64_MAX / 10));
    assert(rmgui_slider_init(&s, 0, INT64_MAX, INT64_MAX) == 0);
    assert(rmgui_slider_init(&s, 5, 5, 5) == -1);
    assert(rmgui_slider_init(&s, 0, 10, 11) == -1 && rmgui_slider_init(&s, 0, 10, -1) == -1);
}
static const rmgui_spinbox_config_t base = {.minimum = 0, .maximum = 100, .step = 1,
    .page_step = 10, .repeat_delay_ms = 100, .repeat_interval_ms = 60,
    .accelerate_ms = 400, .fast_interval_ms = 15, .decimals = 0};
static void spinbox_extremes(void)
{
    rmgui_spinbox_t s;
    rmgui_spinbox_config_t c = base;
    char text[40];
    c.minimum = INT64_MIN; c.maximum = INT64_MAX; c.step = INT64_MAX; c.page_step = INT64_MAX;
    assert(rmgui_spinbox_init(&s, text, sizeof text - 1, &c, INT64_MAX) == 0);
    assert(strcmp(text, "9223372036854775807") == 0);
    assert(rmgui_spinbox_set(&s, INT64_MIN) == 0 && strcmp(text, "-9223372036854775808") == 0);
    assert(rmgui_field_adopt(&s.field, "9223372036854775807", 19) == 0);
    assert(rmgui_spinbox_commit(&s) == 0 && s.value == INT64_MAX);
    assert(rmgui_field_adopt(&s.field, "-9223372036854775808", 20) == 0);
    assert(rmgui_spinbox_commit(&s) == 0 && s.value == INT64_MIN);
    /* One past either end refuses and leaves the value. */
    assert(rmgui_field_adopt(&s.field, "9223372036854775808", 19) == 0);
    assert(rmgui_spinbox_commit(&s) == -1 && s.value == INT64_MIN);
    assert(rmgui_field_adopt(&s.field, "-9223372036854775809", 20) == 0);
    assert(rmgui_spinbox_commit(&s) == -1 && s.value == INT64_MIN);
    /* Stepping saturates instead of wrapping, from either side. */
    assert(rmgui_spinbox_action(&s, 1, 0) == 0 && s.value == -1);
    assert(rmgui_spinbox_action(&s, 1, 0) == 0 && s.value == INT64_MAX - 1);
    assert(rmgui_spinbox_action(&s, 1, 0) == 0 && s.value == INT64_MAX);
    assert(rmgui_spinbox_action(&s, 1, 0) == 0 && s.value == INT64_MAX);
    assert(rmgui_spinbox_action(&s, -1, 0) == 0 && s.value == 0);
    assert(rmgui_spinbox_action(&s, -1, 0) == 0 && s.value == -INT64_MAX);
    assert(rmgui_spinbox_action(&s, -1, 0) == 0 && s.value == INT64_MIN);
    assert(rmgui_spinbox_action(&s, 0, INT64_MAX - 7) == 0 && s.value == INT64_MAX - 7);
}
static void spinbox_decimals(void)
{
    rmgui_spinbox_t s;
    rmgui_spinbox_config_t c = base;
    char text[40];
    const int64_t safe = ((int64_t)1 << 53) - 1;
    c.minimum = -safe; c.maximum = safe; c.decimals = 9; c.step = 1000000000; c.page_step = 1000000000;
    assert(rmgui_spinbox_init(&s, text, sizeof text - 1, &c, safe) == 0);
    assert(strcmp(text, "9007199.254740991") == 0);
    assert(rmgui_field_adopt(&s.field, "-9007199.254740991", 18) == 0);
    assert(rmgui_spinbox_commit(&s) == 0 && s.value == -safe);
    assert(rmgui_field_adopt(&s.field, "9007199.254740992", 17) == 0);
    assert(rmgui_spinbox_commit(&s) == -1 && s.value == -safe);
    c.minimum = INT64_MIN; c.maximum = INT64_MAX;
    assert(rmgui_spinbox_init(&s, text, sizeof text - 1, &c, INT64_MIN) == 0);
    assert(strcmp(text, "-9223372036.854775808") == 0);
    assert(rmgui_spinbox_set(&s, INT64_MAX) == 0 && strcmp(text, "9223372036.854775807") == 0);
    assert(rmgui_field_adopt(&s.field, "9223372036.854775807", 20) == 0);
    assert(rmgui_spinbox_commit(&s) == 0 && s.value == INT64_MAX);
    assert(rmgui_field_adopt(&s.field, "9223372036.854775808", 20) == 0);
    assert(rmgui_spinbox_commit(&s) == -1 && s.value == INT64_MAX);
    assert(rmgui_field_adopt(&s.field, "9223372037", 10) == 0);
    assert(rmgui_spinbox_commit(&s) == -1 && s.value == INT64_MAX);
    {   /* the a11y record carries the full-width value and range */
        rmgui_a11y_record_t record = {0};
        assert(rmgui_spinbox_a11y(&s, "n", &record) == 0 && record.value == INT64_MAX &&
               record.minimum == INT64_MIN && record.maximum == INT64_MAX);
    }
    /* A config where text for either bound would not fit the storage refuses. */
    assert(rmgui_spinbox_init(&s, text, 5, &c, 0) == -1);
}
int main(void)
{
    slider_extremes(); slider_keys_saturate(); spinbox_extremes(); spinbox_decimals();
    puts("wide_ranges: int64 slider mapping/keys and spinbox parse/format/step at the int64 and 2^53-1 limits PASS");
    return 0;
}
