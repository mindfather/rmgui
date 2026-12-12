#include "native_blur.h"
#include "native_effects.h"
#include "target_native_effects.h"
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "native_programs_glsl410_300es.h"
#include "native_programs_glsl330.h"

#define BLUR_SIGMA_MAX 16384.0f
#define BLUR_RESAMPLE 6
enum { BLUR_MAX_LEVELS=12, BLUR_MAX_STAGES=4 };

typedef struct {
    int width,height;
    rmgui_rect_t roi;
} blur_level_t;

typedef struct {
    blur_level_t levels[BLUR_MAX_LEVELS+1];
    rmgui_rect_t gaussian[2*BLUR_MAX_STAGES],output,source;
    float sigma[2];
    int radii[2],pad;
    unsigned level_count,stages,factor;
} blur_plan_t;

typedef struct {
    sg_shader task_shader, short_shader, surface_shader, multi_shader;
    sg_pipeline task_pipeline, short_pipeline, surface_pipelines[3], multi_pipeline;
    sg_buffer corners;
    sg_sampler nearest, linear;
} blur_program_t;

static void blur_rect(float out[4],rmgui_rect_t r)
{
    out[0]=(float)r.x; out[1]=(float)r.y;
    out[2]=(float)r.w; out[3]=(float)r.h;
}

static uint32_t blur_color(rmgui_color_t c)
{
    return c.r|((uint32_t)c.g<<8)|((uint32_t)c.b<<16)|((uint32_t)c.a<<24);
}

static int blur_precise(rmgui_rect_t r)
{
    const int64_t limit=INT64_C(1)<<23;
    return r.w>0 && r.h>0 && r.x>=-limit && r.y>=-limit &&
        (int64_t)r.x+r.w<=limit && (int64_t)r.y+r.h<=limit;
}

static int blur_sigma(float sigma)
{
    return isfinite(sigma) && sigma>=0 && sigma<=BLUR_SIGMA_MAX;
}

static int blur_nonempty(rmgui_rect_t r)
{
    return r.w>0 && r.h>0;
}

static rmgui_native_result_t blur_task_scissored(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui__gpu_slot_id target,int width,int height,
    rmgui__native_pass_kind_t kind,float rows[RMGUI_NATIVE_BLUR_ROWS][4],
    rmgui_rect_t draw_region,rmgui_rect_t read_region)
{
    rmgui__native_writer_t *w=c->writer;
    if (width<=0 || height<=0 || (!w->counting && source==target))
        return RMGUI_NATIVE_INVALID;
    size_t parameter=w->parameter_count,dependency=w->dependency_count;
    float (*out)[4]=NULL;
    rmgui_native_result_t result=rmgui__native_write_parameters(w,RMGUI_NATIVE_BLUR_ROWS,&out);
    if (result!=RMGUI_NATIVE_OK) return result;
    if (out) memcpy(out,rows,RMGUI_NATIVE_BLUR_ROWS*4*sizeof(float));
    rmgui__native_dependency_t d={.kind=RMGUI_NATIVE_DEP_SOURCE,.pass=kind,
        .source=source,.destination=target,
        .source_region=read_region,.output_region=draw_region,.scope=c->scope,.source_epoch=c->epoch,
        .after_run=w->run_count,.parameter=parameter};
    result=rmgui__native_enqueue_dependency(c,&d);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__native_pass_t pass={.kind=kind,.target=target,.region=draw_region,
        .first_dependency=dependency,.dependency_count=1,.scope=c->scope,
        .width=width,.height=height};
    result=rmgui__native_write_pass(w,&pass);
    if (result==RMGUI_NATIVE_OK && !w->counting) {
        c->store->representations[target]=rows[2][0]==RMGUI_NATIVE_BLUR_EXACT ?
            c->store->representations[source] : RMGUI_NATIVE_PREMULTIPLIED_RGBA;
    }
    return result;
}

static rmgui_native_result_t blur_task(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui__gpu_slot_id target,int width,int height,
    rmgui__native_pass_kind_t kind,float rows[RMGUI_NATIVE_BLUR_ROWS][4])
{
    return blur_task_scissored(c,source,target,width,height,kind,rows,
        (rmgui_rect_t){0,0,width,height},
        (rmgui_rect_t){(int)rows[0][0],(int)rows[0][1],(int)rows[0][2],(int)rows[0][3]});
}

rmgui_native_result_t rmgui__native_blur_copy_scissored(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui_rect_t region,rmgui__gpu_slot_id target,
    int width,int height,int exact,rmgui_rect_t draw_region)
{
    if (!blur_precise(region)) return RMGUI_NATIVE_REFUSED;
    float rows[RMGUI_NATIVE_BLUR_ROWS][4]={{0}};
    blur_rect(rows[0],region);
    blur_rect(rows[1],region);
    if (!c->writer->counting) {
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(c->store,source,&view)) return RMGUI_NATIVE_INVALID;
        blur_rect(rows[1],(rmgui_rect_t){0,0,view.width,view.height});
    }
    rows[2][0]=exact ? RMGUI_NATIVE_BLUR_EXACT : RMGUI_NATIVE_BLUR_CONVERT;
    return blur_task_scissored(c,source,target,width,height,RMGUI_NATIVE_PASS_COPY,rows,draw_region,region);
}

rmgui_native_result_t rmgui__native_blur_copy(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui_rect_t region,rmgui__gpu_slot_id target,
    int width,int height,int exact)
{
    return rmgui__native_blur_copy_scissored(c,source,region,target,width,height,exact,
        (rmgui_rect_t){0,0,width,height});
}

/* The residual-variance stage precedes the widest supported stages, so later
 * low-pass stages attenuate earlier RGBA8 rounding errors. Each axis stage
 * has one center and up to four adjacent positive/negative tap pairs. */
unsigned rmgui__native_blur_stage_count(float working_sigma)
{
    if (!(working_sigma>0) || !isfinite(working_sigma) || working_sigma>4) return 0;
    double ratio=working_sigma/(8.0/3.0);
    unsigned stages=(unsigned)ceil(ratio*ratio);
    for (;stages<BLUR_MAX_STAGES;++stages) {
        float sigma=working_sigma/(float)sqrt((double)stages);
        if (ceil(3.0*(double)sigma)<=8) return stages;
    }
    return stages;
}

static int blur_kernel(float rows[RMGUI_NATIVE_BLUR_ROWS][4],float sigma,int radius)
{
    double total=1,variance=(double)sigma*sigma;
    int pairs=(radius+1)/2;
    rows[2][0]=RMGUI_NATIVE_BLUR_GAUSSIAN;
    for (int pair=0;pair<pairs;++pair) {
        double weight=0,moment=0;
        for (int i=1+pair*2;i<=radius && i<=2*(pair+1);++i) {
            double value=exp(-0.5*(double)i*i/variance);
            weight+=value; moment+=i*value;
        }
        rows[3+pair][0]=weight>0 ? (float)(moment/weight) : 0;
        rows[3+pair][1]=(float)weight;
        total+=2*weight;
    }
    rows[2][3]=(float)(1/total);
    for (int pair=0;pair<pairs;++pair) rows[3+pair][1]/=(float)total;
    while (pairs && rows[2+pairs][1]==0) --pairs;
    rows[3][2]=(float)pairs;
    return 1+2*pairs;
}

static unsigned blur_factor(float sigma)
{
    unsigned factor=sigma<=4 ? 1u : sigma<=12 ? 2u : 4u;
    while (sigma/factor>4) factor*=2;
    return factor;
}

static int blur_clamp_index(int i,int extent)
{
    return i<0 ? 0 : i>=extent ? extent-1 : i;
}

/* The masked composite samples nearest after mapping integer device offsets.
 * Leave a guard for rounding when the shader's float products aren't exact. */
