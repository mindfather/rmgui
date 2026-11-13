#include "rmgui/rmgui.h"
#include "rmgui/target_effects.h"

#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define WIDTH 37
#define HEIGHT 29
#define ONE 65536

typedef struct {
    rmgui_draw_command_t commands[64];
    unsigned char payload[32768];
    rmgui_draw_resource_t resources[8];
    rmgui_draw_stream_t stream;
    rmgui_target_t target;
    unsigned char tile_pixels[3 * 5 * 4], coverage[7 * 9];
    rmgui_fb_t tile;
    rmgui_mask_t mask;
} fixture_t;

static void initialize(fixture_t *f)
{
    memset(f, 0, sizeof *f);
    f->stream.commands = f->commands;
    f->stream.command_capacity = sizeof f->commands / sizeof f->commands[0];
    f->stream.payload = f->payload + 1;
    f->stream.payload_capacity = sizeof f->payload - 1;
    f->stream.resources = f->resources;
    f->stream.resource_capacity = sizeof f->resources / sizeof f->resources[0];
    f->target = rmgui_target_record(&f->stream, WIDTH, HEIGHT);
    f->tile = (rmgui_fb_t){3, 5, f->tile_pixels};
    f->mask = (rmgui_mask_t){7, 9, f->coverage};
    for (size_t i = 0; i < sizeof f->coverage; ++i)
        f->coverage[i] = (unsigned char)(i * 37);
    for (size_t i = 0; i < sizeof f->tile_pixels; i += 4) {
        f->tile_pixels[i] = (unsigned char)(i % 93);
        f->tile_pixels[i + 1] = (unsigned char)(i % 71);
        f->tile_pixels[i + 2] = (unsigned char)(i % 51);
        f->tile_pixels[i + 3] = 127;
    }
}

static void initial_pixels(unsigned char *p)
{
    for (size_t i = 0; i < WIDTH * HEIGHT * 4; ++i)
        p[i] = (unsigned char)(i * 29 + i / 17);
}

