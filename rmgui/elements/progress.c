/* progress.c — the progress element. */
#include "progress.h"

#include <limits.h>
#include <stdint.h>
#include <string.h>

#include "font.h"
#include "image_fill.h"
#include "paint.h"
#include "paint_internal.h"
#include "rounded.h"
#include "skin.h"
#include "target_effects.h"
#include "ui_internal.h"

#define STRIPE_TILE_PX 8

/* The builtin barbershop tile: 8x8 straight RGBA, translucent white diagonal
 * bands four pixels wide. Used only as a read-only tile source. */
#define STRIPE_ON 255, 255, 255, 96
#define STRIPE_OFF 0, 0, 0, 0
static uint8_t stripe_pixels[STRIPE_TILE_PX * STRIPE_TILE_PX * 4] = {
    STRIPE_ON, STRIPE_ON, STRIPE_ON, STRIPE_ON,
    STRIPE_OFF, STRIPE_OFF, STRIPE_OFF, STRIPE_OFF,
    STRIPE_ON, STRIPE_ON, STRIPE_ON, STRIPE_OFF,
    STRIPE_OFF, STRIPE_OFF, STRIPE_OFF, STRIPE_ON,
    STRIPE_ON, STRIPE_ON, STRIPE_OFF, STRIPE_OFF,
    STRIPE_OFF, STRIPE_OFF, STRIPE_ON, STRIPE_ON,
    STRIPE_ON, STRIPE_OFF, STRIPE_OFF, STRIPE_OFF,
    STRIPE_OFF, STRIPE_ON, STRIPE_ON, STRIPE_ON,
    STRIPE_OFF, STRIPE_OFF, STRIPE_OFF, STRIPE_OFF,
    STRIPE_ON, STRIPE_ON, STRIPE_ON, STRIPE_ON,
    STRIPE_OFF, STRIPE_OFF, STRIPE_OFF, STRIPE_ON,
    STRIPE_ON, STRIPE_ON, STRIPE_ON, STRIPE_OFF,
    STRIPE_OFF, STRIPE_OFF, STRIPE_ON, STRIPE_ON,
    STRIPE_ON, STRIPE_ON, STRIPE_OFF, STRIPE_OFF,
    STRIPE_OFF, STRIPE_ON, STRIPE_ON, STRIPE_ON,
    STRIPE_ON, STRIPE_OFF, STRIPE_OFF, STRIPE_OFF};
#undef STRIPE_ON
#undef STRIPE_OFF
static const rmgui_fb_t stripe_sheet = {STRIPE_TILE_PX, STRIPE_TILE_PX,
                                        stripe_pixels};

/* The interior of a bar and the axes of its fill. Positions along the fill
 * axis count from its leading edge: the left edge, or the bottom edge of a
 * vertical bar. */
typedef struct {
    rmgui_rect_t inner;
    int horizontal;
    int64_t extent;
    int64_t cross;
} bar_t;

static int clamp_int(int64_t value)
{
    return value > INT_MAX ? INT_MAX : value < INT_MIN ? INT_MIN : (int)value;
}

static int64_t max64(int64_t a, int64_t b)
{
    return a > b ? a : b;
}

static int64_t min64(int64_t a, int64_t b)
{
    return a < b ? a : b;
}

static int valid_progress(const rmgui_progress_t *self)
{
    return self != NULL && self->maximum > 0 && self->value <= self->maximum &&
           self->mode <= RMGUI_PROGRESS_INDETERMINATE &&
           self->orientation <= RMGUI_PROGRESS_VERTICAL &&
           self->reduced_motion <= 1;
}

static int valid_metrics(const rmgui_style_resolved_t *rs)
{
    return rs->border_width >= 0 && rs->padding_x >= 0 && rs->padding_y >= 0 &&
           rs->min_length >= 0 && rs->preferred_length >= 0 &&
           rs->min_thickness >= 0 && rs->preferred_thickness >= 0;
}

static int valid_fill_mode(int fill_mode)
{
    return fill_mode >= RMGUI_PROGRESS_FILL_SMOOTH &&
           fill_mode <= RMGUI_PROGRESS_FILL_BARBERSHOP;
}

int rmgui_progress_init(rmgui_progress_t *self, uint32_t maximum,
                        uint32_t value, rmgui_progress_mode_t mode,
                        rmgui_progress_orientation_t orientation,
                        const char *label)
{
    if (self == NULL || maximum == 0 || value > maximum ||
        (unsigned)mode > (unsigned)RMGUI_PROGRESS_INDETERMINATE ||
        (unsigned)orientation > (unsigned)RMGUI_PROGRESS_VERTICAL)
        return -1;
    self->maximum = maximum;
    self->value = value;
    self->label = label != NULL ? label : "";
    self->phase_ms = 0;
    self->stripe_phase_ms = 0;
    self->mode = (uint8_t)mode;
    self->orientation = (uint8_t)orientation;
    self->reduced_motion = 0;
    return 0;
}

