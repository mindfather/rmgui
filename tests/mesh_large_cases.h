/* Included by mesh.c to share its asset, image and assertion helpers. */
typedef enum {
    CLIP_FIXTURE_VALID, CLIP_FIXTURE_REST, CLIP_FIXTURE_DUPLICATE_TARGET,
    CLIP_FIXTURE_CUBIC, CLIP_FIXTURE_EXTRA_SAMPLERS
} clip_fixture_t;

static const char clip_unicode_name[] = "Z\xc3\xa9 \xf0\x9f\x9a\x80";

static void make_clip_fixture(glb_t *out, clip_fixture_t variant)
{
    static const float data[] = {
        0,0,0, 1,0,0, 0,1,0,           /* Positions */
        0,0,1, 0,0,1, 0,0,1,           /* Normals */
        0,0, 1,0, 0,1,                 /* UVs */
        0,2, 0,4,                      /* Short and long time tracks */
        3,1,1, 5,1,1,                  /* Short clip translation and scale */
        20,0,0, 28,0,0,                /* Long clip translation */
        0,0,0, 20,0,0, 0,0,0,          /* Cubic spline: in tangent, value, out tangent */
        0,0,0, 28,0,0, 0,0,0
    };
    char animations[1024] = "", json[2048];
    if (variant != CLIP_FIXTURE_REST) {
        int n = snprintf(animations, sizeof animations,
            ",\"animations\":[{\"samplers\":[{\"input\":3,\"output\":5}],\"channels\":["
            "{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}},"
            "{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"scale\"}}]},"
            "{\"name\":\"Z\\u00e9 \\ud83d\\ude80\",\"samplers\":[{\"input\":4,\"output\":6}],"
            "\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}}]},"
            "{\"name\":\"again\",\"samplers\":[{\"input\":3,\"output\":5}],"
            "\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"scale\"}}]},"
            "{\"name\":\"\\u0061gain\",\"samplers\":[{\"input\":3,\"output\":%d%s}%s],"
            "\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}}%s]}]",
            variant == CLIP_FIXTURE_CUBIC ? 7 : 6,
            variant == CLIP_FIXTURE_CUBIC ? ",\"interpolation\":\"CUBICSPLINE\"" : "",
            variant == CLIP_FIXTURE_EXTRA_SAMPLERS ?
                ",{\"input\":3,\"output\":5},{\"input\":4,\"output\":6}" : "",
            variant == CLIP_FIXTURE_DUPLICATE_TARGET ?
                ",{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}}" : "");
        if (n < 0 || (size_t)n >= sizeof animations) exit(1);
    }
    int n = snprintf(json, sizeof json,
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0,\"translation\":[7,0,0],\"scale\":[2,1,1]}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2}}]}],"
        "\"buffers\":[{\"byteLength\":%zu}],\"bufferViews\":["
        "{\"buffer\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":36},"
        "{\"buffer\":0,\"byteOffset\":72,\"byteLength\":24},"
        "{\"buffer\":0,\"byteOffset\":96,\"byteLength\":%zu}],\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[1,1,0]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\",\"min\":[0],\"max\":[2]},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\",\"byteOffset\":8,\"min\":[0],\"max\":[4]},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\",\"byteOffset\":16},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\",\"byteOffset\":40},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":6,\"type\":\"VEC3\",\"byteOffset\":64}]%s}",
        4 * COUNT(data), 4 * COUNT(data) - 96, animations);
    if (n < 0 || (size_t)n >= sizeof json) exit(1);
    uint8_t *binary = begin_glb(out, json, (size_t)n, 4 * COUNT(data));
    for (size_t i = 0; i < COUNT(data); ++i) put_float(binary + 4 * i, data[i]);
}

static void check_clip_table(const rmgui_mesh_clip_t *clips, uint32_t clip_count,
                             uint32_t channel_count, int animated, const char *label)
{
    static const struct {
        const char *name;
        uint32_t first, count;
        float duration;
    } expected[] = {
        {NULL, 0, 2, 2}, {clip_unicode_name, 2, 1, 4},
        {"again", 3, 1, 2}, {"again", 4, 1, 2}
    };
    expect(clip_count == (animated ? COUNT(expected) : 0) &&
           channel_count == (animated ? 5u : 0u) && (!animated || clips),
           label, "wrong clip table or aggregate counts");
    if (!animated || clip_count != COUNT(expected) || !clips) return;
    for (size_t i = 0; i < COUNT(expected); ++i) {
        const char *name = expected[i].name;
        expect(name ? clips[i].name && clips[i].name_length == strlen(name) &&
                      strcmp(clips[i].name, name) == 0
                    : clips[i].name == NULL && clips[i].name_length == 0,
               label, "clip name or file order changed");
        expect(clips[i].first_channel == expected[i].first &&
               clips[i].channel_count == expected[i].count &&
               clips[i].duration == expected[i].duration,
               label, "wrong channel slice or duration");
    }
}

