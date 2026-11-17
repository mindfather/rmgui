/* UAX #9 / Unicode 17.0.0. Hand vectors plus exhaustive short class strings.
 * The reference below uses materialized index sequences, snapshots and backward
 * context searches, independently of the production linked-list/state passes.
 * Test-only fixed arrays bound the enumeration, not the library API. */
#include <rmgui/bidi.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { L, R, AL, EN, ES, ET, AN, CS, NSM, BN, B, S, WS, ON,
       LRE, LRO, RLE, RLO, PDF, LRI, RLI, FSI, PDI };
static const uint32_t representative[] = {
    'a', 0x5d0, 0x627, '1', '+', '$', 0x661, ',', 0x300, 0xad,
    0x2029, '\t', ' ', '!', 0x202a, 0x202d, 0x202b, 0x202e, 0x202c,
    0x2066, 0x2067, 0x2068, 0x2069
};
static uint32_t hash = 2166136261u;
static void digest(unsigned value)
{
    unsigned i;
    for (i = 0; i < 4; ++i) { hash ^= value & 255u; hash *= 16777619u; value >>= 8; }
}
static int isolate(int t) { return t >= LRI && t <= FSI; }
static int removed(int t) { return t == BN || (t >= LRE && t <= PDF); }
static int neutral(int t) { return t == B || t == S || t == WS || t == ON || t >= LRI; }
static int direction(int level) { return level % 2 ? R : L; }
static int strong(int t) { return t == EN || t == AN ? R : t; }
static int matching(const int *input, int n, int at)
{
    int depth = 1, j;
    for (j = at + 1; j < n; ++j) {
        if (isolate(input[j])) ++depth;
        if (input[j] == PDI && --depth == 0) return j;
        /* --depth is evaluated only for PDI by short circuit. */
    }
    return n;
}
static int first(const int *input, int n, int at)
{
    int j;
    for (j = at; j < n; ++j) {
        if (input[j] == L) return 0;
        if (input[j] == R || input[j] == AL) return 1;
        if (isolate(input[j])) j = matching(input, n, j);
    }
    return 0;
}

static void reference_sequence(int *t, const int *explicit_level,
                                const int *seq, int len, int sos, int eos,
                                uint8_t *out)
{
    int a[8] = {0}, old[8], i, j, before, after;
    for (i = 0; i < len; ++i) a[i] = t[seq[i]];
    for (i = 0; i < len; ++i) {
        if (a[i] == NSM) {
            before = i ? a[i - 1] : sos;
            a[i] = isolate(before) || before == PDI ? ON : before;
        }
    }
    memcpy(old, a, sizeof(a));
    for (i = 0; i < len; ++i) if (old[i] == EN) {
        before = sos;
        for (j = i - 1; j >= 0; --j)
            if (old[j] == L || old[j] == R || old[j] == AL) { before = old[j]; break; }
        if (before == AL) a[i] = AN;
    }
    for (i = 0; i < len; ++i) if (a[i] == AL) a[i] = R;
    memcpy(old, a, sizeof(a));
    for (i = 0; i < len; ++i) {
        before = i ? old[i - 1] : sos;
        after = i + 1 < len ? old[i + 1] : eos;
        if ((old[i] == ES && before == EN && after == EN) ||
            (old[i] == CS && before == after && (before == EN || before == AN)))
            a[i] = before;
    }
    memcpy(old, a, sizeof(a));
    for (i = 0; i < len; ++i) if (old[i] == ET) {
        before = sos; after = eos;
        for (j = i - 1; j >= 0; --j) if (old[j] != ET) { before = old[j]; break; }
        for (j = i + 1; j < len; ++j) if (old[j] != ET) { after = old[j]; break; }
        if (before == EN || after == EN) a[i] = EN;
    }
    for (i = 0; i < len; ++i) if (a[i] == ES || a[i] == ET || a[i] == CS) a[i] = ON;
    memcpy(old, a, sizeof(a));
    for (i = 0; i < len; ++i) if (old[i] == EN) {
        before = sos;
        for (j = i - 1; j >= 0; --j)
            if (old[j] == L || old[j] == R) { before = old[j]; break; }
        if (before == L) a[i] = L;
    }
    memcpy(old, a, sizeof(a));
    for (i = 0; i < len; ++i) if (neutral(old[i])) {
        before = sos; after = eos;
        for (j = i - 1; j >= 0; --j) if (!neutral(old[j])) { before = strong(old[j]); break; }
        for (j = i + 1; j < len; ++j) if (!neutral(old[j])) { after = strong(old[j]); break; }
        a[i] = before == after ? before : direction(explicit_level[seq[i]]);
    }
    for (i = 0; i < len; ++i) {
        int e = explicit_level[seq[i]], resolved = e;
        if (e % 2) { if (a[i] != R) ++resolved; }
        else { if (a[i] == R) ++resolved; else if (a[i] == EN || a[i] == AN) resolved += 2; }
        out[seq[i]] = (uint8_t)resolved;
    }
}

