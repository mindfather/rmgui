# target_composite.h contracts

## `rmgui_target_composite_args_t`

RMGUI_CMD_COMPOSITE uses blit.src/tint, rect/clip and an RGBA or SUBSTREAM
source resource. A SUBSTREAM renders once on transparent caller scratch;
its pixels are sampled as straight RGBA, not premultiplied layer colors.
blit.extra points to this payload. Rounded coverage is applied before
optional shape coverage. Nearest uses floor(i*S/D); otherwise filtering
is exactly fb.h's alpha-weighted bilinear/area sampling. shape_resource
UINT32_MAX means no shape. Shape maps independently over shape_rect.

## `rmgui_fb_composite_to`

Explicit destination counterpart of fb_internal.h's combined composite.
All coordinates/sampling/tint/no-op rules are unchanged. Sources and the
optional shape are pinned until submit/discard. Recording never allocates.
Predeclare retained revisions using rmgui_target_source_stamped and
rmgui_target_mask_stamped; this painter reuses the declared pins.

## `rmgui_fb_composite_stream_to`

Composite a same-kind child as a straight RGBA image, with the sampling,
shape, rounded coverage and tint rules of rmgui_fb_composite_to. CPU reads
child-&gt;destination.cpu immediately. RECORD seals and acquires the child:
its stream, storage and pinned resources must remain immutable and alive
until parent submit/discard, which consumes both streams. The child starts
transparent and cannot read parent pixels. Cycles and trees exceeding
RMGUI_TARGET_LAYER_DEPTH_MAX including the root are refused. Replay scratch
holds child width*height*4 bytes plus its nested scratch requirement.
Returns 0 on success, -1 on invalid target kinds or record failure; RECORD
failures latch on the parent. A failed call may seal the child without
acquiring it; only a successful call transfers consumption to the parent.
No allocation occurs.
