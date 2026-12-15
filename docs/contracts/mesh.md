# mesh.h contracts

Caller-owned GLB scenes, shareable geometry and caller-owned poses.

## `rmgui_mesh_limits_t`

Optional hostile-input budgets. Zero means the representation's ceiling.
GLB lengths and geometry counts are uint32_t; node, mesh and material
indices and draw counts are int and cannot exceed INT_MAX. Triangles are
limited to UINT32_MAX / 3 by the index count. PNG dimensions fit int and
decoded RGBA bytes fit size_t. name_bytes includes the NUL terminator.
Budgets bound input work; callers must choose safe recursion/JSON budgets
for untrusted documents. The u16 API exports at most
UINT16_MAX + 1 vertices. JSON tokens use unsigned indices, reserving zero
and an end sentinel (at most UINT_MAX - 2 tokens). All arena byte sizes
must fit size_t; GPU draw index counts additionally fit int.
Clip IDs are nonnegative `int` indices; `clips` limits the clip count.
`channels` independently bounds the total number of channels and the total
number of samplers across the file. `keys` bounds one sampler's key count;
`total_keys` independently bounds the sum of sampler keys and the sum of
channel keys (a sampler used by multiple channels counts once per channel
against the latter limit). Set these budgets for user-provided assets.

## `rmgui_mesh_result_t`

Stable results: success, malformed bytes, unsupported glTF feature,
exceeded budget, invalid caller argument, insufficient storage, allocation
failure. Every failure leaves published records and destination pixels intact;
caller scratch contents are unspecified.

## `RMGUI_MESH_OK`

Operation completed.

## `RMGUI_MESH_INVALID`

Malformed GLB/JSON/data, or an unrenderable pose.

## `RMGUI_MESH_UNSUPPORTED`

Valid syntax using a feature outside the supported glTF subset.

## `RMGUI_MESH_LIMIT`

A documented byte, geometry, tree or animation budget was exceeded.

## `RMGUI_MESH_ARGUMENT`

NULL, nonfinite or otherwise invalid caller argument.

## `RMGUI_MESH_STORAGE`

Caller-provided record or scratch storage is too small.

## `RMGUI_MESH_MEMORY`

A temporary loader allocation failed; PNG decode refusal is INVALID.

## `rmgui_mesh_vertex_t`

Renderer-independent vertex: local position, normal and atlas UV.

## `rmgui_mesh_primitive_t`

Triangle-list range; indices are absolute offsets into model.vertices.
mesh identifies the glTF mesh used by a node; material -1 is opaque white.

## `rmgui_mesh_material_t`

Linear RGBA factor; blend selects straight-alpha blending, textured selects
the model's sole nearest-sampled PNG atlas. Other materials are opaque.

## `rmgui_mesh_node_t`

Local TRS, normalized XYZW quaternion and int parent/mesh indices (-1 for
none). The UTF-8 name borrows storage within the caller's model buffer.

## `rmgui_mesh_path_t`

Animation path values for translation, XYZW rotation and scale.

## `RMGUI_MESH_TRANSLATION`

Three-component local translation.

## `RMGUI_MESH_ROTATION`

Four-component normalized XYZW local quaternion.

## `RMGUI_MESH_SCALE`

Three-component local axis scale.

## `rmgui_mesh_channel_t`

Strictly increasing finite seconds; STEP when step is nonzero, otherwise
linear vectors/shortest-path normalized slerp. Arrays borrow model storage.

## `rmgui_mesh_clip_t`

One glTF animation in file order. `first_channel` and `channel_count`
select a contiguous range in the model's `channels` array. `duration`
is the latest channel key in seconds. `name` is NULL for an omitted name;
otherwise it is decoded UTF-8 borrowed from model storage, terminated after
`name_length` bytes. Names need not be unique or nonempty. Enumerate by ID
to select unnamed clips, duplicates, or names with embedded NUL bytes.

## `RMGUI_MESH_REST`

