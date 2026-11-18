/* Caller-owned deterministic property tracks. No allocation, clock or callbacks. */
#ifndef RMGUI_TRACKS_H
#define RMGUI_TRACKS_H
#include <stddef.h>
#include <stdint.h>
#include "motion.h"
#include "particle.h"
#include "layer.h"

/* Scalar Q16 channels. Colours use four independent components in [0, ONE].
 * Rotation and sweep use turns; distances use pixels. User ids start at USER. */
typedef enum {
    RMGUI_TRACK_OFFSET_X, RMGUI_TRACK_OFFSET_Y,
    RMGUI_TRACK_SCALE_X, RMGUI_TRACK_SCALE_Y, RMGUI_TRACK_ROTATION,
    RMGUI_TRACK_OPACITY, RMGUI_TRACK_TINT_R, RMGUI_TRACK_TINT_G,
    RMGUI_TRACK_TINT_B, RMGUI_TRACK_TINT_A,
    RMGUI_TRACK_GLOW_BLUR, RMGUI_TRACK_GLOW_X, RMGUI_TRACK_GLOW_Y,
    RMGUI_TRACK_GLOW_R, RMGUI_TRACK_GLOW_G, RMGUI_TRACK_GLOW_B, RMGUI_TRACK_GLOW_A,
    RMGUI_TRACK_SHADOW_BLUR, RMGUI_TRACK_SHADOW_X, RMGUI_TRACK_SHADOW_Y,
    RMGUI_TRACK_SHADOW_R, RMGUI_TRACK_SHADOW_G, RMGUI_TRACK_SHADOW_B, RMGUI_TRACK_SHADOW_A,
    RMGUI_TRACK_RADIUS_TOP_LEFT, RMGUI_TRACK_RADIUS_TOP_RIGHT,
    RMGUI_TRACK_RADIUS_BOTTOM_RIGHT, RMGUI_TRACK_RADIUS_BOTTOM_LEFT,
    RMGUI_TRACK_USER = 256
} rmgui_track_channel_t;
/* Built-in ids; hosts may also use any uint32 id. */
typedef enum {
    RMGUI_TRACK_HOVER_ENTER, RMGUI_TRACK_HOVER_LEAVE, RMGUI_TRACK_PRESS,
    RMGUI_TRACK_RELEASE, RMGUI_TRACK_FOCUS, RMGUI_TRACK_APPEAR,
    RMGUI_TRACK_DISAPPEAR, RMGUI_TRACK_VALUE_CHANGED, RMGUI_TRACK_IMPACT,
    RMGUI_TRACK_REFUSE, RMGUI_TRACK_REWARD, RMGUI_TRACK_LEVEL_UP
} rmgui_track_trigger_t;
/* Blend in play order: override replaces, add saturates, multiply is Q16. */
typedef enum { RMGUI_TRACK_OVERRIDE, RMGUI_TRACK_ADD, RMGUI_TRACK_MULTIPLY } rmgui_track_blend_t;
/* Spring integrates at 1 ms; shake is decaying seeded smooth noise. */
typedef enum { RMGUI_TRACK_TWEEN, RMGUI_TRACK_SPRING, RMGUI_TRACK_KEYFRAMES,
               RMGUI_TRACK_SHAKE, RMGUI_TRACK_WAVE } rmgui_track_kind_t;
/* A key at time_ms; ease belongs to the segment ending at this key.
 * Keys begin at zero, end at duration, and have strictly increasing times. */
typedef struct {
    uint32_t time_ms;
    int32_t value_q16;
    rmgui_motion_ease_t ease;
} rmgui_track_key_t;
/* Immutable borrowed recipe. duration_ms > 0. repeat counts extra cycles;
 * UINT32_MAX repeats forever. Yoyo reverses alternate cycles. Hold retains
 * the final value until clear. Spring constants must both be nonzero.
 * Shake: from is amplitude, to is noise frequency in Q16 cycles/second.
 * A non-NULL burst produces an emission request at completion, never emits.
 * Wave: from is amplitude in channel units, wave describes the period/cell,
 * to is unused. Uses live ease as a decay envelope, with independently rounded
 * mixes. Unlike SHAKE's squared linear decay, WAVE matches authored element
 * sine/refusal envelopes exactly, even when amplitude is an integer pixel.
 * All borrowed keys, emitter and palette must outlive the running track. */
