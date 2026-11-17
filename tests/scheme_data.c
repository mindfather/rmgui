#include <rmgui/style_palette.h>
#include <rmgui/skin.h>
#include <rmgui/skin_builtin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "scheme_data:%d: %s\n", __LINE__, #x); exit(1); } } while (0)

/* Independent RGB reference for the published role and syntax contract. */
/* 0xRRGGBB. */
typedef uint32_t rgb_t;

/* `pct` percent of the way from `a` to `b`, per channel, rounded. */
#define MIX_CHANNEL(a, b, pct, shift)                                         \
    ((((((a) >> (shift)) & 0xffu) * (100u - (pct)) +                          \
       (((b) >> (shift)) & 0xffu) * (pct) + 50u) / 100u) << (shift))
#define MIX(a, b, pct)                                                        \
    ((rgb_t)(MIX_CHANNEL(a, b, pct, 16) | MIX_CHANNEL(a, b, pct, 8) |         \
             MIX_CHANNEL(a, b, pct, 0)))


/* One colour token per palette role. */
typedef struct {
    rgb_t background, panel, raised, hover, pressed;
    rgb_t text, text_muted;
    rgb_t border, border_strong;
    rgb_t accent, focus;
} scheme_roles_t;

/* A designated index into scheme_row_t.syntax. */
#define SYNTAX(role) [RMGUI_STYLE_SYNTAX_##role]

typedef struct {
    char name[20];
    scheme_roles_t roles;
    rgb_t syntax[RMGUI_STYLE_SYNTAX_COUNT]; /* PLAIN reads the text role. */
} scheme_row_t;

