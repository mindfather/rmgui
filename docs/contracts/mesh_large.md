# mesh_large.h contracts

Caller-owned GLB scenes with 32-bit geometry indices.

## `rmgui_mesh_large_model_t`

Immutable loaded scene. Arrays, names and keys borrow this caller-owned,
aligned storage_size-byte buffer; atlas pixels alone are library-owned.
Release before reuse. A loaded header cannot be relocated by copying.

## `rmgui_mesh_large_instance_t`

Mutable caller-owned pose borrowing a live large model. UV offsets are
uniform per primitive; visibility is inherited through parent nodes.

## `rmgui_mesh_large_measure`

Validate and report complete aligned model storage bytes. NULL limits uses
integer representation ceilings; failure preserves *model_bytes.

## `rmgui_mesh_large_load`

Load transactionally into caller-owned max_align_t-aligned storage including
the header. Atlas pixels alone are retained allocations. Supports the u16
subset plus u32 indices, repeat wrapping and nearest/linear sampling.

## `rmgui_mesh_large_release`

Release the atlas and zero the header; NULL is safe.

## `rmgui_mesh_large_instance_size`

Return complete aligned instance buffer bytes, or zero on overflow/NULL.

## `rmgui_mesh_large_instance_init`

Set rest pose in caller-owned max_align_t-aligned storage including header.
Model must be loader-validated and immutable. No allocation; failure preserves
the header and published pose, while scratch storage is unspecified. Do not
relocate a loaded instance by copying its header.

## `rmgui_mesh_large_node_find`

Return the index of an exact node name, or -1 for no match/NULL inputs.

## `rmgui_mesh_large_clip_find`

As `rmgui_mesh_clip_find`: return a unique exact name match or `-1`. Clip
IDs are in glTF file order, including unnamed and duplicate clips.

## `rmgui_mesh_large_sample_clip`

As `rmgui_mesh_sample_clip`: sample a clip ID or `RMGUI_MESH_REST` at a
caller-supplied finite time. Unkeyed transforms come from the model.
Preserve visibility/UV offsets. No allocation; failure preserves the
published pose, while scratch storage is unspecified.

## `rmgui_mesh_large_visible`

Override a valid node's visibility; failure preserves the pose.

## `rmgui_mesh_large_badge`

Clamp the badge count to 0..99 and update digit UV offsets/visibility.
Missing named badge nodes returns UNSUPPORTED without changing the pose.
