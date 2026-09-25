/*
 * ui_style.c — schema-v1 UI style kernel: the installed-style singleton,
 * validation and installation (#783).
 *
 * Responsibility: the single definitions of the style singleton state (the
 * current/builtin pointers, generation, ownership flag, the deferred-reload
 * poll boundary and the diagnostic string/count state), schema validation
 * with its typed error strings, transactional install/release and the
 * metric-sanity bound the resolver shares. The builtin declaration table
 * lives in ui_style_builtin.c and the resolution/measure-cache bodies in
 * ui_style_resolve.c; this four-file split has no private header, so the two
 * family-private seams below are declared here once. Loading external
 * overrides remains the decoder's job (src/ui_style_decode.c); the only edge
 * back to it is the reload handler the decoder installs.
 *
 * Provenance: bodies moved byte-verbatim from client/src/ui_style.c (#783);
 * only module headers, import lines and the two visibility widenings named
 * at the seams differ.
 */
#include "style.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Family-private seams (#783). Every mutable object keeps exactly one C
 * definition; the definitions live in the sibling units named here.
 */
/* The compiled-in default declaration (ui_style_builtin.c). Fills a
 * caller-owned snapshot; the fill order and values are the product's default
 * theme and must not change. */
void rmgui__style_builtin_fill(rmgui_style_snapshot_t *style);
/* Clears the bounded measure cache (ui_style_resolve.c); install calls it so
 * a freshly installed generation never serves a record cached for the old
 * one. */
void rmgui__style_cache_reset(void);

static rmgui_style_snapshot_t g_style_builtin;
static const rmgui_style_snapshot_t *g_style_current;
static int g_style_current_owned;
static uint64_t g_style_generation;
static uint64_t g_style_diagnostics;
static char g_style_last_diagnostic[RMGUI_STYLE_ERROR_CAP];
static int g_style_boundary_active;
static rmgui_style_reload_fn g_style_reload_handler;


static void style_ensure_current(void)
{
    if (g_style_current != NULL)
        return;
    rmgui__style_builtin_fill(&g_style_builtin);
    g_style_builtin.generation = ++g_style_generation;
    g_style_current = &g_style_builtin;
}

static void style_error(char *error, size_t cap, const char *message)
{
    if (error != NULL && cap != 0)
        (void)snprintf(error, cap, "%s", message);
}

int rmgui__style_metric_valid(int value)
{
    return value >= 0 && value <= 4096;
}

static int style_text_style_valid(rmgui_style_text_t value)
{
    return value >= RMGUI_STYLE_TEXT_BODY && value < RMGUI_STYLE_TEXT_COUNT;
}

static int style_window_frame_valid(
    const rmgui_window_frame_style_t *frame)
{
    return rmgui__style_metric_valid(frame->title_pad_h) &&
           frame->border_w > 0 && rmgui__style_metric_valid(frame->border_w) &&
           frame->control_size > 0 &&
           rmgui__style_metric_valid(frame->control_size) &&
           rmgui__style_metric_valid(frame->control_gap) &&
           rmgui__style_metric_valid(frame->frame_inner_inset) &&
           rmgui__style_metric_valid(frame->control_right) &&
           rmgui__style_metric_valid(frame->control_face_inset) &&
           rmgui__style_metric_valid(frame->card_margin) &&
           frame->card_close_hit > 0 &&
           rmgui__style_metric_valid(frame->card_close_hit) &&
           frame->card_close_face > 0 &&
           rmgui__style_metric_valid(frame->card_close_face) &&
           rmgui__style_metric_valid(frame->tab_gap) &&
           rmgui__style_metric_valid(frame->tab_pad_x) &&
           rmgui__style_metric_valid(frame->tab_start_x) &&
           rmgui__style_metric_valid(frame->orb_x) &&
           rmgui__style_metric_valid(frame->orb_y) &&
           frame->orb_w > 0 && rmgui__style_metric_valid(frame->orb_w) &&
           frame->orb_h > 0 && rmgui__style_metric_valid(frame->orb_h) &&
           frame->clock_w > 0 && rmgui__style_metric_valid(frame->clock_w) &&
           rmgui__style_metric_valid(frame->clock_right_pad) &&
           frame->mixer_w > 0 && rmgui__style_metric_valid(frame->mixer_w) &&
           frame->mixer_h > 0 && rmgui__style_metric_valid(frame->mixer_h) &&
           rmgui__style_metric_valid(frame->mixer_margin) &&
           frame->resize_grip > 0 &&
           rmgui__style_metric_valid(frame->resize_grip) &&
           frame->resize_edge > 0 &&
           rmgui__style_metric_valid(frame->resize_edge) &&
           style_text_style_valid(frame->text_style);
}

