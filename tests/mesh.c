/* mesh.c — GLB boundary, pose and raster contracts through public headers.
 * Run from the repository root so the assets/tycoon GLBs resolve. --digest hashes
 * analytical flat-band pixels; --pixel-digest hashes the real asset scenes.
 * --dump DIR preserves RGBA PNG evidence; DIR must already exist.
 * --fix-dump DIR [BASELINE] renders only focused before/after and animation
 * evidence with CSV measurements; BASELINE defaults to /tmp/CelMesh.
 * --bytes prints model, instance, atlas and scratch storage quantities. */
#include "rmgui/mesh.h"
#include "rmgui/mesh_paint.h"
#include "rmgui/mesh_large_paint.h"
#include "rmgui/image.h"
#include "rmgui/draw.h"

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define GLB_CAP 32768
#define FIXTURE_VERTICES 24
#define FIXTURE_PRIMITIVES 6
/* These are test-owned arena capacities, not library acceptance limits. */
#define TEST_MODEL_BYTES (2u * 1024u * 1024u)
#define TEST_INSTANCE_BYTES (1024u * 1024u)
#define TEST_ORACLE_NODES 32

static int failures;
static uint32_t pixel_hash = 2166136261u;
static uint32_t analytical_hash = 2166136261u;
static const char *dump_directory;
static int bytes_mode;

static void expect(int condition, const char *name, const char *detail)
{
    if (!condition) {
        fprintf(stderr, "FAIL %s: %s\n", name, detail);
        ++failures;
    }
}

static void *allocate(size_t bytes)
{
    void *p = malloc(bytes);
    if (p == NULL) {
        fprintf(stderr, "mesh: cannot allocate %zu bytes\n", bytes);
        exit(1);
    }
    return p;
}

static void copy_instance(rmgui_mesh_instance_t *out, const rmgui_mesh_instance_t *source)
{
    memcpy(out, source, source->storage_size);
#define REBASE(field) out->field = (void *)((uint8_t *)out + ((const uint8_t *)source->field - (const uint8_t *)source))
    REBASE(world); REBASE(scratch); REBASE(uv); REBASE(visible);
#undef REBASE
}

static int same_instance(const rmgui_mesh_instance_t *a, const rmgui_mesh_instance_t *b)
{
    const rmgui_mesh_model_t *m = a->model;
    return m == b->model && a->storage_size == b->storage_size &&
        memcmp(a->world, b->world, m->node_count * sizeof *a->world) == 0 &&
        memcmp(a->visible, b->visible, m->node_count) == 0 &&
        memcmp(a->uv, b->uv, m->vertex_count * sizeof *a->uv) == 0;
}

static uint32_t hash_bytes(uint32_t hash, const void *data, size_t length)
{
    const uint8_t *bytes = data;
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ bytes[i]) * 16777619u;
    return hash;
}

static void put32(uint8_t *p, uint32_t v)
{
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (uint8_t)(v >> (8 * i));
}

static void put_float(uint8_t *p, float value)
{
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    put32(p, bits);
}

typedef struct {
    float positions[FIXTURE_VERTICES][3];
    float normals[FIXTURE_VERTICES][3];
    uint16_t indices[FIXTURE_PRIMITIVES * 6];
    float colors[FIXTURE_PRIMITIVES][4];
    int blend[FIXTURE_PRIMITIVES];
    unsigned vertices, primitives;
} geometry_t;

typedef enum {
    VALID, ACCESSOR_OOB, BAD_INDEX, CYCLE, HUGE_COUNT, NONFINITE,
    COMPONENT, URI, SPARSE, SKIN, REQUIRED_EXTENSION,
    ANIMATION_LINEAR, ANIMATION_STEP, ANIMATION_SINGLE,
    BADGE_ONES_VALID, BADGE_TENS_VALID, BADGE_ONES_EXTREME, BADGE_TENS_EXTREME,
    BADGE_SHARED, BADGE_OTHER_SHARED, BADGE_NO_MESH, BADGE_WIDE_CELL, BADGE_U_ABOVE
} fault_t;

typedef struct {
    uint8_t bytes[GLB_CAP];
    size_t length, binary_offset;
} glb_t;

static uint8_t *begin_glb(glb_t *out, const char *json, size_t length, unsigned binary_length)
{
    size_t padded = (length + 3) & ~(size_t)3;
    if (28 + padded + binary_length > sizeof out->bytes)
        exit(1);
    memset(out, 0, sizeof *out);
    out->binary_offset = 28 + padded;
    out->length = out->binary_offset + binary_length;
    put32(out->bytes, 0x46546c67u);
    put32(out->bytes+4, 2);
    put32(out->bytes+8, (uint32_t)out->length);
    put32(out->bytes+12, (uint32_t)padded);
    put32(out->bytes+16, 0x4e4f534au);
    memcpy(out->bytes+20, json, length);
    memset(out->bytes+20+length, ' ', padded-length);
    put32(out->bytes+20+padded, binary_length);
    put32(out->bytes+24+padded, 0x004e4942u);
    return out->bytes + out->binary_offset;
}

static void quad(geometry_t *g, unsigned p, float z, float red, float green,
                 float blue, float alpha)
{
    static const float xy[4][2] = {{-1,-1},{1,-1},{1,1},{-1,1}};
    static const unsigned indices[6] = {0,1,2,0,2,3};
    unsigned first = p * 4;
    for (unsigned i = 0; i < 4; ++i) {
        g->positions[first+i][0] = xy[i][0];
        g->positions[first+i][1] = xy[i][1];
        g->positions[first+i][2] = z;
        g->normals[first+i][2] = 1;
    }
    for (unsigned i = 0; i < 6; ++i)
        g->indices[p*6+i] = (uint16_t)(first + indices[i]);
    g->colors[p][0] = red;
    g->colors[p][1] = green;
    g->colors[p][2] = blue;
    g->colors[p][3] = alpha;
    g->blend[p] = alpha < 1;
    g->vertices = first + 4;
    g->primitives = p + 1;
}

static geometry_t flat_geometry(void)
{
    geometry_t g = {0};
    quad(&g, 0, 0, 1, 1, 1, 1);
    return g;
}

/* Build complete indexed f32-attribute/u16-index GLBs, then vary one boundary.
 * The binary writer does not use host byte order or C structure layout. */
