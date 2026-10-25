#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#include <sokol_gfx.h>
#ifdef __EMSCRIPTEN__
#include <emscripten/html5.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../rmgui/gpu/target_effects.h"
#include "gpu_replay_tolerances.h"
static int allocation_locked;
static unsigned late_allocations;
static void *tracked_calloc(size_t count, size_t size)
{
    if (allocation_locked) ++late_allocations;
    return calloc(count,size);
}
static void *tracked_alloc(size_t size, void *user)
{
    (void)user;
    if (allocation_locked) ++late_allocations;
    return malloc(size);
}
static void tracked_free(void *pointer, void *user)
{
    (void)user;
    free(pointer);
}
#ifndef RMGUI_FX_INTEGRATED
#define RMGUI_FX_INTEGRATED 0
#endif
#if RMGUI_FX_INTEGRATED
#define rmgui__replay_gradient_hooks rmgui__test_gradient_hooks
#endif
#define calloc tracked_calloc
#include "../rmgui/gpu/gpu_replay_fx_gradient.c"
#undef calloc
#if RMGUI_FX_INTEGRATED
#undef rmgui__replay_gradient_hooks
#endif
#define rmgui_gradient_color oracle_gradient_color
#define rmgui_gradient_linear oracle_gradient_linear
#define rmgui_gradient_radial oracle_gradient_radial
#include "../rmgui/core/gradient.c"
#undef rmgui_gradient_color
#undef rmgui_gradient_linear
#undef rmgui_gradient_radial

enum { WIDTH=73, HEIGHT=61, BYTES=WIDTH*HEIGHT*4 };
static unsigned failures, log_errors;
static unsigned char actual[BYTES], expected[BYTES], direct[BYTES], replayed[BYTES];
static sg_image image;
static sg_view attachment;
static sg_pipeline source_pipeline;
static const char *output_directory;
#if RMGUI_FX_INTEGRATED
static rmgui_replay_t *integrated_replay;
#endif
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display;
static EGLSurface surface;
static EGLContext context;
#endif

static void check(const char *name, int good)
{
    printf("%s %s\n",good ? "PASS" : "FAIL",name);
    if (!good) ++failures;
}

static void logger(const char *tag, uint32_t level, uint32_t item,
    const char *message, uint32_t line, const char *file, void *user)
{
    (void)item; (void)line; (void)file; (void)user;
    if (level <= 1) ++log_errors;
    fprintf(stderr,"%s %u %s\n",tag,(unsigned)level,message ? message : "");
}

