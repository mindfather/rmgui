#ifndef RMGUI_SHOWCASE_DESKTOP_SHELL_H
#define RMGUI_SHOWCASE_DESKTOP_SHELL_H

#include "rmgui_showcase_desktop_art.h"

/* Scale positive, disjoint RGBA surfaces into bounds, touching only clip,
 * with the framebuffer filtered sampler's exact rounding. */
void desktop_wallpaper_scale(rmgui_fb_t *destination, const rmgui_fb_t *source,
                             rmgui_rect_t bounds, rmgui_rect_t clip);

#define DESKTOP_SHELL_MAX_WINDOWS 5
#define DESKTOP_SHELL_TITLE_CAP 96
#define DESKTOP_SHELL_MAX_HITS 96

/* IDs index the snapshot's windows array, not a transient catalog slot.
 * -1 means no window, focus or item where explicitly permitted below. */
typedef enum {
    DESKTOP_WINDOW_OPEN, DESKTOP_WINDOW_MINIMIZED, DESKTOP_WINDOW_CLOSED
} desktop_shell_window_state_t;

typedef enum {
    DESKTOP_COMMAND_NONE, DESKTOP_COMMAND_RAISE, DESKTOP_COMMAND_RESTORE,
    DESKTOP_COMMAND_MINIMIZE, DESKTOP_COMMAND_CLOSE, DESKTOP_COMMAND_OPEN_SETTINGS,
    DESKTOP_COMMAND_CHANGE_LOCAL_VIEW, DESKTOP_COMMAND_TOGGLE_TOOLBAR
} desktop_shell_command_kind_t;

/* Local simulated views only; never host paths, executables or network targets. */
typedef enum {
    DESKTOP_VIEW_HOME, DESKTOP_VIEW_DOCUMENTS, DESKTOP_VIEW_PICTURES,
    DESKTOP_VIEW_MUSIC, DESKTOP_VIEW_COMPUTER, DESKTOP_VIEW_NETWORK,
    DESKTOP_VIEW_TRASH, DESKTOP_VIEW_ICONS, DESKTOP_VIEW_LIST,
    DESKTOP_VIEW_TRACK_INFO, DESKTOP_VIEW_CONTROLS
} desktop_shell_view_t;

typedef struct {
    desktop_shell_command_kind_t kind;
    int window_id; /* -1 for OPEN_SETTINGS/NONE, otherwise a snapshot id */
    desktop_shell_view_t view; /* used only by CHANGE_LOCAL_VIEW */
} desktop_shell_command_t;

typedef struct {
    int id;
    char title[DESKTOP_SHELL_TITLE_CAP]; /* terminated copied title */
    desktop_shell_window_state_t state;
    desktop_icon_id_t icon;
    desktop_shell_view_t view;
    rmgui_window_frame_window_t chrome; /* shared paint/input/hotspot geometry */
    uint8_t active, toolbar_visible;
} desktop_shell_window_t;

/* One immutable arrange/paint/input snapshot. All rectangles and pointer
 * coordinates are absolute device px, scale is applied exactly once. z_order
 * contains every id once, back-to-front; window_count <= MAX_WINDOWS. Values
 * are copied, with no pointers into mutable catalogs. Skin/art borrows end at
 * the next successful art/style installation; no installation during a frame.
 * The engine alone owns window state, capture and z-order and applies commands.
 * Platform modules own only their local menus, content controls and animations. */
typedef struct {
    rmgui_rect_t desktop, work_area;
    desktop_shell_window_t windows[DESKTOP_SHELL_MAX_WINDOWS];
    int z_order[DESKTOP_SHELL_MAX_WINDOWS];
    size_t window_count;
    int pointer_x, pointer_y, pointer_inside;
    int focus_window, focus_item, capture_item; /* -1 when absent */
    uint64_t time_ms;
    int scale_percent;
    uint8_t motion_enabled;
    const sk_art_context_t *skin;
    const desktop_art_t *art;
} desktop_shell_frame_t;

