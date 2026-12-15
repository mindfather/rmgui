/* Compile with one provider's artwork.c. No registry, window system or private SDK. */
#include "skin_source.h"
#include "skin_pack.h"
#include "style_kdl.h"

static int save(const char *dir, const char *name, const char *suffix,
                const void *data, size_t size)
{
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/%s%s", dir, name, suffix);
    if (n < 0 || (size_t)n >= sizeof path) return -1;
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return -1; }
    size_t written = fwrite(data, 1, size, f);
    if (fclose(f) != 0 || written != size) { perror(path); return -1; }
    return 0;
}

static int encode(const char *dir, const char *name, const rmgui_style_snapshot_t *style,
                  const rmgui_skin_set_t *set)
{
    size_t size = rmgui_style_encode_with_assets_kdl(style, NULL, set, NULL, 0);
    if (!size || size > RMGUI_STYLE_DEFAULT_MAX_BYTES) return -1;
    char *text = malloc(size + 1);
    if (!text) return -1;
    size_t written = rmgui_style_encode_with_assets_kdl(style, NULL, set, text, size + 1);
    int status = written == size ? save(dir, name, ".kdl", text, size) : -1;
    free(text);
    return status;
}

static int load(const char *path, char *data, size_t *size)
{
    FILE *f = fopen(path, "rb");
    if (!f) { perror(path); return -1; }
    *size = fread(data, 1, RMGUI_STYLE_DEFAULT_MAX_BYTES + 1, f);
    int failed = ferror(f);
    if (fclose(f) != 0 || failed) { perror(path); return -1; }
    return 0;
}

static int sheets(const char *dir, const sk_source_t *source)
{
    rmgui_skin_sheet_t rows[SK_TIERS];
    for (int i = 0; i < SK_TIERS; ++i) {
        const rmgui_fb_t *sheet = &source->sheets[i];
        rows[i] = (rmgui_skin_sheet_t){source->names[i], source->tiers[i],
                                       sheet->width, sheet->height, sheet->pixels};
        if (save(dir, rows[i].name, ".rgba", sheet->pixels,
                 (size_t)sheet->width * sheet->height * 4u) != 0) return -1;
    }
    /* The manifest rmgui_skin_pack_load reads beside recipes.kdl. */
    char text[1024];
    size_t size = rmgui_skin_pack_encode_sheets_kdl(rows, SK_TIERS, text, sizeof text);
    if (!size || size >= sizeof text || fwrite(text, 1, size, stdout) != size) return -1;
    return fflush(stdout) == 0 ? 0 : -1;
}

int main(int argc, char **argv)
{
    int defaults = argc == 3 && strcmp(argv[1], "--sources") == 0;
    if (!defaults && argc != 4 && argc != 5) {
        fprintf(stderr, "usage: %s STYLE.kdl SCALE OUTPUT-DIR [RECIPES.kdl]\n"
                        "       %s --sources OUTPUT-DIR\n", argv[0], argv[0]);
        return 2;
    }
    const char *dir = defaults ? argv[2] : argv[3];
    long scale = 100;
    char error[256] = {0};
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    sk_source_t *source = NULL;
    rmgui_skin_set_t set;
    rmgui_skin_t *entries = NULL;
    char *data = NULL, *names = NULL;
    int status = 1;
    size_t size;
    if (defaults) {
        if (encode(dir, "dark", &style, NULL) != 0 ||
            rmgui_style_scheme_apply(&style, sk_artwork.kind == SK_LION ?
                RMGUI_STYLE_SCHEME_AQUA : RMGUI_STYLE_SCHEME_AERO) != 0 ||
            encode(dir, "light", &style, NULL) != 0) goto done;
    } else {
        char *end;
        scale = strtol(argv[2], &end, 10);
        if (*end || scale < SK_NATIVE_MIN_PERCENT || scale > SK_NATIVE_MAX_PERCENT) {
            fprintf(stderr, "scale must be an integer in 50..400\n");
            return 2;
        }
        data = malloc(RMGUI_STYLE_DEFAULT_MAX_BYTES + 1);
        if (!data || load(argv[1], data, &size) != 0 ||
            rmgui_style_decode_kdl(data, size, 0, &style, error, sizeof error) != 0) goto done;
    }
    source = sk_source_create(&style, (int)scale, error, sizeof error);
    if (!source) goto done;
    set = source->set;
    if (argc == 5) {
        /* Replace only the mapping; the supplied style owns every role. */
        rmgui_style_snapshot_t ignored;
        if (load(argv[4], data, &size) != 0 || !size || size > RMGUI_STYLE_DEFAULT_MAX_BYTES)
            goto done;
        entries = calloc(set.count, sizeof *entries);
        names = malloc(size);
        if (!entries || !names ||
            rmgui_style_decode_with_assets_kdl(data, size, 0, NULL, &ignored, NULL,
                entries, source->set.count, names, size, &set, error, sizeof error) != 0 ||
            !set.count || sk_source_bind(source, &set, error, sizeof error) != 0) goto done;
    }
    if ((!defaults && sheets(dir, source) != 0) || encode(dir, "recipes", &style, &set) != 0)
        goto done;
    status = 0;
done:
    if (status) fprintf(stderr, "%s: %s\n", sk_artwork.name, *error ? error : "cannot bake skin");
    sk_source_destroy(source);
    free(entries);
    free(names);
    free(data);
    return status;
}
