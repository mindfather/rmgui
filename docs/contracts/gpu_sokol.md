# gpu_sokol.h contracts

gpu_sokol.h — GPU compositing inside a host-owned sokol render pass.

The consumer must use sokol_gfx.h commit
8c2732dc1d9cfbe98d52fd647c75938c5e226bbe: sokol structs cross this ABI by
value. The host owns one sokol_gfx implementation and its backend selection,
sg_setup/shutdown, devices, contexts, swapchains, passes and commits.
All calls run on that host's sg thread. Creation, destruction and uploads
run outside passes. Destroy surfaces before their compositor, and destroy
the compositor before sg_shutdown. No call takes ownership of host data.

## `rmgui_gpu_t`

One compositor per host sg instance and target attachment configuration.

## `rmgui_gpu_surface_t`

Retained straight-alpha RGBA8 UI pixels; initially unwritten.

## `rmgui_gpu_result_t`

Results leave outputs unchanged and submit no draw on failure.

## `RMGUI_GPU_OK`

Operation completed.

## `RMGUI_GPU_E_ARGS`

NULL, empty or out-of-range arguments.

## `RMGUI_GPU_E_VIEW`

Invalid view or incompatible image.

## `RMGUI_GPU_E_STATE`

Invalid sg/pass/region or unwritten surface.

## `RMGUI_GPU_E_LIMIT`

Device or addressable size limit exceeded.

## `RMGUI_GPU_E_BACKEND`

Unsupported backend/format or resource failure.

## `rmgui_gpu_desc_t`

Must equal the host's consuming pass attachments; sample_count is positive.

## `rmgui_gpu_alpha_t`

RGB blend factors; alpha always uses ONE, ONE_MINUS_SRC_ALPHA.

## `RMGUI_GPU_ALPHA_STRAIGHT`

SRC_ALPHA, ONE_MINUS_SRC_ALPHA.

## `RMGUI_GPU_ALPHA_PREMULTIPLIED`

ONE, ONE_MINUS_SRC_ALPHA.

## `rmgui_gpu_src_t`

Picture texel bounds; fractional edges permit caller-specified half-texel insets.

## `rmgui_gpu_texture_t`

Borrowed VALID texture view of a single-sample 2D RGBA8 image's base mip.
width/height must equal the image dimensions. src lies within the picture,
x right and y down from picture top. v_up=0 puts picture top at storage
row 0; v_up=1 puts it at storage row height-1. UVs are texels / image size;
no atlas inset is added. linear selects linear rather than nearest sampling;
both clamp to image edges, not src edges, so linear atlas cells can bleed.

## `rmgui_gpu_frame_t`

Target dimensions in device pixels; all dst/clip coordinates are top-left, y down.

## `rmgui_gpu_create`

Allocate outside a pass; returns E_STATE without valid sg, E_BACKEND on failure.

## `rmgui_gpu_destroy`

Release outside a pass, after all surfaces; NULL is a no-op.

## `rmgui_gpu_surface_create`

Allocate outside a pass; positive dimensions must fit max_image_size_2d.

## `rmgui_gpu_surface_destroy`

Release outside a pass; NULL is a no-op.

## `rmgui_gpu_surface_write`

Upload dirty clipped to the surface, outside a pass, at most once per host
frame per surface. fb is borrowed, nonempty and exactly the surface size.
Empty clipped dirty returns E_ARGS. Subsequent writes preserve other pixels.

## `rmgui_gpu_begin`

Begin a compositing region INSIDE a host render pass. Until end, calls
clobber pipeline, bindings, uniforms, viewport and scissor; the host must
reapply its own state afterwards. Invalid inputs leave the region inactive.

## `rmgui_gpu_draw_surface`

Draw a written owned surface straight-over with nearest sampling; 1:1 at its size.

## `rmgui_gpu_draw_texture`

Draw a borrowed texture, tint multiplying all four sampled channels, using
its alpha blend mode. dst and clip must be nonempty; clip is intersected
with the pass rect. Draws allocate no heap memory. Invalid input draws nothing.

## `rmgui_gpu_end`

End the region without ending the host pass or restoring host state.
