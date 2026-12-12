#include "gpu_bench.c"
#include "native_blur.h"
#include "native_effects.h"
#include "native_image.h"
#include <errno.h>
#include <inttypes.h>

#define ATTR_FRAMES 120
#define ATTR_WARMUP 30
#define ATTR_SCENES 5
#define ATTR_VARIANTS 4
#define ATTR_RUNS (2u * INSTANCE_BUDGET)
#define ATTR_OUTPUT_BYTES (8L * 1024L * 1024L - 16384L)

enum { ATTR_GLYPH, ATTR_FRAME_SHADOW, ATTR_OTHER, ATTR_STRUCTURAL, ATTR_CLASSES };
static const char *const attr_classes[] = {"glyph", "frame-shadow", "other", "structural"};
static const char *const attr_variants[] = {
    "baseline", "ablate-glyph", "ablate-frame-shadow", "ablate-other"
};
static const char *const attr_names[] = {
    "synthetic/dense-text-translucent-windows@1x",
    "synthetic/dense-text-translucent-windows@2x",
    "showcase/SKINS@1x", "showcase/BACKDROPS@1x", "showcase/BACKDROPS@2x"
};
static const char *const attr_programs[] = {
    "CHEAP", "PAINT", "POLYGON", "BLUR", "COPY", "FIELD", "GEOMETRY", "EFFECTS"
};
enum { ATTR_KEEP, ATTR_IMAGE, ATTR_FIELD_EFFECTS, ATTR_FAMILIES };
static const char *const attr_family_names[] = {"unselected", "native-image", "field-effects"};
static const char *const attr_family_variants[] = {
    "baseline", "omit-native-image", "omit-field-effects"
};
static int attr_families;
typedef struct {
    size_t instances[ATTR_FAMILIES], carriers[3];
    uint64_t identities[ATTR_FAMILIES], glyph_identity, structural_identity, carrier_identity[3];
} attr_family_census_t;
typedef struct {
    size_t calls[RMGUI_CMD_COUNT], emitted[RMGUI_CMD_COUNT], culled[RMGUI_CMD_COUNT];
    size_t producing[RMGUI_CMD_COUNT];
    size_t fused[4], native_images, field_effects, vgrad;
} attr_family_proof_t;
typedef struct {
    size_t instances, runs, classes[ATTR_CLASSES];
    size_t members[RMGUI_NATIVE_PROGRAM_COUNT][256];
    size_t program_classes[RMGUI_NATIVE_PROGRAM_COUNT][ATTR_CLASSES];
    attr_family_census_t families;
} attr_census_t;
typedef struct {
    attr_census_t pre, post;
    size_t passes, dependencies, removed, removed_runs, split_runs;
} attr_facts_t;
typedef struct {
    sg_pass render;
    rmgui__native_pass_t native;
} attr_pass_t;
typedef struct {
    uint64_t ns[ATTR_FRAMES];
    int count, queries, available, disjoint, error, checked, pass;
    uint64_t hash, control_hash, stream_hash;
    size_t different, removed;
    size_t control_draws, control_draw_instances, draws, draw_instances;
    unsigned max_difference;
    native_report reference;
    attr_facts_t facts;
    const char *stage;
    const char *producer_status, *refused_stage, *refused_op, *failure_detail;
    rmgui_native_result_t failure_code;
    rmgui_native_status_t failure_verdict;
    int attempted, failure_code_valid, failure_verdict_valid;
    int scene_code, scene_code_valid;
    GLenum gl_error;
    native_report omitted_reference;
    native_bench_aggregate omitted_aggregate;
    size_t filtered_ops[RMGUI_CMD_COUNT], encoded_classes[ATTR_CLASSES];
    size_t glyph_encode_calls, shadow_encode_calls;
    size_t field_draws, field_remapped_draws, field_retained_draws, field_retained_remapped_draws;
    size_t retained_original_run, retained_filtered_run;
    uint64_t origin_hash, oracle_hash;
    int class_map_checked, oracle_checked, oracle_validation_attempted;
    int oracle_replay_attempted, oracle_replay_code;
    rmgui_target_status_t oracle_validation_code;
    attr_family_proof_t family_proof;
    size_t omitted_ops[RMGUI_CMD_COUNT];
    int family_checked;
} attr_result_t;
static rmgui__native_run_t *attr_runs;
static size_t *attr_map;
static unsigned char *attr_seen, *attr_baseline;
static size_t *attr_origins;
static unsigned char *attr_instance_classes;
static rmgui_draw_command_t *attr_oracle_commands;
static rmgui_native_t *attr_encoding;
static size_t attr_encode_calls[2];
static int attr_encode_error;
static unsigned char *attr_instance_families;
static attr_family_proof_t attr_family_proof;
static sg_trace_hooks attr_previous_hooks;
static sg_pipeline attr_retained_pipeline;
typedef struct {
    rmgui_native_t *native;
    rmgui__native_run_t *original;
    size_t original_count;
    attr_result_t *out;
    int valid;
} attr_replay_t;
typedef struct {
    attr_replay_t *replay;
    size_t original, filtered;
} attr_field_draw_t;
static attr_replay_t *attr_replay;
static attr_field_draw_t *attr_field_draw;
static size_t attr_structural_first = SIZE_MAX;
static rmgui__gpu_slot_id attr_root;
static attr_pass_t attr_passes[1024];
static size_t attr_pass_count;
static attr_result_t attr_results[ATTR_SCENES][ATTR_VARIANTS];
static size_t attr_opcodes[ATTR_SCENES][RMGUI_CMD_COUNT];
static int attr_failed;
typedef void (*attr_query_available_fn)(GLuint, GLenum, GLuint *);
static attr_query_available_fn attr_query_available;
static size_t attr_draws, attr_draw_instances;

#if !defined(SOKOL_GLES3) || defined(SOKOL_GLCORE) || defined(_SOKOL_GL_HAS_BASEINSTANCE)
#error "Attribution draw wrappers require GLES3 without base-instance entrypoints"
#endif

enum {
    ATTR_ARRAYS, ATTR_ELEMENTS, ATTR_ARRAYS_INSTANCED, ATTR_ELEMENTS_INSTANCED,
    ATTR_ELEMENTS_BASE_VERTEX, ATTR_ELEMENTS_INSTANCED_BASE_VERTEX, ATTR_GL_DRAWS
};
static const char *const attr_gl_draw_names[] = {
    "glDrawArrays", "glDrawElements", "glDrawArraysInstanced", "glDrawElementsInstanced",
    "glDrawElementsBaseVertex", "glDrawElementsInstancedBaseVertex"
};
static size_t attr_gl_calls[ATTR_GL_DRAWS];

static void attr_issued(int boundary, GLsizei instances)
{
    ++attr_gl_calls[boundary];
    ++attr_draws;
    if (instances > 0) attr_draw_instances += (size_t)instances;
}

extern void __real_glDrawArrays(GLenum, GLint, GLsizei);
extern void __real_glDrawElements(GLenum, GLsizei, GLenum, const void *);
extern void __real_glDrawArraysInstanced(GLenum, GLint, GLsizei, GLsizei);
extern void __real_glDrawElementsInstanced(GLenum, GLsizei, GLenum, const void *, GLsizei);
void __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count);
void __wrap_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices);
void __wrap_glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instances);
void __wrap_glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type,
    const void *indices, GLsizei instances);

/** Forward an issued non-indexed GL draw and record one instance. */
void __wrap_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    __real_glDrawArrays(mode, first, count);
    attr_issued(ATTR_ARRAYS, 1);
}

/** Forward an issued indexed GL draw and record one instance. */
void __wrap_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    __real_glDrawElements(mode, count, type, indices);
    attr_issued(ATTR_ELEMENTS, 1);
}

/** Forward an issued non-indexed instanced GL draw and record its instance count. */
void __wrap_glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instances)
{
    __real_glDrawArraysInstanced(mode, first, count, instances);
    attr_issued(ATTR_ARRAYS_INSTANCED, instances);
}

/** Forward an issued indexed instanced GL draw and record its instance count. */
void __wrap_glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type,
    const void *indices, GLsizei instances)
{
    __real_glDrawElementsInstanced(mode, count, type, indices, instances);
    attr_issued(ATTR_ELEMENTS_INSTANCED, instances);
}

#if defined(_SOKOL_GL_HAS_BASEVERTEX)
static const int attr_compiled_base_vertex = 1;
extern void __real_glDrawElementsBaseVertex(GLenum, GLsizei, GLenum, const void *, GLint);
extern void __real_glDrawElementsInstancedBaseVertex(GLenum, GLsizei, GLenum,
    const void *, GLsizei, GLint);
void __wrap_glDrawElementsBaseVertex(GLenum mode, GLsizei count, GLenum type,
    const void *indices, GLint vertex);
void __wrap_glDrawElementsInstancedBaseVertex(GLenum mode, GLsizei count, GLenum type,
    const void *indices, GLsizei instances, GLint vertex);

/** Forward an issued base-vertex indexed GL draw and record one instance. */
void __wrap_glDrawElementsBaseVertex(GLenum mode, GLsizei count, GLenum type,
    const void *indices, GLint vertex)
{
    __real_glDrawElementsBaseVertex(mode, count, type, indices, vertex);
    attr_issued(ATTR_ELEMENTS_BASE_VERTEX, 1);
}

/** Forward an issued base-vertex indexed instanced GL draw and record its instances. */
void __wrap_glDrawElementsInstancedBaseVertex(GLenum mode, GLsizei count, GLenum type,
    const void *indices, GLsizei instances, GLint vertex)
{
    __real_glDrawElementsInstancedBaseVertex(mode, count, type, indices, instances, vertex);
    attr_issued(ATTR_ELEMENTS_INSTANCED_BASE_VERTEX, instances);
}
#else
static const int attr_compiled_base_vertex = 0;
#endif

enum { ATTR_DRAW_CONTROLS = 8 };
typedef struct {
    size_t calls, instances, attempted, boundaries[ATTR_GL_DRAWS];
    int executed, pass;
} attr_draw_control_t;
static attr_draw_control_t attr_draw_controls[ATTR_DRAW_CONTROLS];
static const char *const attr_draw_control_names[] = {
    "zero-elements", "zero-elements-ex", "arrays", "indexed", "arrays-instanced",
    "indexed-instanced", "indexed-base-vertex", "indexed-instanced-base-vertex"
};
static const int attr_draw_control_boundaries[] = {
    -1, -1, ATTR_ARRAYS, ATTR_ELEMENTS, ATTR_ARRAYS_INSTANCED, ATTR_ELEMENTS_INSTANCED,
    ATTR_ELEMENTS_BASE_VERTEX, ATTR_ELEMENTS_INSTANCED_BASE_VERTEX
};
static int attr_draw_check_pass, attr_draw_check_resources;
static sg_features attr_draw_features;
static sg_backend attr_draw_backend;
static GLenum attr_draw_check_gl_error;
static size_t attr_draw_check_sokol_errors;

static void attr_draw_control(int test)
{
    attr_draw_control_t *out = &attr_draw_controls[test];
    size_t calls = attr_draws, instances = attr_draw_instances, attempted = traced_draws;
    size_t boundaries[ATTR_GL_DRAWS];
    memcpy(boundaries, attr_gl_calls, sizeof boundaries);
    int instanced = test == 4 || test == 5 || test == 7;
    int count = test < 2 ? 0 : 3;
    int vertex = test >= 6 ? 1 : 0;
    if (test == 1 || vertex) sg_draw_ex(0, count, instanced ? 3 : 1, vertex, 0);
    else sg_draw(0, count, instanced ? 3 : 1);
    out->executed = 1;
    out->calls = attr_draws - calls;
    out->instances = attr_draw_instances - instances;
    out->attempted = traced_draws - attempted;
    out->pass = out->attempted == 1 && out->calls == (test < 2 ? 0u : 1u) &&
        out->instances == (test < 2 ? 0u : instanced ? 3u : 1u);
    for (int i = 0; i < ATTR_GL_DRAWS; ++i) {
        out->boundaries[i] = attr_gl_calls[i] - boundaries[i];
        if (out->boundaries[i] != (i == attr_draw_control_boundaries[test] ? 1u : 0u))
            out->pass = 0;
    }
}

