#ifndef RMGUI_GUI_COMPARE_LIFECYCLE_H
#define RMGUI_GUI_COMPARE_LIFECYCLE_H

#include "gui_compare_fixture.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Fixed process cohort and actual native DPR; diagnostic replay adds no primary
 * analysis population. All queries allocate nothing, do no I/O, are reentrant,
 * and leave outputs unchanged on failure. Nonnull outputs require disjoint
 * valid storage. Indices are zero-based; record identities are one-based. */
typedef enum { GUI_LIFECYCLE_ORDINARY, GUI_LIFECYCLE_QUALIFICATION } gui_lifecycle_cohort;
typedef enum { GUI_LIFECYCLE_DPR1=1, GUI_LIFECYCLE_DPR2=2 } gui_lifecycle_dpr;
typedef struct {
    gui_lifecycle_cohort cohort;
    gui_fixture_scene scene;
    gui_lifecycle_dpr dpr;
} gui_lifecycle_spec;

/* Source-intent counts, NOT actual emitted requests, callbacks, frames or
 * enrollment proof. A/F ceilings require real runtime evidence. Cancellation
 * and reserve observations occur only on unexpected failure, never padding. */
typedef struct {
    size_t events, active_events, active_primary, active_routing;
    size_t preparation_events, fault_input_events, native_sizes, epochs;
    size_t seat_actions, modifier_requests, protocol_requests, native_ticks;
    size_t checkpoints, faults, captures, normal_captures;
    size_t conditional_cancellations, conditional_checkpoints;
    size_t cancellation_action_max, cancellation_seat_max, cancellation_request_max;
    size_t event_limit, receipt_limit, frame_limit, checkpoint_limit;
} gui_lifecycle_census;

/* Lifecycle identity is not an extra ten-second epoch. ACTIVE epoch and its
 * offset/ordinal stay in active; epoch_index is the process-local 1..4 ACTIVE
 * epoch, or -1 for lifecycle. Preparation/fault offsets are not retimed ACTIVE
 * schedules: the runner owns their bounded lifecycle clocks. */
typedef enum {
    GUI_LIFECYCLE_ACTIVATION, GUI_LIFECYCLE_ACTIVE,
    GUI_LIFECYCLE_DOCUMENT_PREPARATION, GUI_LIFECYCLE_ANIMATION_PREPARATION,
    GUI_LIFECYCLE_FAULT_INPUT, GUI_LIFECYCLE_OUTWARD, GUI_LIFECYCLE_RETURN
} gui_lifecycle_event_origin;
/* Fixed actual-source mutations, disabled outside their declared case:
 * GLYPH omits W in the sample painter; DROPPED_EDIT drops the targeted key9
 * at native edit application; SKIPPED_REDRAW retains the old controls target
 * while ShiftLeft changes live selection. EARLY_FENCE inserts the real fence
 * before delayed drawing; WRONG_GENERATION substitutes the prior actual
 * generation at the frame-record source. MISSING_INPUT suppresses controller Home
 * key-down request, never a recorded A row, and never backfills its evidence.
 * HALF_DENSITY rasterizes at half native density into the unchanged target;
 * STALE_SIZE retains old allocation/viewport until repair from actual size.
 * ALPHA reverses panes6/0 overlapping body contributions without changing
 * observed order; SHADOW omits pane0's shadow painter; DAMAGE damages only new
 * drag bounds. MARKER_AA disables all marker edge AA without ticks/reset.
 * NONE has no mutation. */
typedef enum {
    GUI_LIFECYCLE_FAULT_NONE, GUI_LIFECYCLE_GLYPH, GUI_LIFECYCLE_DROPPED_EDIT,
    GUI_LIFECYCLE_SKIPPED_REDRAW, GUI_LIFECYCLE_EARLY_FENCE,
    GUI_LIFECYCLE_WRONG_GENERATION, GUI_LIFECYCLE_MISSING_INPUT,
    GUI_LIFECYCLE_HALF_DENSITY, GUI_LIFECYCLE_STALE_SIZE,
    GUI_LIFECYCLE_ALPHA, GUI_LIFECYCLE_SHADOW, GUI_LIFECYCLE_DAMAGE,
    GUI_LIFECYCLE_MARKER_AA
} gui_lifecycle_fault;
/* Native size intent uses kind08 and the runner's real top-level resize path,
 * never a pointer action. native_width/native_height are UNSCALED LOGICAL client
 * size requests: outward1280x820 at either DPR, not the actual physical frame
 * target (2560x1640 at DPR2). Other kind codes match E's frozen01..07 grammar.
 * active holds input intent only; lifecycle inputs are routing-only with
 * index/primary_ordinal SIZE_MAX. Native-size rows have no active input. */
