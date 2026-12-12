#include "gpu_harness.c"
#include "native_frame.h"
#include "native_image.h"
#include "../showcase/gpu/rmgui_showcase_gpu_pools.h"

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
        rmgui_layer_shadow_t shadow={3,4,{4,4,4,4},3,{23,31,51,179},RMGUI_DRAW_MODE_OVER};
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
#ifdef GPU_WRAP_ALLOC
    consume_allocation_guard=on;
#else
    (void)on;
#endif
}

static void capability_matrix(rmgui_native_t *native)
{
    const rmgui_fb_t *gpu_capture[2]={&capture_fb,&capture_fb};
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
            CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
            guard(0);
            rmgui_native_status_t status=rmgui_native_status(native);
            CHECK(status.result==RMGUI_NATIVE_REFUSED && status.opcode==op && status.command_index==0);
            CHECK(native_record.stream.phase==2 && !native->ready && !native->stream);
            CHECK(traced_draws==draws && traced_passes==passes_before && traced_upload_copies==copies);
            rmgui_native_stats_t after=rmgui_native_stats(native);
            CHECK(memcmp(&before,&after,sizeof before)==0);
            for (size_t i=0;i<sizeof capture_pixels;++i) CHECK(capture_pixels[i]==0xA7);
            skeleton_fixture(op);
            CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
            frame.gpu_only_captures=gpu_capture; frame.gpu_only_capture_count=2;
            result("native-cpu-capture-explicitly-refuses-before-GPU-work",1);
        }
        guard(1);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        guard(0);
        CHECK(rmgui_native_status(native).result==RMGUI_NATIVE_OK);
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
    for (unsigned corner=0;corner<4;++corner) {
        skeleton_fixture(RMGUI_CMD_LAYER_SHADOW);
        rmgui_target_array_args_t array;
        rmgui_target_layer_shadow_args_t args;
        memcpy(&array,native_record.commands[0].data,sizeof array);
        memcpy(&args,native_record.stream.payload+array.offset,sizeof args);
        if (corner==0) args.shadow.radii.top_left=1;
        if (corner==1) args.shadow.radii.top_right=1;
        if (corner==2) args.shadow.radii.bottom_right=1;
        if (corner==3) args.shadow.radii.bottom_left=1;
        memcpy(native_record.stream.payload+array.offset,&args,sizeof args);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        size_t draws=traced_draws, passes=traced_passes, copies=traced_upload_copies;
        rmgui_native_stats_t before=rmgui_native_stats(native);
        guard(1);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
        guard(0);
        CHECK(rmgui_native_status(native).opcode==RMGUI_CMD_LAYER_SHADOW);
        CHECK(!native->ready && !native->stream && native_record.stream.phase==2);
        CHECK(traced_draws==draws && traced_passes==passes && traced_upload_copies==copies);
        rmgui_native_stats_t after=rmgui_native_stats(native);
        CHECK(memcmp(&before,&after,sizeof before)==0);
    }
    result("native-asymmetric-layer-shadow-refuses-before-GPU-work",1);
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
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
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
    CHECK(rmgui__native_write_instances(&w,w.instance_capacity,&instances)==RMGUI_NATIVE_OK && !instances);
    CHECK(rmgui__native_write_instances(&w,1,&instances)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    CHECK(w.instance_count==w.instance_capacity);
    CHECK(rmgui__native_write_vertices(&w,w.vertex_capacity,&vertices)==RMGUI_NATIVE_OK && !vertices);
    CHECK(rmgui__native_write_vertices(&w,SIZE_MAX,&vertices)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    CHECK(w.vertex_count==w.vertex_capacity);
    CHECK(rmgui__native_write_indices(&w,w.index_capacity,&indices)==RMGUI_NATIVE_OK && !indices);
    CHECK(rmgui__native_write_indices(&w,1,&indices)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    CHECK(rmgui__native_write_parameters(&w,w.parameter_capacity,&parameters)==RMGUI_NATIVE_OK && !parameters);
    CHECK(rmgui__native_write_parameters(&w,1,&parameters)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    rmgui__native_run_t run={0};
    rmgui__native_pass_t pass={0};
    for (size_t i=0;i<w.run_capacity;++i) CHECK(rmgui__native_write_run(&w,&run)==RMGUI_NATIVE_OK);
    CHECK(rmgui__native_write_run(&w,&run)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    for (size_t i=0;i<w.pass_capacity;++i) CHECK(rmgui__native_write_pass(&w,&pass)==RMGUI_NATIVE_OK);
    CHECK(rmgui__native_write_pass(&w,&pass)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    rmgui__native_context_t context={.native=native,.writer=&w,.scope=1,.epoch=3};
    rmgui__native_dependency_t dependency={.kind=RMGUI_NATIVE_DEP_SOURCE,
        .pass=RMGUI_NATIVE_PASS_COPY,.source=2,.destination=3,.scope=1,.source_epoch=2};
    for (size_t i=0;i<w.dependency_capacity;++i)
        CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_NATIVE_OK);
    CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    dependency.destination=dependency.source;
    CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_NATIVE_INVALID);
    dependency.destination=3; dependency.scope=0;
    CHECK(rmgui__native_enqueue_dependency(&context,&dependency)==RMGUI_NATIVE_INVALID);
    result("native-writer-exact-capacity-overflow-and-feedback",1);
}

static void outline_command(rmgui_target_t *target, rmgui_rect_t rect,
    rmgui_rect_t clip, rmgui_color_t ink)
{
    rmgui_draw_command_t *command=rmgui_target_command(target,RMGUI_CMD_OUTLINE);
    CHECK(command);
    command->rect=rect; command->clip=clip;
    rmgui_target_basic_args_t args={.color=ink};
    memcpy(command->data,&args,sizeof args);
}

static void outline_pixel_case(rmgui_native_t *native, rmgui_rect_t rect,
    rmgui_rect_t clip, unsigned alpha, int opaque)
{
    rmgui_color_t ink={255,0,255,(uint8_t)alpha};
    rmgui_color_t base=opaque ? (rmgui_color_t){0,255,0,255} : (rmgui_color_t){0,0,0,0};
    for (size_t i=0;i<sizeof expected;i+=4) {
        expected[i]=base.r; expected[i+1]=base.g;
        expected[i+2]=base.b; expected[i+3]=base.a;
    }
    rmgui_fb_t cpu={W,H,expected};
    rmgui_draw_rect(&cpu,rect,ink);
    int painted=0;
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        unsigned char *p=expected+((size_t)y*W+(size_t)x)*4;
        if (x>=clip.x && x<(int64_t)clip.x+clip.w &&
            y>=clip.y && y<(int64_t)clip.y+clip.h) {
            if (p[0]!=base.r || p[1]!=base.g || p[2]!=base.b || p[3]!=base.a) painted=1;
            continue;
        }
        p[0]=base.r; p[1]=base.g; p[2]=base.b; p[3]=base.a;
    }
    rmgui_target_t target=reset(&native_record,W,H);
    outline_command(&target,rect,clip,ink);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H,.transparent_initial=!opaque};
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=output_attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,
            .clear_value={base.r/255.0f,base.g/255.0f,base.b/255.0f,base.a/255.0f}}});
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    guard(0);
    glPixelStorei(GL_PACK_ALIGNMENT,1);
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,actual);
    sg_end_pass(); sg_commit();
    CHECK(measure().differing==0);
    CHECK(native_record.stream.phase==2);
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(stats.commands[RMGUI_CMD_OUTLINE]==1);
    if (alpha) CHECK(stats.culled_commands==(size_t)!painted);
    CHECK(!stats.allocations && !stats.recreations && !stats.cpu_fallbacks && !stats.readback_bytes);
}

