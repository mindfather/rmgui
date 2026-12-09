#include "target_native_effects_internal.h"
#include "fb_internal.h"
#include "mask.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static int support_of(float sigma, uint32_t *support)
{
    if (!isfinite(sigma) || sigma < 0 || (double)sigma > (INT_MAX-1)/3.0)
        return 0;
    *support = (uint32_t)ceil(3.0*(double)sigma);
    return 1;
}

size_t rmgui_blur_scratch_size(int width, int height, float sigma)
{
    uint32_t support;
    if (width <= 0 || height <= 0 || !support_of(sigma,&support) ||
        (size_t)height > SIZE_MAX/(size_t)width)
        return SIZE_MAX;
    size_t n = (size_t)width*(size_t)height;
    size_t pixel_bytes = sigma == 0 ? 4 : 4+4*sizeof(double);
    if (sigma != 0 && (size_t)support+1 > SIZE_MAX/sizeof(double)) return SIZE_MAX;
    size_t weights = sigma == 0 ? 0 : ((size_t)support+1)*sizeof(double);
    if (n > (SIZE_MAX-weights)/pixel_bytes) return SIZE_MAX;
    return n*pixel_bytes+weights;
}

int rmgui__blur_valid(int width, int height, const rmgui_blur_desc_t *d)
{
    if (d == NULL || width < 0 || height < 0 || d->source_rect.x < 0 ||
        d->source_rect.y < 0 || d->source_rect.w <= 0 || d->source_rect.h <= 0 ||
        d->source_rect.w > width || d->source_rect.h > height ||
        d->source_rect.x > width-d->source_rect.w ||
        d->source_rect.y > height-d->source_rect.h ||
        d->rect.w < 0 || d->rect.h < 0 || d->clip.w < 0 || d->clip.h < 0 ||
        d->mask.w < 0 || d->mask.h < 0 || d->shape_rect.w < 0 ||
        d->shape_rect.h < 0 || d->radius < 0 ||
        rmgui_blur_scratch_size(d->source_rect.w,d->source_rect.h,d->sigma)==SIZE_MAX)
        return 0;
    return d->shape == NULL || (d->shape->width >= 0 && d->shape->height >= 0 &&
        (d->shape->width == 0 || (size_t)d->shape->height <= SIZE_MAX/(size_t)d->shape->width) &&
        (d->shape->width == 0 || d->shape->height == 0 || d->shape->coverage != NULL));
}

static int overlap(const void *a, size_t an, const void *b, size_t bn)
{
    uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return an != 0 && bn != 0 && (x <= y ? y-x < an : x-y < bn);
}

static int image_bytes(const rmgui_fb_t *fb, size_t *bytes)
{
    if (fb == NULL || fb->width < 0 || fb->height < 0 ||
        (fb->width != 0 && (size_t)fb->height > SIZE_MAX/(size_t)fb->width/4))
        return 0;
    *bytes=(size_t)fb->width*(size_t)fb->height*4;
    return *bytes == 0 || fb->pixels != NULL;
}

static double weight(const unsigned char *weights, uint32_t k)
{
    double value;
    memcpy(&value,weights+(size_t)k*sizeof value,sizeof value);
    return value;
}

static double component(const unsigned char *plane, size_t index)
{
    double value;
    memcpy(&value,plane+index*sizeof value,sizeof value);
    return value;
}

static unsigned char byte(double value)
{
    return value <= 0 ? 0 : value >= 255 ? 255 : (unsigned char)(value+0.5);
}

static int clamped(int position, int offset, int extent)
{
    int64_t value=(int64_t)position+offset;
    return value < 0 ? 0 : value >= extent ? extent-1 : (int)value;
}

/* Even column-strip width, 8..32 pixels, whose 2*support+1 plane rows of
 * `bytes` per pixel fit in 32 KiB where they can. */
static int strip_width(uint32_t support, size_t bytes)
{
    size_t width=32768/(bytes*(2*(size_t)support+1));
    return width < 8 ? 8 : width > 32 ? 32 : (int)(width & ~(size_t)1);
}

