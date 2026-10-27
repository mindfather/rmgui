/* Reuse the exact oracle's input builders/context, never its expected values. */
#define main rmgui_exact_fixture_main
#include "gpu_replay.c"
#undef main
#include "native_internal.h"
#include "native_image.h"

_Static_assert(sizeof(rmgui__native_instance_t)==96,"native instance stride");
_Static_assert(_Alignof(rmgui__native_instance_t)==_Alignof(float),"native instance alignment");
_Static_assert(sizeof(rmgui_draw_command_t)==64,"record command ABI unchanged");
_Static_assert(RMGUI_CMD_TILE_SHADE==39,"original opcode values unchanged");

static unsigned char capture_pixels[8*7*4];
static rmgui_fb_t capture_fb={8,7,capture_pixels};
static recording_t native_record, native_child;

static void skeleton_fixture(unsigned op)
{
    if (op==RMGUI_CMD_AA_POLYGON) {
        rmgui_target_t target=reset(&native_record,W,H);
        const rmgui_draw_point_t points[]={{12*65536,17*65536},{39*65536,10*65536},
            {51*65536,34*65536},{23*65536,44*65536}};
        rmgui_draw_aa_polygon_to(&target,(rmgui_rect_t){0,0,W,H},points,4,color,RMGUI_DRAW_MODE_OVER);
        return;
    }
    if (op<24 || op>=38) {
        fixture(&native_record,&native_child,(rmgui_target_op_t)op,0);
        return;
    }
    rmgui_target_t target=reset(&native_record,W,H);
    rmgui_rect_t rect={9,8,24,22}, clip={0,0,W,H};
    rmgui_draw_point_t from={12*65536,14*65536}, to={31*65536,24*65536};
    rmgui_gradient_stop_t stops[]={{0,{7,19,61,213}},{65535,{231,71,29,177}}};
    rmgui_corner_radii_t radii={3,4,5,6};
    rmgui_backdrop_palette_t palette;
    for (unsigned i=0;i<256;++i) palette.colors[i]=(rmgui_color_t){(uint8_t)i,47,71,193};
    switch (op) {
    case RMGUI_CMD_GRADIENT_LINEAR:
        CHECK(rmgui_gradient_linear_to(&target,clip,rect,from,to,stops,2,RMGUI_DRAW_MODE_OVER)==0);
        break;
    case RMGUI_CMD_GRADIENT_RADIAL:
        CHECK(rmgui_gradient_radial_to(&target,clip,rect,from,13*65536,9*65536,
            stops,2,RMGUI_DRAW_MODE_OVER)==0);
        break;
    case RMGUI_CMD_STROKE_ROUNDED:
        CHECK(rmgui_draw_stroke_rounded_to(&target,clip,rect,radii,65536,color,RMGUI_DRAW_MODE_OVER)==0);
        break;
    case RMGUI_CMD_GLOW_ROUNDED:
        CHECK(rmgui_draw_glow_rounded_to(&target,clip,rect,radii,5,color,RMGUI_DRAW_MODE_OVER)==0);
        break;
    case RMGUI_CMD_FRAME_SHADOW:
        rmgui_draw_frame_shadow_to(&target,rect,clip,4,5,color);
        break;
    case RMGUI_CMD_LAYER_SHADOW: {
        rmgui_target_t child=reset(&native_child,rect.w,rect.h);
        rmgui_draw_fill_rect_to(&child,(rmgui_rect_t){0,0,rect.w,rect.h},color);
        rmgui_layer_transform_t transform=RMGUI_LAYER_IDENTITY;
        rmgui_layer_shadow_t shadow={3,4,4,3,{23,31,51,179},RMGUI_DRAW_MODE_OVER};
        CHECK(rmgui_layer_composite_to(&target,&child,rect,clip,&transform,&shadow)==0);
        break;
    }
    case RMGUI_CMD_BACKDROP_RADIAL:
        rmgui_backdrop_radial_to(&target,rect,20,18,17,&palette,RMGUI_DRAW_MODE_OVER);
        break;
    case RMGUI_CMD_BACKDROP_NOISE:
        rmgui_backdrop_noise_to(&target,rect,12345,3,-2,7,&palette,RMGUI_DRAW_MODE_OVER);
        break;
    case RMGUI_CMD_BACKDROP_TILE:
        rmgui_backdrop_tile_to(&target,rect,&source,-3,4,RMGUI_DRAW_MODE_OVER);
        break;
    case RMGUI_CMD_EMBOSS:
        rmgui_draw_emboss_to(&target,rect,&mask,2,RMGUI_EMBOSS_LIGHT_NW,
            RMGUI_EMBOSS_RAISED,color,tint,clip);
        break;
    case RMGUI_CMD_PARTICLES: {
        rmgui_particle_t particle={.x_q16=16*65536,.y_q16=18*65536,.life_ms=300,
            .age_ms=21,.w=3,.h=4,.shape=RMGUI_PARTICLE_SHAPE_DOT,.color={71,131,191,223}};
        rmgui_particle_paint_to(&target,clip,&particle,1,RMGUI_DRAW_MODE_OVER,
            RMGUI_MOTION_EASE_IN_OUT_QUAD,31);
        break;
    }
    case RMGUI_CMD_MASK_FILL: rmgui_mask_fill_to(&target,rect,clip,&mask,color); break;
    case RMGUI_CMD_INVERT: rmgui_invert_to(&target,rect,clip); break;
    case RMGUI_CMD_CAPTURE:
        rmgui_capture_to(&target,(rmgui_rect_t){3,5,8,7},&capture_fb);
        break;
    default: CHECK(0); break;
    }
    CHECK(native_record.stream.status==RMGUI_TARGET_OK);
}