static void check_clip_sample_refusals(rmgui_mesh_instance_t *small,
                                       rmgui_mesh_large_instance_t *large, int animated)
{
    const int past_end = animated ? 4 : 0;
    const int valid = animated ? 1 : RMGUI_MESH_REST;
    const struct { int id; float seconds; } probes[] = {
        {-1, 0}, {RMGUI_MESH_REST - 1, 0}, {past_end, 0},
        {valid, NAN}, {valid, INFINITY}
    };
    size_t small_bytes = small->storage_size, large_bytes = large->storage_size;
    uint8_t *small_before = allocate(small_bytes);
    uint8_t *large_before = allocate(large_bytes);
    memcpy(small_before, small, small_bytes);
    memcpy(large_before, large, large_bytes);
    for (size_t i = 0; i < COUNT(probes); ++i) {
        expect(rmgui_mesh_sample_clip(small, probes[i].id, probes[i].seconds, 1) != RMGUI_MESH_OK &&
               memcmp(small, small_before, small_bytes) == 0,
               "small clip sample refusal", "invalid ID or time accepted or instance changed");
        expect(rmgui_mesh_large_sample_clip(large, probes[i].id, probes[i].seconds, 1) != RMGUI_MESH_OK &&
               memcmp(large, large_before, large_bytes) == 0,
               "large clip sample refusal", "invalid ID or time accepted or instance changed");
    }
    free(large_before);
    free(small_before);
}

static void check_clip_samples(const rmgui_mesh_model_t *small_model,
                               const rmgui_mesh_large_model_t *large_model, int animated)
{
    static const struct {
        int clip;
        float seconds;
        int loop;
        float x, yz, scale;
        const char *label;
    } samples[] = {
        {0, 3, 0, 5, 1, 5, "unnamed clip clamps at its endpoint"},
        {0, 3, 1, 4, 1, 4, "unnamed clip wraps at two seconds"},
        {1, 3, 1, 26, 0, 2, "long clip does not wrap early and resets scale"},
        {1, 5, 1, 22, 0, 2, "long clip wraps at four seconds"},
        {2, 1, 0, 7, 0, 4, "first duplicate by ID resets translation"},
        {3, 1, 0, 24, 0, 2, "second duplicate by ID resets scale"},
        {RMGUI_MESH_REST, 3, 1, 7, 0, 2, "true rest ignores all clips"}
    };
    size_t small_bytes = rmgui_mesh_instance_size(small_model);
    size_t large_bytes = rmgui_mesh_large_instance_size(large_model);
    rmgui_mesh_instance_t *small = allocate(small_bytes);
    rmgui_mesh_large_instance_t *large = allocate(large_bytes);
    memset(small, 0, small_bytes);
    memset(large, 0, large_bytes);
    int small_rc = rmgui_mesh_instance_init(small, small_bytes, small_model);
    int large_rc = rmgui_mesh_large_instance_init(large, large_bytes, large_model);
    expect(small_rc == RMGUI_MESH_OK && large_rc == RMGUI_MESH_OK,
           "clip instances", "initialization refused");
    if (small_rc != RMGUI_MESH_OK || large_rc != RMGUI_MESH_OK) goto done;
    expect(rmgui_mesh_visible(small, 0, 0) == RMGUI_MESH_OK, "small clips", "hide refused");
    expect(rmgui_mesh_large_visible(large, 0, 0) == RMGUI_MESH_OK, "large clips", "hide refused");
    small->uv[0][0] = 0.25f;
    large->uv_offset[0][0] = 0.5f;
    for (size_t i = animated ? 0 : COUNT(samples) - 1; i < COUNT(samples); ++i) {
        if (samples[i].clip == RMGUI_MESH_REST)
            check_clip_sample_refusals(small, large, animated);
        float scale = samples[i].scale, x = samples[i].x, yz = samples[i].yz;
        int clip = samples[i].clip, loop = samples[i].loop;
        float seconds = samples[i].seconds;
        const char *label = samples[i].label;
        expect(rmgui_mesh_sample_clip(small, clip, seconds, loop) == RMGUI_MESH_OK &&
               small->world[0][0] == scale && small->world[0][12] == x &&
               small->world[0][13] == yz && small->world[0][14] == yz,
               label, "small instance pose differs");
        expect(rmgui_mesh_large_sample_clip(large, clip, seconds, loop) == RMGUI_MESH_OK &&
               large->world[0][0] == scale && large->world[0][12] == x &&
               large->world[0][13] == yz && large->world[0][14] == yz,
               label, "large instance pose differs");
        expect(!small->visible[0] && !large->visible[0] &&
               small->uv[0][0] == 0.25f && large->uv_offset[0][0] == 0.5f,
               label, "sampling reset visibility or UV customization");
    }
done:
    free(large);
    free(small);
}

