/*
 * style_scheme.c — the built-in colour schemes. Each scheme is a small role
 * palette whose values come from its project's published palette; one
 * derivation (derive_controls, derive_window_frame) maps the roles onto every
 * colour field of a declaration. DEFAULT is not derived: it is the builtin's
 * own colours, copied.
 *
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
 * The window-frame sprite palettes follow the scheme: the cursor's fill and
 * shade are the taskbar's colours over a fixed black outline, and the orb
 * and tray are a ramp through the accent. Entry 0 of both stays the
 * transparent key.
 */
#include "style.h"

#include "style_internal.h"
#include "style_schema.h"

#include <string.h>

/* 0xRRGGBB. */
typedef uint32_t rgb_t;

/* `pct` percent of the way from `a` to `b`, per channel, rounded. */
#define MIX_CHANNEL(a, b, pct, shift)                                         \
    ((((((a) >> (shift)) & 0xffu) * (100u - (pct)) +                          \
       (((b) >> (shift)) & 0xffu) * (pct) + 50u) / 100u) << (shift))
#define MIX(a, b, pct)                                                        \
    ((rgb_t)(MIX_CHANNEL(a, b, pct, 16) | MIX_CHANNEL(a, b, pct, 8) |         \
             MIX_CHANNEL(a, b, pct, 0)))

#define BLACK 0x000000u
#define WHITE 0xffffffu

/*
 * The roles a scheme declares. `base` is the ground (sheet, field, selected
 * tab); `panel` the rows and menus sitting on it; `raised`, `raised_hover`
 * and `pressed` a control's faces; `border` the quiet stroke and
 * `border_strong` a control's own; `accent` fills (slider, radio, window
 * chrome tint) and `focus` the focus stroke.
 */
typedef struct {
    rgb_t base, panel, raised, raised_hover, pressed;
    rgb_t text, text_dim;
    rgb_t border, border_strong;
    rgb_t accent, focus;
} scheme_roles_t;

typedef struct {
    char name[20];
    scheme_roles_t roles; /* unused for DEFAULT */
} scheme_row_t;

