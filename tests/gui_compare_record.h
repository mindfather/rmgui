#ifndef GUI_COMPARE_RECORD_H
#define GUI_COMPARE_RECORD_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Out-of-band file family; rows contain no family tag. */
typedef enum { GUI_RECORD_E, GUI_RECORD_A, GUI_RECORD_F, GUI_RECORD_C,
    GUI_RECORD_P, GUI_RECORD_M, GUI_RECORD_L, GUI_RECORD_V } gui_record_family;
/** Canonical encoding/decoding result category. */
typedef enum { GUI_RECORD_OK, GUI_RECORD_ARGUMENT, GUI_RECORD_BUFFER,
    GUI_RECORD_ROW_LIMIT, GUI_RECORD_FIELD_COUNT, GUI_RECORD_SYNTAX,
    GUI_RECORD_RANGE, GUI_RECORD_UTF8, GUI_RECORD_CONDITION } gui_record_code;
/** Success bytes include row LF, but not a payload LF (payloads have none).
 * Failure bytes are zero. field is a zero-based TSV column, or UINT_MAX for
 * whole-row/payload-only errors. offset is the offending byte, absolute in rows
 * and payload-relative for state_encode. Failed output objects/buffers are unusable. */
typedef struct { gui_record_code code; size_t bytes, offset; unsigned field; } gui_record_result;
/** Optional uint8_t: present must be 0/1; absent value is ignored. */
typedef struct { uint8_t present; uint8_t value; } gui_record_o8;
/** Optional uint16_t: present must be 0/1; absent value is ignored. */
typedef struct { uint8_t present; uint16_t value; } gui_record_o16;
/** Optional uint32_t: present must be 0/1; absent value is ignored. */
typedef struct { uint8_t present; uint32_t value; } gui_record_o32;
/** Optional uint64_t: present must be 0/1; absent value is ignored. */
typedef struct { uint8_t present; uint64_t value; } gui_record_o64;
/** Optional int32_t: present must be 0/1; absent value is ignored. */
typedef struct { uint8_t present; int32_t value; } gui_record_oi32;
/** Optional int64_t: present must be 0/1; absent value is ignored. */
typedef struct { uint8_t present; int64_t value; } gui_record_oi64;
/** Owned bytes, length 0..40; no implied terminator. */
typedef struct { uint16_t length; unsigned char data[40]; } gui_record_bytes40;
/** Owned bytes, length 0..80; no implied terminator. */
typedef struct { uint16_t length; unsigned char data[80]; } gui_record_bytes80;
/** Owned bytes, length 0..255; no implied terminator. */
typedef struct { uint16_t length; unsigned char data[255]; } gui_record_bytes255;
/** Optional owned bytes; absent length/data are ignored. */
typedef struct { uint8_t present; gui_record_bytes40 value; } gui_record_obytes40;
/** Optional owned bytes; absent length/data are ignored. */
typedef struct { uint8_t present; gui_record_bytes255 value; } gui_record_obytes255;
/** Actual x,y,width,height observations in signed Q256, each +/-8388608. */
typedef struct { int32_t x, y, width, height; } gui_record_qrect;
/** Optional complete rectangle; no individually absent members. */
typedef struct { uint8_t present; gui_record_qrect value; } gui_record_oqrect;
/** Logical event observations; IDs 1..2048, generation 0..65535. */
typedef struct {
    uint16_t event_id;
    gui_record_o8 epoch;
    uint8_t kind, primary;
    uint64_t scheduled_ns;
    gui_record_o64 post_ns, flush_ns, receipt_ns, applied_ns;
    gui_record_o16 frame_id;
    gui_record_o64 complete_ns;
    uint8_t disposition;
    gui_record_o16 generation;
    gui_record_o64 state_digest;
    uint16_t callback_count;
    gui_record_o16 superseded_by;
    gui_record_o8 changed;
    gui_record_o16 applied_frontier;
    uint8_t stop_reason;
} gui_record_e;
/** Actual native/derived callback, not expected trace payload. */
typedef struct {
    uint16_t event_id;
    uint8_t action_index, type;
    uint64_t receipt_ns;
    gui_record_oi32 payload0, payload1;
    uint32_t mods, flags;
    uint8_t disposition;
    uint16_t raw_receipt_sequence;
} gui_record_a;
/** Immutable consumed-frame identity and independently optional clocks. */
typedef struct {
    uint16_t frame_id, generation, frontier, width, height, dpr256;
    gui_record_o64 sync_ns, record_end_ns, present_call_ns, present_return_ns;
    gui_record_o64 present_queue_ns, fence_ns, wait_begin_ns, last_unsignaled_ns, complete_ns;
    uint8_t status, context_matches;
    uint64_t state_digest;
    gui_record_o64 optional_gpu_elapsed_ns;
    uint8_t gpu_status;
} gui_record_f;
/** Native controls state; text indices count UTF8 bytes, not characters. */
typedef struct {
    gui_record_obytes255 text;
    gui_record_o16 byte_len, caret_byte, anchor_byte, selection_lo_byte, selection_hi_byte;
    gui_record_o8 focus, hover, pressed, capture;
    gui_record_o32 activation_count;
    gui_record_o8 checkbox;
    gui_record_oi32 slider_q256, pointer_x_q256, pointer_y_q256;
    gui_record_o32 buttons, mods;
    gui_record_o8 caret_visible, blink_enabled;
} gui_record_controls;
/** Native document observations; offsets span I32, other geometry is Q256. */
typedef struct {
    gui_record_oi32 offset_x_q256, offset_y_q256;
    gui_record_oqrect viewport_rect;
    gui_record_oi32 content_height_q256;
    gui_record_o8 focus, hover, capture;
    gui_record_oi32 pointer_x_q256, pointer_y_q256;
    gui_record_o32 buttons, mods;
    gui_record_o8 first_visible_row, last_visible_row;
} gui_record_document;
/** Complete dense state. Identity 0 is window 0, absence is none, 24 Animate. */
typedef struct {
    uint8_t rectangles_present;
    gui_record_qrect rectangles[24];
    uint8_t bottom_to_top_present, bottom_to_top[24];
    gui_record_o8 focus, hover, pressed, capture;
    gui_record_o16 step;
    gui_record_o8 animating;
    gui_record_oi32 pointer_x_q256, pointer_y_q256;
    gui_record_o32 buttons, mods;
} gui_record_dense;
/** One closed canonical payload variant, scene exactly C/D/W. */
typedef struct {
    char scene;
    union { gui_record_controls controls; gui_record_document document;
        gui_record_dense dense; } value;
} gui_record_state;
/** Full live/frame snapshot, with actual observation time and digest identity. */
typedef struct {
    uint8_t checkpoint_id;
    gui_record_o8 epoch;
    uint16_t event_id, generation;
    gui_record_o16 frame_id;
    uint64_t observed_ns;
    uint8_t reason;
    uint64_t state_digest;
    gui_record_state state;
} gui_record_c;
/** Whole-process accounting endpoints; no deltas or scaling. Counts are U64. */
typedef struct {
    uint8_t epoch, kind;
    uint64_t planned_begin_ns, planned_end_ns;
    gui_record_o64 begin_ns, end_ns;
    gui_record_o64 cpu_begin_read_ns, cpu_begin_ns, cpu_end_read_ns, cpu_end_ns;
    gui_record_o64 ru_begin_read_ns, ru_end_read_ns;
    gui_record_o64 user_begin_ns, user_end_ns, system_begin_ns, system_end_ns;
    gui_record_o64 minflt_begin, minflt_end, majflt_begin, majflt_end;
    gui_record_o64 nvcsw_begin, nvcsw_end, nivcsw_begin, nivcsw_end;
    gui_record_o64 cycles_begin_read_ns, cycles_end_read_ns, cycles_begin_raw, cycles_end_raw;
    gui_record_o64 cycles_begin_enabled_ns, cycles_end_enabled_ns;
    gui_record_o64 cycles_begin_running_ns, cycles_end_running_ns;
    uint8_t cycles_status;
    uint32_t cycles_errno;
    gui_record_o64 instructions_begin_read_ns, instructions_end_read_ns;
    gui_record_o64 instructions_begin_raw, instructions_end_raw;
    gui_record_o64 instructions_begin_enabled_ns, instructions_end_enabled_ns;
    gui_record_o64 instructions_begin_running_ns, instructions_end_running_ns;
    uint8_t instructions_status;
    uint32_t instructions_errno;
    uint8_t perf_scope, exclude_kernel, exclude_hv;
    uint64_t receipt_count, event_count, primary_count, applied_count, superseded_count;
    uint64_t completed_count, deadline_miss_count, late_post_count, frame_count, present_count, work_count;
    uint8_t cpu_status, ru_status, eligibility, stop_reason;
} gui_record_p;
/** Closed metadata keys, ordinals 0..83 in contracted row order. */
typedef enum {
    GUI_RECORD_M_FORMAT = 0,
    GUI_RECORD_M_RUN_ID = 1,
    GUI_RECORD_M_COHORT = 2,
    GUI_RECORD_M_PROCESS_ID = 3,
    GUI_RECORD_M_BLOCK = 4,
    GUI_RECORD_M_LIBRARY = 5,
    GUI_RECORD_M_SCENE = 6,
    GUI_RECORD_M_DPR256 = 7,
    GUI_RECORD_M_PID = 8,
    GUI_RECORD_M_MAIN_TID = 9,
    GUI_RECORD_M_RENDER_TID = 10,
    GUI_RECORD_M_OBSERVER_TID = 11,
    GUI_RECORD_M_TICK_TID = 12,
    GUI_RECORD_M_CLOCK_ID = 13,
    GUI_RECORD_M_CLOCKRES_NS = 14,
    GUI_RECORD_M_BOOT_ID = 15,
    GUI_RECORD_M_CLOCKNS_DEV = 16,
    GUI_RECORD_M_CLOCKNS_INO = 17,
    GUI_RECORD_M_START_NS = 18,
    GUI_RECORD_M_END_NS = 19,
    GUI_RECORD_M_EGL_DISPLAY = 20,
    GUI_RECORD_M_EGL_CONTEXT = 21,
    GUI_RECORD_M_CONTEXT_LIFETIME = 22,
    GUI_RECORD_M_EGL_CONFIG_ID = 23,
    GUI_RECORD_M_CONTEXT_VERIFIED_NS = 24,
    GUI_RECORD_M_PRESENT_MODE = 25,
    GUI_RECORD_M_GPU_QUERY_MODE = 26,
    GUI_RECORD_M_GPU_QUERY_SCOPE = 27,
    GUI_RECORD_M_PERF_INHERIT = 28,
    GUI_RECORD_M_PERF_INHERIT_THREAD = 29,
    GUI_RECORD_M_PERF_EXCLUDE_KERNEL = 30,
    GUI_RECORD_M_PERF_EXCLUDE_HV = 31,
    GUI_RECORD_M_PERF_COVERAGE_ID = 32,
    GUI_RECORD_M_MANIFEST_SHA256 = 33,
    GUI_RECORD_M_INPUT_SHA256 = 34,
    GUI_RECORD_M_FONT_SHA256 = 35,
    GUI_RECORD_M_FIXTURE_SHA256 = 36,
    GUI_RECORD_M_RENDERER_SHA256 = 37,
    GUI_RECORD_M_SOURCE_SHA256 = 38,
    GUI_RECORD_M_EVENT_ROWS = 39,
    GUI_RECORD_M_RECEIPT_ROWS = 40,
    GUI_RECORD_M_FRAME_ROWS = 41,
    GUI_RECORD_M_CHECKPOINT_ROWS = 42,
    GUI_RECORD_M_EPOCH_ROWS = 43,
    GUI_RECORD_M_ENVIRONMENT_ROWS = 44,
    GUI_RECORD_M_ERROR_ROWS = 45,
    GUI_RECORD_M_FINAL_GENERATION = 46,
    GUI_RECORD_M_EXIT_STATUS = 47,
    GUI_RECORD_M_STOP_REASON = 48,
    GUI_RECORD_M_EGL_VERSION_BYTES = 49,
    GUI_RECORD_M_EGL_VERSION_0 = 50,
    GUI_RECORD_M_EGL_VERSION_1 = 51,
    GUI_RECORD_M_EGL_VERSION_2 = 52,
    GUI_RECORD_M_EGL_VERSION_3 = 53,
    GUI_RECORD_M_GL_VERSION_BYTES = 54,
    GUI_RECORD_M_GL_VERSION_0 = 55,
    GUI_RECORD_M_GL_VERSION_1 = 56,
    GUI_RECORD_M_GL_VERSION_2 = 57,
    GUI_RECORD_M_GL_VERSION_3 = 58,
    GUI_RECORD_M_GL_VENDOR_BYTES = 59,
    GUI_RECORD_M_GL_VENDOR_0 = 60,
    GUI_RECORD_M_GL_VENDOR_1 = 61,
    GUI_RECORD_M_GL_VENDOR_2 = 62,
    GUI_RECORD_M_GL_VENDOR_3 = 63,
    GUI_RECORD_M_GL_RENDERER_BYTES = 64,
    GUI_RECORD_M_GL_RENDERER_0 = 65,
    GUI_RECORD_M_GL_RENDERER_1 = 66,
    GUI_RECORD_M_GL_RENDERER_2 = 67,
    GUI_RECORD_M_GL_RENDERER_3 = 68,
    GUI_RECORD_M_TIMER_EXTENSION_BYTES = 69,
    GUI_RECORD_M_TIMER_EXTENSION_0 = 70,
    GUI_RECORD_M_TIMER_EXTENSION_1 = 71,
    GUI_RECORD_M_TIMER_EXTENSION_2 = 72,
    GUI_RECORD_M_TIMER_EXTENSION_3 = 73,
    GUI_RECORD_M_CALLBACK_UNITS_BYTES = 74,
    GUI_RECORD_M_CALLBACK_UNITS_0 = 75,
    GUI_RECORD_M_CALLBACK_UNITS_1 = 76,
    GUI_RECORD_M_CALLBACK_UNITS_2 = 77,
    GUI_RECORD_M_CALLBACK_UNITS_3 = 78,
    GUI_RECORD_M_QUANTIZATION_BYTES = 79,
    GUI_RECORD_M_QUANTIZATION_0 = 80,
    GUI_RECORD_M_QUANTIZATION_1 = 81,
    GUI_RECORD_M_QUANTIZATION_2 = 82,
    GUI_RECORD_M_QUANTIZATION_3 = 83
} gui_record_m_key;
/** Key selects the active member; chunk bytes need not individually be UTF8. */
typedef struct {
    gui_record_m_key key;
    union { uint64_t number; gui_record_o64 optional_number; uint64_t h16;
        unsigned char h32[16], h64[32]; char literal; gui_record_bytes40 chunk;
        gui_record_obytes40 optional_chunk; } value;
} gui_record_m;
/** Bounded binary failure evidence; detail is not required to be UTF8. */
typedef struct {
    uint8_t sequence;
    uint64_t observed_ns;
    uint8_t severity, code;
    gui_record_o8 epoch;
    gui_record_o16 event_id, frame_id;
    uint32_t error_number;
    gui_record_bytes80 detail;
} gui_record_l;
/** Environment sample; errors/reset may retain value and auxiliary evidence. */
typedef struct {
    uint8_t sample_id;
    gui_record_o8 epoch;
    uint8_t edge;
    uint64_t sample_ns;
    uint8_t scope, metric;
    gui_record_o64 tid;
    gui_record_oi64 value;
    uint8_t unit, status;
    uint32_t error_number;
    uint8_t source_id;
    gui_record_o64 auxiliary;
} gui_record_v;
/** Family-tagged owned row object, never serialized as C object representation. */
typedef struct {
    gui_record_family family;
    union { gui_record_e e; gui_record_a a; gui_record_f f; gui_record_c c;
        gui_record_p p; gui_record_m m; gui_record_l l; gui_record_v v; } value;
} gui_record;
/** Row byte ceiling including LF; zero for an unknown family. */
size_t gui_record_row_cap(gui_record_family family);
/** Encode one canonical row, no NUL. Exact capacity succeeds; failure may write
 * a prefix. Nonnull, disjoint storage required. Native callers must check source
 * domains BEFORE narrowing to wire types; wrapping/clamping is not supported.
 * No allocation, I/O or native queries; reentrant with disjoint caller storage. */
gui_record_result gui_record_encode(const gui_record *record, char *buffer, size_t capacity);
/** Decode exactly one LF-terminated row. On failure output may be modified and
 * is unusable. Nonnull disjoint storage required; no borrowed data is retained. */
gui_record_result gui_record_decode(gui_record_family family, const char *row,
    size_t length, gui_record *record);
/** Encode only canonical payload bytes, no scene/envelope/TAB/LF/NUL. Same
 * storage/failure rules as encode; errors use UINT_MAX and payload-relative offset.
 * Digest calculation, native provenance and expected-state checking are external. */
gui_record_result gui_record_state_encode(const gui_record_state *state,
    char *buffer, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
