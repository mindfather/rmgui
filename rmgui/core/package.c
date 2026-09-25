/* uk_package.c — manifest transport and the package preference lifecycle
 * (#876).
 *
 * Responsibility: validate a host-evaluated rmgui_package_manifest_t (window kinds,
 * geometry ranges, snap lists), stage it transactionally into the kernel's
 * package/window-kind registries, and own the disable/fault/enable state
 * machine — immediate admission stop on disable, validated atomic
 * replacement on enable, fail-stop revocation on fault.
 *
 * State/authority owner: none at file scope. All registry state lives in
 * the caller's rmgui_layout_t; the enabled queries over it stayed in
 * uk_kernel.c (the ratified re-draw).
 *
 * Dependencies: libc only, the package vocabulary in uk_kernel.h, the
 * node-dirty helpers of uk_node.c through uk_kernel_internal.h.
 *
 * Boundary: library-side (rmgui). The Luau evaluation that produces a
 * manifest is the host's job (uk_runtime); this unit only checks and
 * publishes copied values.
 *
 * Provenance: bodies moved byte-verbatim from client/src/uk_kernel.c
 * (#876).
 */

#include "layout_internal.h"

#include <string.h>

static int copy_id(char dst[RMGUI_PACKAGE_ID_CAP], const char *src) {
    size_t n;
    if (!src) return -1;
    n = strlen(src);
    if (n == 0 || n >= RMGUI_PACKAGE_ID_CAP) return -1;
    memcpy(dst, src, n + 1);
    return 0;
}

static int size_steps_ok(const int *steps, size_t count, int minimum, int maximum)
{
    int previous = minimum - 1;
    if (count > RMGUI_PACKAGE_SIZE_STEP_CAP) return 0;
    for (size_t i = 0; i < count; ++i) {
        if (steps[i] < minimum || steps[i] > maximum ||
            steps[i] <= previous) return 0;
        previous = steps[i];
    }
    return count == 0 || previous == maximum;
}

static int manifest_ok(const rmgui_package_manifest_t *m) {
    size_t i, j;
    if (!m || !m->package_id || !m->version || m->api_major != 1 ||
        m->window_kind_count > RMGUI_PACKAGE_MAX_KINDS ||
        m->window_constraint_count > RMGUI_PACKAGE_MAX_KINDS) return 0;
    if (strlen(m->package_id) == 0 || strlen(m->package_id) >= RMGUI_PACKAGE_ID_CAP ||
        strlen(m->version) == 0) return 0;
    for (i = 0; i < m->window_kind_count; ++i) {
        if (!m->window_kinds[i] || strlen(m->window_kinds[i]) == 0 ||
            strlen(m->window_kinds[i]) >= RMGUI_PACKAGE_ID_CAP) return 0;
        for (j = 0; j < i; ++j)
            if (strcmp(m->window_kinds[i], m->window_kinds[j]) == 0) return 0;
    }
    for (i = 0; i < m->window_constraint_count; ++i) {
        const rmgui_package_manifest_window_t *c = &m->window_constraints[i];
        int present;
        if (!c->kind_id) return 0;
        for (j = 0; j < m->window_kind_count; ++j)
            if (strcmp(c->kind_id, m->window_kinds[j]) == 0) break;
        if (j == m->window_kind_count) return 0;
        for (j = 0; j < i; ++j)
            if (strcmp(c->kind_id, m->window_constraints[j].kind_id) == 0)
                return 0;
        present = c->default_w != 0 || c->default_h != 0 || c->min_w != 0 ||
                  c->min_h != 0 || c->max_w != 0 || c->max_h != 0;
        if (!present) continue;
        if (c->default_w <= 0 || c->default_h <= 0 || c->min_w <= 0 ||
            c->min_h <= 0 || c->max_w <= 0 || c->max_h <= 0) return 0;
        if (c->min_w > c->default_w || c->default_w > c->max_w) return 0;
        if (c->min_h > c->default_h || c->default_h > c->max_h) return 0;
        if (!size_steps_ok(c->width_snaps, c->width_snap_count,
                           c->min_w, c->max_w) ||
            !size_steps_ok(c->height_snaps, c->height_snap_count,
                           c->min_h, c->max_h)) return 0;
    }
    return 1;
}

