#ifndef RMGUI_STYLE_PALETTE_H
#define RMGUI_STYLE_PALETTE_H

#include "style.h"

/* Number of fixed Base16 slots, base00 through base0f. */
#define RMGUI_STYLE_PALETTE_SLOT_COUNT 16u
/* Fixed palette roles, in mask and reference-array order.
 * BACKGROUND is the opaque content surface: windows, dialogs, menus, popups,
 * tooltips, documents and unselected list rows. TEXT is the foreground ink.
 * PANEL is secondary chrome (toolbars, tab strips, scroll tracks); RAISED is
 * a resting control face. HOVER and PRESSED are interactive control states.
 * TEXT_MUTED is secondary/disabled ink, never the default body text.
 * BORDER separates surfaces; BORDER_STRONG emphasizes control edges.
 * ACCENT marks selection/action; FOCUS marks keyboard focus. */
typedef enum {
    RMGUI_STYLE_ROLE_BACKGROUND, RMGUI_STYLE_ROLE_PANEL, RMGUI_STYLE_ROLE_RAISED,
    RMGUI_STYLE_ROLE_HOVER, RMGUI_STYLE_ROLE_PRESSED, RMGUI_STYLE_ROLE_TEXT,
    RMGUI_STYLE_ROLE_TEXT_MUTED, RMGUI_STYLE_ROLE_BORDER,
    RMGUI_STYLE_ROLE_BORDER_STRONG, RMGUI_STYLE_ROLE_ACCENT,
    RMGUI_STYLE_ROLE_FOCUS, RMGUI_STYLE_ROLE_COUNT
} rmgui_style_color_role_t;
/* Literal keeps the snapshot colour; slot and role evaluate a palette binding. */
typedef enum { RMGUI_STYLE_PALETTE_LITERAL, RMGUI_STYLE_PALETTE_SLOT,
               RMGUI_STYLE_PALETTE_ROLE } rmgui_style_palette_ref_kind_t;
/* SLOT requires slot < 16; LITERAL and ROLE require slot = 0. */
typedef struct { uint8_t kind, slot; } rmgui_style_palette_ref_t;
/* Role-indexed identities retained separately from scalar token references. */
typedef struct {
    rmgui_style_palette_ref_t roles[RMGUI_STYLE_ROLE_COUNT];
} rmgui_style_palette_refs_t;
/* Caller-owned palette. role_mask uses role bits; syntax_mask permits bits 1..8.
 * Unmasked overlays are ignored; plain syntax uses effective text. */
typedef struct {
    rmgui_color_t base[RMGUI_STYLE_PALETTE_SLOT_COUNT];
    rmgui_style_colors_t roles;
    uint16_t role_mask;
    rmgui_color_t syntax[RMGUI_STYLE_SYNTAX_COUNT];
    uint16_t syntax_mask;
} rmgui_style_palette_t;

/* Decode bounded schema-3 palette text; 0 succeeds, -1 leaves out unchanged.
 * Required text/out must be non-NULL; error is optional. No file I/O. */
int rmgui_style_palette_decode_kdl(const char *text, size_t length,
                    rmgui_style_palette_t *out, char *error, size_t error_cap);
/* Return required bytes excluding NUL, writing a truncated NUL-terminated
 * prefix when capacity permits. Invalid palette returns 0. */
size_t rmgui_style_palette_encode_kdl(const rmgui_style_palette_t *palette,
                    char *out, size_t capacity);
/* Copy one fixed RMGui-derived Base16 mapping and exact scheme overlays.
 * Invalid scheme/out returns -1 without changing out; success is 0. */
int rmgui_style_palette_builtin(rmgui_style_scheme_t scheme,
                    rmgui_style_palette_t *out);
/* Evaluate nonliteral bindings, preserving class rows/token_ref. Set scheme
 * to DEFAULT; validate and commit transactionally. Required NULL/invalid
 * refs or masks return -1; success is 0. Inputs are borrowed during the call. */
int rmgui_style_palette_apply(rmgui_style_snapshot_t *snapshot,
                    const rmgui_style_palette_t *palette,
                    const rmgui_style_palette_refs_t *refs);
/* Get an overlay or fixed fallback-slot syntax colour; plain is effective
 * text. Invalid arguments/masks return -1 with out unchanged; success is 0. */
int rmgui_style_palette_syntax(const rmgui_style_palette_t *palette,
                    rmgui_style_syntax_t role, rmgui_color_t *out);
#endif
