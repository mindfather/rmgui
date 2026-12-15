/* Data-only skin packs: schema-3 declarations, a sheet manifest and
 * borrowed straight RGBA8 sheets, all verified before a pack is returned. */
#include "skin_pack.h"
#include "style_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct rmgui_skin_pack {
    rmgui_style_snapshot_t style;
    rmgui_skin_set_t set;
    rmgui_skin_binding_t binding;
    rmgui_skin_sheet_t *sheets;
    size_t sheet_count;
};

/* The owner and its arrays share one allocation, each at its alignment. */
typedef struct {
    size_t at;
    int overflow;
} layout_t;

static size_t place(layout_t *layout, size_t count, size_t size, size_t align)
{
    size_t at;
    if (layout->overflow || layout->at > SIZE_MAX - align) goto overflow;
    at = (layout->at + align - 1) / align * align;
    if (count > (SIZE_MAX - at) / size) goto overflow;
    layout->at = at + count * size;
    return at;
overflow:
    layout->overflow = 1;
    return 0;
}

static rmgui_skin_pack_t *refuse(rmgui_skin_pack_t *pack, char *error, size_t cap,
    const char *message, const char *sheet)
{
    if (error != NULL && cap != 0) {
        if (sheet != NULL) (void)snprintf(error, cap, "%s %s", message, sheet);
        else (void)snprintf(error, cap, "%s", message);
    }
    free(pack);
    return NULL;
}

/* Prefix a document's diagnostic with its role in the pack. */
static rmgui_skin_pack_t *refuse_document(rmgui_skin_pack_t *pack, char *error, size_t cap,
    const char *document)
{
    if (error != NULL && cap != 0) {
        size_t n = strlen(document), m = strlen(error);
        if (n > cap - 1) n = cap - 1;
        if (m > cap - 1 - n) m = cap - 1 - n;
        memmove(error + n, error, m);
        memcpy(error, document, n);
        error[n + m] = '\0';
    }
    free(pack);
    return NULL;
}

size_t rmgui_skin_pack_encode_sheets_kdl(const rmgui_skin_sheet_t *sheets, size_t count,
    char *out, size_t capacity)
{
    return rmgui__style_sheets_write(sheets, count, out, capacity);
}

/* Storage for the whole pack, sized by the recipes' preflight and the
 * manifest's counting pass. */
typedef struct {
    rmgui_skin_pack_t *pack;
    rmgui_skin_bound_t *bound;
    rmgui_fb_t *frames;
    char *sheet_names;
    size_t rows, sheet_names_length;
    int refused;
} reserve_t;

static int reserve(void *user, size_t count, size_t names, rmgui_style_kdl_skin_storage_t *storage)
{
    reserve_t *space = user;
    layout_t layout = {sizeof(rmgui_skin_pack_t), 0};
    size_t at_declarations = place(&layout, count, sizeof(rmgui_skin_t), _Alignof(rmgui_skin_t));
    size_t at_bound = place(&layout, count, sizeof(rmgui_skin_bound_t), _Alignof(rmgui_skin_bound_t));
    size_t at_sheets = place(&layout, space->rows, sizeof(rmgui_skin_sheet_t), _Alignof(rmgui_skin_sheet_t));
    size_t at_frames = place(&layout, space->rows, sizeof(rmgui_fb_t), _Alignof(rmgui_fb_t));
    size_t at_names = place(&layout, names, 1, 1);
    size_t at_sheet_names = place(&layout, space->sheet_names_length, 1, 1);
    unsigned char *base;
    if (layout.overflow || (base = calloc(1, layout.at)) == NULL) {
        space->refused = 1;
        return -1;
    }
    space->pack = (rmgui_skin_pack_t *)(void *)base;
    space->pack->sheets = (rmgui_skin_sheet_t *)(void *)(base + at_sheets);
    space->bound = (rmgui_skin_bound_t *)(void *)(base + at_bound);
    space->frames = (rmgui_fb_t *)(void *)(base + at_frames);
    space->sheet_names = (char *)base + at_sheet_names;
    *storage = (rmgui_style_kdl_skin_storage_t){
        (rmgui_skin_t *)(void *)(base + at_declarations), count, (char *)base + at_names, names
    };
    return 0;
}

