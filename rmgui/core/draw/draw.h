#ifndef RMGUI_DRAW_H
#define RMGUI_DRAW_H

#include <stdint.h>

#include "fb.h"
#include "geom.h"

rmgui_color_t rmgui_draw_blend(rmgui_color_t under, rmgui_color_t top);

void rmgui_draw_pixel(rmgui_fb_t *fb, int x, int y, rmgui_color_t color);

void rmgui_draw_hline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color);

void rmgui_draw_vline(rmgui_fb_t *fb, int x, int y, int len,
                      rmgui_color_t color);

void rmgui_draw_rect(rmgui_fb_t *fb, rmgui_rect_t rect, rmgui_color_t color);

void rmgui_draw_fill_rect(rmgui_fb_t *fb, rmgui_rect_t rect,
                          rmgui_color_t color);

void rmgui_draw_fill_rounded(rmgui_fb_t *fb, rmgui_rect_t rect, int radius,
                             rmgui_color_t color);

void rmgui_draw_line(rmgui_fb_t *fb, int x0, int y0, int x1, int y1,
                     rmgui_color_t color);

typedef struct {
    int row;
    rmgui_color_t color;
} rmgui_draw_vgrad_stop_t;

void rmgui_draw_vgrad(rmgui_fb_t *fb, rmgui_rect_t rect,
                      const rmgui_draw_vgrad_stop_t *stops, int n_stops);

rmgui_color_t rmgui_draw_vgrad_color(const rmgui_draw_vgrad_stop_t *stops,
                                     int n_stops, int row);

void rmgui_draw_bevel_raised(rmgui_fb_t *fb, rmgui_rect_t rect,
                             rmgui_color_t light, rmgui_color_t dark);

void rmgui_draw_bevel_recessed(rmgui_fb_t *fb, rmgui_rect_t rect,
                               rmgui_color_t light, rmgui_color_t dark);

typedef enum { RMGUI_DRAW_MODE_OVER, RMGUI_DRAW_MODE_ADD } rmgui_draw_mode_t;

typedef struct {
    int32_t x_q16, y_q16;
} rmgui_draw_point_t;

typedef enum { RMGUI_DRAW_CAP_BUTT, RMGUI_DRAW_CAP_ROUND } rmgui_draw_cap_t;

void rmgui_draw_aa_disc(rmgui_fb_t *fb, rmgui_rect_t clip,
                        rmgui_draw_point_t centre, int32_t radius_q16,
                        rmgui_color_t color, rmgui_draw_mode_t mode);

void rmgui_draw_aa_ring(rmgui_fb_t *fb, rmgui_rect_t clip,
                        rmgui_draw_point_t centre, int32_t outer_q16,
                        int32_t inner_q16, rmgui_color_t color,
                        rmgui_draw_mode_t mode);

void rmgui_draw_aa_line(rmgui_fb_t *fb, rmgui_rect_t clip,
                        rmgui_draw_point_t from, rmgui_draw_point_t to,
                        int32_t width_q16, rmgui_draw_cap_t cap,
                        rmgui_color_t color, rmgui_draw_mode_t mode);

void rmgui_draw_aa_polygon(rmgui_fb_t *fb, rmgui_rect_t clip,
                           const rmgui_draw_point_t *points, int count,
                           rmgui_color_t color, rmgui_draw_mode_t mode);

typedef struct {
    rmgui_draw_point_t point;
    unsigned move;
} rmgui_draw_vertex_t;
typedef enum { RMGUI_DRAW_FILL_NONZERO, RMGUI_DRAW_FILL_EVEN_ODD }
    rmgui_draw_fill_rule_t;
typedef struct {
    int64_t column;
    int delta, exact;
    int32_t ax, ay, bx, by;
    size_t contour, order, edge, horizontal_next;
    int64_t winding;
    int boundary;
} rmgui_draw_crossing_t;
int rmgui_draw_aa_contours(rmgui_fb_t *, rmgui_rect_t,
    const rmgui_draw_vertex_t *, size_t, rmgui_draw_fill_rule_t,
    rmgui_color_t, rmgui_draw_mode_t, rmgui_draw_crossing_t *, size_t);

#endif /* RMGUI_DRAW_H */
