#include "ld69/config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"

/* ------------------------------------------------------------------ */
/* Tokens                                                              */

typedef enum TokKind {
    T_EOF,
    T_ERROR,  /* already reported */
    T_IDENT,
    T_NUMBER,
    T_STRING, /* text and len exclude the quotes */
    T_OUTPUT, /* %O */
    T_LBRACE,
    T_RBRACE,
    T_COLON,
    T_EQUALS,
    T_COMMA,
    T_SEMI
} TokKind;

typedef struct Tok {
    TokKind kind;
    SrcPos pos;
    const char *text;
    size_t len;
    uint32_t value; /* T_NUMBER */
} Tok;

typedef enum ItemKind { ITEM_MEMORY, ITEM_SEGMENT } ItemKind;

typedef struct Parser {
    Config *cfg;
    const char *text;
    size_t len;
    size_t pos;
    size_t line_start;
    uint32_t file;
    uint32_t line;
    Tok tok;
    bool failed;
    /* per segment: the memory area named by `load`, until it is resolved */
    StrId *load_name;
    SrcPos *load_pos;
    size_t loads_cap;
} Parser;

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static bool is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* The value of a digit in base 2, 10 or 16, or -1. */
static int digit_value(char c, unsigned base)
{
    int d = -1;
    if (is_digit(c))
        d = c - '0';
    else if (lower(c) >= 'a' && lower(c) <= 'f')
        d = lower(c) - 'a' + 10;
    return (d >= 0 && (unsigned)d < base) ? d : -1;
}

/* Whether a token's text is `word` (lower case), ignoring case. */
static bool tok_is(const Tok *t, const char *word)
{
    if (t->kind != T_IDENT || strlen(word) != t->len)
        return false;
    for (size_t i = 0; i < t->len; i++) {
        if (lower(t->text[i]) != word[i])
            return false;
    }
    return true;
}

static SrcPos pos_at(const Parser *p, size_t offset)
{
    SrcPos pos = { p->file, p->line, (uint32_t)(offset - p->line_start + 1) };
    return pos;
}

/* Scan the digits of a number in `base` starting at p->pos. */
static void scan_number(Parser *p, Tok *t, unsigned base)
{
    uint64_t v = 0;
    size_t start = p->pos;
    bool too_large = false;
    while (p->pos < p->len && (is_alpha(p->text[p->pos]) || is_digit(p->text[p->pos]))) {
        int d = digit_value(p->text[p->pos], base);
        if (d < 0) {
            SrcPos at = pos_at(p, p->pos);
            diag_error(&at, "invalid digit '%c' in a number", p->text[p->pos]);
            t->kind = T_ERROR;
            return;
        }
        v = v * base + (unsigned)d;
        if (v > UINT32_MAX)
            too_large = true;
        p->pos++;
    }
    if (p->pos == start) {
        diag_error(&t->pos, "expected digits after '%c'", t->text[0]);
        t->kind = T_ERROR;
    } else if (too_large) {
        diag_error(&t->pos, "number is too large");
        t->kind = T_ERROR;
    } else {
        t->kind = T_NUMBER;
        t->value = (uint32_t)v;
    }
}

