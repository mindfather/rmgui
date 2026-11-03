#ifndef RMGUI_GUI_COMPARE_TICK_H
#define RMGUI_GUI_COMPARE_TICK_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Fixed dense-animation stimulus count and real epoch duration; no rate mode. */
enum { GUI_TICK_COUNT=600 };
#define GUI_TICK_EPOCH_NS UINT64_C(10000000000)

/* Operation result; system_error is an observed errno/pthread return, or zero. */
typedef enum {
    GUI_TICK_OK, GUI_TICK_ARGUMENT, GUI_TICK_BUSY, GUI_TICK_SYSTEM,
    GUI_TICK_TIMEOUT, GUI_TICK_SELF_JOIN, GUI_TICK_EXPIRED, GUI_TICK_CANCELLED,
    GUI_TICK_CLOCK_ORDER, GUI_TICK_NATIVE, GUI_TICK_MISSING_TIME,
    GUI_TICK_IDENTITY
} gui_tick_code;

/* A source failure and its actual native error, independently of commitment. */
typedef struct { gui_tick_code code; int system_error; } gui_tick_error;

/* IN_FLIGHT means commitment is UNKNOWN: the consumer may already have run.
 * POSTED includes committed but ineligible timing/error results. Other terminal
 * states assert no commitment. PENDING/IN_FLIGHT are not unposted conclusions. */
typedef enum {
    GUI_TICK_PENDING, GUI_TICK_IN_FLIGHT, GUI_TICK_POSTED,
    GUI_TICK_DEADLINE, GUI_TICK_STOPPED, GUI_TICK_FAILED
} gui_tick_status;

/* Natural outcome, independent of thread reaping and native queue consumption. */
typedef enum {
    GUI_TICK_RUNNING, GUI_TICK_COMPLETE, GUI_TICK_PRODUCTION_STOPPED,
    GUI_TICK_PRODUCTION_FAILED
} gui_tick_outcome;

/* Source-only evidence. IDs are local 1..600, NOT lifecycle process event IDs.
 * primary_ordinal is the immutable fixture ordinal. committed is -1 (unknown)
 * while PENDING/IN_FLIGHT, 0 for terminal no commitment, 1 for POSTED. A present
 * but invalid clock is retained verbatim; only time_valid permits post_ns use. */
typedef struct {
    unsigned tick_id;
    size_t primary_ordinal;
    uint64_t scheduled_ns, post_ns;
    gui_tick_status status;
    int committed, time_present, time_valid;
    gui_tick_error error, native_error, bracket_error;
} gui_tick_record;

/* Callback result: commitment, time presence/value and error are independent.
 * A committed event is never retried, even when time is absent or unusable. */
typedef struct {
    int committed, time_present;
    uint64_t post_ns;
    gui_tick_error error;
} gui_tick_post_result;

/* Adapter prepares the actual payload, then reads/checks CLOCK_MONOTONIC
 * IMMEDIATELY BEFORE the actual posting operation: Qt QCoreApplication::postEvent
 * pre-call; GLFW application inbox entry BEFORE internal mutex/append. Generic
 * callback entry, scheduled time, publication and receipt are NOT substitutes.
 * Cutoff gates admission (post_ns < cutoff_ns), not opaque-call commitment time.
 * Return true commitment even after later stop/wake/clock/report failure. Never
 * wait for GUI/frame/GPU progress or capacity; queue holds all 600 outstanding.
 * The callback runs on the observed source TID, outside the source mutex. Source
 * brackets cannot prove opaque native insertion or normal toolkit dispatch. */
typedef gui_tick_post_result (*gui_tick_native_post)(void *context,
    unsigned tick_id, uint64_t cutoff_ns);

/* Consistent source-only copy. Timestamp/identity presence is explicit; zero
 * is a valid clock reading, never an unavailable-value sentinel. Normal callers
 * observe COMPLETE after the full real epoch BEFORE stop-and-join for reaping. */
