#define _POSIX_C_SOURCE 200809L
#define SOKOL_TRACE_HOOKS
#define SOKOL_IMPL
#include "gpu_replay_fx_destread.h"
#include "gpu_replay_internal.h"
#include "target_effects.h"
#include "target_layer.h"
#include "draw_math.h"
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define W 256
#define H 32
#define BYTES (W*H*4)
#ifdef __EMSCRIPTEN__
EM_JS(void,renderer_identity,(void),{
    var gl=GL.currentContext.GLctx;
    var ext=gl.getExtension("WEBGL_debug_renderer_info");
    Module.print("GL unmasked renderer="+(ext?gl.getParameter(ext.UNMASKED_RENDERER_WEBGL):"unavailable"));
})
#endif
static unsigned failures, errors;
static rmgui_rect_t all={0,0,W,H};
static unsigned char seed[BYTES], expected[BYTES], actual[BYTES], saved[BYTES], bottom[BYTES];
static rmgui__destread_t state;
static rmgui__destread_surface_t slots[2];
static sg_image initial;
static sg_view initial_view;
extern const replay_op_hooks_t rmgui__replay_invert_hooks, rmgui__replay_capture_hooks;
const replay_op_hooks_t *const rmgui__replay_op_table[RMGUI_CMD_COUNT]={
    [RMGUI_CMD_REPLACE]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_RECT]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_BLIT]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_LAYER]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_INVERT]=&rmgui__replay_invert_hooks,
    [RMGUI_CMD_CAPTURE]=&rmgui__replay_capture_hooks};
const char *const rmgui__replay_op_names[RMGUI_CMD_COUNT]={
    [RMGUI_CMD_INVERT]="INVERT",[RMGUI_CMD_CAPTURE]="CAPTURE"};
