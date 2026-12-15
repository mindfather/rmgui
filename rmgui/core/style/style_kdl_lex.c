/* KDL v2 lexical rules. All text is borrowed or decoded directly to its consumer. */
#include "style_kdl_lex.h"

#include <limits.h>
#include <string.h>

static int32_t point(const char *p, const char *end, size_t *width)
{
    const unsigned char *s = (const unsigned char *)p;
    uint32_t cp, minimum;
    size_t n, i;
    *width = 0;
    if (p == end) return KDL_END;
    /* Printable ASCII passes every check below unchanged. */
    if (s[0] >= 0x20u && s[0] < 0x7fu) { *width = 1; return (int32_t)s[0]; }
    if (s[0] < 0x80u) { cp = s[0]; n = 1; minimum = 0; }
    else if (s[0] >= 0xc2u && s[0] <= 0xdfu) { cp = s[0] & 0x1fu; n = 2; minimum = 0x80u; }
    else if (s[0] >= 0xe0u && s[0] <= 0xefu) { cp = s[0] & 0x0fu; n = 3; minimum = 0x800u; }
    else if (s[0] >= 0xf0u && s[0] <= 0xf4u) { cp = s[0] & 7u; n = 4; minimum = 0x10000u; }
    else return KDL_BAD;
    if ((size_t)(end - p) < n) return KDL_BAD;
    for (i = 1; i < n; ++i) {
        if ((s[i] & 0xc0u) != 0x80u) return KDL_BAD;
        cp = (cp << 6) | (s[i] & 0x3fu);
    }
    if (cp < minimum || cp > 0x10ffffu || (cp >= 0xd800u && cp <= 0xdfffu) ||
        cp < 9 || (cp >= 14 && cp <= 31) || cp == 127 || cp == 0xfeffu ||
        (cp >= 0x200eu && cp <= 0x200fu) || (cp >= 0x202au && cp <= 0x202eu) ||
        (cp >= 0x2066u && cp <= 0x2069u)) return KDL_BAD;
    if (cp == '\r' && end - p >= 2 && p[1] == '\n') n = 2;
    if ((cp >= 10 && cp <= 13) || cp == 0x85 || cp == 0x2028 || cp == 0x2029) cp = '\n';
    *width = n;
    return (int32_t)cp;
}

static int horizontal(int32_t cp)
{
    return cp == ' ' || cp == '\t' || cp == 0xa0 || cp == 0x1680 ||
           (cp >= 0x2000 && cp <= 0x200a) || cp == 0x202f || cp == 0x205f || cp == 0x3000;
}

void rmgui__kdl_begin(kdl_input_t *in, const char *text, size_t length)
{
    in->end = text + length;
    in->at = length >= 3 && memcmp(text, "\xef\xbb\xbf", 3) == 0 ? text + 3 : text;
    in->site = (kdl_site_t){1, 1};
    in->error = NULL;
    in->ch = point(in->at, in->end, &in->width);
}

void rmgui__kdl_next(kdl_input_t *in)
{
    if (in->ch == '\n') { ++in->site.line; in->site.column = 1; }
    else ++in->site.column;
    in->at += in->width;
    in->ch = point(in->at, in->end, &in->width);
}

int rmgui__kdl_starts(const kdl_input_t *in, char first, char second)
{
    return in->ch == first && in->end - in->at >= 2 && in->at[1] == second;
}

int rmgui__kdl_error(kdl_input_t *in, const char *message)
{
    in->error = in->ch == KDL_BAD ? "invalid UTF-8 or disallowed KDL code point" : message;
    return -1;
}

static void advance_to(kdl_input_t *in, const char *end)
{
    while (in->at != end) rmgui__kdl_next(in);
}

static int block_comment(kdl_input_t *in)
{
    size_t depth = 1;
    advance_to(in, in->at + 2);
    while (depth) {
        if (rmgui__kdl_starts(in, '/', '*')) {
            ++depth;
            advance_to(in, in->at + 2);
        } else if (rmgui__kdl_starts(in, '*', '/')) {
            --depth;
            advance_to(in, in->at + 2);
        } else if (in->ch < 0) {
            return rmgui__kdl_error(in, "unterminated KDL block comment");
        } else rmgui__kdl_next(in);
    }
    return 0;
}

