/* Included by native_frame.c: pool ordering and retained-surface pixel oracle. */
static void nf_surface_slots(const rmgui_native_desc_t *base)
{
    rmgui_native_pool_t tiers[]={{16,16,1},{8,8,2},{16,4,1}};
    rmgui_native_storage_desc_t d=base->storage;
    d.surface_pools=tiers; d.surface_pool_count=3; d.retained_surface_slots=2;
    rmgui__gpu_store_t *store=NULL;
    CHECK(rmgui__gpu_store_create(&store,&d)==RMGUI_NATIVE_OK);
    rmgui__gpu_store_begin(store);
    rmgui_draw_stream_t stream={0};
    rmgui_draw_resource_t r={.kind=RMGUI_RESOURCE_SUBSTREAM,.width=5,.height=5};
    rmgui__gpu_slot_id id[5]; size_t index[5];
    for (int i=0;i<3;++i) {
        CHECK(rmgui__gpu_store_bind(store,&stream,&r,&id[i],&index[i])==RMGUI_NATIVE_OK);
        CHECK(store->slots[index[i]].texture.allocated_width==(i<2 ? 8 : 16));
        CHECK(store->slots[index[i]].texture.allocated_height==(i<2 ? 8 : 16));
    }
    r.width=12; r.height=3;
    CHECK(rmgui__gpu_store_bind(store,&stream,&r,&id[3],&index[3])==RMGUI_NATIVE_OK);
    CHECK(store->slots[index[3]].texture.allocated_height==4);
    r.width=r.height=5;
    CHECK(rmgui__gpu_store_bind(store,&stream,&r,&id[4],NULL)==RMGUI_NATIVE_STORAGE_EXHAUSTED);
    CHECK(store->capacity==RMGUI_NATIVE_CAPACITY_IMAGES);
    rmgui__gpu_store_unclaim(store,id[0]);
    CHECK(rmgui__gpu_store_bind(store,&stream,&r,&id[4],&index[4])==RMGUI_NATIVE_OK);
    CHECK(index[4]==index[0]);
    rmgui__gpu_surface_key_t a={{1,5,5,11,0,0,0,0}},b=a,c=a;
    b.word[3]=12; c.word[3]=13;
    rmgui__gpu_store_retain(store,id[4],&a);
    rmgui__gpu_slot_id cached;
    CHECK(rmgui__gpu_store_cached(store,&a,&cached) && cached==id[4]);
    rmgui__gpu_store_retain(store,id[1],&b);
    CHECK(rmgui__gpu_store_cached(store,&a,&cached));
    rmgui__gpu_store_retain(store,id[2],&c);
    CHECK(!rmgui__gpu_store_cached(store,&b,&cached));
    CHECK(store->retained_count==2);
    rmgui__gpu_store_publish(store);
    rmgui__gpu_store_cancel(store); rmgui__gpu_store_begin(store);
    CHECK(rmgui__gpu_store_cached(store,&a,&cached));
    a.word[1]=6; CHECK(!rmgui__gpu_store_cached(store,&a,&cached));
    a.word[1]=5; a.word[3]=14; CHECK(!rmgui__gpu_store_cached(store,&a,&cached));
    rmgui__gpu_store_cancel(store); rmgui__gpu_store_release(store);
    puts("PASS native surface tiers least-area exhaustion release retained LRU extent/content invalidation");
}

static recording nf_surface_children[3];
static void nf_surface_record(int frame, int change, int size, int shadow)
{
    rmgui_target_t root=record_begin(&nf_record,64,56);
    for (int i=0;i<3;++i) {
        int extent=size && i==0 ? 23 : 24;
        rmgui_target_t child=record_begin(&nf_surface_children[i],extent,extent);
        rmgui_draw_fill_rounded_to(&child,(rmgui_rect_t){0,0,extent,extent},5,
            (rmgui_color_t){(uint8_t)(change && i==0 ? 91 : 219),37,143,255});
        rmgui_layer_transform_t t=RMGUI_LAYER_IDENTITY;
        t.opacity=(uint8_t)(204-frame); t.offset_x_q16=16384+frame*8192;
        t.offset_y_q16=8192+frame*4096;
        rmgui_layer_shadow_t s={0,4,{size ? 11 : 12,size ? 11 : 12,size ? 11 : 12,size ? 11 : 12},change ? 6 : 5,
            {0,0,0,102},frame==5 ? RMGUI_DRAW_MODE_ADD : RMGUI_DRAW_MODE_OVER};
        CHECK(rmgui_layer_composite_to(&root,&child,(rmgui_rect_t){i*14,8,extent,extent},
            (rmgui_rect_t){0,0,64,56},&t,shadow ? &s : NULL)==0);
    }
    CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
}

