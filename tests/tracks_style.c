#include "rmgui/tracks_style.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define ONE RMGUI_MOTION_ONE
static uint32_t digest = 2166136261u;
static void hash(int value)
{
    for (unsigned i = 0; i < 4; ++i)
        digest = (digest ^ ((uint32_t)value >> (8 * i) & 255u)) * 16777619u;
}
static void check_projection(void)
{
    rmgui_track_t slots[4];
    rmgui_track_event_t events[4];
    rmgui_tracks_t tracks;
    const rmgui_track_property_t binding = {{1000,1001,1002,1003}};
    rmgui_track_spec_t specs[4] = {{0}};
    rmgui_style_snapshot_t snapshot = *rmgui_style_builtin();
    const rmgui_style_field_t *radius = rmgui_style_schema_find("progress", "radius");
    const rmgui_style_field_t *accent = rmgui_style_schema_find("colors", "accent");
    assert(radius && accent);
    assert(rmgui_tracks_init(&tracks, slots, 4, events, 4) == 0);
    for (unsigned i = 0; i < 4; ++i) {
        specs[i].channel = binding.channel[i];
        specs[i].duration_ms = 100;
        specs[i].to_q16 = ONE;
        specs[i].hold = 1;
    }
    assert(rmgui_tracks_play(&tracks, specs, 4, RMGUI_TRACK_PARALLEL, NULL) == 0);
    rmgui_style_ext_class_t classes[1];
    rmgui_style_ext_slot_t storage[3];
    rmgui_style_ext_t ext;
    const rmgui_style_ext_property_t descriptors[] = {
        {"radius",RMGUI_STYLE_EXT_LENGTH,0,10,NULL,0},
        {"ink",RMGUI_STYLE_EXT_COLOR,0,0,NULL,0},
        {"mode",RMGUI_STYLE_EXT_ENUM,0,0,(const char *const[]){"a","b"},2}};
    const rmgui_style_ext_value_t defaults[] = {
        {.kind=RMGUI_STYLE_EXT_LENGTH,.integer=4},
        {.kind=RMGUI_STYLE_EXT_COLOR,.color={20,30,40,255}},
        {.kind=RMGUI_STYLE_EXT_ENUM,.integer=0}};
    size_t class_id;
    assert(rmgui_style_ext_init(&ext, classes, 1, storage, 3) == 0);
    assert(rmgui_style_ext_register(&ext,"tracked",descriptors,defaults,3,&class_id) == 0);
    rmgui_style_ext_resolved_property_t properties[3];
    rmgui_style_ext_resolved_t resolved = {properties,0,3,0};
    assert(rmgui_style_resolve_class(&snapshot,&ext,class_id,0,16,200,&resolved) == 0);
    for (unsigned ms = 0; ms <= 100; ++ms) {
        for (size_t i = 0; i < 4; ++i) assert(rmgui_tracks_seek(&tracks,i,ms) == 0);
        assert(rmgui_tracks_style_field(&tracks,&binding,&snapshot,radius) == 0);
        assert(rmgui_tracks_style_field(&tracks,&binding,&snapshot,accent) == 0);
        assert(rmgui_style_field_int(&snapshot,radius) == (ms == 100));
        rmgui_color_t c = rmgui_style_field_color(&snapshot,accent);
        assert(c.r == (uint8_t)(((int64_t)slots[0].value_q16 * 255 + ONE/2) / ONE));
        assert(rmgui_tracks_ext_property(&tracks,&binding,&ext,&resolved,0,200) == 0);
        assert(rmgui_tracks_ext_property(&tracks,&binding,&ext,&resolved,1,200) == 0);
        assert(rmgui_tracks_ext_property(&tracks,&binding,&ext,&resolved,2,200) == 0);
        hash(rmgui_style_field_int(&snapshot,radius));
        hash(c.r); hash(c.a); hash(properties[0].integer); hash(properties[2].integer);
    }
    slots[0].value_q16 = 21 * ONE;
    rmgui_style_ext_resolved_property_t before[3];
    memcpy(before,properties,sizeof before);
    assert(rmgui_tracks_ext_property(&tracks,&binding,&ext,&resolved,0,200) == -1);
    assert(rmgui_tracks_ext_property(&tracks,&binding,&ext,&resolved,2,200) == -1);
    assert(memcmp(before,properties,sizeof before) == 0);
    rmgui_style_snapshot_t saved = snapshot;
    slots[0].value_q16 = -ONE;
    assert(rmgui_tracks_style_field(&tracks,&binding,&snapshot,radius) == -1);
    assert(rmgui_tracks_style_field(&tracks,&binding,&snapshot,NULL) == -1);
    assert(memcmp(&saved,&snapshot,sizeof saved) == 0);
    assert(rmgui_tracks_ext_property(&tracks,&binding,&ext,&resolved,99,200) == -1);
    assert(rmgui_tracks_ext_property(&tracks,&binding,&ext,&resolved,0,0) == -1);
    slots[0].value_q16 = 0;
    slots[1].value_q16 = 2 * ONE;
    slots[2].value_q16 = -ONE;
    assert(rmgui_tracks_style_field(&tracks,&binding,&snapshot,accent) == 0);
    rmgui_color_t c = rmgui_style_field_color(&snapshot,accent);
    assert(c.r == 0 && c.g == 255 && c.b == 0);
}
int main(int argc, char **argv)
{
    check_projection();
    if (argc == 2 && strcmp(argv[1],"--digest") == 0) printf("digest=%08x\n",digest);
    else puts("tracks_style: PASS");
    return 0;
}
