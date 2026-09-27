/*
 * rmgui_showcase_anim.c — authored interaction motion on every interactive
 * element of the sheet: the top bar's tabs and buttons, each class page's
 * live element and its parts, the inspector's controls and the Settings
 * window, each driven by rmgui_element_motion_* from its class's resolved
 * motion record and painted through layer.h. Part of the showcase host; see
 * rmgui_showcase_internal.h.
 *
 * One store of ANIM_SLOTS slots keyed by node id holds the elements whose
 * motion is in flight. A slot is taken when its element first holds a level
 * (hover, press, lift) or receives a trigger (refusal, attention shake),
 * and released, its layer freed, once its motion is at rest or its node is
 * no longer in the tree. Levels are read from the input state (the hovered
 * and pressed nodes, the Settings window's title drag), so the store reads
 * the same whether or not a frame ran between an input and a clock step.
 * Motion advances only by the showcase clock's dt. An element whose motion
 * yields no visual is painted exactly as it is without motion.
 *
 * Painters draw into g.fb at the node's arranged rect. The surface path
 * (a scale) and a moved direct path (a shake) therefore paint the element
 * into a sheet-sized scratch at its arranged rect, with g.fb holding the
 * scratch meanwhile: the surface path copies the element's rect into the
 * layer's surface, the moved direct path stages the sheet's pixels under the
 * moved rect beneath it first and copies the result back to the moved rect.
 * The Settings window paints as one group: every node of its overlay tree
 * goes through the window's one layer. Inside a group holding the scratch,
 * an element that needs the scratch too paints plainly and counts a
 * fallback; one needing only a direct shadow still gets it.
 */
#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <string.h>

#define ANIM_SLOTS 32

typedef enum { PATH_PLAIN, PATH_DIRECT, PATH_SURFACE, PATH_FALLBACK } anim_path_t;

static const char *const PATH_NAMES[] = {"plain", "direct", "surface", "fallback"};

typedef struct {
    uint64_t id; /* 0: the slot is free */
    rmgui_style_class_t class_id;
    unsigned levels; /* the RMGUI_ELEMENT_MOTION_ levels last set */
    rmgui_element_motion_t motion;
    rmgui_layer_t layer;
    anim_path_t path; /* how the last frame painted the element */
} anim_slot_t;

/* How one open paint reaches the sheet. */
typedef enum {
    PAINT_NONE,    /* nothing open: the element paints plainly */
    PAINT_DIRECT,  /* layer begun on the direct path at the arranged rect */
    PAINT_MOVED,   /* direct path at a moved rect, painted through the scratch */
    PAINT_SURFACE  /* surface path, painted through the scratch */
} paint_mode_t;

typedef struct {
    paint_mode_t mode;
    anim_slot_t *slot;
    rmgui_rect_t rect, clip;
    rmgui_fb_t *target; /* PAINT_SURFACE: where the layer wants the element */
    /* PAINT_MOVED: the destination pixels the element may cover, and the
     * offset from the arranged rect to the moved one. */
    rmgui_rect_t moved;
    int dx, dy;
} anim_paint_t;

static struct {
    anim_slot_t slots[ANIM_SLOTS];
    unsigned fallbacks; /* plain paints of an element with a visual, since init */
    /* Sheet-sized; allocated while a slot is in use and paints through it.
     * While `staged`, g.fb holds it and this holds the sheet. */
    rmgui_fb_t scratch;
    int staged;
    anim_paint_t element; /* the element being painted */
    anim_paint_t group;   /* the Settings window's open group */
} an;

/* ------------------------------------------------------------ the store */

/* The class node `index` animates as, or RMGUI_STYLE_CLASS_COUNT when it is
 * no animated element: static specimens and exhibit cells never animate. */
