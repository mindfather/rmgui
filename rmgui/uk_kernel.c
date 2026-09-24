/* uk_kernel.c — the kernel object authority of the retained-mode family
 * (#876): initialization, LOW-profile quota accounting, frame boundaries,
 * window creation and closure, and the package/window-kind enabled queries
 * that consult kernel-object state.
 *
 * State/authority owner: none at file scope. Every quatum lives inside the
 * caller's uk_kernel_t and is mutated only through the public API. The
 * family's single-BSS owners — mutation scratch (uk_node_mutation.c),
 * arrange rollback (uk_arrange.c) and the #763 stack-sample hook
 * (uk_measure.c) — are deliberately not here.
 *
 * Dependencies: libc only, plus the family seam (uk_kernel_internal.h).
 * No host callbacks, no rendering, no allocation.
 *
 * Boundary: library-side (rmgui), libc-only — the link property the rmgui
 * boundary gate asserts. Manifest transport and the package preference
 * lifecycle live in uk_package.c; this unit keeps the kernel-object
 * queries over their published results.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876). The uk_package_is_enabled/uk_window_kind_is_enabled absorption
 * is the ratified responsibility re-draw, not a rewrite; this unit's small
 * size is that decision's intended consequence (#763 keeps the hook in
 * measure), not a floor to pad.
 */

#include "uk_kernel_internal.h"

#include <string.h>

uk_quota_t uk_low_quota(void) {
    uk_quota_t q = {100000, 2u * 1024u * 1024u, 512, 64u * 1024u, 8};
    return q;
}

void uk_kernel_init(uk_kernel_t *k) {
    memset(k, 0, sizeof(*k));
    k->next_generation = 1;
    k->next_window_id = 1;
    k->recovery_shell_operable = 1;
}

void uk_kernel_set_text_measure(uk_kernel_t *k, uk_measure_text_fn callback,
                                void *ud) {
    if (!k) return;
    k->measure_text = callback;
    k->measure_text_ud = ud;
}

void uk_kernel_set_text_prefix_measure(
    uk_kernel_t *k, uk_measure_text_prefix_fn callback) {
    if (!k) return;
    k->measure_text_prefix = callback;
}

int uk_package_is_enabled(const uk_kernel_t *k, size_t slot)
{
    uk_package_state_t state;
    if (!k || slot >= UK_MAX_PACKAGES)
        return 0;
    state = k->packages[slot].state;
    return state == UK_PACKAGE_ACTIVE || state == UK_PACKAGE_DEMOTED;
}

int uk_window_kind_is_enabled(const uk_kernel_t *k, const char *kind_id)
{
    size_t i;
    if (!k || !kind_id)
        return 0;
    for (i = 0; i < k->kind_count; ++i)
        if (strcmp(k->kinds[i].id, kind_id) == 0 &&
            uk_package_is_enabled(k, k->kinds[i].package_slot))
            return 1;
    return 0;
}

static int add_over(uint64_t a, uint64_t b, uint64_t limit, uint64_t *out) {
    if (b > limit || a > limit - b) return 1;
    *out = a + b; return 0;
}

int uk_charge(uk_kernel_t *k, size_t slot, uk_quota_t d) {
    uk_package_t *p; uk_quota_t n;
    if (!k || slot >= UK_MAX_PACKAGES) return -1;
    p = &k->packages[slot];
    if (p->state != UK_PACKAGE_ACTIVE && p->state != UK_PACKAGE_DEMOTED) return -1;
    if (add_over(p->used.instructions, d.instructions, p->limit.instructions, &n.instructions) ||
        add_over(p->used.memory_bytes, d.memory_bytes, p->limit.memory_bytes, &n.memory_bytes) ||
        add_over(p->used.nodes, d.nodes, p->limit.nodes, &n.nodes) ||
        add_over(p->used.windows, d.windows, p->limit.windows, &n.windows)) {
        (void)uk_package_fault(k, slot);
        return -1;
    }
    p->used = n; return 0;
}

int uk_frame_begin(uk_kernel_t *k, size_t slot) {
    uk_package_t *p;
    if (!k || slot >= UK_MAX_PACKAGES) return -1;
    p = &k->packages[slot];
    if (p->state != UK_PACKAGE_ACTIVE && p->state != UK_PACKAGE_DEMOTED)
        return -1;
    p->used.instructions = 0;
    return 0;
}


int uk_window_create(uk_kernel_t *k, const char *kind_id, uk_window_t **out) {
    size_t i, window_slot;
    uk_quota_t d = {0,0,0,0,1};
    uk_window_t *w;
    if (!k || !kind_id) return -1;
    for (i = 0; i < k->kind_count; ++i)
        if (strcmp(k->kinds[i].id, kind_id) == 0 &&
            k->packages[k->kinds[i].package_slot].state == UK_PACKAGE_ACTIVE)
            break;
    if (i == k->kind_count) return -1;
    for (window_slot = 0; window_slot < k->window_count; ++window_slot)
        if (!k->windows[window_slot].open)
            break;
    if (window_slot == k->window_count &&
        k->window_count == UK_MAX_WINDOWS)
        return -1;
    if (uk_charge(k, k->kinds[i].package_slot, d) != 0) return -1;
    if (window_slot == k->window_count)
        k->window_count++;
    w = &k->windows[window_slot];
    memset(w, 0, sizeof(*w));
    w->id = k->next_window_id++; w->kind_slot = (uint16_t)i;
    w->provider_generation = k->kinds[i].generation; w->open = 1;
    w->x = 0; w->y = 0;
    w->w = k->kinds[i].default_w; w->h = k->kinds[i].default_h;
    if (out) *out = w;
    return 0;
}

int uk_window_close(uk_kernel_t *k, uk_window_t *window) {
    size_t i;
    uk_package_t *provider = NULL;
    if (!k || !window) return -1;
    for (i = 0; i < k->window_count; ++i)
        if (&k->windows[i] == window)
            break;
    if (i == k->window_count || !window->open) return -1;
    for (i = 0; i < UK_MAX_PACKAGES; ++i)
        if (k->packages[i].state != UK_PACKAGE_EMPTY &&
            k->packages[i].generation == window->provider_generation) {
            provider = &k->packages[i];
            break;
        }
    if (!provider || provider->used.windows == 0) return -1;
    provider->used.windows--;
    window->open = 0;
    window->recovery = 0;
    return 0;
}