static int attr_draw_self_check(void)
{
    size_t errors = sokol_errors;
    sg_setup(&(sg_desc){.environment.defaults = {.color_format = SG_PIXELFORMAT_RGBA8,
        .depth_format = SG_PIXELFORMAT_NONE, .sample_count = 1}, .logger.func = logger});
    if (!sg_isvalid()) return 0;
    attr_draw_features = sg_query_features();
    attr_draw_backend = sg_query_backend();
    sg_trace_hooks hooks = bench_trace_hooks(0);
    (void)sg_install_trace_hooks(&hooks);
    static const float positions[] = {-1, -1, 3, -1, -1, 3, 3, 3};
    static const uint16_t indices[] = {0, 1, 2};
    sg_shader shader = sg_make_shader(&(sg_shader_desc){
        .vertex_func.source = "#version 300 es\nin vec2 position;"
            "void main(){gl_Position=vec4(position,0,1);}",
        .fragment_func.source = "#version 300 es\nprecision highp float;"
            "out vec4 color;void main(){color=vec4(0,1,0,1);}",
        .attrs[0] = {.base_type = SG_SHADERATTRBASETYPE_FLOAT, .glsl_name = "position"}});
    sg_buffer vertices = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(positions)});
    sg_buffer index = sg_make_buffer(&(sg_buffer_desc){.data = SG_RANGE(indices),
        .usage.index_buffer = true});
    sg_image image = sg_make_image(&(sg_image_desc){.width = 8, .height = 8,
        .pixel_format = SG_PIXELFORMAT_RGBA8, .sample_count = 1, .usage.color_attachment = true});
    sg_view attachment = sg_make_view(&(sg_view_desc){.color_attachment.image = image});
    sg_pipeline_desc desc = {.shader = shader, .layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT2,
        .colors[0].pixel_format = SG_PIXELFORMAT_RGBA8,
        .depth.pixel_format = SG_PIXELFORMAT_NONE, .sample_count = 1};
    sg_pipeline arrays = sg_make_pipeline(&desc);
    desc.index_type = SG_INDEXTYPE_UINT16;
    sg_pipeline indexed = sg_make_pipeline(&desc);
    attr_draw_check_resources = sg_query_shader_state(shader) == SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(vertices) == SG_RESOURCESTATE_VALID &&
        sg_query_buffer_state(index) == SG_RESOURCESTATE_VALID &&
        sg_query_view_state(attachment) == SG_RESOURCESTATE_VALID &&
        sg_query_pipeline_state(arrays) == SG_RESOURCESTATE_VALID &&
        sg_query_pipeline_state(indexed) == SG_RESOURCESTATE_VALID;
    int ok = attr_draw_check_resources && sg_query_backend() == SG_BACKEND_GLES3 &&
        !attr_draw_features.draw_base_instance;
    if (ok) {
        sg_begin_pass(&(sg_pass){.attachments.colors[0] = attachment,
            .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
                .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}}});
        for (int test = 0; test < ATTR_DRAW_CONTROLS; ++test) {
            if (test >= 6 && !attr_draw_features.draw_base_vertex) continue;
            int use_index = test == 3 || test == 5 || test >= 6;
            sg_apply_pipeline(use_index ? indexed : arrays);
            sg_apply_bindings(&(sg_bindings){.vertex_buffers[0] = vertices,
                .index_buffer = use_index ? index : (sg_buffer){0}});
            attr_draw_control(test);
            if (!attr_draw_controls[test].pass) ok = 0;
        }
        sg_end_pass();
        sg_commit();
        glFinish();
    }
    sg_destroy_pipeline(indexed); sg_destroy_pipeline(arrays);
    sg_destroy_view(attachment); sg_destroy_image(image);
    sg_destroy_buffer(index); sg_destroy_buffer(vertices); sg_destroy_shader(shader);
    sg_shutdown();
    attr_draw_check_gl_error = glGetError();
    attr_draw_check_sokol_errors = sokol_errors - errors;
    attr_draw_check_pass = ok && !attr_draw_check_sokol_errors &&
        attr_draw_check_gl_error == GL_NO_ERROR;
    return attr_draw_check_pass;
}

static int attr_number(const char *text, int maximum, int minimum, int *out)
{
    char *end = NULL;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno || !*text || *end || value < minimum || value > maximum) return 0;
    *out = (int)value;
    return 1;
}

static int attr_hardware(void)
{
    char lower[sizeof gl_renderer];
    for (size_t i = 0; i < sizeof lower; ++i) {
        char c = gl_renderer[i];
        lower[i] = c >= 'A' && c <= 'Z' ? (char)(c + ('a' - 'A')) : c;
    }
    return *lower && !strstr(lower, "swiftshader") && !strstr(lower, "llvmpipe") &&
        !strstr(lower, "softpipe") && !strstr(lower, "software") && !strstr(lower, "lavapipe");
}

extern void __real_rmgui__native_field_program_draw(rmgui_native_t *,
    const rmgui__native_pass_t *, const rmgui__native_run_t *);
void __wrap_rmgui__native_field_program_draw(rmgui_native_t *,
    const rmgui__native_pass_t *, const rmgui__native_run_t *);
extern rmgui_native_result_t __real_rmgui__native_text_encode(rmgui__native_context_t *);
extern rmgui_native_result_t __real_rmgui__native_blur_encode(rmgui__native_context_t *);
rmgui_native_result_t __wrap_rmgui__native_text_encode(rmgui__native_context_t *);
rmgui_native_result_t __wrap_rmgui__native_blur_encode(rmgui__native_context_t *);

/** Draw a filtered FIELD span at its original array index, preserving private cache selection. */
void __wrap_rmgui__native_field_program_draw(rmgui_native_t *native,
    const rmgui__native_pass_t *pass, const rmgui__native_run_t *run)
{
    attr_replay_t *replay = attr_replay;
    if (!replay || replay->native != native || native->writer.runs != attr_runs) {
        __real_rmgui__native_field_program_draw(native, pass, run);
        return;
    }
    size_t filtered = (size_t)(run - attr_runs);
    if (filtered >= native->writer.run_count || attr_origins[filtered] >= replay->original_count) {
        replay->valid = 0;
        replay->out->stage = "field-run-origin";
        return;
    }
    size_t original = attr_origins[filtered];
    rmgui__native_run_t saved = replay->original[original];
    attr_field_draw_t draw = {.replay = replay, .original = original, .filtered = filtered};
    attr_field_draw_t *previous = attr_field_draw;
    ++replay->out->field_draws;
    replay->out->field_remapped_draws += original != filtered;
    replay->original[original] = *run;
    native->writer.runs = replay->original;
    attr_field_draw = &draw;
    __real_rmgui__native_field_program_draw(native, pass, &replay->original[original]);
    attr_field_draw = previous;
    native->writer.runs = attr_runs;
    replay->original[original] = saved;
}

static void attr_trace_make_pipeline(const sg_pipeline_desc *desc, sg_pipeline pipeline, void *user)
{
    if (desc->label && !strcmp(desc->label, "rmgui-native-field-retained"))
        attr_retained_pipeline = pipeline;
    if (attr_previous_hooks.make_pipeline)
        attr_previous_hooks.make_pipeline(desc, pipeline, user);
}

static void attr_trace_pipeline(sg_pipeline pipeline, void *user)
{
    if (attr_field_draw && pipeline.id == attr_retained_pipeline.id) {
        attr_result_t *out = attr_field_draw->replay->out;
        ++out->field_retained_draws;
        out->field_retained_remapped_draws += attr_field_draw->original != attr_field_draw->filtered;
        out->retained_original_run = attr_field_draw->original;
        out->retained_filtered_run = attr_field_draw->filtered;
    }
    if (attr_previous_hooks.apply_pipeline) attr_previous_hooks.apply_pipeline(pipeline, user);
}

static void attr_encoded(rmgui__native_context_t *c, size_t first, int class_id)
{
    if (c->native != attr_encoding || c->writer->counting) return;
    ++attr_encode_calls[class_id];
    size_t end = c->writer->instance_count;
    if (first > end || end > INSTANCE_BUDGET) { attr_encode_error = 1; return; }
    memset(attr_instance_classes + first, class_id, end - first);
}

/** Record glyph instance provenance at the actual opcode encoder, without changing encoding. */
rmgui_native_result_t __wrap_rmgui__native_text_encode(rmgui__native_context_t *c)
{
    size_t first = c->writer->instance_count;
    rmgui_native_result_t code = __real_rmgui__native_text_encode(c);
    if (code == RMGUI_NATIVE_OK) attr_encoded(c, first, ATTR_GLYPH);
    return code;
}

/** Record FRAME_SHADOW provenance before run merging and carrier promotion. */
rmgui_native_result_t __wrap_rmgui__native_blur_encode(rmgui__native_context_t *c)
{
    size_t first = c->writer->instance_count;
    rmgui_native_result_t code = __real_rmgui__native_blur_encode(c);
    if (code == RMGUI_NATIVE_OK && c->command->op == RMGUI_CMD_FRAME_SHADOW)
        attr_encoded(c, first, ATTR_FRAME_SHADOW);
    return code;
}

static int attr_opcode_family(unsigned op)
{
    switch (op) {
    case RMGUI_CMD_BLIT: case RMGUI_CMD_BLIT_SCALED: case RMGUI_CMD_BLIT_STRETCH:
    case RMGUI_CMD_BLIT_FILTERED: case RMGUI_CMD_BLIT_MASKED: case RMGUI_CMD_BLIT_SHAPED:
    case RMGUI_CMD_NINE: case RMGUI_CMD_TILE: case RMGUI_CMD_COMPOSITE:
    case RMGUI_CMD_NINE_SHADE: case RMGUI_CMD_TILE_SHADE:
        return ATTR_IMAGE;
    case RMGUI_CMD_VGRAD: case RMGUI_CMD_GRADIENT_LINEAR: case RMGUI_CMD_GRADIENT_RADIAL:
    case RMGUI_CMD_BACKDROP_RADIAL: case RMGUI_CMD_BACKDROP_NOISE:
    case RMGUI_CMD_BACKDROP_TILE: case RMGUI_CMD_EMBOSS: case RMGUI_CMD_PARTICLES:
    case RMGUI_CMD_MASK_FILL:
        return ATTR_FIELD_EFFECTS;
    default: return ATTR_KEEP;
    }
}

typedef struct {
    size_t instances, runs, parameters;
    uint64_t prefix, promoted_prefix;
    rmgui__native_instance_t last;
    rmgui__native_run_t run;
} attr_encode_before_t;

static void attr_promote(rmgui__native_instance_t *v, int program)
{
    if (program == RMGUI_NATIVE_PROGRAM_PAINT) {
        v->p0[1] = v->p0[0];
        v->p0[0] = -(float)((v->flags & RMGUI_NATIVE_KIND_MASK) + 1u);
    } else {
        v->flags = (v->flags & ~255u) | ((v->flags & 255u) + 8u);
        v->p1[2] = v->rect[2]; v->p1[3] = v->rect[3];
    }
}

static uint64_t attr_prefix(const rmgui__native_writer_t *w, size_t count,
    size_t promote_first, int program)
{
    uint64_t hash = 0;
    size_t run=0;
    for (size_t i = 0; i < count; ++i) {
        while (run<w->run_count && i>=w->runs[run].first+w->runs[run].count) ++run;
        FATAL(run<w->run_count);
        rmgui__native_instance_t v=bench_instance(w,&w->runs[run],i);
        if (i >= promote_first) attr_promote(&v, program);
        hash = (hash ^ output_hash((const unsigned char *)&v, sizeof v)) * UINT64_C(1099511628211);
    }
    return hash;
}

