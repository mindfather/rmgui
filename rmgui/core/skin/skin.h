#ifndef RMGUI_SKIN_H
#define RMGUI_SKIN_H

#include "style.h"
#include "style_palette.h"
#include "style_ext.h"
#include "fb.h"
#include "geom.h"
#include "draw_target.h"

typedef enum {
    RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_TARGET_DROPDOWN,
    RMGUI_SKIN_TARGET_SLIDER, RMGUI_SKIN_TARGET_CHOICE,
    RMGUI_SKIN_TARGET_LIST_ROW, RMGUI_SKIN_TARGET_TEXT_FIELD,
    RMGUI_SKIN_TARGET_TAB, RMGUI_SKIN_TARGET_WINDOW,
    RMGUI_SKIN_TARGET_CONTEXT_MENU,
    RMGUI_SKIN_TARGET_PROGRESS, RMGUI_SKIN_TARGET_SCROLLBAR,
    RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_TARGET_BACKDROP,
    RMGUI_SKIN_TARGET_COUNT
} rmgui_skin_target_t;
typedef enum {
    RMGUI_SKIN_PART_FACE, RMGUI_SKIN_PART_BODY, RMGUI_SKIN_PART_CARD,
    RMGUI_SKIN_PART_TITLE, RMGUI_SKIN_PART_TRACK, RMGUI_SKIN_PART_FILL,
    RMGUI_SKIN_PART_THUMB, RMGUI_SKIN_PART_INDICATOR,
    RMGUI_SKIN_PART_DECREMENT, RMGUI_SKIN_PART_INCREMENT,
    RMGUI_SKIN_PART_CLOSE, RMGUI_SKIN_PART_MINIMIZE,
    RMGUI_SKIN_PART_MAXIMIZE, RMGUI_SKIN_PART_RESTORE,
    RMGUI_SKIN_PART_CLOSE_GLYPH, RMGUI_SKIN_PART_MINIMIZE_GLYPH,
    RMGUI_SKIN_PART_MAXIMIZE_GLYPH, RMGUI_SKIN_PART_RESTORE_GLYPH,
    RMGUI_SKIN_PART_STRIPES, RMGUI_SKIN_PART_SHADOW,
    RMGUI_SKIN_PART_RADIO_INDICATOR,
    RMGUI_SKIN_PART_ARROW_UP, RMGUI_SKIN_PART_ARROW_DOWN,
    RMGUI_SKIN_PART_ARROW_LEFT, RMGUI_SKIN_PART_ARROW_RIGHT,
    RMGUI_SKIN_PART_TOOLBAR = 25, RMGUI_SKIN_PART_STATUS = 26,
    RMGUI_SKIN_PART_TAB_SEGMENT_FIRST = 27,
    RMGUI_SKIN_PART_TAB_SEGMENT_LAST = 28,
    RMGUI_SKIN_PART_THUMB_HORIZONTAL = 29,
    RMGUI_SKIN_PART_TRACK_HORIZONTAL = 30,
    RMGUI_SKIN_PART_CHECK_MARK = 31,
    RMGUI_SKIN_PART_RADIO_MARK = 32,
    RMGUI_SKIN_PART_MENU_ITEM = 33,
    RMGUI_SKIN_PART_COUNT = 34
} rmgui_skin_part_t;
typedef enum {
    RMGUI_SKIN_NINE_PATCH, RMGUI_SKIN_TILE, RMGUI_SKIN_DROPDOWN_PATCH
} rmgui_skin_mode_t;
typedef enum { RMGUI_SKIN_TINT_NONE, RMGUI_SKIN_TINT_LITERAL,
               RMGUI_SKIN_TINT_ROLE, RMGUI_SKIN_TINT_ROLE_RAMP,
               RMGUI_SKIN_TINT_ROLE_BEVEL } rmgui_skin_tint_kind_t;
