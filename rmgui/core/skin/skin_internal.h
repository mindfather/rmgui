#ifndef RMGUI_SKIN_INTERNAL_H
#define RMGUI_SKIN_INTERNAL_H

#include "skin.h"
#include "draw_target.h"

/* Scope an owner lookup for explicit record paints. A NULL lookup or result
 * leaves the public binding's sheet on the ordinary pinned-source path. */
typedef const rmgui_source_stamp_t *(*rmgui__skin_stamp_lookup_t)(const rmgui_fb_t *);
rmgui__skin_stamp_lookup_t rmgui__skin_stamp_scope(rmgui__skin_stamp_lookup_t lookup);

/* For role-ramped titles only, select scheme TEXT/BACKGROUND by contrast
 * against the center source sample. Other titles return resolved text. */
rmgui_color_t rmgui__skin_title_ink(const rmgui_style_resolved_t *rs);

/* Select readable scheme TEXT/BACKGROUND over a present part's tinted center
 * sample. Disabled ink minimally mixes TEXT_MUTED toward the optimal role
 * until every source-fill sample reaches WCAG 2:1 at glyph coverage 250/255,
 * strictly below enabled contrast. Source borders do not participate. If
 * mixing cannot dim an over-strong muted role, fade the
 * optimal ink instead; an insufficient role gamut gets its strongest dimmer
 * ink. Missing art, invisible ink and transparent/omitted centers preserve
 * resolved text. Enabled resolved ink with equal/better contrast is kept. */
rmgui_color_t rmgui__skin_label_ink(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states);

/* The chevron ink over the bound dropdown face's trailing well: the label-ink
 * choice applied to the well's own art, with resolved `chevron` as the
 * fallback and for invisible ink. Faces without a well keep `chevron`. */
rmgui_color_t rmgui__skin_dropdown_well_ink(const rmgui_style_resolved_t *rs);

/* Return an opaque nine-patch center in dst, or empty when opacity cannot
 * be guaranteed. Transparent borders are excluded. */
rmgui_rect_t rmgui__skin_opaque_center(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states, rmgui_rect_t dst);

/* 1 when art is bound for the tuple at rs's scale, else 0. */
int rmgui__skin_bound(const rmgui_style_resolved_t *rs,
    rmgui_skin_target_t target, rmgui_skin_part_t part,
    rmgui_style_states_t states);

/* Canonical names also identify private Lion art, not custom sheets with
 * the same spelled names. */
extern const char rmgui__skin_lion_sheets[3][sizeof "lion-150"];

/* Intrinsic width of the bound Lion dropdown's trailing well, or zero. */
int rmgui__skin_dropdown_well(const rmgui_style_resolved_t *rs);

/* Paint the closed face and return its fitted well width, or zero for
 * recipe, custom and missing faces. The return value reports face presence. */
int rmgui__skin_dropdown_face_to(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
    rmgui_rect_t dst, rmgui_rect_t clip, int *well);

#endif
