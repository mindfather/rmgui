#include "uk_modal.h"

#include <limits.h>
#include <string.h>

#define UK_MODAL_BOX_X 40
#define UK_MODAL_BOX_Y 60
#define UK_MODAL_BOX_W 240
#define UK_MODAL_BOX_H 120
#define UK_MODAL_TEXT_INSET 8
#define UK_MODAL_TITLE_TOP 8
#define UK_MODAL_LINE_TOP 24
#define UK_MODAL_LINE_STEP 10
#define UK_MODAL_FOOTER_BOTTOM 18

static int modal_int(long long value, int *out)
{
    if (value < INT_MIN || value > INT_MAX)
        return -1;
    *out = (int)value;
    return 0;
}

static int modal_rect(uk_rect_t *rect, long long x, long long y,
                      long long w, long long h)
{
    if (rect == NULL || w < 0 || w > INT_MAX || h < 0 || h > INT_MAX ||
        x < INT_MIN || x > INT_MAX || y < INT_MIN || y > INT_MAX ||
        x + w < INT_MIN || x + w > INT_MAX ||
        y + h < INT_MIN || y + h > INT_MAX)
        return -1;
    rect->x = (int)x;
    rect->y = (int)y;
    rect->w = (int)w;
    rect->h = (int)h;
    return 0;
}

int uk_modal_catalog(const uk_modal_decl_t *declaration,
                     uk_modal_catalog_t *out)
{
    uk_modal_catalog_t staged;
    long long box_x;
    long long box_y;
    long long view_right;
    long long view_bottom;

    if (declaration == NULL || out == NULL ||
        declaration->view.w < UK_MODAL_BOX_X + UK_MODAL_BOX_W ||
        declaration->view.h < UK_MODAL_BOX_Y + UK_MODAL_BOX_H)
        return -1;

    view_right = (long long)declaration->view.x + declaration->view.w;
    view_bottom = (long long)declaration->view.y + declaration->view.h;
    if (view_right < INT_MIN || view_right > INT_MAX ||
        view_bottom < INT_MIN || view_bottom > INT_MAX)
        return -1;

    box_x = (long long)declaration->view.x + UK_MODAL_BOX_X;
    box_y = (long long)declaration->view.y + UK_MODAL_BOX_Y;

    memset(&staged, 0, sizeof staged);
    if (modal_rect(&staged.view, declaration->view.x, declaration->view.y,
                   declaration->view.w, declaration->view.h) != 0 ||
        modal_rect(&staged.box, box_x, box_y,
                   UK_MODAL_BOX_W, UK_MODAL_BOX_H) != 0 ||
        modal_rect(&staged.scrim_top, declaration->view.x,
                   declaration->view.y, declaration->view.w,
                   box_y - declaration->view.y) != 0 ||
        modal_rect(&staged.scrim_bottom, declaration->view.x,
                   box_y + UK_MODAL_BOX_H, declaration->view.w,
                   view_bottom - (box_y + UK_MODAL_BOX_H)) != 0 ||
        modal_rect(&staged.scrim_left, declaration->view.x, box_y,
                   box_x - declaration->view.x, UK_MODAL_BOX_H) != 0 ||
        modal_rect(&staged.scrim_right, box_x + UK_MODAL_BOX_W, box_y,
                   view_right - (box_x + UK_MODAL_BOX_W),
                   UK_MODAL_BOX_H) != 0 ||
        modal_int(box_x + UK_MODAL_TEXT_INSET, &staged.text_x) != 0 ||
        modal_int(box_y + UK_MODAL_TITLE_TOP, &staged.title_y) != 0 ||
        modal_int(box_y + UK_MODAL_LINE_TOP, &staged.line_y0) != 0 ||
        modal_int(box_y + UK_MODAL_BOX_H - UK_MODAL_FOOTER_BOTTOM,
                  &staged.footer_y) != 0)
        return -1;
    staged.line_step = UK_MODAL_LINE_STEP;

    *out = staged;
    return 0;
}
