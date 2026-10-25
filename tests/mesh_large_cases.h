/* Included by mesh.c to share its asset, image and assertion helpers. */
static uint8_t *large_fixture(uint32_t vertices, uint32_t triangles, size_t *length)
{
    size_t attribute_bytes = (size_t)vertices * 12;
    size_t index_bytes = (size_t)triangles * 12;
    size_t binary_bytes = attribute_bytes * 2 + index_bytes;
    char json[2048];
    int n = snprintf(json, sizeof json,
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"indices\":2}]}],"
        "\"buffers\":[{\"byteLength\":%zu}],\"bufferViews\":[{\"buffer\":0,\"byteLength\":%zu},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu},"
        "{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":%u,\"type\":\"VEC3\"},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":%u,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5125,\"count\":%u,\"type\":\"SCALAR\"}]}",
        binary_bytes, attribute_bytes, attribute_bytes, attribute_bytes,
        attribute_bytes * 2, index_bytes, vertices, vertices, triangles * 3);
    if (n < 0 || (size_t)n >= sizeof json) exit(1);
    size_t json_bytes = ((size_t)n + 3) & ~(size_t)3;
    *length = 28 + json_bytes + binary_bytes;
    uint8_t *bytes = allocate(*length);
    memset(bytes, 0, *length);
    put32(bytes, 0x46546c67u);
    put32(bytes + 4, 2);
    put32(bytes + 8, (uint32_t)*length);
    put32(bytes + 12, (uint32_t)json_bytes);
    put32(bytes + 16, 0x4e4f534au);
    memset(bytes + 20, ' ', json_bytes);
    memcpy(bytes + 20, json, (size_t)n);
    put32(bytes + 20 + json_bytes, (uint32_t)binary_bytes);
    put32(bytes + 24 + json_bytes, 0x004e4942u);
    uint8_t *binary = bytes + 28 + json_bytes;
    for (uint32_t v = 0; v < vertices; ++v) {
        float value = 1;
        memcpy(binary + attribute_bytes + (size_t)v * 12 + 8, &value, sizeof value);
    }
    for (uint32_t i = 0; i < triangles * 3; ++i)
        put32(binary + attribute_bytes * 2 + (size_t)i * 4, vertices - 3 + i % 3);
    return bytes;
}

static void check_large_limits(void)
{
    static const struct { uint32_t vertices, triangles; int result; } cases[] = {
        {RMGUI_MESH_LARGE_MAX_VERTICES, 1, RMGUI_MESH_OK},
        {RMGUI_MESH_LARGE_MAX_VERTICES + 1, 1, RMGUI_MESH_LIMIT},
        {3, RMGUI_MESH_LARGE_MAX_TRIANGLES, RMGUI_MESH_OK},
        {3, RMGUI_MESH_LARGE_MAX_TRIANGLES + 1, RMGUI_MESH_LIMIT}
    };
    rmgui_mesh_large_model_t *model = allocate(sizeof *model);
    rmgui_mesh_large_model_t *before = allocate(sizeof *before);
    for (size_t c = 0; c < COUNT(cases); ++c) {
        size_t length = 0, measured = 0x1234;
        uint8_t *bytes = large_fixture(cases[c].vertices, cases[c].triangles, &length);
        memset(model, 0xa5, sizeof *model);
        memcpy(before, model, sizeof *model);
        int result = rmgui_mesh_large_load(model, bytes, length);
        expect(result == cases[c].result, "large geometry boundary", "wrong load result");
        expect(rmgui_mesh_large_measure(bytes, length, &measured) == cases[c].result,
               "large geometry measure boundary", "wrong measure result");
        if (result == RMGUI_MESH_OK) {
            expect(model->vertex_count == cases[c].vertices &&
                   model->triangle_count == cases[c].triangles &&
                   model->indices[2] == cases[c].vertices - 1,
                   "large uint32 indices", "geometry count or high index truncated");
            expect(measured == sizeof *model, "large measure size", "record size differs");
            rmgui_mesh_large_release(model);
        } else {
            expect(memcmp(model, before, sizeof *model) == 0 && measured == 0x1234,
                   "large boundary transaction", "refusal changed output");
        }
        free(bytes);
    }
    uint8_t byte = 0;
    size_t measured = 0x1234;
    memset(model, 0xa5, sizeof *model);
    memcpy(before, model, sizeof *model);
    expect(rmgui_mesh_large_load(model, &byte, RMGUI_MESH_LARGE_MAX_BYTES + 1u) == RMGUI_MESH_LIMIT &&
           memcmp(model, before, sizeof *model) == 0 &&
           rmgui_mesh_large_measure(&byte, RMGUI_MESH_LARGE_MAX_BYTES + 1u, &measured) == RMGUI_MESH_LIMIT &&
           measured == 0x1234, "large bytes new+1", "refusal or transaction differs");
    expect(sizeof(rmgui_mesh_large_instance_t) < 4096,
           "bounded large pose", "instance grew with vertex cap");
    free(before);
    free(model);
}