int rmgui_progress_set_value(rmgui_progress_t *self, uint32_t value)
{
    if (!valid_progress(self) || value > self->maximum)
        return -1;
    self->value = value;
    return 0;
}

int rmgui_progress_measure(const rmgui_style_resolved_t *rs,
                           rmgui_progress_orientation_t orientation,
                           rmgui_size_t *minimum, rmgui_size_t *preferred)
{
    int64_t raised, min_thickness, preferred_thickness;
    if (rs == NULL || minimum == NULL || preferred == NULL ||
        (unsigned)orientation > (unsigned)RMGUI_PROGRESS_VERTICAL ||
        !valid_metrics(rs))
        return -1;
    raised = 2 * ((int64_t)rs->border_width +
                  (orientation == RMGUI_PROGRESS_HORIZONTAL ? rs->padding_y
                                                            : rs->padding_x)) +
             1;
    min_thickness = max64(rs->min_thickness, raised);
    preferred_thickness = max64(rs->preferred_thickness, min_thickness);
    if (orientation == RMGUI_PROGRESS_HORIZONTAL) {
        minimum->w = rs->min_length;
        minimum->h = clamp_int(min_thickness);
        preferred->w = rs->preferred_length;
        preferred->h = clamp_int(preferred_thickness);
    } else {
        minimum->w = clamp_int(min_thickness);
        minimum->h = rs->min_length;
        preferred->w = clamp_int(preferred_thickness);
        preferred->h = rs->preferred_length;
    }
    return 0;
}

/* ------------------------------------------------------------------ paint */

static int paint_args_valid(const rmgui_target_t *fb,
                            const rmgui_style_resolved_t *rs,
                            const rmgui_progress_t *self)
{
    return fb != NULL && (fb->kind != RMGUI_TARGET_CPU ||
           (fb->destination.cpu != NULL && fb->destination.cpu->pixels != NULL)) && rs != NULL &&
           valid_progress(self) && valid_metrics(rs) && rs->radius >= 0 &&
           valid_fill_mode(rs->fill_mode) && rs->scale_percent >= 1 &&
           rs->scale_percent <= 400;
}

static void bar_init(bar_t *b, const rmgui_style_resolved_t *rs,
                     rmgui_rect_t rect, int horizontal)
{
    int64_t inset_x = (int64_t)rs->border_width + rs->padding_x;
    int64_t inset_y = (int64_t)rs->border_width + rs->padding_y;
    int64_t w = max64((int64_t)rect.w - 2 * inset_x, 0);
    int64_t h = max64((int64_t)rect.h - 2 * inset_y, 0);
    b->inner.x = clamp_int((int64_t)rect.x + inset_x);
    b->inner.y = clamp_int((int64_t)rect.y + inset_y);
    b->inner.w = clamp_int(w);
    b->inner.h = clamp_int(h);
    b->horizontal = horizontal;
    b->extent = horizontal ? w : h;
    b->cross = horizontal ? h : w;
}

/* The rect covering [a, a + len) along the fill axis from the leading edge
 * and [c, c + clen) across it, inside the interior. */
static rmgui_rect_t span_rect(const bar_t *b, int64_t a, int64_t len,
                              int64_t c, int64_t clen)
{
    rmgui_rect_t r;
    if (b->horizontal) {
        r.x = clamp_int((int64_t)b->inner.x + a);
        r.w = clamp_int(len);
        r.y = clamp_int((int64_t)b->inner.y + c);
        r.h = clamp_int(clen);
    } else {
        r.x = clamp_int((int64_t)b->inner.x + c);
        r.w = clamp_int(clen);
        r.y = clamp_int((int64_t)b->inner.y + b->inner.h - a - len);
        r.h = clamp_int(len);
    }
    return r;
}

/* [*lo, *hi) of `clip` along the fill axis from the leading edge. */
static void clip_span(const bar_t *b, rmgui_rect_t clip, int64_t *lo,
                      int64_t *hi)
{
    if (b->horizontal) {
        *lo = (int64_t)clip.x - b->inner.x;
        *hi = *lo + clip.w;
    } else {
        *hi = (int64_t)b->inner.y + b->inner.h - clip.y;
        *lo = *hi - clip.h;
    }
}