static int line_comment(kdl_input_t *in)
{
    while (in->ch >= 0 && in->ch != '\n') rmgui__kdl_next(in);
    if (in->ch == KDL_BAD) return rmgui__kdl_error(in, "invalid KDL line comment");
    if (in->ch == '\n') rmgui__kdl_next(in);
    return 0;
}

static int horizontal_space(kdl_input_t *in)
{
    for (;;) {
        if (horizontal(in->ch)) rmgui__kdl_next(in);
        else if (rmgui__kdl_starts(in, '/', '*')) {
            if (block_comment(in) != 0) return -1;
        } else return 0;
    }
}

int rmgui__kdl_node_space(kdl_input_t *in)
{
    const char *start = in->at;
    for (;;) {
        if (horizontal_space(in) != 0) return -1;
        if (in->ch != '\\') return start != in->at;
        rmgui__kdl_next(in);
        if (horizontal_space(in) != 0) return -1;
        if (rmgui__kdl_starts(in, '/', '/')) {
            if (line_comment(in) != 0) return -1;
        } else if (in->ch == '\n') rmgui__kdl_next(in);
        else if (in->ch != KDL_END) return rmgui__kdl_error(in, "expected KDL line continuation");
    }
}

int rmgui__kdl_line_space(kdl_input_t *in)
{
    for (;;) {
        if (rmgui__kdl_node_space(in) < 0) return -1;
        if (in->ch == '\n') rmgui__kdl_next(in);
        else if (rmgui__kdl_starts(in, '/', '/')) {
            if (line_comment(in) != 0) return -1;
        } else if (in->ch == KDL_BAD) return rmgui__kdl_error(in, "invalid KDL whitespace");
        else return 0;
    }
}

static int digit(int32_t c)
{
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a') + 10;
    if (c >= 'A' && c <= 'F') return (int)(c - 'A') + 10;
    return 16;
}

/* p is immediately after the backslash. A whitespace escape has no value. */
static const char *ws_escape(const char *p, const char *end)
{
    size_t width;
    for (;;) {
        int32_t cp = point(p, end, &width);
        if (!horizontal(cp) && cp != '\n') return p;
        p += width;
    }
}

static int32_t escape(const char **at, const char *end)
{
    const char *p = *at;
    uint32_t cp = 0;
    unsigned n = 0;
    if (p == end) return KDL_BAD;
    *at = p + 1;
    switch (*p++) {
    case 'n': return '\n';
    case 'r': return '\r';
    case 't': return '\t';
    case '\\': return '\\';
    case '"': return '"';
    case 'b': return '\b';
    case 'f': return '\f';
    case 's': return ' ';
    case 'u':
        if (p == end || *p++ != '{') return KDL_BAD;
        while (p != end && digit((unsigned char)*p) < 16 && n < 6) {
            cp = (cp << 4) | (unsigned)digit((unsigned char)*p++);
            ++n;
        }
        if (!n || p == end || *p != '}' || cp > 0x10ffffu ||
            (cp >= 0xd800u && cp <= 0xdfffu)) return KDL_BAD;
        *at = p + 1;
        return (int32_t)cp;
    default: return KDL_BAD;
    }
}

/* Read with whitespace escapes removed, but leave other escapes unresolved so
 * a spelled escape cannot count as indentation or a physical line break. */
static int32_t logical(const char **at, const kdl_text_t *text, const char **origin)
{
    const char *p = *at;
    size_t width;
    int32_t cp;
    for (;;) {
        if (origin != NULL) *origin = p;
        cp = point(p, text->end, &width);
        p += width;
        if (cp == '\\' && text->escaped) {
            const char *rest = ws_escape(p, text->end);
            if (p != rest) { p = rest; continue; }
        }
        *at = p;
        return cp;
    }
}

kdl_text_iter_t rmgui__kdl_text_iter(const kdl_text_t *text)
{
    return (kdl_text_iter_t){text, text->begin, text->indent != NULL};
}