static void blur_project_axis(int start,int count,int origin,int span,int extent,int *lo,int *size)
{
    int64_t first=(int64_t)start-origin,last=first+count-1;
    int guard=(int64_t)span*extent>=(INT64_C(1)<<24);
    int lower=blur_clamp_index((int)(first*extent/span)-guard,extent);
    int upper=blur_clamp_index((int)(last*extent/span)+guard,extent);
    *lo=lower; *size=upper-lower+1;
}

static rmgui_rect_t blur_project(rmgui_rect_t visible,rmgui_rect_t dst,rmgui_rect_t src)
{
    rmgui_rect_t output;
    blur_project_axis(visible.x,visible.w,dst.x,dst.w,src.w,&output.x,&output.w);
    blur_project_axis(visible.y,visible.h,dst.y,dst.h,src.h,&output.y,&output.h);
    return output;
}

static void blur_reconstruct_axis(int start,int count,int pad,unsigned factor,int extent,int *lo,int *size)
{
    int64_t divisor=2*(int64_t)factor;
    int first=(int)((2*((int64_t)start+pad)+1-factor)/divisor)-1;
    int last=(int)((2*((int64_t)start+count-1+pad)+1-factor)/divisor)+2;
    first=blur_clamp_index(first,extent);
    last=blur_clamp_index(last,extent);
    *lo=first; *size=last-first+1;
}

static void blur_reduce_axis(int start,int count,int extent,int reduced,int *lo,int *size)
{
    if (extent==reduced) {
        *lo=start; *size=count;
        return;
    }
    /* Texel centers are 2*i+1; the two linear samples are offset by .75,
     * so their combined support is [2*i-1,2*i+2], clamped at odd edges. */
    int first=blur_clamp_index(2*start-1,extent);
    int last=blur_clamp_index(2*(start+count-1)+2,extent);
    *lo=first; *size=last-first+1;
}

static void blur_plan(blur_plan_t *plan,rmgui_rect_t src,rmgui_rect_t output,float sigma)
{
    plan->output=output;
    if (sigma==0) {
        plan->source=(rmgui_rect_t){src.x+output.x,src.y+output.y,output.w,output.h};
        return;
    }
    unsigned factor=plan->factor=blur_factor(sigma),level=0;
    int pad=plan->pad=(int)ceil(3.0*(double)sigma)+2*(int)factor;
    int width=src.w+2*pad,height=src.h+2*pad;
    plan->levels[0].width=width;
    plan->levels[0].height=height;
    /* Ceil extents add only clamped edge texels, never rescale the lattice. */
    for (unsigned reduced=1;reduced<factor;reduced*=2) {
        width=width/2+width%2; height=height/2+height%2;
        ++level;
        plan->levels[level].width=width;
        plan->levels[level].height=height;
    }
    plan->level_count=level;
    /* Reduction contributes (factor^2-1)/4 variance. Reconstruction on
     * even-factor pixel centers contributes (2*factor^2+1)/12. */
    double variance=factor>1 ? (5.0*factor*factor-2.0)/12.0 : 0.0;
    float working=(float)(sqrt((double)sigma*sigma-variance)/factor);
    unsigned stages=plan->stages=rmgui__native_blur_stage_count(working);
    float maximum=nextafterf(8.0f/3.0f,0.0f);
    plan->sigma[0]=stages>1 ? (float)sqrt(fmax(0.0,(double)working*working-
        (stages-1)*(double)maximum*maximum)) : working;
    plan->sigma[1]=maximum;
    plan->radii[0]=(int)ceil(3.0*(double)plan->sigma[0]);
    plan->radii[1]=(int)ceil(3.0*(double)maximum);

    rmgui_rect_t roi,extent={0,0,width,height};
    if (factor==1) roi=(rmgui_rect_t){output.x+pad,output.y+pad,output.w,output.h};
    else {
        blur_reconstruct_axis(output.x,output.w,pad,factor,width,&roi.x,&roi.w);
        blur_reconstruct_axis(output.y,output.h,pad,factor,height,&roi.y,&roi.h);
    }
    for (int vertical=1;vertical>=0;--vertical) {
        for (unsigned stage=stages;stage-- >0;) {
            plan->gaussian[vertical*stages+stage]=roi;
            /* Guard linear addressing around paired taps and texel centers. */
            int radius=plan->radii[stage>0]+2;
            int dx=vertical ? 1 : radius,dy=vertical ? radius : 1;
            roi=rmgui_rect_intersect(extent,
                (rmgui_rect_t){roi.x-dx,roi.y-dy,roi.w+2*dx,roi.h+2*dy});
        }
    }
    plan->levels[level].roi=roi;
    for (;level>0;--level) {
        blur_level_t *prev=&plan->levels[level-1],*next=&plan->levels[level];
        blur_reduce_axis(roi.x,roi.w,prev->width,next->width,&roi.x,&roi.w);
        blur_reduce_axis(roi.y,roi.h,prev->height,next->height,&roi.y,&roi.h);
        prev->roi=roi;
    }
    int x=blur_clamp_index(roi.x-pad,src.w),y=blur_clamp_index(roi.y-pad,src.h);
    plan->source=(rmgui_rect_t){src.x+x,src.y+y,
        blur_clamp_index(roi.x+roi.w-1-pad,src.w)-x+1,
        blur_clamp_index(roi.y+roi.h-1-pad,src.h)-y+1};
}