static void paint_rings(rmgui_target_t *fb, rmgui_rect_t rect, int width,
                        rmgui_rect_t clip, rmgui_color_t color)
{
    int ring;
    for (ring = 0; ring < width && rect.w > 0 && rect.h > 0; ++ring) {
        rmgui__paint_outline_to(fb, rect, clip, color);
        rect.x = clamp_int((int64_t)rect.x + 1);
        rect.y = clamp_int((int64_t)rect.y + 1);
        rect.w -= 2;
        rect.h -= 2;
    }
}

static void paint_rounded_track(rmgui_target_t *fb,
                                const rmgui_style_resolved_t *rs,
                                rmgui_rect_t rect, rmgui_rect_t clip)
{
    int64_t half = min64(rect.w, rect.h) / 2;
    int radius = clamp_int(min64(rs->radius, half));
    rmgui_corner_radii_t radii = {radius, radius, radius, radius};
    int64_t full = half * 65536;
    int64_t ring = min64((int64_t)rs->border_width * 65536, full);
    if (full > INT32_MAX)
        full = INT32_MAX;
    if (ring > INT32_MAX)
        ring = INT32_MAX;
    if (full > 0)
        (void)rmgui_draw_stroke_rounded_to(fb, clip, rect, radii, (int32_t)full,
                                        rs->background, RMGUI_DRAW_MODE_OVER);
    if (ring > 0)
        (void)rmgui_draw_stroke_rounded_to(fb, clip, rect, radii, (int32_t)ring,
                                        rs->border, RMGUI_DRAW_MODE_OVER);
}

static void paint_track(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                        rmgui_rect_t rect, rmgui_rect_t clip)
{
    if (rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_PROGRESS,
                         RMGUI_SKIN_PART_TRACK, rs->states, rect, clip,
                         rs->skin_origin_x, rs->skin_origin_y) != 0)
        return;
    if (rs->radius > 0 && rect.w >= 2 && rect.h >= 2) {
        paint_rounded_track(fb, rs, rect, clip);
        return;
    }
    rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, clip, rs->background);
    paint_rings(fb, rect, rs->border_width, clip, rs->border);
}

static void paint_fill(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                       rmgui_rect_t rect, rmgui_rect_t clip)
{
    if (rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_PROGRESS,
                         RMGUI_SKIN_PART_FILL, rs->states, rect, clip,
                         rs->skin_origin_x, rs->skin_origin_y) == 0)
        rmgui__paint_rule_to(fb, rect.x, rect.y, rect.w, rect.h, clip, rs->fill);
}

/* The skin set's states normalization: one interaction state in priority
 * order, INACTIVE kept. */
static uint8_t normalized_states(rmgui_style_states_t states)
{
    static const rmgui_style_states_t priority[] = {
        RMGUI_STYLE_STATE_DISABLED, RMGUI_STYLE_STATE_PRESSED,
        RMGUI_STYLE_STATE_HOVER, RMGUI_STYLE_STATE_SELECTED,
        RMGUI_STYLE_STATE_FOCUSED, RMGUI_STYLE_STATE_DEFAULT};
    uint8_t selected = (uint8_t)(states & RMGUI_STYLE_STATE_INACTIVE);
    size_t i;
    for (i = 0; i < sizeof priority / sizeof priority[0]; ++i)
        if ((states & priority[i]) != 0)
            return (uint8_t)(selected | priority[i]);
    return selected;
}

/* Device period along the fill axis of the STRIPES tile that
 * rmgui_skin_paint draws for rs, or of the builtin tile when the bound skin
 * has no STRIPES entry for the style's state. */
static int64_t stripe_tile_period(const rmgui_style_resolved_t *rs,
                                  int horizontal)
{
    const rmgui_skin_t *best = NULL;
    uint8_t want = normalized_states(rs->states);
    int64_t ratio, dimension;
    size_t i;
    if (rs->skin != NULL && rs->skin->entries != NULL) {
        for (i = 0; i < rs->skin->count; ++i) {
            const rmgui_skin_t *s = rs->skin->entries[i].declaration;
            if (s == NULL || s->target != RMGUI_SKIN_TARGET_PROGRESS ||
                s->part != RMGUI_SKIN_PART_STRIPES || s->states != want ||
                s->tier_percent == 0)
                continue;
            if (best == NULL ||
                (best->tier_percent < rs->scale_percent &&
                 s->tier_percent > best->tier_percent))
                best = s;
        }
    }
    if (best == NULL) {
        ratio = rs->scale_percent;
        dimension = STRIPE_TILE_PX;
    } else {
        ratio = max64(((int64_t)rs->scale_percent * 100 +
                       best->tier_percent / 2) / best->tier_percent, 1);
        dimension = horizontal ? best->source.w : best->source.h;
    }
    return max64((dimension * ratio + 50) / 100, 1);
}