typedef struct {
    uint32_t channel, event_id, delay_ms, duration_ms, repeat;
    rmgui_track_kind_t kind;
    rmgui_track_blend_t blend;
    rmgui_motion_ease_t ease;
    int32_t from_q16, to_q16, velocity_q16;
    uint16_t stiffness, damping;
    uint8_t yoyo, hold;
    uint32_t seed;
    rmgui_motion_wave_t wave;
    const rmgui_track_key_t *keys;
    size_t key_count;
    const rmgui_particle_emitter_t *burst;
    size_t burst_count;
} rmgui_track_spec_t;
/* Caller-owned slot. Initialise only through init/play. Read value (Q16)
 * and velocity (Q16 units/second); write paused to pause/resume this slot.
 * Other fields are private. Determinism excludes pointer/padding bytes. */
typedef struct {
    rmgui_track_spec_t spec;
    rmgui_motion_spring_t spring, spring_origin;
    uint64_t age_ms, order;
    uint32_t fraction_q16;
    int32_t value_q16, velocity_q16;
    uint8_t occupied, completed, paused;
} rmgui_track_t;
/* Polled completion, also a particle emission hook. slot identifies the
 * completed track; event_id comes from its recipe. No callback reentry. */
typedef struct {
    size_t slot;
    uint32_t event_id;
    const rmgui_particle_emitter_t *burst;
    size_t burst_count;
} rmgui_track_event_t;
/* Caller-owned arrays, disjoint from this pool and borrowed recipes, with
 * byte extents <= SIZE_MAX. Serialise access to each pool; distinct pools
 * share no mutable state. Hosts write paused and time_scale_q16 (zero is
 * stopped, ONE normal speed), and reset event_count to zero after polling.
 * Other fields are private. Completed held slots remain occupied until
 * clear; an unheld completion frees its slot after queueing its event. */
typedef struct {
    rmgui_track_t *slots;
    size_t capacity;
    rmgui_track_event_t *events;
    size_t event_capacity, event_count;
    uint64_t next_order;
    uint32_t time_scale_q16;
    uint8_t paused;
} rmgui_tracks_t;
/* Composition assigns relative delays without mutating borrowed recipes. */
typedef enum { RMGUI_TRACK_PARALLEL, RMGUI_TRACK_SEQUENCE } rmgui_track_group_t;
/* Stagger uses item index, reverse index or distance from the centre.
 * For an even count the two centre items both have delay zero. */
typedef enum { RMGUI_TRACK_FROM_FIRST, RMGUI_TRACK_FROM_LAST, RMGUI_TRACK_FROM_CENTRE } rmgui_track_origin_t;
/* A host/style trigger maps an id to a borrowed track set. */
typedef struct {
    uint32_t trigger;
    const rmgui_track_spec_t *specs;
    size_t count;
    rmgui_track_group_t group;
} rmgui_track_binding_t;

/* Returns 0 or -1 (NULL, invalid storage extent); failure changes nothing.
 * Zero capacities are valid with non-NULL storage. Clears slots and events. */
int rmgui_tracks_init(rmgui_tracks_t *tracks, rmgui_track_t *slots, size_t capacity,
                      rmgui_track_event_t *events, size_t event_capacity);
/* Plays a whole group atomically, lowest free slots first. Optional disjoint
 * handles receives count slot indexes, valid until clear/unheld completion.
 * -1 on malformed recipes, capacity, timing or uint64 play-order exhaustion;
 * every output is unchanged. Infinite repeats cannot be sequenced. */
int rmgui_tracks_play(rmgui_tracks_t *tracks, const rmgui_track_spec_t *specs,
                      size_t count, rmgui_track_group_t group, size_t *handles);
/* Plays the first matching binding; -1 for NULL, missing id or play refusal. */
int rmgui_tracks_trigger(rmgui_tracks_t *tracks, const rmgui_track_binding_t *bindings,
                         size_t count, uint32_t trigger);
/* Advances by dt_ms at nonnegative Q16 time_scale. Pool pause stops time.
 * Event capacity is preflighted: -1 leaves the entire pool unchanged.
 * Time is saturated at UINT64_MAX. Returns 0 on success. */
int rmgui_tracks_step(rmgui_tracks_t *tracks, uint16_t dt_ms);
/* Returns a mixed channel starting at base, in chronological play order.
 * Delayed, non-held completed and cleared tracks do not contribute.
 * NULL returns base. Saturating arithmetic is target-independent. */
int32_t rmgui_tracks_value(const rmgui_tracks_t *tracks, uint32_t channel, int32_t base_q16);
/* Retarget converts a live slot to a spring from its exact current value
 * and velocity; preserves velocity even for interrupted tweens. Reuses
 * its constants, or stiffness 180/damping 20. Removes repeats/delay/yoyo.
 * -1 on NULL, invalid slot or zero duration; otherwise 0. */