static void scene(fixture_t *f, rmgui_fb_t *cpu, rmgui_draw_mode_t mode)
{
    rmgui_target_t *t = &f->target;
    rmgui_rect_t rect = {-4, 2, 35, 23}, clip = {2, -3, 27, 29};
    rmgui_gradient_stop_t stops[] = {
        {3000, {240, 10, 30, 220}}, {23000, {20, 230, 40, 0}},
        {23000, {80, 40, 250, 130}}, {64000, {210, 130, 70, 255}}
    };
    rmgui_backdrop_palette_t palette;
    for (unsigned i = 0; i < 256; ++i)
        palette.colors[i] = (rmgui_color_t){(uint8_t)i, (uint8_t)(255 - i),
            (uint8_t)(i * 7), (uint8_t)(i / 2)};
    rmgui_corner_radii_t radii = {2, 8, -4, INT_MAX};
    rmgui_particle_t pool[4] = {0};
    for (unsigned i = 0; i < 3; ++i) {
        pool[i].x_q16 = (int32_t)(7 + i * 8) * ONE + ONE / 3;
        pool[i].y_q16 = (int32_t)(8 + i * 3) * ONE;
        pool[i].vx_q16 = -120 * ONE;
        pool[i].vy_q16 = 25 * ONE;
        pool[i].spin_turns_q16 = (int32_t)i * 12000;
        pool[i].age_ms = (uint16_t)(i * 31);
        pool[i].life_ms = 200;
        pool[i].w = 6;
        pool[i].h = 3;
        pool[i].shape = (uint8_t)i;
        pool[i].color = (rmgui_color_t){140, 220, 60, 177};
    }
    rmgui_draw_point_t from = {-2 * ONE, 3 * ONE}, to = {29 * ONE, 19 * ONE};
    rmgui_color_t color = {220, 50, 140, 147};
    rmgui_color_t light = {250, 230, 200, 160}, dark = {20, 30, 40, 190};
    if (cpu != NULL) {
        rmgui_draw_fill_rect(cpu, (rmgui_rect_t){1, 1, 3, 4}, color);
        assert(rmgui_gradient_linear(cpu, clip, rect, from, to, stops, 4, mode) == 0);
        assert(rmgui_gradient_radial(cpu, clip, rect, to, 15 * ONE, 8 * ONE,
            stops, 4, mode) == 0);
        assert(rmgui_draw_stroke_rounded(cpu, clip, rect, radii, ONE + ONE / 3,
            color, mode) == 0);
        assert(rmgui_draw_glow_rounded(cpu, clip, (rmgui_rect_t){7, 6, 15, 11},
            radii, 7, color, mode) == 0);
        rmgui_backdrop_radial(cpu, rect, 13, 10, 17, &palette, mode);
        rmgui_backdrop_noise(cpu, rect, UINT32_C(0xf1234567), 3,
            INT_MIN, INT_MAX, &palette, mode);
        rmgui_backdrop_tile(cpu, rect, &f->tile, -16, 23, mode);
        rmgui_backdrop_tile_shaped(cpu, rect, &f->tile, 11, -13, &f->mask, mode);
        rmgui_draw_emboss(cpu, rect, &f->mask, 2, RMGUI_EMBOSS_LIGHT_SW,
            RMGUI_EMBOSS_RECESSED, light, dark, clip);
        rmgui_particle_paint(cpu, clip, pool, 4, mode, RMGUI_MOTION_EASE_OUT_BACK, 41);
        rmgui_mask_fill(cpu, rect, clip, &f->mask, color);
        for (int y = 4; y < 12; ++y)
            for (int x = 5; x < 14; ++x) {
                unsigned char *p = cpu->pixels + ((size_t)y * WIDTH + (size_t)x) * 4;
                p[0] ^= 255;
                p[1] ^= 255;
                p[2] ^= 255;
            }
    } else {
        rmgui_draw_fill_rect_to(t, (rmgui_rect_t){1, 1, 3, 4}, color);
        assert(rmgui_gradient_linear_to(t, clip, rect, from, to, stops, 4, mode) == 0);
        assert(rmgui_gradient_radial_to(t, clip, rect, to, 15 * ONE, 8 * ONE,
            stops, 4, mode) == 0);
        assert(rmgui_draw_stroke_rounded_to(t, clip, rect, radii, ONE + ONE / 3,
            color, mode) == 0);
        assert(rmgui_draw_glow_rounded_to(t, clip, (rmgui_rect_t){7, 6, 15, 11},
            radii, 7, color, mode) == 0);
        rmgui_backdrop_radial_to(t, rect, 13, 10, 17, &palette, mode);
        rmgui_backdrop_noise_to(t, rect, UINT32_C(0xf1234567), 3,
            INT_MIN, INT_MAX, &palette, mode);
        rmgui_backdrop_tile_to(t, rect, &f->tile, -16, 23, mode);
        rmgui_backdrop_tile_shaped_to(t, rect, &f->tile, 11, -13, &f->mask, mode);
        rmgui_draw_emboss_to(t, rect, &f->mask, 2, RMGUI_EMBOSS_LIGHT_SW,
            RMGUI_EMBOSS_RECESSED, light, dark, clip);
        rmgui_particle_paint_to(t, clip, pool, 4, mode, RMGUI_MOTION_EASE_OUT_BACK, 41);
        rmgui_mask_fill_to(t, rect, clip, &f->mask, color);
        rmgui_invert_to(t, (rmgui_rect_t){-9, 4, 23, 8}, (rmgui_rect_t){5, -7, 20, 28});
    }
    memset(stops, 0, sizeof stops);
    memset(&palette, 0, sizeof palette);
    memset(pool, 0, sizeof pool);
}

static void differential(void)
{
    fixture_t f;
    unsigned char expected[WIDTH * HEIGHT * 4], actual[sizeof expected];
    rmgui_fb_t cpu = {WIDTH, HEIGHT, expected}, dst = {WIDTH, HEIGHT, actual};
    for (int mode = 0; mode < 4; ++mode) {
        initialize(&f);
        initial_pixels(expected);
        memcpy(actual, expected, sizeof actual);
        scene(&f, &cpu, (rmgui_draw_mode_t)(mode&1));
        scene(&f, NULL, (rmgui_draw_mode_t)(mode&1));
        assert(f.stream.command_count == 13);
        if (mode>=2) {
            rmgui_rect_t clip={8,6,17,11};
            for (size_t i=0;i<f.stream.command_count;++i)
                f.commands[i].clip=rmgui_rect_intersect(f.commands[i].clip,clip);
            for (int y=0;y<HEIGHT;++y)
                for (int x=0;x<WIDTH;++x)
                    if (x<clip.x || y<clip.y || x>=clip.x+clip.w || y>=clip.y+clip.h)
                        for (size_t c=0;c<4;++c) {
                            size_t i=((size_t)y*WIDTH+(size_t)x)*4+c;
                            expected[i]=(unsigned char)(i*29+i/17);
                        }
        }
        assert(rmgui_target_submit(&f.stream, &dst, NULL, 0) == RMGUI_TARGET_OK);
        assert(memcmp(expected, actual, sizeof actual) == 0);
        uint64_t hash=UINT64_C(1469598103934665603);
        for (size_t i=0;i<sizeof actual;++i)
            hash=(hash^actual[i])*UINT64_C(1099511628211);
        printf("target effects mode=%d clipped=%d rgba=%016llx\n",
            mode&1,mode>=2,(unsigned long long)hash);
    }
}