static int reference(const int *input, int n, int paragraph, uint8_t *out)
{
    int t[8], e[8], active[8], used[8] = {0}, total = 0;
    int st_level[127], st_override[127], st_isolate[127], top = 0;
    int i, j, base = paragraph < 0 ? first(input, n, 0) : paragraph;
    int overflow_isolates = 0, overflow_embeddings = 0, valid = 0;
    st_level[0] = base; st_override[0] = ON; st_isolate[0] = 0;
    for (i = 0; i < n; ++i) {
        int c = input[i];
        t[i] = c; e[i] = st_level[top];
        if (isolate(c) || (c >= LRE && c <= RLO)) {
            int iso = isolate(c), right = c == RLE || c == RLO || c == RLI;
            int next;
            if (c == FSI) right = first(input, matching(input, n, i), i + 1);
            next = st_level[top] + 1;
            while (next % 2 != right) ++next;
            if (iso && st_override[top] != ON) t[i] = st_override[top];
            if (next <= 125 && !overflow_isolates && !overflow_embeddings) {
                ++top; st_level[top] = next; st_isolate[top] = iso;
                st_override[top] = c == LRO ? L : c == RLO ? R : ON;
                valid += iso;
            } else if (iso) ++overflow_isolates;
            else if (!overflow_isolates) ++overflow_embeddings;
        } else if (c == PDI) {
            if (overflow_isolates) --overflow_isolates;
            else if (valid) {
                overflow_embeddings = 0;
                while (!st_isolate[top]) --top;
                --top; --valid;
            }
            e[i] = st_level[top];
            if (st_override[top] != ON) t[i] = st_override[top];
        } else if (c == PDF) {
            if (!overflow_isolates) {
                if (overflow_embeddings) --overflow_embeddings;
                else if (top && !st_isolate[top]) --top;
            }
        } else if (c == B) e[i] = base;
        else if (c != BN && st_override[top] != ON) t[i] = st_override[top];
        if (!removed(c)) active[total++] = i;
    }
    /* Walk each as-yet-unclaimed level run, jumping from a terminal isolate
     * to the level run beginning at its matching PDI. */
    for (i = 0; i < total; ++i) if (!used[i]) {
        int seq[8], len = 0, cursor = i, before, after, sos, eos;
        for (;;) {
            int tail;
            do {
                used[cursor] = 1;
                seq[len++] = active[cursor++];
            } while (cursor < total && e[active[cursor]] == e[seq[len - 1]]);
            tail = seq[len - 1];
            if (!isolate(input[tail])) break;
            j = matching(input, n, tail);
            if (j == n) break;
            for (cursor = 0; cursor < total && active[cursor] != j; ++cursor) {}
            if (cursor == total || used[cursor]) break;
        }
        before = i ? e[active[i - 1]] : base;
        sos = direction(before > e[seq[0]] ? before : e[seq[0]]);
        j = seq[len - 1];
        after = base;
        if (!isolate(input[j])) {
            int k;
            for (k = j + 1; k < n; ++k) if (!removed(input[k])) { after = e[k]; break; }
        }
        eos = direction(after > e[j] ? after : e[j]);
        reference_sequence(t, e, seq, len, sos, eos, out);
    }
    for (i = 0; i < n; ++i) if (removed(input[i])) out[i] = i ? out[i - 1] : (uint8_t)base;
    return base;
}

