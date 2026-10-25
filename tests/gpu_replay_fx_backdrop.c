#define _POSIX_C_SOURCE 200809L
#if !defined(SOKOL_GLCORE) && !defined(SOKOL_GLES3)
#define SOKOL_GLCORE
#endif
#define SOKOL_IMPL
#include "../rmgui/gpu/gpu_replay_fx_backdrop.c"
#include "target_effects.h"
#include "target_layer.h"
#include "gpu_replay_tolerances.h"
extern const replay_op_hooks_t rmgui__replay_invert_hooks;
const replay_op_hooks_t *const rmgui__replay_op_table[RMGUI_CMD_COUNT]={
    [RMGUI_CMD_REPLACE]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_LAYER]=&rmgui__replay_core_hooks,
    [RMGUI_CMD_INVERT]=&rmgui__replay_invert_hooks,
    [RMGUI_CMD_BACKDROP_RADIAL]=&rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_BACKDROP_NOISE]=&rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_BACKDROP_TILE]=&rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_EMBOSS]=&rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_PARTICLES]=&rmgui__replay_backdrop_hooks,
    [RMGUI_CMD_MASK_FILL]=&rmgui__replay_backdrop_hooks};
const char *const rmgui__replay_op_names[RMGUI_CMD_COUNT]={
    [RMGUI_CMD_BACKDROP_RADIAL]="BACKDROP_RADIAL",[RMGUI_CMD_BACKDROP_NOISE]="BACKDROP_NOISE",
    [RMGUI_CMD_BACKDROP_TILE]="BACKDROP_TILE",[RMGUI_CMD_EMBOSS]="EMBOSS",
    [RMGUI_CMD_PARTICLES]="PARTICLES",[RMGUI_CMD_MASK_FILL]="MASK_FILL"};
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/html5.h>
EM_JS(int,rmgui__backdrop_web_identity,(void),{
    var extension=GLctx.getExtension('WEBGL_debug_renderer_info');
    if(!extension)return 0;
    var renderer=GLctx.getParameter(extension.UNMASKED_RENDERER_WEBGL);
    out('GL unmasked renderer='+renderer);
    return renderer.indexOf('SwiftShader')>=0;
})
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif
#include <stdio.h>
#define W 96
#define H 72
#define BYTES (W*H*4)
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"FAIL %s:%d %s\n",__FILE__,__LINE__,#x); exit(1); } } while(0)
static unsigned errors;
#ifdef RMGUI_BACKDROP_ALLOC_GUARD
static int allocation_guard;
void *__real_malloc(size_t);
void *__real_calloc(size_t,size_t);
void *__real_realloc(void *,size_t);
void *__wrap_malloc(size_t size) { CHECK(!allocation_guard);return __real_malloc(size); }
void *__wrap_calloc(size_t count,size_t size) { CHECK(!allocation_guard);return __real_calloc(count,size); }
void *__wrap_realloc(void *p,size_t size) { CHECK(!allocation_guard);return __real_realloc(p,size); }
#else
static int allocation_guard;
#endif
static void logger(const char *tag,uint32_t level,uint32_t item,const char *message,
    uint32_t line,const char *file,void *data)
{
    (void)data;
    if(level<=1) ++errors;
    fprintf(stderr,"%s %u %u %s %s:%u\n",tag,level,item,message?message:"",file?file:"",line);
}
#ifdef __EMSCRIPTEN__
static EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context;
#else
static EGLDisplay display;
static EGLContext context;
static EGLSurface surface;
#endif
static void context_open(void)
{
#ifdef __EMSCRIPTEN__
    EmscriptenWebGLContextAttributes a; emscripten_webgl_init_context_attributes(&a);
    a.majorVersion=2; a.alpha=EM_TRUE; a.depth=EM_FALSE; a.antialias=EM_FALSE;
    context=emscripten_webgl_create_context("#canvas",&a);
    CHECK(context>0 && emscripten_webgl_make_context_current(context)==EMSCRIPTEN_RESULT_SUCCESS);
#else
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform=(PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    CHECK(platform!=NULL); display=platform(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL);
    EGLint major,minor,count; EGLConfig config;
    CHECK(eglInitialize(display,&major,&minor));
#if defined(SOKOL_GLES3)
    CHECK(eglBindAPI(EGL_OPENGL_ES_API));
    const EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,3,EGL_NONE};
    const EGLint render=EGL_OPENGL_ES3_BIT;
#else
    CHECK(eglBindAPI(EGL_OPENGL_API));
    const EGLint ca[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,5,
        EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    const EGLint render=EGL_OPENGL_BIT;
#endif
    const EGLint cfg[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,render,
        EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    CHECK(eglChooseConfig(display,cfg,&config,1,&count) && count==1);
    context=eglCreateContext(display,config,EGL_NO_CONTEXT,ca); CHECK(context!=EGL_NO_CONTEXT);
    const EGLint sa[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};
    surface=eglCreatePbufferSurface(display,config,sa);
    CHECK(surface!=EGL_NO_SURFACE && eglMakeCurrent(display,surface,surface,context));
#endif
    printf("GL version=%s\nGL renderer=%s\n",glGetString(GL_VERSION),glGetString(GL_RENDERER));
#ifdef __EMSCRIPTEN__
    CHECK(rmgui__backdrop_web_identity());
#endif
}
static void context_close(void)
{
#ifdef __EMSCRIPTEN__
    emscripten_webgl_destroy_context(context);
#else
    CHECK(eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT));
    CHECK(eglDestroySurface(display,surface)); CHECK(eglDestroyContext(display,context)); CHECK(eglTerminate(display));
#endif
}
static rmgui__gpu_texture_t texture(int width,int height,int channels,const void *bytes,int target)
{
    rmgui__gpu_texture_t t={.width=width,.height=height,.channels=channels,.v_up=target,
        .allocated_width=width,.allocated_height=height,.allocated_channels=channels};
    sg_image_desc d={.width=width,.height=height,.pixel_format=channels==1?SG_PIXELFORMAT_R8:SG_PIXELFORMAT_RGBA8};
    if(target) d.usage.color_attachment=true;
    else d.data.mip_levels[0]=(sg_range){bytes,(size_t)width*(size_t)height*(size_t)channels};
    t.image=sg_make_image(&d); CHECK(sg_query_image_state(t.image)==SG_RESOURCESTATE_VALID);
    t.view=sg_make_view(&(sg_view_desc){.texture.image=t.image});
    if(target) t.attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=t.image});
    return t;
}
static void destroy(rmgui__gpu_texture_t *t)
{
    if(t->attachment.id) sg_destroy_view(t->attachment);
    sg_destroy_view(t->view); sg_destroy_image(t->image); memset(t,0,sizeof *t);
}
static void begin(rmgui__gpu_texture_t *t,int clear)
{
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=t->attachment,
        .action.colors[0]={.load_action=clear?SG_LOADACTION_CLEAR:SG_LOADACTION_LOAD,
        .store_action=SG_STOREACTION_STORE,.clear_value={29.0f/255,53.0f/255,71.0f/255,113.0f/255}}});
}
static void gpu_copy(rmgui__gpu_texture_t *dst,rmgui__gpu_texture_t *src)
{
    GLuint fbo[2]; glGenFramebuffers(2,fbo);
    sg_gl_image_info from=sg_gl_query_image_info(src->image),to=sg_gl_query_image_info(dst->image);
    glBindFramebuffer(GL_READ_FRAMEBUFFER,fbo[0]);
    glFramebufferTexture2D(GL_READ_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,from.tex[from.active_slot],0);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fbo[1]);
    glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,to.tex[to.active_slot],0);
    glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(0,0,W,H,0,0,W,H,GL_COLOR_BUFFER_BIT,GL_NEAREST);
    CHECK(glGetError()==GL_NO_ERROR);
    glBindFramebuffer(GL_FRAMEBUFFER,0); glDeleteFramebuffers(2,fbo); sg_reset_state_cache();
}
static rmgui_backdrop_palette_t palettes[2];
static unsigned char tile_bytes[7*5*4],mask_bytes[9*7];
static rmgui_fb_t tile={7,5,tile_bytes};
static rmgui_mask_t mask={9,7,mask_bytes};
static rmgui_particle_t particles[4];
static rmgui_draw_command_t commands[8];
static rmgui_draw_resource_t resources[8];
static union { max_align_t align; unsigned char bytes[8192]; } payload;
static rmgui_draw_stream_t stream;
static unsigned char reference[BYTES],direct[BYTES],output[BYTES];
static const rmgui_rect_t all={0,0,W,H},area={-3,5,91,61};
static rmgui_color_t ink(int i,int opaque)
{ return (rmgui_color_t){(uint8_t)(i?37:229),(uint8_t)(i?211:67),(uint8_t)(i?149:191),(uint8_t)(opaque?255:(i?143:197))}; }
static void fixtures(int opaque)
{
    for(int j=0;j<2;++j) for(int i=0;i<256;++i)
        palettes[j].colors[i]=(rmgui_color_t){(uint8_t)(i*73+j*11),(uint8_t)(i*31+j*67),
            (uint8_t)(i*113+j*19),(uint8_t)(opaque?255:(i*17+23)%256)};
    for(int i=0;i<35;++i) {
        unsigned a=opaque?255:(unsigned)(i*37+11)%256;
        tile_bytes[i*4]=(uint8_t)((i*19%256)*a/255);
        tile_bytes[i*4+1]=(uint8_t)((i*67%256)*a/255);
        tile_bytes[i*4+2]=(uint8_t)((i*43%256)*a/255); tile_bytes[i*4+3]=(uint8_t)a;
    }
    for(int i=0;i<63;++i) mask_bytes[i]=(unsigned char)(opaque?255:(i*37+11)%256);
    for(int i=0;i<4;++i) particles[i]=(rmgui_particle_t){
        .x_q16=(36+i*4)*65536+17331,.y_q16=(31+i*2)*65536-8313,
        .vx_q16=(83-i*27)*65536,.vy_q16=(i*23-38)*65536,
        .spin_turns_q16=i*7133,.age_ms=(uint16_t)(opaque?0:i*53),.life_ms=721,
        .w=(uint8_t)(17-i*2),.h=(uint8_t)(13-i),.shape=(uint8_t)(i%3),.color=ink(i%2,opaque)};
}
static void paint(rmgui_target_t *t,int op,int mode,int opaque)
{
    for(int i=0;i<2;++i) {
        switch(op) {
        case 30:rmgui_backdrop_radial_to(t,area,24+i*25,21+i*17,37+i*12,&palettes[i],(rmgui_draw_mode_t)mode);break;
        case 31:rmgui_backdrop_noise_to(t,area,0xabcdef09u+(unsigned)i*0x193779u,3+i,-47+i*35,-31-i*19,&palettes[i],(rmgui_draw_mode_t)mode);break;
        case 32:rmgui_backdrop_tile_shaped_to(t,area,&tile,-15+i*7,17-i*12,&mask,(rmgui_draw_mode_t)mode);break;
        case 33:rmgui_draw_emboss_to(t,area,&mask,3+i,(rmgui_emboss_direction_t)(i?5:1),(rmgui_emboss_relief_t)i,ink(i,opaque),ink(!i,opaque),all);break;
        case 34: {
            rmgui_particle_t pool[4]; memcpy(pool,particles,sizeof pool);
            if(i) for(int j=0;j<4;++j) pool[j].color.r^=127;
            rmgui_particle_paint_to(t,(rmgui_rect_t){35,0,W-35,H},pool,4,
                (rmgui_draw_mode_t)mode,RMGUI_MOTION_EASE_IN_OUT_QUAD,137);break;
        }
        case 35:rmgui_mask_fill_to(t,area,all,&mask,ink(i,opaque));break;
        }
    }
}
static void initial(unsigned char *bytes)
{
    for(int i=0;i<W*H;++i) { bytes[i*4]=29;bytes[i*4+1]=53;bytes[i*4+2]=71;bytes[i*4+3]=113; }
}
static void record(int op,int mode,int opaque)
{
    fixtures(opaque); initial(reference); initial(direct);
    stream=(rmgui_draw_stream_t){.commands=commands,.command_capacity=8,.resources=resources,
        .resource_capacity=8,.payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
    rmgui_target_t target=rmgui_target_record(&stream,W,H);
    paint(&target,op,mode,opaque); CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
    rmgui_fb_t fb={W,H,direct}; target=rmgui_target_cpu(&fb); paint(&target,op,mode,opaque);
    rmgui_draw_resource_t saved[8]; memcpy(saved,resources,sizeof saved);
    fb.pixels=reference; CHECK(rmgui_target_submit(&stream,&fb,NULL,0)==RMGUI_TARGET_OK);
    memcpy(resources,saved,sizeof saved);
    CHECK(memcmp(reference,direct,BYTES)==0);
}
static void upload_resources(rmgui_replay_t *g,unsigned map[8],int stale)
{
    for(size_t i=0;i<stream.resource_count;++i) {
        rmgui_draw_resource_t *r=&resources[i]; map[i]=(unsigned)i;
        if(r->kind==RMGUI_RESOURCE_PINNED_MASK) {
            const rmgui_mask_t *m=r->borrowed;
            unsigned char changed[63]; memcpy(changed,m->coverage,sizeof changed);
            if(stale) for(size_t j=0;j<sizeof changed;++j) changed[j]^=255;
            g->store->textures[i]=texture(m->width,m->height,1,stale?changed:m->coverage,0);
        } else {
            const rmgui_fb_t *fb=r->borrowed;
            unsigned char changed[140]; memcpy(changed,fb->pixels,sizeof changed);
            if(stale) for(size_t j=0;j<sizeof changed;++j) changed[j]^=127;
            g->store->textures[i]=texture(fb->width,fb->height,4,stale?changed:fb->pixels,0);
        }
    }
}
static void render(rmgui_replay_t *g,int exact,int fault)
{
    unsigned map[8]; upload_resources(g,map,fault==6);
    g->draw_count=0;
    allocation_guard=1;
    for(size_t i=0;i<stream.command_count;++i)
        CHECK(rmgui__replay_backdrop_hooks.encode(g,&stream,&commands[i],map)==RMGUI_REPLAY_OK);
    allocation_guard=0;
    family_t *f=rmgui__replay_family_state(g,30);
    if(fault==5) for(size_t i=0;i<g->draw_count;++i) {
        f->items[i].blend=REPLAY_ADD; f->items[i].effect.control[1]=1;
    }
    replay_vertex_t vertices[32];
    for(size_t i=0;i<g->draw_count;++i) vertices[i]=g->draws[i].vertex;
    g->instances=sg_make_buffer(&(sg_buffer_desc){.data={vertices,g->draw_count*sizeof vertices[0]}});
    rmgui__gpu_texture_t root[2]={texture(W,H,4,NULL,1),texture(W,H,4,NULL,1)};
    unsigned current=0; begin(&root[0],1);
    allocation_guard=1;
    if(!exact) rmgui__replay_backdrop_hooks.consume(g,0,g->draw_count,W,H);
    for(size_t i=0;exact && i<g->draw_count;++i) {
        if(exact) {
            sg_end_pass(); unsigned next=current^1u; gpu_copy(&root[next],&root[current]);
            begin(&root[next],0); rmgui__replay_backdrop_exact(g,i,W,H,root[current].view); current=next;
        }
    }
    allocation_guard=0;
    unsigned char bottom_up[BYTES]; glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,bottom_up);
    CHECK(glGetError()==GL_NO_ERROR);
    for(int y=0;y<H;++y) memcpy(output+y*W*4,bottom_up+(H-1-y)*W*4,W*4);
    sg_end_pass(); sg_commit(); destroy(&root[0]);destroy(&root[1]);
    sg_destroy_buffer(g->instances); g->instances=(sg_buffer){0};
    for(size_t i=0;i<stream.resource_count;++i) destroy(&g->store->textures[i]);
}
static unsigned difference(double *mean)
{
    unsigned max=0; size_t sum=0;
    for(size_t i=0;i<BYTES;++i) { unsigned d=(unsigned)abs((int)output[i]-reference[i]); if(d>max)max=d;sum+=d; }
    *mean=(double)sum/BYTES;return max;
}
static void negative(rmgui_replay_t *g,int op,int fault)
{
    record(op,0,0);
    if(fault==1) --stream.command_count;
    if(fault==2) { rmgui_draw_command_t c=commands[0];commands[0]=commands[1];commands[1]=c; }
    if(fault==3) ++commands[0].clip.x;
    if(fault==4) {
        if(op==30||op==31) {
            rmgui_target_array_args_t a;memcpy(&a,commands[0].data,sizeof a);
            rmgui_target_backdrop_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            if(op==31) { p.seed^=0x98761234u;p.offset_x+=7;memcpy(stream.payload+a.offset,&p,sizeof p); }
            else {
                rmgui_backdrop_palette_t *pal=(rmgui_backdrop_palette_t *)(stream.payload+p.palette_offset);
                rmgui_color_t first=pal->colors[0];memmove(pal->colors,pal->colors+1,255*sizeof first);pal->colors[255]=first;
            }
        } else if(op==32) {
            rmgui_target_array_args_t a;memcpy(&a,commands[0].data,sizeof a);
            rmgui_target_backdrop_tile_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            ++p.offset_x;memcpy(stream.payload+a.offset,&p,sizeof p);
        } else if(op==33) {
            rmgui_target_array_args_t a;memcpy(&a,commands[0].data,sizeof a);
            rmgui_target_emboss_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            p.direction=(rmgui_emboss_direction_t)((p.direction+4)%8);memcpy(stream.payload+a.offset,&p,sizeof p);
        } else if(op==34) {
            rmgui_target_array_args_t a;memcpy(&a,commands[0].data,sizeof a);
            rmgui_target_particles_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            ((rmgui_particle_t *)(stream.payload+p.pool_offset))[0].life_ms=0;
        } else if(op==35) {
            rmgui_target_basic_args_t p;memcpy(&p,commands[0].data,sizeof p);
            p.color.r^=127;memcpy(commands[0].data,&p,sizeof p);
        }
    }
    if(op==31 && fault>=7) {
        rmgui_target_array_args_t a;memcpy(&a,commands[0].data,sizeof a);
        rmgui_target_backdrop_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
        if(fault==7) p.seed^=0x98761234u;
        if(fault==8) p.offset_x+=7;
        if(fault==9) {
            rmgui_backdrop_palette_t *pal=(rmgui_backdrop_palette_t *)(stream.payload+p.palette_offset);
            rmgui_color_t first=pal->colors[0];memmove(pal->colors,pal->colors+1,255*sizeof first);pal->colors[255]=first;
        }
        memcpy(stream.payload+a.offset,&p,sizeof p);
    }
    if(fault==6 && (op==30||op==31||op==34)) {
        rmgui_target_array_args_t a;memcpy(&a,commands[0].data,sizeof a);
        if(op==34) {
            rmgui_target_particles_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            ((rmgui_particle_t *)(stream.payload+p.pool_offset))[1].color.r^=255;
        } else {
            rmgui_target_backdrop_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            rmgui_backdrop_palette_t *pal=(rmgui_backdrop_palette_t *)(stream.payload+p.palette_offset);
            for(int i=0;i<256;++i) pal->colors[i].r^=255;
        }
    }
    render(g,1,fault);
    double mean;unsigned max=difference(&mean);
    printf("NEGATIVE op=%d fault=%d max=%u mean=%.9f %s\n",op,fault,max,mean,max>1?"PASS":"FAIL");
    CHECK(max>1);
}
static void variant(rmgui_replay_t *g,int op,int value)
{
    record(op,0,0);
    for(size_t i=0;i<stream.command_count;++i) {
        rmgui_target_array_args_t a;memcpy(&a,commands[i].data,sizeof a);
        if(op==30||op==31) {
            rmgui_target_backdrop_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            if(op==30) p.radius=value;
            else { p.cell_log2=value;p.offset_x=-1073741817;p.offset_y=1073741821; }
            memcpy(stream.payload+a.offset,&p,sizeof p);
        } else if(op==33) {
            rmgui_target_emboss_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            p.direction=(rmgui_emboss_direction_t)value;p.depth_px=value%2?16383:7;
            memcpy(stream.payload+a.offset,&p,sizeof p);
        } else if(op==32) {
            rmgui_target_backdrop_tile_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            if(value) { p.offset_x=value;p.offset_y=-value; }
            p.shape_resource=UINT32_MAX;memcpy(stream.payload+a.offset,&p,sizeof p);
        }
    }
    rmgui_draw_resource_t saved[8];memcpy(saved,resources,sizeof saved);
    stream.phase=1;initial(reference);rmgui_fb_t fb={W,H,reference};
    CHECK(rmgui_target_submit(&stream,&fb,NULL,0)==RMGUI_TARGET_OK);
    memcpy(resources,saved,sizeof saved);
    render(g,1,0);double mean;CHECK(difference(&mean)==0);
    printf("PASS exact boundary variant op=%d value=%d max=0 mean=0\n",op,value);
}
static void refusals(rmgui_replay_t *g)
{
    unsigned map[8]={0};
    for(int op=30;op<=35;++op) {
        record(op,0,0);rmgui_target_array_args_t a;memcpy(&a,commands[0].data,sizeof a);
        if(op==30||op==31) {
            rmgui_target_backdrop_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            if(op==30)p.radius=4096;else p.offset_x=1073741825;
            memcpy(stream.payload+a.offset,&p,sizeof p);
        } else if(op==32) {
            rmgui_target_backdrop_tile_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            p.offset_x=16384;memcpy(stream.payload+a.offset,&p,sizeof p);
        } else if(op==33) {
            rmgui_target_emboss_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            p.depth_px=16384;memcpy(stream.payload+a.offset,&p,sizeof p);
        } else if(op==34) {
            rmgui_target_particles_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
            ((rmgui_particle_t *)(stream.payload+p.pool_offset))[0].x_q16=INT32_MAX;
        } else commands[0].rect.x=16384;
        g->draw_count=0;
        CHECK(encode(g,&stream,&commands[0],map)==RMGUI_REPLAY_REFUSED);
        CHECK(g->draw_count==0);
        printf("PASS atomic bound refusal op=%d\n",op);
    }
    record(34,0,0);g->draw_count=0;g->desc.instances=1;
    CHECK(encode(g,&stream,&commands[0],map)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    CHECK(g->draw_count==0);g->desc.instances=32;puts("PASS particle instance capacity refusal");
}
static void child_scene(rmgui_target_t *parent,rmgui_target_t *child,int op)
{
    rmgui_fb_clear_to(child,(rmgui_color_t){31,73,109,255});paint(child,op,0,0);
    rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
    transform.filter=RMGUI_LAYER_FILTER_NEAREST;
    CHECK(rmgui_layer_composite_to(parent,child,(rmgui_rect_t){17,13,64,48},all,&transform,NULL)==0);
}
static void nested(rmgui_replay_t *replay,rmgui__gpu_texture_t *input,rmgui__gpu_texture_t *host)
{
    rmgui_draw_command_t child_commands[8];rmgui_draw_resource_t child_resources[8];
    union { max_align_t align;unsigned char bytes[8192]; } child_payload;
    unsigned char child_pixels[64*48*4],scratch[64*48*4],bottom[BYTES];
    const rmgui_replay_prepare_desc_t frame={.width=W,.height=H,.initial=input->image,
        .initial_view=input->view,.exact_blend=1};
    for(int op=30;op<=35;++op) {
        fixtures(0);
        for(int oracle=0;oracle<2;++oracle) {
            stream=(rmgui_draw_stream_t){.commands=commands,.command_capacity=8,.resources=resources,
                .resource_capacity=8,.payload=payload.bytes,.payload_capacity=sizeof payload.bytes};
            rmgui_draw_stream_t child_stream={.commands=child_commands,.command_capacity=8,
                .resources=child_resources,.resource_capacity=8,.payload=child_payload.bytes,
                .payload_capacity=sizeof child_payload.bytes};
            rmgui_target_t parent=rmgui_target_record(&stream,W,H),child=rmgui_target_record(&child_stream,64,48);
            child_scene(&parent,&child,op);CHECK(rmgui_target_finish(&stream)==RMGUI_TARGET_OK);
            if(oracle) {
                initial(reference);rmgui_fb_t fb={W,H,reference};
                CHECK(rmgui_target_submit(&stream,&fb,scratch,sizeof scratch)==RMGUI_TARGET_OK);
                double mean;CHECK(difference(&mean)==0);
            } else {
                allocation_guard=1;CHECK(rmgui_replay_prepare(replay,&stream,&frame)==RMGUI_REPLAY_OK);
                allocation_guard=0;begin(host,1);allocation_guard=1;
                CHECK(rmgui_replay_consume(replay)==RMGUI_REPLAY_OK);allocation_guard=0;
                glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,bottom);
                for(int y=0;y<H;++y)memcpy(output+y*W*4,bottom+(H-1-y)*W*4,W*4);
                sg_end_pass();sg_commit();
            }
        }
        initial(direct);rmgui_fb_t parent_fb={W,H,direct},child_fb={64,48,child_pixels};
        rmgui_target_t parent=rmgui_target_cpu(&parent_fb),child=rmgui_target_cpu(&child_fb);
        child_scene(&parent,&child,op);CHECK(memcmp(output,direct,BYTES)==0);
        printf("PASS integrated exact isolated child op=%d max=0 mean=0\n",op);
    }
}
static void integrated(void)
{
    const rmgui_replay_desc_t desc={.instances=32,.resources=8,.upload_bytes=65536,
        .atlas_width=16,.atlas_height=16,.glyphs=8,.resource_width=W+8,.resource_height=H+8};
    rmgui_replay_t *replay=NULL;
    CHECK(rmgui_replay_create(&replay,&desc)==RMGUI_REPLAY_OK);
    unsigned char seed[BYTES];initial(seed);
    rmgui__gpu_texture_t input=texture(W,H,4,seed,0),host=texture(W,H,4,NULL,1);
    const rmgui_replay_prepare_desc_t frame={.width=W,.height=H,.initial=input.image,
        .initial_view=input.view,.exact_blend=1};
    for(int op=30;op<=35;++op) for(int opaque=0;opaque<=1;++opaque) for(int mode=0;mode<=1;++mode) {
        if((op==33||op==35)&&mode)continue;
        record(op,mode,opaque);stream.phase=1;
        allocation_guard=1;
        CHECK(rmgui_replay_prepare(replay,&stream,&frame)==RMGUI_REPLAY_OK);
        allocation_guard=0;
        begin(&host,1);allocation_guard=1;
        CHECK(rmgui_replay_consume(replay)==RMGUI_REPLAY_OK);
        allocation_guard=0;
        unsigned char bottom[BYTES];glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,bottom);
        for(int y=0;y<H;++y)memcpy(output+y*W*4,bottom+(H-1-y)*W*4,W*4);
        sg_end_pass();sg_commit();
        double mean;CHECK(difference(&mean)==0);
        rmgui__destread_t *root=rmgui__replay_destread_state(replay);
        if(mode || (opaque && (op==30||op==31||op==34))) CHECK(root->passes==1 && root->copies==1);
        printf("PASS integrated exact root op=%d mode=%d opaque=%d padded=%dx%d passes=%zu copies=%zu max=0 mean=0\n",
            op,mode,opaque,W+8,H+8,root->passes,root->copies);
    }
    nested(replay,&input,&host);
    record(30,0,0);stream.phase=1;
    rmgui_target_array_args_t a;memcpy(&a,commands[1].data,sizeof a);
    rmgui_target_backdrop_args_t p;memcpy(&p,stream.payload+a.offset,sizeof p);
    p.radius=4096;memcpy(stream.payload+a.offset,&p,sizeof p);
    CHECK(rmgui_replay_prepare(replay,&stream,&frame)==RMGUI_REPLAY_REFUSED);
    CHECK(strcmp(rmgui_replay_refused_operation(replay),"BACKDROP_RADIAL")==0);
    puts("PASS integrated named radial prefix refusal");
    record(35,0,0);stream.phase=1;mask_bytes[0]^=255;
    CHECK(rmgui_replay_prepare(replay,&stream,&frame)==RMGUI_REPLAY_CHANGED);
    mask_bytes[0]^=255;puts("PASS integrated stale mask resource refusal");
    destroy(&input);destroy(&host);rmgui_replay_release(replay);
}
static void wrap_arithmetic(void)
{
    const int divisors[]={1,2,3,5,7,16,31,64,127,255,1023,8191,16383};
    size_t compared=0;
    for(size_t i=0;i<sizeof divisors/sizeof divisors[0];++i) {
        int b=divisors[i];
        for(int a=-49149;a<=49149;++a) {
            int quotient=a>=0?a/b:-((-a+b-1)/b);
            int expected=a-quotient*b;
            uint32_t magnitude=(uint32_t)(a<0?-a:a);
            uint32_t remainder=magnitude%(uint32_t)b;
            int actual=a<0&&remainder!=0?b-(int)remainder:(int)remainder;
            CHECK(actual==expected&&actual>=0&&actual<b);
            ++compared;
        }
    }
    printf("PASS backdrop unsigned remainder arithmetic comparisons=%zu\n",compared);
}

