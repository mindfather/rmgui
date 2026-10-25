#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#include "../rmgui/gpu/gpu_replay_internal.h"
#include "../rmgui/gpu/target_layer.h"
#include "gpu_replay_tolerances.h"
#ifdef __EMSCRIPTEN__
#include <emscripten/html5.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern const replay_op_hooks_t rmgui__replay_layer_shadow_hooks;
#ifdef RMGUI_LAYER_SHADOW_STANDALONE
const replay_op_hooks_t *const rmgui__replay_op_table[RMGUI_CMD_COUNT]={
    [RMGUI_CMD_REPLACE]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_RECT]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_LAYER_SHADOW]=&rmgui__replay_layer_shadow_hooks
};
const char *const rmgui__replay_op_names[RMGUI_CMD_COUNT]={
    [RMGUI_CMD_REPLACE]="REPLACE",[RMGUI_CMD_RECT]="RECT",
    [RMGUI_CMD_LAYER_SHADOW]="LAYER_SHADOW"
};
#endif

#define W 96
#define H 88
#define BYTES (W*H*4)
static unsigned errors, allocation_errors, cpu_raster_calls;
static int allocation_guard;
#ifdef RMGUI_LAYER_SHADOW_WRAP_ALLOC
void *__real_malloc(size_t);
void *__real_calloc(size_t,size_t);
void *__real_realloc(void *,size_t);
void __real_free(void *);
void *__wrap_malloc(size_t n) { if (allocation_guard) ++allocation_errors; return __real_malloc(n); }
void *__wrap_calloc(size_t n,size_t s) { if (allocation_guard) ++allocation_errors; return __real_calloc(n,s); }
void *__wrap_realloc(void *p,size_t n) { if (allocation_guard) ++allocation_errors; return __real_realloc(p,n); }
void __wrap_free(void *p) { if (allocation_guard) ++allocation_errors; __real_free(p); }
rmgui_target_status_t __real_rmgui_target_submit(rmgui_draw_stream_t *,rmgui_fb_t *,void *,size_t);
rmgui_target_status_t __wrap_rmgui_target_submit(rmgui_draw_stream_t *s,rmgui_fb_t *d,void *p,size_t n)
{
    if (allocation_guard) ++cpu_raster_calls;
    return __real_rmgui_target_submit(s,d,p,n);
}
int __real_rmgui_layer_composite(rmgui_layer_t *,rmgui_fb_t *,const rmgui_fb_t *,
    rmgui_rect_t,rmgui_rect_t,const rmgui_layer_transform_t *,const rmgui_layer_shadow_t *);