typedef struct {
    size_t event_id;
    gui_lifecycle_event_origin origin;
    int epoch_index;
    unsigned kind_code;
    gui_lifecycle_fault fault;
    gui_fixture_event active;
    int native_width, native_height;
} gui_lifecycle_event;

/* Full observation identities; no expected text/focus/bounds/pose is exposed.
 * event_id identifies the actual semantic stimulus/predecessor, not a promise
 * of callback or frame. before_event_id is the next input boundary (0=end).
 * APPLIED observes semantic commit before the next mutation, possibly before
 * transaction/modifier cleanup. LIVE is post-cleanup; FRAME observes the actual
 * immutable completed visible snapshot. RECOVERY is not implicit GPU completion. */
typedef enum {
    GUI_LIFECYCLE_BASELINE, GUI_LIFECYCLE_APPLIED, GUI_LIFECYCLE_LIVE,
    GUI_LIFECYCLE_FRAME, GUI_LIFECYCLE_NATIVE_FRAME,
    GUI_LIFECYCLE_FAULT_SNAPSHOT, GUI_LIFECYCLE_RECOVERY,
    GUI_LIFECYCLE_CLEANUP, GUI_LIFECYCLE_FAILURE
} gui_lifecycle_trigger;
typedef struct {
    size_t checkpoint_id, event_id, before_event_id;
    int epoch_index;
    gui_fixture_epoch epoch;
    unsigned reason;
    gui_lifecycle_trigger trigger;
    gui_lifecycle_fault fault;
} gui_lifecycle_checkpoint;

/* Qualification-local ordered capture identities. Exactly one arm boundary:
 * before construction/first render for INITIAL, before the named event's
 * mutation, or after arm_after_checkpoint (paint-only/repaired outward frame).
 * C1 is the idle baseline after genuine activation; sharing a construction
 * capture is valid only when C1 describes that frame's ACTUAL immutable
 * snapshot. Never attach newer pointer/focus/cleanup state to an older frame,
 * force a bookkeeping redraw, add a checkpoint, or substitute another capture
 * to obtain sharing. Unfulfilled frame/snapshot association fails qualification.
 * Rendering/readback/completion may finish after later live mutation, never
 * after target reuse or by relabeling another frame. No new input IDs. */
typedef enum {
    GUI_LIFECYCLE_CAPTURE_INITIAL, GUI_LIFECYCLE_CAPTURE_SELECTED123,
    GUI_LIFECYCLE_CAPTURE_NOTE09, GUI_LIFECYCLE_CAPTURE_OUTWARD,
    GUI_LIFECYCLE_CAPTURE_OFFSET1500, GUI_LIFECYCLE_CAPTURE_RAISED0,
    GUI_LIFECYCLE_CAPTURE_DRAG_APEX, GUI_LIFECYCLE_CAPTURE_RESIZE_APEX,
    GUI_LIFECYCLE_CAPTURE_STEP600, GUI_LIFECYCLE_CAPTURE_FAULT
} gui_lifecycle_capture_label;
typedef struct {
    size_t capture_id, checkpoint_id, arm_before_event_id, arm_after_checkpoint;
    int arm_before_construction;
    gui_lifecycle_capture_label label;
    gui_lifecycle_fault fault;
} gui_lifecycle_capture;

/* timeout_ns is the case's maximum DURATION through recovery, not an absolute
 * CLOCK_MONOTONIC deadline. Derive the absolute deadline ONCE from the actual
 * first source case operation (first input, or paint enable for paint-only).
 * STALE_SIZE uses the existing outward operation start/deadline unchanged;
 * neither fault observation, disable nor recovery restarts that clock.
 * Fault and recovery snapshots remain separate; only stale-size recovery and
 * the ordinary outward observation share one actual reason03 snapshot.
 * Request indices are zero-based within the targeted action; SIZE_MAX means no
 * controller suppression. The nominal request stays in the source census;
 * retain actual suppression. first/last_event_id bound the case's genuine
 * inputs (0 for paint-only); mutation_event_id targets the faulted stimulus.
 * All operations and both observations remain inside that original window. */