static void next(Parser *p)
{
    Tok *t = &p->tok;
    for (;;) {
        if (p->pos >= p->len)
            break;
        char c = p->text[p->pos];
        if (c == '\n') {
            p->pos++;
            p->line++;
            p->line_start = p->pos;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            p->pos++;
        } else if (c == '#') {
            while (p->pos < p->len && p->text[p->pos] != '\n')
                p->pos++;
        } else {
            break;
        }
    }

    memset(t, 0, sizeof *t);
    t->pos = pos_at(p, p->pos);
    t->text = p->text + p->pos;
    if (p->pos >= p->len) {
        t->kind = T_EOF;
        return;
    }

    size_t start = p->pos;
    char c = p->text[p->pos++];
    switch (c) {
    case '{': t->kind = T_LBRACE; break;
    case '}': t->kind = T_RBRACE; break;
    case ':': t->kind = T_COLON; break;
    case '=': t->kind = T_EQUALS; break;
    case ',': t->kind = T_COMMA; break;
    case ';': t->kind = T_SEMI; break;
    case '$':
        scan_number(p, t, 16);
        break;
    case '%':
        if (p->pos < p->len && p->text[p->pos] == 'O' &&
            !(p->pos + 1 < p->len && (is_alpha(p->text[p->pos + 1]) || is_digit(p->text[p->pos + 1])))) {
            p->pos++;
            t->kind = T_OUTPUT;
        } else {
            scan_number(p, t, 2);
        }
        break;
    case '"':
        t->text = p->text + p->pos;
        while (p->pos < p->len && p->text[p->pos] != '"' && p->text[p->pos] != '\n')
            p->pos++;
        if (p->pos >= p->len || p->text[p->pos] != '"') {
            diag_error(&t->pos, "unterminated string");
            t->kind = T_ERROR;
            return;
        }
        t->len = (size_t)(p->text + p->pos - t->text);
        p->pos++;
        t->kind = T_STRING;
        return;
    default:
        if (is_alpha(c)) {
            while (p->pos < p->len && (is_alpha(p->text[p->pos]) || is_digit(p->text[p->pos])))
                p->pos++;
            t->kind = T_IDENT;
        } else if (is_digit(c)) {
            p->pos = start;
            scan_number(p, t, 10);
        } else if (c >= ' ' && c <= '~') {
            diag_error(&t->pos, "unexpected character '%c'", c);
            t->kind = T_ERROR;
        } else {
            diag_error(&t->pos, "unexpected character (byte $%02X)", (unsigned char)c);
            t->kind = T_ERROR;
        }
        break;
    }
    if (t->kind != T_ERROR)
        t->len = p->pos - start;
}

/* Report that the current token isn't `what`; false. */
static bool expected(Parser *p, const char *what)
{
    const Tok *t = &p->tok;
    if (t->kind == T_ERROR)
        return false;
    if (t->kind == T_EOF)
        diag_error(&t->pos, "expected %s, found the end of the file", what);
    else if (t->kind == T_STRING)
        diag_error(&t->pos, "expected %s, found a string", what);
    else
        diag_error(&t->pos, "expected %s, found '%.*s'", what, (int)t->len, t->text);
    return false;
}

/* Consume a token of `kind`, or report that `what` was expected. */
static bool expect(Parser *p, TokKind kind, const char *what)
{
    if (p->tok.kind != kind)
        return expected(p, what);
    next(p);
    return true;
}

/* ------------------------------------------------------------------ */
/* Attributes                                                          */

typedef enum AttrId {
    A_START,
    A_SIZE,
    A_FILE,
    A_FILL,
    A_FILLVAL,
    A_TYPE,
    A_LOAD,
    A_ALIGN,
    A_OPTIONAL,
    A_DEFINE,
    A_COUNT
} AttrId;

typedef struct AttrName {
    const char *name;
    AttrId id;
} AttrName;

static const AttrName memory_attrs[] = {
    { "start", A_START }, { "size", A_SIZE },       { "file", A_FILE },
    { "fill", A_FILL },   { "fillval", A_FILLVAL }, { "type", A_TYPE },
};
static const AttrName segment_attrs[] = {
    { "load", A_LOAD },         { "type", A_TYPE },     { "align", A_ALIGN },
    { "start", A_START },       { "optional", A_OPTIONAL }, { "define", A_DEFINE },
};

/* ld65 attributes that come in a later milestone. */
static const char *const memory_later[] = { "define", "bank" };
static const char *const segment_later[] = { "run", "offset", "align_load", "fillval" };

typedef struct Value {
    SrcPos pos;
    uint32_t num;  /* numbers and booleans */
    StrId name;    /* load; file */
    CfgFile file;
} Value;

static const char *attr_name(AttrId id)
{
    for (size_t i = 0; i < sizeof segment_attrs / sizeof segment_attrs[0]; i++) {
        if (segment_attrs[i].id == id)
            return segment_attrs[i].name;
    }
    for (size_t i = 0; i < sizeof memory_attrs / sizeof memory_attrs[0]; i++) {
        if (memory_attrs[i].id == id)
            return memory_attrs[i].name;
    }
    return "?";
}

/* A number from 0 to `max`. */
static bool parse_number(Parser *p, AttrId id, uint32_t max, Value *v)
{
    if (p->tok.kind != T_NUMBER)
        return expected(p, "a number");
    v->num = p->tok.value;
    if (v->num > max) {
        diag_error(&v->pos, "%s must be at most $%X", attr_name(id), (unsigned)max);
        p->failed = true;
    }
    next(p);
    return true;
}

