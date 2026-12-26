/* Single bounded grammar authority for style, skin and palette documents. */
#include "style_internal.h"
#include "style_kdl.h"
#include "style_kdl_lex.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    char name[STYLE_NAME_CAP];
    style_value_t args[STYLE_MAX_ARGUMENTS];
    unsigned argc, props, children, seen;
    const rmgui_style_ext_class_t *extension_class;
    const rmgui_style_ext_property_t *extension_property;
    int extension_enum;
} frame_t;
/* A schema-4 sheets row: its name, copied to name storage, and tier. */
typedef struct {
    const char *name;
    uint16_t tier;
} skin_sheet_t;
/* The schema-4 part being read. Each state row appends one declaration per
 * column from first on; the part's end applies its draw, size, insets and
 * tints. columns is zero unless a sheets line chose them. */
typedef struct {
    rmgui_skin_t look, tints[14];
    size_t first;
    unsigned seen, columns, size_count, insets_count;
    int size[STYLE_MAX_ARGUMENTS], insets[STYLE_MAX_ARGUMENTS];
    uint8_t column[STYLE_MAX_ARGUMENTS];
    uint16_t rows, tinted;
} skin_part_t;
typedef struct {
    style_decode_t *decode;
    kdl_input_t input;
    kdl_site_t site;
    size_t depth;
    frame_t frames[STYLE_MAX_DEPTH];
    int preflight, palette_document;
    rmgui_style_palette_t palette;
    uint16_t slots;
    unsigned roots;
    rmgui_skin_t skin;
    rmgui_skin_t *scratch;
    size_t capacity, count;
    char *names;
    size_t names_capacity, names_count;
    int accept_skins;
    rmgui_style_ext_t *extensions;
    int sheets_document, row_bytes;
    rmgui_skin_sheet_t row, *rows;
    size_t rows_capacity, rows_count, row_name_length;
    kdl_text_t row_name;
    skin_sheet_t sheet_table[RMGUI_SKIN_MAX_SHEETS];
    size_t sheet_count;
    int sheet_tier;
    skin_part_t part;
} reader_t;
static const char *const skin_part_lines[] = {"draw", "size", "insets", "tint", "tints", "sheets"};
enum { PART_DRAW = 1u, PART_SIZE = 2u, PART_INSETS = 4u };
static int same(const char *a, const char *b) { return strcmp(a,b) == 0; }
/* Sheet names are [a-z][a-z0-9-]* of any length: the length, or 0. */
static size_t sheet_identifier(const kdl_text_t *text)
{
    kdl_text_iter_t it = rmgui__kdl_text_iter(text);
    int32_t c;
    size_t n = 0;
    while ((c = rmgui__kdl_text_next(&it)) >= 0) {
        if (!((c >= 'a' && c <= 'z') || (n && ((c >= '0' && c <= '9') || c == '-'))))
            return 0;
        ++n;
    }
    return c == KDL_END ? n : 0;
}
/* Inside a style document's skins root. */
static int in_skins(const reader_t *r)
{
    return !r->palette_document && !r->sheets_document && r->depth &&
           same(r->frames[0].name, "skins");
}
static int named(const char *name, const char *const *names, size_t count)
{
    size_t i;
    for (i = 0; i < count; ++i) if (same(name,names[i])) return (int)i;
    return -1;
}
static int extension_string(reader_t *r, const kdl_text_t *text, style_value_t *out)
{
    frame_t *frame = &r->frames[r->depth - 1];
    size_t i;
    if (r->preflight) return 0;
    if (r->depth == 1) {
        if (r->extensions == NULL) return rmgui__style_fail(r->decode, "extension class requires registry");
        for (i = 0; i < r->extensions->class_count; ++i)
            if (rmgui__kdl_text_equal(text, r->extensions->classes[i].name)) {
                frame->extension_class = &r->extensions->classes[i];
                return 0;
            }
        return rmgui__style_fail(r->decode, "unknown extension class");
    }
    if (frame->extension_property != NULL &&
        frame->extension_property->kind == RMGUI_STYLE_EXT_ENUM) {
        for (i = 0; i < frame->extension_property->enum_count; ++i)
            if (rmgui__kdl_text_equal(text, frame->extension_property->enum_names[i])) {
                frame->extension_enum = (int)i;
                return 0;
            }
        return rmgui__style_fail(r->decode, "unknown extension enum value");
    }
    return rmgui__kdl_text_copy(text, out->name, sizeof out->name) == 0 ? 0 :
        rmgui__style_fail(r->decode, "invalid extension token name");
}
static int node_name(reader_t *r, frame_t *frame, const kdl_text_t *name)
{
    if (r->depth && same(r->frames[0].name, "class")) {
        const rmgui_style_ext_class_t *class_ = r->frames[0].extension_class;
        if (r->preflight) return 0;
        if (class_ != NULL && r->extensions != NULL) {
            size_t i;
            for (i = 0; i < class_->property_count; ++i) {
                const rmgui_style_ext_property_t *property_ =
                    &r->extensions->properties[class_->property_offset + i].property;
                if (rmgui__kdl_text_equal(name, property_->name)) {
                    frame->extension_property = property_;
                    return 0;
                }
            }
        }
    }
    return rmgui__kdl_text_copy(name, frame->name, sizeof frame->name);
}
static int scalar(reader_t *r, const kdl_atom_t *v, style_value_t *out)
{
    int extension = r->depth != 0 && !r->palette_document &&
                    same(r->frames[0].name, "class");
    int minimum = extension ? INT_MIN : -4096;
    int maximum = extension ? INT_MAX : 4096;
    memset(out,0,sizeof *out);
    if (v->kind == KDL_STRING) {
        out->kind=STYLE_VALUE_NAME;
        if (extension) return extension_string(r, &v->text, out);
        if (rmgui__kdl_text_copy(&v->text, out->name, sizeof out->name)==0) return 0;
    } else if (v->kind == KDL_INTEGER && v->integer >= minimum && v->integer <= maximum) {
        out->kind=STYLE_VALUE_INTEGER; out->integer=v->integer; return 0;
    }
    return rmgui__style_fail(r->decode,"invalid or out-of-range KDL value");
}
static int normalized(const char *raw, char out[STYLE_NAME_CAP])
{ return rmgui__style_normalized_name(raw,strlen(raw),out); }
static int single(reader_t *r, frame_t *f, style_value_t *v)
{
    if (f->argc != 1) return rmgui__style_fail(r->decode,"%s requires one value",f->name);
    *v=f->args[0];
    if (v->kind==STYLE_VALUE_NAME && normalized(f->args[0].name,v->name)!=0)
        return rmgui__style_fail(r->decode,"invalid style name");
    return 0;
}
static int color(reader_t *r, frame_t *f, style_value_t *v, int literal)
{
    unsigned i;
    memset(v,0,sizeof *v);
    if (!literal && f->argc==1 && f->args[0].kind==STYLE_VALUE_NAME) return single(r,f,v);
    if (literal && f->argc==1 && f->args[0].kind==STYLE_VALUE_NAME) {
        const char *s=f->args[0].name;
        size_t len=strlen(s);
        unsigned rgba=0;
        if (s[0]!='#' || (len!=7 && len!=9)) return rmgui__style_fail(r->decode,"invalid hex colour");
        for (i=1;i<len;++i) {
            unsigned c=(unsigned char)s[i], n;
            if (c>='0'&&c<='9') n=c-'0';
            else if(c>='a'&&c<='f') n=c-'a'+10;
            else if(c>='A'&&c<='F') n=c-'A'+10;
            else return rmgui__style_fail(r->decode,"invalid hex colour");
            rgba=(rgba<<4)|n;
        }
        if(len==7) rgba=(rgba<<8)|255u;
        v->kind=STYLE_VALUE_COLOR;
        v->color=(rmgui_color_t){(uint8_t)(rgba>>24),(uint8_t)(rgba>>16),(uint8_t)(rgba>>8),(uint8_t)rgba};
        return 0;
    }
    if(f->argc!=4) return rmgui__style_fail(r->decode,"colour requires four RGBA integers");
    for(i=0;i<4;++i) if(f->args[i].kind!=STYLE_VALUE_INTEGER || f->args[i].integer<0 || f->args[i].integer>255)
        return rmgui__style_fail(r->decode,"RGBA component out of range");
    v->kind=STYLE_VALUE_COLOR;
    v->color=(rmgui_color_t){(uint8_t)f->args[0].integer,(uint8_t)f->args[1].integer,(uint8_t)f->args[2].integer,(uint8_t)f->args[3].integer};
    return 0;
}
static int once(reader_t *r, unsigned *seen, unsigned bit)
{
    if(*seen & bit) return rmgui__style_fail(r->decode,"duplicate declaration");
    *seen |= bit; return 0;
}
static int state_selector(const char *text, uint8_t *out)
{
    static const char *const names[]={"normal","disabled","pressed","hover","selected","focused","default","inactive"};
    static const uint8_t bits[]={0,RMGUI_STYLE_STATE_DISABLED,RMGUI_STYLE_STATE_PRESSED,RMGUI_STYLE_STATE_HOVER,RMGUI_STYLE_STATE_SELECTED,RMGUI_STYLE_STATE_FOCUSED,RMGUI_STYLE_STATE_DEFAULT,RMGUI_STYLE_STATE_INACTIVE};
    char first[STYLE_NAME_CAP];
    const char *plus=strchr(text,'+');
    size_t len=plus?(size_t)(plus-text):strlen(text);
    int index;
    if(len==0 || len>=sizeof first) return -1;
    memcpy(first,text,len); first[len]=0;
    index=named(first,names,8);
    if(index<0 || (plus && (!same(plus+1,"inactive") || index==7))) return -1;
    *out=bits[index] | (plus?RMGUI_STYLE_STATE_INACTIVE:0); return 0;
}
/* One of the fourteen valid state sets: interaction 0..6, +7 if inactive. */
static unsigned state_slot(uint8_t states)
{
    unsigned slot = (states & RMGUI_STYLE_STATE_INACTIVE) ? 7u : 0u;
    unsigned bits = states & ~RMGUI_STYLE_STATE_INACTIVE & 0xffu;
    for (; bits; bits >>= 1) ++slot;
    return slot;
}
/* tint none | ROLE | ramp LOW HIGH | bevel EDGE FACE EDGE | R G B A */
static int skin_tint(reader_t *r, frame_t *f, rmgui_skin_t *out)
{
    style_value_t v;
    if(f->argc==3 && f->args[0].kind==STYLE_VALUE_NAME &&
       same(f->args[0].name,"ramp") && f->args[1].kind==STYLE_VALUE_NAME &&
       f->args[2].kind==STYLE_VALUE_NAME) {
        int low=named(f->args[1].name,rmgui__style_role_names,RMGUI_STYLE_ROLE_COUNT);
        int high=named(f->args[2].name,rmgui__style_role_names,RMGUI_STYLE_ROLE_COUNT);
        if(low<0 || high<0) return rmgui__style_fail(r->decode,"unknown tint ramp role");
        out->tint_kind=RMGUI_SKIN_TINT_ROLE_RAMP;
        out->tint_role=(uint8_t)high;
        out->tint=(rmgui_color_t){(uint8_t)low,0,0,255};
    } else if(f->argc==4 && f->args[0].kind==STYLE_VALUE_NAME &&
              same(f->args[0].name,"bevel") && f->args[1].kind==STYLE_VALUE_NAME &&
              f->args[2].kind==STYLE_VALUE_NAME && f->args[3].kind==STYLE_VALUE_NAME) {
        int a=named(f->args[1].name,rmgui__style_role_names,RMGUI_STYLE_ROLE_COUNT);
        int face=named(f->args[2].name,rmgui__style_role_names,RMGUI_STYLE_ROLE_COUNT);
        int b=named(f->args[3].name,rmgui__style_role_names,RMGUI_STYLE_ROLE_COUNT);
        if(a<0 || face<0 || b<0) return rmgui__style_fail(r->decode,"unknown tint bevel role");
        out->tint_kind=RMGUI_SKIN_TINT_ROLE_BEVEL;
        out->tint_role=(uint8_t)face;
        out->tint=(rmgui_color_t){(uint8_t)a,(uint8_t)b,0,255};
    } else if(f->argc==1 && f->args[0].kind==STYLE_VALUE_NAME) {
        int role=named(f->args[0].name,rmgui__style_role_names,RMGUI_STYLE_ROLE_COUNT);
        if(same(f->args[0].name,"none")) out->tint_kind=RMGUI_SKIN_TINT_NONE;
        else if(role>=0) { out->tint_kind=RMGUI_SKIN_TINT_ROLE; out->tint_role=(uint8_t)role; }
        else return rmgui__style_fail(r->decode,"unknown tint role");
    } else {
        if(color(r,f,&v,0)!=0 || v.kind!=STYLE_VALUE_COLOR) return -1;
        out->tint_kind=RMGUI_SKIN_TINT_LITERAL; out->tint=v.color;
    }
    return 0;
}
static int skin_child(reader_t *r, frame_t *f)
{
    static const char *const names[]={"source","insets","mode","tile-edges","tile-center","skip-center","tint"};
    frame_t *parent=&r->frames[1];
    int index=named(f->name,names,7);
    unsigned i;
    if(r->depth!=3 || f->children || f->props || index<0 || once(r,&parent->seen,1u<<index)!=0) return rmgui__style_fail(r->decode,"invalid skin child %s",f->name);
    if(index<=1) {
        if(f->argc!=4) return rmgui__style_fail(r->decode,"%s requires four integers",f->name);
        for(i=0;i<4;++i) if(f->args[i].kind!=STYLE_VALUE_INTEGER || f->args[i].integer<0) return rmgui__style_fail(r->decode,"invalid source/insets");
        if(index==0) r->skin.source=(rmgui_rect_t){f->args[0].integer,f->args[1].integer,f->args[2].integer,f->args[3].integer};
        else { r->skin.left=(uint16_t)f->args[0].integer; r->skin.top=(uint16_t)f->args[1].integer; r->skin.right=(uint16_t)f->args[2].integer; r->skin.bottom=(uint16_t)f->args[3].integer; }
    } else if(index==2) {
        static const char *const modes[] = {"nine-patch", "tile", "dropdown-patch"};
        int mode;
        if (f->argc != 1 || f->args[0].kind != STYLE_VALUE_NAME ||
            (mode = named(f->args[0].name, modes, 3)) < 0)
            return rmgui__style_fail(r->decode, "invalid skin mode");
        r->skin.mode = (uint8_t)mode;
    } else if(index<6) {
        uint8_t flag;
        if(f->argc!=1 || f->args[0].kind!=STYLE_VALUE_INTEGER || f->args[0].integer<0 || f->args[0].integer>1) return rmgui__style_fail(r->decode,"skin flag must be 0 or 1");
        flag=(uint8_t)f->args[0].integer;
        if(index==3) r->skin.tile_edges=flag;
        if(index==4) r->skin.tile_center=flag;
        if(index==5) r->skin.skip_center=flag;
    } else return skin_tint(r,f,&r->skin);
    return 0;
}
/* sheets { NAME tier=T } rows; names go to name storage once each. */
static int skin_sheet_end(reader_t *r, frame_t *f)
{
    size_t n = r->row_name_length, i;
    char *name;
    if (r->depth != 3 || f->argc || f->children || !f->seen)
        return rmgui__style_fail(r->decode, "a sheet row takes only tier=");
    if (r->sheet_tier < 50 || r->sheet_tier > 400)
        return rmgui__style_fail(r->decode, "invalid sheet tier");
    if (r->sheet_count == RMGUI_SKIN_MAX_SHEETS)
        return rmgui__style_fail(r->decode, "too many sheets");
    if (r->names == NULL || n >= r->names_capacity - r->names_count ||
        rmgui__kdl_text_copy(&r->row_name, r->names + r->names_count, n + 1) != 0)
        return rmgui__style_fail(r->decode, "skin name capacity exhausted");
    name = r->names + r->names_count;
    for (i = 0; i < r->sheet_count; ++i)
        if (same(r->sheet_table[i].name, name))
            return rmgui__style_fail(r->decode, "duplicate sheet %s", name);
    r->sheet_table[r->sheet_count++] = (skin_sheet_t){name, (uint16_t)r->sheet_tier};
    r->names_count += n + 1;
    return 0;
}
/* A part's sheets line picks its columns from the sheets block by name. */
static int part_sheet(reader_t *r, frame_t *f, const kdl_atom_t *value)
{
    size_t i = 0;
    if (f->argc == STYLE_MAX_ARGUMENTS)
        return rmgui__style_fail(r->decode, "KDL argument limit");
    if (value->kind != KDL_STRING)
        return rmgui__style_fail(r->decode, "sheets takes sheet names");
    if (!r->preflight) {
        while (i < r->sheet_count && !rmgui__kdl_text_equal(&value->text, r->sheet_table[i].name))
            ++i;
        if (i == r->sheet_count)
            return rmgui__style_fail(r->decode, "sheets names an undeclared sheet");
        r->part.column[f->argc] = (uint8_t)i;
    }
    ++f->argc;
    return 0;
}
/* STATE x y ...: one source position per column, in column order. */
static int skin_row(reader_t *r, frame_t *f, uint8_t states)
{
    skin_part_t *p = &r->part;
    unsigned k = p->columns ? p->columns : (unsigned)r->sheet_count;
    unsigned slot = state_slot(states), c;
    if (f->props || f->children)
        return rmgui__style_fail(r->decode, "state row %s takes positions only", f->name);
    if (!k) return rmgui__style_fail(r->decode, "state rows need a sheets block first");
    if (f->argc != 2u * k)
        return rmgui__style_fail(r->decode, "%s needs one x y per sheet", f->name);
    if (p->rows & (1u << slot))
        return rmgui__style_fail(r->decode, "duplicate state row %s", f->name);
    for (c = 0; c < f->argc; ++c)
        if (f->args[c].kind != STYLE_VALUE_INTEGER || f->args[c].integer < 0)
            return rmgui__style_fail(r->decode, "invalid source position");
    if (r->capacity - r->count < k) return rmgui__style_fail(r->decode, "skin capacity exhausted");
    p->rows |= (uint16_t)(1u << slot);
    for (c = 0; c < k; ++c) {
        const skin_sheet_t *sheet = &r->sheet_table[p->columns ? p->column[c] : c];
        rmgui_skin_t *s = &r->scratch[r->count++];
        memset(s, 0, sizeof *s);
        s->sheet = sheet->name;
        s->tier_percent = sheet->tier;
        s->states = states;
        s->source.x = f->args[2u * c].integer;
        s->source.y = f->args[2u * c + 1u].integer;
    }
    return 0;
}
/* draw, size, insets, tint, tints, sheets or a state row of a part. */
static int skin_part_child(reader_t *r, frame_t *f)
{
    static const char *const modes[] = {"nine-patch", "tile", "dropdown-patch"};
    static const char *const flags[] = {"tile-edges", "tile-center", "skip-center"};
    skin_part_t *p = &r->part;
    int index = named(f->name, skin_part_lines, 6), mode;
    unsigned i;
    uint8_t states;
    if (index < 0) {
        if (state_selector(f->name, &states) != 0)
            return rmgui__style_fail(r->decode, "unknown skin part line %s", f->name);
        return skin_row(r, f, states);
    }
    if (f->props || (f->children && index != 4) || once(r, &p->seen, 1u << index) != 0)
        return rmgui__style_fail(r->decode, "invalid skin part line %s", f->name);
    if (index == 0) {
        if (!f->argc || f->args[0].kind != STYLE_VALUE_NAME ||
            (mode = named(f->args[0].name, modes, 3)) < 0)
            return rmgui__style_fail(r->decode, "invalid skin mode");
        p->look.mode = (uint8_t)mode;
        for (i = 1; i < f->argc; ++i) {
            int flag = f->args[i].kind == STYLE_VALUE_NAME ? named(f->args[i].name, flags, 3) : -1;
            uint8_t *bit = flag == 0 ? &p->look.tile_edges :
                           flag == 1 ? &p->look.tile_center : &p->look.skip_center;
            if (flag < 0 || *bit) return rmgui__style_fail(r->decode, "invalid or repeated draw flag");
            *bit = 1;
        }
    } else if (index <= 2) {
        int *values = index == 1 ? p->size : p->insets;
        if (!f->argc) return rmgui__style_fail(r->decode, "%s requires integers", f->name);
        for (i = 0; i < f->argc; ++i) {
            if (f->args[i].kind != STYLE_VALUE_INTEGER || f->args[i].integer < 0)
                return rmgui__style_fail(r->decode, "invalid %s", f->name);
            values[i] = f->args[i].integer;
        }
        *(index == 1 ? &p->size_count : &p->insets_count) = f->argc;
    } else if (index == 3) {
        return skin_tint(r, f, &p->look);
    } else if (index == 4) {
        if (f->argc) return rmgui__style_fail(r->decode, "tints takes state lines");
    } else {
        if (!f->argc || p->rows)
            return rmgui__style_fail(r->decode, "sheets names sheets before the state rows");
        p->columns = f->argc;
    }
    return 0;
}
/* tints { STATE TINT }: a state's tint instead of the part's. */
static int skin_tint_entry(reader_t *r, frame_t *f)
{
    skin_part_t *p = &r->part;
    uint8_t states;
    unsigned slot;
    if (!same(r->frames[3].name, "tints") || f->props || f->children ||
        state_selector(f->name, &states) != 0)
        return rmgui__style_fail(r->decode, "invalid tints line %s", f->name);
    slot = state_slot(states);
    if (p->tinted & (1u << slot))
        return rmgui__style_fail(r->decode, "duplicate tints line %s", f->name);
    p->tinted |= (uint16_t)(1u << slot);
    return skin_tint(r, f, &p->tints[slot]);
}
/* A part's declarations take its draw, size, insets and tints. A single
 * size pair or one or four insets give the first column, scaled by tier. */