static attr_encode_before_t attr_encode_before(const rmgui__native_context_t *c, int encoder)
{
    const rmgui__native_writer_t *w = c->writer;
    attr_encode_before_t before = {.instances = w->instance_count, .runs = w->run_count,
        .parameters = w->parameter_count};
    if (before.instances) before.last=bench_instance(w,&w->runs[before.runs-1],before.instances-1);
    if (before.runs) before.run = w->runs[before.runs - 1];
    size_t count = before.instances ? before.instances - 1 : 0;
    before.prefix = attr_prefix(w, count, SIZE_MAX, 0);
    before.promoted_prefix = before.prefix;
    if (encoder < 2 && before.runs && before.run.key.program == RMGUI_NATIVE_PROGRAM_CHEAP)
        before.promoted_prefix = attr_prefix(w, count, before.run.first,
            encoder == 0 ? RMGUI_NATIVE_PROGRAM_PAINT : RMGUI_NATIVE_PROGRAM_FIELD);
    return before;
}

static int attr_fused(rmgui__native_context_t *c, const attr_encode_before_t *b, int encoder)
{
    rmgui__native_writer_t *w = c->writer;
    if (!b->instances || !b->runs || b->runs <= w->run_boundary ||
        attr_instance_families[b->instances - 1] != ATTR_FIELD_EFFECTS ||
        w->run_count != b->runs || b->run.first + b->run.count != b->instances ||
        b->run.key.target != c->target) return 0;
    rmgui__native_instance_t expected = b->last;
    rmgui__native_run_t run = b->run;
    unsigned kind = b->last.flags & RMGUI_NATIVE_KIND_MASK;
    int transition = -1;
    if (encoder == 1 && c->command->op == RMGUI_CMD_BACKDROP_RADIAL &&
        b->run.key.program == RMGUI_NATIVE_PROGRAM_FIELD &&
        b->run.key.blend == RMGUI_NATIVE_BLEND_OVER && !c->command->flags &&
        kind == 3 && b->last.tint && w->parameter_count == b->parameters + 2) {
        /* Fusion discarded the extra field record, but its reservation
         * still follows the live prefix until the next encoder writes. */
        const rmgui__native_instance_t *added=rmgui__native_data(w,rmgui__native_offset(w,b->instances));
        if ((added->flags & RMGUI_NATIVE_KIND_MASK) != 3 ||
            memcmp(added->rect, b->last.rect, sizeof added->rect)) return 0;
        expected.flags = (expected.flags & ~255u) | 5u;
        memcpy(expected.clip, added->p0, sizeof expected.clip);
        expected.uv[0] = added->p1[3];
        transition = 0;
    } else if (encoder == 2 && c->command->op == RMGUI_CMD_BACKDROP_TILE &&
        w->parameter_count == b->parameters && b->run.count == 1 &&
        !b->last.p1[0] && (c->command->flags == 0 || c->command->flags == 1)) {
        rmgui_target_array_args_t array;
        rmgui_target_backdrop_tile_args_t args;
        memcpy(&array, c->command->data, sizeof array);
        if (array.offset > c->stream->payload_bytes ||
            sizeof args > c->stream->payload_bytes - array.offset ||
            c->command->resource >= c->stream->resource_count) return 0;
        memcpy(&args, c->stream->payload + array.offset, sizeof args);
        rmgui__gpu_store_view_t image;
        rmgui__gpu_slot_id source = c->resource_map[c->command->resource];
        if (args.shape_resource != UINT32_MAX ||
            !rmgui__gpu_store_view(c->store, source, &image) ||
            image.width <= 0 || image.height <= 0) return 0;
        rmgui_rect_t box = rmgui_rect_intersect(c->command->rect, c->command->clip);
        box = rmgui_rect_intersect(box, (rmgui_rect_t){0, 0, c->width, c->height});
        float rect[4] = {(float)box.x, (float)box.y, (float)box.w, (float)box.h};
        if (box.w <= 0 || box.h <= 0 || memcmp(rect, b->last.rect, sizeof rect)) return 0;
        int64_t x = (int64_t)box.x - c->command->rect.x + args.offset_x;
        int64_t y = (int64_t)box.y - c->command->rect.y + args.offset_y;
        float u = (float)((x % image.width + image.width) % image.width);
        float v = (float)((y % image.height + image.height) % image.height);
        if (run.key.program == RMGUI_NATIVE_PROGRAM_FIELD &&
            run.key.blend == RMGUI_NATIVE_BLEND_OVER && !c->command->flags &&
            b->last.tint && (kind == 5 || kind == 6)) {
            expected.flags = (expected.flags & ~255u) | (kind + 1);
            if (kind == 5) {
                run.key.source = source; expected.uv[1] = u; expected.uv[2] = v;
            } else {
                run.key.mask = source; expected.p1[0] = u; expected.p1[1] = v;
            }
            run.class_mask |= 1u << 5;
            transition = kind == 5 ? 1 : 2;
        } else if (run.key.program == RMGUI_NATIVE_PROGRAM_EFFECTS &&
            run.key.blend == RMGUI_NATIVE_BLEND_ADD && c->command->flags == 1 &&
            run.key.mask == RMGUI_GPU_SLOT_WHITE && kind == 0) {
            expected.flags = (expected.flags & ~255u) | 5u;
            expected.p1[0] = u; expected.p1[1] = v; run.key.mask = source;
            transition = 3;
        }
    }
    rmgui__native_instance_t current=bench_instance(w,&w->runs[b->runs-1],b->instances-1);
    if (transition < 0 || memcmp(&expected, &current, sizeof expected) ||
        memcmp(&run, &w->runs[b->runs - 1], sizeof run)) return 0;
    ++attr_family_proof.fused[transition];
    return 1;
}

static void attr_family_encoded(rmgui__native_context_t *c, const attr_encode_before_t *b,
    int encoder)
{
    rmgui__native_writer_t *w = c->writer;
    unsigned op = c->command->op;
    int family = encoder == 0 ? ATTR_IMAGE : ATTR_FIELD_EFFECTS;
    int gradient = op == RMGUI_CMD_VGRAD || op == RMGUI_CMD_GRADIENT_LINEAR ||
        op == RMGUI_CMD_GRADIENT_RADIAL || op == RMGUI_CMD_BACKDROP_RADIAL ||
        op == RMGUI_CMD_BACKDROP_NOISE;
    if (op >= RMGUI_CMD_COUNT || attr_opcode_family(op) != family ||
        (encoder && (encoder == 1) != gradient) ||
        b->instances > w->instance_count || w->instance_count > INSTANCE_BUDGET) {
        attr_encode_error = 1; return;
    }
    ++attr_family_proof.calls[op];
    size_t added = w->instance_count - b->instances;
    if ((encoder < 2 && added > 1) || w->parameter_count < b->parameters) {
        attr_encode_error = 1; return;
    }
    uint64_t prefix = attr_prefix(w, b->instances ? b->instances - 1 : 0, SIZE_MAX, 0);
    if (!added && prefix != b->prefix) { attr_encode_error = 1; return; }
    rmgui__native_instance_t last={0};
    if (b->instances) last=bench_instance(w,&w->runs[b->runs-1],b->instances-1);
    if (!added) {
        int unchanged = w->run_count == b->runs && w->parameter_count == b->parameters &&
            (!b->instances || !memcmp(&b->last, &last, sizeof b->last)) &&
            (!b->runs || !memcmp(&b->run, &w->runs[b->runs - 1], sizeof b->run));
        if (unchanged) ++attr_family_proof.culled[op];
        else if (!attr_fused(c, b, encoder)) attr_encode_error = 1;
        return;
    }
    if (b->instances) {
        rmgui__native_instance_t expected = b->last;
        rmgui__native_program_t program = encoder == 0 ? RMGUI_NATIVE_PROGRAM_PAINT : RMGUI_NATIVE_PROGRAM_FIELD;
        int promoted = encoder < 2 && b->runs && b->runs > w->run_boundary &&
            b->run.key.program == RMGUI_NATIVE_PROGRAM_CHEAP &&
            w->runs[b->runs - 1].key.program == program;
        if (promoted) {
            if ((expected.flags & RMGUI_NATIVE_KIND_MASK) > RMGUI_NATIVE_QUAD_GLYPH) {
                attr_encode_error = 1; return;
            }
            attr_promote(&expected, program);
        }
        if (prefix != (promoted ? b->promoted_prefix : b->prefix) ||
            memcmp(&expected, &last, sizeof expected)) {
            attr_encode_error = 1; return;
        }
    }
    if (encoder == 0) {
        rmgui__native_instance_t value=bench_instance(w,&w->runs[w->run_count-1],b->instances);
        const rmgui__native_instance_t *v=&value;
        int tiled = op == RMGUI_CMD_TILE || op == RMGUI_CMD_TILE_SHADE;
        int shaded = op == RMGUI_CMD_NINE_SHADE || op == RMGUI_CMD_TILE_SHADE;
        size_t rows = shaded ? RMGUI_NATIVE_IMAGE_ROWS : RMGUI_NATIVE_SPRITE_ROWS;
        if (v->flags || v->p0[0] != (float)b->parameters ||
            w->parameter_count != b->parameters + rows ||
            w->parameters[b->parameters][0] != (tiled ? 4.0f : 3.0f) ||
            w->parameters[b->parameters][1] || w->parameters[b->parameters][2]) {
            attr_encode_error = 1; return;
        }
    }
    attr_family_proof.emitted[op] += added;
    ++attr_family_proof.producing[op];
    memset(attr_instance_families + b->instances, family, added);
}

extern rmgui_native_result_t __real_rmgui__native_image_encode(rmgui__native_context_t *);
extern rmgui_native_result_t __real_rmgui__native_gradient_encode(rmgui__native_context_t *);
extern rmgui_native_result_t __real_rmgui__native_effects_encode(rmgui__native_context_t *);
rmgui_native_result_t __wrap_rmgui__native_image_encode(rmgui__native_context_t *);
rmgui_native_result_t __wrap_rmgui__native_gradient_encode(rmgui__native_context_t *);
rmgui_native_result_t __wrap_rmgui__native_effects_encode(rmgui__native_context_t *);

/** Observe nearest sprite IMAGE production; unsupported detail inputs fail closed. */
rmgui_native_result_t __wrap_rmgui__native_image_encode(rmgui__native_context_t *c)
{
    if (!attr_families || c->native != attr_encoding || c->writer->counting)
        return __real_rmgui__native_image_encode(c);
    unsigned op = c->command->op;
    if ((op != RMGUI_CMD_NINE && op != RMGUI_CMD_TILE &&
         op != RMGUI_CMD_NINE_SHADE && op != RMGUI_CMD_TILE_SHADE) ||
        c->command->resource >= c->stream->resource_count ||
        c->stream->resources[c->command->resource].kind == RMGUI_RESOURCE_SUBSTREAM ||
        c->stream->resources[c->command->resource].kind == RMGUI_RESOURCE_CAPTURE_RGBA ||
        c->native->frame.external_resource_count) {
        attr_encode_error = 1;
        return RMGUI_NATIVE_REFUSED;
    }
    attr_encode_before_t b = attr_encode_before(c, 0);
    rmgui_native_result_t code = __real_rmgui__native_image_encode(c);
    if (code == RMGUI_NATIVE_OK) attr_family_encoded(c, &b, 0);
    return code;
}

/** Observe all FIELD descendants, including CHEAP VGRAD and radial fusion. */
rmgui_native_result_t __wrap_rmgui__native_gradient_encode(rmgui__native_context_t *c)
{
    if (!attr_families || c->native != attr_encoding || c->writer->counting)
        return __real_rmgui__native_gradient_encode(c);
    attr_encode_before_t b = attr_encode_before(c, 1);
    rmgui_native_result_t code = __real_rmgui__native_gradient_encode(c);
    if (code == RMGUI_NATIVE_OK) attr_family_encoded(c, &b, 1);
    return code;
}

/** Observe complete EFFECTS production and only the source-defined fusion transitions. */
rmgui_native_result_t __wrap_rmgui__native_effects_encode(rmgui__native_context_t *c)
{
    if (!attr_families || c->native != attr_encoding || c->writer->counting)
        return __real_rmgui__native_effects_encode(c);
    attr_encode_before_t b = attr_encode_before(c, 2);
    rmgui_native_result_t code = __real_rmgui__native_effects_encode(c);
    if (code == RMGUI_NATIVE_OK) attr_family_encoded(c, &b, 2);
    return code;
}