static rmgui_draw_command_t *command(fixture_t *f, rmgui_target_op_t op)
{
    for (size_t i = 0; i < f->stream.command_count; ++i)
        if (f->commands[i].op == op)
            return &f->commands[i];
    assert(0);
    return NULL;
}

static unsigned char *value(fixture_t *f, rmgui_draw_command_t *c)
{
    rmgui_target_array_args_t a;
    memcpy(&a, c->data, sizeof a);
    return f->stream.payload + a.offset;
}

static void malformed(void)
{
    fixture_t f;
    unsigned char pixels[WIDTH * HEIGHT * 4], before[sizeof pixels];
    rmgui_fb_t dst = {WIDTH, HEIGHT, pixels};
    for (int variant = 0; variant < 20; ++variant) {
        initialize(&f);
        scene(&f, NULL, RMGUI_DRAW_MODE_OVER);
        rmgui_draw_command_t *c = command(&f, RMGUI_CMD_GRADIENT_LINEAR);
        if (variant == 0) {
            rmgui_target_array_args_t a = {UINT32_MAX, 0, {0}};
            memcpy(c->data, &a, sizeof a);
        } else if (variant == 1) {
            rmgui_target_array_args_t a;
            memcpy(&a, c->data, sizeof a);
            ++a.offset;
            memcpy(c->data, &a, sizeof a);
        } else if (variant <= 5) {
            rmgui_target_gradient_args_t p;
            if (variant == 5)
                c = command(&f, RMGUI_CMD_GRADIENT_RADIAL);
            memcpy(&p, value(&f, c), sizeof p);
            if (variant == 2) p.count = 17;
            if (variant == 3) p.stops_offset = UINT32_MAX;
            if (variant == 4) p.to = p.from;
            if (variant == 5) p.to.x_q16 = 0;
            memcpy(value(&f, c), &p, sizeof p);
        } else if (variant == 6 || variant == 7) {
            c = command(&f, variant == 6 ? RMGUI_CMD_STROKE_ROUNDED : RMGUI_CMD_GLOW_ROUNDED);
            rmgui_target_rounded_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            p.value = variant == 6 ? 0 : 65;
            memcpy(value(&f, c), &p, sizeof p);
        } else if (variant == 8) {
            c = command(&f, RMGUI_CMD_BACKDROP_NOISE);
            rmgui_target_backdrop_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            p.palette_offset = UINT32_MAX;
            memcpy(value(&f, c), &p, sizeof p);
        } else if (variant == 9) {
            c = command(&f, RMGUI_CMD_BACKDROP_TILE);
            rmgui_target_backdrop_tile_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            p.shape_resource = c->resource;
            memcpy(value(&f, c), &p, sizeof p);
        } else if (variant == 10) {
            c = command(&f, RMGUI_CMD_EMBOSS);
            rmgui_target_emboss_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            p.direction = (rmgui_emboss_direction_t)8;
            memcpy(value(&f, c), &p, sizeof p);
        } else if (variant == 11) {
            c = command(&f, RMGUI_CMD_PARTICLES);
            rmgui_target_particles_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            p.count = UINT32_MAX;
            memcpy(value(&f, c), &p, sizeof p);
        } else if (variant == 12) {
            c = command(&f, RMGUI_CMD_INVERT);
            c->flags = 2;
        } else if (variant == 13 || variant == 14) {
            c = command(&f, RMGUI_CMD_PARTICLES);
            rmgui_target_particles_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            if (variant == 13) {
                p.fade = (rmgui_motion_ease_t)5;
                memcpy(value(&f, c), &p, sizeof p);
            } else {
                rmgui_particle_t particle;
                memcpy(&particle, f.stream.payload + p.pool_offset, sizeof particle);
                particle.shape = 3;
                memcpy(f.stream.payload + p.pool_offset, &particle, sizeof particle);
            }
        } else if (variant == 15) {
            c = command(&f, RMGUI_CMD_MASK_FILL);
            c->resource = command(&f, RMGUI_CMD_BACKDROP_TILE)->resource;
        } else if (variant == 16 || variant == 17) {
            c = command(&f, variant == 16 ? RMGUI_CMD_BACKDROP_RADIAL : RMGUI_CMD_BACKDROP_NOISE);
            rmgui_target_backdrop_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            if (variant == 16) p.radius = 0;
            else p.cell_log2 = 9;
            memcpy(value(&f, c), &p, sizeof p);
        } else if (variant == 18) {
            rmgui_target_gradient_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            rmgui_gradient_stop_t stops[4];
            memcpy(stops, f.stream.payload + p.stops_offset, sizeof stops);
            stops[0].pos = UINT16_MAX;
            memcpy(f.stream.payload + p.stops_offset, stops, sizeof stops);
        } else {
            c = command(&f, RMGUI_CMD_EMBOSS);
            rmgui_target_emboss_args_t p;
            memcpy(&p, value(&f, c), sizeof p);
            p.relief = (rmgui_emboss_relief_t)2;
            memcpy(value(&f, c), &p, sizeof p);
        }
        initial_pixels(pixels);
        memcpy(before, pixels, sizeof before);
        assert(rmgui_target_submit(&f.stream, &dst, NULL, 0) == RMGUI_TARGET_INVALID);
        assert(memcmp(before, pixels, sizeof before) == 0);
    }
}