/* yes or no (also true or false). */
static bool parse_bool(Parser *p, Value *v)
{
    if (tok_is(&p->tok, "yes") || tok_is(&p->tok, "true"))
        v->num = 1;
    else if (tok_is(&p->tok, "no") || tok_is(&p->tok, "false"))
        v->num = 0;
    else
        return expected(p, "yes or no");
    next(p);
    return true;
}

/* ro, rw, or for a segment bss: v->num is 0, 1 or 2. */
static bool parse_type(Parser *p, ItemKind kind, Value *v)
{
    if (tok_is(&p->tok, "ro")) {
        v->num = 0;
    } else if (tok_is(&p->tok, "rw")) {
        v->num = 1;
    } else if (kind == ITEM_SEGMENT && tok_is(&p->tok, "bss")) {
        v->num = 2;
    } else {
        return expected(p, kind == ITEM_SEGMENT ? "ro, rw or bss" : "ro or rw");
    }
    next(p);
    return true;
}

static bool parse_value(Parser *p, AttrId id, ItemKind kind, Value *v)
{
    memset(v, 0, sizeof *v);
    v->pos = p->tok.pos;
    switch (id) {
    case A_START:
        return parse_number(p, id, 0xFFFF, v);
    case A_SIZE:
        return parse_number(p, id, 0x10000, v);
    case A_FILLVAL:
        return parse_number(p, id, 0xFF, v);
    case A_ALIGN:
        if (!parse_number(p, id, 0x10000, v))
            return false;
        if (v->num == 0 || (v->num & (v->num - 1)) != 0) {
            diag_error(&v->pos, "align must be a power of two");
            p->failed = true;
        }
        return true;
    case A_FILL:
    case A_OPTIONAL:
    case A_DEFINE:
        return parse_bool(p, v);
    case A_TYPE:
        return parse_type(p, kind, v);
    case A_LOAD:
        if (p->tok.kind != T_IDENT)
            return expected(p, "a memory area name");
        v->name = strpool_intern_n(&p->cfg->pool, p->tok.text, p->tok.len);
        next(p);
        return true;
    case A_FILE:
        if (p->tok.kind == T_OUTPUT) {
            v->file = CFG_FILE_OUTPUT;
        } else if (p->tok.kind == T_STRING) {
            v->file = p->tok.len ? CFG_FILE_NAMED : CFG_FILE_NONE;
            v->name = strpool_intern_n(&p->cfg->pool, p->tok.text, p->tok.len);
        } else {
            return expected(p, "a file name or %O");
        }
        next(p);
        return true;
    case A_COUNT:
        break;
    }
    return false;
}

static void set_memory_attr(CfgMemory *m, AttrId id, const Value *v)
{
    switch (id) {
    case A_START: m->start = v->num; break;
    case A_SIZE: m->size = v->num; break;
    case A_FILE: m->file = v->file; m->file_name = v->name; break;
    case A_FILL: m->fill = v->num != 0; break;
    case A_FILLVAL: m->fillval = (uint8_t)v->num; break;
    case A_TYPE: m->writable = v->num != 0; break;
    default: break;
    }
}

static void set_segment_attr(Parser *p, size_t index, AttrId id, const Value *v)
{
    CfgSegment *s = &p->cfg->segs[index];
    switch (id) {
    case A_LOAD: p->load_name[index] = v->name; p->load_pos[index] = v->pos; break;
    case A_TYPE:
        s->writable = v->num != 0;
        s->bss = v->num == 2;
        break;
    case A_ALIGN: s->align = v->num; break;
    case A_START: s->has_start = true; s->start = v->num; break;
    case A_OPTIONAL: s->optional = v->num != 0; break;
    case A_DEFINE: s->define = v->num != 0; break;
    default: break;
    }
}

/* ------------------------------------------------------------------ */
/* Sections                                                            */

