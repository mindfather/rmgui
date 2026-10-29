#ifndef RMGUI_NATIVE_EFFECTS_H
#define RMGUI_NATIVE_EFFECTS_H
#include "native_frame.h"

/* Object-owned family substate: fields, blur, scheduler. */
void **rmgui__native_effect_state(rmgui_native_t *, unsigned part);
rmgui_native_result_t rmgui__native_effects_state_create(rmgui_native_t *);
void rmgui__native_effects_state_release(rmgui_native_t *);
void rmgui__native_effects_frame_begin(rmgui_native_t *);
rmgui_native_result_t rmgui__native_effect_target(rmgui__native_context_t *, int, int,
    rmgui__gpu_slot_id *);
void rmgui__native_effect_target_release(rmgui__native_context_t *, rmgui__gpu_slot_id);
/* Prepare an ordered read of the current scope attachment and its original
 * source ROI. Flushes preceding runs and records counting root dependencies;
 * schedules no copy and transfers no ownership. On success the caller must
 * immediately schedule the read into a distinct target before any further
 * scope writes, keeping the borrowed attachment live through scheduling. */
rmgui_native_result_t rmgui__native_effect_read(rmgui__native_context_t *,
    rmgui_rect_t);
rmgui_native_result_t rmgui__native_effect_snapshot(rmgui__native_context_t *,
    rmgui_rect_t, rmgui__gpu_slot_id *);
rmgui_native_result_t rmgui__native_scope_flush(rmgui__native_context_t *);
rmgui_native_result_t rmgui__native_capture_preflight(rmgui__native_context_t *);
rmgui_native_result_t rmgui__native_capture_encode(rmgui__native_context_t *);
rmgui_native_result_t rmgui__native_effects_readbacks(rmgui_native_t *);
void rmgui__native_effects_resource_stats(rmgui_native_t *);
void rmgui__native_effects_publish(rmgui_native_t *);
rmgui_native_result_t rmgui__native_effects_program_create(rmgui_native_t *);
void rmgui__native_effects_program_release(rmgui_native_t *);
rmgui_native_result_t rmgui__native_effects_program_upload(rmgui_native_t *);
void rmgui__native_effects_program_draw(rmgui_native_t *, const rmgui__native_pass_t *,
    const rmgui__native_run_t *);

typedef struct {
    rmgui__gpu_slot_id target;
    size_t first_run;
    uint32_t scope;
    int width, height, load;
    rmgui_rect_t region;
} rmgui__native_scope_state_t;
void rmgui__native_scope_enter(rmgui_native_t *, rmgui__gpu_slot_id, uint32_t,
    int, int, rmgui_rect_t, int);
void rmgui__native_scope_leave(rmgui_native_t *);
rmgui__gpu_slot_id rmgui__native_root_target(rmgui_native_t *);
rmgui_rect_t rmgui__native_root_region(rmgui_native_t *);
rmgui_native_result_t rmgui__native_root_plan(rmgui_native_t *);
#endif