static void opaque_gaussian(const rmgui_fb_t *src, const rmgui_blur_desc_t *d,
    unsigned char *output, unsigned char *plane, const unsigned char *weights,
    uint32_t support, rmgui_rect_t visible)
{
    int w=d->source_rect.w,h=d->source_rect.h;
    int first_y=clamped(visible.y,-(int)support,h);
    int last_y=clamped(visible.y+visible.h-1,(int)support,h)+1;
    int last_x=visible.x+visible.w;
    double horizontal_alpha=0,alpha=0;
    for (int k=-(int)support;k<=(int)support;++k)
        horizontal_alpha+=weight(weights,(uint32_t)(k<0 ? -k : k))*255.0;
    for (int k=-(int)support;k<=(int)support;++k)
        alpha+=weight(weights,(uint32_t)(k<0 ? -k : k))*horizontal_alpha;
    unsigned char alpha_byte=byte(alpha);
    for (int y=first_y;y<last_y;++y) {
        const unsigned char *row=src->pixels+4*((size_t)(y+d->source_rect.y)*
            (size_t)src->width+(size_t)d->source_rect.x);
        unsigned char *dest=plane+((size_t)y*(size_t)w+(size_t)visible.x)*3*sizeof(double);
        if (y>first_y && memcmp(row,row-(size_t)src->width*4,(size_t)w*4)==0) {
            memcpy(dest,dest-(size_t)w*3*sizeof(double),(size_t)visible.w*3*sizeof(double));
            continue;
        }
        for (int x=visible.x;x<last_x;++x) {
            double red=0,green=0,blue=0;
            int interior=x >= (int)support && (int64_t)x+support < w;
            for (int k=-(int)support;k<=(int)support;++k) {
                uint32_t tap=(uint32_t)(k<0 ? -k : k);
                const unsigned char *table=output+(size_t)tap*256*sizeof(double);
                int sx=interior ? x+k : clamped(x,k,w);
                const unsigned char *p=row+(size_t)sx*4;
                red+=component(table,p[0]);
                green+=component(table,p[1]);
                blue+=component(table,p[2]);
            }
            double values[3]={red,green,blue};
            memcpy(dest,values,sizeof values);
            dest+=sizeof values;
        }
    }
    /* The vertical passes run in column strips (strip_width): successive
     * output rows of a strip find all but one of their plane rows still in
     * L1, where full-width rows would refetch every plane row. */
    int strip=strip_width(support,3*sizeof(double));
    for (int x0=visible.x;x0<last_x;x0+=strip) {
        int x1=last_x-x0 < strip ? last_x : x0+strip;
        for (int y=visible.y;y<visible.y+visible.h;++y)
            for (int x=x0;x<x1;x+=2) {
                double red=0,green=0,blue=0,red1=0,green1=0,blue1=0;
                int pair=x1-x>1;
                for (int k=-(int)support;k<=(int)support;++k) {
                    int sy=clamped(y,k,h);
                    double factor=weight(weights,(uint32_t)(k<0 ? -k : k));
                    const unsigned char *p=plane+((size_t)sy*(size_t)w+(size_t)x)*3*sizeof(double);
                    const unsigned char *q=p+(pair ? 3*sizeof(double) : 0);
                    red+=factor*component(p,0);
                    green+=factor*component(p,1);
                    blue+=factor*component(p,2);
                    red1+=factor*component(q,0);
                    green1+=factor*component(q,1);
                    blue1+=factor*component(q,2);
                }
                unsigned char *p=output+4*((size_t)y*(size_t)w+(size_t)x);
                p[0]=byte(red*255.0/alpha);
                p[1]=byte(green*255.0/alpha);
                p[2]=byte(blue*255.0/alpha);
                p[3]=alpha_byte;
                if (pair) {
                    p[4]=byte(red1*255.0/alpha);
                    p[5]=byte(green1*255.0/alpha);
                    p[6]=byte(blue1*255.0/alpha);
                    p[7]=alpha_byte;
                }
            }
    }
}

static void gaussian(const rmgui_fb_t *src, const rmgui_blur_desc_t *d,
    unsigned char *output, unsigned char *plane, unsigned char *weights,
    rmgui_rect_t visible)
{
    int w=d->source_rect.w,h=d->source_rect.h;
    uint32_t support=0;
    (void)support_of(d->sigma,&support);
    double sum=1;
    for (uint32_t k=0;k<=support;++k) {
        double t=(double)k/(double)d->sigma;
        double value=k == 0 ? 1 : exp(-0.5*t*t);
        memcpy(weights+(size_t)k*sizeof value,&value,sizeof value);
        if (k != 0) sum+=2*value;
    }
    for (uint32_t k=0;k<=support;++k) {
        double value=weight(weights,k)/sum;
        memcpy(weights+(size_t)k*sizeof value,&value,sizeof value);
    }
    size_t n=(size_t)w*(size_t)h;
    int opaque=(size_t)support+1 <= n/(256*sizeof(double)/4);
    for (int y=0;y<h && opaque;++y) for (int x=0;x<w;++x)
        if (src->pixels[4*((size_t)(y+d->source_rect.y)*(size_t)src->width+
            (size_t)(x+d->source_rect.x))+3]!=255) { opaque=0; break; }
    /* The output bytes are unused until the vertical pass. */
    if (opaque) {
        for (uint32_t k=0;k<=support;++k)
            for (int c=0;c<256;++c) {
                double value=weight(weights,k)*c*255.0/255.0;
                memcpy(output+((size_t)k*256+(size_t)c)*sizeof value,&value,sizeof value);
            }
        opaque_gaussian(src,d,output,plane,weights,support,visible);
        return;
    }
    int first_y=clamped(visible.y,-(int)support,h);
    int last_y=clamped(visible.y+visible.h-1,(int)support,h)+1;
    int last_x=visible.x+visible.w;
    for (int y=first_y;y<last_y;++y) for (int x=visible.x;x<last_x;) {
        double values[32][4]={{0}};
        int count=last_x-x < 32 ? last_x-x : 32;
        int interior=x >= (int)support && (int64_t)x+count+support <= w;
        const unsigned char *row=src->pixels+4*((size_t)(y+d->source_rect.y)*
            (size_t)src->width+(size_t)d->source_rect.x);
        for (int k=-(int)support;k<=(int)support;++k) {
            uint32_t tap=(uint32_t)(k<0 ? -k : k);
            double factor=weight(weights,tap);
            for (int i=0;i<count;++i) {
                int sx=interior ? x+i+k : clamped(x+i,k,w);
                const unsigned char *p=row+4*(size_t)sx;
                double a=p[3];
                for (int c=0;c<3;++c) values[i][c]+=factor*p[c]*a/255.0;
                values[i][3]+=factor*a;
            }
        }
        memcpy(plane+((size_t)y*(size_t)w+(size_t)x)*4*sizeof(double),
            values,(size_t)count*4*sizeof(double));
        x+=count;
    }
    int strip=strip_width(support,4*sizeof(double));
    for (int x0=visible.x;x0<last_x;x0+=strip)
    for (int y=visible.y;y<visible.y+visible.h;++y) {
        double values[32][4]={{0}};
        int x=x0,count=last_x-x < strip ? last_x-x : strip;
        for (int k=-(int)support;k<=(int)support;++k) {
            int sy=clamped(y,k,h);
            double factor=weight(weights,(uint32_t)(k<0 ? -k : k));
            const unsigned char *row=plane+((size_t)sy*(size_t)w+(size_t)x)*4*sizeof(double);
            for (int i=0;i<count;++i)
                for (int c=0;c<4;++c)
                    values[i][c]+=factor*component(row,(size_t)i*4+(size_t)c);
        }
        for (int i=0;i<count;++i) {
            unsigned char *p=output+4*((size_t)y*(size_t)w+(size_t)(x+i));
            p[3]=byte(values[i][3]);
            for (int c=0;c<3;++c)
                p[c]=p[3] == 0 ? 0 : byte(values[i][c]*255.0/values[i][3]);
        }
    }
}