static const scheme_row_t SCHEMES[RMGUI_STYLE_SCHEME_COUNT] = {
    [RMGUI_STYLE_SCHEME_DEFAULT] = {"default", {0}},
    [RMGUI_STYLE_SCHEME_GRUVBOX_DARK] = {"gruvbox-dark", {
        .base = 0x282828,          /* dark0 */
        .panel = 0x32302f,         /* dark0_soft */
        .raised = 0x3c3836,        /* dark1 */
        .raised_hover = 0x504945,  /* dark2 */
        .pressed = 0x1d2021,       /* dark0_hard */
        .text = 0xebdbb2,          /* light1 */
        .text_dim = 0xa89984,      /* light4 */
        .border = 0x665c54,        /* dark3 */
        .border_strong = 0x7c6f64, /* dark4 */
        .accent = 0xd79921,        /* neutral_yellow */
        .focus = 0x83a598,         /* bright_blue */
    }},
    [RMGUI_STYLE_SCHEME_GRUVBOX_LIGHT] = {"gruvbox-light", {
        .base = 0xfbf1c7,          /* light0 */
        .panel = 0xf2e5bc,         /* light0_soft */
        .raised = 0xebdbb2,        /* light1 */
        .raised_hover = 0xd5c4a1,  /* light2 */
        .pressed = 0xbdae93,       /* light3 */
        .text = 0x3c3836,          /* dark1 */
        .text_dim = 0x665c54,      /* dark3 */
        .border = 0xbdae93,        /* light3 */
        .border_strong = 0x928374, /* gray */
        .accent = 0xb57614,        /* faded_yellow */
        .focus = 0x076678,         /* faded_blue */
    }},
    [RMGUI_STYLE_SCHEME_SOLARIZED_DARK] = {"solarized-dark", {
        .base = 0x002b36,                        /* base03 */
        .panel = MIX(0x002b36, 0x073642, 50),    /* base03..base02 */
        .raised = 0x073642,                      /* base02 */
        .raised_hover = MIX(0x073642, 0x586e75, 25), /* base02..base01 */
        .pressed = MIX(0x002b36, 0x073642, 25),  /* base03..base02 */
        .text = 0xeee8d5,                        /* base2 */
        .text_dim = 0x93a1a1,                    /* base1 */
        .border = 0x586e75,                      /* base01 */
        .border_strong = 0x839496,               /* base0 */
        .accent = 0x268bd2,                      /* blue */
        .focus = 0x2aa198,                       /* cyan */
    }},
    [RMGUI_STYLE_SCHEME_SOLARIZED_LIGHT] = {"solarized-light", {
        .base = 0xfdf6e3,                        /* base3 */
        .panel = MIX(0xfdf6e3, 0xeee8d5, 50),    /* base3..base2 */
        .raised = 0xeee8d5,                      /* base2 */
        .raised_hover = MIX(0xeee8d5, 0x93a1a1, 15), /* base2..base1 */
        .pressed = MIX(0xfdf6e3, 0xeee8d5, 25),  /* base3..base2 */
        .text = 0x073642,                        /* base02 */
        .text_dim = 0x586e75,                    /* base01 */
        .border = 0x93a1a1,                      /* base1 */
        .border_strong = 0x657b83,               /* base00 */
        .accent = 0x268bd2,                      /* blue */
        .focus = 0x6c71c4,                       /* violet */
    }},
    [RMGUI_STYLE_SCHEME_TOKYO_NIGHT] = {"tokyo-night", {
        .base = 0x1a1b26,          /* bg */
        .panel = 0x16161e,         /* bg_dark */
        .raised = 0x292e42,        /* bg_highlight */
        .raised_hover = 0x3b4261,  /* fg_gutter */
        .pressed = 0x0c0e14,       /* bg_dark1 */
        .text = 0xc0caf5,          /* fg */
        .text_dim = 0xa9b1d6,      /* fg_dark */
        .border = 0x414868,        /* terminal_black */
        .border_strong = 0x545c7e, /* dark3 */
        .accent = 0x7aa2f7,        /* blue */
        .focus = 0x7dcfff,         /* cyan */
    }},
    [RMGUI_STYLE_SCHEME_NORD] = {"nord", {
        .base = 0x2e3440,          /* nord0 */
        .panel = 0x3b4252,         /* nord1 */
        .raised = 0x434c5e,        /* nord2 */
        .raised_hover = 0x4c566a,  /* nord3 */
        .pressed = 0x3b4252,       /* nord1 */
        .text = 0xeceff4,          /* nord6 */
        .text_dim = 0xd8dee9,      /* nord4 */
        .border = 0x4c566a,        /* nord3 */
        .border_strong = 0x81a1c1, /* nord9 */
        .accent = 0x5e81ac,        /* nord10 */
        .focus = 0x88c0d0,         /* nord8 */
    }},
    [RMGUI_STYLE_SCHEME_DRACULA] = {"dracula", {
        .base = 0x282a36,                        /* background */
        .panel = MIX(0x282a36, 0x44475a, 35),    /* background..current line */
        .raised = 0x44475a,                      /* current line */
        .raised_hover = MIX(0x44475a, 0x6272a4, 35), /* current line..comment */
        .pressed = MIX(0x282a36, 0x44475a, 15),  /* background..current line */
        .text = 0xf8f8f2,                        /* foreground */
        .text_dim = MIX(0xf8f8f2, 0x6272a4, 45), /* foreground..comment */
        .border = 0x6272a4,                      /* comment */
        .border_strong = MIX(0x6272a4, 0xf8f8f2, 30), /* comment..foreground */
        .accent = 0xbd93f9,                      /* purple */
        .focus = 0xff79c6,                       /* pink */
    }},
    [RMGUI_STYLE_SCHEME_CATPPUCCIN_MOCHA] = {"catppuccin-mocha", {
        .base = 0x1e1e2e,          /* base */
        .panel = 0x181825,         /* mantle */
        .raised = 0x313244,        /* surface0 */
        .raised_hover = 0x45475a,  /* surface1 */
        .pressed = 0x11111b,       /* crust */
        .text = 0xcdd6f4,          /* text */
        .text_dim = 0xa6adc8,      /* subtext0 */
        .border = 0x585b70,        /* surface2 */
        .border_strong = 0x6c7086, /* overlay0 */
        .accent = 0xcba6f7,        /* mauve */
        .focus = 0xb4befe,         /* lavender */
    }},
    [RMGUI_STYLE_SCHEME_CATPPUCCIN_LATTE] = {"catppuccin-latte", {
        .base = 0xeff1f5,                        /* base */
        .panel = 0xe6e9ef,                       /* mantle */
        .raised = 0xdce0e8,                      /* crust */
        .raised_hover = MIX(0xdce0e8, 0xccd0da, 50), /* crust..surface0 */
        .pressed = 0xccd0da,                     /* surface0 */
        .text = 0x4c4f69,                        /* text */
        .text_dim = 0x5c5f77,                    /* subtext1 */
        .border = 0xacb0be,                      /* surface2 */
        .border_strong = 0x8c8fa1,               /* overlay1 */
        .accent = 0x8839ef,                      /* mauve */
        .focus = 0x1e66f5,                       /* blue */
    }},
};

