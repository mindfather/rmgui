#ifndef RMGUI_GUI_COMPARE_FIXTURE_H
#define RMGUI_GUI_COMPARE_FIXTURE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* SDK-independent ACTIVE input source only. No preparation, cleanup, resize,
 * fault, checkpoint or callback census is implied. All queries are reentrant,
 * allocate nothing, do no I/O and leave output objects/buffers unchanged on
 * failure. Pointers must designate disjoint valid storage of the stated size. */
typedef enum {
    GUI_FIXTURE_OK, GUI_FIXTURE_ARGUMENT, GUI_FIXTURE_RANGE, GUI_FIXTURE_BUFFER
} gui_fixture_status;

/* Fixed scenes and ACTIVE epochs. IDLE has no ACTIVE events and is queried
 * with the separate scene argument; other epochs require their matching scene. */
typedef enum {
    GUI_FIXTURE_CONTROLS, GUI_FIXTURE_DOCUMENT, GUI_FIXTURE_DENSE
} gui_fixture_scene;
typedef enum {
    GUI_FIXTURE_IDLE, GUI_FIXTURE_CONTROLS_HOVER, GUI_FIXTURE_CONTROLS_EDIT,
    GUI_FIXTURE_DOCUMENT_SCROLL, GUI_FIXTURE_DENSE_HOVER, GUI_FIXTURE_DENSE_DRAG,
    GUI_FIXTURE_DENSE_RESIZE, GUI_FIXTURE_DENSE_ANIMATION
} gui_fixture_epoch;

/* Integer logical pixels, top-left origin, half-open rectangles; never DPR
 * scaled. RGBA is straight byte-color, non-sRGB; consumers own rasterization. */
typedef struct { int x,y,w,h; } gui_fixture_rect;
typedef struct { int x,y; } gui_fixture_point;
typedef struct { uint8_t r,g,b,a; } gui_fixture_color;

/* Immutable byte span, not necessarily terminated. Lifetime is program-long
 * except document-row spans, which refer to the caller's row buffer. */
typedef struct { const char *data; size_t length; } gui_fixture_slice;

/* Common initial rendering inputs; font_path is repository-relative. The font
 * uses pixel-height (ascent minus descent) normalization, not nominal EM size.
 * Regular face only, no fallback/ligatures/shaping; grayscale coverage at native
 * DPR. Consumers read font metrics and qualify actual glyph rendering. */
typedef struct {
    gui_fixture_rect client, outward_client;
    gui_fixture_point idle_pointer, heading_origin;
    gui_fixture_color background;
    const char *font_path, *font_sha256, *glyph_sample;
    int body_height, dense_body_height, dense_title_height;
    int line_advance, dense_line_advance;
} gui_fixture_common;

/* Actual native controls required. Initial focus absent; no held input,
 * animation or blinking caret. Tab order button,checkbox,slider,field.
 * Field capacity includes its terminator; active caret is steadily visible. */
typedef struct {
    const char *heading, *button_label, *checkbox_label, *field_text;
    gui_fixture_rect button, checkbox, slider, field, glyph_sample, status;
    unsigned activation_count;
    int checked, slider_min, slider_max, slider_value;
    size_t field_capacity;
} gui_fixture_controls;

/* Fixed document inputs. Rows have one LF in storage and none in painted
 * slices. No wrap/ellipsis; vertical gutter always visible, no horizontal bar.
 * Wheel policy is 30 logical pixels per physical notch, native handling once. */
typedef struct {
    const char *heading;
    gui_fixture_rect outer, viewport;
    gui_fixture_point row_origin;
    unsigned rows;
    int line_advance, content_height, initial_offset, max_offset, gutter;
    int wheel_pixels_per_notch;
} gui_fixture_document;

/* One of 24 initial native interactive panes; index is initial bottom-to-top
 * order. Full frame hit-tests opaque. Title-only drag, bottom-right 8x8 grip,
 * min outer 220x160, no close/minimize/maximize/collapse. Painter order per pane:
 * shadow, body, native chrome/title, clipped text, marker. */
