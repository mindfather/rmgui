/*
 * rmgui_host_cli.c — the command-line host of the RMGui showcase.
 *
 * This is one of the platform hosts named in rmgui_showcase.h and it is
 * deliberately a script driver rather than a window: argv is applied in order,
 * so `--pointer 120,300 --press --receipt` is a reproducible interaction, and
 * the same argv produces the same receipt and the same sheet bytes on every
 * run. The browser host (web/rmgui.js) and the window hosts
 * (showcase/window/) drive the identical entry points from real mouse and
 * keyboard events.
 *
 * Presentation is `--sheet` here and a canvas blit in the browser, so the
 * surface never needs a windowing dependency to be shown or proved. The
 * faces are linked in; the working directory matters only for --style and
 * output paths.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

#include "rmgui_showcase.h"

#ifdef __EMSCRIPTEN__
#define HOST_TARGET "wasm"
#else
#define HOST_TARGET "native"
#endif

#ifdef _WIN32
static double report_ms_per_tick;
#endif

static double report_now_ms(void)
{
#ifdef _WIN32
    LARGE_INTEGER ticks;
    if (!QueryPerformanceCounter(&ticks))
        return 0;
    return (double)ticks.QuadPart * report_ms_per_tick;
#else
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t) != 0)
        return 0;
    return (double)t.tv_sec * 1000.0 + (double)t.tv_nsec / 1000000.0;
#endif
}

/* The surface's own diagnostic travels with the failure: a refused frame
 * (an over-full hotspot receipt, a rejected declaration) says why here
 * rather than leaving the operator with an exit code. */
static int fail(const char *what)
{
    const char *why = rmgui_showcase_diagnostic();
    fprintf(stderr, "rmgui-showcase: FAIL -- %s%s%s\n", what,
            why[0] != '\0' ? ": " : "", why);
    return 1;
}

/* A transition the surface refused and left undone: said with the surface's
 * reason, and the run goes on. Returns 1, the exit status the run owes. */
static int refuse(const char *what)
{
    fprintf(stderr, "rmgui-showcase: REFUSED -- %s: %s\n", what,
            rmgui_showcase_diagnostic());
    return 1;
}

static void emit(const char *line)
{
    printf("rmgui-showcase: %s\n", line);
}

static int parse_pair(const char *value, int *a, int *b)
{
    char *end = NULL;
    long first;
    long second;

    if (value == NULL)
        return -1;
    first = strtol(value, &end, 10);
    if (end == value || (*end != ',' && *end != 'x'))
        return -1;
    value = end + 1;
    second = strtol(value, &end, 10);
    if (end == value || *end != '\0')
        return -1;
    *a = (int)first;
    *b = (int)second;
    return 0;
}

/* A decimal in [0, UINT32_MAX], all of `value`. */
static int parse_u32(const char *value, uint32_t *out)
{
    char *end = NULL;
    unsigned long parsed;

    if (value == NULL || value[0] < '0' || value[0] > '9')
        return -1;
    parsed = strtoul(value, &end, 10);
    if (*end != '\0' || parsed > UINT32_MAX)
        return -1;
    *out = (uint32_t)parsed;
    return 0;
}

/* `--resize WxH[@PCT]`: the size, and the scale when `@PCT` follows it
 * (*scale unchanged otherwise). */
static int parse_resize(const char *value, int *w, int *h, int *scale)
{
    char pair[32];
    const char *at = strchr(value, '@');
    size_t length = at != NULL ? (size_t)(at - value) : strlen(value);
    char *end = NULL;
    long parsed;

    if (length >= sizeof pair)
        return -1;
    memcpy(pair, value, length);
    pair[length] = '\0';
    if (parse_pair(pair, w, h) != 0)
        return -1;
    if (at == NULL)
        return 0;
    parsed = strtol(at + 1, &end, 10);
    if (end == at + 1 || *end != '\0' || parsed <= 0 || parsed > 100000)
        return -1;
    *scale = (int)parsed;
    return 0;
}

/*
 * Named keys preserve rmgui_showcase_key_t; modified printable ASCII uses
 * COUNT+codepoint internally. Prefixes set *mods; -1 means unknown.
 */
static int key_named(const char *name, unsigned *mods)
{
    static const struct {
        const char *name;
        int key;
    } KEYS[] = {{"tab", RMGUI_SHOWCASE_KEY_TAB},
                {"shift_tab", RMGUI_SHOWCASE_KEY_SHIFT_TAB},
                {"left", RMGUI_SHOWCASE_KEY_LEFT},
                {"right", RMGUI_SHOWCASE_KEY_RIGHT},
                {"home", RMGUI_SHOWCASE_KEY_HOME},
                {"end", RMGUI_SHOWCASE_KEY_END},
                {"space", RMGUI_SHOWCASE_KEY_SPACE},
                {"enter", RMGUI_SHOWCASE_KEY_ENTER},
                {"backspace", RMGUI_SHOWCASE_KEY_BACKSPACE},
                {"delete", RMGUI_SHOWCASE_KEY_DELETE},
                {"escape", RMGUI_SHOWCASE_KEY_ESCAPE},
                {"up", RMGUI_SHOWCASE_KEY_UP},
                {"down", RMGUI_SHOWCASE_KEY_DOWN},
                {"page_up", RMGUI_SHOWCASE_KEY_PAGE_UP},
                {"page_down", RMGUI_SHOWCASE_KEY_PAGE_DOWN}};
    size_t i;

    *mods = 0;
    for (;;) {
        if (strncmp(name, "shift+", 6) == 0) {
            *mods |= RMGUI_INPUT_MOD_SHIFT;
            name += 6;
        } else if (strncmp(name, "ctrl+", 5) == 0) {
            *mods |= RMGUI_INPUT_MOD_CTRL;
            name += 5;
        } else if (strncmp(name, "alt+", 4) == 0) {
            *mods |= RMGUI_INPUT_MOD_ALT;
            name += 4;
        } else if (strncmp(name, "meta+", 5) == 0) {
            *mods |= RMGUI_INPUT_MOD_META;
            name += 5;
        } else {
            break;
        }
    }
    for (i = 0; i < sizeof KEYS / sizeof KEYS[0]; ++i)
        if (strcmp(name, KEYS[i].name) == 0)
            return KEYS[i].key;
    if ((*mods & (RMGUI_INPUT_MOD_CTRL | RMGUI_INPUT_MOD_ALT | RMGUI_INPUT_MOD_META)) &&
        name[0] >= 0x20 && name[0] <= 0x7e && name[1] == '\0')
        return RMGUI_SHOWCASE_KEY_COUNT + (unsigned char)name[0];
    return -1;
}