static int skin_part_end(reader_t *r, frame_t *f)
{
    const skin_part_t *p = &r->part;
    int target = named(r->frames[1].name, rmgui__skin_target_names, RMGUI_SKIN_TARGET_COUNT);
    int part = named(f->name, rmgui__skin_part_names, RMGUI_SKIN_PART_COUNT);
    unsigned k = p->columns ? p->columns : (unsigned)r->sheet_count, base, j;
    size_t i;
    if (target < 0 || part < 0 || f->argc || f->props)
        return rmgui__style_fail(r->decode, "invalid skin target/part");
    if ((p->seen & (PART_DRAW | PART_SIZE)) != (PART_DRAW | PART_SIZE) || !p->rows)
        return rmgui__style_fail(r->decode, "%s needs draw, size and a state row", f->name);
    if (p->tinted & ~p->rows)
        return rmgui__style_fail(r->decode, "tints names a state without a row");
    if (p->size_count != 2u && p->size_count != 2u * k)
        return rmgui__style_fail(r->decode, "size takes one pair or one per sheet");
    if (p->insets_count > 1u && p->insets_count != 4u && p->insets_count != 4u * k)
        return rmgui__style_fail(r->decode, "insets takes 1, 4 or 4 per sheet values");
    if (p->look.mode == RMGUI_SKIN_TILE && ((p->seen & PART_INSETS) || p->look.tile_edges ||
                                            p->look.tile_center || p->look.skip_center))
        return rmgui__style_fail(r->decode, "tile rejects insets and patch flags");
    base = r->scratch[p->first].tier_percent;
    for (i = p->first; i < r->count; ++i) {
        rmgui_skin_t *s = &r->scratch[i];
        unsigned c = (unsigned)((i - p->first) % k), tier = s->tier_percent;
        unsigned slot = state_slot(s->states);
        const rmgui_skin_t *tint = (p->tinted >> slot) & 1u ? &p->tints[slot] : &p->look;
        uint16_t *sides[4];
        s->target = (uint8_t)target;
        s->part = (uint8_t)part;
        s->mode = p->look.mode;
        s->tile_edges = p->look.tile_edges;
        s->tile_center = p->look.tile_center;
        s->skip_center = p->look.skip_center;
        if (p->size_count == 2u) {
            s->source.w = rmgui__skin_scaled(p->size[0], tier, base);
            s->source.h = rmgui__skin_scaled(p->size[1], tier, base);
        } else {
            s->source.w = p->size[2u * c];
            s->source.h = p->size[2u * c + 1u];
        }
        sides[0] = &s->left; sides[1] = &s->top; sides[2] = &s->right; sides[3] = &s->bottom;
        for (j = 0; j < 4u && p->insets_count; ++j)
            *sides[j] = (uint16_t)(p->insets_count == 1u ? rmgui__skin_scaled(p->insets[0], tier, base) :
                                   p->insets_count == 4u ? rmgui__skin_scaled(p->insets[j], tier, base) :
                                   p->insets[4u * c + j]);
        s->tint_kind = tint->tint_kind;
        s->tint_role = tint->tint_role;
        s->tint = tint->tint;
        if (!rmgui__skin_valid(s))
            return rmgui__style_fail(r->decode, "invalid skin tuple or bounds");
    }
    return 0;
}
static int skin_flat_end(reader_t *r, frame_t *f)
{
    int target,part;
    if(f->argc!=3 ||
       f->args[0].kind!=STYLE_VALUE_NAME || f->args[1].kind!=STYLE_VALUE_NAME || f->args[2].kind!=STYLE_VALUE_NAME ||
       (f->seen & 0x305u)!=0x305u) return rmgui__style_fail(r->decode,"incomplete skin declaration");
    target=named(f->args[0].name,rmgui__skin_target_names,RMGUI_SKIN_TARGET_COUNT);
    part=named(f->args[1].name,rmgui__skin_part_names,RMGUI_SKIN_PART_COUNT);
    if(target<0 || part<0 || state_selector(f->args[2].name,&r->skin.states)!=0) return rmgui__style_fail(r->decode,"invalid skin target/part/state");
    r->skin.target=(uint8_t)target; r->skin.part=(uint8_t)part;
    if(r->skin.mode==RMGUI_SKIN_TILE && (f->seen & 0x3au)) return rmgui__style_fail(r->decode,"tile rejects insets and patch flags");
    if(!rmgui__skin_valid(&r->skin)) return rmgui__style_fail(r->decode,"invalid skin tuple or bounds");
    if(r->count>=r->capacity) return rmgui__style_fail(r->decode,"skin capacity exhausted");
    r->scratch[r->count++]=r->skin; return 0;
}
/* Schema 3 has skin rows; schema 4 adds a sheets block and target objects
 * of part objects. Children end before their parents. */
