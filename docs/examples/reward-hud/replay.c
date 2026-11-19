#include "hud.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FRAME_MS 40

struct replay {
    rmgui_fb_t clipped, full;
    unsigned time, next_frame, whole, narrow, idle;
};

static int repaint(struct replay *r, hud_t *h, rmgui_font_t *font)
{
    if (r->clipped.width != h->view.w || r->clipped.height != h->view.h) {
        if (rmgui_fb_resize(&r->clipped, h->view.w, h->view.h) ||
            rmgui_fb_resize(&r->full, h->view.w, h->view.h)) return -1;
    }
    rmgui_rect_t clip = h->dirty;
    if (clip.w && clip.h) {
        if (hud_paint(h, &r->clipped, font, clip)) return -1;
        if (clip.w == h->view.w && clip.h == h->view.h) ++r->whole;
        else ++r->narrow;
    } else ++r->idle;
    h->dirty = (rmgui_rect_t){0};
    if (hud_paint(h, &r->full, font, h->view)) return -1;
    size_t pixels = (size_t)r->full.width * r->full.height;
    for (size_t i = 0; i < pixels; ++i) {
        if (memcmp(r->clipped.pixels + 4 * i, r->full.pixels + 4 * i, 4) == 0)
            continue;
        fprintf(stderr, "%ums: clipped repaint differs at (%zu, %zu)\n",
                r->time, i % r->full.width, i / r->full.width);
        return -1;
    }
    return 0;
}

static int write_frame(const char *dir, unsigned frame, const rmgui_fb_t *fb)
{
    char path[4096];
    int n = snprintf(path, sizeof(path), "%s/%04u.ppm", dir, frame);
    if (n < 0 || (size_t)n >= sizeof(path)) return -1;
    FILE *out = fopen(path, "wbx");
    if (!out) { perror(path); return -1; }
    int error = fprintf(out, "P6\n%d %d\n255\n", fb->width, fb->height) < 0;
    unsigned char row[3 * HUD_MAX_WIDTH * 2];
    for (int y = 0; y < fb->height && !error; ++y) {
        const unsigned char *src = fb->pixels + (size_t)y * fb->width * 4;
        for (int x = 0; x < fb->width; ++x) memcpy(row + 3 * x, src + 4 * x, 3);
        error = fwrite(row, 3, (size_t)fb->width, out) != (size_t)fb->width;
    }
    if (fclose(out)) error = 1;
    return error ? -1 : 0;
}

static void mark(const char *name, const struct replay *r, const hud_t *h)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t bytes = (size_t)r->full.width * r->full.height * 4;
    for (size_t i = 0; i < bytes; ++i)
        hash = (hash ^ r->full.pixels[i]) * UINT64_C(1099511628211);
    printf("%s %ums %dx%d focus=%d focused=%d equipped=%d score=%d "
           "charge_q16=%d skin=%d motion=%s particles=%s rgba=%016" PRIx64 "\n",
           name, r->time, h->view.w, h->view.h, h->focus + 1, h->window_focus,
           h->equipped + 1, h->score,
           (int)rmgui_tracks_value(&h->tracks, HUD_CHARGE, h->score * 65536),
           h->theme, h->reduced ? "off" : "on",
           h->particles_live ? "live" : "none", hash);
}

static int number(const char *text, int max)
{
    if (!*text || strspn(text, "0123456789") != strlen(text)) return -1;
    long value = strtol(text, NULL, 10);
    return value <= max ? (int)value : -1;
}

static int command(hud_t *h, int count, char *const argv[])
{
    const char *op = argv[0];
    rmgui_input_t event = {0};
    if (count == 3) {
        int x = number(argv[1], HUD_MAX_WIDTH);
        int y = number(argv[2], HUD_MAX_HEIGHT);
        if (x < 0 || y < 0) return -1;
        if (!strcmp(op, "resize")) return hud_resize(h, x * h->scale, y * h->scale);
        event.u.pointer.x = x * h->scale;
        event.u.pointer.y = y * h->scale;
        if (!strcmp(op, "down")) event.kind = RMGUI_INPUT_KIND_POINTER_PRESS;
        else if (!strcmp(op, "up")) event.kind = RMGUI_INPUT_KIND_POINTER_RELEASE;
        else if (!strcmp(op, "move")) event.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
        else return -1;
    } else if (count == 1) {
        if (!strcmp(op, "focus-out")) event.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
        else if (!strcmp(op, "focus-in")) event.kind = RMGUI_INPUT_KIND_FOCUS_IN;
        else if (!strcmp(op, "leave")) event.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
        else {
            event.kind = RMGUI_INPUT_KIND_KEY;
            if (!strcmp(op, "left")) event.u.key.key = RMGUI_INPUT_KEY_LEFT;
            else if (!strcmp(op, "right")) event.u.key.key = RMGUI_INPUT_KEY_RIGHT;
            else if (!strcmp(op, "enter")) event.u.key.key = RMGUI_INPUT_KEY_ENTER;
            else if (!strcmp(op, "theme") || !strcmp(op, "motion")) {
                event.u.key.key = RMGUI_INPUT_KEY_CHAR;
                event.u.key.codepoint = (uint32_t)op[0];
            } else return -1;
        }
    } else return -1;
    return hud_input(h, event);
}

static int advance(struct replay *r, hud_t *h, unsigned time)
{
    if (hud_advance(h, time - r->time)) return -1;
    r->time = time;
    return 0;
}

int hud_replay(hud_t *h, rmgui_font_t *font, const char *trace, const char *frames)
{
    FILE *in = fopen(trace, "r");
    if (!in) { perror(trace); return -1; }
    struct replay r = {0};
    int rc = -1, ended = 0;
    unsigned line = 0;
    char row[256];
    while (fgets(row, sizeof(row), in)) {
        ++line;
        if (!strchr(row, '\n') && !feof(in)) break;
        char *comment = strchr(row, '#');
        if (comment) *comment = '\0';
        char *words[4];
        int count = 0;
        char *word = strtok(row, " \t\r\n");
        for (; word && count < 4; word = strtok(NULL, " \t\r\n"))
            words[count++] = word;
        if (count == 0) continue;
        if (ended || word || count < 2) goto done;
        int time = number(words[0], 60000);
        if (time < 0 || (unsigned)time < r.time) goto done;
        while (r.next_frame < (unsigned)time) {
            if (advance(&r, h, r.next_frame) || repaint(&r, h, font) ||
                (frames && write_frame(frames, r.next_frame / FRAME_MS,
                                       &r.clipped)))
                goto done;
            r.next_frame += FRAME_MS;
        }
        if (advance(&r, h, (unsigned)time)) goto done;
        if (count == 2 && !strcmp(words[1], "end")) ended = 1;
        else if (count != 3 || strcmp(words[1], "mark")) {
            if (command(h, count - 1, words + 1)) goto done;
        }
        if (repaint(&r, h, font)) goto done;
        if (count == 3 && !strcmp(words[1], "mark")) mark(words[2], &r, h);
    }
    if (feof(in) && !ferror(in) && ended) {
        printf("repaints full=%u clipped=%u idle=%u\n", r.whole, r.narrow, r.idle);
        rc = 0;
    }
done:
    if (rc) fprintf(stderr, "%s:%u: replay refused at %ums\n", trace, line, r.time);
    fclose(in);
    rmgui_fb_free(&r.full);
    rmgui_fb_free(&r.clipped);
    return rc;
}
