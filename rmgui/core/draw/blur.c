#include "target_native_effects_internal.h"
#include "fb_internal.h"
#include "mask.h"

#include <limits.h>
#include <math.h>
#include <string.h>

struct blur_scratch {
    size_t output, weights, plane, lookup;
    int strip;
    uint32_t support;
};

static int support_of(float sigma, uint32_t *support)
{
    if (!isfinite(sigma) || sigma < 0 || (double)sigma > (INT_MAX-1)/3.0)
        return 0;
    *support = (uint32_t)ceil(3.0*(double)sigma);
    return 1;
}

static int window_rows(int height, uint32_t support)
{
    size_t rows=2*(size_t)support+1;
    return (size_t)height < rows ? height : (int)rows;
}

static size_t scratch_size(int width, int height, float sigma, struct blur_scratch *work)
{
    uint32_t support;
    if (width <= 0 || height <= 0 || !support_of(sigma,&support) ||
        (size_t)height > SIZE_MAX/(size_t)width/4)
        return SIZE_MAX;
    size_t output=(size_t)width*(size_t)height*4;
    if (support == 0) {
        if (work != NULL) *work=(struct blur_scratch){.output=output};
        return output;
    }

    /* Even strips of 8..32 pixels keep the live intermediate in L1 where possible. */
    const size_t pixel=4*sizeof(double);
    size_t rows=(size_t)window_rows(height,support);
    size_t columns=32768/pixel/rows;
    int strip=columns < 8 ? 8 : columns > 32 ? 32 : (int)(columns & ~(size_t)1);
    if (strip > width) strip=width;
    size_t taps=(size_t)support+1;
    if (taps > (SIZE_MAX-output)/sizeof(double)) return SIZE_MAX;
    size_t weights=taps*sizeof(double);
    if (rows > (SIZE_MAX-output-weights)/(size_t)strip/pixel) return SIZE_MAX;
    size_t plane=rows*(size_t)strip*pixel;
    size_t base=output+weights+plane;
    /* Preserve the opaque lookup fast path without sharing its storage with
     * the output: rolling writes output while later rows are still filtered. */
    size_t lookup=weights <= output/256 ? 256*weights : 0;
    if (lookup > SIZE_MAX-base) return SIZE_MAX;
    if (work != NULL) *work=(struct blur_scratch){output,weights,plane,lookup,strip,support};
    return base+lookup;
}

size_t rmgui_blur_scratch_size(int width, int height, float sigma)
{
    return scratch_size(width,height,sigma,NULL);
}

static size_t blur_size(int width, int height, const rmgui_blur_desc_t *d,
    struct blur_scratch *work)
{
    if (d == NULL || width < 0 || height < 0 || d->source_rect.x < 0 ||
        d->source_rect.y < 0 || d->source_rect.w <= 0 || d->source_rect.h <= 0 ||
        d->source_rect.w > width || d->source_rect.h > height ||
        d->source_rect.x > width-d->source_rect.w ||
        d->source_rect.y > height-d->source_rect.h ||
        d->rect.w < 0 || d->rect.h < 0 || d->clip.w < 0 || d->clip.h < 0 ||
        d->mask.w < 0 || d->mask.h < 0 || d->shape_rect.w < 0 ||
        d->shape_rect.h < 0 || d->radius < 0)
        return SIZE_MAX;
    if (d->shape != NULL && (d->shape->width < 0 || d->shape->height < 0 ||
        (d->shape->width != 0 && (size_t)d->shape->height > SIZE_MAX/(size_t)d->shape->width) ||
        (d->shape->width != 0 && d->shape->height != 0 && d->shape->coverage == NULL)))
        return SIZE_MAX;
    return scratch_size(d->source_rect.w,d->source_rect.h,d->sigma,work);
}

