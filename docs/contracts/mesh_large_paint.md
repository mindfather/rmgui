# mesh_large_paint.h contracts

Allocation-free large-scene CPU rasterization with caller-owned scratch.

## `rmgui_mesh_large_scratch_size`

Return aligned scratch bytes for the actual model vertex count and requested
dimensions/sampling, or zero for invalid/excessive inputs.

## `rmgui_mesh_large_paint`

Same pixel, camera, cel and transactional refusal contract as mesh_paint.
The model must remain live, loader-validated and immutable; static geometry
validation is not repeated per frame. Pose/camera/style validation is complete.
UVs are immutable model UVs plus per-primitive instance offsets. Atlas
filtering is base-level nearest/bilinear; REPEAT wraps each texel tap and
bilinear RGB interpolation follows sRGB decoding. Scratch must be aligned
to max_align_t, sized by the large query, and disjoint from all inputs and
framebuffer/geometry/atlas allocations. No allocation or retained state.