static void check_clip_load_refusals(glb_t *glb, rmgui_mesh_model_t *small, size_t small_bytes,
                                    rmgui_mesh_large_model_t *large, size_t large_bytes)
{
    static const struct {
        clip_fixture_t variant;
        rmgui_mesh_limits_t limits;
        int error;
        const char *label;
    } cases[] = {
        {CLIP_FIXTURE_VALID, {.clips = 3}, RMGUI_MESH_LIMIT, "clip count budget"},
        {CLIP_FIXTURE_VALID, {.channels = 4}, RMGUI_MESH_LIMIT, "aggregate channel budget"},
        {CLIP_FIXTURE_EXTRA_SAMPLERS, {.channels = 5}, RMGUI_MESH_LIMIT, "aggregate sampler budget"},
        {CLIP_FIXTURE_VALID, {.total_keys = 9}, RMGUI_MESH_LIMIT, "aggregate channel key budget"},
        {CLIP_FIXTURE_EXTRA_SAMPLERS, {.total_keys = 10}, RMGUI_MESH_LIMIT, "aggregate sampler key budget"},
        {CLIP_FIXTURE_DUPLICATE_TARGET, {0}, RMGUI_MESH_INVALID, "duplicate target in the last clip"},
        {CLIP_FIXTURE_CUBIC, {0}, RMGUI_MESH_UNSUPPORTED, "cubic interpolation in the last clip"}
    };
    size_t before_bytes = small_bytes > large_bytes ? small_bytes : large_bytes;
    uint8_t *before = allocate(before_bytes);
    memset(before, 0xa5, before_bytes);
    for (size_t i = 0; i < COUNT(cases); ++i) {
        make_clip_fixture(glb, cases[i].variant);
        const rmgui_mesh_limits_t *limits = &cases[i].limits;
        size_t small_size = 0x1234, large_size = 0x1234;
        expect(rmgui_mesh_measure(glb->bytes, glb->length, limits, &small_size) == cases[i].error &&
               small_size == 0x1234, cases[i].label, "small measure returned wrong status or changed output");
        expect(rmgui_mesh_large_measure(glb->bytes, glb->length, limits, &large_size) == cases[i].error &&
               large_size == 0x1234, cases[i].label, "large measure returned wrong status or changed output");
        memcpy(small, before, small_bytes);
        memcpy(large, before, large_bytes);
        int small_rc = rmgui_mesh_load(small, small_bytes, glb->bytes, glb->length, limits);
        int large_rc = rmgui_mesh_large_load(large, large_bytes, glb->bytes, glb->length, limits);
        expect(small_rc == cases[i].error && memcmp(small, before, small_bytes) == 0,
               cases[i].label, "small load returned wrong status or changed arena");
        expect(large_rc == cases[i].error && memcmp(large, before, large_bytes) == 0,
               cases[i].label, "large load returned wrong status or changed arena");
        if (small_rc == RMGUI_MESH_OK) rmgui_mesh_release(small);
        if (large_rc == RMGUI_MESH_OK) rmgui_mesh_large_release(large);
    }
    free(before);
}