int __wrap_rmgui_layer_composite(rmgui_layer_t *l,rmgui_fb_t *d,const rmgui_fb_t *s,
    rmgui_rect_t r,rmgui_rect_t c,const rmgui_layer_transform_t *t,const rmgui_layer_shadow_t *h)
{
    if (allocation_guard && d != NULL && d->pixels != NULL && t != NULL && t->opacity != 0)
        ++cpu_raster_calls;
    return __real_rmgui_layer_composite(l,d,s,r,c,t,h);
}
#endif
static void check(const char *name, int pass)
{
    printf("%s %s\n",pass ? "PASS" : "FAIL",name);
    if (!pass) ++errors;
}
static void logger(const char *tag,uint32_t level,uint32_t item,const char *message,
    uint32_t line,const char *file,void *user)
{
    (void)item; (void)line; (void)file; (void)user;
    if (level<=1) { ++errors; fprintf(stderr,"%s %s\n",tag,message ? message : ""); }
}
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display=EGL_NO_DISPLAY;
static EGLContext context=EGL_NO_CONTEXT;
static EGLSurface surface=EGL_NO_SURFACE;
#endif
static int open_context(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes a;
    emscripten_webgl_init_context_attributes(&a);
    a.majorVersion=2; a.minorVersion=0; a.alpha=EM_TRUE;
    a.depth=EM_FALSE; a.stencil=EM_FALSE; a.antialias=EM_FALSE;
    context=emscripten_webgl_create_context("#canvas",&a);
    if (context<=0 || emscripten_webgl_make_context_current(context)!=EMSCRIPTEN_RESULT_SUCCESS) return 0;
#else
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_display=
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (get_display) display=get_display(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL);
    EGLint major,minor,count;
    EGLConfig config;
    const EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,
#ifdef SOKOL_GLES3
        EGL_OPENGL_ES3_BIT,
#else
        EGL_OPENGL_BIT,
#endif
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    const EGLint pbuffer[]={EGL_WIDTH,W,EGL_HEIGHT,H,EGL_NONE};
#ifdef SOKOL_GLES3
    const EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    EGLenum api=EGL_OPENGL_ES_API;
#else
    const EGLint version[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    EGLenum api=EGL_OPENGL_API;
#endif
    if (display==EGL_NO_DISPLAY || !eglInitialize(display,&major,&minor) || !eglBindAPI(api) ||
        !eglChooseConfig(display,attrs,&config,1,&count) || count!=1) return 0;
    context=eglCreateContext(display,config,EGL_NO_CONTEXT,version);
    surface=eglCreatePbufferSurface(display,config,pbuffer);
    if (context==EGL_NO_CONTEXT || surface==EGL_NO_SURFACE ||
        !eglMakeCurrent(display,surface,surface,context)) return 0;
#endif
    printf("GL version=%s\nGL renderer=%s\n",
        (const char *)glGetString(GL_VERSION),(const char *)glGetString(GL_RENDERER));
    return 1;
}
static void close_context(void)
{
#ifdef __EMSCRIPTEN__
    emscripten_webgl_destroy_context(context);
#else
    (void)eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    (void)eglDestroySurface(display,surface);
    (void)eglDestroyContext(display,context);
    (void)eglTerminate(display);
#endif
}
typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_command_t commands[16];
    rmgui_draw_resource_t resources[4];
    _Alignas(16) unsigned char payload[1024];
} recording_t;
static rmgui_target_t recording(recording_t *r,int w,int h)
{
    memset(r,0,sizeof *r);
    r->stream=(rmgui_draw_stream_t){.commands=r->commands,.command_capacity=16,
        .resources=r->resources,.resource_capacity=4,.payload=r->payload,.payload_capacity=1024};
    return rmgui_target_record(&r->stream,w,h);
}
static const rmgui_rect_t rect={25,23,40,32}, clip={26,20,55,52};
static const rmgui_color_t background={27,49,73,255}, accent={193,87,39,139};
static const rmgui_rect_t foreground={31,27,25,23};
static void child_paint(rmgui_target_t *t,int alternate)
{
    rmgui_draw_fill_rect_to(t,(rmgui_rect_t){0,0,40,32},
        alternate ? (rmgui_color_t){38,211,53,177} : (rmgui_color_t){211,43,139,177});
    rmgui_draw_fill_rect_to(t,(rmgui_rect_t){4,5,14,18},(rmgui_color_t){19,139,241,101});
    rmgui_draw_fill_rect_to(t,(rmgui_rect_t){24,7,11,19},(rmgui_color_t){231,211,67,239});
}
static int make_stream(recording_t *root,recording_t *child,
    const rmgui_layer_transform_t *t,const rmgui_layer_shadow_t *s,int shadow_only,int fault)
{
    rmgui_target_t p=recording(root,W,H), c=recording(child,40,32);
    if (!shadow_only) child_paint(&c,fault==6);
    rmgui_fb_clear_to(&p,fault==7 ? (rmgui_color_t){0,0,0,0} : background);
    rmgui_layer_transform_t transform=*t;
    rmgui_layer_shadow_t shadow=*s;
    rmgui_rect_t scissor=clip;
    if (fault==3) { ++scissor.x; --scissor.w; }
    if (fault==4) { shadow.color.r=3; shadow.color.g=247; }
    if (fault==5) shadow.mode=shadow.mode==RMGUI_DRAW_MODE_ADD ? RMGUI_DRAW_MODE_OVER : RMGUI_DRAW_MODE_ADD;
    if (fault==6 && shadow_only) { shadow.offset_x-=9; shadow.offset_y+=5; }
    if (rmgui_layer_composite_to(&p,&c,rect,scissor,&transform,&shadow)!=0) return 0;
    if (fault!=7) rmgui_draw_fill_rect_to(&p,foreground,accent);
    if (fault==1) {
        root->commands[1]=root->commands[2]; --root->stream.command_count;
    } else if (fault==2) {
        rmgui_draw_command_t swap=root->commands[1];
        root->commands[1]=root->commands[2]; root->commands[2]=swap;
    }
    return rmgui_target_finish(&root->stream)==RMGUI_TARGET_OK;
}
static unsigned char direct[BYTES], cpu[BYTES], gpu[BYTES], raw[BYTES];
static unsigned char child_pixels[40*32*4], mask[64*64*4], scratch[65536];
static int direct_paint(const rmgui_layer_transform_t *t,const rmgui_layer_shadow_t *s,int only)
{
    rmgui_fb_t destination={W,H,direct}, source={40,32,child_pixels};
    rmgui_fb_clear(&destination,background);
    memset(child_pixels,0,sizeof child_pixels);
    rmgui_target_t child=rmgui_target_cpu(&source);
    if (!only) child_paint(&child,0);
    rmgui_layer_t layer={.mask={64,64,mask},.scale_percent=400};
    if (rmgui_layer_composite(&layer,&destination,&source,rect,clip,t,s)!=0) return 0;
    rmgui_draw_fill_rect(&destination,foreground,accent);
    return 1;
}
static sg_view attachment;
static int render(rmgui_replay_t *replay,rmgui_draw_stream_t *stream)
{
    allocation_guard=1;
    rmgui_replay_result_t result=rmgui_replay_prepare(replay,stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
    if (result!=RMGUI_REPLAY_OK) {
        allocation_guard=0;
        printf("prepare result=%d op=%s\n",(int)result,
            rmgui_replay_refused_operation(replay) ? rmgui_replay_refused_operation(replay) : "none");
        return 0;
    }
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.store_action=SG_STOREACTION_STORE}});
    result=rmgui_replay_consume(replay);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,raw);
    sg_end_pass(); sg_commit(); allocation_guard=0;
    for (int y=0;y<H;++y) memcpy(gpu+y*W*4,raw+(H-1-y)*W*4,W*4);
    return result==RMGUI_REPLAY_OK;
}
static int compare(const unsigned char *a,const unsigned char *b,int *max,double *mean)
{
    unsigned long sum=0; *max=0;
    for (size_t i=0;i<BYTES;++i) {
        int d=abs((int)a[i]-(int)b[i]);
        if (d>*max) *max=d;
        sum+=(unsigned)d;
    }
    *mean=(double)sum/BYTES;
    return (unsigned)*max<=tolerances[RMGUI_CMD_LAYER_SHADOW].maximum &&
        *mean<=tolerances[RMGUI_CMD_LAYER_SHADOW].mean;
}
static void artifact(const char *dir,const char *name,int id,const unsigned char *bytes)
{
    char path[1024];
    int n=snprintf(path,sizeof path,"%s/case-%02d-%s.raw",dir,id,name);
    if (n<0 || (size_t)n>=sizeof path) { ++errors; return; }
    FILE *f=fopen(path,"wb");
    if (!f) { ++errors; return; }
    if (fwrite(bytes,1,BYTES,f)!=BYTES) ++errors;
    if (fclose(f)!=0) ++errors;
}
static void source_proof(rmgui_replay_t *replay,rmgui_layer_transform_t transform,
    rmgui_layer_shadow_t shadow,int id)
{
    transform.opacity=255;
    shadow.color=(rmgui_color_t){255,255,255,255};
    memset(direct,0,sizeof direct);
    memset(child_pixels,0,sizeof child_pixels);
    rmgui_fb_t destination={W,H,direct}, source={40,32,child_pixels};
    rmgui_layer_t layer={.mask={64,64,mask},.scale_percent=400};
    check("integer source direct",rmgui_layer_composite(&layer,&destination,&source,
        rect,clip,&transform,&shadow)==0);
    recording_t root,child;
    check("integer source record",make_stream(&root,&child,&transform,&shadow,1,7));
    destination.pixels=cpu;
    memset(cpu,0,sizeof cpu);
    check("integer source CPU replay",rmgui_target_submit(&root.stream,&destination,
        scratch,sizeof scratch)==RMGUI_TARGET_OK);
    check("integer source CPU exact",memcmp(cpu,direct,BYTES)==0);
    check("integer source GPU record",make_stream(&root,&child,&transform,&shadow,1,7));
    check("integer source GPU replay",render(replay,&root.stream));
    int maximum; double mean;
    (void)compare(gpu,direct,&maximum,&mean);
    printf("integer source case=%d max=%d mean=%.9f\n",id,maximum,mean);
    check("integer source exact",maximum==0);
    if (id>=4) return;
    for (int fault=1;fault<=5;++fault) {
        check("integer source negative record",make_stream(&root,&child,&transform,&shadow,1,7));
        rmgui_draw_command_t *command=&root.commands[1];
        if (fault==1) --root.stream.command_count;
        else if (fault==2) {
            rmgui_draw_command_t temporary=root.commands[0];
            root.commands[0]=root.commands[1]; root.commands[1]=temporary;
        } else if (fault==3) { ++command->clip.x; --command->clip.w; }
        else {
            rmgui_target_array_args_t array;
            memcpy(&array,command->data,sizeof array);
            rmgui_target_layer_shadow_args_t args;
            memcpy(&args,root.payload+array.offset,sizeof args);
            if (fault==4) args.shadow.color.a=37;
            else args.shadow.mode=args.shadow.mode==RMGUI_DRAW_MODE_OVER ?
                RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
            memcpy(root.payload+array.offset,&args,sizeof args);
        }
        check("integer source negative GPU",render(replay,&root.stream));
        (void)compare(gpu,direct,&maximum,&mean);
        check("integer source negative rejected",maximum>0);
    }
    check("integer source stale record",make_stream(&root,&child,&transform,&shadow,1,7));
    ++child.stream.width;
    check("integer source stale refused",rmgui_replay_prepare(replay,&root.stream,
        &(rmgui_replay_prepare_desc_t){.width=W,.height=H})!=RMGUI_REPLAY_OK);
    rmgui_replay_cancel(replay); sg_commit();
}