static void make_glb(glb_t *out, const geometry_t *g, fault_t fault)
{
    char json[16384];
    size_t used;
    unsigned pos_bytes = g->vertices * 12;
    unsigned normal_offset = pos_bytes;
    unsigned uv_offset = pos_bytes * 2;
    unsigned index_offset = uv_offset + g->vertices * 8;
    unsigned binary_length = (index_offset + g->primitives * 12 + 3) & ~3u;
    unsigned time_offset = binary_length;
    int animated = fault == ANIMATION_LINEAR || fault == ANIMATION_STEP ||
                   fault == ANIMATION_SINGLE;
    char views[192] = "", animation[512] = "";
    if (animated) {
        binary_length += 40;
        int count = snprintf(views,sizeof views,
            ",{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":8},"
            "{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":32}",
            time_offset,time_offset+8);
        if (count < 0 || (size_t)count >= sizeof views) exit(1);
        count = snprintf(animation,sizeof animation,
            ",\"animations\":[{\"name\":\"Hover\",\"samplers\":[{\"input\":%u,"
            "\"output\":%u,\"interpolation\":\"%s\"}],\"channels\":[{\"sampler\":0,"
            "\"target\":{\"node\":0,\"path\":\"%s\"}}]}]",
            g->primitives+3,g->primitives+4,fault == ANIMATION_STEP ? "STEP" : "LINEAR",
            fault == ANIMATION_SINGLE ? "translation" : "rotation");
        if (count < 0 || (size_t)count >= sizeof animation) exit(1);
    }
    const char *node = fault == CYCLE ? "{\"mesh\":0,\"children\":[0]}" :
                       fault == SKIN ? "{\"mesh\":0,\"skin\":0}" : "{\"mesh\":0}";
    int badge_fixture = fault >= BADGE_ONES_VALID && fault <= BADGE_U_ABOVE;
    if (badge_fixture) {
        node = fault == BADGE_TENS_VALID || fault == BADGE_TENS_EXTREME ?
            "{\"mesh\":0,\"name\":\"BadgeDigitTens\"}" :
            "{\"mesh\":0,\"name\":\"BadgeDigitOnes\"}";
        if (fault == BADGE_SHARED)
            node = "{\"mesh\":0,\"name\":\"BadgeDigitOnes\",\"children\":[1]},"
                   "{\"mesh\":0,\"name\":\"BadgeDigitTens\"}";
        else if (fault == BADGE_OTHER_SHARED)
            node = "{\"mesh\":0,\"name\":\"BadgeDigitOnes\",\"children\":[1]},"
                   "{\"mesh\":0,\"name\":\"OtherMeshInstance\"}";
        else if (fault == BADGE_NO_MESH)
            node = "{\"name\":\"BadgeDigitOnes\"}";
    }
    const char *extra = fault == REQUIRED_EXTENSION ?
        ",\"extensionsRequired\":[\"UNSUPPORTED_mesh_test\"]" :
        fault == SKIN ? ",\"skins\":[{\"joints\":[0]}]" : animation;
    int n = snprintf(json, sizeof json,
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
        "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[%s],"
        "\"buffers\":[{\"byteLength\":%u%s}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":%u},"
        "{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u},"
        "{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u},"
        "{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u}%s],"
        "\"accessors\":[{\"bufferView\":0,\"byteOffset\":%u,"
        "\"componentType\":%u,\"count\":%u,\"type\":\"VEC3\"%s},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":%u,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5126,\"count\":%u,\"type\":\"VEC2\"}",
        node, binary_length, fault == URI ? ",\"uri\":\"outside.bin\"" : "",
        pos_bytes, normal_offset, pos_bytes, uv_offset, g->vertices*8,
        index_offset, g->primitives*12, views, fault == ACCESSOR_OOB ? 4u : 0u,
        fault == COMPONENT ? 5123u : 5126u,
        fault == HUGE_COUNT ? UINT32_MAX : g->vertices,
        fault == SPARSE ? ",\"sparse\":{\"count\":1,\"indices\":{\"bufferView\":3,"
        "\"componentType\":5123},\"values\":{\"bufferView\":0}}" : "",
        g->vertices, g->vertices);
    if (n < 0 || (size_t)n >= sizeof json)
        exit(1);
    used = (size_t)n;
    for (unsigned p = 0; p < g->primitives; ++p) {
        n = snprintf(json+used, sizeof json-used,
            ",{\"bufferView\":3,\"byteOffset\":%u,\"componentType\":5123,"
            "\"count\":6,\"type\":\"SCALAR\"}", p*12);
        if (n < 0 || (size_t)n >= sizeof json-used)
            exit(1);
        used += (size_t)n;
    }
    if (animated) {
        n = snprintf(json+used,sizeof json-used,
            ",{\"bufferView\":4,\"componentType\":5126,\"count\":%u,\"type\":\"SCALAR\"},"
            "{\"bufferView\":5,\"componentType\":5126,\"count\":%u,\"type\":\"%s\"}",
            fault == ANIMATION_SINGLE ? 1u : 2u,
            fault == ANIMATION_SINGLE ? 1u : 2u,
            fault == ANIMATION_SINGLE ? "VEC3" : "VEC4");
        if (n < 0 || (size_t)n >= sizeof json-used) exit(1);
        used += (size_t)n;
    }
    n = snprintf(json+used, sizeof json-used, "],\"materials\":[");
    if (n < 0 || (size_t)n >= sizeof json-used)
        exit(1);
    used += (size_t)n;
    for (unsigned p = 0; p < g->primitives; ++p) {
        n = snprintf(json+used, sizeof json-used,
            "%s{\"doubleSided\":true,\"alphaMode\":\"%s\","
            "\"pbrMetallicRoughness\":{\"baseColorFactor\":[%.9g,%.9g,%.9g,%.9g]}}",
            p ? "," : "", g->blend[p] ? "BLEND" : "OPAQUE",
            (double)g->colors[p][0], (double)g->colors[p][1],
            (double)g->colors[p][2], (double)g->colors[p][3]);
        if (n < 0 || (size_t)n >= sizeof json-used)
            exit(1);
        used += (size_t)n;
    }
    n = snprintf(json+used, sizeof json-used, "],\"meshes\":[{\"primitives\":[");
    if (n < 0 || (size_t)n >= sizeof json-used)
        exit(1);
    used += (size_t)n;
    for (unsigned p = 0; p < g->primitives; ++p) {
        n = snprintf(json+used, sizeof json-used,
            "%s{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},"
            "\"indices\":%u,\"material\":%u,\"mode\":4}", p ? "," : "", p+3, p);
        if (n < 0 || (size_t)n >= sizeof json-used)
            exit(1);
        used += (size_t)n;
    }
    n = snprintf(json+used, sizeof json-used, "]}]%s}", extra);
    if (n < 0 || (size_t)n >= sizeof json-used)
        exit(1);
    uint8_t *binary = begin_glb(out, json, used + (size_t)n, binary_length);
    for (unsigned v = 0; v < g->vertices; ++v) {
        for (unsigned c = 0; c < 3; ++c) {
            put_float(binary+v*12+c*4, g->positions[v][c]);
            put_float(binary+normal_offset+v*12+c*4, g->normals[v][c]);
        }
        float u = (float)(v%2);
        if (badge_fixture)
            u *= fault == BADGE_WIDE_CELL ? 0.2f : 0.1f;
        if (v == 0 && (fault == BADGE_ONES_EXTREME || fault == BADGE_TENS_EXTREME))
            u = -FLT_MAX;
        if (v == 0 && fault == BADGE_U_ABOVE)
            u = 1.25f;
        put_float(binary+uv_offset+v*8, u);
        put_float(binary+uv_offset+v*8+4, (float)((v/2)%2));
    }
    for (unsigned i = 0; i < g->primitives*6; ++i) {
        uint16_t index = fault == BAD_INDEX && i == 5 ?
            (uint16_t)g->vertices : g->indices[i];
        binary[index_offset+i*2] = (uint8_t)index;
        binary[index_offset+i*2+1] = (uint8_t)(index >> 8);
    }
    if (fault == NONFINITE)
        put32(binary, 0x7fc00000u);
    if (fault == ANIMATION_SINGLE) {
        put_float(binary+time_offset+8,1);
        put_float(binary+time_offset+12,2);
        put_float(binary+time_offset+16,3);
    } else if (animated) {
        put_float(binary+time_offset+4,2);
        put_float(binary+time_offset+20,1);
        put_float(binary+time_offset+32,-sqrtf(0.75f));
        put_float(binary+time_offset+36,-0.5f);
    }
}

static int load_fixture(rmgui_mesh_model_t *model, const geometry_t *g)
{
    glb_t glb;
    make_glb(&glb, g, VALID);
    memset(model, 0, sizeof *model);
    int rc = rmgui_mesh_load(model, TEST_MODEL_BYTES, glb.bytes, glb.length, NULL);
    expect(rc == RMGUI_MESH_OK, "synthetic GLB", "valid indexed geometry refused");
    return rc == RMGUI_MESH_OK;
}

static void refuse(const uint8_t *bytes, size_t length, int wanted,
                   const char *name, rmgui_mesh_model_t *out,
                   const rmgui_mesh_model_t *before)
{
    size_t size = 0x12345678u;
    int rc = rmgui_mesh_measure(bytes, length, NULL, &size);
    expect(wanted == 1 ? rc != RMGUI_MESH_OK : rc == wanted,
           name, "measure returned wrong refusal");
    expect(size == 0x12345678u, name, "measure wrote output on refusal");
    rc = rmgui_mesh_load(out, TEST_MODEL_BYTES, bytes, length, NULL);
    expect(wanted == 1 ? rc != RMGUI_MESH_OK : rc == wanted,
           name, "load returned wrong refusal");
    expect(memcmp(out, before, sizeof *out) == 0, name,
           "load changed output bytes on refusal");
}