static int attr_protect_structural(rmgui_native_t *native)
{
    const rmgui__native_writer_t *w = &native->writer;
    attr_structural_first = SIZE_MAX;
    attr_root = rmgui__native_root_target(native);
    if (attr_root == RMGUI_GPU_SLOT_INVALID) return 1;
    if (!w->pass_count || !w->run_count || w->instance_count > INSTANCE_BUDGET) return 0;
    const rmgui__native_pass_t *pass = &w->passes[w->pass_count - 1];
    if (pass->target != RMGUI_GPU_SLOT_INVALID || pass->first_run != w->run_count - 1 ||
        pass->run_count != 1 || pass->dependency_count || pass->scope || !pass->load) return 0;
    const rmgui__native_run_t *run = &w->runs[pass->first_run];
    if (run->key.target != RMGUI_GPU_SLOT_INVALID || run->key.source != attr_root ||
        run->key.program != RMGUI_NATIVE_PROGRAM_BLUR ||
        run->key.blend != RMGUI_NATIVE_BLEND_REPLACE || run->count != 1 ||
        run->first >= w->instance_count || run->first != w->instance_count - 1) return 0;
    attr_structural_first = run->first;
    attr_instance_classes[run->first] = ATTR_STRUCTURAL;
    return 1;
}

static int attr_class(const rmgui__native_run_t *run, const rmgui__native_instance_t *v)
{
    if (run->first == attr_structural_first && run->count == 1 &&
        run->key.target == RMGUI_GPU_SLOT_INVALID && run->key.source == attr_root)
        return ATTR_STRUCTURAL;
    unsigned kind = v->flags & RMGUI_NATIVE_KIND_MASK;
    int cheap = run->key.program == RMGUI_NATIVE_PROGRAM_CHEAP;
    if (run->key.program == RMGUI_NATIVE_PROGRAM_PAINT && v->p0[0] < 0) {
        float decoded = -v->p0[0] - 1.0f;
        if (decoded >= 0 && decoded <= RMGUI_NATIVE_QUAD_FRAME_SHADOW &&
            decoded == floorf(decoded)) {
            kind = (unsigned)decoded;
            cheap = 1;
        }
    }
    if ((run->key.program == RMGUI_NATIVE_PROGRAM_FIELD ||
         run->key.program == RMGUI_NATIVE_PROGRAM_GEOMETRY) && kind >= 8 && kind <= 13) {
        kind -= 8;
        cheap = 1;
    }
    if (cheap && kind == RMGUI_NATIVE_QUAD_GLYPH) return ATTR_GLYPH;
    if ((cheap && kind == RMGUI_NATIVE_QUAD_FRAME_SHADOW) ||
        (run->key.program == RMGUI_NATIVE_PROGRAM_BLUR &&
         kind == RMGUI_NATIVE_SURFACE_DISTANCE_FRAME)) return ATTR_FRAME_SHADOW;
    return ATTR_OTHER;
}

static int attr_family(const rmgui__native_run_t *run, const rmgui__native_instance_t *v)
{
    unsigned kind = v->flags & RMGUI_NATIVE_KIND_MASK;
    if (run->key.program == RMGUI_NATIVE_PROGRAM_PAINT) {
        if (v->p0[0] >= 0) {
            if (!isfinite(v->p0[0]) || v->p0[0] != floorf(v->p0[0]) || kind ||
                run->key.sampler != RMGUI_NATIVE_NEAREST) return -1;
            return ATTR_IMAGE;
        }
        float decoded = -v->p0[0] - 1.0f;
        if (!isfinite(decoded) || decoded < 0 || decoded > RMGUI_NATIVE_QUAD_GLYPH ||
            decoded != floorf(decoded) || (unsigned)decoded != kind) return -1;
    }
    if (run->key.program == RMGUI_NATIVE_PROGRAM_FIELD) {
        if (kind < 8) return ATTR_FIELD_EFFECTS;
        if (kind > 8 + RMGUI_NATIVE_QUAD_GLYPH) return -1;
    }
    if (run->key.program == RMGUI_NATIVE_PROGRAM_GEOMETRY) return -1;
    if (run->key.program == RMGUI_NATIVE_PROGRAM_EFFECTS) {
        if (kind > 5) return -1;
        return ATTR_FIELD_EFFECTS;
    }
    if (run->key.program == RMGUI_NATIVE_PROGRAM_CHEAP && kind == RMGUI_NATIVE_QUAD_VGRAD)
        return ATTR_FIELD_EFFECTS;
    return ATTR_KEEP;
}

static void attr_family_count(attr_family_census_t *c, const rmgui__native_run_t *run,
    const rmgui__native_instance_t *v, size_t index, int family)
{
    uint64_t identity = output_hash((const unsigned char *)v, sizeof *v) ^ (uint64_t)index;
    ++c->instances[family];
    c->identities[family] = (c->identities[family] ^ identity) * UINT64_C(1099511628211);
    int class_id = attr_class(run, v);
    if (class_id == ATTR_GLYPH)
        c->glyph_identity = (c->glyph_identity ^ identity) * UINT64_C(1099511628211);
    if (class_id == ATTR_STRUCTURAL)
        c->structural_identity = (c->structural_identity ^ identity) * UINT64_C(1099511628211);
    unsigned kind = v->flags & RMGUI_NATIVE_KIND_MASK;
    int carrier = run->key.program == RMGUI_NATIVE_PROGRAM_PAINT && v->p0[0] < 0 ? 0 :
        run->key.program == RMGUI_NATIVE_PROGRAM_FIELD && kind >= 8 ? 1 :
        run->key.program == RMGUI_NATIVE_PROGRAM_GEOMETRY && kind >= 8 ? 2 : -1;
    if (carrier >= 0) {
        ++c->carriers[carrier];
        c->carrier_identity[carrier] =
            (c->carrier_identity[carrier] ^ identity) * UINT64_C(1099511628211);
    }
}

static void attr_count(attr_census_t *c, const rmgui__native_run_t *run,
    const rmgui__native_instance_t *v)
{
    ++c->instances;
    ++c->classes[attr_class(run, v)];
    ++c->members[run->key.program][v->flags & RMGUI_NATIVE_KIND_MASK];
    ++c->program_classes[run->key.program][attr_class(run, v)];
}

static int attr_filter(rmgui_native_t *native, int variant, attr_facts_t *facts)
{
    rmgui__native_writer_t *w = &native->writer;
    memset(facts, 0, sizeof *facts);
    if (w->instance_count > INSTANCE_BUDGET || w->run_count > INSTANCE_BUDGET ||
        w->pass_count > 1024 || w->dependency_count > 1024) return 0;
    memset(attr_seen, 0, w->instance_count);
    facts->pre.runs = w->run_count;
    facts->passes = w->pass_count;
    facts->dependencies = w->dependency_count;
    size_t count = 0;
    for (size_t i = 0; i < w->run_count; ++i) {
        const rmgui__native_run_t *run = &w->runs[i];
        if ((unsigned)run->key.program >= RMGUI_NATIVE_PROGRAM_COUNT || !run->count ||
            run->first > w->instance_count || run->count > w->instance_count - run->first)
            return 0;
        attr_map[i] = count;
        size_t start = SIZE_MAX, fragments = 0;
        for (size_t j = run->first; j < run->first + run->count; ++j) {
            if (attr_seen[j]) return 0;
            attr_seen[j] = 1;
            rmgui__native_instance_t value=bench_instance(w,run,j);
            const rmgui__native_instance_t *v=&value;
            attr_count(&facts->pre, run, v);
            if (attr_class(run, v) != attr_instance_classes[j]) return 0;
            int family = ATTR_KEEP;
            if (attr_families) {
                family = attr_family(run, v);
                if (family < 0 || family != attr_instance_families[j] ||
                    (family && attr_class(run, v) != ATTR_OTHER)) return 0;
                attr_family_count(&facts->pre.families, run, v, j, family);
            }
            int omit = variant && (attr_families ? family == variant :
                attr_class(run, v) == variant - 1);
            if (!omit) {
                attr_count(&facts->post, run, v);
                if (attr_families) attr_family_count(&facts->post.families, run, v, j, family);
                if (start == SIZE_MAX) start = j;
            }
            if (start != SIZE_MAX && (omit || j + 1 == run->first + run->count)) {
                if (count == ATTR_RUNS) return 0;
                rmgui__native_run_t retained = *run;
                retained.first = start;
                retained.instance_offset+=(int)((start-run->first)*(rmgui__native_compact(run->key.program) ?
                    sizeof(rmgui__native_quad_t) : sizeof(rmgui__native_instance_t)));
                retained.count = j - start + (omit ? 0u : 1u);
                if (run->index_count && retained.count != run->count) return 0;
                attr_origins[count] = i;
                attr_runs[count++] = retained;
                ++fragments;
                start = SIZE_MAX;
            }
        }
        if (!fragments) ++facts->removed_runs;
        if (fragments > 1) facts->split_runs += fragments - 1;
    }
    attr_map[w->run_count] = count;
    if (facts->pre.instances != w->instance_count) return 0;
    facts->post.runs = count;
    facts->removed = facts->pre.instances - facts->post.instances;
    if (attr_families) {
        if (facts->removed != (variant ? facts->pre.families.instances[variant] : 0)) return 0;
        for (int f = 0; f < ATTR_FAMILIES; ++f)
            if (facts->post.families.instances[f] !=
                    (variant && f == variant ? 0 : facts->pre.families.instances[f]) ||
                facts->post.families.identities[f] !=
                    (variant && f == variant ? 0 : facts->pre.families.identities[f])) return 0;
        for (int c = 0; c < ATTR_CLASSES; ++c)
            if (facts->post.classes[c] != facts->pre.classes[c] -
                (c == ATTR_OTHER ? facts->removed : 0)) return 0;
        if (facts->pre.families.glyph_identity != facts->post.families.glyph_identity ||
            facts->pre.families.structural_identity != facts->post.families.structural_identity ||
            memcmp(facts->pre.families.carriers, facts->post.families.carriers,
                sizeof facts->pre.families.carriers) ||
            memcmp(facts->pre.families.carrier_identity, facts->post.families.carrier_identity,
                sizeof facts->pre.families.carrier_identity)) return 0;
    } else {
        if (facts->removed != (variant ? facts->pre.classes[variant - 1] : 0)) return 0;
        for (int c = 0; c < ATTR_CLASSES; ++c)
            if (facts->post.classes[c] !=
                (variant && c == variant - 1 ? 0 : facts->pre.classes[c])) return 0;
    }
    for (size_t i = 0; i < w->pass_count; ++i) {
        rmgui__native_pass_t *p = &w->passes[i];
        if (p->first_run > w->run_count || p->run_count > w->run_count - p->first_run)
            return 0;
        size_t end = attr_map[p->first_run + p->run_count];
        p->first_run = attr_map[p->first_run];
        p->run_count = end - p->first_run;
        /* Filtering may remove the fill that supplied the original clear.
         * Replay scratch passes from transparent; reselect the root clear
         * from the surviving commands at submission. */
        p->clear_prefix = 0;
    }
    for (size_t i = 0; i < w->dependency_count; ++i) {
        if (w->dependencies[i].after_run > w->run_count) return 0;
        w->dependencies[i].after_run = attr_map[w->dependencies[i].after_run];
    }
    w->runs = attr_runs;
    w->run_count = count;
    w->run_capacity = ATTR_RUNS;
    return 1;
}

