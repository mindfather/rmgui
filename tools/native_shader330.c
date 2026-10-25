/* Offline shdc GLSL410 source-array bridge. No runtime shader rewriting. */
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FILE (16u * 1024u * 1024u)
#define MAX_TOKENS 262144u
#define MAX_SOURCES 128u

typedef struct { size_t begin, end; unsigned line; } token_t;
typedef struct { char name[256]; char *text; int vertex; unsigned line; } source_t;
typedef struct { const char *section, *allowed, *avoid; } subset_t;
/* Deliberately narrower than full GLSL 3.30 core, revision 6:
 * https://registry.khronos.org/OpenGL/specs/gl/GLSLangSpec.3.30.pdf
 * This table is also the native shader author contract (--help).
 * Language/type/overload correctness still belongs to shdc and the GL compiler.
 */
static const subset_t subset[] = {
    {"2,7", "vertex + fragment; gl_Position, gl_PointSize, gl_VertexID, gl_InstanceID, gl_FragCoord, gl_FrontFacing, gl_PointCoord, gl_FragDepth", "geometry (even though core 330), tessellation, compute; all other gl_* names"},
    {"3.3", "#version 330 core (410 only as bridge input); shdc @module/@vs/@fs/@block/@end/@program/@ctype/@include_block", "extensions, macros and other preprocessing; @include (check expanded shdc output instead)"},
    {"4.1,5", "bool/int/uint/float, vectors, float matrices, structs, one-dimensional arrays, integer arithmetic/bitwise/shift operators", "double/dvec/dmat, 64/16/8-bit types, opaque types other than sampler2D/isampler2D/usampler2D; sampler arrays, arrays of arrays (430), brace initializers (420)"},
    {"4.3.8", "layout(location=N): vertex inputs and fragment outputs retained; vertex outputs/fragment inputs removed; std140/shared/packed/row_major/column_major UBO layouts", "uniform locations; binding/offset/align/component/index; storage buffers, images, atomic counters, subroutines; all other layouts"},
    {"4.3,4.5", "uniform/in/out/inout/const, smooth/flat/noperspective/centroid/invariant, precision qualifiers", "sample/patch/precise/coherent/volatile/restrict/readonly/writeonly/buffer/shared storage"},
    {"6", "ordinary functions, control flow, discard", "unknown built-in calls; user functions must have a visible typed declaration"},
    {"8.1-8.6", "330 trigonometry/exponential/common/geometric/matrix/vector functions, floatBitsToInt/Uint and intBitsToFloat/uintBitsToFloat", "bitfieldExtract/Insert/Reverse, bitCount, findLSB/MSB, uaddCarry/usubBorrow/umulExtended/imulExtended, fma/frexp/ldexp, pack/unpack"},
    {"8.7", "2D textureSize/texture/textureProj/textureLod/textureOffset/texelFetch/texelFetchOffset/textureProjOffset/textureLodOffset/textureProjLod/textureProjLodOffset/textureGrad/textureGradOffset/textureProjGrad/textureProjGradOffset", "textureQueryLod (400), textureQueryLevels (430), textureGather (400), sparse textures; sampler variants beyond 2D excluded (so no non-330 texelFetchOffset overloads)"},
    {"8.8", "dFdx/dFdy/fwidth", "fine/coarse derivatives, interpolation-at-sample/offset/centroid, barriers, atomics and image load/store"}
};
static const char *types = "void bool int uint float vec2 vec3 vec4 bvec2 bvec3 bvec4 ivec2 ivec3 ivec4 uvec2 uvec3 uvec4 mat2 mat3 mat4 mat2x2 mat2x3 mat2x4 mat3x2 mat3x3 mat3x4 mat4x2 mat4x3 mat4x4 sampler2D isampler2D usampler2D";
static const char *functions = "radians degrees sin cos tan asin acos atan sinh cosh tanh asinh acosh atanh pow exp log exp2 log2 sqrt inversesqrt abs sign floor trunc round roundEven ceil fract mod modf min max clamp mix step smoothstep isnan isinf floatBitsToInt floatBitsToUint intBitsToFloat uintBitsToFloat length distance dot cross normalize faceforward reflect refract matrixCompMult outerProduct transpose determinant inverse lessThan lessThanEqual greaterThan greaterThanEqual equal notEqual any all not textureSize texture textureProj textureLod textureOffset texelFetch texelFetchOffset textureProjOffset textureLodOffset textureProjLod textureProjLodOffset textureGrad textureGradOffset textureProjGrad textureProjGradOffset dFdx dFdy fwidth";
static const char *builtins = "gl_Position gl_PointSize gl_VertexID gl_InstanceID gl_FragCoord gl_FrontFacing gl_PointCoord gl_FragDepth";
static const char *forbidden = "double dvec2 dvec3 dvec4 dmat2 dmat3 dmat4 atomic_uint buffer shared coherent volatile restrict readonly writeonly subroutine patch sample precise attribute varying";
static const char *path;
static const char *symbol;
static unsigned header_line;

