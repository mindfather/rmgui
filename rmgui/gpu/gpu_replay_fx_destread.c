#include "gpu_replay_fx_destread.h"
#include "gpu_replay_fx_destread_shader.h"
#include <string.h>

static rmgui_rect_t full(int w, int h) { return (rmgui_rect_t){0, 0, w, h}; }
static int scissor(rmgui_rect_t r)
{
    if (r.w <= 0 || r.h <= 0) return 0;
    sg_apply_scissor_rect(r.x, r.y, r.w, r.h, true);
    return 1;
}
static int surface_create(rmgui__destread_surface_t *s, int w, int h)
{
    s->width = w; s->height = h;
    s->image = sg_make_image(&(sg_image_desc){.width=w, .height=h,
        .pixel_format=SG_PIXELFORMAT_RGBA8, .usage.color_attachment=true});
    if (sg_query_image_state(s->image) != SG_RESOURCESTATE_VALID) return 0;
    s->view = sg_make_view(&(sg_view_desc){.texture.image=s->image});
    s->attachment = sg_make_view(&(sg_view_desc){.color_attachment.image=s->image});
    return sg_query_view_state(s->view) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(s->attachment) == SG_RESOURCESTATE_VALID;
}
static void surface_release(rmgui__destread_surface_t *s)
{
    if (s->view.id) sg_destroy_view(s->view);
    if (s->attachment.id) sg_destroy_view(s->attachment);
    if (s->image.id) sg_destroy_image(s->image);
    memset(s, 0, sizeof *s);
}
static void draw(rmgui__destread_t *s, sg_pipeline pipeline,
    const dest_params_t *p, sg_view source, sg_view destination)
{
    sg_apply_pipeline(pipeline);
    sg_apply_bindings(&(sg_bindings){.views={source, destination}, .samplers={s->sampler}});
    sg_apply_uniforms(UB_dest_params, &SG_RANGE(*p));
    sg_draw(0, 3, 1);
}
static void copy(rmgui__destread_t *s, sg_view src, int source_width,
    int source_height, int source_physical_height, int target_width,
    int target_height, int x, int y)
{
    dest_params_t p = {.extent={(float)target_width,(float)target_height,
        (float)source_width,(float)source_height}, .region={(float)x,(float)y,0,0},
        .control={1,(float)source_physical_height,0,0}};
    sg_apply_viewport(0,0,target_width,target_height,true);
    sg_apply_scissor_rect(0,0,target_width,target_height,true);
    draw(s,s->replace,&p,src,src);
    ++s->copies;
}
static void root_pass(rmgui__destread_t *s, sg_load_action load)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=s->root[s->current].attachment,
        .action.colors[0]={.load_action=load,.store_action=SG_STOREACTION_STORE,
            .clear_value={0,0,0,0}}});
    sg_apply_viewport(0,0,s->root[0].width,s->root[0].height,true);
    s->active=1; ++s->passes;
}
rmgui_replay_result_t rmgui__destread_create(rmgui__destread_t *s,
    int w, int h, rmgui__destread_surface_t *slots, size_t count, int cw, int ch)
{
    if (!s || w<=0 || h<=0 || (count && (!slots || cw<=0 || ch<=0)))
        return RMGUI_REPLAY_ARGS;
    if (!sg_isvalid() || sg_query_pass_state()!=SG_PASSSTATE_NONE) return RMGUI_REPLAY_STATE;
    if (count>SIZE_MAX/sizeof *slots || count>(size_t)sg_query_desc().image_pool_size)
        return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    const sg_shader_desc *shader=destread_shader_desc(sg_query_backend());
    if (!shader) return RMGUI_REPLAY_BACKEND;
    sg_limits limits=sg_query_limits();
    if (w>limits.max_image_size_2d || h>limits.max_image_size_2d ||
        cw>limits.max_image_size_2d || ch>limits.max_image_size_2d)
        return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    s->width=w; s->height=h;
    s->captures=slots; s->capture_capacity=count;
    if (count) memset(slots,0,count*sizeof *slots);
    s->shader=sg_make_shader(shader);
    s->sampler=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_NEAREST,
        .mag_filter=SG_FILTER_NEAREST,.wrap_u=SG_WRAP_CLAMP_TO_EDGE,.wrap_v=SG_WRAP_CLAMP_TO_EDGE});
    sg_pipeline_desc p={.shader=s->shader,.primitive_type=SG_PRIMITIVETYPE_TRIANGLES,
        .colors[0].pixel_format=SG_PIXELFORMAT_RGBA8,.depth.pixel_format=SG_PIXELFORMAT_NONE,
        .sample_count=1};
    s->replace=sg_make_pipeline(&p);
    p.colors[0].write_mask=SG_COLORMASK_RGB;
    p.colors[0].blend=(sg_blend_state){.enabled=true,
        .src_factor_rgb=SG_BLENDFACTOR_ONE_MINUS_DST_COLOR,.dst_factor_rgb=SG_BLENDFACTOR_ZERO,
        .src_factor_alpha=SG_BLENDFACTOR_ZERO,.dst_factor_alpha=SG_BLENDFACTOR_ONE};
    s->invert=sg_make_pipeline(&p);
    p.colors[0].write_mask=SG_COLORMASK_RGBA;
    p.colors[0].blend=(sg_blend_state){.enabled=true,
        .src_factor_rgb=SG_BLENDFACTOR_SRC_ALPHA,.dst_factor_rgb=SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
        .src_factor_alpha=SG_BLENDFACTOR_ONE,.dst_factor_alpha=SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA};
    s->straight=sg_make_pipeline(&p);
    p.colors[0].blend.src_factor_rgb=SG_BLENDFACTOR_ONE;
    s->premultiplied=sg_make_pipeline(&p);
    p.colors[0].blend.dst_factor_rgb=SG_BLENDFACTOR_ONE;
    p.colors[0].blend.dst_factor_alpha=SG_BLENDFACTOR_ONE;
    s->additive=sg_make_pipeline(&p);
    if (sg_query_shader_state(s->shader)!=SG_RESOURCESTATE_VALID ||
        sg_query_sampler_state(s->sampler)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(s->replace)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(s->invert)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(s->straight)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(s->premultiplied)!=SG_RESOURCESTATE_VALID ||
        sg_query_pipeline_state(s->additive)!=SG_RESOURCESTATE_VALID)
        return RMGUI_REPLAY_BACKEND;
    for (unsigned i=0;i<2;++i) if (!surface_create(&s->root[i],w,h)) return RMGUI_REPLAY_BACKEND;
    for (size_t i=0;i<count;++i) if (!surface_create(&slots[i],cw,ch)) return RMGUI_REPLAY_BACKEND;
    return RMGUI_REPLAY_OK;
}
rmgui_replay_result_t rmgui__destread_grow(rmgui__destread_t *s, int w, int h)
{
    if (!s || w<1 || h<1) return RMGUI_REPLAY_ARGS;
    if (!sg_isvalid() || sg_query_pass_state()!=SG_PASSSTATE_NONE || s->active)
        return RMGUI_REPLAY_STATE;
    if (w<s->root[0].width) w=s->root[0].width;
    if (h<s->root[0].height) h=s->root[0].height;
    if (w==s->root[0].width && h==s->root[0].height) return RMGUI_REPLAY_OK;
    int limit=sg_query_limits().max_image_size_2d;
    if (w>limit || h>limit) return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    rmgui__destread_surface_t roots[2]={0};
    if (!surface_create(&roots[0],w,h) || !surface_create(&roots[1],w,h)) {
        for (unsigned i=0;i<2;++i) surface_release(&roots[i]);
        return RMGUI_REPLAY_BACKEND;
    }
    for (unsigned i=0;i<2;++i) {
        surface_release(&s->root[i]);
        s->root[i]=roots[i];
    }
    return RMGUI_REPLAY_OK;
}
void rmgui__destread_release(rmgui__destread_t *s)
{
    if (!s) return;
    sg_pipeline pipelines[]={s->replace,s->invert,s->straight,s->premultiplied,s->additive};
    for (size_t i=0;i<sizeof pipelines/sizeof pipelines[0];++i)
        if (pipelines[i].id) sg_destroy_pipeline(pipelines[i]);
    if (s->shader.id) sg_destroy_shader(s->shader);
    if (s->sampler.id) sg_destroy_sampler(s->sampler);
    for (unsigned i=0;i<2;++i) surface_release(&s->root[i]);
    for (size_t i=0;i<s->capture_capacity;++i) surface_release(&s->captures[i]);
    memset(s,0,sizeof *s);
}
rmgui_replay_result_t rmgui__destread_begin(rmgui__destread_t *s, sg_view initial_view, int transparent)
{
    return rmgui__destread_begin_extent(s,initial_view,transparent,
        s->root[0].width,s->root[0].height,1);
}
rmgui_replay_result_t rmgui__destread_begin_extent(rmgui__destread_t *s,
    sg_view initial_view,int transparent,int width,int height,int v_up)
{
    if (!s || s->active) return RMGUI_REPLAY_STATE;
    if (width<=0 || height<=0 || width>s->root[0].width || height>s->root[0].height)
        return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    if (!initial_view.id && !transparent) return RMGUI_REPLAY_REFUSED;
    sg_image initial=sg_query_view_desc(initial_view).texture.image;
    if (initial_view.id) {
        sg_image_desc d=sg_query_image_desc(initial);
        if (sg_query_image_state(initial)!=SG_RESOURCESTATE_VALID ||
            d.width!=width || d.height!=height ||
            d.pixel_format!=SG_PIXELFORMAT_RGBA8 || d.sample_count!=1 ||
            initial.id==s->root[0].image.id || initial.id==s->root[1].image.id)
            return RMGUI_REPLAY_ARGS;
        if (sg_query_view_state(initial_view)!=SG_RESOURCESTATE_VALID) return RMGUI_REPLAY_BACKEND;
    }
    s->current=0; s->passes=0; s->copies=0;
    s->width=width; s->height=height;
    root_pass(s,SG_LOADACTION_CLEAR);
    if (initial.id) copy(s,initial_view,width,height,v_up?height:0,
        s->root[0].width,s->root[0].height,0,0);
    return RMGUI_REPLAY_OK;
}
void rmgui__destread_invert(rmgui__destread_t *s,int w,int h,
    rmgui_rect_t rect,rmgui_rect_t clip,rmgui_rect_t damage)
{
    rmgui_rect_t r=rmgui_rect_intersect(rmgui_rect_intersect(rect,clip),
        rmgui_rect_intersect(full(w,h),damage));
    if (!scissor(r)) return;
    dest_params_t p={.tint={1,1,1,1}};
    sg_apply_viewport(0,0,w,h,true);
    /* A nonattached binding is required even when the solid branch does not sample. */
    sg_view view=s->root[s->current^1u].view;
    draw(s,s->invert,&p,view,view);
}
rmgui_replay_result_t rmgui__destread_capture(rmgui__destread_t *s,size_t slot,rmgui_rect_t src)
{
    if (!s || !s->active) return RMGUI_REPLAY_STATE;
    if (slot>=s->capture_capacity || src.w<=0 || src.h<=0 ||
        src.w>s->captures[slot].width || src.h>s->captures[slot].height)
        return RMGUI_REPLAY_STORAGE_EXHAUSTED;
    sg_end_pass(); s->active=0;
    rmgui__destread_surface_t *t=&s->captures[slot],*root=&s->root[s->current];
    rmgui__destread_copy_into(s,root,s->width,s->height,t,src);
    root_pass(s,SG_LOADACTION_LOAD);
    return RMGUI_REPLAY_OK;
}
void rmgui__destread_end(rmgui__destread_t *s)
{
    if (s->active) { sg_end_pass(); s->active=0; }
}
void rmgui__destread_consume(rmgui__destread_t *s,rmgui_rect_t damage)
{
    rmgui__destread_surface_t *root=&s->root[s->current];
    rmgui_rect_t r=rmgui_rect_intersect(damage,full(s->width,s->height));
    if (!scissor(r)) return;
    dest_params_t p={.extent={(float)s->width,(float)s->height,
        (float)s->width,(float)s->height},.control={1,(float)root->height,0,0}};
    sg_apply_viewport(0,0,s->width,s->height,true);
    draw(s,s->replace,&p,root->view,root->view);
}
sg_view rmgui__destread_exact_begin(rmgui__destread_t *s)
{
    sg_view previous=s->root[s->current].view;
    sg_end_pass(); s->active=0; s->current^=1u;
    root_pass(s,SG_LOADACTION_DONTCARE);
    copy(s,previous,s->root[0].width,s->root[0].height,s->root[0].height,
        s->root[0].width,s->root[0].height,0,0);
    return previous;
}
void rmgui__destread_solid(rmgui__destread_t *s,int w,int h,rmgui_rect_t rect,
    rmgui_rect_t clip,rmgui_color_t color,unsigned blend)
{
    rmgui_rect_t r=rmgui_rect_intersect(rmgui_rect_intersect(rect,clip),full(w,h));
    if (!scissor(r)) return;
    sg_pipeline pipelines[]={s->replace,s->straight,s->premultiplied,s->additive};
    dest_params_t p={.tint={color.r/255.0f,color.g/255.0f,color.b/255.0f,color.a/255.0f}};
    sg_apply_viewport(0,0,w,h,true);
    sg_view view=s->root[s->current^1u].view;
    draw(s,pipelines[blend],&p,view,view);
}
void rmgui__destread_exact(rmgui__destread_t *s,sg_view source,rmgui_rect_t bounds,unsigned mode)
{
    rmgui_rect_t r=rmgui_rect_intersect(bounds,full(s->root[0].width,s->root[0].height));
    if (r.w<=0 || r.h<=0) return;
    sg_view snapshot=rmgui__destread_exact_begin(s);
    (void)scissor(r);
    dest_params_t p={.control={(float)(mode+1),0,0,0}};
    draw(s,s->replace,&p,source,snapshot);
}
void rmgui__destread_texture(rmgui__destread_t *s,sg_view source,rmgui_rect_t bounds,unsigned mode)
{
    int w=s->root[0].width,h=s->root[0].height;
    if (!scissor(rmgui_rect_intersect(bounds,full(w,h)))) return;
    sg_pipeline pipelines[]={s->replace,s->straight,s->premultiplied,s->additive};
    dest_params_t p={.extent={(float)w,(float)h,(float)w,(float)h},
        .control={1,(float)h,0,0}};
    draw(s,pipelines[mode],&p,source,source);
}
void rmgui__destread_copy_into(rmgui__destread_t *s,
    const rmgui__destread_surface_t *from,int w,int h,
    const rmgui__destread_surface_t *to,rmgui_rect_t src)
{
    if (src.x>w) src.x=w;
    if (src.x < -src.w) src.x=-src.w;
    if (src.y>h) src.y=h;
    if (src.y < -src.h) src.y=-src.h;
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=to->attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,
            .store_action=SG_STOREACTION_STORE,.clear_value={0,0,0,0}}});
    ++s->passes;
    dest_params_t p={.extent={(float)to->width,(float)to->height,(float)w,(float)h},
        .region={(float)src.x,(float)src.y,0,0},.control={1,(float)from->height,0,0}};
    sg_apply_viewport(0,0,to->width,to->height,true);
    sg_apply_scissor_rect(0,0,src.w,src.h,true);
    draw(s,s->replace,&p,from->view,from->view); ++s->copies;
    sg_end_pass();
}