static int attr_schedule(rmgui_native_t *native, gpu_t *gpu)
{
    const rmgui__native_writer_t *w = &native->writer;
    attr_pass_count = 0;
    for (size_t i = 0; i < w->pass_count; ++i) {
        const rmgui__native_pass_t *p = &w->passes[i];
        if (p->target == RMGUI_GPU_SLOT_INVALID) continue;
        rmgui__gpu_store_view_t view;
        if (!rmgui__gpu_store_view(native->store, p->target, &view) || !view.attachment.id)
            return 0;
        int seen = 0;
        for (size_t j = 0; j < attr_pass_count; ++j)
            seen |= attr_passes[j].native.target == p->target;
        if (!seen && p->load) return 0;
        attr_passes[attr_pass_count++] = (attr_pass_t){
            .render = {.attachments.colors[0] = view.attachment,
                .action.colors[0] = {.load_action = p->load ? SG_LOADACTION_LOAD : SG_LOADACTION_CLEAR,
                    .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}}},
            .native = *p};
    }
    if (attr_pass_count == 1024) return 0;
    attr_passes[attr_pass_count++] = (attr_pass_t){
        .render = {.attachments.colors[0] = gpu->att_r,
            .action.colors[0] = {.load_action = SG_LOADACTION_CLEAR,
                .store_action = SG_STOREACTION_STORE, .clear_value = {0, 0, 0, 0}}},
        .native = {.target = RMGUI_GPU_SLOT_INVALID}};
    return 1;
}

static void attr_submit(rmgui_native_t *native)
{
    for (size_t i = 0; i < attr_pass_count; ++i) {
        const attr_pass_t *p = &attr_passes[i];
        if (p->native.target == RMGUI_GPU_SLOT_INVALID) {
            rmgui__native_frame_consume(native, &p->render, NULL, 0);
            sg_end_pass();
            continue;
        }
        sg_begin_pass(&p->render);
        if (p->native.dependency_count) {
            sg_apply_viewport(0, 0, p->native.width, p->native.height, true);
            sg_apply_scissor_rect(p->native.region.x, p->native.region.y,
                p->native.region.w, p->native.region.h, true);
            rmgui__native_blur_program_draw(native, &p->native);
        } else {
            rmgui__native_backend_draw(native, &p->native);
        }
        sg_end_pass();
    }
}

static int attr_timer_finish(attr_result_t *out, int sample)
{
    end_query(GL_TIME_ELAPSED_EXT_);
    sg_commit();
    glFinish();
    GLuint available = 0;
    GLint disjoint = 0;
    uint64_t ns = 0;
    ++out->queries;
    attr_query_available(timer_query, GL_QUERY_RESULT_AVAILABLE, &available);
    glGetIntegerv(GL_GPU_DISJOINT_EXT_, &disjoint);
    out->disjoint += disjoint != 0;
    if (!available || disjoint || (out->gl_error = glGetError()) != GL_NO_ERROR) return 0;
    ++out->available;
    query_u64(timer_query, GL_QUERY_RESULT, &ns);
    if ((out->gl_error = glGetError()) != GL_NO_ERROR) return 0;
    if (sample) out->ns[out->count++] = ns;
    return 1;
}

static uint64_t attr_stream_hash(const rmgui_draw_stream_t *s)
{
    uint64_t hash = output_hash((const unsigned char *)s->commands,
        s->command_count * sizeof *s->commands);
    return hash ^ output_hash(s->payload, s->payload_bytes);
}

extern size_t rmgui__target_replay_scratch(const rmgui_draw_stream_t *);
extern int rmgui__target_replay_ready(const rmgui_draw_stream_t *,
    const rmgui_fb_t *, void *, size_t);
extern int rmgui__target_replay_stream(const rmgui_draw_stream_t *,
    rmgui_fb_t *, void *, size_t);

static int attr_oracle(const bench_scene_t *s, const rmgui_draw_stream_t *stream,
    int variant, attr_result_t *out)
{
    out->stage = "omitted-record-oracle";
    if (stream->command_count > BIG_COMMANDS || stream->resource_count > BIG_RESOURCES) return 0;
    for (size_t i = 0; i < stream->resource_count; ++i) {
        if (stream->resources[i].kind == RMGUI_RESOURCE_SUBSTREAM ||
            stream->resources[i].kind == RMGUI_RESOURCE_CAPTURE_RGBA) {
            out->failure_detail = "omitted-record oracle requires flat, capture-free resources";
            return 0;
        }
    }
    rmgui_draw_stream_t copy = *stream;
    copy.commands = attr_oracle_commands;
    memcpy(copy.commands, stream->commands, stream->command_count * sizeof *copy.commands);
    for (size_t i = 0; i < copy.command_count; ++i) {
        rmgui_draw_command_t *command = &copy.commands[i];
        if (command->op >= RMGUI_CMD_COUNT || command->op == RMGUI_CMD_LAYER ||
            command->op == RMGUI_CMD_LAYER_SHADOW || command->op == RMGUI_CMD_CAPTURE) {
            out->failure_detail = "omitted-record oracle requires flat, capture-free commands";
            return 0;
        }
        int class_id = command->op == RMGUI_CMD_GLYPH || command->op == RMGUI_CMD_GLYPH_RUN ? ATTR_GLYPH :
            command->op == RMGUI_CMD_FRAME_SHADOW ? ATTR_FRAME_SHADOW : ATTR_OTHER;
        int omit = attr_families ? variant && attr_opcode_family(command->op) == variant :
            class_id == variant - 1;
        if (omit) {
            ++out->omitted_ops[command->op];
            *command = (rmgui_draw_command_t){.op = RMGUI_CMD_RECT, .resource = UINT32_MAX,
                .clip = {0, 0, s->width, s->height}};
        } else ++out->filtered_ops[command->op];
    }
    out->stage = "omitted-record-validate";
    out->oracle_validation_attempted = 1;
    out->oracle_validation_code = rmgui__target_validate_stream(&copy);
    if (out->oracle_validation_code != RMGUI_TARGET_OK) return 0;
    if (!rmgui__target_replay_valid(&copy)) return 0;
    out->stage = "omitted-record-scratch";
    size_t need = rmgui__target_replay_scratch(&copy);
    if (need == SIZE_MAX || need > MAX_BYTES) return 0;
    out->stage = "omitted-record-census";
    if (!native_bench_aggregate_census(&copy, &out->omitted_aggregate)) return 0;
    size_t bytes = (size_t)s->width * s->height * 4;
    memset(reference_pixels, 0, bytes);
    rmgui_fb_t framebuffer = {s->width, s->height, reference_pixels};
    out->stage = "omitted-record-aliases";
    if (!rmgui__target_replay_ready(&copy, &framebuffer, frame_pixels, MAX_BYTES)) return 0;
    out->stage = "omitted-record-replay";
    out->oracle_replay_attempted = 1;
    out->oracle_replay_code = rmgui__target_replay_stream(&copy, &framebuffer, frame_pixels, MAX_BYTES);
    if (out->oracle_replay_code != 0) return 0;
    out->oracle_hash = output_hash(reference_pixels, bytes);
    return 1;
}

static int attr_native_check(attr_result_t *out, rmgui_native_result_t code,
    const native_run_t *run)
{
    if (code == RMGUI_NATIVE_OK) return 1;
    out->failure_code = code;
    out->failure_code_valid = 1;
    if (run) {
        out->refused_stage = run->stage;
        out->failure_detail = run->pool_error;
        if (run->verdict_valid) {
            out->failure_verdict = run->verdict;
            out->failure_verdict_valid = 1;
        }
    }
    return 0;
}

static int attr_frame(const bench_scene_t *s, gpu_t *gpu, rmgui_native_t *native,
    int variant, int iteration, int warmup, attr_result_t *out)
{
    const char *refused = NULL;
    out->stage = "record";
    show_native_mode(1);
    rmgui_draw_stream_t *st = record_frame(s, (rmgui_rect_t){0, 0, s->width, s->height}, &refused);
    show_native_mode(0);
    if (!st) {
        out->producer_status = "REFUSED";
        out->refused_stage = "record";
        out->refused_op = refused;
        return 0;
    }
    out->stage = "stream-consistency";
    uint64_t stream_hash = attr_stream_hash(st);
    if (!iteration) out->stream_hash = stream_hash;
    else if (out->stream_hash != stream_hash) { rmgui_target_discard(st); return 0; }
    if (attr_families) {
        size_t original_ops[RMGUI_CMD_COUNT] = {0};
        for (size_t i = 0; i < st->command_count; ++i) {
            if (st->commands[i].op >= RMGUI_CMD_COUNT) {
                rmgui_target_discard(st);
                return 0;
            }
            ++original_ops[st->commands[i].op];
        }
        if (memcmp(original_ops, result.info.ops, sizeof original_ops)) {
            rmgui_target_discard(st);
            return 0;
        }
    }
    if ((variant || attr_families) && !iteration && !attr_oracle(s, st, variant, out)) {
        rmgui_target_discard(st);
        return 0;
    }
    native->plan_valid = native->plan_instances_valid = 0;
    rmgui_native_prepare_desc_t desc = {.width = s->width, .height = s->height,
        .transparent_initial = 1};
    out->stage = "prepare";
    size_t reads = readback_calls;
    memset(attr_instance_classes, ATTR_OTHER, INSTANCE_BUDGET);
    memset(attr_encode_calls, 0, sizeof attr_encode_calls);
    if (attr_families) {
        memset(attr_instance_families, ATTR_KEEP, INSTANCE_BUDGET);
        memset(&attr_family_proof, 0, sizeof attr_family_proof);
    }
    attr_encode_error = 0;
    attr_encoding = native;
    rmgui_native_result_t prepared = rmgui_native_prepare(native, st, &desc);
    attr_encoding = NULL;
    if (!attr_native_check(out, prepared, NULL)) {
        out->refused_stage = "prepare";
        out->failure_verdict = rmgui_native_status(native);
        out->failure_verdict_valid = 1;
        return 0;
    }
    out->stage = "prepare-native-only";
    if (native->pending_stats.cpu_fallbacks || reads != readback_calls) return 0;
    out->stage = "opcode-class-proof";
    if (attr_encode_error || attr_encode_calls[ATTR_GLYPH] !=
            result.info.ops[RMGUI_CMD_GLYPH] + result.info.ops[RMGUI_CMD_GLYPH_RUN] ||
        attr_encode_calls[ATTR_FRAME_SHADOW] != result.info.ops[RMGUI_CMD_FRAME_SHADOW]) return 0;
    out->stage = "structural-presentation-proof";
    if (!attr_protect_structural(native)) return 0;
    rmgui__native_run_t *original_runs = native->writer.runs;
    size_t original_capacity = native->writer.run_capacity;
    size_t original_count = native->writer.run_count;
    attr_facts_t facts;
    out->stage = "filter";
    int ok = attr_filter(native, variant, &facts);
    if (ok && attr_families) {
        out->stage = "opcode-family-proof";
        size_t images = 0, field_effects = 0;
        for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op) {
            int family = attr_opcode_family(op);
            if (attr_family_proof.calls[op] != (family ? result.info.ops[op] : 0)) ok = 0;
            size_t fused = op == RMGUI_CMD_BACKDROP_RADIAL ? attr_family_proof.fused[0] :
                op == RMGUI_CMD_BACKDROP_TILE ?
                    attr_family_proof.fused[1] + attr_family_proof.fused[2] +
                    attr_family_proof.fused[3] : 0;
            if (attr_family_proof.calls[op] != attr_family_proof.producing[op] +
                attr_family_proof.culled[op] + fused) ok = 0;
            if (family == ATTR_IMAGE) images += attr_family_proof.emitted[op];
            if (family == ATTR_FIELD_EFFECTS) field_effects += attr_family_proof.emitted[op];
        }
        attr_family_proof.native_images = images;
        attr_family_proof.field_effects = field_effects;
        attr_family_proof.vgrad = facts.pre.members[RMGUI_NATIVE_PROGRAM_CHEAP][RMGUI_NATIVE_QUAD_VGRAD];
        if (images != facts.pre.families.instances[ATTR_IMAGE] ||
            field_effects != facts.pre.families.instances[ATTR_FIELD_EFFECTS]) ok = 0;
        if (ok && iteration &&
            memcmp(&attr_family_proof, &out->family_proof, sizeof attr_family_proof)) ok = 0;
        if (ok && !iteration) {
            out->family_proof = attr_family_proof;
            out->family_checked = 1;
        }
    }
    if (ok && iteration) out->stage = "census-consistency";
    if (ok && iteration && memcmp(&facts, &out->facts, sizeof facts)) ok = 0;
    if (ok && !iteration) out->facts = facts;
    if (ok && !iteration) {
        out->class_map_checked = 1;
        memcpy(out->encoded_classes, facts.pre.classes, sizeof out->encoded_classes);
        out->glyph_encode_calls = attr_encode_calls[ATTR_GLYPH];
        out->shadow_encode_calls = attr_encode_calls[ATTR_FRAME_SHADOW];
        out->origin_hash = output_hash((const unsigned char *)attr_origins,
            native->writer.run_count * sizeof *attr_origins);
    }
    if (ok) {
        out->stage = "schedule";
        ok = attr_schedule(native, gpu);
    }
    if (ok) {
        out->stage = "pre-query";
        GLint disjoint = 0;
        glFinish();
        glGetIntegerv(GL_GPU_DISJOINT_EXT_, &disjoint);
        out->disjoint += disjoint != 0;
        ok = !disjoint && (out->gl_error = glGetError()) == GL_NO_ERROR;
    }
    if (ok) {
        size_t draws_before = attr_draws, instances_before = attr_draw_instances;
        out->stage = "submit-query";
        attr_replay_t replay = {.native = native, .original = original_runs,
            .original_count = original_count, .out = out, .valid = 1};
        attr_replay_t *previous = attr_replay;
        attr_replay = &replay;
        begin_query(GL_TIME_ELAPSED_EXT_, timer_query);
        attr_submit(native);
        attr_replay = previous;
        ok = attr_timer_finish(out, iteration > warmup);
        if (!replay.valid) ok = 0;
        if (ok) out->stage = "submission-consistency";
        size_t draws = attr_draws - draws_before;
        size_t instances = attr_draw_instances - instances_before;
        if (!iteration) { out->draws = draws; out->draw_instances = instances; }
        else if (out->draws != draws || out->draw_instances != instances) ok = 0;
        if (reads != readback_calls || native->pending_stats.cpu_fallbacks) ok = 0;
    }
    if (ok && !iteration) {
        out->stage = "image-diagnostic";
        read_output(gpu);
        size_t bytes = (size_t)s->width * s->height * 4;
        out->hash = output_hash(readback_pixels, bytes);
        out->different = different_pixels(attr_baseline, readback_pixels, bytes / 4);
        for (size_t i = 0; i < bytes; ++i) {
            unsigned d = (unsigned)abs((int)attr_baseline[i] - readback_pixels[i]);
            if (d > out->max_difference) out->max_difference = d;
        }
        out->removed = facts.removed;
        out->checked = 1;
        if ((!variant || !facts.removed) && out->different) ok = 0;
        if (ok && (variant || attr_families)) {
            out->stage = "omitted-record-compare";
            size_t stride = (size_t)s->width * 4;
            for (int y = 0; y < s->height; ++y)
                memcpy(readback_scratch + (size_t)y * stride,
                    readback_pixels + (size_t)(s->height - 1 - y) * stride, stride);
            (void)native_bench_compare(out->filtered_ops, RMGUI_CMD_COUNT, &out->omitted_aggregate,
                (native_image){reference_pixels, s->width, s->height, stride},
                (native_image){readback_scratch, s->width, s->height, stride},
                &out->omitted_reference);
            out->oracle_checked = 1;
            ok = out->omitted_reference.pass;
        }
    }
    native->writer.runs = original_runs;
    native->writer.run_capacity = original_capacity;
    rmgui_native_cancel(native);
    return ok;
}

