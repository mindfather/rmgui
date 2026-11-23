#include "mesh_large.h"

#include <float.h>
#include <math.h>
#include <string.h>

static void mesh_quaternion(float q[4])
{
    double length = 0;
    for (int k = 0; k < 4; ++k) {
        if (fabsf(q[k]) < 0.000001f)
            q[k] = 0;
        length += (double)q[k] * q[k];
    }
    double inverse = 1.0 / sqrt(length);
    for (int k = 0; k < 4; ++k)
        q[k] = (float)(q[k] * inverse);
}

static void mesh_channel_value(const rmgui_mesh_channel_t *channel,
                               float time, float value[4])
{
    uint32_t a = 0, b = 0;
    while (b + 1 < channel->key_count && channel->times[b + 1] <= time)
        ++b;
    a = b;
    if (b + 1 < channel->key_count)
        ++b;
    float fraction = 0;
    if (!channel->step && a != b && time > channel->times[a])
        fraction = (time - channel->times[a]) /
                   (channel->times[b] - channel->times[a]);
    if (channel->path != RMGUI_MESH_ROTATION) {
        for (int k = 0; k < 3; ++k)
            value[k] = (float)((1.0 - fraction) * channel->values[a][k] +
                              (double)fraction * channel->values[b][k]);
        return;
    }
    double dot = 0;
    for (int k = 0; k < 4; ++k)
        dot += (double)channel->values[a][k] * channel->values[b][k];
    double sign = dot < 0 ? -1 : 1;
    dot = fabs(dot);
    double left = 1.0 - fraction, right = fraction;
    if (dot < 0.9995) {
        double angle = acos(dot);
        double divisor = sin(angle);
        left = sin((1.0 - fraction) * angle) / divisor;
        right = sin(fraction * angle) / divisor;
    }
    for (int k = 0; k < 4; ++k)
        value[k] = (float)(left * channel->values[a][k] +
                          right * sign * channel->values[b][k]);
    mesh_quaternion(value);
}

static int mesh_local_matrix(float matrix[16], const float t[3],
                             const float q[4], const float s[3])
{
    double x = q[0], y = q[1], z = q[2], w = q[3];
    const double rotation[9] = {
        1 - 2*y*y - 2*z*z, 2*x*y + 2*z*w, 2*x*z - 2*y*w,
        2*x*y - 2*z*w, 1 - 2*x*x - 2*z*z, 2*y*z + 2*x*w,
        2*x*z + 2*y*w, 2*y*z - 2*x*w, 1 - 2*x*x - 2*y*y
    };
    memset(matrix, 0, 16 * sizeof *matrix);
    for (int col = 0; col < 3; ++col)
        for (int row = 0; row < 3; ++row) {
            double v = rotation[col * 3 + row] * s[col];
            if (!isfinite(v) || fabs(v) > FLT_MAX)
                return 0;
            matrix[col * 4 + row] = (float)v;
        }
    for (int k = 0; k < 3; ++k)
        matrix[12 + k] = t[k];
    matrix[15] = 1;
    return 1;
}

static int mesh_world_matrices(const rmgui_mesh_node_t *nodes, uint32_t node_count,
                               const rmgui_mesh_channel_t *channels, uint32_t channel_count,
                               float time, float (*world)[16])
{
    for (uint32_t n = 0; n < node_count; ++n) {
        memcpy(world[n], nodes[n].translation, sizeof nodes[n].translation);
        memcpy(world[n] + 3, nodes[n].rotation, sizeof nodes[n].rotation);
        mesh_quaternion(world[n] + 3);
        memcpy(world[n] + 7, nodes[n].scale, sizeof nodes[n].scale);
        world[n][15] = 0;
    }
    if (time >= 0)
        for (uint32_t c = 0; c < channel_count; ++c) {
            const rmgui_mesh_channel_t *channel = &channels[c];
            float value[4] = {0};
            mesh_channel_value(channel, time, value);
            unsigned offset = channel->path == RMGUI_MESH_TRANSLATION ? 0u :
                              channel->path == RMGUI_MESH_SCALE ? 7u : 3u;
            size_t count = channel->path == RMGUI_MESH_ROTATION ? 4u : 3u;
            memcpy(world[channel->node] + offset, value, count * sizeof *value);
        }
    uint32_t complete = 0;
    for (uint32_t pass = 0; pass < node_count; ++pass) {
        for (uint32_t n = 0; n < node_count; ++n) {
            int parent = nodes[n].parent;
            if (world[n][15] != 0 || (parent >= 0 && world[parent][15] == 0))
                continue;
            float local[16];
            if (!mesh_local_matrix(local, world[n], world[n] + 3, world[n] + 7))
                return 0;
            if (parent < 0) {
                memcpy(world[n], local, sizeof local);
            } else {
                for (int col = 0; col < 4; ++col)
                    for (int row = 0; row < 4; ++row) {
                        double v = 0;
                        for (int k = 0; k < 4; ++k)
                            v += (double)world[parent][k*4+row] * local[col*4+k];
                        if (!isfinite(v) || fabs(v) > FLT_MAX)
                            return 0;
                        world[n][col*4+row] = (float)v;
                    }
            }
            ++complete;
        }
        if (complete == node_count)
            return 1;
    }
    return 0;
}