int rmgui__blur_valid(int width, int height, const rmgui_blur_desc_t *d)
{
    return blur_size(width,height,d,NULL)!=SIZE_MAX;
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

static double load_double(const unsigned char *bytes, size_t index)
{
    double value;
    memcpy(&value,bytes+index*sizeof value,sizeof value);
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

static const unsigned char *source_row(const rmgui_fb_t *src, rmgui_rect_t roi, int y)
{
    return src->pixels+4*((size_t)(y+roi.y)*(size_t)src->width+(size_t)roi.x);
}

static int source_opaque(const rmgui_fb_t *src, rmgui_rect_t roi, rmgui_rect_t area)
{
    for (int y=area.y;y<area.y+area.h;++y) {
        const unsigned char *row=source_row(src,roi,y);
        for (int x=area.x;x<area.x+area.w;++x)
            if (row[(size_t)x*4+3]!=255) return 0;
    }
    return 1;
}

struct blur_ring {
    unsigned char *start, *end;
    size_t stride;
};

static unsigned char *next_row(const struct blur_ring *ring, unsigned char *row)
{
    row+=ring->stride;
    return row == ring->end ? ring->start : row;
}

static void opaque_horizontal(unsigned char *dest, const unsigned char *row,
    int x, int count, int width, int support, const unsigned char *lookup)
{
    for (int i=0;i<count;++i) {
        double red=0,green=0,blue=0;
        int sx=x+i;
        int interior=sx >= support && (int64_t)sx+support < width;
        for (int k=-support;k<=support;++k) {
            size_t tap=(size_t)(k<0 ? -k : k);
            const unsigned char *table=lookup+tap*256*sizeof(double);
            int sample=interior ? sx+k : clamped(sx,k,width);
            const unsigned char *p=row+(size_t)sample*4;
            red+=load_double(table,p[0]);
            green+=load_double(table,p[1]);
            blue+=load_double(table,p[2]);
        }
        double values[3]={red,green,blue};
        memcpy(dest,values,sizeof values);
        dest+=sizeof values;
    }
}

static void horizontal(unsigned char *dest, const unsigned char *row,
    int x, int count, int width, int support, const unsigned char *weights)
{
    double values[32][4]={{0}};
    int interior=x >= support && (int64_t)x+count+support <= width;
    for (int k=-support;k<=support;++k) {
        double factor=load_double(weights,(size_t)(k<0 ? -k : k));
        for (int i=0;i<count;++i) {
            int sx=interior ? x+i+k : clamped(x+i,k,width);
            const unsigned char *p=row+4*(size_t)sx;
            double a=p[3];
            for (int c=0;c<3;++c) values[i][c]+=factor*p[c]*a/255.0;
            values[i][3]+=factor*a;
        }
    }
    memcpy(dest,values,(size_t)count*sizeof values[0]);
}

static void opaque_vertical(unsigned char *output, const struct blur_ring *ring,
    unsigned char *first, int count, int y, int height, int support,
    const unsigned char *weights, double alpha, unsigned char alpha_byte)
{
    for (int i=0;i<count;i+=2) {
        double red=0,green=0,blue=0,red1=0,green1=0,blue1=0;
        int pair=count-i>1;
        unsigned char *row=first;
        for (int k=-support;k<=support;++k) {
            double factor=load_double(weights,(size_t)(k<0 ? -k : k));
            const unsigned char *p=row+(size_t)i*3*sizeof(double);
            const unsigned char *q=p+(pair ? 3*sizeof(double) : 0);
            red+=factor*load_double(p,0);
            green+=factor*load_double(p,1);
            blue+=factor*load_double(p,2);
            red1+=factor*load_double(q,0);
            green1+=factor*load_double(q,1);
            blue1+=factor*load_double(q,2);
            if (k >= -y && k < height-1-y) row=next_row(ring,row);
        }
        unsigned char *p=output+(size_t)i*4;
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

static void vertical(unsigned char *output, const struct blur_ring *ring,
    unsigned char *row, int count, int y, int height, int support,
    const unsigned char *weights)
{
    double values[32][4]={{0}};
    for (int k=-support;k<=support;++k) {
        double factor=load_double(weights,(size_t)(k<0 ? -k : k));
        for (int i=0;i<count;++i)
            for (int c=0;c<4;++c)
                values[i][c]+=factor*load_double(row,(size_t)i*4+(size_t)c);
        /* Keep visiting every tap in order, even when several clamp to one row. */
        if (k >= -y && k < height-1-y) row=next_row(ring,row);
    }
    for (int i=0;i<count;++i) {
        unsigned char *p=output+(size_t)i*4;
        p[3]=byte(values[i][3]);
        for (int c=0;c<3;++c)
            p[c]=p[3] == 0 ? 0 : byte(values[i][c]*255.0/values[i][3]);
    }
}

static void gaussian(const rmgui_fb_t *src, const rmgui_blur_desc_t *d,
    unsigned char *output, const struct blur_scratch *work, rmgui_rect_t visible)
{
    int w=d->source_rect.w,h=d->source_rect.h,support=(int)work->support;
    unsigned char *weights=output+work->output,*plane=weights+work->weights;
    int last_x=visible.x+visible.w,last_y=visible.y+visible.h;
    int first_y=clamped(visible.y,-support,h);
    int bottom=clamped(last_y-1,support,h)+1;
    int left=clamped(visible.x,-support,w),right=clamped(last_x-1,support,w)+1;
    int rows=window_rows(bottom-first_y,work->support);
    double sum=1;
    for (int k=0;k<=support;++k) {
        double t=(double)k/(double)d->sigma;
        double value=k == 0 ? 1 : exp(-0.5*t*t);
        memcpy(weights+(size_t)k*sizeof value,&value,sizeof value);
        if (k != 0) sum+=2*value;
    }
    for (int k=0;k<=support;++k) {
        double value=load_double(weights,(size_t)k)/sum;
        memcpy(weights+(size_t)k*sizeof value,&value,sizeof value);
    }

    int opaque=work->lookup != 0 &&
        work->lookup <= (size_t)visible.w*(size_t)(bottom-first_y)*4 &&
        source_opaque(src,d->source_rect,(rmgui_rect_t){left,first_y,right-left,bottom-first_y});
    unsigned char *lookup=plane+work->plane;
    double alpha=0;
    if (opaque) {
        for (int k=0;k<=support;++k) {
            double factor=load_double(weights,(size_t)k);
            for (int c=0;c<256;++c) {
                double value=factor*c*255.0/255.0;
                memcpy(lookup+((size_t)k*256+(size_t)c)*sizeof value,&value,sizeof value);
            }
        }
        double horizontal_alpha=0;
        for (int k=-support;k<=support;++k)
            horizontal_alpha+=load_double(weights,(size_t)(k<0 ? -k : k))*255.0;
        for (int k=-support;k<=support;++k)
            alpha+=load_double(weights,(size_t)(k<0 ? -k : k))*horizontal_alpha;
    }
    unsigned char alpha_byte=byte(alpha);
    for (int x=visible.x;x<last_x;) {
        int count=last_x-x < work->strip ? last_x-x : work->strip;
        size_t stride=(size_t)count*(opaque ? 3 : 4)*sizeof(double);
        const struct blur_ring ring={plane,plane+(size_t)rows*stride,stride};
        unsigned char *first=plane,*fill=plane;
        int sy=first_y;
        int x0=clamped(x,-support,w),x1=clamped(x+count-1,support,w)+1;
        /* Fill successive source rows just ahead of the vertical pass. Once
         * the window advances, the row falling out can be overwritten. */
        for (int y=visible.y;y<last_y;++y) {
            int need=clamped(y,support,h);
            for (;sy<=need;++sy) {
                const unsigned char *row=source_row(src,d->source_rect,sy);
                if (!opaque) horizontal(fill,row,x,count,w,support,weights);
                else if (sy>first_y && memcmp(row+(size_t)x0*4,
                    row-(size_t)src->width*4+(size_t)x0*4,(size_t)(x1-x0)*4)==0) {
                    memcpy(fill,(fill == plane ? ring.end : fill)-stride,stride);
                } else opaque_horizontal(fill,row,x,count,w,support,lookup);
                fill=next_row(&ring,fill);
            }
            unsigned char *dest=output+4*((size_t)y*(size_t)w+(size_t)x);
            if (opaque) opaque_vertical(dest,&ring,first,count,y,h,support,weights,alpha,alpha_byte);
            else vertical(dest,&ring,first,count,y,h,support,weights);
            if (y>=support) first=next_row(&ring,first);
        }
        x+=count;
    }
}

int rmgui__blur_cpu(rmgui_fb_t *dst, const rmgui_fb_t *src,
    const rmgui_blur_desc_t *d, void *scratch, size_t capacity)
{
    size_t db,sb;
    if (!image_bytes(dst,&db) || !image_bytes(src,&sb)) return -1;
    struct blur_scratch work;
    size_t need=blur_size(src->width,src->height,d,&work);
    if (need == SIZE_MAX || capacity < need || scratch == NULL ||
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
    if (d->tint.a == 0) return 0;
    rmgui_rect_t visible=rmgui_rect_intersect(d->rect,d->clip);
    visible=rmgui_rect_intersect(visible,d->mask);
    visible=rmgui_rect_intersect(visible,(rmgui_rect_t){0,0,dst->width,dst->height});
    if (d->shape != NULL) {
        if (d->shape->width == 0 || d->shape->height == 0) return 0;
        visible=rmgui_rect_intersect(visible,d->shape_rect);
    }
    if (visible.w <= 0 || visible.h <= 0) return 0;

    int w=d->source_rect.w,h=d->source_rect.h;
    int x=(int)(((int64_t)visible.x-d->rect.x)*w/d->rect.w);
    int y=(int)(((int64_t)visible.y-d->rect.y)*h/d->rect.h);
    int right=(int)(((int64_t)visible.x+visible.w-1-d->rect.x)*w/d->rect.w)+1;
    int bottom=(int)(((int64_t)visible.y+visible.h-1-d->rect.y)*h/d->rect.h)+1;
    /* Stage the ROI-indexed result completely before writing destination:
     * the source can alias any part of the destination, not just itself. */
    unsigned char *output=scratch;
    if (work.support == 0) {
        for (int sy=y;sy<bottom;++sy)
            memcpy(output+4*((size_t)sy*(size_t)w+(size_t)x),
                source_row(src,d->source_rect,sy)+(size_t)x*4,(size_t)(right-x)*4);
    } else gaussian(src,d,output,&work,(rmgui_rect_t){x,y,right-x,bottom-y});
    rmgui_fb_t blurred={d->source_rect.w,d->source_rect.h,output};
    rmgui__fb_composite(dst,&blurred,(rmgui_rect_t){0,0,blurred.width,blurred.height},
        d->rect,d->clip,d->mask,d->radius,d->shape,d->shape_rect,1,d->tint);
    return 0;
}
