#ifndef RMGUI_NATIVE_IMAGE_H
#define RMGUI_NATIVE_IMAGE_H
#include "native_frame.h"
enum { RMGUI_NATIVE_BLIT_ROWS=3, RMGUI_NATIVE_SPRITE_ROWS=7,
    RMGUI_NATIVE_IMAGE_ROWS=10 };
rmgui_native_result_t rmgui__native_sprites_parameters(rmgui__native_context_t *,
    const rmgui_target_blit_args_t *, float [RMGUI_NATIVE_IMAGE_ROWS][4]);
rmgui_native_result_t rmgui__native_paint_program_create(rmgui_native_t *);
void rmgui__native_paint_program_release(rmgui_native_t *);
rmgui_native_result_t rmgui__native_paint_program_upload(rmgui_native_t *);
/* Index of the pool slot backing source, or -1 when it is not a pool image:
 * filtered paint samples a pool image's premultiplied copy. */
int rmgui__native_paint_pool_slot(const rmgui__gpu_store_t *, rmgui__gpu_slot_id source);
typedef struct {
    float fragment[12+8*RMGUI_NATIVE_PAINT_SOURCES];
    int pipeline;
} rmgui__native_paint_draw_state_t;
void rmgui__native_paint_program_draw(rmgui_native_t *, const rmgui__native_pass_t *,
    const rmgui__native_run_t *, rmgui__native_paint_draw_state_t *);
#endif