static void outline_pixels(rmgui_native_t *native)
{
    const unsigned alphas[]={0,127,255};
    const rmgui_rect_t full={0,0,W,H};
    const struct { rmgui_rect_t rect,clip; } cases[]={
        {{-3,-2,11,9},{0,0,W,H}},
        {{-3,5,11,9},{0,0,W,H}},
        {{5,-2,11,9},{0,0,W,H}},
        {{W-5,H-4,11,9},{0,0,W,H}},
        {{5,6,11,9},{7,0,W-7,H}},
        {{5,6,11,9},{0,8,W,H-8}},
        {{5,6,11,9},{0,0,14,H}},
        {{5,6,11,9},{0,0,W,13}},
        {{5,6,11,9},{7,8,20,20}},
        {{5,6,11,9},{0,8,14,20}},
        {{5,6,11,9},{7,0,20,13}},
        {{5,6,11,9},{0,0,14,13}},
        {{5,6,11,9},{7,8,7,5}},
        {{5,6,11,9},{30,30,5,5}},
        {{5,6,11,9},{5,6,0,9}},
        {{5,6,11,9},{5,6,11,0}}
    };
    for (int opaque=0;opaque<=1;++opaque)
        for (size_t a=0;a<sizeof alphas/sizeof *alphas;++a) {
            for (int w=0;w<=3;++w) for (int h=0;h<=3;++h)
                outline_pixel_case(native,(rmgui_rect_t){5,6,w,h},full,alphas[a],opaque);
            for (size_t i=0;i<sizeof cases/sizeof *cases;++i)
                outline_pixel_case(native,cases[i].rect,cases[i].clip,alphas[a],opaque);
        }
    result("native-outline-exact-pixels-thin-empty-alpha-origins-edges-corners-and-hole-clip",1);
}

static void outline_capacity(const rmgui_native_desc_t *desc)
{
    const struct {
        size_t capacity;
        int prefix;
        rmgui_rect_t rect,clip;
        rmgui_native_result_t expected_result;
    } cases[]={
        {3,0,{4,5,11,9},{0,0,W,H},RMGUI_NATIVE_STORAGE_EXHAUSTED},
        {4,0,{4,5,11,9},{0,0,W,H},RMGUI_NATIVE_OK},
        {4,1,{4,5,11,9},{0,0,W,H},RMGUI_NATIVE_STORAGE_EXHAUSTED},
        {5,1,{4,5,11,9},{0,0,W,H},RMGUI_NATIVE_OK},
        {1,0,{4,5,1,9},{0,0,W,H},RMGUI_NATIVE_OK},
        {1,0,{4,5,2,9},{0,0,W,H},RMGUI_NATIVE_OK},
        {1,0,{4,5,11,1},{0,0,W,H},RMGUI_NATIVE_OK},
        {1,0,{4,5,11,2},{0,0,W,H},RMGUI_NATIVE_OK},
        {1,1,{4,5,11,9},{6,7,5,3},RMGUI_NATIVE_OK},
        {1,0,{4,5,11,9},{4,5,11,1},RMGUI_NATIVE_OK},
        {1,0,{4,5,11,9},{4,5,1,9},RMGUI_NATIVE_STORAGE_EXHAUSTED},
        {3,0,{4,5,11,9},{4,5,1,9},RMGUI_NATIVE_OK}
    };
    for (size_t i=0;i<sizeof cases/sizeof *cases;++i) {
        rmgui_native_desc_t small=*desc;
        small.storage.instances=cases[i].capacity;
        rmgui_native_t *native=NULL;
        CHECK(rmgui_native_create(&native,&small)==RMGUI_NATIVE_OK);
        rmgui_native_prepare_desc_t frame={.width=W,.height=H,.transparent_initial=1};
        rmgui_target_t target=reset(&native_record,W,H);
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){30,30,1,1},color);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        CHECK(consume_output(native)==RMGUI_NATIVE_OK);
        rmgui_native_stats_t before=rmgui_native_stats(native);
        target=reset(&native_record,W,H);
        if (cases[i].prefix)
            rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){30,30,1,1},color);
        outline_command(&target,cases[i].rect,cases[i].clip,color);
        if (cases[i].expected_result==RMGUI_NATIVE_STORAGE_EXHAUSTED)
            rmgui_capture_to(&target,(rmgui_rect_t){3,5,8,7},&capture_fb);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        const rmgui_fb_t *gpu_capture=&capture_fb;
        if (cases[i].expected_result==RMGUI_NATIVE_STORAGE_EXHAUSTED) {
            frame.gpu_only_captures=&gpu_capture; frame.gpu_only_capture_count=1;
        }
        memset(capture_pixels,0xA7,sizeof capture_pixels);
        size_t draws=traced_draws,passes_before=traced_passes,copies=traced_upload_copies;
        guard(1);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==cases[i].expected_result);
        guard(0);
        if (cases[i].expected_result==RMGUI_NATIVE_STORAGE_EXHAUSTED) {
            rmgui_native_status_t status=rmgui_native_status(native);
            CHECK(status.capacity==RMGUI_NATIVE_CAPACITY_INSTANCES);
            CHECK(status.opcode==RMGUI_CMD_OUTLINE && status.command_index==(size_t)cases[i].prefix);
            CHECK(!native->ready && !native->stream && native_record.stream.phase==2);
            CHECK(traced_draws==draws && traced_passes==passes_before && traced_upload_copies==copies);
        } else {
            guard(1);
            rmgui_native_cancel(native);
            guard(0);
            CHECK(native_record.stream.phase==2);
        }
        rmgui_native_stats_t after=rmgui_native_stats(native);
        CHECK(!memcmp(&before,&after,sizeof before));
        for (size_t p=0;p<sizeof capture_pixels;++p) CHECK(capture_pixels[p]==0xA7);
        sg_commit();
        rmgui_native_release(native);
    }
    result("native-outline-fixed-capacity-atomic-refusal-visible-edges-and-capture-stats-preservation",1);
}

