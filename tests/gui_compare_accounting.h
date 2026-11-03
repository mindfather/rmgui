#ifndef GUI_COMPARE_ACCOUNTING_H
#define GUI_COMPARE_ACCOUNTING_H

#include <linux/perf_event.h>
#include <stdint.h>
#include <sys/resource.h>
#include <sys/types.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Internal results; zero means no operation, not a successful observation. */
enum gui_accounting_code {
    GUI_ACCOUNTING_NOT_ATTEMPTED = 0,
    GUI_ACCOUNTING_OK,
    GUI_ACCOUNTING_ARGUMENT,
    GUI_ACCOUNTING_LIFECYCLE,
    GUI_ACCOUNTING_WRONG_PROCESS_THREAD,
    GUI_ACCOUNTING_SYSTEM,
    GUI_ACCOUNTING_SHORT_READ,
    GUI_ACCOUNTING_UNREPRESENTABLE,
    GUI_ACCOUNTING_ORDER,
    GUI_ACCOUNTING_COUNTER_INCONSISTENT,
    GUI_ACCOUNTING_NO_RUNNING_TIME,
    GUI_ACCOUNTING_UNVERIFIED
};

/** Actual syscall errno, or zero for a non-syscall result. */
typedef struct {
    enum gui_accounting_code code;
    int system_errno;
} gui_accounting_error;

/** Frozen P status values; absence is never an observed zero. */
enum gui_accounting_status {
    GUI_ACCOUNTING_UNAVAILABLE = 0,
    GUI_ACCOUNTING_VALID = 1,
    GUI_ACCOUNTING_ERROR = 2,
    GUI_ACCOUNTING_RESET_WRAP = 3,
    GUI_ACCOUNTING_COVERAGE_UNVERIFIED = 4,
    GUI_ACCOUNTING_MULTIPLEXED_ESTIMATE = 5
};

/** Independent event slots, in acquisition and closure order. */
enum gui_accounting_event {
    GUI_ACCOUNTING_CYCLES = 0,
    GUI_ACCOUNTING_INSTRUCTIONS = 1,
    GUI_ACCOUNTING_EVENT_COUNT = 2
};

/**
 * Explicit requested exclusions; no defaults. coverage_id is an externally
 * ACCEPTED matching qualification identity (1..99), or 0 for none. Caller must
 * verify immutable manifest proof for the actual host/kernel, source/settings
 * and new/exited application-thread coverage with these exact attributes.
 * Do not supply an unchecked ID: this module cannot verify external proof,
 * and neither a nonzero ID nor constructor success establishes coverage.
 */
typedef struct {
    unsigned int exclude_kernel;
    unsigned int exclude_hv;
    unsigned int coverage_id;
} gui_accounting_config;

/** Native clock retained even when checked U64 nanosecond conversion fails. */
typedef struct {
    unsigned int attempted, acquired, converted;
    struct timespec native;
    uint64_t ns;
    gui_accounting_error result;
} gui_accounting_clock;

/** RUSAGE_SELF observations; normalized values exist only when converted is 1. */
typedef struct {
    unsigned int attempted, acquired, converted;
    struct rusage native;
    uint64_t user_ns, system_ns, minflt, majflt, nvcsw, nivcsw;
    gui_accounting_error result;
} gui_accounting_usage;

/** An open attempt and its actual outcome, independent of requested attributes. */
typedef struct {
    unsigned int attempted, established;
    gui_accounting_error result;
} gui_accounting_setup;

/**
 * Copied immutable classification identity. storage_identity is borrowed only
 * as an equality token and is never dereferenced. Constructor success/open
 * success does not establish external coverage or hardware admission.
 */
typedef struct {
    uintptr_t storage_identity;
    pid_t pid, main_tid;
    gui_accounting_config config;
    gui_accounting_clock monotonic_resolution;
    struct perf_event_attr attributes[GUI_ACCOUNTING_EVENT_COUNT];
    gui_accounting_setup setup[GUI_ACCOUNTING_EVENT_COUNT];
} gui_accounting_session;

/** Raw read prefix; the tuple exists only after an exact 24-byte successful read. */
typedef struct {
    unsigned int attempted, acquired, converted;
    ssize_t native_return;
    size_t prefix_length;
    unsigned char prefix[24];
    uint64_t count, enabled_ns, running_ns;
    gui_accounting_error result;
} gui_accounting_counter;