/* `--key ctrl+a` / `ctrl+c`: the edit command a platform shortcut
 * forwards (rmgui_showcase_command_t); -1 for any other name. */
static int command_named(const char *name)
{
    if (strcmp(name, "ctrl+a") == 0)
        return RMGUI_SHOWCASE_COMMAND_SELECT_ALL;
    if (strcmp(name, "ctrl+c") == 0)
        return RMGUI_SHOWCASE_COMMAND_COPY;
    return -1;
}

/* `--mods none|shift|ctrl|shift+ctrl`: the RMGUI_INPUT_MOD_* set held for
 * the pointer events after it; 0, or -1 for another spelling. */
static int mods_named(const char *name, unsigned *mods)
{
    static const struct {
        const char *name;
        unsigned mods;
    } MODS[] = {{"none", 0u},
                {"shift", RMGUI_INPUT_MOD_SHIFT},
                {"ctrl", RMGUI_INPUT_MOD_CTRL},
                {"shift+ctrl", RMGUI_INPUT_MOD_SHIFT | RMGUI_INPUT_MOD_CTRL}};
    size_t i;

    for (i = 0; i < sizeof MODS / sizeof MODS[0]; ++i) {
        if (strcmp(name, MODS[i].name) == 0) {
            *mods = MODS[i].mods;
            return 0;
        }
    }
    return -1;
}

/*
 * A pointer target is either literal sheet pixels (`120,300`) or the NAME of
 * a published hotspot (`live`, `toggle`, `dropdown-option:2`), in which case
 * the coordinates come out of the surface's own receipt. A script that names
 * what it clicks keeps working when the layout moves — which it now does on
 * every resize — and a name no page publishes fails loudly instead of
 * clicking into the backdrop.
 */
static int hotspot_center(const char *spec, int *x, int *y)
{
    /* The short names the gate scripts use, spelled once. */
    static const struct {
        const char *alias;
        const char *kind;
    } ALIASES[] = {{"live", "live-specimen"},
                   {"toggle", "disabled-toggle"},
                   {"option", "dropdown-option"},
                   {"row", "list-row"},
                   {"radio", "radio-option"},
                   {"tab", "panel-tab"},
                   {"close", "window-close"},
                   {"page", "page-tab"},
                   {"bank", "bank-tab"},
                   {"value", "var-value"}};
    char kind[64];
    char head[80];
    const char *colon = strchr(spec, ':');
    size_t length = colon != NULL ? (size_t)(colon - spec) : strlen(spec);
    long want = colon != NULL ? strtol(colon + 1, NULL, 10) : 0;
    long seen = 0;
    size_t i;
    int count = rmgui_showcase_hotspot_count();
    int index;

    if (length == 0 || length >= sizeof kind)
        return -1;
    memcpy(kind, spec, length);
    kind[length] = '\0';
    for (i = 0; i < sizeof ALIASES / sizeof ALIASES[0]; ++i) {
        if (strcmp(kind, ALIASES[i].alias) != 0)
            continue;
        (void)snprintf(kind, sizeof kind, "%s", ALIASES[i].kind);
        break;
    }
    (void)snprintf(head, sizeof head, "hotspot=%s ", kind);
    for (index = 0; index < count; ++index) {
        const char *line = rmgui_showcase_hotspot_line(index);
        const char *center;
        if (strncmp(line, head, strlen(head)) != 0)
            continue;
        if (seen++ != want)
            continue;
        center = strstr(line, "center=");
        if (center == NULL)
            return -1;
        return parse_pair(center + strlen("center="), x, y);
    }
    return -1;
}

static int resolve_target(const char *spec, int *x, int *y)
{
    if (spec == NULL)
        return -1;
    if (parse_pair(spec, x, y) == 0)
        return 0;
    return hotspot_center(spec, x, y);
}

/* A pointer move or the end of a drag: a target as above, or `@DX,DY`
 * relative to (from_x, from_y). */
static int resolve_relative(const char *spec, int from_x, int from_y, int *x,
                            int *y)
{
    if (spec != NULL && spec[0] == '@') {
        if (parse_pair(spec + 1, x, y) != 0)
            return -1;
        *x += from_x;
        *y += from_y;
        return 0;
    }
    return resolve_target(spec, x, y);
}

/* Raw RGBA8 rows, which is what the parity comparison and any external
 * viewer want: no container, no compression, no timestamp. */
static int write_sheet(const char *path)
{
    const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
    size_t bytes;
    FILE *out;

    if (fb == NULL)
        return -1;
    bytes = (size_t)fb->width * (size_t)fb->height * (size_t)RMGUI_FB_BYTES_PER_PIXEL;
    out = fopen(path, "wb");
    if (out == NULL)
        return -1;
    if (fwrite(fb->pixels, 1, bytes, out) != bytes) {
        (void)fclose(out);
        return -1;
    }
    return fclose(out) == 0 ? 0 : -1;
}

