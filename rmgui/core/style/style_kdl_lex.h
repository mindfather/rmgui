#ifndef RMGUI_STYLE_KDL_LEX_H
#define RMGUI_STYLE_KDL_LEX_H

#include <stddef.h>
#include <stdint.h>

enum { KDL_END = -1, KDL_BAD = -2 };

typedef struct { size_t line, column; } kdl_site_t;
typedef struct {
    const char *at, *end;
    int32_t ch;
    size_t width;
    kdl_site_t site;
    const char *error;
} kdl_input_t;

/* Borrowed slices; an indent slice marks a multiline string. */
typedef struct {
    const char *begin, *end, *indent, *indent_end;
    int escaped;
} kdl_text_t;
typedef struct {
    const kdl_text_t *text;
    const char *at;
    int line_start;
} kdl_text_iter_t;

typedef enum { KDL_STRING, KDL_INTEGER, KDL_OTHER } kdl_atom_kind_t;
typedef struct {
    kdl_atom_kind_t kind;
    kdl_text_t text;
    int integer;
} kdl_atom_t;

void rmgui__kdl_begin(kdl_input_t *in, const char *text, size_t length);
void rmgui__kdl_next(kdl_input_t *in);
int rmgui__kdl_starts(const kdl_input_t *in, char first, char second);
int rmgui__kdl_error(kdl_input_t *in, const char *message);
int rmgui__kdl_node_space(kdl_input_t *in);
int rmgui__kdl_line_space(kdl_input_t *in);
int rmgui__kdl_atom(kdl_input_t *in, kdl_atom_t *out);

kdl_text_iter_t rmgui__kdl_text_iter(const kdl_text_t *text);
int32_t rmgui__kdl_text_next(kdl_text_iter_t *iter);
int rmgui__kdl_text_equal(const kdl_text_t *text, const char *name);
int rmgui__kdl_text_copy(const kdl_text_t *text, char *out, size_t cap);

#endif