static void compare_classes(const int *classes, int n)
{
    uint32_t cp[8];
    rmgui_bidi_work_t work[8];
    uint8_t actual[8], expected[8], base;
    int mode, i;
    for (i = 0; i < n; ++i) {
        if (classes[i] == B && i + 1 != n) return;
        cp[i] = representative[classes[i]];
    }
    for (mode = -1; mode <= 1; ++mode) {
        int want_base = reference(classes, n, mode, expected);
        rmgui_bidi_paragraph_t p = mode < 0 ? RMGUI_BIDI_AUTO : mode ? RMGUI_BIDI_RTL : RMGUI_BIDI_LTR;
        assert(rmgui_bidi_resolve(cp, (size_t)n, p, work, 8, actual, 8, &base) == 0);
        assert(base == want_base);
        for (i = 0; i < n; ++i) {
            if (actual[i] != expected[i]) {
                int k;
                fprintf(stderr, "bidi mismatch mode=%d position=%d got=%u want=%u classes:", mode, i, actual[i], expected[i]);
                for (k = 0; k < n; ++k) fprintf(stderr, " %d", classes[k]);
                fputc('\n', stderr);
                assert(actual[i] == expected[i]);
            }
            digest(actual[i]);
        }
        digest(base);
    }
}

static void exhaustive(void)
{
    int classes[8], n;
    /* All 23 types to length 3 includes embeddings, overrides, isolates,
     * unmatched controls and X9 adjacency. Weak/neutral types to length 4
     * exercise the full two-sided W/N contexts. */
    for (n = 0; n <= 4; ++n) {
        unsigned total = 1, v, alphabet = n == 4 ? 14u : 23u;
        int i;
        for (i = 0; i < n; ++i) total *= alphabet;
        for (v = 0; v < total; ++v) {
            unsigned value = v;
            for (i = 0; i < n; ++i) { classes[i] = (int)(value % alphabet); value /= alphabet; }
            compare_classes(classes, n);
        }
    }
    {
        const int a[] = {R, LRI, AL, RLI, L, PDI, PDI, EN};
        const int b[] = {L, RLO, FSI, R, PDI, NSM, PDF, EN};
        const int c[] = {RLI, LRE, EN, PDF, PDI, AN, NSM, ON};
        compare_classes(a, 8); compare_classes(b, 8); compare_classes(c, 8);
    }
}

static void vector(const uint32_t *cp, size_t n, rmgui_bidi_paragraph_t p,
                    unsigned expected_base, const uint8_t *expected,
                    const size_t *visual_expected)
{
    rmgui_bidi_work_t w[512];
    uint8_t levels[512], base;
    size_t visual[512], i;
    assert(n <= 512);
    assert(rmgui_bidi_resolve(cp, n, p, w, 512, levels, 512, &base) == 0);
    assert(base == expected_base);
    for (i = 0; i < n; ++i) {
        if (expected) assert(levels[i] == expected[i]);
        assert(levels[i] <= 126);
        digest(levels[i]);
    }
    assert(rmgui_bidi_reorder(w, levels, n, base, visual, 512) == 0);
    for (i = 0; i < n; ++i) {
        if (visual_expected) assert(visual[i] == visual_expected[i]);
        digest((unsigned)visual[i]);
    }
}

