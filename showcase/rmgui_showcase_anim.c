/*
 * rmgui_showcase_anim.c — authored interaction motion on every interactive
 * element of the sheet: the top bar's tabs and buttons, each class page's
 * live element and its parts, the inspector's controls and the Settings
 * window, each driven by rmgui_element_motion_* from its class's resolved
 * motion record and painted through layer.h. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 *
 * One motion store (motion_store.h) of ANIM_SLOTS slots keyed by node id
 * holds the elements whose motion is in flight, each slot's class as its
 * style key; beside it, at the same index, anim_slot_t keeps what the
 * store does not: the levels last set, the lean, the layer and the paint
 * path. A slot is claimed when its element first holds a level (hover,
 * press, lift) or receives a trigger (refusal, attention shake), and
 * released, its layer freed, once its motion is at rest and its lean
 * settled (the store's sweep, a settling lean marking its slot painted) or
 * its node is no longer in the tree. Levels are read from the input state
 * (the hovered and pressed nodes, the Settings window's title drag), so
 * the store reads the same whether or not a frame ran between an input and
 * a clock step. Motion advances only by the showcase clock's dt. An
 * element whose motion yields no visual is painted exactly as it is
 * without motion.
 *
 * A hover glow is cast from the element's selector part (a choice's
 * indicator, a tab above its bottom edge, any other element's rect) when
 * its visual root (anim_glows_under) has painted and before any node under
 * that root does, so it lies on the background beneath the element and
 * every sibling: a neighbour's face and text paint over it. A lifted
 * element leans with the pointer's horizontal speed (rmgui_element_sway_*)
 * by at most LIFT_SWAY_MAX_DEG, about its grab point.
 *
 * Painters draw into g.fb at the node's arranged rect, so the surface path
 * (a scale or a lean) and a moved direct path (a shake) paint the element
 * in place on the sheet, over pixels held for it: the surface path parks
 * the sheet's pixels under the arranged rect in the layer's surface and
 * clears the rect to transparent, and its close swaps the two back, so the
 * surface holds the element and the sheet its own pixels again before the
 * composite (an element beyond the surface cap parks them in the scratch
 * instead, which rmgui_layer_composite then composites, the layer lending
 * only its shadow mask); the moved direct path parks them in an
 * element-sized scratch, stages the sheet's pixels under the moved rect
 * beneath the element, and its close swaps the parked pixels back and
 * moves the painted ones to the moved rect. This equals painting into a
 * separate sheet-sized copy because every painter called while such a
 * paint is open writes only inside the element's arranged rect (library
 * painters write inside rect ∩ clip, and every node of the Settings
 * window's tree is clipped to its rect), and a glow or direct shadow cast
 * meanwhile is kept inside it.
 * The Settings window paints as one group: every node of its overlay tree
 * goes through the window's one layer. Inside a group holding the sheet's
 * pixels, an element that needs them too paints plainly and counts a
 * fallback; one needing only a direct shadow or glow still gets it. A
 * page-painted element that lifts under a drag (anim_lift_t) leans the
 * same way and paints through the same machinery.
 *
 * Every visual painted is recorded with the pixels it may have written;
 * anim_frame_done compares a frame's records with the previous frame's and
 * joins the bounds of every visual that began, changed, moved or ended
 * into the damage anim_damage_take hands out.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ANIM_SLOTS 32

enum {
    SHOW_SCOPE_COUNT = 64,
    SHOW_SCOPE_COMMANDS = 4096,
    SHOW_SCOPE_RESOURCES = 2048
};

typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_stream_t shadow_stream;
    rmgui_target_t parent;
    rmgui_rect_t rect, clip;
    rmgui_layer_transform_t transform;
    rmgui_layer_shadow_t shadow;
    int shadowed, origin_x, origin_y;
    int direct, clip_origin_x, clip_origin_y;
    size_t first_command;
    rmgui_draw_command_t commands[SHOW_SCOPE_COMMANDS];
    rmgui_draw_resource_t resources[SHOW_SCOPE_RESOURCES];
} show_scope_t;

static struct {
    rmgui_target_t root;
    unsigned count, depth;
    show_scope_t *stack[RMGUI_TARGET_LAYER_DEPTH_MAX - 1];
    show_scope_t scopes[SHOW_SCOPE_COUNT];
} show_scopes;

static void show_scope_fail(rmgui_target_t *target, rmgui_target_status_t status,
    const char *operation)
{
    rmgui_draw_stream_t *stream = target->destination.record;
    if (stream != NULL && stream->status == RMGUI_TARGET_OK) {
        stream->status = status;
        stream->operation = operation;
    }
    stream = show_scopes.root.destination.record;
    if (stream != NULL && stream->status == RMGUI_TARGET_OK) {
        stream->status = status;
        stream->operation = operation;
    }
}

static size_t show_native_surface_count;

void show_scope_reset(rmgui_target_t *target)
{
    if (target->kind != RMGUI_TARGET_RECORD) return;
    show_native_surface_count = 0;
    show_scopes.root = *target;
    show_scopes.count = 0;
    show_scopes.depth = 0;
}

static int show_native_flag;

void show_native_mode(int enabled)
{
    show_native_flag = enabled != 0;
}

int show_is_native(const rmgui_target_t *target)
{
    return show_native_flag && target->kind == RMGUI_TARGET_RECORD;
}

void show_native_cpu_surface(void)
{
    if (show_native_flag && show_native_surface_count != (size_t)-1)
        ++show_native_surface_count;
}

size_t show_native_cpu_surfaces(void)
{
    return show_native_surface_count;
}

void show_scope_origin(const rmgui_target_t *target, int *x, int *y)
{
    *x = *y = 0;
    if (target->kind == RMGUI_TARGET_RECORD && show_scopes.depth != 0) {
        const show_scope_t *scope = show_scopes.stack[show_scopes.depth - 1];
        if (target->destination.record == &scope->stream) {
            *x = scope->origin_x;
            *y = scope->origin_y;
        }
    }
}

rmgui_rect_t show_scope_clip(const rmgui_target_t *target, rmgui_rect_t rect)
{
    int x, y;
    show_scope_origin(target, &x, &y);
    if (target->kind == RMGUI_TARGET_RECORD && show_scopes.depth != 0) {
        const show_scope_t *scope = show_scopes.stack[show_scopes.depth - 1];
        if (target->destination.record == &scope->stream && scope->direct) {
            x = scope->clip_origin_x;
            y = scope->clip_origin_y;
        }
    }
    rect.x -= x;
    rect.y -= y;
    return rect;
}

static int show_scope_open(rmgui_target_t *target, rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow,
    int isolate)
{
    show_scope_t *scope;
    rmgui_target_t child;
    rmgui_draw_stream_t *root;
    size_t i;
    if (target->kind != RMGUI_TARGET_RECORD) return -1;
    if (target->destination.record == NULL) return -1;
    if (target->destination.record->status != RMGUI_TARGET_OK) return -1;
    if (show_scopes.root.destination.record == NULL ||
        target->destination.record->phase != 0) {
        show_scope_fail(target, RMGUI_TARGET_STATE, "showcase scope state");
        return -1;
    }
    if (show_scopes.depth == RMGUI_TARGET_LAYER_DEPTH_MAX - 1 ||
        show_scopes.count == SHOW_SCOPE_COUNT) {
        show_scope_fail(target, RMGUI_TARGET_CAPACITY, "showcase scope capacity");
        return -1;
    }
    if (rect.w <= 0 || rect.h <= 0 || transform == NULL) {
        show_scope_fail(target, RMGUI_TARGET_INVALID, "showcase scope geometry");
        return -1;
    }
    scope = &show_scopes.scopes[show_scopes.count++];
    scope->stream = (rmgui_draw_stream_t){
        .commands = scope->commands, .command_capacity = SHOW_SCOPE_COMMANDS,
        /* Payload offsets stay root-relative. Child append ranges begin at
         * the parent's high-water mark; sealed ranges are never reused. */
        .payload = target->destination.record->payload,
        .payload_capacity = target->destination.record->payload_capacity,
        .payload_bytes = target->destination.record->payload_bytes,
        .resources = scope->resources, .resource_capacity = SHOW_SCOPE_RESOURCES
    };
    scope->parent = *target;
    scope->rect = show_local_rect(target, rect);
    scope->clip = show_scope_clip(target, clip);
    scope->origin_x = rect.x;
    scope->origin_y = rect.y;
    scope->transform = *transform;
    scope->shadowed = shadow != NULL;
    if (shadow != NULL) scope->shadow = *shadow;
    scope->direct = !isolate && transform->scale_x_q16 == RMGUI_MOTION_ONE &&
        transform->scale_y_q16 == RMGUI_MOTION_ONE &&
        transform->rotation_turns_q16 == 0 && transform->opacity == 255 &&
        transform->offset_x_q16 % RMGUI_MOTION_ONE == 0 &&
        transform->offset_y_q16 % RMGUI_MOTION_ONE == 0;
    if (scope->direct) {
        int ox, oy;
        rmgui_rect_t origin = show_scope_clip(target, (rmgui_rect_t){0, 0, 0, 0});
        scope->clip_origin_x = -origin.x;
        scope->clip_origin_y = -origin.y;
        show_scope_origin(target, &ox, &oy);
        scope->origin_x = ox - transform->offset_x_q16 / RMGUI_MOTION_ONE;
        scope->origin_y = oy - transform->offset_y_q16 / RMGUI_MOTION_ONE;
        if (shadow != NULL && shadow->color.a != 0) {
            rmgui_target_t empty;
            scope->shadow_stream = (rmgui_draw_stream_t){
                .payload = target->destination.record->payload,
                .payload_capacity = target->destination.record->payload_capacity,
                .payload_bytes = target->destination.record->payload_bytes
            };
            empty = rmgui_target_record(&scope->shadow_stream, rect.w, rect.h);
            exhibit("rmgui_layer_composite_to");
            if (rmgui_layer_composite_to(target, &empty, scope->rect, scope->clip,
                    transform, shadow) != 0) {
                rmgui_target_discard(&scope->shadow_stream);
                return -1;
            }
        }
        {
            rmgui_rect_t moved = scope->rect;
            moved.x += transform->offset_x_q16 / RMGUI_MOTION_ONE;
            moved.y += transform->offset_y_q16 / RMGUI_MOTION_ONE;
            scope->clip = rmgui_rect_intersect(scope->clip, moved);
        }
        scope->stream = *target->destination.record;
        scope->first_command = scope->stream.command_count;
        child = *target;
        child.destination.record = &scope->stream;
        show_scopes.stack[show_scopes.depth++] = scope;
        *target = child;
        return 0;
    }
    child = rmgui_target_record(&scope->stream, rect.w, rect.h);
    child.antialias = target->antialias;
    root = show_scopes.root.destination.record;
    for (i = 0; i < root->resource_count; ++i) {
        rmgui_draw_resource_t resource = root->resources[i];
        if (resource.kind != RMGUI_RESOURCE_GLYPH) continue;
        if (scope->stream.resource_count == scope->stream.resource_capacity) {
            show_scope_fail(target, RMGUI_TARGET_CAPACITY, "showcase scope glyphs");
            return -1;
        }
        scope->resources[scope->stream.resource_count++] = resource;
    }
    show_scopes.stack[show_scopes.depth++] = scope;
    *target = child;
    return 0;
}