static void check_loader(void)
{
    static const struct { fault_t fault; const char *name; int result; } cases[] = {
        {ACCESSOR_OOB,"accessor crosses bufferView",RMGUI_MESH_INVALID},
        {BAD_INDEX,"index equals vertex count",RMGUI_MESH_INVALID},
        {CYCLE,"self-parent cycle",RMGUI_MESH_INVALID},
        {HUGE_COUNT,"UINT32_MAX accessor count",1},
        {NONFINITE,"NaN vertex",RMGUI_MESH_INVALID},
        {COMPONENT,"u16 position component",RMGUI_MESH_UNSUPPORTED},
        {URI,"external buffer URI",RMGUI_MESH_UNSUPPORTED},
        {SPARSE,"sparse accessor",RMGUI_MESH_UNSUPPORTED},
        {SKIN,"skin",RMGUI_MESH_UNSUPPORTED},
        {REQUIRED_EXTENSION,"required extension",RMGUI_MESH_UNSUPPORTED},
        {BADGE_ONES_EXTREME,"ones digit U=-FLT_MAX",RMGUI_MESH_UNSUPPORTED},
        {BADGE_TENS_EXTREME,"tens digit U=-FLT_MAX",RMGUI_MESH_UNSUPPORTED},
        {BADGE_SHARED,"digit nodes share mesh",RMGUI_MESH_UNSUPPORTED},
        {BADGE_OTHER_SHARED,"digit mesh shared by ordinary node",RMGUI_MESH_UNSUPPORTED},
        {BADGE_NO_MESH,"digit node without mesh",RMGUI_MESH_UNSUPPORTED},
        {BADGE_WIDE_CELL,"digit primitive spans atlas cells",RMGUI_MESH_UNSUPPORTED},
        {BADGE_U_ABOVE,"digit U above one",RMGUI_MESH_UNSUPPORTED}
    };
    geometry_t g = flat_geometry();
    glb_t glb;
    rmgui_mesh_model_t *out = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_model_t *before = allocate(TEST_MODEL_BYTES);
    memset(out, 0xa5, sizeof *out);
    memcpy(before, out, sizeof *before);
    for (size_t i = 0; i < COUNT(cases); ++i) {
        make_glb(&glb, &g, cases[i].fault);
        refuse(glb.bytes, glb.length, cases[i].result, cases[i].name, out, before);
    }
    static const fault_t safe_badges[] = {BADGE_ONES_VALID,BADGE_TENS_VALID};
    for (size_t i = 0; i < COUNT(safe_badges); ++i) {
        make_glb(&glb,&g,safe_badges[i]);
        int result = rmgui_mesh_load(out,TEST_MODEL_BYTES,glb.bytes,glb.length, NULL);
        expect(result == RMGUI_MESH_OK,"safe partial badge",
               "unique digit mesh with U0..0.1 refused");
        if (result == RMGUI_MESH_OK)
            rmgui_mesh_release(out);
        memcpy(out,before,sizeof *out);
    }
    make_glb(&glb, &g, VALID);
    for (size_t length = 0; length < glb.length; ++length)
        refuse(glb.bytes, length, 1, "truncated GLB prefix", out, before);
    put32(glb.bytes+12, UINT32_MAX);
    refuse(glb.bytes, glb.length, RMGUI_MESH_INVALID, "lying JSON chunk", out, before);
    make_glb(&glb, &g, VALID);
    put32(glb.bytes+glb.binary_offset-8, UINT32_MAX);
    refuse(glb.bytes, glb.length, RMGUI_MESH_INVALID, "lying BIN chunk", out, before);
    make_glb(&glb, &g, VALID);
    put32(glb.bytes+8, (uint32_t)(glb.binary_offset-8));
    refuse(glb.bytes, glb.binary_offset-8, RMGUI_MESH_INVALID,
           "missing BIN chunk", out, before);
    make_glb(&glb, &g, VALID);
    put32(glb.bytes+16, 0x004e4942u);
    refuse(glb.bytes, glb.length, RMGUI_MESH_INVALID, "missing JSON chunk", out, before);
    make_glb(&glb, &g, VALID);
    expect(rmgui_mesh_load(out, sizeof *out-1, glb.bytes, glb.length, NULL) == RMGUI_MESH_STORAGE,
           "short model storage", "wrong result");
    expect(memcmp(out, before, sizeof *out) == 0, "short model storage", "output changed");
    refuse(NULL, glb.length, RMGUI_MESH_ARGUMENT, "NULL GLB", out, before);
    expect(rmgui_mesh_measure(glb.bytes, glb.length, NULL, NULL) == RMGUI_MESH_ARGUMENT,
           "NULL measure output", "wrong result");
    expect(rmgui_mesh_load(NULL, TEST_MODEL_BYTES, glb.bytes, glb.length, NULL) == RMGUI_MESH_ARGUMENT,
           "NULL model output", "wrong result");
    rmgui_mesh_limits_t limits = {.bytes = glb.length - 1};
    expect(rmgui_mesh_load(out, TEST_MODEL_BYTES, glb.bytes, glb.length, &limits) == RMGUI_MESH_LIMIT,
           "caller GLB byte budget", "configured budget ignored");
    size_t size = 0;
    expect(rmgui_mesh_measure(glb.bytes, glb.length, NULL, &size) == RMGUI_MESH_OK &&
           size > sizeof *out && size <= TEST_MODEL_BYTES, "measure", "wrong model size");
    if (load_fixture(out, &g)) {
        expect(out->triangle_count == 2 && out->index_count == 6 &&
               out->vertex_count == 4 && out->draw_count == 1,
               "synthetic manifest", "geometry count mismatch");
        rmgui_mesh_release(out);
        memset(before, 0, sizeof *before);
        expect(memcmp(out, before, sizeof *out) == 0, "release", "record not zeroed");
        rmgui_mesh_release(out);
    }
    rmgui_mesh_release(NULL);
    free(before);
    free(out);
}

static rmgui_mesh_camera_t front_camera(void)
{
    rmgui_mesh_camera_t camera = {{0,0,4},{0,0,0},{0,1,0},4};
    return camera;
}

static rmgui_mesh_style_t flat_style(void)
{
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    style.light[0] = 0;
    style.light[1] = 0;
    style.light[2] = 1;
    style.threshold[0] = 0.25f;
    style.threshold[1] = 0.75f;
    for (unsigned band = 0; band < 3; ++band)
        for (unsigned c = 0; c < 3; ++c)
            style.bands[band][c] = 1;
    style.rim_threshold = 0;
    style.outline_width = 0;
    style.supersample = 1;
    return style;
}

static int render(rmgui_fb_t *fb, const rmgui_mesh_instance_t *instance,
                  const rmgui_mesh_camera_t *camera,
                  const rmgui_mesh_style_t *style)
{
    size_t size = rmgui_mesh_scratch_size(instance->model, fb->width, fb->height, style->supersample);
    void *scratch = allocate(size ? size : 1);
    size_t bytes=(size_t)fb->width*(size_t)fb->height*4;
    unsigned char *surface_pixels=allocate(bytes ? bytes : 1);
    unsigned char *composed_pixels=allocate(bytes ? bytes : 1);
    memcpy(composed_pixels,fb->pixels,bytes);
    memset(surface_pixels,0xa7,bytes);
    rmgui_fb_t surface={fb->width,fb->height,surface_pixels};
    rmgui_fb_t composed={fb->width,fb->height,composed_pixels};
    rmgui_rect_t rect = {0,0,fb->width,fb->height};
    int result = rmgui_mesh_paint(fb, rect, rect, instance, camera, style, scratch, size);
    int surface_result=rmgui_mesh_paint_surface(&surface,rect,rect,instance,
        camera,style,scratch,size);
    expect(surface_result==result,"straight surface","result differs from direct paint");
    if (surface_result==RMGUI_MESH_OK) {
        for (int y=0;y<fb->height;++y)
            for (int x=0;x<fb->width;++x) {
                const unsigned char *p=surface_pixels+
                    ((size_t)y*(size_t)fb->width+(size_t)x)*4;
                rmgui_draw_pixel(&composed,x,y,(rmgui_color_t){p[0],p[1],p[2],p[3]});
            }
        expect(memcmp(fb->pixels,composed_pixels,bytes)==0,
            "straight surface OVER","surface composite differs from direct paint");
    }
    free(composed_pixels);
    free(surface_pixels);
    free(scratch);
    expect(result == RMGUI_MESH_OK, "paint", "valid scene refused");
    return result == RMGUI_MESH_OK;
}

static uint8_t srgb(double value)
{
    double encoded = value <= 0.0031308 ? value*12.92 :
        1.055*pow(value, 1.0/2.4)-0.055;
    return (uint8_t)floor(encoded*255+0.5);
}

static int near_byte(uint8_t a, uint8_t b)
{
    return abs((int)a-(int)b) <= 1;
}

static void check_flat(void)
{
    static const float dot[] = {0,0.25f,0.5f,0.75f,1};
    static const unsigned selected[] = {0,1,1,2,2};
    static const float tint[] = {0,0.25f,1};
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_camera_t camera = front_camera();
    rmgui_mesh_style_t style = flat_style();
    rmgui_fb_t fb = {0};
    geometry_t g = flat_geometry();
    expect(rmgui_fb_alloc(&fb, 64, 64) == 0, "flat framebuffer", "allocation failed");
    for (unsigned band = 0; band < 3; ++band)
        for (unsigned c = 0; c < 3; ++c)
            style.bands[band][c] = tint[band];
    for (size_t sample = 0; sample < COUNT(dot); ++sample) {
        for (unsigned v = 0; v < 4; ++v) {
            g.normals[v][0] = sqrtf(1-dot[sample]*dot[sample]);
            g.normals[v][2] = dot[sample];
        }
        if (!load_fixture(model, &g))
            continue;
        if (rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) != RMGUI_MESH_OK) {
            expect(0, "flat instance", "initialization refused");
            rmgui_mesh_release(model);
            continue;
        }
        if (fb.pixels != NULL) {
            rmgui_fb_clear(&fb, (rmgui_color_t){0,0,0,0});
            if (render(&fb, instance, &camera, &style)) {
                const uint8_t *p = fb.pixels + (32*64+32)*4;
                uint8_t expected[4] = {0,0,0,255};
                expected[0] = expected[1] = expected[2] = srgb(tint[selected[sample]]);
                expect(memcmp(p, expected, 4) == 0, "flat band threshold",
                       "N.L classification or linear-to-sRGB differs from arithmetic oracle");
                analytical_hash = hash_bytes(analytical_hash, p, 4);
                expect(fb.pixels[3] == 0, "transparent background", "outside quad painted");
            }
        }
        rmgui_mesh_release(model);
    }
    rmgui_fb_free(&fb);
    free(instance);
    free(model);
}

static void check_orb(void)
{
    static const float xy[][2] = {{0.8f,-0.4f},{0.5f,0},{0,0},
                                  {-0.34f,0.40f},{-0.06f,0.60f}};
    static const int band[] = {0,1,2,3,3};
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_camera_t camera = front_camera();
    rmgui_fb_t fb = {0};
    expect(rmgui_fb_alloc(&fb,48,48) == 0,"orb framebuffer","allocation failed");
    for (int hovered = 0; hovered <= 1; ++hovered) {
        rmgui_mesh_style_t style = rmgui_mesh_style_start_orb(hovered);
        expect(style.outline_width == 0 && style.start_orb == hovered+1,
               "orb style","radial shading must be explicit and outline-free");
        for (size_t s = 0; s < COUNT(xy); ++s) {
            geometry_t g = flat_geometry();
            g.colors[0][0] = g.colors[0][1] = g.colors[0][2] = 0;
            for (unsigned v = 0; v < 4; ++v) {
                g.normals[v][0] = xy[s][0];
                g.normals[v][1] = xy[s][1];
                g.normals[v][2] = sqrtf(1-xy[s][0]*xy[s][0]-xy[s][1]*xy[s][1]);
            }
            if (!load_fixture(model,&g))
                continue;
            expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
                   "orb instance","initialization failed");
            if (fb.pixels != NULL && render(&fb,instance,&camera,&style)) {
                const uint8_t *pixel = fb.pixels+(24*48+24)*4;
                for (int c = 0; c < 3; ++c) {
                    uint8_t expected = band[s] == 3 ?
                        srgb(hovered ? 1.0 : 0.78f) : srgb(style.bands[band[s]][c]);
                    expect(pixel[c] == expected,"orb radial bands",
                           "palette or hover highlight intensity differs from oracle");
                }
                expect(pixel[3] == 255,"orb opacity","orb must be opaque");
            }
            rmgui_mesh_release(model);
        }
    }
    rmgui_fb_free(&fb);
    free(instance);
    free(model);
}