static GLuint readback_fbo;
static unsigned traced_draws, traced_allocations;
static unsigned readback_calls,readback_fail_at;
static void trace_draw(int first,int count,int instances,void *user)
{
    (void)first;(void)count;(void)instances;(void)user;++traced_draws;
}
static void trace_image(const sg_image_desc *desc,sg_image image,void *user)
{
    (void)desc;(void)image;(void)user;++traced_allocations;
}
static void trace_view(const sg_view_desc *desc,sg_view view,void *user)
{
    (void)desc;(void)view;(void)user;++traced_allocations;
}
static void check(const char *name,int good)
{
    printf("%s %s\n",good?"PASS":"FAIL",name);
    if (!good) ++failures;
}
static int bytes_are(const unsigned char *pixels,size_t bytes,unsigned char value)
{
    for(size_t i=0;i<bytes;++i)if(pixels[i]!=value)return 0;
    return 1;
}
static void logger(const char *tag,uint32_t level,uint32_t item,const char *message,
    uint32_t line,const char *file,void *user)
{
    (void)item;(void)line;(void)file;(void)user;
    if (level<=1) ++errors;
    fprintf(stderr,"%s %u %s\n",tag,(unsigned)level,message?message:"");
}
static int open_context(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes a;
    emscripten_webgl_init_context_attributes(&a);
    a.majorVersion=2;a.alpha=EM_TRUE;a.depth=EM_FALSE;a.antialias=EM_FALSE;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE c=emscripten_webgl_create_context("#canvas",&a);
    if(c<=0 || emscripten_webgl_make_context_current(c)!=EMSCRIPTEN_RESULT_SUCCESS)return 0;
#else
    EGLint n,major,minor;
    const EGLint ca[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,
#ifdef SOKOL_GLES3
        EGL_OPENGL_ES3_BIT,
#else
        EGL_OPENGL_BIT,
#endif
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    const EGLint pa[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
#ifdef SOKOL_GLES3
    const EGLint ctx[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    EGLenum api=EGL_OPENGL_ES_API;
#else
    const EGLint ctx[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    EGLenum api=EGL_OPENGL_API;
#endif
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform=(PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    EGLDisplay d=platform?platform(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL):EGL_NO_DISPLAY;
    EGLConfig config;
    if(d==EGL_NO_DISPLAY || !eglInitialize(d,&major,&minor) || !eglBindAPI(api) ||
        !eglChooseConfig(d,ca,&config,1,&n) || n!=1)return 0;
    EGLContext c=eglCreateContext(d,config,EGL_NO_CONTEXT,ctx);
    EGLSurface p=eglCreatePbufferSurface(d,config,pa);
    if(c==EGL_NO_CONTEXT || p==EGL_NO_SURFACE || !eglMakeCurrent(d,p,p,c))return 0;
#endif
    printf("GL version=%s\nGL renderer=%s\n",glGetString(GL_VERSION),glGetString(GL_RENDERER));
#ifdef __EMSCRIPTEN__
    renderer_identity();
#endif
    return 1;
}
static void read_surface(rmgui__destread_surface_t *s,unsigned char *out)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=s->attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,bottom);
    sg_end_pass();
    for(int y=0;y<H;++y)memcpy(out+y*W*4,bottom+(H-1-y)*W*4,W*4);
}
static void compare(const char *name,const unsigned char *a,const unsigned char *b,int tolerance)
{
    unsigned max=0;unsigned long sum=0;
    for(size_t i=0;i<BYTES;++i){unsigned d=a[i]>b[i]?a[i]-b[i]:b[i]-a[i];if(d>max)max=d;sum+=d;}
    printf("METRIC %s max=%u mean=%.9f\n",name,max,(double)sum/BYTES);
    check(name,max<=(unsigned)tolerance);
}
static void begin(void)
{
    check("begin-snapshot",rmgui__destread_begin(&state,initial_view,0)==RMGUI_REPLAY_OK);
}
static void finish(void)
{
    rmgui__destread_end(&state);
    read_surface(&state.root[state.current],actual);
    sg_commit();
}
static void scene(int segmented,int mutation)
{
    rmgui_rect_t rect={17,3,171,23},clip={23,5,177,17};
    if(mutation!=2)rmgui__destread_solid(&state,W,H,(rmgui_rect_t){13,2,123,18},all,(rmgui_color_t){57,91,113,73},1);
    if(segmented)check("capture-prefix",rmgui__destread_capture(&state,0,(rmgui_rect_t){-3,-2,W,H})==RMGUI_REPLAY_OK);
    if(mutation!=1)rmgui__destread_invert(&state,W,H,rect,clip,all);
    if(mutation==2)rmgui__destread_solid(&state,W,H,(rmgui_rect_t){13,2,123,18},all,(rmgui_color_t){57,91,113,73},1);
    rmgui__destread_solid(&state,W,H,(rmgui_rect_t){61,9,139,20},all,(rmgui_color_t){21,13,7,41},3);
}
static void invert_cases(void)
{
    rmgui_fb_t fb={W,H,expected};rmgui_target_t cpu=rmgui_target_cpu(&fb);
    memcpy(expected,seed,BYTES);
    rmgui_rect_t rect={-17,1,245,30},clip={3,4,221,23},damage={5,2,232,25};
    rmgui_invert_to(&cpu,rect,rmgui_rect_intersect(clip,damage));
    begin();rmgui__destread_invert(&state,W,H,rect,clip,damage);finish();
    compare("INVERT-exact-all-RGBA8-values",actual,expected,0);
    check("INVERT-drop-negative",memcmp(actual,seed,BYTES)!=0);
    begin();rmgui__destread_invert(&state,W,H,(rmgui_rect_t){-17,1,121,30},clip,damage);finish();
    check("INVERT-corrupt-coverage-negative",memcmp(actual,expected,BYTES)!=0);
    begin();rmgui__destread_solid(&state,W,H,rect,rmgui_rect_intersect(clip,damage),
        (rmgui_color_t){255,255,255,255},1);finish();
    check("INVERT-wrong-blend-negative",memcmp(actual,expected,BYTES)!=0);
    check("begin-stale-destination",rmgui__destread_begin(&state,(sg_view){0},1)==RMGUI_REPLAY_OK);
    rmgui__destread_invert(&state,W,H,rect,clip,damage);finish();
    check("INVERT-stale-destination-negative",memcmp(actual,expected,BYTES)!=0);
    begin();rmgui__destread_invert(&state,W,H,rect,clip,damage);
    rmgui__destread_invert(&state,W,H,rect,clip,damage);finish();
    compare("INVERT-twice-identity",actual,seed,0);
    begin();++clip.x;rmgui__destread_invert(&state,W,H,rect,clip,damage);finish();
    /* Move a clip edge that is not hidden by damage. */
    check("INVERT-shift-clip-negative",memcmp(actual,expected,BYTES)!=0);
}
static void capture_cases(void)
{
    begin();scene(0,0);finish();memcpy(saved,actual,BYTES);
    begin();scene(1,0);finish();
    compare("segmented-equals-direct-mixed-scene",actual,saved,0);
    printf("COUNTERS capture passes=%zu copies=%zu\n",state.passes,state.copies);
    begin();scene(1,1);finish();check("INVERT-dropped-command-negative",memcmp(actual,saved,BYTES)!=0);
    begin();scene(1,2);finish();check("INVERT-swapped-order-negative",memcmp(actual,saved,BYTES)!=0);
    begin();check("capture-before",rmgui__destread_capture(&state,0,(rmgui_rect_t){-3,-2,W,H})==RMGUI_REPLAY_OK);
    rmgui__destread_solid(&state,W,H,all,all,(rmgui_color_t){201,9,83,255},0);
    check("capture-after",rmgui__destread_capture(&state,1,(rmgui_rect_t){-3,-2,W,H})==RMGUI_REPLAY_OK);
    rmgui__destread_end(&state);
    read_surface(&slots[0],actual);read_surface(&slots[1],saved);sg_commit();
    check("CAPTURE-before-after-order-negative",memcmp(actual,saved,BYTES)!=0);
    rmgui_fb_t src={W,H,seed},out={W,H,expected};rmgui_target_t cpu=rmgui_target_cpu(&src);
    rmgui_capture_to(&cpu,(rmgui_rect_t){-3,-2,W,H},&out);
    compare("CAPTURE-outside-zero-exact",actual,expected,0);
    check("CAPTURE-stale-resource-negative",memcmp(saved,expected,BYTES)!=0);
    check("CAPTURE-dropped-command-negative",memcmp(seed,expected,BYTES)!=0);
    begin();rmgui__destread_texture(&state,slots[0].view,all,2);finish();
    check("CAPTURE-wrong-blend-negative",memcmp(actual,expected,BYTES)!=0);
    begin();check("capture-shift-source",rmgui__destread_capture(&state,0,(rmgui_rect_t){-4,-2,W,H})==RMGUI_REPLAY_OK);
    rmgui__destread_end(&state);read_surface(&slots[0],actual);sg_commit();
    check("CAPTURE-one-pixel-copy-scissor-negative",memcmp(actual,expected,BYTES)!=0);
    begin();rmgui__destread_solid(&state,W,H,(rmgui_rect_t){5,5,1,1},all,(rmgui_color_t){0,0,0,0},0);
    check("capture-corrupt-source",rmgui__destread_capture(&state,0,(rmgui_rect_t){-3,-2,W,H})==RMGUI_REPLAY_OK);
    rmgui__destread_end(&state);read_surface(&slots[0],actual);sg_commit();
    check("CAPTURE-corrupt-payload-negative",memcmp(actual,expected,BYTES)!=0);
    check("missing-initial-refusal",rmgui__destread_begin(&state,(sg_view){0},0)==RMGUI_REPLAY_REFUSED);
    begin();check("capture-capacity-atomic",rmgui__destread_capture(&state,2,all)==RMGUI_REPLAY_STORAGE_EXHAUSTED && state.active);
    finish();compare("capture-capacity-unchanged",actual,seed,0);
}
static void blend_cases(void)
{
    for(unsigned mode=1;mode<=3;++mode){
        memcpy(expected,seed,BYTES);
        unsigned char source[BYTES];
        for(int y=0;y<H;++y)for(int x=0;x<W;++x){
            unsigned char *p=source+((H-1-y)*W+x)*4;
            p[0]=(unsigned char)(x*13+y*7);p[1]=(unsigned char)(x*3+y*19);p[2]=(unsigned char)(x*29+y);p[3]=(unsigned char)x;
            if(mode!=1)for(int c=0;c<3;++c)p[c]=divide_255((unsigned)p[c]*p[3]);
            unsigned char *d=expected+(y*W+x)*4;
            if(mode==1)blend_over(d,p[0],p[1],p[2],p[3]);
            else {uint32_t a,b;memcpy(&a,d,4);memcpy(&b,p,4);a=mode==2?premul_over(a,b):premul_add(a,b);memcpy(d,&a,4);}
        }
        sg_image image=sg_make_image(&(sg_image_desc){.width=W,.height=H,.pixel_format=SG_PIXELFORMAT_RGBA8,.data.mip_levels[0]=SG_RANGE(source)});
        sg_view view=sg_make_view(&(sg_view_desc){.texture.image=image});
        begin();rmgui__destread_exact(&state,view,all,mode);finish();
        char name[64];(void)snprintf(name,sizeof name,"exact-blend-mode-%u",mode);compare(name,actual,expected,0);
        check("blend-dropped-command-negative",memcmp(expected,seed,BYTES)!=0);
        begin();rmgui__destread_exact(&state,view,all,mode%3+1);finish();
        check("blend-wrong-mode-negative",memcmp(actual,expected,BYTES)!=0);
        begin();rmgui__destread_exact(&state,initial_view,all,mode);finish();
        check("blend-stale-resource-negative",memcmp(actual,expected,BYTES)!=0);
        begin();rmgui__destread_exact(&state,view,(rmgui_rect_t){0,0,W,H-1},mode);finish();
        check("blend-corrupt-coverage-negative",memcmp(actual,expected,BYTES)!=0);
        begin();rmgui__destread_exact(&state,view,(rmgui_rect_t){2,0,W-2,H},mode);finish();
        check("blend-shift-clip-negative",memcmp(actual,expected,BYTES)!=0);
        begin();rmgui__destread_invert(&state,W,H,all,all,all);
        rmgui__destread_exact(&state,view,all,mode);finish();memcpy(saved,actual,BYTES);
        begin();rmgui__destread_exact(&state,view,all,mode);
        rmgui__destread_invert(&state,W,H,all,all,all);finish();
        check("blend-swapped-order-negative",memcmp(actual,saved,BYTES)!=0);
        begin();rmgui__destread_texture(&state,view,all,mode);finish();
        (void)snprintf(name,sizeof name,"fixed-blend-mode-%u",mode);
        compare(name,actual,expected,mode==3?0:1);
        sg_destroy_view(view);sg_destroy_image(image);
    }
}
static void layer_scene(rmgui_target_t *parent,rmgui_target_t *child,rmgui_fb_t *capture)
{
    rmgui_fb_clear_to(child,(rmgui_color_t){31,73,109,255});
    rmgui_invert_to(child,(rmgui_rect_t){2,2,41,11},(rmgui_rect_t){0,0,64,16});
    rmgui_capture_to(child,(rmgui_rect_t){0,0,8,8},capture);
    rmgui_fb_blit_to(child,capture,48,3);
    rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
    transform.filter=RMGUI_LAYER_FILTER_NEAREST;
    check("layer-composite-record",rmgui_layer_composite_to(parent,child,
        (rmgui_rect_t){99,8,64,16},all,&transform,NULL)==0);
}
static rmgui_replay_result_t readback(void *user,sg_image image,rmgui_rect_t r,
    void *pixels,size_t stride)
{
    (void)user;
    ++readback_calls;
    if(readback_fail_at && readback_calls==readback_fail_at){
        memset(pixels,0xEF,(size_t)r.h*stride);
        return RMGUI_REPLAY_BACKEND;
    }
    sg_gl_image_info info=sg_gl_query_image_info(image);
    sg_image_desc desc=sg_query_image_desc(image);
    glBindFramebuffer(GL_FRAMEBUFFER,readback_fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,
        info.tex[info.active_slot],0);
    glReadPixels(r.x,desc.height-r.y-r.h,r.w,r.h,GL_RGBA,GL_UNSIGNED_BYTE,bottom);
    for(int y=0;y<r.h;++y)memcpy((unsigned char *)pixels+(size_t)y*stride,
        bottom+(size_t)(r.h-1-y)*(size_t)r.w*4,(size_t)r.w*4);
    glBindFramebuffer(GL_FRAMEBUFFER,0);sg_reset_state_cache();
    return RMGUI_REPLAY_OK;
}
static void record_scene(rmgui_target_t *t,rmgui_fb_t *capture,int captures)
{
    rmgui_fb_fill_rect_to(t,(rmgui_rect_t){9,2,111,23},(rmgui_color_t){71,91,137,109});
    rmgui_draw_fill_rect_to(t,(rmgui_rect_t){1,1,9,25},(rmgui_color_t){17,91,49,255});
    rmgui_invert_to(t,(rmgui_rect_t){17,4,181,23},(rmgui_rect_t){21,7,211,21});
    if(captures){
        rmgui_capture_to(t,(rmgui_rect_t){-3,3,capture->width,capture->height},capture);
        if(captures==1)rmgui_fb_blit_to(t,capture,200,9);
    }
    rmgui_fb_fill_rect_to(t,(rmgui_rect_t){43,13,121,9},(rmgui_color_t){151,3,87,47});
}
static void transaction_scene(rmgui_target_t *t,rmgui_fb_t *a,rmgui_fb_t *b)
{
    rmgui_fb_clear_to(t,(rmgui_color_t){11,29,47,255});
    rmgui_capture_to(t,(rmgui_rect_t){0,0,a->width,a->height},a);
    rmgui_invert_to(t,all,all);
    rmgui_capture_to(t,(rmgui_rect_t){0,0,b->width,b->height},b);
}
static void transaction_cases(rmgui_replay_t *replay,const rmgui_replay_desc_t *desc)
{
    unsigned char a_pixels[27*15*4],b_pixels[27*15*4],payload[1024];
    rmgui_fb_t a={27,15,a_pixels},b={27,15,b_pixels};
    rmgui_draw_command_t commands[16];rmgui_draw_resource_t resources[4];
    for(unsigned scenario=0;scenario<3;++scenario){
        memset(a_pixels,0xCD,sizeof a_pixels);memset(b_pixels,0xCD,sizeof b_pixels);
        rmgui_draw_stream_t stream={.commands=commands,.command_capacity=16,
            .resources=resources,.resource_capacity=4,.payload=payload,.payload_capacity=sizeof payload};
        rmgui_target_t t=rmgui_target_record(&stream,W,H);transaction_scene(&t,&a,&b);
        check("transaction-seal",rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
        rmgui_replay_prepare_desc_t frame={.width=W,.height=H,.initial=initial,
            .initial_view=initial_view,.initial_v_up=1};
        readback_calls=0;readback_fail_at=scenario==1?2:0;
        rmgui_replay_stats_t before=rmgui_replay_stats(replay);
        rmgui_replay_result_t result=rmgui_replay_prepare(replay,&stream,&frame);
        check("transaction-prepare-result",result==(scenario==1?RMGUI_REPLAY_BACKEND:RMGUI_REPLAY_OK));
        check("transaction-readbacks-exercised",readback_calls==2);
        check("capture-outputs-unchanged-after-prepare",bytes_are(a_pixels,sizeof a_pixels,0xCD) &&
            bytes_are(b_pixels,sizeof b_pixels,0xCD));
        if(scenario==2){
            begin();rmgui__destread_end(&state);
            sg_begin_pass(&(sg_pass){.attachments.colors[0]=state.root[0].attachment,
                .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
            check("transaction-consume",rmgui_replay_consume(replay)==RMGUI_REPLAY_OK);
            sg_end_pass();
            static const unsigned char ca[4]={11,29,47,255},cb[4]={244,226,208,255};
            int good=1;for(size_t i=0;i<sizeof a_pixels;++i)
                if(a_pixels[i]!=ca[i%4] || b_pixels[i]!=cb[i%4])good=0;
            check("capture-outputs-commit-only-at-consume",good);
        }else{
            rmgui_replay_cancel(replay);
            check(scenario==1?"later-readback-failure-discards-CPU-prefix":"cancel-discards-CPU-prefix",
                bytes_are(a_pixels,sizeof a_pixels,0xCD) && bytes_are(b_pixels,sizeof b_pixels,0xCD));
            check("failed-or-cancelled-capture-stats-unchanged",
                rmgui_replay_stats(replay).draws==before.draws &&
                rmgui_replay_stats(replay).submissions==before.submissions);
        }
        sg_commit();
    }
    readback_fail_at=0;
    rmgui_replay_desc_t bounded=*desc;bounded.upload_bytes=2000;
    rmgui_replay_t *small=NULL;
    check("readback-capacity-create",rmgui_replay_create(&small,&bounded)==RMGUI_REPLAY_OK);
    if(!small)return;
    for(int gpu_only=0;gpu_only<2;++gpu_only){
        memset(a_pixels,0xCD,sizeof a_pixels);memset(b_pixels,0xCD,sizeof b_pixels);
        rmgui_draw_stream_t stream={.commands=commands,.command_capacity=16,
            .resources=resources,.resource_capacity=4,.payload=payload,.payload_capacity=sizeof payload};
        rmgui_target_t t=rmgui_target_record(&stream,W,H);transaction_scene(&t,&a,&b);
        check("readback-capacity-seal",rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
        const rmgui_fb_t *only[]={&a,&b};
        rmgui_replay_prepare_desc_t frame={.width=W,.height=H,.initial=initial,
            .initial_view=initial_view,.initial_v_up=1,
            .gpu_only_captures=gpu_only?only:NULL,.gpu_only_capture_count=gpu_only?2:0};
        unsigned draws=traced_draws;readback_calls=0;
        rmgui_replay_result_t result=rmgui_replay_prepare(small,&stream,&frame);
        if(!gpu_only){
            check("cumulative-readback-capacity-prefix-refusal",result==RMGUI_REPLAY_STORAGE_EXHAUSTED &&
                readback_calls==0 && traced_draws==draws);
        }else{
            check("GPU-only-does-not-reserve-CPU-readback-storage",result==RMGUI_REPLAY_OK && readback_calls==0);
            begin();rmgui__destread_end(&state);
            sg_begin_pass(&(sg_pass){.attachments.colors[0]=state.root[0].attachment,
                .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
            check("GPU-only-capacity-consume",rmgui_replay_consume(small)==RMGUI_REPLAY_OK);
            sg_end_pass();sg_commit();
        }
        check("readback-capacity-CPU-outputs-unchanged",bytes_are(a_pixels,sizeof a_pixels,0xCD) &&
            bytes_are(b_pixels,sizeof b_pixels,0xCD));
    }
    rmgui_replay_release(small);
}
static void replay_cases(void)
{
    rmgui_replay_t *replay=NULL;
    rmgui_replay_desc_t desc={.instances=64,.resources=4,.upload_bytes=BYTES*4,
        .atlas_width=32,.atlas_height=32,.glyphs=4,.resource_width=W+8,
        .resource_height=H+8,.readback=readback};
    check("replay-create",rmgui_replay_create(&replay,&desc)==RMGUI_REPLAY_OK);
    if(!replay)return;
    glGenFramebuffers(1,&readback_fbo);sg_reset_state_cache();
    unsigned char capture_pixels[27*15*4],direct_capture[27*15*4],oracle_capture[27*15*4];
    rmgui_fb_t capture={27,15,capture_pixels},direct_cap={27,15,direct_capture};
    rmgui_draw_command_t commands[16];rmgui_draw_resource_t resources[4];
    unsigned char payload[1024];
    unsigned char direct_gpu[BYTES];
    rmgui_rect_t damage={11,6,223,23};
    for(int captures=0;captures<=2;++captures){
        rmgui_draw_stream_t stream={.commands=commands,.command_capacity=16,
            .resources=resources,.resource_capacity=4,.payload=payload,.payload_capacity=sizeof payload};
        memset(capture_pixels,0xCD,sizeof capture_pixels);
        rmgui_target_t t=rmgui_target_record(&stream,W,H);record_scene(&t,&capture,captures);
        check("stream-seal",rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
        rmgui_replay_prepare_desc_t frame={.width=W,.height=H,.initial=initial,
            .initial_view=initial_view,.initial_v_up=1,.damage=captures==1?&damage:NULL};
        begin();rmgui__destread_end(&state);
        unsigned draws=traced_draws,allocations=traced_allocations;
        rmgui_replay_stats_t before=rmgui_replay_stats(replay);
        check("stream-prepare",rmgui_replay_prepare(replay,&stream,&frame)==RMGUI_REPLAY_OK);
        check("CPU-capture-not-written-during-prepare",bytes_are(capture_pixels,sizeof capture_pixels,0xCD));
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=state.root[state.current].attachment,
            .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
        check("stream-consume",rmgui_replay_consume(replay)==RMGUI_REPLAY_OK);
        sg_end_pass();read_surface(&state.root[state.current],actual);sg_commit();
        check("no-prepare-consume-image-view-allocation",traced_allocations==allocations);
        check("reported-draws-match-GPU-calls",rmgui_replay_stats(replay).draws-before.draws==traced_draws-draws);
        if(captures==0)memcpy(direct_gpu,actual,BYTES);
        if(captures==2)compare("segmented-root-equals-direct-host-mixed-scene",actual,direct_gpu,0);
        memcpy(expected,seed,BYTES);rmgui_fb_t fb={W,H,expected};
        rmgui_target_t cpu=rmgui_target_cpu(&fb);record_scene(&cpu,&direct_cap,captures);
        memcpy(saved,expected,BYTES);
        if(captures==1)for(int y=0;y<H;++y)for(int x=0;x<W;++x)
            if(x<damage.x||y<damage.y||x>=damage.x+damage.w||y>=damage.y+damage.h)
                memcpy(expected+(y*W+x)*4,seed+(y*W+x)*4,4);
        compare(captures==1?"replay-CAPTURE-damage-exact":"replay-INVERT-direct-host-exact",actual,expected,0);
        if(captures)check("capture-CPU-readback-exact",memcmp(capture_pixels,direct_capture,sizeof capture_pixels)==0);
        stream=(rmgui_draw_stream_t){.commands=commands,.command_capacity=16,
            .resources=resources,.resource_capacity=4,.payload=payload,.payload_capacity=sizeof payload};
        t=rmgui_target_record(&stream,W,H);record_scene(&t,&capture,captures);
        check("oracle-seal",rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
        memcpy(expected,seed,BYTES);
        check("oracle-submit",rmgui_target_submit(&stream,&fb,NULL,0)==RMGUI_TARGET_OK);
        compare("record-oracle-equals-direct-CPU",expected,saved,0);
        if(captures){memcpy(oracle_capture,capture_pixels,sizeof oracle_capture);
            check("capture-oracle-equals-direct-CPU",memcmp(oracle_capture,direct_capture,sizeof oracle_capture)==0);}
    }
    {
        rmgui_draw_command_t child_commands[8];rmgui_draw_resource_t child_resources[2];
        unsigned char captured[8*8*4],direct_pixels[8*8*4],child_pixels[64*16*4],scratch[64*16*4];
        rmgui_fb_t cap={8,8,captured},direct={8,8,direct_pixels},child_fb={64,16,child_pixels};
        for(int oracle=0;oracle<2;++oracle){
            rmgui_draw_stream_t parent_stream={.commands=commands,.command_capacity=16,
                .resources=resources,.resource_capacity=4,.payload=payload,.payload_capacity=sizeof payload};
            rmgui_draw_stream_t child_stream={.commands=child_commands,.command_capacity=8,
                .resources=child_resources,.resource_capacity=2};
            rmgui_target_t parent=rmgui_target_record(&parent_stream,W,H);
            rmgui_target_t child=rmgui_target_record(&child_stream,64,16);
            layer_scene(&parent,&child,&cap);
            check("nested-seal",rmgui_target_finish(&parent_stream)==RMGUI_TARGET_OK);
            if(oracle){
                memcpy(expected,seed,BYTES);rmgui_fb_t fb={W,H,expected};
                check("nested-oracle-submit",rmgui_target_submit(&parent_stream,&fb,scratch,sizeof scratch)==RMGUI_TARGET_OK);
                compare("nested-CAPTURE-GPU-equals-oracle",saved,expected,0);
            }else{
                rmgui_replay_prepare_desc_t frame={.width=W,.height=H,.initial=initial,
                    .initial_view=initial_view,.initial_v_up=1};
                check("nested-prepare",rmgui_replay_prepare(replay,&parent_stream,&frame)==RMGUI_REPLAY_OK);
                begin();rmgui__destread_end(&state);
                sg_begin_pass(&(sg_pass){.attachments.colors[0]=state.root[0].attachment,
                    .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
                check("nested-consume",rmgui_replay_consume(replay)==RMGUI_REPLAY_OK);
                sg_end_pass();read_surface(&state.root[0],saved);sg_commit();
                memcpy(expected,seed,BYTES);rmgui_fb_t fb={W,H,expected};
                rmgui_target_t p=rmgui_target_cpu(&fb),c=rmgui_target_cpu(&child_fb);
                layer_scene(&p,&c,&direct);
                compare("nested-CAPTURE-GPU-equals-direct",saved,expected,0);
                check("nested-CAPTURE-CPU-output",memcmp(captured,direct_pixels,sizeof captured)==0);
            }
        }
    }
    transaction_cases(replay,&desc);
    replay->desc.readback=NULL;
    for(int policy=0;policy<5;++policy){
        rmgui_draw_stream_t stream={.commands=commands,.command_capacity=16,
            .resources=resources,.resource_capacity=4,.payload=payload,.payload_capacity=sizeof payload};
        memset(capture_pixels,0xCD,sizeof capture_pixels);
        rmgui_target_t t=rmgui_target_record(&stream,W,H);record_scene(&t,&capture,1);
        check("policy-stream-seal",rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
        const rmgui_fb_t *only[]={&capture};
        rmgui_replay_prepare_desc_t frame={.width=W,.height=H,.initial=initial,
            .initial_view=initial_view,.initial_v_up=1,
            .gpu_only_captures=policy?only:NULL,.gpu_only_capture_count=policy?1:0};
        if(policy>=2){frame.initial=(sg_image){0};frame.initial_view=(sg_view){0};}
        if(policy>=3)frame.transparent_initial=1;
        rmgui_rect_t empty={5,6,0,9};if(policy==4)frame.damage=&empty;
        rmgui_replay_result_t result=rmgui_replay_prepare(replay,&stream,&frame);
        if(policy==0 || policy==2){
            check(policy==0?"CPU-capture-without-readback-prefix-refused":"capture-without-initial-prefix-refused",
                result==RMGUI_REPLAY_REFUSED && strcmp(rmgui_replay_refused_operation(replay),"CAPTURE")==0);
        }else{
            check("explicit-GPU-capture-prepare",result==RMGUI_REPLAY_OK);
            begin();rmgui__destread_end(&state);
            sg_begin_pass(&(sg_pass){.attachments.colors[0]=state.root[0].attachment,
                .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}});
            check("explicit-GPU-capture-consume",rmgui_replay_consume(replay)==RMGUI_REPLAY_OK);
            sg_end_pass();read_surface(&state.root[0],actual);sg_commit();
            memset(expected,policy>=3?0:0xCD,BYTES);
            if(policy>=3){
                rmgui_fb_t fb={W,H,expected};rmgui_target_t cpu=rmgui_target_cpu(&fb);
                record_scene(&cpu,&direct_cap,1);
                if(policy==4)memcpy(expected,seed,BYTES);
                compare(policy==4?"empty-damage-writes-nothing":"explicit-transparent-initial",actual,expected,0);
            }
        }
        unsigned changed=0;for(size_t i=0;i<sizeof capture_pixels;++i)changed|=capture_pixels[i]^0xCD;
        check("GPU-only-or-refused-capture-leaves-CPU-bytes",changed==0);
    }
    rmgui_replay_release(replay);
    glDeleteFramebuffers(1,&readback_fbo);sg_reset_state_cache();
}
int main(void)
{
    if(!open_context())return 2;
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.image_pool_size=512,
        .view_pool_size=1024,.logger.func=logger});
    sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.make_image=trace_image,.make_view=trace_view});
    for(int y=0;y<H;++y)for(int x=0;x<W;++x){unsigned char *p=seed+(y*W+x)*4;
        p[0]=(unsigned char)x;p[1]=(unsigned char)(x+y*13);p[2]=(unsigned char)(255-x);p[3]=(unsigned char)(x+y*7);}
    for(int y=0;y<H;++y)memcpy(bottom+y*W*4,seed+(H-1-y)*W*4,W*4);
    initial=sg_make_image(&(sg_image_desc){.width=W,.height=H,.pixel_format=SG_PIXELFORMAT_RGBA8,.data.mip_levels[0]=SG_RANGE(bottom)});
    initial_view=sg_make_view(&(sg_view_desc){.texture.image=initial});
    check("create-bounded-storage",rmgui__destread_create(&state,W,H,slots,2,W,H)==RMGUI_REPLAY_OK);
    invert_cases();capture_cases();blend_cases();replay_cases();
    rmgui__destread_release(&state);sg_destroy_view(initial_view);sg_destroy_image(initial);
    check("sokol-no-errors",errors==0);sg_shutdown();
    printf("DESTREAD %s failures=%u\n",failures?"FAIL":"PASS",failures);
    return failures?1:0;
}