void show_scope_window_shadow_overflow(rmgui_target_t *target,
    const rmgui_style_resolved_t *style, const rmgui_window_frame_window_t *window,
    rmgui_rect_t clip)
{
    show_scope_t *scope;
    rmgui_window_frame_window_t local;
    rmgui_rect_t held, strips[4];
    int middle_top, middle_bottom;
    if (target->kind != RMGUI_TARGET_RECORD || show_scopes.depth == 0)
        return;
    scope = show_scopes.stack[show_scopes.depth - 1];
    if (scope->direct || target->destination.record != &scope->stream)
        return;
    held = (rmgui_rect_t){scope->origin_x, scope->origin_y, scope->rect.w, scope->rect.h};
    middle_top = clip.y > held.y ? clip.y : held.y;
    middle_bottom = clip.y + clip.h < held.y + held.h ? clip.y + clip.h : held.y + held.h;
    strips[0] = (rmgui_rect_t){clip.x, clip.y, clip.w, held.y - clip.y};
    strips[1] = (rmgui_rect_t){clip.x, held.y + held.h, clip.w, clip.y + clip.h - held.y - held.h};
    strips[2] = (rmgui_rect_t){clip.x, middle_top, held.x - clip.x, middle_bottom - middle_top};
    strips[3] = (rmgui_rect_t){held.x + held.w, middle_top,
        clip.x + clip.w - held.x - held.w, middle_bottom - middle_top};
    if (scope->parent.destination.record->payload_bytes < scope->stream.payload_bytes)
        scope->parent.destination.record->payload_bytes = scope->stream.payload_bytes;
    --show_scopes.depth;
    show_local_window(&local, &scope->parent, window);
    for (unsigned i = 0; i < 4; ++i) {
        rmgui_rect_t outside = rmgui_rect_intersect(strips[i], clip);
        if (outside.w > 0 && outside.h > 0)
            rmgui_window_frame_paint_shadow_to(&scope->parent, style, &local,
                show_scope_clip(&scope->parent, outside));
    }
    ++show_scopes.depth;
    scope->stream.payload_bytes = scope->parent.destination.record->payload_bytes;
}

int show_scope_begin(rmgui_target_t *target, rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow)
{
    return show_scope_open(target, rect, clip, transform, shadow, 0);
}

int show_scope_surface_begin(rmgui_target_t *target, rmgui_rect_t rect, rmgui_rect_t clip,
    const rmgui_layer_transform_t *transform, const rmgui_layer_shadow_t *shadow)
{
    return show_scope_open(target, rect, clip, transform, shadow, 1);
}

static void show_scope_close(rmgui_target_t *target, const rmgui_mask_t *shape,
    rmgui_color_t tint, int shaped)
{
    show_scope_t *scope;
    rmgui_target_t child;
    if (target->kind != RMGUI_TARGET_RECORD) return;
    if (show_scopes.depth == 0) {
        show_scope_fail(target, RMGUI_TARGET_STATE, "showcase scope close");
        return;
    }
    scope = show_scopes.stack[show_scopes.depth - 1];
    if (target->destination.record != &scope->stream) {
        show_scope_fail(target, RMGUI_TARGET_STATE, "showcase scope order");
        return;
    }
    child = *target;
    *target = scope->parent;
    target->destination.record->payload_bytes = scope->stream.payload_bytes;
    --show_scopes.depth;
    if (scope->direct) {
        size_t i;
        for (i = scope->first_command; i < scope->stream.command_count; ++i)
            scope->stream.commands[i].clip =
                rmgui_rect_intersect(scope->stream.commands[i].clip, scope->clip);
        *target->destination.record = scope->stream;
        if (scope->stream.status != RMGUI_TARGET_OK)
            show_scope_fail(target, scope->stream.status, scope->stream.operation);
    } else if (shaped) {
        rmgui_rect_t source = {0, 0, scope->rect.w, scope->rect.h};
        exhibit("rmgui_fb_composite_stream_to");
        if (rmgui_fb_composite_stream_to(target, &child, source, scope->rect,
                scope->clip, scope->rect, 0, shape, scope->rect, 0, tint) != 0) {
            show_scope_fail(target, target->destination.record->status,
                target->destination.record->operation);
            rmgui_target_discard(&scope->stream);
        }
    } else {
        exhibit("rmgui_layer_composite_to");
        if (rmgui_layer_composite_to(target, &child, scope->rect, scope->clip,
                &scope->transform, scope->shadowed ? &scope->shadow : NULL) != 0) {
            show_scope_fail(target, target->destination.record->status,
                target->destination.record->operation);
            rmgui_target_discard(&scope->stream);
        }
    }
    if (show_scopes.root.destination.record->payload_bytes <
            target->destination.record->payload_bytes)
        show_scopes.root.destination.record->payload_bytes =
            target->destination.record->payload_bytes;
}

void show_scope_end(rmgui_target_t *target)
{
    show_scope_close(target, NULL, (rmgui_color_t){255,255,255,255}, 0);
}

void show_scope_mask_end(rmgui_target_t *target, const rmgui_mask_t *shape,
    rmgui_color_t tint)
{
    show_scope_close(target, shape, tint, 1);
}
/* The largest lean of a lifted element, degrees: a gentle sway, a quarter
 * of the MOTION page's card. */
#define LIFT_SWAY_MAX_DEG 2

typedef enum { PATH_PLAIN, PATH_DIRECT, PATH_SURFACE, PATH_FALLBACK } anim_path_t;

static const char *const PATH_NAMES[] = {"plain", "direct", "surface", "fallback"};

/* The showcase's part of store slot i, at index i; zero while the store
 * slot is free. */
typedef struct {
    unsigned levels; /* the RMGUI_ELEMENT_MOTION_ levels last set */
    anim_lean_t lean;
    rmgui_layer_t layer;
    anim_path_t path;      /* how the last frame painted the element */
    anim_path_t glow_path; /* how this frame cast its glow, until painted */
} anim_slot_t;

/* How one open paint reaches the sheet. */
typedef enum {
    PAINT_NONE,    /* nothing open: the element paints plainly */
    PAINT_DIRECT,  /* layer begun on the direct path at the arranged rect */
    PAINT_MOVED,   /* direct path at a moved rect, painted in place */
    PAINT_SURFACE  /* surface path, painted in place */
} paint_mode_t;

typedef struct {
    paint_mode_t mode;
    rmgui_layer_t *layer;
    rmgui_rect_t rect;
    rmgui_fb_t *target; /* PAINT_SURFACE: where the layer wants the element */
    /* PAINT_SURFACE of an element the layer's surface cannot hold: the
     * element is painted into `source`, a view of the scratch, and
     * rmgui_layer_composite puts it inside `clip` at the close. */
    int composed;
    rmgui_fb_t source;
    rmgui_rect_t clip;
    /* PAINT_SURFACE and PAINT_MOVED: the sheet pixels under the arranged
     * rect, parked until the close. */
    rmgui_rect_t held;
    /* PAINT_MOVED: the sheet pixels the element lands on, and the offset
     * from the arranged rect to the moved one. */
    rmgui_rect_t moved;
    int dx, dy;
    /* The transform and shadow begun (shadowed 0: none), and every sheet
     * pixel the visual may write from begin to close. */
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    int shadowed;
    rmgui_rect_t bounds;
} anim_paint_t;

/* One visual painted in a frame, keyed by its owner and kind. */
typedef enum { SEEN_ELEMENT, SEEN_GLOW, SEEN_LIFT } seen_kind_t;

typedef struct {
    uint64_t id;              /* the slot's node id; 0 for a lift */
    const anim_lift_t *lift;  /* the lift; NULL for a slot */
    seen_kind_t kind;
    paint_mode_t mode;        /* PAINT_DIRECT for a glow */
    rmgui_rect_t rect;        /* the arranged rect; a glow's source */
    rmgui_layer_transform_t t; /* the identity for a glow */
    rmgui_layer_shadow_t shadow;
    int shadowed;
    rmgui_rect_t bounds;      /* see anim_paint_t */
} seen_t;

/* Visuals recorded per frame; a frame painting more reports unknown damage. */
#define SEEN_MAX ANIM_SLOTS

