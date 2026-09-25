/* uifont.h — runtime-rasterized desktop/interface font service.
 *
 * Consumes caller-supplied TTF bytes (#782): the library performs no file
 * I/O, keeps no path search and has no filesystem loader. Hosts obtain their
 * face themselves and hand the bytes to rmgui_font_init before any measuring,
 * painting or owner creation. The bytes are borrowed, never copied or freed,
 * and must stay immutable for the service's lifetime. */
#ifndef RMGUI_FONT_H
#define RMGUI_FONT_H

#include "fb.h"
#include <stddef.h>
#include <stdint.h>

/* pixel_size is the final integer device-pixel font height. It is never
 * multiplied by the destination framebuffer scale. Drawing coordinates
 * remain logical framebuffer coordinates; only the integer origin is mapped
 * through RMGUI_FB_SCALE. Measurements and line heights are device-pixel values.
 *
 * The regular grayscale policy is immutable: sizes below 12 px rasterize at
 * 2x and box-downfilter once; sizes 12 px and above rasterize directly at the
 * requested final size. */
#define RMGUI_FONT_DEFAULT_PX 12
/* Retained layout callback, including the production word-wrap policy. */
int rmgui_font_measure_layout(void *userdata, const char *text, int font_px,
                          int max_w, int *out_w, int *out_h);
#define RMGUI_FONT_PREFIX_CURSOR_BYTES 64u
/* Trusted incremental width provider. `storage` must point to a zeroed
 * RMGUI_FONT_PREFIX_CURSOR_BYTES-byte, suitably aligned cursor. Calls for one
 * cursor extend `end` monotonically over the same immutable range. */
int rmgui_font_measure_prefix(void *userdata, const char *text, size_t length,
                          size_t start, size_t end, int font_px, void *storage,
                          int *out_w, int *out_h);

/* Installs the face from caller-supplied TTF bytes. The bytes MUST be a
 * trusted, complete font the caller has already validated: the rasterizer is
 * stb_truetype, which is not hardened against malformed or hostile font data
 * and reads offsets taken from the font's own tables. `length` does NOT bound
 * those reads — it only caps the accepted size and identifies the buffer — so
 * a truncated or crafted face can make later measuring or painting read
 * outside `bytes`. `bytes` must be non-NULL with a nonzero `length` of at
 * most 16 MiB and must remain valid and immutable for the service's lifetime
 * (the library only borrows it). Returns 1 on success, 0 on rejection: NULL
 * or zero-length bytes, an oversize length, bytes whose header stb_truetype
 * cannot parse (a best-effort check, not validation), or — while a face is
 * live — a different buffer or length (hot face replacement is not
 * supported). A rejected call changes no state, so a later valid
 * initialization always works; initializing with the already-installed
 * buffer and length is idempotent and returns 1. */
int rmgui_font_init(const unsigned char *bytes, size_t length);
/* Side-effect-free readiness query for callers that only need to know
 * whether a face is installed (library entry points use it internally; hosts
 * use it to assert their startup initialization). Never loads, allocates or
 * counts a diagnostic. */
int rmgui_font_is_ready(void);
/* Drops rasterized glyphs without reloading the face. The bounded cache uses
 * up to four lazy 512 x 256 atlas pages and standalone storage for glyphs too
 * large for a page. Preference changes must reset the cache. */
void rmgui_font_cache_reset(void);
/* Monotonic count of invalid-size and cache-allocation diagnostics.
 * Initialization rejections are caller errors, not service diagnostics, and
 * are not counted. */
uint64_t rmgui_font_diagnostic_count(void);

/* Text is strict UTF-8. Ill-formed maximal subparts are replaced by U+FFFD.
 * The glyph fallback order is the requested glyph, the bundled face's
 * U+FFFD, then a deterministic tofu box. The phase-2 repertoire is printable
 * ASCII, Latin-1 Supplement, Latin Extended-A, U+2022 BULLET, and U+FFFD;
 * every repertoire codepoint has a visible fallback when mononoki lacks it. */