static const scheme_row_t SCHEMES[RMGUI_STYLE_SCHEME_COUNT] = {
    /* AQUA/AERO roles are period reference-derived presets; art consumes roles. */
    [RMGUI_STYLE_SCHEME_DEFAULT] = {"default", {0}, {
        SYNTAX(KEYWORD) = 0x74b1e0,      /* the builtin's focus blue */
        SYNTAX(TYPE) = 0x5fcfc8,         /* teal */
        SYNTAX(FUNCTION) = 0x9ab8ff,     /* periwinkle */
        SYNTAX(STRING) = 0x8fd6a8,       /* mint */
        SYNTAX(NUMBER) = 0xb7a4f7,       /* lavender */
        SYNTAX(COMMENT) = 0x748497,      /* the builtin's control border */
        SYNTAX(PREPROCESSOR) = 0xe0a3dc, /* orchid */
        SYNTAX(PUNCTUATION) = 0xabb5c2,  /* the builtin's dim text */
    }},
    [RMGUI_STYLE_SCHEME_GRUVBOX_DARK] = {"gruvbox-dark", {
        .background = 0x282828,    /* dark0 */
        .panel = 0x32302f,         /* dark0_soft */
        .raised = 0x3c3836,        /* dark1 */
        .hover = 0x504945,         /* dark2 */
        .pressed = 0x1d2021,       /* dark0_hard */
        .text = 0xebdbb2,          /* light1 */
        .text_muted = 0xa89984,    /* light4 */
        .border = 0x665c54,        /* dark3 */
        .border_strong = 0x7c6f64, /* dark4 */
        .accent = 0xd79921,        /* neutral_yellow */
        .focus = 0x83a598,         /* bright_blue */
    }, {
        SYNTAX(KEYWORD) = MIX(0xfb4934, 0xebdbb2, 8), /* bright_red, nudged */
        SYNTAX(TYPE) = 0xfabd2f,                      /* bright_yellow */
        SYNTAX(FUNCTION) = 0xb8bb26,                  /* bright_green */
        SYNTAX(STRING) = 0xb8bb26,                    /* bright_green */
        SYNTAX(NUMBER) = 0xd3869b,                    /* bright_purple */
        SYNTAX(COMMENT) = 0x928374,                   /* gray */
        SYNTAX(PREPROCESSOR) = 0x8ec07c,              /* bright_aqua */
        SYNTAX(PUNCTUATION) = 0xebdbb2,               /* light1 (Normal) */
    }},
    [RMGUI_STYLE_SCHEME_GRUVBOX_LIGHT] = {"gruvbox-light", {
        .background = 0xfbf1c7,    /* light0 */
        .panel = 0xf2e5bc,         /* light0_soft */
        .raised = 0xebdbb2,        /* light1 */
        .hover = 0xd5c4a1,         /* light2 */
        .pressed = 0xbdae93,       /* light3 */
        .text = 0x3c3836,          /* dark1 */
        .text_muted = 0x665c54,    /* dark3 */
        .border = 0xbdae93,        /* light3 */
        .border_strong = 0x928374, /* gray */
        .accent = 0xb57614,        /* faded_yellow */
        .focus = 0x076678,         /* faded_blue */
    }, {
        SYNTAX(KEYWORD) = 0x9d0006,                   /* faded_red */
        SYNTAX(TYPE) = MIX(0xb57614, 0x3c3836, 29),   /* faded_yellow, nudged */
        SYNTAX(FUNCTION) = MIX(0x79740e, 0x3c3836, 6), /* faded_green, nudged */
        SYNTAX(STRING) = MIX(0x79740e, 0x3c3836, 6),  /* faded_green, nudged */
        SYNTAX(NUMBER) = 0x8f3f71,                    /* faded_purple */
        SYNTAX(COMMENT) = 0x928374,                   /* gray */
        SYNTAX(PREPROCESSOR) = MIX(0x427b58, 0x3c3836, 3), /* faded_aqua, nudged */
        SYNTAX(PUNCTUATION) = 0x3c3836,               /* dark1 (Normal) */
    }},
    [RMGUI_STYLE_SCHEME_SOLARIZED_DARK] = {"solarized-dark", {
        .background = 0x002b36,    /* base03 */
        .panel = MIX(0x002b36, 0x073642, 50),    /* base03..base02 */
        .raised = 0x073642,                      /* base02 */
        .hover = MIX(0x073642, 0x586e75, 25), /* base02..base01 */
        .pressed = MIX(0x002b36, 0x073642, 25),  /* base03..base02 */
        .text = 0xeee8d5,                        /* base2 */
        .text_muted = 0x93a1a1,    /* base1 */
        .border = 0x586e75,                      /* base01 */
        .border_strong = 0x839496,               /* base0 */
        .accent = 0x268bd2,                      /* blue */
        .focus = 0x2aa198,                       /* cyan */
    }, {
        SYNTAX(KEYWORD) = 0x859900,                   /* green (Statement) */
        SYNTAX(TYPE) = 0xb58900,                      /* yellow (Type) */
        SYNTAX(FUNCTION) = MIX(0x268bd2, 0xeee8d5, 10), /* blue, nudged */
        SYNTAX(STRING) = 0x2aa198,                    /* cyan (Constant) */
        SYNTAX(NUMBER) = 0x2aa198,                    /* cyan (Constant) */
        SYNTAX(COMMENT) = MIX(0x586e75, 0xeee8d5, 4), /* base01, nudged */
        SYNTAX(PREPROCESSOR) = MIX(0xcb4b16, 0xeee8d5, 25), /* orange, nudged */
        SYNTAX(PUNCTUATION) = 0xeee8d5,               /* the text role (Normal) */
    }},
    [RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT] = {"solarized-light", {
        .background = 0xfdf6e3,    /* base3 */
        .panel = MIX(0xfdf6e3, 0xeee8d5, 50),    /* base3..base2 */
        .raised = 0xeee8d5,                      /* base2 */
        .hover = MIX(0xeee8d5, 0x93a1a1, 15), /* base2..base1 */
        .pressed = MIX(0xfdf6e3, 0xeee8d5, 25),  /* base3..base2 */
        .text = 0x073642,                        /* base02 */
        .text_muted = 0x586e75,    /* base01 */
        .border = 0x93a1a1,                      /* base1 */
        .border_strong = 0x657b83,               /* base00 */
        .accent = 0x268bd2,                      /* blue */
        .focus = 0x6c71c4,                       /* violet */
    }, {
        SYNTAX(KEYWORD) = MIX(0x859900, 0x073642, 31), /* green, nudged */
        SYNTAX(TYPE) = MIX(0xb58900, 0x073642, 30),   /* yellow, nudged */
        SYNTAX(FUNCTION) = MIX(0x268bd2, 0x073642, 24), /* blue, nudged */
        SYNTAX(STRING) = MIX(0x2aa198, 0x073642, 34), /* cyan, nudged */
        SYNTAX(NUMBER) = MIX(0x2aa198, 0x073642, 34), /* cyan, nudged */
        SYNTAX(COMMENT) = MIX(0x93a1a1, 0x073642, 14), /* base1, nudged */
        SYNTAX(PREPROCESSOR) = MIX(0xcb4b16, 0x073642, 4), /* orange, nudged */
        SYNTAX(PUNCTUATION) = 0x073642,               /* the text role (Normal) */
    }},
    [RMGUI_STYLE_SCHEME_TOKYO_NIGHT] = {"tokyo-night", {
        .background = 0x1a1b26,    /* bg */
        .panel = 0x16161e,         /* bg_dark */
        .raised = 0x292e42,        /* bg_highlight */
        .hover = 0x3b4261,         /* fg_gutter */
        .pressed = 0x0c0e14,       /* bg_dark1 */
        .text = 0xc0caf5,          /* fg */
        .text_muted = 0xa9b1d6,    /* fg_dark */
        .border = 0x414868,        /* terminal_black */
        .border_strong = 0x545c7e, /* dark3 */
        .accent = 0x7aa2f7,        /* blue */
        .focus = 0x7dcfff,         /* cyan */
    }, {
        SYNTAX(KEYWORD) = 0x9d7cd8,                   /* purple (@keyword) */
        SYNTAX(TYPE) = 0x2ac3de,                      /* blue1 */
        SYNTAX(FUNCTION) = 0x7aa2f7,                  /* blue */
        SYNTAX(STRING) = 0x9ece6a,                    /* green */
        SYNTAX(NUMBER) = 0xff9e64,                    /* orange (Constant) */
        SYNTAX(COMMENT) = MIX(0x565f89, 0xc0caf5, 6), /* comment, nudged */
        SYNTAX(PREPROCESSOR) = 0x7dcfff,              /* cyan */
        SYNTAX(PUNCTUATION) = 0xa9b1d6,               /* fg_dark (brackets) */
    }},
    [RMGUI_STYLE_SCHEME_NORD] = {"nord", {
        .background = 0x2e3440,    /* nord0 */
        .panel = 0x3b4252,         /* nord1 */
        .raised = 0x434c5e,        /* nord2 */
        .hover = 0x4c566a,         /* nord3 */
        .pressed = 0x3b4252,       /* nord1 */
        .text = 0xeceff4,          /* nord6 */
        .text_muted = 0xd8dee9,    /* nord4 */
        .border = 0x4c566a,        /* nord3 */
        .border_strong = 0x81a1c1, /* nord9 */
        .accent = 0x5e81ac,        /* nord10 */
        .focus = 0x88c0d0,         /* nord8 */
    }, {
        SYNTAX(KEYWORD) = 0x81a1c1,                   /* nord9 */
        SYNTAX(TYPE) = 0x81a1c1,                      /* nord9 */
        SYNTAX(FUNCTION) = 0x88c0d0,                  /* nord8 */
        SYNTAX(STRING) = 0xa3be8c,                    /* nord14 */
        SYNTAX(NUMBER) = MIX(0xb48ead, 0xeceff4, 3),  /* nord15, nudged */
        SYNTAX(COMMENT) = MIX(0x616e88, 0xeceff4, 12), /* nord3 bright, nudged */
        SYNTAX(PREPROCESSOR) = 0x81a1c1,              /* nord9 */
        SYNTAX(PUNCTUATION) = 0xeceff4,               /* nord6 (Delimiter) */
    }},
    [RMGUI_STYLE_SCHEME_DRACULA] = {"dracula", {
        .background = 0x282a36,    /* background */
        .panel = MIX(0x282a36, 0x44475a, 35),    /* background..current line */
        .raised = 0x44475a,                      /* current line */
        .hover = MIX(0x44475a, 0x6272a4, 35), /* current line..comment */
        .pressed = MIX(0x282a36, 0x44475a, 15),  /* background..current line */
        .text = 0xf8f8f2,                        /* foreground */
        .text_muted = MIX(0xf8f8f2, 0x6272a4, 45), /* foreground..comment */
        .border = 0x6272a4,                      /* comment */
        .border_strong = MIX(0x6272a4, 0xf8f8f2, 30), /* comment..foreground */
        .accent = 0xbd93f9,                      /* purple */
        .focus = 0xff79c6,                       /* pink */
    }, {
        SYNTAX(KEYWORD) = 0xff79c6,                   /* pink */
        SYNTAX(TYPE) = 0x8be9fd,                      /* cyan */
        SYNTAX(FUNCTION) = 0x50fa7b,                  /* green */
        SYNTAX(STRING) = 0xf1fa8c,                    /* yellow */
        SYNTAX(NUMBER) = 0xffb86c,                    /* orange */
        SYNTAX(COMMENT) = 0x6272a4,                   /* comment */
        SYNTAX(PREPROCESSOR) = 0xff79c6,              /* pink (PreProc) */
        SYNTAX(PUNCTUATION) = 0xf8f8f2,               /* foreground */
    }},
    [RMGUI_STYLE_SCHEME_CATPPUCCIN_MOCHA] = {"catppuccin-mocha", {
        .background = 0x1e1e2e,    /* base */
        .panel = 0x181825,         /* mantle */
        .raised = 0x313244,        /* surface0 */
        .hover = 0x45475a,         /* surface1 */
        .pressed = 0x11111b,       /* crust */
        .text = 0xcdd6f4,          /* text */
        .text_muted = 0xa6adc8,    /* subtext0 */
        .border = 0x585b70,        /* surface2 */
        .border_strong = 0x6c7086, /* overlay0 */
        .accent = 0xcba6f7,        /* mauve */
        .focus = 0xb4befe,         /* lavender */
    }, {
        SYNTAX(KEYWORD) = 0xcba6f7,                   /* mauve */
        SYNTAX(TYPE) = 0xf9e2af,                      /* yellow */
        SYNTAX(FUNCTION) = 0x89b4fa,                  /* blue */
        SYNTAX(STRING) = 0xa6e3a1,                    /* green */
        SYNTAX(NUMBER) = 0xfab387,                    /* peach */
        SYNTAX(COMMENT) = 0x9399b2,                   /* overlay2 */
        SYNTAX(PREPROCESSOR) = 0xf5e0dc,              /* rosewater (macros) */
        SYNTAX(PUNCTUATION) = 0x9399b2,               /* overlay2 */
    }},
    [RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE] = {"catppuccin-latte", {
        .background = 0xeff1f5,    /* base */
        .panel = 0xe6e9ef,                       /* mantle */
        .raised = 0xdce0e8,                      /* crust */
        .hover = MIX(0xdce0e8, 0xccd0da, 50), /* crust..surface0 */
        .pressed = 0xccd0da,                     /* surface0 */
        .text = 0x4c4f69,                        /* text */
        .text_muted = 0x5c5f77,    /* subtext1 */
        .border = 0xacb0be,                      /* surface2 */
        .border_strong = 0x8c8fa1,               /* overlay1 */
        .accent = 0x8839ef,                      /* mauve */
        .focus = 0x1e66f5,                       /* blue */
    }, {
        SYNTAX(KEYWORD) = 0x8839ef,                   /* mauve */
        SYNTAX(TYPE) = MIX(0xdf8e1d, 0x4c4f69, 60),   /* yellow, nudged */
        SYNTAX(FUNCTION) = MIX(0x1e66f5, 0x4c4f69, 7), /* blue, nudged */
        SYNTAX(STRING) = MIX(0x40a02b, 0x4c4f69, 48), /* green, nudged */
        SYNTAX(NUMBER) = MIX(0xfe640b, 0x4c4f69, 50), /* peach, nudged */
        SYNTAX(COMMENT) = 0x7c7f93,                   /* overlay2 */
        SYNTAX(PREPROCESSOR) = MIX(0xdc8a78, 0x4c4f69, 61), /* rosewater, nudged */
        SYNTAX(PUNCTUATION) = MIX(0x7c7f93, 0x4c4f69, 39), /* overlay2, nudged */
    }},
    [RMGUI_STYLE_SCHEME_AQUA] = {"aqua", {
        .background = 0xffffff,
        .panel = 0xececec,
        .raised = 0xc7c7c7,
        .hover = 0xd3d3d3,
        .pressed = 0xcbcbcb,
        .text = 0x202020,
        .text_muted = 0x686868,
        .border = 0xbfbfbf,
        .border_strong = 0x9e9e9e,
        .accent = 0x64b4ec,
        .focus = 0x3a75d4,
    }, {
        SYNTAX(KEYWORD) = MIX(0x93c4f5, 0x202020, 60),
        SYNTAX(TYPE) = MIX(0x93c4f5, 0x202020, 65),
        SYNTAX(FUNCTION) = MIX(0x93c4f5, 0x202020, 55),
        SYNTAX(STRING) = MIX(0x93c4f5, 0x202020, 70),
        SYNTAX(NUMBER) = MIX(0x93c4f5, 0x202020, 60),
        SYNTAX(COMMENT) = 0x686868,
        SYNTAX(PREPROCESSOR) = MIX(0x93c4f5, 0x202020, 65),
        SYNTAX(PUNCTUATION) = 0x202020,
    }},
    [RMGUI_STYLE_SCHEME_AERO] = {"aero", {
        .background = 0xffffff,
        .panel = MIX(0xdfdfdf, 0xffffff, 50),
        .raised = MIX(0xdfdfdf, 0x137b91, 5),
        .hover = MIX(0xdfdfdf, 0x137b91, 10),
        .pressed = MIX(0xdfdfdf, 0x137b91, 20),
        .text = 0x202020,
        .text_muted = 0x3f6675,
        .border = MIX(0xdfdfdf, 0x3f6675, 50),
        .border_strong = MIX(0xdfdfdf, 0x3f6675, 35),
        .accent = 0x137b91,
        .focus = 0x107990,
    }, {
        SYNTAX(KEYWORD) = 0x137b91,
        SYNTAX(TYPE) = MIX(0x137b91, 0x202020, 30),
        SYNTAX(FUNCTION) = 0x107990,
        SYNTAX(STRING) = 0x30783c,
        SYNTAX(NUMBER) = 0x807000,
        SYNTAX(COMMENT) = 0x3f6675,
        SYNTAX(PREPROCESSOR) = MIX(0x137b91, 0x202020, 35),
        SYNTAX(PUNCTUATION) = 0x202020,
    }},
};

