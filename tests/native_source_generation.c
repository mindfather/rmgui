#include "gpu_harness.c"
#include "target_source_internal.h"

static recording_t record;
static unsigned char picture[8][256*256*4], output[1024*800*4];
static rmgui_fb_t pictures[8];
static rmgui_source_stamp_t stamps[8];
static rmgui_draw_command_t fingerprint_commands[COMMANDS];

typedef uint32_t (*source_pin_t)(rmgui_target_t *, const rmgui_fb_t *,
    const rmgui_source_stamp_t *);

static rmgui_target_t scene(unsigned frame, source_pin_t pin)
{
    rmgui_target_t target=reset(&record,1024,800);
    rmgui_rect_t all={0,0,1024,800};
    rmgui_fb_clear_to(&target,(rmgui_color_t){31,67,109,255});
    /* 3200 cells in 16 columns, scrolling through about 200 visible cells. */
    unsigned scroll=frame%11900;
    unsigned first=(scroll/64)*16;
    for (unsigned i=first;i<3200 && i<first+208;++i) {
        rmgui_rect_t dst={(int)(i%16)*64,(int)(i/16)*64-(int)scroll,64,64};
        if (dst.y>=800 || dst.y+64<=0) continue;
        if (pin) CHECK(pin(&target,&pictures[i%8],&stamps[i%8])!=UINT32_MAX);
        rmgui_fb_composite_to(&target,&pictures[i%8],(rmgui_rect_t){0,0,256,256},
            dst,all,dst,0,NULL,dst,0,(rmgui_color_t){255,255,255,255});
    }
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_OK);
    return target;
}

static void refusals(void)
{
    rmgui_source_stamp_t zero={0,1}, valid={901,1};
    rmgui_target_t t=reset(&record,1024,800);
    CHECK(rmgui_target_source_stamped(&t,&pictures[0],NULL)==UINT32_MAX);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_INVALID);
    t=reset(&record,1024,800);
    CHECK(rmgui_target_source_stamped(&t,&pictures[0],&zero)==UINT32_MAX);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_INVALID);
    t=reset(&record,1024,800);
    CHECK(rmgui_target_source(&t,&pictures[0],0)==0);
    CHECK(rmgui_target_source_stamped(&t,&pictures[0],&valid)==UINT32_MAX);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_INVALID);
    t=reset(&record,1024,800);
    CHECK(rmgui_target_source_stamped(&t,NULL,&valid)==UINT32_MAX);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_INVALID);
    t=reset(&record,1024,800);
    zero=(rmgui_source_stamp_t){901,0};
    CHECK(rmgui_target_source_stamped(&t,&pictures[0],&zero)==UINT32_MAX);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_INVALID);
    t=reset(&record,1024,800);
    record.stream.resource_capacity=0;
    CHECK(rmgui_target_source_stamped(&t,&pictures[0],&valid)==UINT32_MAX);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_CAPACITY);
    unsigned char coverage[4]={1,2,3,4};
    rmgui_mask_t shape={2,2,coverage};
    t=reset(&record,1024,800);
    CHECK(rmgui_target_mask_stamped(&t,&shape,&valid)==0);
    CHECK(rmgui_target_mask_stamped(&t,&shape,&valid)==0);
    CHECK(rmgui_target_mask(&t,&shape)==0);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_OK);
    ++valid.generation;
    CHECK(rmgui__target_validate_stream(&record.stream)==RMGUI_TARGET_RESOURCE_CHANGED);
    rmgui_target_discard(&record.stream);
    t=reset(&record,1024,800);
    CHECK(rmgui_target_source_stamped(&t,&pictures[0],&valid)==0);
    CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_OK);
    picture[0][0]^=1;
#if RMGUI_VERIFY_PINNED_SOURCES
    CHECK(rmgui__target_validate_stream(&record.stream)==RMGUI_TARGET_RESOURCE_CHANGED);
#else
    CHECK(rmgui__target_validate_stream(&record.stream)==RMGUI_TARGET_OK);
#endif
    picture[0][0]^=1;
    rmgui_target_discard(&record.stream);
}