static void outline_precision(rmgui_native_t *native)
{
    const struct { rmgui_rect_t rect; rmgui_native_result_t result; } cases[]={
        {{0,2,16777216,3},RMGUI_NATIVE_OK},
        {{2,0,3,16777216},RMGUI_NATIVE_OK},
        {{16777215,2,1,3},RMGUI_NATIVE_OK},
        {{2,16777215,3,1},RMGUI_NATIVE_OK},
        {{-1,2,16777217,3},RMGUI_NATIVE_REFUSED},
        {{2,-1,3,16777217},RMGUI_NATIVE_REFUSED},
        {{-16777217,2,16777218,3},RMGUI_NATIVE_REFUSED},
        {{2,-16777217,3,16777218},RMGUI_NATIVE_REFUSED},
        {{16777216,2,1,3},RMGUI_NATIVE_REFUSED},
        {{2,16777216,3,1},RMGUI_NATIVE_REFUSED},
        {{16777217,2,1,3},RMGUI_NATIVE_REFUSED},
        {{2,16777217,3,1},RMGUI_NATIVE_REFUSED}
    };
    for (size_t i=0;i<sizeof cases/sizeof *cases;++i) {
        rmgui_draw_command_t command={.op=RMGUI_CMD_OUTLINE,.rect=cases[i].rect,
            .clip={0,0,INT_MAX,INT_MAX}};
        rmgui__native_writer_t writer={.counting=1,.instance_capacity=4};
        rmgui__native_context_t context={.native=native,.writer=&writer,
            .command=&command,.width=INT_MAX,.height=INT_MAX};
        CHECK(rmgui__native_op_table[RMGUI_CMD_OUTLINE].preflight(&context)==cases[i].result);
        if (cases[i].result!=RMGUI_NATIVE_OK) CHECK(!writer.instance_count);
    }
    rmgui_target_t target=reset(&native_record,W,H);
    outline_command(&target,(rmgui_rect_t){-1,2,16777217,3},(rmgui_rect_t){0,0,1,H},color);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    rmgui_native_stats_t before=rmgui_native_stats(native);
    size_t draws=traced_draws,passes_before=traced_passes,copies=traced_upload_copies;
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
    guard(0);
    CHECK(native_record.stream.phase==2 && !native->ready && !native->stream);
    CHECK(rmgui_native_status(native).opcode==RMGUI_CMD_OUTLINE &&
        rmgui_native_status(native).command_index==0);
    CHECK(traced_draws==draws && traced_passes==passes_before && traced_upload_copies==copies);
    rmgui_native_stats_t after=rmgui_native_stats(native);
    CHECK(!memcmp(&before,&after,sizeof before));
    result("native-outline-original-component-endpoint-precision-before-subdivision",1);
}

static void empty_lifecycle(rmgui_native_t *native)
{
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    size_t draws=traced_draws;
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_STATE);
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_STATE);
    sg_end_pass();
    guard(0);
    CHECK(native_record.stream.phase==2 && traced_draws==draws);
    CHECK(rmgui_native_stats(native).submissions==1);
    sg_commit();
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    rmgui_native_cancel(native);
    guard(0);
    CHECK(native_record.stream.phase==2 && rmgui_native_stats(native).submissions==1);
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    sg_commit();
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_STATE);
    sg_end_pass();
    rmgui_native_cancel(native);
    CHECK(native_record.stream.phase==2 && rmgui_native_stats(native).submissions==1);
    sg_commit();
    result("native-empty-consume-cancel-and-commit-expiry",1);
}

static void output_regions(rmgui_native_t *native)
{
    const rmgui_color_t ink={37,91,173,255}, other={101,119,143,255};
    const rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    const sg_pass output={.attachments.colors[0]=output_attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_LOAD,.store_action=SG_STOREACTION_STORE}};
    rmgui_target_t target=reset(&native_record,W,H);
    rmgui_fb_clear_to(&target,ink);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    size_t passes=traced_passes,draws=traced_draws;
    native_record.commands[0].rect.w--;
    CHECK(rmgui_native_begin_and_consume(native,&output,NULL,0)==RMGUI_NATIVE_CHANGED);
    CHECK(traced_passes==passes && sg_query_pass_state()==SG_PASSSTATE_NONE);
    native_record.commands[0].rect.w++;
    CHECK(rmgui_native_begin_and_consume(native,&output,NULL,0)==RMGUI_NATIVE_OK);
    CHECK(traced_draws==draws);
    sg_end_pass(); sg_commit();

    target=reset(&native_record,W,H);
    rmgui_fb_clear_to(&target,other);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    rmgui_rect_t clips[2]={{0,0,2,3},{1,2,1,1}};
    CHECK(rmgui_native_begin_and_consume(native,&output,clips,2)==RMGUI_NATIVE_ARGS);
    clips[1]=(rmgui_rect_t){W-1,H-1,2,1};
    CHECK(rmgui_native_begin_and_consume(native,&output,clips,2)==RMGUI_NATIVE_ARGS);
    clips[1].w=1;
    CHECK(rmgui_native_begin_and_consume(native,&output,clips,2)==RMGUI_NATIVE_OK);
    CHECK(rmgui_native_stats(native).damage_pixels==7);
    glReadPixels(0,0,W,H,GL_RGBA,GL_UNSIGNED_BYTE,actual);
    sg_end_pass(); sg_commit();
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        int changed=(x<2 && y<3) || (x==W-1 && y==H-1);
        CHECK(!memcmp(actual+((H-1-y)*W+x)*4,changed ? &other : &ink,4));
    }
    result("native-clear-guard-and-disjoint-loaded-output",1);
}

static void malformed_inputs(rmgui_native_t *native)
{
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    native_record.stream.command_count=COMMANDS+1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_INVALID);
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    frame.width=W+1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_INVALID);
    frame.width=W;
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_external_t external={.representation=(rmgui_native_alpha_t)99};
    frame.external_resources=&external; frame.external_resource_count=1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_INVALID);
    frame.external_resources=NULL; frame.external_resource_count=0;
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    const rmgui_fb_t *gpu_only=&capture_fb;
    frame.gpu_only_captures=&gpu_only; frame.gpu_only_capture_count=1;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_INVALID);
    frame.gpu_only_captures=NULL; frame.gpu_only_capture_count=0;
    fixture(&native_record,&native_child,RMGUI_CMD_REPLACE,0);
    rmgui_draw_command_t command=native_record.commands[0];
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    native_record.commands[0]=command;
    native_record.stream.command_count=1;
    size_t draws=traced_draws;
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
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
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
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
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    size_t draws=traced_draws;
    begin_output();
    guard(1);
    mutation_span(native,&native_record.stream,sizeof native_record.stream);
    mutation_span(native,native_record.commands,native_record.stream.command_count*sizeof *native_record.commands);
    mutation_span(native,native_record.stream.payload,native_record.stream.payload_bytes);
    mutation_span(native,native_record.resources,native_record.stream.resource_count*sizeof *native_record.resources);
    mutation_span(native,source_pixels,sizeof source_pixels);
    ++source.width;
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
    --source.width;
    CHECK(traced_draws==draws);
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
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
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    int reused=native->plan_reused;
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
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
        CHECK(rmgui_native_prepare(native,&native_record.stream,&desc)==RMGUI_NATIVE_OK);
        if (frame) CHECK(!native->plan_reused);
        const rmgui__native_quad_t *q=rmgui__native_data(&native->writer,0);
        CHECK(native->writer.runs[0].key.program==RMGUI_NATIVE_PROGRAM_CHEAP &&
            q->rect[0]==native_record.commands[0].rect.x);
        begin_output();
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
        sg_end_pass(); sg_commit();
    }
    result("native-plan-key-domains-and-unchanged-plan-reuse",1);
}