/* Add a memory area or segment with its defaults; returns its index. */
static size_t add_item(Parser *p, ItemKind kind, StrId name, SrcPos pos)
{
    Config *cfg = p->cfg;
    const char *what = kind == ITEM_MEMORY ? "memory area" : "segment";
    long earlier = kind == ITEM_MEMORY ? config_find_memory(cfg, strpool_str(&cfg->pool, name))
                                       : config_find_segment(cfg, strpool_str(&cfg->pool, name));
    if (earlier >= 0) {
        diag_error(&pos, "%s '%s' is defined twice", what, strpool_str(&cfg->pool, name));
        diag_note(kind == ITEM_MEMORY ? &cfg->mems[earlier].pos : &cfg->segs[earlier].pos,
                  "the first definition is here");
        p->failed = true;
    }
    if (kind == ITEM_MEMORY) {
        cfg->mems = xgrow(cfg->mems, &cfg->mems_cap, cfg->nmems + 1, sizeof *cfg->mems);
        CfgMemory *m = &cfg->mems[cfg->nmems];
        memset(m, 0, sizeof *m);
        m->name = name;
        m->pos = pos;
        m->file = CFG_FILE_OUTPUT;
        return cfg->nmems++;
    }
    size_t cap = cfg->segs_cap;
    cfg->segs = xgrow(cfg->segs, &cfg->segs_cap, cfg->nsegs + 1, sizeof *cfg->segs);
    if (cfg->segs_cap != cap) {
        p->load_name = xrealloc(p->load_name, cfg->segs_cap * sizeof *p->load_name);
        p->load_pos = xrealloc(p->load_pos, cfg->segs_cap * sizeof *p->load_pos);
    }
    CfgSegment *s = &cfg->segs[cfg->nsegs];
    memset(s, 0, sizeof *s);
    s->name = name;
    s->pos = pos;
    s->align = 1;
    p->load_name[cfg->nsegs] = 0;
    p->load_pos[cfg->nsegs] = SRCPOS_NONE;
    return cfg->nsegs++;
}

static bool in_list(const Tok *t, const char *const *list, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (tok_is(t, list[i]))
            return true;
    }
    return false;
}

/* Skip `= value` after an attribute that has been reported. */
static bool skip_value(Parser *p)
{
    if (!expect(p, T_EQUALS, "'='"))
        return false;
    switch (p->tok.kind) {
    case T_IDENT:
    case T_NUMBER:
    case T_STRING:
    case T_OUTPUT:
        next(p);
        return true;
    default:
        return expected(p, "a value");
    }
}

/* `name: attr = value, ...;` */
static bool parse_item(Parser *p, ItemKind kind)
{
    Config *cfg = p->cfg;
    const char *what = kind == ITEM_MEMORY ? "memory area" : "segment";
    if (p->tok.kind != T_IDENT)
        return expected(p, kind == ITEM_MEMORY ? "a memory area name or '}'" : "a segment name or '}'");
    StrId name = strpool_intern_n(&cfg->pool, p->tok.text, p->tok.len);
    SrcPos pos = p->tok.pos;
    next(p);
    if (!expect(p, T_COLON, "':'"))
        return false;
    size_t index = add_item(p, kind, name, pos);

    const AttrName *attrs = kind == ITEM_MEMORY ? memory_attrs : segment_attrs;
    size_t nattrs = kind == ITEM_MEMORY ? sizeof memory_attrs / sizeof memory_attrs[0]
                                        : sizeof segment_attrs / sizeof segment_attrs[0];
    bool given[A_COUNT] = { false };
    while (p->tok.kind != T_SEMI) {
        if (p->tok.kind != T_IDENT)
            return expected(p, "an attribute or ';'");
        Tok attr = p->tok;
        size_t a = 0;
        while (a < nattrs && !tok_is(&attr, attrs[a].name))
            a++;
        next(p);
        if (a == nattrs) {
            bool later = kind == ITEM_MEMORY
                ? in_list(&attr, memory_later, sizeof memory_later / sizeof memory_later[0])
                : in_list(&attr, segment_later, sizeof segment_later / sizeof segment_later[0]);
            diag_error(&attr.pos, later ? "%s attribute '%.*s' is not supported yet"
                                        : "unknown %s attribute '%.*s'",
                       what, (int)attr.len, attr.text);
            p->failed = true;
            if (!skip_value(p))
                return false;
        } else {
            AttrId id = attrs[a].id;
            if (given[id]) {
                diag_error(&attr.pos, "'%s' is given twice", attrs[a].name);
                p->failed = true;
            }
            given[id] = true;
            Value v;
            if (!expect(p, T_EQUALS, "'='") || !parse_value(p, id, kind, &v))
                return false;
            if (kind == ITEM_MEMORY)
                set_memory_attr(&cfg->mems[index], id, &v);
            else
                set_segment_attr(p, index, id, &v);
        }
        if (p->tok.kind == T_COMMA)
            next(p);
    }
    next(p);

    const char *name_str = strpool_str(&cfg->pool, name);
    if (kind == ITEM_MEMORY) {
        /* (A start or size out of range has been reported already.) */
        const CfgMemory *m = &cfg->mems[index];
        if (!given[A_START] || !given[A_SIZE]) {
            diag_error(&pos, "memory area '%s' needs %s", name_str,
                       !given[A_START] && !given[A_SIZE] ? "a start and a size"
                       : !given[A_START]                 ? "a start"
                                                         : "a size");
            p->failed = true;
        } else if (m->start <= 0xFFFF && m->size <= 0x10000 && m->start + m->size > 0x10000) {
            diag_error(&pos, "memory area '%s' ends past $FFFF", name_str);
            p->failed = true;
        }
    } else if (!given[A_LOAD]) {
        diag_error(&pos, "segment '%s' needs a load area (load = ...)", name_str);
        p->failed = true;
    }
    return true;
}

