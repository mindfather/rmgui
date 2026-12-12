#ifndef RMGUI_NATIVE_INTERNAL_H
#define RMGUI_NATIVE_INTERNAL_H
#include "native_resources.h"
#include <stddef.h>

/* Fixed ABI between native families, not an installed/public ABI. Encoders
 * borrow validated streams and maps only until consume/cancel. They allocate
 * nothing, never mutate input, never reorder painter order and never issue sg
 * work. Preflight must declare every instance/parameter/mesh/pass dependency;
 * encode cannot exceed those capacities. Only frame/backend submit sg work.
 * An object owns its store, buffers, arrays and family state independently of
 * every other renderer. No module may retain ephemeral stream pointers after
 * cancel/consume. Object use is serialized on the host sg thread. */
typedef struct {
    float rect[4], clip[4], uv[4];
    uint32_t tint, flags;
    float p0[4], p1[4];
    uint32_t resource, parameter;
} rmgui__native_instance_t;
_Static_assert(sizeof(rmgui__native_instance_t) == 96, "native instance is 96 bytes");
_Static_assert(_Alignof(rmgui__native_instance_t) == _Alignof(float), "native instance alignment");
_Static_assert(offsetof(rmgui__native_instance_t, p0) == 56, "native p0 offset");
_Static_assert(offsetof(rmgui__native_instance_t, resource) == 88, "native resource offset");

/* CHEAP and PAINT share one stride. Device coordinates keep full precision;
 * PAINT image texels occupy the same eight bytes as CHEAP's two floats. */
typedef struct {
    float rect[4], clip[4];
    union { float data[2]; uint32_t texels[2]; };
    uint32_t tint, flags;
} rmgui__native_quad_t;
_Static_assert(sizeof(rmgui__native_quad_t)*2==sizeof(rmgui__native_instance_t),
    "compact quad is half a general instance");

typedef enum {
    RMGUI_NATIVE_PROGRAM_CHEAP, RMGUI_NATIVE_PROGRAM_PAINT,
    RMGUI_NATIVE_PROGRAM_POLYGON, RMGUI_NATIVE_PROGRAM_BLUR,
    RMGUI_NATIVE_PROGRAM_COPY, RMGUI_NATIVE_PROGRAM_FIELD,
    RMGUI_NATIVE_PROGRAM_GEOMETRY, RMGUI_NATIVE_PROGRAM_EFFECTS,
    RMGUI_NATIVE_PROGRAM_COUNT
} rmgui__native_program_t;
static inline int rmgui__native_compact(rmgui__native_program_t program)
{
    return program==RMGUI_NATIVE_PROGRAM_CHEAP || program==RMGUI_NATIVE_PROGRAM_PAINT;
}
typedef enum {
    RMGUI_NATIVE_BLEND_REPLACE, RMGUI_NATIVE_BLEND_OVER,
    RMGUI_NATIVE_BLEND_ADD, RMGUI_NATIVE_BLEND_PREMULTIPLIED,
    RMGUI_NATIVE_BLEND_INVERT
} rmgui__native_blend_t;
typedef enum { RMGUI_NATIVE_NEAREST, RMGUI_NATIVE_LINEAR } rmgui__native_sampler_t;
/* flags low byte is family kind, next byte blend, next byte sampler;
 * high byte is family-specific. Color packs R in bits 0..7 through A 24..31.
 * p0/p1 and parameter rows are family-tagged, never interpreted by the store. */
enum { RMGUI_NATIVE_KIND_MASK = 255, RMGUI_NATIVE_BLEND_SHIFT = 8,
    RMGUI_NATIVE_SAMPLER_SHIFT = 16, RMGUI_NATIVE_FAMILY_SHIFT = 24 };
/* Compact polygon stream, device position + analytic fringe coverage. */
typedef struct { float x, y, coverage; uint32_t tint; } rmgui__native_vertex_t;
/* Clip and instance opacity are NOT run-key fields. target is a frame-local
 * surface slot; INVALID means the host/root attachment selected by backend.
 * Source/mask never alias the active attachment. Glyph binding is independent
 * of source/mask and fixed for the frame. Only adjacent equal keys may merge. */