int rmgui_style_validate(const rmgui_style_snapshot_t *style,
                      char *error, size_t error_cap)
{
#define STYLE_REQUIRE(condition, message) \
    do { \
        if (!(condition)) { \
            style_error(error, error_cap, (message)); \
            return -1; \
        } \
    } while (0)
    STYLE_REQUIRE(style != NULL, "style table is null");
    STYLE_REQUIRE(style->schema_version == RMGUI_STYLE_SCHEMA_VERSION,
                  "unknown style schema version");
    STYLE_REQUIRE(rmgui__style_metric_valid(style->spacing.xs) &&
                  rmgui__style_metric_valid(style->spacing.sm) &&
                  rmgui__style_metric_valid(style->spacing.md) &&
                  rmgui__style_metric_valid(style->spacing.lg) &&
                  rmgui__style_metric_valid(style->spacing.xl) &&
                  style->spacing.xs <= style->spacing.sm &&
                  style->spacing.sm <= style->spacing.md &&
                  style->spacing.md <= style->spacing.lg &&
                  style->spacing.lg <= style->spacing.xl,
                  "spacing tokens must be finite ordered integers");
    STYLE_REQUIRE(rmgui__style_metric_valid(style->button.pad_x) &&
                  rmgui__style_metric_valid(style->button.pad_y) &&
                  rmgui__style_metric_valid(style->button.gap) &&
                  style_text_style_valid(style->button.text_style),
                  "button template contains an invalid name or metric");
    STYLE_REQUIRE(rmgui__style_metric_valid(style->dropdown.min_h) &&
                  rmgui__style_metric_valid(style->dropdown.pad_x) &&
                  rmgui__style_metric_valid(style->dropdown.pad_y) &&
                  rmgui__style_metric_valid(style->dropdown.gap) &&
                  rmgui__style_metric_valid(style->dropdown.chevron_w) &&
                  style_text_style_valid(style->dropdown.text_style),
                  "dropdown template contains an invalid name or metric");
    STYLE_REQUIRE(style->slider.track_h > 0 &&
                  rmgui__style_metric_valid(style->slider.track_h) &&
                  style->slider.thumb_w > 0 &&
                  rmgui__style_metric_valid(style->slider.thumb_w),
                  "slider template contains an invalid metric");
    STYLE_REQUIRE(style->radio.indicator_size > 0 &&
                  rmgui__style_metric_valid(style->radio.indicator_size),
                  "radio template contains an invalid metric");
    STYLE_REQUIRE(rmgui__style_metric_valid(style->list_row.min_h) &&
                  rmgui__style_metric_valid(style->list_row.pad_x) &&
                  rmgui__style_metric_valid(style->list_row.pad_y) &&
                  rmgui__style_metric_valid(style->list_row.gap) &&
                  style_text_style_valid(style->list_row.text_style),
                  "list-row template contains an invalid name or metric");
    STYLE_REQUIRE(rmgui__style_metric_valid(style->field.pad) &&
                  rmgui__style_metric_valid(style->field.border_w),
                  "field template contains an invalid metric");
    STYLE_REQUIRE(rmgui__style_metric_valid(style->tab.pad_x) &&
                  rmgui__style_metric_valid(style->tab.pad_y) &&
                  rmgui__style_metric_valid(style->tab.gap) &&
                  style->tab.border_w > 0 &&
                  rmgui__style_metric_valid(style->tab.border_w) &&
                  style_text_style_valid(style->tab.text_style),
                  "tab template contains an invalid name or metric");
    STYLE_REQUIRE(style_window_frame_valid(&style->window_frame),
                  "window-frame template contains an invalid metric");
    STYLE_REQUIRE(style->context_menu.min_w > 0 &&
                  rmgui__style_metric_valid(style->context_menu.min_w) &&
                  style->context_menu.min_h > 0 &&
                  rmgui__style_metric_valid(style->context_menu.min_h) &&
                  rmgui__style_metric_valid(style->context_menu.pad_x) &&
                  rmgui__style_metric_valid(style->context_menu.pad_y) &&
                  rmgui__style_metric_valid(style->context_menu.gap) &&
                  style->context_menu.border_w > 0 &&
                  rmgui__style_metric_valid(style->context_menu.border_w) &&
                  style_text_style_valid(style->context_menu.text_style),
                  "context-menu template contains an invalid name or metric");
    STYLE_REQUIRE(style->typography.body >= -64 &&
                  style->typography.body <= 256 &&
                  style->typography.heading >= -64 &&
                  style->typography.heading <= 256 &&
                  style->typography.button >= -64 &&
                  style->typography.button <= 256,
                  "typography token is outside the finite range");
    style_error(error, error_cap, "");
    return 0;
#undef STYLE_REQUIRE
}

void rmgui_style_report_diagnostic(const char *message)
{
    if (message == NULL || message[0] == '\0')
        message = "style operation failed";
    (void)snprintf(g_style_last_diagnostic,
                   sizeof g_style_last_diagnostic, "%s", message);
    ++g_style_diagnostics;
    fprintf(stderr, "ui style: %s\n", g_style_last_diagnostic);
}

const char *rmgui_style_last_diagnostic(void)
{
    return g_style_last_diagnostic;
}

rmgui_style_snapshot_t *rmgui_style_load_builtin(void)
{
    rmgui_style_snapshot_t *style = malloc(sizeof *style);
    if (style != NULL)
        rmgui__style_builtin_fill(style);
    return style;
}

void rmgui_style_set_reload_handler(rmgui_style_reload_fn handler)
{
    g_style_reload_handler = handler;
}

const rmgui_style_snapshot_t *rmgui_style_current(void)
{
    if (!g_style_boundary_active) {
        g_style_boundary_active = 1;
        if (g_style_reload_handler != NULL)
            g_style_reload_handler();
        g_style_boundary_active = 0;
    }
    style_ensure_current();
    return g_style_current;
}

int rmgui_style_install(rmgui_style_snapshot_t *style,
                     char *error, size_t error_cap)
{
    const rmgui_style_snapshot_t *old;
    int old_owned;
    if (rmgui_style_validate(style, error, error_cap) != 0) {
        rmgui_style_report_diagnostic(error != NULL && error[0] != '\0'
                                       ? error : "style validation failed");
        return -1;
    }
    style_ensure_current();
    old = g_style_current;
    old_owned = g_style_current_owned;
    style->generation = ++g_style_generation;
    g_style_current = style;
    g_style_current_owned = 1;
    rmgui__style_cache_reset();
    if (old_owned)
        free((void *)old);
    return 0;
}

void rmgui_style_release(rmgui_style_snapshot_t *style)
{
    style_ensure_current();
    if (style != NULL && style != g_style_current)
        free(style);
}

uint64_t rmgui_style_diagnostic_count(void)
{
    return g_style_diagnostics;
}