static void guard(int on)
{
#ifdef REPLAY_WRAP_ALLOC
    consume_allocation_guard=on;
#else
    (void)on;
#endif
}

static void capability_matrix(rmgui_native_t *native)
{
    const rmgui_fb_t *gpu_capture=&capture_fb;
    rmgui_native_prepare_desc_t frame={.width=W,.height=H,.transparent_initial=1};
    for (unsigned op=0;op<40;++op) {
        skeleton_fixture(op);
        CHECK(native_record.stream.command_count>0 && native_record.commands[0].op==op);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui__target_validate_stream(&native_record.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui__target_replay_valid(&native_record.stream));
        size_t draws=traced_draws, passes_before=traced_passes, copies=traced_upload_copies;
        memset(capture_pixels,0xA7,sizeof capture_pixels);
        rmgui_native_stats_t before=rmgui_native_stats(native);
        if (op==RMGUI_CMD_CAPTURE) {
            guard(1);
            CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_REFUSED);
            guard(0);
            rmgui_replay_status_t status=rmgui_native_status(native);
            CHECK(status.result==RMGUI_REPLAY_REFUSED && status.opcode==op && status.command_index==0);
            CHECK(native_record.stream.phase==2 && !native->ready && !native->stream);
            CHECK(traced_draws==draws && traced_passes==passes_before && traced_upload_copies==copies);
            rmgui_native_stats_t after=rmgui_native_stats(native);
            CHECK(memcmp(&before,&after,sizeof before)==0);
            for (size_t i=0;i<sizeof capture_pixels;++i) CHECK(capture_pixels[i]==0xA7);
            skeleton_fixture(op);
            CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
            frame.gpu_only_captures=&gpu_capture; frame.gpu_only_capture_count=1;
            result("native-cpu-capture-explicitly-refuses-before-GPU-work",1);
        }
        guard(1);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
        guard(0);
        CHECK(rmgui_native_status(native).result==RMGUI_REPLAY_OK);
        int direct=op<=RMGUI_CMD_LINE || op==RMGUI_CMD_VGRAD || op==RMGUI_CMD_GLYPH ||
            (op>=RMGUI_CMD_AA_DISC && op<=RMGUI_CMD_AA_POLYGON) ||
            (op>=RMGUI_CMD_BLIT && op<=RMGUI_CMD_BLIT_STRETCH) ||
            op==RMGUI_CMD_NINE || op==RMGUI_CMD_TILE ||
            op==RMGUI_CMD_NINE_SHADE || op==RMGUI_CMD_TILE_SHADE ||
            op==RMGUI_CMD_GRADIENT_LINEAR || op==RMGUI_CMD_GRADIENT_RADIAL ||
            op==RMGUI_CMD_STROKE_ROUNDED ||
            (op>=RMGUI_CMD_BACKDROP_RADIAL && op<=RMGUI_CMD_INVERT);
        if (direct) CHECK(traced_draws==draws && traced_passes==passes_before);
        guard(1);
        rmgui_native_cancel(native);
        guard(0);
        rmgui_native_stats_t after=rmgui_native_stats(native);
        CHECK(memcmp(&before,&after,sizeof before)==0);
        CHECK(native_record.stream.phase==2 && !native->ready && !native->stream);
        for (size_t i=0;i<sizeof capture_pixels;++i) CHECK(capture_pixels[i]==0xA7);
        frame.gpu_only_captures=NULL; frame.gpu_only_capture_count=0;
        sg_commit();
        printf("PASS native supported-family prepare/cancel op=%u name=%s prepare-draws=%zu prepare-passes=%zu\n",
            op,rmgui__native_op_table[op].name,traced_draws-draws,traced_passes-passes_before);
    }
    rmgui_target_t root=reset(&native_record,W,H);
    rmgui_draw_fill_rect_to(&root,(rmgui_rect_t){1,1,5,4},color);
    rmgui_target_t child=reset(&native_child,9,7);
    rmgui_draw_fill_rect_to(&child,(rmgui_rect_t){-16777217,1,16777220,4},color);
    CHECK(rmgui_target_finish(&native_child.stream)==RMGUI_TARGET_OK);
    native_record.stream.resource_count=1;
    native_record.resources[0]=(rmgui_draw_resource_t){.kind=RMGUI_RESOURCE_SUBSTREAM,
        .borrowed=&native_child.stream,.width=9,.height=7};
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui__target_validate_stream(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui__target_replay_valid(&native_record.stream));
    size_t draws=traced_draws, passes_before=traced_passes, copies=traced_upload_copies;
    rmgui_native_stats_t before=rmgui_native_stats(native);
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_REFUSED);
    guard(0);
    CHECK(rmgui_native_status(native).opcode==RMGUI_CMD_RECT &&
        rmgui_native_status(native).command_index==0);
    CHECK(native_record.stream.phase==2 && native_child.stream.phase==2);
    CHECK(!native->ready && !native->stream);
    CHECK(traced_draws==draws && traced_passes==passes_before && traced_upload_copies==copies);
    rmgui_native_stats_t after=rmgui_native_stats(native);
    CHECK(memcmp(&before,&after,sizeof before)==0);
    for (size_t i=0;i<sizeof capture_pixels;++i) CHECK(capture_pixels[i]==0xA7);
    result("native-supported-original-opcodes-and-nested-precision-refusal-before-GPU-work",1);
}