static int context_open(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes attr;
    emscripten_webgl_init_context_attributes(&attr);
    attr.majorVersion=2; attr.alpha=EM_TRUE; attr.depth=EM_FALSE;
    attr.stencil=EM_FALSE; attr.antialias=EM_FALSE;
    context=emscripten_webgl_create_context("#canvas",&attr);
    if (context <= 0 || emscripten_webgl_make_context_current(context) != EMSCRIPTEN_RESULT_SUCCESS)
        return 0;
#else
    EGLConfig config;
    EGLint count, major, minor;
    const EGLint attributes[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,
#ifdef SOKOL_GLES3
        EGL_OPENGL_ES3_BIT,
#else
        EGL_OPENGL_BIT,
#endif
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    const EGLint size[]={EGL_WIDTH,WIDTH,EGL_HEIGHT,HEIGHT,EGL_NONE};
#ifdef SOKOL_GLES3
    const EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
#else
    const EGLint version[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
#endif
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_display=
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    display=get_display ? get_display(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL) : eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (display == EGL_NO_DISPLAY || !eglInitialize(display,&major,&minor)) return 0;
    if (!eglBindAPI(
#ifdef SOKOL_GLES3
        EGL_OPENGL_ES_API
#else
        EGL_OPENGL_API
#endif
        ) || !eglChooseConfig(display,attributes,&config,1,&count) || count != 1) return 0;
    context=eglCreateContext(display,config,EGL_NO_CONTEXT,version);
    surface=eglCreatePbufferSurface(display,config,size);
    if (context == EGL_NO_CONTEXT || surface == EGL_NO_SURFACE ||
        !eglMakeCurrent(display,surface,surface,context)) return 0;
#endif
    printf("GL version=%s\nGL renderer=%s\n",glGetString(GL_VERSION),glGetString(GL_RENDERER));
    return 1;
}

static void context_close(void)
{
#ifdef __EMSCRIPTEN__
    emscripten_webgl_destroy_context(context);
#else
    (void)eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
    (void)eglDestroySurface(display,surface); (void)eglDestroyContext(display,context);
    (void)eglTerminate(display);
#endif
}

static uint16_t oracle_position(const rmgui_target_gradient_args_t *a, int radial, int x, int y)
{
    int64_t px=(int64_t)x*65536+32768-a->from.x_q16;
    int64_t py=(int64_t)y*65536+32768-a->from.y_q16;
    if (radial) {
        int64_t rx=a->to.x_q16, ry=a->to.y_q16;
        if (px <= -rx || px >= rx || py <= -ry || py >= ry) return 65535;
        int64_t nx=floor_div(px*65536+rx/2,rx), ny=floor_div(py*65536+ry/2,ry);
        int root=isqrt_bounded(nx*nx+ny*ny,92682);
        return root >= 65536 ? 65535 : (uint16_t)(((uint64_t)root*65535+32768)>>16);
    }
    int64_t dx=(int64_t)a->to.x_q16-a->from.x_q16;
    int64_t dy=(int64_t)a->to.y_q16-a->from.y_q16;
    rmgui__gradient_wide_t dot=rmgui__wide_add(rmgui__wide_product(px,dx),rmgui__wide_product(py,dy));
    rmgui__gradient_wide_t len=rmgui__wide_add(rmgui__wide_product(dx,dx),rmgui__wide_product(dy,dy));
    if (dot.hi >> 63) return 0;
    if (!rmgui__wide_less(dot,len)) return 65535;
    rmgui__gradient_wide_t half={len.hi>>1,(len.lo>>1)|(len.hi<<63)}, remainder;
    return (uint16_t)rmgui__gradient_div(rmgui__wide_add(rmgui__wide_mul(dot,65535),half),len,&remainder);
}

static void source_oracle(rmgui_replay_t *g, const rmgui_draw_stream_t *stream,
    const rmgui_draw_command_t *command)
{
    memset(expected,0,sizeof expected);
    rmgui_target_gradient_args_t a;
    if (!gradient_payload(stream,command,&a)) { ++failures; return; }
    rmgui_gradient_stop_t stops[16];
    memcpy(stops,stream->payload+a.stops_offset,(size_t)a.count*sizeof *stops);
    rmgui_rect_t box=gradient_bounds(g,command);
    for (int y=box.y;y<box.y+box.h;++y)
        for (int x=box.x;x<box.x+box.w;++x) {
            uint16_t pos=oracle_position(&a,command->op == RMGUI_CMD_GRADIENT_RADIAL,x,y);
            rmgui_color_t color=oracle_gradient_color(stops,a.count,pos);
            memcpy(expected+((size_t)y*WIDTH+(size_t)x)*4,&color,4);
        }
}

static unsigned difference(const unsigned char *a, const unsigned char *b, tolerance_t tolerance)
{
    unsigned bad=0, maximum=0;
    unsigned long sum=0;
    for (size_t i=0;i<BYTES;++i) {
        unsigned d=(unsigned)abs((int)a[i]-(int)b[i]);
        if (d > maximum) maximum=d;
        sum+=d;
        if (d > tolerance.maximum) ++bad;
    }
    printf("  max_channel_error=%u mean_channel_error=%.9f mismatching_channels=%u tolerance=%u\n",
        maximum,(double)sum/BYTES,bad,tolerance.maximum);
    return bad || (double)sum/BYTES > tolerance.mean;
}

static void artifact(const char *name, const unsigned char *bytes)
{
    if (!output_directory) return;
    char path[1024];
    int n=snprintf(path,sizeof path,"%s/%s.raw",output_directory,name);
    if (n < 0 || (size_t)n >= sizeof path) { ++failures; return; }
    FILE *f=fopen(path,"wb");
    if (!f) { ++failures; return; }
    if (fwrite(bytes,1,BYTES,f) != BYTES) ++failures;
    if (fclose(f)) ++failures;
}

static void render(rmgui_replay_t *g, size_t first, size_t count, int source, int mutation)
{
    gradient_state_t *state=rmgui__replay_family_state(g,RMGUI_CMD_GRADIENT_LINEAR);
    sg_pipeline saved[2]={state->pipelines[0],state->pipelines[1]};
    if (source) {
        state->pipelines[0]=source_pipeline; state->pipelines[1]=source_pipeline;
        for (size_t i=first;i<first+count;++i) state->records[i].options_bits[2]=1;
    }
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.store_action=SG_STOREACTION_STORE,
            .clear_value={0,0,0,0}}});
    if (mutation == 2) {
        for (size_t i=first+count;i>first;--i) gradient_consume(g,i-1,1,WIDTH,HEIGHT);
    } else gradient_consume(g,first,count,WIDTH,HEIGHT);
    unsigned char bottom_up[BYTES];
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,WIDTH,HEIGHT,GL_RGBA,GL_UNSIGNED_BYTE,bottom_up);
    for (int y=0;y<HEIGHT;++y)
        memcpy(actual+(size_t)y*WIDTH*4,bottom_up+(size_t)(HEIGHT-1-y)*WIDTH*4,WIDTH*4);
    sg_end_pass(); sg_commit();
    state->pipelines[0]=saved[0]; state->pipelines[1]=saved[1];
    for (size_t i=first;i<first+count;++i) state->records[i].options_bits[2]=0;
}