static void parameter_upload_keys(rmgui_native_t *native)
{
    rmgui_native_cancel(native);
    rmgui__gpu_store_begin(native->store);
    native->plan_valid=0;
    native->writer.run_count=1;
    native->writer.instance_count=0;
    native->writer.compact_count=0;
    memset(native->writer.parameters,0,2*sizeof *native->writer.parameters);
    for (unsigned frame=0;frame<6;++frame) {
        native->writer.runs[0]=(rmgui__native_run_t){.key.program=frame==1 ?
            RMGUI_NATIVE_PROGRAM_FIELD : RMGUI_NATIVE_PROGRAM_PAINT};
        native->writer.runs[1]=(rmgui__native_run_t){.key.program=RMGUI_NATIVE_PROGRAM_FIELD};
        native->writer.run_count=frame==2 ? 2 : 1;
        native->writer.parameter_count=frame<3 || frame==5 ? 1 : 2;
        native->writer.parameters[0][0]=frame<2 ? 13.0f : 29.0f;
        memset(&native->pending_stats,0,sizeof native->pending_stats);
        size_t compared=native->store->compared_bytes;
        CHECK(rmgui__native_backend_upload(native)==RMGUI_NATIVE_OK);
        CHECK(native->pending_stats.staging_upload_bytes==
            (frame==1 || frame==4 ? 0 : native->writer.parameter_count*16));
        CHECK(native->store->compared_bytes-compared==
            (frame==1 || frame==2 ? 16u : frame==4 ? 32u : 0u));
        sg_commit();
    }
    native->writer.runs[0].key.program=RMGUI_NATIVE_PROGRAM_BLUR;
    native->writer.parameters[0][0]+=1.0f;
    native->pending_stats.staging_upload_bytes=0;
    CHECK(rmgui__native_backend_upload(native)==RMGUI_NATIVE_OK);
    CHECK(!native->pending_stats.staging_upload_bytes);
    rmgui__gpu_store_cancel(native->store);
    result("native-paint-and-field-parameter-byte-and-length-keys",1);
}

static void byte_record(recording_t *record, unsigned commands, size_t payload)
{
    unsigned char bytes[37];
    memset(bytes,0x6D,sizeof bytes);
    rmgui_target_t target=reset(record,W,H);
    for (unsigned i=0;i<commands;++i)
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){(int)i,3,9,7},color);
    CHECK(payload<=sizeof bytes);
    CHECK(rmgui_target_payload(&target,bytes,payload,1)!=SIZE_MAX);
}

