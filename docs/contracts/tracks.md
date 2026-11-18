# tracks.h contracts

Caller-owned deterministic property tracks. No allocation, clock or callbacks.

## `rmgui_track_channel_t`

Scalar Q16 channels. Colours use four independent components in [0, ONE].
Rotation and sweep use turns; distances use pixels. User ids start at USER.

## `rmgui_track_trigger_t`

Built-in ids; hosts may also use any uint32 id.

## `rmgui_track_blend_t`

Blend in play order: override replaces, add saturates, multiply is Q16.

## `rmgui_track_kind_t`

Spring integrates at 1 ms; shake is decaying seeded smooth noise.

## `rmgui_track_key_t`

A key at time_ms; ease belongs to the segment ending at this key.
Keys begin at zero, end at duration, and have strictly increasing times.

## `rmgui_track_spec_t`

Immutable borrowed recipe. duration_ms &gt; 0. repeat counts extra cycles;
UINT32_MAX repeats forever. Yoyo reverses alternate cycles. Hold retains
the final value until clear. Spring constants must both be nonzero.
Shake: from is amplitude, to is noise frequency in Q16 cycles/second.
A non-NULL burst produces an emission request at completion, never emits.
Wave: from is amplitude in channel units, wave describes the period/cell,
to is unused. Uses live ease as a decay envelope, with independently rounded
mixes. Unlike SHAKE's squared linear decay, WAVE matches authored element
sine/refusal envelopes exactly, even when amplitude is an integer pixel.
All borrowed keys, emitter and palette must outlive the running track.

## `rmgui_track_t`

Caller-owned slot. Initialise only through init/play. Read value (Q16)
and velocity (Q16 units/second); write paused to pause/resume this slot.
Other fields are private. Determinism excludes pointer/padding bytes.

## `rmgui_track_event_t`

Polled completion, also a particle emission hook. slot identifies the
completed track; event_id comes from its recipe. No callback reentry.

## `rmgui_tracks_t`

Caller-owned arrays, disjoint from this pool and borrowed recipes, with
byte extents &lt;= SIZE_MAX. Serialise access to each pool; distinct pools
share no mutable state. Hosts write paused and time_scale_q16 (zero is
stopped, ONE normal speed), and reset event_count to zero after polling.
Other fields are private. Completed held slots remain occupied until
clear; an unheld completion frees its slot after queueing its event.

## `rmgui_track_group_t`

Composition assigns relative delays without mutating borrowed recipes.

## `rmgui_track_origin_t`

Stagger uses item index, reverse index or distance from the centre.
For an even count the two centre items both have delay zero.

## `rmgui_track_binding_t`

A host/style trigger maps an id to a borrowed track set.

## `rmgui_tracks_init`

Returns 0 or -1 (NULL, invalid storage extent); failure changes nothing.
Zero capacities are valid with non-NULL storage. Clears slots and events.

## `rmgui_tracks_play`

Plays a whole group atomically, lowest free slots first. Optional disjoint
handles receives count slot indexes, valid until clear/unheld completion.
-1 on malformed recipes, capacity, timing or uint64 play-order exhaustion;
every output is unchanged. Infinite repeats cannot be sequenced.

## `rmgui_tracks_trigger`

Plays the first matching binding; -1 for NULL, missing id or play refusal.

## `rmgui_tracks_step`

Advances by dt_ms at nonnegative Q16 time_scale. Pool pause stops time.
Event capacity is preflighted: -1 leaves the entire pool unchanged.
Time is saturated at UINT64_MAX. Returns 0 on success.

## `rmgui_tracks_value`

Returns a mixed channel starting at base, in chronological play order.
Delayed, non-held completed and cleared tracks do not contribute.
NULL returns base. Saturating arithmetic is target-independent.

## `rmgui_tracks_retarget`

Retarget converts a live slot to a spring from its exact current value
and velocity; preserves velocity even for interrupted tweens. Reuses
its constants, or stiffness 180/damping 20. Removes repeats/delay/yoyo.
-1 on NULL, invalid slot or zero duration; otherwise 0.

## `rmgui_tracks_seek`

Replays a slot from its start at absolute age without emitting events.
O(age) for spring; other kinds O(key_count). Retarget sets a new origin.
-1 for NULL/invalid slot; otherwise 0.

## `rmgui_tracks_clear`

Clears one occupied slot, freeing capacity. -1 on NULL/invalid slot.

## `rmgui_tracks_finish`

Finish every live slot, including paused and infinite tracks, for reduced
motion. Springs snap exactly to target; shakes snap to zero; other kinds
use their final key/endpoint (finite yoyo preserves its final direction;
infinite loops use the first cycle's endpoint). Queues one completion per
live slot and applies hold as normal. -1 for NULL/invalid pool or insufficient
event capacity, leaving all storage unchanged; otherwise 0. Hosts call this
after play and when reduced-motion preference changes, instead of stepping.

## `rmgui_tracks_stagger`

Computes delay; -1 for NULL, invalid index/origin, or uint32 overflow.
Failure leaves *delay_ms unchanged.

## `rmgui_tracks_layer`

Maps built-in channels onto caller-provided base layer/shadow/glow/tint.
Distances round down to pixels, colours/opacity clamp to [0,255]; scales
clamp to at least 1/65536 and each corner radius to at least zero. Radius
channels apply independently to both shadow and glow, retaining each base.
Every pointer is required; -1 for NULL with all outputs unchanged,
otherwise 0. Does not paint or allocate.

## `rmgui_track_feel_t`

Game-feel recipes are ordinary editable track specs. Flash/pop use
yoyo easing; punch uses a spring kick; the rest use easing/noise.

## `rmgui_track_feel_recipe_t`

Read-only example authoring data. spec contains the invariant track fields;
duration_divisor and delay_divisor scale the supplied duration (zero delay
divisor means no delay). velocity_factor multiplies to-from with saturation;
return_to_from uses from as the spring target. These are ordinary host-
editable inputs, not an additional playback engine.

## `rmgui_tracks_feel_recipe`

Borrow the static recipe for feel; NULL for an invalid feel.

## `rmgui_tracks_feel`

Fills one recipe, no playback. from/to use channel Q16 units; for shake
to is frequency. Ticker values are Q16 integers (+-32768). -1 on NULL,
invalid kind, duration zero, or flash/pop duration &lt; 2, unchanged output.
Flash/pop use two cycles of floor(duration_ms / 2) milliseconds.

## `rmgui_tracks_number`

Integer ticker value (floor toward -infinity); digit_roll receives the
positive fractional Q16 remainder, usable as a vertical digit offset.
NULL digit_roll is allowed. No locale or formatting is imposed.