static void normative_limits(void)
{
    uint32_t cp[262];
    rmgui_bidi_work_t w[262];
    uint8_t levels[262], base;
    size_t i;
    int kind;
    for (kind = 0; kind < 2; ++kind) {
        for (i = 0; i < 130; ++i) cp[i] = kind ? 0x2067 : 0x202b;
        cp[130] = 'a';
        for (i = 131; i < 261; ++i) cp[i] = kind ? 0x2069 : 0x202c;
        cp[261] = 'b';
        assert(rmgui_bidi_resolve(cp, 262, RMGUI_BIDI_LTR, w, 262,
                                  levels, 262, &base) == 0);
        assert(levels[130] == 126 && levels[261] == 0);
        digest(levels[130]); digest(levels[261]);
    }
    cp[0] = 0x5d0; cp[1] = '('; cp[2] = 0x5d1; cp[3] = ')'; cp[4] = 'a';
    for (i = 5; i < 69; ++i) cp[i] = '(';
    assert(rmgui_bidi_resolve(cp, 68, RMGUI_BIDI_LTR, w, 262,
                              levels, 262, &base) == 0);
    assert(levels[3] == 1); /* 63 pending brackets: earlier pair survives. */
    assert(rmgui_bidi_resolve(cp, 69, RMGUI_BIDI_LTR, w, 262,
                              levels, 262, &base) == 0);
    assert(levels[3] == 0); /* 64 pending brackets: BD16 discards every pair. */
    digest(levels[3]);
}

static void hand_cases(void)
{
    /* BidiTest-style classes and BidiCharacterTest-style brackets. */
    { const uint32_t cp[] = {'a', ' ', 0x5d0, 0x5d1, ' ', '1', '2'};
      const uint8_t levels[] = {0,0,1,1,1,2,2};
      const size_t order[] = {0,1,5,6,4,3,2};
      vector(cp, 7, RMGUI_BIDI_AUTO, 0, levels, order); }
    { const uint32_t cp[] = {0x627, '1', ',', '2', '$'};
      const uint8_t levels[] = {1,2,2,2,1};
      const size_t order[] = {4,1,2,3,0};
      vector(cp, 5, RMGUI_BIDI_AUTO, 1, levels, order); }
    { const uint32_t cp[] = {0x5d0, '(', 'a', ')'};
      const uint8_t levels[] = {1,1,2,1};
      const size_t order[] = {3,2,1,0};
      vector(cp, 4, RMGUI_BIDI_AUTO, 1, levels, order); }
    { const uint32_t cp[] = {'a', '(', 0x5d0, ')'};
      const uint8_t levels[] = {0,0,1,0};
      vector(cp, 4, RMGUI_BIDI_AUTO, 0, levels, NULL); }
    { const uint32_t cp[] = {0x5d0, '(', 0x5d1, ')', 0x300};
      const uint8_t levels[] = {1,1,1,1,1};
      vector(cp, 5, RMGUI_BIDI_LTR, 0, levels, NULL); }
    { const uint32_t cp[] = {0x5d0, '(', 0x2329, 'a', 0x3009, ')'};
      const uint8_t levels[] = {1,1,1,2,1,1};
      vector(cp, 6, RMGUI_BIDI_RTL, 1, levels, NULL); }
    { const uint32_t cp[] = {0x2068, 0x5d0, 0x2069, 'a'};
      const uint8_t levels[] = {0,1,0,0};
      vector(cp, 4, RMGUI_BIDI_AUTO, 0, levels, NULL); }
    { const uint32_t cp[] = {0x202e, 'a', '1', 0x202c, 'b'};
      const uint8_t levels[] = {0,1,1,1,0};
      vector(cp, 5, RMGUI_BIDI_LTR, 0, levels, NULL); }
    { const uint32_t cp[] = {0x1e900, ' ', 0x10ffff};
      const uint8_t levels[] = {1,1,1};
      vector(cp, 3, RMGUI_BIDI_AUTO, 1, levels, NULL); }
    { const uint32_t cp[] = {0x590, 0x8ff, 0x20c1, 0x10eff};
      vector(cp, 4, RMGUI_BIDI_AUTO, 1, NULL, NULL); }
    assert(rmgui_bidi_mirror('(') == ')');
    assert(rmgui_bidi_mirror(0x2208) == 0x220b);
    assert(rmgui_bidi_mirror('a') == 'a');
    assert(rmgui_bidi_mirror(0x110000) == 0x110000);
    {
        uint32_t cp[401]; size_t i;
        for (i = 0; i < 200; ++i) cp[i] = i % 2 ? 0x2066 : 0x202b;
        cp[200] = 'a';
        for (i = 201; i < 401; ++i) cp[i] = i % 2 ? 0x2069 : 0x202c;
        vector(cp, 401, RMGUI_BIDI_AUTO, 0, NULL, NULL);
        for (i = 0; i < 200; ++i) cp[i] = '(';
        cp[200] = 0x5d0;
        for (i = 201; i < 401; ++i) cp[i] = ')';
        vector(cp, 401, RMGUI_BIDI_LTR, 0, NULL, NULL);
    }
}