static int skin_end(reader_t *r, frame_t *f)
{
    const char *group = r->frames[1].name;
    if (r->depth == 2) {
        if (same(f->name, "skin")) return skin_flat_end(r, f);
        if (f->argc || f->props)
            return rmgui__style_fail(r->decode, "%s takes no values", f->name);
        if (same(f->name, "sheets")) return once(r, &r->frames[0].seen, 1u);
        if (named(f->name, rmgui__skin_target_names, RMGUI_SKIN_TARGET_COUNT) < 0)
            return rmgui__style_fail(r->decode, "unknown skin target %s", f->name);
        return 0;
    }
    if (same(group, "skin"))
        return r->depth == 3 ? skin_child(r, f) :
               rmgui__style_fail(r->decode, "invalid skin child %s", f->name);
    if (same(group, "sheets"))
        return r->depth == 3 ? skin_sheet_end(r, f) :
               rmgui__style_fail(r->decode, "sheet rows take no children");
    if (r->depth == 3) return skin_part_end(r, f);
    if (r->depth == 4) return skin_part_child(r, f);
    return skin_tint_entry(r, f);
}
static int palette_end(reader_t *r, frame_t *f)
{
    style_value_t v;
    int index;
    if(r->depth==2 && (same(f->name,"roles") || same(f->name,"syntax"))) {
        unsigned bit=same(f->name,"roles")?1u:2u;
        if(f->argc || f->props || once(r,&r->frames[0].seen,bit)!=0) return rmgui__style_fail(r->decode,"invalid palette overlay block");
        return 0;
    }
    if(f->props || f->children || color(r,f,&v,1)!=0) return rmgui__style_fail(r->decode,"invalid palette colour");
    if(r->depth==2 && strlen(f->name)==6 && strncmp(f->name,"base0",5)==0) {
        char c=f->name[5];
        index=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;
        if(index<0 || (r->slots & (1u<<index))) return rmgui__style_fail(r->decode,"duplicate or invalid Base16 slot");
        r->slots |= (uint16_t)(1u<<index); r->palette.base[index]=v.color; return 0;
    }
    if(r->depth==3 && same(r->frames[1].name,"roles")) {
        const rmgui_style_field_t *row;
        char name[STYLE_NAME_CAP];
        index=named(f->name,rmgui__style_role_names,RMGUI_STYLE_ROLE_COUNT);
        if(index<0 || (r->palette.role_mask & (1u<<index)) || normalized(f->name,name)!=0) return rmgui__style_fail(r->decode,"duplicate or unknown palette role");
        row=rmgui__style_schema_find(RMGUI_STYLE_SECTION_COLORS,name);
        if(row==NULL) return rmgui__style_fail(r->decode,"invalid palette role");
        (void)rmgui_style_field_set_color(&r->decode->candidate,row,v.color);
        r->palette.roles=r->decode->candidate.colors;
        r->palette.role_mask |= (uint16_t)(1u<<index); return 0;
    }
    if(r->depth==3 && same(r->frames[1].name,"syntax")) {
        index=named(f->name,rmgui__style_syntax_names,RMGUI_STYLE_SYNTAX_COUNT);
        if(index<=0 || (r->palette.syntax_mask & (1u<<index))) return rmgui__style_fail(r->decode,"duplicate or unknown syntax role");
        r->palette.syntax_mask |= (uint16_t)(1u<<index); r->palette.syntax[index]=v.color; return 0;
    }
    return rmgui__style_fail(r->decode,"unknown palette entry %s",f->name);
}
static rmgui_style_section_t token_group(const char *name)
{
    if(same(name,"spacing")) return RMGUI_STYLE_SECTION_SPACING;
    if(same(name,"colors")) return RMGUI_STYLE_SECTION_COLORS;
    if(same(name,"font_size_delta")) return RMGUI_STYLE_SECTION_FONT_SIZE_DELTA;
    return RMGUI_STYLE_SECTION_COUNT;
}
static int style_end(reader_t *r, frame_t *f)
{
    char root[STYLE_NAME_CAP], field[STYLE_NAME_CAP];
    rmgui_style_section_t section;
    style_value_t v;
    if(normalized(r->frames[0].name,root)!=0 || normalized(f->name,field)!=0) return rmgui__style_fail(r->decode,"invalid style name");
    section=token_group(root);
    if(section==RMGUI_STYLE_SECTION_COUNT) section=rmgui__style_template_section(root);
    if(section==RMGUI_STYLE_SECTION_COUNT) return rmgui__style_fail(r->decode,"unknown style section %s",root);
    if(f->props) return rmgui__style_fail(r->decode,"unexpected style properties");
    if(r->depth==2 && section==RMGUI_STYLE_SECTION_DESKTOP && (same(field,"cursor_palette") || same(field,"start_orb_palette"))) {
        if(f->argc) return rmgui__style_fail(r->decode,"indexed palette takes children only");
        return 0;
    }
    if(r->depth==3 && section==RMGUI_STYLE_SECTION_DESKTOP) {
        char parent[STYLE_NAME_CAP];
        size_t len;
        unsigned count;
        if(normalized(r->frames[1].name,parent)!=0) return rmgui__style_fail(r->decode,"invalid indexed palette name");
        count=same(parent,"cursor_palette")?4:same(parent,"start_orb_palette")?6:0;
        if(!count || field[0]<'0' || field[0]>='0'+(int)count || field[1]) return rmgui__style_fail(r->decode,"invalid indexed palette entry");
        len=strlen(parent); parent[len]='_'; parent[len+1]=field[0]; parent[len+2]=0;
        memcpy(field,parent,len+3);
    } else if(r->depth!=2) return rmgui__style_fail(r->decode,"invalid style hierarchy");
    if(r->depth==2) {
        const rmgui_style_field_t *row=rmgui__style_schema_find(section,field);
        if(row!=NULL && (row->flags&RMGUI_STYLE_FIELD_PALETTE)!=0u) return rmgui__style_fail(r->decode,"unknown style field %s",f->name);
    }
    if(f->children) return rmgui__style_fail(r->decode,"style row takes no children");
    if(rmgui__style_field_shape(section,field)==STYLE_FIELD_COLOR) {
        if(color(r,f,&v,0)!=0) return -1;
    } else if(single(r,f,&v)!=0) return -1;
    return rmgui__style_decode_set(r->decode,section,field,&v);
}
static int extension_state(reader_t *r, const frame_t *frame, uint8_t *state)
{
    if (!same(frame->name, "state") || frame->argc != 1 || frame->props ||
        frame->args[0].kind != STYLE_VALUE_NAME ||
        state_selector(frame->args[0].name, state) != 0 || *state == 0 ||
        (*state & (*state - 1u)) != 0)
        return rmgui__style_fail(r->decode, "invalid extension state");
    return 0;
}

