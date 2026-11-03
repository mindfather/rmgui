#ifndef RMGUI_GUI_COMPARE_STATS_H
#define RMGUI_GUI_COMPARE_STATS_H

#include <stddef.h>
#include <stdint.h>

/* Fixed complete-block analysis dimensions; no partial matrix is admitted. */
enum {
    GUI_COMPARE_STATS_CELLS=14, /* Seven epochs, each in DPR 1 then DPR 2 order. */
    GUI_COMPARE_STATS_BLOCKS=12, /* Whole matched inferential units. */
    GUI_COMPARE_STATS_LIBRARIES=3, /* RMGui, Qt Quick, Dear ImGui. */
    GUI_COMPARE_STATS_COMPARATORS=2, /* Qt Quick then Dear ImGui. */
    GUI_COMPARE_STATS_RESAMPLES=100000, /* Shared whole-block bootstrap draws. */
    GUI_COMPARE_STATS_UCB_RANK=95000 /* One-based nearest-rank upper bound. */
};

/* Frozen primary observations per ACTIVE epoch/block, shared with the input
 * compiler. These do not count mandatory routing-only transactions. */
enum {
    GUI_COMPARE_PRIMARY_CONTROLS_HOVER=110,
    GUI_COMPARE_PRIMARY_CONTROLS_EDIT=200,
    GUI_COMPARE_PRIMARY_DOCUMENT_SCROLL=100,
    GUI_COMPARE_PRIMARY_DENSE_HOVER=20,
    GUI_COMPARE_PRIMARY_DENSE_DRAG=200,
    GUI_COMPARE_PRIMARY_DENSE_RESIZE=200,
    GUI_COMPARE_PRIMARY_DENSE_ANIMATION=600
};

/* Maximum admitted latency in nanoseconds, inclusive; zero samples are legal. */
#define GUI_COMPARE_STATS_DEADLINE_NS UINT64_C(2000000000)

/* Frozen SplitMix64 initial state, with unsigned 64-bit wraparound. */
#define GUI_COMPARE_STATS_SEED UINT64_C(0x524d475549313234)

/* Ordered cell identifiers. Every population carries its array-position tag. */
typedef enum {
    GUI_COMPARE_CONTROLS_HOVER_DPR1, /* 110 predeclared primary IDs. */
    GUI_COMPARE_CONTROLS_HOVER_DPR2, /* 110 predeclared primary IDs. */
    GUI_COMPARE_CONTROLS_EDIT_DPR1, /* 200 primary IDs, not routing-only IDs. */
    GUI_COMPARE_CONTROLS_EDIT_DPR2, /* 200 primary IDs, not routing-only IDs. */
    GUI_COMPARE_DOCUMENT_SCROLL_DPR1, /* 100 primary IDs. */
    GUI_COMPARE_DOCUMENT_SCROLL_DPR2, /* 100 primary IDs. */
    GUI_COMPARE_DENSE_HOVER_DPR1, /* 20 predeclared raise-press primary IDs. */
    GUI_COMPARE_DENSE_HOVER_DPR2, /* 20 predeclared raise-press primary IDs. */
    GUI_COMPARE_DENSE_DRAG_DPR1, /* 200 predeclared held-move primary IDs. */
    GUI_COMPARE_DENSE_DRAG_DPR2, /* 200 predeclared held-move primary IDs. */
    GUI_COMPARE_DENSE_RESIZE_DPR1, /* 200 predeclared held-move primary IDs. */
    GUI_COMPARE_DENSE_RESIZE_DPR2, /* 200 predeclared held-move primary IDs. */
    GUI_COMPARE_DENSE_ANIMATION_DPR1, /* 600 primary IDs; native-tick origin. */
    GUI_COMPARE_DENSE_ANIMATION_DPR2 /* 600 primary IDs; native-tick origin. */
} gui_compare_stats_cell;

/* Fixed library indices; comparator result index is library index minus one. */
typedef enum {
    GUI_COMPARE_RMGUI, /* Numerator library. */
    GUI_COMPARE_QT, /* Denominator library, target 11/10. */
    GUI_COMPARE_IMGUI /* Denominator library, target 9/10. */
} gui_compare_stats_library;

/* One immutable reconciled primary observation, in integer nanoseconds.
 * The caller maps independently validated predeclared primary trace IDs to
 * ordinals 0..expected_count-1 within each cell/block, without dynamic selection.
 * All scheduled inputs, including no-ops, remain mandatory upstream; only the
 * fixed primary census enters this matrix. All three libraries must contain
 * every ordinal exactly once, in any order. This type proves neither genuine
 * input nor semantic, visual, rendering, clock or completion eligibility. */