static void byte_stats_transactions(const rmgui_native_desc_t *desc)
{
    rmgui_native_t *a=NULL,*b=NULL;
    CHECK(rmgui_native_create(&a,desc)==RMGUI_NATIVE_OK);
    CHECK(rmgui_native_create(&b,desc)==RMGUI_NATIVE_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    for (unsigned iteration=0;iteration<4;++iteration) {
        unsigned commands=iteration<2 ? 1 : 3;
        size_t payload=iteration<2 ? 17 : 31;
        byte_record(&native_record,commands,payload);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        guard(1);
        CHECK(rmgui_native_prepare(a,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        CHECK(a->plan_reused==(iteration==1 || iteration==3));
        guard(0);
        /* Recorder work while A is pending belongs to neither renderer. */
        byte_record(&native_child,2,37);
        rmgui_target_t noise=rmgui_target_record(&native_child.stream,W,H);
        CHECK(rmgui_target_source(&noise,&source,0)!=UINT32_MAX);
        rmgui_target_discard(&native_child.stream);
        byte_record(&native_child,2,7);
        CHECK(rmgui_target_finish(&native_child.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui_native_prepare(b,&native_child.stream,&frame)==RMGUI_NATIVE_OK);
        rmgui_native_stats_t before=rmgui_native_stats(a);
        begin_output();
        guard(1);
        if (iteration==2) {
            ++native_record.stream.width;
            CHECK(rmgui_native_consume(a)==RMGUI_NATIVE_CHANGED);
            --native_record.stream.width;
            rmgui_native_stats_t after=rmgui_native_stats(a);
            CHECK(!memcmp(&before,&after,sizeof before));
        }
        CHECK(rmgui_native_consume(a)==RMGUI_NATIVE_OK);
        CHECK(rmgui_native_consume(b)==RMGUI_NATIVE_OK);
        guard(0);
        sg_end_pass(); sg_commit();
        rmgui_native_stats_t sa=rmgui_native_stats(a),sb=rmgui_native_stats(b);
        CHECK(sa.hashed_bytes==2*(commands*sizeof(rmgui_draw_command_t)+payload));
        CHECK(sb.hashed_bytes==2*(2*sizeof(rmgui_draw_command_t)+7));
        CHECK(sa.compared_bytes==(iteration==2 ? 2u : 1u)*sizeof(rmgui_draw_stream_t)+
            (iteration ? sizeof(rmgui__native_plan_key_t) : 0));
        CHECK(sb.compared_bytes==sizeof(rmgui_draw_stream_t)+
            (iteration ? sizeof(rmgui__native_plan_key_t) : 0));
    }
    rmgui_native_stats_t before=rmgui_native_stats(a);
    byte_record(&native_record,1,23);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(a,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    rmgui_native_cancel(a);
    rmgui_native_stats_t after=rmgui_native_stats(a);
    CHECK(!memcmp(&before,&after,sizeof before));
    sg_commit();
    byte_record(&native_record,1,29);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    native_record.commands[0].rect.w=16777217;
    CHECK(rmgui_native_prepare(a,&native_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
    after=rmgui_native_stats(a);
    CHECK(!memcmp(&before,&after,sizeof before));
    byte_record(&native_record,1,19);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(a,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    a->store->hashed_bytes=a->store->compared_bytes=SIZE_MAX-1;
    begin_output();
    CHECK(rmgui_native_consume(a)==RMGUI_NATIVE_OK);
    sg_end_pass(); sg_commit();
    CHECK(rmgui_native_stats(a).hashed_bytes==SIZE_MAX);
    CHECK(rmgui_native_stats(a).compared_bytes==SIZE_MAX);
    byte_record(&native_record,1,19);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(a,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    begin_output();
    CHECK(rmgui_native_consume(a)==RMGUI_NATIVE_OK);
    sg_end_pass(); sg_commit();
    CHECK(rmgui_native_stats(a).hashed_bytes==2*(sizeof(rmgui_draw_command_t)+19));
    rmgui_native_release(a); rmgui_native_release(b);
    result("native-byte-stats-source-sizes-warm-miss-isolation-failure-cancel-and-saturation",1);
}

static void byte_failed_consume(rmgui_native_t *native, void *byte)
{
    rmgui_native_stats_t before=rmgui_native_stats(native);
    *(unsigned char *)byte^=1;
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
    *(unsigned char *)byte^=1;
    rmgui_native_stats_t after=rmgui_native_stats(native);
    CHECK(!memcmp(&before,&after,sizeof before));
}

static void byte_stats_resources(const rmgui_native_desc_t *desc)
{
    unsigned char pixels[60],copy[60],other[56],coverage[21],glyph_coverage[15];
    memset(pixels,53,sizeof pixels); memcpy(copy,pixels,sizeof copy);
    memset(other,71,sizeof other); memset(coverage,83,sizeof coverage);
    memset(glyph_coverage,97,sizeof glyph_coverage);
    rmgui_fb_t images[]={{3,5,pixels},{3,5,copy},{3,5,pixels},{7,2,other}};
    rmgui_mask_t shape={3,7,coverage};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,desc)==RMGUI_NATIVE_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    for (unsigned iteration=0;iteration<2;++iteration) {
        byte_record(&native_record,1,0);
        rmgui_target_t target=rmgui_target_record(&native_record.stream,W,H);
        for (unsigned i=0;i<4;++i)
            CHECK(rmgui_target_source(&target,&images[i],0)==i);
        CHECK(rmgui_target_mask(&target,&shape)==4);
        CHECK(rmgui_target_glyph(&target,701,3,11,glyph_coverage,5,3,5,0,0)==5);
        CHECK(native_record.stream.payload_bytes==15);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        guard(1);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        begin_output();
        size_t failed_hashes=0,failed_headers=0;
        if (iteration) {
            byte_failed_consume(native,&native_record.stream.width);
            byte_failed_consume(native,&native_record.resources[0].hash);
            byte_failed_consume(native,native_record.commands[0].data);
            byte_failed_consume(native,native_record.stream.payload);
            failed_headers=4;
            failed_hashes=3*6*sizeof(rmgui_draw_resource_t)+
                2*sizeof(rmgui_draw_command_t)+15;
#ifndef NDEBUG
            byte_failed_consume(native,pixels);
            ++failed_headers;
            failed_hashes+=6*sizeof(rmgui_draw_resource_t)+
                sizeof(rmgui_draw_command_t)+15+60;
#endif
        }
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
        guard(0);
        sg_end_pass(); sg_commit();
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        size_t pinned=0;
#ifndef NDEBUG
        pinned=2*(3*60+56+21);
#endif
        CHECK(stats.hashed_bytes==2*(sizeof(rmgui_draw_command_t)+
            6*sizeof(rmgui_draw_resource_t)+15)+(iteration ? 15u : 30u)+
            6*12*sizeof(uint64_t)+pinned+failed_hashes);
        /* Cold equal-address pending source skips memcmp; warm shadow does not. */
        CHECK(stats.compared_bytes==(1+failed_headers)*sizeof(rmgui_draw_stream_t)+
            (iteration ? 3*60+56+21+sizeof(rmgui__native_plan_key_t) : 60));
        CHECK(stats.image_hits==(iteration ? 5u : 2u));
        CHECK(stats.image_misses==(iteration ? 0u : 3u));
        CHECK(stats.glyph_hits==(iteration ? 1u : 0u));
        CHECK(stats.glyph_misses==(iteration ? 0u : 1u));
        CHECK((stats.image_upload_bytes!=0)==!iteration);
    }
    rmgui_native_release(native);
    CHECK(rmgui_native_create(&native,desc)==RMGUI_NATIVE_OK);
    for (unsigned iteration=0;iteration<3;++iteration) {
        memcpy(copy,pixels,sizeof copy);
        copy[iteration==2 ? sizeof copy-1 : 0]^=1;
        rmgui_fb_t snapshots[]={{3,5,pixels},{3,5,copy},{3,5,pixels}};
        byte_record(&native_record,1,0);
        rmgui_target_t target=rmgui_target_record(&native_record.stream,W,H);
        for (unsigned i=0;i<3;++i)
            CHECK(rmgui_target_source(&target,&snapshots[i],1)==i);
        CHECK(native_record.resources[0].hash==native_record.resources[1].hash);
        CHECK(native_record.stream.payload_bytes==180);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        begin_output();
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
        sg_end_pass(); sg_commit();
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        CHECK(stats.hashed_bytes==2*(sizeof(rmgui_draw_command_t)+
            3*sizeof(rmgui_draw_resource_t)+180)+3*12*sizeof(uint64_t));
        /* First-byte and last-byte inequality both request the complete 60 bytes. */
        CHECK(stats.compared_bytes==sizeof(rmgui_draw_stream_t)+
            (iteration ? 4*60+sizeof(rmgui__native_plan_key_t) : 2*60));
        CHECK(stats.image_hits==(iteration==1 ? 3u : iteration==2 ? 2u : 1u));
        CHECK(stats.image_misses==(iteration==1 ? 0u : iteration==2 ? 1u : 2u));
    }
    rmgui_native_release(native);
    result("native-byte-stats-pinned-mask-glyph-residency-equal-address-and-requested-prefix",1);
}

static void byte_stats_external(const rmgui_native_desc_t *desc)
{
    unsigned char pixels[44];
    memset(pixels,113,sizeof pixels);
    rmgui_fb_t fb={11,1,pixels};
    sg_image image=sg_make_image(&(sg_image_desc){.width=11,.height=1,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.data={pixels,sizeof pixels}});
    sg_view view=sg_make_view(&(sg_view_desc){.texture.image=image});
    rmgui_native_external_t external={.binding={.source=&fb,.image=image,
        .view=view,.width=11,.height=1},.representation=RMGUI_NATIVE_STRAIGHT_RGBA};
    rmgui_native_prepare_desc_t frame={.width=W,.height=H,
        .external_resources=&external,.external_resource_count=1};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,desc)==RMGUI_NATIVE_OK);
    for (unsigned iteration=0;iteration<2;++iteration) {
        byte_record(&native_record,1,0);
        rmgui_target_t target=rmgui_target_record(&native_record.stream,W,H);
        CHECK(rmgui_target_source(&target,&fb,0)==0);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        guard(1);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        begin_output();
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
        guard(0);
        sg_end_pass(); sg_commit();
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        size_t pinned=0;
#ifndef NDEBUG
        pinned=2*sizeof pixels;
#endif
        CHECK(stats.hashed_bytes==2*(sizeof(rmgui_draw_command_t)+
            sizeof(rmgui_draw_resource_t))+pinned);
        CHECK(stats.compared_bytes==sizeof(rmgui_draw_stream_t));
        CHECK(!stats.image_hits && !stats.image_misses && !stats.image_upload_bytes);
    }
    rmgui_native_release(native);
    sg_destroy_view(view); sg_destroy_image(image);
    result("native-byte-stats-external-validation-without-residency-or-plan-key-work",1);
}

static void resource_capacity_and_release(const rmgui_native_desc_t *desc)
{
    rmgui_native_desc_t small=*desc;
    small.storage.resources=1;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&small)==RMGUI_NATIVE_OK);
    rmgui_native_t *original=native;
    small.vertices=0;
    CHECK(rmgui_native_create(&native,&small)==RMGUI_NATIVE_ARGS && native==original);
    fixture(&native_record,&native_child,RMGUI_CMD_GLYPH,0);
    CHECK(native_record.stream.resource_count==2);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    rmgui_native_prepare_desc_t frame={.width=W,.height=H};
    guard(1);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    guard(0);
    CHECK(rmgui_native_status(native).capacity==RMGUI_NATIVE_CAPACITY_RESOURCES);
    CHECK(native_record.stream.phase==2);
    (void)reset(&native_record,W,H);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
    rmgui_native_release(native);
    CHECK(native_record.stream.phase==2);
    result("native-capacity-failure-preserves-output-pointer-and-release-releases-input",1);
}

static void storage_showcase_ramps(void)
{
    rmgui_target_t target=reset(&native_record,W,H);
    rmgui_gradient_stop_t stops[]={{0,{7,19,61,255}},{65535,{231,71,29,255}}};
    CHECK(rmgui_gradient_linear_to(&target,(rmgui_rect_t){0,0,W,H},
        (rmgui_rect_t){1,1,20,17},(rmgui_draw_point_t){0,0},
        (rmgui_draw_point_t){20*65536,0},stops,2,RMGUI_DRAW_MODE_OVER)==0);
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    static showcase_pools_t need,have;
    CHECK(showcase_pools_require(&need,&native_record.stream,NULL,0,W,H));
    CHECK(need.ramp_rows==1);
    have=need;
    need.ramp_rows=7;
    CHECK(!showcase_native_pools_cover(&have,&need));
    CHECK(showcase_pools_union(&have,&need));
    CHECK(have.ramp_rows==7 && showcase_native_pools_cover(&have,&need));
    rmgui_native_storage_desc_t storage=showcase_pools_desc(&have);
    CHECK(storage.gradient_ramp_rows==7);
    have.ramp_rows=0;
    storage=showcase_pools_desc(&have);
    CHECK(storage.gradient_ramp_rows==1);
    (void)reset(&native_record,W,H);
    result("native-storage-showcase-declares-stream-ramp-upper-bound-and-union",1);
}

/* Independent handle-descriptor tally catches omissions as well as agreement
 * between the public query and the committed counters. */
static size_t storage_texture_bytes,storage_buffer_bytes;
static void storage_trace_buffer(const sg_buffer_desc *desc,sg_buffer handle,void *userdata)
{
    (void)desc; (void)userdata;
    storage_buffer_bytes+=sg_query_buffer_desc(handle).size;
}
static void storage_trace_image(const sg_image_desc *desc,sg_image handle,void *userdata)
{
    (void)desc; (void)userdata;
    sg_image_desc d=sg_query_image_desc(handle);
    size_t stride=d.pixel_format==SG_PIXELFORMAT_R8 ? 1 :
        d.pixel_format==SG_PIXELFORMAT_RGBA8 ? 4 :
        d.pixel_format==SG_PIXELFORMAT_RGBA16F ? 8 :
        d.pixel_format==SG_PIXELFORMAT_RGBA32F ? 16 : 0;
    CHECK(stride && d.sample_count==1 && d.num_mipmaps==1 && d.num_slices==1);
    storage_texture_bytes+=(size_t)d.width*(size_t)d.height*stride;
}
static size_t storage_sum(const size_t bytes[RMGUI_NATIVE_MEMORY_CLASSES])
{
    size_t total=0;
    for (unsigned i=0;i<RMGUI_NATIVE_MEMORY_CLASSES;++i) total+=bytes[i];
    return total;
}
static rmgui_native_desc_t storage_scenario(size_t instances,size_t bound)
{
    static const rmgui_native_pool_t images={256,256,8};
    /* The issue does not give its small-pool extents; these are explicit test
     * extents, not a claim to reconstruct the hardware host's declaration. */
    static const rmgui_native_pool_t surfaces[]={
        {1280,800,2},{256,256,1},{192,192,1},{128,128,1},{64,64,1}};
    return (rmgui_native_desc_t){.storage={.instances=instances,.resources=512,
        .image_resources=32,.upload_bytes=4*1024*1024,
        .atlas_width=512,.atlas_height=512,.glyphs=512,
        .resource_width=1280,.resource_height=800,.root_width=1280,.root_height=800,
        .image_pools=&images,.image_pool_count=1,
        .surface_pools=surfaces,.surface_pool_count=sizeof surfaces/sizeof *surfaces,
        .gradient_ramp_rows=bound},
        .vertices=2*instances,.indices=6*instances,.parameters=2*instances,
        .runs=instances,.passes=128,.dependencies=128};
}
static void storage_query_errors(const rmgui_native_desc_t *desc)
{
    size_t bytes[RMGUI_NATIVE_MEMORY_CLASSES],saved[RMGUI_NATIVE_MEMORY_CLASSES];
    for (unsigned i=0;i<RMGUI_NATIVE_MEMORY_CLASSES;++i) bytes[i]=saved[i]=i+17;
    CHECK(rmgui_native_storage_bytes(NULL,16384,bytes)==RMGUI_NATIVE_ARGS);
    CHECK(rmgui_native_storage_bytes(desc,16384,NULL)==RMGUI_NATIVE_ARGS);
    CHECK(rmgui_native_storage_bytes(desc,0,bytes)==RMGUI_NATIVE_ARGS);
    CHECK(rmgui_native_storage_bytes(desc,SIZE_MAX,bytes)==RMGUI_NATIVE_ARGS);
    CHECK(rmgui_native_storage_bytes(desc,512,bytes)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    rmgui_native_desc_t invalid=*desc;
    invalid.parameters=SIZE_MAX;
    CHECK(rmgui_native_storage_bytes(&invalid,16384,bytes)==RMGUI_NATIVE_ARGS);
    invalid=*desc; invalid.storage.glyphs=0;
    CHECK(rmgui_native_storage_bytes(&invalid,16384,bytes)==RMGUI_NATIVE_ARGS);
    invalid=*desc; invalid.storage.image_pool_count=1; invalid.storage.image_pools=NULL;
    CHECK(rmgui_native_storage_bytes(&invalid,16384,bytes)==RMGUI_NATIVE_ARGS);
    rmgui_native_profile_t invalid_profile={.retained_vertex_bytes=3};
    CHECK(rmgui_native_storage_bytes_profile(desc,&invalid_profile,16384,bytes)==RMGUI_NATIVE_ARGS);
    invalid_profile=(rmgui_native_profile_t){.retained_index_bytes=SIZE_MAX};
    CHECK(rmgui_native_storage_bytes_profile(desc,&invalid_profile,16384,bytes)==RMGUI_NATIVE_ARGS);
    CHECK(!memcmp(bytes,saved,sizeof bytes));
}
static void storage_properties(const rmgui_native_desc_t *base)
{
    const size_t budgets[]={1024,16384,132096};
    for (unsigned c=0;c<11;++c) {
        rmgui_native_desc_t desc=c<6 ? storage_scenario(budgets[c/2],c%2 ? 64 : 0) : *base;
        static const rmgui_native_pool_t empty={1,1,0},mask_tiers[]={{17,11,3},{23,7,1}};
        if (c==6) desc.parameters=257;
        if (c==7 || c==8) {
            desc.storage.image_pools=&empty; desc.storage.image_pool_count=1;
            desc.storage.mask_pools=mask_tiers; desc.storage.mask_pool_count=2;
            desc.storage.gradient_ramp_rows=c==7 ? 1 : SIZE_MAX;
        }
        size_t bytes[RMGUI_NATIVE_MEMORY_CLASSES];
        CHECK(rmgui_native_storage_bytes(&desc,(size_t)sg_query_limits().max_image_size_2d,bytes)==RMGUI_NATIVE_OK);
        rmgui_native_profile_t profile={.nearest_only=c==9,.retained_vertex_bytes=c==10 ? 48u : 0u};
        if (c>=9) {
            size_t full=storage_sum(bytes);
            CHECK(rmgui_native_storage_bytes_profile(&desc,&profile,
                (size_t)sg_query_limits().max_image_size_2d,bytes)==RMGUI_NATIVE_OK);
            CHECK(storage_sum(bytes)<full);
        }
        sg_trace_hooks saved=sg_install_trace_hooks(&(sg_trace_hooks){
            .make_buffer=storage_trace_buffer,.make_image=storage_trace_image});
        storage_texture_bytes=storage_buffer_bytes=0;
        rmgui_native_t *native=NULL;
        CHECK(rmgui_native_create_profile(&native,&desc,c>=9 ? &profile : NULL)==RMGUI_NATIVE_OK);
        (void)sg_install_trace_hooks(&saved);
        CHECK(storage_sum(bytes)==storage_texture_bytes+storage_buffer_bytes);
        rmgui_target_t target=reset(&native_record,W,H);
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){1,2,9,11},color);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        rmgui_native_prepare_desc_t frame={.width=W,.height=H,.transparent_initial=1};
        guard(1);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        sg_begin_pass(&(sg_pass){.attachments.colors[0]=output_attachment,
            .action.colors[0].load_action=SG_LOADACTION_CLEAR});
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
        guard(0);
        sg_end_pass(); sg_commit();
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        rmgui_native_high_water_t peak=rmgui_native_high_water(native);
        CHECK(peak.instances==1 && peak.runs==1 && peak.passes==1);
        CHECK(peak.retained_vertex_bytes==48 && peak.retained_index_bytes==0);
        CHECK(storage_sum(stats.gpu_bytes)==storage_sum(bytes));
        CHECK(!memcmp(stats.gpu_bytes,bytes,sizeof bytes));
        CHECK(!memcmp(stats.peak_gpu_bytes,bytes,sizeof bytes));
        CHECK(!stats.allocations && !stats.recreations && !stats.cpu_fallbacks);
        printf("STORAGE instances=%zu bound=%zu query/stats/peak=",desc.storage.instances,desc.storage.gradient_ramp_rows);
        for (unsigned i=0;i<RMGUI_NATIVE_MEMORY_CLASSES;++i)
            printf("%s%zu",i ? "," : "",bytes[i]);
        printf(" textures=%zu buffers=%zu draws=%zu runs=%zu pipeline=%zu bindings=%zu layers=%zu/%zu hashed=%zu compared=%zu\n",
            storage_texture_bytes,storage_buffer_bytes,stats.draws,stats.runs,
            stats.pipeline_changes,stats.binding_changes,stats.layers_rendered,stats.layers_reused,
            stats.hashed_bytes,stats.compared_bytes);
        rmgui_native_release(native);
    }
    result("native-storage-pure-query-handle-tally-and-consumed-class-property",1);
}
static void storage_nearest_profile(void)
{
    rmgui_native_desc_t desc=storage_scenario(1024,64);
    rmgui_native_profile_t profile={.nearest_only=1};
    size_t full[RMGUI_NATIVE_MEMORY_CLASSES],lean[RMGUI_NATIVE_MEMORY_CLASSES];
    CHECK(rmgui_native_storage_bytes(&desc,16384,full)==RMGUI_NATIVE_OK);
    CHECK(rmgui_native_storage_bytes_profile(&desc,&profile,16384,lean)==RMGUI_NATIVE_OK);
    CHECK(full[1]-lean[1]==8*256*256*8);
    CHECK(full[7]-lean[7]==8*256*256*8+1024*96+4096);
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create_profile(&native,&desc,&profile)==RMGUI_NATIVE_OK);
    uint8_t pixel[]={31,63,127,255};
    rmgui_fb_t source={1,1,pixel};
    rmgui_rect_t damage={2,3,1,1};
    rmgui_native_prepare_desc_t frame={.width=W,.height=H,.damage=&damage,.transparent_initial=1};
    for (int i=0;i<4;++i) {
        rmgui_target_t target=reset(&native_record,W,H);
        rmgui_draw_fill_rect_to(&target,(rmgui_rect_t){10,10,10,10},color);
        rmgui_fb_blit_to(&target,&source,2,3);
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_OK);
        if (!i) {
            rmgui_native_cancel(native);
            CHECK(!rmgui_native_high_water(native).instances);
        } else {
            sg_begin_pass(&(sg_pass){.attachments.colors[0]=output_attachment,
                .action.colors[0].load_action=SG_LOADACTION_CLEAR});
            CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
            uint8_t result[4];
            glReadPixels(2,H-4,1,1,GL_RGBA,GL_UNSIGNED_BYTE,result);
            CHECK(!memcmp(result,pixel,4));
            sg_end_pass();
            CHECK(rmgui_native_stats(native).instance_upload_bytes==48);
            rmgui_native_high_water_t peak=rmgui_native_high_water(native);
            CHECK(peak.instances==2 && peak.resources==1 && peak.image_resources==1);
            CHECK(peak.parameters==3 && peak.retained_vertex_bytes==48);
        }
        sg_commit();
    }
    rmgui_target_t target=reset(&native_record,W,H);
    rmgui_fb_blit_filtered_to(&target,&source,(rmgui_rect_t){0,0,1,1},
        (rmgui_rect_t){9,9,5,5},(rmgui_rect_t){0,0,W,H});
    CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
    size_t copies=traced_upload_copies;
    CHECK(rmgui_native_prepare(native,&native_record.stream,&frame)==RMGUI_NATIVE_REFUSED);
    CHECK(rmgui_native_status(native).opcode==RMGUI_CMD_BLIT_FILTERED && copies==traced_upload_copies);
    CHECK(rmgui_native_high_water(native).instances==2);
    rmgui_native_release(native);
    result("native-storage-nearest-only-no-retention-and-damage-high-water",1);
}

static void storage_ramp_bound(const rmgui_native_desc_t *base)
{
    rmgui_native_desc_t desc=*base;
    desc.storage.gradient_ramp_rows=1;
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK);
    for (unsigned iteration=0;iteration<3;++iteration) {
        rmgui_target_t target=reset(&native_record,W,H);
        for (unsigned j=0;j<2;++j) {
            rmgui_gradient_stop_t stops[]={{0,{7,19,61,255}},{65535,{231,71,29,255}}};
            if (iteration==0 || iteration==2) stops[0].color.r+=(uint8_t)j;
            CHECK(rmgui_gradient_linear_to(&target,(rmgui_rect_t){0,0,W,H},
                (rmgui_rect_t){1,(int)j*20,20,17},(rmgui_draw_point_t){0,0},
                (rmgui_draw_point_t){20*65536,0},stops,2,RMGUI_DRAW_MODE_OVER)==0);
        }
        CHECK(rmgui_target_finish(&native_record.stream)==RMGUI_TARGET_OK);
        rmgui_native_prepare_desc_t frame={.width=W,.height=H,.transparent_initial=1};
        size_t draws=traced_draws,copies=traced_upload_copies,pass_count=traced_passes;
        guard(1);
        rmgui_native_result_t got=rmgui_native_prepare(native,&native_record.stream,&frame);
        guard(0);
        if (iteration==1) {
            CHECK(got==RMGUI_NATIVE_OK);
            sg_begin_pass(&(sg_pass){.attachments.colors[0]=output_attachment,
                .action.colors[0].load_action=SG_LOADACTION_CLEAR});
            CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
            sg_end_pass();
        } else {
            CHECK(got==RMGUI_NATIVE_STORAGE_EXHAUSTED);
            CHECK(rmgui_native_status(native).capacity==RMGUI_NATIVE_CAPACITY_GRADIENT_RAMPS);
            CHECK(traced_draws==draws && traced_upload_copies==copies && traced_passes==pass_count);
            CHECK(native_record.stream.phase==2 && !native->ready);
        }
        sg_commit();
    }
    rmgui_native_release(native);
    result("native-storage-ramp-capacity-distinct-exhaustion-duplicate-sharing-and-recovery",1);
}