static int extension_end(reader_t *r, frame_t *f)
{
    const frame_t *root = &r->frames[0];
    const rmgui_style_ext_class_t *class_;
    const rmgui_style_ext_property_t *property_;
    rmgui_style_ext_value_t value = {0};
    style_value_t rgba;
    uint8_t state = 0;
    if (r->extensions == NULL || r->decode->schema_version < 3 ||
        root->argc != 1 || root->props ||
        root->args[0].kind != STYLE_VALUE_NAME)
        return rmgui__style_fail(r->decode, "invalid or unsupported extension class");
    class_ = root->extension_class;
    if (class_ == NULL)
        return rmgui__style_fail(r->decode, "unknown extension class");
    if (r->depth == 1)
        return 0;
    if (r->depth == 2 && same(f->name, "state"))
        return extension_state(r, f, &state);
    if (r->depth == 3) {
        if (extension_state(r, &r->frames[1], &state) != 0)
            return -1;
    } else if (r->depth != 2) {
        return rmgui__style_fail(r->decode, "invalid extension hierarchy");
    }
    if (f->props || f->children)
        return rmgui__style_fail(r->decode, "extension property takes values only");
    property_ = f->extension_property;
    if (property_ == NULL)
        return rmgui__style_fail(r->decode, "unknown extension property");
    value.kind = property_->kind;
    if (property_->kind == RMGUI_STYLE_EXT_ENUM) {
        if (f->argc != 1 || f->args[0].kind != STYLE_VALUE_NAME)
            return rmgui__style_fail(r->decode, "extension enum requires a name");
        value.integer = f->extension_enum;
    } else if (f->argc == 1 && f->args[0].kind == STYLE_VALUE_NAME &&
               f->args[0].name[0] != '#') {
        const char *name = f->args[0].name;
        value.kind = RMGUI_STYLE_EXT_REFERENCE;
        value.reference = rmgui_style_schema_path(name);
        if (value.reference == NULL && property_->kind != RMGUI_STYLE_EXT_COLOR)
            value.reference = rmgui_style_schema_find("spacing", name);
        if (value.reference == NULL && property_->kind != RMGUI_STYLE_EXT_LENGTH)
            value.reference = rmgui_style_schema_find("colors", name);
    } else if (property_->kind == RMGUI_STYLE_EXT_COLOR) {
        if (color(r, f, &rgba, 1) != 0)
            return -1;
        value.color = rgba.color;
    } else {
        if (f->argc != 1 || f->args[0].kind != STYLE_VALUE_INTEGER)
            return rmgui__style_fail(r->decode, "extension property requires an integer");
        value.integer = f->args[0].integer;
    }
    if (rmgui_style_ext_author(r->extensions, class_->name,
                              property_->name, state, &value) != 0)
        return rmgui__style_fail(r->decode, "invalid extension value");
    return 0;
}

