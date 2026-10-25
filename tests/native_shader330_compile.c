#define GL_GLEXT_PROTOTYPES 1
#include <GL/glcorearb.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include RMGUI_SHADER330_HEADER

#define SOURCE_ROW(array, vertex) {(const char *)(array), #array, vertex},
static const struct { const char *text, *name; int vertex; } sources[]={
    RMGUI_SHADER330_SOURCES(SOURCE_ROW)
};
#undef SOURCE_ROW
#define PROGRAM_ROW(vertex, fragment) {vertex, fragment},
static const size_t programs[][2]={
    RMGUI_SHADER330_PROGRAMS(PROGRAM_ROW)
};
#undef PROGRAM_ROW

static EGLDisplay display=EGL_NO_DISPLAY;
static EGLContext context=EGL_NO_CONTEXT;
static EGLSurface surface=EGL_NO_SURFACE;
static int open_context(void)
{
    EGLConfig config;
    EGLint count=0, major=0, minor=0;
    GLint gl_major=0, gl_minor=0, profile=0;
    const EGLint attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
    const EGLint ctx[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    const EGLint pbuf[]={EGL_WIDTH,4,EGL_HEIGHT,4,EGL_NONE};
    PFNEGLGETPLATFORMDISPLAYEXTPROC platform=(PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if(platform) display=platform(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL);
    if(display==EGL_NO_DISPLAY || !eglInitialize(display,&major,&minor) || !eglBindAPI(EGL_OPENGL_API) ||
        !eglChooseConfig(display,attrs,&config,1,&count) || count!=1) goto error;
    context=eglCreateContext(display,config,EGL_NO_CONTEXT,ctx);
    surface=eglCreatePbufferSurface(display,config,pbuf);
    if(context==EGL_NO_CONTEXT || surface==EGL_NO_SURFACE || !eglMakeCurrent(display,surface,surface,context)) goto error;
    glGetIntegerv(GL_MAJOR_VERSION,&gl_major); glGetIntegerv(GL_MINOR_VERSION,&gl_minor); glGetIntegerv(GL_CONTEXT_PROFILE_MASK,&profile);
    printf("GL version=%s; GLSL=%s; renderer=%s\n",glGetString(GL_VERSION),glGetString(GL_SHADING_LANGUAGE_VERSION),glGetString(GL_RENDERER));
    if(gl_major!=3 || gl_minor!=3 || profile!=GL_CONTEXT_CORE_PROFILE_BIT || strncmp((const char *)glGetString(GL_SHADING_LANGUAGE_VERSION),"3.30",4)) {
        fprintf(stderr,"FAIL requires exactly OpenGL 3.3 core and GLSL 3.30, received %d.%d profile=0x%x\n",gl_major,gl_minor,(unsigned)profile); return 0;
    }
    return 1;
error:
    fprintf(stderr,"FAIL OpenGL 3.3 EGL context: 0x%x\n",(unsigned)eglGetError()); return 0;
}
static int link_pair(GLuint vertex, GLuint fragment, int draw)
{
    GLuint program=glCreateProgram();
    GLint good=0;
    char log[4096];
    glAttachShader(program,vertex); glAttachShader(program,fragment); glLinkProgram(program);
    glGetProgramiv(program,GL_LINK_STATUS,&good);
    if(!good) { glGetProgramInfoLog(program,sizeof log,NULL,log); fprintf(stderr,"FAIL link: %s\n",log); }
    if(good && draw) {
        GLuint vao;
        unsigned char pixel[4]={0};
        glGenVertexArrays(1,&vao); glBindVertexArray(vao); glUseProgram(program);
        glViewport(0,0,4,4); glDrawArrays(GL_TRIANGLES,0,3);
        glReadPixels(1,1,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
        if(glGetError()!=GL_NO_ERROR || pixel[0]!=255 || pixel[1]!=0 || pixel[2]!=255 || pixel[3]!=255) {
            fprintf(stderr,"FAIL draw pixel %u,%u,%u,%u\n",pixel[0],pixel[1],pixel[2],pixel[3]); good=0;
        }
        glDeleteVertexArrays(1,&vao);
    }
    glDeleteProgram(program); return good;
}
/** Compile every generated source, link paired stages, and optionally draw the bridge fixture. */
int main(int argc, char **argv)
{
    GLuint shaders[sizeof sources/sizeof sources[0]]={0};
    int good=open_context();
    for(size_t i=0;good && i<sizeof sources/sizeof sources[0];++i) {
        GLuint shader=glCreateShader(sources[i].vertex?GL_VERTEX_SHADER:GL_FRAGMENT_SHADER);
        GLint compiled=0;
        char log[4096];
        glShaderSource(shader,1,&sources[i].text,NULL); glCompileShader(shader); glGetShaderiv(shader,GL_COMPILE_STATUS,&compiled);
        if(!compiled) { glGetShaderInfoLog(shader,sizeof log,NULL,log); fprintf(stderr,"FAIL %s: %s\n",sources[i].name,log); glDeleteShader(shader); good=0; }
        else {
            shaders[i]=shader;
            printf("PASS compile %s\n",sources[i].name);
        }
    }
    for(size_t i=0;good && i<sizeof programs/sizeof programs[0];++i) {
        size_t vs=programs[i][0], fs=programs[i][1];
        if(vs>=sizeof sources/sizeof sources[0] || fs>=sizeof sources/sizeof sources[0] || !sources[vs].vertex || sources[fs].vertex) good=0;
        else {
            good=link_pair(shaders[vs],shaders[fs],argc==2 && !strcmp(argv[1],"--draw"));
            if(good) printf("PASS link %s + %s\n",sources[vs].name,sources[fs].name);
        }
    }
    for(size_t i=0;i<sizeof sources/sizeof sources[0];++i) if(shaders[i]) glDeleteShader(shaders[i]);
    if(display!=EGL_NO_DISPLAY) {
        if(!eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT)) good=0;
        if(surface!=EGL_NO_SURFACE && !eglDestroySurface(display,surface)) good=0;
        if(context!=EGL_NO_CONTEXT && !eglDestroyContext(display,context)) good=0;
        if(!eglTerminate(display)) good=0;
    }
    if(good) puts("PASS exact-3.3 core compile/link");
    return good?0:1;
}
