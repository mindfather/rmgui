#include "target_layer.h"

#include <string.h>

static int refuse(rmgui_target_t *parent, const char *operation)
{
    rmgui_target_refuse(parent, operation);
    return -1;
}

static const char *child_tree(const rmgui_draw_stream_t *stream,
    const rmgui_draw_stream_t **ancestors, unsigned depth)
{
    if (stream == NULL)
        return "layer child state";
    for (unsigned i = 0; i < depth; ++i)
        if (ancestors[i] == stream)
            return "layer substream cycle";
    if (depth == 32)
        return "layer substream depth";
    if (stream->status != RMGUI_TARGET_OK || stream->phase != 1)
        return "layer child state";
    ancestors[depth] = stream;
    for (size_t i = 0; i < stream->resource_count; ++i) {
        const rmgui_draw_resource_t *resource = &stream->resources[i];
        if (resource->kind == RMGUI_RESOURCE_SUBSTREAM) {
            const char *error = child_tree(resource->borrowed, ancestors, depth + 1);
            if (error != NULL)
                return error;
        }
    }
    return NULL;
}

int rmgui_layer_composite_to(rmgui_target_t *parent, rmgui_target_t *child,
    rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow)
{
    if (parent == NULL || child == NULL || parent->kind != child->kind)
        return refuse(parent, "layer target kind");
    if (parent->kind == RMGUI_TARGET_CPU) {
        rmgui_layer_t layer = {0};
        return rmgui_layer_composite(&layer, parent->destination.cpu,
            child->destination.cpu, rect, clip, transform, shadow);
    }
    if (parent->kind != RMGUI_TARGET_RECORD || parent->destination.record == NULL)
        return refuse(parent, "layer parent state");
    rmgui_draw_stream_t *stream = parent->destination.record;
    if (stream->status != RMGUI_TARGET_OK)
        return -1;
    if (stream->phase != 0)
        return refuse(parent, "layer parent state");
    if (shadow != NULL && shadow->color.a != 0)
        return refuse(parent, "layer shadow/glow requires bounded procedural resource or GPU blur");
    if (child->destination.record == stream)
        return refuse(parent, "layer substream cycle");

    unsigned char pixel = 0;
    rmgui_fb_t source = {child->width, child->height, &pixel}, destination = {0};
    rmgui_layer_t layer = {0};
    if (rmgui_layer_composite(&layer, &destination, &source,
            rect, clip, transform, shadow) != 0)
        return refuse(parent, "layer geometry or transform");
    if (stream->resource_count >= stream->resource_capacity ||
        stream->resource_count >= UINT32_MAX) {
        if (stream->status == RMGUI_TARGET_OK) {
            stream->status = RMGUI_TARGET_CAPACITY;
            stream->operation = "layer resource capacity";
        }
        return -1;
    }
    rmgui_draw_stream_t *substream = child->destination.record;
    if (substream == NULL)
        return refuse(parent, "layer child state");
    if (substream->phase == 0 && rmgui_target_finish(substream) != RMGUI_TARGET_OK)
        return refuse(parent, "layer child state");
    const rmgui_draw_stream_t *ancestors[32];
    ancestors[0] = stream;
    const char *error = child_tree(substream, ancestors, 1);
    if (error != NULL)
        return refuse(parent, error);

    rmgui_target_layer_args_t arguments = {*transform};
    size_t offset = rmgui_target_payload(parent, &arguments, sizeof arguments,
                                        _Alignof(rmgui_target_layer_args_t));
    if (offset == SIZE_MAX)
        return -1;
    rmgui_draw_command_t *command = rmgui_target_command(parent, RMGUI_CMD_LAYER);
    if (command == NULL)
        return -1;
    rmgui_draw_resource_t resource = {0};
    resource.kind = RMGUI_RESOURCE_SUBSTREAM;
    resource.borrowed = substream;
    resource.width = child->width;
    resource.height = child->height;
    command->resource = (uint32_t)stream->resource_count;
    stream->resources[stream->resource_count++] = resource;
    command->rect = rect;
    command->clip = clip;
    rmgui_target_array_args_t array = {0};
    array.offset = (uint32_t)offset;
    memcpy(command->data, &array, sizeof array);
    return 0;
}
