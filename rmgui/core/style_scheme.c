/* Published scheme examples in the ordinary caller-owned palette representation.
 * Palette sources (the comment beside each role names the published entry;
 * MIX(a, b, p) is `p` percent of the way from entry a to entry b):
 *   gruvbox     https://github.com/morhetz/gruvbox (colors/gruvbox.vim)
 *   solarized   https://ethanschoonover.com/solarized/ (the sixteen values)
 *   tokyo night https://github.com/folke/tokyonight.nvim
 *               (lua/tokyonight/colors/storm.lua, night.lua: the night style)
 *   nord        https://www.nordtheme.com/docs/colors-and-palettes
 *   dracula     https://github.com/dracula/dracula-theme (README palette),
 *               https://draculatheme.com/spec
 *   catppuccin  https://github.com/catppuccin/palette (palette.json v1.8.0)
 * Solarized's dark variant takes base2 for text and base1 for dim text (the
 * light variant mirrors it with base02 and base01): the published body tones
 * base0/base1 do not reach 4.5:1 on any raised face.
 *
 * Syntax overlays (PLAIN is always the text role) take each role from the
 * project's published highlight mapping:
 *   gruvbox     colors/gruvbox.vim: Statement/Keyword red, Type yellow,
 *               Function green, String green, Number purple, Comment gray,
 *               PreProc aqua, Operator Normal (the bright_* entries on dark,
 *               the faded_* entries on light)
 *   solarized   https://github.com/altercation/vim-colors-solarized
 *               (colors/solarized.vim): Statement green, Type yellow,
 *               Identifier (Function) blue, Constant (String, Number) cyan,
 *               Comment base01 on dark and base1 on light, PreProc orange,
 *               punctuation Normal (here the text role)
 *   tokyo night lua/tokyonight/groups/treesitter.lua and base.lua: @keyword
 *               purple, Type blue1, Function blue, String green, Number
 *               (Constant) orange, Comment comment, PreProc cyan,
 *               @punctuation.bracket fg_dark
 *   nord        https://github.com/nordtheme/vim (colors/nord.vim): Keyword,
 *               Type and PreProc nord9, Function nord8, String nord14, Number
 *               nord15, Comment nord3_gui_bright (#616e88), Delimiter nord6
 *   dracula     https://draculatheme.com/spec (Syntax Highlighting Rules):
 *               keywords pink, functions green, types cyan, strings yellow,
 *               numbers orange, comments comment, braces foreground; PreProc
 *               pink from https://github.com/dracula/vim
 *               (colors/dracula_base.vim)
 *   catppuccin  https://github.com/catppuccin/catppuccin
 *               (docs/style-guide.md, code editors): keywords mauve, types
 *               yellow, functions blue, strings green, numbers peach,
 *               comments overlay2, macros rosewater, braces overlay2
 */
#include "style.h"

#include "style_internal.h"

_Static_assert(RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE == 9 &&
               RMGUI_STYLE_SCHEME_AQUA == 10 && RMGUI_STYLE_SCHEME_AERO == 11 &&
               RMGUI_STYLE_SCHEME_COUNT == 12, "additive scheme vocabulary");

/* 0xRRGGBB. */
typedef uint32_t rgb_t;

/* `pct` percent of the way from `a` to `b`, per channel, rounded. */
#define MIX_CHANNEL(a, b, pct, shift)                                         \
    ((((((a) >> (shift)) & 0xffu) * (100u - (pct)) +                          \
       (((b) >> (shift)) & 0xffu) * (pct) + 50u) / 100u) << (shift))
#define MIX(a, b, pct)                                                        \
    ((rgb_t)(MIX_CHANNEL(a, b, pct, 16) | MIX_CHANNEL(a, b, pct, 8) |         \
             MIX_CHANNEL(a, b, pct, 0)))


/* Opaque RGBA literals keep examples in the public palette representation. */
#define COLOR(rgb) {(uint8_t)((rgb) >> 16), (uint8_t)((rgb) >> 8), (uint8_t)(rgb), 255}
#define SYNTAX(role) [RMGUI_STYLE_SYNTAX_##role]
typedef struct {
    char name[20];
    rmgui_style_palette_t palette;
} scheme_row_t;