static void line_and_refusal_cases(void)
{
    const uint32_t cp[] = {0x5d0, ' ', '\t', 0x5d1, ' ', 0x2066, 0x2069};
    rmgui_bidi_work_t w[7];
    uint8_t levels[7], saved[7], base = 99;
    size_t visual[7], i;
    assert(rmgui_bidi_resolve(cp, 7, RMGUI_BIDI_LTR, w, 7, levels, 7, &base) == 0);
    memcpy(saved, levels, 7);
    assert(rmgui_bidi_reorder(w, levels, 7, base, visual, 7) == 0);
    assert(w[1].line_level == 0 && w[2].line_level == 0);
    assert(w[4].line_level == 0 && w[5].line_level == 0 && w[6].line_level == 0);
    assert(memcmp(saved, levels, 7) == 0);
    /* A wrap after the first whitespace invokes L1 on that slice alone. */
    assert(rmgui_bidi_reorder(w, levels, 2, base, visual, 7) == 0);
    assert(visual[0] == 0 && visual[1] == 1 && w[1].line_level == 0);
    memset(levels, 77, sizeof(levels)); base = 99;
    assert(rmgui_bidi_resolve(cp, 7, RMGUI_BIDI_AUTO, w, 6, levels, 7, &base) == -1);
    assert(rmgui_bidi_resolve(cp, 7, RMGUI_BIDI_AUTO, w, 7, levels, 6, &base) == -1);
    { const uint32_t invalid[] = {'a', 0xd800};
      assert(rmgui_bidi_resolve(invalid, 2, RMGUI_BIDI_AUTO, w, 7, levels, 7, &base) == -1); }
    { const uint32_t invalid[] = {0x2029, 'a'};
      assert(rmgui_bidi_resolve(invalid, 2, RMGUI_BIDI_AUTO, w, 7, levels, 7, &base) == -1); }
    for (i = 0; i < 7; ++i) assert(levels[i] == 77);
    assert(base == 99);
    for (i = 0; i < 7; ++i) visual[i] = 123;
    assert(rmgui_bidi_reorder(w, levels, 7, 2, visual, 7) == -1);
    assert(rmgui_bidi_reorder(w, levels, 7, 0, visual, 6) == -1);
    levels[6] = 127;
    assert(rmgui_bidi_reorder(w, levels, 7, 0, visual, 7) == -1);
    for (i = 0; i < 7; ++i) assert(visual[i] == 123);
    assert(rmgui_bidi_resolve(NULL, 0, RMGUI_BIDI_RTL, NULL, 0, NULL, 0, &base) == 0);
    assert(base == 1);
    assert(rmgui_bidi_reorder(NULL, NULL, 0, base, NULL, 0) == 0);
}

int main(int argc, char **argv)
{
    int digest_only = argc == 2 && strcmp(argv[1], "--digest") == 0;
    if (argc != 1 && !digest_only) return 2;
    exhaustive(); hand_cases(); normative_limits(); line_and_refusal_cases();
    if (digest_only) printf("digest=%08lx\n", (unsigned long)hash);
    else puts("bidi: Unicode 17 UAX9, independent class oracle, brackets, isolates, L1/L2, refusal");
    return 0;
}
