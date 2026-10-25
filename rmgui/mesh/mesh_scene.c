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
                               float time, float world[RMGUI_MESH_MAX_NODES][16])
{
    float translation[RMGUI_MESH_MAX_NODES][3];
    float rotation[RMGUI_MESH_MAX_NODES][4];
    float scale[RMGUI_MESH_MAX_NODES][3];
    uint8_t ready[RMGUI_MESH_MAX_NODES] = {0};
    for (uint32_t n = 0; n < node_count; ++n) {
        memcpy(translation[n], nodes[n].translation, sizeof translation[n]);
        memcpy(rotation[n], nodes[n].rotation, sizeof rotation[n]);
        mesh_quaternion(rotation[n]);
        memcpy(scale[n], nodes[n].scale, sizeof scale[n]);
    }
    if (time >= 0)
        for (uint32_t c = 0; c < channel_count; ++c) {
            const rmgui_mesh_channel_t *channel = &channels[c];
            float value[4] = {0};
            mesh_channel_value(channel, time, value);
            if (channel->path == RMGUI_MESH_TRANSLATION)
                memcpy(translation[channel->node], value, sizeof translation[0]);
            else if (channel->path == RMGUI_MESH_SCALE)
                memcpy(scale[channel->node], value, sizeof scale[0]);
            else
                memcpy(rotation[channel->node], value, sizeof rotation[0]);
        }
    uint32_t complete = 0;
    for (uint32_t pass = 0; pass < node_count; ++pass) {
        for (uint32_t n = 0; n < node_count; ++n) {
            int parent = nodes[n].parent;
            if (ready[n] || (parent >= 0 && !ready[parent]))
                continue;
            float local[16];
            if (!mesh_local_matrix(local, translation[n], rotation[n], scale[n]))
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
            ready[n] = 1;
            ++complete;
        }
        if (complete == node_count)
            return 1;
    }
    return 0;
}

rmgui_mesh_result_t rmgui_mesh_instance_init(rmgui_mesh_instance_t *out,
                                             const rmgui_mesh_model_t *model)
{
    if (out == NULL || model == NULL || model->node_count == 0 ||
        model->node_count > RMGUI_MESH_MAX_NODES ||
        model->vertex_count > RMGUI_MESH_MAX_VERTICES)
        return RMGUI_MESH_ARGUMENT;
    float world[RMGUI_MESH_MAX_NODES][16];
    if (!mesh_world_matrices(model->nodes, model->node_count, model->channels,
                             model->channel_count, -1, world))
        return RMGUI_MESH_INVALID;
    out->model = model;
    memcpy(out->world, world, model->node_count * sizeof world[0]);
    memset(out->visible, 1, sizeof out->visible);
    for (uint32_t v = 0; v < model->vertex_count; ++v)
        memcpy(out->uv[v], model->vertices[v].uv, sizeof out->uv[v]);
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

rmgui_mesh_result_t rmgui_mesh_sample(rmgui_mesh_instance_t *instance,
                                      float seconds, int loop)
{
    if (instance == NULL || instance->model == NULL || !isfinite(seconds))
        return RMGUI_MESH_ARGUMENT;
    const rmgui_mesh_model_t *model = instance->model;
    float time = seconds;
    if (model->channel_count == 0)
        time = -1;
    else if (model->duration <= 0)
        time = 0;
    else if (loop) {
        time = fmodf(seconds, model->duration);
        if (time < 0)
            time += model->duration;
    } else if (time < 0) {
        time = 0;
    } else if (time > model->duration) {
        time = model->duration;
    }
    float world[RMGUI_MESH_MAX_NODES][16];
    if (!mesh_world_matrices(model->nodes, model->node_count, model->channels,
                             model->channel_count, time, world))
        return RMGUI_MESH_INVALID;
    memcpy(instance->world, world, model->node_count * sizeof world[0]);
    return RMGUI_MESH_OK;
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

rmgui_mesh_result_t rmgui_mesh_large_instance_init(rmgui_mesh_large_instance_t *out,
                                                  const rmgui_mesh_large_model_t *model)
{
    if (!out || !model || !model->node_count ||
        model->node_count > RMGUI_MESH_MAX_NODES ||
        model->channel_count > RMGUI_MESH_MAX_CHANNELS ||
        model->vertex_count > RMGUI_MESH_LARGE_MAX_VERTICES)
        return RMGUI_MESH_ARGUMENT;
    float world[RMGUI_MESH_MAX_NODES][16];
    if (!mesh_world_matrices(model->nodes, model->node_count, model->channels,
                             model->channel_count, -1, world))
        return RMGUI_MESH_INVALID;
    out->model = model;
    memcpy(out->world, world, model->node_count * sizeof world[0]);
    memset(out->visible, 1, sizeof out->visible);
    memset(out->uv_offset, 0, sizeof out->uv_offset);
    return RMGUI_MESH_OK;
}

int rmgui_mesh_large_node_find(const rmgui_mesh_large_model_t *model, const char *name)
{
    if (!model || !name) return -1;
    for (uint32_t n = 0; n < model->node_count; ++n)
        if (strcmp(model->nodes[n].name, name) == 0) return (int)n;
    return -1;
}

rmgui_mesh_result_t rmgui_mesh_large_sample(rmgui_mesh_large_instance_t *instance,
                                           float seconds, int loop)
{
    if (!instance || !instance->model || !isfinite(seconds)) return RMGUI_MESH_ARGUMENT;
    const rmgui_mesh_large_model_t *model = instance->model;
    float time = seconds;
    if (!model->channel_count) time = -1;
    else if (model->duration <= 0) time = 0;
    else if (loop) {
        time = fmodf(seconds, model->duration);
        if (time < 0) time += model->duration;
    } else if (time < 0) time = 0;
    else if (time > model->duration) time = model->duration;
    float world[RMGUI_MESH_MAX_NODES][16];
    if (!mesh_world_matrices(model->nodes, model->node_count, model->channels,
                             model->channel_count, time, world))
        return RMGUI_MESH_INVALID;
    memcpy(instance->world, world, model->node_count * sizeof world[0]);
    return RMGUI_MESH_OK;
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