static void check_clip_fixtures(void)
{
    static const rmgui_mesh_limits_t limits = {.clips = 4, .channels = 5, .keys = 2, .total_keys = 10};
    glb_t glb;
    for (int animated = 0; animated <= 1; ++animated) {
        make_clip_fixture(&glb, animated ? CLIP_FIXTURE_VALID : CLIP_FIXTURE_REST);
        size_t small_bytes = 0, large_bytes = 0;
        int small_rc = rmgui_mesh_measure(glb.bytes, glb.length, &limits, &small_bytes);
        int large_rc = rmgui_mesh_large_measure(glb.bytes, glb.length, &limits, &large_bytes);
        expect(small_rc == RMGUI_MESH_OK && large_rc == RMGUI_MESH_OK,
               "clip fixture", "measure refused");
        if (small_rc != RMGUI_MESH_OK || large_rc != RMGUI_MESH_OK) continue;
        rmgui_mesh_model_t *small = allocate(small_bytes);
        rmgui_mesh_large_model_t *large = allocate(large_bytes);
        small_rc = rmgui_mesh_load(small, small_bytes, glb.bytes, glb.length, &limits);
        large_rc = rmgui_mesh_large_load(large, large_bytes, glb.bytes, glb.length, &limits);
        expect(small_rc == RMGUI_MESH_OK && large_rc == RMGUI_MESH_OK,
               "clip fixture", "load refused measured storage");
        if (small_rc == RMGUI_MESH_OK && large_rc == RMGUI_MESH_OK) {
            const struct { const char *name; int id; } names[] = {
                {clip_unicode_name, animated ? 1 : -1}, {"again", -1},
                {"z\xc3\xa9 \xf0\x9f\x9a\x80", -1}, {"Z\xc3\xa9", -1},
                {"", -1}, {NULL, -1}
            };
            check_clip_table(small->clips, small->clip_count, small->channel_count, animated,
                             "small clip table");
            check_clip_table(large->clips, large->clip_count, large->channel_count, animated,
                             "large clip table");
            for (size_t i = 0; i < COUNT(names); ++i) {
                expect(rmgui_mesh_clip_find(small, names[i].name) == names[i].id,
                       "small clip lookup", "wrong ID, case sensitivity, or ambiguity handling");
                expect(rmgui_mesh_large_clip_find(large, names[i].name) == names[i].id,
                       "large clip lookup", "wrong ID, case sensitivity, or ambiguity handling");
            }
            check_clip_samples(small, large, animated);
        }
        if (small_rc == RMGUI_MESH_OK) rmgui_mesh_release(small);
        if (large_rc == RMGUI_MESH_OK) rmgui_mesh_large_release(large);
        if (animated) check_clip_load_refusals(&glb, small, small_bytes, large, large_bytes);
        free(large);
        free(small);
    }
}

static uint8_t *large_fixture(uint32_t vertices, uint32_t triangles, int wide, size_t *length)
{
    size_t attribute_bytes = (size_t)vertices * 12;
    size_t index_bytes = (size_t)triangles * (wide ? 12u : 6u);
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
        "{\"bufferView\":2,\"componentType\":%u,\"count\":%u,\"type\":\"SCALAR\"}]}",
        binary_bytes, attribute_bytes, attribute_bytes, attribute_bytes,
        attribute_bytes * 2, index_bytes, vertices, vertices, wide ? 5125u : 5123u, triangles * 3);
    if (n < 0 || (size_t)n >= sizeof json) exit(1);
    size_t json_bytes = ((size_t)n + 3) & ~(size_t)3;
    size_t padded_binary_bytes = (binary_bytes + 3) & ~(size_t)3;
    *length = 28 + json_bytes + padded_binary_bytes;
    uint8_t *bytes = allocate(*length);
    memset(bytes, 0, *length);
    put32(bytes, 0x46546c67u);
    put32(bytes + 4, 2);
    put32(bytes + 8, (uint32_t)*length);
    put32(bytes + 12, (uint32_t)json_bytes);
    put32(bytes + 16, 0x4e4f534au);
    memset(bytes + 20, ' ', json_bytes);
    memcpy(bytes + 20, json, (size_t)n);
    put32(bytes + 20 + json_bytes, (uint32_t)padded_binary_bytes);
    put32(bytes + 24 + json_bytes, 0x004e4942u);
    uint8_t *binary = bytes + 28 + json_bytes;
    for (uint32_t v = 0; v < vertices; ++v) {
        float value = 1;
        memcpy(binary + attribute_bytes + (size_t)v * 12 + 8, &value, sizeof value);
    }
    for (uint32_t i = 0; i < triangles * 3; ++i) {
        uint32_t index = vertices - 3 + i % 3;
        uint8_t *p = binary + attribute_bytes * 2 + (size_t)i * (wide ? 4u : 2u);
        if (wide) put32(p, index);
        else { p[0] = (uint8_t)index; p[1] = (uint8_t)(index >> 8); }
    }
    return bytes;
}

/* Exceeds the former node/mesh/material/channel/key/name and JSON table,
 * token, object-member, depth and byte ceilings in one small scene. */
