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
    if (depth == RMGUI_TARGET_LAYER_DEPTH_MAX)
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
        unsigned char mask[64 * 64 * 4];
        rmgui_layer_t layer = {0};
        layer.mask = (rmgui_fb_t){64, 64, mask};
        layer.scale_percent = 400;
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
    if (child->destination.record == stream)
        return refuse(parent, "layer substream cycle");

    if (transform == NULL)
        return refuse(parent, "layer transform");
    unsigned char pixel = 0, mask_pixel = 0;
    rmgui_fb_t source = {child->width, child->height, &pixel}, destination = {0};
    rmgui_layer_t layer = {0};
    layer.mask = (rmgui_fb_t){64, 64, &mask_pixel};
    layer.scale_percent = 400;
    rmgui_layer_transform_t probe = *transform;
    probe.opacity = 0;
    if (rmgui_layer_composite(&layer, &destination, &source,
            rect, clip, &probe, shadow) != 0)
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
    const rmgui_draw_stream_t *ancestors[RMGUI_TARGET_LAYER_DEPTH_MAX];
    ancestors[0] = stream;
    const char *error = child_tree(substream, ancestors, 1);
    if (error != NULL)
        return refuse(parent, error);

    int casts = shadow != NULL && shadow->color.a != 0;
    rmgui_target_layer_shadow_args_t arguments = {0};
    if (transform != NULL)
        arguments.transform = *transform;
    if (casts)
        arguments.shadow = *shadow;
    size_t offset = rmgui_target_payload(parent, &arguments,
        casts ? sizeof arguments : sizeof(rmgui_target_layer_args_t),
        _Alignof(rmgui_target_layer_shadow_args_t));
    if (offset == SIZE_MAX)
        return -1;
    rmgui_draw_command_t *command = rmgui_target_command(parent,
        casts ? RMGUI_CMD_LAYER_SHADOW : RMGUI_CMD_LAYER);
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
    command->flags = (uint16_t)(casts && substream->command_count == 0);
    rmgui_target_array_args_t array = {0};
    array.offset = (uint32_t)offset;
    memcpy(command->data, &array, sizeof array);
    return 0;
}

void rmgui_draw_frame_shadow_to(rmgui_target_t *target, rmgui_rect_t rect,
    rmgui_rect_t clip, int radius, int blur, rmgui_color_t color)
{
    if (target == NULL || rect.w <= 0 || rect.h <= 0 || color.a == 0)
        return;
    if (radius > rect.w / 2) radius = rect.w / 2;
    if (radius > rect.h / 2) radius = rect.h / 2;
    if (radius < 0) radius = 0;
    if (blur < 0) blur = 0;
    if (blur > 64) blur = 64;
    if (target->kind == RMGUI_TARGET_RECORD) {
        rmgui_target_shadow_args_t payload = {radius, blur, color};
        size_t offset = rmgui_target_payload(target, &payload, sizeof payload,
            _Alignof(rmgui_target_shadow_args_t));
        if (offset == SIZE_MAX) return;
        rmgui_draw_command_t *command =
            rmgui_target_command(target, RMGUI_CMD_FRAME_SHADOW);
        if (command == NULL) return;
        command->rect = rect;
        command->clip = clip;
        rmgui_target_array_args_t array = {0};
        array.offset = (uint32_t)offset;
        memcpy(command->data, &array, sizeof array);
        return;
    }
    rmgui_rect_t visible = rmgui_rect_intersect(rect,
        rmgui_rect_intersect(clip,
            (rmgui_rect_t){0, 0, target->width, target->height}));
    if (visible.x == rect.x && visible.y == rect.y &&
        visible.w == rect.w && visible.h == rect.h) {
        rmgui_draw_fill_rounded(target->destination.cpu, rect, radius, color);
        visible.h = 0;
    }
    for (int y = visible.y; y < visible.y + visible.h; ++y) {
        int64_t row = (int64_t)y - rect.y, edge = rect.h - 1 - row;
        int inset = 0;
        if (row < edge) edge = row;
        if (edge < radius) {
            int root = 0;
            int64_t square = (int64_t)radius * radius -
                (radius - edge) * (radius - edge);
            while (root < radius &&
                (int64_t)(root + 1) * (root + 1) <= square)
                ++root;
            inset = radius - root;
        }
        rmgui_draw_fill_rect(target->destination.cpu, rmgui_rect_intersect(
            (rmgui_rect_t){rect.x + inset, y, rect.w - 2 * inset, 1}, visible),
            color);
    }
    if (blur > 0) {
        rmgui_corner_radii_t radii = {radius, radius, radius, radius};
        (void)rmgui_draw_glow_rounded(target->destination.cpu, clip, rect,
            radii, blur, color, RMGUI_DRAW_MODE_OVER);
    }
}