static uint64_t render(rmgui_native_t *native, unsigned frame, source_pin_t pin,
    rmgui_native_stats_t *stats)
{
    (void)scene(frame,pin);
    rmgui_native_prepare_desc_t desc={.width=1024,.height=800};
    CHECK(rmgui_native_prepare(native,&record.stream,&desc)==RMGUI_NATIVE_OK);
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    glReadPixels(0,0,1024,800,GL_RGBA,GL_UNSIGNED_BYTE,output);
    sg_end_pass(); sg_commit();
    *stats=rmgui_native_stats(native);
    uint64_t hash=UINT64_C(14695981039346656037);
    for (size_t i=0;i<sizeof output;++i) hash=(hash^output[i])*UINT64_C(1099511628211);
    return hash;
}

static void mask_revisions(rmgui_native_t *native)
{
    unsigned char coverage[4]={17,91,143,229};
    rmgui_mask_t shape={2,2,coverage};
    rmgui_source_stamp_t stamp={9001,1};
    rmgui_native_stats_t cold={0};
    for (unsigned iteration=0;iteration<3;++iteration) {
        if (iteration==2) { coverage[0]^=127; ++stamp.generation; }
        rmgui_target_t t=reset(&record,1024,800);
        CHECK(rmgui_target_mask_stamped(&t,&shape,&stamp)==0);
        rmgui_mask_fill_to(&t,(rmgui_rect_t){0,0,8,8},(rmgui_rect_t){0,0,1024,800},
            &shape,(rmgui_color_t){255,127,63,255});
        CHECK(rmgui_target_finish(&record.stream)==RMGUI_TARGET_OK);
        rmgui_native_prepare_desc_t frame={.width=1024,.height=800};
        CHECK(rmgui_native_prepare(native,&record.stream,&frame)==RMGUI_NATIVE_OK);
        begin_output();
        CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
        sg_end_pass(); sg_commit();
        rmgui_native_stats_t stats=rmgui_native_stats(native);
        CHECK(stats.image_hits==(iteration==1 ? 1u : 0u));
        CHECK(stats.image_misses==(iteration==1 ? 0u : 1u));
        CHECK((stats.image_upload_bytes!=0)==(iteration!=1));
        if (!iteration) cold=stats;
#if !RMGUI_VERIFY_PINNED_SOURCES
        if (iteration==1) CHECK(cold.hashed_bytes-stats.hashed_bytes==sizeof coverage);
#else
        (void)cold;
#endif
    }
}

static void owned_revisions(rmgui_native_t *native, uint64_t expected)
{
    rmgui_native_stats_t stats;
    rmgui_native_prepare_desc_t frame={.width=1024,.height=800};
    CHECK(render(native,0,rmgui__target_source_owned,&stats)==expected);
    CHECK(render(native,0,rmgui__target_source_owned,&stats)==expected);
    CHECK(stats.image_hits==8 && !stats.image_misses && !stats.image_upload_bytes);
#if RMGUI_OWNED_SOURCE_FAST_PATH || !RMGUI_VERIFY_PINNED_SOURCES
    CHECK(stats.hashed_bytes<sizeof picture && stats.compared_bytes<sizeof picture);
#else
    CHECK(stats.hashed_bytes>=2*sizeof picture);
#endif
    (void)scene(0,rmgui__target_source_owned);
    CHECK(rmgui_native_prepare(native,&record.stream,&frame)==RMGUI_NATIVE_OK);
    ++stamps[0].generation;
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
    --stamps[0].generation;
#if RMGUI_VERIFY_PINNED_SOURCES && !RMGUI_OWNED_SOURCE_FAST_PATH
    picture[0][0]^=1;
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
    picture[0][0]^=1;
#endif
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    sg_end_pass(); sg_commit();
    /* Use content not already resident from the public-pin test above. */
    picture[0][0]^=63; ++stamps[0].generation;
    CHECK(render(native,0,rmgui__target_source_owned,&stats)!=expected);
    CHECK(stats.image_misses==1 && stats.image_upload_bytes);
}