static uint8_t *metadata_fixture(size_t *length)
{
    enum { CAPACITY = 256 * 1024, NODES = 33, MESHES = 17, MATERIALS = 9,
        CHANNELS = 17, KEYS = 65, RECORDS = 129, BINARY_BYTES = 1112 };
    char *json = allocate(CAPACITY);
    size_t used = 0;
#define APPEND(...) do { \
    int written = snprintf(json + used, CAPACITY - used, __VA_ARGS__); \
    if (written < 0 || (size_t)written >= CAPACITY - used) exit(1); \
    used += (size_t)written; \
} while (0)
    APPEND("{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[");
    for (unsigned i = 0; i < NODES; ++i) APPEND("%s%u", i ? "," : "", i);
    APPEND("]}],\"nodes\":[");
    char name[121]; memset(name, 'a', sizeof name - 1); name[sizeof name - 1] = 0;
    for (unsigned i = 0; i < NODES; ++i)
        APPEND("%s{\"name\":\"%s\",\"mesh\":%u}", i ? "," : "", name, i % MESHES);
    APPEND("],\"meshes\":[");
    for (unsigned i = 0; i < MESHES; ++i)
        APPEND("%s{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1},\"material\":%u}]}",
            i ? "," : "", i % MATERIALS);
    APPEND("],\"materials\":[");
    for (unsigned i = 0; i < MATERIALS; ++i) APPEND("%s{}", i ? "," : "");
    APPEND("],\"buffers\":[{\"byteLength\":%u}],\"bufferViews\":[", (unsigned)BINARY_BYTES);
    for (unsigned i = 0; i < RECORDS; ++i) {
        unsigned offset = i == 1 ? 36 : i == 2 ? 72 : i == 3 ? 332 : 0;
        unsigned bytes = i == 2 ? KEYS * 4 : i == 3 ? KEYS * 12 : 36;
        APPEND("%s{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u}", i ? "," : "", offset, bytes);
    }
    APPEND("],\"accessors\":[");
    for (unsigned i = 0; i < RECORDS; ++i)
        APPEND("%s{\"bufferView\":%u,\"componentType\":5126,\"count\":%u,\"type\":\"%s\"}",
            i ? "," : "", i, i == 2 || i == 3 ? (unsigned)KEYS : 3u, i == 2 ? "SCALAR" : "VEC3");
    APPEND("],\"animations\":[{\"name\":\"Hover\",\"samplers\":[");
    for (unsigned i = 0; i < CHANNELS; ++i)
        APPEND("%s{\"input\":2,\"output\":3}", i ? "," : "");
    APPEND("],\"channels\":[");
    for (unsigned i = 0; i < CHANNELS; ++i)
        APPEND("%s{\"sampler\":%u,\"target\":{\"node\":%u,\"path\":\"translation\"}}",
            i ? "," : "", i, i);
    APPEND("]}],\"extras\":{");
    for (unsigned i = 0; i < 257; ++i) APPEND("%s\"field%u\":0", i ? "," : "", i);
    APPEND(",\"depth\":");
    for (unsigned i = 0; i < 34; ++i) APPEND("[");
    APPEND("0");
    for (unsigned i = 0; i < 34; ++i) APPEND("]");
    APPEND(",\"tokens\":[");
    for (unsigned i = 0; i < 17000; ++i) APPEND("%s0", i ? "," : "");
    APPEND("]}}");
#undef APPEND
    size_t json_bytes = 140000;
    if (used > json_bytes) exit(1);
    *length = 28 + json_bytes + BINARY_BYTES;
    uint8_t *bytes = allocate(*length);
    memset(bytes, 0, *length);
    put32(bytes, 0x46546c67u); put32(bytes + 4, 2); put32(bytes + 8, (uint32_t)*length);
    put32(bytes + 12, (uint32_t)json_bytes); put32(bytes + 16, 0x4e4f534au);
    memset(bytes + 20, ' ', json_bytes); memcpy(bytes + 20, json, used); free(json);
    put32(bytes + 20 + json_bytes, BINARY_BYTES); put32(bytes + 24 + json_bytes, 0x004e4942u);
    uint8_t *binary = bytes + 28 + json_bytes;
    for (unsigned v = 0; v < 3; ++v) put_float(binary + 36 + v * 12 + 8, 1);
    for (unsigned k = 0; k < KEYS; ++k) put_float(binary + 72 + k * 4, (float)k);
    return bytes;
}