typedef struct {
    gui_tick_record records[GUI_TICK_COUNT];
    uint64_t epoch_start_ns, cutoff_ns;
    int64_t producer_tid;
    int identity_present, stop_requested;
    gui_tick_outcome outcome;
    gui_tick_error error;
    /* Nonzero resources remain owned; cleanup errors index attr,cond,mutex. */
    unsigned retained_resources;
    int cleanup_errors[3];
} gui_tick_snapshot;

/* Immovable caller-owned storage; fields are private, never read/write/copy
 * while live. Zero-initialize before first start. start/join/close are externally
 * serialized; close additionally requires quiesced snapshots/callbacks. Storage,
 * context, native receiver and queue owner survive EVERY failed/timed-out join.
 * Failed start also needs close: retained partial resources forbid reuse. */
typedef struct gui_tick_source {
    pthread_mutex_t mutex;
    pthread_cond_t changed;
    pthread_condattr_t attributes;
    pthread_t thread;
    gui_tick_snapshot state;
    gui_tick_native_post post;
    void *context;
    unsigned resources;
    int thread_created, joined, startup_ready;
    /* Atomic error latch; nonzero forbids snapshots and resource release. */
    int worker_transport_error;
    /* Worker-only completion until native reaping transfers read ownership. */
    gui_tick_record worker_completion;
    int worker_completion_present;
    int cleanup_errors[3];
} gui_tick_source;

/* Initialize all 600 fixture schedules and start exactly one source pthread.
 * Require unused/fully closed zero-initialized storage and disjoint out pointer;
 * callback/context/native queue/application step-zero state and inherited
 * accounting MUST be initialized BEFORE entry. Genuine Animate arms but does
 * not start/reset the step. Preserve the caller's actual epoch origin. Ordinary
 * cutoff is checked epoch_start+GUI_TICK_EPOCH_NS; supplied absolute cutoff also
 * supports failure fixtures, never a posting grace. No allocator or GUI thread.
 * On accepted storage, *out is set BEFORE thread creation, including failure;
 * partial initialization errors retain exact ownership until successful close.
 * Thread handle, context and out publication precede any possible callback. */
gui_tick_error gui_tick_start(gui_tick_source *storage, uint64_t epoch_start_ns,
    uint64_t cutoff_ns, gui_tick_native_post post, void *context,
    gui_tick_source **out);

/* Deadline-bounded CLOCK_MONOTONIC lock and consistent copy; output unchanged
 * on any error, including an unreconciled worker transport failure. Reaping and
 * bounded reconciliation permit snapshots of retained failed-source evidence.
 * No permission to tear down follows from a failed snapshot. Valid after failed
 * start and before close; concurrent join is permitted. */
gui_tick_error gui_tick_snapshot_read(gui_tick_source *source,
    gui_tick_snapshot *out, uint64_t absolute_deadline_ns);

/* Request stop and reap using ONE absolute CLOCK_MONOTONIC deadline for mutex
 * acquisition and pthread_clockjoin_np. Lock timeout requests no stop; self-join
 * requests no stop. Idempotent after reaping/reconciliation; natural COMPLETE
 * is not rewritten except on source transport failure. A worker transport error
 * is reported after reaping and bounded reconciliation of any completed callback;
 * unavailable mutex ownership retains the error/evidence for a bounded retry.
 * Success proves ONLY reaping, not 600 posts or GUI consumption. Timeout/system
 * failure retains ownership; never detach/cancel/free live context. Linux/glibc
 * bounded native operations, not a portable pthread emulation. */
gui_tick_error gui_tick_join(gui_tick_source *source, uint64_t absolute_deadline_ns);

/* Release only after reaping or proof no thread was created, with all callers
 * quiescent. BUSY changes nothing. Each failed destruction retains that resource
 * and its error for retry; unreconciled worker evidence forbids release. Only OK
 * permits reuse. Does not destroy native queue, receiver or context, whose
 * outstanding events remain caller-owned. */
gui_tick_error gui_tick_close(gui_tick_source *source);

#ifdef __cplusplus
}
#endif
#endif
