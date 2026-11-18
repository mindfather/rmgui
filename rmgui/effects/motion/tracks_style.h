#ifndef RMGUI_TRACKS_STYLE_H
#define RMGUI_TRACKS_STYLE_H
#include "tracks.h"
#include "style_ext.h"

typedef struct { uint32_t channel[4]; } rmgui_track_property_t;
int rmgui_tracks_style_field(const rmgui_tracks_t *tracks,
    const rmgui_track_property_t *binding, rmgui_style_snapshot_t *snapshot,
    const rmgui_style_field_t *field);
int rmgui_tracks_ext_property(const rmgui_tracks_t *tracks,
    const rmgui_track_property_t *binding, const rmgui_style_ext_t *ext,
    rmgui_style_ext_resolved_t *resolved, size_t property_id, int scale_percent);
#endif