int main(void)
{
    rmgui_native_desc_t pure=storage_scenario(16384,64);
    storage_query_errors(&pure);
    size_t pure_bytes[RMGUI_NATIVE_MEMORY_CLASSES];
    CHECK(rmgui_native_storage_bytes(&pure,16384,pure_bytes)==RMGUI_NATIVE_OK);
    initialize_pixels();
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256,.pipeline_pool_size=128});
    CHECK(sg_isvalid());
    (void)sg_install_trace_hooks(&(sg_trace_hooks){.draw=trace_draw,.draw_ex=trace_draw_ex,
        .apply_pipeline=trace_pipeline,.begin_pass=trace_pass,.copy_buffer_to_image=trace_upload_copy});
    sg_image output_image=sg_make_image(&(sg_image_desc){.width=W,.height=H,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.sample_count=1,.usage.color_attachment=true});
    output_attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=output_image});
    CHECK(sg_query_view_state(output_attachment)==SG_RESOURCESTATE_VALID);
    rmgui_native_storage_desc_t storage={.instances=8192,.resources=64,.upload_bytes=1024*1024,
        .atlas_width=128,.atlas_height=128,.glyphs=16,.resource_width=128,.resource_height=128};
    rmgui_native_desc_t desc={.storage=storage,.vertices=1024,.indices=2048,
        .parameters=128,.runs=64,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    rmgui_native_desc_t invalid=desc;
    invalid.indices=0;
    CHECK(rmgui_native_create(&native,&invalid)==RMGUI_NATIVE_ARGS && !native);
    invalid=desc; invalid.parameters=SIZE_MAX;
    CHECK(rmgui_native_create(&native,&invalid)==RMGUI_NATIVE_ARGS && !native);
    invalid=desc; invalid.storage.glyphs=0;
    CHECK(rmgui_native_create(&native,&invalid)==RMGUI_NATIVE_ARGS && !native);
    CHECK(rmgui_native_create(&native,&desc)==RMGUI_NATIVE_OK && native);
    CHECK(rmgui_native_status(native).result==RMGUI_NATIVE_ARGS);
    CHECK(rmgui_native_status(NULL).command_index==SIZE_MAX);
    CHECK(rmgui_native_stats(NULL).submissions==0);
    resource_capacity_and_release(&desc);
    capability_matrix(native);
    writer_boundaries(native);
    empty_lifecycle(native);
    malformed_inputs(native);
    sealed_guards(native);
    plan_keys(native);
    parameter_upload_keys(native);
    outline_precision(native);
    outline_pixels(native);
    output_regions(native);
    rmgui_native_release(native);
    outline_capacity(&desc);
    byte_stats_transactions(&desc);
    byte_stats_resources(&desc);
    byte_stats_external(&desc);
    storage_properties(&desc);
    storage_nearest_profile();
    storage_ramp_bound(&desc);
    storage_showcase_ramps();
    rmgui_native_release(NULL);
    sg_destroy_view(output_attachment); sg_destroy_image(output_image);
    CHECK(glGetError()==GL_NO_ERROR && log_errors==0);
    sg_shutdown(); context_close();
    puts("PASS native-skeleton lifecycle/refusal/capacity/store/layout/no-frame-allocation");
    return 0;
}
