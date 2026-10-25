#define main native_shader330_command_main
#include "../tools/native_shader330.c"
#undef main

static unsigned failures;
static void expect(const char *text, int good)
{
    char *copy=allocate(strlen(text)+1);
    int actual;
    strcpy(copy,text);
    actual=check(copy,1,1);
    if(actual!=good) { fprintf(stderr,"FAIL expected %d: %s\n",good,text); ++failures; }
    free(copy);
}
/** Exercise subset acceptance, rejected language families and stage-aware rewriting. */
int main(void)
{
    const char *bad[]={
        "layout(location=0) uniform vec4 tint;", "layout(binding=0) uniform sampler2D tex;",
        "layout(std430) buffer Data { float x; };", "layout(local_size_x=1) in;",
        "layout(early_fragment_tests) in;", "layout(index=1) out vec4 color;",
        "void main(){ textureQueryLod(tex,uv); }", "void main(){ textureQueryLevels(tex); }",
        "void main(){ textureGather(tex,uv); }", "void main(){ bitfieldExtract(1,0,1); }",
        "void main(){ bitfieldInsert(1,2,0,1); }", "void main(){ bitfieldReverse(1); }",
        "void main(){ bitCount(1); }", "void main(){ findLSB(1); }", "void main(){ findMSB(1); }",
        "void main(){ uaddCarry(a,b,c); }", "void main(){ umulExtended(a,b,c,d); }",
        "void main(){ packHalf2x16(x); }", "void main(){ fma(a,b,c); }",
        "void main(){ dFdxFine(x); }", "void main(){ interpolateAtOffset(x,y); }",
        "uniform image2D img;", "uniform uimage2D img;", "uniform atomic_uint counter;",
        "void main(){ imageLoad(img,p); }", "void main(){ memoryBarrier(); }",
        "void main(){ gl_Position.x=float(gl_BaseInstance); }", "void main(){ gl_Position.x=gl_TessCoord.x; }",
        "double x;", "dmat4x4 x;", "uniform samplerCubeArray tex;", "uniform sampler2DMS tex;",
        "sample in vec4 c;", "subroutine vec4 shade();", "precise float x;",
        "#extension GL_ARB_gpu_shader5 : require\n", "#define HIDDEN bitCount\n",
        "#version 430\n", "#version 330 compatibility\n", "@cs compute\n", "@include missing.glsl\n",
        "float a[2][2];", "float a[2]={0.0,1.0};", "uniform sampler2D textures[2];",
        "uniform imageBuffer img;", "uint16_t x;",
        "/* unterminated", "void main(){ mysteryBuiltin(1); }", "float x=1.0LF;"
    };
    char vertex[]="#version 410\nlayout(location=2) in vec2 corner;\nlayout(location=3) flat out vec2 uv;\nvoid main(){ gl_Position=vec4(corner,0,1); uv=corner; }\n";
    char fragment[]="#version 410\nlayout(location=3) flat in vec2 uv;\nlayout(location=0) out vec4 color;\nvoid main(){ color=vec4(uv,0,1); }\n";
    path="subset-fixture.glsl";
    expect("@module native\n@block helper\nfloat shade(float x){return clamp(x,0.0,1.0);}\n@end\n@vs vs\n@include_block helper\nlayout(std140, row_major) uniform Params { mat4 m; };\nlayout(location=0) in vec2 corner;\nvoid main(){ gl_Position=vec4(shade(corner.x)); }\n@end\n@fs fs\nout vec4 color;\nvoid main(){color=vec4(1.0);}\n@end\n@program native vs fs\n",1);
    expect("uint hash(uint x){return (x ^ (x >> 16u))*123u;}\nvoid main(){float x=uintBitsToFloat(hash(3u)); x+=textureSize(tex,0).x; x+=texelFetchOffset(tex,ivec2(0),0,ivec2(1)).x;}",1);
    expect("// bitCount(x)\n/* layout(binding=0) */\nvoid main(){}",1);
    expect("layout(shared) uniform U { float x; };",1);
    expect("struct Pair { float x; }; Pair makePair(float x){ return Pair(x); } void main(){ Pair p=makePair(1.0); mat4 m; float x=m[0][1]; float a[2]=float[2](0.0,1.0); }",1);
    for(size_t i=0;i<sizeof bad/sizeof bad[0];++i) expect(bad[i],0);
    if(!check(vertex,1,0) || strstr(vertex,"layout(location=3)") || !strstr(vertex,"layout(location=2)")) ++failures;
    if(!check(fragment,0,0) || strstr(fragment,"layout(location=3)") || !strstr(fragment,"layout(location=0)")) ++failures;
    printf("native-shader330 subset: %zu rejection cases, stage qualifiers: %s\n",sizeof bad/sizeof bad[0],failures?"FAIL":"PASS");
    return failures?1:0;
}
