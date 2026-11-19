#ifndef RMGUI_SHOWCASE_SKIN_INTERNAL_H
#define RMGUI_SHOWCASE_SKIN_INTERNAL_H

#include "rmgui_showcase_internal.h"

#include "skin_art_internal.h"
#include "skin_internal.h"

/* Immutable sheet key. All palette roles participate, not only ACCENT.
 * Borrowed only during construction; published pixels never mutate in place. */
typedef struct {
    int skin;
    sk_material_palette_t palette;
    uint64_t generation;
} sk_art_context_t;

/* Derive the complete material palette from a valid scheme snapshot.
 * Output is unchanged on invalid input; returns 0/-1. No allocation. */
int sk_material_palette(const rmgui_style_snapshot_t *style,
                         sk_material_palette_t *out);
/* Prepare and bind art for a validated candidate before publishing the style.
 * Rebuild once when a referenced role-derived palette tuple changes. Returns 0
 * or -1 with the prior style, bindings and sheets usable and error filled.
 * Success retires showcase recordings and sprite caches before releasing old
 * sheets. Hosts retire native consume/cancel borrows before replacement. */
int skins_prepare_candidate(const rmgui_style_snapshot_t *candidate,
                            char *error, size_t error_cap);
int skins_prepare_palette_candidate(const rmgui_style_snapshot_t *candidate,
                            const rmgui_style_palette_t *palette,
                            char *error, size_t error_cap);
/* Retire showcase-owned recording and sprite-cache source borrows. Native
 * prepare/consume/cancel remains host-owned and must surround replacement. */
void showcase_retire_sources(void);
/* Advance a zero-initialized or published owned-source stamp after retiring
 * all borrows and before publishing replacement storage. */
void showcase_advance_source_stamp(rmgui_source_stamp_t *stamp);
/* Look up a currently published, showcase-owned skin sheet by exact header. */
const rmgui_source_stamp_t *skins_record_stamp(const rmgui_fb_t *sheet);
/* Read-only published art key for skin, or NULL when no sheet is installed.
 * Borrow ends at successful candidate/skin installation or shutdown. */
const sk_art_context_t *skins_art_context(int skin);
/* Atomically install built-in declarations and their candidate scheme.
 * Success publishes the style and skin; failure preserves both. */
int skins_select_candidate(int skin, const rmgui_style_snapshot_t *candidate);
/* Bake the existing settled Earth mesh into a contained square atlas cell.
 * Cold preparation may allocate mesh scratch; paint never calls this. */
int taskbar_globe_bake(rmgui_fb_t *destination, rmgui_rect_t rect);


extern const sk_global_style_t sk_style_bevel_classic;
extern const sk_global_style_t sk_style_pixel_retro;

/* Borrow a public Remix provider's preview binding; share the selected owner
 * only for matching role colours. End retires the borrow. Returns 0/-1. */
int skins_remix_preview_begin(void);
void skins_remix_preview_end(void);
const rmgui_skin_binding_t *skins_remix_preview_binding(void);
const rmgui_style_colors_t *skins_remix_preview_colors(void);
/* Cycle accent/focus/text-muted from the active scheme for preview art only.
 * Failure preserves the palette and prior bindings. */
int skins_remix_palette_cycle(void);
const char *skins_remix_palette_name(void);


#endif
