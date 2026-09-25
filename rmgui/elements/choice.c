/* choice.c — the checkbox/radio painter. */
#include "choice.h"

#include "draw.h"
#include "paint.h"

static void widget_fill_disc(rmgui_fb_t *fb, int cx, int cy, int radius,
    rmgui_color_t color)
{
    for (int y=-radius;y<=radius;++y) {
        int x=radius;
        while (x>0 && x*x+y*y>radius*radius) --x;
        rmgui_draw_fill_rect(fb,cx-x,cy+y,2*x+1,1,
            color.r,color.g,color.b,color.a);
    }
}

void rmgui_choice_paint(rmgui_fb_t *fb, rmgui_rect_t r, rmgui_rect_t clip,
                      const rmgui_style_resolved_t *style, const char *text,
                      int font_size, int label_pad_y, int radio)
{
    if (fb == NULL || style == NULL)
        return;
    int selected=(style->states & RMGUI_STYLE_STATE_SELECTED)!=0;
    int size=style->indicator_size;
    if (size>r.h-4) size=r.h-4;
    int x=r.x+2, y=r.y+(r.h-size)/2;
    if (radio) {
        widget_fill_disc(fb,x+size/2,y+size/2,size/2,style->border);
        widget_fill_disc(fb,x+size/2,y+size/2,size/2-1,style->face);
        if (selected)
            widget_fill_disc(fb,x+size/2,y+size/2,size/4,style->fill);
    } else {
        rmgui_draw_fill_rect(fb,x,y,size,size,
            style->face.r,style->face.g,style->face.b,style->face.a);
        rmgui_draw_rect(fb,x,y,size,size,
            style->border.r,style->border.g,style->border.b,style->border.a);
        if (selected) {
            for (int i=0;i<size/3;++i)
                rmgui_draw_fill_rect(fb,x+2+i,y+size/2+i,2,2,
                    style->fill.r,style->fill.g,style->fill.b,style->fill.a);
            for (int i=0;i<size/2;++i)
                rmgui_draw_fill_rect(fb,x+size/3+i,y+2*size/3-i,2,2,
                    style->fill.r,style->fill.g,style->fill.b,style->fill.a);
        }
    }
    rmgui_paint_text(fb,r,clip,x+size+6,r.y+label_pad_y,text,font_size,
        style->text);
}
