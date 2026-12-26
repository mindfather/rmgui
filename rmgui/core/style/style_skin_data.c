/* Skin declaration data shared by style codecs and runtime skin resolution. */
#include "style_internal.h"

#include <string.h>

const char *const rmgui__skin_target_names[RMGUI_SKIN_TARGET_COUNT] = {
    "button", "dropdown", "slider", "choice", "list-row", "text-field", "tab",
    "window", "context-menu", "progress", "scrollbar", "panel", "backdrop"
};
const char *const rmgui__skin_part_names[RMGUI_SKIN_PART_COUNT] = {
    "face", "body", "card", "title", "track", "fill", "thumb", "indicator",
    "decrement", "increment", "close", "minimize", "maximize", "restore",
    "close-glyph", "minimize-glyph", "maximize-glyph", "restore-glyph", "stripes",
    "shadow", "radio-indicator", "arrow-up", "arrow-down", "arrow-left", "arrow-right",
    "toolbar", "status", "tab-segment-first", "tab-segment-last",
    "thumb-horizontal", "track-horizontal", "check-mark", "radio-mark", "menu-item"
};

_Static_assert(RMGUI_SKIN_PART_ARROW_RIGHT == 24, "existing part values are stable");
_Static_assert(RMGUI_SKIN_PART_TOOLBAR == 25 && RMGUI_SKIN_PART_STATUS == 26 &&
               RMGUI_SKIN_PART_TAB_SEGMENT_FIRST == 27 &&
               RMGUI_SKIN_PART_TAB_SEGMENT_LAST == 28 &&
               RMGUI_SKIN_PART_THUMB_HORIZONTAL == 29 &&
               RMGUI_SKIN_PART_TRACK_HORIZONTAL == 30 &&
               RMGUI_SKIN_PART_CHECK_MARK == 31 &&
               RMGUI_SKIN_PART_RADIO_MARK == 32 &&
               RMGUI_SKIN_PART_MENU_ITEM == 33 &&
               RMGUI_SKIN_PART_COUNT == 34, "additive skin part vocabulary");
