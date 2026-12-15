# image.h contracts

image.h — caller-owned image decoder registry, PNG decoding into
straight-alpha RGBA8 framebuffers, and painting decoded IMAGE artwork.
The library has no filesystem loader; the caller supplies the bytes.

## `rmgui_image_limits_t`

Per-decode output dimension and pixel limits, checked before pixel allocation.
Both fields must be positive. NULL limits select RMGUI_IMAGE_LIMITS_DEFAULT.
A caller may raise either limit; integer and allocation size limits remain.

These limits do not cap encoded bytes, total memory or CPU time. For untrusted
images, the host should bound the input before buffering it, enable only the
required codecs and decode in an isolated process with memory and time limits.
Validate the returned dimensions and exact RGBA8 byte count before use.

## `RMGUI_IMAGE_LIMITS_DEFAULT`

Default limits: 16,384 pixels per side and 16,777,216 pixels (64 MiB RGBA8).
This initializer is a policy default, not a library-imposed upper bound.

## `rmgui_image_codec_t`

Immutable decoder descriptor. sniff returns 1 for matching magic, 0 otherwise;
it must tolerate NULL and arbitrary lengths without reading outside bytes.
decode follows rmgui_image_decode_png's ownership and refusal contract.
The descriptor and its name must outlive every registry holding it.

## `rmgui_image_codecs_t`

Caller-owned ordered registry. items borrows capacity descriptor-pointer
slots; count is maintained by init/add. Do not mutate it during decoding.

## `rmgui_image_codecs_init`

Initialize an empty registry borrowing storage. NULL storage is valid only
for zero capacity. Returns 0, or -1 leaving *out unchanged on invalid input.

## `rmgui_image_codecs_add`

Append a descriptor with a nonempty name and non-NULL callbacks. Returns 0,
or -1 without mutation for NULL/invalid arguments or exhausted capacity.
Duplicate descriptors are permitted; dispatch uses registration order.

## `rmgui_image_decode`

Dispatch to the first registered codec whose sniff matches. No allocation
occurs in the registry itself. Returns the decoder's result; -1 leaves *out
unchanged for invalid arguments, invalid limits, no match or decode refusal.
No later codec is tried after a matching decoder refuses.

## `rmgui_image_codec_png`

PNG descriptor for explicit registration; no automatic/global registration.

## `rmgui_image_decode_png`

Decode the PNG in bytes[0, length) into *out: an allocated framebuffer
of the image's width x height, released only by rmgui_fb_free. *out must
not hold an allocated framebuffer: it is overwritten, not released.
The decoder writes directly into an exact-size RGBA8 allocation, including
for 16-bit input, and transfers it without copying.

Every PNG colour type is accepted at its standard bit depths: grey at 1, 2,
4, 8 or 16 bits; palette at 1, 2, 4 or 8 bits; RGB, grey + alpha and RGBA
at 8 or 16 bits. The image may be interlaced (Adam7) or not. The pixels are
R, G, B, A bytes in straight (not premultiplied) alpha, as every fb.h blit
and draw.h blend expects:
  - grey g becomes (g, g, g);
  - a 1/2/4-bit sample is scaled to 8 bits by replicating its bit
    pattern (so the largest sample is 255);
  - a 16-bit sample keeps its high byte;
  - alpha is 255 unless the image carries it: an alpha channel, a
    palette entry covered by tRNS, or a tRNS colour key (alpha 0 for the
    pixels that equal the key).
Gamma, colour-profile and other ancillary chunks are ignored, and only the
default image of an animated PNG is decoded. Every chunk through a
zero-length IEND must be complete and have a valid CRC32. The zlib
Adler-32 checksum must match, and the inflated data must contain exactly
the scanlines declared by the image. Unused trailing bytes in the final
IDAT chunk and trailing bytes after IEND are ignored.

Returns 0. Returns -1, leaving *out unchanged, when out or bytes is NULL,
length is 0 or above INT_MAX, the bytes are not a PNG, the PNG is
truncated, corrupt or unsupported, its dimensions exceed the per-call
limits (checked from the header before any pixel buffer is allocated),
an allocation size exceeds size_t, or an allocation fails.

NULL limits select RMGUI_IMAGE_LIMITS_DEFAULT; otherwise both fields must be
positive. The decoder streams consecutive IDAT chunks without assembling
them or buffering the whole inflated image. Scratch space is at most 75 KiB
(Huffman decoding tables, the zlib history window of at most 32 KiB and a
32 KiB output chunk) plus at most two scanlines.

## `rmgui_image_prepare`

Prepare an immutable-size RGBA8 snapshot of source_rect from source at
width x height. nearest != 0 selects corner-anchored nearest-neighbour;
otherwise sampling is exactly rmgui_fb_blit_filtered. Writes into the
caller's pixels[0, capacity), requiring width * height * 4 bytes. Source
and output dimensions must be positive ints with byte counts fitting size_t.
No allocation, eviction, source reference or implicit refresh. Reprepare
explicitly when source pixels, source_rect, size or filter change.

Returns 0 and sets *out to a framebuffer borrowing pixels. Returns -1
without changing *out or pixels for invalid geometry, insufficient
capacity, NULL arguments or overlapping source and output storage.
out must not alias source. The caller owns pixels; do not fb_free/resize
this borrowed framebuffer. Paint it using rmgui_image_paint_to with an
image_rect of exactly width x height: filtering is then bypassed while
tint, rounded corners and shape coverage still apply. RECORD pins this
framebuffer and its pixels until submit/discard, as for any image.

## `rmgui_image_paint`

Paint `image`, a straight-alpha RGBA8 framebuffer, into fb as the layout
kernel placed it on `node`, a published IMAGE or GRAPHIC snapshot node: the
whole image is scaled into node-&gt;image_rect and shown only inside
node-&gt;image_clip, node-&gt;clip, `clip` and fb. The pixels are composited by
draw.h's straight-over rule.

Scaling follows node-&gt;image_scale. Zero (every fit but INTEGER_SCALE, and
GRAPHIC): the sampling of rmgui_fb_blit_filtered. Nonzero (INTEGER_SCALE):
nearest-neighbour, where pixel i of image_rect shows image column
floor(i * image-&gt;width / image_rect.w), rows likewise, so a rect that is
an exact multiple of the image replicates each pixel into a block.

The node's cut-out is its rounded node-&gt;rect (corner_radius follows
rmgui_fb_blit_masked's radius rule), intersected with node-&gt;shape when
present. The shape is stretched over node-&gt;rect by mask.h's nearest-pixel
rule, matching the layout hit shape, and multiplies each rounded pixel's
alpha. Clipping never shifts either cut-out.

`tint` modulates the image as in rmgui_fb_blit_masked; {255, 255, 255,
255} is no tint.

Paints nothing when fb or image is NULL or empty, fb == image or they
share pixel storage, node is NULL, node-&gt;image_rect or the visible area is
empty (an unarranged or hidden node), or tint.a is 0. No heap allocation;
image and node are borrowed for the call.

## `rmgui_image_paint_to`

Explicit destination image paint with identical sampling and masks.
RECORD pins image and shape through submit/discard; no allocation.
Declare retained revisions first with rmgui_target_source_stamped and
rmgui_target_mask_stamped; the painter reuses those resource entries.
Resource/capacity failures latch on the stream.
