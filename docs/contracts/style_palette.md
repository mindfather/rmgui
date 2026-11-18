# style_palette.h contracts

## `RMGUI_STYLE_PALETTE_SLOT_COUNT`

Number of fixed Base16 slots, base00 through base0f.

## `rmgui_style_color_role_t`

Fixed palette roles, in mask and reference-array order.
BACKGROUND is the opaque content surface: windows, dialogs, menus, popups,
tooltips, documents and unselected list rows. TEXT is the foreground ink.
PANEL is secondary chrome (toolbars, tab strips, scroll tracks); RAISED is
a resting control face. HOVER and PRESSED are interactive control states.
TEXT_MUTED is secondary/disabled ink, never the default body text.
BORDER separates surfaces; BORDER_STRONG emphasizes control edges.
ACCENT marks selection/action; FOCUS marks keyboard focus.

## `rmgui_style_palette_ref_kind_t`

Literal keeps the snapshot colour; slot and role evaluate a palette binding.

## `rmgui_style_palette_ref_t`

SLOT requires slot &lt; 16; LITERAL and ROLE require slot = 0.

## `rmgui_style_palette_refs_t`

Role-indexed identities retained separately from scalar token references.

## `rmgui_style_palette_t`

Caller-owned palette. role_mask uses role bits; syntax_mask permits bits 1..8.
Unmasked overlays are ignored; plain syntax uses effective text.

## `rmgui_style_palette_builtin`

Copy a built-in scheme's ordinary, editable palette: fixed RMGui-derived
Base16 slots, every role and syntax overlay, without a codec dependency.
The copy owns its data; edits do not affect the built-in example.
Invalid scheme/out returns -1 without changing out; success is 0.

## `rmgui_style_palette_apply`

Evaluate nonliteral bindings, preserving class rows/token_ref. Set scheme
to DEFAULT; validate and commit transactionally. Required NULL/invalid
refs or masks return -1; success is 0. Inputs are borrowed during the call.

## `rmgui_style_palette_syntax`

Get an overlay or fixed fallback-slot syntax colour; plain is effective
text. Invalid arguments/masks return -1 with out unchanged; success is 0.
