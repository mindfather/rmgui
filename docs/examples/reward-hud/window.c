#include "hud.h"

#include <SDL.h>
#include <stdio.h>

static int route(hud_t *hud, const SDL_Event *in)
{
    rmgui_input_t event = {0};
    switch (in->type) {
    case SDL_MOUSEMOTION:
        event.kind = RMGUI_INPUT_KIND_POINTER_MOVE;
        event.u.pointer.x = in->motion.x;
        event.u.pointer.y = in->motion.y;
        break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
        if (in->button.button != SDL_BUTTON_LEFT) return 0;
        event.kind = in->type == SDL_MOUSEBUTTONDOWN ?
            RMGUI_INPUT_KIND_POINTER_PRESS : RMGUI_INPUT_KIND_POINTER_RELEASE;
        event.u.pointer.x = in->button.x;
        event.u.pointer.y = in->button.y;
        event.u.pointer.clicks = in->button.clicks;
        break;
    case SDL_WINDOWEVENT:
        switch (in->window.event) {
        case SDL_WINDOWEVENT_SIZE_CHANGED:
            return hud_resize(hud, in->window.data1, in->window.data2);
        case SDL_WINDOWEVENT_EXPOSED:
            hud->dirty = hud->view;
            return 0;
        case SDL_WINDOWEVENT_LEAVE:
            event.kind = RMGUI_INPUT_KIND_POINTER_LEAVE;
            break;
        case SDL_WINDOWEVENT_FOCUS_GAINED:
            event.kind = RMGUI_INPUT_KIND_FOCUS_IN;
            break;
        case SDL_WINDOWEVENT_FOCUS_LOST:
            event.kind = RMGUI_INPUT_KIND_FOCUS_OUT;
            break;
        default: return 0;
        }
        break;
    case SDL_KEYDOWN:
        if (in->key.repeat) return 0;
        event.kind = RMGUI_INPUT_KIND_KEY;
        if (in->key.keysym.mod & KMOD_SHIFT)
            event.u.key.mods = RMGUI_INPUT_MOD_SHIFT;
        switch (in->key.keysym.sym) {
        case SDLK_TAB: event.u.key.key = RMGUI_INPUT_KEY_TAB; break;
        case SDLK_LEFT: event.u.key.key = RMGUI_INPUT_KEY_LEFT; break;
        case SDLK_RIGHT: event.u.key.key = RMGUI_INPUT_KEY_RIGHT; break;
        case SDLK_RETURN: event.u.key.key = RMGUI_INPUT_KEY_ENTER; break;
        case SDLK_SPACE: event.u.key.key = RMGUI_INPUT_KEY_SPACE; break;
        case SDLK_m:
        case SDLK_t:
            event.u.key.key = RMGUI_INPUT_KEY_CHAR;
            event.u.key.codepoint = (uint32_t)in->key.keysym.sym;
            break;
        default: return 0;
        }
        break;
    default: return 0;
    }
    return hud_input(hud, event);
}

static int present(SDL_Window *window, rmgui_fb_t *fb, hud_t *h,
                   rmgui_font_t *font)
{
    rmgui_rect_t r = h->dirty;
    if (r.w <= 0 || r.h <= 0) return 0;
    SDL_Surface *surface = SDL_GetWindowSurface(window);
    if (!surface) return -1;
    if (surface->w != h->view.w || surface->h != h->view.h) {
        if (hud_resize(h, surface->w, surface->h)) return -1;
        r = h->dirty;
    }
    if ((fb->width != surface->w || fb->height != surface->h) &&
        rmgui_fb_resize(fb, surface->w, surface->h)) return -1;
    if (hud_paint(h, fb, font, r) || SDL_LockSurface(surface)) return -1;
    const size_t src = ((size_t)r.y * fb->width + r.x) * 4;
    const size_t dst = (size_t)r.y * surface->pitch +
                       (size_t)r.x * surface->format->BytesPerPixel;
    int result = SDL_ConvertPixels(r.w, r.h, SDL_PIXELFORMAT_RGBA32,
        fb->pixels + src, fb->width * 4, surface->format->format,
        (unsigned char *)surface->pixels + dst, surface->pitch);
    SDL_UnlockSurface(surface);
    SDL_Rect rect = {r.x, r.y, r.w, r.h};
    if (result || SDL_UpdateWindowSurfaceRects(window, &rect, 1)) return -1;
    h->dirty = (rmgui_rect_t){0};
    return 0;
}

int hud_window(hud_t *h, rmgui_font_t *font)
{
    if (SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL video: %s\n", SDL_GetError());
        return -1;
    }
    SDL_Window *window = SDL_CreateWindow("RMGui — Loadout", SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED, HUD_WIDTH, HUD_HEIGHT, SDL_WINDOW_RESIZABLE);
    rmgui_fb_t fb = {0};
    int result = -1;
    if (!window) goto done;
    SDL_SetWindowMinimumSize(window, HUD_MIN_WIDTH, HUD_HEIGHT);
    SDL_SetWindowMaximumSize(window, HUD_MAX_WIDTH, HUD_MAX_HEIGHT);
    Uint32 last = SDL_GetTicks();
    for (;;) {
        if (present(window, &fb, h, font)) break;
        SDL_Event in;
        int hot = hud_running(h);
        int got = hot ? SDL_WaitEventTimeout(&in, 16) : SDL_WaitEvent(&in);
        if (!hot && !got) break;
        Uint32 now = SDL_GetTicks();
        if (hud_advance(h, now - last)) break;
        last = now;
        if (!got) continue;
        if (in.type == SDL_QUIT || (in.type == SDL_KEYDOWN &&
                                    in.key.keysym.sym == SDLK_ESCAPE)) {
            result = 0;
            break;
        }
        if (route(h, &in)) break;
    }
done:
    if (result) fprintf(stderr, "HUD window failed: %s\n", SDL_GetError());
    rmgui_fb_free(&fb);
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    return result;
}