#if RMGUI_FX_INTEGRATED
static void integrated_render(rmgui_draw_stream_t *stream, unsigned op, int variant)
{
    rmgui_draw_stream_t copy=*stream;
    rmgui_replay_stats_t before=rmgui_replay_stats(integrated_replay);
    rmgui_replay_result_t result=rmgui_replay_prepare(integrated_replay,&copy,
        &(rmgui_replay_prepare_desc_t){.width=WIDTH,.height=HEIGHT});
    check("integrated public prepare",result == RMGUI_REPLAY_OK);
    if (result != RMGUI_REPLAY_OK) {
        const char *refusal=rmgui_replay_refused_operation(integrated_replay);
        printf("  prepare_result=%d refused=%s\n",(int)result,refusal ? refusal : "none");
        return;
    }
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.store_action=SG_STOREACTION_STORE,
            .clear_value={0,0,0,0}}});
    result=rmgui_replay_consume(integrated_replay);
    check("integrated public consume",result == RMGUI_REPLAY_OK);
    unsigned char bottom_up[BYTES];
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,WIDTH,HEIGHT,GL_RGBA,GL_UNSIGNED_BYTE,bottom_up);
    for (int y=0;y<HEIGHT;++y)
        memcpy(actual+(size_t)y*WIDTH*4,bottom_up+(size_t)(HEIGHT-1-y)*WIDTH*4,WIDTH*4);
    sg_end_pass(); sg_commit();
    char name[128];
    snprintf(name,sizeof name,"op%u-case%d-integrated-direct",op,variant);
    check(name,difference(actual,direct,tolerances[op]) == 0);
    snprintf(name,sizeof name,"op%u-case%d-integrated-replay",op,variant);
    check(name,difference(actual,replayed,tolerances[op]) == 0);
    snprintf(name,sizeof name,"op%u-case%d-integrated-gpu",op,variant);
    artifact(name,actual);
    rmgui_replay_stats_t after=rmgui_replay_stats(integrated_replay);
    check("integrated submission committed",after.submissions == before.submissions+1 &&
        after.instances == stream->command_count && after.draws == before.draws+stream->command_count);
    check("integrated stream released",copy.phase == 2);
}
#endif

static int paint(rmgui_target_t *target, unsigned op, rmgui_rect_t clip,
    rmgui_draw_point_t from, rmgui_draw_point_t to, const rmgui_gradient_stop_t *stops,
    int count, rmgui_draw_mode_t mode)
{
    rmgui_rect_t rect={-7,-5,WIDTH+11,HEIGHT+9};
    if (op == RMGUI_CMD_GRADIENT_LINEAR)
        return rmgui_gradient_linear_to(target,clip,rect,from,to,stops,count,mode);
    return rmgui_gradient_radial_to(target,clip,rect,from,to.x_q16,to.y_q16,stops,count,mode);
}