static void check_large_globe(void)
{
    size_t length = 0;
    uint8_t *bytes = read_asset("start", &length);
    if (!bytes) return;
    rmgui_mesh_large_model_t *model = allocate(sizeof *model);
    rmgui_mesh_large_instance_t instance;
    memset(model, 0, sizeof *model);
    int loaded = rmgui_mesh_large_load(model, bytes, length);
    expect(loaded == RMGUI_MESH_OK, "Earth globe", "delivered GLB refused");
    if (loaded != RMGUI_MESH_OK) goto done;
    rmgui_mesh_model_t *legacy = allocate(sizeof *legacy);
    size_t legacy_bytes = 0x1234;
    expect(rmgui_mesh_measure(bytes, length, &legacy_bytes) == RMGUI_MESH_LIMIT &&
           legacy_bytes == 0x1234,
           "ABI 5 fixed loader", "legacy byte limit changed");
    memset(legacy, 0, sizeof *legacy);
    legacy->node_count = model->node_count;
    legacy->channel_count = model->channel_count;
    memcpy(legacy->nodes, model->nodes, sizeof legacy->nodes);
    memcpy(legacy->channels, model->channels, sizeof legacy->channels);
    expect(model->vertex_count == 88435 && model->triangle_count == 48612 &&
           model->primitive_count == 2 && model->draw_count == 2 && model->material_count == 2 &&
           model->atlas.width == 512 && model->atlas.height == 256 &&
           model->atlas_repeat_u && model->atlas_linear && model->duration == 4,
           "Earth globe contract", "geometry, texture or Hover contract differs");
    expect(rmgui_mesh_large_node_find(model, "GlobeAxis") >= 0 &&
           rmgui_mesh_large_node_find(model, "GlobeSpin") >= 0 &&
           rmgui_mesh_large_node_find(model, "GlobeSurface") >= 0,
           "Earth globe hierarchy", "named nodes missing");
    expect(rmgui_mesh_large_instance_init(&instance, model) == RMGUI_MESH_OK,
           "Earth globe pose", "initialization refused");
    static const float times[] = {0, 0.547f, 1, 2.917f, 4};
    for (size_t t = 0; t < COUNT(times); ++t) {
        double reference[RMGUI_MESH_MAX_NODES][16];
        reference_pose(legacy, times[t], reference);
        expect(rmgui_mesh_large_sample(&instance, times[t], 0) == RMGUI_MESH_OK,
               "globe Hover oracle", "sample refused");
        for (uint32_t n = 0; n < model->node_count; ++n)
            for (int k = 0; k < 16; ++k)
                expect(fabs(instance.world[n][k] - reference[n][k]) < 0.00003,
                       "globe Hover oracle", "TRS/slerp differs from independent oracle");
    }
    free(legacy);
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    style.outline_width = 0;
    static const int sizes[] = {48, 64, 256};
    for (size_t s = 0; s < COUNT(sizes); ++s) {
        int size = sizes[s];
        rmgui_fb_t rest = {0}, hover = {0};
        expect(rmgui_fb_alloc(&rest, size, size) == 0 && rmgui_fb_alloc(&hover, size, size) == 0,
               "globe image buffers", "allocation failed");
        if (!rest.pixels || !hover.pixels) goto images_done;
        size_t scratch_bytes = rmgui_mesh_large_scratch_size(model, size, size, style.supersample);
        void *scratch = allocate(scratch_bytes);
        rmgui_rect_t rect = {0, 0, size, size};
        expect(rmgui_mesh_large_sample(&instance, 0, 1) == RMGUI_MESH_OK &&
               rmgui_mesh_large_paint(&rest, rect, rect, &instance, &camera, &style,
                                      scratch, scratch_bytes) == RMGUI_MESH_OK,
               "globe rest", "paint refused");
        expect(rmgui_mesh_large_sample(&instance, 1, 1) == RMGUI_MESH_OK &&
               rmgui_mesh_large_paint(&hover, rect, rect, &instance, &camera, &style,
                                      scratch, scratch_bytes) == RMGUI_MESH_OK,
               "globe Hover", "paint refused");
        expect(memcmp(rest.pixels, hover.pixels, (size_t)size * size * 4) != 0,
               "globe rotation", "embedded Hover does not change image");
        unsigned coverage = 0;
        for (size_t p = 3; p < (size_t)size * size * 4; p += 4) coverage += rest.pixels[p] != 0;
        expect(coverage > (unsigned)(size * size / 5) && coverage < (unsigned)(size * size),
               "globe silhouette", "empty globe or missing transparent surround");
        char name[64];
        (void)snprintf(name, sizeof name, "start_%d_rest", size);
        pixel_hash = hash_bytes(pixel_hash, name, strlen(name));
        pixel_hash = hash_bytes(pixel_hash, rest.pixels, (size_t)size * size * 4);
        if (dump_directory) {
            write_png(name, &rest);
            (void)snprintf(name, sizeof name, "start_%d_hover", size);
            write_png(name, &hover);
        }
        if (bytes_mode) printf("bytes globe size=%d geometry=%zu model=%zu instance=%zu scratch=%zu\n",
            size, (size_t)model->vertex_count * sizeof model->vertices[0] +
            (size_t)model->index_count * sizeof model->indices[0], sizeof *model,
            sizeof instance, scratch_bytes);
        free(scratch);
images_done:
        rmgui_fb_free(&hover);
        rmgui_fb_free(&rest);
    }
    rmgui_mesh_large_release(model);
done:
    free(model);
    free(bytes);
}