Explicit selector for the authored node transforms, not the first pose
of any clip. Distinct from the `-1` returned by a failed name lookup.

## `rmgui_mesh_model_t`

Immutable after loading. All arrays/names/keys borrow the caller's aligned
buffer of storage_size bytes, including this header. Atlas pixels alone
are library-owned. Do not copy the header to relocate a loaded model.
Counts bound all valid entries; `draw_count` counts scene instances.
`clip_count` is zero for a static model. `channel_count` is the total
across its clips, not a playable animation on its own.

## `rmgui_mesh_instance_t`

Mutable pose borrowing a live immutable model. Column-major world matrices
transform column vectors; UVs are a private copy. Visibility is inherited
through parents. Different instances may be evaluated/painted independently.

## `rmgui_mesh_measure`

Validate and report complete caller model buffer bytes. NULL limits selects
representation ceilings; nonzero budgets refuse with LIMIT. Temporary heap
allocations are released. Output is unchanged on failure.

## `rmgui_mesh_load`

Decode into caller-owned max_align_t-aligned storage including the header.
Pass the measured size as storage_size. Temporary heap storage and PNG
decoding allocate; atlas pixels are the sole retained allocation.
Refusal preserves the entire caller buffer. NULL limits means type ceilings.
One default scene, triangle lists, f32 attributes/u16 indices, TRS,
any number of supported LINEAR/STEP clips, and one embedded PNG are supported.
Clips can target translation, rotation, or scale. Two channels in one clip
cannot target the same node/path; different clips can. Unsupported
interpolation, morph weights and other unsupported paths refuse the load.
Textures require explicit CLAMP_TO_EDGE wrapping and nearest filtering;
NEAREST_MIPMAP_NEAREST deliberately samples base-level NEAREST (no mipmaps),
and omitted filter modes select nearest. Skins, sparse data, external URIs,
required extensions and other sampler modes are refused.
Named BadgeDigitOnes/Tens meshes must be unshared, with U in [0,1] confined
to one atlas cell per primitive; unsupported badge layouts are refused.
Embedded PNGs must fill their buffer view through IEND and pass the image.h
decoder's checksum and size checks. The loader also applies the caller's PNG budgets.

## `rmgui_mesh_release`

Release the atlas and zero a loaded or zero-initialized model. NULL is safe.

## `rmgui_mesh_instance_size`

Return complete aligned instance buffer bytes, or zero on overflow/NULL.

## `rmgui_mesh_instance_init`

Initialize a caller-owned max_align_t-aligned instance buffer at rest.
The model must be loader-validated and immutable. No allocation. Failure
preserves the header and published pose; scratch storage is unspecified.
The loaded instance cannot be relocated by copying its header.

## `rmgui_mesh_node_find`

Find an exact node name, or return -1 for no match/NULL inputs.

## `rmgui_mesh_clip_find`

Return the ID of a unique exact, case-sensitive C-string match. Return `-1`
for no match, duplicate matches or NULL arguments.

## `rmgui_mesh_sample_clip`

Evaluate the selected clip from the authored rest TRS without resetting
visibility or UVs. Pass `RMGUI_MESH_REST` to restore those transforms
without evaluating a clip. Finite time in seconds clamps to `[0, duration]`
or wraps if `loop != 0`. A loop seam maps exactly to the clip's first pose.
Rotation components within 1e-6 of zero snap to zero before normalization,
making full-turn endpoints exact. A zero-duration clip evaluates its keyed
pose at every time. Nonfinite time or an invalid clip ID returns
`RMGUI_MESH_ARGUMENT`. No allocation; failure leaves the published pose
unchanged, with scratch contents unspecified.

## `rmgui_mesh_visible`

Override one node's visibility; hidden parents hide descendants at paint.
Refuses an invalid node without changing the instance.

## `rmgui_mesh_badge`

Clamp count to 0..99; zero hides NotificationBadge, one digit hides tens.
Set private digit U=(digit+local_u)/10 preserving V and immutable model UVs.
Refuses a model lacking the three named badge nodes without mutation.