int main(void)
{
    wrap_arithmetic();
    context_open();sg_setup(&(sg_desc){.logger.func=logger,.uniform_buffer_size=4*1024*1024,
        .image_pool_size=512,.view_pool_size=1024});CHECK(sg_isvalid());
    rmgui__gpu_store_t store={0};
    rmgui_replay_t g={.desc={.instances=32,.resource_width=W,.resource_height=H},
        .width=W,.height=H,.y_sign=1,.damage=all,.store=&store};
    g.draws=calloc(32,sizeof *g.draws);store.textures=calloc(8,sizeof *store.textures);CHECK(g.draws&&store.textures);
    void *state=calloc(1,rmgui__replay_backdrop_hooks.state_bytes);CHECK(state);
    for(int i=30;i<=35;++i)g.family_state[i]=state;
    const unsigned char white[]={255,255,255,255};store.white=texture(1,1,4,white,0);
    g.samplers[0]=sg_make_sampler(&(sg_sampler_desc){.min_filter=SG_FILTER_NEAREST,.mag_filter=SG_FILTER_NEAREST});
    CHECK(rmgui__replay_backdrop_hooks.create(&g,state)==RMGUI_REPLAY_OK);
    printf("BOUND item_bytes=%zu family_bytes=%zu effect_uniform_bytes=%zu corner_bytes=48\n",
        sizeof(item_t),sizeof(family_t),sizeof(effect_uniforms_t));
    for(int op=30;op<=35;++op) {
        for(int opaque=0;opaque<=1;++opaque) for(int mode=0;mode<=1;++mode) {
            if((op==33||op==35)&&mode)continue;
            record(op,mode,opaque);
            for(int exact=0;exact<=1;++exact) {
                render(&g,exact,0);double mean;unsigned max=difference(&mean);
                printf("%s op=%d mode=%d opaque=%d exact=%d max=%u mean=%.9f\n",
                    exact||opaque||mode?"PARITY":"FAST-CHAIN-DIAGNOSTIC",op,mode,opaque,exact,max,mean);
                if(exact||opaque||mode)
                    CHECK(max<=tolerances[op].maximum && mean<=tolerances[op].mean);
            }
        }
        for(int fault=1;fault<=6;++fault)negative(&g,op,fault);
        if(op==31) for(int fault=7;fault<=9;++fault)negative(&g,op,fault);
    }
    const int radii[]={1,2,3,37,4095};
    for(size_t i=0;i<sizeof radii/sizeof radii[0];++i)variant(&g,30,radii[i]);
    for(int i=1;i<=8;++i)variant(&g,31,i);
    for(int i=0;i<8;++i)variant(&g,33,i);
    variant(&g,32,0);
    const int offsets[]={-16383,-100,-7,-1,1,7,100,16383};
    for(size_t i=0;i<sizeof offsets/sizeof offsets[0];++i)variant(&g,32,offsets[i]);
    integrated();
    refusals(&g);
    CHECK(allocation_guard==0);
    rmgui__replay_backdrop_hooks.release(&g,state);free(state);free(g.draws);free(store.textures);
    destroy(&store.white);sg_destroy_sampler(g.samplers[0]);CHECK(errors==0);sg_shutdown();context_close();
    puts("PASS backdrop GPU parity and negative controls");return 0;
}