typedef enum {
    DESKTOP_HIT_MENU, DESKTOP_HIT_MENU_ITEM, DESKTOP_HIT_DOCK,
    DESKTOP_HIT_TASK, DESKTOP_HIT_START, DESKTOP_HIT_DESKTOP_ICON,
    DESKTOP_HIT_TOOLBAR, DESKTOP_HIT_SEARCH, DESKTOP_HIT_SOURCE_ROW,
    DESKTOP_HIT_CONTENT_ITEM, DESKTOP_HIT_COLLAPSE, DESKTOP_HIT_TRAY
} desktop_shell_hit_kind_t;

/* id is stable across arrange calls; window_id is -1 for global shell items.
 * item identifies a platform-local row/control. Disabled hits never activate.
 * The same rect is used by paint, input, hotspots, receipts and damage. */
typedef struct {
    int id, window_id, item;
    desktop_shell_hit_kind_t kind;
    rmgui_rect_t rect;
    uint8_t disabled;
} desktop_shell_hit_t;

typedef struct {
    rmgui_rect_t work_area, menu_bar, dock, taskbar, menu;
    rmgui_rect_t toolbar[DESKTOP_SHELL_MAX_WINDOWS];
    rmgui_rect_t status[DESKTOP_SHELL_MAX_WINDOWS];
    rmgui_rect_t client[DESKTOP_SHELL_MAX_WINDOWS];
    rmgui_rect_t collapse[DESKTOP_SHELL_MAX_WINDOWS];
    desktop_shell_hit_t hits[DESKTOP_SHELL_MAX_HITS];
    size_t hit_count;
} desktop_shell_layout_t;

/* Receipt geometry comes from the supplied layout, never guessed coordinates.
 * Progress is 0..65536 inclusive; completed animations report animating=0.
 * Engine serializes these fields plus layout hits and per-window band rects. */
typedef struct {
    rmgui_rect_t menu_bar, dock, taskbar, menu, menu_content, menu_navigation;
    int menu_open, focused_hit, captured_hit; /* hit ids, -1 when absent */
    uint32_t dock_progress_q16, menu_progress_q16;
    uint64_t art_generation, skin_generation;
    unsigned animating;
} desktop_shell_receipt_t;

typedef enum {
    DESKTOP_SHELL_BACKGROUND, DESKTOP_SHELL_FOREGROUND
} desktop_shell_layer_t;

typedef struct {
    rmgui_rect_t damage; /* empty when settled; union of old/new moving bounds */
    unsigned active; /* nonzero only while bounded animation remains */
} desktop_shell_animation_t;

/* Fill an integer-pixel rounded rectangle with the rounded-stroke raster's
 * coverage. clip is device px; prepare paints nothing. Returns 0 or -1 if a
 * corner raster is refused. Does not allocate or retain arguments. */
int desktop_shell_round_fill(rmgui_target_t *target, int prepare, rmgui_rect_t rect,
                             int radius, rmgui_rect_t clip, rmgui_color_t color);

/* Reset local state and release local cached surfaces after retiring borrows.
 * These are direct platform entry points, not a registry or heap vtable. */
void desktop_tiger_reset(void);
void desktop_vista_reset(void);
/* Arrange shell and client bands from a valid frame. Returns 0, or -1 leaving
 * out unchanged on overflow, capacity exhaustion or nonfitting bounds. Tiger
 * reserves the full Dock band even while hidden. Does not retain frame pointers.
 * The engine retries the legacy desktop when the period shell cannot fit. */
int desktop_tiger_arrange(const desktop_shell_frame_t *frame, desktop_shell_layout_t *out);
int desktop_vista_arrange(const desktop_shell_frame_t *frame, desktop_shell_layout_t *out);
/* Paint desktop icons/chrome below windows, or menus/Dock/taskbar above them.
 * Use existing target wrappers and their prepare convention. No art generation
 * or allocation. clip is device px; all sources remain immutable and borrowed. */