/*
 * What a quiet pointer move (rmgui_showcase_pointer_move_repaints said 0)
 * does when the sheet holds the last frame: RENDER paints it anyway; CHECK
 * paints it and fails unless the sheet bytes are unchanged; SKIP paints
 * nothing, as the browser host does. A quiet move after a call that changed
 * the page without painting it renders in every mode.
 */
typedef enum { QUIET_RENDER, QUIET_CHECK, QUIET_SKIP } quiet_mode_t;

static quiet_mode_t quiet_mode = QUIET_RENDER;
/* 1 while the sheet holds the frame of the surface's current state. */
static int sheet_current;
static unsigned long moves, quiet_moves, checked_moves;
static uint8_t *quiet_copy;
static size_t quiet_copy_bytes;

/*
 * --damage-check: after every frame this host renders, the sheet the frame
 * left (it painted only what it reports changed) must equal, byte for
 * byte, the whole sheet rmgui_showcase_repaint paints from the same state;
 * a mismatch names its first pixel and the damage and fails the run. The
 * counts: frames checked, how many repainted the whole sheet, part of it
 * (and the pixels of those parts) or nothing.
 */
static int damage_check;
static const char *damage_log;
static unsigned long damage_frames, damage_whole, damage_narrow, damage_empty;
static unsigned long long damage_narrow_px;
static uint8_t *damage_copy;
static size_t damage_copy_bytes;

static int damage_verify(void)
{
    const rmgui_fb_t *fb = rmgui_showcase_framebuffer();
    size_t bytes = (size_t)fb->width * (size_t)fb->height * (size_t)RMGUI_FB_BYTES_PER_PIXEL;
    int x = 0, y = 0, w = 0, h = 0;
    int changed = rmgui_showcase_damage(&x, &y, &w, &h);
    size_t i;

    if (bytes > damage_copy_bytes) {
        uint8_t *grown = realloc(damage_copy, bytes);
        if (grown == NULL)
            return -1;
        damage_copy = grown;
        damage_copy_bytes = bytes;
    }
    memcpy(damage_copy, fb->pixels, bytes);
    if (rmgui_showcase_repaint() != 0)
        return -1;
    fb = rmgui_showcase_framebuffer();
    for (i = 0; i < bytes && damage_copy[i] == fb->pixels[i]; ++i)
        ;
    if (i < bytes) {
        size_t px = i / RMGUI_FB_BYTES_PER_PIXEL;
        const uint8_t *a = damage_copy + px * RMGUI_FB_BYTES_PER_PIXEL;
        const uint8_t *b = fb->pixels + px * RMGUI_FB_BYTES_PER_PIXEL;
        fprintf(stderr,
                "rmgui-showcase: DAMAGE-MISMATCH page=%d first=%zu,%zu damaged=%02x%02x%02x%02x "
                "whole=%02x%02x%02x%02x damage=%s%d,%d,%d,%d\n",
                rmgui_showcase_page(), px % (size_t)fb->width, px / (size_t)fb->width, a[0],
                a[1], a[2], a[3], b[0], b[1], b[2], b[3], changed ? "" : "none:", x, y, w, h);
        return -1;
    }
    ++damage_frames;
    if (!changed) {
        ++damage_empty;
    } else if (x == 0 && y == 0 && w == fb->width && h == fb->height) {
        ++damage_whole;
    } else {
        ++damage_narrow;
        damage_narrow_px += (unsigned long long)w * (unsigned long long)h;
    }
    return 0;
}

static void damage_counts(FILE *out)
{
    fprintf(out, "rmgui-showcase: DAMAGE frames=%lu whole=%lu narrow=%lu empty=%lu narrow_px=%llu\n",
            damage_frames, damage_whole, damage_narrow, damage_empty, damage_narrow_px);
}

static int frame(void)
{
    if (rmgui_showcase_frame() != 0)
        return -1;
    sheet_current = 1;
    return damage_check ? damage_verify() : 0;
}

/* A pointer move to (x, y) and the frame its quiet mode owes. */
static int pointer_step(int x, int y)
{
    const rmgui_fb_t *fb;
    size_t bytes;
    size_t i;

    ++moves;
    if (rmgui_showcase_pointer_move_repaints(x, y) != 0 || !sheet_current)
        return frame();
    ++quiet_moves;
    if (quiet_mode == QUIET_SKIP)
        return 0;
    if (quiet_mode == QUIET_RENDER)
        return frame();
    fb = rmgui_showcase_framebuffer();
    bytes = (size_t)fb->width * (size_t)fb->height * (size_t)RMGUI_FB_BYTES_PER_PIXEL;
    if (bytes > quiet_copy_bytes) {
        uint8_t *grown = realloc(quiet_copy, bytes);
        if (grown == NULL)
            return -1;
        quiet_copy = grown;
        quiet_copy_bytes = bytes;
    }
    memcpy(quiet_copy, fb->pixels, bytes);
    if (frame() != 0)
        return -1;
    fb = rmgui_showcase_framebuffer();
    for (i = 0; i < bytes && quiet_copy[i] == fb->pixels[i]; ++i)
        ;
    if (i < bytes) {
        size_t px = i / RMGUI_FB_BYTES_PER_PIXEL;
        fprintf(stderr,
                "rmgui-showcase: QUIET-REPAINT page=%d at=%d,%d first=%zu,%zu\n",
                rmgui_showcase_page(), x, y, px % (size_t)fb->width,
                px / (size_t)fb->width);
        return -1;
    }
    ++checked_moves;
    return 0;
}

/* Raw schema-3 KDL, exactly the bytes the page offers for download. */
static int write_export(const char *path)
{
    const char *text = rmgui_showcase_export_text();
    size_t bytes = strlen(text);
    FILE *out;

    if (bytes == 0)
        return -1;
    if (strcmp(path, "-") == 0)
        return fputs(text, stdout) == EOF ? -1 : 0;
    out = fopen(path, "wb");
    if (out == NULL)
        return -1;
    if (fwrite(text, 1, bytes, out) != bytes) {
        (void)fclose(out);
        return -1;
    }
    return fclose(out) == 0 ? 0 : -1;
}

