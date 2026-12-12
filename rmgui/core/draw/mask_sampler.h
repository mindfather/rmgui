#ifndef RMGUI_MASK_SAMPLER_H
#define RMGUI_MASK_SAMPLER_H

#include <stdint.h>

/* A clipped axis of the floor(i * src_len / dst_len) map. The ratios are
 * positive int extents; the index and remainder are the quotient and
 * remainder at the current destination position. */
typedef struct {
    unsigned index, remainder;
    unsigned step, step_remainder, divisor;
} mask_axis_t;

/* Return the current index and advance one pixel without dividing. An
 * integral ratio (including the unscaled case) takes just its whole step. */
static inline unsigned mask_axis_next(mask_axis_t *axis)
{
    unsigned index = axis->index;
    axis->index += axis->step;
    if (axis->step_remainder != 0) {
        unsigned remainder = axis->remainder + axis->step_remainder;
        if (remainder >= axis->divisor) {
            remainder -= axis->divisor;
            ++axis->index;
        }
        axis->remainder = remainder;
    }
    return index;
}

/* Skip between visible runs without iterating over the gap. The cursor
 * may reach, but must not pass, the one-past-end destination position. */
static inline void mask_axis_skip(mask_axis_t *axis, unsigned count)
{
    if (count == 1) {
        mask_axis_next(axis);
    } else if (count != 0) {
        axis->index += count * axis->step;
        if (axis->step_remainder != 0) {
            uint64_t remainder = (uint64_t)count * axis->step_remainder + axis->remainder;
            axis->index += (unsigned)(remainder / axis->divisor);
            axis->remainder = (unsigned)(remainder % axis->divisor);
        }
    }
}

/* Start at a clipped position: 0 <= start < dst_len. Callers subtract
 * the original destination origin in wide arithmetic before starting. */
static inline mask_axis_t mask_axis_start(int src_len, int dst_len, int64_t start)
{
    if (src_len == dst_len)
        return (mask_axis_t){.index = (unsigned)start, .step = 1};
    unsigned divisor = (unsigned)dst_len;
    mask_axis_t axis = {.step = (unsigned)src_len / divisor,
                        .step_remainder = (unsigned)src_len % divisor,
                        .divisor = divisor};
    mask_axis_skip(&axis, (unsigned)start);
    return axis;
}

#endif
