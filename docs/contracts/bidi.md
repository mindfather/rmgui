# bidi.h contracts

bidi.h — Unicode 17.0.0 / UAX #9 revision 51, integer-only and allocation-free.

## `rmgui_bidi_work_t`

Caller-owned scratch, one entry per codepoint. Members are private; retain
the resolved array for reorder. No heap, variable-length arrays, or paragraph
length limit. Only the UAX #9 depth (125) and bracket stack (63) are bounded.

## `rmgui_bidi_resolve`

Resolve one paragraph (a B character is permitted only at its end). Input
must contain Unicode scalar values. A zero-length paragraph is valid.
Returns 0, or -1 for invalid input/storage; on refusal levels and paragraph
output are unchanged, but scratch may change. All arrays must be disjoint.
X9 controls receive the preceding character's level (paragraph level at
start); retain their original logical positions but do not paint them.

## `rmgui_bidi_reorder`

Apply L1 and L2 to a single line: pass corresponding slices of work/levels.
Output is count line-relative logical indices in visual order, including
zero-width X9 controls. Input levels stay unchanged; work is scratch.
Returns 0 or -1; refusal leaves visual_indices unchanged. Empty lines valid.
The work slice must be from resolve; paragraph_level must be 0 or 1.

## `rmgui_bidi_mirror`

Bidi_Mirroring_Glyph, or the original scalar if no mapping exists.
The caller applies this to glyph selection at odd resolved levels (L4).