int rmgui_package_load(rmgui_layout_t *k, const rmgui_package_manifest_t *m, size_t *slot_out) {
    size_t slot, i, ci, base;
    rmgui_package_t staged;
    if (!k || !manifest_ok(m) || k->kind_count + m->window_kind_count > RMGUI_PACKAGE_MAX_KINDS)
        return -1;
    for (slot = 0; slot < RMGUI_PACKAGE_MAX; ++slot)
        if (k->packages[slot].state == RMGUI_PACKAGE_STATE_EMPTY) break;
    if (slot == RMGUI_PACKAGE_MAX) return -1;
    memset(&staged, 0, sizeof(staged));
    if (copy_id(staged.id, m->package_id) != 0) return -1;
    staged.generation = k->next_generation;
    staged.state = RMGUI_PACKAGE_STATE_STAGED;
    staged.limit = rmgui_package_low_quota();
    base = k->kind_count;
    for (i = 0; i < m->window_kind_count; ++i) {
        rmgui_package_window_kind_t *kind = &k->kinds[base + i];
        if (copy_id(kind->id, m->window_kinds[i]) != 0) return -1;
        kind->package_slot = (uint16_t)slot;
        kind->generation = staged.generation;
        for (ci = 0; ci < m->window_constraint_count; ++ci) {
            const rmgui_package_manifest_window_t *c = &m->window_constraints[ci];
            if (strcmp(c->kind_id, m->window_kinds[i]) == 0) {
                kind->default_w = c->default_w; kind->default_h = c->default_h;
                kind->min_w = c->min_w; kind->min_h = c->min_h;
                kind->max_w = c->max_w; kind->max_h = c->max_h;
                kind->width_snap_count = c->width_snap_count;
                kind->height_snap_count = c->height_snap_count;
                memcpy(kind->width_snaps, c->width_snaps,
                       c->width_snap_count * sizeof kind->width_snaps[0]);
                memcpy(kind->height_snaps, c->height_snaps,
                       c->height_snap_count * sizeof kind->height_snaps[0]);
                break;
            }
        }
    }
    k->packages[slot] = staged;
    k->kind_count += m->window_kind_count;
    k->next_generation++;
    k->packages[slot].state = RMGUI_PACKAGE_STATE_ACTIVE;
    if (slot_out) *slot_out = slot;
    return 0;
}

int rmgui_package_reload(rmgui_layout_t *k, size_t old_slot,
                      const rmgui_package_manifest_t *m, size_t *new_slot) {
    size_t staged_slot, i;
    if (!k || old_slot >= RMGUI_PACKAGE_MAX ||
        k->packages[old_slot].state == RMGUI_PACKAGE_STATE_EMPTY) return -1;
    if (rmgui_package_load(k, m, &staged_slot) != 0) return -1;
    /* Atomic publish is complete above; old generation drains existing windows. */
    for (i = 0; i < k->window_count; ++i)
        if (k->windows[i].provider_generation == k->packages[old_slot].generation)
            k->windows[i].recovery = 0;
    if (new_slot) *new_slot = staged_slot;
    return 0;
}

static void package_revoke_owner(rmgui_layout_t *k, size_t slot)
{
    rmgui_package_t *package = &k->packages[slot];
    void *owner = package->runtime_owner;
    void (*stop)(void *) = package->runtime_stop;
    package->runtime_owner = NULL;
    package->runtime_stop = NULL;
    for (size_t i = 0; i < k->node_count; ++i) {
        rmgui_layout_node_t *node = &k->nodes[i];
        if (node->owner != slot + 1)
            continue;
        node->hidden = 1;
        node->focusable = 0;
        node->text = NULL;
        if (k->focus_node == i + 1)
            k->focus_node = 0;
        if (node->scroll && node->scroll <= k->scroll_count)
            k->scrolls[node->scroll - 1].drag_y = 0;
        if (i < k->layout_snapshot.node_count)
            k->layout_snapshot.nodes[i].visible = 0;
    }
    if (stop)
        stop(owner);
}

int rmgui_package_unload(rmgui_layout_t *k, size_t slot) {
    size_t i;
    uint64_t generation;
    if (!k || slot >= RMGUI_PACKAGE_MAX || k->packages[slot].state == RMGUI_PACKAGE_STATE_EMPTY)
        return -1;
    generation = k->packages[slot].generation;
    for (i = 0; i < k->window_count; ++i)
        if (k->windows[i].provider_generation == generation && k->windows[i].open)
            return -1;
    for (i = 0; i < k->kind_count; ) {
        if (k->kinds[i].generation == generation) {
            memmove(&k->kinds[i], &k->kinds[i + 1],
                    (k->kind_count - i - 1) * sizeof(k->kinds[0]));
            k->kind_count--;
        } else i++;
    }
    package_revoke_owner(k, slot);
    memset(&k->packages[slot], 0, sizeof(k->packages[slot]));
    return 0;
}

