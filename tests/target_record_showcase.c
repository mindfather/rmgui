#include "rmgui_showcase_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define COMMAND_CAPACITY 262144u
#define PAYLOAD_CAPACITY (32u * 1024u * 1024u)
#define RESOURCE_CAPACITY 8192u
#define SCRATCH_CAPACITY (64u * 1024u * 1024u)

static void *replay_scratch;
static const char *active_skin = "none";
static const char *active_view = "default";
static const struct { const char *page, *view; } TOPICS[] = {
    {"BUTTON", "SHAPES"}, {"BUTTON", "IMAGE"}, {"BUTTON", "RELIEF"},
    {"DRAW", "GRADIENTS"}, {"DRAW", "STROKES"}, {"DRAW", "SKIN FILLS"},
    {"DRAW", "PATHS"},
    {"TEXT", "DOCUMENT"}, {"TEXT", "FACES"}, {"EFFECTS", "RELIEF"}, {"EFFECTS", "TARGET"},
    {"BACKDROPS", "TEXTURES"}
};

static int page_named(const char *name)
{
    for (int page = 0; page < rmgui_showcase_page_count(); ++page)
        if (strcmp(rmgui_showcase_page_label(page), name) == 0)
            return page;
    return -1;
}

static int select_view(const char *name)
{
    for (int i = 0; i < g.hotspot_count; ++i) {
        if (strcmp(g.hotspots[i].kind, "page-view") == 0 &&
            strcmp(g.hotspots[i].label, name) == 0) {
            rmgui_rect_t rect = g.hotspots[i].rect;
            int x = rect.x + rect.w / 2, y = rect.y + rect.h / 2;
            rmgui_showcase_pointer_move(x, y);
            rmgui_showcase_pointer_button(x, y, 1);
            rmgui_showcase_pointer_button(x, y, 0);
            rmgui_showcase_pointer_move(0, 0);
            return rmgui_showcase_frame();
        }
    }
    return -1;
}

static int recording;
static size_t recording_allocations;

void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);

void *__wrap_malloc(size_t size)
{
    if (recording) ++recording_allocations;
    return __real_malloc(size);
}

void *__wrap_calloc(size_t count, size_t size)
{
    if (recording) ++recording_allocations;
    return __real_calloc(count, size);
}

void *__wrap_realloc(void *pointer, size_t size)
{
    if (recording) ++recording_allocations;
    return __real_realloc(pointer, size);
}

typedef struct {
    uint64_t generation;
    rmgui_rect_t paint, frame, presented;
    int full;
    int painted, painted_caret;
    uint32_t arranged_key;
    uint32_t text_keys[RMGUI_SHOWCASE_NODE_CAPACITY];
} host_commit_t;

typedef struct {
    rmgui_draw_stream_t stream;
    rmgui_draw_resource_t resources[RESOURCE_CAPACITY];
} stream_capture_t;

static void host_commit(host_commit_t *out)
{
    out->generation = rmgui_showcase_paint_generation();
    out->paint = g.paint_damage;
    out->frame = g.frame_damage;
    out->presented = g.presented;
    out->full = g.damage_full;
    out->painted = g.painted;
    out->painted_caret = g.painted_caret;
    out->arranged_key = g.arranged_key;
    memcpy(out->text_keys, g.text_keys, sizeof out->text_keys);
}