static void check_metadata_capacities(void)
{
    size_t length = 0, model_bytes = 0;
    uint8_t *bytes = metadata_fixture(&length);
    int result = rmgui_mesh_measure(bytes, length, NULL, &model_bytes);
    expect(result == RMGUI_MESH_OK, "mesh metadata beyond old bounds", "measurement refused");
    if (result != RMGUI_MESH_OK) { free(bytes); return; }
    rmgui_mesh_model_t *model = allocate(model_bytes);
    uint8_t *before = allocate(model_bytes);
    memset(model, 0xa5, model_bytes); memcpy(before, model, model_bytes);
    static const rmgui_mesh_limits_t budgets[] = {
        {.json_bytes = 131072}, {.json_tokens = 16384}, {.json_depth = 32}, {.json_members = 256},
        {.views = 128}, {.accessors = 128}, {.nodes = 32}, {.meshes = 16},
        {.primitives = 16}, {.materials = 8}, {.channels = 16}, {.keys = 64}, {.name_bytes = 96}
    };
    for (size_t i = 0; i < COUNT(budgets); ++i) {
        size_t unchanged = 0x1234;
        expect(rmgui_mesh_measure(bytes, length, &budgets[i], &unchanged) == RMGUI_MESH_LIMIT && unchanged == 0x1234,
               "caller metadata safety budget", "measure ignored limit or changed output");
        expect(rmgui_mesh_load(model, model_bytes, bytes, length, &budgets[i]) == RMGUI_MESH_LIMIT &&
               memcmp(model, before, model_bytes) == 0,
               "caller metadata refusal transaction", "load ignored limit or modified arena");
    }
    result = rmgui_mesh_load(model, model_bytes, bytes, length, NULL);
    expect(result == RMGUI_MESH_OK, "caller metadata arena", "measured storage refused");
    if (result == RMGUI_MESH_OK) {
        expect(model->node_count == 33 && model->mesh_count == 17 && model->material_count == 9 &&
               model->channel_count == 17 && model->channels[16].key_count == 65 && strlen(model->nodes[32].name) == 120,
               "expanded mesh metadata", "metadata truncated");
        size_t pose_bytes = rmgui_mesh_instance_size(model);
        rmgui_mesh_instance_t *pose = allocate(pose_bytes);
        expect(rmgui_mesh_instance_init(pose, pose_bytes, model) == RMGUI_MESH_OK &&
               rmgui_mesh_sample_clip(pose, 0, 32, 0) == RMGUI_MESH_OK,
               "expanded mesh pose", "more than 32 nodes or 64 keys refused");
        expect(rmgui_mesh_scratch_size(model, 1025, 1, 1) != 0,
               "renderer beyond old dimension", "valid caller-sized dimensions refused");
        free(pose); rmgui_mesh_release(model);
    }
    free(before); free(model); free(bytes);
}

static void check_u16_capacities(void)
{
    size_t wide_length = 0, wide_size = 0x1234;
    uint8_t *wide = large_fixture(3, 1, 1, &wide_length);
    expect(rmgui_mesh_measure(wide, wide_length, NULL, &wide_size) == RMGUI_MESH_UNSUPPORTED &&
           wide_size == 0x1234, "u16 input subset",
           "u32 index accessor accepted or measurement changed on refusal");
    free(wide);
    size_t length = 0, size = 0;
    uint8_t *bytes = large_fixture(9000, 5000, 0, &length);
    expect(rmgui_mesh_measure(bytes, length, NULL, &size) == RMGUI_MESH_OK,
           "u16 geometry beyond old bounds", "measure refused");
    if (!size) { free(bytes); return; }
    rmgui_mesh_model_t *model = allocate(size);
    uint8_t *before = allocate(size);
    memset(model, 0xa5, size); memcpy(before, model, size);
    rmgui_mesh_limits_t limits = {.vertices = 8192};
    expect(rmgui_mesh_load(model, size, bytes, length, &limits) == RMGUI_MESH_LIMIT &&
           memcmp(model, before, size) == 0, "u16 caller vertex policy", "refusal modified arena");
    limits = (rmgui_mesh_limits_t){.triangles = 4096};
    expect(rmgui_mesh_load(model, size, bytes, length, &limits) == RMGUI_MESH_LIMIT &&
           memcmp(model, before, size) == 0, "u16 caller triangle policy", "refusal modified arena");
    expect(rmgui_mesh_load(model, size - 1, bytes, length, NULL) == RMGUI_MESH_STORAGE &&
           memcmp(model, before, size) == 0, "u16 arena refusal", "short arena modified output");
    int loaded = rmgui_mesh_load(model, size, bytes, length, NULL);
    expect(loaded == RMGUI_MESH_OK, "u16 expanded caller arena", "load refused");
    if (loaded == RMGUI_MESH_OK) {
        size_t pose_bytes = rmgui_mesh_instance_size(model);
        rmgui_mesh_instance_t *pose = allocate(pose_bytes);
        uint8_t *pose_before = allocate(pose_bytes);
        memset(pose, 0xa5, pose_bytes); memcpy(pose_before, pose, pose_bytes);
        expect(rmgui_mesh_instance_init(pose, pose_bytes - 1, model) == RMGUI_MESH_STORAGE &&
               memcmp(pose, pose_before, pose_bytes) == 0,
               "u16 pose capacity refusal", "short pose arena modified output");
        int initialized = rmgui_mesh_instance_init(pose, pose_bytes, model);
        expect(initialized == RMGUI_MESH_OK, "u16 expanded pose", "measured pose refused");
        if (initialized == RMGUI_MESH_OK) {
            rmgui_fb_t fb = {0};
            rmgui_mesh_camera_t camera = front_camera();
            rmgui_mesh_style_t style = flat_style();
            size_t scratch_bytes = rmgui_mesh_scratch_size(model, 1025, 1, 1);
            void *scratch = allocate(scratch_bytes);
            expect(rmgui_fb_alloc(&fb, 1025, 1) == 0, "wide caller framebuffer", "allocation failed");
            if (fb.pixels) expect(rmgui_mesh_paint(&fb, (rmgui_rect_t){0,0,1025,1},
                (rmgui_rect_t){0,0,1025,1}, pose, &camera, &style, scratch, scratch_bytes) == RMGUI_MESH_OK,
                "renderer beyond old dimension", "caller-sized paint refused");
            free(scratch); rmgui_fb_free(&fb);
        }
        free(pose_before); free(pose); rmgui_mesh_release(model);
    }
    free(before); free(model); free(bytes);
}