static rmgui_style_class_t animated_class(size_t index)
{
    const node_role_t *role = &g.roles[index];
    int slot;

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

/* The motion record `class_id` resolves to at the sheet's scale; 0, or -1
 * when the installed declaration does not resolve it. */
static int style_of(rmgui_style_class_t class_id, rmgui_style_motion_resolved_t *out)
{
    rmgui_style_resolved_t rs;
    if (resolve(class_id, RMGUI_STYLE_STATE_NORMAL, &rs) != 0)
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
    size_t i;
    for (i = 0; i < ANIM_SLOTS; ++i)
        n += an.slots[i].id != 0;
    return n;
}

static void slot_release(anim_slot_t *slot)
{
    rmgui_layer_free(&slot->layer);
    memset(slot, 0, sizeof *slot);
}

static anim_slot_t *slot_of(uint64_t id)
{
    size_t i;
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (an.slots[i].id == id)
            return &an.slots[i];
    }
    return NULL;
}

/* The slot of node `index`, taken at rest when it has none (or holds it for
 * another class); NULL when the node is no animated element, its class has
 * no motion, or the store is full, which counts a fallback. */
static anim_slot_t *slot_take(size_t index)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_style_class_t class_id = animated_class(index);
    rmgui_style_motion_resolved_t style;
    anim_slot_t *slot;
    uint64_t id;

    if (class_id == RMGUI_STYLE_CLASS_COUNT || snapshot == NULL ||
        index >= snapshot->node_count || style_of(class_id, &style) != 0)
        return NULL;
    id = snapshot->nodes[index].id;
    slot = slot_of(id);
    if (slot != NULL && slot->class_id == class_id)
        return slot;
    if (slot != NULL)
        slot_release(slot);
    if (!style_moves(&style))
        return NULL;
    if ((slot = slot_of(0)) == NULL) {
        ++an.fallbacks;
        return NULL;
    }
    slot->id = id;
    slot->class_id = class_id;
    SHOW(rmgui_element_motion_init)(&slot->motion, &style);
    return slot;
}

/* Hold the levels node `index` has, taking its slot when it holds any. */
static void hold_levels(int index)
{
    anim_slot_t *slot;
    unsigned levels;

    if (index < 0 || animated_class((size_t)index) == RMGUI_STYLE_CLASS_COUNT)
        return;
    levels = levels_of((size_t)index);
    if (levels == 0 || (slot = slot_take((size_t)index)) == NULL)
        return;
    slot->levels = levels;
    (void)SHOW(rmgui_element_motion_set_levels)(&slot->motion, levels);
}

void anim_sync(void)
{
    size_t i;

    for (i = 0; i < ANIM_SLOTS; ++i) {
        anim_slot_t *slot = &an.slots[i];
        size_t index = 0;
        if (slot->id == 0)
            continue;
        if (rmgui_layout_find(&g.kernel, slot->id, &index) != 0 ||
            animated_class(index) != slot->class_id) {
            slot_release(slot);
            continue;
        }
        slot->levels = levels_of(index);
        (void)rmgui_element_motion_set_levels(&slot->motion, slot->levels);
        if (SHOW(rmgui_element_motion_is_at_rest)(&slot->motion))
            slot_release(slot);
    }
    hold_levels(g.hover_node);
    hold_levels(g.press_node);
    hold_levels(settings_lifted_node());
}

unsigned anim_advance(uint16_t dt_ms)
{
    int moving = 0;
    size_t i;

    anim_sync();
    for (i = 0; i < ANIM_SLOTS; ++i) {
        anim_slot_t *slot = &an.slots[i];
        rmgui_style_motion_resolved_t style;
        if (slot->id == 0)
            continue;
        if (style_of(slot->class_id, &style) != 0) {
            slot_release(slot);
            continue;
        }
        (void)SHOW(rmgui_element_motion_step)(&slot->motion, &style, dt_ms);
        if (rmgui_element_motion_is_at_rest(&slot->motion)) {
            slot_release(slot);
            continue;
        }
        moving |= SHOW(rmgui_element_motion_is_moving)(&slot->motion);
    }
    return moving ? 1u : 0u;
}

/* 1 while a slot's next step changes its visual. */
static unsigned anim_wake(void)
{
    size_t i;
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (an.slots[i].id != 0 && rmgui_element_motion_is_moving(&an.slots[i].motion))
            return 1;
    }
    return 0;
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
    anim_slot_t *slot;

    if (index < 0 || (slot = slot_take((size_t)index)) == NULL ||
        style_of(slot->class_id, &style) != 0)
        return;
    if (!SHOW(rmgui_element_motion_refuse)(&slot->motion, &style, refusal_seed(slot->id)) &&
        rmgui_element_motion_is_at_rest(&slot->motion))
        slot_release(slot);
}