static void writer_boundaries(rmgui_native_t *native)
{
    rmgui__native_writer_t w=native->writer;
    rmgui__native_instance_t *instances=NULL;
    rmgui__native_vertex_t *vertices=NULL;
    uint32_t *indices=NULL;
    float (*parameters)[4]=NULL;
    w.counting=1;
    CHECK(rmgui__native_write_instances(&w,w.instance_capacity,&instances)==RMGUI_REPLAY_OK && !instances);
    CHECK(rmgui__native_write_instances(&w,1,&instances)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    CHECK(w.instance_count==w.instance_capacity);
    CHECK(rmgui__native_write_vertices(&w,w.vertex_capacity,&vertices)==RMGUI_REPLAY_OK && !vertices);
    CHECK(rmgui__native_write_vertices(&w,SIZE_MAX,&vertices)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    CHECK(w.vertex_count==w.vertex_capacity);
    CHECK(rmgui__native_write_indices(&w,w.index_capacity,&indices)==RMGUI_REPLAY_OK && !indices);
    CHECK(rmgui__native_write_indices(&w,1,&indices)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    CHECK(rmgui__native_write_parameters(&w,w.parameter_capacity,&parameters)==RMGUI_REPLAY_OK && !parameters);
    CHECK(rmgui__native_write_parameters(&w,1,&parameters)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    rmgui__native_run_t run={0};
    rmgui__native_pass_t pass={0};
    for (size_t i=0;i<w.run_capacity;++i) CHECK(rmgui__native_write_run(&w,&run)==RMGUI_REPLAY_OK);
    CHECK(rmgui__native_write_run(&w,&run)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    for (size_t i=0;i<w.pass_capacity;++i) CHECK(rmgui__native_write_pass(&w,&pass)==RMGUI_REPLAY_OK);
    CHECK(rmgui__native_write_pass(&w,&pass)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    rmgui__native_context_t context={.native=native,.writer=&w,.scope=1,.epoch=3};
    rmgui__native_dependency_t dependency={.kind=RMGUI_NATIVE_DEP_SOURCE,
        .pass=RMGUI_NATIVE_PASS_COPY,.source=2,.destination=3,.scope=1,.source_epoch=2};
    for (size_t i=0;i<w.dependency_capacity;++i)
        CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_REPLAY_OK);
    CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    dependency.destination=dependency.source;
    CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_REPLAY_INVALID);
    dependency.destination=3; dependency.scope=0;
    CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_REPLAY_INVALID);
    result("native-writer-exact-capacity-overflow-and-feedback",1);
}

static void empty_lifecycle(rmgui_native_t *native)
{
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    size_t draws=traced_draws;
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_STATE);
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_OK);
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_STATE);
    sg_end_pass();
    guard(0);
    CHECK(native_record.stream.phase==2 && traced_draws==draws);
    CHECK(rmgui_native_stats(native).submissions==1);
    sg_commit();
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
    rmgui_native_cancel(native);
    guard(0);
    CHECK(native_record.stream.phase==2 && rmgui_native_stats(native).submissions==1);
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
    sg_commit();
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_STATE);
    sg_end_pass();
    rmgui_native_cancel(native);
    CHECK(native_record.stream.phase==2 && rmgui_native_stats(native).submissions==1);
    sg_commit();
    result("native-empty-consume-cancel-and-commit-expiry",1);
}

