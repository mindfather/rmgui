/* A skin author can load a complete tier set with only caller storage. */
#include <rmgui/skin.h>
#include <rmgui/style_kdl.h>
#include <stdio.h>
#include <string.h>

static unsigned allocations;
void *__wrap_malloc(size_t bytes)
{
    (void)bytes;
    ++allocations;
    return NULL;
}
void *__wrap_calloc(size_t count, size_t bytes)
{
    (void)count;
    return __wrap_malloc(bytes);
}
void *__wrap_realloc(void *ptr, size_t bytes)
{
    (void)ptr;
    return __wrap_malloc(bytes);
}

int main(void)
{
    enum { FIRST = 100, COUNT = 128 };
    static char text[COUNT * 96] = "schema 3\nskins {\n";
    static char names[COUNT * sizeof "sheet-100"];
    static rmgui_skin_t entries[COUNT];
    rmgui_skin_set_t set = {0};
    rmgui_style_snapshot_t style;
    size_t used = strlen(text);
    for (int i = FIRST + COUNT - 1; i >= FIRST; --i) {
        int n = snprintf(text + used, sizeof text - used,
            "skin button face normal sheet=\"sheet-%d\" tier=%d { source %d 0 1 1; mode tile; }\n",
            i, i, i);
        if (n < 0 || (size_t)n >= sizeof text - used) return 1;
        used += (size_t)n;
    }
    text[used++] = '}';
    if (rmgui_style_decode_with_assets_kdl(text, used, used, NULL, &style, NULL,
            entries, COUNT, names, sizeof names, &set, NULL, 0) != 0 ||
        allocations || set.count != COUNT) return 1;
    for (int i = 0; i < COUNT; ++i) {
        char name[sizeof "sheet-100"];
        snprintf(name, sizeof name, "sheet-%d", i + FIRST);
        const rmgui_skin_t *entry = &set.entries[i];
        if (entry->tier_percent != i + FIRST || entry->source.x != i + FIRST ||
            strcmp(entry->sheet, name) != 0) return 1;
    }
    return 0;
}
