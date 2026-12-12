# native_gpu.h contracts

Rounded native output uses fractional anti-aliasing, independently of the
integer-coverage CPU renderer and exact command replay. Native rounded
acceptance compares independent AA geometry while retaining exact clipping.

## `rmgui_native_result_t`

Failures submit no consuming draws; prepare validates the complete stream
before uploads or offscreen passes. REFUSED identifies an unsupported op.

## `rmgui_native_capacity_t`

Fixed storage that prevented prepare from completing; NONE for other errors.

## `rmgui_native_status_t`

Last prepare result and used attempt counters, retained through cancel/consume
until the next prepare. opcode/command_index identify a stream-local command,
including child streams, or RMGUI_CMD_COUNT/SIZE_MAX when none is associated.
Resource failures identify the first command using that resource when known.
images excludes the white texture and atlas; upload_bytes counts used texture
upload staging, not instance/polygon uploads or committed frame statistics.

## `rmgui_native_readback_fn`

Host readback runs outside passes after GPU capture. region uses top-left
image coordinates, pixels is renderer-owned writable RGBA8 staging with stride
bytes per row, not the caller's capture framebuffer.
Return OK only after pixels are complete; this callback may synchronize the
GPU and stall. It must not commit, allocate renderer storage or retain pointers.

## `rmgui_native_pool_t`

One pool tier: count slots of width x height texels.

## `rmgui_native_storage_desc_t`

Fixed create-time storage. instances/resources/upload_bytes bound command,
resource-map and upload/rollback staging capacity; image_resources is zero
for resources or a positive value no greater than resources.
Pool lists are borrowed during create. Image and surface pools default to
image_resources slots of resource extent; mask pools default to empty,
expanding coverage into image slots. Each source uses the least-area fitting
slot. Equal extent/hash/bytes reuse committed residency; misses replace an
empty or least-recently-used fitting slot. Sources upload only their extent.
The R8 glyph atlas has transparent one-texel gutters. root_width/height
default to resource extent when both are zero. All frame storage is fixed;
prepare and consume allocate nothing. Host sg pools must cover all live
renderer resources and any other host-owned resources.

## `rmgui_native_storage_desc_t.retained_surface_slots`

Maximum retained child/shadow surfaces. Must not exceed the number of declared
surface slots. Zero disables the cache. Entries use existing surface-pool slots
and are evicted least-recently-used first. Scratch claims may evict retained
contents; retention never adds capacity.

A child containing just an opaque full-surface fill can instead be sampled as
a constant by an affine layer. This needs no retained slot, counts as layer
reuse and preserves the transparent border for filtering. Child streams read
as images still require a surface.

## `rmgui_native_storage_desc_t.gradient_ramp_rows`

Physical 1024-texel gradient ramp rows; 0 keeps the parameter-derived
legacy bound. Positive values cap that bound, not parameter capacity.
Too many distinct ramps in one frame return STORAGE_EXHAUSTED.

## `rmgui_native_external_binding_t`

Borrowed sampled RGBA8 image replacing CPU upload for one pinned framebuffer
identity. Extents must match source and image; view must sample that image's
base mip and sole slice. v_up selects bottom-up storage. Host keeps source,
pixels, image, view and table immutable/alive until consume/cancel; the renderer
never destroys these handles. SRGB8A8 is not accepted (sampling decodes it).

## `rmgui_native_t`

Independent float GPU renderer. All calls run on the host sg thread; create,
prepare, cancel and release run outside passes. Release before sg_shutdown.

## `rmgui_native_alpha_t`

Encoded-space source representation; RGBA8 sampling never enables sRGB decode.
Straight sources preserve hidden RGB for nearest copy; filtered compositing
requires premultiplied data. R8 denotes coverage, not an RGBA color.

## `rmgui_native_external_t`

Borrowed image binding, immutable through consume/cancel. source identifies a
pinned stream framebuffer; binding extents must match the source and image.
The view samples its base mip and sole slice; v_up selects bottom-up storage.
representation explicitly describes sampled bytes.