typedef struct {
    gui_fixture_rect frame, text_clip;
    gui_fixture_color body, title_normal, title_focused, text, marker;
    char title[24];
    int title_band, body_radius, min_width, min_height, grip;
    int marker_radius;
    gui_fixture_point initial_marker;
} gui_fixture_window;

/* Dense scene-wide paint inputs. Animate is an actual button above the panes;
 * its genuine preparation click is outside this ACTIVE-only source. Markers
 * start at step zero; application-owned updates advance them, not this API. */
typedef struct {
    unsigned windows, background_rows, body_rows;
    gui_fixture_rect animate_button;
    const char *animate_label;
    gui_fixture_color background_text;
} gui_fixture_dense;

/* Return immutable initial inputs, never expected post-event state. */
const gui_fixture_common *gui_fixture_common_data(void);
const gui_fixture_controls *gui_fixture_controls_data(void);
const gui_fixture_document *gui_fixture_document_data(void);
const gui_fixture_dense *gui_fixture_dense_data(void);

/* Query initial pane 0..23, or RANGE. */
gui_fixture_status gui_fixture_window_at(size_t index, gui_fixture_window *out);

/* Query exact document row storage bytes (including LF and terminating NUL).
 * row_at writes one row 0..119 and returns its paint slice excluding LF/NUL;
 * rejects short storage before any write. Concatenate 120 paint slices plus
 * their LF for the exact document. No locale formatting or truncation. */
size_t gui_fixture_document_row_size(void);
gui_fixture_status gui_fixture_document_row_at(size_t row, char *buffer,
    size_t capacity, gui_fixture_slice *out);

/* Dense background row 0..42 or body row 0..11 of pane 0..23, exact frozen
 * LOREM-backed slices (no wrapping/fitting). Origins are initial client-global
 * logical coordinates. Live painters translate body origins by the actual
 * pane frame minus its initial frame; these queries do not track movement. */
gui_fixture_status gui_fixture_background_row_at(size_t row,
    gui_fixture_point *origin, gui_fixture_slice *out);
gui_fixture_status gui_fixture_body_row_at(size_t window, size_t row,
    gui_fixture_point *origin, gui_fixture_slice *out);

/* Native logical key intent under frozen US layout; no native keycode values.
 * One keytap is key down/up, NOT a key event plus separate text insertion. */
typedef enum {
    GUI_FIXTURE_KEY_TAB, GUI_FIXTURE_KEY_HOME, GUI_FIXTURE_KEY_END,
    GUI_FIXTURE_KEY_LEFT, GUI_FIXTURE_KEY_BACKSPACE, GUI_FIXTURE_KEY_SPACE,
    GUI_FIXTURE_KEY_N, GUI_FIXTURE_KEY_O, GUI_FIXTURE_KEY_T, GUI_FIXTURE_KEY_E,
    GUI_FIXTURE_KEY_0, GUI_FIXTURE_KEY_1, GUI_FIXTURE_KEY_2, GUI_FIXTURE_KEY_3,
    GUI_FIXTURE_KEY_9, GUI_FIXTURE_KEY_SHIFT
} gui_fixture_key;

/* Role is prospective, independent of actual change/repaint. Routing-only
 * events still require native application and all release/capture obligations,
 * but no GPU frame. Primary ordinal is zero-based; routing-only uses SIZE_MAX. */
typedef enum { GUI_FIXTURE_ROUTING_ONLY, GUI_FIXTURE_PRIMARY } gui_fixture_role;
typedef enum {
    GUI_FIXTURE_MOVE, GUI_FIXTURE_PRESS, GUI_FIXTURE_RELEASE,
    GUI_FIXTURE_KEYTAP, GUI_FIXTURE_WHEEL, GUI_FIXTURE_TICK
} gui_fixture_event_kind;

/* Left-button transitions act at the current pointer; pointer positions on
 * those events are frozen input intent, not an extra move. held_left specifies
 * the expected input hold at a MOVE, not an observed application state.
 * Wheel down is +1 notch, +2560 Q8 wire value, raw GLFW -1; up is inverse.
 * Tick identity 1..600 is a stimulus ID, never an expected pose/step setter. */