static double large_benchmark_now(void)
{
#ifdef __EMSCRIPTEN__
    return emscripten_get_now();
#else
    static time_t origin;
    struct timespec time;
    if (timespec_get(&time, TIME_UTC) != TIME_UTC) exit(1);
    if (!origin) origin = time.tv_sec;
    return (time.tv_sec - origin) * 1000.0 + time.tv_nsec / 1000000.0;
#endif
}

static void benchmark_large_globe(void)
{
    size_t length = 0;
    uint8_t *bytes = read_asset("start", &length);
    if (!bytes) return;
    rmgui_mesh_large_model_t *model = allocate(sizeof *model);
    memset(model, 0, sizeof *model);
    if (rmgui_mesh_large_load(model, bytes, length) != RMGUI_MESH_OK) {
        expect(0, "globe benchmark", "load failed");
        goto done;
    }
    rmgui_mesh_large_instance_t instance;
    if (rmgui_mesh_large_instance_init(&instance, model) != RMGUI_MESH_OK) {
        expect(0, "globe benchmark", "pose failed");
        goto release;
    }
    rmgui_mesh_camera_t camera = rmgui_mesh_camera_default();
    camera.scale = 2.2f;
    rmgui_mesh_style_t style = rmgui_mesh_style_default();
    style.outline_width = 0;
    style.supersample = 1;
    static const int sizes[] = {72, 84, 96, 144, 168, 192};
    puts("globe,size,state,frames,mean_ms,max_ms");
    for (size_t s = 0; s < COUNT(sizes); ++s) {
        int size = sizes[s];
        rmgui_fb_t fb = {0}, cached = {0};
        if (rmgui_fb_alloc(&fb, size, size) || rmgui_fb_alloc(&cached, size, size)) {
            expect(0, "globe benchmark", "framebuffer failed");
            goto frame_done;
        }
        size_t scratch_size = rmgui_mesh_large_scratch_size(model, size, size, style.supersample);
        void *scratch = allocate(scratch_size);
        rmgui_rect_t rect = {0, 0, size, size};
        if (rmgui_mesh_large_sample(&instance, 0, 1) != RMGUI_MESH_OK ||
            rmgui_mesh_large_paint(&cached, rect, rect, &instance, &camera, &style,
                                   scratch, scratch_size) != RMGUI_MESH_OK) {
            expect(0, "globe benchmark", "rest paint failed");
            free(scratch);
            goto frame_done;
        }
        for (int hover = 0; hover < 2; ++hover) {
            enum { FRAMES = 240 };
            double sum = 0, maximum = 0;
            for (int frame = 0; frame < FRAMES; ++frame) {
                double first = large_benchmark_now();
                if (hover) {
                    rmgui_fb_clear(&cached, (rmgui_color_t){0, 0, 0, 0});
                    if (rmgui_mesh_large_sample(&instance, frame / 60.0f, 1) != RMGUI_MESH_OK ||
                        rmgui_mesh_large_paint(&cached, rect, rect, &instance, &camera, &style,
                                               scratch, scratch_size) != RMGUI_MESH_OK) {
                        expect(0, "globe benchmark", "Hover paint failed");
                        break;
                    }
                }
                rmgui_fb_blit_masked(&fb, &cached, rect, rect, rect, rect, 0,
                                     (rmgui_color_t){255, 255, 255, 255});
                double ms = large_benchmark_now() - first;
                sum += ms;
                if (ms > maximum) maximum = ms;
            }
            printf("globe,%d,%s,%d,%.6f,%.6f\n", size,
                   hover ? "Hover" : "rest_cached", FRAMES, sum / FRAMES, maximum);
        }
        free(scratch);
frame_done:
        rmgui_fb_free(&cached);
        rmgui_fb_free(&fb);
    }
release:
    rmgui_mesh_large_release(model);
done:
    free(model);
    free(bytes);
}