/* Hand a document to the page through `install`, which is what the browser
 * file-pick path does with the bytes it reads: the decode happens in C, never
 * in the shim. */
static int load_text(const char *path,
                     int (*install)(const char *text, size_t length))
{
    char *text;
    size_t got;
    FILE *in = fopen(path, "rb");
    int result;

    if (in == NULL)
        return -1;
    text = (char *)malloc(RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u);
    if (text == NULL) {
        (void)fclose(in);
        return -1;
    }
    got = fread(text, 1, RMGUI_STYLE_DEFAULT_MAX_BYTES, in);
    if (ferror(in)) {
        (void)fclose(in);
        free(text);
        return -1;
    }
    (void)fclose(in);
    text[got] = '\0';
    result = install(text, got);
    free(text);
    return result;
}

/* --var INDEX,CHANNEL,VALUE: the scripted equivalent of dragging one track. */
static int parse_triple(const char *value, int *a, int *b, int *c)
{
    char *end = NULL;
    long first;
    long second;
    long third;

    if (value == NULL)
        return -1;
    first = strtol(value, &end, 10);
    if (end == value || *end != ',')
        return -1;
    value = end + 1;
    second = strtol(value, &end, 10);
    if (end == value || *end != ',')
        return -1;
    value = end + 1;
    third = strtol(value, &end, 10);
    if (end == value || *end != '\0')
        return -1;
    *a = (int)first;
    *b = (int)second;
    *c = (int)third;
    return 0;
}