static rmgui_color_t opaque(rgb_t c)
{
    rmgui_color_t color = {(uint8_t)(c >> 16), (uint8_t)(c >> 8), (uint8_t)c, 255};
    return color;
}

static rmgui_color_t translucent(rgb_t c, uint8_t alpha)
{
    rmgui_color_t color = opaque(c);
    color.a = alpha;
    return color;
}

static void put(uint8_t out[4], rmgui_color_t color)
{
    memcpy(out, &color, sizeof color);
}

/* Tokens and every control template. */
static void derive_controls(const scheme_roles_t *r, rmgui_style_snapshot_t *s)
{
    rmgui_color_t disabled = translucent(r->base, 180);

    s->colors.surface = opaque(r->base);
    s->colors.text = opaque(r->text);
    s->colors.text_dim = opaque(r->text_dim);
    s->colors.border = opaque(r->border);
    s->colors.focus = opaque(r->focus);

    s->button.normal = opaque(r->raised);
    s->button.hover = opaque(r->raised_hover);
    s->button.pressed = opaque(r->pressed);
    s->button.text = opaque(r->text);
    s->button.disabled = disabled;
    s->button.border = opaque(r->border_strong);
    s->button.focus = opaque(r->focus);

    s->dropdown.normal = opaque(r->raised);
    s->dropdown.hover = opaque(r->raised_hover);
    s->dropdown.text = opaque(r->text);
    s->dropdown.disabled = disabled;
    s->dropdown.border = opaque(r->border);
    s->dropdown.focus = opaque(r->focus);

    s->slider.track = opaque(r->panel);
    s->slider.fill = opaque(r->accent);
    s->slider.thumb = opaque(r->focus);
    s->slider.thumb_pressed = opaque(MIX(r->focus, r->text, 35));
    s->slider.notch = opaque(r->border_strong);
    s->slider.border = opaque(r->border);
    s->slider.focus = opaque(r->text);

    s->radio.normal = opaque(r->base);
    s->radio.hover = opaque(r->panel);
    s->radio.pressed = opaque(MIX(r->base, r->pressed, 50));
    s->radio.selected = opaque(r->accent);
    s->radio.border = opaque(r->border_strong);
    s->radio.focus = opaque(r->focus);

    s->list_row.normal = opaque(r->panel);
    s->list_row.hover = opaque(r->raised_hover);
    s->list_row.selected = opaque(r->raised);
    s->list_row.text = opaque(r->text);
    s->list_row.selected_text = opaque(r->text);
    s->list_row.disabled = opaque(r->text_dim);
    s->list_row.border = opaque(r->border);
    s->list_row.focus = opaque(r->focus);

    s->field.surface = opaque(r->base);
    s->field.border = opaque(r->border);
    s->field.focus = opaque(r->focus);

    s->tab.normal = opaque(r->panel);
    s->tab.hover = opaque(r->raised_hover);
    s->tab.pressed = opaque(r->pressed);
    s->tab.selected = opaque(r->base);
    s->tab.text = opaque(r->text);
    s->tab.disabled = disabled;
    s->tab.border = opaque(r->border);
    s->tab.focus = opaque(r->focus);

    s->context_menu.surface = opaque(MIX(r->base, r->panel, 50));
    s->context_menu.normal = opaque(r->panel);
    s->context_menu.hover = opaque(r->raised_hover);
    s->context_menu.pressed = opaque(r->pressed);
    s->context_menu.selected = opaque(r->raised);
    s->context_menu.text = opaque(r->text);
    s->context_menu.selected_text = opaque(r->text);
    s->context_menu.disabled = opaque(r->text_dim);
    s->context_menu.border = opaque(r->border);
    s->context_menu.focus = opaque(r->focus);
    s->context_menu.separator = opaque(MIX(r->panel, r->border, 50));
}

