/*
 * rmgui_showcase_page_motion.c — the MOTION exhibit page: motion.h values
 * (easing curves, tweens, springs, the wave, noise and the generator) driving
 * elements painted through layer.h transforms. Part of the showcase host;
 * see rmgui_showcase_internal.h.
 *
 * Three scrollable columns: the interactive rounded stage first, followed
 * by the easing/spring/wave/noise curves and the live numeric readout.
 * Radius, Corners and Cast change the same four-corner geometry used by
 * the caller-painted card/Pulse face and the motion driver's shadow/glow.
 *
 * The Shake, Locked and Pulse buttons and the card's lift take their
 * interaction motion (shake, refusal, hover glow, lift scale and shadow)
 * from rmgui_element_motion_* under the resolved BUTTON record, and the
 * card's drag sway and kick from rmgui_element_sway_* at the page's own
 * largest angle; the page composes only its exhibit-only pulse wave,
 * rise, grab pivot and slot springs on top of the driver's visual.
 *
 * Everything that moves is a function of the input sequence and the showcase
 * clock: the advance hook steps each tween, spring, element motion and the
 * sway by the clock's dt, and the sway sends the card upright at its rest
 * deadline's exact clock time, so any split of an advance paints the same
 * bytes.
 * Transforms are paint-only: the card's arranged rect moves once, when it is
 * dropped, and a spring carries its painted offset from the old place to the
 * new one. The three allocated layers live while the page does: allocated
 * when the page is entered, freed when it is left.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

/* The exhibit cells. The nine buttons come first, in hotspot order. */
enum {
    CELL_SHAKE,
    CELL_LOCKED,
    CELL_PULSE,
    CELL_SCORE,
    CELL_POP,
    CELL_FLASH,
    CELL_PIXEL,
    CELL_BOUNDS,
    CELL_KICK,
    CELL_RADIUS,
    CELL_CORNERS,
    CELL_CAST,
    CELL_BUTTON_COUNT,
    CELL_CARD = CELL_BUTTON_COUNT,
    CELL_SLOT_A,
    CELL_SLOT_B,
    CELL_BADGE,
    CELL_SCORE_VALUE,
    CELL_IDENTITY_PLAIN,
    CELL_IDENTITY_LAYER,
    CELL_CURVE, /* one per rmgui_motion_ease_t, CELL_CURVE + ease */
    CELL_SPRING_PLOT = CELL_CURVE + 5,
    CELL_SINE,
    CELL_NOISE,
    CELL_READOUT,
    /* Paints last in the page body: the card, above every neighbour, then
     * the sheet flash. */
    CELL_TOP,
    CELL_VIEWPORT,
    CELL_COUNT,
    /* Container ids start here: node_id(TAG_EXHIBIT, CONTAINER_BASE + n). */
    CONTAINER_BASE = 64
};

typedef char rmgui_motion_curve_per_ease[
    CELL_SPRING_PLOT - CELL_CURVE == RMGUI_MOTION_EASE_OUT_BACK + 1 ? 1 : -1];

static const char *const CELL_NAMES[CELL_COUNT] = {
    "shake",        "locked",         "pulse",        "score",
    "pop",          "flash",          "pixel",        "bounds",
    "kick",         "radius",         "corners",      "cast",
    "card",         "slot-a",         "slot-b",
    "badge",        "score-value",    "identity-plain", "identity-layer",
    "curve-linear", "curve-in-quad",  "curve-out-quad", "curve-in-out-quad",
    "curve-out-back", "spring-plot",  "sine",         "noise",
    "readout",      "top",            "motion-scroll"};

static const char *const BUTTON_LABELS[CELL_BUTTON_COUNT] = {
    "Shake", "Locked", "Pulse", "Score", "Pop", "Flash", "Pixel", "Bounds", "Kick",
    "Radius", "Corners", "Cast"};

static const char CARD_LABEL[] = "Grab me";
static const char BADGE_LABEL[] = "+1";
static const char IDENTITY_LABEL[] = "Same";

#define EASE_PREFIX (sizeof "RMGUI_MOTION_EASE_" - 1u)
#define MODE_PREFIX (sizeof "RMGUI_DRAW_MODE_" - 1u)
#define FILTER_PREFIX (sizeof "RMGUI_LAYER_FILTER_" - 1u)

/* Geometry, logical px: every use goes through dpx(). */
#define BUTTON_W 76
#define PLOT_W 112
/* The noise plot: one noise lattice step per NOISE_CELL_PX logical px. */
#define NOISE_CELL_PX 14
#define PLOT_H 36
#define CURVE_W 216
#define READOUT_W 312
#define READOUT_LINES 16
#define SLOT_W 216
#define SLOT_H 128
#define CARD_W 150
#define CARD_H 72
#define BADGE_W 44
#define SCORE_W 72
#define IDENTITY_W 88
#define PLOT_PAD 2
#define MARKER 5

/* Exhibit-only tween lifetimes and the pulse wave's period. */
#define POP_IN_MS 380u
#define POP_OUT_MS 240u
#define SCORE_MS 1000u
#define SCORE_TO 1250
#define FLASH_MS 260u
#define FLASH_ALPHA 200
#define PULSE_PERIOD_MS 1200u
/* Exhibit-only timing and geometry; all authored effect magnitudes live in
 * the resolved BUTTON motion record. */
#define LIFT_RISE_PX 6
/* The card's largest sway angle, degrees. */
#define SWAY_MAX_DEG 8
/* Kick's impulse: two full leans of undamped swing. */
#define KICK_Q16 (2 * RMGUI_MOTION_ONE)
/* The step-response plot: two springs, SPRING_PLOT_MS per sample, PLOT_W
 * samples stretched across the plot's device width. */
#define SPRING_PLOT_MS 10
#define SPRING_PLOT_TO (32 * RMGUI_MOTION_ONE)

enum { SLOT_A, SLOT_B };

/* Page state: entered with the page, dropped when it is left. */
static struct {
    int entered;
    /* Allocated layers: the card (lift, sway, shadow), the badge (scale,
     * opacity) and the pulse button (glow mask). `direct` is never
     * allocated: whole-pixel offsets and the identity paint directly. */
    rmgui_layer_t card_layer, badge_layer, pulse_layer, direct;
    rmgui_fb_t diagnostic[2];
    rmgui_button_t buttons[CELL_BUTTON_COUNT];
    rmgui_button_t card_button;
    rmgui_motion_tween_t pop, score, flash;
    rmgui_style_motion_resolved_t motion;
    uint64_t motion_generation;
    int pop_shown, score_started, hovered, nearest, show_bounds;
    rmgui_motion_rng_t rng;
    unsigned radius;
    int asymmetric, no_cast;
    uint32_t rng_from; /* the g.seed the generator was seeded with */
    uint32_t refuse_seed;
    /* The interaction motion of the Shake, Locked and Pulse buttons and the
     * card, under mo.motion. */
    rmgui_element_motion_t shake_motion, locked_motion, pulse_motion, card_motion;
    rmgui_element_sway_t sway;
    rmgui_motion_spring_t dx, dy;
    int held, slot;
    /* The sway's pivot, px from the card's arranged corner: the grab point,
     * its base's centre until the first grab. */
    int grab_x, grab_y, last_x; /* last_x: the pointer's x at the last grab or drag */
    unsigned kicks;             /* Kick activations since the page was entered */
    int32_t spring_curve[2][PLOT_W];
    /* Written by the last paint. */
    uint32_t shake_digest;
    int identity_equal;
    /* The tree: where each cell was built this frame. */
    size_t nodes[CELL_COUNT];
    int built[CELL_COUNT];
    size_t root;
    uint32_t scroll;
} mo;

static const rmgui_layer_transform_t IDENTITY = RMGUI_LAYER_IDENTITY;

/* ------------------------------------------------------------ the values */

static int tween_running(const rmgui_motion_tween_t *t)
{
    return t->elapsed_ms < t->duration_ms;
}

static int32_t tween_progress(const rmgui_motion_tween_t *t)
{
    return SHOW(rmgui_motion_ease)(t->ease, t->elapsed_ms, t->duration_ms);
}

/* 1 while `spring` is off its target or moving: a copy stepped by 1 ms
 * reports a change exactly then. */
static int spring_moving(const rmgui_motion_spring_t *spring)
{
    rmgui_motion_spring_t probe = *spring;
    return rmgui_motion_spring_step(&probe, 1);
}

/* These caller-painted faces deliberately differ from the installed skin.
 * The same device-pixel radius feeds their face and their motion cast. */
static int face_radius(void)
{
    static const int radii[] = {0, 8, 18, 28};
    return dpx(radii[mo.radius]);
}

static rmgui_corner_radii_t face_radii(int card)
{
    int r = card ? face_radius() : face_radius() * 2 / 3;
    return mo.asymmetric ? (rmgui_corner_radii_t){r, r / 8, r * 2 / 3, 0} :
                           SHOW(rmgui_corner_radii_uniform)(r);
}

/* Motion uses the installed BUTTON timing, with caller-owned face geometry
 * passed explicitly so the cast and the painted corners cannot diverge. */
static unsigned element_visual(const rmgui_element_motion_t *m, rmgui_layer_transform_t *t,
                               rmgui_layer_shadow_t *shadow)
{
    rmgui_style_resolved_t rs;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return SHOW(rmgui_element_motion_visual)(m, NULL, face_radii(m == &mo.card_motion), t, shadow);
    rs.motion = mo.motion;
    unsigned flags = SHOW(rmgui_element_motion_visual)(m, &rs,
        face_radii(m == &mo.card_motion), t, shadow);
    if (mo.no_cast) {
        shadow->color.a = 0;
        flags &= ~RMGUI_ELEMENT_MOTION_VISUAL_SHADOW;
    }
    return flags;
}

