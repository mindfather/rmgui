#include <rmgui/style_json.h>
#include <rmgui/style_kdl.h>
#include <rmgui/style_schema.h>
#include <rmgui/skin.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "style_json:%d: %s\n", __LINE__, #x); exit(1); } } while (0)
static char encoded[1048576], input[1048576], second[1048576];
static uint64_t digest = UINT64_C(14695981039346656037);
static void hash_text(const char *text, size_t length)
{
    size_t i;
    for (i = 0; i < length; ++i) { digest ^= (unsigned char)text[i]; digest *= UINT64_C(1099511628211); }
}
static void same(const rmgui_style_snapshot_t *a, const rmgui_style_snapshot_t *b)
{
    size_t i;
    CHECK(a->scheme == b->scheme);
    for (i = 0; i < rmgui_style_schema_field_count(); ++i) {
        const rmgui_style_field_t *row = rmgui_style_schema_field(i);
        rmgui_style_value_t x, y;
        CHECK(rmgui_style_value_get(a, row, &x, NULL, 0) == 0);
        CHECK(rmgui_style_value_get(b, row, &y, NULL, 0) == 0);
        CHECK(x.kind == y.kind);
        switch (x.kind) {
        case RMGUI_STYLE_VALUE_INT: CHECK(x.integer == y.integer); break;
        case RMGUI_STYLE_VALUE_COLOR: CHECK(memcmp(&x.color, &y.color, sizeof x.color) == 0); break;
        case RMGUI_STYLE_VALUE_REFERENCE: CHECK(x.reference == y.reference); break;
        default: CHECK(x.name != NULL && y.name != NULL && strcmp(x.name, y.name) == 0); break;
        }
    }
}
static void roundtrip(const rmgui_style_snapshot_t *a)
{
    char error[160], tiny[5];
    size_t n = rmgui_style_encode_json(a, encoded, sizeof encoded);
    rmgui_style_snapshot_t b;
    CHECK(n > 0 && n == strlen(encoded));
    CHECK(rmgui_style_encode_json(a, NULL, 0) == n);
    CHECK(rmgui_style_encode_json(a, tiny, sizeof tiny) == n && tiny[4] == '\0');
    CHECK(rmgui_style_decode_json(encoded, n, 0, &b, error, sizeof error) == 0);
    same(a, &b);
    CHECK(rmgui_style_encode_json(&b, second, sizeof second) == n && strcmp(encoded, second) == 0);
    hash_text(encoded, n);
}
static void reject_n(const char *text, size_t length)
{
    rmgui_style_snapshot_t out, before;
    char error[160], tiny[2];
    memset(&out, 0xa5, sizeof out); before = out;
    CHECK(rmgui_style_decode_json(text, length, 0, &out, error, sizeof error) == -1);
    CHECK(memcmp(&out, &before, sizeof out) == 0);
    CHECK(strncmp(error, "line ", 5) == 0 && strstr(error, "column ") != NULL);
    CHECK(rmgui_style_decode_json(text, length, 0, &out, tiny, sizeof tiny) == -1 && tiny[1] == '\0');
    CHECK(rmgui_style_decode_json(text, length, 0, &out, NULL, 0) == -1);
}
static void malformed(void)
{
    static const char *const bad[] = {
        "", "{}", "[]", "null", "true", "false", "{\"schema\":2}", "{\"schema\":4}",
        "{\"schema\":3,}", "{\"schema\":3}x", "{\"schema\":3}{\"schema\":3}",
        "{\"schema\":3,\"schema\":3}", "{\"schema\":3,\"sch\\u0065ma\":3}",
        "{\"schema\":3,\"unknown\":{}}", "{\"schema\":3,\"scheme\":\"unknown\"}",
        "{\"schema\":3,\"scheme\":\"user\"}", "{\"schema\":3,\"spacing\":{\"md\":65}}",
        "{\"schema\":3,\"spacing\":{\"md\":-1}}", "{\"schema\":3,\"spacing\":{\"md\":1.5}}",
        "{\"schema\":3,\"spacing\":{\"md\":01}}", "{\"schema\":3,\"spacing\":{\"md\":+1}}",
        "{\"schema\":3,\"spacing\":{\"md\":.1}}", "{\"schema\":3,\"spacing\":{\"md\":1.}}",
        "{\"schema\":3,\"spacing\":{\"md\":1e}}", "{\"schema\":3,\"spacing\":{\"md\":1e+}}",
        "{\"schema\":3,\"spacing\":{\"md\":1e99999}}", "{\"schema\":3,\"spacing\":{\"md\":1e-99999}}",
        "{\"schema\":3,\"spacing\":{\"md\":2147483648}}", "{\"schema\":3,\"spacing\":{\"md\":-2147483649}}",
        "{\"schema\":3,\"spacing\":{\"md\":NaN}}", "{\"schema\":3,\"spacing\":{\"md\":Infinity}}",
        "{\"schema\":3,\"spacing\":{\"md\":true}}", "{\"schema\":3,\"spacing\":{\"md\":null}}",
        "{\"schema\":3,\"spacing\":{\"md\":1,\"md\":2}}", "{\"schema\":3,\"spacing\":{},\"spacing\":{}}",
        "{\"schema\":3,\"templates\":{\"unknown\":{}}}", "{\"schema\":3,\"button\":{}}",
        "{\"schema\":3,\"templates\":{\"button\":{},\"button\":{}}}",
        "{\"schema\":3,\"templates\":{\"button\":{\"padding-x\":\"$colors.accent\"}}}",
        "{\"schema\":3,\"templates\":{\"button\":{\"padding-x\":\"$spacing.nope\"}}}",
        "{\"schema\":3,\"templates\":{\"button\":{\"spring-preset\":\"unknown\"}}}",
        "{\"schema\":3,\"colors\":{\"accent\":[0,0,0]}}", "{\"schema\":3,\"colors\":{\"accent\":[0,0,0,0,0]}}",
        "{\"schema\":3,\"colors\":{\"accent\":[256,0,0,0]}}", "{\"schema\":3,\"colors\":{\"accent\":[-1,0,0,0]}}",
        "{\"schema\":3,\"colors\":{\"accent\":[0.5,0,0,0]}}", "{\"schema\":3,\"colors\":{\"accent\":\"$base00\"}}",
        "{\"schema\":3,\"scheme\":\"def\\ault\"}", "{\"schema\":3,\"scheme\":\"default\n\"}",
        "{\"schema\":3,\"scheme\":\"default\\u0000\"}", "{\"schema\":3,\"scheme\":\"\\ud800\"}",
        "{\"schema\":3,\"scheme\":\"\\udc00\"}", "{\"schema\":3,\"scheme\":\"\\ud800\\u0041\"}",
        "{\"schema\":3,\"scheme\":\"\\ud800\\udc00\"}", "{\"schema\":3,\"scheme\":\"\\uxxxx\"}",
        "{\"schema\":3,\"scheme\":\"\xc0\xaf\"}", "{\"schema\":3,\"scheme\":\"\xed\xa0\x80\"}",
        "{\"schema\":3,\"scheme\":\"\xf4\x90\x80\x80\"}", "{\"schema\":3,\"scheme\":\"\xe2\x28\xa1\"}",
        "\xef\xbb\xbf{\"schema\":3}", "{/*comment*/\"schema\":3}", "{\"schema\":3}//comment",
        "{\"schema\":3,\"spacing\":[1]}", "{\"schema\":3,\"templates\":{\"button\":{\"padding-x\":1,}}}"
    };
    size_t i;
    char nul[] = "{\"schema\":3}\0x";
    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) reject_n(bad[i], strlen(bad[i]));
    reject_n(nul, sizeof nul - 1);
    reject_n(NULL, 0);
}
static void basic(void)
{
    rmgui_style_snapshot_t a, b, before;
    char error[160];
    const char *json = "{\"colors\":{\"accent\":[1,2,3,4]},\"schema\":3,\"scheme\":\"nord\",\"spacing\":{\"md\":1000.0e-2},\"templates\":{\"button\":{\"padding-x\":\"$spacing.md\",\"text-style\":\"heading\",\"spring-preset\":\"soft\",\"text\":\"$colors.accent\"}}}";
    const char *kdl = "schema 3\nscheme nord\nspacing { md 10; }\ncolors { accent 1 2 3 4; }\nbutton { padding-x md; text-style heading; spring-preset soft; text accent; }\n";
    CHECK(rmgui_style_decode_json(json, strlen(json), 0, &a, error, sizeof error) == 0);
    CHECK(a.spacing.md == 10 && a.colors.accent.a == 4);
    CHECK(rmgui_style_decode_kdl(kdl, strlen(kdl), 0, &b, error, sizeof error) == 0);
    same(&a, &b); roundtrip(&a); roundtrip(rmgui_style_builtin());
    {
        const char *escaped = "{\"sch\\u0065ma\":3.00e0,\"scheme\":\"def\\u0061ult\"}";
        CHECK(rmgui_style_decode_json(escaped, strlen(escaped), 0, &a, error, sizeof error) == 0);
        same(&a, rmgui_style_builtin());
    }
    {
        const char *ordered = "{\"schema\":3,\"templates\":{\"dropdown\":{\"chevron-width\":\"$spacing.xs\"}},\"spacing\":{\"xs\":4}}";
        CHECK(rmgui_style_decode_json(ordered, strlen(ordered), 0, &a, error, sizeof error) == 0);
        CHECK(rmgui_style_field_int(&a, rmgui_style_schema_path("dropdown.chevron-width")) == 4);
        roundtrip(&a);
    }
    before = a;
    CHECK(rmgui_style_decode_json(json, strlen(json), strlen(json) - 1, &a, error, sizeof error) == -1);
    CHECK(memcmp(&a, &before, sizeof a) == 0);
    CHECK(rmgui_style_decode_json(json, strlen(json), strlen(json), &a, error, sizeof error) == 0);
    CHECK(rmgui_style_decode_json("{\"schema\":3}", 12, 0, NULL, error, sizeof error) == -1);
    CHECK(rmgui_style_encode_json(NULL, encoded, sizeof encoded) == 0 && encoded[0] == '\0');
    memset(input, ' ', RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u);
    CHECK(rmgui_style_decode_json(input, RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u, 0, &a, error, sizeof error) == -1);
    memcpy(input, "{\"schema\":3}", 12);
    CHECK(rmgui_style_decode_json(input, RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u, RMGUI_STYLE_DEFAULT_MAX_BYTES + 1u, &a, error, sizeof error) == 0);
}
static void palettes(void)
{
    rmgui_style_palette_t p, q, before;
    rmgui_style_palette_refs_t refs, again;
    rmgui_style_snapshot_t a, b;
    char error[160];
    size_t n;
    const char *json = "{\"schema\":3,\"scheme\":\"user\",\"colors\":{\"accent\":\"$base0d\",\"panel\":[4,3,2,1]}}";
    CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_NORD, &p) == 0);
    n = rmgui_style_palette_encode_json(&p, encoded, sizeof encoded);
    CHECK(n > 0 && n == rmgui_style_palette_encode_json(&p, NULL, 0));
    CHECK(rmgui_style_palette_decode_json(encoded, n, 0, &q, error, sizeof error) == 0);
    CHECK(memcmp(p.base, q.base, sizeof p.base) == 0 && p.role_mask == q.role_mask && p.syntax_mask == q.syntax_mask);
    CHECK(rmgui_style_palette_encode_json(&q, second, sizeof second) == n && strcmp(encoded, second) == 0);
    hash_text(encoded, n);
    before = q;
    CHECK(rmgui_style_palette_decode_json(encoded, n, n - 1, &q, error, sizeof error) == -1);
    CHECK(memcmp(&before, &q, sizeof q) == 0);
    {
        static const char *const bad[] = {
            "{\"schema\":3,\"palette\":{}}",
            "{\"schema\":2,\"palette\":{}}",
            "{\"schema\":3,\"palette\":{},\"palette\":{}}",
            "{\"schema\":3,\"palette\":{\"base00\":[1,2,3,4],\"base00\":[5,6,7,8]}}",
            "{\"schema\":3,\"palette\":{\"base10\":[1,2,3,4]}}",
            "{\"schema\":3,\"roles\":{\"unknown\":[1,2,3,4]}}",
            "{\"schema\":3,\"roles\":{\"panel\":[1,2,3,4],\"panel\":[5,6,7,8]}}",
            "{\"schema\":3,\"syntax\":{\"plain\":[1,2,3,4]}}",
            "{\"schema\":3,\"syntax\":{\"keyword\":[1,2,3,4],\"keyword\":[5,6,7,8]}}",
            "{\"schema\":3,\"roles\":{\"panel\":\"$base00\"}}",
            "{\"schema\":3,\"syntax\":{\"keyword\":[0,0,256,255]}}"
        };
        size_t i;
        for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
            CHECK(rmgui_style_palette_decode_json(bad[i], strlen(bad[i]), 0, &q, error, sizeof error) == -1);
            CHECK(memcmp(&before, &q, sizeof q) == 0);
        }
    }
    CHECK(rmgui_style_decode_with_palette_json(json, strlen(json), 0, &p, &a, &refs, error, sizeof error) == 0);
    CHECK(refs.roles[RMGUI_STYLE_ROLE_BACKGROUND].kind == RMGUI_STYLE_PALETTE_ROLE);
    CHECK(refs.roles[RMGUI_STYLE_ROLE_ACCENT].kind == RMGUI_STYLE_PALETTE_SLOT && refs.roles[RMGUI_STYLE_ROLE_ACCENT].slot == 13);
    CHECK(refs.roles[RMGUI_STYLE_ROLE_PANEL].kind == RMGUI_STYLE_PALETTE_LITERAL && a.colors.panel.a == 1);
    n = rmgui_style_encode_with_palette_json(&a, &refs, encoded, sizeof encoded);
    CHECK(n > 0);
    CHECK(rmgui_style_decode_with_palette_json(encoded, n, 0, &p, &b, &again, error, sizeof error) == 0);
    same(&a, &b); CHECK(memcmp(&refs, &again, sizeof refs) == 0);
    hash_text(encoded, n);
    {
        const char *bad = "{\"schema\":3,\"colors\":{\"accent\":\"$role.background\"}}";
        CHECK(rmgui_style_decode_with_palette_json(bad, strlen(bad), 0, &p, &b, &again, error, sizeof error) == -1);
    }
    p.role_mask = 0x8000u;
    CHECK(rmgui_style_palette_encode_json(&p, encoded, sizeof encoded) == 0);
}
static void extensions(void)
{
    rmgui_style_ext_class_t classes[2], scratch_classes[2], saved_classes[2];
    rmgui_style_ext_slot_t slots[3], scratch_slots[3], saved_slots[3];
    rmgui_style_ext_t ext, scratch;
    static const char *const enum_names[] = {"solid", "dashed"};
    const rmgui_style_ext_property_t properties[] = {
        {"width", RMGUI_STYLE_EXT_LENGTH, 0, 64, NULL, 0},
        {"ink", RMGUI_STYLE_EXT_COLOR, 0, 0, NULL, 0},
        {"mode", RMGUI_STYLE_EXT_ENUM, 0, 0, enum_names, 2}
    };
    const rmgui_style_ext_value_t defaults[] = {
        {RMGUI_STYLE_EXT_LENGTH, 2, {0,0,0,0}, NULL},
        {RMGUI_STYLE_EXT_COLOR, 0, {0,0,0,255}, NULL},
        {RMGUI_STYLE_EXT_ENUM, 0, {0,0,0,0}, NULL}
    };
    const char *json = "{\"schema\":3,\"classes\":{\"custom\":{\"values\":{\"width\":\"$spacing.md\",\"mode\":\"dashed\"},\"states\":{\"hover\":{\"ink\":[1,2,3,4]},\"disabled\":{\"width\":4}}}}}";
    const char *bad[] = {
        "{\"schema\":3,\"classes\":{\"custom\":{\"values\":{\"width\":3,\"width\":4}}}}",
        "{\"schema\":3,\"classes\":{\"custom\":{},\"custom\":{}}}",
        "{\"schema\":3,\"classes\":{\"unknown\":{}}}",
        "{\"schema\":3,\"classes\":{\"custom\":{\"values\":{\"width\":65}}}}",
        "{\"schema\":3,\"classes\":{\"custom\":{\"values\":{\"mode\":1}}}}",
        "{\"schema\":3,\"classes\":{\"custom\":{\"states\":{\"hover\":{},\"hover\":{}}}}",
        "{\"schema\":3,\"classes\":{\"custom\":{\"states\":{\"normal\":{}}}}}",
        "{\"schema\":3,\"classes\":{\"custom\":{\"values\":{\"width\":3}}},\"unknown\":0}"
    };
    const char *kdl = "schema 3\nclass \"custom\" { width \"spacing.md\"; mode \"dashed\"; state hover { ink 1 2 3 4; }; state disabled { width 4; }; }\n";
    const char *bad_kdl[] = {
        "schema 3\nclass \"custom\" { width 65; }\n",
        "schema 3\nclass \"missing\" { width 3; }\n",
        "schema 3\nclass \"custom\" { state unknown { width 3; }; }\n",
        "schema 3\nclass \"custom\" { width \"colors.accent\"; }\n",
        "schema 3\nclass \"custom\" { width 3; unknown 4; }\n",
        "schema 3\nclass \"custom\" { width 3;\n"
    };
    rmgui_style_snapshot_t a, b, before;
    char error[160];
    size_t id, n, i;
    CHECK(rmgui_style_ext_init(&ext, classes, 2, slots, 3) == 0);
    CHECK(rmgui_style_ext_init(&scratch, scratch_classes, 2, scratch_slots, 3) == 0);
    CHECK(rmgui_style_ext_register(&ext, "custom", properties, defaults, 3, &id) == 0);
    CHECK(id == RMGUI_STYLE_CLASS_COUNT);
    CHECK(rmgui_style_decode_with_ext_json(json, strlen(json), 0, &a, &ext, &scratch, error, sizeof error) == 0);
    n = rmgui_style_encode_with_ext_json(&a, &ext, encoded, sizeof encoded); CHECK(n > 0);
    CHECK(rmgui_style_decode_with_ext_json(encoded, n, 0, &b, &ext, &scratch, error, sizeof error) == 0);
    same(&a, &b);
    CHECK(rmgui_style_encode_with_ext_json(&b, &ext, second, sizeof second) == n && strcmp(encoded, second) == 0);
    hash_text(encoded, n);
    CHECK(rmgui_style_decode_with_ext_kdl(kdl, strlen(kdl), 0, &b, &ext, &scratch, error, sizeof error) == 0);
    CHECK(rmgui_style_encode_with_ext_json(&b, &ext, encoded, sizeof encoded) == n && strcmp(encoded, second) == 0);
    memcpy(saved_classes, classes, sizeof classes); memcpy(saved_slots, slots, sizeof slots); before = b;
    for (i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        CHECK(rmgui_style_decode_with_ext_json(bad[i], strlen(bad[i]), 0, &b, &ext, &scratch, error, sizeof error) == -1);
        CHECK(memcmp(classes, saved_classes, sizeof classes) == 0 && memcmp(slots, saved_slots, sizeof slots) == 0);
        CHECK(memcmp(&b, &before, sizeof b) == 0);
    }
    for (i = 0; i < sizeof bad_kdl / sizeof bad_kdl[0]; ++i) {
        CHECK(rmgui_style_decode_with_ext_kdl(bad_kdl[i], strlen(bad_kdl[i]), 0, &b, &ext, &scratch, error, sizeof error) == -1);
        CHECK(memcmp(classes, saved_classes, sizeof classes) == 0 && memcmp(slots, saved_slots, sizeof slots) == 0);
        CHECK(memcmp(&b, &before, sizeof b) == 0 && error[0]);
    }
}
static void long_identifiers(void)
{
    rmgui_style_ext_class_t classes[1], scratch_classes[1];
    rmgui_style_ext_slot_t slots[1], scratch_slots[1];
    rmgui_style_ext_t ext, scratch;
    rmgui_style_snapshot_t a, b;
    char class_name[601], property_name[602], enum_name[603], error[160];
    const char *enum_names[2];
    rmgui_style_ext_property_t property;
    rmgui_style_ext_value_t value;
    size_t n, id;
    memset(class_name, 'c', sizeof class_name - 1); class_name[sizeof class_name - 1] = '\0';
    memset(property_name, 'p', sizeof property_name - 1); property_name[sizeof property_name - 1] = '\0';
    memset(enum_name, 'e', sizeof enum_name - 1); enum_name[sizeof enum_name - 1] = '\0';
    enum_names[0] = enum_name;
    enum_names[1] = enum_name + 1;
    property = (rmgui_style_ext_property_t){property_name, RMGUI_STYLE_EXT_ENUM, 0, 0, enum_names, 2};
    memset(&value, 0, sizeof value); value.kind = RMGUI_STYLE_EXT_ENUM;
    CHECK(rmgui_style_ext_init(&ext, classes, 1, slots, 1) == 0);
    CHECK(rmgui_style_ext_init(&scratch, scratch_classes, 1, scratch_slots, 1) == 0);
    CHECK(rmgui_style_ext_register(&ext, class_name, &property, &value, 1, &id) == 0);
    CHECK(id == RMGUI_STYLE_CLASS_COUNT);
    a = *rmgui_style_builtin();
    n = rmgui_style_encode_with_ext_json(&a, &ext, encoded, sizeof encoded);
    CHECK(n > 0);
    CHECK(rmgui_style_decode_with_ext_json(encoded, n, 0, &b, &ext, &scratch, error, sizeof error) == 0);
    same(&a, &b);
    CHECK(rmgui_style_encode_with_ext_json(&b, &ext, second, sizeof second) == n && strcmp(encoded, second) == 0);
    hash_text(encoded, n);
    n = rmgui_style_encode_with_ext_kdl(&a, &ext, encoded, sizeof encoded);
    CHECK(n > 0);
    CHECK(rmgui_style_decode_with_ext_kdl(encoded, n, 0, &b, &ext, &scratch, error, sizeof error) == 0);
    same(&a, &b);
    n = rmgui_style_encode_with_ext_json(&b, &ext, encoded, sizeof encoded);
    CHECK(n == strlen(second) && strcmp(encoded, second) == 0);
    hash_text(encoded, n);
    n = (size_t)snprintf(input, sizeof input,
        "schema 3\nclass #\"%s\"# { #\"\"\"\r\n\t%s\r\n\t\"\"\"# \"\\u{65}%s\" }\n",
        class_name, property_name, enum_name + 2);
    CHECK(n < sizeof input);
    CHECK(rmgui_style_decode_with_ext_kdl(input, n, 0, &b, &ext, &scratch, error, sizeof error) == 0);
    CHECK(slots[0].values[0].integer == 1);
}
static void fixture(const char *path)
{
    FILE *file = fopen(path, "rb");
    size_t n;
    rmgui_style_snapshot_t a;
    rmgui_style_palette_t palette, decoded;
    rmgui_style_palette_refs_t refs;
    static rmgui_skin_t skins[1024];
    static char skin_names[1048576];
    rmgui_skin_set_t set;
    char error[160];
    CHECK(file != NULL);
    n = fread(input, 1, sizeof input, file);
    CHECK(!ferror(file) && n < sizeof input && fclose(file) == 0);
    if (rmgui_style_palette_decode_kdl(input, n, 0, &palette, error, sizeof error) == 0) {
        n = rmgui_style_palette_encode_json(&palette, encoded, sizeof encoded); CHECK(n > 0);
        CHECK(rmgui_style_palette_decode_json(encoded, n, 0, &decoded, error, sizeof error) == 0);
        CHECK(rmgui_style_palette_encode_json(&decoded, second, sizeof second) == n && strcmp(encoded, second) == 0);
        hash_text(encoded, n);
    } else {
        CHECK(rmgui_style_palette_builtin(RMGUI_STYLE_SCHEME_DEFAULT, &palette) == 0);
        if (rmgui_style_decode_with_assets_kdl(input, n, 0, &palette, &a, &refs, skins, 1024, skin_names, sizeof skin_names, &set, error, sizeof error) != 0) {
            fprintf(stderr, "%s: %s\n", path, error); exit(1);
        }
        roundtrip(&a);
    }
}
int main(int argc, char **argv)
{
    int i, print_digest = 0;
    malformed(); basic(); palettes(); extensions(); long_identifiers();
    for (i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--digest") == 0) print_digest = 1;
        else fixture(argv[i]);
    }
    if (print_digest) printf("style_json %016" PRIx64 "\n", digest);
    else puts("style_json: ok");
    return 0;
}