static void paint_stripes(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                          const rmgui_progress_t *self, const bar_t *b,
                          rmgui_rect_t rect, rmgui_rect_t clip)
{
    int64_t period = rs->stripe_period_ms;
    int64_t shift = 0;
    int64_t origin_x = rs->skin_origin_x, origin_y = rs->skin_origin_y;
    if (!self->reduced_motion && period > 0)
        shift = (int64_t)(self->stripe_phase_ms % period) *
                stripe_tile_period(rs, b->horizontal) / period;
    if (b->horizontal)
        origin_x += shift;
    else
        origin_y -= shift;
    if (rmgui_skin_paint_to(fb, rs, RMGUI_SKIN_TARGET_PROGRESS,
                         RMGUI_SKIN_PART_STRIPES, rs->states, rect, clip,
                         clamp_int(origin_x), clamp_int(origin_y)) != 0)
        return;
    (void)rmgui_draw_tile_to(fb, clip, rect, &stripe_sheet,
                          (rmgui_rect_t){0, 0, STRIPE_TILE_PX, STRIPE_TILE_PX},
                          clamp_int(origin_x), clamp_int(origin_y),
                          rs->scale_percent, (rmgui_color_t){255, 255, 255, 255});
}

/* Candidate blocks of chunk_length separated by chunk_gap, partitioned from
 * the leading edge of the window [start, start + window); a block paints
 * only when its whole extent inside the window is at most `lit`. */
static void paint_blocks(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                         const bar_t *b, rmgui_rect_t clip, int64_t start,
                         int64_t window, int64_t lit)
{
    int64_t length = max64(rs->chunk_length, 1);
    int64_t pitch = length + max64(rs->chunk_gap, 0);
    int64_t cross = min64(max64(rs->chunk_cross_size, 1), b->cross);
    int64_t lo, hi, k;
    clip_span(b, clip, &lo, &hi);
    lo -= start;
    hi -= start;
    for (k = lo > length ? (lo - length) / pitch : 0; k * pitch < window;
         ++k) {
        int64_t first = k * pitch;
        int64_t end = min64(first + length, window);
        if (first >= hi || end > lit)
            break;
        paint_fill(fb, rs,
                   span_rect(b, start + first, end - first,
                             (b->cross - cross) / 2, cross),
                   clip);
    }
}

/* floor(travel * triangle(phase) / period), the triangle rising 0..period
 * over the first half and falling back over the second. */
static int64_t sweep(int64_t travel, int64_t period, int64_t phase)
{
    int64_t u = phase % period;
    return travel * (u <= period / 2 ? 2 * u : 2 * (period - u)) / period;
}

static void paint_activity(rmgui_target_t *fb, const rmgui_style_resolved_t *rs,
                           const rmgui_progress_t *self, const bar_t *b,
                           rmgui_rect_t clip)
{
    int64_t start = 0, window = b->extent, lit;
    rmgui_rect_t fill;
    if (self->mode == RMGUI_PROGRESS_DETERMINATE) {
        lit = (int64_t)((uint64_t)b->extent * self->value / self->maximum);
    } else {
        int64_t pct = rs->indeterminate_size_pct;
        int64_t travel;
        pct = pct < 1 ? 1 : pct > 100 ? 100 : pct;
        window = max64(b->extent * pct / 100, 1);
        lit = window;
        travel = b->extent - window;
        if (self->reduced_motion || rs->indeterminate_period_ms == 0)
            start = travel / 2;
        else
            start = sweep(travel, rs->indeterminate_period_ms, self->phase_ms);
    }
    if (rs->fill_mode == RMGUI_PROGRESS_FILL_SEGMENTED) {
        paint_blocks(fb, rs, b, clip, start, window, lit);
        return;
    }
    if (lit <= 0)
        return;
    fill = span_rect(b, start, lit, 0, b->cross);
    paint_fill(fb, rs, fill, clip);
    if (rs->fill_mode == RMGUI_PROGRESS_FILL_BARBERSHOP)
        paint_stripes(fb, rs, self, b, fill, clip);
}