static rmgui_native_stats_t nf_surface_render(rmgui_native_t *native,uint8_t *pixels)
{
    sg_image image=sg_make_image(&(sg_image_desc){.width=64,.height=56,
        .pixel_format=SG_PIXELFORMAT_RGBA8,.usage.color_attachment=true});
    sg_view attachment=sg_make_view(&(sg_view_desc){.color_attachment.image=image});
    rmgui_native_prepare_desc_t frame={.width=64,.height=56,.transparent_initial=1};
    nf_guard(1);
    CHECK(rmgui_native_prepare(native,&nf_record.stream,&frame)==RMGUI_NATIVE_OK);
    sg_begin_pass(&(sg_pass){.attachments.colors[0]=attachment,
        .action.colors[0]={.load_action=SG_LOADACTION_CLEAR,.clear_value={0,0,0,0}}});
    CHECK(rmgui_native_consume(native)==RMGUI_NATIVE_OK);
    glReadPixels(0,0,64,56,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    sg_end_pass(); nf_guard(0);
    rmgui_native_stats_t stats=rmgui_native_stats(native);
    CHECK(stats.cpu_fallbacks==0);
    sg_commit(); sg_destroy_view(attachment); sg_destroy_image(image);
    return stats;
}

static void nf_solid_layers(rmgui_native_t *native)
{
    for (int filter=0;filter<2;++filter) for (int rotate=0;rotate<2;++rotate) {
        for (int reference=0;reference<2;++reference) {
            rmgui_target_t root=record_begin(&nf_record,64,56);
            for (int i=0;i<3;++i) {
                rmgui_target_t child=record_begin(&nf_surface_children[i],24,24);
                rmgui_rect_t box={0,0,24,24};
                rmgui_color_t color={(uint8_t)(21+i*73),41,223,255};
                if (reference) rmgui_draw_fill_rect_to(&child,box,color);
                rmgui_draw_fill_rect_to(&child,box,color);
                rmgui_layer_transform_t t=RMGUI_LAYER_IDENTITY;
                t.filter=filter ? RMGUI_LAYER_FILTER_BILINEAR : RMGUI_LAYER_FILTER_NEAREST;
                t.opacity=183; t.offset_x_q16=16384; t.offset_y_q16=-8192;
                t.rotation_turns_q16=rotate*4000; t.scale_x_q16=81500;
                CHECK(!rmgui_layer_composite_to(&root,&child,(rmgui_rect_t){3+i*14,11,22,24},
                    (rmgui_rect_t){4,2,58,51},&t,NULL));
            }
            CHECK(rmgui_target_finish(&nf_record.stream)==RMGUI_TARGET_OK);
            rmgui_native_stats_t stats=nf_surface_render(native,reference ? nf_standalone : nf_pixels);
            if (reference) {
                CHECK(stats.layers_rendered==3);
                CHECK(!memcmp(nf_pixels,nf_standalone,64u*56u*4u));
            } else CHECK(!stats.layers_rendered && stats.runs==1 && stats.instances==3);
        }
    }
    puts("PASS native solid layers exact cropped transparent edges, transforms and group opacity");
}

static void nf_surface_reuse(const rmgui_native_desc_t *base)
{
    nf_surface_slots(base);
    rmgui_native_pool_t tiers[]={{24,24,4},{96,96,8}};
    for (int shadow=0;shadow<2;++shadow) for (size_t budget=1;budget<=8;budget*=8) {
        rmgui_native_desc_t d=*base;
        d.storage.surface_pools=tiers; d.storage.surface_pool_count=2;
        d.storage.retained_surface_slots=budget;
        d.parameters=1024; d.runs=64; d.passes=32; d.dependencies=32;
        /* One image binding at create: effect state grows every per-binding
         * table to 1+3*dependencies, and layers bind past the original one
         * (texture_slots once stayed at its create size). */
        d.storage.image_resources=shadow ? 1 : 0;
        rmgui_native_t *cached=NULL,*uncached=NULL;
        CHECK(rmgui_native_create(&cached,&d)==RMGUI_NATIVE_OK);
        d.storage.retained_surface_slots=0;
        CHECK(rmgui_native_create(&uncached,&d)==RMGUI_NATIVE_OK);
        if (!shadow && budget==1) nf_solid_layers(uncached);
        for (int frame=0;frame<6;++frame) {
            int change=frame==2 || frame==3,size=frame==4;
            nf_surface_record(frame,change,size,shadow);
            rmgui_native_stats_t stats=nf_surface_render(cached,nf_pixels);
            nf_surface_record(frame,change,size,shadow);
            (void)nf_surface_render(uncached,nf_standalone);
            CHECK(!memcmp(nf_pixels,nf_standalone,64u*56u*4u));
            CHECK(cached->store->retained_count<=budget);
            if (!shadow || budget==8) {
                CHECK(stats.layers_reused>0);
                if (frame==1) CHECK(stats.layers_rendered==0);
                if (frame==2 || frame==4)
                    CHECK(stats.layers_rendered==(budget==1 ? 2u : 1u));
            }
        }
        rmgui_native_release(cached); rmgui_native_release(uncached);
    }
    puts("PASS native retained surfaces dedup transform shadow budget eviction exact-pixels no-fallback");
}
