#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#define SOKOL_TRACE_HOOKS
#include "gpu_replay_internal.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 16
#define H 12
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#x); exit(1); } } while (0)
static EGLDisplay display;
static EGLContext context;
static EGLSurface surface;
static unsigned errors;
static size_t draws, copies, passes;
static rmgui_replay_t *replay;
static sg_image output;
static sg_view attachment;
static unsigned char placeholders[2][4*3*4], colors[2][4*3*4];
static unsigned char expected[W*H*4], actual[W*H*4];
static rmgui_fb_t sources[2]={{4,3,placeholders[0]},{4,3,placeholders[1]}};
static rmgui_replay_external_t bindings[2];
static rmgui_draw_command_t commands[16];
static rmgui_draw_resource_t resources[8192];
static union { max_align_t align; unsigned char bytes[131072]; } payload;
static rmgui_draw_stream_t stream;
static void logger(const char *tag,uint32_t level,uint32_t item,const char *message,
    uint32_t line,const char *file,void *user)
{
    (void)item;(void)line;(void)file;(void)user;
    if (level<=1) ++errors;
    fprintf(stderr,"%s %u %s\n",tag,(unsigned)level,message ? message : "");
}
static void trace_draw(int base,int count,int instances,void *user)
{ (void)base;(void)count;(void)instances;(void)user;++draws; }
static void trace_draw_ex(int base,int count,int instances,int vertex,int instance,void *user)
{ (void)vertex;(void)instance;trace_draw(base,count,instances,user); }
static void trace_copy(const sg_copy_buffer_to_image_desc *desc,void *user)
{ (void)desc;(void)user;++copies; }
static void trace_pass(const sg_pass *pass,void *user)
{ (void)pass;(void)user;++passes; }
static void open_context(void)
{
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_display=
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    display=get_display ? get_display(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL) : EGL_NO_DISPLAY;
    EGLint major,minor,count;
    EGLConfig config;
#if defined(SOKOL_GLES3)
    const EGLint api=EGL_OPENGL_ES_API, renderable=EGL_OPENGL_ES3_BIT;
    const EGLint context_attrs[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
#else
    const EGLint api=EGL_OPENGL_API, renderable=EGL_OPENGL_BIT;
    const EGLint context_attrs[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,3,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
#endif
    const EGLint config_attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,renderable,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    const EGLint surface_attrs[]={EGL_WIDTH,W,EGL_HEIGHT,H,EGL_NONE};
    CHECK(display!=EGL_NO_DISPLAY && eglInitialize(display,&major,&minor));
    CHECK(eglBindAPI((EGLenum)api));
    CHECK(eglChooseConfig(display,config_attrs,&config,1,&count) && count==1);
    context=eglCreateContext(display,config,EGL_NO_CONTEXT,context_attrs);
    surface=eglCreatePbufferSurface(display,config,surface_attrs);
    CHECK(context!=EGL_NO_CONTEXT && surface!=EGL_NO_SURFACE);
    CHECK(eglMakeCurrent(display,surface,surface,context));
    printf("GL version=%s\nGL renderer=%s\n",(const char *)glGetString(GL_VERSION),
        (const char *)glGetString(GL_RENDERER));
}
static rmgui_target_t reset(void)
{
    memset(&stream,0,sizeof stream);
    stream=(rmgui_draw_stream_t){.commands=commands,.command_capacity=16,
        .resources=resources,.resource_capacity=8192,.payload=payload.bytes,
        .payload_capacity=sizeof payload.bytes};
    return rmgui_target_record(&stream,W,H);
}
static void record_images(int reverse)
{
    rmgui_target_t t=reset();
    for (int i=0;i<2;++i) {
        int n=reverse ? 1-i : i;
        rmgui_fb_blit_to(&t,&sources[n],2+n*2,3+n);
    }
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
}
static rmgui_replay_prepare_desc_t frame(size_t count)
{
    return (rmgui_replay_prepare_desc_t){.width=W,.height=H,
        .external_resources=bindings,.external_resource_count=count};
}
static rmgui_replay_result_t consume(void)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.store_action=SG_STOREACTION_STORE,
            .clear_value={0,0,0,0}}});
    rmgui_replay_result_t r=rmgui_replay_consume(replay);
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,actual);
    sg_end_pass();
    sg_commit();
    return r;
}
static int matches(void)
{
    for (int y=0;y<H;++y)
        if (memcmp(actual+(size_t)(H-1-y)*W*4,expected+(size_t)y*W*4,W*4)) return 0;
    return 1;
}
static void refused(const char *name,rmgui_replay_prepare_desc_t desc)
{
    record_images(0);
    size_t before_draws=draws,before_copies=copies,before_passes=passes;
    rmgui_replay_stats_t before=rmgui_replay_stats(replay);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_INVALID);
    rmgui_replay_stats_t after=rmgui_replay_stats(replay);
    CHECK(draws==before_draws && copies==before_copies && passes==before_passes);
    CHECK(!memcmp(&before,&after,sizeof before) && stream.phase==2);
    printf("PASS external/%s atomic refusal\n",name);
}
static void record_solids(size_t count)
{
    rmgui_target_t t=reset();
    for (size_t i=0;i<count;++i)
        rmgui_draw_fill_rect_to(&t,(rmgui_rect_t){1+(int)i*3,1,2,2},
            (rmgui_color_t){17,31,73,255});
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
    CHECK(stream.command_count==count);
}
static void check_same_status(rmgui_replay_status_t a,rmgui_replay_status_t b)
{
    CHECK(a.result==b.result && a.capacity==b.capacity && a.opcode==b.opcode &&
        a.command_index==b.command_index && a.instances==b.instances &&
        a.resources==b.resources && a.images==b.images && a.upload_bytes==b.upload_bytes);
}
static void prepare_status_tests(void)
{
    const rmgui_replay_capacity_t kinds[]={RMGUI_REPLAY_CAPACITY_INSTANCES,
        RMGUI_REPLAY_CAPACITY_RESOURCES,RMGUI_REPLAY_CAPACITY_IMAGES,
        RMGUI_REPLAY_CAPACITY_UPLOAD};
    size_t image_bytes=(sg_query_features().copy_buffer_to_image_relaxed_bytes_per_row ?
        (size_t)4*4 : 256)*3;
    for (size_t i=0;i<sizeof kinds/sizeof kinds[0];++i) {
        rmgui_replay_capacity_t kind=kinds[i];
        rmgui_replay_desc_t limits={.instances=2,.resources=2,.image_resources=2,
            .upload_bytes=4096,.glyphs=1,.atlas_width=8,.atlas_height=8,
            .resource_width=W,.resource_height=H};
        if (kind==RMGUI_REPLAY_CAPACITY_INSTANCES) limits.instances=1;
        if (kind==RMGUI_REPLAY_CAPACITY_RESOURCES)
            limits.resources=limits.image_resources=1;
        if (kind==RMGUI_REPLAY_CAPACITY_IMAGES) limits.image_resources=1;
        if (kind==RMGUI_REPLAY_CAPACITY_UPLOAD) limits.upload_bytes=image_bytes;
        rmgui_replay_t *small=NULL;
        CHECK(rmgui_replay_create(&small,&limits)==RMGUI_REPLAY_OK);
        if (kind==RMGUI_REPLAY_CAPACITY_INSTANCES) record_solids(2);
        else record_images(0);
        rmgui_replay_prepare_desc_t desc=frame(0);
        size_t before_draws=draws,before_copies=copies,before_passes=passes;
        CHECK(rmgui_replay_prepare(small,&stream,&desc)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
        rmgui_replay_status_t status=rmgui_replay_status(small);
        CHECK(status.result==RMGUI_REPLAY_STORAGE_EXHAUSTED && status.capacity==kind);
        CHECK(status.opcode==(kind==RMGUI_REPLAY_CAPACITY_INSTANCES ?
            RMGUI_CMD_RECT : RMGUI_CMD_BLIT));
        CHECK(status.command_index==1);
        CHECK(status.instances==(kind==RMGUI_REPLAY_CAPACITY_INSTANCES ? 1 : 0));
        CHECK(status.resources==(kind==RMGUI_REPLAY_CAPACITY_INSTANCES ||
            kind==RMGUI_REPLAY_CAPACITY_RESOURCES ? 0 : 2));
        CHECK(status.images==(kind==RMGUI_REPLAY_CAPACITY_IMAGES ? 1 :
            kind==RMGUI_REPLAY_CAPACITY_UPLOAD ? 2 : 0));
        CHECK(status.upload_bytes==(kind==RMGUI_REPLAY_CAPACITY_IMAGES ||
            kind==RMGUI_REPLAY_CAPACITY_UPLOAD ? image_bytes : 0));
        CHECK(draws==before_draws && copies==before_copies && passes==before_passes);
        rmgui_replay_cancel(small);
        check_same_status(status,rmgui_replay_status(small));
        record_solids(1);
        CHECK(rmgui_replay_prepare(small,&stream,&desc)==RMGUI_REPLAY_OK);
        status=rmgui_replay_status(small);
        CHECK(status.result==RMGUI_REPLAY_OK && status.capacity==RMGUI_REPLAY_CAPACITY_NONE);
        CHECK(status.opcode==RMGUI_CMD_COUNT && status.command_index==SIZE_MAX);
        CHECK(status.instances==1 && !status.resources && !status.images && !status.upload_bytes);
        if (kind==RMGUI_REPLAY_CAPACITY_INSTANCES) {
            CHECK(rmgui_replay_prepare(small,&stream,&desc)==RMGUI_REPLAY_STATE);
            status=rmgui_replay_status(small);
            CHECK(status.result==RMGUI_REPLAY_STATE && status.capacity==RMGUI_REPLAY_CAPACITY_NONE);
            CHECK(status.opcode==RMGUI_CMD_COUNT && status.command_index==SIZE_MAX);
            CHECK(!status.instances && !status.resources && !status.images && !status.upload_bytes);
            rmgui_replay_cancel(small);
            record_solids(1);
            desc.width=0;
            CHECK(rmgui_replay_prepare(small,&stream,&desc)==RMGUI_REPLAY_ARGS);
            status=rmgui_replay_status(small);
            CHECK(status.result==RMGUI_REPLAY_ARGS && status.capacity==RMGUI_REPLAY_CAPACITY_NONE);
            CHECK(status.opcode==RMGUI_CMD_COUNT && status.command_index==SIZE_MAX);
            CHECK(!status.instances && !status.resources && !status.images && !status.upload_bytes);
            rmgui_target_discard(&stream);
        }
        rmgui_replay_release(small);
    }
    puts("PASS external/prepare-status capacity-kind command counters cancel reset args state");
}
int main(void)
{
    open_context();
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=64,.view_pool_size=128});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .copy_buffer_to_image=trace_copy,.begin_pass=trace_pass});
    output=sg_make_image(&(sg_image_desc){.width=W,.height=H,.usage.color_attachment=true,
        .pixel_format=SG_PIXELFORMAT_RGBA8});
    attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=output});
    CHECK(sg_query_view_state(attachment)==SG_RESOURCESTATE_VALID);
    rmgui_replay_desc_t capacity={.instances=32,.resources=8192,.image_resources=2,
        .upload_bytes=2*1024*1024,.glyphs=4096,.atlas_width=256,.atlas_height=256,
        .resource_width=W,.resource_height=H};
    CHECK(rmgui_replay_create(&replay,&capacity)==RMGUI_REPLAY_OK);
    CHECK(replay->desc.image_resources==2);
    for (int n=0;n<2;++n) {
        for (int y=0;y<3;++y) for (int x=0;x<4;++x) {
            unsigned char *p=colors[n]+(y*4+x)*4;
            p[0]=(unsigned char)(31+n*91+x*13);p[1]=(unsigned char)(17+y*73);
            p[2]=(unsigned char)(219-n*47-x*11);p[3]=255;
        }
        unsigned char flipped[sizeof colors[0]];
        for (int y=0;y<3;++y) memcpy(flipped+y*16,colors[n]+(2-y)*16,16);
        sg_image image=sg_make_image(&(sg_image_desc){.width=4,.height=3,
            .pixel_format=SG_PIXELFORMAT_RGBA8,
            .data.mip_levels[0]={n ? flipped : colors[n],sizeof colors[n]}});
        sg_view view=sg_make_view(&(sg_view_desc){.texture.image=image});
        bindings[n]=(rmgui_replay_external_t){&sources[n],image,view,4,3,n};
        CHECK(sg_query_view_state(view)==SG_RESOURCESTATE_VALID);
    }
    rmgui_fb_t cpu={W,H,expected};
    rmgui_target_t target=rmgui_target_cpu(&cpu);
    for (int n=0;n<2;++n) {
        rmgui_fb_t real={4,3,colors[n]};
        rmgui_fb_blit_to(&target,&real,2+n*2,3+n);
    }
    rmgui_replay_external_t saved[2];memcpy(saved,bindings,sizeof saved);
    bindings[0]=saved[1];bindings[1]=saved[0];
    record_images(0);rmgui_replay_prepare_desc_t desc=frame(2);
    size_t before_copies=copies;
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    CHECK(copies==before_copies);
    CHECK(consume()==RMGUI_REPLAY_OK && matches());
    puts("PASS external/identity-not-table-order orientation overlap zero-CPU-upload");
    memcpy(bindings,saved,sizeof saved);
    record_images(1);desc=frame(2);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    CHECK(consume()==RMGUI_REPLAY_OK && !matches());
    puts("PASS external/wrong-command-order pixel discriminator");
    bindings[0].image=saved[1].image;bindings[0].view=saved[1].view;bindings[0].v_up=1;
    bindings[1].image=saved[0].image;bindings[1].view=saved[0].view;bindings[1].v_up=0;
    record_images(0);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    CHECK(consume()==RMGUI_REPLAY_OK && !matches());
    puts("PASS external/substituted-image pixel discriminator");
    memcpy(bindings,saved,sizeof saved);
    record_images(0);desc=frame(1);before_copies=copies;
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    CHECK(copies==before_copies+1 && consume()==RMGUI_REPLAY_OK && !matches());
    puts("PASS external/missing-entry retains CPU-upload contract");
    desc=frame(2);
    record_images(0);
    rmgui_replay_prepare_desc_t missing=desc;missing.external_resources=NULL;
    CHECK(rmgui_replay_prepare(replay,&stream,&missing)==RMGUI_REPLAY_ARGS);
    rmgui_target_discard(&stream);
    puts("PASS external/missing-counted-table rejected");
    rmgui_fb_t stale=sources[0];bindings[0].source=&stale;refused("stale-identity",desc);
    memcpy(bindings,saved,sizeof saved);bindings[0].width=3;refused("wrong-extent",desc);
    memcpy(bindings,saved,sizeof saved);bindings[0].view=saved[1].view;refused("wrong-view",desc);
    memcpy(bindings,saved,sizeof saved);bindings[1]=bindings[0];refused("duplicate",desc);
    memcpy(bindings,saved,sizeof saved);bindings[0].image=(sg_image){0};refused("missing-image",desc);
    memcpy(bindings,saved,sizeof saved);
    sg_view wrong_extent=sg_make_view(&(sg_view_desc){.texture.image=output});
    CHECK(sg_query_view_state(wrong_extent)==SG_RESOURCESTATE_VALID);
    bindings[0].image=output;bindings[0].view=wrong_extent;refused("wrong-image-extent",desc);
    sg_destroy_view(wrong_extent);
    memcpy(bindings,saved,sizeof saved);
    sg_image srgb=sg_make_image(&(sg_image_desc){.width=4,.height=3,
        .pixel_format=SG_PIXELFORMAT_SRGB8A8,.data.mip_levels[0]={colors[0],sizeof colors[0]}});
    sg_view srgb_view=sg_make_view(&(sg_view_desc){.texture.image=srgb});
    CHECK(sg_query_view_state(srgb_view)==SG_RESOURCESTATE_VALID);
    bindings[0].image=srgb;bindings[0].view=srgb_view;refused("sRGB-decode",desc);
    sg_destroy_view(srgb_view);sg_destroy_image(srgb);
    memcpy(bindings,saved,sizeof saved);record_images(0);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    bindings[0]=saved[1];bindings[1]=saved[0];
    CHECK(consume()==RMGUI_REPLAY_OK && matches());
    puts("PASS external/table-reorder preserves identity");
    memcpy(bindings,saved,sizeof saved);record_images(0);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    bindings[0].image=saved[1].image;bindings[0].view=saved[1].view;
    size_t before_draws=draws;
    CHECK(consume()==RMGUI_REPLAY_INVALID && draws==before_draws);
    rmgui_replay_cancel(replay);
    puts("PASS external/consume-substitution refuses before draw");
    memcpy(bindings,saved,sizeof saved);
    sg_image expired=sg_make_image(&(sg_image_desc){.width=4,.height=3,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.data.mip_levels[0]={colors[0],sizeof colors[0]}});
    sg_view expired_view=sg_make_view(&(sg_view_desc){.texture.image=expired});
    CHECK(sg_query_view_state(expired_view)==SG_RESOURCESTATE_VALID);
    bindings[0].image=expired;bindings[0].view=expired_view;
    record_images(0);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    sg_destroy_image(expired);before_draws=draws;
    CHECK(consume()==RMGUI_REPLAY_INVALID && draws==before_draws);
    rmgui_replay_cancel(replay);sg_destroy_view(expired_view);
    puts("PASS external/expired-image refuses before draw");
    memcpy(bindings,saved,sizeof saved);record_images(0);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    sg_destroy_view(bindings[0].view);before_draws=draws;
    CHECK(consume()==RMGUI_REPLAY_INVALID && draws==before_draws);
    rmgui_replay_cancel(replay);
    puts("PASS external/expired-view refuses before draw");
    rmgui_target_t glyph_target=reset();
    unsigned char coverage=173;
    CHECK(rmgui_target_glyph(&glyph_target,1,1,1,&coverage,1,1,1,0,0)!=UINT32_MAX);
    for (size_t i=1;i<4096;++i) resources[i]=resources[0];
    stream.resource_count=4096;
    CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
    desc=frame(0);
    CHECK(stream.resource_count==4096);
    CHECK(rmgui_replay_prepare(replay,&stream,&desc)==RMGUI_REPLAY_OK);
    CHECK(replay->texture_count==2 && consume()==RMGUI_REPLAY_OK);
    puts("PASS external/4096-glyph-resource-map two-image-capacity small-sg-pools");
    rmgui_replay_release(replay);
    prepare_status_tests();
    CHECK(sg_query_image_state(saved[0].image)==SG_RESOURCESTATE_VALID);
    CHECK(sg_query_image_state(saved[1].image)==SG_RESOURCESTATE_VALID);
    CHECK(sg_query_view_state(saved[1].view)==SG_RESOURCESTATE_VALID);
    sg_destroy_image(saved[0].image);sg_destroy_view(saved[1].view);sg_destroy_image(saved[1].image);
    sg_destroy_view(attachment);sg_destroy_image(output);
    CHECK(glGetError()==GL_NO_ERROR && errors==0);
    sg_shutdown();
    CHECK(eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    CHECK(eglDestroySurface(display,surface) && eglDestroyContext(display,context));
    CHECK(eglTerminate(display));
    puts("PASS external/host-ownership zero-backend-errors");
    return 0;
}