void anim_shake(int index)
{
    rmgui_style_motion_resolved_t style;
    anim_slot_t *slot;

    if (index < 0 || (slot = slot_take((size_t)index)) == NULL ||
        style_of(slot->class_id, &style) != 0)
        return;
    if (!SHOW(rmgui_element_motion_shake)(&slot->motion, &style) &&
        rmgui_element_motion_is_at_rest(&slot->motion))
        slot_release(slot);
}

void anim_reset(void)
{
    size_t i;
    for (i = 0; i < ANIM_SLOTS; ++i)
        slot_release(&an.slots[i]);
    rmgui_fb_free(&an.scratch);
    memset(&an, 0, sizeof an);
}

/* ------------------------------------------------------------- painting */

/* Swap g.fb and the scratch: painters then draw into the other one. */
static void swap_scratch(void)
{
    rmgui_fb_t sheet = g.fb;
    g.fb = an.scratch;
    an.scratch = sheet;
    an.staged = !an.staged;
}

/* Copy the pixels of `src` inside `r` to `dst` moved by (dx, dy), clipped
 * to both. */
static void copy_moved(rmgui_fb_t *dst, const rmgui_fb_t *src, rmgui_rect_t r, int dx,
                       int dy)
{
    rmgui_rect_t from = rmgui_rect_intersect(r, (rmgui_rect_t){0, 0, src->width, src->height});
    rmgui_rect_t to = rmgui_rect_intersect(
        (rmgui_rect_t){from.x + dx, from.y + dy, from.w, from.h},
        (rmgui_rect_t){0, 0, dst->width, dst->height});
    int y;

    for (y = 0; y < to.h; ++y) {
        size_t d = ((size_t)(to.y + y) * (size_t)dst->width + (size_t)to.x) *
                   RMGUI_FB_BYTES_PER_PIXEL;
        size_t s = ((size_t)(to.y + y - dy) * (size_t)src->width + (size_t)(to.x - dx)) *
                   RMGUI_FB_BYTES_PER_PIXEL;
        memcpy(dst->pixels + d, src->pixels + s,
               (size_t)to.w * RMGUI_FB_BYTES_PER_PIXEL);
    }
}

/* A layer exactly the size of `rect` at the sheet's scale; 0, or -1 when
 * the layer cannot hold it. */
static int layer_fit(rmgui_layer_t *layer, rmgui_rect_t rect)
{
    if (layer->scale_percent == g.scale_percent && layer->surface.width == rect.w &&
        layer->surface.height == rect.h)
        return 0;
    rmgui_layer_free(layer);
    return SHOW(rmgui_layer_alloc)(layer, rect.w, rect.h, g.scale_percent);
}

/* The scratch at the sheet's size; 0, or -1 when it cannot be had. */
static int scratch_fit(void)
{
    if (an.scratch.width == g.fb.width && an.scratch.height == g.fb.height)
        return 0;
    if (an.scratch.pixels == NULL)
        return rmgui_fb_alloc(&an.scratch, g.fb.width, g.fb.height);
    return rmgui_fb_resize(&an.scratch, g.fb.width, g.fb.height);
}

static void fall_back(anim_paint_t *p)
{
    p->slot->path = PATH_FALLBACK;
    p->mode = PAINT_NONE;
    ++an.fallbacks;
}

/*
 * Where the visual of node `index` may reach: inside the nearest ancestor
 * that scrolls its content or roots an overlay's tree (the viewport or
 * layer the element lives in), else inside the whole tree's root. Every
 * container clips its children to its own rect, so the node's own clip
 * would cut a glow or shadow at its parent's edge.
 */
static rmgui_rect_t visual_clip(const rmgui_layout_snapshot_t *snapshot, size_t index)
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
    return snapshot->nodes[at].clip;
}

/* Open paint `p` of node `index` through `slot`'s visual. p->mode says how
 * the node is to be painted; PAINT_NONE paints it plainly. */
