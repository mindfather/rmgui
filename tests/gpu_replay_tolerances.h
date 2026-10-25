#ifndef RMGUI_TEST_GPU_REPLAY_TOLERANCES_H
#define RMGUI_TEST_GPU_REPLAY_TOLERANCES_H
typedef struct { unsigned maximum; double mean; } tolerance_t;
enum { TOL_PAINTER = RMGUI_CMD_COUNT, TOL_PAINTER_AA, TOL_PAINTER_IMAGE };
static const tolerance_t tolerances[] = {
    {0, 0}, /* replace */
    {1, 0.1}, /* rect */
    {1, 0.01}, /* pixel */
    {1, 0.02}, /* hline */
    {1, 0.02}, /* vline */
    {1, 0.03}, /* outline */
    {1, 0.1}, /* rounded */
    {1, 0.03}, /* line */
    {0, 0}, /* vgrad */
    {3, 0.02}, /* aa-disc */
    {4, 0.02}, /* aa-ring */
    {4, 0.02}, /* aa-line */
    {2, 0.02}, /* aa-polygon */
    {0, 0}, /* blit */
    {0, 0}, /* blit-scaled */
    {0, 0}, /* blit-stretch */
    {1, 0.01}, /* blit-filtered */
    {3, 0.05}, /* blit-masked */
    {1, 0.05}, /* blit-shaped */
    {1, 0.05}, /* nine */
    {1, 0.05}, /* tile */
    {1, 0.15}, /* glyph */
    {1, 0.03}, /* layer */
    {3, 0.05}, /* composite */
    {0, 0}, /* gradient-linear */
    {0, 0}, /* gradient-radial */
    {0, 0}, /* stroke-rounded */
    {0, 0}, /* glow-rounded */
    {0, 0}, /* frame-shadow */
    {0, 0}, /* layer-shadow */
    {0, 0}, /* backdrop-radial */
    {0, 0}, /* backdrop-noise */
    {0, 0}, /* backdrop-tile */
    {0, 0}, /* emboss */
    {0, 0}, /* particles */
    {0, 0}, /* mask-fill */
    {0, 0}, /* invert */
    {0, 0}, /* capture */
    {1, 0.05}, /* nine-shade */
    {1, 0.05}, /* tile-shade */
    {1, 0.15}, /* painter */
    {2, 0.30}, /* painter-overdraw-aa */
    {1, 1.0}, /* composed image painters: one LSB per channel */
};
_Static_assert(sizeof tolerances / sizeof *tolerances == TOL_PAINTER_IMAGE + 1,
    "Every closed command class needs a discrimination tolerance");
#endif
