#ifndef RMGUI_GUI_COMPARE_FENCE_H
#define RMGUI_GUI_COMPARE_FENCE_H

#include <EGL/egl.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Exactly 32 retained submissions, including terminal results not yet taken.
 * Refusals never consume slots: the caller MUST retain their returned result.
 * No per-frame allocation except the native EGL sync; no context is created. */
enum { GUI_FENCE_CAPACITY=32 };

/* Live observer; layout below exists only for fixed caller-owned storage. */
typedef struct gui_fence_observer gui_fence_observer;

/* Call/failure reason, independent of the frame's terminal status. */
typedef enum {
    GUI_FENCE_OK, GUI_FENCE_ARGUMENT, GUI_FENCE_UNAVAILABLE, GUI_FENCE_EMPTY,
    GUI_FENCE_STOPPED, GUI_FENCE_FULL, GUI_FENCE_CONTEXT, GUI_FENCE_THREAD,
    GUI_FENCE_LIFETIME, GUI_FENCE_EGL, GUI_FENCE_GL, GUI_FENCE_SYSTEM,
    GUI_FENCE_JOIN_TIMEOUT, GUI_FENCE_SELF_JOIN, GUI_FENCE_BUSY,
    GUI_FENCE_ORDER, GUI_FENCE_EXPIRED
} gui_fence_code;

/* Native errors are EGL_SUCCESS/GL_NO_ERROR/0 unless actually observed.
 * system_error is a pthread return code or errno from clock_gettime. */
typedef struct {
    gui_fence_code code;
    EGLint egl_error;
    unsigned gl_error;
    int system_error;
} gui_fence_error;

/* Frame status values match the measurement contract's F.status subset. */
typedef enum {
    GUI_FENCE_PENDING=1, GUI_FENCE_COMPLETED=2, GUI_FENCE_DEADLINE=3,
    GUI_FENCE_FAILED=4, GUI_FENCE_CAPACITY_FAILED=5, GUI_FENCE_UNFINISHED=6
} gui_fence_status;

/* Actual adapter boundary, not an alternative fence placement. Qt uses a
 * DirectConnection at afterFrameEnd; GLFW uses after ordinary swap return. */
typedef enum { GUI_FENCE_QT_FRAME_END, GUI_FENCE_GLFW_SWAP_RETURN } gui_fence_boundary;

/* Presence flags: zero clock readings are valid, never missing sentinels. */
enum {
    GUI_FENCE_SYNC_TIME=1u<<0, GUI_FENCE_RECORD_TIME=1u<<1,
    GUI_FENCE_PRESENT_CALL_TIME=1u<<2, GUI_FENCE_PRESENT_RETURN_TIME=1u<<3,
    GUI_FENCE_PRESENT_QUEUE_TIME=1u<<4, GUI_FENCE_INSERT_TIME=1u<<5,
    GUI_FENCE_WAIT_BEGIN_TIME=1u<<6, GUI_FENCE_UNSIGNALED_TIME=1u<<7,
    GUI_FENCE_COMPLETE_TIME=1u<<8, GUI_FENCE_WAIT_RETURN_TIME=1u<<9
};

/* Immutable actual frame snapshot, copied on submission. All times are absolute
 * CLOCK_MONOTONIC nanoseconds. deadline_ns is supplied from the ORIGINAL post
 * (normally post_ns+2s), never restarted at insertion. Frame IDs increase
 * strictly, including refusals. The caller owns reconciliation/serialization.
 * Qt latches at afterSynchronizing and reuses that latch on render-only frames;
 * record_end_ns is afterRendering. GLFW records actual consumed generation and
 * swap boundaries. This helper cannot establish those source boundaries,
 * toolkit lifetime notifications, semantic correctness or hardware rendering.
 * Required sync/record clocks and GLFW swap clocks must be present and ordered.
 * Optional present_queue_ns stays distinct; Qt swap clocks must be absent. */
typedef struct {
    uint32_t frame_id, generation, frontier, width, height, dpr256;
    uint64_t state_digest, post_ns, deadline_ns;
    uint64_t sync_ns, record_end_ns, present_call_ns, present_return_ns;
    uint64_t present_queue_ns;
    unsigned times;
    gui_fence_boundary boundary;
} gui_fence_frame;

/* One retained observation/refusal. frame is never relabeled after submission.
 * context_matches records actual source queries AND TID/token verification.
 * wait_return is the latest actual EGL return (zero before any wait).
 * WAIT_RETURN_TIME qualifies wait_return_ns, not the native return token, and
 * is absent if the latest return clock read failed. complete_ns may be present
 * on a late (DEADLINE) return.
 * Destruction error is separate, and turns success into FAILED without erasing
 * actual timestamps, native errors or terminal deadline/shutdown statuses.
 * Missing times stay absent.
 * On failed destruction, destroy_failed_sync identifies the unresolved native
 * resource; taking this result transfers its recovery obligation to the caller.
 * The helper attempts destruction exactly once, never retries a dubious handle. */