typedef struct {
    rmgui__native_program_t program;
    rmgui__native_blend_t blend;
    rmgui__gpu_slot_id target, source, mask;
    rmgui__native_sampler_t sampler, mask_sampler;
    rmgui_native_alpha_t alpha;
} rmgui__native_run_key_t;
/* A layer-composite run may sample up to RMGUI_NATIVE_SURFACE_SOURCES distinct
 * surfaces and a paint run up to RMGUI_NATIVE_PAINT_SOURCES images (each
 * filtered source needs two texture units): sources[0] is key.source. The
 * source index lives in resource for surfaces or flags for paint. source_count is 0 for
 * every other run. */
enum { RMGUI_NATIVE_SURFACE_SOURCES = 8, RMGUI_NATIVE_PAINT_SOURCES = 4 };
typedef struct {
    rmgui__native_run_key_t key;
    size_t first, count, first_index, index_count;
    int instance_offset;
    uint32_t class_mask;
    uint32_t source_count;
    rmgui__gpu_slot_id sources[RMGUI_NATIVE_SURFACE_SOURCES];
} rmgui__native_run_t;
typedef enum {
    RMGUI_NATIVE_PASS_UI, RMGUI_NATIVE_PASS_LAYER, RMGUI_NATIVE_PASS_COPY,
    RMGUI_NATIVE_PASS_DOWNSAMPLE, RMGUI_NATIVE_PASS_BLUR_H,
    RMGUI_NATIVE_PASS_BLUR_V, RMGUI_NATIVE_PASS_CAPTURE
} rmgui__native_pass_kind_t;
typedef enum { RMGUI_NATIVE_DEP_SOURCE, RMGUI_NATIVE_DEP_ORDERED_DESTINATION,
    RMGUI_NATIVE_DEP_CPU_CAPTURE } rmgui__native_dependency_kind_t;
/* source epoch is writer sequence in this scope, not a global frame counter.
 * Ordered dependencies execute after preceding writes and before following
 * runs. ROI includes declared support/apron; output is independently bounded.
 * No implicit access to a parent of an isolated layer is permitted. */
typedef struct {
    rmgui__native_dependency_kind_t kind;
    rmgui__native_pass_kind_t pass;
    rmgui__gpu_slot_id source, destination;
    rmgui_rect_t source_region, output_region;
    uint32_t scope, source_epoch;
    size_t after_run, parameter;
    const rmgui_fb_t *capture;
} rmgui__native_dependency_t;
typedef struct {
    rmgui__native_pass_kind_t kind;
    rmgui__gpu_slot_id target;
    rmgui_rect_t region;
    size_t first_run, run_count, first_dependency, dependency_count;
    uint32_t scope;
    int width, height, load, clear_prefix;
} rmgui__native_pass_t;
/* Reserve for the worst case (all general records). `first` and capacity
 * count logical instances. Runs bind byte offsets in one packed prefix.
 * Reservations may expand when appended to an adjacent, richer run, so
 * encoders finish writing before append and never retain the pointer. */
typedef struct {
    rmgui__native_instance_t *instances;
    rmgui__native_vertex_t *vertices;
    uint32_t *indices;
    float (*parameters)[4];
    rmgui__native_run_t *runs;
    rmgui__native_pass_t *passes;
    rmgui__native_dependency_t *dependencies;
    size_t instance_count, vertex_count, index_count, parameter_count;
    size_t compact_count;
    size_t run_count, pass_count, dependency_count;
    size_t instance_capacity, vertex_capacity, index_capacity, parameter_capacity;
    size_t run_capacity, pass_capacity, dependency_capacity;
    size_t run_boundary;
    int counting;
} rmgui__native_writer_t;

static inline size_t rmgui__native_instance_bytes(const rmgui__native_writer_t *w)
{
    return w->instance_count*sizeof(rmgui__native_instance_t)-
        w->compact_count*sizeof(rmgui__native_quad_t);
}

/* For the next reservation, before its compact records have been counted. */
static inline int rmgui__native_offset(const rmgui__native_writer_t *w,size_t first)
{
    return (int)(first*sizeof(rmgui__native_instance_t)-w->compact_count*sizeof(rmgui__native_quad_t));
}