static void malformed_inputs(rmgui_native_t *native)
{
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    native_record.stream.command_count=COMMANDS+1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_INVALID);
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    frame.width=W+1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_INVALID);
    frame.width=W;
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_external_t external={.representation=(rmgui_native_alpha_t)99};
    frame.external_resources=&external; frame.external_resource_count=1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_INVALID);
    frame.external_resources=NULL; frame.external_resource_count=0;
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    const rmgui_fb_t *gpu_only=&capture_fb;
    frame.gpu_only_captures=&gpu_only; frame.gpu_only_capture_count=1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_INVALID);
    frame.gpu_only_captures=NULL; frame.gpu_only_capture_count=0;
    fixture(&native_record,&native_child,RMGUI_CMD_REPLACE,0);
    rmgui_draw_command_t command=native_record.commands[0];
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
    native_record.commands[0]=command;
    native_record.stream.command_count=1;
    size_t draws=traced_draws;
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_CHANGED);
    sg_end_pass();
    CHECK(traced_draws==draws);
    rmgui_native_cancel(native);
    sg_commit();
    result("native-invalid-layout-extent-and-sealed-mutation",1);
}

static void mutation_span(rmgui_native_t *native, void *bytes, size_t count)
{
    unsigned char *p=bytes;
    for (size_t i=0;i<count;++i) for (unsigned bit=0;bit<8;++bit) {
        p[i]^=(unsigned char)(1u<<bit);
        CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_CHANGED);
        p[i]^=(unsigned char)(1u<<bit);
    }
}

