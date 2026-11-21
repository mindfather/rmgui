#include "colorpicker.h"
#include "paint.h"
#include "target_hsv.h"
#include "ui_internal.h"
#include <limits.h>
#include <string.h>

static int valid_hsv(rmgui_colorpicker_hsva_t c)
{ return c.h < 3600 && c.s <= 1000 && c.v <= 1000; }
static int rounded(int n, int d)
{ return n < 0 ? -((-n + d / 2) / d) : (n + d / 2) / d; }
static int same(rmgui_color_t a, rmgui_color_t b)
{ return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a; }

int rmgui_colorpicker_rgb_to_hsv(rmgui_color_t c, rmgui_colorpicker_hsva_t *out)
{
    int hi = c.r, lo = c.r, d, h = 0;
    rmgui_colorpicker_hsva_t v;
    if (out == NULL) return -1;
    if (c.g > hi) hi = c.g;
    if (c.b > hi) hi = c.b;
    if (c.g < lo) lo = c.g;
    if (c.b < lo) lo = c.b;
    d = hi - lo;
    if (d) {
        if (hi == c.r) h = rounded(600 * ((int)c.g - c.b), d);
        else if (hi == c.g) h = 1200 + rounded(600 * ((int)c.b - c.r), d);
        else h = 2400 + rounded(600 * ((int)c.r - c.g), d);
        if (h < 0) h += 3600;
        if (h >= 3600) h -= 3600;
    }
    v.h = (uint16_t)h;
    v.s = (uint16_t)(hi ? rounded(d * 1000, hi) : 0);
    v.v = (uint16_t)rounded(hi * 1000, 255);
    v.a = c.a;
    *out = v;
    return 0;
}

int rmgui_colorpicker_hsv_to_rgb(rmgui_colorpicker_hsva_t c, rmgui_color_t *out)
{
    if (out == NULL || !valid_hsv(c)) return -1;
    unsigned sector=c.h/600;
    *out=rmgui__hsv_color(sector,rmgui__hsv_rise(c.h,sector),c.s,c.v,c.a);
    return 0;
}

static int valid(const rmgui_colorpicker_t *p)
{
    return p != NULL && valid_hsv(p->hsva) &&
        p->palette_count <= (size_t)INT_MAX - 5 &&
        p->recent_capacity <= (size_t)INT_MAX - 5 - p->palette_count &&
        (!p->palette_count || p->palette != NULL) &&
        (!p->recent_capacity || p->recent != NULL) &&
        p->recent_count <= p->recent_capacity &&
        (p->recent_capacity ? p->recent_next < p->recent_capacity : p->recent_next == 0);
}
int rmgui_colorpicker_init(rmgui_colorpicker_t *p, rmgui_color_t c,
    const rmgui_color_t *palette, size_t count, rmgui_color_t *recent, size_t capacity)
{
    rmgui_colorpicker_t v = {0};
    if (p == NULL || count > (size_t)INT_MAX - 5 ||
        capacity > (size_t)INT_MAX - 5 - count ||
        (count && palette == NULL) || (capacity && recent == NULL)) return -1;
    v.rgba = c;
    rmgui_colorpicker_rgb_to_hsv(c, &v.hsva);
    v.palette = palette; v.palette_count = count;
    v.recent = recent; v.recent_capacity = capacity;
    v.capture = RMGUI_COLORPICKER_NONE;
    *p = v;
    return 0;
}