/* `m`'s whole-pixel shake offset: its attention shake plus its refusal. */
static int shake_px(const rmgui_element_motion_t *m)
{
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    (void)element_visual(m, &t, &shadow);
    return t.offset_x_q16 / RMGUI_MOTION_ONE;
}

/* The badge's scale: the pop-in overshoots, the pop-out runs it to 0. */
static int32_t pop_scale(void)
{
    int32_t p = tween_progress(&mo.pop);
    return mo.pop_shown ? SHOW(rmgui_motion_mix)(0, mo.motion.press_pop_scale_q16, p)
                        : rmgui_motion_mix(mo.motion.press_pop_scale_q16, 0, p);
}

static int pop_opacity(void)
{
    int32_t s = pop_scale();
    return rmgui_motion_mix(0, 255, s < 0 ? 0 : s > RMGUI_MOTION_ONE ? RMGUI_MOTION_ONE : s);
}

static int score_shown(void)
{
    return mo.score_started ? rmgui_motion_mix(0, SCORE_TO, tween_progress(&mo.score)) : 0;
}

static int flash_alpha(void)
{
    return rmgui_motion_mix(FLASH_ALPHA, 0, tween_progress(&mo.flash));
}

/* The pulse's wave, 0..ONE, on the showcase clock. */
static int32_t pulse_wave(void)
{
    int32_t turns = (int32_t)((uint64_t)(g.clock_ms % PULSE_PERIOD_MS) *
                              RMGUI_MOTION_ONE / PULSE_PERIOD_MS);
    return (rmgui_motion_sine(turns) + RMGUI_MOTION_ONE) / 2;
}

/* The driver's hover glow on the pulse, its alpha breathing with the pulse
 * wave. */
static void pulse_glow(rmgui_layer_shadow_t *glow)
{
    rmgui_layer_transform_t t;

    (void)element_visual(&mo.pulse_motion, &t, glow);
    glow->color.a =
        (uint8_t)(glow->color.a * rmgui_motion_mix(150, 255, pulse_wave()) / 255);
}

/* The pulse's face tinted toward the glow colour by the wave, as far as the
 * driver's HOVER level has come on, whatever the glow's alpha or blur. */
static rmgui_color_t pulse_face(rmgui_color_t face)
{
    int32_t on = SHOW(rmgui_element_motion_progress)(&mo.pulse_motion,
                                                     RMGUI_ELEMENT_MOTION_HOVER);
    return SHOW(rmgui_motion_mix_color)(face, mo.motion.hover_glow,
                                        rmgui_motion_mix(0, pulse_wave() / 3, on));
}

/* The card's transform and shadow for its arranged rect `r`; 1 when the
 * shadow casts. The driver gives the lift's scale and shadow; the rise
 * (by the driver's LIFTED progress, whatever the lift scale), sway, grab
 * pivot and slot offsets compose on top. */
static int card_transform(rmgui_rect_t r, rmgui_layer_transform_t *t,
                          rmgui_layer_shadow_t *shadow)
{
    unsigned flags = element_visual(&mo.card_motion, t, shadow);
    int32_t lift = rmgui_element_motion_progress(&mo.card_motion, RMGUI_ELEMENT_MOTION_LIFTED);

    t->offset_x_q16 = mo.dx.value_q16;
    t->offset_y_q16 =
        mo.dy.value_q16 - rmgui_motion_mix(0, dpx(LIFT_RISE_PX) * RMGUI_MOTION_ONE, lift);
    t->rotation_turns_q16 =
        SHOW(rmgui_element_sway_turns_q16)(&mo.sway, SWAY_MAX_DEG * RMGUI_MOTION_ONE);
    t->pivot_x_q16 = (mo.grab_x - r.w / 2) * RMGUI_MOTION_ONE;
    t->pivot_y_q16 = (mo.grab_y - r.h / 2) * RMGUI_MOTION_ONE;
    t->filter = mo.nearest ? RMGUI_LAYER_FILTER_NEAREST : RMGUI_LAYER_FILTER_BILINEAR;
    return (flags & SHOW(RMGUI_ELEMENT_MOTION_VISUAL_SHADOW)) != 0;
}

static int page_is_live(void)
{
    return g.ready && mo.entered && PAGES[g.page].hooks == &MOTION_PAGE;
}

static rmgui_rect_t cell_rect(int cell)
{
    rmgui_rect_t none = {0, 0, 0, 0};
    return mo.built[cell] ? node_rect(mo.nodes[cell]) : none;
}

/* The page body's visible rect: where the card and the badge may paint. */
static rmgui_rect_t body_clip(void)
{
    const rmgui_layout_snapshot_node_t *root = rmgui_layout_snapshot_node(&g.kernel, mo.root);
    rmgui_rect_t none = {0, 0, 0, 0};
    return root != NULL ? rmgui_rect_intersect(root->rect, root->clip) : none;
}

static rmgui_rect_t card_bounds(rmgui_rect_t r)
{
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    int casts = card_transform(r, &t, &shadow);
    return SHOW(rmgui_layer_bounds)(r, &t, casts ? &shadow : NULL,
                                     casts ? shadow.blur_px : 0);
}

/* ------------------------------------------------------------- lifetime */

static void reseed(void)
{
    SHOW(rmgui_motion_rng_seed)(&mo.rng, g.seed);
    mo.rng_from = g.seed;
    mo.refuse_seed = SHOW(rmgui_motion_rng_next)(&mo.rng);
}

/* The generator follows rmgui_showcase_seed before its next use. */
static void sync_seed(void)
{
    if (mo.rng_from != g.seed)
        reseed();
}

/* Plot the styled response against a faster, less damped comparison. */
static int plot_springs(void)
{
    int series;
    int x;

    for (series = 0; series < 2; ++series) {
        rmgui_motion_spring_t s;
        uint16_t stiffness = series ? 2 * mo.motion.spring_stiffness
                                    : mo.motion.spring_stiffness;
        uint16_t damping = series ? mo.motion.spring_damping / 2
                                  : mo.motion.spring_damping;
        if (SHOW(rmgui_motion_spring_init)(&s, 0, stiffness, damping) != 0)
            return -1;
        s.target_q16 = SPRING_PLOT_TO;
        for (x = 0; x < PLOT_W; ++x) {
            mo.spring_curve[series][x] = s.value_q16;
            (void)SHOW(rmgui_motion_spring_step)(&s, SPRING_PLOT_MS);
        }
    }
    return 0;
}

static void finish(rmgui_motion_tween_t *t, uint32_t duration_ms, rmgui_motion_ease_t ease)
{
    *t = (rmgui_motion_tween_t){duration_ms, duration_ms, ease};
}

/* Steps every element motion and the sway by dt_ms under mo.motion: a step
 * of 0 applies the record's spring constants and shake durations without
 * moving. */
static void step_elements(uint16_t dt_ms)
{
    (void)SHOW(rmgui_element_motion_step)(&mo.shake_motion, &mo.motion, dt_ms);
    (void)rmgui_element_motion_step(&mo.locked_motion, &mo.motion, dt_ms);
    (void)rmgui_element_motion_step(&mo.pulse_motion, &mo.motion, dt_ms);
    (void)rmgui_element_motion_step(&mo.card_motion, &mo.motion, dt_ms);
    (void)SHOW(rmgui_element_sway_step)(&mo.sway, &mo.motion, dt_ms);
}

/* Generation changes are explicit style edits; spring position and velocity
 * and a running shake's phase survive a preset change, while their
 * coefficients, durations and paint use the new resolved BUTTON record
 * immediately. */
static int sync_style_motion(void)
{
    rmgui_style_resolved_t rs;
    if (mo.motion_generation == g.style_generation)
        return 0;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return -1;
    mo.motion = rs.motion;
    mo.motion_generation = g.style_generation;
    step_elements(0);
    mo.dx.stiffness = mo.dy.stiffness = mo.motion.spring_stiffness;
    mo.dx.damping = mo.dy.damping = mo.motion.spring_damping;
    return plot_springs();
}

static void leave_motion(void)
{
    SHOW(rmgui_layer_free)(&mo.card_layer);
    SHOW(rmgui_layer_free)(&mo.badge_layer);
    SHOW(rmgui_layer_free)(&mo.pulse_layer);
    rmgui_fb_free(&mo.diagnostic[0]);
    rmgui_fb_free(&mo.diagnostic[1]);
    memset(&mo, 0, sizeof mo);
}

/* Page entry: the layers sized for the current scale (a scale change leaves
 * the page, so they are re-sized on the next entry), every value at rest,
 * the generator seeded. */