Fixed capacities, allocated at create. storage bounds residency, atlas,
upload and readback; vertices/indices bound polygon tessellation;
parameters counts float4 rows;
runs/passes/dependencies bound scheduling. All capacities must be positive.
Pool lists are borrowed only during create; no frame-time growth occurs.
By default native image paint reserves one premultiplied RGBA16F base image
per image-pool slot, a parameter texture and bounded upload scratch. Nearest
copy retains the original straight RGBA8 bytes. Isolated children use pooled
transparent premultiplied RGBA8 targets; external reductions and effects
reserve bounded surface-pool slots before submitting any GPU work.
FRAME_SHADOW and additive LAYER_SHADOW refuse clamped corner radii above
2048, where their pixel-row ownership exceeds exact float geometry.
Glow/frame shadows evaluate their declared distance falloff analytically;
layer shadows use a source-grid quadratic-B-spline mask. Explicit image
and backdrop blur use the bounded Gaussian chain. EMBOSS refuses coordinate
or extent magnitudes above 8388607 and nearest-map products above INT32_MAX
to retain exact pixel-neighbor ownership.

## `rmgui_native_desc_t`

GPU payload reservation (no driver alignment, metadata, handle pools, host
targets, external images or CPU arrays):
- atlas: atlas_width*atlas_height R8 bytes;
- image: 4-byte white texel plus 12*w*h per image slot (RGBA8 + RGBA16F);
- mask: w*h per mask slot; layer: 4*w*h per surface slot;
- geometry: 96*instances + 16*vertices + 4*indices + 16*parameters,
  the two retention budgets below, two upload_bytes staging buffers,
  image-copy staging (256-byte aligned 8*w rows for each image slot), one shared parameter texture
  of 4096*ceil(parameters/256), 8192*ramp_rows, a retained RGBA8 root
  (4*root_width*root_height), one 96-byte retained instance and six 32-byte
  corner buffers. resources/glyphs/runs/passes/dependencies add CPU storage
  only. Pool lists/defaults and root defaults are described above.
ramp_rows=min(parameters/2+1,max_image_size_2d,gradient_ramp_rows), omitting
the final bound when zero. All are eager: lazily creating ramps, retained
root, filtered image copies, parameter textures or surface targets would
require changing the allocation-free prepare contract. No such growth occurs.

## `rmgui_native_profile_t`

Optional fixed budgets for a workload. NULL reserves 96*instances bytes for
retained instances and polygon vertices, plus min(4096,4*indices) bytes for
retained indices. Explicit retained_vertex_bytes and retained_index_bytes
are multiples of four up to INT_MAX; zero disables that cache. A plan too
large for a budget still draws from transient storage. Polygon reuse needs
both buffers; instances can be retained without retaining polygons.

nearest_only removes the RGBA16F copies and their staging, leaving 4*w*h
bytes per image slot. Filtered paints of pooled RGBA sources then return
RMGUI_NATIVE_REFUSED in preflight, even outside damage. No sampler is
silently downgraded. External views and surface targets remain filterable.

## `rmgui_native_high_water_t`, `rmgui_native_high_water`

Lifetime maxima across successfully consumed frames, or zero for NULL.
Writer counts include full-stream preflight as well as actual output;
resources and image_resources count mapped entries and bound textures,
upload_bytes counts source and atlas staging. Retained byte counts describe
the space needed by eligible flat plans even with retention disabled. Use
representative cold, changing and partial frames to choose budgets. Leave
headroom for unseen frames; these are not minimum legal capacities or a
prediction of future pool shapes, atlas packing or cache churn.

## `rmgui_native_prepare_desc_t`

Device-pixel frame inputs, borrowed through consume/cancel. damage NULL means
full extent. Initial image/view is same-size single-sample encoded RGBA8;
transparent_initial explicitly permits an absent image for ordered reads.
GPU-only captures suppress CPU publication; the list is a set of recorded
capture outputs, so an output a child stream imports may be listed once per
resource entry. A GPU-only capture may copy just the texels its readers need,
or none if unused. CPU-published captures always produce the full result.
External representations are mandatory. There is no integer/exact blend or
CPU fallback mode.

## Constants

Counter-array extent follows the complete public command vocabulary.

## `rmgui_native_stats_t`