static int strict_name(const char *name)
{
    size_t i;
    if (name == NULL || name[0] < 'a' || name[0] > 'z') return 0;
    for (i = 1; ; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c == 0) return 1;
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return 0;
    }
}
static int meaningful(unsigned target, unsigned part)
{
    if (target >= RMGUI_SKIN_TARGET_COUNT || part >= RMGUI_SKIN_PART_COUNT) return 0;
    switch (target) {
    case RMGUI_SKIN_TARGET_SLIDER: return part == RMGUI_SKIN_PART_TRACK || part == RMGUI_SKIN_PART_FILL || part == RMGUI_SKIN_PART_THUMB;
    case RMGUI_SKIN_TARGET_CHOICE:
        return part == RMGUI_SKIN_PART_INDICATOR || part == RMGUI_SKIN_PART_RADIO_INDICATOR ||
               part == RMGUI_SKIN_PART_CHECK_MARK || part == RMGUI_SKIN_PART_RADIO_MARK;
    case RMGUI_SKIN_TARGET_WINDOW: return part <= RMGUI_SKIN_PART_TITLE || (part >= RMGUI_SKIN_PART_CLOSE && part <= RMGUI_SKIN_PART_RESTORE_GLYPH) || part == RMGUI_SKIN_PART_SHADOW || part == RMGUI_SKIN_PART_TOOLBAR || part == RMGUI_SKIN_PART_STATUS;
    case RMGUI_SKIN_TARGET_TAB: return part == RMGUI_SKIN_PART_FACE || part == RMGUI_SKIN_PART_TRACK || part == RMGUI_SKIN_PART_FILL || part == RMGUI_SKIN_PART_TAB_SEGMENT_FIRST || part == RMGUI_SKIN_PART_TAB_SEGMENT_LAST;
    case RMGUI_SKIN_TARGET_PROGRESS: return part == RMGUI_SKIN_PART_TRACK || part == RMGUI_SKIN_PART_FILL || part == RMGUI_SKIN_PART_STRIPES;
    case RMGUI_SKIN_TARGET_SCROLLBAR: return part == RMGUI_SKIN_PART_TRACK || part == RMGUI_SKIN_PART_THUMB || part == RMGUI_SKIN_PART_DECREMENT || part == RMGUI_SKIN_PART_INCREMENT || (part >= RMGUI_SKIN_PART_ARROW_UP && part <= RMGUI_SKIN_PART_ARROW_RIGHT) || part == RMGUI_SKIN_PART_THUMB_HORIZONTAL || part == RMGUI_SKIN_PART_TRACK_HORIZONTAL;
    case RMGUI_SKIN_TARGET_LIST_ROW: return part == RMGUI_SKIN_PART_FACE || part == RMGUI_SKIN_PART_MENU_ITEM;
    default: return part == RMGUI_SKIN_PART_FACE;
    }
}
int rmgui__skin_valid(const rmgui_skin_t *s)
{
    unsigned interaction;
    if (s == NULL || !strict_name(s->sheet) || !meaningful(s->target, s->part) ||
        (s->states & ~RMGUI_STYLE_STATE_ALL) != 0 || s->mode > RMGUI_SKIN_DROPDOWN_PATCH ||
        s->tile_edges > 1 || s->tile_center > 1 || s->skip_center > 1 ||
        s->tint_kind > RMGUI_SKIN_TINT_ROLE_BEVEL ||
        (s->tint_kind >= RMGUI_SKIN_TINT_ROLE && s->tint_role >= RMGUI_STYLE_ROLE_COUNT) ||
        (s->tint_kind == RMGUI_SKIN_TINT_ROLE_RAMP &&
         (s->tint.r >= RMGUI_STYLE_ROLE_COUNT || s->tint.g || s->tint.b || s->tint.a != 255)) ||
        (s->tint_kind == RMGUI_SKIN_TINT_ROLE_BEVEL &&
         (s->tint.r >= RMGUI_STYLE_ROLE_COUNT || s->tint.g >= RMGUI_STYLE_ROLE_COUNT ||
          s->tint.b || s->tint.a != 255)) ||
        s->tier_percent < 50 || s->tier_percent > 400 ||
        s->source.x < 0 || s->source.x > 4096 || s->source.y < 0 || s->source.y > 4096 ||
        s->source.w < 1 || s->source.w > 4096 || s->source.h < 1 || s->source.h > 4096 ||
        (unsigned)s->left + s->right > (unsigned)s->source.w ||
        (unsigned)s->top + s->bottom > (unsigned)s->source.h) return 0;
    interaction = s->states & ~RMGUI_STYLE_STATE_INACTIVE;
    if ((interaction & (interaction - 1u)) != 0) return 0;
    if (s->mode == RMGUI_SKIN_TILE)
        return s->left == 0 && s->top == 0 && s->right == 0 && s->bottom == 0 &&
               s->tile_edges == 0 && s->tile_center == 0 && s->skip_center == 0;
    if (s->mode == RMGUI_SKIN_DROPDOWN_PATCH &&
        (s->target != RMGUI_SKIN_TARGET_DROPDOWN || !s->right)) return 0;
    if (s->part == RMGUI_SKIN_PART_STRIPES) return 0;
    if ((s->tile_edges || s->tile_center) &&
        ((unsigned)s->left + s->right == (unsigned)s->source.w ||
         (unsigned)s->top + s->bottom == (unsigned)s->source.h)) return 0;
    return 1;
}
int rmgui__skin_compare(const void *a, const void *b)
{
    const rmgui_skin_t *x = a, *y = b;
    if (x->target != y->target) return x->target < y->target ? -1 : 1;
    if (x->part != y->part) return x->part < y->part ? -1 : 1;
    if (x->states != y->states) return x->states < y->states ? -1 : 1;
    return (x->tier_percent > y->tier_percent) - (x->tier_percent < y->tier_percent);
}
int rmgui__skin_scaled(int value, unsigned tier, unsigned base)
{
    return (int)((2u * (unsigned)value * tier + base) / (2u * base));
}
int rmgui__skin_set_valid(const rmgui_skin_set_t *set)
{
    size_t i;
    if (set == NULL || (set->count && set->entries == NULL)) return 0;
    for (i = 0; i < set->count; ++i)
        if (!rmgui__skin_valid(&set->entries[i]) || (i && rmgui__skin_compare(&set->entries[i-1], &set->entries[i]) >= 0)) return 0;
    return 1;
}
int rmgui__skin_sheet_valid(const rmgui_skin_sheet_t *s)
{
    return s != NULL && strict_name(s->name) &&
        s->tier_percent >= 50 && s->tier_percent <= 400 &&
        s->width >= 1 && s->width <= 4096 && s->height >= 1 && s->height <= 4096;
}
int rmgui__skin_sheets_valid(const rmgui_skin_sheet_t *sheets, size_t count)
{
    size_t i, j;
    if (count > RMGUI_SKIN_MAX_SHEETS || (count && sheets == NULL)) return 0;
    for (i = 0; i < count; ++i) {
        if (!rmgui__skin_sheet_valid(&sheets[i])) return 0;
        for (j = 0; j < i; ++j)
            if (strcmp(sheets[i].name, sheets[j].name) == 0) return 0;
    }
    return 1;
}