static void unknown(void)
{
    fixture_t fixture;
    initialize(&fixture);
    rmgui_draw_command_t *c=rmgui_target_command(&fixture.target,
        (rmgui_target_op_t)UINT16_MAX);
    assert(c!=NULL);
    unsigned char pixels[WIDTH*HEIGHT*4],before[sizeof pixels];
    initial_pixels(pixels);
    memcpy(before,pixels,sizeof pixels);
    rmgui_fb_t destination={WIDTH,HEIGHT,pixels};
    assert(rmgui_target_submit(&fixture.stream,&destination,NULL,0)==RMGUI_TARGET_INVALID);
    assert(memcmp(before,pixels,sizeof pixels)==0);
}

/* A recorded nine-slice tile replays to the CPU painter's bytes, under a
 * clip that cuts pieces and one that leaves none. */
static void nine_differential(void)
{
    static unsigned char corner[4][6], edge[2][3];
    fixture_t f;
    unsigned char expected[WIDTH * HEIGHT * 4], actual[sizeof expected];
    rmgui_fb_t cpu = {WIDTH, HEIGHT, expected}, dst = {WIDTH, HEIGHT, actual};
    rmgui_rect_t rect = {2, 2, 32, 24};
    static const rmgui_rect_t clips[3] = {{-50, -50, 200, 200}, {4, 3, 9, 30}, {30, 26, 9, 9}};
    static const size_t pieces[3] = {7, 5, 0};
    rmgui_mask_nine_t nine = {3, 2, 2, 3,
        {{3, 2, corner[0]}, {2, 2, corner[1]}, {3, 3, corner[2]}, {2, 3, corner[3]}},
        {{1, 2, edge[0]}, {0, 0, NULL}, {3, 1, edge[1]}, {0, 0, NULL}}};
    for (size_t i = 0; i < sizeof corner; ++i)
        ((unsigned char *)corner)[i] = (unsigned char)(i * 53 + 11);
    for (size_t i = 0; i < sizeof edge; ++i)
        ((unsigned char *)edge)[i] = (unsigned char)(i * 97 + 40);
    for (int variant = 0; variant < 6; ++variant) {
        rmgui_draw_mode_t mode = (rmgui_draw_mode_t)(variant & 1);
        rmgui_rect_t clip = clips[variant / 2];
        initialize(&f);
        initial_pixels(expected);
        memcpy(actual, expected, sizeof actual);
        rmgui_backdrop_tile_nine(&cpu, rect, clip, &f.tile, -7, 4, &nine, mode);
        rmgui_backdrop_tile_nine_to(&f.target, rect, clip, &f.tile, -7, 4, &nine, mode);
        assert(f.stream.command_count == pieces[variant / 2]);
        assert(rmgui_target_submit(&f.stream, &dst, NULL, 0) == RMGUI_TARGET_OK);
        assert(memcmp(expected, actual, sizeof actual) == 0);
        initial_pixels(actual);
        assert((variant / 2 == 2) == (memcmp(expected, actual, sizeof actual) == 0));
    }
}

int main(void)
{
    differential();
    malformed();
    unknown();
    nine_differential();
    puts("target effects: ok");
    return 0;
}