static const scheme_row_t SCHEMES[RMGUI_STYLE_SCHEME_COUNT] = {
    /* AQUA/AERO roles are period reference-derived presets; art consumes roles. */
    [RMGUI_STYLE_SCHEME_DEFAULT] = {"default", {
        .base = {COLOR(0x090b10), COLOR(0x1e2530), COLOR(0x2b3543), COLOR(0x4c5669), COLOR(0x748497), COLOR(0xe7ebf0), COLOR(0xabb5c2), COLOR(0xe7ebf0), COLOR(0xe0a3dc), COLOR(0xb7a4f7), COLOR(0x5fcfc8), COLOR(0x8fd6a8), COLOR(0x5fcfc8), COLOR(0x419fce), COLOR(0x9ab8ff), COLOR(0xe0a3dc)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .syntax = {
        SYNTAX(KEYWORD) = COLOR(0x74b1e0),      /* the builtin's focus blue */
        SYNTAX(TYPE) = COLOR(0x5fcfc8),         /* teal */
        SYNTAX(FUNCTION) = COLOR(0x9ab8ff),     /* periwinkle */
        SYNTAX(STRING) = COLOR(0x8fd6a8),       /* mint */
        SYNTAX(NUMBER) = COLOR(0xb7a4f7),       /* lavender */
        SYNTAX(COMMENT) = COLOR(0x748497),      /* the builtin's control border */
        SYNTAX(PREPROCESSOR) = COLOR(0xe0a3dc), /* orchid */
        SYNTAX(PUNCTUATION) = COLOR(0xabb5c2),  /* the builtin's dim text */
    }}},
    [RMGUI_STYLE_SCHEME_GRUVBOX_DARK] = {"gruvbox-dark", {
        .base = {COLOR(0x282828), COLOR(0x32302f), COLOR(0x3c3836), COLOR(0x665c54), COLOR(0x7c6f64), COLOR(0xebdbb2), COLOR(0xa89984), COLOR(0xebdbb2), COLOR(0xfb4934), COLOR(0xd79921), COLOR(0xfabd2f), COLOR(0xb8bb26), COLOR(0x8ec07c), COLOR(0x83a598), COLOR(0xd3869b), COLOR(0xd79921)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0x282828),    /* dark0 */
        .panel = COLOR(0x32302f),         /* dark0_soft */
        .raised = COLOR(0x3c3836),        /* dark1 */
        .hover = COLOR(0x504945),         /* dark2 */
        .pressed = COLOR(0x1d2021),       /* dark0_hard */
        .text = COLOR(0xebdbb2),          /* light1 */
        .text_muted = COLOR(0xa89984),    /* light4 */
        .border = COLOR(0x665c54),        /* dark3 */
        .border_strong = COLOR(0x7c6f64), /* dark4 */
        .accent = COLOR(0xd79921),        /* neutral_yellow */
        .focus = COLOR(0x83a598),         /* bright_blue */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(MIX(0xfb4934, 0xebdbb2, 8)), /* bright_red, nudged */
        SYNTAX(TYPE) = COLOR(0xfabd2f),                      /* bright_yellow */
        SYNTAX(FUNCTION) = COLOR(0xb8bb26),                  /* bright_green */
        SYNTAX(STRING) = COLOR(0xb8bb26),                    /* bright_green */
        SYNTAX(NUMBER) = COLOR(0xd3869b),                    /* bright_purple */
        SYNTAX(COMMENT) = COLOR(0x928374),                   /* gray */
        SYNTAX(PREPROCESSOR) = COLOR(0x8ec07c),              /* bright_aqua */
        SYNTAX(PUNCTUATION) = COLOR(0xebdbb2),               /* light1 (Normal) */
    }}},
    [RMGUI_STYLE_SCHEME_GRUVBOX_LIGHT] = {"gruvbox-light", {
        .base = {COLOR(0xfbf1c7), COLOR(0xf2e5bc), COLOR(0xebdbb2), COLOR(0xbdae93), COLOR(0x928374), COLOR(0x3c3836), COLOR(0x665c54), COLOR(0x3c3836), COLOR(0x9d0006), COLOR(0xb57614), COLOR(0xb57614), COLOR(0x79740e), COLOR(0x427b58), COLOR(0x076678), COLOR(0x8f3f71), COLOR(0xb57614)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0xfbf1c7),    /* light0 */
        .panel = COLOR(0xf2e5bc),         /* light0_soft */
        .raised = COLOR(0xebdbb2),        /* light1 */
        .hover = COLOR(0xd5c4a1),         /* light2 */
        .pressed = COLOR(0xbdae93),       /* light3 */
        .text = COLOR(0x3c3836),          /* dark1 */
        .text_muted = COLOR(0x665c54),    /* dark3 */
        .border = COLOR(0xbdae93),        /* light3 */
        .border_strong = COLOR(0x928374), /* gray */
        .accent = COLOR(0xb57614),        /* faded_yellow */
        .focus = COLOR(0x076678),         /* faded_blue */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0x9d0006),                   /* faded_red */
        SYNTAX(TYPE) = COLOR(MIX(0xb57614, 0x3c3836, 29)),   /* faded_yellow, nudged */
        SYNTAX(FUNCTION) = COLOR(MIX(0x79740e, 0x3c3836, 6)), /* faded_green, nudged */
        SYNTAX(STRING) = COLOR(MIX(0x79740e, 0x3c3836, 6)),  /* faded_green, nudged */
        SYNTAX(NUMBER) = COLOR(0x8f3f71),                    /* faded_purple */
        SYNTAX(COMMENT) = COLOR(0x928374),                   /* gray */
        SYNTAX(PREPROCESSOR) = COLOR(MIX(0x427b58, 0x3c3836, 3)), /* faded_aqua, nudged */
        SYNTAX(PUNCTUATION) = COLOR(0x3c3836),               /* dark1 (Normal) */
    }}},
    [RMGUI_STYLE_SCHEME_SOLARIZED_DARK] = {"solarized-dark", {
        .base = {COLOR(0x002b36), COLOR(0x073642), COLOR(0x586e75), COLOR(0x657b83), COLOR(0x839496), COLOR(0x93a1a1), COLOR(0xeee8d5), COLOR(0xfdf6e3), COLOR(0xcb4b16), COLOR(0xcb4b16), COLOR(0xb58900), COLOR(0x859900), COLOR(0x2aa198), COLOR(0x268bd2), COLOR(0x6c71c4), COLOR(0x6c71c4)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0x002b36),    /* base03 */
        .panel = COLOR(MIX(0x002b36, 0x073642, 50)),    /* base03..base02 */
        .raised = COLOR(0x073642),                      /* base02 */
        .hover = COLOR(MIX(0x073642, 0x586e75, 25)), /* base02..base01 */
        .pressed = COLOR(MIX(0x002b36, 0x073642, 25)),  /* base03..base02 */
        .text = COLOR(0xeee8d5),                        /* base2 */
        .text_muted = COLOR(0x93a1a1),    /* base1 */
        .border = COLOR(0x586e75),                      /* base01 */
        .border_strong = COLOR(0x839496),               /* base0 */
        .accent = COLOR(0x268bd2),                      /* blue */
        .focus = COLOR(0x2aa198),                       /* cyan */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0x859900),                   /* green (Statement) */
        SYNTAX(TYPE) = COLOR(0xb58900),                      /* yellow (Type) */
        SYNTAX(FUNCTION) = COLOR(MIX(0x268bd2, 0xeee8d5, 10)), /* blue, nudged */
        SYNTAX(STRING) = COLOR(0x2aa198),                    /* cyan (Constant) */
        SYNTAX(NUMBER) = COLOR(0x2aa198),                    /* cyan (Constant) */
        SYNTAX(COMMENT) = COLOR(MIX(0x586e75, 0xeee8d5, 4)), /* base01, nudged */
        SYNTAX(PREPROCESSOR) = COLOR(MIX(0xcb4b16, 0xeee8d5, 25)), /* orange, nudged */
        SYNTAX(PUNCTUATION) = COLOR(0xeee8d5),               /* the text role (Normal) */
    }}},
    [RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT] = {"solarized-light", {
        .base = {COLOR(0xfdf6e3), COLOR(0xeee8d5), COLOR(0x93a1a1), COLOR(0x839496), COLOR(0x657b83), COLOR(0x586e75), COLOR(0x073642), COLOR(0x002b36), COLOR(0xcb4b16), COLOR(0xcb4b16), COLOR(0xb58900), COLOR(0x859900), COLOR(0x2aa198), COLOR(0x268bd2), COLOR(0x6c71c4), COLOR(0x6c71c4)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0xfdf6e3),    /* base3 */
        .panel = COLOR(MIX(0xfdf6e3, 0xeee8d5, 50)),    /* base3..base2 */
        .raised = COLOR(0xeee8d5),                      /* base2 */
        .hover = COLOR(MIX(0xeee8d5, 0x93a1a1, 15)), /* base2..base1 */
        .pressed = COLOR(MIX(0xfdf6e3, 0xeee8d5, 25)),  /* base3..base2 */
        .text = COLOR(0x073642),                        /* base02 */
        .text_muted = COLOR(0x586e75),    /* base01 */
        .border = COLOR(0x93a1a1),                      /* base1 */
        .border_strong = COLOR(0x657b83),               /* base00 */
        .accent = COLOR(0x268bd2),                      /* blue */
        .focus = COLOR(0x6c71c4),                       /* violet */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(MIX(0x859900, 0x073642, 31)), /* green, nudged */
        SYNTAX(TYPE) = COLOR(MIX(0xb58900, 0x073642, 30)),   /* yellow, nudged */
        SYNTAX(FUNCTION) = COLOR(MIX(0x268bd2, 0x073642, 24)), /* blue, nudged */
        SYNTAX(STRING) = COLOR(MIX(0x2aa198, 0x073642, 34)), /* cyan, nudged */
        SYNTAX(NUMBER) = COLOR(MIX(0x2aa198, 0x073642, 34)), /* cyan, nudged */
        SYNTAX(COMMENT) = COLOR(MIX(0x93a1a1, 0x073642, 14)), /* base1, nudged */
        SYNTAX(PREPROCESSOR) = COLOR(MIX(0xcb4b16, 0x073642, 4)), /* orange, nudged */
        SYNTAX(PUNCTUATION) = COLOR(0x073642),               /* the text role (Normal) */
    }}},
    [RMGUI_STYLE_SCHEME_TOKYO_NIGHT] = {"tokyo-night", {
        .base = {COLOR(0x1a1b26), COLOR(0x16161e), COLOR(0x292e42), COLOR(0x414868), COLOR(0x545c7e), COLOR(0xc0caf5), COLOR(0xa9b1d6), COLOR(0xc0caf5), COLOR(0xff9e64), COLOR(0xff9e64), COLOR(0x2ac3de), COLOR(0x9ece6a), COLOR(0x7dcfff), COLOR(0x7aa2f7), COLOR(0x9d7cd8), COLOR(0xff9e64)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0x1a1b26),    /* bg */
        .panel = COLOR(0x16161e),         /* bg_dark */
        .raised = COLOR(0x292e42),        /* bg_highlight */
        .hover = COLOR(0x3b4261),         /* fg_gutter */
        .pressed = COLOR(0x0c0e14),       /* bg_dark1 */
        .text = COLOR(0xc0caf5),          /* fg */
        .text_muted = COLOR(0xa9b1d6),    /* fg_dark */
        .border = COLOR(0x414868),        /* terminal_black */
        .border_strong = COLOR(0x545c7e), /* dark3 */
        .accent = COLOR(0x7aa2f7),        /* blue */
        .focus = COLOR(0x7dcfff),         /* cyan */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0x9d7cd8),                   /* purple (@keyword) */
        SYNTAX(TYPE) = COLOR(0x2ac3de),                      /* blue1 */
        SYNTAX(FUNCTION) = COLOR(0x7aa2f7),                  /* blue */
        SYNTAX(STRING) = COLOR(0x9ece6a),                    /* green */
        SYNTAX(NUMBER) = COLOR(0xff9e64),                    /* orange (Constant) */
        SYNTAX(COMMENT) = COLOR(MIX(0x565f89, 0xc0caf5, 6)), /* comment, nudged */
        SYNTAX(PREPROCESSOR) = COLOR(0x7dcfff),              /* cyan */
        SYNTAX(PUNCTUATION) = COLOR(0xa9b1d6),               /* fg_dark (brackets) */
    }}},
    [RMGUI_STYLE_SCHEME_NORD] = {"nord", {
        .base = {COLOR(0x2e3440), COLOR(0x3b4252), COLOR(0x434c5e), COLOR(0x4c566a), COLOR(0xd8dee9), COLOR(0xeceff4), COLOR(0xeceff4), COLOR(0x88c0d0), COLOR(0x81a1c1), COLOR(0xb48ead), COLOR(0xa3be8c), COLOR(0xa3be8c), COLOR(0x88c0d0), COLOR(0x81a1c1), COLOR(0xb48ead), COLOR(0x5e81ac)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0x2e3440),    /* nord0 */
        .panel = COLOR(0x3b4252),         /* nord1 */
        .raised = COLOR(0x434c5e),        /* nord2 */
        .hover = COLOR(0x4c566a),         /* nord3 */
        .pressed = COLOR(0x3b4252),       /* nord1 */
        .text = COLOR(0xeceff4),          /* nord6 */
        .text_muted = COLOR(0xd8dee9),    /* nord4 */
        .border = COLOR(0x4c566a),        /* nord3 */
        .border_strong = COLOR(0x81a1c1), /* nord9 */
        .accent = COLOR(0x5e81ac),        /* nord10 */
        .focus = COLOR(0x88c0d0),         /* nord8 */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0x81a1c1),                   /* nord9 */
        SYNTAX(TYPE) = COLOR(0x81a1c1),                      /* nord9 */
        SYNTAX(FUNCTION) = COLOR(0x88c0d0),                  /* nord8 */
        SYNTAX(STRING) = COLOR(0xa3be8c),                    /* nord14 */
        SYNTAX(NUMBER) = COLOR(MIX(0xb48ead, 0xeceff4, 3)),  /* nord15, nudged */
        SYNTAX(COMMENT) = COLOR(MIX(0x616e88, 0xeceff4, 12)), /* nord3 bright, nudged */
        SYNTAX(PREPROCESSOR) = COLOR(0x81a1c1),              /* nord9 */
        SYNTAX(PUNCTUATION) = COLOR(0xeceff4),               /* nord6 (Delimiter) */
    }}},
    [RMGUI_STYLE_SCHEME_DRACULA] = {"dracula", {
        .base = {COLOR(0x282a36), COLOR(0x44475a), COLOR(0x6272a4), COLOR(0x6272a4), COLOR(0x6272a4), COLOR(0xf8f8f2), COLOR(0xf8f8f2), COLOR(0xf8f8f2), COLOR(0xff79c6), COLOR(0xffb86c), COLOR(0xf1fa8c), COLOR(0x50fa7b), COLOR(0x8be9fd), COLOR(0xbd93f9), COLOR(0xff79c6), COLOR(0xffb86c)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0x282a36),    /* background */
        .panel = COLOR(MIX(0x282a36, 0x44475a, 35)),    /* background..current line */
        .raised = COLOR(0x44475a),                      /* current line */
        .hover = COLOR(MIX(0x44475a, 0x6272a4, 35)), /* current line..comment */
        .pressed = COLOR(MIX(0x282a36, 0x44475a, 15)),  /* background..current line */
        .text = COLOR(0xf8f8f2),                        /* foreground */
        .text_muted = COLOR(MIX(0xf8f8f2, 0x6272a4, 45)), /* foreground..comment */
        .border = COLOR(0x6272a4),                      /* comment */
        .border_strong = COLOR(MIX(0x6272a4, 0xf8f8f2, 30)), /* comment..foreground */
        .accent = COLOR(0xbd93f9),                      /* purple */
        .focus = COLOR(0xff79c6),                       /* pink */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0xff79c6),                   /* pink */
        SYNTAX(TYPE) = COLOR(0x8be9fd),                      /* cyan */
        SYNTAX(FUNCTION) = COLOR(0x50fa7b),                  /* green */
        SYNTAX(STRING) = COLOR(0xf1fa8c),                    /* yellow */
        SYNTAX(NUMBER) = COLOR(0xffb86c),                    /* orange */
        SYNTAX(COMMENT) = COLOR(0x6272a4),                   /* comment */
        SYNTAX(PREPROCESSOR) = COLOR(0xff79c6),              /* pink (PreProc) */
        SYNTAX(PUNCTUATION) = COLOR(0xf8f8f2),               /* foreground */
    }}},
    [RMGUI_STYLE_SCHEME_CATPPUCCIN_MOCHA] = {"catppuccin-mocha", {
        .base = {COLOR(0x1e1e2e), COLOR(0x181825), COLOR(0x313244), COLOR(0x585b70), COLOR(0x6c7086), COLOR(0xcdd6f4), COLOR(0xa6adc8), COLOR(0xcdd6f4), COLOR(0xf5e0dc), COLOR(0xfab387), COLOR(0xf9e2af), COLOR(0xa6e3a1), COLOR(0xb4befe), COLOR(0x89b4fa), COLOR(0xcba6f7), COLOR(0xf5e0dc)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0x1e1e2e),    /* base */
        .panel = COLOR(0x181825),         /* mantle */
        .raised = COLOR(0x313244),        /* surface0 */
        .hover = COLOR(0x45475a),         /* surface1 */
        .pressed = COLOR(0x11111b),       /* crust */
        .text = COLOR(0xcdd6f4),          /* text */
        .text_muted = COLOR(0xa6adc8),    /* subtext0 */
        .border = COLOR(0x585b70),        /* surface2 */
        .border_strong = COLOR(0x6c7086), /* overlay0 */
        .accent = COLOR(0xcba6f7),        /* mauve */
        .focus = COLOR(0xb4befe),         /* lavender */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0xcba6f7),                   /* mauve */
        SYNTAX(TYPE) = COLOR(0xf9e2af),                      /* yellow */
        SYNTAX(FUNCTION) = COLOR(0x89b4fa),                  /* blue */
        SYNTAX(STRING) = COLOR(0xa6e3a1),                    /* green */
        SYNTAX(NUMBER) = COLOR(0xfab387),                    /* peach */
        SYNTAX(COMMENT) = COLOR(0x9399b2),                   /* overlay2 */
        SYNTAX(PREPROCESSOR) = COLOR(0xf5e0dc),              /* rosewater (macros) */
        SYNTAX(PUNCTUATION) = COLOR(0x9399b2),               /* overlay2 */
    }}},
    [RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE] = {"catppuccin-latte", {
        .base = {COLOR(0xeff1f5), COLOR(0xe6e9ef), COLOR(0xdce0e8), COLOR(0xacb0be), COLOR(0x8c8fa1), COLOR(0x4c4f69), COLOR(0x5c5f77), COLOR(0x4c4f69), COLOR(0xdc8a78), COLOR(0xfe640b), COLOR(0xdf8e1d), COLOR(0x40a02b), COLOR(0x1e66f5), COLOR(0x1e66f5), COLOR(0x8839ef), COLOR(0xdc8a78)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0xeff1f5),    /* base */
        .panel = COLOR(0xe6e9ef),                       /* mantle */
        .raised = COLOR(0xdce0e8),                      /* crust */
        .hover = COLOR(MIX(0xdce0e8, 0xccd0da, 50)), /* crust..surface0 */
        .pressed = COLOR(0xccd0da),                     /* surface0 */
        .text = COLOR(0x4c4f69),                        /* text */
        .text_muted = COLOR(0x5c5f77),    /* subtext1 */
        .border = COLOR(0xacb0be),                      /* surface2 */
        .border_strong = COLOR(0x8c8fa1),               /* overlay1 */
        .accent = COLOR(0x8839ef),                      /* mauve */
        .focus = COLOR(0x1e66f5),                       /* blue */
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0x8839ef),                   /* mauve */
        SYNTAX(TYPE) = COLOR(MIX(0xdf8e1d, 0x4c4f69, 60)),   /* yellow, nudged */
        SYNTAX(FUNCTION) = COLOR(MIX(0x1e66f5, 0x4c4f69, 7)), /* blue, nudged */
        SYNTAX(STRING) = COLOR(MIX(0x40a02b, 0x4c4f69, 48)), /* green, nudged */
        SYNTAX(NUMBER) = COLOR(MIX(0xfe640b, 0x4c4f69, 50)), /* peach, nudged */
        SYNTAX(COMMENT) = COLOR(0x7c7f93),                   /* overlay2 */
        SYNTAX(PREPROCESSOR) = COLOR(MIX(0xdc8a78, 0x4c4f69, 61)), /* rosewater, nudged */
        SYNTAX(PUNCTUATION) = COLOR(MIX(0x7c7f93, 0x4c4f69, 39)), /* overlay2, nudged */
    }}},
    [RMGUI_STYLE_SCHEME_AQUA] = {"aqua", {
        .base = {COLOR(0xffffff), COLOR(0xececec), COLOR(0xc7c7c7), COLOR(0xbfbfbf), COLOR(0x9e9e9e), COLOR(0x202020), COLOR(0x686868), COLOR(0x202020), COLOR(0x64b4ec), COLOR(0x64b4ec), COLOR(0x3a75d4), COLOR(0x64b4ec), COLOR(0x3a75d4), COLOR(0x64b4ec), COLOR(0x64b4ec), COLOR(0x3a75d4)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0xffffff),
        .panel = COLOR(0xececec),
        .raised = COLOR(0xc7c7c7),
        .hover = COLOR(0xd3d3d3),
        .pressed = COLOR(0xcbcbcb),
        .text = COLOR(0x202020),
        .text_muted = COLOR(0x686868),
        .border = COLOR(0xbfbfbf),
        .border_strong = COLOR(0x9e9e9e),
        .accent = COLOR(0x64b4ec),
        .focus = COLOR(0x3a75d4),
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(MIX(0x93c4f5, 0x202020, 60)),
        SYNTAX(TYPE) = COLOR(MIX(0x93c4f5, 0x202020, 65)),
        SYNTAX(FUNCTION) = COLOR(MIX(0x93c4f5, 0x202020, 55)),
        SYNTAX(STRING) = COLOR(MIX(0x93c4f5, 0x202020, 70)),
        SYNTAX(NUMBER) = COLOR(MIX(0x93c4f5, 0x202020, 60)),
        SYNTAX(COMMENT) = COLOR(0x686868),
        SYNTAX(PREPROCESSOR) = COLOR(MIX(0x93c4f5, 0x202020, 65)),
        SYNTAX(PUNCTUATION) = COLOR(0x202020),
    }}},
    [RMGUI_STYLE_SCHEME_AERO] = {"aero", {
        .base = {COLOR(0xffffff), COLOR(0xefefef), COLOR(0xd5dadb), COLOR(0x8fa3aa), COLOR(0xa7b5ba), COLOR(0x202020), COLOR(0x3f6675), COLOR(0x202020), COLOR(0x137b91), COLOR(0xd7f589), COLOR(0x107990), COLOR(0x30783c), COLOR(0x107990), COLOR(0x137b91), COLOR(0x137b91), COLOR(0x107990)},
        .role_mask = 0x7ffu, .syntax_mask = 0x1feu,
        .roles = {
        .background = COLOR(0xffffff),
        .panel = COLOR(MIX(0xdfdfdf, 0xffffff, 50)),
        .raised = COLOR(MIX(0xdfdfdf, 0x137b91, 5)),
        .hover = COLOR(MIX(0xdfdfdf, 0x137b91, 10)),
        .pressed = COLOR(MIX(0xdfdfdf, 0x137b91, 20)),
        .text = COLOR(0x202020),
        .text_muted = COLOR(0x3f6675),
        .border = COLOR(MIX(0xdfdfdf, 0x3f6675, 50)),
        .border_strong = COLOR(MIX(0xdfdfdf, 0x3f6675, 35)),
        .accent = COLOR(0x137b91),
        .focus = COLOR(0x107990),
    }, .syntax = {
        SYNTAX(KEYWORD) = COLOR(0x137b91),
        SYNTAX(TYPE) = COLOR(MIX(0x137b91, 0x202020, 30)),
        SYNTAX(FUNCTION) = COLOR(0x107990),
        SYNTAX(STRING) = COLOR(0x30783c),
        SYNTAX(NUMBER) = COLOR(0x807000),
        SYNTAX(COMMENT) = COLOR(0x3f6675),
        SYNTAX(PREPROCESSOR) = COLOR(MIX(0x137b91, 0x202020, 35)),
        SYNTAX(PUNCTUATION) = COLOR(0x202020),
    }}},
};

