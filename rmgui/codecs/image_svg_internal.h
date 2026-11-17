#ifndef RMGUI_IMAGE_SVG_INTERNAL_H
#define RMGUI_IMAGE_SVG_INTERNAL_H
#include "image_svg.h"
#include "../paths/path.h"
#include "gradient.h"
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define SVG_PI 3.14159265358979323846264338327950288
/* Internal spans always refer to the original bounded source. */
typedef struct { const char *p; size_t n; } svg_span;
typedef enum { SVG_SVG, SVG_G, SVG_DEFS, SVG_USE, SVG_RECT, SVG_CIRCLE,
    SVG_ELLIPSE, SVG_LINE, SVG_POLYLINE, SVG_POLYGON, SVG_PATH,
    SVG_LINEAR, SVG_RADIAL, SVG_STOP, SVG_UNKNOWN } svg_kind;
typedef struct {
    svg_span name, attrs;
    size_t parent, end, offset;
    svg_kind kind;
} svg_node;
typedef struct { double a,b,c,d,e,f; } svg_matrix;
typedef struct {
    svg_matrix matrix;
    svg_span fill, stroke, color, dash;
    double width, miter, dash_offset, fill_opacity, stroke_opacity;
    int cap, join, rule, hidden;
} svg_style;
typedef struct { unsigned char *p; size_t n; } svg_arena;

int rmgui__svg_issue(rmgui_svg_diagnostic_t *, unsigned, size_t, const char *);
int rmgui__svg_equal(svg_span, const char *);
svg_span rmgui__svg_trim(svg_span);
svg_span rmgui__svg_attribute(const svg_node *, const char *);
svg_span rmgui__svg_property(const svg_node *, const char *);
int rmgui__svg_number(svg_span *, double *);
int rmgui__svg_scalar(svg_span, double *);
int rmgui__svg_color(svg_span, svg_span, rmgui_color_t *);
svg_matrix rmgui__svg_identity(void);
svg_matrix rmgui__svg_multiply(svg_matrix, svg_matrix);
int rmgui__svg_transform(svg_span, svg_matrix *);
int rmgui__svg_style_node(const svg_node *, const svg_style *, svg_style *);
int rmgui__svg_geometry(const svg_node *, svg_matrix, rmgui_path_t *);
int rmgui__svg_validate_node(const svg_node *, rmgui_svg_diagnostic_t *);
void *rmgui__svg_take(svg_arena *, size_t, size_t);
int rmgui__svg_render(const rmgui_svg_t *, rmgui_target_t *, rmgui_rect_t,
    rmgui_rect_t, void *, size_t, int, rmgui_svg_diagnostic_t *);
#endif