static int enter_motion(void)
{
    rmgui_style_resolved_t rs;
    memset(&mo, 0, sizeof mo);
    if (SHOW(rmgui_layer_alloc)(&mo.card_layer, dpx(CARD_W), dpx(CARD_H),
                                dpx(16)) != 0 ||
        rmgui_layer_alloc(&mo.badge_layer, dpx(BADGE_W), dpx(TOGGLE_H),
                          dpx(16)) != 0 ||
        rmgui_layer_alloc(&mo.pulse_layer, dpx(BUTTON_W), dpx(TOGGLE_H),
                          dpx(16)) != 0) {
        leave_motion();
        note_diagnostic("the motion page's layers could not be allocated");
        return -1;
    }
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0) {
        leave_motion();
        return -1;
    }
    mo.motion = rs.motion;
    mo.motion_generation = g.style_generation;
    SHOW(rmgui_element_motion_init)(&mo.shake_motion, &mo.motion);
    rmgui_element_motion_init(&mo.locked_motion, &mo.motion);
    rmgui_element_motion_init(&mo.pulse_motion, &mo.motion);
    rmgui_element_motion_init(&mo.card_motion, &mo.motion);
    SHOW(rmgui_element_sway_init)(&mo.sway, &mo.motion);
    if (rmgui_motion_spring_init(&mo.dx, 0, mo.motion.spring_stiffness,
                                 mo.motion.spring_damping) != 0 ||
        rmgui_motion_spring_init(&mo.dy, 0, mo.motion.spring_stiffness,
                                 mo.motion.spring_damping) != 0 ||
        plot_springs() != 0) {
        leave_motion();
        note_diagnostic("a motion page spring was refused");
        return -1;
    }
    finish(&mo.pop, POP_OUT_MS, RMGUI_MOTION_EASE_IN_QUAD);
    finish(&mo.score, SCORE_MS, RMGUI_MOTION_EASE_LINEAR);
    finish(&mo.flash, FLASH_MS, RMGUI_MOTION_EASE_OUT_QUAD);
    mo.buttons[CELL_LOCKED].states = RMGUI_STYLE_STATE_DISABLED;
    mo.radius = 2;
    mo.asymmetric = 0;
    mo.slot = SLOT_A;
    mo.grab_x = dpx(CARD_W) / 2;
    mo.grab_y = dpx(CARD_H);
    reseed();
    mo.entered = 1;
    return 0;
}

/* ----------------------------------------------------------------- build */

static int add_cell(rmgui_layout_node_t *node, int parent, int cell)
{
    if (exhibit_node(node, parent, cell, &mo.nodes[cell]) != 0)
        return -1;
    mo.built[cell] = 1;
    return 0;
}

static int add_fixed(int parent, int cell, int w, int h)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_w = w;
    node.preferred_h = h;
    return add_cell(&node, parent, cell);
}

static int add_button(int parent, int cell)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_BUTTON);
    node.preferred_w = dpx(BUTTON_W);
    node.preferred_h = dpx(TOGGLE_H);
    node.focusable = 1;
    return add_cell(&node, parent, cell);
}

static int add_box(int parent, unsigned serial, rmgui_layout_node_kind_t kind,
                   int w, unsigned flex, size_t *out_index)
{
    rmgui_layout_node_t node = node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + serial), kind);
    node.gap = kind == RMGUI_LAYOUT_NODE_KIND_HBOX ? dpx(MARGIN) : dpx(ROW_GAP);
    node.preferred_w = w;
    node.min_w = 0;
    node.flex = flex;
    /* A column stretches its prose to its width, so it wraps there; a row
     * keeps each child's own height. */
    node.align = kind == RMGUI_LAYOUT_NODE_KIND_VBOX ? RMGUI_LAYOUT_ALIGN_STRETCH
                                                     : RMGUI_LAYOUT_ALIGN_START;
    return node_append(&node, parent, out_index);
}

static int add_prose(int parent, const char *text)
{
    return add_paragraph(parent, text, -1, 1, 0, 0);
}

/* A drop slot: a box of SLOT_W x SLOT_H centring the card when it holds it. */
static int add_slot(int parent, int cell, int slot)
{
    rmgui_layout_node_t node =
        node_new(node_id(TAG_EXHIBIT, (unsigned)cell), RMGUI_LAYOUT_NODE_KIND_VBOX);
    node.preferred_w = dpx(SLOT_W);
    node.preferred_h = dpx(SLOT_H);
    node.align = RMGUI_LAYOUT_ALIGN_CENTER;
    node.main_align = RMGUI_LAYOUT_MAIN_ALIGN_CENTER;
    if (add_cell(&node, parent, cell) != 0)
        return -1;
    return mo.slot == slot ? add_fixed((int)mo.nodes[cell], CELL_CARD, dpx(CARD_W), dpx(CARD_H))
                           : 0;
}

static int build_curves(int parent)
{
    size_t column = 0;
    int ease;

    if (add_box(parent, 1, RMGUI_LAYOUT_NODE_KIND_VBOX, dpx(CURVE_W), 0, &column) != 0)
        return -1;
    for (ease = 0; ease <= (int)RMGUI_MOTION_EASE_OUT_BACK; ++ease)
        if (add_fixed((int)column, CELL_CURVE + ease, dpx(CURVE_W), dpx(PLOT_H)) != 0)
            return -1;
    if (add_fixed((int)column, CELL_SPRING_PLOT, dpx(CURVE_W), dpx(PLOT_H)) != 0 ||
        add_fixed((int)column, CELL_SINE, dpx(CURVE_W), dpx(PLOT_H)) != 0 ||
        add_fixed((int)column, CELL_NOISE, dpx(CURVE_W), dpx(PLOT_H)) != 0)
        return -1;
    return add_prose((int)column,
                     text_slot(NULL,
                               "A dot is a running tween. ONE=%d damping<=%d",
                               SHOW(RMGUI_MOTION_ONE),
                               (int)UINT16_MAX));
}