static struct {
    rmgui_motion_slot_t store_slots[ANIM_SLOTS];
    rmgui_motion_store_t store; /* over store_slots, style key the class */
    anim_slot_t slots[ANIM_SLOTS];
    unsigned fallbacks; /* plain paints of an element with a visual, since init */
    /* PAINT_MOVED's parked pixels or a composed PAINT_SURFACE's element,
     * retained until reset. */
    uint8_t *scratch;
    size_t scratch_bytes;
    /* While `staged`, an open surface or moved paint holds the sheet's
     * pixels inside `held`. */
    int staged;
    rmgui_rect_t held;
    const anim_paint_t *backdrop;
    anim_paint_t element; /* the element being painted */
    anim_paint_t group;   /* the Settings window's open group */
    anim_paint_t host;    /* the open anim_lift_open */
    /* seen[now] records the frame being painted, seen[!now] the last one. */
    seen_t seen[2][SEEN_MAX];
    size_t seen_count[2];
    int now;
    int seen_lost; /* the frame being painted recorded more than SEEN_MAX */
    seen_t ahead[SEEN_MAX]; /* anim_damage_ahead's forecast */
    /* The damage since the last anim_damage_take; damage_known 0: unknown. */
    rmgui_rect_t damage;
    int damage_known;
} an;

/* ------------------------------------------------------------ the store */

/* The class node `index` animates as, or RMGUI_STYLE_CLASS_COUNT when it is
 * no animated element: static specimens and exhibit cells never animate. */
static rmgui_style_class_t animated_class(size_t index)
{
    const node_role_t *role = &g.roles[index];
    int slot;
    if (role->role == ROLE_GROUP_TAB &&
        strcmp(rmgui_showcase_skin_name(g.skin), "lion") == 0)
        return RMGUI_STYLE_CLASS_COUNT;

    switch (role->role) {
    case ROLE_PAGE_TAB:
    case ROLE_BANK_TAB:
    case ROLE_GROUP_TAB:
        return RMGUI_STYLE_CLASS_TAB;
    case ROLE_STRIP_STEP:
    case ROLE_SETTINGS_BUTTON:
    case ROLE_TOGGLE:
    case ROLE_VAR_STEP:
    case ROLE_VAR_CYCLE:
    case ROLE_RESET:
    case ROLE_EXPORT:
    case ROLE_IMPORT:
    case ROLE_REPORT:
        return RMGUI_STYLE_CLASS_BUTTON;
    case ROLE_VAR_TRACK:
        return RMGUI_STYLE_CLASS_SLIDER;
    case ROLE_CHOICE:
        return RMGUI_STYLE_CLASS_DROPDOWN;
    case ROLE_CHOICE_OPTION:
        return RMGUI_STYLE_CLASS_LIST_ROW;
    case ROLE_SETTINGS:
        return RMGUI_STYLE_CLASS_WINDOW;
    case ROLE_SPECIMEN:
        slot = role->specimen;
        if (slot < 0 || g.specimen_meta[slot].purpose == SPEC_STATIC ||
            g.specimen_meta[slot].purpose == SPEC_KERNEL)
            return RMGUI_STYLE_CLASS_COUNT;
        return g.specimens[slot].class_id;
    default:
        return RMGUI_STYLE_CLASS_COUNT;
    }
}

/* The levels node `index` holds: the Settings window is lifted while its
 * title bar is dragged; any other element is hovered and pressed as the
 * pointer routing says, unless it is disabled. */
static unsigned levels_of(size_t index)
{
    const node_role_t *role = &g.roles[index];
    unsigned levels = 0;

    if (role->role == ROLE_SETTINGS)
        return settings_lifted_node() == (int)index
                   ? SHOW(RMGUI_ELEMENT_MOTION_LIFTED)
                   : 0u;
    if (role->role == ROLE_SPECIMEN && role->specimen >= 0 &&
        (g.specimens[role->specimen].states & RMGUI_STYLE_STATE_DISABLED) != 0)
        return 0;
    if (g.hover_node == (int)index)
        levels |= SHOW(RMGUI_ELEMENT_MOTION_HOVER);
    if (g.press_node == (int)index)
        levels |= SHOW(RMGUI_ELEMENT_MOTION_PRESSED);
    return levels;
}

/* The record `class_id` resolves to at the sheet's scale, with its skin
 * art and so its face's corner radius; 0, or -1 when the installed
 * declaration does not resolve it. */
static int resolved_of(rmgui_style_class_t class_id, rmgui_style_resolved_t *out)
{
    return resolve(class_id, RMGUI_STYLE_STATE_NORMAL, out) != 0 ? -1 : 0;
}

/* The motion record `class_id` resolves to at the sheet's scale; 0, or -1
 * when the installed declaration does not resolve it. */
static int style_of(rmgui_style_class_t class_id, rmgui_style_motion_resolved_t *out)
{
    rmgui_style_resolved_t rs;
    if (resolved_of(class_id, &rs) != 0)
        return -1;
    *out = rs.motion;
    return 0;
}

/* 0 for the contract's zero-motion record (pop and lift 100%, no shake
 * amplitude, glow and shadow transparent), which yields no visual for any
 * input: its elements take no slot, so they never wake the host. */
static int style_moves(const rmgui_style_motion_resolved_t *m)
{
    return m->press_pop_scale_q16 != RMGUI_MOTION_ONE || m->lift_scale_q16 != RMGUI_MOTION_ONE ||
           m->press_shake_amplitude_px != 0 || m->refusal_shake_amplitude_px != 0 ||
           m->hover_glow.a != 0 || m->lift_shadow.a != 0;
}

static int active_count(void)
{
    int n = 0;
    int i;
    for (i = 0; i < ANIM_SLOTS; ++i)
        n += rmgui_motion_store_id(&an.store, i) != 0;
    return n;
}

/* Clears slot i's showcase part, freeing its layer. */
static void part_clear(int i)
{
    rmgui_layer_free(&an.slots[i].layer);
    memset(&an.slots[i], 0, sizeof an.slots[i]);
}

static void slot_release(int i)
{
    part_clear(i);
    SHOW(rmgui_motion_store_release)(&an.store, i);
}

/* The class slot i animates as: its style key. */
static rmgui_style_class_t slot_class(int i)
{
    return (rmgui_style_class_t)SHOW(rmgui_motion_store_style_key)(&an.store, i);
}

/* The slot of node `index`, claimed at rest when it has none (or holds it
 * for another class); -1 when the node is no animated element, its class
 * has no motion, or the store refuses it, which counts a fallback. */
static int slot_take(size_t index)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_style_class_t class_id = animated_class(index);
    rmgui_style_motion_resolved_t style;
    uint64_t id;
    int i;

    if (class_id == RMGUI_STYLE_CLASS_COUNT || snapshot == NULL ||
        index >= snapshot->node_count || style_of(class_id, &style) != 0)
        return -1;
    id = snapshot->nodes[index].id;
    i = SHOW(rmgui_motion_store_find)(&an.store, id);
    if (i >= 0 && slot_class(i) == class_id)
        return i;
    if (i >= 0)
        slot_release(i);
    if (!style_moves(&style))
        return -1;
    /* anim_reset leaves the store zeroed (bound to nothing); the first
     * claim binds it. */
    if (an.store.slots == NULL)
        SHOW(rmgui_motion_store_init)(&an.store, an.store_slots, ANIM_SLOTS);
    i = SHOW(rmgui_motion_store_claim)(&an.store, id, (unsigned)class_id, &style);
    if (i < 0) {
        ++an.fallbacks;
        return -1;
    }
    part_clear(i);
    rmgui_element_sway_init(&an.slots[i].lean.sway, &style);
    return i;
}

/* The lean follows the pointer while `lifted`: grabbed where the lift
 * begins (the pivot is the grab point, from the centre of `rect`), fed the
 * pointer's horizontal travel, released at the drop. */
static void lean_follow(anim_lean_t *l, int lifted, rmgui_rect_t rect)
{
    if (lifted && !l->swaying) {
        (void)rmgui_element_sway_grab(&l->sway);
        l->swaying = 1;
        l->sway_x = g.pointer_x;
        l->pivot_x = g.pointer_x - (rect.x + rect.w / 2);
        l->pivot_y = g.pointer_y - (rect.y + rect.h / 2);
    } else if (lifted && g.pointer_x != l->sway_x) {
        (void)rmgui_element_sway_drag(&l->sway, g.pointer_x - l->sway_x, g.scale_percent);
        l->sway_x = g.pointer_x;
    } else if (!lifted && l->swaying) {
        (void)rmgui_element_sway_release(&l->sway);
        l->swaying = 0;
    }
}

/* 1 while the lean is held or still settling. */
static int lean_active(const anim_lean_t *l)
{
    return l->swaying || rmgui_element_sway_is_moving(&l->sway);
}

/* The lean's rotation in Q16 turns at LIFT_SWAY_MAX_DEG. */
static int32_t lean_turns(const anim_lean_t *l)
{
    return SHOW(rmgui_element_sway_turns_q16)(&l->sway, LIFT_SWAY_MAX_DEG * RMGUI_MOTION_ONE);
}

/* The lean as `t`'s rotation about the grab point; 1 when it leans. */
static int lean_apply(const anim_lean_t *l, rmgui_layer_transform_t *t)
{
    t->rotation_turns_q16 = lean_turns(l);
    if (t->rotation_turns_q16 == 0)
        return 0;
    t->pivot_x_q16 = l->pivot_x * RMGUI_MOTION_ONE;
    t->pivot_y_q16 = l->pivot_y * RMGUI_MOTION_ONE;
    return 1;
}