static geometry_t cube_geometry(void)
{
    static const float faces[6][4][3] = {
        {{-1,-1,1},{1,-1,1},{1,1,1},{-1,1,1}},
        {{1,-1,-1},{-1,-1,-1},{-1,1,-1},{1,1,-1}},
        {{1,-1,1},{1,-1,-1},{1,1,-1},{1,1,1}},
        {{-1,-1,-1},{-1,-1,1},{-1,1,1},{-1,1,-1}},
        {{-1,1,1},{1,1,1},{1,1,-1},{-1,1,-1}},
        {{-1,-1,-1},{1,-1,-1},{1,-1,1},{-1,-1,1}}
    };
    static const float normals[6][3] = {{0,0,1},{0,0,-1},{1,0,0},
                                          {-1,0,0},{0,1,0},{0,-1,0}};
    geometry_t g = {0};
    for (unsigned face = 0; face < 6; ++face) {
        quad(&g, face, 0, 1, 1, 1, 1);
        for (unsigned v = 0; v < 4; ++v) {
            memcpy(g.positions[face*4+v], faces[face][v], sizeof faces[face][v]);
            memcpy(g.normals[face*4+v], normals[face], sizeof normals[face]);
        }
    }
    return g;
}

static void check_outline(void)
{
    geometry_t g = cube_geometry();
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_camera_t camera = front_camera();
    rmgui_mesh_style_t style = flat_style();
    style.outline = (rmgui_color_t){0,0,0,255};
    if (load_fixture(model, &g) &&
        rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK) {
        for (int size = 64; size <= 128; size *= 2) {
            rmgui_fb_t fb = {0};
            if (rmgui_fb_alloc(&fb, size, size) != 0) {
                expect(0, "outline framebuffer", "allocation failed");
                continue;
            }
            for (int width = 0; width <= 4; ++width) {
                style.outline_width = width;
                rmgui_fb_clear(&fb, (rmgui_color_t){0,0,0,0});
                if (!render(&fb, instance, &camera, &style))
                    continue;
                int left = size, right = -1;
                for (int x = 0; x < size; ++x) {
                    const uint8_t *p = fb.pixels + ((size/2)*size+x)*4;
                    if (p[3]) {
                        if (left == size) left = x;
                        right = x;
                    }
                }
                expect(left == size/4-width && right == size*3/4-1+width,
                       "cube outline device width", "exterior expansion is not exactly N pixels");
                for (int x = size/4-width; x < size/4; ++x) {
                    const uint8_t *p = fb.pixels + ((size/2)*size+x)*4;
                    expect(memcmp(p, (uint8_t[]){0,0,0,255}, 4) == 0,
                           "cube outline color", "expanded outline is not opaque black");
                }
            }
            rmgui_fb_free(&fb);
        }
        rmgui_mesh_release(model);
    }
    free(instance);
    free(model);
}

static void check_alpha(void)
{
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_camera_t camera = front_camera();
    rmgui_mesh_style_t style = flat_style();
    rmgui_fb_t fb = {0};
    expect(rmgui_fb_alloc(&fb, 64, 64) == 0, "alpha framebuffer", "allocation failed");
    for (int order = 0; order < 4; ++order) {
        geometry_t g = {0};
        unsigned blue = (unsigned)order%2;
        quad(&g, blue, order < 2 ? 0.5f : 0, 0,0,1,0.5f);
        quad(&g, 1-blue, order < 2 ? -0.5f : 0, 1,0,0,0.5f);
        g.vertices = 8;
        g.primitives = 2;
        if (!load_fixture(model, &g))
            continue;
        expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
               "alpha instance", "initialization failed");
        if (fb.pixels != NULL) {
            rmgui_fb_clear(&fb, (rmgui_color_t){0,0,0,0});
            if (render(&fb, instance, &camera, &style)) {
                double red = order == 2 ? 2.0/3 : 1.0/3;
                for (int x = 31; x <= 32; ++x) {
                    const uint8_t *p = fb.pixels+(32*64+x)*4;
                    expect(near_byte(p[0],(uint8_t)((191u*srgb(red)+127u)/255u)) && p[1] == 0 &&
                           near_byte(p[2],(uint8_t)((191u*srgb(1-red)+127u)/255u)) &&
                           near_byte(p[3],191),
                           "alpha centroid/stable order",
                           "wrong linear over, tie order, or shared triangle-edge coverage");
                }
            }
        }
        rmgui_mesh_release(model);
    }
    /* An opaque foreground must occlude even a later blend draw. */
    geometry_t g = {0};
    quad(&g, 0, 0.5f, 0,1,0,1);
    quad(&g, 1, -0.5f, 1,0,0,0.5f);
    if (load_fixture(model, &g)) {
        expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
               "opaque instance", "initialization failed");
        if (fb.pixels != NULL) {
            rmgui_fb_clear(&fb, (rmgui_color_t){0,0,0,0});
            if (render(&fb, instance, &camera, &style))
                expect(memcmp(fb.pixels+(32*64+32)*4,
                              (uint8_t[]){0,255,0,255}, 4) == 0,
                       "opaque occludes blend", "blend ignored opaque depth");
        }
        rmgui_mesh_release(model);
    }
    rmgui_fb_free(&fb);
    free(instance);
    free(model);
}

static void check_paint_refusals(void)
{
    geometry_t g = flat_geometry();
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_instance_t *saved = allocate(TEST_INSTANCE_BYTES);
    rmgui_fb_t fb = {0};
    if (!load_fixture(model, &g))
        goto done;
    expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
           "refusal instance", "initialization failed");
    if (rmgui_fb_alloc(&fb, 32, 32) != 0) {
        expect(0, "refusal framebuffer", "allocation failed");
        goto release;
    }
    size_t bytes = (size_t)fb.width*fb.height*4;
    uint8_t *before = allocate(bytes);
    memset(fb.pixels, 0x6b, bytes);
    memcpy(before, fb.pixels, bytes);
    rmgui_mesh_camera_t camera = front_camera();
    rmgui_mesh_style_t style = flat_style();
    rmgui_rect_t rect = {0,0,32,32};
    size_t size = rmgui_mesh_scratch_size(model, 32,32,1);
    void *scratch = allocate(size+16);
    for (int fault = 0; fault < 13; ++fault) {
        rmgui_mesh_camera_t c = camera;
        rmgui_mesh_style_t s = style;
        const rmgui_mesh_instance_t *pose = instance;
        void *memory = scratch;
        size_t length = size;
        const rmgui_mesh_camera_t *camera_ptr = &c;
        const rmgui_mesh_style_t *style_ptr = &s;
        switch (fault) {
        case 0: length = size ? size-1 : 0; break;
        case 1: memory = NULL; break;
        case 2: s.supersample = 3; break;
        case 3: s.outline_width = 5; break;
        case 4: c.scale = 0; break;
        case 5: c.position[0] = NAN; break;
        case 6: memcpy(c.target,c.position,sizeof c.target); break;
        case 7: s.light[0] = NAN; break;
        case 8: pose = NULL; break;
        case 9: camera_ptr = NULL; break;
        case 10: style_ptr = NULL; break;
        case 11: memory = (uint8_t *)scratch+1; break;
        default: s.start_orb = 3; break;
        }
        expect(rmgui_mesh_paint(&fb,rect,rect,pose,camera_ptr,style_ptr,memory,length)
               != RMGUI_MESH_OK, "paint preflight", "invalid input accepted");
        expect(memcmp(before,fb.pixels,bytes) == 0,
               "paint refusal atomicity", "destination written before refusal");
    }
    expect(rmgui_mesh_paint(&fb,rect,rect,instance,&camera,&style,
                           fb.pixels,bytes) != RMGUI_MESH_OK,
           "overlapping scratch", "framebuffer scratch accepted");
    expect(memcmp(before,fb.pixels,bytes) == 0,
           "overlapping scratch", "destination changed");
    expect(rmgui_mesh_scratch_size(model, 0,32,1) == 0 &&
           rmgui_mesh_scratch_size(model, 32,-1,1) == 0 &&
           rmgui_mesh_scratch_size(model, 32,32,3) == 0 &&
           rmgui_mesh_scratch_size(model, INT_MAX,32,4) == 0,
           "scratch limits", "invalid dimensions or sample count accepted");
    /* A nontrivial rect/clip must preserve every byte outside the intersection. */
    rect = (rmgui_rect_t){4,5,24,20};
    rmgui_rect_t clip = {12,8,5,9};
    expect(rmgui_mesh_paint(&fb,rect,clip,instance,&camera,&style,scratch,size)
           == RMGUI_MESH_OK, "paint clip", "valid clipped paint refused");
    for (int y = 0; y < fb.height; ++y)
        for (int x = 0; x < fb.width; ++x)
            if (x < 12 || x >= 17 || y < 8 || y >= 17)
                expect(memcmp(fb.pixels+(y*32+x)*4,before+(y*32+x)*4,4) == 0,
                       "paint clip", "outside intersection changed");
    copy_instance(saved, instance);
    expect(rmgui_mesh_sample_clip(instance,RMGUI_MESH_REST,NAN,0) != RMGUI_MESH_OK &&
           same_instance(saved, instance),
           "NaN sample", "instance changed on refusal");
    expect(rmgui_mesh_visible(instance,(int)model->node_count,0) != RMGUI_MESH_OK &&
           same_instance(saved, instance),
           "invalid visibility", "instance changed on refusal");
    expect(rmgui_mesh_badge(instance,12) != RMGUI_MESH_OK &&
           same_instance(saved, instance),
           "missing badge", "instance changed on refusal");
    memset(saved,0xa5,sizeof *saved);
    memcpy(instance,saved,sizeof *instance);
    expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, NULL) != RMGUI_MESH_OK &&
           memcmp(saved,instance,sizeof *saved) == 0,
           "NULL instance model", "instance changed on refusal");
    free(scratch);
    free(before);
