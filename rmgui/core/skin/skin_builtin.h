#ifndef RMGUI_SKIN_BUILTIN_H
#define RMGUI_SKIN_BUILTIN_H

#include "skin.h"

/** Immutable owner of procedural widget/chrome declarations, binding, names,
 * and RGBA sheets. Entry/name allocations match the authored inventory, not a
 * library-wide capacity. Independent creation is reentrant; sharing read-only
 * borrows requires externally synchronized destruction. No input is retained. */
typedef struct rmgui_skin_builtin rmgui_skin_builtin_t;

/** Number of stable built-in identifiers: experience, lion, flat-hairline,
 * remix, in that order. Enumeration allocates nothing. */
size_t rmgui_skin_builtin_count(void);
/** Static identifier at index, or NULL when index is out of range. */
const char *rmgui_skin_builtin_name(size_t index);
/** Create the 100/150/200 percent tiers for a known identifier and valid
 * non-NULL snapshot. Resolving above 200 resamples the 200 tier; use
 * rmgui_skin_builtin_create_scaled to generate the scale's own tier.
 * Returns NULL on invalid input or allocation/generation refusal, optionally
 * writing a NUL-terminated diagnostic to error when error_cap is nonzero.
 * Inputs are borrowed only during this call. No I/O or global style mutation.
 * Resolve using matching snapshot role colours; metric-only edits may reuse
 * artwork. Role edits require an explicitly created replacement owner. */
rmgui_skin_builtin_t *rmgui_skin_builtin_create(
    const char *name, const rmgui_style_snapshot_t *snapshot,
    char *error, size_t error_cap);
/** As rmgui_skin_builtin_create, except that for scale_percent in 50..400 the
 * tier nearest it (below 125 the first, below 175 the second, otherwise the
 * third) is generated natively at exactly scale_percent, so resolving at that
 * scale resamples no artwork and the art's rounded ring meets the edges
 * rmgui_window_frame_arrange lays out at that scale. Sheet names keep
 * identifying the three tier slots, not their percentages. Other
 * scale_percent values give the 100/150/200 tiers. */
rmgui_skin_builtin_t *rmgui_skin_builtin_create_scaled(
    const char *name, const rmgui_style_snapshot_t *snapshot, int scale_percent,
    char *error, size_t error_cap);
/** Borrow the immutable declarations until destruction; NULL owner gives NULL.
 * This getter performs no generation, allocation, or copying. */
const rmgui_skin_set_t *rmgui_skin_builtin_declarations(
    const rmgui_skin_builtin_t *provider);
/** Borrow the immutable bound table until destruction; NULL owner gives NULL.
 * Enumerate entries' declaration->sheet names and sheet framebuffer pointers
 * to discover every sheet; entries need not share a framebuffer.
 * This getter performs no generation, allocation, or copying. */
const rmgui_skin_binding_t *rmgui_skin_builtin_binding(
    const rmgui_skin_builtin_t *provider);
/** Release an owner; NULL is harmless. Before destruction retire all resolved
 * styles, RECORD streams by submit/discard, and native source borrows by
 * consume/cancel, then clear sprite caches borrowing its sheets. Replacement
 * creation may fail without affecting the current owner; publish only after
 * preparation succeeds and retire old borrows before freeing the old owner. */
void rmgui_skin_builtin_destroy(rmgui_skin_builtin_t *provider);

#endif