/* The lean of slot i's element at node `index` follows its lift. */
static void sway_follow(int i, size_t index)
{
    const rmgui_layout_snapshot_node_t *node =
        rmgui_layout_snapshot_node(&g.kernel, index);

    if (node != NULL)
        lean_follow(&an.slots[i].lean, (an.slots[i].levels & RMGUI_ELEMENT_MOTION_LIFTED) != 0,
                    node->rect);
}

/* 1 when neither slot i's motion nor its lean has anything left to do:
 * the slot may be released and the element paints plainly. */
static int slot_at_rest(int i)
{
    return SHOW(rmgui_element_motion_is_at_rest)(rmgui_motion_store_motion(&an.store, i)) &&
           !lean_active(&an.slots[i].lean);
}

/* Releases every slot at rest (slot_at_rest): a slot whose lean still
 * shows is marked painted, so the store's sweep keeps it. */
static void release_resting(void)
{
    int i;
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (rmgui_motion_store_id(&an.store, i) != 0 && lean_active(&an.slots[i].lean))
            SHOW(rmgui_motion_store_mark_painted)(&an.store, i);
    }
    if (SHOW(rmgui_motion_store_sweep)(&an.store) == 0)
        return;
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (rmgui_motion_store_id(&an.store, i) == 0)
            part_clear(i);
    }
}

/* Hold the levels node `index` has, taking its slot when it holds any. */
static void hold_levels(int index)
{
    unsigned levels;
    int i;

    if (index < 0 || animated_class((size_t)index) == RMGUI_STYLE_CLASS_COUNT)
        return;
    levels = levels_of((size_t)index);
    if (levels == 0 || (i = slot_take((size_t)index)) < 0)
        return;
    an.slots[i].levels = levels;
    (void)SHOW(rmgui_motion_store_set_levels)(&an.store, i, levels);
    sway_follow(i, (size_t)index);
}

void anim_sync(void)
{
    int i;

    for (i = 0; i < ANIM_SLOTS; ++i) {
        uint64_t id = SHOW(rmgui_motion_store_id)(&an.store, i);
        size_t index = 0;
        if (id == 0)
            continue;
        if (rmgui_layout_find(&g.kernel, id, &index) != 0 ||
            animated_class(index) != slot_class(i)) {
            slot_release(i);
            continue;
        }
        an.slots[i].levels = levels_of(index);
        (void)rmgui_motion_store_set_levels(&an.store, i, an.slots[i].levels);
        sway_follow(i, index);
    }
    release_resting();
    hold_levels(g.hover_node);
    hold_levels(g.press_node);
    hold_levels(settings_lifted_node());
}

/* 1 while a slot's next step changes its visual. */
static unsigned anim_wake(void)
{
    int i;
    if (SHOW(rmgui_motion_store_is_moving)(&an.store))
        return 1;
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (rmgui_motion_store_id(&an.store, i) != 0 &&
            rmgui_element_sway_is_moving(&an.slots[i].lean.sway))
            return 1;
    }
    return 0;
}

unsigned anim_advance(uint16_t dt_ms)
{
    rmgui_style_motion_resolved_t styles[RMGUI_STYLE_CLASS_COUNT];
    int i;

    anim_sync();
    for (i = 0; i < ANIM_SLOTS; ++i) {
        rmgui_style_class_t class_id = slot_class(i);
        if (rmgui_motion_store_id(&an.store, i) != 0 && style_of(class_id, &styles[class_id]) != 0)
            slot_release(i);
    }
    (void)SHOW(rmgui_motion_store_step)(&an.store, styles, RMGUI_STYLE_CLASS_COUNT, dt_ms);
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (rmgui_motion_store_id(&an.store, i) != 0)
            (void)rmgui_element_sway_step(&an.slots[i].lean.sway, &styles[slot_class(i)], dt_ms);
    }
    release_resting();
    return anim_wake();
}

/* The refusal noise's seed: a function of the effect seed, the element and
 * the clock time of the refusal. */
static uint32_t refusal_seed(uint64_t id)
{
    uint32_t words[4] = {g.seed, (uint32_t)id, (uint32_t)(id >> 32), g.clock_ms};
    uint32_t hash = 2166136261u;
    size_t i;
    for (i = 0; i < 4; ++i)
        hash = (hash ^ words[i]) * 16777619u;
    return hash;
}

void anim_refuse(int index)
{
    rmgui_style_motion_resolved_t style;
    int i;

    if (index < 0 || (i = slot_take((size_t)index)) < 0 || style_of(slot_class(i), &style) != 0)
        return;
    if (!SHOW(rmgui_motion_store_refuse)(&an.store, i, &style,
                                         refusal_seed(rmgui_motion_store_id(&an.store, i))) &&
        slot_at_rest(i))
        slot_release(i);
}

void anim_reset(void)
{
    int i;
    for (i = 0; i < ANIM_SLOTS; ++i)
        part_clear(i);
    free(an.scratch);
    memset(&an, 0, sizeof an);
}

/* ------------------------------------------------------------- painting */

static rmgui_rect_t sheet_rect(void)
{
    return (rmgui_rect_t){0, 0, g.fb.width, g.fb.height};
}

static int rect_empty(rmgui_rect_t r)
{
    return r.w <= 0 || r.h <= 0;
}

/* The smallest rect holding both; an empty one holds nothing. */
static rmgui_rect_t rect_join(rmgui_rect_t a, rmgui_rect_t b)
{
    int right, bottom;

    if (rect_empty(a))
        return rect_empty(b) ? (rmgui_rect_t){0, 0, 0, 0} : b;
    if (rect_empty(b))
        return a;
    right = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    bottom = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    a.x = a.x < b.x ? a.x : b.x;
    a.y = a.y < b.y ? a.y : b.y;
    a.w = right - a.x;
    a.h = bottom - a.y;
    return a;
}

/* Rows of RGBA8 pixels: pixel (x, y) starts at byte (y * stride + x) * 4. */
typedef struct {
    uint8_t *pixels;
    int stride; /* pixels per row */
} plane_t;

static plane_t plane_of(const rmgui_fb_t *fb)
{
    return (plane_t){fb->pixels, fb->width};
}

/* The first byte of pixel (x, y) of `p`, which holds it. */
static uint8_t *pixel_at(plane_t p, int x, int y)
{
    return p.pixels + ((size_t)y * (size_t)p.stride + (size_t)x) * RMGUI_FB_BYTES_PER_PIXEL;
}

/* Copies the pixels of `src` inside `from` to `dst` with from's top-left at
 * (x, y). Both blocks lie inside their planes, which are distinct. */
static void block_copy(plane_t dst, int x, int y, plane_t src, rmgui_rect_t from)
{
    int row;
    for (row = 0; row < from.h; ++row)
        memcpy(pixel_at(dst, x, y + row), pixel_at(src, from.x, from.y + row),
               (size_t)from.w * RMGUI_FB_BYTES_PER_PIXEL);
}

int anim_capture_backdrop(rmgui_target_t *target, rmgui_rect_t rect, rmgui_fb_t *out)
{
    const anim_paint_t *paint = an.backdrop;
    rmgui_rect_t held;
    if (target->kind == RMGUI_TARGET_RECORD && show_scopes.depth != 0) {
        show_scope_t *scope = show_scopes.stack[show_scopes.depth - 1];
        if (target->destination.record == &scope->stream && !scope->direct) {
            rmgui_draw_stream_t *stream = target->destination.record;
            if (stream->resource_count == stream->resource_capacity) {
                show_scope_fail(target, RMGUI_TARGET_CAPACITY, "showcase backdrop import");
                return 1;
            }
            rmgui_rect_t parent_rect = rect;
            parent_rect.x += scope->rect.x;
            parent_rect.y += scope->rect.y;
            --show_scopes.depth;
            (void)anim_capture_backdrop(&scope->parent, parent_rect, out);
            ++show_scopes.depth;
            rmgui_draw_stream_t *parent = scope->parent.destination.record;
            for (size_t i = 0; i < parent->resource_count; ++i) {
                rmgui_draw_resource_t resource = parent->resources[i];
                if (resource.kind != RMGUI_RESOURCE_CAPTURE_RGBA || resource.borrowed != out)
                    continue;
                resource.offset = SIZE_MAX;
                stream->resources[stream->resource_count++] = resource;
                return 1;
            }
            show_scope_fail(target, RMGUI_TARGET_INVALID, "showcase backdrop producer");
            return 1;
        }
    }
    if (target->kind != RMGUI_TARGET_CPU || target->destination.cpu != &g.fb ||
        paint == NULL) {
        rmgui_capture_to(target, rect, out);
        return 0;
    }
    held = rmgui_rect_intersect(rect, paint->held);
    if (rect_empty(held)) {
        rmgui_capture_to(target, rect, out);
        return 0;
    }
    const rmgui_rect_t sheet[] = {
        {rect.x, rect.y, rect.w, held.y - rect.y},
        {rect.x, held.y + held.h, rect.w, rect.y + rect.h - held.y - held.h},
        {rect.x, held.y, held.x - rect.x, held.h},
        {held.x + held.w, held.y, rect.x + rect.w - held.x - held.w, held.h}
    };
    for (size_t i = 0; i < sizeof sheet / sizeof sheet[0]; ++i)
        if (!rect_empty(sheet[i]))
            block_copy(plane_of(out), sheet[i].x - rect.x, sheet[i].y - rect.y,
                plane_of(&g.fb), sheet[i]);
    block_copy(plane_of(out), held.x - rect.x, held.y - rect.y, plane_of(paint->target),
        (rmgui_rect_t){held.x - paint->rect.x, held.y - paint->rect.y, held.w, held.h});
    return 0;
}

/* Exchanges the pixels of `a` inside `r` with those of the block of r's size
 * whose top-left is (x, y) in `b`. Both blocks lie inside their planes,
 * which are distinct. */