int rmgui_tracks_retarget(rmgui_tracks_t *tracks, size_t slot, int32_t target_q16, uint32_t duration_ms);
/* Replays a slot from its start at absolute age without emitting events.
 * O(age) for spring; other kinds O(key_count). Retarget sets a new origin.
 * -1 for NULL/invalid slot; otherwise 0. */
int rmgui_tracks_seek(rmgui_tracks_t *tracks, size_t slot, uint32_t age_ms);
/* Clears one occupied slot, freeing capacity. -1 on NULL/invalid slot. */
int rmgui_tracks_clear(rmgui_tracks_t *tracks, size_t slot);
/* Finish every live slot, including paused and infinite tracks, for reduced
 * motion. Springs snap exactly to target; shakes snap to zero; other kinds
 * use their final key/endpoint (finite yoyo preserves its final direction;
 * infinite loops use the first cycle's endpoint). Queues one completion per
 * live slot and applies hold as normal. -1 for NULL/invalid pool or insufficient
 * event capacity, leaving all storage unchanged; otherwise 0. Hosts call this
 * after play and when reduced-motion preference changes, instead of stepping. */
int rmgui_tracks_finish(rmgui_tracks_t *tracks);
/* Computes delay; -1 for NULL, invalid index/origin, or uint32 overflow.
 * Failure leaves *delay_ms unchanged. */
int rmgui_tracks_stagger(size_t index, size_t count, uint32_t step_ms,
                         rmgui_track_origin_t origin, uint32_t *delay_ms);
/* Maps built-in channels onto caller-provided base layer/shadow/glow/tint.
 * Distances round down to pixels, colours/opacity clamp to [0,255]; scales
 * clamp to at least 1/65536 and each corner radius to at least zero. Radius
 * channels apply independently to both shadow and glow, retaining each base.
 * Every pointer is required; -1 for NULL with all outputs unchanged,
 * otherwise 0. Does not paint or allocate. */
int rmgui_tracks_layer(const rmgui_tracks_t *tracks, rmgui_layer_transform_t *transform,
                       rmgui_layer_shadow_t *shadow, rmgui_layer_shadow_t *glow,
                       rmgui_color_t *tint);

/* Game-feel recipes are ordinary editable track specs. Flash/pop use
 * yoyo easing; punch uses a spring kick; the rest use easing/noise. */
typedef enum {
    RMGUI_TRACK_FEEL_SHAKE, RMGUI_TRACK_FEEL_FLASH, RMGUI_TRACK_FEEL_PUNCH,
    RMGUI_TRACK_FEEL_TICKER, RMGUI_TRACK_FEEL_FLOAT_RISE,
    RMGUI_TRACK_FEEL_FLOAT_FADE, RMGUI_TRACK_FEEL_FLOAT_POP,
    RMGUI_TRACK_FEEL_COOLDOWN, RMGUI_TRACK_FEEL_LAG, RMGUI_TRACK_FEEL_COMBO
} rmgui_track_feel_t;
/* Read-only example authoring data. spec contains the invariant track fields;
 * duration_divisor and delay_divisor scale the supplied duration (zero delay
 * divisor means no delay). velocity_factor multiplies to-from with saturation;
 * return_to_from uses from as the spring target. These are ordinary host-
 * editable inputs, not an additional playback engine. */
typedef struct {
    rmgui_track_spec_t spec;
    uint16_t duration_divisor, delay_divisor, velocity_factor;
    uint8_t return_to_from;
} rmgui_track_feel_recipe_t;
/* Borrow the static recipe for feel; NULL for an invalid feel. */
const rmgui_track_feel_recipe_t *rmgui_tracks_feel_recipe(rmgui_track_feel_t feel);
/* Fills one recipe, no playback. from/to use channel Q16 units; for shake
 * to is frequency. Ticker values are Q16 integers (+-32768). -1 on NULL,
 * invalid kind, duration zero, or flash/pop duration < 2, unchanged output.
 * Flash/pop use two cycles of floor(duration_ms / 2) milliseconds. */
int rmgui_tracks_feel(rmgui_track_spec_t *out, rmgui_track_feel_t feel,
                      uint32_t channel, int32_t from_q16, int32_t to_q16,
                      uint32_t duration_ms);
/* Integer ticker value (floor toward -infinity); digit_roll receives the
 * positive fractional Q16 remainder, usable as a vertical digit offset.
 * NULL digit_roll is allowed. No locale or formatting is imposed. */
int32_t rmgui_tracks_number(int32_t value_q16, int32_t *digit_roll_q16);
#endif