static int build_stage(int parent)
{
    size_t column = 0;
    size_t row = 0;
    /* The stage's narrowest width: its widest row, five buttons and the
     * badge with the five gaps between them. */
    int stage_w = 5 * dpx(BUTTON_W) + dpx(BADGE_W) + 5 * dpx(MARGIN);

    if (add_box(parent, 2, RMGUI_LAYOUT_NODE_KIND_VBOX, stage_w, 0, &column) != 0 ||
        add_prose((int)column,
                  "Hover Pulse; drag Grab me; change Radius, Corners or Cast.") != 0 ||
        add_box((int)column, 3, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0 ||
        add_button((int)row, CELL_SHAKE) != 0 || add_button((int)row, CELL_LOCKED) != 0 ||
        add_button((int)row, CELL_PULSE) != 0 || add_button((int)row, CELL_SCORE) != 0 ||
        add_fixed((int)row, CELL_SCORE_VALUE, dpx(SCORE_W), dpx(TOGGLE_H)) != 0 ||
        add_box((int)column, 4, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0 ||
        add_button((int)row, CELL_POP) != 0 ||
        add_fixed((int)row, CELL_BADGE, dpx(BADGE_W), dpx(TOGGLE_H)) != 0 ||
        add_button((int)row, CELL_FLASH) != 0 || add_button((int)row, CELL_PIXEL) != 0 ||
        add_button((int)row, CELL_BOUNDS) != 0 || add_button((int)row, CELL_KICK) != 0 ||
        add_box((int)column, 5, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0 ||
        add_slot((int)row, CELL_SLOT_A, SLOT_A) != 0 ||
        add_slot((int)row, CELL_SLOT_B, SLOT_B) != 0)
        return -1;
    if (add_box((int)column, 8, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0 ||
        add_button((int)row, CELL_RADIUS) != 0 ||
        add_button((int)row, CELL_CORNERS) != 0 ||
        add_button((int)row, CELL_CAST) != 0)
        return -1;
    if (add_prose((int)column,
                  "Radius 0/8/18/28; Corners equal/mixed. Plain / identity pair below.") != 0 ||
        add_box((int)column, 6, RMGUI_LAYOUT_NODE_KIND_HBOX, 0, 0, &row) != 0 ||
        add_fixed((int)row, CELL_IDENTITY_PLAIN, dpx(IDENTITY_W), dpx(TOGGLE_H)) != 0 ||
        add_fixed((int)row, CELL_IDENTITY_LAYER, dpx(IDENTITY_W), dpx(TOGGLE_H)) != 0)
        return -1;
    return 0;
}

static int build_motion(int parent)
{
    size_t columns = 0;
    rmgui_layout_node_t root =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE), RMGUI_LAYOUT_NODE_KIND_VBOX);
    rmgui_layout_node_t row =
        node_new(node_id(TAG_EXHIBIT, CONTAINER_BASE + 7), RMGUI_LAYOUT_NODE_KIND_HBOX);
    rmgui_layout_node_t viewport =
        node_new(node_id(TAG_EXHIBIT, CELL_VIEWPORT), RMGUI_LAYOUT_NODE_KIND_SCROLL);
    rmgui_scroll_t scroll = {0};
    size_t viewport_index;

    if (!mo.entered && enter_motion() != 0)
        return -1;
    if (sync_style_motion() != 0)
        return -1;
    memset(mo.built, 0, sizeof mo.built);
    root.flex = 1;
    root.min_w = 0;
    root.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    /* Keep the interactive stage first; narrow/high-DPI sheets scroll the
     * same exhibits instead of leaving the card below the sheet. */
    row.gap = dpx(MARGIN);
    row.overflow = RMGUI_LAYOUT_OVERFLOW_WRAP;
    row.flex = 0;
    row.min_w = 0;
    row.align = RMGUI_LAYOUT_ALIGN_START;
    scroll.axes = RMGUI_SCROLL_AXES_Y;
    scroll.scrollbar = RMGUI_SCROLL_VISIBILITY_AUTOMATIC;
    if (rmgui_layout_scroll_declare(&g.kernel, viewport.id, &scroll, &mo.scroll) != 0)
        return -1;
    viewport.scroll = mo.scroll;
    viewport.overflow = RMGUI_LAYOUT_OVERFLOW_SCROLL_Y;
    viewport.flex = 1;
    viewport.align = RMGUI_LAYOUT_ALIGN_STRETCH;
    if (node_append(&root, parent, &mo.root) != 0 ||
        add_cell(&viewport, (int)mo.root, CELL_VIEWPORT) != 0)
        return -1;
    viewport_index = mo.nodes[CELL_VIEWPORT];
    if (node_append(&row, (int)viewport_index, &columns) != 0 ||
        build_stage((int)columns) != 0 || build_curves((int)columns) != 0 ||
        add_fixed((int)columns, CELL_READOUT, dpx(READOUT_W),
                  READOUT_LINES * rmgui_font_line_height(body_px())) != 0)
        return -1;
    /* One pixel, so it is published and painted: last in the body's paint
     * order. */
    return add_fixed((int)mo.root, CELL_TOP, 1, 1);
}

/* ---------------------------------------------------------------- plots */

/* The plot area of a curve cell, and where a value lands in it: lo_q16 at
 * the bottom row, hi_q16 at the top. */
static rmgui_rect_t plot_area(rmgui_rect_t cell)
{
    return (rmgui_rect_t){cell.x, cell.y, dpx(PLOT_W), cell.h};
}

static int plot_y(rmgui_rect_t area, int32_t v, int32_t lo, int32_t hi)
{
    int64_t span = (int64_t)area.h - 1 - 2 * dpx(PLOT_PAD);
    return area.y + dpx(PLOT_PAD) +
           (int)(span - ((int64_t)v - lo) * span / ((int64_t)hi - lo));
}

/* The column sample `i` of `count` (> 1) lands on: the samples span the
 * area's width, one per column when count == area.w. */
static int plot_x(rmgui_rect_t area, int i, int count)
{
    return area.x + (int)((int64_t)i * (area.w - 1) / (count - 1));
}

static void plot_frame(rmgui_target_t *target, int prepare, rmgui_rect_t area, int32_t lo, int32_t hi, int32_t mark)
{
    showcase_rmgui_draw_rect(target, prepare, area, g.style.colors.border);
    showcase_rmgui_draw_hline(target, prepare, area.x + 1, plot_y(area, mark, lo, hi), area.w - 2,
                     g.style.colors.text_muted);
}

/* `count` (> 1) samples of `v`, stretched across the area's width. The plots
 * join integer samples column by column, so they draw with antialias OFF:
 * one-pixel AA segments would blend their shared ends twice. */
static void plot_series(rmgui_target_t *target, int prepare, rmgui_rect_t area, const int32_t *v, int count, int32_t lo,
                        int32_t hi, rmgui_color_t color)
{
    rmgui_antialias_t saved = target->antialias;
    int x;
    target->antialias = RMGUI_ANTIALIAS_OFF;
    for (x = 1; x < count; ++x)
        showcase_rmgui_draw_line(target, prepare, plot_x(area, x - 1, count), plot_y(area, v[x - 1], lo, hi),
                        plot_x(area, x, count), plot_y(area, v[x], lo, hi), color);
    target->antialias = saved;
}

/* Sample `x` of `count` (> 1) of the curve a CELL_CURVE + ease, CELL_SINE or
 * CELL_NOISE cell plots: the ease over its whole domain, one turn of the
 * sine, and a noise cell every NOISE_CELL_PX logical px of the plot. */
static int32_t curve_sample(int cell, int x, int count)
{
    if (cell == CELL_SINE)
        return SHOW(rmgui_motion_sine)((int32_t)(x * RMGUI_MOTION_ONE / count));
    if (cell == CELL_NOISE)
        return SHOW(rmgui_motion_noise)(mo.refuse_seed,
                                        (int32_t)((int64_t)x * RMGUI_MOTION_ONE * PLOT_W /
                                                  ((int64_t)NOISE_CELL_PX * count)));
    return rmgui_motion_ease((rmgui_motion_ease_t)(cell - CELL_CURVE), (uint32_t)x,
                             (uint32_t)(count - 1));
}

/* A cell's curve sampled once per device column of the area, antialias OFF
 * as for plot_series. */
static void plot_curve(rmgui_target_t *target, int prepare, rmgui_rect_t area, int cell, int32_t lo, int32_t hi,
                       rmgui_color_t color)
{
    int32_t prev = curve_sample(cell, 0, area.w);
    rmgui_antialias_t saved = target->antialias;
    int x;
    target->antialias = RMGUI_ANTIALIAS_OFF;
    for (x = 1; x < area.w; ++x) {
        int32_t v = curve_sample(cell, x, area.w);
        showcase_rmgui_draw_line(target, prepare, area.x + x - 1, plot_y(area, prev, lo, hi), area.x + x,
                        plot_y(area, v, lo, hi), color);
        prev = v;
    }
    target->antialias = saved;
}

static void plot_dot(rmgui_target_t *target, int prepare, int x, int y)
{
    showcase_rmgui_draw_fill_rounded(target, prepare,
                            (rmgui_rect_t){x - dpx(MARKER) / 2, y - dpx(MARKER) / 2,
                                           dpx(MARKER), dpx(MARKER)},
                            dpx(MARKER) / 2, g.style.colors.focus);
}

/* A dot where `t`, running on `ease`, is on that curve. */
static void plot_tween(rmgui_target_t *target, int prepare, rmgui_rect_t area, const rmgui_motion_tween_t *t,
                       rmgui_motion_ease_t ease, int32_t lo, int32_t hi)
{
    if (!tween_running(t) || t->ease != ease)
        return;
    plot_dot(target, prepare, area.x + (int)((uint64_t)t->elapsed_ms * (uint64_t)(area.w - 1) / t->duration_ms),
             plot_y(area, tween_progress(t), lo, hi));
}

/* A dot where a driver channel's progress `p`, strictly between 0 and ONE,
 * is on the `on` curve: the first column that curve reaches p. The curve
 * plotted is `ease`; `on` is non-decreasing. */
static void plot_progress(rmgui_target_t *target, int prepare, rmgui_rect_t area, rmgui_motion_ease_t ease, rmgui_motion_ease_t on,
                          int32_t p, int32_t lo, int32_t hi)
{
    int x = 0;
    if (ease != on || p <= 0 || p >= RMGUI_MOTION_ONE)
        return;
    while (x < area.w - 1 && curve_sample(CELL_CURVE + (int)on, x, area.w) < p)
        ++x;
    plot_dot(target, prepare, area.x + x, plot_y(area, p, lo, hi));
}

static void paint_caption(rmgui_target_t *target, int prepare, rmgui_rect_t cell, rmgui_rect_t clip, const char *text, int line)
{
    int line_h = rmgui_font_line_height(body_px());
    showcase_rmgui_paint_text(target, prepare, &g.font, cell, clip, cell.x + dpx(PLOT_W) + dpx(MARGIN),
                     cell.y + line * line_h, text, strlen(text), body_px(),
                     g.style.colors.text_muted);
}

static void paint_curve(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, rmgui_motion_ease_t ease)
{
    const int32_t lo = -RMGUI_MOTION_ONE / 8;
    const int32_t hi = RMGUI_MOTION_ONE + RMGUI_MOTION_ONE / 5;
    rmgui_rect_t area = plot_area(node->rect);
    shown_line_t name;

    plot_frame(target, prepare, area, lo, hi, RMGUI_MOTION_ONE);
    plot_curve(target, prepare, area, CELL_CURVE + (int)ease, lo, hi, g.style.colors.text);
    plot_tween(target, prepare, area, &mo.pop, ease, lo, hi);
    if (mo.score_started)
        plot_tween(target, prepare, area, &mo.score, ease, lo, hi);
    plot_tween(target, prepare, area, &mo.flash, ease, lo, hi);
    plot_progress(target, prepare, area, ease, RMGUI_MOTION_EASE_OUT_QUAD,
                  rmgui_element_motion_progress(&mo.shake_motion,
                                                SHOW(RMGUI_ELEMENT_MOTION_SHAKE)),
                  lo, hi);
    plot_progress(target, prepare, area, ease, RMGUI_MOTION_EASE_OUT_QUAD,
                  rmgui_element_motion_progress(&mo.locked_motion,
                                                SHOW(RMGUI_ELEMENT_MOTION_REFUSAL)),
                  lo, hi);
    plot_progress(target, prepare, area, ease, RMGUI_MOTION_EASE_IN_OUT_QUAD,
                  rmgui_element_motion_progress(&mo.pulse_motion, RMGUI_ELEMENT_MOTION_HOVER),
                  lo, hi);
    memset(&name, 0, sizeof name);
    shown_line_name(&name, MOTION_EASE_NAMES, NAMES_COUNT(MOTION_EASE_NAMES), (int)ease,
                    EASE_PREFIX);
    shown_line_paint(target, prepare, &name, node->rect, node->clip, node->rect.x + dpx(PLOT_W) + dpx(MARGIN),
                     node->rect.y + (node->rect.h - rmgui_font_line_height(body_px())) / 2,
                     g.style.colors.text);
}

static void paint_waves(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_rect_t area = plot_area(node->rect);

    if (cell == CELL_SPRING_PLOT) {
        plot_frame(target, prepare, area, 0, SPRING_PLOT_TO * 7 / 4, SPRING_PLOT_TO);
        plot_series(target, prepare, area, mo.spring_curve[1], PLOT_W, 0, SPRING_PLOT_TO * 7 / 4,
                    g.style.colors.focus);
        plot_series(target, prepare, area, mo.spring_curve[0], PLOT_W, 0, SPRING_PLOT_TO * 7 / 4,
                    g.style.colors.text);
        paint_caption(target, prepare, node->rect, node->clip, "k900 c40", 0);
        paint_caption(target, prepare, node->rect, node->clip, "k600 c8", 1);
        return;
    }
    plot_frame(target, prepare, area, -RMGUI_MOTION_ONE, RMGUI_MOTION_ONE, 0);
    plot_curve(target, prepare, area, cell, -RMGUI_MOTION_ONE, RMGUI_MOTION_ONE, g.style.colors.text);
    paint_caption(target, prepare, node->rect, node->clip, cell == CELL_SINE ? "sine" : "noise", 0);
}

/* ---------------------------------------------------------------- stage */

static rmgui_style_states_t button_states(int cell)
{
    unsigned states = mo.buttons[cell].states;
    if ((cell == CELL_PIXEL && mo.nearest) || (cell == CELL_BOUNDS && mo.show_bounds) ||
        (cell == CELL_POP && mo.pop_shown))
        states |= RMGUI_STYLE_STATE_SELECTED;
    return (rmgui_style_states_t)states;
}

static uint32_t fnv1a_rect(const rmgui_fb_t *fixture)
{
    uint32_t hash = 2166136261u;
    size_t count = (size_t)fixture->width * (size_t)fixture->height * RMGUI_FB_BYTES_PER_PIXEL;
    for (size_t i = 0; i < count; ++i)
        hash = (hash ^ fixture->pixels[i]) * 16777619u;
    return hash;
}

static uint32_t fnv1a_frame_rect(const rmgui_fb_t *frame, rmgui_rect_t rect)
{
    rmgui_rect_t in = rmgui_rect_intersect(rect, (rmgui_rect_t){0, 0, frame->width, frame->height});
    uint32_t hash = 2166136261u;
    for (int y = in.y; y < in.y + in.h; ++y) {
        const uint8_t *row = frame->pixels +
            ((size_t)y * (size_t)frame->width + (size_t)in.x) * RMGUI_FB_BYTES_PER_PIXEL;
        for (size_t i = 0; i < (size_t)in.w * RMGUI_FB_BYTES_PER_PIXEL; ++i)
            hash = (hash ^ row[i]) * 16777619u;
    }
    return hash;
}

static void fixture_background(rmgui_fb_t *fixture, rmgui_rect_t original)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t clip = {0, 0, fixture->width, fixture->height};
    rmgui_fb_clear(fixture, backdrop(&g.style));
    if (resolve(RMGUI_STYLE_CLASS_WINDOW, RMGUI_STYLE_STATE_NORMAL, &rs) == 0)
        (void)rmgui_skin_paint(fixture, &rs, RMGUI_SKIN_TARGET_BACKDROP,
            RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
            (rmgui_rect_t){-original.x, -original.y, g.fb.width, g.fb.height}, clip,
            rs.skin_origin_x - original.x, rs.skin_origin_y - original.y);
}

static void rounded_face(rmgui_target_t *target, int prepare,
                         const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                         rmgui_rect_t clip, const char *label)
{
    if (label != CARD_LABEL && label != BUTTON_LABELS[CELL_PULSE]) {
        showcase_rmgui_button_paint(target, prepare, &g.font, rs, rect, clip, label);
        return;
    }
    rmgui_corner_radii_t radii = face_radii(label == CARD_LABEL);
    rmgui_color_t color = rs->background;
    if (rs->states & RMGUI_STYLE_STATE_PRESSED)
        color = rmgui_motion_mix_color(color, rs->border, RMGUI_MOTION_ONE / 3);
    if (radii.top_left == radii.top_right && radii.top_left == radii.bottom_right &&
        radii.top_left == radii.bottom_left)
        showcase_rmgui_draw_fill_rounded(target, prepare, rect, radii.top_left, color);
    else if (!prepare)
        (void)SHOW(rmgui_draw_fill_rounded_corners_to)(target,
            show_scope_clip(target, clip), show_local_rect(target, rect),
            radii, color, RMGUI_DRAW_MODE_OVER);
    (void)showcase_rmgui_draw_stroke_rounded(target, prepare, clip, rect, radii,
        dpx_q16(65536), rs->states & RMGUI_STYLE_STATE_FOCUSED ?
        g.style.colors.focus : rs->border, RMGUI_DRAW_MODE_OVER);
    int width = rmgui_font_measure(&g.font, label, strlen(label), rs->font_px);
    showcase_rmgui_paint_text(target, prepare, &g.font, rect, clip,
        rect.x + (rect.w - width) / 2,
        rect.y + (rect.h - rmgui_font_line_height(rs->font_px)) / 2,
        label, strlen(label), rs->font_px, rs->text);
}

static int paint_layer_button(rmgui_target_t *target, int prepare, rmgui_layer_t *layer,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_layer_transform_t *transform,
    const rmgui_layer_shadow_t *shadow, const rmgui_style_resolved_t *rs, const char *label)
{
    if (prepare) {
        rounded_face(target, prepare, rs, rect, clip, label);
        return 0;
    }
    if (target->kind == RMGUI_TARGET_RECORD) {
        if (show_scope_begin(target, rect, clip, transform, shadow) != 0)
            return -1;
        rounded_face(target, 0, rs, rect, clip, label);
        show_scope_end(target);
    } else {
        rmgui_layer_target_t out;
        if (shadow != NULL && shadow->blur_px > layer->max_blur_px) {
            rmgui_layer_t replacement = {0};
            int w = layer->surface.width > rect.w ? layer->surface.width : rect.w;
            int h = layer->surface.height > rect.h ? layer->surface.height : rect.h;
            if (rmgui_layer_alloc(&replacement, w, h, shadow->blur_px) != 0)
                return -1;
            rmgui_layer_free(layer);
            *layer = replacement;
        }
        if (rmgui_layer_begin(layer, target->destination.cpu, rect, clip, transform, shadow, &out) != 0)
            return -1;
        rmgui_target_t local = rmgui_target_cpu(out.fb);
        rounded_face(&local, 0, rs, out.rect, out.clip, label);
        rmgui_layer_end(layer);
    }
    return 0;
}

static uint32_t shake_fixture(const rmgui_layout_snapshot_node_t *node,
    const rmgui_style_resolved_t *style, const char *label, const rmgui_element_motion_t *motion)
{
    rmgui_rect_t local = {0, 0, node->rect.w, node->rect.h};
    rmgui_fb_t *fixture = &mo.diagnostic[0];
    if (rmgui_fb_resize(fixture, local.w, local.h) != 0)
        return 0;
    rmgui_target_t target = rmgui_target_cpu(fixture);
    rmgui_style_resolved_t rs = *style;
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
    fixture_background(fixture, node->rect);
    rs.skin_origin_x -= node->rect.x;
    rs.skin_origin_y -= node->rect.y;
    (void)element_visual(motion, &transform, &shadow);
    (void)paint_layer_button(&target, 0, &mo.direct, local, local, &transform, NULL, &rs, label);
    return fnv1a_rect(fixture);
}

/* A button moved by its driver's whole-pixel shake: the direct path, no
 * allocation. */
static void paint_shaken(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node,
                         const rmgui_style_resolved_t *rs, const char *label,
                         const rmgui_element_motion_t *m)
{
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    (void)prepare;

    (void)element_visual(m, &t, &shadow);
    (void)paint_layer_button(target, prepare, &mo.direct, node->rect, node->clip, &t, NULL, rs, label);
}

/* The pulse's face and ADD glow follow the styled hover colour and blur. */
static void paint_pulse(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, rmgui_style_resolved_t *rs)
{
    rmgui_layer_shadow_t glow;
    (void)prepare;

    pulse_glow(&glow);
    rs->corner_radius = face_radii(0).top_left;
    rs->background = pulse_face(rs->background);
    /* The glow spills past the button's row, inside the page body. */
    (void)paint_layer_button(target, prepare, &mo.pulse_layer, node->rect, body_clip(), &IDENTITY,
        glow.color.a > 0 ? &glow : NULL, rs, BUTTON_LABELS[CELL_PULSE]);
}

static void paint_button(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, button_states(cell), &rs) != 0)
        return;
    switch (cell) {
    case CELL_SHAKE:
        paint_shaken(target, prepare, node, &rs, BUTTON_LABELS[cell], &mo.shake_motion);
        if (target->kind == RMGUI_TARGET_CPU)
            mo.shake_digest = fnv1a_frame_rect(target->destination.cpu, node->rect);
        else if (prepare)
            mo.shake_digest = shake_fixture(node, &rs, BUTTON_LABELS[cell], &mo.shake_motion);
        break;
    case CELL_LOCKED:
        paint_shaken(target, prepare, node, &rs, BUTTON_LABELS[cell], &mo.locked_motion);
        break;
    case CELL_PULSE:
        paint_pulse(target, prepare, node, &rs);
        break;
    default:
        ((void)SHOW(rmgui_button_paint), showcase_rmgui_button_paint)(target, prepare, &g.font, &rs, node->rect, node->clip,
                                 BUTTON_LABELS[cell]);
        break;
    }
}