/* Manifest rows: sheet "name" tier=... width=... height=... bytes=... */
static int sheet_argument(reader_t *r, frame_t *f, const kdl_atom_t *value)
{
    size_t n;
    if (f->argc || value->kind != KDL_STRING)
        return rmgui__style_fail(r->decode, "sheet requires one name");
    if ((n = sheet_identifier(&value->text)) == 0)
        return rmgui__style_fail(r->decode, "invalid sheet identifier");
    f->argc = 1;
    r->row_name = value->text;
    r->row_name_length = n;
    return 0;
}
static int sheet_property(reader_t *r, frame_t *f, const char *name, const kdl_atom_t *value)
{
    static const char *const names[] = {"tier", "width", "height", "bytes"};
    int index = named(name, names, 4);
    if (r->depth != 1 || !same(f->name, "sheet") || index < 0)
        return rmgui__style_fail(r->decode, "property not permitted here");
    if (once(r, &f->seen, 1u << index) != 0) return -1;
    if (value->kind != KDL_INTEGER)
        return rmgui__style_fail(r->decode, "sheet %s requires an integer", name);
    if (index == 0) r->row.tier_percent = value->integer;
    else if (index == 1) r->row.width = value->integer;
    else if (index == 2) r->row.height = value->integer;
    else r->row_bytes = value->integer;
    return 0;
}
/* Without row storage a row is only counted; names are compared when stored. */
static int sheet_end(reader_t *r, frame_t *f)
{
    rmgui_skin_sheet_t *row = &r->row;
    size_t n = r->row_name_length, i;
    if (!same(f->name, "sheet")) return rmgui__style_fail(r->decode, "unknown manifest node %s", f->name);
    if (f->argc != 1 || f->seen != 15u) return rmgui__style_fail(r->decode, "incomplete sheet row");
    if (row->tier_percent < 50 || row->tier_percent > 400 || row->width < 1 || row->width > 4096 ||
        row->height < 1 || row->height > 4096 || row->width * row->height * 4 != r->row_bytes)
        return rmgui__style_fail(r->decode, "invalid sheet tier, size or byte count");
    if (r->rows_count == RMGUI_SKIN_MAX_SHEETS) return rmgui__style_fail(r->decode, "too many sheets");
    if (r->rows != NULL) {
        char *name = r->names + r->names_count;
        if (r->rows_count >= r->rows_capacity || n >= r->names_capacity - r->names_count ||
            rmgui__kdl_text_copy(&r->row_name, name, n + 1) != 0)
            return rmgui__style_fail(r->decode, "sheet capacity exhausted");
        for (i = 0; i < r->rows_count; ++i)
            if (same(r->rows[i].name, name)) return rmgui__style_fail(r->decode, "duplicate sheet %s", name);
        row->name = name;
        r->rows[r->rows_count] = *row;
    }
    ++r->rows_count;
    r->names_count += n + 1;
    return 0;
}

