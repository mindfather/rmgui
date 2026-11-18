#include "target_contours.h"

#include <string.h>

_Static_assert(sizeof(rmgui_target_contour_args_t) == 24, "contour command layout");

static int invalid(rmgui_target_t *t)
{
    if (t != NULL && t->kind == RMGUI_TARGET_RECORD && t->destination.record != NULL) {
        rmgui_draw_stream_t *s = t->destination.record;
        if (s->status == RMGUI_TARGET_OK) {
            s->status = s->phase == 0 ? RMGUI_TARGET_INVALID : RMGUI_TARGET_STATE;
            s->operation = "contour arguments";
        }
    }
    return -1;
}

int rmgui__draw_aa_contours_to_op(rmgui_target_t *t, rmgui_rect_t clip,
    const rmgui_draw_vertex_t *vertices, size_t count, rmgui_draw_fill_rule_t rule,
    rmgui_color_t color, rmgui_draw_mode_t mode,
    rmgui_draw_crossing_t *crossings, size_t capacity, rmgui_target_op_t op)
{
    if (t == NULL || (op != RMGUI_CMD_PATH_FILL && op != RMGUI_CMD_PATH_STROKE))
        return invalid(t);
    if (t->kind == RMGUI_TARGET_CPU)
        return rmgui_draw_aa_contours(t->destination.cpu, clip, vertices, count,
            rule, color, mode, crossings, capacity);
    rmgui_fb_t empty = {0};
    if (count > SIZE_MAX / sizeof *vertices ||
        count > (SIZE_MAX - (_Alignof(rmgui_draw_crossing_t) - 1)) / sizeof *crossings ||
        rmgui_draw_aa_contours(&empty, clip, vertices, count, rule, color, mode,
            crossings, capacity) != 0)
        return invalid(t);
    rmgui_target_contour_args_t a = {0};
    if (count != 0) {
        size_t offset = rmgui_target_payload(t, vertices, count * sizeof *vertices,
            _Alignof(rmgui_draw_vertex_t));
        if (offset == SIZE_MAX) return -1;
        a.offset = (uint32_t)offset;
    }
    a.count = count;
    a.rule = (uint32_t)rule;
    a.color = color;
    rmgui_draw_command_t *c = rmgui_target_command(t, op);
    if (c == NULL) return -1;
    c->clip = clip;
    c->flags = (uint16_t)mode;
    c->resource = UINT32_MAX;
    memcpy(c->data, &a, sizeof a);
    return 0;
}

int rmgui_draw_aa_contours_to(rmgui_target_t *t, rmgui_rect_t clip,
    const rmgui_draw_vertex_t *vertices, size_t count, rmgui_draw_fill_rule_t rule,
    rmgui_color_t color, rmgui_draw_mode_t mode,
    rmgui_draw_crossing_t *crossings, size_t capacity)
{
    return rmgui__draw_aa_contours_to_op(t, clip, vertices, count, rule, color,
        mode, crossings, capacity, RMGUI_CMD_PATH_FILL);
}

size_t rmgui__target_contours_scratch(const rmgui_draw_command_t *c)
{
    rmgui_target_contour_args_t a;
    memcpy(&a, c->data, sizeof a);
    size_t padding = _Alignof(rmgui_draw_crossing_t) - 1;
    if (a.count > (SIZE_MAX - padding) / sizeof(rmgui_draw_crossing_t))
        return SIZE_MAX;
    return a.count == 0 ? 0 : (size_t)a.count * sizeof(rmgui_draw_crossing_t) + padding;
}

int rmgui__target_contours_valid(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c)
{
    rmgui_target_contour_args_t a;
    memcpy(&a, c->data, sizeof a);
    if (c->flags > 1 || c->resource != UINT32_MAX ||
        a.count != (size_t)a.count || a.count > INT64_MAX || a.reserved != 0 ||
        (a.rule != RMGUI_DRAW_FILL_NONZERO && a.rule != RMGUI_DRAW_FILL_EVEN_ODD) ||
        rmgui__target_contours_scratch(c) == SIZE_MAX)
        return 0;
    if (a.count == 0) return a.offset == 0;
    if (s->payload == NULL || a.offset > s->payload_bytes ||
        a.count > (s->payload_bytes - a.offset) / sizeof(rmgui_draw_vertex_t) ||
        (uintptr_t)(s->payload + a.offset) % _Alignof(rmgui_draw_vertex_t) != 0)
        return 0;
    const rmgui_draw_vertex_t *v = (const void *)(s->payload + a.offset);
    return v[0].move != 0;
}

int rmgui__target_contours_replay(const rmgui_draw_stream_t *s,
    const rmgui_draw_command_t *c, rmgui_fb_t *dst, void *scratch, size_t capacity)
{
    rmgui_target_contour_args_t a;
    memcpy(&a, c->data, sizeof a);
    rmgui_draw_crossing_t *crossings = NULL;
    const rmgui_draw_vertex_t *vertices = NULL;
    if (a.count != 0) {
        size_t alignment = _Alignof(rmgui_draw_crossing_t);
        size_t padding = (alignment - (uintptr_t)scratch % alignment) % alignment;
        if (scratch == NULL || padding > capacity ||
            a.count > (capacity - padding) / sizeof *crossings)
            return -1;
        crossings = (void *)((unsigned char *)scratch + padding);
        vertices = (const void *)(s->payload + a.offset);
    }
    return rmgui_draw_aa_contours(dst, c->clip, vertices, (size_t)a.count,
        (rmgui_draw_fill_rule_t)a.rule, a.color, (rmgui_draw_mode_t)c->flags,
        crossings, (size_t)a.count);
}