static void block_swap(plane_t a, rmgui_rect_t r, plane_t b, int x, int y)
{
    uint8_t chunk[512];
    int row;

    for (row = 0; row < r.h; ++row) {
        uint8_t *pa = pixel_at(a, r.x, r.y + row);
        uint8_t *pb = pixel_at(b, x, y + row);
        size_t left = (size_t)r.w * RMGUI_FB_BYTES_PER_PIXEL;
        while (left > 0) {
            size_t n = left < sizeof chunk ? left : sizeof chunk;
            memcpy(chunk, pa, n);
            memcpy(pa, pb, n);
            memcpy(pb, chunk, n);
            pa += n;
            pb += n;
            left -= n;
        }
    }
}

/* Moves the pixels of `p` inside `from` by (dx, dy); both blocks lie inside
 * p and may overlap. */
static void block_move(plane_t p, rmgui_rect_t from, int dx, int dy)
{
    int i;
    for (i = 0; i < from.h; ++i) {
        int row = dy > 0 ? from.h - 1 - i : i;
        memmove(pixel_at(p, from.x + dx, from.y + row + dy), pixel_at(p, from.x, from.y + row),
                (size_t)from.w * RMGUI_FB_BYTES_PER_PIXEL);
    }
}

/* The showcase budgets each scratch surface to 1024 logical pixels per
 * axis; larger elements use the caller-owned composite scratch. Blur is
 * allowed explicitly in device pixels. */
static int layer_fit(rmgui_layer_t *layer, rmgui_rect_t rect, int blur_px)
{
    int cap = (1024 * g.scale_percent + 50) / 100;
    int w = rect.w < cap ? rect.w : cap, h = rect.h < cap ? rect.h : cap;
    int allowance = (16 * g.scale_percent + 50) / 100;
    if (blur_px > allowance) allowance = blur_px;

    if (layer->max_blur_px >= allowance && layer->surface.width == w &&
        layer->surface.height == h)
        return 0;
    rmgui_layer_free(layer);
    return SHOW(rmgui_layer_alloc)(layer, w, h, allowance);
}

/* The scratch as `w` x `h` pixels (both > 0) in *out; 0, or -1 when it
 * cannot be had. */
static int scratch_fit(int w, int h, plane_t *out)
{
    size_t bytes = (size_t)w * (size_t)h * RMGUI_FB_BYTES_PER_PIXEL;

    if (bytes > an.scratch_bytes) {
        size_t capacity = an.scratch_bytes + an.scratch_bytes / 2;
        uint8_t *grown;
        if (capacity < bytes) capacity = bytes;
        grown = realloc(an.scratch, capacity);
        if (grown == NULL)
            return -1;
        an.scratch = grown;
        an.scratch_bytes = capacity;
    }
    *out = (plane_t){an.scratch, w};
    return 0;
}

/* The sheet pixels a visual of the element arranged at `rect` through `t`
 * and `shadow` may write: rmgui_layer_bounds joined with the rect (where
 * the element paints once the visual ends), inside `clip` and the sheet. */
static rmgui_rect_t visual_bounds(rmgui_rect_t rect, rmgui_rect_t clip,
                                  const rmgui_layer_transform_t *t,
                                  const rmgui_layer_shadow_t *shadow)
{
    rmgui_rect_t bounds = rect_join(rmgui_layer_bounds(rect, t, shadow,
        shadow != NULL ? shadow->blur_px : 0), rect);
    return rmgui_rect_intersect(rmgui_rect_intersect(bounds, clip), sheet_rect());
}

/* Visual `kind` of `id` or `lift` through `t` and `shadow` (NULL: none),
 * writing inside `bounds`. */
static seen_t seen_of(uint64_t id, const anim_lift_t *lift, seen_kind_t kind, paint_mode_t mode,
                      rmgui_rect_t rect, const rmgui_layer_transform_t *t,
                      const rmgui_layer_shadow_t *shadow, rmgui_rect_t bounds)
{
    seen_t s;

    memset(&s, 0, sizeof s);
    s.id = id;
    s.lift = lift;
    s.kind = kind;
    s.mode = mode;
    s.rect = rect;
    s.t = *t;
    s.shadowed = shadow != NULL;
    if (shadow != NULL)
        s.shadow = *shadow;
    s.bounds = bounds;
    return s;
}

/* Records `s` as painted this frame. */
static void seen_put(seen_t s)
{
    if (an.seen_count[an.now] >= SEEN_MAX) {
        an.seen_lost = 1;
        return;
    }
    an.seen[an.now][an.seen_count[an.now]++] = s;
}

static int shadow_same(const rmgui_layer_shadow_t *a, const rmgui_layer_shadow_t *b)
{
    return a->offset_x == b->offset_x && a->offset_y == b->offset_y &&
           a->radii.top_left == b->radii.top_left && a->radii.top_right == b->radii.top_right &&
           a->radii.bottom_right == b->radii.bottom_right &&
           a->radii.bottom_left == b->radii.bottom_left && a->blur_px == b->blur_px &&
           a->color.r == b->color.r && a->color.g == b->color.g && a->color.b == b->color.b &&
           a->color.a == b->color.a && a->mode == b->mode;
}

static int transform_same(const rmgui_layer_transform_t *a, const rmgui_layer_transform_t *b)
{
    return a->offset_x_q16 == b->offset_x_q16 && a->offset_y_q16 == b->offset_y_q16 &&
           a->scale_x_q16 == b->scale_x_q16 && a->scale_y_q16 == b->scale_y_q16 &&
           a->rotation_turns_q16 == b->rotation_turns_q16 && a->pivot_x_q16 == b->pivot_x_q16 &&
           a->pivot_y_q16 == b->pivot_y_q16 && a->opacity == b->opacity &&
           a->filter == b->filter;
}