static inline void *rmgui__native_data(const rmgui__native_writer_t *w,int offset)
{
    return (unsigned char *)w->instances+offset;
}

static inline rmgui__native_instance_t *rmgui__native_full(const rmgui__native_writer_t *w,
    const rmgui__native_run_t *run)
{
    return rmgui__native_data(w,run->instance_offset);
}
/* One command context. resource_map[command resource] is a frame-local store
 * slot, except glyph entries which are placement indices for glyph_rect().
 * SUBSTREAM maps to the isolated surface reserved for that resource. */
typedef struct {
    rmgui_native_t *native;
    rmgui__gpu_store_t *store;
    rmgui__native_writer_t *writer;
    const rmgui_draw_stream_t *stream;
    const rmgui_draw_command_t *command;
    const rmgui__gpu_slot_id *resource_map;
    size_t command_index;
    uint32_t scope, epoch;
    rmgui__gpu_slot_id target;
    int width, height;
    /* Only during encoding of a partial root. Includes ordered read support. */
    const rmgui_rect_t *region;
} rmgui__native_context_t;

static inline int rmgui__native_outside(const rmgui__native_context_t *c,
    double left, double top, double right, double bottom)
{
    const rmgui_rect_t *r=c->region;
    return r && (!r->w || !r->h || right<=r->x || bottom<=r->y ||
        left>=r->x+r->w || top>=r->y+r->h);
}

typedef rmgui_native_result_t (*rmgui__native_command_fn)(rmgui__native_context_t *);
typedef struct {
    const char *name;
    rmgui__native_command_fn preflight, encode;
} rmgui__native_op_hooks_t;
/* Closed indexed table, one non-NULL native family for every recorded opcode.
 * Each preflight declares its actual bounded capability before GPU work. */
extern const rmgui__native_op_hooks_t rmgui__native_op_table[RMGUI_NATIVE_OPCODE_CAPACITY];
#define RMGUI_NATIVE_DECLARE_FAMILY(name) \
    rmgui_native_result_t rmgui__native_##name##_preflight(rmgui__native_context_t *); \
    rmgui_native_result_t rmgui__native_##name##_encode(rmgui__native_context_t *)
RMGUI_NATIVE_DECLARE_FAMILY(solid);
RMGUI_NATIVE_DECLARE_FAMILY(text);
RMGUI_NATIVE_DECLARE_FAMILY(image);
RMGUI_NATIVE_DECLARE_FAMILY(gradient);
RMGUI_NATIVE_DECLARE_FAMILY(geometry);
RMGUI_NATIVE_DECLARE_FAMILY(effects);
RMGUI_NATIVE_DECLARE_FAMILY(layer);
RMGUI_NATIVE_DECLARE_FAMILY(blur);
#undef RMGUI_NATIVE_DECLARE_FAMILY
rmgui_native_result_t rmgui__native_write_instances(rmgui__native_writer_t *,
    size_t count, rmgui__native_instance_t **out);
rmgui_native_result_t rmgui__native_write_vertices(rmgui__native_writer_t *,
    size_t count, rmgui__native_vertex_t **out);
rmgui_native_result_t rmgui__native_write_indices(rmgui__native_writer_t *,
    size_t count, uint32_t **out);
rmgui_native_result_t rmgui__native_write_parameters(rmgui__native_writer_t *,
    size_t count, float (**out)[4]);
rmgui_native_result_t rmgui__native_write_run(rmgui__native_writer_t *,
    const rmgui__native_run_t *run);
rmgui_native_result_t rmgui__native_write_pass(rmgui__native_writer_t *,
    const rmgui__native_pass_t *pass);
rmgui_native_result_t rmgui__native_enqueue_dependency(rmgui__native_context_t *,
    const rmgui__native_dependency_t *dependency);
/* B owns frame/batch/backend definitions. Create/release outside passes;
 * frame preflight/encode are CPU-only; prepare submits the scheduled dependency
 * passes and uploads; consume is infallible after the core revalidation guard. */