static rmgui_native_result_t blur_source_as(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui_rect_t region,const blur_plan_t *plan,float sigma,int alpha,
    rmgui__gpu_slot_id *output)
{
    rmgui_rect_t clamp=region;
    if (!c->writer->counting) {
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(c->store,source,&view)) return RMGUI_NATIVE_INVALID;
        if (view.representation==RMGUI_NATIVE_R8 || (int64_t)region.x+region.w>view.width ||
            (int64_t)region.y+region.h>view.height) return RMGUI_NATIVE_REFUSED;
        if (sigma==0) clamp=(rmgui_rect_t){0,0,view.width,view.height};
    }
    float rows[RMGUI_NATIVE_BLUR_ROWS][4]={{0}};
    rmgui_native_result_t result;
    if (sigma==0) {
        result=rmgui__native_effect_target(c,region.w,region.h,output);
        if (result!=RMGUI_NATIVE_OK) return result;
        blur_rect(rows[0],region); blur_rect(rows[1],clamp);
        rows[2][0]=RMGUI_NATIVE_BLUR_EXACT;
        result=blur_task_scissored(c,source,*output,region.w,region.h,
            RMGUI_NATIVE_PASS_COPY,rows,plan->output,plan->source);
        if (result==RMGUI_NATIVE_OK && !c->writer->counting && alpha>=0)
            c->store->representations[*output]=(rmgui_native_alpha_t)alpha;
        return result;
    }
    const blur_level_t *level=plan->levels;
    int pad=plan->pad;
    rmgui__gpu_slot_id current;
    result=rmgui__native_effect_target(c,level->width,level->height,&current);
    if (result!=RMGUI_NATIVE_OK) return result;
    blur_rect(rows[0],(rmgui_rect_t){region.x-pad,region.y-pad,level->width,level->height});
    blur_rect(rows[1],region); rows[2][0]=RMGUI_NATIVE_BLUR_CONVERT;
    rows[2][1]=alpha<0 ? 0 : alpha==RMGUI_NATIVE_STRAIGHT_RGBA ? 1.0f : 2.0f;
    result=blur_task_scissored(c,source,current,level->width,level->height,
        RMGUI_NATIVE_PASS_COPY,rows,level->roi,plan->source);
    if (result!=RMGUI_NATIVE_OK) return result;
    if (!c->writer->counting) {
        ++c->native->pending_stats.blur_chains;
        c->native->pending_stats.dependency_pixels+=(size_t)level->roi.w*(size_t)level->roi.h;
    }
    rows[2][0]=RMGUI_NATIVE_BLUR_REDUCE;
    for (unsigned i=0;i<plan->level_count;++i,++level) {
        const blur_level_t *next=level+1;
        rmgui__gpu_slot_id target;
        result=rmgui__native_effect_target(c,next->width,next->height,&target);
        if (result!=RMGUI_NATIVE_OK) return result;
        blur_rect(rows[0],(rmgui_rect_t){0,0,
            level->width!=next->width ? 2*next->width : level->width,
            level->height!=next->height ? 2*next->height : level->height});
        blur_rect(rows[1],(rmgui_rect_t){0,0,level->width,level->height});
        result=blur_task_scissored(c,current,target,next->width,next->height,
            RMGUI_NATIVE_PASS_DOWNSAMPLE,rows,next->roi,level->roi);
        if (result!=RMGUI_NATIVE_OK) return result;
        rmgui__native_effect_target_release(c,current); current=target;
        if (!c->writer->counting) ++c->native->pending_stats.blur_levels;
    }

    int width=level->width,height=level->height;
    float kernels[2][RMGUI_NATIVE_BLUR_ROWS][4]={{{0}}};
    int taps[2]={0,0};
    for (unsigned broad=0;broad<1u+(plan->stages>1);++broad) {
        blur_rect(kernels[broad][0],(rmgui_rect_t){0,0,width,height});
        memcpy(kernels[broad][1],kernels[broad][0],sizeof kernels[broad][0]);
        if (!c->writer->counting)
            taps[broad]=blur_kernel(kernels[broad],plan->sigma[broad],plan->radii[broad]);
    }
    rmgui_rect_t input=level->roi;
    for (int vertical=0;vertical<2;++vertical) {
        for (unsigned stage=0;stage<plan->stages;++stage) {
            unsigned broad=stage>0;
            float (*kernel)[4]=kernels[broad];
            kernel[2][1]=vertical ? 0 : 1; kernel[2][2]=vertical ? 1 : 0;
            rmgui_rect_t draw=plan->gaussian[vertical*plan->stages+stage];
            /* With no reduction the last vertical filter can crop directly
             * into the requested size. Keep its input clamp on the apron. */
            if (plan->factor==1 && vertical && stage+1==plan->stages) {
                width=region.w; height=region.h;
                blur_rect(kernel[0],(rmgui_rect_t){pad,pad,width,height});
                draw=plan->output;
            }
            rmgui__gpu_slot_id next;
            result=rmgui__native_effect_target(c,width,height,&next);
            if (result!=RMGUI_NATIVE_OK) return result;
            result=blur_task_scissored(c,current,next,width,height,
                vertical ? RMGUI_NATIVE_PASS_BLUR_V : RMGUI_NATIVE_PASS_BLUR_H,kernel,draw,input);
            if (result!=RMGUI_NATIVE_OK) return result;
            rmgui__native_effect_target_release(c,current); current=next;
            input=draw;
            if (!c->writer->counting) {
                c->native->pending_stats.blur_taps+=taps[broad];
                c->native->pending_stats.blur_working_pixels+=(size_t)draw.w*(size_t)draw.h;
            }
        }
    }
    if (plan->factor==1) {
        *output=current;
        return RMGUI_NATIVE_OK;
    }
    result=rmgui__native_effect_target(c,region.w,region.h,output);
    if (result!=RMGUI_NATIVE_OK) return result;
    rows[0][0]=(float)pad/plan->factor;
    rows[0][1]=(float)pad/plan->factor;
    rows[0][2]=(float)region.w/plan->factor;
    rows[0][3]=(float)region.h/plan->factor;
    blur_rect(rows[1],(rmgui_rect_t){0,0,width,height}); rows[2][0]=BLUR_RESAMPLE;
    result=blur_task_scissored(c,current,*output,region.w,region.h,
        RMGUI_NATIVE_PASS_COPY,rows,plan->output,input);
    if (result==RMGUI_NATIVE_OK) rmgui__native_effect_target_release(c,current);
    return result;
}

rmgui_native_result_t rmgui__native_blur_layer_shadow(rmgui__native_context_t *c,
    rmgui_rect_t rect,int radius,int blur,int hollow,rmgui__gpu_slot_id *output,
    rmgui_rect_t *bounds)
{
    if (!output || !bounds || !blur_precise(rect) || blur<0 || blur>16384)
        return RMGUI_NATIVE_REFUSED;
    if (hollow && blur==0) {
        *output=RMGUI_GPU_SLOT_WHITE; *bounds=rect;
        return RMGUI_NATIVE_OK;
    }
    int limit=(rect.w<rect.h ? rect.w : rect.h)/2;
    radius=radius<0 ? 0 : radius>limit ? limit : radius;
    if ((hollow || blur==0) && radius>2048) return RMGUI_NATIVE_REFUSED;
    int margin=3*blur;
    int64_t width=(int64_t)rect.w+2*margin,height=(int64_t)rect.h+2*margin;
    if (width>INT_MAX || height>INT_MAX || (int64_t)rect.x-margin<INT_MIN ||
        (int64_t)rect.y-margin<INT_MIN) return RMGUI_NATIVE_REFUSED;
    *bounds=(rmgui_rect_t){rect.x-margin,rect.y-margin,(int)width,(int)height};
    rmgui__gpu_surface_key_t key={{2,(uint64_t)width,(uint64_t)height,
        (uint64_t)radius,(uint64_t)blur,(uint64_t)!!hollow,0,0}};
    if (!c->writer->counting && rmgui__gpu_store_cached(c->store,&key,output)) {
        ++c->native->pending_stats.layers_reused;
        return RMGUI_NATIVE_OK;
    }
    rmgui_native_result_t result=rmgui__native_effect_target(c,(int)width,(int)height,output);
    if (result!=RMGUI_NATIVE_OK) return result;
    if (!c->writer->counting) rmgui__gpu_store_retain(c->store,*output,&key);
    float rows[RMGUI_NATIVE_BLUR_ROWS][4]={{0}};
    blur_rect(rows[0],(rmgui_rect_t){0,0,(int)width,(int)height});
    memcpy(rows[1],rows[0],sizeof rows[0]);
    rows[2][0]=RMGUI_NATIVE_BLUR_LAYER_SHADOW;
    rows[2][1]=(float)blur; rows[2][2]=hollow ? 1.0f : 0.0f;
    blur_rect(rows[7],(rmgui_rect_t){margin,margin,rect.w,rect.h});
    for (unsigned i=0;i<4;++i) rows[8][i]=(float)radius;
    return blur_task(c,RMGUI_GPU_SLOT_WHITE,*output,(int)width,(int)height,
        RMGUI_NATIVE_PASS_COPY,rows);
}

