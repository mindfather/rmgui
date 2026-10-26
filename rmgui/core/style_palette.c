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
/* Fixed RMGui mappings, not claims of official Base16 port fidelity. */
static const uint32_t builtin_slots[RMGUI_STYLE_SCHEME_COUNT][16] = {
 {0x090b10,0x1e2530,0x2b3543,0x4c5669,0x748497,0xe7ebf0,0xabb5c2,0xe7ebf0,0xe0a3dc,0xb7a4f7,0x5fcfc8,0x8fd6a8,0x5fcfc8,0x419fce,0x9ab8ff,0xe0a3dc},
 {0x282828,0x32302f,0x3c3836,0x665c54,0x7c6f64,0xebdbb2,0xa89984,0xebdbb2,0xfb4934,0xd79921,0xfabd2f,0xb8bb26,0x8ec07c,0x83a598,0xd3869b,0xd79921},
 {0xfbf1c7,0xf2e5bc,0xebdbb2,0xbdae93,0x928374,0x3c3836,0x665c54,0x3c3836,0x9d0006,0xb57614,0xb57614,0x79740e,0x427b58,0x076678,0x8f3f71,0xb57614},
 {0x002b36,0x073642,0x586e75,0x657b83,0x839496,0x93a1a1,0xeee8d5,0xfdf6e3,0xcb4b16,0xcb4b16,0xb58900,0x859900,0x2aa198,0x268bd2,0x6c71c4,0x6c71c4},
 {0xfdf6e3,0xeee8d5,0x93a1a1,0x839496,0x657b83,0x586e75,0x073642,0x002b36,0xcb4b16,0xcb4b16,0xb58900,0x859900,0x2aa198,0x268bd2,0x6c71c4,0x6c71c4},
 {0x1a1b26,0x16161e,0x292e42,0x414868,0x545c7e,0xc0caf5,0xa9b1d6,0xc0caf5,0xff9e64,0xff9e64,0x2ac3de,0x9ece6a,0x7dcfff,0x7aa2f7,0x9d7cd8,0xff9e64},
 {0x2e3440,0x3b4252,0x434c5e,0x4c566a,0xd8dee9,0xeceff4,0xeceff4,0x88c0d0,0x81a1c1,0xb48ead,0xa3be8c,0xa3be8c,0x88c0d0,0x81a1c1,0xb48ead,0x5e81ac},
 {0x282a36,0x44475a,0x6272a4,0x6272a4,0x6272a4,0xf8f8f2,0xf8f8f2,0xf8f8f2,0xff79c6,0xffb86c,0xf1fa8c,0x50fa7b,0x8be9fd,0xbd93f9,0xff79c6,0xffb86c},
 {0x1e1e2e,0x181825,0x313244,0x585b70,0x6c7086,0xcdd6f4,0xa6adc8,0xcdd6f4,0xf5e0dc,0xfab387,0xf9e2af,0xa6e3a1,0xb4befe,0x89b4fa,0xcba6f7,0xf5e0dc},
 {0xeff1f5,0xe6e9ef,0xdce0e8,0xacb0be,0x8c8fa1,0x4c4f69,0x5c5f77,0x4c4f69,0xdc8a78,0xfe640b,0xdf8e1d,0x40a02b,0x1e66f5,0x1e66f5,0x8839ef,0xdc8a78},
 {0xffffff,0xececec,0xc7c7c7,0x9e9e9e,0x9e9e9e,0x202020,0x686868,0x202020,0x127cd8,0x127cd8,0x005ecc,0x127cd8,0x005ecc,0x127cd8,0x127cd8,0x005ecc},
 {0xffffff,0xefefef,0xd5dadb,0x8fa3aa,0xa7b5ba,0x202020,0x3f6675,0x202020,0x137b91,0x137b91,0x107990,0x137b91,0x107990,0x137b91,0x137b91,0x107990}
};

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
int rmgui_style_palette_decode_kdl(const char *text, size_t length,
                    rmgui_style_palette_t *out, char *error, size_t error_cap)
{
    return rmgui__style_palette_parse(text, length, out, error, error_cap);
}
size_t rmgui_style_palette_encode_kdl(const rmgui_style_palette_t *palette,
                    char *out, size_t capacity)
{
    return rmgui__style_palette_write(palette, out, capacity);
}
int rmgui_style_palette_builtin(rmgui_style_scheme_t scheme, rmgui_style_palette_t *out)
{
    rmgui_style_palette_t candidate;
    rmgui_style_snapshot_t snapshot;
    size_t i;
    if (out == NULL || (unsigned)scheme >= RMGUI_STYLE_SCHEME_COUNT) return -1;
    memset(&candidate, 0, sizeof candidate);
    snapshot = *rmgui_style_builtin();
    if (rmgui_style_scheme_apply(&snapshot, scheme) != 0) return -1;
    candidate.roles = snapshot.colors;
    candidate.role_mask = 0x7ffu;
    candidate.syntax_mask = 0x1feu;
    for (i = 0; i < 16; ++i) {
        uint32_t rgb = builtin_slots[scheme][i];
        candidate.base[i] = (rmgui_color_t){(uint8_t)(rgb >> 16), (uint8_t)(rgb >> 8), (uint8_t)rgb, 255};
    }
    for (i = 0; i < RMGUI_STYLE_SYNTAX_COUNT; ++i)
        if (rmgui_style_scheme_syntax(scheme, (rmgui_style_syntax_t)i, &candidate.syntax[i]) != 0) return -1;
    *out = candidate;
    return 0;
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