static int dedent(kdl_text_iter_t *it)
{
    const kdl_text_t *text = it->text;
    const char *p = it->at, *indent = text->indent, *rest = p, *bad = NULL;
    for (;;) {
        const char *before;
        size_t width;
        int32_t cp = logical(&p, text, &before);
        if (cp == '\n' || cp == KDL_END) {
            it->at = before;
            return 0;
        }
        if (!horizontal(cp)) {
            if (indent != text->indent_end || bad != NULL) {
                it->at = bad != NULL ? bad : before;
                return -1;
            }
            it->at = rest;
            return 0;
        }
        if (indent != text->indent_end) {
            if (point(indent, text->indent_end, &width) != cp && bad == NULL) bad = before;
            indent += width;
            rest = p;
        }
    }
}

int32_t rmgui__kdl_text_next(kdl_text_iter_t *it)
{
    int32_t cp;
    if (it->line_start && dedent(it) != 0) return KDL_BAD;
    cp = logical(&it->at, it->text, NULL);
    it->line_start = cp == '\n' && it->text->indent != NULL;
    return cp == '\\' && it->text->escaped ? escape(&it->at, it->text->end) : cp;
}

static unsigned utf8(int32_t cp, char bytes[4])
{
    uint32_t u = (uint32_t)cp;
    unsigned i, n = u < 0x80u ? 1u : u < 0x800u ? 2u : u < 0x10000u ? 3u : 4u;
    static const unsigned leading[] = {0, 0, 0xc0, 0xe0, 0xf0};
    for (i = n; i > 1; --i) { bytes[i - 1] = (char)(0x80u | (u & 0x3fu)); u >>= 6; }
    bytes[0] = (char)(leading[n] | u);
    return n;
}

int rmgui__kdl_text_equal(const kdl_text_t *text, const char *name)
{
    kdl_text_iter_t it;
    int32_t cp;
    if (text->indent == NULL && !text->escaped) {
        size_t n = (size_t)(text->end - text->begin);
        return strncmp(text->begin, name, n) == 0 && name[n] == '\0';
    }
    it = rmgui__kdl_text_iter(text);
    while ((cp = rmgui__kdl_text_next(&it)) >= 0) {
        char bytes[4];
        unsigned i, n = utf8(cp, bytes);
        for (i = 0; i < n; ++i) if (!*name || *name++ != bytes[i]) return 0;
    }
    return cp == KDL_END && *name == '\0';
}

int rmgui__kdl_text_copy(const kdl_text_t *text, char *out, size_t cap)
{
    kdl_text_iter_t it;
    const char *begin = out;
    int32_t cp;
    if (cap == 0) return -1;
    if (text->indent == NULL && !text->escaped) {
        size_t n = (size_t)(text->end - text->begin);
        if (!n || n >= cap) return -1;
        memcpy(out, text->begin, n);
        out[n] = '\0';
        return 0;
    }
    it = rmgui__kdl_text_iter(text);
    while ((cp = rmgui__kdl_text_next(&it)) > 0) {
        char bytes[4];
        unsigned n = utf8(cp, bytes);
        if (n >= cap) return -1;
        memcpy(out, bytes, n);
        out += n;
        cap -= n;
    }
    if (cp != KDL_END || out == begin) return -1;
    *out = '\0';
    return 0;
}

static const char *delimiter(const kdl_input_t *in, size_t quotes, size_t hashes)
{
    const char *p = in->at;
    while (quotes && p != in->end && *p == '"') { --quotes; ++p; }
    if (quotes) return NULL;
    while (hashes && p != in->end && *p == '#') { --hashes; ++p; }
    return hashes ? NULL : p;
}