static void sealed_guards(rmgui_native_t *native)
{
    skeleton_fixture(RMGUI_CMD_BLIT);
    const unsigned char payload[17]={13,29,71};
    rmgui_target_t target=rmgui_target_record(&native_record.stream,W,H);
    CHECK(rmgui_target_payload(&target,payload,sizeof payload,1)!=SIZE_MAX);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
    size_t draws=traced_draws;
    begin_output();
    guard(1);
    mutation_span(native,&native_record.stream,sizeof native_record.stream);
    mutation_span(native,native_record.commands,native_record.stream.command_count*sizeof *native_record.commands);
    mutation_span(native,native_record.stream.payload,native_record.stream.payload_bytes);
    mutation_span(native,native_record.resources,native_record.stream.resource_count*sizeof *native_record.resources);
    mutation_span(native,source_pixels,sizeof source_pixels);
    ++source.width;
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_CHANGED);
    --source.width;
    CHECK(traced_draws==draws);
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_OK);
    guard(0);
    sg_end_pass(); sg_commit();
    result("native-sealed-header-command-payload-resource-and-borrowed-bit-flips",1);
}

enum { PLAN_COMMANDS, PLAN_PAYLOAD, PLAN_RESOURCES, PLAN_BINDINGS, PLAN_DAMAGE,
    PLAN_WIDTH, PLAN_HEIGHT, PLAN_TRANSPARENT, PLAN_COMPONENTS };
static unsigned char plan_source_copy[sizeof source_pixels];

/* One frame of the plan-key matrix; variant names the single changed input. */
static int plan_frame(rmgui_native_t *native, unsigned component, int variant)
{
    int width=variant && component==PLAN_WIDTH ? W-1 : W;
    int height=variant && component==PLAN_HEIGHT ? H-1 : H;
    rmgui_target_t t=reset(&native_record,width,height);
    rmgui_draw_point_t points[]={{12*65536,17*65536},{39*65536,10*65536},
        {51*65536,34*65536},{23*65536,44*65536}};
    if (variant && component==PLAN_PAYLOAD) points[2].x_q16+=65536;
    rmgui_color_t ink=variant && component==PLAN_COMMANDS ? (rmgui_color_t){19,71,113,201} : color;
    rmgui_draw_aa_polygon_to(&t,(rmgui_rect_t){0,0,W-2,H-2},points,4,ink,RMGUI_DRAW_MODE_OVER);
    rmgui_fb_t copy={source.width,source.height,plan_source_copy};
    if (component==PLAN_RESOURCES) rmgui_fb_blit_to(&t,variant ? &copy : &source,-2,11);
    if (component==PLAN_BINDINGS) glyph(&t,0,14,16);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_rect_t damage={1,2,W-3,H-4};
    rmgui_native_prepare_desc_t frame={.width=width,.height=height,
        .damage=component==PLAN_WIDTH || component==PLAN_HEIGHT ||
            (variant && component==PLAN_DAMAGE) ? &damage : NULL,
        .transparent_initial=variant && component==PLAN_TRANSPARENT};
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
    int reused=native->plan_reused;
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_OK);
    sg_end_pass(); sg_commit();
    return reused;
}

/* Shift the committed placement of every resident glyph by dx atlas texels. */
static void plan_move_glyphs(rmgui_native_t *native, int dx)
{
    for (size_t i=0;i<native->store->desc.glyphs;++i) if (native->store->glyphs[i].occupied) {
        native->store->glyphs[i].x+=dx;
        native->store->resident_glyphs[i].x+=dx;
    }
}