release:
    rmgui_mesh_release(model);
done:
    rmgui_fb_free(&fb);
    free(saved);
    free(instance);
    free(model);
}

/* Independent double-precision pose oracle: channel interpolation, TRS and
 * ancestor multiplication are checked, rather than merely detecting motion. */
static void multiply(double out[16], const double a[16], const double b[16])
{
    for (unsigned c = 0; c < 4; ++c)
        for (unsigned r = 0; r < 4; ++r) {
            out[c*4+r] = 0;
            for (unsigned k = 0; k < 4; ++k)
                out[c*4+r] += a[k*4+r]*b[c*4+k];
        }
}

static void normalize4(double q[4])
{
    double length = sqrt(q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3]);
    for (unsigned c = 0; c < 4; ++c)
        q[c] /= length;
}

static void channel_value(const rmgui_mesh_channel_t *channel, double time,
                          double out[4])
{
    unsigned a = 0, b;
    while (a+1 < channel->key_count && time >= channel->times[a+1])
        ++a;
    b = a+1 < channel->key_count ? a+1 : a;
    double t = b == a || channel->step || time <= channel->times[a] ? 0 :
        (time-channel->times[a])/(channel->times[b]-channel->times[a]);
    double first[4], second[4];
    for (unsigned c = 0; c < 4; ++c) {
        first[c] = channel->values[a][c];
        second[c] = channel->values[b][c];
    }
    double wa = 1-t, wb = t;
    if (channel->path == RMGUI_MESH_ROTATION) {
        normalize4(first);
        normalize4(second);
        double dot = 0;
        for (unsigned c = 0; c < 4; ++c)
            dot += first[c]*second[c];
        if (dot < 0) {
            dot = -dot;
            for (unsigned c = 0; c < 4; ++c)
                second[c] = -second[c];
        }
        if (dot < 0.9995) {
            double angle = acos(dot > 1 ? 1 : dot);
            wa = sin((1-t)*angle)/sin(angle);
            wb = sin(t*angle)/sin(angle);
        }
    }
    for (unsigned c = 0; c < 4; ++c)
        out[c] = first[c]*wa+second[c]*wb;
    if (channel->path == RMGUI_MESH_ROTATION)
        normalize4(out);
}

static void reference_pose(const rmgui_mesh_node_t *nodes, uint32_t node_count,
                           const rmgui_mesh_channel_t *channels, uint32_t channel_count,
                           double time, double world[TEST_ORACLE_NODES][16])
{
    double local[TEST_ORACLE_NODES][16];
    for (uint32_t n = 0; n < node_count; ++n) {
        const rmgui_mesh_node_t *node = nodes+n;
        double t[4] = {node->translation[0],node->translation[1],node->translation[2],0};
        double q[4] = {node->rotation[0],node->rotation[1],node->rotation[2],node->rotation[3]};
        double s[4] = {node->scale[0],node->scale[1],node->scale[2],0};
        for (uint32_t c = 0; c < channel_count; ++c)
            if (channels[c].node == (int)n)
                channel_value(channels+c,time,
                    channels[c].path == RMGUI_MESH_TRANSLATION ? t :
                    channels[c].path == RMGUI_MESH_ROTATION ? q : s);
        normalize4(q);
        double x = q[0], y = q[1], z = q[2], w = q[3];
        double matrix[16] = {
            (1-2*(y*y+z*z))*s[0],2*(x*y+z*w)*s[0],2*(x*z-y*w)*s[0],0,
            2*(x*y-z*w)*s[1],(1-2*(x*x+z*z))*s[1],2*(y*z+x*w)*s[1],0,
            2*(x*z+y*w)*s[2],2*(y*z-x*w)*s[2],(1-2*(x*x+y*y))*s[2],0,
            t[0],t[1],t[2],1
        };
        memcpy(local[n],matrix,sizeof matrix);
    }
    for (uint32_t n = 0; n < node_count; ++n) {
        double result[16];
        memcpy(result,local[n],sizeof result);
        int parent = nodes[n].parent;
        for (uint32_t depth = 0; parent >= 0 && depth < node_count; ++depth) {
            double next[16];
            multiply(next,local[parent],result);
            memcpy(result,next,sizeof result);
            parent = nodes[parent].parent;
        }
        memcpy(world[n],result,sizeof result);
    }
}

static void check_animation(const char *name, const rmgui_mesh_model_t *model)
{
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_instance_t *start = allocate(TEST_INSTANCE_BYTES);
    double reference[TEST_ORACLE_NODES][16];
    expect(model->clip_count == 1 && model->clips[0].duration > 0 &&
           model->clips[0].channel_count > 0, name, "expected Hover animation missing");
    if (model->clip_count != 1 || model->clips[0].duration <= 0 ||
        model->clips[0].channel_count == 0)
        goto done;
    const rmgui_mesh_clip_t *clip = &model->clips[0];
    float duration = clip->duration;
    expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
           name, "instance initialization failed");
    float times[] = {0,duration*0.5f,duration,-1,duration+1,duration*0.137f,duration*0.731f};
    for (size_t sample = 0; sample < COUNT(times); ++sample) {
        expect(rmgui_mesh_sample_clip(instance,0,times[sample],0) == RMGUI_MESH_OK,
               name, "clamped sample refused");
        double time = times[sample];
        if (time < 0) time = 0;
        if (time > duration) time = duration;
        reference_pose(model->nodes,model->node_count,model->channels+clip->first_channel,
                       clip->channel_count,time,reference);
        for (uint32_t n = 0; n < model->node_count; ++n)
            for (unsigned c = 0; c < 16; ++c)
                expect(fabs(instance->world[n][c]-reference[n][c]) < 0.00003,
                       name, "sample differs from independent TRS/slerp oracle");
    }
    expect(rmgui_mesh_sample_clip(instance,0,0,1) == RMGUI_MESH_OK,name,"start sample refused");
    copy_instance(start, instance);
    for (unsigned loop = 1; loop <= 4; loop *= 2) {
        expect(rmgui_mesh_sample_clip(instance,0,duration*(float)loop,1) == RMGUI_MESH_OK,
               name,"loop seam sample refused");
        expect(memcmp(start->world,instance->world,model->node_count * sizeof *start->world) == 0,
               name,"loop seam is not exactly start pose");
    }
    expect(rmgui_mesh_sample_clip(instance,0,duration*0.5f,1) == RMGUI_MESH_OK,
           name,"middle loop sample refused");
    copy_instance(start, instance);
    expect(rmgui_mesh_sample_clip(instance,0,-duration*0.5f,1) == RMGUI_MESH_OK,
           name,"negative loop sample refused");
    for (uint32_t n = 0; n < model->node_count; ++n)
        for (unsigned c = 0; c < 16; ++c)
            expect(fabsf(start->world[n][c]-instance->world[n][c]) < 0.00003f,
                   name,"negative loop time did not wrap");
done:
    free(start);
    free(instance);
}

static void check_single_key(const rmgui_mesh_model_t *model)
{
    static const float expected[16] = {1,0,0,0,0,1,0,0,0,0,1,0,1,2,3,1};
    static const float times[] = {0,-1,17};
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    expect(model->clip_count == 1 && model->clips[0].duration == 0 &&
           model->clips[0].channel_count == 1,
           "single-key Hover","zero-duration channel missing");
    int result = rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model);
    expect(result == RMGUI_MESH_OK,"single-key Hover","initialization failed");
    if (result == RMGUI_MESH_OK) {
        expect(instance->world[0][12] == 0 && instance->world[0][13] == 0 &&
               instance->world[0][14] == 0,
               "single-key rest","initialization must retain rest pose");
        for (int loop = 0; loop <= 1; ++loop)
            for (size_t t = 0; t < COUNT(times); ++t) {
                expect(rmgui_mesh_sample_clip(instance,0,times[t],loop) == RMGUI_MESH_OK,
                       "single-key Hover","finite sample refused");
                expect(memcmp(instance->world[0],expected,sizeof expected) == 0,
                       "single-key Hover","zero-duration sample skipped keyed translation");
            }
    }
    free(instance);
}