static int fail(unsigned line, const char *construct)
{
    if (symbol) fprintf(stderr, "%s:%u: %s shader line %u: forbidden or unsupported construct: %s\n", path, header_line, symbol, line, construct);
    else fprintf(stderr, "%s:%u: forbidden or unsupported construct: %s\n", path, line, construct);
    return 0;
}
static void *allocate(size_t size)
{
    void *p = malloc(size);
    if (!p) { fprintf(stderr, "native-shader330: out of memory\n"); exit(1); }
    return p;
}
static char *load(const char *name)
{
    FILE *f = fopen(name, "rb");
    long size;
    char *s;
    if (!f) { fprintf(stderr, "%s: %s\n", name, strerror(errno)); return NULL; }
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 0 || (unsigned long)size > MAX_FILE || fseek(f, 0, SEEK_SET)) {
        fprintf(stderr, "%s: unreadable or larger than 16 MiB\n", name); fclose(f); return NULL;
    }
    s = allocate((size_t)size + 1);
    if (fread(s, 1, (size_t)size, f) != (size_t)size || ferror(f)) { free(s); fclose(f); return NULL; }
    if (fclose(f)) { free(s); return NULL; }
    if (memchr(s, 0, (size_t)size)) { fprintf(stderr, "%s: embedded NUL\n", name); free(s); return NULL; }
    s[size] = 0;
    return s;
}
static int word(const char *list, const char *s)
{
    size_t n = strlen(s);
    for (const char *p = list; *p;) {
        const char *end = strchr(p, ' ');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        if (len == n && !memcmp(p, s, n)) return 1;
        p += len;
        if (*p) ++p;
    }
    return 0;
}
static int equal(const char *s, token_t t, const char *w)
{
    return t.end - t.begin == strlen(w) && !memcmp(s + t.begin, w, strlen(w));
}
static void name_of(const char *s, token_t t, char out[256])
{
    size_t n = t.end - t.begin;
    if (n > 255) n = 255;
    memcpy(out, s + t.begin, n); out[n] = 0;
}
static int tokenize(char *s, token_t *tokens, size_t *count, int input)
{
    size_t n = 0, i = 0;
    unsigned line = 1;
    while (s[i]) {
        size_t start = i;
        if (isspace((unsigned char)s[i])) { if (s[i++] == '\n') ++line; continue; }
        if (s[i] == '/' && s[i+1] == '/') { while (s[i] && s[i] != '\n') ++i; continue; }
        if (s[i] == '/' && s[i+1] == '*') {
            i += 2;
            while (s[i] && !(s[i] == '*' && s[i+1] == '/')) { if (s[i++] == '\n') ++line; }
            if (!s[i]) return fail(line, "unterminated comment");
            i += 2; continue;
        }
        if (s[i] == '#' || (input && s[i] == '@')) {
            char directive[256];
            size_t j = i + 1, end;
            while (s[j] == ' ' || s[j] == '\t') ++j;
            end = j; while (isalnum((unsigned char)s[end]) || s[end] == '_') ++end;
            name_of(s, (token_t){j,end,line}, directive);
            if (s[i] == '@') {
                if (!word("module vs fs block end program ctype include_block", directive)) return fail(line, directive);
            } else {
                int version = 0, used = 0;
                if (strcmp(directive, "version") || sscanf(s + end, "%d%n", &version, &used) != 1 ||
                    (version != 330 && version != 410)) return fail(line, "preprocessor (only #version 330/410 permitted)");
                j = end + (size_t)used;
                while (s[j] == ' ' || s[j] == '\t') ++j;
                if (!strncmp(s+j,"core",4)) j += 4;
                while (s[j] == ' ' || s[j] == '\t' || s[j] == '\r') ++j;
                if (s[j] && s[j] != '\n') return fail(line, "version profile/trailing tokens");
            }
            while (s[i] && s[i] != '\n') ++i;
            continue;
        }
        if (isalpha((unsigned char)s[i]) || s[i] == '_') {
            do { ++i; } while (isalnum((unsigned char)s[i]) || s[i] == '_');
        } else if (isdigit((unsigned char)s[i]) || (s[i] == '.' && isdigit((unsigned char)s[i+1]))) {
            do { ++i; } while (isalnum((unsigned char)s[i]) || s[i] == '.' || ((s[i] == '-' || s[i] == '+') && (s[i-1] == 'e' || s[i-1] == 'E')));
            if ((i-start >= 2 && (s[i-1] == 'l' || s[i-1] == 'L')) || (i-start >= 2 && (s[i-2] == 'l' || s[i-2] == 'L'))) return fail(line, "non-330 numeric suffix");
        } else {
            if (!strchr(".+-/*%<>[](){}^|&~=!:;,?", s[i])) return fail(line, "non-GLSL character");
            ++i;
        }
        if (n == MAX_TOKENS) return fail(line, "token limit");
        tokens[n++] = (token_t){start,i,line};
    }
    *count = n; return 1;
}
static int declared_struct(const char *s, token_t *t, size_t n, const char *name)
{
    for (size_t i=1;i<n;++i) if (equal(s,t[i-1],"struct") && equal(s,t[i],name)) return 1;
    return 0;
}
static int declared(const char *s, token_t *t, size_t n, const char *name)
{
    for (size_t i = 1; i + 1 < n; ++i) {
        char type[256]; name_of(s,t[i-1],type);
        if (equal(s,t[i],name) && equal(s,t[i+1],"(") && (word(types,type) || declared_struct(s,t,n,type))) return 1;
        if (equal(s,t[i-1],"struct") && equal(s,t[i],name)) return 1;
    }
    return 0;
}
static int check(char *s, int vertex, int input)
{
    token_t *t = allocate(MAX_TOKENS * sizeof *t);
    size_t n = 0;
    int good = tokenize(s,t,&n,input);
    for (size_t i = 0; good && i < n; ++i) {
        char name[256]; name_of(s,t[i],name);
        if (equal(s,t[i],"{") && i && equal(s,t[i-1],"=")) { good=fail(t[i].line,"brace initializer"); break; }
        if (i+2<n && equal(s,t[i+2],"[") && (word(types,name) || declared_struct(s,t,n,name))) {
            size_t j=i+3;
            unsigned depth=1;
            if (strstr(name,"sampler")) { good=fail(t[i].line,"sampler array"); break; }
            for (;j<n && depth;++j) {
                if (equal(s,t[j],"[")) ++depth;
                if (equal(s,t[j],"]")) --depth;
            }
            if (j<n && equal(s,t[j],"[")) { good=fail(t[i].line,"array of arrays"); break; }
        }
        if (word(forbidden,name) || (!strncmp(name,"gl_",3) && !word(builtins,name)) ||
            ((!strncmp(name,"sampler",7) || !strncmp(name,"isampler",8) || !strncmp(name,"usampler",8)) && !word(types,name)) ||
            ((!strncmp(name,"image",5) && (isdigit((unsigned char)name[5]) || word("Buffer Cube",name+5))) ||
             (!strncmp(name,"iimage",6) && (isdigit((unsigned char)name[6]) || word("Buffer Cube",name+6))) ||
             (!strncmp(name,"uimage",6) && (isdigit((unsigned char)name[6]) || word("Buffer Cube",name+6)))) ||
            word("int8_t int16_t uint8_t uint16_t float64_t",name) ||
            !strncmp(name,"int64",5) || !strncmp(name,"uint64",6) || !strncmp(name,"float16",7) || !strncmp(name,"dmat",4)) {
            good = fail(t[i].line,name); break;
        }
        if (equal(s,t[i],"layout")) {
            size_t j = i + 1;
            int location = 0;
            if (j == n || !equal(s,t[j++],"(")) { good=fail(t[i].line,"layout syntax"); break; }
            for (; j < n && !equal(s,t[j],")"); ++j) {
                name_of(s,t[j],name);
                if (equal(s,t[j],"location")) location=1;
                else if (!word("std140 shared packed row_major column_major",name) && !equal(s,t[j],",") && !equal(s,t[j],"=") && !isdigit((unsigned char)name[0])) { good=fail(t[j].line,name); break; }
            }
            if (!good) break;
            if (j == n) { good=fail(t[i].line,"unterminated layout"); break; }
            if (location) {
                size_t k = j+1;
                while (k<n && (equal(s,t[k],"flat") || equal(s,t[k],"smooth") || equal(s,t[k],"noperspective") || equal(s,t[k],"centroid"))) ++k;
                if (k==n || (!equal(s,t[k],"in") && !equal(s,t[k],"out"))) { good=fail(t[i].line,"explicit uniform location"); break; }
                if (!input && ((vertex && equal(s,t[k],"out")) || (!vertex && equal(s,t[k],"in")))) {
                    /* Whitespace removal preserves shader diagnostic line numbers. */
                    for (size_t b=t[i].begin; b<t[j].end; ++b) if(s[b]!='\n') s[b]=' ';
                }
            }
            i=j; continue;
        }
        if (i+1<n && equal(s,t[i+1],"(") && (isalpha((unsigned char)name[0]) || name[0]=='_') &&
            !word(types,name) && !word(functions,name) && !word("if for while switch return",name) && !declared(s,t,n,name)) good=fail(t[i].line,name);
    }
    free(t); return good;
}
static unsigned line_at(const char *s, const char *p)
{
    unsigned line=1;
    for (;s<p;++s) if(*s=='\n') ++line;
    return line;
}
static int stage(const char *header, const char *name)
{
    const char *p=header;
    while ((p=strstr(p,".vertex_func.source")) != NULL) {
        const char *end=strchr(p,';'), *match=strstr(p,name);
        if (end && match && match<end && !isalnum((unsigned char)match[strlen(name)]) && match[strlen(name)]!='_') return 1;
        ++p;
    }
    p=header;
    while ((p=strstr(p,".fragment_func.source")) != NULL) {
        const char *end=strchr(p,';'), *match=strstr(p,name);
        if (end && match && match<end && !isalnum((unsigned char)match[strlen(name)]) && match[strlen(name)]!='_') return 0;
        ++p;
    }
    return -1;
}
static int extract(const char *header, source_t *sources, size_t *count)
{
    const char *p=header;
    size_t n=0;
    while ((p=strstr(p,"static const uint8_t ")) != NULL) {
        const char *begin=p+strlen("static const uint8_t "), *end=begin, *body, *close;
        size_t declared_size, length=0;
        char *number_end;
        unsigned long value;
        while (isalnum((unsigned char)*end) || *end=='_') ++end;
        if ((size_t)(end-begin)<8 || memcmp(end-8,"_glsl410",8)) { p=end; continue; }
        if (n==MAX_SOURCES || (size_t)(end-begin)>=sizeof sources[n].name || *end!='[') return fail(line_at(header,p),"source array declaration");
        memcpy(sources[n].name,begin,(size_t)(end-begin)); sources[n].name[end-begin]=0;
        value=strtoul(end+1,&number_end,10);
        if (number_end==end+1 || value<2 || value>MAX_FILE || strncmp(number_end,"] = {",5)) return fail(line_at(header,p),"source array size/format");
        declared_size=(size_t)value;
        body=number_end+5; close=strstr(body,"};");
        if (!close) return fail(line_at(header,p),"unterminated array");
        sources[n].text=allocate(declared_size);
        *count=n+1;
        while (body<close) {
            while (body<close && (isspace((unsigned char)*body) || *body==',')) ++body;
            if (body==close) break;
            if (strncmp(body,"0x",2)) return fail(line_at(header,body),"non-hex source array");
            value=strtoul(body,&number_end,16);
            if (number_end==body || number_end>close || value>255 || length==declared_size) return fail(line_at(header,body),"invalid source byte");
            sources[n].text[length++]=(char)value; body=number_end;
        }
        if (length!=declared_size || sources[n].text[length-1] || memchr(sources[n].text,0,length-1)) return fail(line_at(header,p),"source length/NUL");
        sources[n].vertex=stage(header,sources[n].name);
        sources[n].line=line_at(header,p);
        if (sources[n].vertex<0) return fail(sources[n].line,"source has no vertex/fragment descriptor reference");
        ++n; *count=n; p=close+2;
    }
    return n ? 1 : fail(1,"no plain GLSL410 source arrays");
}
static int source_reference(const char *p, source_t *sources, size_t count)
{
    const char *end=strchr(p,';');
    if (!end) return -1;
    for (size_t i=0;i<count;++i) {
        const char *match=strstr(p,sources[i].name);
        if (match && match<end && !isalnum((unsigned char)match[strlen(sources[i].name)]) && match[strlen(sources[i].name)]!='_') return (int)i;
    }
    return -1;
}
static int emit(FILE *out, source_t *sources, size_t count, const char *header)
{
    if (fprintf(out,"/* Generated by native-shader330; include beside the shdc reflection header. */\n#pragma once\n#include <stdint.h>\n")<0) return 0;
    for (size_t i=0;i<count;++i) {
        source_t *s=&sources[i];
        size_t len=strlen(s->text);
        if (fprintf(out,"static const uint8_t %.*s330[%zu] = {\n",(int)strlen(s->name)-3,s->name,len+6)<0) return 0;
        /* The only textual substitution is the leading version directive. */
        for (size_t j=0,k=0;j<len+6;++j) {
            unsigned char c;
            const char *version="#version 330 core\n";
            if (j<18) c=(unsigned char)version[j];
            else if (j==len+5) c=0;
            else { k=j-5; c=(unsigned char)s->text[k]; }
            if (fprintf(out,"%s0x%02x,%s",j%16==0?"    ":"",c,j%16==15?"\n":"")<0) return 0;
        }
        if (fprintf(out,"\n};\n")<0) return 0;
    }
    if (fprintf(out,"/* X(array, vertex_stage): compile-time enumeration, no runtime state. */\n#define RMGUI_SHADER330_SOURCES(X)")<0) return 0;
    for (size_t i=0;i<count;++i) if(fprintf(out," \\\n    X(%.*s330, %d)",(int)strlen(sources[i].name)-3,sources[i].name,sources[i].vertex)<0) return 0;
    if (fprintf(out,"\n/* X(vertex_source_index, fragment_source_index): original descriptor pairs. */\n#define RMGUI_SHADER330_PROGRAMS(X)")<0) return 0;
    {
        unsigned char seen[MAX_SOURCES][MAX_SOURCES]={{0}};
        const char *p=header;
        while ((p=strstr(p,".vertex_func.source")) != NULL) {
            int vs=source_reference(p,sources,count);
            const char *fragment=strstr(p,".fragment_func.source");
            const char *next=strstr(p+1,".vertex_func.source");
            int fs=fragment && (!next || fragment<next) ? source_reference(fragment,sources,count) : -1;
            if (vs>=0 && fs>=0 && !seen[vs][fs]) {
                seen[vs][fs]=1;
                if (fprintf(out," \\\n    X(%d, %d)",vs,fs)<0) return 0;
            }
            ++p;
        }
    }
    return fprintf(out,"\n")>=0;
}
/** Command-line entry: validate shdc sources or emit 330 arrays; nonzero on any failure. */
int main(int argc, char **argv)
{
    source_t sources[MAX_SOURCES]={0};
    size_t count=0;
    char *text;
    int good=1;
    if (argc==2 && !strcmp(argv[1],"--help")) {
        puts("usage: native-shader330 input_glsl410_header.h output_glsl330.h\n       native-shader330 --check-subset shader.glsl\n\nOnly source arrays are emitted; reuse the original shdc reflection descriptor\nand replace vertex_func.source / fragment_func.source with the corresponding\n*_source_glsl330 arrays. Namespace prefixes (including 410) are unchanged.\nOutput is opened only after every input array passes. Limits: 16 MiB input,\n128 sources, 262144 tokens per source. This is a subset gate, not a GLSL compiler.\nNative authors: avoid every construct in the final table column:\nsection | allowed subset | avoid / rejected");
        for(size_t i=0;i<sizeof subset/sizeof subset[0];++i) printf("%s | %s | %s\n",subset[i].section,subset[i].allowed,subset[i].avoid);
        return 0;
    }
    if (argc!=3) { fprintf(stderr,"usage: native-shader330 input.h output.h | --check-subset input.glsl | --help\n"); return 2; }
    path=!strcmp(argv[1],"--check-subset")?argv[2]:argv[1];
    text=load(path); if(!text) return 1;
    if (!strcmp(argv[1],"--check-subset")) { good=check(text,0,1); free(text); return good?0:1; }
    good=extract(text,sources,&count);
    for(size_t i=0;good && i<count;++i) {
        symbol=sources[i].name; header_line=sources[i].line;
        if(strncmp(sources[i].text,"#version 410\n",13)) good=fail(1,"expected exact shdc #version 410 line");
        else good=check(sources[i].text,sources[i].vertex,0);
    }
    if(good) {
        FILE *out;
        if(!strcmp(argv[1],argv[2])) { fprintf(stderr,"input and output paths must differ\n"); good=0; }
        else if(!(out=fopen(argv[2],"wb"))) { fprintf(stderr,"%s: %s\n",argv[2],strerror(errno)); good=0; }
        else { good=emit(out,sources,count,text); if(fclose(out)) good=0; if(!good) { fprintf(stderr,"%s: output write failed\n",argv[2]); (void)remove(argv[2]); } }
    }
    for(size_t i=0;i<count;++i) free(sources[i].text);
    free(text); return good?0:1;
}