static int package_enable_manifest(const rmgui_layout_t *k, size_t slot,
                                   const rmgui_package_manifest_t *m,
                                   rmgui_package_t *package,
                                   rmgui_package_window_kind_t kinds[RMGUI_PACKAGE_MAX_KINDS])
{
    size_t i, ci;
    if (!manifest_ok(m) || strcmp(k->packages[slot].id, m->package_id) != 0)
        return -1;
    memset(package, 0, sizeof *package);
    if (copy_id(package->id, m->package_id) != 0)
        return -1;
    package->generation = k->next_generation;
    package->state = RMGUI_PACKAGE_STATE_STAGED;
    package->limit = rmgui_package_low_quota();
    memset(kinds, 0, sizeof(*kinds) * RMGUI_PACKAGE_MAX_KINDS);
    for (i = 0; i < m->window_kind_count; ++i) {
        if (copy_id(kinds[i].id, m->window_kinds[i]) != 0)
            return -1;
        kinds[i].package_slot = (uint16_t)slot;
        kinds[i].generation = package->generation;
        for (ci = 0; ci < m->window_constraint_count; ++ci) {
            const rmgui_package_manifest_window_t *c = &m->window_constraints[ci];
            if (strcmp(c->kind_id, m->window_kinds[i]) == 0) {
                kinds[i].default_w = c->default_w;
                kinds[i].default_h = c->default_h;
                kinds[i].min_w = c->min_w;
                kinds[i].min_h = c->min_h;
                kinds[i].max_w = c->max_w;
                kinds[i].max_h = c->max_h;
                kinds[i].width_snap_count = c->width_snap_count;
                kinds[i].height_snap_count = c->height_snap_count;
                memcpy(kinds[i].width_snaps, c->width_snaps,
                       c->width_snap_count * sizeof kinds[i].width_snaps[0]);
                memcpy(kinds[i].height_snaps, c->height_snaps,
                       c->height_snap_count * sizeof kinds[i].height_snaps[0]);
                break;
            }
        }
    }
    return 0;
}

int rmgui_package_disable(rmgui_layout_t *k, size_t slot)

{
    size_t i;
    uint64_t generation;
    uint64_t closed = 0;
    rmgui_package_t *package;
    if (!k || slot >= RMGUI_PACKAGE_MAX)
        return -1;
    package = &k->packages[slot];
    if (package->state == RMGUI_PACKAGE_STATE_DISABLED)
        return 0;
    if (package->state == RMGUI_PACKAGE_STATE_EMPTY ||
        package->state == RMGUI_PACKAGE_STATE_STAGED)
        return -1;
    generation = package->generation;
    for (i = 0; i < k->window_count; ++i) {
        rmgui_package_window_t *window = &k->windows[i];
        if (window->provider_generation != generation || !window->open)
            continue;
        window->open = 0;
        window->recovery = 1;
        closed++;
    }
    package->used.windows =
        package->used.windows >= closed ? package->used.windows - closed : 0;
    package->state = RMGUI_PACKAGE_STATE_DISABLED;
    package_revoke_owner(k, slot);
    return 0;
}
int rmgui_package_fault(rmgui_layout_t *k, size_t slot)
{
    if (rmgui_package_disable(k, slot) != 0)
        return -1;
    k->packages[slot].state = RMGUI_PACKAGE_STATE_KILLED;
    k->recovery_shell_operable = 1;
    return 0;
}

int rmgui_package_enable(rmgui_layout_t *k, size_t slot,
                      const rmgui_package_manifest_t *replacement)
{
    rmgui_package_t staged;
    rmgui_package_window_kind_t staged_kinds[RMGUI_PACKAGE_MAX_KINDS];
    uint64_t old_generation;
    size_t i, old_kind_count = 0;
    if (!k || slot >= RMGUI_PACKAGE_MAX ||
        k->packages[slot].state != RMGUI_PACKAGE_STATE_DISABLED)
        return -1;
    old_generation = k->packages[slot].generation;
    for (i = 0; i < k->kind_count; ++i)
        if (k->kinds[i].generation == old_generation)
            old_kind_count++;
    if (!replacement ||
        k->kind_count - old_kind_count + replacement->window_kind_count >
            RMGUI_PACKAGE_MAX_KINDS ||
        package_enable_manifest(k, slot, replacement, &staged,
                                staged_kinds) != 0)
        return -1;

    /* Everything that can fail was staged above. Remove the disabled
     * generation, publish the staged kinds, then activate as one mutation. */
    for (i = 0; i < k->kind_count; ) {
        if (k->kinds[i].generation == old_generation) {
            memmove(&k->kinds[i], &k->kinds[i + 1],
                    (k->kind_count - i - 1) * sizeof k->kinds[0]);
            k->kind_count--;
        } else {
            i++;
        }
    }
    memcpy(&k->kinds[k->kind_count], staged_kinds,
           replacement->window_kind_count * sizeof staged_kinds[0]);
    k->kind_count += replacement->window_kind_count;
    k->packages[slot] = staged;
    k->packages[slot].state = RMGUI_PACKAGE_STATE_ACTIVE;
    k->next_generation++;
    return 0;
}

