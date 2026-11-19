#include "hud.h"

#define RGBA(r, g, b, a) {r, g, b, a}
#define CORNERS(r) {{r, 0, 0}, {r, 0, 0}, {r, 0, 0}, {r, 0, 0}}
#define FILL(r, s, c) \
    {.op = RMGUI_RECIPE_FILL, .radius = CORNERS(r), .require = s, \
     .mode = RMGUI_DRAW_MODE_OVER, .color = {{.literal = c}}}
#define EDGE(r, w, s, c) \
    {.op = RMGUI_RECIPE_STROKE, .radius = CORNERS(r), .width.literal = w, \
     .require = s, .mode = RMGUI_DRAW_MODE_OVER, .color = {{.literal = c}}}
#define FOCUS RMGUI_STYLE_STATE_FOCUSED
#define SELECTED RMGUI_STYLE_STATE_SELECTED
#define HOVER RMGUI_STYLE_STATE_HOVER
#define PRESSED RMGUI_STYLE_STATE_PRESSED
#define COUNT(a) (sizeof(a) / sizeof(*(a)))

static const rmgui_recipe_step_t orbital[] = {
    FILL(12, 0, RGBA(37, 56, 83, 255)),
    {.op = RMGUI_RECIPE_FILL, .inset = {{3, 0, 0}, {3, 0, 0}, {3, 0, 0},
                                        {3, 0, 0}},
     .radius = CORNERS(9), .mode = RMGUI_DRAW_MODE_OVER,
     .color = {{.literal = RGBA(12, 26, 45, 102)}}},
    FILL(12, HOVER, RGBA(121, 180, 255, 35)),
    FILL(12, PRESSED, RGBA(8, 15, 26, 150)),
    EDGE(12, 1, 0, RGBA(78, 112, 151, 255)),
    EDGE(12, 2, SELECTED, RGBA(94, 214, 176, 255)),
    EDGE(12, 2, FOCUS, RGBA(144, 207, 255, 255)),
};
static const rmgui_recipe_step_t relay[] = {
    FILL(0, 0, RGBA(76, 48, 37, 255)),
    {.op = RMGUI_RECIPE_FILL, .inset = {{4, 0, 0}, {4, 0, 0}, {6, 0, 0},
                                        {4, 0, 0}},
     .mode = RMGUI_DRAW_MODE_OVER, .color = {{.literal = RGBA(53, 37, 32, 255)}}},
    FILL(0, HOVER, RGBA(255, 191, 106, 27)),
    FILL(0, PRESSED, RGBA(20, 10, 7, 136)),
    EDGE(0, 2, 0, RGBA(141, 92, 59, 255)),
    EDGE(0, 2, SELECTED, RGBA(219, 217, 123, 255)),
    EDGE(0, 3, FOCUS, RGBA(255, 196, 108, 255)),
};
static const rmgui_recipe_t cards[] = {
    {orbital, COUNT(orbital)}, {relay, COUNT(relay)},
};
const hud_face_t hud_faces[2] = {
    {&cards[0], RGBA(12, 19, 32, 255), RGBA(19, 29, 46, 255),
     RGBA(56, 80, 108, 255), RGBA(238, 247, 255, 255),
     RGBA(158, 181, 206, 255), RGBA(108, 227, 190, 255),
     RGBA(255, 144, 130, 255)},
    {&cards[1], RGBA(33, 23, 19, 255), RGBA(48, 34, 29, 255),
     RGBA(128, 79, 51, 255), RGBA(255, 237, 205, 255),
     RGBA(204, 166, 132, 255), RGBA(233, 222, 138, 255),
     RGBA(255, 156, 102, 255)},
};
