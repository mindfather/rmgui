/* element_motion.h — one element's authored interaction motion: hover glow,
 * press pop, drag lift, attention shake and refusal shake, as a class's
 * resolved style record (rmgui_style_motion_resolved_t) describes them.
 *
 * Protocol: the host reports the levels it holds (hover, press, lift) and
 * fires one-shot triggers (shake, refuse), advances the state by clock dt
 * with rmgui_element_motion_step, and reads a paint-only layer transform and
 * shadow with rmgui_element_motion_visual to paint the element through
 * layer.h. The visual is a pure integer function of (resolved style, levels
 * and triggers, dt sequence): no clock, no allocation, no global state, the
 * same bytes on every target. The state is caller-owned and has no
 * resources; dropping it needs no call.
 *
 * Levels drive damped springs (motion.h) from progress 0 toward 1 while
 * held and back to 0 once released; springy constants overshoot both ways.
 * Shakes are horizontal whole-pixel offsets, so a shake alone keeps the
 * layer on its direct (unallocated, byte-identical) path. A style whose
 * pop and lift scales are 100% and whose shake amplitudes and glow/shadow
 * colours are zero yields no visual for any input. */
#ifndef RMGUI_ELEMENT_MOTION_H
#define RMGUI_ELEMENT_MOTION_H

#include <stdint.h>

#include "layer.h"
#include "motion.h"
#include "style.h"

/* Level: the pointer is over the element (drives the hover glow). */
#define RMGUI_ELEMENT_MOTION_HOVER 0x1u
/* Level: a primary press is held on the element (drives the press pop). */
#define RMGUI_ELEMENT_MOTION_PRESSED 0x2u
/* Level: the element is being dragged (drives the lift scale and shadow). */
#define RMGUI_ELEMENT_MOTION_LIFTED 0x4u

/*
 * One element's motion state. Members are private: the host reads and
 * writes it only through the functions below, and may copy it by value.
 */
typedef struct {
    rmgui_motion_spring_t hover, press, lift; /* progress on a scaled target */
    rmgui_motion_tween_t shake, refusal;      /* elapsed since the trigger */
    uint32_t refusal_seed;
    unsigned levels;
} rmgui_element_motion_t;

/*
 * Puts *m at rest: no level held, every spring at 0 with style's spring
 * constants, no shake running. Constants outside the range
 * rmgui_motion_spring_init accepts are clamped into it. NULL m or style:
 * no-op.
 */
void rmgui_element_motion_init(rmgui_element_motion_t *m,
                               const rmgui_style_motion_resolved_t *style);

/*
 * Holds exactly `levels` (a bitwise OR of the RMGUI_ELEMENT_MOTION_ level
 * flags; other bits are ignored): each held level's spring heads to full
 * progress, each released one back to 0. Sets spring targets only; never
 * starts a shake. NULL m: no-op.
 */
void rmgui_element_motion_set_levels(rmgui_element_motion_t *m, unsigned levels);

/*
 * Starts the attention shake from its beginning (restarting one already
 * running): a sine wave of 72 ms period and press_shake_amplitude_px device
 * px, decaying to 0 as 1 - OUT_QUAD over press_shake_duration_ms. The
 * duration is read now; the amplitude is read by each visual. Only the host
 * triggers it; PRESSED never implies it. No-op when the amplitude or the
 * duration is 0, or m or style is NULL.
 */
void rmgui_element_motion_shake(rmgui_element_motion_t *m,
                                const rmgui_style_motion_resolved_t *style);

/*
 * Starts the refusal shake from its beginning (restarting one already
 * running): value noise of `seed`, one lattice cell per 36 ms, of
 * refusal_shake_amplitude_px device px, decaying to 0 as 1 - OUT_QUAD over
 * refusal_shake_duration_ms. The duration is read now; the amplitude is read
 * by each visual. No-op when the amplitude or the duration is 0, or m or
 * style is NULL.
 */
void rmgui_element_motion_refuse(rmgui_element_motion_t *m,
                                 const rmgui_style_motion_resolved_t *style,
                                 uint32_t seed);

/*
 * Advances *m by dt_ms. First re-applies style's spring constants (clamped
 * as at init) keeping each spring's position and velocity, so a live style
 * edit takes effect without a jump. Returns 1 when a spring or a shake
 * advanced, 0 otherwise (all at rest, dt 0, or m or style NULL). Stepping by
 * a then by b under one style leaves exactly the state stepping by a + b
 * leaves.
 */
int rmgui_element_motion_step(rmgui_element_motion_t *m,
                              const rmgui_style_motion_resolved_t *style,
                              uint16_t dt_ms);

/*
 * 1 when no level is held, every spring rests at 0 and no shake runs: the
 * host may then drop the state (a fresh init with the same style is
 * equivalent). 0 otherwise, or for NULL.
 */
int rmgui_element_motion_at_rest(const rmgui_element_motion_t *m);

/*
 * 1 when the next step of any dt > 0 would advance a spring or a shake, so
 * the visual may change and the host should keep waking; 0 guarantees no
 * step changes the visual until a level or trigger changes. NULL: 0.
 */
int rmgui_element_motion_moving(const rmgui_element_motion_t *m);

/* Visual flag: *t is not the identity (an offset or a scale). */
#define RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM 0x1u
/* Visual flag: *shadow casts (its color.a > 0). */
#define RMGUI_ELEMENT_MOTION_VISUAL_SHADOW 0x2u

/*
 * The paint-only visual of the element under `style`, for an element whose
 * resolved corner radius is corner_radius_px (>= 0) at UI scale
 * scale_percent (1..400; clamped into that range). Writes *t and *shadow:
 *   t:      offset_x = shake + refusal, whole device px; scale_x = scale_y =
 *           the press pop (1 to press_pop_scale_q16) times the lift (1 to
 *           lift_scale_q16), each mixed by its spring's progress, clamped to
 *           layer.h's scale range; no rotation, opacity 255, bilinear.
 *   shadow: the lift shadow when it casts (OVER, lift_shadow with alpha
 *           mixed from 0 by lift progress, lift_shadow_blur_px, dropped
 *           offset_y from 2 to 14 logical px scaled by scale_percent);
 *           otherwise the hover glow when it casts (ADD, hover_glow with
 *           alpha mixed from 0 by hover progress, hover_glow_blur_px > 0
 *           required, no offset); otherwise color.a 0. Blur is clamped to
 *           layer.h's limit at scale_percent; corner_radius is
 *           corner_radius_px.
 * Returns the RMGUI_ELEMENT_MOTION_VISUAL_ flags; 0 means paint plainly. A
 * NULL m or style writes the identity and a non-casting shadow and returns
 * 0; a NULL t or shadow writes nothing and returns 0.
 */
unsigned rmgui_element_motion_visual(const rmgui_element_motion_t *m,
                                     const rmgui_style_motion_resolved_t *style,
                                     int corner_radius_px, int scale_percent,
                                     rmgui_layer_transform_t *t,
                                     rmgui_layer_shadow_t *shadow);

#endif /* RMGUI_ELEMENT_MOTION_H */