static void check_large_limits(void)
{
    static const struct { uint32_t vertices, triangles; } cases[] = {
        {131072, 1}, {131073, 1}, {3, 65536}, {3, 65537}
    };
    for (size_t c = 0; c < COUNT(cases); ++c) {
        size_t length = 0, measured = 0;
        uint8_t *bytes = large_fixture(cases[c].vertices, cases[c].triangles, 1, &length);
        expect(rmgui_mesh_large_measure(bytes, length, NULL, &measured) == RMGUI_MESH_OK,
               "large geometry measure", "caller-unbounded geometry refused");
        if (!measured) { free(bytes); continue; }
        rmgui_mesh_large_model_t *model = allocate(measured);
        uint8_t *before = allocate(measured);
        memset(model, 0xa5, measured);
        memcpy(before, model, measured);
        expect(rmgui_mesh_large_load(model, measured - 1, bytes, length, NULL) == RMGUI_MESH_STORAGE &&
               memcmp(model, before, measured) == 0,
               "large caller storage refusal", "short arena modified output");
        rmgui_mesh_limits_t limits = {.vertices = cases[c].vertices - 1};
        expect(rmgui_mesh_large_load(model, measured, bytes, length, &limits) == RMGUI_MESH_LIMIT &&
               memcmp(model, before, measured) == 0,
               "large caller vertex refusal", "budget ignored or output changed");
        limits = (rmgui_mesh_limits_t){.triangles = cases[c].triangles > 1 ? cases[c].triangles - 1 : 1};
        if (cases[c].triangles > 1)
            expect(rmgui_mesh_large_load(model, measured, bytes, length, &limits) == RMGUI_MESH_LIMIT &&
                   memcmp(model, before, measured) == 0,
                   "large caller triangle refusal", "budget ignored or output changed");
        int loaded = rmgui_mesh_large_load(model, measured, bytes, length, NULL);
        expect(loaded == RMGUI_MESH_OK, "large geometry beyond old bounds", "valid geometry refused");
        if (loaded == RMGUI_MESH_OK) {
            expect(model->vertex_count == cases[c].vertices &&
                   model->triangle_count == cases[c].triangles &&
                   model->indices[2] == cases[c].vertices - 1 && model->storage_size == measured,
                   "large uint32 indices", "geometry or storage measurement truncated");
            size_t pose_bytes = rmgui_mesh_large_instance_size(model);
            rmgui_mesh_large_instance_t *pose = allocate(pose_bytes);
            memset(pose, 0xa5, pose_bytes);
            expect(rmgui_mesh_large_instance_init(pose, pose_bytes - 1, model) == RMGUI_MESH_STORAGE,
                   "large pose capacity refusal", "short pose storage accepted");
            expect(rmgui_mesh_large_instance_init(pose, pose_bytes, model) == RMGUI_MESH_OK,
                   "large caller pose", "measured pose storage refused");
            free(pose);
            rmgui_mesh_large_release(model);
        }
        free(before); free(model); free(bytes);
    }
}