static void paint_open(anim_paint_t *p, anim_slot_t *slot, size_t index,
                       const rmgui_layout_snapshot_node_t *node)
{
    rmgui_style_motion_resolved_t style;
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    rmgui_layer_target_t out;
    unsigned flags;
    int transformed;
    int surface;
    int casts;

    memset(p, 0, sizeof *p);
    p->slot = slot;
    slot->path = PATH_PLAIN;
    if (style_of(slot->class_id, &style) != 0)
        return;
    flags = SHOW(rmgui_element_motion_visual)(&slot->motion, &style, node->corner_radius,
                                              g.scale_percent, &t, &shadow);
    if (flags == 0)
        return;
    casts = (flags & SHOW(RMGUI_ELEMENT_MOTION_VISUAL_SHADOW)) != 0;
    transformed = (flags & SHOW(RMGUI_ELEMENT_MOTION_VISUAL_TRANSFORM)) != 0;
    /* The layer paints directly for a whole-pixel translation at scale 1,
     * through its surface otherwise. */
    surface = transformed &&
              (t.scale_x_q16 != RMGUI_MOTION_ONE || t.scale_y_q16 != RMGUI_MOTION_ONE);
    p->rect = node->rect;
    p->clip = visual_clip(rmgui_layout_snapshot(&g.kernel), index);
    p->dx = transformed && !surface ? t.offset_x_q16 / RMGUI_MOTION_ONE : 0;
    p->dy = transformed && !surface ? t.offset_y_q16 / RMGUI_MOTION_ONE : 0;
    if ((surface || p->dx != 0 || p->dy != 0) && (an.staged || scratch_fit() != 0)) {
        fall_back(p);
        return;
    }
    if ((surface || casts) && layer_fit(&slot->layer, p->rect) != 0) {
        fall_back(p);
        return;
    }
    if (SHOW(rmgui_layer_begin)(&slot->layer, &g.fb, p->rect, p->clip, &t,
                                casts ? &shadow : NULL, &out) != 0) {
        fall_back(p);
        return;
    }
    if (surface) {
        rmgui_fb_fill_rect(&an.scratch, p->rect, (rmgui_color_t){0, 0, 0, 0});
        swap_scratch();
        p->mode = PAINT_SURFACE;
        p->target = out.fb;
        slot->path = PATH_SURFACE;
        return;
    }
    slot->path = PATH_DIRECT;
    if (p->dx == 0 && p->dy == 0) {
        p->mode = PAINT_DIRECT;
        return;
    }
    /* The element paints at its arranged rect over what the sheet holds
     * under its moved rect. */
    p->moved = rmgui_rect_intersect(out.rect, out.clip);
    copy_moved(&an.scratch, &g.fb, p->moved, -p->dx, -p->dy);
    swap_scratch();
    p->mode = PAINT_MOVED;
}

static void paint_close(anim_paint_t *p)
{
    rmgui_layer_t *layer = p->slot != NULL ? &p->slot->layer : NULL;

    switch (p->mode) {
    case PAINT_SURFACE:
        swap_scratch();
        rmgui_fb_blit(p->target, &an.scratch, -p->rect.x, -p->rect.y);
        SHOW(rmgui_layer_end)(layer);
        break;
    case PAINT_MOVED:
        swap_scratch();
        copy_moved(&g.fb, &an.scratch,
                   (rmgui_rect_t){p->moved.x - p->dx, p->moved.y - p->dy, p->moved.w,
                                  p->moved.h},
                   p->dx, p->dy);
        rmgui_layer_end(layer);
        break;
    case PAINT_DIRECT:
        rmgui_layer_end(layer);
        break;
    case PAINT_NONE:
    default:
        break;
    }
    memset(p, 0, sizeof *p);
}

void anim_paint_begin(size_t index, const rmgui_layout_snapshot_node_t *node)
{
    anim_slot_t *slot = node->id != 0 ? slot_of(node->id) : NULL;

    if (slot == NULL || slot->class_id != animated_class(index))
        return;
    if (g.roles[index].role == ROLE_SETTINGS) {
        anim_group_end();
        paint_open(&an.group, slot, index, node);
        return;
    }
    paint_open(&an.element, slot, index, node);
}