static void plan_keys(rmgui_native_t *native)
{
    memcpy(plan_source_copy,source_pixels,sizeof plan_source_copy);
    for (unsigned component=0;component<PLAN_COMPONENTS;++component) {
        (void)plan_frame(native,component,0);
        CHECK(plan_frame(native,component,0));
        if (component==PLAN_BINDINGS) plan_move_glyphs(native,1);
        CHECK(!plan_frame(native,component,component!=PLAN_BINDINGS));
        if (component==PLAN_BINDINGS) plan_move_glyphs(native,-1);
    }
    for (unsigned frame=0;frame<4;++frame) {
        skeleton_fixture(RMGUI_CMD_REPLACE);
        native_record.commands[0].rect.x+=(int)(frame&1u);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        rmgui_native_prepare_desc_t desc={.width=W,.height=H};
        CHECK(rmgui_native_prepare(native,&native_record.stream,&desc)==RMGUI_REPLAY_OK);
        if (frame) CHECK(!native->plan_reused);
        CHECK(native->writer.instances[0].rect[0]==native_record.commands[0].rect.x);
        begin_output();
        CHECK(rmgui_native_consume(native)==RMGUI_REPLAY_OK);
        sg_end_pass(); sg_commit();
    }
    result("native-plan-key-domains-and-unchanged-plan-reuse",1);
}

static void parameter_upload_keys(rmgui_native_t *native)
{
    rmgui_native_cancel(native);
    native->plan_valid=0;
    native->writer.run_count=1;
    native->writer.instance_count=0;
    memset(native->writer.parameters,0,2*sizeof *native->writer.parameters);
    for (unsigned field=0;field<2;++field) for (unsigned frame=0;frame<6;++frame) {
        native->writer.runs[0]=(rmgui__native_run_t){.key.program=field ?
            RMGUI_NATIVE_PROGRAM_FIELD : RMGUI_NATIVE_PROGRAM_CHEAP};
        native->writer.parameter_count=frame<3 || frame==5 ? 1 : 2;
        native->writer.parameters[0][0]=frame<2 ? 13.0f : 29.0f;
        memset(&native->pending_stats,0,sizeof native->pending_stats);
        CHECK((field ? rmgui__native_field_program_upload(native) :
            rmgui__native_paint_program_upload(native))==RMGUI_REPLAY_OK);
        CHECK((native->pending_stats.staging_upload_bytes!=0)==(frame!=1 && frame!=4));
        sg_commit();
    }
    result("native-paint-and-field-parameter-byte-and-length-keys",1);
}

static void independent_stores(rmgui_native_t *native)
{
    rmgui_replay_prepare_desc_t frame={.width=W,.height=H};
    fixture(&gpu_record,&gpu_child,RMGUI_CMD_BLIT,0);
    CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_replay_prepare(replay,&gpu_record.stream,&frame)==RMGUI_REPLAY_OK);
    CHECK(replay->store!=native->store);
    fixture(&native_record,&native_child,RMGUI_CMD_BLIT,0);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui__gpu_store_begin(native->store);
    rmgui__gpu_slot_id native_slot=RMGUI_GPU_SLOT_INVALID;
    guard(1);
    CHECK(rmgui__gpu_store_bind(native->store,&native_record.stream,&native_record.resources[0],
        &native_slot)==RMGUI_REPLAY_OK);
    rmgui__gpu_store_view_t native_view, replay_view;
    CHECK(rmgui__gpu_store_view(native->store,native_slot,&native_view));
    CHECK(rmgui__gpu_store_view(replay->store,replay->resource_map[0],&replay_view));
    CHECK(native_view.image.id!=replay_view.image.id);
    CHECK(native_view.view.id!=replay_view.view.id);
    CHECK(native_view.width==replay_view.width && native_view.height==replay_view.height);
    rmgui__gpu_store_cancel(native->store);
    CHECK(rmgui__gpu_store_view(replay->store,replay->resource_map[0],&replay_view));
    guard(0);
    CHECK(consume_output(replay)==RMGUI_REPLAY_OK);
    CHECK(rmgui_replay_stats(replay).resident_misses==1);
    rmgui_target_discard(&native_record.stream);
    fixture(&gpu_record,&gpu_child,RMGUI_CMD_BLIT,0);
    CHECK(rmgui_target_finish(&gpu_record.stream)==RMGUI_TARGET_OK);
    guard(1);
    CHECK(rmgui_replay_prepare(replay,&gpu_record.stream,&frame)==RMGUI_REPLAY_OK);
    guard(0);
    CHECK(consume_output(replay)==RMGUI_REPLAY_OK);
    CHECK(rmgui_replay_stats(replay).resident_hits==1 && rmgui_replay_stats(replay).resident_misses==0);
    result("native-replay-share-store-code-not-residency-or-cancel-state",1);
}