/* Whether entry `f` of FILES is the file memory area `m` is written to. */
static bool same_file(const Config *cfg, const CfgFileFormat *f, const CfgMemory *m)
{
    if (f->file != m->file)
        return false;
    return f->file != CFG_FILE_NAMED ||
           strcmp(strpool_str(&cfg->pool, f->name), strpool_str(&cfg->pool, m->file_name)) == 0;
}

/* A file in messages: %O or 'name'. */
static void describe_file(const Config *cfg, const CfgFileFormat *f, char *buf, size_t size)
{
    if (f->file == CFG_FILE_OUTPUT)
        snprintf(buf, size, "%%O");
    else
        snprintf(buf, size, "'%s'", strpool_str(&cfg->pool, f->name));
}

/* `%O: format = ihex;` or `"name": format = bin;` in FILES. */
static bool parse_file(Parser *p)
{
    Config *cfg = p->cfg;
    CfgFileFormat f;
    memset(&f, 0, sizeof f);
    f.pos = p->tok.pos;
    if (p->tok.kind == T_OUTPUT) {
        f.file = CFG_FILE_OUTPUT;
    } else if (p->tok.kind == T_STRING) {
        f.file = p->tok.len ? CFG_FILE_NAMED : CFG_FILE_NONE;
        f.name = strpool_intern_n(&cfg->pool, p->tok.text, p->tok.len);
    } else {
        return expected(p, "a file name, %O or '}'");
    }
    next(p);
    if (!expect(p, T_COLON, "':'"))
        return false;

    /* A file named again adds to its entry. */
    size_t index = 0;
    while (index < cfg->nfiles && !(cfg->files[index].file == f.file &&
                                     cfg->files[index].name == f.name))
        index++;
    if (index == cfg->nfiles) {
        cfg->files = xgrow(cfg->files, &cfg->files_cap, cfg->nfiles + 1, sizeof *cfg->files);
        cfg->files[cfg->nfiles++] = f;
    }

    while (p->tok.kind != T_SEMI) {
        if (p->tok.kind != T_IDENT)
            return expected(p, "an attribute or ';'");
        Tok attr = p->tok;
        next(p);
        if (!tok_is(&attr, "format")) {
            diag_error(&attr.pos, "unknown file attribute '%.*s'", (int)attr.len, attr.text);
            p->failed = true;
            if (!skip_value(p))
                return false;
        } else {
            if (!expect(p, T_EQUALS, "'='"))
                return false;
            CfgFormat format;
            if (tok_is(&p->tok, "bin") || tok_is(&p->tok, "binary"))
                format = CFG_FORMAT_BIN;
            else if (tok_is(&p->tok, "srec"))
                format = CFG_FORMAT_SREC;
            else if (tok_is(&p->tok, "ihex"))
                format = CFG_FORMAT_IHEX;
            else
                return expected(p, "bin, srec or ihex");
            next(p);
            CfgFileFormat *e = &cfg->files[index];
            if (e->has_format) {
                char name[256];
                describe_file(cfg, e, name, sizeof name);
                diag_error(&attr.pos, "the format of %s is given twice", name);
                diag_note(&e->format_pos, "it was first given here");
                p->failed = true;
            }
            e->has_format = true;
            e->format = format;
            e->format_pos = attr.pos;
        }
        if (p->tok.kind == T_COMMA)
            next(p);
    }
    next(p);
    return true;
}