typedef struct {
    const char *sheet;
    rmgui_rect_t source;
    uint16_t left, top, right, bottom;
    uint16_t tier_percent;
    uint8_t target, part, states, mode;
    uint8_t tile_edges, tile_center, skip_center;
    uint8_t tint_kind, tint_role;
    rmgui_color_t tint;
} rmgui_skin_t;
typedef struct { const rmgui_skin_t *entries; size_t count; } rmgui_skin_set_t;
typedef struct {
    const char *name;
    const rmgui_fb_t *sheet;
} rmgui_skin_image_t;
#define RMGUI_SKIN_MAX_SHEETS 64
typedef struct {
    const char *name;
    int tier_percent, width, height;
    const uint8_t *pixels;
} rmgui_skin_sheet_t;
typedef struct {
    const rmgui_skin_t *declaration;
    const rmgui_fb_t *sheet;
} rmgui_skin_bound_t;
struct rmgui_skin_binding {
    const rmgui_skin_bound_t *entries;
    size_t count;
};

typedef struct rmgui_skin_cache rmgui_skin_cache_t;
rmgui_skin_cache_t *rmgui_skin_cache_create(size_t byte_capacity);
void rmgui_skin_cache_destroy(rmgui_skin_cache_t *cache);
void rmgui_skin_cache_clear(rmgui_skin_cache_t *cache);
rmgui_skin_cache_t *rmgui_skin_cache_scope(rmgui_skin_cache_t *cache);

int rmgui_skin_bind(const rmgui_skin_set_t *set,
                    const rmgui_skin_image_t *images, size_t image_count,
                    rmgui_skin_bound_t *scratch, size_t capacity,
                    rmgui_skin_binding_t *out, char *error, size_t error_cap);
int rmgui_style_resolve_with_skins(const rmgui_style_snapshot_t *snapshot,
                    const rmgui_skin_binding_t *skins,
                    rmgui_style_class_t class_id, rmgui_style_states_t states,
                    int font_px, int scale_percent,
                    rmgui_style_resolved_t *out);
int rmgui_skin_is_opaque(const rmgui_style_resolved_t *rs,
                    rmgui_skin_target_t target, rmgui_skin_part_t part,
                    rmgui_style_states_t states);
int rmgui_skin_paint(rmgui_fb_t *fb, const rmgui_style_resolved_t *rs,
                    rmgui_skin_target_t target, rmgui_skin_part_t part,
                    rmgui_style_states_t states, rmgui_rect_t dst,
                    rmgui_rect_t clip, int origin_x, int origin_y);
int rmgui_skin_paint_to(rmgui_target_t *, const rmgui_style_resolved_t *,
                         rmgui_skin_target_t, rmgui_skin_part_t,
                         rmgui_style_states_t, rmgui_rect_t, rmgui_rect_t,
                         int, int);
struct rmgui_recipe_step;
int rmgui_skin_recipe(const rmgui_style_resolved_t *, rmgui_skin_target_t,
    rmgui_skin_part_t, rmgui_style_states_t, int origin_x, int origin_y,
    struct rmgui_recipe_step *out);
int rmgui_style_decode_with_assets_kdl(const char *text, size_t length, size_t max_bytes,
                    const rmgui_style_palette_t *palette,
                    rmgui_style_snapshot_t *out,
                    rmgui_style_palette_refs_t *refs_out,
                    rmgui_skin_t *skin_scratch, size_t skin_capacity,
                    char *skin_names, size_t skin_names_capacity,
                    rmgui_skin_set_t *skins_out,
                    char *error, size_t error_cap);
typedef struct {
    rmgui_skin_t *entries;
    size_t capacity;
    char *names;
    size_t names_capacity;
} rmgui_style_kdl_skin_storage_t;
int rmgui_style_decode_with_assets_and_ext_kdl(
                    const char *text, size_t length, size_t max_bytes,
                    const rmgui_style_palette_t *palette,
                    rmgui_style_snapshot_t *out, rmgui_style_palette_refs_t *refs_out,
                    const rmgui_style_kdl_skin_storage_t *skin_storage,
                    const rmgui_style_kdl_skin_storage_t *skin_work,
                    rmgui_skin_set_t *skins_out,
                    rmgui_style_ext_t *ext, rmgui_style_ext_t *ext_work,
                    char *error, size_t error_cap);
size_t rmgui_style_encode_with_assets_kdl(const rmgui_style_snapshot_t *snapshot,
                    const rmgui_style_palette_refs_t *refs,
                    const rmgui_skin_set_t *skins,
                    char *out, size_t capacity);
#endif