static int quoted(kdl_input_t *in, size_t hashes, kdl_text_t *text)
{
    kdl_input_t body;
    const char *line, *indent_end, *last_newline = NULL;
    size_t quotes = in->end - in->at >= 3 && memcmp(in->at, "\"\"\"", 3) == 0 ? 3 : 1;
    int blank = 1;
    advance_to(in, in->at + quotes);
    if (quotes == 3) {
        if (in->ch != '\n') return rmgui__kdl_error(in, "expected newline after multiline KDL opener");
        rmgui__kdl_next(in);
    }
    body = *in;
    text->begin = line = indent_end = in->at;
    while (in->ch >= 0) {
        const char *after;
        if (in->ch == '"' && (after = delimiter(in, quotes, hashes)) != NULL) {
            if (quotes == 3) {
                kdl_text_iter_t it;
                int32_t cp;
                if (!blank) return rmgui__kdl_error(in, "multiline KDL closer must be on its own line");
                text->end = last_newline != NULL ? last_newline : text->begin;
                text->indent = line;
                text->indent_end = indent_end;
                if (line != indent_end) {
                    it = rmgui__kdl_text_iter(text);
                    do { cp = rmgui__kdl_text_next(&it); } while (cp >= 0);
                    if (cp == KDL_BAD) {
                        *in = body;
                        advance_to(in, it.at);
                        return rmgui__kdl_error(in, "invalid multiline KDL indentation");
                    }
                }
            } else text->end = in->at;
            advance_to(in, after);
            return 0;
        }
        if (!hashes && in->ch == '\\') {
            text->escaped = 1;
            rmgui__kdl_next(in);
            after = ws_escape(in->at, in->end);
            if (after == in->at) {
                if (escape(&after, in->end) == KDL_BAD)
                    return rmgui__kdl_error(in, "invalid KDL string escape");
                blank = 0;
            }
            advance_to(in, after);
        } else if (in->ch == '\n') {
            if (quotes == 1) return rmgui__kdl_error(in, "newline in single-line KDL string");
            last_newline = in->at;
            rmgui__kdl_next(in);
            blank = 1;
            line = indent_end = in->at;
        } else {
            if (blank && horizontal(in->ch)) {
                if (indent_end == in->at) indent_end += in->width;
            } else blank = 0;
            rmgui__kdl_next(in);
        }
    }
    return rmgui__kdl_error(in, "unterminated KDL string");
}

#define ASCII_BIT(c) ((uint64_t)1 << ((c) & 63))
/* ASCII that ends a bare identifier: KDL syntax characters. */
static const uint64_t syntax_low = ASCII_BIT('"') | ASCII_BIT('#') | ASCII_BIT('(') |
    ASCII_BIT(')') | ASCII_BIT('/') | ASCII_BIT(';') | ASCII_BIT('=');
static const uint64_t syntax_high = ASCII_BIT('[') | ASCII_BIT('\\') | ASCII_BIT(']') |
    ASCII_BIT('{') | ASCII_BIT('}');

static int identifier(int32_t cp)
{
    if (cp > 127) return !horizontal(cp);
    return cp > ' ' && cp < 127 && ((cp < 64 ? syntax_low : syntax_high) & ASCII_BIT(cp)) == 0;
}

static int word(const kdl_text_t *span, const char *s)
{
    size_t n = (size_t)(span->end - span->begin);
    return strlen(s) == n && memcmp(span->begin, s, n) == 0;
}

static int reserved(const kdl_text_t *span)
{
    return word(span, "true") || word(span, "false") || word(span, "null") ||
           word(span, "inf") || word(span, "-inf") || word(span, "nan");
}

static const char *digits(const char *p, const char *end, int radix)
{
    if (p == end || digit((unsigned char)*p) >= radix) return NULL;
    while (p != end && (*p == '_' || digit((unsigned char)*p) < radix)) ++p;
    return p;
}

static void integer(kdl_atom_t *out, unsigned int magnitude, int negative)
{
    out->kind = KDL_INTEGER;
    if (!negative) out->integer = (int)magnitude;
    else if (magnitude == 0u - (unsigned int)INT_MIN) out->integer = INT_MIN;
    else out->integer = -(int)magnitude;
}

/* Parse the exact integral subset without locale, float rounding, or exponent-sized
 * work. Lexically valid non-integral and out-of-range numbers remain KDL_OTHER. */