/* The badge, scaled and faded about its centre; nothing below 1/256. */
static void paint_badge(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_layer_transform_t t = IDENTITY;
    rmgui_style_resolved_t rs;
    int32_t scale = pop_scale();

    if (scale < RMGUI_MOTION_ONE / 256 ||
        resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_FOCUSED, &rs) != 0)
        return;
    rs.background = g.style.colors.focus;
    rs.text = g.style.colors.background;
    t.scale_x_q16 = t.scale_y_q16 = scale;
    t.opacity = (uint8_t)pop_opacity();
    (void)paint_layer_button(target, prepare, &mo.badge_layer, node->rect, body_clip(), &t, NULL, &rs, BADGE_LABEL);
}

static void paint_slot(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_color_t fill = g.style.colors.text_muted;
    const char *label = cell == CELL_SLOT_A ? "slot A" : "slot B";

    if (!rect_inside(node->rect, node->clip))
        return;
    fill.a = 28;
    if (showcase_skin_paint(target, prepare, RMGUI_STYLE_CLASS_TEXT_FIELD, RMGUI_SKIN_TARGET_PANEL,
                             RMGUI_SKIN_PART_FACE, RMGUI_STYLE_STATE_NORMAL,
                             node->rect, node->clip) != 1) {
        showcase_rmgui_draw_fill_rect(target, prepare, inset(node->rect, 1), fill);
        showcase_rmgui_draw_rect(target, prepare, node->rect, g.style.colors.border);
    }
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x + dpx(6),
                     node->rect.y + dpx(2), label, strlen(label), body_px(),
                     g.style.colors.text_muted);
}