static int root_end(reader_t *r, frame_t *f)
{
    style_decode_t *d=r->decode;
    char name[STYLE_NAME_CAP];
    if(same(f->name,"schema")) {
        if(d->schema_seen || f->argc!=1 || f->props || f->children || f->args[0].kind!=STYLE_VALUE_INTEGER ||
           f->args[0].integer<2 || f->args[0].integer>(int)RMGUI_STYLE_SCHEMA_VERSION) return rmgui__style_fail(d,"invalid or unknown schema version");
        d->schema_seen=1; d->schema_version=(uint8_t)f->args[0].integer; return 0;
    }
    if(r->sheets_document) return sheet_end(r,f);
    if(same(f->name,"scheme")) {
        rmgui_style_scheme_t scheme;
        if(r->palette_document || d->scheme_seen || f->argc!=1 || f->props || f->children || f->args[0].kind!=STYLE_VALUE_NAME ||
           normalized(f->args[0].name,name)!=0 || rmgui__style_scheme_find(name,&scheme)!=0) return rmgui__style_fail(d,"invalid or unknown scheme");
        d->scheme_seen=1; d->scheme=(uint8_t)scheme; return 0;
    }
    if(r->preflight) return 0;
    if(!r->palette_document && same(f->name,"class")) return extension_end(r,f);
    if(f->argc) return rmgui__style_fail(d,"root takes no arguments");
    if(r->palette_document) {
        if(!same(f->name,"palette") || f->props || ++r->roots!=1) return rmgui__style_fail(d,"expected one palette root");
        return 0;
    }
    if(same(f->name,"skins")) {
        if(f->props || once(r,&r->roots,1u)!=0) return rmgui__style_fail(d,"invalid skins root");
        return 0;
    }
    if(normalized(f->name,name)!=0 || (token_group(name)==RMGUI_STYLE_SECTION_COUNT && rmgui__style_template_section(name)==RMGUI_STYLE_SECTION_COUNT)) return rmgui__style_fail(d,"unknown style root %s",f->name);
    if(f->props && token_group(name)!=RMGUI_STYLE_SECTION_SPACING && token_group(name)!=RMGUI_STYLE_SECTION_FONT_SIZE_DELTA) return rmgui__style_fail(d,"unexpected root properties");
    if(d->schema_version==2 && (same(name,"progress") || same(name,"scrollbar"))) return rmgui__style_fail(d,"schema 2 forbids new classes");
    return 0;
}
static int end_node(reader_t *r)
{
    frame_t *f=&r->frames[r->depth-1];
    if(r->depth==1) return root_end(r,f);
    /* The preflight sizes storage: declarations and sheet name bytes. */
    if(r->preflight) {
        if(in_skins(r)) {
            if(r->depth==2 && same(f->name,"skin")) ++r->count;
            else if(r->depth==3 && same(r->frames[1].name,"sheets")) r->names_count+=r->row_name_length+1;
            else if(r->depth==4 && named(f->name,skin_part_lines,6)<0) r->count+=f->argc/2;
        }
        return 0;
    }
    if(r->sheets_document) return rmgui__style_fail(r->decode,"sheet rows take no children");
    if(r->palette_document) return palette_end(r,f);
    if(same(r->frames[0].name,"class")) return extension_end(r,f);
    if(same(r->frames[0].name,"skins")) return skin_end(r,f);
    return style_end(r,f);
}
static int property(reader_t *r, frame_t *f, const kdl_text_t *key, const kdl_atom_t *value)
{
    int is_skin = in_skins(r) && r->depth==2 && same(f->name,"skin");
    int is_sheet = in_skins(r) && r->depth==3 && same(r->frames[1].name,"sheets");
    style_value_t v;
    char name[STYLE_NAME_CAP],root[STYLE_NAME_CAP];
    if (rmgui__kdl_text_copy(key,name,sizeof name)!=0)
        return rmgui__style_fail(r->decode,"invalid KDL property");
    f->props = 1;
    if (r->sheets_document) return sheet_property(r, f, name, value);
    /* A sheet is validated and then written directly to caller work storage. */
    if (is_skin && same(name,"sheet")) {
        size_t n, capacity = r->names_capacity - r->names_count;
        if (once(r,&f->seen,0x100u)!=0 || value->kind!=KDL_STRING ||
            (n = sheet_identifier(&value->text)) == 0)
            return rmgui__style_fail(r->decode,"invalid sheet identifier");
        if (r->preflight) {
            r->names_count += n+1;
            return 0;
        }
        if (!r->names || n>=capacity ||
            rmgui__kdl_text_copy(&value->text, r->names+r->names_count, n+1)!=0)
            return rmgui__style_fail(r->decode,"skin name capacity exhausted");
        r->skin.sheet = r->names+r->names_count;
        r->names_count += n+1;
        return 0;
    }
    if(scalar(r,value,&v)!=0) return -1;
    if(r->preflight) return 0;
    if(is_sheet) {
        if(!same(name,"tier") || v.kind!=STYLE_VALUE_INTEGER) return rmgui__style_fail(r->decode,"invalid sheet tier");
        if(once(r,&f->seen,1u)!=0) return -1;
        r->sheet_tier=v.integer; return 0;
    }
    if(is_skin) {
        if(same(name,"tier")) {
            if(once(r,&f->seen,0x200u)!=0 || v.kind!=STYLE_VALUE_INTEGER || v.integer<0) return rmgui__style_fail(r->decode,"invalid skin tier");
            r->skin.tier_percent=(uint16_t)v.integer; return 0;
        }
        return rmgui__style_fail(r->decode,"unknown skin property");
    }
    if(!r->palette_document && r->depth==1 && normalized(f->name,root)==0 && normalized(name,name)==0 &&
       (token_group(root)==RMGUI_STYLE_SECTION_SPACING || token_group(root)==RMGUI_STYLE_SECTION_FONT_SIZE_DELTA)) {
        if(v.kind==STYLE_VALUE_NAME && normalized(v.name,v.name)!=0) return rmgui__style_fail(r->decode,"invalid property value name");
        return rmgui__style_decode_set(r->decode,token_group(root),name,&v);
    }
    return rmgui__style_fail(r->decode,"property not permitted here");
}
static int annotation(kdl_input_t *in, int *present)
{
    kdl_atom_t type;
    *present = in->ch == '(';
    if (!*present) return 0;
    rmgui__kdl_next(in);
    if (rmgui__kdl_node_space(in) < 0 || rmgui__kdl_atom(in, &type) != 0) return -1;
    if (type.kind != KDL_STRING) return rmgui__kdl_error(in, "expected KDL annotation name");
    if (rmgui__kdl_node_space(in) < 0) return -1;
    if (in->ch != ')') return rmgui__kdl_error(in, "expected KDL annotation closer");
    rmgui__kdl_next(in);
    return rmgui__kdl_node_space(in) < 0 ? -1 : 0;
}

/* Look through node space for '=' only once. If this is an argument, that
 * whitespace is the separator for the next entry. */
static int entry(reader_t *r, frame_t *f, int *space)
{
    kdl_input_t *in = &r->input;
    kdl_atom_t first;
    int annotated;
    r->site = in->site;
    if (annotation(in, &annotated) != 0 || rmgui__kdl_atom(in, &first) != 0) return -1;
    *space = rmgui__kdl_node_space(in);
    if (*space < 0) return -1;
    if (in->ch == '=') {
        kdl_atom_t value;
        if (annotated || first.kind != KDL_STRING)
            return rmgui__kdl_error(in, "expected KDL property name");
        rmgui__kdl_next(in);
        if (rmgui__kdl_node_space(in) < 0) return -1;
        r->site = in->site;
        if (annotation(in, &annotated) != 0 || rmgui__kdl_atom(in, &value) != 0) return -1;
        if (f != NULL) {
            if (annotated) return rmgui__style_fail(r->decode, "KDL annotations are not supported");
            if (property(r, f, &first.text, &value) != 0) return -1;
        }
        *space = rmgui__kdl_node_space(in);
        return *space < 0 ? -1 : 0;
    }
    if (f == NULL) return 0;
    if (annotated) return rmgui__style_fail(r->decode, "KDL annotations are not supported");
    if (r->sheets_document && r->depth == 1 && same(f->name, "sheet"))
        return sheet_argument(r, f, &first);
    if (r->depth == 4 && in_skins(r) && same(f->name, "sheets"))
        return part_sheet(r, f, &first);
    if (f->argc == STYLE_MAX_ARGUMENTS)
        return rmgui__style_fail(r->decode, "KDL argument limit");
    return scalar(r, &first, &f->args[f->argc++]);
}

static int slashdash(kdl_input_t *in)
{
    if (!rmgui__kdl_starts(in, '/', '-')) return 0;
    rmgui__kdl_next(in);
    rmgui__kdl_next(in);
    return rmgui__kdl_line_space(in) == 0 ? 1 : -1;
}

static int nodes(reader_t *r, unsigned level, int kept);