static int number(kdl_atom_t *out, const char *p, const char *end, int negative)
{
    const unsigned int limit = negative ? 0u - (unsigned int)INT_MIN : (unsigned int)INT_MAX;
    const char *start = p, *fraction = NULL, *mantissa;
    size_t exponent = 0, fractional = 0, trailing = 0, shift;
    unsigned int acc = 0, significant = 0;
    int radix = 10, exp_negative = 0, exp_overflow = 0, overflow = 0, significant_overflow = 0;
    out->kind = KDL_OTHER;
    if (end - p >= 2 && p[0] == '0') {
        if (p[1] == 'x') radix = 16;
        if (p[1] == 'o') radix = 8;
        if (p[1] == 'b') radix = 2;
    }
    if (radix != 10) {
        p += 2;
        if (digits(p, end, radix) != end) return -1;
        while (p != end) {
            unsigned int d;
            if (*p == '_') { ++p; continue; }
            d = (unsigned int)digit((unsigned char)*p++);
            if (acc > (limit - d) / (unsigned int)radix) return 0;
            acc = acc * (unsigned int)radix + d;
        }
        integer(out, acc, negative);
        return 0;
    }
    p = digits(p, end, 10);
    if (p == NULL) return -1;
    if (p != end && *p == '.') {
        fraction = ++p;
        p = digits(p, end, 10);
        if (p == NULL) return -1;
    }
    mantissa = p;
    if (p != end && (*p == 'e' || *p == 'E')) {
        ++p;
        if (p != end && (*p == '-' || *p == '+')) exp_negative = *p++ == '-';
        if (digits(p, end, 10) != end) return -1;
        while (p != end) {
            unsigned int d;
            if (*p == '_') { ++p; continue; }
            d = (unsigned int)digit((unsigned char)*p++);
            if (exponent > (SIZE_MAX - d) / 10u) { exp_overflow = 1; break; }
            exponent = exponent * 10u + d;
        }
    } else if (p != end) return -1;
    for (p = start; p != mantissa; ++p) {
        unsigned int d;
        if (*p == '_' || *p == '.') continue;
        d = (unsigned int)digit((unsigned char)*p);
        if (fraction != NULL && p >= fraction) ++fractional;
        if (!overflow) {
            if (acc > (limit - d) / 10u) overflow = 1;
            else acc = acc * 10u + d;
        }
        if (d) { significant = acc; significant_overflow = overflow; trailing = 0; }
        else ++trailing;
    }
    if (significant_overflow) return 0;
    if (!significant) { integer(out, 0, negative); return 0; }
    if (exp_overflow) return 0;
    if (exp_negative) {
        if (trailing < fractional || trailing - fractional < exponent) return 0;
        shift = trailing - fractional - exponent;
    } else if (trailing >= fractional) {
        if (exponent > SIZE_MAX - (trailing - fractional)) return 0;
        shift = exponent + (trailing - fractional);
    } else {
        if (exponent < fractional - trailing) return 0;
        shift = exponent - (fractional - trailing);
    }
    while (shift) {
        if (significant > limit / 10u) return 0;
        significant *= 10u;
        --shift;
    }
    integer(out, significant, negative);
    return 0;
}

int rmgui__kdl_atom(kdl_input_t *in, kdl_atom_t *out)
{
    const kdl_input_t token = *in;
    const char *start = in->at, *p = start;
    int negative;
    size_t hashes = 0;
    *out = (kdl_atom_t){0};
    if (in->ch == '#') {
        while (p != in->end && *p == '#') ++p;
        hashes = (size_t)(p - start);
    }
    if (p != in->end && *p == '"') {
        advance_to(in, p);
        return quoted(in, hashes, &out->text);
    }
    if (hashes) {
        if (hashes != 1) return rmgui__kdl_error(in, "invalid KDL raw string opener");
        rmgui__kdl_next(in);
    } else if (!identifier(in->ch)) return rmgui__kdl_error(in, "expected KDL name or value");
    out->text.begin = in->at;
    while (identifier(in->ch)) rmgui__kdl_next(in);
    out->text.end = in->at;
    if (in->ch == KDL_BAD) return rmgui__kdl_error(in, "invalid KDL name or value");
    if (hashes) {
        out->kind = KDL_OTHER;
        if (reserved(&out->text)) return 0;
        *in = token;
        return rmgui__kdl_error(in, "invalid KDL keyword");
    }
    p = start;
    negative = *p == '-';
    if (*p == '-' || *p == '+') ++p;
    if (p != in->at && *p >= '0' && *p <= '9') {
        if (number(out, p, in->at, negative) == 0) return 0;
    } else if (!reserved(&out->text) &&
               !(in->at - p >= 2 && *p == '.' && p[1] >= '0' && p[1] <= '9')) return 0;
    *in = token;
    return rmgui__kdl_error(in, "invalid KDL number or identifier");
}