/* The identity pair: after the second is painted, 1 when every row of the
 * two rects holds the same bytes. */
static void paint_identity(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int cell)
{
    rmgui_style_resolved_t rs;
    rmgui_rect_t plain;

    if (resolve(RMGUI_STYLE_CLASS_BUTTON, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
        return;
    if (cell == CELL_IDENTITY_PLAIN) {
        showcase_rmgui_button_paint(target, prepare, &g.font, &rs, node->rect, node->clip, IDENTITY_LABEL);
        return;
    }
    if (rect_inside(node->rect, node->clip))
        (void)exhibit("RMGUI_LAYER_IDENTITY");
    if (paint_layer_button(target, prepare, &mo.direct, node->rect, node->clip,
        &IDENTITY, NULL, &rs, IDENTITY_LABEL) != 0)
        return;
    if (!prepare && target->kind == RMGUI_TARGET_RECORD)
        return;
    plain = cell_rect(CELL_IDENTITY_PLAIN);
    if (target->kind == RMGUI_TARGET_CPU) {
        const rmgui_fb_t *frame = target->destination.cpu;
        rmgui_rect_t bounds = {0, 0, frame->width, frame->height};
        mo.identity_equal = plain.w == node->rect.w && plain.h == node->rect.h &&
            rect_inside(plain, bounds) && rect_inside(node->rect, bounds);
        for (int y = 0; mo.identity_equal && y < plain.h; ++y) {
            size_t row = (size_t)frame->width * RMGUI_FB_BYTES_PER_PIXEL;
            const uint8_t *a = frame->pixels + (size_t)(plain.y + y) * row +
                (size_t)plain.x * RMGUI_FB_BYTES_PER_PIXEL;
            const uint8_t *b = frame->pixels + (size_t)(node->rect.y + y) * row +
                (size_t)node->rect.x * RMGUI_FB_BYTES_PER_PIXEL;
            mo.identity_equal = memcmp(a, b, (size_t)plain.w * RMGUI_FB_BYTES_PER_PIXEL) == 0;
        }
        return;
    }
    mo.identity_equal = plain.w == node->rect.w && plain.h == node->rect.h;
    if (mo.identity_equal && plain.w > 0 && plain.h > 0) {
        size_t bytes = (size_t)plain.w * (size_t)plain.h * RMGUI_FB_BYTES_PER_PIXEL;
        rmgui_fb_t *direct = &mo.diagnostic[0], *layered = &mo.diagnostic[1];
        if (rmgui_fb_resize(direct, plain.w, plain.h) != 0 ||
            rmgui_fb_resize(layered, plain.w, plain.h) != 0) {
            mo.identity_equal = 0;
            return;
        }
        rmgui_rect_t local = {0, 0, plain.w, plain.h};
        rmgui_target_t cpu = rmgui_target_cpu(layered);
        rmgui_style_resolved_t direct_style = rs, layer_style = rs;
        fixture_background(direct, plain);
        fixture_background(layered, node->rect);
        direct_style.skin_origin_x -= plain.x;
        direct_style.skin_origin_y -= plain.y;
        layer_style.skin_origin_x -= node->rect.x;
        layer_style.skin_origin_y -= node->rect.y;
        rmgui_button_paint(direct, &g.font, &direct_style, local, local, IDENTITY_LABEL);
        (void)paint_layer_button(&cpu, 0, &mo.direct, local, local,
            &IDENTITY, NULL, &layer_style, IDENTITY_LABEL);
        mo.identity_equal = memcmp(direct->pixels, layered->pixels, bytes) == 0;
    }
}

static void paint_score_value(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    char text[24];
    int n = snprintf(text, sizeof text, "%d", score_shown());
    if (n <= 0)
        return;
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                     node->rect.y + (node->rect.h - rmgui_font_line_height(body_px())) / 2,
                     text, (size_t)n, body_px(), g.style.colors.text);
}

/* The card through its layer, above every neighbour, kept inside the page
 * body; then the bounds outline when it is on. */
static void paint_card(rmgui_target_t *target, int prepare, rmgui_rect_t clip)
{
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    rmgui_style_resolved_t rs;
    rmgui_rect_t r = cell_rect(CELL_CARD);
    unsigned states = mo.card_button.states;
    int casts;

    if (r.w <= 0 || r.h <= 0)
        return;
    if (mo.held)
        states |= RMGUI_STYLE_STATE_HOVER | RMGUI_STYLE_STATE_PRESSED;
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, (rmgui_style_states_t)states, &rs) != 0)
        return;
    rs.corner_radius = face_radius();
    casts = card_transform(r, &t, &shadow);
    if (paint_layer_button(target, prepare, &mo.card_layer, r, clip, &t,
        casts ? &shadow : NULL, &rs, CARD_LABEL) != 0)
        return;
    if (mo.show_bounds) {
        rmgui_rect_t b = card_bounds(r);
        if (rect_inside(b, clip))
            showcase_rmgui_draw_rect(target, prepare, b, g.style.colors.focus);
    }
}

static void paint_top(rmgui_target_t *target, int prepare)
{
    int alpha = flash_alpha();

    paint_card(target, prepare, body_clip());
    if (alpha > 0) {
        rmgui_color_t c = g.style.colors.text;
        c.a = (uint8_t)alpha;
        showcase_rmgui_draw_fill_rect(target, prepare, (rmgui_rect_t){0, 0, g.fb.width, g.fb.height}, c);
    }
}

/* -------------------------------------------------------------- readout */

/* `v` (Q16) as a signed decimal with three places. */
static const char *q16_text(char *out, size_t cap, int32_t v)
{
    int64_t a = v < 0 ? -(int64_t)v : (int64_t)v;
    (void)snprintf(out, cap, "%s%lld.%03lld", v < 0 ? "-" : "", (long long)(a >> 16),
                   (long long)((a & 0xFFFF) * 1000 / RMGUI_MOTION_ONE));
    return out;
}

static void readout_line(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, node->rect, node->clip, node->rect.x,
                     node->rect.y + row * rmgui_font_line_height(body_px()), text,
                     strlen(text), body_px(), row == 0 ? g.style.colors.text_muted
                                                           : g.style.colors.text);
}

static void readout_names(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row,
                          const shown_line_t *line)
{
    shown_line_paint(target, prepare, line, node->rect, node->clip, node->rect.x,
                     node->rect.y + row * rmgui_font_line_height(body_px()),
                     g.style.colors.text);
}

static int motion_moving(void);
static const char *hit_visual(rmgui_rect_t r, rmgui_rect_t bounds);

static void readout_springs(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node, int row)
{
    char a[24];
    char b[24];
    char c[24];
    char line[96];

    (void)snprintf(line, sizeof line, "lift %s  held %d  moving %d  rest %d",
                   q16_text(c, sizeof c,
                            rmgui_element_motion_progress(&mo.card_motion,
                                                          RMGUI_ELEMENT_MOTION_LIFTED)),
                   mo.held, rmgui_element_motion_is_moving(&mo.card_motion),
                   SHOW(rmgui_element_motion_is_at_rest)(&mo.card_motion));
    readout_line(target, prepare, node, row, line);
    (void)snprintf(line, sizeof line, "sway turn %s (max %d deg)  moving %d  kicks %u",
                   q16_text(a, sizeof a,
                            rmgui_element_sway_turns_q16(&mo.sway,
                                                         SWAY_MAX_DEG * RMGUI_MOTION_ONE)),
                   SWAY_MAX_DEG, rmgui_element_sway_is_moving(&mo.sway), mo.kicks);
    readout_line(target, prepare, node, row + 1, line);
    (void)snprintf(line, sizeof line, "dx %s  dy %s px -> %s",
                   q16_text(a, sizeof a, mo.dx.value_q16), q16_text(b, sizeof b, mo.dy.value_q16),
                   q16_text(c, sizeof c, mo.dx.target_q16));
    readout_line(target, prepare, node, row + 2, line);
}