static void check_synthetic_animation(void)
{
    geometry_t g = flat_geometry();
    glb_t glb;
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    for (unsigned kind = 0; kind < 3; ++kind) {
        fault_t fault = kind == 0 ? ANIMATION_LINEAR :
                        kind == 1 ? ANIMATION_STEP : ANIMATION_SINGLE;
        make_glb(&glb,&g,fault);
        memset(model,0,sizeof *model);
        int result = rmgui_mesh_load(model,TEST_MODEL_BYTES,glb.bytes,glb.length, NULL);
        expect(result == RMGUI_MESH_OK,"synthetic Hover","valid animation refused");
        if (result == RMGUI_MESH_OK) {
            if (fault == ANIMATION_SINGLE)
                check_single_key(model);
            else
                check_animation(kind ? "STEP key boundary" : "shortest-path slerp",model);
            rmgui_mesh_release(model);
        }
    }
    free(model);
}

static void check_digit(const rmgui_mesh_model_t *model,
                        const rmgui_mesh_instance_t *instance, int node, int digit)
{
    if (node < 0)
        return;
    int mesh = model->nodes[node].mesh;
    unsigned checked = 0;
    for (uint32_t p = 0; p < model->primitive_count; ++p) {
        const rmgui_mesh_primitive_t *primitive = model->primitives+p;
        if (primitive->mesh != mesh)
            continue;
        float minimum = 1;
        for (uint32_t v = primitive->first_vertex;
             v < primitive->first_vertex+primitive->vertex_count; ++v)
            if (model->vertices[v].uv[0] < minimum)
                minimum = model->vertices[v].uv[0];
        double cell = floor((double)minimum*10+0.00001);
        for (uint32_t v = primitive->first_vertex;
             v < primitive->first_vertex+primitive->vertex_count; ++v) {
            double local = model->vertices[v].uv[0]*10-cell;
            if (local < 0) local = 0;
            if (local > 1) local = 1;
            expect(fabs(instance->uv[v][0]-(digit+local)/10) < 0.000002 &&
                   instance->uv[v][1] == model->vertices[v].uv[1],
                   "badge private UV", "digit cell or V differs from atlas arithmetic");
            ++checked;
        }
    }
    expect(checked > 0,"badge digit geometry","no digit vertices checked");
}

static void check_badge(const rmgui_mesh_model_t *model)
{
    static const int counts[] = {0,1,9,10,12,99,100,-1};
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_instance_t *other = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_instance_t *saved = allocate(TEST_INSTANCE_BYTES);
    int badge = rmgui_mesh_node_find(model,"NotificationBadge");
    int ones = rmgui_mesh_node_find(model,"BadgeDigitOnes");
    int tens = rmgui_mesh_node_find(model,"BadgeDigitTens");
    expect(badge >= 0 && ones >= 0 && tens >= 0,"badge nodes","named nodes missing");
    if (badge < 0 || ones < 0 || tens < 0)
        goto done;
    expect(model->clip_count == 1,"badge animation","expected Hover animation missing");
    if (model->clip_count != 1)
        goto done;
    expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK &&
           rmgui_mesh_instance_init(other, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
           "badge instances","initialization failed");
    copy_instance(saved, other);
    for (size_t i = 0; i < COUNT(counts); ++i) {
        int count = counts[i] < 0 ? 0 : counts[i] > 99 ? 99 : counts[i];
        expect(rmgui_mesh_badge(instance,counts[i]) == RMGUI_MESH_OK,
               "badge count","valid count refused");
        expect(instance->visible[badge] == (count != 0) &&
               instance->visible[tens] == (count >= 10),
               "badge visibility","zero/tens visibility wrong");
        if (count) {
            check_digit(model,instance,ones,count%10);
            if (count >= 10)
                check_digit(model,instance,tens,count/10);
        }
        expect(same_instance(saved, other),
               "independent badge instance","another instance changed");
        copy_instance(saved, instance);
        expect(rmgui_mesh_badge(instance,counts[i]) == RMGUI_MESH_OK &&
               same_instance(saved, instance),
               "badge idempotence","repeated count accumulates UV changes");
        expect(rmgui_mesh_sample_clip(instance,0,model->clips[0].duration*0.5f,0) == RMGUI_MESH_OK,
               "badge animation","sample refused");
        expect(memcmp(saved->uv,instance->uv,model->vertex_count * sizeof *saved->uv) == 0 &&
               memcmp(saved->visible,instance->visible,model->node_count) == 0,
               "badge animation","sample reset private UV or visibility");
        copy_instance(saved, other);
    }
done:
    free(saved);
    free(other);
    free(instance);
}

static uint32_t crc32_bytes(const uint8_t *bytes, size_t length)
{
    uint32_t crc = UINT32_MAX;
    for (size_t i = 0; i < length; ++i) {
        crc ^= bytes[i];
        for (unsigned bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (0u-(crc&1u)));
    }
    return ~crc;
}

static void big32(uint8_t *bytes, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i)
        bytes[i] = (uint8_t)(value >> (24-i*8));
}

static int png_chunk(FILE *file, const char type[4], const uint8_t *data, size_t length)
{
    uint8_t *chunk = allocate(length+12);
    big32(chunk,(uint32_t)length);
    memcpy(chunk+4,type,4);
    if (length)
        memcpy(chunk+8,data,length);
    big32(chunk+8+length,crc32_bytes(chunk+4,length+4));
    int okay = fwrite(chunk,1,length+12,file) == length+12;
    free(chunk);
    return okay;
}

/* Dependency-free RGBA PNG evidence: filter zero and stored DEFLATE blocks. */
static void write_png(const char *name, const rmgui_fb_t *fb)
{
    char path[1024];
    int n = snprintf(path,sizeof path,"%s/%s.png",dump_directory,name);
    if (n < 0 || (size_t)n >= sizeof path) {
        expect(0,"PNG path","path exceeds evidence helper limit");
        return;
    }
    FILE *file = fopen(path,"wb");
    if (file == NULL) {
        expect(0,path,"cannot open PNG output");
        return;
    }
    size_t row = (size_t)fb->width*4+1;
    size_t length = row*(size_t)fb->height;
    uint8_t *raw = allocate(length);
    for (int y = 0; y < fb->height; ++y) {
        raw[(size_t)y*row] = 0;
        memcpy(raw+(size_t)y*row+1,fb->pixels+(size_t)y*fb->width*4,row-1);
    }
    size_t blocks = (length+65534)/65535;
    uint8_t *zlib = allocate(length+blocks*5+6);
    zlib[0] = 0x78;
    zlib[1] = 0x01;
    size_t out = 2;
    for (size_t offset = 0; offset < length;) {
        size_t part = length-offset > 65535 ? 65535 : length-offset;
        unsigned count = (unsigned)part;
        zlib[out++] = offset+part == length ? 1 : 0;
        zlib[out++] = (uint8_t)count;
        zlib[out++] = (uint8_t)(count >> 8);
        zlib[out++] = (uint8_t)~count;
        zlib[out++] = (uint8_t)(~count >> 8);
        memcpy(zlib+out,raw+offset,part);
        out += part;
        offset += part;
    }
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < length; ++i) {
        a = (a+raw[i])%65521;
        b = (b+a)%65521;
    }
    big32(zlib+out,(b << 16)|a);
    out += 4;
    uint8_t header[13] = {0};
    big32(header,(uint32_t)fb->width);
    big32(header+4,(uint32_t)fb->height);
    header[8] = 8;
    header[9] = 6;
    int okay = fwrite("\211PNG\r\n\032\n",1,8,file) == 8 &&
        png_chunk(file,"IHDR",header,sizeof header) &&
        png_chunk(file,"IDAT",zlib,out) && png_chunk(file,"IEND",NULL,0);
    if (fclose(file) != 0)
        okay = 0;
    expect(okay,path,"PNG write failed");
    free(zlib);
    free(raw);
}

typedef struct {
    const char *name;
    unsigned triangles, materials, meshes, draws, vertices, nodes;
} manifest_t;

static const manifest_t assets[] = {
    {"volume",568,3,1,3,426,1},
    {"bell",1044,5,5,7,668,8},
    {"bug",1213,5,5,11,971,9},
    {"gear",640,2,1,2,1088,2}
};

static uint8_t *read_asset(const char *name, size_t *length)
{
    char path[128];
    int n = snprintf(path,sizeof path,"assets/tycoon/%s.glb",name);
    if (n < 0 || (size_t)n >= sizeof path)
        exit(1);
    FILE *file = fopen(path,"rb");
    if (file == NULL) {
        expect(0,path,"missing required real asset");
        return NULL;
    }
    if (fseek(file,0,SEEK_END) != 0) {
        expect(0,path,"seek failed");
        if (fclose(file) != 0) expect(0,path,"close failed");
        return NULL;
    }
    long size = ftell(file);
    if (size <= 0 || (uint64_t)size > UINT32_MAX || fseek(file,0,SEEK_SET) != 0) {
        expect(0,path,"invalid asset size or seek failure");
        if (fclose(file) != 0) expect(0,path,"close failed");
        return NULL;
    }
    uint8_t *bytes = allocate((size_t)size);
    int okay = fread(bytes,1,(size_t)size,file) == (size_t)size;
    if (fclose(file) != 0) okay = 0;
    if (!okay) {
        expect(0,path,"read failed");
        free(bytes);
        return NULL;
    }
    *length = (size_t)size;
    return bytes;
}