/* The window frame: title bars tinted with the accent while active, the
 * taskbar and desktop tinted with it always, bevels around the control
 * face, and the sprite palettes. */
static void derive_window_frame(const scheme_roles_t *r,
                                rmgui_window_frame_style_t *w)
{
    rgb_t taskbar_mid = MIX(r->panel, r->accent, 15);
    rgb_t taskbar_hi = MIX(r->raised, r->text, 35);
    rmgui_color_t key = {0, 0, 0, 0};

    w->taskbar_hi = opaque(taskbar_hi);
    w->taskbar_top = opaque(MIX(r->raised, r->accent, 20));
    w->taskbar_mid = opaque(taskbar_mid);
    w->taskbar_bot = opaque(MIX(r->base, r->accent, 10));
    w->title_edge = opaque(r->border_strong);
    w->title_top = opaque(MIX(r->raised, r->accent, 20));
    w->title_bot = opaque(MIX(r->raised_hover, r->accent, 15));
    w->title_edge_inactive = opaque(r->border);
    w->title_top_inactive = opaque(r->panel);
    w->title_bot_inactive = opaque(r->raised);
    w->frame_inner = opaque(r->border_strong);
    w->frame_outer = opaque(MIX(r->base, BLACK, 50));
    w->bevel_light = opaque(MIX(r->raised_hover, WHITE, 50));
    w->bevel_dark = opaque(MIX(r->raised_hover, BLACK, 60));
    w->control_face = opaque(r->raised_hover);
    w->tab_face = opaque(MIX(r->raised, r->accent, 20));
    w->tab_face_selected = opaque(MIX(r->pressed, r->accent, 10));
    w->text = opaque(r->text);
    w->text_disabled = opaque(r->text_dim);
    w->text_edge = translucent(r->base, 96);
    w->desktop = opaque(MIX(r->base, r->accent, 25));

    put(w->cursor_pal[0], key);
    put(w->cursor_pal[1], opaque(BLACK));
    put(w->cursor_pal[2], opaque(taskbar_mid));
    put(w->cursor_pal[3], opaque(taskbar_hi));
    put(w->orb_pal[0], key);
    put(w->orb_pal[1], opaque(MIX(r->accent, BLACK, 55)));
    put(w->orb_pal[2], opaque(MIX(r->accent, BLACK, 30)));
    put(w->orb_pal[3], opaque(r->accent));
    put(w->orb_pal[4], opaque(MIX(r->accent, WHITE, 35)));
    put(w->orb_pal[5], opaque(MIX(r->accent, WHITE, 75)));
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

/*
 * The scheme's colours are derived into a zeroed declaration, so a colour
 * field the derivation forgot reads as transparent black rather than as a
 * builtin colour; then only the COLOR rows are copied, which leaves every
 * metric and text style of `*snapshot` as it was.
 */
int rmgui_style_scheme_apply(rmgui_style_snapshot_t *snapshot,
                             rmgui_style_scheme_t scheme)
{
    rmgui_style_snapshot_t colours;
    size_t count = rmgui_style_schema_field_count();
    size_t i;

    if (snapshot == NULL || (unsigned)scheme >= (unsigned)RMGUI_STYLE_SCHEME_COUNT)
        return -1;
    if (scheme == RMGUI_STYLE_SCHEME_DEFAULT) {
        colours = *rmgui_style_builtin();
    } else {
        memset(&colours, 0, sizeof colours);
        derive_controls(&SCHEMES[scheme].roles, &colours);
        derive_window_frame(&SCHEMES[scheme].roles, &colours.window_frame);
    }
    for (i = 0; i < count; ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        if (row->kind == RMGUI_STYLE_FIELD_KIND_COLOR)
            (void)rmgui_style_field_set_color(snapshot, row,
                                              rmgui_style_field_color(&colours, row));
    }
    return 0;
}