static void *instance_take(void *storage, size_t *offset, size_t count, size_t size)
{
    size_t align = _Alignof(max_align_t);
    size_t padding = (align - *offset % align) % align;
    if (*offset > SIZE_MAX - padding || count > (SIZE_MAX - *offset - padding) / size) {
        *offset = SIZE_MAX;
        return NULL;
    }
    size_t start = *offset + padding;
    *offset = start + count * size;
    return storage ? (uint8_t *)storage + start : NULL;
}

static size_t instance_layout(void *storage, size_t header, uint32_t nodes,
    uint32_t uv_count, float (**world)[16], float (**scratch)[16],
    float (**uv)[2], uint8_t **visible)
{
    size_t offset = header;
    *world = instance_take(storage, &offset, nodes, sizeof **world);
    *scratch = instance_take(storage, &offset, nodes, sizeof **scratch);
    *uv = instance_take(storage, &offset, uv_count, sizeof **uv);
    *visible = instance_take(storage, &offset, nodes, sizeof **visible);
    return offset == SIZE_MAX ? 0 : offset;
}

size_t rmgui_mesh_instance_size(const rmgui_mesh_model_t *model)
{
    if (!model) return 0;
    rmgui_mesh_instance_t instance;
    return instance_layout(NULL, sizeof instance, model->node_count, model->vertex_count,
        &instance.world, &instance.scratch, &instance.uv, &instance.visible);
}

rmgui_mesh_result_t rmgui_mesh_instance_init(rmgui_mesh_instance_t *out,
    size_t storage_size, const rmgui_mesh_model_t *model)
{
    if (!out || !model || !model->node_count ||
        (uintptr_t)out % _Alignof(max_align_t))
        return RMGUI_MESH_ARGUMENT;
    size_t needed = rmgui_mesh_instance_size(model);
    if (!needed || storage_size < needed) return RMGUI_MESH_STORAGE;
    rmgui_mesh_instance_t instance = {.model = model, .storage_size = needed};
    (void)instance_layout(out, sizeof instance, model->node_count, model->vertex_count,
        &instance.world, &instance.scratch, &instance.uv, &instance.visible);
    if (!mesh_world_matrices(model->nodes, model->node_count, NULL, 0, -1, instance.scratch))
        return RMGUI_MESH_INVALID;
    memcpy(instance.world, instance.scratch, model->node_count * sizeof *instance.world);
    memset(instance.visible, 1, model->node_count);
    for (uint32_t v = 0; v < model->vertex_count; ++v)
        memcpy(instance.uv[v], model->vertices[v].uv, sizeof *instance.uv);
    *out = instance;
    return RMGUI_MESH_OK;
}

int rmgui_mesh_node_find(const rmgui_mesh_model_t *model, const char *name)
{
    if (model == NULL || name == NULL)
        return -1;
    for (uint32_t n = 0; n < model->node_count; ++n)
        if (strcmp(model->nodes[n].name, name) == 0)
            return (int)n;
    return -1;
}

static int mesh_clip_find(const rmgui_mesh_clip_t *clips, uint32_t count, const char *name)
{
    if (!name) return -1;
    const size_t length = strlen(name);
    int found = -1;
    for (uint32_t i = 0; i < count; ++i) {
        if (clips[i].name && clips[i].name_length == length &&
            memcmp(clips[i].name, name, length) == 0) {
            if (found >= 0) return -1;
            found = (int)i;
        }
    }
    return found;
}