typedef struct {
    gui_lifecycle_fault fault;
    size_t after_checkpoint, fault_checkpoint, recovery_checkpoint;
    size_t first_event_id, last_event_id, mutation_event_id;
    size_t suppress_action_index, suppress_request_index;
    uint64_t timeout_ns;
    int shares_outward_deadline, recovery_requires_frame;
} gui_lifecycle_fault_case;
/* Fixed lifecycle obligations, not an instruction interpreter. ENABLE precedes
 * mutation_event's request/application or the faulted paint when event_id=0;
 * OBSERVE precedes disable; DISABLE follows the fault snapshot and precedes
 * subsequent input/repaired paint; RECOVER observes actual subsequent receipt,
 * application and cleanup. Missing-input recovery need not produce a frame. */
typedef enum {
    GUI_LIFECYCLE_FAULT_ENABLE, GUI_LIFECYCLE_FAULT_OBSERVE,
    GUI_LIFECYCLE_FAULT_DISABLE, GUI_LIFECYCLE_FAULT_RECOVER
} gui_lifecycle_fault_stage;
typedef struct {
    gui_lifecycle_fault_stage stage;
    gui_lifecycle_fault fault;
    size_t event_id, after_checkpoint, checkpoint_id;
} gui_lifecycle_fault_boundary;

/* Real driver's persistent ledger only. key_bits uses gui_fixture_key bit
 * positions. Only source-reachable pending button or key transaction states
 * are accepted; at most Shift plus one key. Never infer holds from a trace or
 * manufacture orphan releases. Nonempty cancellation emits kind14 at scheduled
 * event count N+1, never reusing a planned ID. Preserve all original1..N rows;
 * mark unperformed work failed/unposted. stopped_event_id is context0..N, not
 * an identity allocator. Empty ledger returns event_id0 and zero actions: no
 * cancellation E or ceremonial native cleanup is emitted. */
typedef struct { unsigned key_bits; int left_button, depressed_shift; } gui_lifecycle_ledger;
typedef struct {
    size_t event_id, action_count, seat_actions, protocol_requests;
    unsigned kind_code;
    gui_fixture_action actions[3];
} gui_lifecycle_cancellation;

/* Reject null spec/output with ARGUMENT; unknown fixed values/index with RANGE.
 * ACTIVE expansion and its original epoch-local primary ordinals are delegated
 * unchanged. Native-size rows have zero seat actions. */
gui_fixture_status gui_lifecycle_counts(const gui_lifecycle_spec *spec,
    gui_lifecycle_census *out);
gui_fixture_status gui_lifecycle_event_at(const gui_lifecycle_spec *spec,
    size_t index, gui_lifecycle_event *out);
gui_fixture_status gui_lifecycle_action_count(const gui_lifecycle_spec *spec,
    size_t event_index, size_t *out);
gui_fixture_status gui_lifecycle_action_at(const gui_lifecycle_spec *spec,
    size_t event_index, size_t action_index, gui_fixture_action *out);
gui_fixture_status gui_lifecycle_checkpoint_at(const gui_lifecycle_spec *spec,
    size_t index, gui_lifecycle_checkpoint *out);
gui_fixture_status gui_lifecycle_capture_at(const gui_lifecycle_spec *spec,
    size_t index, gui_lifecycle_capture *out);
gui_fixture_status gui_lifecycle_fault_at(const gui_lifecycle_spec *spec,
    size_t index, gui_lifecycle_fault_case *out);
gui_fixture_status gui_lifecycle_fault_stage_at(const gui_lifecycle_spec *spec,
    gui_lifecycle_fault fault, gui_lifecycle_fault_stage stage,
    gui_lifecycle_fault_boundary *out);
/* Conditional rows never replace a scheduled snapshot. Reserve index0 is
 * reason05 failure; index1 reason06 cleanup. stopped_event_id is actual context
 * 0..N. cancellation_event_id must be0 (no cancellation E, anchor stopped ID)
 * or N+1 (real emitted cancellation, anchor that ID); never invent N+1 for an
 * empty ledger. Invalid anchors fail without modifying output. */
gui_fixture_status gui_lifecycle_reserve_at(const gui_lifecycle_spec *spec,
    size_t index, size_t stopped_event_id, size_t cancellation_event_id,
    gui_lifecycle_checkpoint *out);
gui_fixture_status gui_lifecycle_cancel(const gui_lifecycle_spec *spec,
    size_t stopped_event_id, const gui_lifecycle_ledger *ledger,
    gui_lifecycle_cancellation *out);

#ifdef __cplusplus
}
#endif
#endif