static int node(reader_t *r, unsigned level, int kept)
{
    kdl_input_t *in = &r->input;
    kdl_site_t site = in->site;
    kdl_atom_t name;
    frame_t *f = NULL;
    int annotated, space, blocks = 0, live_block = 0;
    if (level >= STYLE_MAX_DEPTH) return rmgui__kdl_error(in, "KDL node depth limit");
    if (annotation(in, &annotated) != 0 || rmgui__kdl_atom(in, &name) != 0) return -1;
    r->site = site;
    if (name.kind != KDL_STRING) return rmgui__style_fail(r->decode, "expected KDL node name");
    if (kept) {
        if (annotated) return rmgui__style_fail(r->decode, "KDL annotations are not supported");
        f = &r->frames[r->depth];
        memset(f,0,sizeof *f);
        /* A sheets row's name is the sheet's, without a length limit. */
        if (r->depth == 2 && in_skins(r) && same(r->frames[1].name, "sheets")) {
            r->row_name = name.text;
            r->row_name_length = sheet_identifier(&name.text);
            if (!r->row_name_length) return rmgui__style_fail(r->decode, "invalid sheet identifier");
        } else if (node_name(r,f,&name.text)!=0) return rmgui__style_fail(r->decode,"invalid KDL name");
        if (r->depth) r->frames[r->depth-1].children = 1;
        ++r->depth;
        if (r->sheets_document && r->depth == 1) {
            memset(&r->row, 0, sizeof r->row);
            r->row_bytes = 0;
        }
        if (!r->preflight && in_skins(r)) {
            if (r->decode->schema_version<3) return rmgui__style_fail(r->decode,"schema 2 forbids skins");
            if (!r->accept_skins) return rmgui__style_fail(r->decode,"skins require rmgui_style_decode_with_assets_kdl");
            if (r->depth==2) {
                memset(&r->skin,0,sizeof r->skin);
                if (!same(f->name,"skin") && r->decode->schema_version<4)
                    return rmgui__style_fail(r->decode,"schema 3 skins take only skin rows");
            } else if (r->depth==3 && !same(r->frames[1].name,"skin") &&
                       !same(r->frames[1].name,"sheets")) {
                memset(&r->part,0,sizeof r->part);
                r->part.first=r->count;
            }
        }
    }
    space = rmgui__kdl_node_space(in);
    if (space < 0) return -1;
    for (;;) {
        int skip = slashdash(in);
        if (skip < 0) return -1;
        if (in->ch == '{') {
            if (!skip && live_block) return rmgui__kdl_error(in, "extra KDL children block");
            blocks = 1;
            live_block |= !skip;
            rmgui__kdl_next(in);
            if (nodes(r, level + 1, kept && !skip) != 0) return -1;
            space = rmgui__kdl_node_space(in);
            if (space < 0) return -1;
        } else {
            if (!skip && (in->ch == KDL_END || in->ch == '\n' || in->ch == ';' ||
                         (level && in->ch == '}') || rmgui__kdl_starts(in, '/', '/')))
                break;
            if (blocks) return rmgui__kdl_error(in, "unexpected KDL entry after children block");
            if (!space && !skip) return rmgui__kdl_error(in, "expected KDL entry separator");
            if (entry(r, skip ? NULL : f, &space) != 0) return -1;
        }
    }
    if (in->ch == ';' || in->ch == '\n') rmgui__kdl_next(in);
    if (f != NULL) {
        r->site = site;
        if (end_node(r) != 0) return -1;
        --r->depth;
    }
    return 0;
}

static int nodes(reader_t *r, unsigned level, int kept)
{
    kdl_input_t *in = &r->input;
    for (;;) {
        int skip;
        if (rmgui__kdl_line_space(in) != 0) return -1;
        if (in->ch == KDL_END)
            return level ? rmgui__kdl_error(in, "unterminated KDL children block") : 0;
        if (in->ch == '}') {
            if (!level) return rmgui__kdl_error(in, "unmatched KDL children closer");
            rmgui__kdl_next(in);
            return 0;
        }
        skip = slashdash(in);
        if (skip < 0 || node(r, level, kept && !skip) != 0) return -1;
    }
}

static int parse(reader_t *r)
{
    style_decode_t *d = r->decode;
    if (nodes(r, 0, 1) == 0) return 0;
    if (r->input.error != NULL)
        return rmgui__style_fail(d, "line %zu, column %zu: %s",
                                 r->input.site.line, r->input.site.column, r->input.error);
    if (d->error != NULL && d->error_cap != 0) {
        char prefix[2 * sizeof(size_t) * CHAR_BIT + 17];
        size_t n = (size_t)snprintf(prefix, sizeof prefix, "line %zu, column %zu: ",
                                     r->site.line, r->site.column);
        size_t m = strlen(d->error), capacity = d->error_cap - 1;
        if (n > capacity) n = capacity;
        if (m > capacity - n) m = capacity - n;
        memmove(d->error + n, d->error, m);
        memcpy(d->error, prefix, n);
        d->error[n + m] = '\0';
    }
    return -1;
}
static void reader_begin(reader_t *r, style_decode_t *d, const char *text, size_t length)
{
    memset(r,0,sizeof *r);
    r->decode=d;
    rmgui__kdl_begin(&r->input, text, length);
}
static int preflight(reader_t *r, style_decode_t *d, const char *text, size_t length,
                     size_t max_bytes, int palette_document, char *error, size_t error_cap)
{
    rmgui__style_decode_begin(d,RMGUI_STYLE_SCHEME_DEFAULT,error,error_cap);
    if(max_bytes==0) max_bytes=RMGUI_STYLE_DEFAULT_MAX_BYTES;
    if(text==NULL || length>max_bytes || length>(size_t)PTRDIFF_MAX)
        return rmgui__style_fail(d,"missing or oversized KDL text");
    reader_begin(r,d,text,length); r->preflight=1; r->palette_document=palette_document;
    if(parse(r)!=0) return -1;
    if(!d->schema_seen || (palette_document && d->schema_version!=3)) return rmgui__style_fail(d,"missing or mismatched schema");
    return 0;
}
static int skin_storage_valid(const rmgui_style_kdl_skin_storage_t *storage,
                              const rmgui_skin_set_t *set)
{
    return (storage->entries ? set != NULL : storage->capacity == 0) &&
           (storage->names ? set != NULL : storage->names_capacity == 0);
}

static void skin_sift(rmgui_skin_t *entries, size_t root, size_t count)
{
    size_t start = root;
    rmgui_skin_t entry = entries[root];
    while (root < count / 2) {
        size_t child = 2 * root + 1;
        if (child + 1 < count && rmgui__skin_compare(&entries[child], &entries[child + 1]) < 0)
            ++child;
        if (rmgui__skin_compare(&entry, &entries[child]) >= 0) break;
        entries[root] = entries[child];
        root = child;
    }
    if (root != start) entries[root] = entry;
}

static void sort_skins(rmgui_skin_t *entries, size_t count)
{
    size_t i = count / 2;
    while (i) skin_sift(entries, --i, count);
    while (count > 1) {
        rmgui_skin_t last = entries[--count];
        entries[count] = entries[0];
        entries[0] = last;
        skin_sift(entries, 0, count);
    }
}

static void publish_skin_storage(const reader_t *r,
                                 const rmgui_style_kdl_skin_storage_t *storage)
{
    size_t i;
    if (r->names_count) memcpy(storage->names, r->names, r->names_count);
    for (i = 0; i < r->count; ++i) {
        rmgui_skin_t *entry = &storage->entries[i];
        *entry = r->scratch[i];
        entry->sheet = storage->names + (entry->sheet - r->names);
    }
}