static int same_rect(rmgui_rect_t a, rmgui_rect_t b)
{
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

static int unchanged(const host_commit_t *before)
{
    return before->generation == rmgui_showcase_paint_generation() &&
        before->full == g.damage_full && before->painted == g.painted &&
        before->painted_caret == g.painted_caret &&
        before->arranged_key == g.arranged_key &&
        memcmp(before->text_keys, g.text_keys, sizeof before->text_keys) == 0 &&
        same_rect(before->paint, g.paint_damage) &&
        same_rect(before->frame, g.frame_damage) &&
        same_rect(before->presented, g.presented);
}

static void restore_retained(const host_commit_t *saved)
{
    g.paint_damage = saved->paint;
    g.frame_damage = saved->frame;
    g.presented = saved->presented;
    g.damage_full = saved->full;
    g.painted = saved->painted;
    g.painted_caret = saved->painted_caret;
    g.arranged_key = saved->arranged_key;
    memcpy(g.text_keys, saved->text_keys, sizeof g.text_keys);
}

static int settled(const host_commit_t *expected, const rmgui_fb_t *fb)
{
    const rmgui_layout_snapshot_t *snapshot = rmgui_layout_snapshot(&g.kernel);
    rmgui_rect_t sheet = {0, 0, fb->width, fb->height};
    return snapshot != NULL && g.painted == 1 && g.damage_full == 0 &&
        g.painted_caret == caret_is_visible() && g.arranged_key == expected->arranged_key &&
        memcmp(g.text_keys, expected->text_keys,
               snapshot->node_count * sizeof g.text_keys[0]) == 0 &&
        same_rect(g.frame_damage, sheet) && same_rect(g.presented, sheet);
}

static int fail(const char *message, int page)
{
    fprintf(stderr, "showcase target FAIL page=%d skin=%s view=%s %s\n",
        page, active_skin, active_view, message);
    return 1;
}

static int paint_record(rmgui_target_t *target, stream_capture_t *capture)
{
    rmgui_draw_stream_t *stream = target->destination.record;
    int result;
    recording_allocations = 0;
    recording = 1;
    showcase_target_record(target);
    capture->stream = *stream;
    memcpy(capture->resources, stream->resources,
           stream->resource_count * sizeof *stream->resources);
    capture->stream.resources = capture->resources;
    result = showcase_target_submit(target, replay_scratch, SCRATCH_CAPACITY);
    capture->stream.status = stream->status;
    capture->stream.operation = stream->operation;
    recording = 0;
    return result;
}

static int artifact(int page, const char *suffix, const void *data, size_t bytes)
{
    const char *directory = getenv("TARGET_RECORD_ARTIFACTS");
    char path[1024];
    FILE *file;
    int length, result;
    if (directory == NULL) directory = ".";
    length = snprintf(path, sizeof path, "%s/page%d.%s.%s.%s", directory, page,
        active_skin, active_view, suffix);
    if (length < 0 || (size_t)length >= sizeof path) return -1;
    file = fopen(path, "wb");
    if (file == NULL) return -1;
    result = fwrite(data, 1, bytes, file) == bytes ? 0 : -1;
    if (fclose(file) != 0) result = -1;
    return result;
}

static void disagreement(int page, const char *stage, const unsigned char *direct,
    const unsigned char *initial, const rmgui_fb_t *fb, size_t bytes,
    uint64_t generation_before, uint64_t generation_expected,
    const stream_capture_t *capture)
{
    const rmgui_draw_stream_t *stream = &capture->stream;
    const char *directory = getenv("TARGET_RECORD_ARTIFACTS");
    size_t at = 0, i;
    uint64_t generation_after = rmgui_showcase_paint_generation();
    char message[1024];
    int length, retained = 1;
    while (at < bytes && direct[at] == fb->pixels[at]) ++at;
    if (directory == NULL) directory = ".";
    length = snprintf(message, sizeof message,
        "DISAGREEMENT page=%d stage=%s pixels=%s first_byte=%zu x=%zu y=%zu channel=%zu "
        "direct=%u replay=%u generation_before=%llu generation_after=%llu "
        "generation_expected=%llu commands=%zu payload_bytes=%zu resources=%zu "
        "glyph_placements=%zu status=%d operation=%s artifacts=%s\n",
        page, stage, at == bytes ? "equal" : "differ", at,
        at == bytes ? 0 : at / RMGUI_FB_BYTES_PER_PIXEL % (size_t)fb->width,
        at == bytes ? 0 : at / RMGUI_FB_BYTES_PER_PIXEL / (size_t)fb->width,
        at == bytes ? 0 : at % RMGUI_FB_BYTES_PER_PIXEL,
        at == bytes ? 0u : (unsigned)direct[at],
        at == bytes ? 0u : (unsigned)fb->pixels[at],
        (unsigned long long)generation_before, (unsigned long long)generation_after,
        (unsigned long long)generation_expected, stream->command_count,
        stream->payload_bytes, stream->resource_count, stream->glyph_placements,
        (int)stream->status, stream->operation != NULL ? stream->operation : "-", directory);
    if (length >= 0 && (size_t)length < sizeof message) {
        fputs(message, stderr);
        if (artifact(page, "disagreement.txt", message, (size_t)length) != 0) retained = 0;
    } else retained = 0;
    if (artifact(page, "direct.rgba", direct, bytes) != 0) retained = 0;
    if (artifact(page, "replay.rgba", fb->pixels, bytes) != 0) retained = 0;
    if (artifact(page, "initial.rgba", initial, bytes) != 0) retained = 0;
    if (artifact(page, "stream.bin", stream, sizeof *stream) != 0) retained = 0;
    if (artifact(page, "commands.bin", stream->commands,
                 stream->command_count * sizeof *stream->commands) != 0) retained = 0;
    if (artifact(page, "payload.bin", stream->payload, stream->payload_bytes) != 0) retained = 0;
    if (artifact(page, "resources.bin", stream->resources,
                 stream->resource_count * sizeof *stream->resources) != 0) retained = 0;
    for (i = 0; i < stream->resource_count; ++i) {
        const rmgui_draw_resource_t *resource = &stream->resources[i];
        const void *data = NULL;
        char suffix[64];
        if (resource->kind == RMGUI_RESOURCE_PINNED_RGBA) {
            const rmgui_fb_t *source = resource->borrowed;
            data = source->pixels;
        } else if (resource->kind == RMGUI_RESOURCE_PINNED_MASK) {
            const rmgui_mask_t *source = resource->borrowed;
            data = source->coverage;
        }
        if (data == NULL) continue;
        length = snprintf(suffix, sizeof suffix, "resource.%zu.bin", i);
        if (length < 0 || (size_t)length >= sizeof suffix ||
            artifact(page, suffix, data, resource->bytes) != 0) retained = 0;
    }
    if (!retained) fprintf(stderr, "artifact retention incomplete page=%d directory=%s\n", page, directory);
}

int main(void)
{
    rmgui_draw_stream_t stream = {0};
    static stream_capture_t capture;
    rmgui_target_t target;
    unsigned char *reference, *before;
    const rmgui_fb_t *fb;
    size_t bytes;
    int page, passed = 0, retry_page = -1, scenario;
    int pages, skins, skin_cases, cases;
    int representative[3] = {-1, -1, -1};
    static const char *const representative_names[3] = {"WINDOW", "SKINS", "Desktop Environment"};
    int result = 1;

    stream.commands = malloc(COMMAND_CAPACITY * sizeof *stream.commands);
    stream.command_capacity = COMMAND_CAPACITY;
    stream.payload = malloc(PAYLOAD_CAPACITY);
    stream.payload_capacity = PAYLOAD_CAPACITY;
    stream.resources = calloc(RESOURCE_CAPACITY, sizeof *stream.resources);
    stream.resource_capacity = RESOURCE_CAPACITY;
    replay_scratch = malloc(SCRATCH_CAPACITY);
    if (stream.commands == NULL || stream.payload == NULL || stream.resources == NULL || replay_scratch == NULL)
        goto free_stream;
    if (rmgui_showcase_init(1180, 760, 100) != 0) {
        (void)fail("host initialization", -1);
        goto shutdown;
    }
    fb = rmgui_showcase_framebuffer();
    bytes = (size_t)fb->width * (size_t)fb->height * RMGUI_FB_BYTES_PER_PIXEL;
    reference = malloc(bytes);
    before = malloc(bytes);
    if (reference == NULL || before == NULL) {
        free(reference);
        free(before);
        goto shutdown;
    }
    skins = rmgui_showcase_skin_count();
    pages = rmgui_showcase_page_count();
    skin_cases = pages + (skins - 1) * 3;
    cases = skin_cases + (int)NAMES_COUNT(TOPICS);
    if (pages != 36 || skins != 7 ||
        rmgui_showcase_select_scheme("default") != 0) {
        (void)fail("expected all 36 pages and complete seven-choice skin catalogue under the default scheme", -1);
        goto free_pixels;
    }
    for (page = 0; page < pages; ++page)
        for (int i = 0; i < 3; ++i)
            if (strcmp(rmgui_showcase_page_label(page), representative_names[i]) == 0)
                representative[i] = page;
    if (representative[0] < 0 || representative[1] < 0 || representative[2] < 0) {
        (void)fail("missing WINDOW/SKINS/Desktop Environment skin representatives", -1);
        goto free_pixels;
    }
    printf("MANIFEST driver=tests/target_record_showcase.c pages=%d cases=%d skins=%d scheme=default size=%dx%d "
           "command_capacity=%u payload_capacity=%u resource_capacity=%u "
           "command_bytes=%zu framebuffer_bytes=%zu scratch_bytes=%u initial_bytes=identical-a5\n",
           pages, cases, skins, fb->width, fb->height, COMMAND_CAPACITY, PAYLOAD_CAPACITY,
           RESOURCE_CAPACITY, sizeof *stream.commands, bytes, SCRATCH_CAPACITY);
    for (scenario = 0; scenario < cases; ++scenario) {
        host_commit_t commit;
        size_t glyphs;
        int painted;
        int skin = scenario < pages || scenario >= skin_cases ? 0 : 1 + (scenario - pages) / 3;
        page = scenario < pages ? scenario : scenario < skin_cases ?
            representative[(scenario - pages) % 3] : page_named(TOPICS[scenario - skin_cases].page);
        active_view = scenario < skin_cases ? "default" : TOPICS[scenario - skin_cases].view;
        active_skin = rmgui_showcase_skin_name(skin);
        if (rmgui_showcase_select_skin(active_skin) != 0 ||
            rmgui_showcase_select_scheme("default") != 0) {
            (void)fail("skin selection", page);
            goto free_pixels;
        }
        if (rmgui_showcase_select_page(page) != 0) {
            (void)fail("page selection", page);
            goto free_pixels;
        }
        if (rmgui_showcase_frame() != 0 ||
            (scenario >= skin_cases && select_view(active_view) != 0)) {
            (void)fail("page/topic arrangement", page);
            goto free_pixels;
        }
        memset(fb->pixels, 0xa5, bytes);
        memcpy(before, fb->pixels, bytes);
        if (rmgui_showcase_repaint() != 0) {
            (void)fail("direct full composition", page);
            goto free_pixels;
        }
        memcpy(reference, fb->pixels, bytes);
        memcpy(fb->pixels, before, bytes);
        target = rmgui_target_record(&stream, fb->width, fb->height);
        host_commit(&commit);
        if (rmgui_showcase_target_prepare(&target) != 0 ||
            memcmp(before, fb->pixels, bytes) != 0 || !unchanged(&commit)) {
            capture.stream = stream;
            memcpy(capture.resources, stream.resources,
                   stream.resource_count * sizeof *stream.resources);
            capture.stream.resources = capture.resources;
            disagreement(page, "preparation", before, before, fb, bytes,
                         commit.generation, commit.generation, &capture);
            (void)fail("bounded preparation mutated host or exhausted storage", page);
            goto free_pixels;
        }
        glyphs = stream.resource_count;
        host_commit(&commit);
        painted = paint_record(&target, &capture);
        if (recording_allocations != 0) {
            (void)fail("allocation during record/replay", page);
            goto free_pixels;
        }
        if (painted == 0) {
            if (memcmp(reference, fb->pixels, bytes) != 0 ||
                rmgui_showcase_paint_generation() != commit.generation + 1) {
                disagreement(page, "replay", reference, before, fb, bytes,
                             commit.generation, commit.generation + 1, &capture);
                (void)fail("replay differs from full direct CPU composition or commits twice", page);
                goto free_pixels;
            }
            if (retry_page < 0 && page_is_class(page)) retry_page = page;
            ++passed;
        } else {
            disagreement(page, "record-failure", reference, before, fb, bytes,
                         commit.generation, commit.generation + 1, &capture);
            (void)fail("every page must record and replay without refusal", page);
            goto free_pixels;
        }
        printf("PAGE page=%d label=%s skin=%s view=%s scheme=default verdict=PASS differential=byte-equal operation=%s "
               "commands=%zu payload_bytes=%zu resources=%zu unique_glyphs=%zu "
               "glyph_placements=%zu recording_allocations=%zu\n",
               page, rmgui_showcase_page_label(page), active_skin, active_view,
               stream.operation != NULL ? stream.operation : "-", stream.command_count,
               stream.payload_bytes, stream.resource_count, glyphs,
               stream.glyph_placements, recording_allocations);
        rmgui_target_discard(&stream);
        memcpy(fb->pixels, reference, bytes);
    }
    if (passed != cases) {
        (void)fail("every page and skin representative case must pass exactly", -1);
        goto free_pixels;
    }
    {
        int effects = page_named("EFFECTS");
        rmgui_rect_t body = {0};
        active_skin = "none";
        rmgui_showcase_reset();
        if (rmgui_showcase_select_skin(active_skin) != 0 ||
            rmgui_showcase_select_scheme("default") != 0 ||
            effects < 0 || rmgui_showcase_select_page(effects) != 0 ||
            rmgui_showcase_frame() != 0)
            goto free_pixels;
        for (int i = 0; i < g.hotspot_count; ++i)
            if (strcmp(g.hotspots[i].kind, "body") == 0)
                body = g.hotspots[i].rect;
        if (body.w <= 0 || body.h <= 0)
            goto free_pixels;
        for (int live = 0; live <= 1; ++live) {
            active_view = live ? "particles-live" : "particles-idle";
            if (live) {
                int x = body.x + body.w * 3 / 10, y = body.y + body.h / 5;
                rmgui_showcase_pointer_move(x, y);
                rmgui_showcase_pointer_button(x, y, 1);
                rmgui_showcase_pointer_button(x, y, 0);
                (void)rmgui_showcase_advance(16);
            }
            if (rmgui_showcase_frame() != 0 || rmgui_showcase_repaint() != 0)
                goto free_pixels;
            memcpy(reference, fb->pixels, bytes);
            memset(fb->pixels, 0xa5, bytes);
            target = rmgui_target_record(&stream, fb->width, fb->height);
            if (rmgui_showcase_target_prepare(&target) != 0 ||
                paint_record(&target, &capture) != 0 || recording_allocations != 0 ||
                memcmp(reference, fb->pixels, bytes) != 0) {
                (void)fail("Effects differs from CPU record replay or allocates while recording", effects);
                goto free_pixels;
            }
            size_t particles = 0;
            for (size_t i = 0; i < stream.command_count; ++i)
                particles += stream.commands[i].op == RMGUI_CMD_PARTICLES;
            if ((particles != 0) != live) {
                (void)fail("only active particles should be recorded", effects);
                goto free_pixels;
            }
            printf("PAGE label=EFFECTS view=%s verdict=PASS differential=byte-equal "
                   "particle_commands=%zu\n", active_view, particles);
            rmgui_target_discard(&stream);
        }
    }
    {
        rmgui_rect_t open = {0};
        active_skin = "lion";
        active_view = "settings";
        rmgui_showcase_reset();
        if (rmgui_showcase_select_skin(active_skin) != 0 ||
            rmgui_showcase_select_scheme("default") != 0 ||
            rmgui_showcase_select_page(0) != 0 || rmgui_showcase_frame() != 0)
            goto free_pixels;
        for (int i = 0; i < g.hotspot_count; ++i)
            if (strcmp(g.hotspots[i].kind, "settings") == 0)
                open = g.hotspots[i].rect;
        if (open.w <= 0) goto free_pixels;
        rmgui_showcase_pointer_move(open.x + open.w / 2, open.y + open.h / 2);
        rmgui_showcase_pointer_button(open.x + open.w / 2, open.y + open.h / 2, 1);
        rmgui_showcase_pointer_button(open.x + open.w / 2, open.y + open.h / 2, 0);
        rmgui_showcase_pointer_move(0, 0);
        if (rmgui_showcase_frame() != 0 || rmgui_showcase_repaint() != 0 ||
            strstr(rmgui_showcase_settings_line(), "open=1") == NULL)
            goto free_pixels;
        memcpy(reference, fb->pixels, bytes);
        memset(fb->pixels, 0xa5, bytes);
        target = rmgui_target_record(&stream, fb->width, fb->height);
        if (rmgui_showcase_target_prepare(&target) != 0 ||
            paint_record(&target, &capture) != 0 || recording_allocations != 0 ||
            memcmp(reference, fb->pixels, bytes) != 0) {
            disagreement(0, "settings", reference, before, fb, bytes,
                         rmgui_showcase_paint_generation(), rmgui_showcase_paint_generation(), &capture);
            (void)fail("Settings sections differ from CPU record replay or allocate while recording", 0);
            goto free_pixels;
        }
        printf("PAGE label=%s skin=lion view=settings verdict=PASS differential=byte-equal\n",
               rmgui_showcase_page_label(0));
        rmgui_target_discard(&stream);
    }
    {
        rmgui_rect_t bell = {0}, title = {0};
        const char *bar;
        int bx, by, bw, bh;
        active_skin = "bevel-classic";
        active_view = "taskbar-drag";
        rmgui_showcase_reset();
        if (rmgui_showcase_select_skin(active_skin) != 0 ||
            rmgui_showcase_select_scheme("default") != 0 ||
            rmgui_showcase_select_page(representative[2]) != 0 ||
            rmgui_showcase_frame() != 0)
            goto free_pixels;
        for (int i = 0; i < g.hotspot_count; ++i)
            if (strcmp(g.hotspots[i].kind, "taskbar-bell") == 0)
                bell = g.hotspots[i].rect;
        if (bell.w <= 0) goto free_pixels;
        rmgui_showcase_pointer_move(bell.x + bell.w / 2, bell.y + bell.h / 2);
        rmgui_showcase_pointer_button(bell.x + bell.w / 2, bell.y + bell.h / 2, 1);
        rmgui_showcase_pointer_button(bell.x + bell.w / 2, bell.y + bell.h / 2, 0);
        (void)rmgui_showcase_advance(80);
        if (rmgui_showcase_frame() != 0) goto free_pixels;
        for (int i = 0; i < g.hotspot_count; ++i)
            if (strncmp(g.hotspots[i].kind, "desk-title-", 11) == 0) {
                title = g.hotspots[i].rect;
                break;
            }
        bar = strstr(rmgui_showcase_desktop_line(0), "taskbar=");
        if (title.w <= 0 || bar == NULL ||
            sscanf(bar, "taskbar=%d,%d,%d,%d", &bx, &by, &bw, &bh) != 4)
            goto free_pixels;
        rmgui_showcase_pointer_move(title.x + title.w / 2, title.y + title.h / 2);
        rmgui_showcase_pointer_button(title.x + title.w / 2, title.y + title.h / 2, 1);
        rmgui_showcase_pointer_move(title.x + title.w / 2 + 34, by + bh / 2);
        (void)rmgui_showcase_advance(160);
        if (rmgui_showcase_frame() != 0 || rmgui_showcase_repaint() != 0)
            goto free_pixels;
        memcpy(reference, fb->pixels, bytes);
        memset(fb->pixels, 0xa5, bytes);
        target = rmgui_target_record(&stream, fb->width, fb->height);
        if (rmgui_showcase_target_prepare(&target) != 0 ||
            paint_record(&target, &capture) != 0 || memcmp(reference, fb->pixels, bytes) != 0) {
            disagreement(representative[2], "taskbar-drag", reference, before, fb, bytes,
                         rmgui_showcase_paint_generation(), rmgui_showcase_paint_generation(), &capture);
            (void)fail("lifted legacy taskbar drag differs from CPU record replay", representative[2]);
            goto free_pixels;
        }
        printf("PAGE label=%s skin=bevel-classic view=taskbar-drag verdict=PASS differential=byte-equal\n",
               rmgui_showcase_page_label(representative[2]));
        rmgui_target_discard(&stream);
        rmgui_showcase_pointer_button(title.x + title.w / 2 + 34, by + bh / 2, 0);
    }
    active_skin = "none";
    active_view = "default";
    if (rmgui_showcase_select_skin(active_skin) != 0)
        goto free_pixels;
    if (retry_page < 0 || rmgui_showcase_select_page(retry_page) != 0 ||
        rmgui_showcase_frame() != 0)
        goto free_pixels;
    {
        host_commit_t expected, commit;
        rmgui_field_glyphs_t old_glyphs = g.field_glyphs, dirty_glyphs;
        int old_edits = g.edits, old_activations = g.activations;
        size_t key;
        uint64_t generation;
        host_commit(&expected);
        ++g.edits;
        ++g.activations;
        ++g.field_glyphs.revision;
        dirty_glyphs = g.field_glyphs;
        memset(fb->pixels, 0x5a, bytes);
        memcpy(before, fb->pixels, bytes);
        if (rmgui_showcase_repaint() != 0)
            goto free_pixels;
        memcpy(reference, fb->pixels, bytes);
        memcpy(fb->pixels, before, bytes);
        g.damage_full = 1;
        g.painted = 0;
        g.painted_caret = !caret_is_visible();
        g.arranged_key ^= UINT32_C(0x5a5a5a5a);
        for (key = 0; key < RMGUI_SHOWCASE_NODE_CAPACITY; ++key)
            g.text_keys[key] ^= UINT32_C(0xa5a5a5a5);
        g.frame_damage = (rmgui_rect_t){3, 5, 7, 11};
        g.presented = (rmgui_rect_t){13, 17, 19, 23};
        host_commit(&commit);
        target = rmgui_target_record(&stream, fb->width, fb->height);
        if (rmgui_showcase_target_prepare(&target) != 0 || !unchanged(&commit))
            goto free_pixels;
        stream.command_capacity = 1;
        if (paint_record(&target, &capture) == 0 || stream.status != RMGUI_TARGET_CAPACITY ||
            stream.command_count != 1 || recording_allocations != 0 ||
            memcmp(before, fb->pixels, bytes) != 0 || !unchanged(&commit)) {
            disagreement(retry_page, "exhaustion", before, before, fb, bytes,
                         commit.generation, commit.generation, &capture);
            (void)fail("exhaustion must preserve dirty retained paint state and pixels", retry_page);
            goto free_pixels;
        }
        printf("ATOMIC page=%d verdict=PASS scenario=exhaustion-after-prefix "
               "commands=%zu operation=%s generation=%llu retained=unchanged dirty_full=1\n",
               retry_page, stream.command_count,
               stream.operation != NULL ? stream.operation : "-",
               (unsigned long long)commit.generation);
        rmgui_target_discard(&stream);
        g.edits = old_edits;
        g.activations = old_activations;
        g.field_glyphs = old_glyphs;
        restore_retained(&expected);
        generation = rmgui_showcase_paint_generation();
        if (rmgui_showcase_frame() != 0 ||
            rmgui_showcase_paint_generation() != generation ||
            g.frame_damage.w != 0 || g.frame_damage.h != 0) {
            (void)fail("failed record committed private live/full/glyph history", retry_page);
            goto free_pixels;
        }
        g.edits = old_edits + 1;
        g.activations = old_activations + 1;
        g.field_glyphs = dirty_glyphs;
        restore_retained(&commit);
        stream.command_capacity = COMMAND_CAPACITY;
        if (rmgui_showcase_target_prepare(&target) != 0 || !unchanged(&commit) ||
            paint_record(&target, &capture) != 0 || recording_allocations != 0 ||
            memcmp(reference, fb->pixels, bytes) != 0 ||
            rmgui_showcase_paint_generation() != commit.generation + 1 ||
            !settled(&expected, fb)) {
            disagreement(retry_page, "discard-retry", reference, before, fb, bytes,
                         commit.generation, commit.generation + 1, &capture);
            (void)fail("retry must settle existing retained state and commit exactly once", retry_page);
            goto free_pixels;
        }
        generation = rmgui_showcase_paint_generation();
        if (rmgui_showcase_frame() != 0 ||
            rmgui_showcase_paint_generation() != generation ||
            g.frame_damage.w != 0 || g.frame_damage.h != 0 ||
            memcmp(reference, fb->pixels, bytes) != 0) {
            (void)fail("successful record left stale private live/full/glyph history", retry_page);
            goto free_pixels;
        }
        printf("ATOMIC page=%d verdict=PASS scenario=discard-retry commits=1 "
               "retained=settled private_history=quiet-next-frame\n", retry_page);
    }
    printf("SUMMARY pages=%d cases=%d skins=%d pass=%d refused=0 differential=byte-equal "
           "atomic=PASS recording_allocations=0\n", pages, cases, skins, passed);
    result = 0;
free_pixels:
    free(reference);
    free(before);
shutdown:
    rmgui_showcase_shutdown();
free_stream:
    rmgui_target_discard(&stream);
    free(stream.commands);
    free(stream.payload);
    free(stream.resources);
    free(replay_scratch);
    return result;
}