rmgui_native_result_t rmgui__native_blur_minify_as(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui_rect_t region,int dst_width,int dst_height,
    rmgui_native_alpha_t alpha,rmgui__gpu_slot_id *output,rmgui_rect_t *output_region)
{
    if (!output || !output_region || !blur_precise(region) || dst_width<=0 || dst_height<=0 ||
        (alpha!=RMGUI_NATIVE_STRAIGHT_RGBA && alpha!=RMGUI_NATIVE_PREMULTIPLIED_RGBA))
        return RMGUI_NATIVE_REFUSED;
    if (!c->writer->counting) {
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(c->store,source,&view)) return RMGUI_NATIVE_INVALID;
        if (view.representation==RMGUI_NATIVE_R8 || region.x<0 || region.y<0 ||
            (int64_t)region.x+region.w>view.width || (int64_t)region.y+region.h>view.height)
            return RMGUI_NATIVE_REFUSED;
    }
    int reduce_x=(int64_t)region.w>2*(int64_t)dst_width;
    int reduce_y=(int64_t)region.h>2*(int64_t)dst_height;
    rmgui__gpu_slot_id current=source;
    rmgui_native_result_t result;
    int owned=0;
    for (int axis=reduce_x || reduce_y ? 0 : -1;axis<2;++axis) {
        if ((axis==0 && !reduce_x) || (axis==1 && !reduce_y)) continue;
        int width=axis==0 ? dst_width : region.w;
        int height=axis==1 ? dst_height : region.h;
        rmgui__gpu_slot_id next;
        result=rmgui__native_effect_target(c,width,height,&next);
        if (result!=RMGUI_NATIVE_OK) return result;
        float rows[RMGUI_NATIVE_BLUR_ROWS][4]={{0}};
        blur_rect(rows[0],region); memcpy(rows[1],rows[0],sizeof rows[0]);
        rows[2][0]=axis<0 ? RMGUI_NATIVE_BLUR_CONVERT : RMGUI_NATIVE_BLUR_AREA;
        rows[2][axis<0 ? 1 : 2]=alpha==RMGUI_NATIVE_STRAIGHT_RGBA ? 1.0f : 2.0f;
        if (axis>=0) rows[2][1]=(float)axis;
        result=blur_task(c,current,next,width,height,
            axis<0 ? RMGUI_NATIVE_PASS_COPY : RMGUI_NATIVE_PASS_DOWNSAMPLE,rows);
        if (result!=RMGUI_NATIVE_OK) return result;
        if (owned) rmgui__native_effect_target_release(c,current);
        if (axis>=0 && !c->writer->counting) ++c->native->pending_stats.blur_levels;
        current=next; owned=1;
        region=(rmgui_rect_t){0,0,width,height};
        alpha=RMGUI_NATIVE_PREMULTIPLIED_RGBA;
    }
    *output=current; *output_region=region;
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui__native_blur_minify(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui_rect_t region,int width,int height,
    rmgui__gpu_slot_id *output,rmgui_rect_t *output_region)
{
    rmgui_native_alpha_t alpha=RMGUI_NATIVE_PREMULTIPLIED_RGBA;
    if (!c->writer->counting) {
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(c->store,source,&view)) return RMGUI_NATIVE_INVALID;
        alpha=view.representation;
    }
    return rmgui__native_blur_minify_as(c,source,region,width,height,alpha,output,output_region);
}

static rmgui_native_result_t blur_surface(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui__gpu_slot_id mask,rmgui_rect_t src,
    rmgui_rect_t dst,rmgui_rect_t clip,rmgui_color_t tint,rmgui__native_blend_t blend,
    rmgui__native_sampler_t sampler,rmgui__native_instance_t *instance)
{
    if (blend!=RMGUI_NATIVE_BLEND_REPLACE && blend!=RMGUI_NATIVE_BLEND_OVER &&
        blend!=RMGUI_NATIVE_BLEND_ADD && blend!=RMGUI_NATIVE_BLEND_PREMULTIPLIED)
        return RMGUI_NATIVE_REFUSED;
    if (blend==RMGUI_NATIVE_BLEND_OVER) blend=RMGUI_NATIVE_BLEND_PREMULTIPLIED;
    clip=rmgui_rect_intersect(clip,(rmgui_rect_t){0,0,c->width,c->height});
    rmgui_rect_t visible=rmgui_rect_intersect(dst,clip);
    if ((tint.a==0 && blend!=RMGUI_NATIVE_BLEND_REPLACE) || visible.w<=0 || visible.h<=0)
        return RMGUI_NATIVE_OK;
    if (!blur_precise(src) || !blur_precise(dst) || (!c->writer->counting && source==c->target))
        return RMGUI_NATIVE_REFUSED;
    rmgui__native_writer_t *w=c->writer;
    size_t first=w->instance_count;
    rmgui__native_instance_t *out=NULL;
    rmgui_native_result_t result=rmgui__native_write_instances(w,1,&out);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__native_run_key_t key={.program=RMGUI_NATIVE_PROGRAM_BLUR,.blend=blend,
        .source=source,.mask=mask,.target=c->target,.sampler=sampler,
        .mask_sampler=RMGUI_NATIVE_NEAREST,.alpha=RMGUI_NATIVE_PREMULTIPLIED_RGBA};
    if (instance->flags==RMGUI_NATIVE_SURFACE_DISTANCE_FRAME &&
        blend==RMGUI_NATIVE_BLEND_PREMULTIPLIED && tint.r==0 && tint.g==0 && tint.b==0) {
        key=(rmgui__native_run_key_t){.program=RMGUI_NATIVE_PROGRAM_CHEAP,
            .blend=RMGUI_NATIVE_BLEND_OVER,.target=c->target,
            .source=RMGUI_GPU_SLOT_WHITE,.mask=RMGUI_GPU_SLOT_WHITE,
            .sampler=RMGUI_NATIVE_NEAREST,.mask_sampler=RMGUI_NATIVE_NEAREST,
            .alpha=RMGUI_NATIVE_STRAIGHT_RGBA};
        if (out) {
            rmgui__native_quad_t *q=(void *)out;
            blur_rect(q->rect,visible);
            memcpy(q->clip,instance->p0,sizeof q->clip);
            q->data[0]=instance->p1[0]; q->data[1]=(float)instance->resource;
            q->tint=blur_color(tint); q->flags=RMGUI_NATIVE_QUAD_FRAME_SHADOW;
        }
        return rmgui__native_batch_append(c,&key,first,1,1u<<4);
    }
    if (out) {
        *out=*instance;
        blur_rect(out->rect,dst); blur_rect(out->uv,src); blur_rect(out->clip,clip);
        out->clip[2]+=out->clip[0]; out->clip[3]+=out->clip[1]; out->tint=blur_color(tint);
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(c->store,source,&view)) return RMGUI_NATIVE_INVALID;
        key.alpha=view.representation;
    }
    return rmgui__native_batch_append(c,&key,first,1,1u<<4);
}

rmgui_native_result_t rmgui__native_surface_composite(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui_rect_t src,rmgui_rect_t dst,rmgui_rect_t clip,
    rmgui_color_t tint,rmgui__native_blend_t blend)
{
    rmgui__native_instance_t instance={0};
    return blur_surface(c,source,RMGUI_GPU_SLOT_WHITE,src,dst,clip,tint,blend,
        RMGUI_NATIVE_LINEAR,&instance);
}

static void blur_inverse(const rmgui_layer_transform_t *t,double cosine,double sine,
    double *m00,double *m01,double *m10,double *m11)
{
    double inv_x=floor(4294967296.0/t->scale_x_q16);
    double inv_y=floor(4294967296.0/t->scale_y_q16);
    *m00=floor(cosine*inv_x)/65536.0; *m01=floor(sine*inv_x)/65536.0;
    *m10=-floor(sine*inv_y)/65536.0; *m11=floor(cosine*inv_y)/65536.0;
}

/* Q16 derivatives are integral on integer destination-pixel steps, so the
 * two floored first-center products define every row without a tie epsilon. */
static float blur_origin(double source,double m0,double m1,double dx,double dy)
{
    return (float)(source+(floor(m0*65536.0*(0.5-dx))+
        floor(m1*65536.0*(0.5-dy)))/65536.0);
}

