# Motion and property animation

## Element motion

Element motion recipes are exposed read-only as
`rmgui_element_motion_recipes[RMGUI_ELEMENT_MOTION_RECIPE_COUNT]`, ordered
hover, press, lift, attention, refusal, sway. The maps, waves, envelope ease
and sway constants are the data evaluated by the built-ins; scale and colour
endpoints still come from the current resolved style. Spring maps divide
the raw Q16 position by 16 before mixing, preserving overshoot and the
spring's rest threshold. `rmgui_motion_wave` rounds the amplitude/wave mix
before the decay mix, in the amplitude's units (whole device pixels for
element shakes); replacing it with one Q16 product changes the result.
Retiming preserves envelope fraction, not wave phase. Motion state remains
caller-owned and allocation-free; recipe data has static lifetime.

## Tracks

`tracks` provides caller-owned Q16 property animation: tweens, springs, borrowed
keyframes, decaying noise, staged sine/noise envelopes, trigger tables,
sequence/parallel groups and centre/edge stagger. Channels cover layer
transforms, tint, glow/shadow and corner radius; IDs from `RMGUI_TRACK_USER`
animate any host property. Mixing follows play order with override, saturating
add or Q16 multiply. `rmgui_tracks_layer` maps the built-in channels into
ordinary layer values without painting or allocating. `RMGUI_TRACK_WAVE`
uses `spec.wave` period/cell and `spec.ease` decay, with independently rounded
amplitude and envelope mixes, shared with the element attention/refusal recipes.
Track slots and polled completion/emitter requests use caller-sized arrays.
Drain `event_count` after consuming requests; a full queue refuses the whole
advance without mutation. Held slots must be cleared before reuse. Hosts
advance milliseconds, set pause/time scale, seek, or retarget to a
velocity-preserving spring. Durations/delays are uint32 milliseconds; values
are signed Q16 (roughly ±32768), with no library-imposed pool bound.
Game-feel presets are ordinary `rmgui_track_feel_recipe_t` authoring data:
`rmgui_tracks_feel_recipe` borrows a static template, and `rmgui_tracks_feel`
fills its dynamic channel/endpoints/duration using the same data. Copy and edit
either form; playback has no knowledge of preset names. Flash/pop divide the
duration by two and yoyo; punch computes a saturated velocity kick and returns
to its starting value. `rmgui_tracks_finish` provides reduced motion: call after
play and when preference changes, instead of advancing. It atomically queues
completion events, snaps springs to target, zeros shakes/waves, and evaluates
other endpoints, preserving finite yoyo direction; infinite loops finish their
first cycle. It ignores pause and respects hold; event-capacity refusal changes
nothing. Drain the event queue before finishing another group.

`tracks_style` leaves animation independent of codecs and class vocabulary.
`rmgui_track_property_t` maps four arbitrary channel IDs to a scalar or normalized
RGBA. `rmgui_tracks_style_field` projects into any schema row, resolves and
unlinks references, floors scalar Q16, checks row bounds, and rounds/clamps
colour channels to bytes; cross-field validation remains separate.
`rmgui_tracks_ext_property` projects into one resolved extension property,
validating INT/LENGTH/ENUM bounds against its descriptor. Supply the resolution's
scale (1..400); LENGTH channels use device pixels. Neither function allocates,
paints or changes registry descriptors. Numeric bases must fit -32768..32767;
invalid pointers, rows, properties, scales or values return -1 unchanged.
Use a fresh paint snapshot/resolved copy to avoid editing authored application
state, and reproject after stepping, seeking or finishing tracks. The Motion
tracks page lists all ten feel templates and six element
recipes, compares named and data evaluations with scrub/play controls, edits
custom keyframes live, and applies them to both a schema and extension radius.