static size_t decimal(char *s, unsigned v)
{
    char reverse[4];
    size_t n = 0, i;
    do { reverse[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    for (i = 0; i < n; ++i) s[i] = reverse[n - 1 - i];
    return n;
}
static int fields_valid(const rmgui_colorpicker_fields_t *f)
{
    size_t i;
    if (f == NULL) return 0;
    for (i = 0; i < RMGUI_COLORPICKER_FIELD_COUNT; ++i)
        if (f->field[i].text == NULL || f->field[i].capacity < (i ? 4u : 9u) ||
            f->field[i].capacity > RMGUI_FIELD_CAPACITY_MAX) return 0;
    return 1;
}
int rmgui_colorpicker_fields_sync(rmgui_colorpicker_t *p)
{
    static const char hex[] = "0123456789ABCDEF";
    unsigned values[8];
    char text[10];
    size_t i, n;
    if (!valid(p) || !fields_valid(p->fields)) return -1;
    values[0] = 0; values[1] = p->rgba.r; values[2] = p->rgba.g;
    values[3] = p->rgba.b; values[4] = p->hsva.h; values[5] = p->hsva.s;
    values[6] = p->hsva.v; values[7] = p->rgba.a;
    text[0] = '#';
    for (i = 0; i < 4; ++i) {
        unsigned byte = i == 3 ? values[7] : values[i + 1];
        text[1 + i * 2] = hex[byte >> 4]; text[2 + i * 2] = hex[byte & 15];
    }
    (void)rmgui_field_adopt(&p->fields->field[0], text, 9);
    for (i = 1; i < 8; ++i) {
        n = decimal(text, values[i]);
        (void)rmgui_field_adopt(&p->fields->field[i], text, n);
    }
    return 0;
}
int rmgui_colorpicker_bind_fields(rmgui_colorpicker_t *p,
    rmgui_colorpicker_fields_t *f, char *const storage[8], const size_t capacity[8])
{
    size_t i;
    if (!valid(p) || f == NULL || storage == NULL || capacity == NULL) return -1;
    for (i = 0; i < 8; ++i)
        if (storage[i] == NULL || capacity[i] < (i ? 4u : 9u) ||
            capacity[i] > RMGUI_FIELD_CAPACITY_MAX) return -1;
    for (i = 0; i < 8; ++i) {
        storage[i][0] = '\0';
        (void)rmgui_field_bind(&f->field[i], storage[i], capacity[i]);
        memset(&f->layout[i], 0, sizeof f->layout[i]);
    }
    p->fields = f;
    return rmgui_colorpicker_fields_sync(p);
}
int rmgui_colorpicker_set_rgba(rmgui_colorpicker_t *p, rmgui_color_t c)
{
    if (!valid(p) || (p->fields && !fields_valid(p->fields))) return -1;
    p->rgba = c;
    rmgui_colorpicker_rgb_to_hsv(c, &p->hsva);
    if (p->fields) (void)rmgui_colorpicker_fields_sync(p);
    return 0;
}
int rmgui_colorpicker_set_hsva(rmgui_colorpicker_t *p, rmgui_colorpicker_hsva_t c)
{
    rmgui_color_t rgb;
    if (!valid(p) || (p->fields && !fields_valid(p->fields)) ||
        rmgui_colorpicker_hsv_to_rgb(c, &rgb)) return -1;
    if (p->hsva.h == c.h && p->hsva.s == c.s && p->hsva.v == c.v)
        rgb = (rmgui_color_t){p->rgba.r, p->rgba.g, p->rgba.b, c.a};
    p->hsva = c; p->rgba = rgb;
    if (p->fields) (void)rmgui_colorpicker_fields_sync(p);
    return 0;
}
int rmgui_colorpicker_recent(const rmgui_colorpicker_t *p, size_t i, rmgui_color_t *out)
{
    size_t at;
    if (!valid(p) || out == NULL || i >= p->recent_count) return -1;
    at = p->recent_next >= i + 1 ? p->recent_next - i - 1 :
        p->recent_capacity - (i + 1 - p->recent_next);
    *out = p->recent[at];
    return 0;
}
int rmgui_colorpicker_remember(rmgui_colorpicker_t *p)
{
    rmgui_color_t last;
    if (!valid(p) || !p->recent_capacity) return -1;
    if (p->recent_count && rmgui_colorpicker_recent(p, 0, &last) == 0 && same(last, p->rgba)) return 0;
    p->recent[p->recent_next] = p->rgba;
    if (++p->recent_next == p->recent_capacity) p->recent_next = 0;
    if (p->recent_count < p->recent_capacity) ++p->recent_count;
    return 0;
}
int rmgui_colorpicker_choose(rmgui_colorpicker_t *p, int recent, size_t i)
{
    rmgui_color_t c;
    if (!valid(p)) return -1;
    if (recent) { if (rmgui_colorpicker_recent(p, i, &c)) return -1; }
    else { if (i >= p->palette_count) return -1; c = p->palette[i]; }
    return rmgui_colorpicker_set_rgba(p, c);
}
static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
int rmgui_colorpicker_field_commit(rmgui_colorpicker_t *p, size_t i)
{
    const rmgui_field_t *f;
    unsigned n = 0, limit;
    size_t j;
    rmgui_color_t c;
    rmgui_colorpicker_hsva_t hsv;
    if (!valid(p) || !fields_valid(p->fields) || i >= 8) return -1;
    f = &p->fields->field[i]; c = p->rgba; hsv = p->hsva;
    if (i == RMGUI_COLORPICKER_FIELD_HEX) {
        uint8_t bytes[4] = {0, 0, 0, c.a};
        if ((f->length != 7 && f->length != 9) || f->text[0] != '#') return -1;
        for (j = 1; j < f->length; j += 2) {
            int a = hex_digit(f->text[j]), b = hex_digit(f->text[j + 1]);
            if (a < 0 || b < 0) return -1;
            bytes[(j - 1) / 2] = (uint8_t)(a * 16 + b);
        }
        c = (rmgui_color_t){bytes[0], bytes[1], bytes[2], bytes[3]};
        return rmgui_colorpicker_set_rgba(p, c);
    }
    limit = i == RMGUI_COLORPICKER_FIELD_H ? 3599u :
        i == RMGUI_COLORPICKER_FIELD_S || i == RMGUI_COLORPICKER_FIELD_V ? 1000u : 255u;
    if (f->length == 0 || f->length > 4) return -1;
    for (j = 0; j < f->length; ++j) {
        if (f->text[j] < '0' || f->text[j] > '9') return -1;
        n = n * 10 + (unsigned)(f->text[j] - '0');
        if (n > limit) return -1;
    }
    switch (i) {
    case RMGUI_COLORPICKER_FIELD_R: c.r = (uint8_t)n; break;
    case RMGUI_COLORPICKER_FIELD_G: c.g = (uint8_t)n; break;
    case RMGUI_COLORPICKER_FIELD_B: c.b = (uint8_t)n; break;
    case RMGUI_COLORPICKER_FIELD_A: c.a = (uint8_t)n; hsv.a = (uint8_t)n; break;
    case RMGUI_COLORPICKER_FIELD_H: hsv.h = (uint16_t)n; break;
    case RMGUI_COLORPICKER_FIELD_S: hsv.s = (uint16_t)n; break;
    default: hsv.v = (uint16_t)n; break;
    }
    return i >= RMGUI_COLORPICKER_FIELD_H ? rmgui_colorpicker_set_hsva(p, hsv) :
        rmgui_colorpicker_set_rgba(p, c);
}
rmgui_input_result_t rmgui_colorpicker_field_input(rmgui_colorpicker_t *p,
    size_t i, const rmgui_field_metrics_t *metrics, const rmgui_style_resolved_t *style,
    rmgui_rect_t rect, const rmgui_input_t *in)
{
    rmgui_input_result_t result = {0};
    rmgui_rect_t content;
    if (!valid(p) || !fields_valid(p->fields) || i >= 8 || metrics == NULL ||
        style == NULL || in == NULL) return result;
    content = rmgui_paint_content_box(rect,
        rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, style));
    p->fields->field[i].states = (uint8_t)((p->fields->field[i].states & ~RMGUI_STYLE_STATE_DISABLED) |
        (p->states & RMGUI_STYLE_STATE_DISABLED));
    if (rmgui_field_layout(&p->fields->field[i], metrics, content, &p->fields->layout[i])) return result;
    result = rmgui_field_input(&p->fields->field[i], &p->fields->layout[i], rect, in);
    if (!(p->states & RMGUI_STYLE_STATE_DISABLED) &&
        (result.kind == RMGUI_INPUT_RESULT_SUBMIT || in->kind == RMGUI_INPUT_KIND_FOCUS_OUT)) {
        if (rmgui_colorpicker_field_commit(p, i)) result.kind = RMGUI_INPUT_RESULT_REFUSED;
        else { result.kind = RMGUI_INPUT_RESULT_CHANGE; (void)rmgui_colorpicker_remember(p); }
        result.repaint = 1;
        (void)rmgui_field_layout(&p->fields->field[i], metrics, content, &p->fields->layout[i]);
    }
    return result;
}

rmgui_input_result_t rmgui_colorpicker_field_event(rmgui_colorpicker_view_t *view,
    size_t i, const rmgui_field_metrics_t *metrics, rmgui_rect_t rect, const rmgui_input_t *in)
{
    if (!view) return (rmgui_input_result_t){0};
    return rmgui_colorpicker_field_input(&view->state, i, metrics, view->field_style, rect, in);
}

int rmgui_colorpicker_fields_layout(rmgui_colorpicker_t *p,
    const rmgui_field_metrics_t *metrics, const rmgui_style_resolved_t *style,
    const rmgui_rect_t rects[8])
{
    size_t i;
    if (!valid(p) || !fields_valid(p->fields) || metrics == NULL || style == NULL || rects == NULL) return -1;
    for (i = 0; i < 8; ++i) {
        rmgui_rect_t content = rmgui_paint_content_box(rects[i],
            rmgui_paint_face_inset(RMGUI_STYLE_CLASS_TEXT_FIELD, style));
        if (rmgui_field_layout(&p->fields->field[i], metrics, content, &p->fields->layout[i])) return -1;
    }
    return 0;
}
static int fields_paint(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, const rmgui_colorpicker_t *p,
    const rmgui_rect_t rects[8], rmgui_rect_t clip, rmgui_field_caret_t caret)
{
    size_t i;
    if (!target || !style || !valid(p) || !fields_valid(p->fields) || !rects) return -1;
    if (!font) return 0;
    for (i = 0; i < 8; ++i)
        rmgui_field_paint_to(target, font, style, rects[i], clip,
            &p->fields->field[i], &p->fields->layout[i],
            p->fields->field[i].states & RMGUI_STYLE_STATE_FOCUSED ? caret : RMGUI_FIELD_CARET_HIDDEN);
    return 0;
}
void rmgui_colorpicker_fields_paint_to(rmgui_target_t *target, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, const rmgui_colorpicker_t *p,
    const rmgui_rect_t rects[8], rmgui_rect_t clip, rmgui_field_caret_t caret)
{
    (void)fields_paint(target, font, style, p, rects, clip, caret);
}

int rmgui_colorpicker_fields_prepare(const rmgui_ui_t *ui, const rmgui_colorpicker_view_t *view)
{
    if (!ui || !ui->target || !view || !view->field_style || !valid(&view->state) ||
        !fields_valid(view->state.fields)) return -1;
    if (!rmgui__ui_has_record_font(ui)) return 0;
    const rmgui_colorpicker_fields_t *f = view->state.fields;
    for (size_t i = 0; i < RMGUI_COLORPICKER_FIELD_COUNT; ++i)
        if (rmgui_field_prepare(ui, &f->field[i], &f->layout[i])) return -1;
    return 0;
}

int rmgui_colorpicker_fields_draw(const rmgui_ui_t *ui, const rmgui_colorpicker_view_t *view,
    const rmgui_rect_t rects[RMGUI_COLORPICKER_FIELD_COUNT], rmgui_field_caret_t caret)
{
    if (!ui || !view) return -1;
    return fields_paint(ui->target, ui->font, view->field_style, &view->state, rects, ui->clip, caret);
}

void rmgui_colorpicker_fields_paint(rmgui_fb_t *fb, rmgui_font_t *font,
    const rmgui_style_resolved_t *style, const rmgui_colorpicker_t *p,
    const rmgui_rect_t rects[8], rmgui_rect_t clip, rmgui_field_caret_t caret)
{
    rmgui_target_t target = rmgui_target_cpu(fb);
    rmgui_colorpicker_fields_paint_to(&target, font, style, p, rects, clip, caret);
}

int rmgui_colorpicker_style_register(rmgui_style_ext_t *ext, size_t *id)
{
    static const rmgui_style_ext_property_t props[9] = {
        {"gap", RMGUI_STYLE_EXT_LENGTH, 0, 1024, NULL, 0},
        {"strip-width", RMGUI_STYLE_EXT_LENGTH, 1, 1024, NULL, 0},
        {"swatch-size", RMGUI_STYLE_EXT_LENGTH, 1, 1024, NULL, 0},
        {"checker-size", RMGUI_STYLE_EXT_LENGTH, 1, 1024, NULL, 0},
        {"background", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"border", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"marker", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"checker-light", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"checker-dark", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0}
    };
    static const rmgui_style_ext_value_t defaults[9] = {
        {RMGUI_STYLE_EXT_LENGTH, 4, {0,0,0,0}, NULL},
        {RMGUI_STYLE_EXT_LENGTH, 16, {0,0,0,0}, NULL},
        {RMGUI_STYLE_EXT_LENGTH, 20, {0,0,0,0}, NULL},
        {RMGUI_STYLE_EXT_LENGTH, 4, {0,0,0,0}, NULL},
        {RMGUI_STYLE_EXT_COLOR, 0, {35,35,35,255}, NULL},
        {RMGUI_STYLE_EXT_COLOR, 0, {12,12,12,255}, NULL},
        {RMGUI_STYLE_EXT_COLOR, 0, {255,255,255,255}, NULL},
        {RMGUI_STYLE_EXT_COLOR, 0, {208,208,208,255}, NULL},
        {RMGUI_STYLE_EXT_COLOR, 0, {128,128,128,255}, NULL}
    };
    if (id == NULL) return -1;
    return rmgui_style_ext_register(ext, "colorpicker", props, defaults, 9, id);
}
typedef struct { int gap, strip, swatch, checker; rmgui_color_t colors[5]; } picker_style;
static int read_style(const rmgui_style_ext_resolved_t *rs, picker_style *s)
{
    static const char *const names[9] = {"gap", "strip-width", "swatch-size", "checker-size",
        "background", "border", "marker", "checker-light", "checker-dark"};
    int lengths[4];
    size_t i;
    if (rs == NULL || rs->properties == NULL || rs->count != 9 || rs->capacity < 9) return -1;
    for (i = 0; i < 9; ++i) {
        const rmgui_style_ext_resolved_property_t *p = &rs->properties[i];
        if (p->id != i || p->name == NULL || strcmp(p->name, names[i]) ||
            p->kind != (i < 4 ? RMGUI_STYLE_EXT_LENGTH : RMGUI_STYLE_EXT_COLOR)) return -1;
        if (i < 4) { if (p->integer < (i ? 1 : 0)) return -1; lengths[i] = p->integer; }
        else s->colors[i - 4] = p->color;
    }
    s->gap = lengths[0]; s->strip = lengths[1]; s->swatch = lengths[2]; s->checker = lengths[3];
    return 0;
}
static int geometry(picker_style s, rmgui_rect_t r, rmgui_colorpicker_geometry_t *out)
{
    int64_t side = (int64_t)r.w - 2 * ((int64_t)s.strip + s.gap);
    int64_t height = (int64_t)r.h - 2 * ((int64_t)s.swatch + s.gap);
    int64_t right = (int64_t)r.x + r.w, bottom = (int64_t)r.y + r.h;
    rmgui_colorpicker_geometry_t g;
    int row;
    if (r.w <= 0 || r.h <= 0 || side < 2 || height < 2 ||
        right > INT_MAX || bottom > INT_MAX || (int64_t)r.w < 2 * (int64_t)s.swatch + s.gap) return -1;
    if (side > height) side = height;
    row = (int)((int64_t)r.y + side + s.gap);
    g.sv = (rmgui_rect_t){r.x, r.y, (int)side, (int)side};
    g.hue = (rmgui_rect_t){(int)((int64_t)r.x + side + s.gap), r.y, s.strip, (int)side};
    g.alpha = (rmgui_rect_t){(int)((int64_t)g.hue.x + s.strip + s.gap), r.y, s.strip, (int)side};
    g.palette = (rmgui_rect_t){r.x, row, r.w - s.swatch - s.gap, s.swatch};
    g.recent = g.palette; g.recent.y = row + s.swatch + s.gap;
    g.eyedropper = (rmgui_rect_t){(int)(right - s.swatch), row, s.swatch, s.swatch};
    *out = g;
    return 0;
}
int rmgui_colorpicker_geometry(const rmgui_style_ext_resolved_t *rs,
    rmgui_rect_t rect, rmgui_colorpicker_geometry_t *out)
{
    picker_style s;
    if (out == NULL || read_style(rs, &s)) return -1;
    return geometry(s, rect, out);
}
static int contains(rmgui_rect_t r, int x, int y)
{ return r.w > 0 && r.h > 0 && x >= r.x && y >= r.y &&
    (int64_t)x < (int64_t)r.x + r.w && (int64_t)y < (int64_t)r.y + r.h; }
static int at(int x, int origin, int span, int maximum)
{
    int64_t offset = (int64_t)x - origin;
    if (offset <= 0 || span <= 1) return 0;
    if (offset >= span - 1) return maximum;
    return (int)((offset * maximum + (span - 1) / 2) / (span - 1));
}
static void fill(rmgui_target_t *t, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t c)
{ rmgui_draw_fill_rect_to(t, rmgui_rect_intersect(r, clip), c); }
static void outline(rmgui_target_t *t, rmgui_rect_t r, rmgui_rect_t clip, rmgui_color_t c)
{
    if (r.w <= 0 || r.h <= 0) return;
    fill(t, (rmgui_rect_t){r.x,r.y,r.w,1}, clip,c);
    if (r.h > 1) fill(t,(rmgui_rect_t){r.x,r.y+r.h-1,r.w,1},clip,c);
    if (r.h > 2) {
        fill(t,(rmgui_rect_t){r.x,r.y+1,1,r.h-2},clip,c);
        if (r.w > 1) fill(t,(rmgui_rect_t){r.x+r.w-1,r.y+1,1,r.h-2},clip,c);
    }
}
static void checker(rmgui_target_t *t, rmgui_rect_t r, rmgui_rect_t clip, picker_style s)
{
    rmgui_rect_t visible = rmgui_rect_intersect(r, clip);
    int x, y;
    for (y = visible.y; (int64_t)y < (int64_t)visible.y + visible.h; ++y) {
        int row = (y-r.y)/s.checker;
        for (x = visible.x; (int64_t)x < (int64_t)visible.x + visible.w;) {
            int64_t next = (int64_t)r.x + (((int64_t)x-r.x)/s.checker+1)*s.checker;
            int64_t end = (int64_t)visible.x+visible.w;
            if (next > end) next = end;
            fill(t,(rmgui_rect_t){x,y,(int)(next-x),1},clip,
                s.colors[3 + ((row + (x-r.x)/s.checker) & 1)]);
            x = (int)next;
        }
    }
}
static void swatches(rmgui_target_t *t, const rmgui_colorpicker_t *p,
    rmgui_rect_t row, rmgui_rect_t clip, picker_style s, int recent)
{
    size_t i, count = recent ? p->recent_count : p->palette_count;
    rmgui_rect_t visible = rmgui_rect_intersect(row, clip);
    int64_t pitch = (int64_t)s.swatch+s.gap;
    size_t first = visible.x > row.x ? (size_t)(((int64_t)visible.x-row.x)/pitch) : 0;
    for (i = first; i < count; ++i) {
        int64_t x = (int64_t)row.x + (int64_t)i*pitch;
        rmgui_color_t c;
        rmgui_rect_t box;
        if (x >= (int64_t)visible.x+visible.w) break;
        box = (rmgui_rect_t){(int)x,row.y,s.swatch,s.swatch};
        if (recent) (void)rmgui_colorpicker_recent(p,i,&c); else c=p->palette[i];
        checker(t,box,visible,s); fill(t,box,visible,c);
        outline(t,box,visible,s.colors[same(c,p->rgba) ||
            p->focus == RMGUI_COLORPICKER_SWATCH_BASE+(recent?p->palette_count:0)+i ? 2:1]);
    }
}
static int picker_paint(rmgui_target_t *t, const rmgui_style_ext_resolved_t *rs,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_colorpicker_t *p)
{
    picker_style s;
    rmgui_colorpicker_geometry_t g;
    rmgui_rect_t v;
    rmgui_colorpicker_hsva_t hsv;
    rmgui_color_t c;
    int x,y,mx,my;
    if (t == NULL || !valid(p) || read_style(rs,&s) || geometry(s,rect,&g)) return -1;
    clip=rmgui_rect_intersect(clip,(rmgui_rect_t){0,0,t->width,t->height});
    clip=rmgui_rect_intersect(rect,clip);
    fill(t,rect,clip,s.colors[0]);
    if (t->kind==RMGUI_TARGET_CPU) {
        rmgui__draw_hsv_plane(t->destination.cpu,g.sv,clip,p->hsva.h);
    } else {
        v=rmgui_rect_intersect(g.sv,clip);
        if (v.w>0 && v.h>0) {
            rmgui_draw_command_t *cmd=rmgui_target_command(t,RMGUI_CMD_RECT);
            if (cmd) {
                const rmgui_target_basic_args_t args={.values={p->hsva.h}};
                cmd->rect=g.sv; cmd->clip=v; cmd->flags=RMGUI__RECT_HSV;
                memcpy(cmd->data,&args,sizeof args);
            }
        }
    }
    hsv=p->hsva; hsv.a=255;
    v=rmgui_rect_intersect(g.hue,clip); hsv.s=hsv.v=1000;
    for (y=v.y; (int64_t)y<(int64_t)v.y+v.h; ++y) {
        hsv.h=(uint16_t)at(y,g.hue.y,g.hue.h,3599);
        (void)rmgui_colorpicker_hsv_to_rgb(hsv,&c);
        fill(t,(rmgui_rect_t){g.hue.x,y,g.hue.w,1},clip,c);
    }
    checker(t,g.alpha,clip,s); v=rmgui_rect_intersect(g.alpha,clip); c=p->rgba;
    for (y=v.y; (int64_t)y<(int64_t)v.y+v.h; ++y) {
        c.a=(uint8_t)(255-at(y,g.alpha.y,g.alpha.h,255));
        fill(t,(rmgui_rect_t){g.alpha.x,y,g.alpha.w,1},clip,c);
    }
    mx=g.sv.x+(int)(((int64_t)p->hsva.s*(g.sv.w-1)+500)/1000);
    my=g.sv.y+(int)(((int64_t)(1000-p->hsva.v)*(g.sv.h-1)+500)/1000);
    /* Intersect marker bounds in 64-bit before narrowing: extreme origins are valid. */
    fill(t,(rmgui_rect_t){mx,g.sv.y,1,g.sv.h},rmgui_rect_intersect(clip,g.sv),s.colors[2]);
    fill(t,(rmgui_rect_t){g.sv.x,my,g.sv.w,1},rmgui_rect_intersect(clip,g.sv),s.colors[2]);
    my=g.hue.y+(int)(((int64_t)p->hsva.h*(g.hue.h-1)+1799)/3599);
    fill(t,(rmgui_rect_t){g.hue.x,my,g.hue.w,1},clip,s.colors[2]);
    my=g.alpha.y+(int)(((int64_t)(255-p->rgba.a)*(g.alpha.h-1)+127)/255);
    fill(t,(rmgui_rect_t){g.alpha.x,my,g.alpha.w,1},clip,s.colors[2]);
    outline(t,g.sv,clip,s.colors[1]); outline(t,g.hue,clip,s.colors[1]); outline(t,g.alpha,clip,s.colors[1]);
    swatches(t,p,g.palette,clip,s,0); swatches(t,p,g.recent,clip,s,1);
    outline(t,g.eyedropper,clip,s.colors[p->focus==RMGUI_COLORPICKER_EYEDROPPER?2:1]);
    /* An unambiguous pipette glyph, using only value commands. */
    v=g.eyedropper;
    for (x=2; x<v.w-2; ++x)
        fill(t,(rmgui_rect_t){v.x+x,v.y+v.h-1-x,1,1},clip,s.colors[2]);
    return 0;
}
void rmgui_colorpicker_paint_to(rmgui_target_t *t, const rmgui_style_ext_resolved_t *rs,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_colorpicker_t *p)
{
    (void)picker_paint(t, rs, rect, clip, p);
}

int rmgui_colorpicker_draw(const rmgui_ui_t *ui, const rmgui_colorpicker_view_t *view,
    rmgui_rect_t rect)
{
    if (!ui || !view) return -1;
    return picker_paint(ui->target, view->style, rect, ui->clip, &view->state);
}

rmgui_input_result_t rmgui_colorpicker_event(rmgui_colorpicker_view_t *view,
    rmgui_rect_t rect, const rmgui_input_t *in)
{
    if (!view) return (rmgui_input_result_t){0};
    return rmgui_colorpicker_input(&view->state, view->style, rect, in);
}

void rmgui_colorpicker_paint(rmgui_fb_t *fb, const rmgui_style_ext_resolved_t *rs,
    rmgui_rect_t rect, rmgui_rect_t clip, const rmgui_colorpicker_t *p)
{
    rmgui_target_t target=rmgui_target_cpu(fb);
    rmgui_colorpicker_paint_to(&target,rs,rect,clip,p);
}

static int component_value(const rmgui_colorpicker_t *p, size_t i)
{
    switch(i) { case 0:return p->hsva.h; case 1:return p->hsva.s;
    case 2:return p->hsva.v; default:return p->rgba.a; }
}
static int component_max(size_t i) { return i==0?3599:i==3?255:1000; }
static int set_component(rmgui_colorpicker_t *p, size_t i, int value)
{
    rmgui_colorpicker_hsva_t c=p->hsva;
    switch(i) { case 0:c.h=(uint16_t)value;break; case 1:c.s=(uint16_t)value;break;
    case 2:c.v=(uint16_t)value;break; default:c.a=(uint8_t)value;break; }
    return rmgui_colorpicker_set_hsva(p,c);
}
static size_t hit(const rmgui_colorpicker_t *p, rmgui_colorpicker_geometry_t g,
    picker_style s, int x, int y)
{
    size_t i;
    if (contains(g.sv,x,y)) return RMGUI_COLORPICKER_SATURATION;
    if (contains(g.hue,x,y)) return RMGUI_COLORPICKER_HUE;
    if (contains(g.alpha,x,y)) return RMGUI_COLORPICKER_ALPHA;
    if (contains(g.eyedropper,x,y)) return RMGUI_COLORPICKER_EYEDROPPER;
    if (contains(g.palette,x,y)) {
        i=(size_t)(((int64_t)x-g.palette.x)/((int64_t)s.swatch+s.gap));
        if (i<p->palette_count && ((int64_t)x-g.palette.x)%((int64_t)s.swatch+s.gap)<s.swatch)
            return RMGUI_COLORPICKER_SWATCH_BASE+i;
    }
    if (contains(g.recent,x,y)) {
        i=(size_t)(((int64_t)x-g.recent.x)/((int64_t)s.swatch+s.gap));
        if (i<p->recent_count && ((int64_t)x-g.recent.x)%((int64_t)s.swatch+s.gap)<s.swatch)
            return RMGUI_COLORPICKER_SWATCH_BASE+p->palette_count+i;
    }
    return RMGUI_COLORPICKER_NONE;
}
static void activate(rmgui_colorpicker_t *p, size_t i, rmgui_input_result_t *result)
{
    if (i==RMGUI_COLORPICKER_EYEDROPPER) {
        result->kind=RMGUI_INPUT_RESULT_ACTION;
        result->value=RMGUI_COLORPICKER_ACTION_EYEDROPPER;
    } else if (i>=RMGUI_COLORPICKER_SWATCH_BASE && i!=RMGUI_COLORPICKER_NONE) {
        i-=RMGUI_COLORPICKER_SWATCH_BASE;
        if (rmgui_colorpicker_choose(p,i>=p->palette_count,
            i>=p->palette_count?i-p->palette_count:i)==0) {
            result->kind=RMGUI_INPUT_RESULT_CHANGE;
            (void)rmgui_colorpicker_remember(p);
        }
    }
}
rmgui_input_result_t rmgui_colorpicker_input(rmgui_colorpicker_t *p,
    const rmgui_style_ext_resolved_t *rs, rmgui_rect_t rect, const rmgui_input_t *in)
{
    rmgui_input_result_t result={0};
    picker_style s;
    rmgui_colorpicker_geometry_t g;
    rmgui_colorpicker_hsva_t before,hsv;
    uint8_t states;
    size_t focus,over=RMGUI_COLORPICKER_NONE,total;
    int enabled;
    if (!valid(p) || in==NULL || read_style(rs,&s) || geometry(s,rect,&g)) return result;
    before=p->hsva; states=p->states; focus=p->focus;
    enabled=!(p->states&RMGUI_STYLE_STATE_DISABLED);
    if (!enabled) p->capture=RMGUI_COLORPICKER_NONE;
    total=RMGUI_COLORPICKER_SWATCH_BASE+p->palette_count+p->recent_count;
    if (p->focus>=total) p->focus=0;
    switch(in->kind) {
    case RMGUI_INPUT_KIND_POINTER_MOVE:
    case RMGUI_INPUT_KIND_POINTER_PRESS:
    case RMGUI_INPUT_KIND_POINTER_RELEASE:
        over=hit(p,g,s,in->u.pointer.x,in->u.pointer.y);
        p->states=(uint8_t)((p->states&~RMGUI_STYLE_STATE_HOVER) |
            (over!=RMGUI_COLORPICKER_NONE?RMGUI_STYLE_STATE_HOVER:0));
        result.consumed=(uint8_t)(over!=RMGUI_COLORPICKER_NONE || p->capture!=RMGUI_COLORPICKER_NONE);
        if (over!=RMGUI_COLORPICKER_NONE && enabled) result.cursor=RMGUI_CURSOR_POINTER;
        if (in->kind==RMGUI_INPUT_KIND_POINTER_PRESS && over!=RMGUI_COLORPICKER_NONE) {
            if (!enabled) result.kind=RMGUI_INPUT_RESULT_REFUSED;
            else { p->capture=over; p->focus=over; }
        }
        if (p->capture!=RMGUI_COLORPICKER_NONE) {
            hsv=p->hsva;
            if (p->capture==RMGUI_COLORPICKER_SATURATION) {
                hsv.s=(uint16_t)at(in->u.pointer.x,g.sv.x,g.sv.w,1000);
                hsv.v=(uint16_t)(1000-at(in->u.pointer.y,g.sv.y,g.sv.h,1000));
                (void)rmgui_colorpicker_set_hsva(p,hsv);
            } else if (p->capture==RMGUI_COLORPICKER_HUE)
                (void)set_component(p,0,at(in->u.pointer.y,g.hue.y,g.hue.h,3599));
            else if (p->capture==RMGUI_COLORPICKER_ALPHA)
                (void)set_component(p,3,255-at(in->u.pointer.y,g.alpha.y,g.alpha.h,255));
            if (in->kind==RMGUI_INPUT_KIND_POINTER_RELEASE) {
                if (p->capture==over) activate(p,over,&result);
                if (p->capture<4) (void)rmgui_colorpicker_remember(p);
                p->capture=RMGUI_COLORPICKER_NONE;
            }
        }
        break;
    case RMGUI_INPUT_KIND_POINTER_LEAVE:
        p->capture=RMGUI_COLORPICKER_NONE;
        p->states=(uint8_t)(p->states&~RMGUI_STYLE_STATE_HOVER);
        break;
    case RMGUI_INPUT_KIND_FOCUS_IN: p->states|=RMGUI_STYLE_STATE_FOCUSED;result.consumed=1;break;
    case RMGUI_INPUT_KIND_FOCUS_OUT:
        p->states=(uint8_t)(p->states&~RMGUI_STYLE_STATE_FOCUSED);
        p->capture=RMGUI_COLORPICKER_NONE;result.consumed=1;break;
    case RMGUI_INPUT_KIND_KEY:
        if (!enabled) break;
        if (in->u.key.key==RMGUI_INPUT_KEY_TAB) {
            if (in->u.key.mods&RMGUI_INPUT_MOD_SHIFT) p->focus=p->focus?p->focus-1:total-1;
            else p->focus=(p->focus+1)%total;
            result.consumed=1;
        } else if (in->u.key.key==RMGUI_INPUT_KEY_ESCAPE && p->capture!=RMGUI_COLORPICKER_NONE) {
            p->capture=RMGUI_COLORPICKER_NONE;result.consumed=1;result.kind=RMGUI_INPUT_RESULT_CANCEL;
        } else if (p->focus>=4 && (in->u.key.key==RMGUI_INPUT_KEY_ENTER || in->u.key.key==RMGUI_INPUT_KEY_SPACE)) {
            activate(p,p->focus,&result);result.consumed=1;
        } else if (p->focus<4) {
            size_t component=p->focus;
            int n,maximum;
            if (component==1 && (in->u.key.mods&RMGUI_INPUT_MOD_SHIFT) &&
                (in->u.key.key==RMGUI_INPUT_KEY_UP || in->u.key.key==RMGUI_INPUT_KEY_DOWN)) component=2;
            n=component_value(p,component);maximum=component_max(component);result.consumed=1;
            switch(in->u.key.key) {
            case RMGUI_INPUT_KEY_LEFT:case RMGUI_INPUT_KEY_DOWN:--n;break;
            case RMGUI_INPUT_KEY_RIGHT:case RMGUI_INPUT_KEY_UP:++n;break;
            case RMGUI_INPUT_KEY_PAGE_DOWN:n-=10;break;
            case RMGUI_INPUT_KEY_PAGE_UP:n+=10;break;
            case RMGUI_INPUT_KEY_HOME:n=0;break;
            case RMGUI_INPUT_KEY_END:n=maximum;break;
            default:result.consumed=0;break;
            }
            if (n<0) n=0;
            if (n>maximum) n=maximum;
            if (result.consumed) { (void)set_component(p,component,n); (void)rmgui_colorpicker_remember(p); }
        }
        break;
    default:break;
    }
    p->states=(uint8_t)((p->states&~RMGUI_STYLE_STATE_PRESSED)|
        (p->capture!=RMGUI_COLORPICKER_NONE?RMGUI_STYLE_STATE_PRESSED:0));
    if (before.h!=p->hsva.h || before.s!=p->hsva.s || before.v!=p->hsva.v || before.a!=p->hsva.a)
        result.kind=RMGUI_INPUT_RESULT_CHANGE;
    result.captured=(uint8_t)(p->capture!=RMGUI_COLORPICKER_NONE);
    result.repaint=(uint8_t)(states!=p->states || focus!=p->focus || result.kind==RMGUI_INPUT_RESULT_CHANGE);
    if (result.cursor!=RMGUI_CURSOR_NONE && p->host && p->host->request_cursor)
        p->host->request_cursor(p->host->context,result.cursor);
    return result;
}
int rmgui_a11y_from_colorpicker(const rmgui_colorpicker_t *p, size_t i,
    const char *name, rmgui_a11y_record_t *out)
{
    rmgui_a11y_record_t r={0};
    if (!valid(p) || out==NULL || i>RMGUI_COLORPICKER_EYEDROPPER) return -1;
    r.name=name?name:"";
    r.role=i==4?RMGUI_A11Y_ROLE_BUTTON:RMGUI_A11Y_ROLE_SLIDER;
    r.states=RMGUI_A11Y_STATE_FOCUSABLE;
    if (p->states&RMGUI_STYLE_STATE_DISABLED) r.states|=RMGUI_A11Y_STATE_DISABLED;
    if ((p->states&RMGUI_STYLE_STATE_FOCUSED) && p->focus==i) r.states|=RMGUI_A11Y_STATE_FOCUSED;
    if (i<4) {
        r.has_numeric=1;r.value=component_value(p,i);r.maximum=component_max(i);r.step=1;
        r.orientation=i==0 || i==3?RMGUI_A11Y_ORIENTATION_VERTICAL:RMGUI_A11Y_ORIENTATION_HORIZONTAL;
    }
    *out=r;return 0;
}
int rmgui_colorpicker_accessibility_action(rmgui_colorpicker_t *p, size_t i,
    int operation, int64_t value, rmgui_input_result_t *out)
{
    rmgui_input_result_t r={0};
    rmgui_colorpicker_hsva_t before;
    int maximum;
    if (!valid(p) || out==NULL || i>4 || (p->states&RMGUI_STYLE_STATE_DISABLED)) return -1;
    before=p->hsva;
    if (i==4) {
        if (operation!=2) return -1;
        activate(p,i,&r);
    } else {
        maximum=component_max(i);
        if (operation==1 || operation==-1) {
            value=(int64_t)component_value(p,i)+operation;
            if (value<0) value=0;
            if (value>maximum) value=maximum;
        } else if (operation!=0) return -1;
        if (value<0 || value>maximum || set_component(p,i,(int)value)) return -1;
        (void)rmgui_colorpicker_remember(p);
        if (before.h!=p->hsva.h || before.s!=p->hsva.s || before.v!=p->hsva.v || before.a!=p->hsva.a)
            r.kind=RMGUI_INPUT_RESULT_CHANGE;
    }
    r.consumed=1;r.repaint=(uint8_t)(r.kind==RMGUI_INPUT_RESULT_CHANGE);
    *out=r;return 0;
}