int rmgui_font_measure(const char *text, int pixel_size);
int rmgui_font_measure_n(const char *text, size_t len, int pixel_size);
int rmgui_font_line_height(int pixel_size);
/* Scale an authored pixel size once for both measurement and rasterization.
 * `scale` must be positive. The clipped draw uses target logical coordinates
 * for both its origin and half-open clip rectangle. At exactly 1.0 it is
 * byte-identical to rmgui_font_measure/rmgui_font_draw for the same pixel size. */
int rmgui_font_measure_scaled(const char *text, int pixel_size, double scale);

/* Return UTF-8 byte offsets: respectively the largest fitting prefix, the
 * first byte of the largest fitting suffix, and the closest boundary to x.
 * Returned offsets never divide a valid sequence or a malformed maximal
 * subpart. All use the same advances as drawing. */
size_t rmgui_font_fit(const char *text, size_t len, int pixel_size, int max_width);
size_t rmgui_font_tail(const char *text, size_t len, int pixel_size, int max_width);
size_t rmgui_font_hit(const char *text, size_t len, int pixel_size, int x);

void rmgui_font_draw(rmgui_fb_t *fb, int x, int y, const char *text,
                 int pixel_size, uint8_t r, uint8_t g, uint8_t b, uint8_t a);
void rmgui_font_draw_scaled_clipped(
    rmgui_fb_t *fb, int x, int y, const char *text, int pixel_size,
    double scale, int clip_x, int clip_y, int clip_w, int clip_h,
    uint8_t r, uint8_t g, uint8_t b, uint8_t a);

/* Trusted retained raster access. The face is shared and immutable; glyphs,
 * raster scratch and bookkeeping use only these owner allocators. A failed
 * glyph invalidates the cache, never substitutes a host-cached glyph. Release
 * before the owning arena is destroyed. No callback may reenter font code.
 * charge returns nonzero to proceed; denial aborts, it never yields/restarts a
 * glyph. Calls reserve finite block work, including helpers and byte copies;
 * the scheduler must reserve the next glyph before entering this function. */
typedef struct rmgui_font_owner rmgui_font_owner_t;
typedef struct {
    void *userdata;
    void *(*allocate)(void *userdata, size_t bytes, int pixels);
    void (*release)(void *userdata, void *allocation);
    int (*charge)(void *userdata, size_t units);
} rmgui_font_owner_allocator_t;
typedef struct {
    const unsigned char *pixels;
    int width, height, stride, xoff, yoff, advance;
    size_t span;
} rmgui_font_owner_glyph_t;
/* Exact fixed initialization checkpoint charge; reserve before cache creation. */
uint64_t rmgui_font_owner_create_units(void);
rmgui_font_owner_t *rmgui_font_owner_create(const rmgui_font_owner_allocator_t *allocator);
void rmgui_font_owner_release(rmgui_font_owner_t *owner);
/* Prospective whole-glyph work reservation, including cache hits. Returns zero
 * for an invalid size. The caller yields BEFORE entry if its current slice
 * cannot reserve this amount, then charges only actual callback work against
 * the unchanged enclosing slice/layer ceilings. next also enforces this bound;
 * crossing it invalidates the owner, not a resumable partial glyph. */
uint64_t rmgui_font_owner_glyph_units(int pixel_size);
/* Returns 1 for a glyph (including a spacing glyph), 0 for empty text, -1 on
 * failure. yoff includes the same baseline/top padding as rmgui_font_draw. Pixels
 * remain immutable until release or failure; the 512-entry cache never evicts
 * a glyph still referenced by a retained candidate. */
int rmgui_font_owner_next(rmgui_font_owner_t *owner, const char *text, size_t bytes,
                      int pixel_size, rmgui_font_owner_glyph_t *out);

#endif /* RMGUI_FONT_H */