rmgui_native_result_t rmgui__native_surface_affine(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,int width,int height,rmgui_rect_t rect,
    rmgui_rect_t clip,const rmgui_layer_transform_t *t)
{
    if (!t || t->scale_x_q16<=0 || t->scale_y_q16<=0 || width<=0 || height<=0)
        return RMGUI_NATIVE_REFUSED;
    rmgui_rect_t bounds=rmgui_layer_bounds(rect,t,NULL,100);
    rmgui__native_instance_t instance={.flags=RMGUI_NATIVE_SURFACE_AFFINE};
    rmgui_color_t tint={255,255,255,t->opacity};
    if (!c->writer->counting) { /* counting writes no instance */
        if (source==RMGUI_GPU_SLOT_WHITE) {
            const rmgui_draw_stream_t *child=c->stream->resources[c->command->resource].borrowed;
            rmgui_target_basic_args_t args;
            memcpy(&args,child->commands[0].data,sizeof args);
            tint=args.color; tint.a=t->opacity;
            instance.p1[3]=1;
        }
        double cosine=rmgui_motion_sine((int32_t)(((uint32_t)t->rotation_turns_q16+16384u)&65535u))/65536.0;
        double sine=rmgui_motion_sine((int32_t)((uint32_t)t->rotation_turns_q16&65535u))/65536.0;
        double m00,m01,m10,m11;
        blur_inverse(t,cosine,sine,&m00,&m01,&m10,&m11);
        double sx=rect.w*0.5+t->pivot_x_q16/65536.0,sy=rect.h*0.5+t->pivot_y_q16/65536.0;
        double dx=rect.x+sx+t->offset_x_q16/65536.0-bounds.x;
        double dy=rect.y+sy+t->offset_y_q16/65536.0-bounds.y;
        instance.p0[0]=(float)m00; instance.p0[1]=(float)m01;
        instance.p0[2]=blur_origin(sx,m00,m01,dx,dy); instance.p0[3]=1;
        instance.p1[0]=(float)m10; instance.p1[1]=(float)m11;
        instance.p1[2]=blur_origin(sy,m10,m11,dx,dy);
    }
    return blur_surface(c,source,RMGUI_GPU_SLOT_WHITE,(rmgui_rect_t){0,0,width,height},
        bounds,clip,tint,RMGUI_NATIVE_BLEND_PREMULTIPLIED,
        t->filter==RMGUI_LAYER_FILTER_NEAREST ? RMGUI_NATIVE_NEAREST : RMGUI_NATIVE_LINEAR,&instance);
}

rmgui_native_result_t rmgui__native_surface_shadow(rmgui__native_context_t *c,
    rmgui__gpu_slot_id source,rmgui_rect_t local,rmgui_rect_t rect,
    rmgui_rect_t clip,const rmgui_layer_transform_t *t,const rmgui_layer_shadow_t *shadow)
{
    if (!t || !shadow || !blur_precise(local) || !blur_precise(rect) ||
        t->scale_x_q16<=0 || t->scale_y_q16<=0) return RMGUI_NATIVE_REFUSED;
    if (shadow->color.a==0 || t->opacity==0 ||
        (shadow->mode==RMGUI_DRAW_MODE_ADD && shadow->blur_px==0)) return RMGUI_NATIVE_OK;
    if (shadow->radii.top_left!=shadow->radii.top_right ||
        shadow->radii.top_left!=shadow->radii.bottom_right ||
        shadow->radii.top_left!=shadow->radii.bottom_left) return RMGUI_NATIVE_REFUSED;
    double cosine=rmgui_motion_sine((int32_t)(((uint32_t)t->rotation_turns_q16+16384u)&65535u))/65536.0;
    double sine=rmgui_motion_sine((int32_t)((uint32_t)t->rotation_turns_q16&65535u))/65536.0;
    double scale_x=t->scale_x_q16/65536.0,scale_y=t->scale_y_q16/65536.0;
    double m00,m01,m10,m11;
    blur_inverse(t,cosine,sine,&m00,&m01,&m10,&m11);
    double sx=rect.w*0.5+t->pivot_x_q16/65536.0,sy=rect.h*0.5+t->pivot_y_q16/65536.0;
    double dx=rect.x+sx+t->offset_x_q16/65536.0+shadow->offset_x;
    double dy=rect.y+sy+t->offset_y_q16/65536.0+shadow->offset_y;
    double lo_x=HUGE_VAL,lo_y=HUGE_VAL,hi_x=-HUGE_VAL,hi_y=-HUGE_VAL;
    for (unsigned corner=0;corner<4;++corner) {
        double x=local.x+((corner&1u) ? local.w : 0)-sx;
        double y=local.y+((corner&2u) ? local.h : 0)-sy;
        double px=dx+cosine*scale_x*x-sine*scale_y*y;
        double py=dy+sine*scale_x*x+cosine*scale_y*y;
        lo_x=fmin(lo_x,px); hi_x=fmax(hi_x,px);
        lo_y=fmin(lo_y,py); hi_y=fmax(hi_y,py);
    }
    lo_x=floor(lo_x-1); lo_y=floor(lo_y-1); hi_x=ceil(hi_x+1); hi_y=ceil(hi_y+1);
    if (lo_x<-(1<<23) || lo_y<-(1<<23) || hi_x>(1<<23) || hi_y>(1<<23))
        return RMGUI_NATIVE_REFUSED;
    rmgui_rect_t bounds={(int)lo_x,(int)lo_y,(int)(hi_x-lo_x),(int)(hi_y-lo_y)};
    int radius=shadow->radii.top_left,limit=(rect.w<rect.h ? rect.w : rect.h)/2;
    radius=radius<0 ? 0 : radius>limit ? limit : radius;
    if (shadow->mode==RMGUI_DRAW_MODE_ADD && radius>2048) return RMGUI_NATIVE_REFUSED;
    dx-=bounds.x; dy-=bounds.y;
    rmgui__native_instance_t instance={
        .flags=RMGUI_NATIVE_SURFACE_SHADOW,
        .p0={(float)m00,(float)m01,blur_origin(sx,m00,m01,dx,dy),t->opacity/255.0f},
        .p1={(float)m10,(float)m11,blur_origin(sy,m10,m11,dx,dy),0}};
    return blur_surface(c,source,RMGUI_GPU_SLOT_WHITE,local,bounds,clip,shadow->color,
        shadow->mode==RMGUI_DRAW_MODE_ADD ? RMGUI_NATIVE_BLEND_ADD : RMGUI_NATIVE_BLEND_PREMULTIPLIED,
        t->filter==RMGUI_LAYER_FILTER_NEAREST ? RMGUI_NATIVE_NEAREST : RMGUI_NATIVE_LINEAR,&instance);
}

static int blur_payload(const rmgui_draw_stream_t *stream,size_t at,void *out,size_t bytes)
{
    if (at>stream->payload_bytes || bytes>stream->payload_bytes-at) return 0;
    memcpy(out,stream->payload+at,bytes); return 1;
}