/** A value snapshot; classification never reads mutable state or descriptors. */
typedef struct {
    gui_accounting_session session;
    uint64_t ordinal;
    gui_accounting_clock edge, cpu, cpu_read;
    gui_accounting_usage usage;
    gui_accounting_clock usage_read;
    gui_accounting_counter events[GUI_ACCOUNTING_EVENT_COUNT];
    gui_accounting_clock event_read[GUI_ACCOUNTING_EVENT_COUNT];
} gui_accounting_sample;

/** Component usability and the first chronological causal native errno. */
typedef struct {
    enum gui_accounting_status status;
    gui_accounting_error reason;
    int selected_errno;
} gui_accounting_component;

/**
 * Fixed P-facing results. mandatory_eligible requires valid process CPU and
 * rusage. qualification_matches and perf_scope are independent of event
 * usability. No scaled count is calculated. Serialize absent optional raw
 * values as "-", not zero; retain diagnostics through existing bounded L.
 */
typedef struct {
    gui_accounting_component cpu, usage;
    gui_accounting_component events[GUI_ACCOUNTING_EVENT_COUNT];
    unsigned int mandatory_eligible, qualification_matches, perf_scope;
} gui_accounting_interval;

/** One Linux close attempt; descriptor ownership ends even on EINTR/error. */
typedef struct {
    unsigned int attempted;
    int original_fd, native_return;
    gui_accounting_error result;
} gui_accounting_closed_fd;

/** Independent retained close results, including descriptor zero. */
typedef struct {
    gui_accounting_closed_fd events[GUI_ACCOUNTING_EVENT_COUNT];
} gui_accounting_close_result;

/**
 * Caller-owned opaque-by-contract storage. Zero initialize once. Do not copy,
 * mutate, concurrently access, or reinitialize. Keep this address reserved
 * while any sample survives, including after close. No global registry exists.
 */
typedef struct {
    unsigned int lifecycle;
    gui_accounting_session session;
    int fds[GUI_ACCOUNTING_EVENT_COUNT];
    uint64_t ordinal;
} gui_accounting_state;

/** Virgin state initializer, usable in C11 and C++. */
#ifdef __cplusplus
#define GUI_ACCOUNTING_STATE_INIT {}
#else
#define GUI_ACCOUNTING_STATE_INIT {0}
#endif

/**
 * Linux/POSIX, main thread only (actual PID == TID). Call before toolkit
 * construction or ANY application-thread creation; this historical condition
 * is a caller precondition, not a fact established by the main-thread check.
 * state/config/session must be distinct nonnull storage. All owned opens are
 * retained until close, including partial setup. OK means results established,
 * not perf available. Argument/owner/lifecycle rejection performs no fd I/O.
 */
gui_accounting_error gui_accounting_init(gui_accounting_state *state,
    const gui_accounting_config *config, gui_accounting_session *session);

/**
 * Main owner thread/process only; one attempt per native acquisition, no EINTR
 * retry. Independent failures do not stop other observations. OK means the
 * snapshot was populated; inspect component results. Rejection clears sample.
 * sample must not overlap state and is immutable after publication by caller.
 */
gui_accounting_error gui_accounting_take_sample(gui_accounting_state *state,
    gui_accounting_sample *sample);

/**
 * Pure immutable-value classification, legal after close. Inputs must be
 * genuine unmodified snapshots from the same single-use storage lifetime and
 * increasing ordinals. No pointer dereference or native operation occurs.
 * Invalid association returns ORDER and component ERROR; native acquisition
 * failures return OK with explicit component status and retained diagnostics.
 */
gui_accounting_error gui_accounting_classify(const gui_accounting_sample *begin,
    const gui_accounting_sample *end, gui_accounting_interval *interval);

/**
 * Main owner thread/process only. Attempts both owned fds independently once,
 * invalidates each even on error, never retries Linux close (including EINTR).
 * Wrong owner leaves ownership intact. Repeated close is a lifecycle rejection.
 * result must not overlap state; rejection leaves observations not attempted.
 */
gui_accounting_error gui_accounting_close(gui_accounting_state *state,
    gui_accounting_close_result *result);

#ifdef __cplusplus
}
#endif
#endif
