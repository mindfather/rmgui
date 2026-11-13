/* Exact stepped line-rectangle spans against the original half-plane
 * solver, including round-cap hulls, sample ties and clipping. */
#include "../rmgui/core/draw_math.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static uint32_t random_state = 0x9135a72bu;

static uint32_t next_value(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

static int64_t coordinate(int limit)
{
    return (int64_t)(next_value() % (uint32_t)(2 * limit + 1)) - limit;
}

static int64_t rounded_div(int64_t n, int64_t d)
{
    return n >= 0 ? (n + d / 2) / d : -((-n + d / 2) / d);
}

int main(int argc, char **argv)
{
    int digest = argc == 2 && strcmp(argv[1], "--digest") == 0;
    uint32_t hash = 2166136261u;
    if (argc != 1 && !digest)
        return 2;
    for (int trial = 0; trial < 8192; ++trial) {
        int limit = trial % 4 == 0 ? 8388608 : 16384;
        int64_t fx = coordinate(limit), fy = coordinate(limit);
        int64_t tx = coordinate(limit), ty = coordinate(limit);
        if (trial % 8 == 0)
            tx = fx;
        if (trial % 8 == 1)
            ty = fy;
        if (trial % 8 == 2)
            tx = fx + 1;
        if (trial % 8 == 3)
            ty = fy + 1;
        if (fx == tx && fy == ty)
            ++ty;
        int64_t h = 1 + next_value() % (trial % 4 == 0 ? 4194304u : 1024u);
        int64_t ex = tx - fx, ey = ty - fy;
        while ((ex < 0 ? -ex : ex) < ((int64_t)1 << 23) &&
               (ey < 0 ? -ey : ey) < ((int64_t)1 << 23)) {
            ex *= 2;
            ey *= 2;
        }
        int64_t length = isqrt_bounded((ex * ex + ey * ey) * 4096, INT_MAX);
        int64_t nx = rounded_div(-ey * h * 64, length);
        int64_t ny = rounded_div(ex * h * 64, length);
        const int64_t vertices[4][2] = {
            {fx + nx, fy + ny}, {tx + nx, ty + ny},
            {tx - nx, ty - ny}, {fx - nx, fy - ny}};
        cover_polygon_t polygon = {NULL, vertices, 4, 0};
        polygon.orient = cover_polygon_orient(&polygon);
        if (polygon.orient == 0)
            continue;
        int64_t left = fx < tx ? fx : tx, right = fx > tx ? fx : tx;
        int64_t top = fy < ty ? fy : ty, bottom = fy > ty ? fy : ty;
        left -= h;
        right += h;
        top -= h;
        bottom += h;
        int64_t first = floor_div(left, COVER_STEP);
        int64_t last = floor_div(right, COVER_STEP) + 1;
        int64_t y = floor_div(top, 256);
        if (trial % 3 == 1)
            y = floor_div(bottom, 256) - 3;
        if (trial % 3 == 2)
            y += next_value() % (uint32_t)(floor_div(bottom - top, 256) + 1);
        int64_t clip0 = first + next_value() % (uint32_t)(last - first);
        int64_t clip1 = clip0 + next_value() % (uint32_t)(last - clip0 + 1);
        cover_quad_step_t state;
        cover_quad_step_begin(&state, &polygon, y, first, last);
        for (int row = 0; row < 8; ++row, ++y) {
            cover_spans_t generic, stepped, disc;
            cover_polygon_spans(&generic, &polygon, y, first, last);
            cover_quad_step_spans(&state, &stepped, first, last);
            if ((trial / 8) % 2 != 0) {
                cover_disc_spans(&disc, fx, fy, h, y, first, last);
                cover_spans_hull(&generic, &disc);
                cover_spans_hull(&stepped, &disc);
                cover_disc_spans(&disc, tx, ty, h, y, first, last);
                cover_spans_hull(&generic, &disc);
                cover_spans_hull(&stepped, &disc);
            }
            int axis_box = (trial / 8) % 2 == 0 && (fx == tx || fy == ty);
            if (axis_box) {
                int64_t ax = vertices[0][0], bx = vertices[2][0];
                int64_t ay = vertices[0][1], by = vertices[2][1];
                cover_box_spans(&disc, ax < bx ? ax : bx, ax > bx ? ax : bx,
                                 ay < by ? ay : by, ay > by ? ay : by,
                                 y, clip0, clip1);
            }
            cover_spans_clamp(&generic, clip0, clip1);
            cover_spans_clamp(&stepped, clip0, clip1);
            for (int j = 0; j < COVER_SUB; ++j) {
                int a = generic.lo[j] < generic.hi[j];
                int b = stepped.lo[j] < stepped.hi[j];
                if (a != b || (a && (generic.lo[j] != stepped.lo[j] ||
                                    generic.hi[j] != stepped.hi[j]))) {
                    fprintf(stderr, "draw_aa_spans: mismatch trial=%d row=%d sample=%d\n",
                            trial, row, j);
                    return 1;
                }
                if (axis_box && (a != (disc.lo[j] < disc.hi[j]) ||
                    (a && (generic.lo[j] != disc.lo[j] || generic.hi[j] != disc.hi[j])))) {
                    fprintf(stderr, "draw_aa_spans: axis box mismatch trial=%d\n", trial);
                    return 1;
                }
                hash = (hash ^ (uint32_t)(a ? generic.lo[j] : 0)) * 16777619u;
                hash = (hash ^ (uint32_t)(a ? generic.hi[j] : 0)) * 16777619u;
            }
        }
    }
    if (digest)
        printf("digest=%08x\n", hash);
    else
        puts("draw_aa_spans: PASS (8192 rectangles, 8 rows, both caps)");
    return 0;
}