static int rect_same(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

/* 1 when `now` writes exactly the pixels `was` wrote over the same sheet,
 * given the same element content: the same mode, arranged rect, transform,
 * shadow and bounds. */
static int seen_same(const seen_t *was, const seen_t *now)
{
    return now->mode == was->mode && rect_same(was->rect, now->rect) &&
           rect_same(was->bounds, now->bounds) && transform_same(&was->t, &now->t) &&
           was->shadowed == now->shadowed &&
           (!now->shadowed || shadow_same(&was->shadow, &now->shadow));
}

/* Joins into *damage every visual of `now` that is not the same as the
 * visual of `was` of its owner and kind, and every one of `was` that `now`
 * no longer holds. */
static void seen_diff(const seen_t *was, size_t was_count, const seen_t *now, size_t now_count,
                      rmgui_rect_t *damage)
{
    unsigned char matched[SEEN_MAX];
    size_t i, j;

    memset(matched, 0, sizeof matched);
    for (i = 0; i < now_count; ++i) {
        for (j = 0; j < was_count; ++j)
            if (!matched[j] && was[j].id == now[i].id && was[j].lift == now[i].lift &&
                was[j].kind == now[i].kind)
                break;
        if (j < was_count) {
            matched[j] = 1;
            if (seen_same(&was[j], &now[i]))
                continue;
            *damage = rect_join(*damage, was[j].bounds);
        }
        *damage = rect_join(*damage, now[i].bounds);
    }
    for (j = 0; j < was_count; ++j)
        if (!matched[j])
            *damage = rect_join(*damage, was[j].bounds);
}

/* Joins into the damage what the frame just painted changed against the
 * last one (seen_diff); then the frame just painted becomes the last. */
static void seen_rotate(void)
{
    seen_diff(an.seen[!an.now], an.seen_count[!an.now], an.seen[an.now],
              an.seen_count[an.now], &an.damage);
    if (an.seen_lost)
        an.damage_known = 0;
    an.seen_lost = 0;
    an.now = !an.now;
    an.seen_count[an.now] = 0;
}

/*
 * The node whose clip bounds the visual of node `index`: the nearest
 * ancestor's child that scrolls its content or roots an overlay's tree (the
 * viewport or layer the element lives in), else the whole tree's root.
 * Every container clips its children to its own rect, so the node's own
 * clip would cut a glow or shadow at its parent's edge.
 */
static size_t visual_root(const rmgui_layout_snapshot_t *snapshot, size_t index)
{
    size_t at = index;
    size_t steps;

    for (steps = 0; steps < snapshot->node_count; ++steps) {
        int parent = rmgui_layout_links(&g.kernel, at).parent;
        uint8_t overflow;
        size_t i;
        int roots = 0;

        if (parent < 0 || (size_t)parent >= snapshot->node_count)
            break;
        overflow = snapshot->nodes[parent].overflow;
        for (i = 0; i < snapshot->overlay_count; ++i)
            roots |= snapshot->overlay_layers[i].node == (size_t)parent;
        if (roots || overflow == RMGUI_LAYOUT_OVERFLOW_SCROLL_X ||
            overflow == RMGUI_LAYOUT_OVERFLOW_SCROLL_Y ||
            overflow == RMGUI_LAYOUT_OVERFLOW_SCROLL_BOTH)
            break;
        at = (size_t)parent;
    }
    return at;
}

/*
 * The rect node `index`'s glow is cast from, the glow's corner radii in
 * shadow->radii, and *clip narrowed to where the glow may land: a
 * choice glows around its indicator and stops where its label begins; a
 * tab glows above its bottom edge (never into the panel under the strip);
 * any other element glows around its arranged rect.
 */
static rmgui_rect_t glow_source(size_t index, const rmgui_layout_snapshot_node_t *node,
                                rmgui_layer_shadow_t *shadow, rmgui_rect_t *clip)
{
    rmgui_style_class_t class_id = animated_class(index);
    rmgui_rect_t source = node->rect;
    rmgui_style_resolved_t rs;
    int edge;

    if (class_id == RMGUI_STYLE_CLASS_TAB) {
        edge = node->rect.y + node->rect.h;
        if (clip->y + clip->h > edge)
            clip->h = edge > clip->y ? edge - clip->y : 0;
    } else if (class_id == RMGUI_STYLE_CLASS_CHOICE &&
               resolve(RMGUI_STYLE_CLASS_CHOICE, RMGUI_STYLE_STATE_NORMAL, &rs) == 0) {
        int slot = g.roles[index].specimen;
        rmgui_choice_kind_t kind = slot >= 0 && g.specimen_meta[slot].purpose == SPEC_RADIO
                                       ? g.density.kind
                                       : g.check.kind;
        source = SHOW(rmgui_choice_indicator_rect)(&rs, g.scale_percent, node->rect);
        shadow->radii = rmgui_corner_radii_uniform(kind == RMGUI_CHOICE_KIND_RADIO ? source.w / 2 : 0);
        /* The label's line box starts the scaled 6 px gap past the box. */
        edge = source.x + source.w + (6 * g.scale_percent + 50) / 100;
        if (clip->x + clip->w > edge)
            clip->w = edge > clip->x ? edge - clip->x : 0;
    }
    return source;
}

/* Composites slot i's glow `shadow` of node `index` onto g.fb inside `clip`
 * and the paint's damage, cast from its selector part, and records it as
 * bounded by `clip`. 0, or -1 when the layer cannot be had. */
static int cast_glow(rmgui_target_t *target, int i, size_t index, const rmgui_layout_snapshot_node_t *node,
                     rmgui_layer_shadow_t shadow, rmgui_rect_t clip)
{
    const rmgui_layer_transform_t identity = RMGUI_LAYER_IDENTITY;
    rmgui_layer_target_t out;
    rmgui_rect_t source = glow_source(index, node, &shadow, &clip);

    if (source.w <= 0 || source.h <= 0 || clip.w <= 0 || clip.h <= 0)
        return 0;
    if (target->kind == RMGUI_TARGET_RECORD) {
        if (show_scope_begin(target, source, rmgui_rect_intersect(clip, g.paint_damage),
                &identity, &shadow) != 0) return -1;
        show_scope_end(target);
        seen_put(seen_of(rmgui_motion_store_id(&an.store, i), NULL, SEEN_GLOW,
            PAINT_DIRECT, source, &identity, &shadow,
            visual_bounds(source, clip, &identity, &shadow)));
        return 0;
    }
    /* Cast inside a staged paint, it writes only the pixels that holds. */
    if (an.staged)
        clip = rmgui_rect_intersect(clip, an.held);
    if (layer_fit(&an.slots[i].layer, node->rect, shadow.blur_px) != 0 ||
        SHOW(rmgui_layer_begin)(&an.slots[i].layer, &g.fb, source,
                                rmgui_rect_intersect(clip, g.paint_damage), &identity, &shadow,
                                &out) != 0)
        return -1;
    SHOW(rmgui_layer_end)(&an.slots[i].layer);
    seen_put(seen_of(rmgui_motion_store_id(&an.store, i), NULL, SEEN_GLOW, PAINT_DIRECT, source,
                     &identity, &shadow, visual_bounds(source, clip, &identity, &shadow)));
    return 0;
}

/*
 * Opens paint `p` of an element arranged at `rect` through `layer` with
 * transform `t` and `shadow` (NULL for none), kept inside `clip` and the
 * paint's damage: the painters then draw at `rect` into g.fb and paint_close
 * puts the result on the sheet. The layer paints directly for a whole-pixel
 * translation at scale 1, rotation 0 and opacity 255, through its surface
 * otherwise; an element the surface cap cannot hold is composed instead:
 * the scratch takes the surface's part and rmgui_layer_composite the end's.
 * A surface or moved paint stages: it holds the sheet's pixels under the
 * rect until its close. p->bounds is bounded by `clip` alone. 0, or -1
 * (p->mode PAINT_NONE: paint plainly) when it would stage inside a staged
 * paint, the scratch cannot be had, the layer cannot be allocated, or the
 * layer refuses the element (for a composed one: its sampling coordinates
 * cannot be represented, or rmgui_layer_bounds refuses t or shadow).
 */
static int open_layer(rmgui_target_t *target, anim_paint_t *p, rmgui_layer_t *layer, rmgui_rect_t rect,
                      rmgui_rect_t clip, const rmgui_layer_transform_t *t,
                      const rmgui_layer_shadow_t *shadow)
{
    rmgui_layer_target_t out;
    rmgui_rect_t held = rmgui_rect_intersect(rect, sheet_rect());
    plane_t scratch = {NULL, 0};
    int surface = t->scale_x_q16 != RMGUI_MOTION_ONE || t->scale_y_q16 != RMGUI_MOTION_ONE ||
                  t->rotation_turns_q16 != 0 || t->opacity != 255;
    int stages;

    memset(p, 0, sizeof *p);
    p->layer = layer;
    p->rect = rect;
    if (target->kind == RMGUI_TARGET_RECORD) {
        p->clip = rmgui_rect_intersect(clip, g.paint_damage);
        if (show_scope_begin(target, rect, p->clip, t, shadow) != 0) return -1;
        p->mode = PAINT_SURFACE;
        p->t = *t;
        p->shadowed = shadow != NULL;
        if (shadow != NULL) p->shadow = *shadow;
        p->bounds = visual_bounds(rect, clip, t, shadow);
        return 0;
    }
    p->dx = surface ? 0 : t->offset_x_q16 / RMGUI_MOTION_ONE;
    p->dy = surface ? 0 : t->offset_y_q16 / RMGUI_MOTION_ONE;
    stages = surface || p->dx != 0 || p->dy != 0;
    if (stages && an.staged)
        return -1;
    if (stages && !surface && !rect_empty(held) && scratch_fit(held.w, held.h, &scratch) != 0)
        return -1;
    if ((surface || shadow != NULL) &&
        layer_fit(layer, rect, shadow != NULL ? shadow->blur_px : 0) != 0)
        return -1;
    p->composed = surface && (rect.w > layer->surface.width || rect.h > layer->surface.height);
    if (p->composed && (rmgui_layer_bounds(rect, t, shadow,
                        shadow != NULL ? shadow->blur_px : 0).w == 0 ||
                        scratch_fit(rect.w, rect.h, &scratch) != 0))
        return -1;
    /* Direct inside a staged paint, it writes only the pixels that holds. */
    if (an.staged)
        clip = rmgui_rect_intersect(clip, an.held);
    p->clip = rmgui_rect_intersect(clip, g.paint_damage);
    if (!p->composed && SHOW(rmgui_layer_begin)(layer, &g.fb, rect, p->clip, t, shadow, &out) != 0)
        return -1;
    p->t = *t;
    p->shadowed = shadow != NULL;
    if (shadow != NULL)
        p->shadow = *shadow;
    p->bounds = visual_bounds(rect, clip, t, shadow);
    if (!stages) {
        p->mode = PAINT_DIRECT;
        return 0;
    }
    p->held = held;
    if (surface) {
        /* The surface (composed: the scratch, cleared as begin clears the
         * surface) parks the sheet's pixels; the element paints over
         * transparent, as it would into the surface. */
        p->mode = PAINT_SURFACE;
        if (p->composed) {
            p->source = (rmgui_fb_t){rect.w, rect.h, scratch.pixels};
            memset(scratch.pixels, 0, (size_t)rect.w * (size_t)rect.h * RMGUI_FB_BYTES_PER_PIXEL);
            out.fb = &p->source;
        }
        p->target = out.fb;
        if (!rect_empty(held)) {
            block_copy(plane_of(p->target), held.x - rect.x, held.y - rect.y, plane_of(&g.fb),
                       held);
            rmgui_fb_fill_rect(&g.fb, held, (rmgui_color_t){0, 0, 0, 0});
        }
        an.backdrop = p;
    } else {
        /* The scratch parks the sheet's pixels; the element paints over
         * what the sheet holds under its moved rect, staged beneath it. The
         * moved pixels lie on the sheet and come from inside `held`. */
        rmgui_rect_t from =
            rmgui_rect_intersect(rmgui_rect_intersect(out.rect, out.clip), sheet_rect());
        rmgui_rect_t to = rmgui_rect_intersect(
            (rmgui_rect_t){from.x - p->dx, from.y - p->dy, from.w, from.h}, sheet_rect());
        p->mode = PAINT_MOVED;
        p->moved = (rmgui_rect_t){to.x + p->dx, to.y + p->dy, to.w, to.h};
        if (!rect_empty(held))
            block_copy(scratch, 0, 0, plane_of(&g.fb), held);
        if (!rect_empty(to))
            block_move(plane_of(&g.fb), p->moved, -p->dx, -p->dy);
    }
    an.staged = 1;
    an.held = held;
    return 0;
}

/* The visual of slot i's element: *t with the lean added, *shadow following
 * the corners its class's painter draws; the RMGUI_ELEMENT_MOTION_VISUAL_
 * flags, 0 when it paints plainly or its style does not resolve. */
static unsigned visual_of(int i, rmgui_layer_transform_t *t, rmgui_layer_shadow_t *shadow)
{
    rmgui_style_resolved_t rs;
    unsigned flags;

    if (resolved_of(slot_class(i), &rs) != 0)
        return 0;
    flags = SHOW(rmgui_element_motion_visual)(SHOW(rmgui_motion_store_motion)(&an.store, i),
                                              &rs, rmgui_corner_radii_uniform(rs.corner_radius), t, shadow);
    if (lean_apply(&an.slots[i].lean, t))
        flags |= SHOW(RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM);
    return flags;
}

/* 1 when the visual's shadow is a hover glow, which anim_glows_under casts
 * beneath the element rather than its own paint. */
static int glows(unsigned flags, const rmgui_layer_shadow_t *shadow)
{
    return (flags & SHOW(RMGUI_ELEMENT_MOTION_VISUAL_SHADOW)) != 0 &&
           shadow->mode == RMGUI_DRAW_MODE_ADD;
}

/* Open paint `p` of node `index` through slot i's visual (its glow, if
 * any, was cast when its visual root painted). p->mode says how the node
 * is to be painted; PAINT_NONE paints it plainly. */
static void paint_open(rmgui_target_t *target, anim_paint_t *p, int i, size_t index,
                       const rmgui_layout_snapshot_node_t *node)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    anim_slot_t *slot = &an.slots[i];
    size_t root = visual_root(snapshot, index);
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    unsigned flags = visual_of(i, &t, &shadow);

    memset(p, 0, sizeof *p);
    if (glows(flags, &shadow) && root == index)
        slot->glow_path = cast_glow(target, i, index, node, shadow, node_clip(index)) == 0
                              ? PATH_DIRECT
                              : PATH_FALLBACK;
    slot->path = glows(flags, &shadow) ? slot->glow_path : PATH_PLAIN;
    slot->glow_path = PATH_PLAIN;
    if (glows(flags, &shadow))
        flags &= ~RMGUI_ELEMENT_MOTION_VISUAL_SHADOW;
    if (flags == 0)
        return;
    if (open_layer(target, p, &slot->layer, node->rect, node_clip(root), &t,
                   (flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) != 0 ? &shadow : NULL) != 0) {
        slot->path = PATH_FALLBACK;
        ++an.fallbacks;
        return;
    }
    seen_put(seen_of(rmgui_motion_store_id(&an.store, i), NULL, SEEN_ELEMENT, p->mode, p->rect,
                     &p->t, p->shadowed ? &p->shadow : NULL, p->bounds));
    slot->path = p->mode == PAINT_SURFACE ? PATH_SURFACE : PATH_DIRECT;
}