static void receipt(void)
{
    int i;
    char line[768];
    const char *motion;
    const char *effects;
    const char *backdrops;
    const char *target;

    (void)snprintf(line, sizeof line, "target=%s %s", HOST_TARGET,
                   rmgui_showcase_summary_line());
    emit(line);
    for (i = 0; i < rmgui_showcase_page_count(); ++i) {
        (void)snprintf(line, sizeof line, "PAGE %s",
                       rmgui_showcase_page_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_specimen_count(); ++i) {
        (void)snprintf(line, sizeof line, "SPEC %s",
                       rmgui_showcase_specimen_line(i));
        emit(line);
    }
    /* Where the page PLACED its three bands at this size: the resize gate's
     * subject. */
    (void)snprintf(line, sizeof line, "LAYOUT %s",
                   rmgui_showcase_layout_line());
    emit(line);
    (void)snprintf(line, sizeof line, "LIVE %s",
                   rmgui_showcase_live_line());
    emit(line);
    (void)snprintf(line, sizeof line, "ENTRY %s",
                   rmgui_showcase_entry_line());
    emit(line);
    for (i = 0; i < rmgui_showcase_text_count(); ++i) {
        (void)snprintf(line, sizeof line, "TEXT %s",
                       rmgui_showcase_text_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_kernel_count(); ++i) {
        (void)snprintf(line, sizeof line, "KERNEL %s",
                       rmgui_showcase_kernel_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_doc_count(); ++i) {
        (void)snprintf(line, sizeof line, "DOC %s", rmgui_showcase_doc_line(i));
        emit(line);
    }
    motion = rmgui_showcase_motion_line();
    if (motion[0] != '\0') {
        (void)snprintf(line, sizeof line, "MOTION %s", motion);
        emit(line);
    }
    effects = rmgui_showcase_effects_line();
    if (effects[0] != '\0') {
        (void)snprintf(line, sizeof line, "FX %s", effects);
        emit(line);
    }
    backdrops = rmgui_showcase_backdrops_line();
    if (backdrops[0] != '\0') {
        (void)snprintf(line, sizeof line, "BD %s", backdrops);
        emit(line);
    }
    target = rmgui_showcase_patterns_line();
    if (target[0] != '\0') {
        (void)snprintf(line, sizeof line, "PATTERNS %s", target);
        emit(line);
    }
    target = rmgui_showcase_target_line();
    if (target[0] != '\0') {
        (void)snprintf(line, sizeof line, "TARGET %s", target);
        emit(line);
    }
    target = rmgui_showcase_charts_line();
    if (target[0] != '\0') {
        (void)snprintf(line, sizeof line, "CHARTS %s", target);
        emit(line);
    }
    /* What a window host would do with the system cursor over the sheet. */
    (void)snprintf(line, sizeof line, "CURSOR hidden=%d", rmgui_showcase_cursor_hidden());
    emit(line);
    for (i = 0; i < rmgui_showcase_desktop_count(); ++i) {
        (void)snprintf(line, sizeof line, "DESK %s",
                       rmgui_showcase_desktop_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_dock_count(); ++i) {
        (void)snprintf(line, sizeof line, "DOCK %s",
                       rmgui_showcase_dock_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_shapes_count(); ++i) {
        (void)snprintf(line, sizeof line, "SHAPE %s",
                       rmgui_showcase_shapes_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_emit_count(); ++i) {
        (void)snprintf(line, sizeof line, "EMIT %s",
                       rmgui_showcase_emit_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_hotspot_count(); ++i) {
        (void)snprintf(line, sizeof line, "HOT %s",
                       rmgui_showcase_hotspot_line(i));
        emit(line);
    }
    (void)snprintf(line, sizeof line, "PLAY %s",
                   rmgui_showcase_playground_line());
    emit(line);
    (void)snprintf(line, sizeof line, "STYLE %s", rmgui_showcase_style_line());
    emit(line);
    (void)snprintf(line, sizeof line, "FONT %s", rmgui_showcase_font_line());
    emit(line);
    (void)snprintf(line, sizeof line, "RENDERER requested=%s serial=%u",
                   rmgui_showcase_renderer() == 1 ? "gpu" : "cpu",
                   rmgui_showcase_renderer_serial());
    emit(line);
    for (i = 0; rmgui_showcase_font_class_name(i) != NULL; ++i) {
        (void)snprintf(line, sizeof line, "FONT %s",
                       rmgui_showcase_font_class_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_variable_count(); ++i) {
        (void)snprintf(line, sizeof line, "VAR %s",
                       rmgui_showcase_variable_line(i));
        emit(line);
    }
    for (i = 0; i < rmgui_showcase_section_count(); ++i) {
        (void)snprintf(line, sizeof line, "SECTION %s",
                       rmgui_showcase_section_line(i));
        emit(line);
    }
    (void)snprintf(line, sizeof line, "EXPORT %s",
                   rmgui_showcase_export_line());
    emit(line);
    (void)snprintf(line, sizeof line, "IMPORT serial=%u",
                   rmgui_showcase_import_serial());
    emit(line);
    (void)snprintf(line, sizeof line, "PALETTE %s",
                   rmgui_showcase_palette_line());
    emit(line);
    for (i = 0; rmgui_showcase_role_line(i) != NULL; ++i) {
        (void)snprintf(line, sizeof line, "ROLE %s", rmgui_showcase_role_line(i));
        emit(line);
    }
    (void)snprintf(line, sizeof line, "INPUT %s", rmgui_showcase_input_line());
    emit(line);
    (void)snprintf(line, sizeof line, "SETTINGS %s",
                   rmgui_showcase_settings_line());
    emit(line);
    for (i = 0; i < rmgui_showcase_anim_count(); ++i) {
        (void)snprintf(line, sizeof line, "ANIM %s", rmgui_showcase_anim_line(i));
        emit(line);
    }
    (void)snprintf(line, sizeof line, "ANIMS %s", rmgui_showcase_anims_line());
    emit(line);
    (void)snprintf(line, sizeof line, "CLOCK %s", rmgui_showcase_clock_line());
    emit(line);
    (void)snprintf(line, sizeof line, "SCALE %s", rmgui_showcase_scale_line());
    emit(line);
    (void)snprintf(line, sizeof line, "CLIPBOARD %s",
                   rmgui_showcase_clipboard_line());
    emit(line);
}

/* The exhibit record: every public identifier shown so far, and where, then
 * how many identifiers the record dropped. */
static void exhibits(void)
{
    int i;
    char line[768];

    for (i = 0; i < rmgui_showcase_exhibit_count(); ++i) {
        (void)snprintf(line, sizeof line, "EXHIBIT %s",
                       rmgui_showcase_exhibit_line(i));
        emit(line);
    }
    (void)snprintf(line, sizeof line, "EXHIBITS recorded=%d dropped=%d",
                   rmgui_showcase_exhibit_count(),
                   rmgui_showcase_exhibit_dropped());
    emit(line);
}

static void exposure(void)
{
    int i;
    char line[512];

    for (i = 0; i < rmgui_showcase_exposure_count(); ++i) {
        (void)snprintf(line, sizeof line, "EXPOSURE %s",
                       rmgui_showcase_exposure_line(i));
        emit(line);
    }
}

static void usage(void)
{
    const char *name;
    int scheme;
    int i;

    fprintf(stderr,
            "usage: rmgui-showcase [--size WxH] [--scale PCT] [--page N]\n"
            "                      [--resize WxH[@PCT]]\n"
            "                      [--pointer X,Y|NAME|@DX,DY] [--press] [--release]\n"
            "                      [--press-middle] [--release-middle]\n"
            "                      [--click X,Y|NAME] [--context X,Y|NAME]\n"
            "                      [--leave] [--wheel Y|X,Y]\n"
            "                      [--advance MS] [--seed N]\n"
            "                      [--drag FROM TO] [--key [shift+][ctrl+][alt+][meta+]NAME]\n"
            "                      [--mods MODS] [--text STRING] [--receipt] [--exhibits]\n"
            "                      [--exposure] [--sheet PATH]\n"
            "                      [--style PATH] [--palette PATH] [--scheme NAME]\n"
            "                      [--font CLASS]\n"
            "                      [--skin NAME]\n"
            "                      [--font-family CLASS=FONT] [--group N]\n"
            "                      [--offer-renderer]\n"
            "                      [--var INDEX,CHANNEL,VALUE] [--reset]\n"
            "                      [--export] [--export-text PATH|-]\n"
            "                      [--quiet-check|--quiet-skip] [--quiet-counts]\n"
            "                      [--damage-check] [--damage-log PATH] [--damage-counts]\n"
            "Arguments are applied in order: the surface is a state machine\n"
            "and this host is a script driver for it. --size and --scale are\n"
            "the sheet the run starts on: device pixels, and the UI scale in\n"
            "percent (100..400, default 100) the sheet lays out and paints\n"
            "at; --resize WxH@PCT changes both at once. A pointer target may be\n"
            "sheet pixels or the name of a published hotspot (live, toggle,\n"
            "option:2, page:3, settings), which the host reads out of the\n"
            "receipt. --pointer @DX,DY moves the pointer by DX,DY from where it\n"
            "is. --press and --release are the primary button at the pointer,\n"
            "--press-middle and --release-middle the middle one, which drags\n"
            "the scrollable under it with the pointer while held. --wheel\n"
            "turns Y (or X,Y) detents at the pointer. --click moves to the\n"
            "target, then presses and releases there, one frame for the move\n"
            "and one for the click; --context moves to the target, then\n"
            "right-clicks, one frame each; --drag moves to FROM, presses, moves\n"
            "to TO (a target, or @DX,DY from FROM) and releases, one frame\n"
            "each. --advance moves the showcase\n"
            "clock by MS milliseconds, then renders a frame: animation and the\n"
            "caret blink follow the clock, never the frame count. --seed\n"
            "reseeds every effect generator. Key names: tab shift_tab\n"
            "left right up down home end page_up page_down space enter\n"
            "backspace delete escape; ctrl+a and ctrl+c are the select-all and\n"
            "copy commands. Modified ASCII keys (for example alt+f) send a\n"
            "character-key chord without inserting text. --mods none|shift|ctrl|shift+ctrl holds modifiers\n"
            "for pointer events after it (shift+click). --group N opens tab N\n"
            "of the Settings window (0 SHARED, then the page's classes, last\n"
            "INTERFACE). --offer-renderer declares cpu and offers the cpu/gpu\n"
            "renderer choice in Settings. --scheme recolours the whole sheet\n"
            "with a built-in colour scheme, as Settings > INTERFACE > Colour scheme does:");
    for (scheme = 0; scheme < (int)RMGUI_STYLE_SCHEME_COUNT; ++scheme)
        fprintf(stderr, " %s", rmgui_style_scheme_name((rmgui_style_scheme_t)scheme));
    fprintf(stderr, ".\n--skin changes the whole sheet's surface treatment without\n"
                    "changing its palette, as Settings > INTERFACE > Skin does:");
    for (i = 0; i < rmgui_showcase_skin_count(); ++i)
        fprintf(stderr, " %s", rmgui_showcase_skin_name(i));
    fprintf(stderr, ".\n--style loads schema-2 or schema-3 KDL against the active\n"
                    "palette; --palette installs a palette document and re-evaluates\n"
                    "the palette-bound root colours of the loaded style.\n"
                    "--font sets the interface, every sheet surface's measure and\n"
                    "paint, in the font assigned to one generic class, as Settings >\n"
                    "INTERFACE > Interface font does:");
    for (i = 0; (name = rmgui_showcase_font_class_name(i)) != NULL; ++i)
        fprintf(stderr, " %s", name);
    fprintf(stderr, ".\n--font-family assigns a font to a class, as Settings > INTERFACE >\n"
                    "Sans-serif, Serif and Mono font do; page content set in that\n"
                    "class follows it.\n"
                    "Any font may take any class; a variant the font lacks falls back\n"
                    "to its regular file. Fonts:");
    for (i = 0; (name = rmgui_showcase_font_name(i)) != NULL; ++i)
        fprintf(stderr, " %s", name);
    fprintf(stderr, ".\nA refused --font or --font-family changes nothing: the run goes on\n"
                    "and exits 1.\n"
                    "A pointer move (--pointer, and the moves of --click, --context and\n"
                    "--drag) the surface reports quiet (it repaints nothing) still paints\n"
                    "its frame; with --quiet-check the run fails unless that frame leaves\n"
                    "the sheet's bytes unchanged, and with --quiet-skip it paints nothing,\n"
                    "as the browser does. --quiet-counts prints the QUIET line: pointer\n"
                    "moves so far, how many were quiet, how many checked.\n"
                    "With --damage-check every frame the run renders is repainted whole\n"
                    "from the same state and the run fails unless the sheet the frame\n"
                    "left is byte-identical to it. --damage-counts prints the DAMAGE\n"
                    "line: frames checked, how many repainted the whole sheet, part of\n"
                    "it (and those parts' pixels) or nothing; --damage-log appends it\n"
                    "to PATH when the run ends.\n");
    fprintf(stderr, "--report prints a diagnostics/performance sweep and exits.\n");
}

int main(int argc, char **argv)
{
    int width = 0;
    int height = 0;
    int scale = 100;
    int i;
    int pointer_x = 0;
    int pointer_y = 0;
    int emitted = 0;
    int refused = 0;

    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            if (parse_pair(argv[++i], &width, &height) != 0)
                return fail("--size wants WxH");
        } else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            uint32_t pct = 0;
            if (parse_u32(argv[++i], &pct) != 0 || pct < 100u || pct > 400u)
                return fail("--scale wants PCT, a percent in 100..400");
            scale = (int)pct;
        } else if (strcmp(argv[i], "--quiet-check") == 0) {
            quiet_mode = QUIET_CHECK;
        } else if (strcmp(argv[i], "--quiet-skip") == 0) {
            quiet_mode = QUIET_SKIP;
        } else if (strcmp(argv[i], "--damage-check") == 0) {
            damage_check = 1;
        } else if (strcmp(argv[i], "--damage-log") == 0 && i + 1 < argc) {
            damage_log = argv[++i];
        } else if (strcmp(argv[i], "--help") == 0) {
            usage();
            return 0;
        }
    }
    if (rmgui_showcase_init(width, height, scale) != 0)
        return fail("the showcase surface did not initialise");
#ifdef _WIN32
    {
        LARGE_INTEGER frequency;
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0)
            return fail("the monotonic clock did not initialise");
        report_ms_per_tick = 1000.0 / (double)frequency.QuadPart;
    }
#endif
    rmgui_showcase_set_clock(report_now_ms);
    rmgui_showcase_set_host_info("build_target=" HOST_TARGET "\nhost=cli\n");
    sheet_current = 1;

    for (i = 1; i < argc; ++i) {
        const char *arg = argv[i];
        if (strcmp(arg, "--size") == 0 || strcmp(arg, "--scale") == 0) {
            ++i; /* consumed above */
        } else if (strcmp(arg, "--quiet-check") == 0 || strcmp(arg, "--quiet-skip") == 0 ||
                   strcmp(arg, "--damage-check") == 0) {
            /* consumed above */
        } else if (strcmp(arg, "--damage-log") == 0 && i + 1 < argc) {
            ++i; /* consumed above */
        } else if (strcmp(arg, "--offer-renderer") == 0) {
            if (rmgui_showcase_offer_renderer(0) != 0)
                return fail("--offer-renderer could not declare the host renderer");
            sheet_current = 0;
        } else if (strcmp(arg, "--damage-counts") == 0) {
            damage_counts(stdout);
            emitted = 1;
        } else if (strcmp(arg, "--page") == 0 && i + 1 < argc) {
            if (rmgui_showcase_select_page(atoi(argv[++i])) != 0)
                return fail("--page is out of range");
            sheet_current = 0;
        } else if (strcmp(arg, "--resize") == 0 && i + 1 < argc) {
            /* Resize from a script: hand the page a new size (and scale)
             * and let it re-place, exactly as the browser's resize and
             * resolution listeners do. */
            int w = 0;
            int h = 0;
            if (parse_resize(argv[++i], &w, &h, &scale) != 0)
                return fail("--resize wants WxH or WxH@PCT");
            if (rmgui_showcase_resize(w, h, scale) != 0)
                return fail("--resize could not re-arrange the page");
            sheet_current = 1;
        } else if (strcmp(arg, "--pointer") == 0 && i + 1 < argc) {
            if (resolve_relative(argv[++i], pointer_x, pointer_y, &pointer_x,
                                 &pointer_y) != 0)
                return fail("--pointer wants X,Y, @DX,DY or a published hotspot name");
            if (pointer_step(pointer_x, pointer_y) != 0)
                return fail("frame after --pointer");
        } else if (strcmp(arg, "--press") == 0) {
            rmgui_showcase_pointer_button(pointer_x, pointer_y, 1);
            if (frame() != 0)
                return fail("frame after --press");
        } else if (strcmp(arg, "--release") == 0) {
            rmgui_showcase_pointer_button(pointer_x, pointer_y, 0);
            if (frame() != 0)
                return fail("frame after --release");
        } else if (strcmp(arg, "--press-middle") == 0) {
            rmgui_showcase_pointer_middle(pointer_x, pointer_y, 1);
            if (frame() != 0)
                return fail("frame after --press-middle");
        } else if (strcmp(arg, "--release-middle") == 0) {
            rmgui_showcase_pointer_middle(pointer_x, pointer_y, 0);
            if (frame() != 0)
                return fail("frame after --release-middle");
        } else if (strcmp(arg, "--click") == 0 && i + 1 < argc) {
            if (resolve_target(argv[++i], &pointer_x, &pointer_y) != 0)
                return fail("--click wants X,Y or a published hotspot name");
            if (pointer_step(pointer_x, pointer_y) != 0)
                return fail("frame after --click move");
            rmgui_showcase_pointer_button(pointer_x, pointer_y, 1);
            rmgui_showcase_pointer_button(pointer_x, pointer_y, 0);
            if (frame() != 0)
                return fail("frame after --click");
        } else if (strcmp(arg, "--context") == 0 && i + 1 < argc) {
            if (resolve_target(argv[++i], &pointer_x, &pointer_y) != 0)
                return fail("--context wants X,Y or a published hotspot name");
            if (pointer_step(pointer_x, pointer_y) != 0)
                return fail("frame after --context move");
            (void)rmgui_showcase_context_click(pointer_x, pointer_y);
            if (frame() != 0)
                return fail("frame after --context");
        } else if (strcmp(arg, "--leave") == 0) {
            rmgui_showcase_pointer_leave();
            if (frame() != 0)
                return fail("frame after --leave");
        } else if (strcmp(arg, "--wheel") == 0 && i + 1 < argc) {
            const char *wheel = argv[++i];
            int x_notches = 0, y_notches = 0;
            if (strchr(wheel, ',') != NULL) {
                if (parse_pair(wheel, &x_notches, &y_notches) != 0)
                    return fail("--wheel wants Y or X,Y detents");
            } else {
                y_notches = atoi(wheel);
            }
            rmgui_showcase_wheel(pointer_x, pointer_y, x_notches, y_notches);
            if (frame() != 0)
                return fail("frame after --wheel");
        } else if (strcmp(arg, "--advance") == 0 && i + 1 < argc) {
            uint32_t ms = 0;
            if (parse_u32(argv[++i], &ms) != 0)
                return fail("--advance wants MS, a count of milliseconds");
            /* The wake is the receipt's CLOCK line to report. */
            (void)rmgui_showcase_advance(ms);
            if (frame() != 0)
                return fail("frame after --advance");
        } else if (strcmp(arg, "--seed") == 0 && i + 1 < argc) {
            uint32_t seed = 0;
            if (parse_u32(argv[++i], &seed) != 0)
                return fail("--seed wants N, an unsigned 32-bit integer");
            rmgui_showcase_seed(seed);
            if (frame() != 0)
                return fail("frame after --seed");
        } else if (strcmp(arg, "--drag") == 0 && i + 2 < argc) {
            int to_x = 0;
            int to_y = 0;
            if (resolve_target(argv[i + 1], &pointer_x, &pointer_y) != 0 ||
                resolve_relative(argv[i + 2], pointer_x, pointer_y, &to_x,
                                 &to_y) != 0)
                return fail("--drag wants FROM and TO (X,Y, a hotspot name, "
                            "or @DX,DY for TO)");
            i += 2;
            if (pointer_step(pointer_x, pointer_y) != 0)
                return fail("frame after --drag move");
            rmgui_showcase_pointer_button(pointer_x, pointer_y, 1);
            if (frame() != 0)
                return fail("frame after --drag press");
            pointer_x = to_x;
            pointer_y = to_y;
            if (pointer_step(pointer_x, pointer_y) != 0)
                return fail("frame after --drag move");
            rmgui_showcase_pointer_button(pointer_x, pointer_y, 0);
            if (frame() != 0)
                return fail("frame after --drag release");
        } else if (strcmp(arg, "--key") == 0 && i + 1 < argc) {
            unsigned mods = 0;
            int command = command_named(argv[++i]);
            int key = command >= 0 ? 0 : key_named(argv[i], &mods);
            if (key < 0)
                return fail("--key names an unknown key");
            if (command >= 0)
                (void)rmgui_showcase_command(command);
            else if (key >= RMGUI_SHOWCASE_KEY_COUNT)
                rmgui_showcase_character((uint32_t)(key - RMGUI_SHOWCASE_KEY_COUNT), mods);
            else
                rmgui_showcase_key(key, mods);
            if (frame() != 0)
                return fail("frame after --key");
        } else if (strcmp(arg, "--mods") == 0 && i + 1 < argc) {
            unsigned mods = 0;
            if (mods_named(argv[++i], &mods) != 0)
                return fail("--mods wants none, shift, ctrl or shift+ctrl");
            rmgui_showcase_pointer_mods(mods);
            sheet_current = 0;
        } else if (strcmp(arg, "--text") == 0 && i + 1 < argc) {
            /* Printable input, the same entry point the browser's keydown
             * forwards one codepoint at a time. With no focused entry the
             * page drops it, which is what a page with no caret should do. */
            rmgui_showcase_text(argv[++i]);
            if (frame() != 0)
                return fail("frame after --text");
        } else if (strcmp(arg, "--report") == 0) {
            const char *report = rmgui_showcase_report(0);
            if (report == NULL)
                return fail("could not produce report");
            if (fputs(report, stdout) == EOF)
                return fail("could not write report");
            rmgui_showcase_shutdown();
            return refused;
        } else if (strcmp(arg, "--receipt") == 0) {
            receipt();
            emitted = 1;
        } else if (strcmp(arg, "--exhibits") == 0) {
            exhibits();
            emitted = 1;
        } else if (strcmp(arg, "--quiet-counts") == 0) {
            printf("rmgui-showcase: QUIET mode=%s moves=%lu quiet=%lu checked=%lu\n",
                   quiet_mode == QUIET_CHECK  ? "check"
                   : quiet_mode == QUIET_SKIP ? "skip"
                                              : "render",
                   moves, quiet_moves, checked_moves);
            emitted = 1;
        } else if (strcmp(arg, "--exposure") == 0) {
            exposure();
            emitted = 1;
        } else if (strcmp(arg, "--group") == 0 && i + 1 < argc) {
            if (rmgui_showcase_select_group(atoi(argv[++i])) != 0)
                return fail("--group is out of range for this page");
            sheet_current = 0;
        } else if (strcmp(arg, "--var") == 0 && i + 1 < argc) {
            int index = 0;
            int channel = 0;
            int value = 0;
            if (parse_triple(argv[++i], &index, &channel, &value) != 0)
                return fail("--var wants INDEX,CHANNEL,VALUE");
            /* A refused install is a legitimate outcome (the validator
             * rejected the candidate), so the receipt reports it rather than
             * the process failing. */
            (void)rmgui_showcase_variable_set(index, channel, value);
            if (frame() != 0)
                return fail("frame after --var");
        } else if (strcmp(arg, "--style") == 0 && i + 1 < argc) {
            /* fail() carries the host's own refusal text. */
            if (load_text(argv[++i], rmgui_showcase_install_text) != 0)
                return fail("--style could not install that declaration");
            sheet_current = 0;
        } else if (strcmp(arg, "--palette") == 0 && i + 1 < argc) {
            if (load_text(argv[++i], rmgui_showcase_install_palette_text) != 0)
                return fail("--palette could not install that palette");
            sheet_current = 0;
        } else if (strcmp(arg, "--scheme") == 0 && i + 1 < argc) {
            if (rmgui_showcase_select_scheme(argv[++i]) != 0)
                return fail("--scheme names no built-in colour scheme");
            sheet_current = 0;
        } else if (strcmp(arg, "--skin") == 0 && i + 1 < argc) {
            if (rmgui_showcase_select_skin(argv[++i]) != 0)
                return fail("--skin names no built-in skin");
            sheet_current = 0;
        } else if (strcmp(arg, "--font") == 0 && i + 1 < argc) {
            if (rmgui_showcase_select_interface_font(argv[++i]) != 0)
                refused |= refuse("--font");
            sheet_current = 0;
        } else if (strcmp(arg, "--font-family") == 0 && i + 1 < argc) {
            char spec[64];
            char *font;
            if (snprintf(spec, sizeof spec, "%s", argv[++i]) >= (int)sizeof spec ||
                (font = strchr(spec, '=')) == NULL)
                return fail("--font-family wants CLASS=FONT");
            *font++ = '\0';
            if (rmgui_showcase_assign_font(spec, font) != 0)
                refused |= refuse("--font-family");
            sheet_current = 0;
        } else if (strcmp(arg, "--reset") == 0) {
            if (rmgui_showcase_reset() != 0)
                return fail("--reset could not reinstall the loaded style");
            sheet_current = 0;
        } else if (strcmp(arg, "--export") == 0) {
            (void)rmgui_showcase_export();
            if (frame() != 0)
                return fail("frame after --export");
            emit(rmgui_showcase_export_line());
            emitted = 1;
        } else if (strcmp(arg, "--export-text") == 0 && i + 1 < argc) {
            if (write_export(argv[++i]) != 0)
                return fail("no verified export to write (run --export first)");
            emitted = 1;
        } else if (strcmp(arg, "--sheet") == 0 && i + 1 < argc) {
            if (write_sheet(argv[++i]) != 0)
                return fail("could not write the sheet raster");
            emitted = 1;
        } else if (strcmp(arg, "--help") == 0) {
            usage();
            return 0;
        } else {
            usage();
            return fail("unknown argument");
        }
    }
    if (!emitted)
        receipt();
    if (damage_log != NULL) {
        FILE *log = fopen(damage_log, "a");
        if (log != NULL) {
            damage_counts(log);
            fclose(log);
        }
    }
    free(quiet_copy);
    free(damage_copy);
    rmgui_showcase_shutdown();
    return refused;
}