static rmgui_mesh_result_t mesh_sample_clip(const rmgui_mesh_node_t *nodes, uint32_t node_count,
    const rmgui_mesh_clip_t *clips, uint32_t clip_count, const rmgui_mesh_channel_t *channels,
    int clip, float seconds, int loop, float (*world)[16], float (*scratch)[16])
{
    if (!isfinite(seconds)) return RMGUI_MESH_ARGUMENT;
    float time = -1;
    uint32_t count = 0;
    if (clip != RMGUI_MESH_REST) {
        if (clip < 0 || (uint32_t)clip >= clip_count) return RMGUI_MESH_ARGUMENT;
        const rmgui_mesh_clip_t *selected = &clips[clip];
        channels += selected->first_channel;
        count = selected->channel_count;
        const float duration = selected->duration;
        if (duration <= 0) time = 0;
        else if (loop) {
            time = fmodf(seconds, duration);
            if (time < 0) time += duration;
        } else {
            time = seconds < 0 ? 0 : seconds > duration ? duration : seconds;
        }
    }
    if (!mesh_world_matrices(nodes, node_count, channels, count, time, scratch))
        return RMGUI_MESH_INVALID;
    memcpy(world, scratch, node_count * sizeof *world);
    return RMGUI_MESH_OK;
}

int rmgui_mesh_clip_find(const rmgui_mesh_model_t *model, const char *name)
{
    return model ? mesh_clip_find(model->clips, model->clip_count, name) : -1;
}

rmgui_mesh_result_t rmgui_mesh_sample_clip(rmgui_mesh_instance_t *instance,
    int clip, float seconds, int loop)
{
    if (!instance || !instance->model) return RMGUI_MESH_ARGUMENT;
    const rmgui_mesh_model_t *model = instance->model;
    return mesh_sample_clip(model->nodes, model->node_count, model->clips, model->clip_count,
                            model->channels, clip, seconds, loop, instance->world, instance->scratch);
}

rmgui_mesh_result_t rmgui_mesh_visible(rmgui_mesh_instance_t *instance,
                                       int node, int visible)
{
    if (instance == NULL || instance->model == NULL || node < 0 ||
        (uint32_t)node >= instance->model->node_count)
        return RMGUI_MESH_ARGUMENT;
    instance->visible[node] = visible != 0;
    return RMGUI_MESH_OK;
}

static void mesh_digit(rmgui_mesh_instance_t *instance, int node, int digit)
{
    const rmgui_mesh_model_t *model = instance->model;
    int mesh = model->nodes[node].mesh;
    for (uint32_t p = 0; p < model->primitive_count; ++p) {
        const rmgui_mesh_primitive_t *primitive = &model->primitives[p];
        if (primitive->mesh != mesh)
            continue;
        float minimum = 1;
        for (uint32_t k = 0; k < primitive->vertex_count; ++k) {
            float u = model->vertices[primitive->first_vertex+k].uv[0];
            if (u < minimum)
                minimum = u;
        }
        int cell = (int)floorf(minimum * 10 + 0.00001f);
        for (uint32_t k = 0; k < primitive->vertex_count; ++k) {
            uint32_t v = primitive->first_vertex + k;
            float local = model->vertices[v].uv[0] * 10 - cell;
            if (local < 0) local = 0;
            if (local > 1) local = 1;
            instance->uv[v][0] = (digit + local) / 10.0f;
        }
    }
}

rmgui_mesh_result_t rmgui_mesh_badge(rmgui_mesh_instance_t *instance, int count)
{
    if (instance == NULL || instance->model == NULL)
        return RMGUI_MESH_ARGUMENT;
    int badge = rmgui_mesh_node_find(instance->model, "NotificationBadge");
    int ones = rmgui_mesh_node_find(instance->model, "BadgeDigitOnes");
    int tens = rmgui_mesh_node_find(instance->model, "BadgeDigitTens");
    if (badge < 0 || ones < 0 || tens < 0)
        return RMGUI_MESH_UNSUPPORTED;
    if (count < 0) count = 0;
    if (count > 99) count = 99;
    instance->visible[badge] = count != 0;
    instance->visible[ones] = 1;
    instance->visible[tens] = count >= 10;
    mesh_digit(instance, ones, count % 10);
    mesh_digit(instance, tens, count / 10);
    return RMGUI_MESH_OK;
}

size_t rmgui_mesh_large_instance_size(const rmgui_mesh_large_model_t *model)
{
    if (!model) return 0;
    rmgui_mesh_large_instance_t instance;
    return instance_layout(NULL, sizeof instance, model->node_count, model->primitive_count,
        &instance.world, &instance.scratch, &instance.uv_offset, &instance.visible);
}