void anim_paint_end(void)
{
    paint_close(&an.element);
}

void anim_group_end(void)
{
    paint_close(&an.element);
    paint_close(&an.group);
}

void anim_frame_done(void)
{
    if (active_count() == 0)
        rmgui_fb_free(&an.scratch);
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
    case ROLE_VAR_TRACK: return "var-track";
    case ROLE_CHOICE: return "choice";
    case ROLE_CHOICE_OPTION: return "choice-option";
    case ROLE_SETTINGS: return "settings";
    case ROLE_SPECIMEN: return "specimen";
    default: return "-";
    }
}

/* The n-th slot in use, or NULL. */
static const anim_slot_t *nth_slot(int n)
{
    size_t i;
    for (i = 0; i < ANIM_SLOTS; ++i) {
        if (an.slots[i].id != 0 && n-- == 0)
            return &an.slots[i];
    }
    return NULL;
}

int rmgui_showcase_anim_count(void)
{
    return g.ready ? active_count() : 0;
}

const char *rmgui_showcase_anim_line(int n)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    const anim_slot_t *slot = g.ready && n >= 0 ? nth_slot(n) : NULL;
    static const char *const SHADOW_MODES[] = {"over", "add"};
    rmgui_style_motion_resolved_t style;
    rmgui_layer_transform_t t;
    rmgui_layer_shadow_t shadow;
    size_t index = 0;
    int found;
    int radius;

    if (slot == NULL || style_of(slot->class_id, &style) != 0) {
        g.line[0] = '\0';
        return g.line;
    }
    found = snapshot != NULL && rmgui_layout_find(&g.kernel, slot->id, &index) == 0 &&
            index < snapshot->node_count;
    radius = found ? snapshot->nodes[index].corner_radius : 0;
    (void)rmgui_element_motion_visual(&slot->motion, &style, radius, g.scale_percent, &t,
                                      &shadow);
    (void)snprintf(g.line, sizeof g.line,
                   "node=%u.%u role=%s class=%s levels=%c%c%c hover=%ld press=%ld lift=%ld "
                   "rest=%d moving=%d dx=%ld scale=%ld shadow=%s:%u blur=%d dy=%d path=%s",
                   (unsigned)((slot->id >> 20) & 0xfffffu), (unsigned)(slot->id & 0xfffffu),
                   found ? role_name(g.roles[index].role) : "-",
                   CLASSES[slot->class_id].name,
                   (slot->levels & RMGUI_ELEMENT_MOTION_HOVER) != 0 ? 'h' : '-',
                   (slot->levels & RMGUI_ELEMENT_MOTION_PRESSED) != 0 ? 'p' : '-',
                   (slot->levels & RMGUI_ELEMENT_MOTION_LIFTED) != 0 ? 'l' : '-',
                   (long)rmgui_element_motion_progress(&slot->motion, RMGUI_ELEMENT_MOTION_HOVER),
                   (long)rmgui_element_motion_progress(&slot->motion,
                                                       RMGUI_ELEMENT_MOTION_PRESSED),
                   (long)rmgui_element_motion_progress(&slot->motion,
                                                       RMGUI_ELEMENT_MOTION_LIFTED),
                   rmgui_element_motion_is_at_rest(&slot->motion),
                   rmgui_element_motion_is_moving(&slot->motion),
                   (long)(t.offset_x_q16 / RMGUI_MOTION_ONE), (long)t.scale_x_q16,
                   shadow.color.a == 0 ? "none"
                                       : SHADOW_MODES[shadow.mode == RMGUI_DRAW_MODE_ADD],
                   (unsigned)shadow.color.a, shadow.color.a == 0 ? 0 : shadow.blur_px,
                   shadow.color.a == 0 ? 0 : shadow.offset_y, PATH_NAMES[slot->path]);
    return g.line;
}

const char *rmgui_showcase_anims_line(void)
{
    (void)snprintf(g.line, sizeof g.line, "active=%d fallback=%u wake=%u",
                   g.ready ? active_count() : 0, g.ready ? an.fallbacks : 0u,
                   g.ready ? anim_wake() : 0u);
    return g.line;
}