static void paint_readout(rmgui_target_t *target, int prepare, const rmgui_layout_snapshot_node_t *node)
{
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    rmgui_rect_t r = cell_rect(CELL_CARD);
    rmgui_rect_t b = card_bounds(r);
    char a[24];
    char c[24];
    char line[96];
    shown_line_t names;
    rmgui_style_resolved_t rs;
    rmgui_color_t face = {0, 0, 0, 255};

    (void)card_transform(r, &t, &shadow);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, button_states(CELL_PULSE), &rs) == 0)
        face = pulse_face(rs.background);
    (void)snprintf(line, sizeof line, "clock %lu ms  moving %d", (unsigned long)g.clock_ms,
                   motion_moving());
    readout_line(target, prepare, node, 0, line);
    (void)snprintf(line, sizeof line, "shake dx %+d px  refuse dx %+d px",
                   shake_px(&mo.shake_motion), shake_px(&mo.locked_motion));
    readout_line(target, prepare, node, 1, line);
    (void)snprintf(line, sizeof line, "pop scale %s  opacity %d",
                   q16_text(a, sizeof a, pop_scale()), pop_opacity());
    readout_line(target, prepare, node, 2, line);
    (void)snprintf(line, sizeof line, "score %d/%d  flash alpha %d", score_shown(), SCORE_TO,
                   flash_alpha());
    readout_line(target, prepare, node, 3, line);
    memset(&names, 0, sizeof names);
    shown_line_printf(&names, "pulse face #%06lx  glow ", (unsigned long)packed(face));
    shown_line_name(&names, DRAW_MODE_NAMES, NAMES_COUNT(DRAW_MODE_NAMES),
                    (int)RMGUI_DRAW_MODE_ADD, MODE_PREFIX);
    readout_names(target, prepare, node, 4, &names);
    (void)snprintf(line, sizeof line, "card slot %c  held %d", mo.slot == SLOT_A ? 'A' : 'B',
                   mo.held);
    readout_line(target, prepare, node, 5, line);
    readout_springs(target, prepare, node, 6);
    (void)snprintf(line, sizeof line, "scale %s  turn %s", q16_text(a, sizeof a, t.scale_x_q16),
                   q16_text(c, sizeof c, t.rotation_turns_q16));
    readout_line(target, prepare, node, 9, line);
    memset(&names, 0, sizeof names);
    shown_line_printf(&names, "shadow ");
    shown_line_name(&names, DRAW_MODE_NAMES, NAMES_COUNT(DRAW_MODE_NAMES),
                    (int)shadow.mode, MODE_PREFIX);
    shown_line_printf(&names, " alpha %d blur %d", shadow.color.a, shadow.blur_px);
    readout_names(target, prepare, node, 10, &names);
    memset(&names, 0, sizeof names);
    shown_line_printf(&names, "filter ");
    shown_line_name(&names, LAYER_FILTER_NAMES, NAMES_COUNT(LAYER_FILTER_NAMES),
                    (int)t.filter, FILTER_PREFIX);
    shown_line_printf(&names, "  Pixel: ");
    shown_line_name(&names, LAYER_FILTER_NAMES, NAMES_COUNT(LAYER_FILTER_NAMES),
                    (int)RMGUI_LAYER_FILTER_NEAREST, FILTER_PREFIX);
    shown_line_printf(&names, "/");
    shown_line_name(&names, LAYER_FILTER_NAMES, NAMES_COUNT(LAYER_FILTER_NAMES),
                    (int)RMGUI_LAYER_FILTER_BILINEAR, FILTER_PREFIX);
    readout_names(target, prepare, node, 11, &names);
    (void)snprintf(line, sizeof line, "bounds %d,%d %dx%d", b.x, b.y, b.w, b.h);
    readout_line(target, prepare, node, 12, line);
    (void)snprintf(line, sizeof line, "hit test at a bounds corner: %s", hit_visual(r, b));
    readout_line(target, prepare, node, 13, line);
    (void)snprintf(line, sizeof line, "identity pair equal %d", mo.identity_equal);
    readout_line(target, prepare, node, 14, line);
    (void)snprintf(line, sizeof line, "refusal noise seed %08lx", (unsigned long)mo.refuse_seed);
    readout_line(target, prepare, node, 15, line);
}

static void paint_motion(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (!mo.entered || cell < 0 || cell >= CELL_COUNT)
        return;
    if (sync_style_motion() != 0)
        return;
    if (cell < CELL_BUTTON_COUNT) {
        paint_button(target, prepare, node, cell);
        return;
    }
    if (cell >= CELL_CURVE && cell < CELL_SPRING_PLOT) {
        if (rect_inside(node->rect, node->clip))
            paint_curve(target, prepare, node, (rmgui_motion_ease_t)(cell - CELL_CURVE));
        return;
    }
    switch (cell) {
    case CELL_VIEWPORT:
        paint_scroll_default(target, prepare,
            rmgui_layout_scroll_state(&g.kernel, mo.scroll), node->clip, &g.style);
        break;
    case CELL_SPRING_PLOT:
    case CELL_SINE:
    case CELL_NOISE:
        if (rect_inside(node->rect, node->clip))
            paint_waves(target, prepare, node, cell);
        break;
    case CELL_SLOT_A:
    case CELL_SLOT_B:
        paint_slot(target, prepare, node, cell);
        break;
    case CELL_BADGE:
        paint_badge(target, prepare, node);
        break;
    case CELL_SCORE_VALUE:
        paint_score_value(target, prepare, node);
        break;
    case CELL_IDENTITY_PLAIN:
    case CELL_IDENTITY_LAYER:
        paint_identity(target, prepare, node, cell);
        break;
    case CELL_READOUT:
        paint_readout(target, prepare, node);
        break;
    case CELL_TOP:
        paint_top(target, prepare);
        break;
    default:
        break;
    }
}

/* ----------------------------------------------------------------- time */

static int motion_moving(void)
{
    return SHOW(rmgui_element_motion_is_moving)(&mo.shake_motion) ||
           rmgui_element_motion_is_moving(&mo.locked_motion) ||
           rmgui_element_motion_is_moving(&mo.pulse_motion) ||
           rmgui_element_motion_is_moving(&mo.card_motion) || tween_running(&mo.pop) ||
           (mo.score_started && tween_running(&mo.score)) || tween_running(&mo.flash) ||
           mo.hovered || SHOW(rmgui_element_sway_is_moving)(&mo.sway) ||
           spring_moving(&mo.dx) || spring_moving(&mo.dy);
}

/* Steps every value by dt_ms of the clock (g.clock_ms already includes it). */
static unsigned advance_motion(uint16_t dt_ms)
{
    if (!mo.entered)
        return 0;
    if (sync_style_motion() != 0)
        return 0;
    if (dt_ms > 0)
        sync_seed();
    step_elements(dt_ms);
    (void)SHOW(rmgui_motion_tween_step)(&mo.pop, dt_ms);
    (void)rmgui_motion_tween_step(&mo.score, dt_ms);
    (void)rmgui_motion_tween_step(&mo.flash, dt_ms);
    (void)rmgui_motion_spring_step(&mo.dx, dt_ms);
    (void)rmgui_motion_spring_step(&mo.dy, dt_ms);
    return motion_moving() ? 1u : 0u;
}

/* ---------------------------------------------------------------- input */

static void start(rmgui_motion_tween_t *t, uint32_t duration_ms, rmgui_motion_ease_t ease)
{
    *t = (rmgui_motion_tween_t){0, duration_ms, ease};
}

static void activate(int cell)
{
    switch (cell) {
    case CELL_RADIUS:
        mo.radius = (mo.radius + 1) % 4;
        break;
    case CELL_CORNERS:
        mo.asymmetric = !mo.asymmetric;
        break;
    case CELL_CAST:
        mo.no_cast = !mo.no_cast;
        break;
    case CELL_SHAKE:
        (void)SHOW(rmgui_element_motion_shake)(&mo.shake_motion, &mo.motion);
        break;
    case CELL_POP:
        mo.pop_shown = !mo.pop_shown;
        if (mo.pop_shown)
            start(&mo.pop, POP_IN_MS, RMGUI_MOTION_EASE_OUT_BACK);
        else
            start(&mo.pop, POP_OUT_MS, RMGUI_MOTION_EASE_IN_QUAD);
        break;
    case CELL_SCORE:
        mo.score_started = 1;
        start(&mo.score, SCORE_MS, RMGUI_MOTION_EASE_LINEAR);
        break;
    case CELL_FLASH:
        start(&mo.flash, FLASH_MS, RMGUI_MOTION_EASE_OUT_QUAD);
        break;
    case CELL_PIXEL:
        mo.nearest = !mo.nearest;
        break;
    case CELL_BOUNDS:
        mo.show_bounds = !mo.show_bounds;
        break;
    case CELL_KICK:
        (void)SHOW(rmgui_element_sway_impulse)(&mo.sway, KICK_Q16);
        ++mo.kicks;
        break;
    default:
        break;
    }
}

/* A press, SPACE or ENTER the DISABLED button refuses: the refusal shake,
 * with a fresh noise seed from the page's generator. */
static int is_refused_attempt(rmgui_rect_t r, const rmgui_input_t *in)
{
    if (in->kind == RMGUI_INPUT_KIND_POINTER_PRESS)
        return rect_contains(r, in->u.pointer.x, in->u.pointer.y);
    return in->kind == RMGUI_INPUT_KIND_KEY &&
           (in->u.key.key == RMGUI_INPUT_KEY_SPACE || in->u.key.key == RMGUI_INPUT_KEY_ENTER);
}

/* The pulse's hover: the driver's HOVER level, and the pulse wave while it
 * is held. */
static void set_hovered(int hovered)
{
    mo.hovered = hovered;
    (void)SHOW(rmgui_element_motion_set_levels)(
        &mo.pulse_motion, hovered ? SHOW(RMGUI_ELEMENT_MOTION_HOVER) : 0u);
}

static void grab(rmgui_rect_t r, int x, int y)
{
    mo.held = 1;
    mo.grab_x = x - r.x;
    mo.grab_y = y - r.y;
    mo.last_x = x;
    (void)rmgui_element_motion_set_levels(&mo.card_motion, SHOW(RMGUI_ELEMENT_MOTION_LIFTED));
    (void)SHOW(rmgui_element_sway_grab)(&mo.sway);
}