int rmgui__blur_cpu(rmgui_fb_t *dst, const rmgui_fb_t *src,
    const rmgui_blur_desc_t *d, void *scratch, size_t capacity)
{
    size_t db,sb;
    if (!image_bytes(dst,&db) || !image_bytes(src,&sb) ||
        !rmgui__blur_valid(src->width,src->height,d)) return -1;
    size_t need=rmgui_blur_scratch_size(d->source_rect.w,d->source_rect.h,d->sigma);
    if (capacity < need || scratch == NULL ||
        overlap(scratch,capacity,dst->pixels,db) || overlap(scratch,capacity,src->pixels,sb) ||
        overlap(scratch,capacity,dst,sizeof *dst) || overlap(scratch,capacity,src,sizeof *src) ||
        overlap(scratch,capacity,d,sizeof *d) || overlap(dst->pixels,db,dst,sizeof *dst) ||
        overlap(dst->pixels,db,src,sizeof *src) || overlap(dst->pixels,db,d,sizeof *d))
        return -1;
    if (d->shape != NULL) {
        const rmgui_mask_t *m=d->shape;
        size_t mb=(size_t)m->width*(size_t)m->height;
        if (overlap(scratch,capacity,m,sizeof *m) || overlap(scratch,capacity,m->coverage,mb) ||
            overlap(dst->pixels,db,m,sizeof *m) || overlap(dst->pixels,db,m->coverage,mb)) return -1;
    }
    unsigned char *output=scratch;
    size_t n=(size_t)d->source_rect.w*(size_t)d->source_rect.h;
    if (d->sigma == 0) {
        for (int y=0;y<d->source_rect.h;++y)
            memcpy(output+(size_t)y*(size_t)d->source_rect.w*4,
                src->pixels+((size_t)(d->source_rect.y+y)*(size_t)src->width+
                (size_t)d->source_rect.x)*4,(size_t)d->source_rect.w*4);
    } else {
        rmgui_rect_t visible=rmgui_rect_intersect(d->rect,d->clip);
        visible=rmgui_rect_intersect(visible,d->mask);
        visible=rmgui_rect_intersect(visible,(rmgui_rect_t){0,0,dst->width,dst->height});
        if (visible.w <= 0 || visible.h <= 0) return 0;
        int x=(int)((int64_t)(visible.x-d->rect.x)*d->source_rect.w/d->rect.w);
        int y=(int)((int64_t)(visible.y-d->rect.y)*d->source_rect.h/d->rect.h);
        int right=(int)(((int64_t)visible.x+visible.w-1-d->rect.x)*
            d->source_rect.w/d->rect.w)+1;
        int bottom=(int)(((int64_t)visible.y+visible.h-1-d->rect.y)*
            d->source_rect.h/d->rect.h)+1;
        gaussian(src,d,output,output+n*4,output+n*(4+4*sizeof(double)),
            (rmgui_rect_t){x,y,right-x,bottom-y});
    }
    rmgui_fb_t blurred={d->source_rect.w,d->source_rect.h,output};
    rmgui__fb_composite(dst,&blurred,(rmgui_rect_t){0,0,blurred.width,blurred.height},
        d->rect,d->clip,d->mask,d->radius,d->shape,d->shape_rect,1,d->tint);
    return 0;
}