static void check_large_globe(void)
{
    size_t length = 0;
    uint8_t *bytes = read_asset("start", &length);
    if (!bytes) return;
    size_t model_bytes = 0;
    if (rmgui_mesh_large_measure(bytes, length, NULL, &model_bytes) != RMGUI_MESH_OK) {
        expect(0, "large model measure", "valid asset refused"); free(bytes); return;
    }
    rmgui_mesh_large_model_t *model = allocate(model_bytes);
    rmgui_mesh_large_instance_t *instance = NULL;
    memset(model, 0, model_bytes);
    uint32_t pristine = hash_bytes(2166136261u, model, model_bytes);
    static const rmgui_mesh_limits_t png_budgets[] = {
        {.png_bytes = 1}, {.png_dimension = 1}, {.png_pixels = 1}
    };
    for (size_t i = 0; i < COUNT(png_budgets); ++i)
        expect(rmgui_mesh_large_load(model, model_bytes, bytes, length, &png_budgets[i]) == RMGUI_MESH_LIMIT &&
               hash_bytes(2166136261u, model, model_bytes) == pristine,
               "caller embedded PNG safety limits", "limit ignored or model arena modified");
    int loaded = rmgui_mesh_large_load(model, model_bytes, bytes, length, NULL);
    expect(loaded == RMGUI_MESH_OK, "Earth globe", "delivered GLB refused");
    if (loaded != RMGUI_MESH_OK) goto done;
    size_t legacy_bytes = 0x1234;
    expect(rmgui_mesh_measure(bytes, length, NULL, &legacy_bytes) == RMGUI_MESH_LIMIT &&
           legacy_bytes == 0x1234,
           "u16 exported index ceiling", "more than 65536 exported vertices accepted");
    expect(model->vertex_count == 88435 && model->triangle_count == 48612 &&
           model->primitive_count == 2 && model->draw_count == 2 && model->material_count == 2 &&
           model->atlas.width == 512 && model->atlas.height == 256 &&
           model->atlas_repeat_u && model->atlas_linear && model->clip_count == 1 &&
           model->clips[0].duration == 4,
           "Earth globe contract", "geometry, texture or Hover contract differs");
    if (model->clip_count != 1) goto release;
    const rmgui_mesh_clip_t *clip = &model->clips[0];
    expect(rmgui_mesh_large_node_find(model, "GlobeAxis") >= 0 &&
           rmgui_mesh_large_node_find(model, "GlobeSpin") >= 0 &&
           rmgui_mesh_large_node_find(model, "GlobeSurface") >= 0,
           "Earth globe hierarchy", "named nodes missing");
    instance = allocate(rmgui_mesh_large_instance_size(model));
    expect(rmgui_mesh_large_instance_init(instance, rmgui_mesh_large_instance_size(model), model) == RMGUI_MESH_OK,
           "Earth globe pose", "initialization refused");
    static const float times[] = {0, 0.547f, 1, 2.917f, 4};
    for (size_t t = 0; t < COUNT(times); ++t) {
        double reference[TEST_ORACLE_NODES][16];
        reference_pose(model->nodes, model->node_count, model->channels + clip->first_channel,
                       clip->channel_count, times[t], reference);
        expect(rmgui_mesh_large_sample_clip(instance, 0, times[t], 0) == RMGUI_MESH_OK,
               "globe Hover oracle", "sample refused");
        for (uint32_t n = 0; n < model->node_count; ++n)
            for (int k = 0; k < 16; ++k)
                expect(fabs(instance->world[n][k] - reference[n][k]) < 0.00003,
                       "globe Hover oracle", "TRS/slerp differs from independent oracle");
    }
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
        expect(rmgui_mesh_large_sample_clip(instance, 0, 0, 1) == RMGUI_MESH_OK &&
               rmgui_mesh_large_paint(&rest, rect, rect, instance, &camera, &style,
                                      scratch, scratch_bytes) == RMGUI_MESH_OK,
               "globe rest", "paint refused");
        expect(rmgui_mesh_large_sample_clip(instance, 0, 1, 1) == RMGUI_MESH_OK &&
               rmgui_mesh_large_paint(&hover, rect, rect, instance, &camera, &style,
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
            (size_t)model->index_count * sizeof model->indices[0], model->storage_size,
            instance->storage_size, scratch_bytes);
        free(scratch);
images_done:
        rmgui_fb_free(&hover);
        rmgui_fb_free(&rest);
    }
release:
    rmgui_mesh_large_release(model);
done:
    free(instance);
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
    size_t model_bytes = 0;
    if (rmgui_mesh_large_measure(bytes, length, NULL, &model_bytes) != RMGUI_MESH_OK) {
        expect(0, "large model measure", "valid asset refused"); free(bytes); return;
    }
    rmgui_mesh_large_model_t *model = allocate(model_bytes);
    rmgui_mesh_large_instance_t *instance = NULL;
    memset(model, 0, sizeof *model);
    if (rmgui_mesh_large_load(model, model_bytes, bytes, length, NULL) != RMGUI_MESH_OK) {
        expect(0, "globe benchmark", "load failed");
        goto done;
    }
    instance = allocate(rmgui_mesh_large_instance_size(model));
    if (rmgui_mesh_large_instance_init(instance, rmgui_mesh_large_instance_size(model), model) != RMGUI_MESH_OK) {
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
        if (rmgui_mesh_large_sample_clip(instance, 0, 0, 1) != RMGUI_MESH_OK ||
            rmgui_mesh_large_paint(&cached, rect, rect, instance, &camera, &style,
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
                    if (rmgui_mesh_large_sample_clip(instance, 0, frame / 60.0f, 1) != RMGUI_MESH_OK ||
                        rmgui_mesh_large_paint(&cached, rect, rect, instance, &camera, &style,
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
    free(instance);
    free(model);
    free(bytes);
}