static void resource_capacity_and_release(const rmgui_native_desc_t *desc)
{
    rmgui_native_desc_t small=*desc;
    small.storage.resources=1;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&small)==RMGUI_REPLAY_OK);
    rmgui_native_t *original=native;
    small.vertices=0;
    CHECK(rmgui_native_create(&native,&small)==RMGUI_REPLAY_ARGS && native==original);
    fixture(&native_record,&native_child,RMGUI_CMD_GLYPH,0);
    CHECK(native_record.stream.resource_count==2);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_STORAGE_EXHAUSTED);
    guard(0);
    CHECK(rmgui_native_status(native).capacity==RMGUI_REPLAY_CAPACITY_RESOURCES);
    CHECK(native_record.stream.phase==2);
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_REPLAY_OK);
    rmgui_native_release(native);
    CHECK(native_record.stream.phase==2);
    result("native-capacity-failure-preserves-output-pointer-and-release-releases-input",1);
}

int main(void)
{
    initialize_pixels();
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256,.pipeline_pool_size=128});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .apply_pipeline=trace_pipeline,.begin_pass=trace_pass,.copy_buffer_to_image=trace_upload_copy});
    output_image=sg_make_image(&(sg_image_desc){.width=W,.height=H,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.sample_count=1,.usage.color_attachment=true});
    output_attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=output_image});
    CHECK(sg_query_view_state(output_attachment)==SG_RESOURCESTATE_VALID);
    rmgui_replay_desc_t storage={.instances=8192,.resources=64,.upload_bytes=1024*1024,
        .atlas_width=128,.atlas_height=128,.glyphs=16,.resource_width=128,.resource_height=128};
    rmgui_native_desc_t desc={.storage=storage,.vertices=1024,.indices=2048,
        .parameters=128,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    rmgui_native_desc_t invalid=desc;
    invalid.indices=0;
    CHECK(rmgui_native_create(&native,&invalid)==RMGUI_REPLAY_ARGS && !native);
    invalid=desc; invalid.parameters=SIZE_MAX;
    CHECK(rmgui_native_create(&native,&invalid)==RMGUI_REPLAY_ARGS && !native);
    invalid=desc; invalid.storage.glyphs=0;
    CHECK(rmgui_native_create(&native,&invalid)==RMGUI_REPLAY_ARGS && !native);
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_REPLAY_OK && native);
    CHECK(rmgui_replay_create(&replay,&storage)==RMGUI_REPLAY_OK);
    CHECK(rmgui_native_status(native).result==RMGUI_REPLAY_ARGS);
    CHECK(rmgui_native_status(NULL).command_index==SIZE_MAX);
    CHECK(rmgui_native_stats(NULL).submissions==0);
    resource_capacity_and_release(&desc);
    capability_matrix(native);
    writer_boundaries(native);
    empty_lifecycle(native);
    malformed_inputs(native);
    sealed_guards(native);
    plan_keys(native);
    independent_stores(native);
    parameter_upload_keys(native);
    rmgui_native_release(native);
    rmgui_native_release(NULL);
    rmgui_replay_release(replay);
    sg_destroy_view(output_attachment); sg_destroy_image(output_image);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    sg_shutdown(); context_close();
    puts("PASS native-skeleton lifecycle/refusal/capacity/store/layout/no-frame-allocation");
    return 0;
}