void anim_glows_under(rmgui_target_t *target, int prepare, size_t root)
{
    if (prepare) return;

    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    int i;

    for (i = 0; snapshot != NULL && i < ANIM_SLOTS; ++i) {
        uint64_t id = rmgui_motion_store_id(&an.store, i);
        rmgui_layer_transform_t t;
        rmgui_layer_shadow_t shadow;
        size_t index = 0;
        if (id == 0 || rmgui_layout_find(&g.kernel, id, &index) != 0 ||
            index >= snapshot->node_count || index == root ||
            animated_class(index) != slot_class(i) || !snapshot->nodes[index].visible ||
            visual_root(snapshot, index) != root ||
            !glows(visual_of(i, &t, &shadow), &shadow))
            continue;
        an.slots[i].glow_path = cast_glow(target, i, index, &snapshot->nodes[index], shadow,
                                          node_clip(root)) == 0
                                    ? PATH_DIRECT
                                    : PATH_FALLBACK;
        an.fallbacks += an.slots[i].glow_path == PATH_FALLBACK;
    }
}

static void paint_close(rmgui_target_t *target, anim_paint_t *p)
{
    plane_t scratch = {an.scratch, p->held.w};
    if (target->kind == RMGUI_TARGET_RECORD) {
        if (p->mode != PAINT_NONE) show_scope_end(target);
        memset(p, 0, sizeof *p);
        return;
    }

    switch (p->mode) {
    case PAINT_SURFACE:
        /* The surface (composed: the scratch) takes the element, the sheet
         * its pixels back. A composite refused at the close loses the
         * element's frame and counts a fallback. */
        an.staged = 0;
        an.backdrop = NULL;
        if (!rect_empty(p->held))
            block_swap(plane_of(&g.fb), p->held, plane_of(p->target), p->held.x - p->rect.x,
                       p->held.y - p->rect.y);
        if (!p->composed)
            SHOW(rmgui_layer_end)(p->layer);
        else if (SHOW(rmgui_layer_composite)(p->layer, &g.fb, &p->source, p->rect, p->clip,
                                             &p->t, p->shadowed ? &p->shadow : NULL) != 0)
            ++an.fallbacks;
        break;
    case PAINT_MOVED:
        /* The scratch takes the element, the sheet its pixels back; then
         * the element's staged pixels land on the moved rect. */
        an.staged = 0;
        if (!rect_empty(p->held))
            block_swap(plane_of(&g.fb), p->held, scratch, 0, 0);
        if (!rect_empty(p->moved))
            block_copy(plane_of(&g.fb), p->moved.x, p->moved.y, scratch,
                       (rmgui_rect_t){p->moved.x - p->dx - p->held.x,
                                      p->moved.y - p->dy - p->held.y, p->moved.w, p->moved.h});
        rmgui_layer_end(p->layer);
        break;
    case PAINT_DIRECT:
        rmgui_layer_end(p->layer);
        break;
    case PAINT_NONE:
    default:
        break;
    }
    memset(p, 0, sizeof *p);
}

void anim_paint_begin(rmgui_target_t *target, int prepare, size_t index, const rmgui_layout_snapshot_node_t *node)
{
    if (prepare) return;

    int i = node->id != 0 ? rmgui_motion_store_find(&an.store, node->id) : -1;

    if (i < 0 || slot_class(i) != animated_class(index))
        return;
    if (g.roles[index].role == ROLE_SETTINGS) {
        anim_group_end(target, prepare);
        paint_open(target, &an.group, i, index, node);
        return;
    }
    paint_open(target, &an.element, i, index, node);
}

void anim_paint_end(rmgui_target_t *target, int prepare)
{
    if (prepare) return;

    paint_close(target, &an.element);
}

void anim_group_end(rmgui_target_t *target, int prepare)
{
    if (prepare) return;

    paint_close(target, &an.element);
    paint_close(target, &an.group);
}

/* ------------------------------------------------------ page-painted lifts */

/* Drops `lift`: at rest, no layer. */
static void lift_drop(anim_lift_t *lift)
{
    rmgui_layer_free(&lift->layer);
    memset(lift, 0, sizeof *lift);
}

void anim_lift_hold(anim_lift_t *lift, rmgui_style_class_t class_id, int lifted,
                    rmgui_rect_t rect)
{
    rmgui_style_motion_resolved_t style;

    lift->rect = rect;
    lift->class_id = class_id;
    if (!lift->live) {
        if (!lifted || style_of(class_id, &style) != 0 || !style_moves(&style))
            return;
        rmgui_element_motion_init(&lift->motion, &style);
        rmgui_element_sway_init(&lift->lean.sway, &style);
        lift->live = 1;
    }
    (void)rmgui_element_motion_set_levels(&lift->motion,
                                          lifted ? RMGUI_ELEMENT_MOTION_LIFTED : 0u);
    lean_follow(&lift->lean, lifted, rect);
}

unsigned anim_lift_step(anim_lift_t *lift, rmgui_style_class_t class_id, uint16_t dt_ms)
{
    rmgui_style_motion_resolved_t style;

    if (!lift->live)
        return 0;
    if (style_of(class_id, &style) != 0) {
        lift_drop(lift);
        return 0;
    }
    (void)rmgui_element_motion_step(&lift->motion, &style, dt_ms);
    (void)rmgui_element_sway_step(&lift->lean.sway, &style, dt_ms);
    if (rmgui_element_motion_is_at_rest(&lift->motion) && !lean_active(&lift->lean)) {
        lift_drop(lift);
        return 0;
    }
    return rmgui_element_motion_is_moving(&lift->motion) ||
                   rmgui_element_sway_is_moving(&lift->lean.sway)
               ? 1u
               : 0u;
}

unsigned anim_lift_visual(const anim_lift_t *lift, rmgui_style_class_t class_id,
                          rmgui_layer_transform_t *t, rmgui_layer_shadow_t *shadow)
{
    static const rmgui_layer_transform_t identity = RMGUI_LAYER_IDENTITY;
    rmgui_style_resolved_t rs;
    unsigned flags;

    *t = identity;
    memset(shadow, 0, sizeof *shadow);
    if (!lift->live || resolved_of(class_id, &rs) != 0)
        return 0;
    flags = rmgui_element_motion_visual(&lift->motion, &rs,
                                       rmgui_corner_radii_uniform(rs.corner_radius), t, shadow);
    if (lean_apply(&lift->lean, t))
        flags |= RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM;
    return flags;
}

int anim_lift_open(rmgui_target_t *target, int prepare, anim_lift_t *lift, rmgui_style_class_t class_id, rmgui_rect_t rect,
                   rmgui_rect_t clip)
{
    if (prepare) return -1;
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    unsigned flags = anim_lift_visual(lift, class_id, &t, &shadow);

    if (flags == 0 || an.host.mode != PAINT_NONE)
        return -1;
    if (open_layer(target, &an.host, &lift->layer, rect, clip, &t,
                   (flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) != 0 ? &shadow : NULL) != 0) {
        ++an.fallbacks;
        return -1;
    }
    seen_put(seen_of(0, lift, SEEN_LIFT, an.host.mode, rect, &an.host.t,
                     an.host.shadowed ? &an.host.shadow : NULL, an.host.bounds));
    return 0;
}

void anim_lift_close(rmgui_target_t *target, int prepare)
{
    if (prepare) return;
    paint_close(target, &an.host);
}

void anim_frame_done(void)
{
    seen_rotate();
}


int anim_damage_take(rmgui_rect_t *out)
{
    int known = an.damage_known;

    *out = known ? an.damage : sheet_rect();
    an.damage = (rmgui_rect_t){0, 0, 0, 0};
    an.damage_known = 1;
    if (!known)
        return -1;
    return rect_empty(*out) ? 0 : 1;
}

/* A visual that carries its element: its pixels come from the element's
 * paint as a whole (a surface or a moved paint), so a paint repainting
 * part of it repaints all of it. */
static int carried(const seen_t *s)
{
    return s->mode == PAINT_SURFACE || s->mode == PAINT_MOVED;
}