typedef struct {
    uint32_t event_id;
    uint64_t elapsed_ns;
} gui_compare_stats_sample;

/* One complete tagged population. samples points to count readable immutable
 * samples for the call. Tags must equal its enclosing array indices; block is
 * zero-based. A missing population, ID or block is an error, not an exclusion. */
typedef struct {
    gui_compare_stats_cell cell;
    size_t block;
    gui_compare_stats_library library;
    const gui_compare_stats_sample *samples;
    size_t count;
} gui_compare_stats_population;

/* Full immutable matrix indexed [cell][block][library]. No successful-ID
 * intersection, replacement blocks or renormalized incomplete matrix exists. */
typedef struct {
    gui_compare_stats_population populations[GUI_COMPARE_STATS_CELLS]
        [GUI_COMPARE_STATS_BLOCKS][GUI_COMPARE_STATS_LIBRARIES];
} gui_compare_stats_input;

/* Exact non-reduced ratio of twice-medians; denominator is strictly positive.
 * Twice-medians retain half-nanosecond even-population medians without rounding. */
typedef struct {
    uint64_t numerator;
    uint64_t denominator;
} gui_compare_stats_ratio;

/* Point ratio from all 12 pooled blocks and pointwise approximate 95% UCB.
 * target_met tests the UCB, inclusively, by exact integer cross products. */
typedef struct {
    gui_compare_stats_ratio point;
    gui_compare_stats_ratio upper;
    int target_met;
} gui_compare_stats_component;

/* Statistical results only. all_targets_met is the conjunction of all 28
 * components, NOT an approved UI/performance claim. The caller must separately
 * establish every upstream eligibility requirement. Bounds assume 12-block
 * exchangeability/stability, are approximate and pointwise, not simultaneous;
 * a degenerate bootstrap distribution does not establish negligible uncertainty. */
typedef struct {
    gui_compare_stats_component cells[GUI_COMPARE_STATS_CELLS]
        [GUI_COMPARE_STATS_COMPARATORS];
    int all_targets_met;
} gui_compare_stats_result;

/* Failure categories. Any failure leaves the result unchanged; workspace
 * contents are unspecified on success or failure and may be reused. */
typedef enum {
    GUI_COMPARE_STATS_OK, /* Complete calculation; targets may still fail. */
    GUI_COMPARE_STATS_ARGUMENT, /* Null argument or population sample pointer. */
    GUI_COMPARE_STATS_WORKSPACE, /* Insufficient size or incorrect alignment. */
    GUI_COMPARE_STATS_POPULATION, /* Cell, block or library tag mismatch. */
    GUI_COMPARE_STATS_COUNT, /* Wrong exact population count, including zero. */
    GUI_COMPARE_STATS_EVENT_ID, /* Duplicate, missing or out-of-range ordinal. */
    GUI_COMPARE_STATS_DEADLINE, /* Sample exceeds the inclusive 2-second cap. */
    GUI_COMPARE_STATS_DENOMINATOR, /* Zero point or resampled comparator median. */
    GUI_COMPARE_STATS_OVERFLOW /* Integer bounds cannot be maintained. */
} gui_compare_stats_status;

/* Return the exact per-block primary census, or zero for an invalid cell. */
size_t gui_compare_stats_expected_count(gui_compare_stats_cell cell);

/* Required workspace bytes and alignment. One malloc(size) is sufficient;
 * allocation and lifetime belong to the caller. No hidden allocations or I/O. */
size_t gui_compare_stats_workspace_size(void);

/* Return workspace alignment in bytes, suitable for checking external arenas. */
size_t gui_compare_stats_workspace_alignment(void);

/* Validate the entire fixed census, preserve all input arrays, then compute
 * all point estimates and exactly 100000 shared 12-block bootstrap resamples.
 * Ratios use exact checked integer bounds and nearest rank 95000, not means of
 * block ratios. Nonzero comparator medians are required in every resample.
 * input/result/workspace and sample storage must be disjoint; pointers must
 * designate valid objects for their stated extents. Separate workspaces permit
 * concurrent calls; there is no mutable global state. Output commits only on
 * success. A target miss is a successful analysis, not an input error. */
gui_compare_stats_status gui_compare_stats_analyze(
    const gui_compare_stats_input *input, void *workspace, size_t workspace_size,
    gui_compare_stats_result *result);

#endif