static rmgui_color_t opaque(rgb_t c)
{
    rmgui_color_t color = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255};
    return color;
}

static const char *reference_name(rmgui_style_scheme_t scheme)
{
    return (unsigned)scheme < (unsigned)RMGUI_STYLE_SCHEME_COUNT
               ? SCHEMES[scheme].name : NULL;
}

static int reference_apply(rmgui_style_snapshot_t *snapshot,
                             rmgui_style_scheme_t scheme)
{
    const scheme_roles_t *roles;
    if (snapshot == NULL || (unsigned)scheme >= (unsigned)RMGUI_STYLE_SCHEME_COUNT)
        return -1;
    if (scheme == RMGUI_STYLE_SCHEME_DEFAULT) {
        snapshot->colors = rmgui_style_builtin()->colors;
    } else {
        roles = &SCHEMES[scheme].roles;
        snapshot->colors.background = opaque(roles->background);
        snapshot->colors.panel = opaque(roles->panel);
        snapshot->colors.raised = opaque(roles->raised);
        snapshot->colors.hover = opaque(roles->hover);
        snapshot->colors.pressed = opaque(roles->pressed);
        snapshot->colors.text = opaque(roles->text);
        snapshot->colors.text_muted = opaque(roles->text_muted);
        snapshot->colors.border = opaque(roles->border);
        snapshot->colors.border_strong = opaque(roles->border_strong);
        snapshot->colors.accent = opaque(roles->accent);
        snapshot->colors.focus = opaque(roles->focus);
    }
    snapshot->scheme = (uint8_t)scheme;
    return 0;
}