static int attr_control(const bench_scene_t *s, gpu_t *gpu, rmgui_native_t *native,
    int variant, attr_result_t *out)
{
    out->stage = "cpu-reference";
    const rmgui_fb_t *cpu = cpu_paint(s);
    size_t bytes = (size_t)s->width * s->height * 4, stride = (size_t)s->width * 4;
    memcpy(reference_pixels, cpu->pixels, bytes);
    frame_times_t times = {0};
    rmgui_native_stats_t counters = {0};
    size_t draws_before = attr_draws, instances_before = attr_draw_instances;
    out->stage = "ordinary-native-reference";
    rmgui_native_result_t code = native_frame(s, gpu, native, 1, NULL, &times, &counters, -1);
    if (!attr_native_check(out, code, &result.native)) {
        if (result.native.stage && !strcmp(result.native.stage, "record"))
            out->refused_op = big.stream.operation;
        return 0;
    }
    out->stage = "ordinary-native-only";
    if (counters.cpu_fallbacks || !attr_hardware()) return 0;
    out->control_draws = attr_draws - draws_before;
    out->control_draw_instances = attr_draw_instances - instances_before;
    out->control_hash = output_hash(readback_pixels, bytes);
    out->stage = "ordinary-baseline-consistency";
    if (!variant) memcpy(attr_baseline, readback_pixels, bytes);
    else if (memcmp(attr_baseline, readback_pixels, bytes)) return 0;
    for (int y = 0; y < s->height; ++y)
        memcpy(readback_scratch + (size_t)y * stride,
            readback_pixels + (size_t)(s->height - 1 - y) * stride, stride);
    out->stage = "cpu-reference-compare";
    (void)native_bench_compare(result.info.ops, RMGUI_CMD_COUNT, &result.native.aggregate,
        (native_image){reference_pixels, s->width, s->height, stride},
        (native_image){readback_scratch, s->width, s->height, stride}, &out->reference);
    return out->reference.pass;
}

static int attr_scene_check(attr_result_t *out, int code)
{
    if (!code) return 1;
    out->scene_code = code;
    out->scene_code_valid = 1;
    return 0;
}

static int attr_scene_open(int scene, bench_scene_t *s, attr_result_t *out)
{
    int scale = scene == 1 || scene == 4 ? 2 : 1;
    *s = (bench_scene_t){.kind = scene < 2 ? KIND_SYNTHETIC : KIND_SHOWCASE,
        .scale = scale, .width = 1180 * scale, .height = 760 * scale};
    copy_string(s->name, sizeof s->name, attr_names[scene]);
    if (scene < 2) return 1;
    out->stage = "scene-init";
    if (!attr_scene_check(out, rmgui_showcase_init(1180, 760, 100))) return 0;
    out->stage = "scene-scheme";
    if (!attr_scene_check(out, rmgui_showcase_select_scheme("default"))) return 0;
    out->stage = "scene-skin";
    if (!attr_scene_check(out, rmgui_showcase_select_skin("none"))) return 0;
    if (scale == 2) {
        out->stage = "scene-resize";
        if (!attr_scene_check(out, rmgui_showcase_resize(2360, 1520, 200))) return 0;
    }
    const char *label = scene == 2 ? "SKINS" : "BACKDROPS";
    s->index = -1;
    for (int page = 0; page < rmgui_showcase_page_count(); ++page)
        if (!strcmp(rmgui_showcase_page_label(page), label)) s->index = page;
    out->stage = "scene-page";
    if (s->index < 0 || !attr_scene_check(out, rmgui_showcase_select_page(s->index))) return 0;
    out->stage = "scene-frame";
    return attr_scene_check(out, rmgui_showcase_frame());
}

static void attr_measure(int scene, int variant, int frames, int warmup)
{
    attr_result_t *out = &attr_results[scene][variant];
    bench_scene_t s;
    gpu_t gpu = {0};
    rmgui_native_t *native = NULL;
    out->attempted = 1;
    out->stage = "scene";
    int opened = attr_scene_open(scene, &s, out);
    memset(&result, 0, sizeof result);
    int ok = opened;
    if (ok) {
        out->stage = "size-capacity";
        ok = size_capacity(&s) == 0;
        if (!ok) {
            out->producer_status = result.status;
            out->refused_stage = result.refused_stage;
            out->refused_op = result.refused_op;
            out->failure_detail = result.error;
        }
    }
    if (ok) out->stage = "opcode-consistency";
    if (ok && !variant) memcpy(attr_opcodes[scene], result.info.ops, sizeof result.info.ops);
    if (ok && variant && memcmp(attr_opcodes[scene], result.info.ops, sizeof result.info.ops)) ok = 0;
    rmgui_native_storage_desc_t storage = {0};
    if (ok) {
        out->stage = "pool-storage";
        ok = attr_native_check(out, native_pool_storage(&s, &storage, &result.native),
            &result.native);
    }
    if (ok) {
        out->stage = "gpu-open";
        ok = attr_native_check(out, gpu_open(&gpu, s.width, s.height, &storage), NULL);
    }
    rmgui_native_desc_t desc = {.storage = storage,
        .vertices = INSTANCE_BUDGET, .indices = 3 * INSTANCE_BUDGET,
        .parameters = INSTANCE_BUDGET, .runs = INSTANCE_BUDGET,
        .passes = 1024, .dependencies = 1024};
    desc.storage.readback = bench_readback;
    if (ok) {
        sg_trace_hooks hooks = bench_trace_hooks(0);
        attr_previous_hooks = hooks;
        attr_retained_pipeline = (sg_pipeline){0};
        hooks.make_pipeline = attr_trace_make_pipeline;
        hooks.apply_pipeline = attr_trace_pipeline;
        (void)sg_install_trace_hooks(&hooks);
    }
    if (ok) {
        out->stage = "create";
        ok = attr_native_check(out, rmgui_native_create(&native, &desc), NULL);
    }
    if (ok) ok = attr_control(&s, &gpu, native, variant, out);
    for (int i = 0; ok && i <= warmup + frames; ++i)
        ok = attr_frame(&s, &gpu, native, variant, i, warmup, out);
    if (ok && variant) {
        out->stage = "baseline-census-consistency";
        const attr_result_t *baseline = &attr_results[scene][0];
        ok = baseline->pass && !memcmp(&out->facts.pre, &baseline->facts.pre,
            sizeof out->facts.pre) && out->facts.passes == baseline->facts.passes &&
            out->facts.dependencies == baseline->facts.dependencies;
        if (attr_families && (out->stream_hash != baseline->stream_hash ||
            memcmp(&out->family_proof, &baseline->family_proof, sizeof out->family_proof)))
            ok = 0;
    }
    if (ok) {
        out->stage = "completion-check";
        ok = out->count == frames && out->queries == frames + warmup + 1 &&
            out->available == out->queries && !out->disjoint && out->checked &&
            out->reference.pass && out->class_map_checked &&
            (!variant || (out->control_hash == attr_results[scene][0].control_hash &&
                out->oracle_checked && out->omitted_reference.pass));
        if (attr_families && (!out->family_checked || !out->oracle_checked ||
            !out->omitted_reference.pass)) ok = 0;
    }
    out->pass = ok;
    out->error = !ok;
    if (ok) out->stage = "complete";
    else attr_failed = 1;
    if (native) rmgui_native_release(native);
    gpu_close(&gpu);
    if (s.kind == KIND_SHOWCASE && g.ready) rmgui_showcase_shutdown();
    printf("ATTRIBUTION scene=%s variant=%s status=%s samples=%d removed=%zu stage=%s\n",
        s.name, (attr_families ? attr_family_variants : attr_variants)[variant],
        ok ? "PASS" : "FAIL", out->count, out->removed, out->stage);
}

