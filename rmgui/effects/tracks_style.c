#include "tracks_style.h"
#include <limits.h>

#define ONE RMGUI_MOTION_ONE

static int scalar(const rmgui_tracks_t *tracks, uint32_t channel, int base, int *out)
{
    if (base < -32768 || base > 32767)
        return -1;
    *out = rmgui_tracks_number(rmgui_tracks_value(tracks, channel, base * ONE), NULL);
    return 0;
}

static uint8_t component(const rmgui_tracks_t *tracks, uint32_t channel, uint8_t base)
{
    int32_t value = rmgui_tracks_value(tracks, channel, (int32_t)base * ONE / 255);
    if (value <= 0) return 0;
    if (value >= ONE) return 255;
    return (uint8_t)(((int64_t)value * 255 + ONE / 2) / ONE);
}

static rmgui_color_t color(const rmgui_tracks_t *tracks,
    const rmgui_track_property_t *binding, rmgui_color_t base)
{
    return (rmgui_color_t){component(tracks, binding->channel[0], base.r),
        component(tracks, binding->channel[1], base.g),
        component(tracks, binding->channel[2], base.b),
        component(tracks, binding->channel[3], base.a)};
}

int rmgui_tracks_style_field(const rmgui_tracks_t *tracks,
    const rmgui_track_property_t *binding, rmgui_style_snapshot_t *snapshot,
    const rmgui_style_field_t *field)
{
    rmgui_style_value_t authored;
    int value;
    if (!tracks || !tracks->slots || !binding || !snapshot || !field ||
        rmgui_style_value_get(snapshot, field, &authored, NULL, 0) != 0)
        return -1;
    if (field->kind == RMGUI_STYLE_FIELD_KIND_COLOR) {
        (void)rmgui_style_field_set_color(snapshot, field,
            color(tracks, binding, rmgui_style_field_color(snapshot, field)));
        return 0;
    }
    if (scalar(tracks, binding->channel[0], rmgui_style_field_int(snapshot, field), &value) != 0 ||
        value < field->min || value > field->max)
        return -1;
    (void)rmgui_style_field_set_int(snapshot, field, value);
    return 0;
}

static int scaled_bound(int value, int percent)
{
    int64_t magnitude = value < 0 ? -(int64_t)value : value;
    int64_t result = (magnitude * percent + 50) / 100;
    if (result > INT_MAX) result = INT_MAX;
    return value < 0 ? -(int)result : (int)result;
}

int rmgui_tracks_ext_property(const rmgui_tracks_t *tracks,
    const rmgui_track_property_t *binding, const rmgui_style_ext_t *ext,
    rmgui_style_ext_resolved_t *resolved, size_t property_id, int scale_percent)
{
    if (!tracks || !tracks->slots || !binding || !resolved || !resolved->properties ||
        resolved->count > resolved->capacity || scale_percent < 1 || scale_percent > 400)
        return -1;
    const rmgui_style_ext_property_t *descriptor =
        rmgui_style_ext_property(ext, resolved->class_id, property_id);
    if (!descriptor) return -1;
    for (size_t i = 0; i < resolved->count; ++i) {
        rmgui_style_ext_resolved_property_t value = resolved->properties[i];
        if (value.id != property_id) continue;
        if (value.kind == RMGUI_STYLE_EXT_COLOR) {
            if (descriptor->kind != RMGUI_STYLE_EXT_COLOR && descriptor->kind != RMGUI_STYLE_EXT_REFERENCE)
                return -1;
            value.color = color(tracks, binding, value.color);
        } else {
            if (value.kind != RMGUI_STYLE_EXT_INT && value.kind != RMGUI_STYLE_EXT_LENGTH &&
                value.kind != RMGUI_STYLE_EXT_ENUM)
                return -1;
            if (value.kind != descriptor->kind && descriptor->kind != RMGUI_STYLE_EXT_REFERENCE)
                return -1;
            if (scalar(tracks, binding->channel[0], value.integer, &value.integer) != 0)
                return -1;
            if (value.kind == RMGUI_STYLE_EXT_ENUM) {
                if (value.integer < 0 || (size_t)value.integer >= descriptor->enum_count) return -1;
            } else if (descriptor->kind != RMGUI_STYLE_EXT_REFERENCE) {
                int low = descriptor->min, high = descriptor->max;
                if (value.kind == RMGUI_STYLE_EXT_LENGTH) {
                    low = scaled_bound(low, scale_percent);
                    high = scaled_bound(high, scale_percent);
                }
                if (value.integer < low || value.integer > high) return -1;
            }
        }
        resolved->properties[i] = value;
        return 0;
    }
    return -1;
}