static int reference_syntax(rmgui_style_scheme_t scheme,
                              rmgui_style_syntax_t role, rmgui_color_t *out)
{
    if (out == NULL || (unsigned)scheme >= (unsigned)RMGUI_STYLE_SCHEME_COUNT ||
        (unsigned)role >= (unsigned)RMGUI_STYLE_SYNTAX_COUNT)
        return -1;
    if (role != RMGUI_STYLE_SYNTAX_PLAIN)
        *out = opaque(SCHEMES[scheme].syntax[role]);
    else if (scheme == RMGUI_STYLE_SCHEME_DEFAULT)
        *out = rmgui_style_builtin()->colors.text;
    else
        *out = opaque(SCHEMES[scheme].roles.text);
    return 0;
}

static rmgui_style_snapshot_t actual, expected, authored, before;
static uint32_t digest = 2166136261u;

static void hash_bytes(const void *data, size_t count)
{
    const unsigned char *bytes = data;
    for (size_t i = 0; i < count; ++i) digest = (digest ^ bytes[i]) * 16777619u;
}

static void skin_examples(void)
{
    for (size_t skin = 0; skin < rmgui_skin_builtin_count(); ++skin)
        for (int scale = 100; scale <= 200; scale += 100) {
            const char *name = rmgui_skin_builtin_name(skin);
            rmgui_skin_builtin_t *a = rmgui_skin_builtin_create_scaled(name, &actual, scale, NULL, 0);
            rmgui_skin_builtin_t *b = rmgui_skin_builtin_create_scaled(name, &expected, scale, NULL, 0);
            CHECK(a != NULL && b != NULL);
            const rmgui_skin_binding_t *left = rmgui_skin_builtin_binding(a);
            const rmgui_skin_binding_t *right = rmgui_skin_builtin_binding(b);
            CHECK(left != NULL && right != NULL && left->count == right->count);
            for (size_t i = 0; i < left->count; ++i) {
                const rmgui_skin_bound_t *x = &left->entries[i], *y = &right->entries[i];
                CHECK(x->sheet->width == y->sheet->width && x->sheet->height == y->sheet->height);
                int first = 1;
                for (size_t j = 0; j < i; ++j)
                    if (left->entries[j].sheet == x->sheet) { first = 0; break; }
                if (!first) continue;
                CHECK(memcmp(x->sheet->pixels, y->sheet->pixels,
                    (size_t)x->sheet->width * (size_t)x->sheet->height * 4) == 0);
            }
            rmgui_skin_builtin_destroy(a);
            rmgui_skin_builtin_destroy(b);
        }
}