static void run_case(rmgui_replay_t *g, unsigned op, int variant)
{
    rmgui_draw_command_t commands[2]; unsigned char payload[1024];
    rmgui_draw_stream_t stream={.commands=commands,.command_capacity=2,
        .payload=payload,.payload_capacity=sizeof payload};
    rmgui_target_t record=rmgui_target_record(&stream,WIDTH,HEIGHT);
    rmgui_fb_t fb={.width=WIDTH,.height=HEIGHT,.pixels=direct};
    rmgui_target_t cpu=rmgui_target_cpu(&fb);
    rmgui_gradient_stop_t stops[16];
    for (int i=0;i<16;++i)
        stops[i]=(rmgui_gradient_stop_t){(uint16_t)(i*4369),
            {(uint8_t)(17*i),(uint8_t)(255-13*i),(uint8_t)(11*i),(uint8_t)(19*i)}};
    stops[5].pos=stops[4].pos; stops[4].color.a=0;
    stops[15].color.a=255;
    rmgui_draw_point_t from={3*65536+123,-7*65536+91}, to={68*65536+17,54*65536-99};
    int count=16;
    rmgui_rect_t clip={4,3,WIDTH-9,HEIGHT-8};
    if (op == RMGUI_CMD_GRADIENT_RADIAL) {
        from=(rmgui_draw_point_t){36*65536+32768,30*65536+32768};
        to=(rmgui_draw_point_t){31*65536+11,25*65536+17};
    }
    if (variant == 1) {
        from=(rmgui_draw_point_t){INT32_MIN,INT32_MAX};
        to=(rmgui_draw_point_t){INT32_MAX,op == RMGUI_CMD_GRADIENT_LINEAR ? INT32_MIN : INT32_MAX};
    } else if (variant == 2) {
        from=(rmgui_draw_point_t){35*65536+32768,29*65536+32768};
        to=op == RMGUI_CMD_GRADIENT_LINEAR ?
            (rmgui_draw_point_t){from.x_q16-1,from.y_q16+2} : (rmgui_draw_point_t){1,3};
    } else if (variant == 3) {
        count=1; stops[0].color=(rmgui_color_t){245,127,31,193};
    } else if (variant == 4) {
        stops[0]=(rmgui_gradient_stop_t){0,{255,1,3,0}};
        stops[1]=(rmgui_gradient_stop_t){0,{3,5,251,255}};
        stops[2]=(rmgui_gradient_stop_t){65535,{211,79,31,0}}; count=3;
        if (op == RMGUI_CMD_GRADIENT_LINEAR) {
            from=(rmgui_draw_point_t){35*65536+32768,29*65536+32768};
            to=(rmgui_draw_point_t){-65536,-65536};
        }
    } else if (variant == 5) clip=(rmgui_rect_t){-20,-30,200,200};
    else if (variant == 6) {
        from=(rmgui_draw_point_t){5*65536+32768,3*65536+32768};
        to=op == RMGUI_CMD_GRADIENT_LINEAR ?
            (rmgui_draw_point_t){7*65536+32768,3*65536+32768} :
            (rmgui_draw_point_t){2*65536,3*65536};
        stops[7].pos=32768; stops[8].pos=32768;
        stops[7].color=(rmgui_color_t){255,3,199,0};
        stops[8].color=(rmgui_color_t){17,233,71,255};
    } else if (variant == 7) {
        from=(rmgui_draw_point_t){32768,32768};
        to=(rmgui_draw_point_t){INT32_MAX,INT32_MAX-1};
    }
    memset(direct,0,sizeof direct); memset(replayed,0,sizeof replayed);
    rmgui_draw_mode_t mode=variant & 1 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER;
    check("record first",paint(&record,op,clip,from,to,stops,count,mode) == 0);
    check("direct first",paint(&cpu,op,clip,from,to,stops,count,mode) == 0);
    from.x_q16+=7919; from.y_q16-=1237;
    stops[0].color=(rmgui_color_t){211,233,13,129};
    if (variant == 0)
        for (int i=0;i<count;++i) stops[i].color.r=(uint8_t)(255-stops[i].color.r);
    check("record second",paint(&record,op,(rmgui_rect_t){11,7,49,43},from,to,stops,count,RMGUI_DRAW_MODE_OVER) == 0);
    check("direct second",paint(&cpu,op,(rmgui_rect_t){11,7,49,43},from,to,stops,count,RMGUI_DRAW_MODE_OVER) == 0);
    check("finish",rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    rmgui_draw_stream_t copy=stream;
    fb.pixels=replayed;
    check("CPU replay",rmgui_target_submit(&copy,&fb,NULL,0) == RMGUI_TARGET_OK);
    check("CPU direct equals replay byte exact",difference(direct,replayed,tolerances[TOL_EXACT]) == 0);
#if RMGUI_FX_INTEGRATED
    integrated_render(&stream,op,variant);
#endif
    g->draw_count=0;
    for (size_t i=0;i<stream.command_count;++i)
        check("encode",gradient_encode(g,&stream,&commands[i],NULL) == RMGUI_REPLAY_OK);
    char name[128];
    snprintf(name,sizeof name,"op%u-case%d-direct",op,variant); artifact(name,direct);
    snprintf(name,sizeof name,"op%u-case%d-replay",op,variant); artifact(name,replayed);
    for (size_t i=0;i<g->draw_count;++i) {
        source_oracle(g,&stream,&commands[i]); render(g,i,1,1,0);
        snprintf(name,sizeof name,"op%u-case%d-source%zu",op,variant,i);
        check(name,difference(actual,expected,tolerances[TOL_EXACT]) == 0); artifact(name,actual);
        snprintf(name,sizeof name,"op%u-case%d-source%zu-oracle",op,variant,i);
        artifact(name,expected);
    }
    render(g,0,g->draw_count,0,0);
    snprintf(name,sizeof name,"op%u-case%d-blend",op,variant);
    check(name,difference(actual,direct,tolerances[op]) == 0); artifact(name,actual);
    if (variant == 0) {
        gradient_state_t *state=rmgui__replay_family_state(g,op);
        replay_draw_t saved=g->draws[1];
        rmgui_gradient_gradient_fragment_t saved_record=state->records[1];
        for (int mutation=1;mutation<=7;++mutation) {
            size_t n=g->draw_count;
            if (mutation == 1) --n;
            if (mutation == 3) ++g->draws[1].clip.x;
            if (mutation == 4) state->records[1].origin_bits[0]+=13*65536;
            if (mutation == 5) --g->draws[1].clip.w;
            if (mutation == 6) g->draws[1].blend=1;
            if (mutation == 7) state->records[1]=state->records[0];
            render(g,0,n,0,mutation);
            snprintf(name,sizeof name,"op%u-negative-%d",op,mutation);
            check(name,difference(actual,direct,tolerances[op]) != 0);
            g->draws[1]=saved; state->records[1]=saved_record;
        }
    }
    rmgui_target_discard(&stream);
}

static void limits(rmgui_replay_t *g, unsigned op)
{
    rmgui_draw_command_t command;
    unsigned char payload[128];
    rmgui_draw_stream_t stream={.commands=&command,.command_capacity=1,
        .payload=payload,.payload_capacity=sizeof payload};
    rmgui_target_t target=rmgui_target_record(&stream,WIDTH,HEIGHT);
    rmgui_gradient_stop_t stops[]={{0,{255,17,33,255}},{65535,{7,99,233,113}}};
    check("limits record",paint(&target,op,(rmgui_rect_t){0,0,WIDTH,HEIGHT},
        (rmgui_draw_point_t){0,0},(rmgui_draw_point_t){65536,65536},
        stops,2,RMGUI_DRAW_MODE_OVER) == 0);
    check("limits seal",rmgui_target_finish(&stream) == RMGUI_TARGET_OK);
    g->draw_count=g->desc.instances;
    check("capacity atomic refusal",gradient_encode(g,&stream,&command,NULL) ==
        RMGUI_REPLAY_STORAGE_EXHAUSTED && g->draw_count == g->desc.instances);
    g->draw_count=0;
    int width=g->width;
    g->width=8388609;
    check("named coordinate refusal",gradient_preflight(g,&stream,&command,NULL) ==
        RMGUI_REPLAY_REFUSED && g->refused_operation &&
        !strcmp(g->refused_operation,op == 24 ? "GRADIENT_LINEAR" : "GRADIENT_RADIAL"));
    g->width=width;
    unsigned char saved=command.data[0];
    memset(command.data,255,4);
    check("invalid payload atomic refusal",gradient_encode(g,&stream,&command,NULL) ==
        RMGUI_REPLAY_INVALID && g->draw_count == 0);
    command.data[0]=saved; command.data[1]=command.data[2]=command.data[3]=0;
    command.clip.w=0;
    check("empty coverage",gradient_encode(g,&stream,&command,NULL) == RMGUI_REPLAY_OK &&
        g->draw_count == 0);
    rmgui_target_discard(&stream);
}

int main(int argc, char **argv)
{
    if (argc == 3 && !strcmp(argv[1],"--output")) output_directory=argv[2];
    else if (argc != 1) return 2;
    if (!context_open()) { fprintf(stderr,"context creation failed\n"); return 1; }
    sg_setup(&(sg_desc){.logger.func=logger,
        .allocator={.alloc_fn=tracked_alloc,.free_fn=tracked_free},
        .environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,.depth_format=SG_PIXELFORMAT_NONE,.sample_count=1}});
    image=sg_make_image(&(sg_image_desc){.width=WIDTH,.height=HEIGHT,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    static const float corners[]={0,0,1,0,0,1,0,1,1,0,1,1};
    replay_draw_t draws[8]; gradient_state_t state={0};
    rmgui_replay_t g={.desc.instances=8,.width=WIDTH,.height=HEIGHT,
        .damage={0,0,WIDTH,HEIGHT},.draws=draws};
    g.y_sign=sg_query_features().origin_top_left ? -1.0f : 1.0f;
    g.corners=sg_make_buffer(&(sg_buffer_desc){.data={corners,sizeof corners}});
    g.family_state[RMGUI_CMD_GRADIENT_LINEAR]=&state;
    g.family_state[RMGUI_CMD_GRADIENT_RADIAL]=&state;
    check("family create",gradient_create(&g,&state) == RMGUI_REPLAY_OK);
    sg_pipeline_desc source=gradient_pipeline(state.shader,0);
    source.colors[0].blend.enabled=false;
    source_pipeline=sg_make_pipeline(&source);
    check("source pipeline",sg_query_pipeline_state(source_pipeline) == SG_RESOURCESTATE_VALID);
#if RMGUI_FX_INTEGRATED
    const rmgui_replay_desc_t description={.instances=8,.resources=2,.upload_bytes=4096,
        .atlas_width=16,.atlas_height=16,.glyphs=4,.resource_width=WIDTH,.resource_height=HEIGHT};
    check("integrated public create",rmgui_replay_create(&integrated_replay,&description) == RMGUI_REPLAY_OK);
    printf("gradient mode=integrated-real-core-and-archive-family\n");
#else
    printf("gradient mode=standalone-family\n");
#endif
    allocation_locked=1;
    if (!failures) {
        for (unsigned op=24;op<=25;++op)
            for (int variant=0;variant<8;++variant) run_case(&g,op,variant);
        for (unsigned op=24;op<=25;++op) limits(&g,op);
    }
    check("GL errors",glGetError() == GL_NO_ERROR);
    check("sokol errors",log_errors == 0);
    check("no allocation after create",late_allocations == 0);
    allocation_locked=0;
#if RMGUI_FX_INTEGRATED
    rmgui_replay_release(integrated_replay);
#endif
    sg_destroy_pipeline(source_pipeline); gradient_release(&g,&state);
    sg_destroy_buffer(g.corners); sg_destroy_view(attachment); sg_destroy_image(image);
    sg_shutdown(); context_close();
    printf("%s gradient differential failures=%u\n",failures ? "FAIL" : "PASS",failures);
    return failures ? 1 : 0;
}