static rmgui_native_result_t blur_legacy(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    rmgui_target_array_args_t array;
    memcpy(&array,cmd->data,sizeof array);
    rmgui_target_rounded_args_t a={0};
    int frame=cmd->op==RMGUI_CMD_FRAME_SHADOW;
    if (frame) {
        rmgui_target_shadow_args_t shadow;
        if (!blur_payload(c->stream,array.offset,&shadow,sizeof shadow)) return RMGUI_NATIVE_INVALID;
        a.radii=(rmgui_corner_radii_t){shadow.radius,shadow.radius,shadow.radius,shadow.radius};
        a.value=shadow.blur; a.color=shadow.color;
    } else if (!blur_payload(c->stream,array.offset,&a,sizeof a)) return RMGUI_NATIVE_INVALID;
    if (a.value<0 || a.value>16384 || cmd->flags>(frame ? 0u : 1u)) return RMGUI_NATIVE_REFUSED;
    if (cmd->rect.w<=0 || cmd->rect.h<=0 || a.color.a==0 || (!frame && a.value==0))
        return RMGUI_NATIVE_OK;
    int64_t width=(int64_t)cmd->rect.w+2*a.value,height=(int64_t)cmd->rect.h+2*a.value;
    if (width>INT_MAX || height>INT_MAX || (int64_t)cmd->rect.x-a.value<INT_MIN ||
        (int64_t)cmd->rect.y-a.value<INT_MIN) return RMGUI_NATIVE_REFUSED;
    rmgui_rect_t dst={cmd->rect.x-a.value,cmd->rect.y-a.value,(int)width,(int)height};
    rmgui_rect_t clip=rmgui_rect_intersect(cmd->clip,(rmgui_rect_t){0,0,c->width,c->height});
    if (rmgui_rect_intersect(dst,clip).w<=0 || rmgui_rect_intersect(dst,clip).h<=0) return RMGUI_NATIVE_OK;
    int least=cmd->rect.w<cmd->rect.h ? cmd->rect.w : cmd->rect.h;
    if (frame && a.radii.top_left>2048 && least/2>2048) return RMGUI_NATIVE_REFUSED;
    rmgui__native_instance_t instance={
        .flags=frame ? RMGUI_NATIVE_SURFACE_DISTANCE_FRAME : RMGUI_NATIVE_SURFACE_DISTANCE_GLOW,
        .resource=(uint32_t)a.value};
    blur_rect(instance.p0,cmd->rect);
    int limit=(cmd->rect.w<cmd->rect.h ? cmd->rect.w : cmd->rect.h)/2;
    int radii[4]={a.radii.top_left,a.radii.top_right,a.radii.bottom_right,a.radii.bottom_left};
    for (unsigned i=0;i<4;++i) instance.p1[i]=(float)(radii[i]<0 ? 0 : radii[i]>limit ? limit : radii[i]);
    return blur_surface(c,RMGUI_GPU_SLOT_WHITE,RMGUI_GPU_SLOT_WHITE,(rmgui_rect_t){0,0,1,1},dst,clip,a.color,
        !frame && cmd->flags ? RMGUI_NATIVE_BLEND_ADD : RMGUI_NATIVE_BLEND_PREMULTIPLIED,
        RMGUI_NATIVE_LINEAR,&instance);
}

typedef struct {
    rmgui_target_blit_args_t blit;
    rmgui_target_blur_args_t args;
    rmgui_rect_t visible;
} blur_command_t;

static rmgui_native_result_t blur_command_data(const rmgui__native_context_t *c,blur_command_t *data)
{
    const rmgui_draw_command_t *cmd=c->command;
    rmgui_target_blit_args_t a;
    rmgui_target_blur_args_t args;
    memcpy(&a,cmd->data,sizeof a);
    if (!blur_payload(c->stream,a.extra,&args,sizeof args)) return RMGUI_NATIVE_INVALID;
    if (cmd->flags || !blur_sigma(args.sigma) || args.support!=(uint32_t)ceil(3.0*(double)args.sigma) ||
        args.radius<0 || !blur_precise(a.src)) return RMGUI_NATIVE_REFUSED;
    if (cmd->rect.w<=0 || cmd->rect.h<=0 || a.tint.a==0 || args.mask.w<=0 || args.mask.h<=0)
        return RMGUI_NATIVE_OK;
    if (!blur_precise(cmd->rect) || !blur_precise(args.mask)) return RMGUI_NATIVE_REFUSED;
    int width=c->width,height=c->height;
    if (cmd->op==RMGUI_CMD_IMAGE_BLUR) {
        if (cmd->resource>=c->stream->resource_count) return RMGUI_NATIVE_INVALID;
        const rmgui_draw_resource_t *r=&c->stream->resources[cmd->resource];
        if (r->kind!=RMGUI_RESOURCE_PINNED_RGBA && r->kind!=RMGUI_RESOURCE_SNAPSHOT_RGBA &&
            r->kind!=RMGUI_RESOURCE_CAPTURE_RGBA && r->kind!=RMGUI_RESOURCE_SUBSTREAM)
            return RMGUI_NATIVE_INVALID;
        width=r->width; height=r->height;
    }
    if (a.src.x<0 || a.src.y<0 || (int64_t)a.src.x+a.src.w>width ||
        (int64_t)a.src.y+a.src.h>height) return RMGUI_NATIVE_REFUSED;
    rmgui_rect_t clip=rmgui_rect_intersect(cmd->clip,args.mask);
    if (args.shape_resource!=UINT32_MAX) {
        if (args.shape_resource>=c->stream->resource_count ||
            c->stream->resources[args.shape_resource].kind!=RMGUI_RESOURCE_PINNED_MASK)
            return RMGUI_NATIVE_INVALID;
        const rmgui_draw_resource_t *shape=&c->stream->resources[args.shape_resource];
        if (shape->width<=0 || shape->height<=0 || args.shape_rect.w<=0 || args.shape_rect.h<=0)
            return RMGUI_NATIVE_OK;
        if (!blur_precise(args.shape_rect)) return RMGUI_NATIVE_REFUSED;
        clip=rmgui_rect_intersect(clip,args.shape_rect);
    }
    clip=rmgui_rect_intersect(clip,(rmgui_rect_t){0,0,c->width,c->height});
    *data=(blur_command_t){a,args,rmgui_rect_intersect(cmd->rect,clip)};
    return RMGUI_NATIVE_OK;
}

rmgui_native_result_t rmgui__native_blur_root_roi(const rmgui__native_context_t *c,rmgui_rect_t demand,
    rmgui_rect_t *visible,rmgui_rect_t *source,int *has_instance)
{
    blur_command_t data={0};
    rmgui_native_result_t result=blur_command_data(c,&data);
    if (result!=RMGUI_NATIVE_OK) return result;
    *has_instance=blur_nonempty(data.visible);
    *visible=rmgui_rect_intersect(data.visible,demand);
    *source=(rmgui_rect_t){0};
    if (blur_nonempty(*visible) && (c->command->op==RMGUI_CMD_BACKDROP_BLUR ||
        c->stream->resources[c->command->resource].kind==RMGUI_RESOURCE_CAPTURE_RGBA)) {
        blur_plan_t plan;
        blur_plan(&plan,data.blit.src,blur_project(*visible,c->command->rect,data.blit.src),data.args.sigma);
        *source=plan.source;
    }
    return RMGUI_NATIVE_OK;
}

static rmgui_native_result_t blur_command(rmgui__native_context_t *c)
{
    const rmgui_draw_command_t *cmd=c->command;
    if (cmd->op==RMGUI_CMD_GLOW_ROUNDED || cmd->op==RMGUI_CMD_FRAME_SHADOW) return blur_legacy(c);
    if (cmd->op!=RMGUI_CMD_IMAGE_BLUR && cmd->op!=RMGUI_CMD_BACKDROP_BLUR) return RMGUI_NATIVE_REFUSED;
    blur_command_t data={0};
    rmgui_native_result_t result=blur_command_data(c,&data);
    if (result!=RMGUI_NATIVE_OK || !blur_nonempty(data.visible)) return result;
    rmgui_rect_t visible=rmgui__native_effect_blur_clip(c,data.visible);
    if (!blur_nonempty(visible)) return RMGUI_NATIVE_OK;

    rmgui_target_blit_args_t a=data.blit;
    rmgui_target_blur_args_t args=data.args;
    blur_plan_t plan;
    blur_plan(&plan,a.src,blur_project(visible,cmd->rect,a.src),args.sigma);
    int backdrop=cmd->op==RMGUI_CMD_BACKDROP_BLUR;
    rmgui__gpu_slot_id source=RMGUI_GPU_SLOT_WHITE,output;
    if (backdrop) {
        result=rmgui__native_effect_read(c,plan.source);
        if (result!=RMGUI_NATIVE_OK) return result;
        source=c->target;
    } else if (!c->writer->counting) source=c->resource_map[cmd->resource];
    int straight_child=!backdrop &&
        (c->stream->resources[cmd->resource].kind==RMGUI_RESOURCE_SUBSTREAM ||
         c->stream->resources[cmd->resource].kind==RMGUI_RESOURCE_CAPTURE_RGBA);
    result=blur_source_as(c,source,a.src,&plan,args.sigma,
        backdrop || straight_child ? RMGUI_NATIVE_STRAIGHT_RGBA : -1,&output);
    if (result!=RMGUI_NATIVE_OK) return result;
    rmgui__gpu_slot_id mask=RMGUI_GPU_SLOT_WHITE;
    if (!c->writer->counting && args.shape_resource!=UINT32_MAX) mask=c->resource_map[args.shape_resource];
    rmgui__native_instance_t instance={.flags=RMGUI_NATIVE_SURFACE_MASKED,.resource=(uint32_t)args.radius};
    blur_rect(instance.p0,args.mask); blur_rect(instance.p1,args.shape_rect);
    return blur_surface(c,output,mask,(rmgui_rect_t){0,0,a.src.w,a.src.h},cmd->rect,visible,a.tint,
        RMGUI_NATIVE_BLEND_PREMULTIPLIED,RMGUI_NATIVE_NEAREST,&instance);
}