static bool parse_sections(Parser *p)
{
    next(p);
    while (p->tok.kind != T_EOF) {
        if (p->tok.kind != T_IDENT)
            return expected(p, "MEMORY, FILES or SEGMENTS");
        Tok section = p->tok;
        ItemKind kind = ITEM_MEMORY;
        bool files = false;
        if (tok_is(&section, "memory")) {
            kind = ITEM_MEMORY;
        } else if (tok_is(&section, "segments")) {
            kind = ITEM_SEGMENT;
        } else if (tok_is(&section, "files")) {
            files = true;
        } else {
            static const char *const later[] = { "symbols", "features", "formats" };
            if (in_list(&section, later, sizeof later / sizeof later[0]))
                diag_error(&section.pos, "the %.*s section is not supported yet", (int)section.len,
                           section.text);
            else
                diag_error(&section.pos, "unknown section '%.*s'", (int)section.len, section.text);
            return false;
        }
        next(p);
        if (!expect(p, T_LBRACE, "'{'"))
            return false;
        while (p->tok.kind != T_RBRACE) {
            if (!(files ? parse_file(p) : parse_item(p, kind)))
                return false;
        }
        next(p);
    }
    return true;
}

/* Find each segment's load area, now that every area is defined. */
static void resolve_loads(Parser *p)
{
    Config *cfg = p->cfg;
    for (size_t i = 0; i < cfg->nsegs; i++) {
        if (p->load_name[i] == 0)
            continue;
        const char *name = strpool_str(&cfg->pool, p->load_name[i]);
        long m = config_find_memory(cfg, name);
        if (m < 0) {
            diag_error(&p->load_pos[i], "there is no memory area '%s'", name);
            p->failed = true;
        } else {
            cfg->segs[i].load = (size_t)m;
        }
    }
}

/* Check that each file in FILES is one that MEMORY writes. */
static void resolve_files(Parser *p)
{
    const Config *cfg = p->cfg;
    for (size_t i = 0; i < cfg->nfiles; i++) {
        const CfgFileFormat *f = &cfg->files[i];
        size_t m = 0;
        while (m < cfg->nmems && !same_file(cfg, f, &cfg->mems[m]))
            m++;
        if (m == cfg->nmems) {
            char name[256];
            describe_file(cfg, f, name, sizeof name);
            diag_error(&f->pos, "no memory area is written to %s%s",
                       f->file == CFG_FILE_OUTPUT ? "" : "file ", name);
            p->failed = true;
        }
    }
}

/* ------------------------------------------------------------------ */

void config_init(Config *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    strpool_init(&cfg->pool);
}

void config_free(Config *cfg)
{
    strpool_free(&cfg->pool);
    free(cfg->mems);
    free(cfg->segs);
    free(cfg->files);
    memset(cfg, 0, sizeof *cfg);
}

bool config_parse(Config *cfg, const char *name, const char *text, size_t len)
{
    Parser p;
    memset(&p, 0, sizeof p);
    p.cfg = cfg;
    p.text = text;
    p.len = len;
    p.file = srcfile_add(name);
    p.line = 1;

    bool ok = parse_sections(&p);
    if (ok) {
        resolve_loads(&p);
        resolve_files(&p);
    }
    free(p.load_name);
    free(p.load_pos);
    return ok && !p.failed;
}

bool config_read(Config *cfg, const char *path)
{
    StrBuf text = STRBUF_INIT;
    bool ok = read_file(path, &text) && config_parse(cfg, path, sb_cstr(&text), text.len);
    sb_free(&text);
    return ok;
}

long config_find_memory(const Config *cfg, const char *name)
{
    for (size_t i = 0; i < cfg->nmems; i++) {
        if (strcmp(strpool_str(&cfg->pool, cfg->mems[i].name), name) == 0)
            return (long)i;
    }
    return -1;
}

long config_find_segment(const Config *cfg, const char *name)
{
    for (size_t i = 0; i < cfg->nsegs; i++) {
        if (strcmp(strpool_str(&cfg->pool, cfg->segs[i].name), name) == 0)
            return (long)i;
    }
    return -1;
}

CfgFormat config_format(const Config *cfg, size_t m)
{
    for (size_t i = 0; i < cfg->nfiles; i++) {
        const CfgFileFormat *f = &cfg->files[i];
        if (f->has_format && same_file(cfg, f, &cfg->mems[m]))
            return f->format;
    }
    return CFG_FORMAT_BIN;
}