static void image_case(const char *name, const rmgui_mesh_instance_t *instance,
                       int size, const rmgui_mesh_camera_t *camera,
                       const rmgui_mesh_style_t *style)
{
    rmgui_fb_t first = {0}, second = {0};
    if (rmgui_fb_alloc(&first,size,size) != 0 || rmgui_fb_alloc(&second,size,size) != 0) {
        expect(0,name,"framebuffer allocation failed");
        goto done;
    }
    if (!render(&first,instance,camera,style) || !render(&second,instance,camera,style))
        goto done;
    size_t bytes = (size_t)size*size*4;
    expect(memcmp(first.pixels,second.pixels,bytes) == 0,
           name,"two renders differ (uninitialized scratch or nondeterminism)");
    unsigned coverage = 0;
    for (size_t i = 3; i < bytes; i += 4)
        coverage += first.pixels[i] != 0;
    expect(coverage > 0 && coverage < (unsigned)(size*size),
           name,"empty rendering or no transparent background");
    if (strcmp(name,"bell_48_badge_12") == 0) {
        unsigned white = 0;
        for (size_t p = 0; p < bytes; p += 4)
            white += first.pixels[p] >= 224 && first.pixels[p+1] >= 224 &&
                     first.pixels[p+2] >= 224 && first.pixels[p+3] >= 128;
        expect(white >= 4,name,"subpixel badge ink lost its unlit white contrast");
    }
    pixel_hash = hash_bytes(pixel_hash,name,strlen(name));
    pixel_hash = hash_bytes(pixel_hash,first.pixels,bytes);
    if (dump_directory != NULL)
        write_png(name,&first);
done:
    rmgui_fb_free(&second);
    rmgui_fb_free(&first);
}

static void print_bytes(const char *name, size_t length,
                        const rmgui_mesh_model_t *model)
{
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    printf("bytes %s input=%zu model=%zu instance=%zu atlas=%zu "
           "scratch48=%zu scratch64=%zu scratch256=%zu ss=%d\n",
           name,length,model->storage_size,rmgui_mesh_instance_size(model),
           (size_t)model->atlas.width*(size_t)model->atlas.height*4,
           rmgui_mesh_scratch_size(model, 48,48,style.supersample),
           rmgui_mesh_scratch_size(model, 64,64,style.supersample),
           rmgui_mesh_scratch_size(model, 256,256,style.supersample),style.supersample);
}

static double image_delta(const rmgui_fb_t *a, const rmgui_fb_t *b)
{
    double difference = 0;
    for (int p = 0; p < a->width*a->height; ++p) {
        const uint8_t *aa = a->pixels+p*4, *bb = b->pixels+p*4;
        for (int c = 0; c < 3; ++c)
            difference += fabs((double)aa[c]*aa[3]/255-(double)bb[c]*bb[3]/255);
        difference += abs((int)aa[3]-(int)bb[3]);
    }
    return difference/(a->width*a->height*4);
}

static void image_measure(const char *name, const rmgui_fb_t *fb, int ss, int width,
                           int frame, double temporal, double reference)
{
    unsigned coverage = 0, white = 0, neutral_peak = 0;
    for (int p = 0; p < fb->width*fb->height; ++p) {
        const uint8_t *pixel = fb->pixels+p*4;
        coverage += pixel[3] != 0;
        white += pixel[0] >= 224 && pixel[1] >= 224 &&
                 pixel[2] >= 224 && pixel[3] >= 128;
        if (pixel[3] == 255 && pixel[0] == pixel[1] && pixel[1] == pixel[2] &&
            pixel[0] > neutral_peak)
            neutral_peak = pixel[0];
    }
    printf("%s,%d,%d,%d,%d,%u,%u,%.6f,%.6f,%u\n",
           name,fb->width,ss,width,frame,coverage,white,temporal,reference,neutral_peak);
}

static void baseline_png(const char *directory, const char *name)
{
    char path[1024], output[128];
    int n = snprintf(path,sizeof path,"%s/%s.png",directory,name);
    if (n < 0 || (size_t)n >= sizeof path) exit(1);
    FILE *file = fopen(path,"rb");
    if (file == NULL) {
        expect(0,path,"baseline PNG unavailable");
        return;
    }
    long length = -1;
    if (fseek(file,0,SEEK_END) == 0)
        length = ftell(file);
    int okay = length > 0 && (uint64_t)length <= UINT32_MAX &&
               fseek(file,0,SEEK_SET) == 0;
    uint8_t *bytes = allocate(okay ? (size_t)length : 1);
    if (okay)
        okay = fread(bytes,1,(size_t)length,file) == (size_t)length;
    if (fclose(file) != 0)
        okay = 0;
    rmgui_fb_t fb = {0};
    if (okay)
        okay = rmgui_image_decode_png(&fb,bytes,(size_t)length,NULL) == 0;
    expect(okay,path,"baseline PNG read/decode failed");
    if (okay) {
        n = snprintf(output,sizeof output,"before_%s",name);
        if (n < 0 || (size_t)n >= sizeof output) exit(1);
        write_png(output,&fb);
        image_measure(output,&fb,2,1,0,0,0);
    }
    rmgui_fb_free(&fb);
    free(bytes);
}

static void animation_evidence(const char *name, rmgui_mesh_instance_t *instance,
                                const rmgui_mesh_camera_t *camera)
{
    enum { SIZE = 48, FRAMES = 17 };
    expect(instance->model->clip_count == 1,name,"expected Hover animation missing");
    if (instance->model->clip_count != 1)
        return;
    float duration = instance->model->clips[0].duration;
    for (int ss = 1; ss <= 4; ss *= 2) {
        rmgui_fb_t current = {0}, previous = {0}, reference = {0}, strip = {0};
        if (rmgui_fb_alloc(&current,SIZE,SIZE) != 0 ||
            rmgui_fb_alloc(&previous,SIZE,SIZE) != 0 ||
            rmgui_fb_alloc(&reference,SIZE,SIZE) != 0 ||
            rmgui_fb_alloc(&strip,SIZE*FRAMES,SIZE) != 0) {
            expect(0,name,"animation evidence allocation failed");
            goto done;
        }
        rmgui_mesh_style_t style = rmgui_mesh_style_default();
        style.supersample = ss;
        for (int frame = 0; frame < FRAMES; ++frame) {
            expect(rmgui_mesh_sample_clip(instance,0,duration*(float)frame/(FRAMES-1),0)
                   == RMGUI_MESH_OK,name,"animation sample refused");
            rmgui_fb_clear(&current,(rmgui_color_t){0,0,0,0});
            rmgui_fb_clear(&reference,(rmgui_color_t){0,0,0,0});
            if (!render(&current,instance,camera,&style))
                break;
            rmgui_mesh_style_t reference_style = style;
            reference_style.supersample = 4;
            if (!render(&reference,instance,camera,&reference_style))
                break;
            image_measure(name,&current,ss,1,frame,
                          frame ? image_delta(&current,&previous) : 0,
                          image_delta(&current,&reference));
            for (int y = 0; y < SIZE; ++y)
                memcpy(strip.pixels+((size_t)y*SIZE*FRAMES+frame*SIZE)*4,
                       current.pixels+(size_t)y*SIZE*4,SIZE*4);
            memcpy(previous.pixels,current.pixels,SIZE*SIZE*4);
        }
        char output[96];
        int n = snprintf(output,sizeof output,"%s_48_ss%d_width1_animation",name,ss);
        if (n < 0 || (size_t)n >= sizeof output) exit(1);
        write_png(output,&strip);
done:
        rmgui_fb_free(&strip);
        rmgui_fb_free(&reference);
        rmgui_fb_free(&previous);
        rmgui_fb_free(&current);
    }
}

/* CSV deltas are mean absolute premultiplied encoded RGBA byte differences.
 * Temporal deltas include intended motion; ss4 deltas compare identical poses.
 * Baseline PNGs are copied from the explicit retained pre-treatment directory. */
static void fix_evidence(const char *baseline)
{
    puts("icon,size,ss,outline_width,frame,coverage_pixels,white_ink_pixels,temporal_l1,ss4_l1,neutral_peak");
    static const int sizes[] = {48,64,256};
    static const int counts[] = {0,7,12,99};
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_model_t *saved = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    for (size_t asset = 1; asset < COUNT(assets); ++asset) {
        const char *name = assets[asset].name;
        size_t length;
        uint8_t *bytes = read_asset(name,&length);
        if (bytes == NULL)
            continue;
        int loaded = rmgui_mesh_load(model,TEST_MODEL_BYTES,bytes,length, NULL) == RMGUI_MESH_OK;
        expect(loaded,name,"evidence GLB refused");
        free(bytes);
        if (!loaded)
            continue;
        memcpy(saved,model,model->storage_size);
        expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
               name,"evidence instance refused");
        if (strcmp(name,"bug") == 0 || strcmp(name,"gear") == 0) {
            for (size_t s = 0; s < COUNT(sizes); ++s) {
                char output[96];
                int n = snprintf(output,sizeof output,"%s_%d_rest",name,sizes[s]);
                if (n < 0 || (size_t)n >= sizeof output) exit(1);
                baseline_png(baseline,output);
                rmgui_fb_t fb = {0};
                if (rmgui_fb_alloc(&fb,sizes[s],sizes[s]) != 0) {
                    expect(0,name,"rest evidence allocation failed");
                    continue;
                }
                rmgui_mesh_style_t style = rmgui_mesh_style_default();
                n = snprintf(output,sizeof output,"after_%s_%d_rest",name,sizes[s]);
                if (n < 0 || (size_t)n >= sizeof output) exit(1);
                if (render(&fb,instance,&camera,&style)) {
                    write_png(output,&fb);
                    image_measure(output,&fb,2,1,0,0,0);
                }
                rmgui_fb_free(&fb);
            }
            animation_evidence(name,instance,&camera);
        } else
            for (size_t s = 0; s < COUNT(sizes); ++s) {
                char output[96];
                int n = snprintf(output,sizeof output,"%s_%d_rest",name,sizes[s]);
                if (n < 0 || (size_t)n >= sizeof output) exit(1);
                baseline_png(baseline,output);
                rmgui_fb_t fb = {0};
                if (rmgui_fb_alloc(&fb,sizes[s],sizes[s]) != 0) {
                    expect(0,name,"evidence framebuffer allocation failed");
                    continue;
                }
                for (int state = 0; state < 4; ++state) {
                    rmgui_mesh_style_t style = rmgui_mesh_style_default();
                    expect(rmgui_mesh_badge(instance,counts[state]) == RMGUI_MESH_OK,
                           name,"evidence badge refused");
                    n = snprintf(output,sizeof output,"after_%s_%d_badge_%02d",
                                 name,sizes[s],counts[state]);
                    if (n < 0 || (size_t)n >= sizeof output) exit(1);
                    rmgui_fb_clear(&fb,(rmgui_color_t){0,0,0,0});
                    if (render(&fb,instance,&camera,&style)) {
                        write_png(output,&fb);
                        image_measure(output,&fb,style.supersample,style.outline_width,0,0,0);
                    }
                }
                rmgui_fb_free(&fb);
            }
        expect(memcmp(saved,model,model->storage_size) == 0,
               name,"visual treatment mutated immutable model");
        rmgui_mesh_release(model);
    }
    free(instance);
    free(saved);
    free(model);
}