static int decode_style(const char *text, size_t length, size_t max_bytes,
                    const rmgui_style_palette_t *palette,
                    rmgui_style_snapshot_t *out, rmgui_style_palette_refs_t *refs_out,
                    const rmgui_style_kdl_skin_storage_t *skin_storage,
                    const rmgui_style_kdl_skin_storage_t *skin_work,
                    rmgui_skin_set_t *skins_out,
                    rmgui_style_ext_t *ext, rmgui_style_ext_t *ext_work,
                    rmgui__style_skin_reserve_t reserve, void *user,
                    char *error, size_t error_cap)
{
    const rmgui_style_kdl_skin_storage_t empty = {0};
    rmgui_style_kdl_skin_storage_t reserved;
    style_decode_t d;
    reader_t r;
    uint8_t version, scheme;
    rmgui_skin_set_t set;
    if (skin_storage == NULL) skin_storage = &empty;
    if (skin_work == NULL) skin_work = &empty;
    if (out == NULL || (palette && (refs_out == NULL || !rmgui__style_palette_valid(palette))) ||
        !skin_storage_valid(skin_storage, skins_out) || !skin_storage_valid(skin_work, skins_out)) {
        rmgui__style_copy_error(error, error_cap, "invalid asset decode arguments");
        return -1;
    }
    if (preflight(&r, &d, text, length, max_bytes, 0, error, error_cap) != 0)
        return -1;
    /* The preflight counted every declaration and sheet-name byte. */
    if (reserve != NULL) {
        if (reserve(user, r.count, r.names_count, &reserved) != 0)
            return rmgui__style_fail(&d, "skin storage refused");
        skin_storage = skin_work = &reserved;
    }
    version = d.schema_version;
    scheme = d.scheme;
    if (ext && rmgui_style_ext_copy(ext_work, ext) != 0)
        return rmgui__style_fail(&d, "invalid or insufficient extension scratch");
    rmgui__style_decode_begin(&d, (rmgui_style_scheme_t)scheme, error, error_cap);
    d.schema_version = version;
    d.palette = palette;
    reader_begin(&r, &d, text, length);
    r.extensions = ext_work;
    r.accept_skins = skins_out != NULL;
    r.scratch = skin_work->entries;
    r.capacity = skin_work->capacity < skin_storage->capacity ?
        skin_work->capacity : skin_storage->capacity;
    r.names = skin_work->names;
    r.names_capacity = skin_work->names_capacity < skin_storage->names_capacity ?
        skin_work->names_capacity : skin_storage->names_capacity;
    if (parse(&r) != 0 || rmgui__style_decode_finish(&d) != 0) return -1;
    sort_skins(r.scratch, r.count);
    set = (rmgui_skin_set_t){r.scratch, r.count};
    if (!rmgui__skin_set_valid(&set)) return rmgui__style_fail(&d, "duplicate skin tuple");
    if (skin_storage != skin_work && r.names_count > (size_t)PTRDIFF_MAX)
        return rmgui__style_fail(&d, "skin name capacity exhausted");
    if (ext && rmgui_style_ext_copy(ext, ext_work) != 0)
        return rmgui__style_fail(&d, "cannot commit extension decode");
    if (skin_storage != skin_work) publish_skin_storage(&r, skin_storage);
    *out = d.candidate;
    if (refs_out) *refs_out = d.palette_refs;
    if (skins_out) *skins_out = (rmgui_skin_set_t){skin_storage->entries, r.count};
    return 0;
}

int rmgui_style_decode_with_assets_and_ext_kdl(
                    const char *text, size_t length, size_t max_bytes,
                    const rmgui_style_palette_t *palette,
                    rmgui_style_snapshot_t *out, rmgui_style_palette_refs_t *refs_out,
                    const rmgui_style_kdl_skin_storage_t *skin_storage,
                    const rmgui_style_kdl_skin_storage_t *skin_work,
                    rmgui_skin_set_t *skins_out,
                    rmgui_style_ext_t *ext, rmgui_style_ext_t *ext_work,
                    char *error, size_t error_cap)
{
    if ((skin_storage == NULL) != (skin_work == NULL) ||
        (skin_storage && (skins_out == NULL || skin_storage == skin_work))) {
        rmgui__style_copy_error(error, error_cap, "invalid asset decode arguments");
        return -1;
    }
    if ((ext == NULL) != (ext_work == NULL) || (ext && ext == ext_work)) {
        rmgui__style_copy_error(error, error_cap, "invalid extension decode arguments");
        return -1;
    }
    return decode_style(text, length, max_bytes, palette, out, refs_out,
                        skin_storage, skin_work, skins_out, ext, ext_work, NULL, NULL,
                        error, error_cap);
}

int rmgui_style_decode_with_assets_kdl(const char *text, size_t length, size_t max_bytes,
                    const rmgui_style_palette_t *palette, rmgui_style_snapshot_t *out,
                    rmgui_style_palette_refs_t *refs_out, rmgui_skin_t *skin_scratch,
                    size_t skin_capacity, char *skin_names, size_t skin_names_capacity,
                    rmgui_skin_set_t *skins_out, char *error, size_t error_cap)
{
    const rmgui_style_kdl_skin_storage_t storage = {
        skin_scratch, skin_capacity, skin_names, skin_names_capacity
    };
    return decode_style(text, length, max_bytes, palette, out, refs_out,
                        &storage, &storage, skins_out, NULL, NULL, NULL, NULL, error, error_cap);
}
int rmgui_style_decode_kdl(const char *text, size_t length, size_t max_bytes,
                            rmgui_style_snapshot_t *out, char *error, size_t error_cap)
{
    return rmgui_style_decode_with_assets_kdl(text,length,max_bytes,NULL,out,NULL,NULL,0,NULL,0,NULL,error,error_cap);
}
int rmgui_style_decode_with_ext_kdl(const char *text, size_t length,
                    size_t max_bytes, rmgui_style_snapshot_t *out,
                    rmgui_style_ext_t *ext, rmgui_style_ext_t *scratch,
                    char *error, size_t error_cap)
{
    if (out == NULL || ext == NULL || scratch == NULL) {
        rmgui__style_copy_error(error, error_cap, "invalid extension decode arguments");
        return -1;
    }
    return decode_style(text, length, max_bytes, NULL, out, NULL,
                        NULL, NULL, NULL, ext, scratch, NULL, NULL, error, error_cap);
}

int rmgui__style_palette_parse(const char *text,size_t length,size_t max_bytes,
                              rmgui_style_palette_t *out,char *error,size_t error_cap)
{
    style_decode_t d;
    reader_t r;
    if(out==NULL) { rmgui__style_copy_error(error,error_cap,"missing palette destination"); return -1; }
    if(preflight(&r,&d,text,length,max_bytes,1,error,error_cap)!=0) return -1;
    rmgui__style_decode_begin(&d,RMGUI_STYLE_SCHEME_DEFAULT,error,error_cap);
    reader_begin(&r,&d,text,length); r.palette_document=1;
    if(parse(&r)!=0) return -1;
    if(r.roots!=1 || r.slots!=0xffffu) return rmgui__style_fail(&d,"palette requires all sixteen Base16 slots");
    *out=r.palette; return 0;
}

int rmgui__style_decode_assets_reserved(const char *text, size_t length, size_t max_bytes,
                                        rmgui_style_snapshot_t *out, rmgui_skin_set_t *skins_out,
                                        rmgui__style_skin_reserve_t reserve, void *user,
                                        char *error, size_t error_cap)
{
    return decode_style(text, length, max_bytes, NULL, out, NULL, NULL, NULL, skins_out,
                        NULL, NULL, reserve, user, error, error_cap);
}

int rmgui__style_sheets_parse(const char *text, size_t length, size_t max_bytes,
                              rmgui_skin_sheet_t *rows, size_t capacity,
                              char *names, size_t names_capacity,
                              size_t *count, size_t *names_used,
                              char *error, size_t error_cap)
{
    style_decode_t d;
    reader_t r;
    rmgui__style_decode_begin(&d, RMGUI_STYLE_SCHEME_DEFAULT, error, error_cap);
    if (max_bytes == 0) max_bytes = RMGUI_STYLE_DEFAULT_MAX_BYTES;
    if (text == NULL || length > max_bytes || length > (size_t)PTRDIFF_MAX)
        return rmgui__style_fail(&d, "missing or oversized KDL text");
    if ((rows == NULL) != (names == NULL))
        return rmgui__style_fail(&d, "invalid sheet storage");
    reader_begin(&r, &d, text, length);
    r.sheets_document = 1;
    r.rows = rows;
    r.rows_capacity = rows ? capacity : 0;
    r.names = names;
    r.names_capacity = names ? names_capacity : 0;
    if (parse(&r) != 0) return -1;
    if (!d.schema_seen || d.schema_version != 3)
        return rmgui__style_fail(&d, "missing or mismatched schema");
    *count = r.rows_count;
    *names_used = r.names_count;
    return 0;
}