/* Joins into *damage the bounds of every carried visual of `seen` that it
 * meets but does not hold; 1 when *damage grew. */
static int seen_uncut(const seen_t *seen, size_t count, rmgui_rect_t *damage)
{
    int grew = 0;
    size_t i;

    for (i = 0; i < count; ++i)
        if (carried(&seen[i]) && !rect_empty(rmgui_rect_intersect(seen[i].bounds, *damage)) &&
            !rect_inside(seen[i].bounds, *damage)) {
            *damage = rect_join(*damage, seen[i].bounds);
            grew = 1;
        }
    return grew;
}

/* The visuals of the slots the next paint records, as the slots say: the
 * glow and the element visual of every visible element with one, as
 * paint_open, cast_glow and open_layer record them outside a staged paint.
 * Their count; at most SEEN_MAX in out[]. */
static size_t seen_ahead(seen_t *out)
{
    static const rmgui_layer_transform_t identity = RMGUI_LAYER_IDENTITY;
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    size_t count = 0;
    int i;

    for (i = 0; snapshot != NULL && i < ANIM_SLOTS && count < SEEN_MAX; ++i) {
        uint64_t id = rmgui_motion_store_id(&an.store, i);
        const rmgui_layout_snapshot_node_t *node;
        rmgui_layer_transform_t t;
        rmgui_layer_shadow_t shadow;
        size_t index = 0;
        size_t root;
        unsigned flags;

        if (id == 0 || rmgui_layout_find(&g.kernel, id, &index) != 0 ||
            index >= snapshot->node_count || animated_class(index) != slot_class(i) ||
            !snapshot->nodes[index].visible)
            continue;
        node = &snapshot->nodes[index];
        root = visual_root(snapshot, index);
        flags = visual_of(i, &t, &shadow);
        if (glows(flags, &shadow)) {
            rmgui_layer_shadow_t glow = shadow;
            rmgui_rect_t clip = node_clip(root);
            rmgui_rect_t source = glow_source(index, node, &glow, &clip);

            if (source.w > 0 && source.h > 0 && clip.w > 0 && clip.h > 0)
                out[count++] = seen_of(id, NULL, SEEN_GLOW, PAINT_DIRECT, source,
                                       &identity, &glow,
                                       visual_bounds(source, clip, &identity, &glow));
            flags &= ~RMGUI_ELEMENT_MOTION_VISUAL_SHADOW;
        }
        if (flags != 0 && count < SEEN_MAX) {
            const rmgui_layer_shadow_t *cast =
                (flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW) != 0 ? &shadow : NULL;
            int surface = t.scale_x_q16 != RMGUI_MOTION_ONE ||
                          t.scale_y_q16 != RMGUI_MOTION_ONE || t.rotation_turns_q16 != 0 ||
                          t.opacity != 255;
            int moved = !surface && (t.offset_x_q16 / RMGUI_MOTION_ONE != 0 ||
                                     t.offset_y_q16 / RMGUI_MOTION_ONE != 0);

            out[count++] = seen_of(id, NULL, SEEN_ELEMENT,
                                   surface ? PAINT_SURFACE : moved ? PAINT_MOVED : PAINT_DIRECT,
                                   node->rect, &t, cast,
                                   visual_bounds(node->rect, node_clip(root), &t, cast));
        }
    }
    for (size_t i = 0; i < an.seen_count[!an.now] && count < SEEN_MAX; ++i) {
        const seen_t *was = &an.seen[!an.now][i];
        const anim_lift_t *lift = was->lift;
        rmgui_layer_transform_t t;
        rmgui_layer_shadow_t shadow;
        unsigned flags;
        if (was->kind != SEEN_LIFT || lift == NULL || !lift->live) continue;
        flags = anim_lift_visual(lift, lift->class_id, &t, &shadow);
        if (flags != 0) {
            const rmgui_layer_shadow_t *cast =
                flags & RMGUI_ELEMENT_MOTION_VISUAL_SHADOW ? &shadow : NULL;
            out[count++] = seen_of(0, lift, SEEN_LIFT, was->mode, lift->rect,
                &t, cast, visual_bounds(lift->rect, sheet_rect(), &t, cast));
        }
    }
    return count;
}

int anim_damage_ahead(rmgui_rect_t *damage, int *visuals)
{
    const seen_t *was = an.seen[!an.now];
    size_t was_count = an.seen_count[!an.now];
    size_t count;
    if (!an.damage_known) {
        *damage = sheet_rect();
        return -1;
    }
    count = seen_ahead(an.ahead);
    if (visuals != NULL)
        *visuals = was_count != 0 || count != 0;
    seen_diff(was, was_count, an.ahead, count, damage);
    while (seen_uncut(was, was_count, damage) | seen_uncut(an.ahead, count, damage))
        ;
    *damage = rmgui_rect_intersect(*damage, sheet_rect());
    return rect_empty(*damage) ? 0 : 1;
}

int anim_damage_whole(rmgui_rect_t damage)
{
    return !seen_uncut(an.seen[!an.now], an.seen_count[!an.now], &damage);
}

/* ------------------------------------------------------------- receipts */

static const char *role_name(role_kind_t role)
{
    switch (role) {
    case ROLE_PAGE_TAB: return "page-tab";
    case ROLE_BANK_TAB: return "bank-tab";
    case ROLE_GROUP_TAB: return "group-tab";
    case ROLE_STRIP_STEP: return "strip-step";
    case ROLE_SETTINGS_BUTTON: return "settings-button";
    case ROLE_TOGGLE: return "toggle";
    case ROLE_VAR_STEP: return "var-step";
    case ROLE_VAR_CYCLE: return "var-cycle";
    case ROLE_RESET: return "reset";
    case ROLE_EXPORT: return "export";
    case ROLE_IMPORT: return "import";
    case ROLE_REPORT: return "report";
    case ROLE_VAR_TRACK: return "var-track";
    case ROLE_CHOICE: return "choice";
    case ROLE_CHOICE_OPTION: return "choice-option";
    case ROLE_SETTINGS: return "settings";
    case ROLE_SPECIMEN: return "specimen";
    default: return "-";
    }
}

/* The index of the n-th slot in use, or -1. */
static int nth_slot(int n)
{
    int i;
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (rmgui_motion_store_id(&an.store, i) != 0 && n-- == 0)
            return i;
    }
    return -1;
}

int rmgui_showcase_anim_count(void)
{
    return g.ready ? active_count() : 0;
}

const char *rmgui_showcase_anim_line(int n)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    int i = g.ready && n >= 0 ? nth_slot(n) : -1;
    const anim_slot_t *slot = i >= 0 ? &an.slots[i] : NULL;
    const rmgui_element_motion_t *motion = rmgui_motion_store_motion(&an.store, i);
    uint64_t id = rmgui_motion_store_id(&an.store, i);
    static const char *const SHADOW_MODES[] = {"over", "add"};
    rmgui_style_resolved_t rs;
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    size_t index = 0;
    int found;

    if (slot == NULL || resolved_of(slot_class(i), &rs) != 0) {
        g.line[0] = '\0';
        return g.line;
    }
    found = snapshot != NULL && rmgui_layout_find(&g.kernel, id, &index) == 0 &&
            index < snapshot->node_count;
    (void)rmgui_element_motion_visual(motion, &rs, rmgui_corner_radii_uniform(rs.corner_radius), &t, &shadow);
    (void)snprintf(g.line, sizeof g.line,
                   "node=%u.%u role=%s class=%s levels=%c%c%c hover=%ld press=%ld lift=%ld "
                   "rest=%d moving=%d dx=%ld scale=%ld shadow=%s:%u blur=%d dy=%d path=%s "
                   "turn=%ld sway=%d radius=%d",
                   (unsigned)((id >> 20) & 0xfffffu), (unsigned)(id & 0xfffffu),
                   found ? role_name(g.roles[index].role) : "-",
                   CLASSES[slot_class(i)].name,
                   (slot->levels & RMGUI_ELEMENT_MOTION_HOVER) != 0 ? 'h' : '-',
                   (slot->levels & RMGUI_ELEMENT_MOTION_PRESSED) != 0 ? 'p' : '-',
                   (slot->levels & RMGUI_ELEMENT_MOTION_LIFTED) != 0 ? 'l' : '-',
                   (long)rmgui_element_motion_progress(motion, RMGUI_ELEMENT_MOTION_HOVER),
                   (long)rmgui_element_motion_progress(motion, RMGUI_ELEMENT_MOTION_PRESSED),
                   (long)rmgui_element_motion_progress(motion, RMGUI_ELEMENT_MOTION_LIFTED),
                   rmgui_element_motion_is_at_rest(motion),
                   rmgui_element_motion_is_moving(motion),
                   (long)(t.offset_x_q16 / RMGUI_MOTION_ONE), (long)t.scale_x_q16,
                   shadow.color.a == 0 ? "none"
                                       : SHADOW_MODES[shadow.mode == RMGUI_DRAW_MODE_ADD],
                   (unsigned)shadow.color.a, shadow.color.a == 0 ? 0 : shadow.blur_px,
                   shadow.color.a == 0 ? 0 : shadow.offset_y, PATH_NAMES[slot->path],
                   (long)lean_turns(&slot->lean),
                   rmgui_element_sway_is_moving(&slot->lean.sway), shadow.radii.top_left);
    return g.line;
}

const char *rmgui_showcase_anims_line(void)
{
    (void)snprintf(g.line, sizeof g.line, "active=%d fallback=%u wake=%u generation=%lu",
                   g.ready ? active_count() : 0, g.ready ? an.fallbacks : 0u,
                   g.ready ? anim_wake() : 0u,
                   g.ready ? (unsigned long)SHOW(rmgui_motion_store_generation)(&an.store)
                           : 0ul);
    return g.line;
}