static void examples(void)
{
    rmgui_style_palette_refs_t refs = {0};
    for (size_t i = 0; i < RMGUI_STYLE_ROLE_COUNT; ++i)
        refs.roles[i].kind = RMGUI_STYLE_PALETTE_ROLE;
    for (unsigned s = 0; s < RMGUI_STYLE_SCHEME_COUNT; ++s) {
        rmgui_style_scheme_t scheme = (rmgui_style_scheme_t)s;
        rmgui_style_palette_t palette, copy;
        actual = expected = authored = *rmgui_style_builtin();
        CHECK(rmgui_style_scheme_apply(&actual, scheme) == reference_apply(&expected, scheme));
        CHECK(memcmp(&actual, &expected, sizeof actual) == 0);
        CHECK(strcmp(rmgui_style_scheme_name(scheme), reference_name(scheme)) == 0);
        CHECK(rmgui_style_palette_builtin(scheme, &palette) == 0);
        CHECK(palette.role_mask == 0x7ffu && palette.syntax_mask == 0x1feu);
        CHECK(memcmp(&palette.roles, &expected.colors, sizeof palette.roles) == 0);
        CHECK(rmgui_style_palette_apply(&authored, &palette, &refs) == 0);
        authored.scheme = (uint8_t)scheme;
        CHECK(memcmp(&authored, &expected, sizeof authored) == 0);
        hash_bytes(&expected.colors, sizeof expected.colors);
        for (unsigned role = 0; role < RMGUI_STYLE_SYNTAX_COUNT; ++role) {
            rmgui_color_t a, b, c;
            CHECK(reference_syntax(scheme, (rmgui_style_syntax_t)role, &a) == 0);
            CHECK(rmgui_style_scheme_syntax(scheme, (rmgui_style_syntax_t)role, &b) == 0);
            CHECK(rmgui_style_palette_syntax(&palette, (rmgui_style_syntax_t)role, &c) == 0);
            CHECK(memcmp(&a, &b, sizeof a) == 0 && memcmp(&a, &c, sizeof a) == 0);
            CHECK(memcmp(&a, &palette.syntax[role], sizeof a) == 0);
            hash_bytes(&a, sizeof a);
        }
        skin_examples();
        copy = palette;
        copy.roles.accent = (rmgui_color_t){1, 2, 3, 255};
        copy.roles.background = (rmgui_color_t){4, 5, 6, 255};
        CHECK(rmgui_style_palette_apply(&authored, &copy, &refs) == 0);
        CHECK(memcmp(&authored.colors.accent, &copy.roles.accent, sizeof copy.roles.accent) == 0);
        CHECK(memcmp(&authored.colors.background, &copy.roles.background, sizeof copy.roles.background) == 0);
        CHECK(authored.scheme == RMGUI_STYLE_SCHEME_DEFAULT);
        CHECK(rmgui_style_palette_builtin(scheme, &copy) == 0);
        CHECK(memcmp(&palette, &copy, sizeof copy) == 0);
        /* Applying a valid scheme does not validate unrelated declaration fields. */
        memset(&actual, 0xa5, sizeof actual); expected = actual;
        CHECK(rmgui_style_scheme_apply(&actual, scheme) == reference_apply(&expected, scheme));
        CHECK(memcmp(&actual, &expected, sizeof actual) == 0);
    }
}