int main(int argc,char **argv)
{
    const char *dir=".";
    if (argc==3 && strcmp(argv[1],"--output")==0) dir=argv[2];
    else if (argc!=1) return 2;
    if (!open_context()) return 2;
    sg_setup(&(sg_desc){.logger.func=logger,.image_pool_size=512,.view_pool_size=1024,
        .buffer_pool_size=256,.shader_pool_size=64,.pipeline_pool_size=256});
    sg_image image=sg_make_image(&(sg_image_desc){.width=W,.height=H,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    rmgui_replay_t *replay=NULL;
    rmgui_replay_desc_t desc={.instances=128,.resources=8,.upload_bytes=65536,
        .resource_width=64,.resource_height=64,.atlas_width=64,.atlas_height=64,.glyphs=8};
    check("create",rmgui_replay_create(&replay,&desc)==RMGUI_REPLAY_OK);
    if (!replay) { sg_shutdown(); close_context(); return 1; }
    char path[1024];
    int n=snprintf(path,sizeof path,"%s/metrics.tsv",dir);
    FILE *metrics=n>0 && (size_t)n<sizeof path ? fopen(path,"w") : NULL;
    if (!metrics) { rmgui_replay_release(replay); sg_shutdown(); close_context(); return 2; }
    fputs("case\tfilter\tmode\tonly\tblur\tmax\tmean\n",metrics);
    for (int id=0;id<16;++id) {
        int only=(id>>2)&1;
        rmgui_layer_transform_t t=RMGUI_LAYER_IDENTITY;
        t.filter=(id&1) ? RMGUI_LAYER_FILTER_BILINEAR : RMGUI_LAYER_FILTER_NEAREST;
        t.opacity=197; t.offset_x_q16=-21845; t.offset_y_q16=10923;
        t.scale_x_q16=83117; t.scale_y_q16=53739;
        t.rotation_turns_q16=5849; t.pivot_x_q16=-81923; t.pivot_y_q16=47931;
        rmgui_layer_shadow_t s={3,4,9,4,{79,151,223,189},
            (id&2) ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER};
        if (id>=8) {
            s.blur_px=(id&2) ? 64 : 0;
            s.corner_radius=(id&1) ? 1000 : -9;
            t=(rmgui_layer_transform_t)RMGUI_LAYER_IDENTITY;
        }
        check("direct oracle",direct_paint(&t,&s,only));
        recording_t root,child;
        check("record CPU",make_stream(&root,&child,&t,&s,only,0));
        rmgui_fb_t destination={W,H,cpu};
        memset(cpu,0,sizeof cpu);
        check("recorded CPU replay",rmgui_target_submit(&root.stream,&destination,scratch,sizeof scratch)==RMGUI_TARGET_OK);
        check("direct equals recorded oracle",memcmp(cpu,direct,BYTES)==0);
        check("record GPU",make_stream(&root,&child,&t,&s,only,0));
        check("GPU replay",render(replay,&root.stream));
        int max; double mean;
        check("GPU max <= 1 required gate",compare(gpu,direct,&max,&mean));
        fprintf(metrics,"%d\t%d\t%d\t%d\t%d\t%d\t%.9f\n",id,(int)t.filter,(int)s.mode,only,s.blur_px,max,mean);
        artifact(dir,"cpu",id,direct); artifact(dir,"gpu",id,gpu);
        if (id<8) for (int fault=1;fault<=6;++fault) {
            check("record negative control",make_stream(&root,&child,&t,&s,only,fault));
            check("negative GPU replay",render(replay,&root.stream));
            (void)compare(gpu,direct,&max,&mean);
            printf("negative class=%d fault=%d max=%d mean=%.9f\n",id,fault,max,mean);
            check("negative rejected by unchanged oracle",
                (unsigned)max>tolerances[RMGUI_CMD_LAYER_SHADOW].maximum ||
                mean>tolerances[RMGUI_CMD_LAYER_SHADOW].mean);
        }
        if (id<8) {
            check("record stale resource",make_stream(&root,&child,&t,&s,only,0));
            ++child.stream.width;
            size_t submissions=rmgui_replay_stats(replay).submissions;
            allocation_guard=1;
            rmgui_replay_result_t changed=rmgui_replay_prepare(replay,&root.stream,
                &(rmgui_replay_prepare_desc_t){.width=W,.height=H});
            allocation_guard=0;
            check("stale resource rejected atomically",changed!=RMGUI_REPLAY_OK &&
                rmgui_replay_stats(replay).submissions==submissions);
            rmgui_replay_cancel(replay);
            sg_commit();
        }
        source_proof(replay,t,s,id);
    }
    if (fclose(metrics)!=0) ++errors;
    check("no allocations after create",allocation_errors==0);
    check("no CPU raster fallback",cpu_raster_calls==0);
    recording_t root,child;
    rmgui_layer_transform_t t=RMGUI_LAYER_IDENTITY;
    rmgui_layer_shadow_t s={0,0,5,4,{1,2,3,255},RMGUI_DRAW_MODE_OVER};
    check("record bounded refusal",make_stream(&root,&child,&t,&s,1,0));
    unsigned map[4]={0};
    size_t before=replay->draw_count;
    int old_width=replay->width;
    replay->width=16385;
    allocation_guard=1;
    rmgui_replay_result_t refused=rmgui__replay_layer_shadow_hooks.preflight(
        replay,&root.stream,&root.commands[1],map);
    allocation_guard=0;
    replay->width=old_width;
    check("named atomic extent refusal",refused==RMGUI_REPLAY_REFUSED &&
        rmgui_replay_refused_operation(replay)!=NULL && replay->draw_count==before);
    rmgui_target_discard(&root.stream);
    rmgui_replay_release(replay);
    sg_destroy_view(attachment); sg_destroy_image(image); sg_shutdown(); close_context();
    printf("%s layer-shadow errors=%u allocations=%u\n",errors ? "FAIL" : "PASS",errors,allocation_errors);
    return errors ? 1 : 0;
}
