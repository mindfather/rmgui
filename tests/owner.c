/*
 * The retained raster owner protocol through the installed headers, down to
 * its one setjmp/longjmp site: rmgui_font_owner_next arms setjmp, and a charge
 * denial anywhere inside glyph production (stb_truetype's work hooks,
 * raster copies, owner allocations) longjmps back to it. This program is
 * also the module tests/longjmp.sh inspects, because it is the consumer that
 * certainly links and runs that path.
 *
 * Observable contract checked:
 *   - an undenied owner produces a glyph, and producing it takes more than
 *     the one entry charge (otherwise a denial after entry would test
 *     nothing);
 *   - denying the second charge of a glyph makes next return -1 with *out
 *     all zero, releases every glyph allocation at once (only the owner's own
 *     block stays live), and leaves the owner failed: a later next returns -1
 *     without charging even when charges would be granted;
 *   - release returns every allocation to the owner allocator, both after
 *     success and after failure.
 *
 * usage: owner <font.ttf>
 */
#include "rmgui/font.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    long live;          /* allocations handed out and not yet released */
    unsigned long charges;
    unsigned long deny_from; /* first denied charge number; 0 = never */
} ledger_t;

static void *ledger_allocate(void *userdata, size_t bytes, int pixels)
{
    ledger_t *ledger = userdata;
    void *block = pixels ? calloc(bytes, 1) : malloc(bytes);
    if (block != NULL)
        ++ledger->live;
    return block;
}

static void ledger_release(void *userdata, void *allocation)
{
    ledger_t *ledger = userdata;
    if (allocation == NULL)
        return;
    --ledger->live;
    free(allocation);
}

static int ledger_charge(void *userdata, size_t units)
{
    ledger_t *ledger = userdata;
    (void)units;
    ++ledger->charges;
    return ledger->deny_from == 0 || ledger->charges < ledger->deny_from;
}

static unsigned char *load(const char *path, size_t *length)
{
    FILE *fp = fopen(path, "rb");
    unsigned char *data;
    long end;
    if (fp == NULL)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0 || (end = ftell(fp)) <= 0 ||
        fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    data = (unsigned char *)malloc((size_t)end);
    if (data == NULL || fread(data, 1, (size_t)end, fp) != (size_t)end) {
        free(data);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *length = (size_t)end;
    return data;
}

static int failures;

#define EXPECT(condition, ...)                                                \
    do {                                                                      \
        if (!(condition)) {                                                   \
            printf("FAIL %s:%d ", __FILE__, __LINE__);                        \
            printf(__VA_ARGS__);                                              \
            printf("\n");                                                     \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

int main(int argc, char **argv)
{
    static const rmgui_font_owner_glyph_t zero_glyph;
    const int pixel_size = 24;
    ledger_t ledger = {0, 0, 0};
    rmgui_font_owner_allocator_t allocator = {
        &ledger, ledger_allocate, ledger_release, ledger_charge
    };
    rmgui_font_owner_glyph_t glyph;
    rmgui_font_owner_t *owner;
    unsigned long entry, glyph_charges;
    size_t length = 0;
    unsigned char *bytes;
    int result;

    if (argc != 2) {
        printf("usage: owner <font.ttf>\n");
        return 2;
    }
    /* Borrowed by uifont for the process lifetime; never freed. */
    bytes = load(argv[1], &length);
    if (bytes == NULL || !rmgui_font_init(bytes, length)) {
        printf("FAIL cannot install the font %s\n", argv[1]);
        return 1;
    }

    /* Undenied: the glyph exists and costs more than the entry charge. */
    owner = rmgui_font_owner_create(&allocator);
    if (owner == NULL) {
        printf("FAIL rmgui_font_owner_create refused an undenied allocator\n");
        return 1;
    }
    entry = ledger.charges;
    result = rmgui_font_owner_next(owner, "A", 1, pixel_size, &glyph);
    glyph_charges = ledger.charges - entry;
    EXPECT(result == 1, "undenied next returned %d", result);
    EXPECT(glyph.pixels != NULL && glyph.width > 0 && glyph.height > 0 &&
               glyph.advance > 0 && glyph.span == 1,
           "undenied glyph is empty (%dx%d advance %d span %zu)",
           glyph.width, glyph.height, glyph.advance, glyph.span);
    EXPECT(glyph_charges >= 2,
           "a whole glyph charged %lu time(s), so no denial can land inside "
           "glyph production", glyph_charges);
    rmgui_font_owner_release(owner);
    EXPECT(ledger.live == 0, "%ld allocation(s) leaked after release",
           ledger.live);

    /* Denied inside glyph production: the entry charge passes, the next
     * one (from stb or the raster plumbing) is refused and longjmps. */
    ledger.charges = 0;
    owner = rmgui_font_owner_create(&allocator);
    if (owner == NULL) {
        printf("FAIL rmgui_font_owner_create refused the second owner\n");
        return 1;
    }
    EXPECT(ledger.live == 1, "a fresh owner holds %ld allocations, not 1",
           ledger.live);
    ledger.deny_from = ledger.charges + 2;
    memset(&glyph, 0xa5, sizeof glyph);
    result = rmgui_font_owner_next(owner, "A", 1, pixel_size, &glyph);
    EXPECT(result == -1, "denied next returned %d, not -1", result);
    EXPECT(ledger.charges == ledger.deny_from,
           "the denial did not end glyph production: %lu charge(s) after "
           "denying charge %lu", ledger.charges, ledger.deny_from);
    EXPECT(memcmp(&glyph, &zero_glyph, sizeof glyph) == 0,
           "denied next left a non-zero glyph");
    EXPECT(ledger.live == 1,
           "after the denial %ld allocation(s) are live, not only the owner",
           ledger.live);

    /* Terminal: a failed owner never produces again and charges nothing. */
    ledger.deny_from = 0;
    entry = ledger.charges;
    memset(&glyph, 0xa5, sizeof glyph);
    result = rmgui_font_owner_next(owner, "A", 1, pixel_size, &glyph);
    EXPECT(result == -1, "a failed owner produced again (%d)", result);
    EXPECT(ledger.charges == entry, "a failed owner charged %lu time(s)",
           ledger.charges - entry);
    EXPECT(memcmp(&glyph, &zero_glyph, sizeof glyph) == 0,
           "a failed owner left a non-zero glyph");
    rmgui_font_owner_release(owner);
    EXPECT(ledger.live == 0, "%ld allocation(s) leaked after a failed owner",
           ledger.live);

    if (failures != 0) {
        printf("owner: %d FAILURE(S)\n", failures);
        return 1;
    }
    printf("owner: glyph needs %lu charges; a denial inside it longjmps to "
           "-1, zeroes the glyph, frees its allocations and fails the owner "
           "for good PASS\n", glyph_charges);
    return 0;
}