rmgui_native_result_t rmgui__native_blur_preflight(rmgui__native_context_t *c)
{
    return blur_command(c);
}

rmgui_native_result_t rmgui__native_blur_encode(rmgui__native_context_t *c)
{
    return blur_command(c);
}

static sg_pipeline_desc blur_pipeline(sg_shader shader,unsigned blend,int surface)
{
    sg_pipeline_desc p={.shader=shader,.sample_count=1,.depth.pixel_format=SG_PIXELFORMAT_NONE,
        .primitive_type=SG_PRIMITIVETYPE_TRIANGLE_STRIP,
        .layout={.buffers={[0]={.stride=2*sizeof(float)}},
            .attrs={[0]={.buffer_index=0,.format=SG_VERTEXFORMAT_FLOAT2}}},
        .colors[0]={.pixel_format=SG_PIXELFORMAT_RGBA8,.blend={.enabled=surface && blend!=RMGUI_NATIVE_BLEND_REPLACE,
            .src_factor_rgb=SG_BLENDFACTOR_ONE,
            .dst_factor_rgb=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
            .src_factor_alpha=SG_BLENDFACTOR_ONE,
            .dst_factor_alpha=blend==RMGUI_NATIVE_BLEND_ADD ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA}}};
    if (surface) {
        p.layout.buffers[1]=(sg_vertex_buffer_layout_state){.stride=sizeof(rmgui__native_instance_t),.step_func=SG_VERTEXSTEP_PER_INSTANCE};
        const sg_vertex_format formats[8]={SG_VERTEXFORMAT_FLOAT4,SG_VERTEXFORMAT_FLOAT4,SG_VERTEXFORMAT_FLOAT4,
            SG_VERTEXFORMAT_UBYTE4N,SG_VERTEXFORMAT_UINT,SG_VERTEXFORMAT_FLOAT4,SG_VERTEXFORMAT_FLOAT4,SG_VERTEXFORMAT_UINT2};
        const int offsets[8]={offsetof(rmgui__native_instance_t,rect),offsetof(rmgui__native_instance_t,clip),
            offsetof(rmgui__native_instance_t,uv),offsetof(rmgui__native_instance_t,tint),
            offsetof(rmgui__native_instance_t,flags),offsetof(rmgui__native_instance_t,p0),
            offsetof(rmgui__native_instance_t,p1),offsetof(rmgui__native_instance_t,resource)};
        for (unsigned i=0;i<8;++i)
            p.layout.attrs[i+1]=(sg_vertex_attr_state){.buffer_index=1,.offset=offsets[i],.format=formats[i]};
    }
    return p;
}