typedef struct {
    gui_fence_frame frame;
    gui_fence_status status;
    gui_fence_error error;
    int context_matches;
    unsigned times;
    uint64_t fence_ns, wait_begin_ns, last_unsignaled_ns, complete_ns;
    uint64_t wait_return_ns;
    EGLint wait_return, destroy_error;
    EGLSync destroy_failed_sync;
} gui_fence_result;

/* Observed fixed capability identities. observer_tid is absent (zero) until
 * thread entry; query again before recording metadata or after taking a result.
 * lifetime_token is caller-assigned, nonzero and never reused for another native
 * lifetime, even at an identical context address. observer_context_free is an
 * actual entry query, not a request. config_id is queried from the context. */
typedef struct {
    EGLDisplay display;
    EGLContext context;
    uint64_t lifetime_token;
    int64_t producer_tid, observer_tid;
    EGLint config_id;
    int observer_context_free;
} gui_fence_identity;

/* Optional wake only, called once per terminal queued result, after timestamping
 * and outside queue locks, on the context-free observer thread. It must return
 * promptly, never render/make current, and keep data alive through join. It may
 * take results or request stop; joining itself is explicitly refused. */
typedef void (*gui_fence_notify)(void *data);

/* Reserved slot representation. Callers must never access these fields. */
typedef struct {
    gui_fence_result result;
    EGLSync sync;
    int terminal;
} gui_fence_slot;

/* Caller-owned, immovable, disjoint storage. Fields are implementation-private;
 * never access/copy them while live. Storage, initialized shared EGLDisplay and
 * callback data outlive join, result collection and close, including timed-out
 * join. The declared type permits fixed storage without byte-arena aliasing. */
struct gui_fence_observer {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    pthread_t thread;
    gui_fence_identity identity;
    gui_fence_notify notify;
    void *notify_data;
    gui_fence_slot slots[GUI_FENCE_CAPACITY];
    size_t head, count;
    uint32_t last_frame;
    int stopping, joined;
    gui_fence_error invalid;
};

/* Fixed storage alias, used only for start and its lifetime contract above. */
typedef gui_fence_observer gui_fence_storage;

/* Establish EGL >=1.5 / GLES >=3 capability from actual current producer state
 * and start exactly one thread. No hardware qualification is implied. Require
 * a clean producer GL error state; observed GL errors are retained, not cleared
 * as a fallback. On failure no thread/storage resources remain owned. start,
 * join and close are externally serialized; never start over live storage. */
gui_fence_error gui_fence_start(gui_fence_storage *storage, uint64_t lifetime_token,
    gui_fence_notify notify, void *data, gui_fence_observer **out);

/* Query identity under the queue lock. All APIs except start/close require a
 * live observer. Other operations may run concurrently except join/close. */
gui_fence_identity gui_fence_get_identity(gui_fence_observer *observer);

/* At the correct actual producer boundary, verify frozen current display,
 * context, native TID and caller lifetime token; insert EGL_SYNC_FENCE, stamp its
 * actual return and glFlush on that same context BEFORE publication. Never
 * waits for capacity. OK returns a PENDING copy; take returns the terminal copy.
 * Every other return fills an explicit caller-retained refusal, except null
 * arguments. Context/TID/token mismatch permanently invalidates capability;
 * no fallback/automatic rebind. Frames already beyond deadline create no sync.
 * Submission is producer-only; invalid callers are refused, not relabeled. */
gui_fence_code gui_fence_submit(gui_fence_observer *observer,
    const gui_fence_frame *frame, uint64_t lifetime_token, gui_fence_result *out);

/* Take the oldest retained terminal submission and release exactly one slot.
 * EMPTY leaves out unchanged, including when that oldest result is pending.
 * Valid after join and before close; callback may also take results. */
gui_fence_code gui_fence_take(gui_fence_observer *observer, gui_fence_result *out);

/* Source lifecycle hook MUST call before actual context destruction/replacement.
 * Notification permanently invalidates the frozen capability. Pending records
 * become explicit failures. The helper does not observe toolkit object
 * destruction itself. Shared display remains initialized until close. */
void gui_fence_invalidate(gui_fence_observer *observer);

/* Wake/cancel pending work; unfinished records remain collectible. A real
 * successful in-flight wait is retained, never manufactured by shutdown. */
void gui_fence_request_stop(gui_fence_observer *observer);

/* Request stop and join with one absolute CLOCK_MONOTONIC deadline, using
 * pthread_mutex_clocklock then pthread_clockjoin_np. SELF_JOIN requests no stop.
 * TIMEOUT/SYSTEM retains unreaped-thread/storage/display/callback ownership;
 * retry join, never free/cancel them. If the queue lock times out, stop has not
 * yet been requested. Native EGL calls/callback scheduling can exceed the wait
 * quantum; this bounds the caller's wait, not driver/thread exit. Successful
 * join is idempotent. Linux/glibc, not a portable pthread emulation. */
gui_fence_error gui_fence_join(gui_fence_observer *observer, uint64_t deadline_ns);

/* Release synchronization resources only after successful join, taking ALL
 * retained results and quiescing all other API calls. BUSY changes nothing.
 * On OK storage may be reused. */
gui_fence_code gui_fence_close(gui_fence_observer *observer);

#ifdef __cplusplus
}
#endif
#endif