int main(int argc, char **argv)
{
    unsigned frames=argc>1 ? (unsigned)strtoul(argv[1],NULL,10) : 4;
    CHECK(frames>=2);
    for (unsigned s=0;s<8;++s) {
        pictures[s]=(rmgui_fb_t){256,256,picture[s]};
        stamps[s]=(rmgui_source_stamp_t){1000+s,1};
        for (unsigned i=0;i<256*256;++i) {
            picture[s][i*4]=(unsigned char)(i+s*17);
            picture[s][i*4+1]=(unsigned char)(i/256+s*29);
            picture[s][i*4+2]=(unsigned char)(i/17+s*41);
            picture[s][i*4+3]=255;
        }
    }
    refusals();
    CHECK(context_open());
    sg_setup(&(sg_desc){.environment.defaults={.color_format=SG_PIXELFORMAT_RGBA8,
        .depth_format=SG_PIXELFORMAT_NONE,.sample_count=1},.logger.func=logger,
        .image_pool_size=512,.view_pool_size=1024,.buffer_pool_size=256,.pipeline_pool_size=128});
    sg_image image=sg_make_image(&(sg_image_desc){.width=1024,.height=800,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    output_attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    rmgui_native_desc_t d={.storage={.instances=512,.resources=32,.upload_bytes=4*1024*1024,
        .atlas_width=64,.atlas_height=64,.glyphs=4,.resource_width=256,.resource_height=256},
        .vertices=128,.indices=256,.parameters=4096,.runs=512,.passes=32,.dependencies=32};
    rmgui_native_t *native=NULL;
    CHECK(rmgui_native_create(&native,&d)==RMGUI_NATIVE_OK);
    mask_revisions(native);
    (void)scene(0,rmgui_target_source_stamped);
    size_t command_bytes=record.stream.command_count*sizeof *record.commands;
    memcpy(fingerprint_commands,record.commands,command_bytes);
    size_t payload_bytes=record.stream.payload_bytes;
    rmgui_target_discard(&record.stream);
    (void)scene(0,NULL);
    CHECK(record.stream.command_count*sizeof *record.commands==command_bytes);
    CHECK(record.stream.payload_bytes==payload_bytes);
    CHECK(!memcmp(fingerprint_commands,record.commands,command_bytes));
    rmgui_target_discard(&record.stream);
    rmgui_native_stats_t cold,warm;
    uint64_t checksum=render(native,0,rmgui_target_source_stamped,&cold);
    for (unsigned f=1;f<frames;++f) checksum^=render(native,f,rmgui_target_source_stamped,&warm);
    CHECK(warm.image_hits==8 && !warm.image_misses && !warm.image_upload_bytes);
    size_t pixel_bytes=sizeof picture;
#if RMGUI_VERIFY_PINNED_SOURCES
    CHECK(warm.hashed_bytes>=2*pixel_bytes);
#else
    CHECK(cold.hashed_bytes-warm.hashed_bytes==pixel_bytes);
    CHECK(warm.hashed_bytes<pixel_bytes);
#endif
    uint64_t before=render(native,0,rmgui_target_source_stamped,&warm);
    picture[0][0]^=127; ++stamps[0].generation;
    uint64_t changed=render(native,0,rmgui_target_source_stamped,&cold);
    CHECK(cold.image_misses==1 && cold.image_upload_bytes && changed!=before);
#if !RMGUI_VERIFY_PINNED_SOURCES
    CHECK(cold.hashed_bytes-warm.hashed_bytes==sizeof picture[0]);
#endif
    rmgui_native_t *compat=NULL;
    CHECK(rmgui_native_create(&compat,&d)==RMGUI_NATIVE_OK);
    CHECK(render(compat,0,NULL,&warm)==changed);
    rmgui_native_release(compat);
    picture[0][0]^=127; ++stamps[0].generation;
    (void)render(native,0,rmgui_target_source_stamped,&cold);
    (void)render(native,1,rmgui_target_source_stamped,&warm);
    /* Stamp/header guards are still active between prepare and consume. */
    (void)scene(0,rmgui_target_source_stamped);
    rmgui_native_prepare_desc_t frame={.width=1024,.height=800};
    CHECK(rmgui_native_prepare(native,&record.stream,&frame)==RMGUI_NATIVE_OK);
    ++stamps[0].generation;
    begin_output();
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
    --stamps[0].generation;
#if RMGUI_VERIFY_PINNED_SOURCES
    picture[0][0]^=1;
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_CHANGED);
    picture[0][0]^=1;
#endif
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    sg_end_pass(); sg_commit();
    printf("source-generation frames=%u verify=%d hashed_bytes=%zu compared_bytes=%zu image_hits=%zu image_misses=%zu checksum=%016llx\n",
        frames,
        RMGUI_VERIFY_PINNED_SOURCES,
        warm.hashed_bytes,warm.compared_bytes,warm.image_hits,warm.image_misses,
        (unsigned long long)checksum);
    owned_revisions(native,before);
    rmgui_native_release(native);
    sg_destroy_view(output_attachment); sg_destroy_image(image);
    CHECK(glGetError()==GL_NO_ERROR && !log_errors);
    sg_shutdown(); context_close();
    return 0;
}