rmgui_package_quota_t rmgui_package_low_quota(void) {
    rmgui_package_quota_t q = {100000, 2u * 1024u * 1024u, 512, 64u * 1024u, 8};
    return q;
}


int rmgui_package_is_enabled(const rmgui_layout_t *k, size_t slot)
{
    rmgui_package_state_t state;
    if (!k || slot >= RMGUI_PACKAGE_MAX)
        return 0;
    state = k->packages[slot].state;
    return state == RMGUI_PACKAGE_STATE_ACTIVE || state == RMGUI_PACKAGE_STATE_DEMOTED;
}

int rmgui_package_window_kind_is_enabled(const rmgui_layout_t *k, const char *kind_id)
{
    size_t i;
    if (!k || !kind_id)
        return 0;
    for (i = 0; i < k->kind_count; ++i)
        if (strcmp(k->kinds[i].id, kind_id) == 0 &&
            rmgui_package_is_enabled(k, k->kinds[i].package_slot))
            return 1;
    return 0;
}

static int add_over(uint64_t a, uint64_t b, uint64_t limit, uint64_t *out) {
    if (b > limit || a > limit - b) return 1;
    *out = a + b; return 0;
}

int rmgui_package_charge(rmgui_layout_t *k, size_t slot, rmgui_package_quota_t d) {
    rmgui_package_t *p; rmgui_package_quota_t n;
    if (!k || slot >= RMGUI_PACKAGE_MAX) return -1;
    p = &k->packages[slot];
    if (p->state != RMGUI_PACKAGE_STATE_ACTIVE && p->state != RMGUI_PACKAGE_STATE_DEMOTED) return -1;
    if (add_over(p->used.instructions, d.instructions, p->limit.instructions, &n.instructions) ||
        add_over(p->used.memory_bytes, d.memory_bytes, p->limit.memory_bytes, &n.memory_bytes) ||
        add_over(p->used.nodes, d.nodes, p->limit.nodes, &n.nodes) ||
        add_over(p->used.windows, d.windows, p->limit.windows, &n.windows)) {
        (void)rmgui_package_fault(k, slot);
        return -1;
    }
    p->used = n; return 0;
}

int rmgui_package_frame_begin(rmgui_layout_t *k, size_t slot) {
    rmgui_package_t *p;
    if (!k || slot >= RMGUI_PACKAGE_MAX) return -1;
    p = &k->packages[slot];
    if (p->state != RMGUI_PACKAGE_STATE_ACTIVE && p->state != RMGUI_PACKAGE_STATE_DEMOTED)
        return -1;
    p->used.instructions = 0;
    return 0;
}


int rmgui_package_window_create(rmgui_layout_t *k, const char *kind_id, rmgui_package_window_t **out) {
    size_t i, window_slot;
    rmgui_package_quota_t d = {0,0,0,0,1};
    rmgui_package_window_t *w;
    if (!k || !kind_id) return -1;
    for (i = 0; i < k->kind_count; ++i)
        if (strcmp(k->kinds[i].id, kind_id) == 0 &&
            k->packages[k->kinds[i].package_slot].state == RMGUI_PACKAGE_STATE_ACTIVE)
            break;
    if (i == k->kind_count) return -1;
    for (window_slot = 0; window_slot < k->window_count; ++window_slot)
        if (!k->windows[window_slot].open)
            break;
    if (window_slot == k->window_count &&
        k->window_count == RMGUI_PACKAGE_MAX_WINDOWS)
        return -1;
    if (rmgui_package_charge(k, k->kinds[i].package_slot, d) != 0) return -1;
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

int rmgui_package_window_close(rmgui_layout_t *k, rmgui_package_window_t *window) {
    size_t i;
    rmgui_package_t *provider = NULL;
    if (!k || !window) return -1;
    for (i = 0; i < k->window_count; ++i)
        if (&k->windows[i] == window)
            break;
    if (i == k->window_count || !window->open) return -1;
    for (i = 0; i < RMGUI_PACKAGE_MAX; ++i)
        if (k->packages[i].state != RMGUI_PACKAGE_STATE_EMPTY &&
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