rmgui_mesh_result_t rmgui_mesh_large_instance_init(rmgui_mesh_large_instance_t *out,
    size_t storage_size, const rmgui_mesh_large_model_t *model)
{
    if (!out || !model || !model->node_count ||
        (uintptr_t)out % _Alignof(max_align_t))
        return RMGUI_MESH_ARGUMENT;
    size_t needed = rmgui_mesh_large_instance_size(model);
    if (!needed || storage_size < needed) return RMGUI_MESH_STORAGE;
    rmgui_mesh_large_instance_t instance = {.model = model, .storage_size = needed};
    (void)instance_layout(out, sizeof instance, model->node_count, model->primitive_count,
        &instance.world, &instance.scratch, &instance.uv_offset, &instance.visible);
    if (!mesh_world_matrices(model->nodes, model->node_count, NULL, 0, -1, instance.scratch))
        return RMGUI_MESH_INVALID;
    memcpy(instance.world, instance.scratch, model->node_count * sizeof *instance.world);
    memset(instance.visible, 1, model->node_count);
    memset(instance.uv_offset, 0, model->primitive_count * sizeof *instance.uv_offset);
    *out = instance;
    return RMGUI_MESH_OK;
}

int rmgui_mesh_large_node_find(const rmgui_mesh_large_model_t *model, const char *name)
{
    if (!model || !name) return -1;
    for (uint32_t n = 0; n < model->node_count; ++n)
        if (strcmp(model->nodes[n].name, name) == 0) return (int)n;
    return -1;
}

int rmgui_mesh_large_clip_find(const rmgui_mesh_large_model_t *model, const char *name)
{
    return model ? mesh_clip_find(model->clips, model->clip_count, name) : -1;
}

rmgui_mesh_result_t rmgui_mesh_large_sample_clip(rmgui_mesh_large_instance_t *instance,
    int clip, float seconds, int loop)
{
    if (!instance || !instance->model) return RMGUI_MESH_ARGUMENT;
    const rmgui_mesh_large_model_t *model = instance->model;
    return mesh_sample_clip(model->nodes, model->node_count, model->clips, model->clip_count,
                            model->channels, clip, seconds, loop, instance->world, instance->scratch);
}

rmgui_mesh_result_t rmgui_mesh_large_visible(rmgui_mesh_large_instance_t *instance,
                                            int node, int visible)
{
    if (!instance || !instance->model || node < 0 ||
        (uint32_t)node >= instance->model->node_count) return RMGUI_MESH_ARGUMENT;
    instance->visible[node] = visible != 0;
    return RMGUI_MESH_OK;
}

static void mesh_large_digit(rmgui_mesh_large_instance_t *instance, int node, int digit)
{
    const rmgui_mesh_large_model_t *model = instance->model;
    for (uint32_t p = 0; p < model->primitive_count; ++p) {
        const rmgui_mesh_primitive_t *primitive = &model->primitives[p];
        if (primitive->mesh != model->nodes[node].mesh) continue;
        float minimum = 1;
        for (uint32_t k = 0; k < primitive->vertex_count; ++k) {
            float u = model->vertices[primitive->first_vertex + k].uv[0];
            if (u < minimum) minimum = u;
        }
        int cell = (int)floorf(minimum * 10 + 0.00001f);
        instance->uv_offset[p][0] = (digit - cell) / 10.0f;
    }
}

rmgui_mesh_result_t rmgui_mesh_large_badge(rmgui_mesh_large_instance_t *instance, int count)
{
    if (!instance || !instance->model) return RMGUI_MESH_ARGUMENT;
    int badge = rmgui_mesh_large_node_find(instance->model, "NotificationBadge");
    int ones = rmgui_mesh_large_node_find(instance->model, "BadgeDigitOnes");
    int tens = rmgui_mesh_large_node_find(instance->model, "BadgeDigitTens");
    if (badge < 0 || ones < 0 || tens < 0) return RMGUI_MESH_UNSUPPORTED;
    if (count < 0) count = 0;
    if (count > 99) count = 99;
    instance->visible[badge] = count != 0;
    instance->visible[ones] = 1;
    instance->visible[tens] = count >= 10;
    mesh_large_digit(instance, ones, count % 10);
    mesh_large_digit(instance, tens, count / 10);
    return RMGUI_MESH_OK;
}