typedef struct {
    gui_fixture_scene scene;
    gui_fixture_epoch epoch;
    size_t index, primary_ordinal;
    uint64_t offset_ns;
    gui_fixture_role role;
    gui_fixture_event_kind kind;
    union {
        struct { int x,y,held_left; } pointer;
        struct { gui_fixture_key key; int shift; } keytap;
        struct { int notches, wire_q8; } wheel;
        unsigned tick;
    } input;
} gui_fixture_event;

/* Exact ACTIVE census. IDLE returns zero/zero for each valid scene. Other
 * scene/epoch mismatches or unknown values fail. Offsets are relative to a
 * caller-assigned epoch clock in [0,10s); process IDs/lifecycle are caller-owned.
 * Tick deadlines are floor(index*1e9/60), posted independently of GUI stalls. */
gui_fixture_status gui_fixture_epoch_counts(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t *total, size_t *primary);

/* O(1) immutable finite-index expansion; out-of-range returns RANGE, not a
 * placeholder. Each controls edit cycle starts with a move to (240+j%2,210),
 * where j is the zero-based cycle; its press/release use the same point.
 * No input execution, painting or expected post-state is supplied. */
gui_fixture_status gui_fixture_event_at(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t index, gui_fixture_event *out);

/* Low-level transaction intent. Pointer/wheel actions include their frame;
 * wheel means source(WHEEL), discrete vertical(wire_q8,notches), frame, NEVER
 * an additional axis event. Key actions contain no text insertion. Shifted tap
 * order: Shift down, depressed Shift, key down/up, Shift up, depressed zero.
 * Latched/locked modifiers are always zero. No repeats; left mouse only. */
typedef enum {
    GUI_FIXTURE_ACTION_MOVE, GUI_FIXTURE_ACTION_BUTTON,
    GUI_FIXTURE_ACTION_KEY, GUI_FIXTURE_ACTION_MODIFIERS,
    GUI_FIXTURE_ACTION_WHEEL, GUI_FIXTURE_ACTION_TICK
} gui_fixture_action_kind;
typedef struct {
    gui_fixture_action_kind kind;
    union {
        struct { int x,y; } move;
        int button_down;
        struct { gui_fixture_key key; int down; } key;
        int depressed_shift;
        struct { int notches, wire_q8; } wheel;
        unsigned tick;
    } input;
} gui_fixture_action;

/* Expand one source event by epoch/index, never caller-constructed event data.
 * Counts include explicit modifiers but not pointer frame protocol requests.
 * All actions of a logical transaction share its offset and preserve order. */
gui_fixture_status gui_fixture_action_count(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t index, size_t *count);
gui_fixture_status gui_fixture_action_at(gui_fixture_scene scene,
    gui_fixture_epoch epoch, size_t index, size_t action_index,
    gui_fixture_action *out);

/* Shared centered nine-slice shadow: 37x37 logical, body [12,25)^2 rounded
 * radius 6, corner inset 18 logical, support 12, max black alpha 110.
 * Top-down RGBA8 straight black, tight stride. DPR must be 1 or 2. Consumer
 * applies (0,+4) logical offset, stretches the center, owns allocation/upload
 * and resource accounting. No offset is baked into the image. */
typedef struct { size_t width,height,stride,bytes; unsigned inset; } gui_fixture_shadow;
gui_fixture_status gui_fixture_shadow_layout(unsigned dpr, gui_fixture_shadow *out);

/* Fixed 4x4 subpixel samples per device pixel. Average unrounded smoothstep
 * alphas, then round nearest (positive ties up). Signed rounded-box distance
 * d<=0 gives 110; 0<d<12 gives 110*(1-3u^2+2u^3), u=d/12; d>=12 gives 0.
 * Reject invalid/short storage before writing even its first byte. */
gui_fixture_status gui_fixture_shadow_write(unsigned dpr, uint8_t *buffer,
    size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