static int attr_u64_order(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static void attr_json_counts(const size_t *counts)
{
    fputc('[', json);
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
        fprintf(json, "%s%zu", op ? "," : "", counts[op]);
    fputc(']', json);
}

static void attr_json_mask(int family)
{
    fputc('[', json);
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
        fprintf(json, "%s%d", op ? "," : "", family && attr_opcode_family(op) == family ? 1 : 0);
    fputc(']', json);
}

static void attr_json_families(const attr_family_census_t *c)
{
    fputs("{\"instances\":{", json);
    for (int f = 0; f < ATTR_FAMILIES; ++f) {
        if (f) fputc(',', json);
        json_string(attr_family_names[f]); fprintf(json, ":%zu", c->instances[f]);
    }
    fputs("},\"identity_fnv1a64\":{", json);
    for (int f = 0; f < ATTR_FAMILIES; ++f) {
        if (f) fputc(',', json);
        json_string(attr_family_names[f]); fprintf(json, ":\"%016" PRIx64 "\"", c->identities[f]);
    }
    fputs("},\"carriers\":{", json);
    for (int p = 0; p < 3; ++p) {
        if (p) fputc(',', json);
        json_string(p == 0 ? "PAINT" : p == 1 ? "FIELD" : "GEOMETRY");
        fprintf(json, ":%zu", c->carriers[p]);
    }
    fputs("},\"carrier_identity_fnv1a64\":{", json);
    for (int p = 0; p < 3; ++p) {
        if (p) fputc(',', json);
        json_string(p == 0 ? "PAINT" : p == 1 ? "FIELD" : "GEOMETRY");
        fprintf(json, ":\"%016" PRIx64 "\"", c->carrier_identity[p]);
    }
    fprintf(json, "},\"glyph_identity_fnv1a64\":\"%016" PRIx64 "\","
        "\"structural_identity_fnv1a64\":\"%016" PRIx64 "\"}",
        c->glyph_identity, c->structural_identity);
}

static void attr_json_family_proof(const attr_result_t *r, int variant)
{
    const attr_family_proof_t *p = &r->family_proof;
    fprintf(json, ",\"family_proof\":{\"checked\":%s,\"native_image_instances\":%zu,"
        "\"field_effects_instances\":%zu,\"cheap_vgrad_instances\":%zu,\"encoder_calls\":",
        r->family_checked ? "true" : "false", p->native_images, p->field_effects, p->vgrad);
    attr_json_counts(p->calls);
    fputs(",\"emitted_instances\":", json); attr_json_counts(p->emitted);
    fputs(",\"producing_commands\":", json); attr_json_counts(p->producing);
    fputs(",\"culled_commands\":", json); attr_json_counts(p->culled);
    fprintf(json, ",\"fusion_counts\":{\"field_3_to_5\":%zu,\"field_5_to_6\":%zu,"
        "\"field_6_to_7\":%zu,\"effects_0_to_5\":%zu},\"omitted_opcode_mask\":",
        p->fused[0], p->fused[1], p->fused[2], p->fused[3]);
    attr_json_mask(variant);
    fputs(",\"omitted_opcode_counts\":", json); attr_json_counts(r->omitted_ops);
    fputc('}', json);
}

static void attr_json_census(const attr_census_t *c)
{
    fprintf(json, "{\"instances\":%zu,\"runs\":%zu,\"classes\":{", c->instances, c->runs);
    for (int i = 0; i < ATTR_CLASSES; ++i) {
        if (i) fputc(',', json);
        json_string(attr_classes[i]); fprintf(json, ":%zu", c->classes[i]);
    }
    fputs("},\"program_kind_membership\":[", json);
    int comma = 0;
    for (unsigned p = 0; p < RMGUI_NATIVE_PROGRAM_COUNT; ++p)
        for (unsigned k = 0; k < 256; ++k) {
            if (!c->members[p][k]) continue;
            if (comma++) fputc(',', json);
            fputs("{\"program\":", json); json_string(attr_programs[p]);
            fprintf(json, ",\"encoded_kind\":%u,\"instances\":%zu}", k, c->members[p][k]);
        }
    fputs("],\"program_class_membership\":[", json);
    comma = 0;
    for (unsigned p = 0; p < RMGUI_NATIVE_PROGRAM_COUNT; ++p)
        for (unsigned k = 0; k < ATTR_CLASSES; ++k) {
            if (!c->program_classes[p][k]) continue;
            if (comma++) fputc(',', json);
            fputs("{\"program\":", json); json_string(attr_programs[p]);
            fputs(",\"class\":", json); json_string(attr_classes[k]);
            fprintf(json, ",\"instances\":%zu}", c->program_classes[p][k]);
        }
    fputc(']', json);
    if (attr_families) {
        fputs(",\"families\":", json);
        attr_json_families(&c->families);
    }
    fputc('}', json);
}

static void attr_json_variant(const attr_result_t *r, int variant)
{
    fputs("{\"name\":", json);
    json_string((attr_families ? attr_family_variants : attr_variants)[variant]);
    if (attr_families) attr_json_family_proof(r, variant);
    fprintf(json, ",\"status\":\"%s\",\"stage\":",
        !r->attempted ? "NOT_RUN" : r->pass ? "PASS" : "FAIL");
    json_string(r->stage ? r->stage : "unavailable");
    fputs(",\"failure\":", json);
    if (!r->attempted || r->pass) fputs("null", json);
    else {
        fputs("{\"producer_status\":", json); json_maybe_string(r->producer_status);
        fputs(",\"scene_result_code\":", json);
        if (r->scene_code_valid) fprintf(json, "%d", r->scene_code);
        else fputs("null", json);
        fputs(",\"native_result_code\":", json);
        if (r->failure_code_valid) fprintf(json, "%d", (int)r->failure_code);
        else fputs("null", json);
        fputs(",\"native_result\":", json);
        json_maybe_string(r->failure_code_valid ? result_name(r->failure_code) : NULL);
        fputs(",\"refused_stage\":", json); json_maybe_string(r->refused_stage);
        fputs(",\"refused_op\":", json); json_maybe_string(r->refused_op);
        fputs(",\"detail\":", json); json_maybe_string(r->failure_detail);
        fputs(",\"gl_error\":", json);
        if (r->gl_error != GL_NO_ERROR) fprintf(json, "%u", (unsigned)r->gl_error);
        else fputs("null", json);
        fputs(",\"native_status\":", json);
        if (!r->failure_verdict_valid) fputs("null", json);
        else {
            const rmgui_native_status_t *v = &r->failure_verdict;
            fprintf(json, "{\"result_code\":%d,\"result\":\"%s\",\"opcode\":",
                (int)v->result, result_name(v->result));
            if (v->opcode < RMGUI_CMD_COUNT) fprintf(json, "%u", v->opcode);
            else fputs("null", json);
            fputs(",\"command_index\":", json);
            if (v->command_index == SIZE_MAX) fputs("null", json);
            else fprintf(json, "%zu", v->command_index);
            fprintf(json, ",\"capacity_kind\":\"%s\",\"instances\":%zu,\"resources\":%zu,"
                "\"images\":%zu,\"upload_bytes\":%zu}", capacity_name(v->capacity),
                v->instances, v->resources, v->images, v->upload_bytes);
        }
        fputc('}', json);
    }
    fputs(",\"scope\":\"prepared native draw submission, pass setup/clears and scheduled GPU dependencies; excludes producer, preparation/uploads, CPU reference and image readback; driver/CPU submission starvation may remain\"", json);
    fprintf(json, ",\"timer\":{\"mechanism\":\"GL_TIME_ELAPSED_EXT\",\"available\":%s,"
        "\"queries\":%d,\"available_queries\":%d,\"disjoint\":%d,\"error\":%s,\"samples_ns\":[",
        timer_available && attr_query_available ? "true" : "false", r->queries, r->available,
        r->disjoint, r->error || !r->pass ? "true" : "false");
    for (int i = 0; i < r->count; ++i) fprintf(json, "%s%" PRIu64, i ? "," : "", r->ns[i]);
    fputs("],\"median_ns\":", json);
    if (r->count) {
        uint64_t sorted[ATTR_FRAMES];
        memcpy(sorted, r->ns, (size_t)r->count * sizeof *sorted);
        qsort(sorted, (size_t)r->count, sizeof *sorted, attr_u64_order);
        uint64_t low = sorted[(r->count - 1) / 2], high = sorted[r->count / 2];
        fprintf(json, "%.1f", (double)low / 2.0 + (double)high / 2.0);
    } else fputs("null", json);
    fputs("},\"pre\":", json); attr_json_census(&r->facts.pre);
    fputs(",\"post\":", json); attr_json_census(&r->facts.post);
    fprintf(json, ",\"submission\":{\"ordinary_draws\":%zu,\"ordinary_draw_instances\":%zu,"
        "\"variant_draws\":%zu,\"variant_draw_instances\":%zu},"
        "\"baseline_equals_ordinary\":%s",
        r->control_draws, r->control_draw_instances, r->draws, r->draw_instances,
        !variant && r->checked && !r->different && r->hash == r->control_hash ? "true" : "false");
    fprintf(json, ",\"opcode_class_proof\":{\"checked\":%s,\"glyph_encoder_calls\":%zu,"
        "\"frame_shadow_encoder_calls\":%zu,\"prepared_instances\":{",
        r->class_map_checked ? "true" : "false", r->glyph_encode_calls, r->shadow_encode_calls);
    for (int c = 0; c < ATTR_CLASSES; ++c) {
        if (c) fputc(',', json);
        json_string(attr_classes[c]); fprintf(json, ":%zu", r->encoded_classes[c]);
    }
    fprintf(json, "},\"structural_preserved\":%s},\"run_origin\":{"
        "\"filtered_to_original_fnv1a64\":\"%016" PRIx64 "\",\"field_draws\":%zu,"
        "\"field_remapped_draws\":%zu,\"retained_pipeline_draws\":%zu,"
        "\"retained_pipeline_remapped_draws\":%zu,\"last_retained_original_run\":",
        r->class_map_checked && r->facts.pre.classes[ATTR_STRUCTURAL] ==
            r->facts.post.classes[ATTR_STRUCTURAL] ? "true" : "false",
        r->origin_hash, r->field_draws, r->field_remapped_draws,
        r->field_retained_draws, r->field_retained_remapped_draws);
    if (r->field_retained_draws) fprintf(json, "%zu", r->retained_original_run);
    else fputs("null", json);
    fputs(",\"last_retained_filtered_run\":", json);
    if (r->field_retained_draws) fprintf(json, "%zu", r->retained_filtered_run);
    else fputs("null", json);
    fprintf(json, "},\"omitted_record_oracle\":{\"required\":%s,\"checked\":%s,\"pass\":",
        variant || attr_families ? "true" : "false", r->oracle_checked ? "true" : "false");
    if (r->oracle_checked) fputs(r->omitted_reference.pass ? "true" : "false", json);
    else fputs("null", json);
    fputs(",\"validation_result_code\":", json);
    if (r->oracle_validation_attempted) fprintf(json, "%d", (int)r->oracle_validation_code);
    else fputs("null", json);
    fputs(",\"replay_result_code\":", json);
    if (r->oracle_replay_attempted) fprintf(json, "%d", r->oracle_replay_code);
    else fputs("null", json);
    fputs(",\"filtered_opcode_counts\":[", json);
    for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
        fprintf(json, "%s%zu", op ? "," : "", r->filtered_ops[op]);
    fprintf(json, "],\"reference_fnv1a64\":\"%016" PRIx64 "\","
        "\"aggregate_depth\":%zu,\"aggregate_mae_ceiling\":%.9g,"
        "\"aggregate_filtered_mae_ceiling\":%.9g,\"mae\":",
        r->oracle_hash, r->omitted_aggregate.translucent_overdraw_depth,
        r->omitted_aggregate.mae_ceiling, r->omitted_aggregate.filtered_mae_ceiling);
    if (r->oracle_checked) fprintf(json, "%.9g", r->omitted_reference.mae);
    else fputs("null", json);
    fputs(",\"filtered_mae\":", json);
    if (r->oracle_checked) fprintf(json, "%.9g", r->omitted_reference.filtered_mae);
    else fputs("null", json);
    fputs(",\"failed_metric\":", json);
    json_maybe_string(r->oracle_checked && !r->omitted_reference.pass ? r->omitted_reference.failed_metric : NULL);
    fputc('}', json);
    fprintf(json, ",\"removed_instances\":%zu,\"removed_runs\":%zu,\"split_runs\":%zu,"
        "\"passes\":%zu,\"dependencies\":%zu,\"correctness\":{\"baseline_reference_pass\":%s,"
        "\"checked\":%s,\"native_only\":%s,\"ordinary_native_fnv1a64\":\"%016" PRIx64 "\","
        "\"record_commands_payload_fnv1a64_xor\":\"%016" PRIx64 "\","
        "\"%s\":{\"fnv1a64\":\"%016" PRIx64 "\",\"different_pixels\":%zu,"
        "\"max_channel_difference\":%u},\"reference_mae\":%.9g,\"reference_filtered_mae\":%.9g}}",
        r->facts.removed, r->facts.removed_runs, r->facts.split_runs, r->facts.passes,
        r->facts.dependencies, r->reference.pass ? "true" : "false", r->checked ? "true" : "false",
        r->pass && attr_hardware() ? "true" : "false", r->control_hash, r->stream_hash,
        attr_families ? "omitted_family_image" : "omitted_class_image",
        r->hash, r->different, r->max_difference, r->reference.mae, r->reference.filtered_mae);
}

static int attr_digest(const char *text)
{
    if (!text || strlen(text) != 64) return 0;
    for (size_t i = 0; i < 64; ++i)
        if (!((text[i] >= '0' && text[i] <= '9') || (text[i] >= 'a' && text[i] <= 'f'))) return 0;
    return 1;
}

static void attr_json_draw_check(void)
{
    fprintf(json, "\"issued_gl_self_check\":{\"status\":\"%s\",\"resources_valid\":%s,"
        "\"backend_gles3\":%s,\"compiled_base_vertex\":%s,\"compiled_base_instance\":false,"
        "\"draw_base_vertex\":%s,\"draw_base_instance\":%s,\"sokol_errors\":%zu,"
        "\"gl_error\":%u,\"controls\":[",
        attr_draw_check_pass ? "PASS" : "FAIL", attr_draw_check_resources ? "true" : "false",
        attr_draw_backend == SG_BACKEND_GLES3 ? "true" : "false",
        attr_compiled_base_vertex ? "true" : "false",
        attr_draw_features.draw_base_vertex ? "true" : "false",
        attr_draw_features.draw_base_instance ? "true" : "false",
        attr_draw_check_sokol_errors, (unsigned)attr_draw_check_gl_error);
    for (int test = 0; test < ATTR_DRAW_CONTROLS; ++test) {
        const attr_draw_control_t *r = &attr_draw_controls[test];
        if (test) fputc(',', json);
        fputs("{\"name\":", json); json_string(attr_draw_control_names[test]);
        fprintf(json, ",\"executed\":%s,\"status\":\"%s\",\"attempted_sokol_calls\":%zu,"
            "\"issued_calls\":%zu,\"issued_instances\":%zu,\"boundary_calls\":{",
            r->executed ? "true" : "false", r->executed ? r->pass ? "PASS" : "FAIL" :
                test >= 6 && !attr_draw_features.draw_base_vertex ? "UNSUPPORTED" : "NOT_RUN",
            r->attempted, r->calls, r->instances);
        for (int i = 0; i < ATTR_GL_DRAWS; ++i) {
            if (i) fputc(',', json);
            json_string(attr_gl_draw_names[i]); fprintf(json, ":%zu", r->boundaries[i]);
        }
        fputs("}}", json);
    }
    fputs("]}", json);
}

static void attr_json(const char *dir, int frames, int warmup, const char *digest)
{
    char path[4096];
    FATAL(snprintf(path, sizeof path, "%s/attribution.json", dir) < (int)sizeof path);
    json = fopen(path, "w");
    FATAL(json != NULL);
    fprintf(json, "{\"schema\":%d,\"diagnostic_only\":true,\"frames\":%d,\"warmup\":%d,"
        "\"provenance\":\"host receipt binds revision/source/executable\",\"revision\":null,"
        "\"executable_sha256\":", attr_families ? 4 : 3, frames, warmup);
    if (digest && attr_digest(digest)) json_string(digest); else fputs("null", json);
    fputs(",\"submission_record_source\":\"GNU ld wrappers at issued glDraw entrypoints; non-instanced calls contribute one instance; GL errors fail the probe\",", json);
    attr_json_draw_check();
    if (attr_families) {
        fputs(",\"matrix\":\"families\",\"opcode_names\":[", json);
        for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op) {
            if (op) fputc(',', json);
            json_string(rmgui__native_op_table[op].name);
        }
        fputs("],\"interpretation\":\"controlled whole-family omission differences rank candidate work; not isolated shader/fragment instruction cost, a hardware floor, a product speedup, or an ordinary benchmark/E2E acceptance result\","
            "\"reset\":\"fresh showcase and native renderer per variant; ordinary unmodified native control; unchanged producer each frame; native plan cache invalidated; all replay targets cleared before first use; no predecessor output\","
            "\"membership\":\"one KEEP/IMAGE/FE byte per prepared instance; actual image/gradient/effects encoder calls reconciled against original opcode counts including culled commands; source-defined within-FE radial and tile fusions checked against predecessor bytes/tag; independently decoded PAINT nonnegative, FIELD0..7, EFFECTS and CHEAP VGRAD4 membership; all other carriers, glyphs and structural presentation preserved; no class_mask provenance\","
            "\"omission_oracle\":\"nonconsuming CPU replay masks exact whole original opcode families before native prepare; omitted commands are empty RECT slots preserving indices, payload and borrowed resources; flat capture-free inputs only\","
            "\"retained_precompute\":\"retention selection and retained FIELD precompute occur before filtering and outside the timer, even for subsequently omitted FE work; filtered FIELD submission uses original run indices without reencoding or rerunning retention selection\","
            "\"image_input_scope\":\"fixed-scene nearest NINE/TILE/NINE_SHADE/TILE_SHADE only; other IMAGE inputs, substreams, captures, external resources and unexpected GEOMETRY refuse\","
            "\"bounds\":{\"max_frames\":120,\"max_warmup\":30,\"scenes\":3,\"variants\":3,"
            "\"replay_intervals_max\":1359,\"ordinary_controls\":9,\"wall_alarm_seconds\":2300,"
            "\"host_timeout_seconds\":2400,\"output_bytes_max\":8388608},\"scenes\":[", json);
    } else {
        fputs(",\"interpretation\":\"controlled class-omission differences rank candidate work; not isolated shader/fragment instruction cost, a hardware floor, or an ordinary benchmark/E2E acceptance result\","
            "\"reset\":\"fresh showcase and native renderer per variant; ordinary unmodified native control; unchanged producer each frame; native plan cache invalidated; all replay targets cleared before first use; no predecessor output\","
            "\"membership\":\"opcode counts from unchanged recording; glyph/frame-shadow instance provenance observed at their actual encoders and verified after carrier promotion; structural is the prepared graph's synthesized final-root compositor and is protected in every variant; other omits other content instances, not structural presentation, dependency tasks or pass clears\","
            "\"omission_oracle\":\"nonconsuming CPU replay of original sealed flat RECORD view; omitted commands are empty RECT slots, preserving indices and borrowed payload/pins; nested layer/substream/capture inputs refuse explicitly; synthesized presentation stays implicit and unchanged\","
            "\"other_content_compatibility\":\"schema 3 protects synthesized structural presentation; ablate-other is not comparable to schema 2\","
            "\"bounds\":{\"max_frames\":120,\"max_warmup\":30,\"scenes\":5,\"variants\":4,"
            "\"replay_intervals_max\":3020,\"ordinary_controls\":20,\"wall_alarm_seconds\":2300,"
            "\"host_timeout_seconds\":2400,\"output_bytes_max\":8388608},\"scenes\":[", json);
    }
    for (int s = attr_families ? 2 : 0; s < ATTR_SCENES; ++s) {
        if (s != (attr_families ? 2 : 0)) fputc(',', json);
        fputs("{\"name\":", json); json_string(attr_names[s]);
        fputs(",\"opcode_counts\":[", json);
        for (unsigned op = 0; op < RMGUI_CMD_COUNT; ++op)
            fprintf(json, "%s%zu", op ? "," : "", attr_opcodes[s][op]);
        fputs("],\"variants\":[", json);
        for (int v = 0; v < (attr_families ? 3 : ATTR_VARIANTS); ++v) {
            if (v) fputc(',', json);
            attr_json_variant(&attr_results[s][v], v);
        }
        fputs("]}", json);
    }
    fprintf(json, "],\"status\":\"%s\",\"hardware_native\":%s,\"sokol_errors\":%zu,"
        "\"control_timer_disjoint\":%zu}\n", attr_failed ? "FAIL" : "PASS",
        attr_hardware() ? "true" : "false", sokol_errors, timer_disjoint);
    long bytes = ftell(json);
    FATAL(bytes >= 0 && bytes <= ATTR_OUTPUT_BYTES && !ferror(json));
    FATAL(fclose(json) == 0);
    json = NULL;
}