/* The painted offset follows the pointer exactly; the pointer's horizontal
 * travel drives the sway. */
static void drag(rmgui_rect_t r, int x, int y)
{
    if (rmgui_motion_spring_init(&mo.dx, (x - mo.grab_x - r.x) * RMGUI_MOTION_ONE,
                                 mo.motion.spring_stiffness, mo.motion.spring_damping) != 0 ||
        rmgui_motion_spring_init(&mo.dy, (y - mo.grab_y - r.y) * RMGUI_MOTION_ONE,
                                 mo.motion.spring_stiffness, mo.motion.spring_damping) != 0)
        return;
    (void)SHOW(rmgui_element_sway_drag)(&mo.sway, x - mo.last_x, g.scale_percent);
    mo.last_x = x;
}

/* The drop: the slot under the pointer (the current one elsewhere) takes the
 * card's declaration, and the offset springs from where the card was painted
 * to its new arranged place. Both slots centre the card alike, so the new
 * rect is the old one moved by the slots' difference. */
static void drop(int x, int y, int at_pointer)
{
    rmgui_rect_t a = cell_rect(CELL_SLOT_A);
    rmgui_rect_t b = cell_rect(CELL_SLOT_B);
    int to = mo.slot;
    int move_x;
    int move_y;

    if (at_pointer && rect_contains(b, x, y))
        to = SLOT_B;
    else if (at_pointer && rect_contains(a, x, y))
        to = SLOT_A;
    move_x = to == mo.slot ? 0 : (to == SLOT_B ? b.x - a.x : a.x - b.x);
    move_y = to == mo.slot ? 0 : (to == SLOT_B ? b.y - a.y : a.y - b.y);
    mo.held = 0;
    (void)rmgui_element_motion_set_levels(&mo.card_motion, 0u);
    (void)SHOW(rmgui_element_sway_release)(&mo.sway);
    if (rmgui_motion_spring_init(&mo.dx, mo.dx.value_q16 - move_x * RMGUI_MOTION_ONE,
                                 mo.motion.spring_stiffness, mo.motion.spring_damping) != 0 ||
        rmgui_motion_spring_init(&mo.dy, mo.dy.value_q16 - move_y * RMGUI_MOTION_ONE,
                                 mo.motion.spring_stiffness, mo.motion.spring_damping) != 0)
        return;
    mo.dx.target_q16 = 0;
    mo.dy.target_q16 = 0;
    if (to != mo.slot) {
        mo.slot = to;
        g.structure_dirty = 1;
    }
}

static int card_event(rmgui_rect_t r, const rmgui_input_t *in)
{
    rmgui_input_result_t res = rmgui_button_input(&mo.card_button, r, in);

    note_result(CELL_NAMES[CELL_CARD], res);
    switch (in->kind) {
    case RMGUI_INPUT_KIND_POINTER_PRESS:
        if (!mo.held && rect_contains(r, in->u.pointer.x, in->u.pointer.y))
            grab(r, in->u.pointer.x, in->u.pointer.y);
        break;
    case RMGUI_INPUT_KIND_POINTER_MOVE:
        if (mo.held)
            drag(r, in->u.pointer.x, in->u.pointer.y);
        break;
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        if (mo.held)
            drop(in->u.pointer.x, in->u.pointer.y, 1);
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        if (mo.held)
            drop(0, 0, 0);
        break;
    default:
        break;
    }
    return res.consumed;
}

static int event_motion(size_t index, int cell, const rmgui_input_t *in)
{
    rmgui_rect_t r = node_rect(index);
    rmgui_input_result_t res;

    if (!mo.entered)
        return 0;
    if (sync_style_motion() != 0)
        return 0;
    if (cell == CELL_VIEWPORT || in->kind == RMGUI_INPUT_KIND_WHEEL) {
        rmgui_input_result_t result = rmgui_scroll_input(
            rmgui_layout_scroll_state(&g.kernel, mo.scroll), in);
        note_result("motion-scroll", result);
        return result.consumed;
    }
    if (cell == CELL_CARD)
        return card_event(r, in);
    if (cell < 0 || cell >= CELL_BUTTON_COUNT)
        return 0;
    res = SHOW(rmgui_button_input)(&mo.buttons[cell], r, in);
    if (cell == CELL_LOCKED &&
        (res.kind == RMGUI_INPUT_RESULT_REFUSED || is_refused_attempt(r, in))) {
        res.kind = RMGUI_INPUT_RESULT_REFUSED;
        res.consumed = 1;
        sync_seed();
        mo.refuse_seed = rmgui_motion_rng_next(&mo.rng);
        (void)SHOW(rmgui_element_motion_refuse)(&mo.locked_motion, &mo.motion, mo.refuse_seed);
    }
    note_result(CELL_NAMES[cell], res);
    if (cell == CELL_PULSE)
        set_hovered((mo.buttons[cell].states & RMGUI_STYLE_STATE_HOVER) != 0);
    if (res.kind == RMGUI_INPUT_RESULT_ACTIVATE)
        activate(cell);
    return res.consumed;
}

static int push_cell(int cell)
{
    const rmgui_layout_snapshot_node_t *node;
    if (!mo.built[cell])
        return 0;
    node = rmgui_layout_snapshot_node(&g.kernel, mo.nodes[cell]);
    if (node == NULL || !node->visible)
        return 0;
    return push_hotspot(CELL_NAMES[cell], CELL_NAMES[cell], g.page, node->rect);
}

static int hotspots_motion(void)
{
    int cell;
    for (cell = 0; cell <= CELL_SLOT_B; ++cell)
        if (push_cell(cell) != 0)
            return -1;
    return push_cell(CELL_VIEWPORT);
}

/* ------------------------------------------------------------- receipt */

/* What rmgui_layout_hit_test finds at the first corner of `bounds`, inset
 * by 1 px, that lies outside the card's arranged rect `r`: this page's cell
 * name, "other" for any other node, "none" for no hit or no such corner. */
static const char *hit_visual(rmgui_rect_t r, rmgui_rect_t bounds)
{
    const int xs[2] = {bounds.x + 1, bounds.x + bounds.w - 2};
    const int ys[2] = {bounds.y + 1, bounds.y + bounds.h - 2};
    size_t index = 0;
    int corner;

    for (corner = 0; corner < 4; ++corner) {
        int x = xs[corner & 1];
        int y = ys[corner >> 1];
        if (rect_contains(r, x, y))
            continue;
        if (rmgui_layout_hit_test(&g.kernel, x, y, &index) != 0)
            return "none";
        if (g.roles[index].role == ROLE_EXHIBIT && g.roles[index].cell >= 0 &&
            g.roles[index].cell < CELL_COUNT)
            return CELL_NAMES[g.roles[index].cell];
        return "other";
    }
    return "none";
}

const char *rmgui_showcase_motion_line(void)
{
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    rmgui_style_resolved_t rs;
    rmgui_color_t face = {0, 0, 0, 255};
    rmgui_rect_t r;
    rmgui_rect_t b;
    unsigned wake;
    int casts;

    if (!page_is_live()) {
        g.line[0] = '\0';
        return g.line;
    }
    if (sync_style_motion() != 0) {
        g.line[0] = '\0';
        return g.line;
    }
    wake = rmgui_showcase_advance(0);
    r = cell_rect(CELL_CARD);
    b = card_bounds(r);
    casts = card_transform(r, &t, &shadow);
    if (resolve(RMGUI_STYLE_CLASS_BUTTON, button_states(CELL_PULSE), &rs) == 0)
        face = pulse_face(rs.background);
    (void)snprintf(
        g.line, sizeof g.line,
        "clock=%lu moving=%d wake=%u shake=dx:%d,digest:%08lx refuse=dx:%d "
        "pop=scale:%ld,opacity:%d score=%d/%d flash=alpha:%d pulse=face:#%06lx "
        "card=rect:%d,%d,%d,%d,slot:%c,held:%d,offset:%ld,%ld,scale:%ld,rotation:%ld,"
        "shadow:%d bounds=%d,%d,%d,%d hit_visual:%s identity_equal=%d filter=%s kicks=%u "
        "radii=%d,%d,%d,%d casts=%d",
        (unsigned long)g.clock_ms, motion_moving(), wake, shake_px(&mo.shake_motion),
        (unsigned long)mo.shake_digest, shake_px(&mo.locked_motion), (long)pop_scale(),
        pop_opacity(), score_shown(), SCORE_TO, flash_alpha(), (unsigned long)packed(face),
        r.x, r.y, r.w, r.h, mo.slot == SLOT_A ? 'A' : 'B', mo.held, (long)t.offset_x_q16,
        (long)t.offset_y_q16, (long)t.scale_x_q16, (long)t.rotation_turns_q16,
        casts ? shadow.color.a : 0, b.x, b.y, b.w, b.h, hit_visual(r, b), mo.identity_equal,
        name_tail(name_of(LAYER_FILTER_NAMES, NAMES_COUNT(LAYER_FILTER_NAMES), (int)t.filter),
                  FILTER_PREFIX),
        mo.kicks, shadow.radii.top_left, shadow.radii.top_right,
        shadow.radii.bottom_right, shadow.radii.bottom_left, !mo.no_cast);
    return g.line;
}

const page_hooks_t MOTION_PAGE = {build_motion, paint_motion, event_motion,
                                  hotspots_motion, leave_motion, advance_motion, NULL,
                                  NULL};