rmgui_native_result_t rmgui__native_backend_create(rmgui_native_t *);
void rmgui__native_backend_release(rmgui_native_t *);
rmgui_native_result_t rmgui__native_frame_prepare(rmgui_native_t *);
void rmgui__native_frame_consume(rmgui_native_t *, const sg_pass *, const rmgui_rect_t *, size_t);
rmgui_native_result_t rmgui__native_field_program_create(rmgui_native_t *);
void rmgui__native_field_program_release(rmgui_native_t *);
rmgui_native_result_t rmgui__native_field_program_upload(rmgui_native_t *);
void rmgui__native_field_frame_begin(rmgui_native_t *);
void rmgui__native_field_program_draw(rmgui_native_t *, const rmgui__native_pass_t *, const rmgui__native_run_t *);
rmgui_native_result_t rmgui__native_geometry_program_create(rmgui_native_t *);
void rmgui__native_geometry_program_release(rmgui_native_t *);
void rmgui__native_geometry_program_draw(rmgui_native_t *, const rmgui__native_run_t *, const rmgui__native_pass_t *);
typedef struct {
    const rmgui_draw_stream_t *source;
    rmgui_draw_stream_t header;
    uint64_t commands, payload, resources;
    size_t map_first, subtree_end;
    int capture_dependent, encoded;
    int surface_reused;
} rmgui__native_stream_guard_t;
typedef struct {
    uint64_t commands, payload, resources, bindings;
    rmgui_rect_t damage;
    int width, height, transparent_initial;
} rmgui__native_plan_key_t;

/* One create-time layout, also used by the public pure query and stats. */
enum { RMGUI_NATIVE_RAMP_WIDTH = 1024, RMGUI_NATIVE_PARAMETER_WIDTH = 256,
    RMGUI_NATIVE_CORNER_BYTES = 8*sizeof(float), RMGUI_NATIVE_CORNER_BUFFERS = 6 };
typedef struct {
    size_t gpu_bytes[RMGUI_NATIVE_MEMORY_CLASSES];
    size_t ramp_rows, ramp_bytes, parameter_rows, parameter_bytes;
    size_t image_staging_bytes;
    size_t instance_bytes, vertex_bytes, index_bytes, parameter_buffer_bytes;
    rmgui_native_profile_t profile;
    int root_width, root_height;
} rmgui__native_storage_layout_t;


/* Only core allocates this object's fixed arrays. Backend/families may keep
 * create-time handles in backend_state/family_state; core never interprets
 * them. Ownership must be released by backend before store/core destruction. */
struct rmgui_native {
    rmgui_native_desc_t desc;
    rmgui__native_storage_layout_t storage_layout;
    rmgui_native_prepare_desc_t frame;
    rmgui__gpu_store_t *store;
    rmgui__native_writer_t writer;
    rmgui__gpu_slot_id *resource_map;
    size_t map_count;
    rmgui_draw_stream_t *stream;
    rmgui_rect_t damage;
    rmgui_native_stats_t stats, pending_stats;
    rmgui_native_high_water_t high_water, demand;
    rmgui_native_status_t status;
    rmgui__native_stream_guard_t *stream_guards;
    size_t stream_guard_count;
    rmgui__native_plan_key_t plan_key;
    rmgui__native_writer_t plan_writer;
    rmgui_native_stats_t plan_stats;
    int plan_valid, plan_reused, plan_instances_valid, plan_polygons_valid;
    sg_buffer instance_buffer, instance_transient, instance_retained;
    sg_buffer vertex_buffer, index_buffer, index_retained, parameter_buffer;
    sg_view parameter_view;
    uint32_t bound_frame;
    int ready, bound_once;
    void *backend_state;
    void *family_state[8];
};
/* Shared recorder validation: bounds/ownership then payload layouts. */
rmgui_target_status_t rmgui__target_validate_stream(const rmgui_draw_stream_t *stream);
/* As above, accumulating only debug pinned byte hashes actually requested. */
rmgui_target_status_t rmgui__target_validate_stream_counted(
    const rmgui_draw_stream_t *stream, size_t *hashed_bytes);
int rmgui__target_replay_valid(const rmgui_draw_stream_t *stream);
#endif