int rmgui_style_palette_builtin(rmgui_style_scheme_t scheme, rmgui_style_palette_t *out)
{
    if (out == NULL || (unsigned)scheme >= RMGUI_STYLE_SCHEME_COUNT) return -1;
    *out = SCHEMES[scheme].palette;
    if (scheme == RMGUI_STYLE_SCHEME_DEFAULT)
        out->roles = rmgui_style_builtin()->colors;
    out->syntax[RMGUI_STYLE_SYNTAX_PLAIN] = out->roles.text;
    return 0;
}

const char *rmgui_style_scheme_name(rmgui_style_scheme_t scheme)
{
    return (unsigned)scheme < (unsigned)RMGUI_STYLE_SCHEME_COUNT
               ? SCHEMES[scheme].name : NULL;
}

int rmgui__style_scheme_find(const char *name, rmgui_style_scheme_t *out)
{
    int scheme;
    for (scheme = 0; scheme < (int)RMGUI_STYLE_SCHEME_COUNT; ++scheme) {
        const char *spelled = SCHEMES[scheme].name;
        size_t i = 0;
        while (spelled[i] != '\0' &&
               name[i] == (spelled[i] == '-' ? '_' : spelled[i]))
            ++i;
        if (spelled[i] == '\0' && name[i] == '\0') {
            *out = (rmgui_style_scheme_t)scheme;
            return 0;
        }
    }
    return -1;
}

int rmgui_style_scheme_apply(rmgui_style_snapshot_t *snapshot,
                             rmgui_style_scheme_t scheme)
{
    if (snapshot == NULL || (unsigned)scheme >= RMGUI_STYLE_SCHEME_COUNT)
        return -1;
    snapshot->colors = scheme == RMGUI_STYLE_SCHEME_DEFAULT
        ? rmgui_style_builtin()->colors : SCHEMES[scheme].palette.roles;
    snapshot->scheme = (uint8_t)scheme;
    return 0;
}

int rmgui_style_scheme_syntax(rmgui_style_scheme_t scheme,
                              rmgui_style_syntax_t role, rmgui_color_t *out)
{
    if (out == NULL || (unsigned)role >= RMGUI_STYLE_SYNTAX_COUNT ||
        (unsigned)scheme >= RMGUI_STYLE_SCHEME_COUNT)
        return -1;
    if (scheme == RMGUI_STYLE_SCHEME_DEFAULT && role == RMGUI_STYLE_SYNTAX_PLAIN) {
        *out = rmgui_style_builtin()->colors.text;
        return 0;
    }
    return rmgui_style_palette_syntax(&SCHEMES[scheme].palette, role, out);
}
