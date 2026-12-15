#include "rmgui_showcase_internal.h"
#include <rmgui/recipe.h>
#include <stdio.h>
#include <string.h>

enum { COLOUR, RADIUS, SHADOW, GRADIENT, BORDER, STATE, SKIN, OPERATION,
    CONTROL_COUNT, CANVAS, STATUS };
static const char *const labels[] = {"Colour", "Radius", "Shadow", "Gradient", "Border", "State", "Builtin skin", "Primitive"};
static const char *const hotspots[] = {"recipes-colour", "recipes-radius", "recipes-shadow", "recipes-gradient", "recipes-border", "recipes-state-cycle", "recipes-skin", "recipes-operation"};
static const rmgui_style_ext_property_t descriptors[] = {
    {"face", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
    {"radius", RMGUI_STYLE_EXT_LENGTH, 0, 32, NULL, 0},
    {"border", RMGUI_STYLE_EXT_LENGTH, 1, 4, NULL, 0},
    {"glow", RMGUI_STYLE_EXT_LENGTH, 1, 24, NULL, 0}
};
static struct {
    int ready, colour, radius, shadow, gradient, border, state, skin, operation, scale, rc;
    int samples_ready;
    uint64_t samples_style_generation;
    size_t id, nodes[CONTROL_COUNT], canvas, status;
    rmgui_button_t buttons[CONTROL_COUNT];
    rmgui_style_ext_t ext;
    rmgui_style_ext_class_t classes[1];
    rmgui_style_ext_slot_t slots[4];
    rmgui_style_ext_resolved_property_t values[4];
    rmgui_style_ext_resolved_t properties;
    rmgui_recipe_step_t steps[5], primitive;
    rmgui_recipe_t recipe;
    rmgui_recipe_part_t parts[3];
    rmgui_recipe_set_t set;
    rmgui_gradient_stop_t stops[3];
    rmgui_skin_builtin_t *builtin;
    rmgui_style_colors_t colors;
    unsigned char pixels[5][960 * 400 * 4], payload[32768], tile[4 * 4 * 4];
    rmgui_fb_t frames[5];
    rmgui_draw_command_t commands[64];
    rmgui_draw_resource_t resources[8];
    size_t parity, difference, pack_difference, pack_declarations, pack_sheets;
    size_t recipes_length, manifest_length;
    char recipes[RMGUI_STYLE_DEFAULT_MAX_BYTES], manifest[512], pack_error[RMGUI_STYLE_ERROR_CAP];
    rmgui_skin_sheet_t rows[RMGUI_SKIN_MAX_SHEETS];
    rmgui_skin_pack_bytes_t sheets[RMGUI_SKIN_MAX_SHEETS];
    char receipt[256];
} rp;

static int initialize(void)
{
    if (rp.ready) return 0;
    rmgui_style_ext_value_t values[4] = {
        {.kind = RMGUI_STYLE_EXT_COLOR, .color = {38, 105, 170, 255}},
        {.kind = RMGUI_STYLE_EXT_LENGTH, .integer = 8},
        {.kind = RMGUI_STYLE_EXT_LENGTH, .integer = 2},
        {.kind = RMGUI_STYLE_EXT_LENGTH, .integer = 12}
    };
    if (rmgui_style_ext_init(&rp.ext, rp.classes, 1, rp.slots, 4) ||
        rmgui_style_ext_register(&rp.ext, "quest-card", descriptors, values, 4, &rp.id)) return -1;
    rp.properties = (rmgui_style_ext_resolved_t){rp.values, 0, 4, 0};
    rp.recipe = (rmgui_recipe_t){rp.steps, 5};
    rp.parts[0] = (rmgui_recipe_part_t){RMGUI_SKIN_TARGET_PANEL, RMGUI_SKIN_PART_FACE, 0, &rp.recipe};
    rp.parts[1] = (rmgui_recipe_part_t){RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, &rp.recipe};
    rp.parts[2] = (rmgui_recipe_part_t){RMGUI_SKIN_TARGET_TEXT_FIELD, RMGUI_SKIN_PART_FACE, 0, &rp.recipe};
    rp.set = (rmgui_recipe_set_t){rp.parts, 3};
    if (SHOW(rmgui_style_ext_bind_recipes)(&rp.ext, rp.id, &rp.set)) return -1;
    rp.radius = 8; rp.border = 2; rp.shadow = 1; rp.operation = RMGUI_RECIPE_FILL;
    memset(rp.tile, 230, sizeof rp.tile);
    rp.ready = 1;
    return 0;
}

static int configure(rmgui_style_resolved_t *style)
{
    const rmgui_color_t colors[] = {{38, 105, 170, 255}, {130, 55, 170, 255}, {35, 140, 95, 255}};
    rmgui_style_ext_value_t value = {.kind = RMGUI_STYLE_EXT_COLOR, .color = colors[rp.colour]};
    if (rmgui_style_ext_set(&rp.ext, rp.id, 0, 0, &value)) return -1;
    for (size_t i = 1; i < 4; ++i) {
        value = (rmgui_style_ext_value_t){.kind = RMGUI_STYLE_EXT_LENGTH,
            .integer = i == 1 ? rp.radius : i == 2 ? rp.border : rp.shadow ? 12 : 1};
        if (rmgui_style_ext_set(&rp.ext, rp.id, i, 0, &value)) return -1;
    }
    rmgui_style_states_t state = rp.state == 1 ? RMGUI_STYLE_STATE_HOVER :
        rp.state == 2 ? RMGUI_STYLE_STATE_PRESSED : rp.state == 3 ? RMGUI_STYLE_STATE_DISABLED : 0;
    if (SHOW(rmgui_style_resolve_recipes)(&g.style, &rp.ext, rp.id,
        RMGUI_STYLE_CLASS_BUTTON, state, SHEET_FONT_PX, g.scale_percent, &rp.properties, style)) return -1;
    memset(rp.steps, 0, sizeof rp.steps);
    for (int j = 0; j < 5; ++j) for (int i = 0; i < 4; ++i) {
        rp.steps[j].inset[i].literal = 14;
        rp.steps[j].radius[i] = (rmgui_recipe_number_t){0, 1, 1};
    }
    rp.steps[0].op = RMGUI_RECIPE_GLOW;
    rp.steps[0].blur = (rmgui_recipe_number_t){0, 3, 1};
    rp.steps[0].color[0].literal = (rmgui_color_t){20, 90, 230, rp.shadow ? 140 : 0};
    rp.steps[1].op = RMGUI_RECIPE_FILL;
    rp.steps[1].color[0] = (rmgui_recipe_color_t){{0}, 0, 1};
    rp.steps[2] = rp.steps[1];
    rp.steps[2].op = RMGUI_RECIPE_FILL;
    rp.steps[2].require = RMGUI_STYLE_STATE_HOVER;
    rp.steps[2].color[0] = (rmgui_recipe_color_t){{255, 255, 255, 50}, 0, 0};
    if (rp.gradient) {
        rp.steps[2].require = 0;
        rp.steps[2].op = rp.gradient == 1 ? RMGUI_RECIPE_LINEAR : rp.gradient == 2 ? RMGUI_RECIPE_RADIAL : RMGUI_RECIPE_CONIC;
        rp.steps[2].from = (rmgui_draw_point_t){32768, 32768};
        rp.steps[2].to = (rmgui_draw_point_t){65536, 65536};
        rp.stops[0] = (rmgui_gradient_stop_t){0, colors[rp.colour]};
        rp.stops[1] = (rmgui_gradient_stop_t){32768, {230, 160, 50, 255}};
        rp.stops[2] = (rmgui_gradient_stop_t){65535, colors[rp.colour]};
        rp.steps[2].stops = rp.stops; rp.steps[2].stop_count = 3;
        for (int i = 0; i < 4; ++i) rp.steps[2].inset[i].literal = 26;
    }
    rp.steps[3].op = RMGUI_RECIPE_STROKE;
    rp.steps[3].width = (rmgui_recipe_number_t){0, 2, 1};
    rp.steps[3].color[0].literal = state == RMGUI_STYLE_STATE_PRESSED ? (rmgui_color_t){255, 200, 50, 255} :
        state == RMGUI_STYLE_STATE_DISABLED ? (rmgui_color_t){120, 120, 120, 255} : (rmgui_color_t){150, 215, 255, 255};
    rp.steps[4].op = RMGUI_RECIPE_INK;
    rp.steps[4].color[0].literal = (rmgui_color_t){255, 255, 255, 255};
    return 0;
}

static size_t difference(const unsigned char *a, const unsigned char *b, size_t bytes)
{
    size_t n = 0;
    for (size_t i = 0; i < bytes; i += 4) if (memcmp(a + i, b + i, 4)) ++n;
    return n;
}

static int ensure_skin(void)
{
    const char *name = rmgui_skin_builtin_name((size_t)rp.skin);
    if (!rp.builtin || rp.scale != g.scale_percent || memcmp(&rp.colors, &g.style.colors, sizeof rp.colors)) {
        rmgui_skin_builtin_destroy(rp.builtin);
        rp.builtin = rmgui_skin_builtin_create_scaled(name, &g.style, g.scale_percent, NULL, 0);
        if (!rp.builtin) return -1;
        rp.scale = g.scale_percent; rp.colors = g.style.colors;
    }
    return 0;
}

/* Ship the active built-in as data: its recipes, the sheet manifest and the
 * sheets' raw bytes through rmgui_skin_pack_load, then paint the same face
 * from the loaded pack. */
static int render_pack(rmgui_fb_t *frame, rmgui_rect_t all)
{
    rmgui_skin_sheet_t *rows = rp.rows;
    size_t count = SHOW(rmgui_skin_builtin_sheets)(rp.builtin, rows, SHOW(RMGUI_SKIN_MAX_SHEETS));
    if (count > RMGUI_SKIN_MAX_SHEETS) return -1;
    rp.recipes_length = rmgui_style_encode_with_assets_kdl(&g.style, NULL,
        rmgui_skin_builtin_declarations(rp.builtin), rp.recipes, sizeof rp.recipes);
    rp.manifest_length = SHOW(rmgui_skin_pack_encode_sheets_kdl)(rows, count, rp.manifest, sizeof rp.manifest);
    if (!rp.recipes_length || rp.recipes_length >= sizeof rp.recipes ||
        !rp.manifest_length || rp.manifest_length >= sizeof rp.manifest) return -1;
    for (size_t i = 0; i < count; ++i)
        rp.sheets[i] = (rmgui_skin_pack_bytes_t){rows[i].name, rows[i].pixels,
            (size_t)rows[i].width * (size_t)rows[i].height * 4u};
    rmgui_skin_pack_t *pack = SHOW(rmgui_skin_pack_load)(rp.recipes, rp.recipes_length,
        rp.manifest, rp.manifest_length, 0, rp.sheets, count, rp.pack_error, sizeof rp.pack_error);
    if (!pack) return -1;
    rmgui_style_resolved_t style;
    rmgui_target_t cpu = rmgui_target_cpu(frame);
    int rc = rmgui_style_resolve_with_skins(SHOW(rmgui_skin_pack_style)(pack), SHOW(rmgui_skin_pack_binding)(pack),
        RMGUI_STYLE_CLASS_BUTTON, 0, SHEET_FONT_PX, g.scale_percent, &style) ||
        !rmgui_skin_paint_to(&cpu, &style, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, all, all, 0, 0);
    rp.pack_declarations = SHOW(rmgui_skin_pack_declarations)(pack)->count;
    rp.pack_sheets = SHOW(rmgui_skin_pack_sheets)(pack, NULL, 0);
    SHOW(rmgui_skin_pack_destroy)(pack);
    return rc ? -1 : 0;
}

static int render_samples(void)
{
    if (rp.samples_ready && rp.samples_style_generation == g.style_generation &&
        rp.scale == g.scale_percent) return 0;
    rp.samples_ready = 0;
    rmgui_fb_t *frames = rp.frames;
    rmgui_style_resolved_t style;
    if (configure(&style) || ensure_skin()) return -1;
    int width = dpx(240), height = dpx(100);
    size_t bytes = (size_t)width * (size_t)height * 4;
    rmgui_rect_t all = {0, 0, width, height};
    for (int i = 0; i < 5; ++i) { frames[i] = (rmgui_fb_t){width, height, rp.pixels[i]}; memset(rp.pixels[i], 0, bytes); }
    rmgui_target_t cpu = rmgui_target_cpu(&frames[0]);
    rmgui_draw_stream_t stream = {.commands = rp.commands, .command_capacity = 64,
        .resources = rp.resources, .resource_capacity = 8, .payload = rp.payload, .payload_capacity = sizeof rp.payload};
    rmgui_target_t record = rmgui_target_record(&stream, width, height);
    rmgui_paint_box_to(&cpu, all, &style);
    if (SHOW(rmgui_recipe_paint_to)(&record, &rp.recipe, &style, &rp.properties, all, all, NULL, NULL) ||
        rmgui_target_finish(&stream) != RMGUI_TARGET_OK ||
        rmgui_target_submit(&stream, &frames[1], NULL, 0) != RMGUI_TARGET_OK) { rmgui_target_discard(&stream); return -1; }
    rp.parity = difference(rp.pixels[0], rp.pixels[1], bytes);
    rmgui_style_resolved_t builtin;
    if (rmgui_style_resolve_with_skins(&g.style, rmgui_skin_builtin_binding(rp.builtin), RMGUI_STYLE_CLASS_BUTTON,
        0, SHEET_FONT_PX, g.scale_percent, &builtin)) return -1;
    cpu = rmgui_target_cpu(&frames[2]);
    if (!rmgui_skin_paint_to(&cpu, &builtin, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, all, all, 0, 0)) return -1;
    rmgui_recipe_step_t step;
    if (SHOW(rmgui_skin_recipe)(&builtin, RMGUI_SKIN_TARGET_BUTTON, RMGUI_SKIN_PART_FACE, 0, 0, 0, &step)) return -1;
    rmgui_recipe_t recipe = {&step, 1};
    cpu = rmgui_target_cpu(&frames[3]);
    if (rmgui_recipe_paint_to(&cpu, &recipe, &builtin, NULL, all, all, NULL, NULL)) return -1;
    rp.difference = difference(rp.pixels[2], rp.pixels[3], bytes);
    if (render_pack(&frames[4], all)) return -1;
    rp.pack_difference = difference(rp.pixels[2], rp.pixels[4], bytes);
    rp.samples_style_generation = g.style_generation;
    rp.samples_ready = 1;
    return 0;
}

static int build_recipes(int parent)
{
    if (initialize()) return -1;
    if (add_paragraph(parent, "Quest card: a host-registered class. Edit its recipe; compare direct CPU and recorded replay below.", -1, 1, 0, 0)) return -1;
    size_t row;
    rmgui_layout_node_t node;
    node_init(&node, node_id(TAG_EXHIBIT, 100), RMGUI_LAYOUT_NODE_KIND_HBOX);
    node.gap = dpx(5); node.preferred_h = dpx(32);
    if (node_append(&node, parent, &row)) return -1;
    for (int i = 0; i < CONTROL_COUNT; ++i) {
        node_init(&node, node_id(TAG_EXHIBIT, (unsigned)i), RMGUI_LAYOUT_NODE_KIND_FIXED);
        node.flex = 1; node.focusable = 1;
        node.preferred_h = node.min_h = dpx(32);
        if (exhibit_node(&node, (int)row, i, &rp.nodes[i])) return -1;
    }
    node_init(&node, node_id(TAG_EXHIBIT, CANVAS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = dpx(350);
    if (exhibit_node(&node, parent, CANVAS, &rp.canvas)) return -1;
    node_init(&node, node_id(TAG_EXHIBIT, STATUS), RMGUI_LAYOUT_NODE_KIND_FIXED);
    node.preferred_h = dpx(78);
    return exhibit_node(&node, parent, STATUS, &rp.status);
}

static int recipes_event(size_t index, int cell, const rmgui_input_t *input)
{
    if (cell < 0 || cell >= CONTROL_COUNT) return 0;
    rmgui_input_result_t result = rmgui_button_input(&rp.buttons[cell], node_rect(index), input);
    if (result.kind == RMGUI_INPUT_RESULT_ACTIVATE) {
        switch (cell) {
        case COLOUR: rp.colour = (rp.colour + 1) % 3; break;
        case RADIUS: rp.radius = (rp.radius + 8) % 25; break;
        case SHADOW: rp.shadow = !rp.shadow; break;
        case GRADIENT: rp.gradient = (rp.gradient + 1) % 4; break;
        case BORDER: rp.border = rp.border % 4 + 1; break;
        case STATE: rp.state = (rp.state + 1) % 4; break;
        case SKIN: rp.skin = (rp.skin + 1) % (int)rmgui_skin_builtin_count(); rmgui_skin_builtin_destroy(rp.builtin); rp.builtin = NULL; break;
        case OPERATION: rp.operation = (rp.operation + 1) % (RMGUI_RECIPE_TILE_PREMUL + 1); break;
        }
        if (cell != OPERATION) rp.samples_ready = 0;
        damage_full();
    }
    note_result(hotspots[cell], result);
    return result.consumed;
}

static void line(rmgui_target_t *target, int prepare, rmgui_rect_t r, rmgui_rect_t clip, const char *text)
{
    showcase_rmgui_paint_text(target, prepare, &g.font, r, clip, r.x, r.y, text, strlen(text), body_px(), g.style.colors.text);
}

static void recipes_paint(rmgui_target_t *target, int prepare, size_t index,
    const rmgui_layout_snapshot_node_t *node, int cell)
{
    (void)index;
    if (cell < CONTROL_COUNT) {
        rmgui_style_resolved_t style;
        if (!resolve(RMGUI_STYLE_CLASS_BUTTON, rp.buttons[cell].states, &style))
            showcase_rmgui_button_paint(target, prepare, &g.font, &style, node->rect, node->clip, labels[cell]);
    } else if (cell == CANVAS) {
        rmgui_rect_t r = node->rect;
        rmgui_fb_t *frames = rp.frames;
        rp.rc = render_samples();
        if (rp.rc) { note_diagnostic("Recipe sample refused"); return; }
        const char *captions[] = {"Registered class / CPU", "Same recipe / RECORD replay", "Builtin skin", "Builtin image recipe"};
        for (int i = 0; i < 4; ++i) {
            rmgui_rect_t box = {r.x + dpx((i % 2) * 260), r.y + dpx((i / 2) * 135), dpx(240), dpx(24)};
            line(target, prepare, box, node->clip, captions[i]);
            if (!prepare) {
                rmgui_rect_t dst = show_local_rect(target, (rmgui_rect_t){box.x, box.y + dpx(25), box.w, dpx(100)});
                rmgui_fb_blit_masked_to(target, &frames[i], (rmgui_rect_t){0, 0, frames[i].width, frames[i].height},
                    dst, show_scope_clip(target, node->clip), dst, 0, (rmgui_color_t){255, 255, 255, 255});
            }
        }
        rmgui_rect_t sample = {r.x + dpx(520), r.y + dpx(30), dpx(170), dpx(120)};
        line(target, prepare, (rmgui_rect_t){sample.x, r.y, sample.w, dpx(24)}, node->clip, "Selected primitive");
        {
            rmgui_style_resolved_t style;
            if (configure(&style)) return;
            rp.primitive = rp.steps[1];
            rp.primitive.op = (rmgui_recipe_op_t)rp.operation;
            rp.primitive.width.literal = 2; rp.primitive.width.use_property = 0;
            rp.primitive.blur.literal = 8;
            rp.primitive.from = (rmgui_draw_point_t){32768, 32768}; rp.primitive.to = (rmgui_draw_point_t){65536, 65536};
            rp.stops[0] = (rmgui_gradient_stop_t){0, {230, 90, 40, 255}}; rp.stops[1] = (rmgui_gradient_stop_t){65535, {30, 170, 230, 255}};
            rp.primitive.stops = rp.stops; rp.primitive.stop_count = 2;
            static rmgui_fb_t tile = {4, 4, rp.tile};
            rp.primitive.image = &tile; rp.primitive.source = (rmgui_rect_t){0, 0, 4, 4}; rp.primitive.shade_count = 1;
            if (rp.primitive.op == RMGUI_RECIPE_TILE_PREMUL) rp.primitive.source = (rmgui_rect_t){0, 0, 0, 0};
            rp.primitive.patch = (rmgui_nine_patch_t){{1, 1, 1, 1}, 0, 0, 0};
            rmgui_draw_vertex_t vertices[3]; rmgui_draw_crossing_t crossings[3];
            rmgui_rect_t local = show_local_rect(target, sample);
            vertices[0] = (rmgui_draw_vertex_t){{local.x * 65536, local.y * 65536}, 1};
            vertices[1] = (rmgui_draw_vertex_t){{(local.x + local.w) * 65536, local.y * 65536}, 0};
            vertices[2] = (rmgui_draw_vertex_t){{(local.x + local.w / 2) * 65536, (local.y + local.h) * 65536}, 0};
            rp.primitive.vertices = vertices; rp.primitive.vertex_count = 3;
            rmgui_recipe_scratch_t scratch = {crossings, 3}; rmgui_recipe_t recipe = {&rp.primitive, 1};
            rmgui_color_t ink;
            rmgui_fb_t empty = {0};
            rmgui_target_t dry = rmgui_target_cpu(&empty);
            if (rmgui_recipe_paint_to(prepare ? &dry : target, &recipe, &style, &rp.properties,
                local, show_scope_clip(target, node->clip), &scratch, &ink)) note_diagnostic("Recipe primitive refused");
            if (rp.operation == RMGUI_RECIPE_INK)
                showcase_rmgui_paint_text(target, prepare, &g.font, sample, node->clip,
                    sample.x + dpx(16), sample.y + dpx(40), "Recipe ink", sizeof "Recipe ink" - 1, body_px(), ink);
        }
        line(target, prepare, (rmgui_rect_t){sample.x, sample.y + dpx(140), dpx(180), dpx(48)}, node->clip,
            named(RECIPE_OP_NAMES, 12, rp.operation) + sizeof "RMGUI_RECIPE_" - 1);
        rmgui_rect_t pack = {sample.x, r.y + dpx(220), dpx(240), dpx(24)};
        line(target, prepare, pack, node->clip, "Builtin skin as a data pack");
        if (!prepare) {
            rmgui_rect_t dst = show_local_rect(target, (rmgui_rect_t){pack.x, pack.y + dpx(25), pack.w, dpx(100)});
            rmgui_fb_blit_masked_to(target, &frames[4], (rmgui_rect_t){0, 0, frames[4].width, frames[4].height},
                dst, show_scope_clip(target, node->clip), dst, 0, (rmgui_color_t){255, 255, 255, 255});
        }
    } else if (cell == STATUS) {
        char text[240];
        (void)snprintf(text, sizeof text, "CPU / RECORD: %zu differing pixels. Builtin / recipe: %zu differing pixels (%s).",
            rp.parity, rp.difference, rmgui_skin_builtin_name((size_t)rp.skin));
        line(target, prepare, node->rect, node->clip, text);
        rmgui_rect_t r = node->rect; r.y += dpx(24);
        (void)snprintf(text, sizeof text, "quest-card: colour %d; radius %d; shadow %s; gradient %d; border %d; state %d.",
            rp.colour, rp.radius, rp.shadow ? "on" : "off", rp.gradient, rp.border, rp.state);
        line(target, prepare, r, node->clip, text);
        r.y += dpx(24);
        (void)snprintf(text, sizeof text, "Skin pack: %zu KDL + %zu manifest bytes, %zu sheets, %zu declarations; builtin / pack: %zu differing pixels.",
            rp.recipes_length, rp.manifest_length, rp.pack_sheets, rp.pack_declarations, rp.pack_difference);
        line(target, prepare, r, node->clip, text);
    }
}

static int recipes_hotspots(void)
{
    for (int i = 0; i < CONTROL_COUNT; ++i) if (push_hotspot(hotspots[i], labels[i], g.page, node_rect(rp.nodes[i]))) return -1;
    (void)snprintf(rp.receipt, sizeof rp.receipt, "parity=%zu diff=%zu colour=%d radius=%d shadow=%d gradient=%d border=%d state=%d skin=%d operation=%d rc=%d pack=%zu",
        rp.parity, rp.difference, rp.colour, rp.radius, rp.shadow, rp.gradient, rp.border, rp.state, rp.skin, rp.operation, rp.rc, rp.pack_difference);
    return push_hotspot("recipes-state", rp.receipt, g.page, node_rect(rp.status));
}
static void recipes_leave(void)
{
    rmgui_skin_builtin_destroy(rp.builtin); rp.builtin = NULL;
    rp.samples_ready = 0;
    memset(rp.buttons, 0, sizeof rp.buttons);
}
const page_hooks_t RECIPES_PAGE = {build_recipes, recipes_paint, recipes_event, recipes_hotspots, recipes_leave, NULL, NULL, NULL};