/** Diagnostic entrypoint: OUTDIR FRAMES WARMUP [--families]; bounded fixed matrices.
 * Returns nonzero for incomplete, non-native, incorrect or unavailable timing. */
int __wrap_main(int argc, char **argv)
{
    int frames = 0, warmup = 0;
    if ((argc != 4 && argc != 5) || (argc == 5 && strcmp(argv[4], "--families")) ||
        !attr_number(argv[2], ATTR_FRAMES, 1, &frames) ||
        !attr_number(argv[3], ATTR_WARMUP, 0, &warmup)) {
        fputs("usage: test-gpu-attribution OUTDIR FRAMES[1..120] WARMUP[0..30] [--families]\n", stderr);
        return 2;
    }
    attr_families = argc == 5;
    (void)alarm(2300);
    FATAL(native_bench_self_check());
    big.commands = malloc(BIG_COMMANDS * sizeof *big.commands);
    big.payload = malloc(BIG_PAYLOAD);
    big.resources = calloc(BIG_RESOURCES, sizeof *big.resources);
    frame_pixels = malloc(MAX_BYTES); reference_pixels = malloc(MAX_BYTES);
    readback_pixels = malloc(MAX_BYTES); readback_scratch = malloc(MAX_BYTES);
    attr_baseline = malloc(MAX_BYTES);
    attr_runs = malloc(ATTR_RUNS * sizeof *attr_runs);
    attr_map = malloc((INSTANCE_BUDGET + 1u) * sizeof *attr_map);
    attr_seen = malloc(INSTANCE_BUDGET);
    attr_origins = malloc(ATTR_RUNS * sizeof *attr_origins);
    attr_instance_classes = malloc(INSTANCE_BUDGET);
    if (attr_families) attr_instance_families = malloc(INSTANCE_BUDGET);
    attr_oracle_commands = malloc(BIG_COMMANDS * sizeof *attr_oracle_commands);
    FATAL(big.commands && big.payload && big.resources && frame_pixels && reference_pixels &&
        readback_pixels && readback_scratch && attr_baseline && attr_runs && attr_map && attr_seen &&
        attr_origins && attr_instance_classes && attr_oracle_commands &&
        (!attr_families || attr_instance_families));
    memcpy(lorem_twice, LOREM, sizeof LOREM - 1);
    memcpy(lorem_twice + sizeof LOREM - 1, LOREM, sizeof LOREM);
    context_open();
    if (!attr_draw_self_check()) attr_failed = 1;
    attr_query_available = (attr_query_available_fn)eglGetProcAddress("glGetQueryObjectuivEXT");
    write_gpu_json(argv[1]);
    const char *digest = getenv("TESTLAB_EXECUTABLE_SHA256");
    if ((digest && !attr_digest(digest)) || !timer_available || !attr_query_available ||
        !attr_hardware()) attr_failed = 1;
    size_t font_bytes = 0;
    unsigned char *font_data = load_font(RMGUI_BENCH_FONT, &font_bytes);
    FATAL(rmgui_font_init(&font, font_data, font_bytes) == 0);
    fixtures();
    if (!attr_failed)
        for (int s = attr_families ? 2 : 0; s < ATTR_SCENES; ++s)
            for (int v = 0; v < (attr_families ? 3 : ATTR_VARIANTS); ++v)
                attr_measure(s, v, frames, warmup);
    if (sokol_errors || timer_disjoint || glGetError() != GL_NO_ERROR) attr_failed = 1;
    attr_json(argv[1], frames, warmup, digest);
    rmgui_font_fini(&font);
    free(font_data);
    context_close();
    free(attr_oracle_commands);
    free(attr_instance_families);
    free(attr_instance_classes); free(attr_origins);
    free(attr_seen); free(attr_map); free(attr_runs); free(attr_baseline);
    free(readback_scratch); free(readback_pixels); free(reference_pixels); free(frame_pixels);
    free(big.resources); free(big.payload); free(big.commands);
    (void)alarm(0);
    return attr_failed ? 1 : 0;
}