void desktop_tiger_paint(rmgui_target_t *target, int prepare,
                         const desktop_shell_frame_t *frame,
                         const desktop_shell_layout_t *layout,
                         desktop_shell_layer_t layer, rmgui_rect_t clip);
void desktop_vista_paint(rmgui_target_t *target, int prepare,
                         const desktop_shell_frame_t *frame,
                         const desktop_shell_layout_t *layout,
                         desktop_shell_layer_t layer, rmgui_rect_t clip);
/* Paint Vista's translucent taskbar around the Start socket's circular notch,
 * with a 1.5 logical px gap and AA glass rim. The bottom-aligned start hit is
 * round(10 * bar height / 9); its top tenth protrudes. clip is device px. */
void desktop_vista_paint_taskbar_glass(rmgui_target_t *target, int prepare,
    const desktop_shell_frame_t *frame, const desktop_shell_layout_t *layout,
    rmgui_rect_t clip);
/* Paint the representative local client's toolbar/status/content only;
 * window_id must identify an open snapshot window. Engine paints its frame. */
void desktop_tiger_paint_window(rmgui_target_t *target, int prepare,
                                const desktop_shell_frame_t *frame,
                                const desktop_shell_layout_t *layout,
                                int window_id, rmgui_rect_t clip);
/* Paint Tiger's Finder proxy and collapse control outside its client. */
void desktop_tiger_paint_window_frame(rmgui_target_t *target, int prepare,
    const desktop_shell_frame_t *frame, const desktop_shell_layout_t *layout,
    int window_id, rmgui_rect_t clip);
void desktop_vista_paint_window(rmgui_target_t *target, int prepare,
                                const desktop_shell_frame_t *frame,
                                const desktop_shell_layout_t *layout,
                                int window_id, rmgui_rect_t clip);
/* Content keys exclude position, pointer hover, focus and capture. */
uint64_t desktop_tiger_client_key(int window_id);
uint64_t desktop_vista_client_key(int window_id);
/* Current visual state for a hit, including pointer hover and local focus. */
rmgui_style_states_t desktop_tiger_hit_state(const desktop_shell_frame_t *frame,
                                            const desktop_shell_hit_t *hit);
rmgui_style_states_t desktop_vista_hit_state(const desktop_shell_frame_t *frame,
                                            const desktop_shell_hit_t *hit);

/* Open a shell-owned Notifications (1) or Volume (4) popup, closing other menus. */
void desktop_vista_open_popup(int window_id);

/* Consume pointer/keyboard/text input against the exact painted layout.
 * Return 1 consumed, 0 unhandled, -1 invalid input. Initialize out to NONE
 * when no engine action is needed. At most one command per event; disabled
 * items cannot emit one. Engine retains capture/focus; receipts expose requests
 * via captured_hit/focused_hit after local input. No host OS effects. */
int desktop_tiger_input(const desktop_shell_frame_t *frame,
                         const desktop_shell_layout_t *layout,
                         const rmgui_input_t *input, desktop_shell_command_t *out);
int desktop_vista_input(const desktop_shell_frame_t *frame,
                         const desktop_shell_layout_t *layout,
                         const rmgui_input_t *input, desktop_shell_command_t *out);
/* Step using monotonic frame time. No allocation; motion-disabled completes
 * immediately. Finished transitions stop requesting damage and advancement. */
desktop_shell_animation_t desktop_tiger_advance(const desktop_shell_frame_t *frame);
desktop_shell_animation_t desktop_vista_advance(const desktop_shell_frame_t *frame);
/* Copy deterministic shell state and the arranged geometry into out. */
void desktop_tiger_receipt(const desktop_shell_frame_t *frame,
                           const desktop_shell_layout_t *layout,
                           desktop_shell_receipt_t *out);
void desktop_vista_receipt(const desktop_shell_frame_t *frame,
                           const desktop_shell_layout_t *layout,
                           desktop_shell_receipt_t *out);

_Static_assert(DESKTOP_SHELL_MAX_WINDOWS == 5, "bounded desktop snapshot");

#endif
