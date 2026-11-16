/* Page-local topic selectors and transition ownership for the showcase. */
#ifndef RMGUI_SHOWCASE_TOPICS_H
#define RMGUI_SHOWCASE_TOPICS_H

#include "rmgui_showcase_internal.h"

#define TOPIC_VIEW_MAX 5
#define TOPIC_VIEW_CELL_BASE 4096
#define TAG_BUTTON_VIEWS 32u
#define TAG_TEXT_VIEWS 33u
#define TAG_EFFECTS_VIEWS 34u
#define TAG_BACKDROP_VIEWS 35u
#define TAG_TOPIC_SHAPES 36u
#define TAG_TOPIC_IMAGE_BUTTON 37u
#define TAG_TOPIC_TEXTURES 38u
#define TAG_TOPIC_RELIEF 39u
#define TAG_TOPIC_DOCUMENT 40u
#define TAG_TOPIC_TARGET 41u
#define TAG_DRAW_VIEWS 42u
#define TAG_TOPIC_GRADIENTS 43u
#define TAG_TOPIC_STROKES 44u
#define TAG_TOPIC_SKINFILL 45u

/* Each composing page owns one selector. labels/count/tag are fixed;
 * selected and button focus survive device-scale rebuilds. Only the active
 * child is mounted. */
typedef struct {
    const char *const *labels;
    unsigned count, tag;
    unsigned selected;
    rmgui_button_t buttons[TOPIC_VIEW_MAX];
    size_t nodes[TOPIC_VIEW_MAX];
    unsigned built;
} topic_views_t;

/* Append focusable, wrapping view controls under parent; 0 or -1. */
int topic_views_build(topic_views_t *views, int parent);
/* Paint a selector cell, clipped to node. Non-selector cells do nothing. */
void topic_views_paint(rmgui_target_t *target, int prepare, topic_views_t *views, const rmgui_layout_snapshot_node_t *node, int cell);
/* Process a selector event. Returns the button's consumption result, or 0
 * for a non-selector, unbuilt cell or NULL event. Unhandled events remain
 * available to the host; callers must not forward selector cells to children.
 * On a changed selection, terminate the active child's input and call leave
 * before marking the tree dirty; preserve the page's live Submit state. */
int topic_views_event(topic_views_t *views, int cell, const rmgui_input_t *in,
                      const page_hooks_t *active);
/* Publish page-view hotspots in label order; 0 or -1. */
int topic_views_hotspots(const topic_views_t *views);
/* Clear built nodes and button models; with reset == 0 retain only each
 * button's FOCUSED state and selected. Nonzero reset clears all button state
 * and selects view 0. NULL views does nothing. */
void topic_views_reset(topic_views_t *views, int reset);

/* Active views of the five composed pages. Empty on all other pages. */
const char *showcase_view_label(int page);
/* Reset the destination page's view on top-level navigation, not resize. */
void showcase_view_reset(int page);
const char *button_view_label(void);
const char *text_view_label(void);
const char *draw_view_label(void);
const char *effects_view_label(void);
const char *backdrops_view_label(void);
void button_view_reset(void);
void text_view_reset(void);
void draw_view_reset(void);
void effects_view_reset(void);
void backdrops_view_reset(void);
/* Whether the SCENES topic is actually entered on BACKDROPS. */
int backdrops_scenes_live(void);

/* Child topics use entered-state liveness, never root-hook pointer equality. */
extern const page_hooks_t BUTTON_PAGE, SHAPES_TOPIC, IMAGE_BUTTON_TOPIC;
extern const page_hooks_t TEXTURES_TOPIC, RELIEF_TOPIC, RELIEF_BUTTON_TOPIC;
extern const page_hooks_t DOCUMENT_TOPIC, TARGET_TOPIC;
extern const page_hooks_t GRADIENTS_TOPIC, STROKES_TOPIC, SKINFILL_TOPIC, PATHS_TOPIC;

#endif