static void failures(void)
{
    static const rmgui_style_scheme_t invalid[] = {(rmgui_style_scheme_t)-1, RMGUI_STYLE_SCHEME_COUNT};
    rmgui_style_palette_t palette, saved;
    rmgui_color_t color, original = {1, 2, 3, 4};
    before = *rmgui_style_builtin();
    memset(&palette, 0xa5, sizeof palette); saved = palette;
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        actual = expected = before; color = original;
        CHECK(rmgui_style_scheme_apply(&actual, invalid[i]) == reference_apply(&expected, invalid[i]));
        CHECK(memcmp(&actual, &before, sizeof actual) == 0);
        CHECK(rmgui_style_palette_builtin(invalid[i], &palette) == -1);
        CHECK(memcmp(&palette, &saved, sizeof palette) == 0);
        CHECK(rmgui_style_scheme_syntax(invalid[i], RMGUI_STYLE_SYNTAX_PLAIN, &color) == -1);
        CHECK(memcmp(&color, &original, sizeof color) == 0);
        CHECK(rmgui_style_scheme_name(invalid[i]) == NULL);
    }
    for (unsigned s = 0; s < RMGUI_STYLE_SCHEME_COUNT; ++s) {
        CHECK(rmgui_style_scheme_apply(NULL, (rmgui_style_scheme_t)s) == -1);
        CHECK(rmgui_style_palette_builtin((rmgui_style_scheme_t)s, NULL) == -1);
        for (unsigned role = 0; role < RMGUI_STYLE_SYNTAX_COUNT; ++role)
            CHECK(rmgui_style_scheme_syntax((rmgui_style_scheme_t)s, (rmgui_style_syntax_t)role, NULL) == -1);
        for (int role = -1; role <= RMGUI_STYLE_SYNTAX_COUNT; role += RMGUI_STYLE_SYNTAX_COUNT + 1) {
            color = original;
            CHECK(rmgui_style_scheme_syntax((rmgui_style_scheme_t)s, (rmgui_style_syntax_t)role, &color) == -1);
            CHECK(memcmp(&color, &original, sizeof color) == 0);
        }
    }
}

int main(int argc, char **argv)
{
    examples(); failures();
    if (argc == 2 && strcmp(argv[1], "--digest") == 0) printf("digest=%08x\n", (unsigned)digest);
    else puts("scheme data: ok");
    return 0;
}
