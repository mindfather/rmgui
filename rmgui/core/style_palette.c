#include "style_internal.h"

#include <stddef.h>
#include <string.h>

const char *const rmgui__style_role_names[RMGUI_STYLE_ROLE_COUNT] = {
    "background", "panel", "raised", "hover", "pressed", "text",
    "text-muted", "border", "border-strong", "accent", "focus"
};
const char *const rmgui__style_syntax_names[RMGUI_STYLE_SYNTAX_COUNT] = {
    "plain", "keyword", "type", "function", "string", "number", "comment",
    "preprocessor", "punctuation"
};
static const size_t role_offsets[RMGUI_STYLE_ROLE_COUNT] = {
    offsetof(rmgui_style_colors_t, background), offsetof(rmgui_style_colors_t, panel),
    offsetof(rmgui_style_colors_t, raised), offsetof(rmgui_style_colors_t, hover),
    offsetof(rmgui_style_colors_t, pressed), offsetof(rmgui_style_colors_t, text),
    offsetof(rmgui_style_colors_t, text_muted), offsetof(rmgui_style_colors_t, border),
    offsetof(rmgui_style_colors_t, border_strong), offsetof(rmgui_style_colors_t, accent),
    offsetof(rmgui_style_colors_t, focus)
};
static const uint8_t role_slots[RMGUI_STYLE_ROLE_COUNT] = {0,1,2,2,1,5,4,3,4,13,12};
static const uint8_t syntax_slots[RMGUI_STYLE_SYNTAX_COUNT] = {5,14,10,13,11,9,3,15,5};

int rmgui__style_palette_valid(const rmgui_style_palette_t *palette)
{
    return palette != NULL && (palette->role_mask & ~0x7ffu) == 0 &&
           (palette->syntax_mask & ~0x1feu) == 0;
}
int rmgui__style_palette_refs_valid(const rmgui_style_palette_refs_t *refs)
{
    size_t i;
    if (refs == NULL) return 0;
    for (i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i) {
        const rmgui_style_palette_ref_t *ref = &refs->roles[i];
        if (ref->kind > RMGUI_STYLE_PALETTE_ROLE ||
            (ref->kind == RMGUI_STYLE_PALETTE_SLOT ? ref->slot >= 16 : ref->slot != 0))
            return 0;
    }
    return 1;
}
rmgui_color_t rmgui__style_palette_role(const rmgui_style_palette_t *palette, size_t role)
{
    rmgui_color_t color;
    if ((palette->role_mask & (1u << role)) == 0) return palette->base[role_slots[role]];
    memcpy(&color, (const unsigned char *)&palette->roles + role_offsets[role], sizeof color);
    return color;
}
int rmgui_style_palette_apply(rmgui_style_snapshot_t *snapshot,
                    const rmgui_style_palette_t *palette,
                    const rmgui_style_palette_refs_t *refs)
{
    rmgui_style_snapshot_t candidate;
    size_t i;
    if (snapshot == NULL || !rmgui__style_palette_valid(palette) ||
        !rmgui__style_palette_refs_valid(refs)) return -1;
    candidate = *snapshot;
    for (i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i) {
        rmgui_color_t color;
        if (refs->roles[i].kind == RMGUI_STYLE_PALETTE_LITERAL) continue;
        color = refs->roles[i].kind == RMGUI_STYLE_PALETTE_SLOT
              ? palette->base[refs->roles[i].slot] : rmgui__style_palette_role(palette, i);
        memcpy((unsigned char *)&candidate.colors + role_offsets[i], &color, sizeof color);
    }
    candidate.scheme = RMGUI_STYLE_SCHEME_DEFAULT;
    if (rmgui_style_validate(&candidate, NULL, 0) != 0) return -1;
    *snapshot = candidate;
    return 0;
}
int rmgui_style_palette_syntax(const rmgui_style_palette_t *palette,
                    rmgui_style_syntax_t role, rmgui_color_t *out)
{
    if (out == NULL || (unsigned)role >= RMGUI_STYLE_SYNTAX_COUNT || !rmgui__style_palette_valid(palette)) return -1;
    *out = role == RMGUI_STYLE_SYNTAX_PLAIN ? rmgui__style_palette_role(palette, RMGUI_STYLE_ROLE_TEXT)
         : (palette->syntax_mask & (1u << role)) != 0 ? palette->syntax[role]
         : palette->base[syntax_slots[role]];
    return 0;
}