rmgui_skin_pack_t *rmgui_skin_pack_load(const char *recipes, size_t recipes_length,
    const char *sheets, size_t sheets_length, size_t max_bytes,
    const rmgui_skin_pack_bytes_t *bytes, size_t byte_count,
    char *error, size_t error_cap)
{
    rmgui_skin_image_t images[RMGUI_SKIN_MAX_SHEETS];
    reserve_t space = {0};
    rmgui_style_snapshot_t style;
    rmgui_skin_pack_t *pack;
    rmgui_skin_set_t set;
    size_t rows, i, j;
    if (error != NULL && error_cap != 0) error[0] = '\0';
    if (byte_count != 0 && bytes == NULL)
        return refuse(NULL, error, error_cap, "missing sheet byte strings", NULL);
    if (rmgui__style_sheets_parse(sheets, sheets_length, max_bytes, NULL, 0, NULL, 0,
            &space.rows, &space.sheet_names_length, error, error_cap) != 0)
        return refuse_document(NULL, error, error_cap, "sheets: ");
    rows = space.rows;
    if (byte_count != rows)
        return refuse(NULL, error, error_cap, "sheet byte strings do not match the manifest", NULL);
    if (rmgui__style_decode_assets_reserved(recipes, recipes_length, max_bytes, &style, &set,
            reserve, &space, error, error_cap) != 0)
        return space.refused ? refuse(NULL, error, error_cap, "skin pack allocation failed", NULL) :
            refuse_document(space.pack, error, error_cap, "recipes: ");
    pack = space.pack;
    pack->style = style;
    if (rmgui__style_sheets_parse(sheets, sheets_length, max_bytes, pack->sheets, rows,
            space.sheet_names, space.sheet_names_length, &pack->sheet_count,
            &space.sheet_names_length, error, error_cap) != 0)
        return refuse_document(pack, error, error_cap, "sheets: ");

    /* Every manifest row takes exactly one byte string of its exact size;
     * equal counts then leave no byte string unused. */
    for (i = 0; i < rows; ++i) {
        rmgui_skin_sheet_t *row = &pack->sheets[i];
        const rmgui_skin_pack_bytes_t *match = NULL;
        for (j = 0; j < byte_count; ++j)
            if (bytes[j].name != NULL && strcmp(bytes[j].name, row->name) == 0) {
                if (match != NULL)
                    return refuse(pack, error, error_cap, "duplicate byte string for sheet", row->name);
                match = &bytes[j];
            }
        if (match == NULL)
            return refuse(pack, error, error_cap, "missing byte string for sheet", row->name);
        if (match->bytes == NULL || match->size != (size_t)row->width * (size_t)row->height * 4u)
            return refuse(pack, error, error_cap, "byte string size differs from manifest for sheet", row->name);
        row->pixels = match->bytes;
        /* A borrowed source framebuffer (fb.h): read, never written. */
        space.frames[i] = (rmgui_fb_t){row->width, row->height, (uint8_t *)match->bytes};
        images[i] = (rmgui_skin_image_t){row->name, &space.frames[i]};
    }
    for (i = 0; i < set.count; ++i) {
        const rmgui_skin_t *declaration = &set.entries[i];
        j = 0;
        while (j < rows && strcmp(declaration->sheet, pack->sheets[j].name) != 0) ++j;
        if (j == rows)
            return refuse(pack, error, error_cap, "declaration names a sheet missing from the manifest", declaration->sheet);
        if (declaration->tier_percent != pack->sheets[j].tier_percent)
            return refuse(pack, error, error_cap, "declaration tier differs from sheet", declaration->sheet);
    }
    if (rmgui_skin_bind(&set, images, rows, space.bound, set.count, &pack->binding,
            error, error_cap) != 0) {
        free(pack);
        return NULL;
    }
    pack->set = set;
    return pack;
}

const rmgui_style_snapshot_t *rmgui_skin_pack_style(const rmgui_skin_pack_t *pack)
{
    return pack ? &pack->style : NULL;
}

const rmgui_skin_set_t *rmgui_skin_pack_declarations(const rmgui_skin_pack_t *pack)
{
    return pack ? &pack->set : NULL;
}

const rmgui_skin_binding_t *rmgui_skin_pack_binding(const rmgui_skin_pack_t *pack)
{
    return pack ? &pack->binding : NULL;
}

size_t rmgui_skin_pack_sheets(const rmgui_skin_pack_t *pack,
    rmgui_skin_sheet_t *out, size_t capacity)
{
    size_t i;
    if (!pack) return 0;
    for (i = 0; out && i < capacity && i < pack->sheet_count; ++i) out[i] = pack->sheets[i];
    return pack->sheet_count;
}

void rmgui_skin_pack_destroy(rmgui_skin_pack_t *pack)
{
    free(pack);
}