static void check_assets(void)
{
    static const int sizes[] = {48,64,256};
    static const int counts[] = {0,7,12,99};
    rmgui_mesh_model_t *model = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_model_t *saved = allocate(TEST_MODEL_BYTES);
    rmgui_mesh_instance_t *instance = allocate(TEST_INSTANCE_BYTES);
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    for (size_t asset = 0; asset < COUNT(assets); ++asset) {
        const manifest_t *manifest = assets+asset;
        size_t length = 0, measured = 0;
        uint8_t *bytes = read_asset(manifest->name,&length);
        if (bytes == NULL)
            continue;
        uint32_t input_hash = hash_bytes(2166136261u,bytes,length);
        expect(rmgui_mesh_measure(bytes,length, NULL, &measured) == RMGUI_MESH_OK &&
               measured > sizeof *model && measured <= TEST_MODEL_BYTES,manifest->name,"asset measure failed");
        memset(model,0,sizeof *model);
        int result = rmgui_mesh_load(model,TEST_MODEL_BYTES,bytes,length, NULL);
        expect(result == RMGUI_MESH_OK,manifest->name,"real GLB refused");
        if (result != RMGUI_MESH_OK) {
            free(bytes);
            continue;
        }
        memcpy(saved,model,model->storage_size);
        uint32_t atlas_hash = hash_bytes(2166136261u,model->atlas.pixels,
            (size_t)model->atlas.width*(size_t)model->atlas.height*4);
        expect(model->triangle_count == manifest->triangles &&
               model->index_count == manifest->triangles*3 &&
               model->material_count == manifest->materials &&
               model->primitive_count == manifest->draws &&
               model->mesh_count == manifest->meshes && model->draw_count == manifest->draws &&
               model->vertex_count == manifest->vertices && model->node_count == manifest->nodes,
               manifest->name,"exact triangle/material/mesh/draw/vertex/node manifest mismatch");
        expect(rmgui_mesh_node_find(model,"missing-test-node") == -1 &&
               rmgui_mesh_node_find(NULL,"anything") == -1 &&
               rmgui_mesh_node_find(model,NULL) == -1,
               manifest->name,"node lookup failure contract");
        if (strcmp(manifest->name,"bell") == 0) {
            check_animation(manifest->name,model);
            check_badge(model);
        }
        if (strcmp(manifest->name,"gear") == 0)
            check_animation(manifest->name,model);
        expect(rmgui_mesh_instance_init(instance, TEST_INSTANCE_BYTES, model) == RMGUI_MESH_OK,
               manifest->name,"instance initialization failed");
        style = rmgui_mesh_style_default();
        for (size_t s = 0; s < COUNT(sizes); ++s) {
            char name[96];
            int n = snprintf(name,sizeof name,"%s_%d_rest",manifest->name,sizes[s]);
            if (n < 0 || (size_t)n >= sizeof name) exit(1);
            image_case(name,instance,sizes[s],&camera,&style);
        }
        if (strcmp(manifest->name,"bell") == 0)
            for (size_t s = 0; s < 2; ++s)
                for (size_t c = 0; c < COUNT(counts); ++c) {
                    expect(rmgui_mesh_badge(instance,counts[c]) == RMGUI_MESH_OK,
                           "bell image badge","badge refused");
                    char name[96];
                    int n = snprintf(name,sizeof name,"bell_%d_badge_%02d",sizes[s],counts[c]);
                    if (n < 0 || (size_t)n >= sizeof name) exit(1);
                    image_case(name,instance,sizes[s],&camera,&style);
                }
        if (strcmp(manifest->name,"bug") == 0 || strcmp(manifest->name,"gear") == 0) {
            expect(model->clip_count == 1,manifest->name,"expected Hover animation missing");
            if (model->clip_count == 1)
                for (unsigned quarter = 1; quarter <= 2; ++quarter) {
                    expect(rmgui_mesh_sample_clip(instance,0,model->clips[0].duration*(float)quarter/4,0)
                           == RMGUI_MESH_OK,manifest->name,"animation image sample refused");
                    char name[96];
                    int n = snprintf(name,sizeof name,"%s_64_t_%sT",manifest->name,
                                     quarter == 1 ? "025" : "050");
                    if (n < 0 || (size_t)n >= sizeof name) exit(1);
                    image_case(name,instance,64,&camera,&style);
                }
        }
        /* Visibility inheritance must suppress the entire scene when all roots hide. */
        for (uint32_t n = 0; n < model->node_count; ++n)
            if (model->nodes[n].parent < 0)
                expect(rmgui_mesh_visible(instance,(int)n,0) == RMGUI_MESH_OK,
                       manifest->name,"root hide refused");
        rmgui_fb_t hidden = {0};
        if (rmgui_fb_alloc(&hidden,48,48) == 0) {
            memset(hidden.pixels,0x37,48*48*4);
            if (render(&hidden,instance,&camera,&style)) {
                unsigned changed = 0;
                for (size_t p = 0; p < 48*48*4; ++p)
                    changed += hidden.pixels[p] != 0x37;
                expect(changed == 0,manifest->name,"hidden root descendants still painted");
            }
            rmgui_fb_free(&hidden);
        } else {
            expect(0,manifest->name,"hidden framebuffer allocation failed");
        }
        expect(memcmp(model,saved,model->storage_size) == 0 &&
               hash_bytes(2166136261u,model->atlas.pixels,
                   (size_t)model->atlas.width*(size_t)model->atlas.height*4) == atlas_hash,
               manifest->name,"pose/badge/paint mutated shared model or atlas");
        expect(hash_bytes(2166136261u,bytes,length) == input_hash,
               manifest->name,"loader mutated source GLB");
        if (bytes_mode)
            print_bytes(manifest->name,length,model);
        rmgui_mesh_release(model);
        free(bytes);
    }
    free(instance);
    free(saved);
    free(model);
}

#include "mesh_large_cases.h"

/* Run all contracts, or emit the requested deterministic/evidence output.
 * Invalid options return 2; a violated contract or failed evidence write is 1. */
int main(int argc, char **argv)
{
    int digest = 0, pixels = 0;
    if (argc == 2 && strcmp(argv[1], "--bench-globe") == 0) {
        benchmark_large_globe();
        return failures ? 1 : 0;
    }
    if (argc == 2 && strcmp(argv[1],"--digest") == 0)
        digest = 1;
    else if (argc == 2 && strcmp(argv[1],"--pixel-digest") == 0)
        pixels = 1;
    else if (argc == 2 && strcmp(argv[1],"--bytes") == 0)
        bytes_mode = 1;
    else if (argc == 3 && strcmp(argv[1],"--dump") == 0)
        dump_directory = argv[2];
    else if ((argc == 3 || argc == 4) && strcmp(argv[1],"--fix-dump") == 0) {
        dump_directory = argv[2];
        fix_evidence(argc == 4 ? argv[3] : "/tmp/CelMesh");
        return failures ? 1 : 0;
    }
    else if (argc != 1) {
        fprintf(stderr,"usage: test-mesh [--digest | --pixel-digest | --bytes | --bench-globe | --dump DIR | --fix-dump DIR [BASELINE]]\n");
        return 2;
    }
    check_flat();
    if (!digest) {
        check_orb();
        check_loader();
        check_synthetic_animation();
        check_clip_fixtures();
        check_outline();
        check_alpha();
        check_paint_refusals();
        check_assets();
        check_metadata_capacities();
        check_u16_capacities();
        check_large_limits();
        check_large_globe();
    }
    if (failures)
        return 1;
    if (digest)
        printf("digest=%08x\n",(unsigned)analytical_hash);
    else if (pixels)
        printf("digest=%08x\n",(unsigned)pixel_hash);
    else
        puts("mesh: GLB refusals, manifests, poses, private badges, raster oracles and deterministic assets PASS");
    return 0;
}