rmgui_native_result_t rmgui__native_blur_program_create(rmgui_native_t *g)
{
    blur_program_t *b=calloc(1,sizeof *b);
    if (!b) return RMGUI_NATIVE_BACKEND;
    *rmgui__native_effect_state(g,1)=b;
    const sg_shader_desc *task=rmgui_native410_blur_shader_desc(sg_query_backend());
    const sg_shader_desc *narrow=rmgui_native410_blur_short_shader_desc(sg_query_backend());
    const sg_shader_desc *surface=rmgui_native410_blur_surface_shader_desc(sg_query_backend());
    const sg_shader_desc *multi=rmgui_native410_blur_surface_multi_shader_desc(sg_query_backend());
    if (!task || !narrow || !surface || !multi) return RMGUI_NATIVE_BACKEND;
    sg_shader_desc t=*task,n=*narrow,s=*surface,m=*multi;
    if (sg_query_backend()==SG_BACKEND_GLCORE) {
        t.vertex_func.source=(const char *)rmgui_native410_native_blur_vs_source_glsl330;
        t.fragment_func.source=(const char *)rmgui_native410_native_blur_fs_source_glsl330;
        n.vertex_func.source=t.vertex_func.source;
        n.fragment_func.source=(const char *)rmgui_native410_native_blur_short_fs_source_glsl330;
        s.vertex_func.source=(const char *)rmgui_native410_native_blur_surface_vs_source_glsl330;
        s.fragment_func.source=(const char *)rmgui_native410_native_blur_surface_fs_source_glsl330;
        m.vertex_func.source=(const char *)rmgui_native410_native_blur_surface_vs_source_glsl330;
        m.fragment_func.source=(const char *)rmgui_native410_native_blur_surface_multi_fs_source_glsl330;
    }
    b->task_shader=sg_make_shader(&t); b->surface_shader=sg_make_shader(&s);
    b->multi_shader=sg_make_shader(&m);
    b->short_shader=sg_make_shader(&n);
    static const float corners[]={0,0,1,0,0,1,1,1};
    b->corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    b->nearest=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_NEAREST,.mag_filter=SG_FILTER_NEAREST,
        .wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    b->linear=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_LINEAR,.mag_filter=SG_FILTER_LINEAR,
        .wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    sg_pipeline_desc p=blur_pipeline(b->task_shader,RMGUI_NATIVE_BLEND_REPLACE,0);
    b->task_pipeline=sg_make_pipeline(&p);
    p.shader=b->short_shader;
    b->short_pipeline=sg_make_pipeline(&p);
    static const unsigned blends[3]={RMGUI_NATIVE_BLEND_REPLACE,RMGUI_NATIVE_BLEND_ADD,RMGUI_NATIVE_BLEND_PREMULTIPLIED};
    for (unsigned i=0;i<3;++i) {
        p=blur_pipeline(b->surface_shader,blends[i],1); b->surface_pipelines[i]=sg_make_pipeline(&p);
        if (sg_query_pipeline_state(b->surface_pipelines[i])!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    }
    /* Multi-source runs are premultiplied-over layer and shadow composites. */
    p=blur_pipeline(b->multi_shader,RMGUI_NATIVE_BLEND_PREMULTIPLIED,1);
    b->multi_pipeline=sg_make_pipeline(&p);
    if (sg_query_pipeline_state(b->multi_pipeline)!=SG_RESOURCESTATE_VALID) return RMGUI_NATIVE_BACKEND;
    return sg_query_pipeline_state(b->task_pipeline)==SG_RESOURCESTATE_VALID &&
        sg_query_pipeline_state(b->short_pipeline)==SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(b->corners)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(b->nearest)==SG_RESOURCESTATE_VALID &&
        sg_query_sampler_state(b->linear)==SG_RESOURCESTATE_VALID ? RMGUI_NATIVE_OK : RMGUI_NATIVE_BACKEND;
}

void rmgui__native_blur_program_release(rmgui_native_t *g)
{
    void **state=rmgui__native_effect_state(g,1);
    blur_program_t *b=*state;
    if (!b) return;
    for (unsigned i=0;i<3;++i) if (b->surface_pipelines[i].id) sg_destroy_pipeline(b->surface_pipelines[i]);
    if (b->multi_pipeline.id) sg_destroy_pipeline(b->multi_pipeline);
    if (b->task_pipeline.id) sg_destroy_pipeline(b->task_pipeline);
    if (b->short_pipeline.id) sg_destroy_pipeline(b->short_pipeline);
    if (b->short_shader.id) sg_destroy_shader(b->short_shader);
    if (b->task_shader.id) sg_destroy_shader(b->task_shader);
    if (b->surface_shader.id) sg_destroy_shader(b->surface_shader);
    if (b->multi_shader.id) sg_destroy_shader(b->multi_shader);
    if (b->corners.id) sg_destroy_buffer(b->corners);
    if (b->nearest.id) sg_destroy_sampler(b->nearest);
    if (b->linear.id) sg_destroy_sampler(b->linear);
    free(b); *state=NULL;
}

static void blur_draw_task(rmgui_native_t *g,const rmgui__native_pass_t *pass,
    rmgui__gpu_slot_id source,float rows[RMGUI_NATIVE_BLUR_ROWS][4])
{
    blur_program_t *b=*rmgui__native_effect_state(g,1);
    rmgui__gpu_store_view_t view;
    if (!rmgui__gpu_store_view(g->store,source,&view)) return;
    float vertex[4]={(float)pass->width,(float)pass->height,sg_query_features().origin_top_left ? -1.0f : 1.0f,0};
    float fragment[44]={(float)view.allocated_width,(float)view.allocated_height,
        (float)view.width,(float)view.height,
        view.v_up ? 1.0f : 0.0f,view.representation==RMGUI_NATIVE_STRAIGHT_RGBA ? 1.0f : 0.0f,
        (float)pass->width,(float)pass->height};
    memcpy(fragment+8,rows,RMGUI_NATIVE_BLUR_ROWS*4*sizeof(float));
    int narrow=rows[2][0]==RMGUI_NATIVE_BLUR_GAUSSIAN && rows[3][2]<4;
    sg_apply_pipeline(narrow ? b->short_pipeline : b->task_pipeline);
    sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
    sg_apply_uniforms(1,&(sg_range){fragment,sizeof fragment});
    sg_bindings bindings={.vertex_buffers={b->corners},.views={[0]=view.view},
        .samplers={[0]=rows[2][0]==RMGUI_NATIVE_BLUR_EXACT || rows[2][0]==RMGUI_NATIVE_BLUR_CONVERT ? b->nearest : b->linear}};
    sg_apply_bindings(&bindings); sg_draw(0,4,1);
    ++g->pending_stats.pipeline_changes; ++g->pending_stats.binding_changes; ++g->pending_stats.draws;
}

void rmgui__native_blur_program_draw(rmgui_native_t *g,const rmgui__native_pass_t *pass)
{
    const rmgui__native_dependency_t *d=&g->writer.dependencies[pass->first_dependency];
    float rows[RMGUI_NATIVE_BLUR_ROWS][4];
    memcpy(rows,g->writer.parameters+d->parameter,sizeof rows);
    blur_draw_task(g,pass,d->source,rows);
}

void rmgui__native_blur_copy_draw(rmgui_native_t *g,const rmgui__native_pass_t *pass,
    rmgui__gpu_slot_id source,rmgui_rect_t src,int exact)
{
    rmgui__gpu_store_view_t view;
    if (!rmgui__gpu_store_view(g->store,source,&view)) return;
    float rows[RMGUI_NATIVE_BLUR_ROWS][4]={{0}};
    blur_rect(rows[0],src); blur_rect(rows[1],(rmgui_rect_t){0,0,view.width,view.height});
    rows[2][0]=exact ? RMGUI_NATIVE_BLUR_EXACT : RMGUI_NATIVE_BLUR_CONVERT;
    blur_draw_task(g,pass,source,rows);
}

void rmgui__native_blur_program_draw_run(rmgui_native_t *g,const rmgui__native_pass_t *pass,
    const rmgui__native_run_t *run)
{
    blur_program_t *b=*rmgui__native_effect_state(g,1);
    rmgui__gpu_store_view_t source,mask;
    if (!rmgui__gpu_store_view(g->store,run->key.source,&source) ||
        !rmgui__gpu_store_view(g->store,run->key.mask,&mask)) return;
    float vertex[4]={(float)pass->width,(float)pass->height,sg_query_features().origin_top_left ? -1.0f : 1.0f,0};
    float fragment[12]={(float)source.allocated_width,(float)source.allocated_height,
        (float)source.width,(float)source.height,
        (float)mask.allocated_width,(float)mask.allocated_height,(float)mask.width,(float)mask.height,
        source.v_up ? 1.0f : 0.0f,mask.v_up ? 1.0f : 0.0f,
        source.representation==RMGUI_NATIVE_STRAIGHT_RGBA ? 1.0f : 0.0f,
        (run->key.mask==RMGUI_GPU_SLOT_WHITE ? 1.0f : 2.0f)*(run->key.sampler==RMGUI_NATIVE_NEAREST ? -1.0f : 1.0f)};
    unsigned pipeline=run->key.blend==RMGUI_NATIVE_BLEND_REPLACE ? 0u : run->key.blend==RMGUI_NATIVE_BLEND_ADD ? 1u : 2u;
    int multi=run->source_count>1;
    sg_apply_pipeline(multi ? b->multi_pipeline : b->surface_pipelines[pipeline]);
    sg_apply_uniforms(0,&(sg_range){vertex,sizeof vertex});
    sg_bindings bindings={.vertex_buffers={b->corners,g->instance_buffer},
        .vertex_buffer_offsets[1]=run->instance_offset,
        .views={[0]=source.view,[1]=mask.view},
        .samplers={[0]=run->key.sampler==RMGUI_NATIVE_NEAREST ? b->nearest : b->linear,[1]=b->nearest}};
    if (!multi) {
        sg_apply_uniforms(1,&(sg_range){fragment,sizeof fragment});
    } else {
        /* Only the multi-source program declares views 2..: they carry run
         * sources 1.., unused slots repeat source 0. Each source has its own
         * extent and settings row; the mask row and the shared settings
         * (mask orientation, mask and sampler mode) keep their places. */
        float multi_fragment[4+4+8*4+8*4]={0};
        memcpy(multi_fragment,fragment+4,8*sizeof(float));
        for (unsigned i=0;i<RMGUI_NATIVE_SURFACE_SOURCES;++i) {
            rmgui__gpu_store_view_t other=source;
            if (i<run->source_count && !rmgui__gpu_store_view(g->store,run->sources[i],&other)) return;
            if (i) bindings.views[1+i]=other.view;
            float *extent=multi_fragment+8+i*4,*settings=multi_fragment+8+32+i*4;
            extent[0]=(float)other.allocated_width; extent[1]=(float)other.allocated_height;
            extent[2]=(float)other.width; extent[3]=(float)other.height;
            settings[0]=other.v_up ? 1.0f : 0.0f;
            settings[2]=other.representation==RMGUI_NATIVE_STRAIGHT_RGBA ? 1.0f : 0.0f;
        }
        sg_apply_uniforms(1,&(sg_range){multi_fragment,sizeof multi_fragment});
    }
    sg_apply_bindings(&bindings); sg_draw(0,4,(int)run->count);
    ++g->pending_stats.pipeline_changes; ++g->pending_stats.binding_changes; ++g->pending_stats.draws;
}