Last successfully consumed frame, except submissions/draws accumulate.
All fields are bounded counters, not runtime timers. Failed prepare/consume
and cancel preserve this record. hashed_bytes/compared_bytes saturate at
SIZE_MAX and sum byte lengths requested by this renderer's prepare/consume
transaction, including consume retries: stream guards, debug pinned
validation, glyph coverage, exact residency, plan keys, native
field/parameter/uniform caches and fusion tests. Comparisons count requested
lengths, not the prefix memcmp actually reads. Pointer-equality shortcuts
and scalar key arithmetic/tests count no bytes; release pinned checks hash
no bytes. Recorder-owned work before prepare, other renderers,
backend/driver internals and copies are excluded.
Total transient upload bytes are staging_upload_bytes (including polygon
vertices), instance_upload_bytes and index_upload_bytes added together.
Solid, rounded, glyph, HSV, two- and three-stop vertical gradient and black
frame-shadow quads can share a 48-byte format with image paint. Other
geometry and field batches use the general 96-byte format. Neither format
changes painter order or the worst-case reservation. Reusing retained
buffers contributes zero transient bytes. retained_geometry_hits counts
flat plans that reused polygon vertices and indices without uploading them.
Memory classes: atlas,image,mask,root,blur,layer,mesh,geometry;
flush reasons: blend,texture,program,pass barrier,capacity.

## `rmgui_native_stats_t.root_copies`, `rmgui_native_stats_t.capture_copies`, `rmgui_native_stats_t.copied_pixels`, `rmgui_native_stats_t.layers_rendered`, `rmgui_native_stats_t.layers_reused`

layers_reused counts each skipped child render or analytic layer-shadow
task, including identical-content sharing within the current prepare.

## `rmgui_native_create`

Allocate fixed CPU storage and backend handles outside passes. Positive,
overflow-safe capacities required. Failure leaves *out unchanged.

## `rmgui_native_storage_bytes`

Pure, allocation-free GPU payload sizing; does not require sg_setup.
max_image_size_2d is the backend limit (at least 1024). Uses the same validated
layout as create and committed gpu_bytes. Failure leaves out_bytes unchanged.
Classes match stats; unused surfaces are layer, retained field root is geometry.
Consume may reclassify surface bytes as root/blur without changing the sum.
Staging is included: this is not resident VRAM or a promise about driver usage.

## `rmgui_native_create_profile`, `rmgui_native_storage_bytes_profile`

The same creation and sizing contracts with an explicit workload profile.
Pass the same profile to both calls. The descriptor and profile can be
released after creation. NULL selects the ordinary creation defaults.

## `rmgui_native_release`

Release owned handles/storage outside passes; NULL is a no-op.

## `rmgui_native_prepare`

Validate the complete sealed tree and all native capabilities before GPU
work. No silent fallback. Failure releases the stream and preserves capture
outputs. Stream/source/table lifetimes extend through consume/cancel.
Uploads/offscreen work require a host commit before another prepare.
Damage limits encoding of bounded primitives, individual glyphs and split
image cells. Ordered reads can expand the work region beyond damage. Capacity
and capability checks still cover the full input. Filtered image conversion
and upload cover the logical source plus at most one replicated texel at
each padded right or bottom edge.

## `rmgui_native_consume`

Consume once inside a host single-sample RGBA8/no-depth pass. No allocation.
Crossing a host commit or mutating sealed input refuses before any draws.
Successful consume publishes CPU captures and commits frame counters.

## `rmgui_native_begin_and_consume`

Call outside a pass with a valid single-sample RGBA8/no-depth output pass
matching the prepared dimensions. Revalidates the frame **before** opening
the pass. On success the frame is consumed and the pass remains open for the
host to finish with `sg_end_pass`. On failure no pass has begun. A leading
opaque fill covering the whole attachment can replace its color load action.

Pass NULL and zero for ordinary output. On a retained `SG_LOADACTION_LOAD`
attachment, supply up to eight positive, disjoint device-pixel rectangles
inside the prepared damage to restrict output further. The caller guarantees
that other pixels are already correct. Ordered reads still cover their full
dependencies. `damage_pixels` counts the selected pixels, not gaps between them.

## `rmgui_native_cancel`

Cancel outside passes; release input and roll back pending atlas/captures.
After GPU work a host commit is still required. NULL is a no-op.

## `rmgui_native_stats`

Return committed counters by value, or all zero for NULL.

## `rmgui_native_status`

Last prepare diagnostic, retained through consume/cancel. Command index is
local to the identified opcode's stream. NULL/before prepare returns ARGS,
capacity NONE, RMGUI_CMD_COUNT/SIZE_MAX and zero attempted counters.