static void paint_text(rmgui_target_t *fb, rmgui_font_t *font,
                       const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                       rmgui_rect_t clip, const char *text)
{
    size_t length;
    int width, line;
    if (font == NULL || text == NULL || text[0] == '\0')
        return;
    length = strlen(text);
    width = rmgui_font_measure(font, text, length, rs->font_px);
    line = rmgui_font_line_height(rs->font_px);
    rmgui_paint_text_to(fb, font, rect, clip,
                     clamp_int((int64_t)rect.x + ((int64_t)rect.w - width) / 2),
                     clamp_int((int64_t)rect.y + ((int64_t)rect.h - line) / 2),
                     text, length, rs->font_px, rs->text);
}

static void paint_progress(rmgui_target_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const rmgui_progress_t *self,
                          const char *text)
{
    rmgui_rect_t visible;
    bar_t bar;
    visible = rmgui_rect_intersect(rect, clip);
    visible = rmgui_rect_intersect(visible, (rmgui_rect_t){0, 0, fb->width, fb->height});
    if (visible.w <= 0 || visible.h <= 0)
        return;
    paint_track(fb, rs, rect, visible);
    bar_init(&bar, rs, rect, self->orientation == RMGUI_PROGRESS_HORIZONTAL);
    if (bar.extent > 0 && bar.cross > 0)
        paint_activity(fb, rs, self, &bar, visible);
    paint_text(fb, font, rs, rect, visible, text);
}

void rmgui_progress_paint_to(rmgui_target_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const rmgui_progress_t *self,
                          const char *text)
{
    if (paint_args_valid(fb, rs, self))
        paint_progress(fb, font, rs, rect, clip, self, text);
}

void rmgui_progress_paint(rmgui_fb_t *fb, rmgui_font_t *font,
                          const rmgui_style_resolved_t *rs, rmgui_rect_t rect,
                          rmgui_rect_t clip, const rmgui_progress_t *self,
                          const char *text)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_progress_paint_to(&target, font, rs, rect, clip, self, text);
}

int rmgui_progress_prepare(const rmgui_ui_t *ui, const rmgui_progress_t *progress,
                           const char *text)
{
    if (!valid_progress(progress))
        return -1;
    return rmgui__ui_prepare_label(ui, RMGUI_STYLE_CLASS_PROGRESS, RMGUI_STYLE_STATE_NORMAL, text);
}

int rmgui_progress_draw(const rmgui_ui_t *ui, const rmgui_progress_t *progress,
                        rmgui_rect_t box, const char *text)
{
    rmgui_style_resolved_t style;
    if (ui == NULL || ui->target == NULL ||
        rmgui__ui_resolve(ui, RMGUI_STYLE_CLASS_PROGRESS, RMGUI_STYLE_STATE_NORMAL, &style) != 0 ||
        !paint_args_valid(ui->target, &style, progress))
        return -1;
    paint_progress(ui->target, ui->font, &style, box, ui->clip, progress, text);
    return 0;
}

/* ------------------------------------------------------------------- step */

/* phase := (phase mod period + dt mod period) mod period. 1 when it changed. */
static int advance_phase(uint16_t *phase, uint16_t period, uint16_t dt_ms)
{
    uint32_t next = ((uint32_t)*phase % period + (uint32_t)dt_ms % period) % period;
    int changed = next != *phase;
    *phase = (uint16_t)next;
    return changed;
}

int rmgui_progress_step(rmgui_progress_t *self,
                        const rmgui_style_resolved_t *rs, uint16_t dt_ms)
{
    int activity, stripes;
    if (!valid_progress(self) || rs == NULL || dt_ms == 0 ||
        self->reduced_motion || (rs->states & RMGUI_STYLE_STATE_DISABLED) != 0 ||
        !valid_fill_mode(rs->fill_mode))
        return 0;
    activity = self->mode == RMGUI_PROGRESS_INDETERMINATE;
    stripes = rs->fill_mode == RMGUI_PROGRESS_FILL_BARBERSHOP;
    if ((activity && rs->indeterminate_period_ms == 0) ||
        (stripes && rs->stripe_period_ms == 0))
        return 0;
    activity = activity &&
               advance_phase(&self->phase_ms, rs->indeterminate_period_ms, dt_ms);
    stripes = stripes &&
              advance_phase(&self->stripe_phase_ms, rs->stripe_period_ms, dt_ms);
    return activity || stripes;
}

int rmgui_progress_accessibility(const rmgui_progress_t *self,
                                 rmgui_progress_accessibility_t *out)
{
    if (!valid_progress(self) || out == NULL)
        return -1;
    out->minimum = 0;
    out->maximum = self->maximum;
    out->value = self->value;
    out->label = self->label != NULL ? self->label : "";
    out->indeterminate = self->mode == RMGUI_PROGRESS_INDETERMINATE;
    return 0;
}
