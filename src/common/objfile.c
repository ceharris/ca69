#include "common/objfile.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"

/* Section ids (docs/OBJECT.md). */
enum {
    SEC_STRINGS = 1,
    SEC_FILES = 2,
    SEC_SEGMENTS = 3,
    SEC_IMPORTS = 4,
    SEC_EXPORTS = 5,
    SEC_ASSERTS = 6,
    SEC_LABELS = 7,
    SEC_COUNT = 7
};

static const char *const section_names[SEC_COUNT + 1] = {
    NULL, "strings", "files", "segments", "imports", "exports", "assertions", "labels",
};

/* Expression node tags. */
enum {
    TAG_CONST = 0x01,
    TAG_IMPORT = 0x02,
    TAG_SEGMENT = 0x03,
};

static const uint8_t op_tags[OP_COUNT] = {
    [OP_NEG] = 0x10,    [OP_BITNOT] = 0x11, [OP_NOT] = 0x12,    [OP_LOBYTE] = 0x13,
    [OP_HIBYTE] = 0x14, [OP_BANKBYTE] = 0x15, [OP_LOWORD] = 0x16, [OP_HIWORD] = 0x17,
    [OP_MUL] = 0x20,    [OP_DIV] = 0x21,    [OP_MOD] = 0x22,    [OP_BITAND] = 0x23,
    [OP_BITXOR] = 0x24, [OP_SHL] = 0x25,    [OP_SHR] = 0x26,    [OP_ADD] = 0x27,
    [OP_SUB] = 0x28,    [OP_BITOR] = 0x29,  [OP_EQ] = 0x2A,     [OP_NE] = 0x2B,
    [OP_LT] = 0x2C,     [OP_GT] = 0x2D,     [OP_LE] = 0x2E,     [OP_GE] = 0x2F,
    [OP_AND] = 0x30,    [OP_XOR] = 0x31,    [OP_OR] = 0x32,     [OP_MIN] = 0x33,
    [OP_MAX] = 0x34,
};

/* Unary operator tags are 0x10-0x1F, binary 0x20-0x3F. */
static bool is_unary_tag(uint8_t tag)
{
    return (tag & 0xF0) == 0x10;
}

/* ---- The model ---- */

void obj_init(ObjFile *obj)
{
    memset(obj, 0, sizeof *obj);
    strpool_init(&obj->pool);
}

void obj_free(ObjFile *obj)
{
    for (size_t i = 0; i < obj->nsegs; i++) {
        ObjSegment *s = &obj->segs[i];
        for (size_t j = 0; j < s->nfixups; j++)
            expr_free(s->fixups[j].expr);
        free(s->fixups);
        free(s->runs);
        free(s->data);
    }
    free(obj->segs);
    free(obj->imports);
    for (size_t i = 0; i < obj->nexports; i++)
        expr_free(obj->exports[i].expr);
    free(obj->exports);
    for (size_t i = 0; i < obj->nlabels; i++)
        expr_free(obj->labels[i].expr);
    free(obj->labels);
    for (size_t i = 0; i < obj->nasserts; i++)
        expr_free(obj->asserts[i].expr);
    free(obj->asserts);
    strpool_free(&obj->pool);
    memset(obj, 0, sizeof *obj);
}

static size_t add_segment(ObjFile *obj, StrId name, ObjAddrSize addrsize, uint32_t align,
                          const uint8_t *data, uint32_t size)
{
    obj->segs = xgrow(obj->segs, &obj->segs_cap, obj->nsegs + 1, sizeof *obj->segs);
    ObjSegment *s = &obj->segs[obj->nsegs];
    memset(s, 0, sizeof *s);
    s->name = name;
    s->addrsize = addrsize;
    s->align = align;
    s->size = size;
    s->data = xcalloc(size ? size : 1, 1);
    size_t seg = obj->nsegs++;
    if (data)
        obj_add_run(obj, seg, 0, data, size);
    return seg;
}

size_t obj_add_segment(ObjFile *obj, const char *name, ObjAddrSize addrsize, uint32_t align,
                       const uint8_t *data, uint32_t size)
{
    return add_segment(obj, strpool_intern(&obj->pool, name), addrsize, align, data, size);
}

void obj_add_run(ObjFile *obj, size_t seg, uint32_t offset, const uint8_t *data, uint32_t len)
{
    ObjSegment *s = &obj->segs[seg];
    if (len == 0)
        return;
    memcpy(s->data + offset, data, len);
    ObjRun *last = s->nruns ? &s->runs[s->nruns - 1] : NULL;
    if (last && last->offset + last->len == offset) {
        last->len += len;
        return;
    }
    s->runs = xgrow(s->runs, &s->runs_cap, s->nruns + 1, sizeof *s->runs);
    s->runs[s->nruns].offset = offset;
    s->runs[s->nruns].len = len;
    s->nruns++;
}

bool obj_initialized(const ObjSegment *s, uint32_t offset, uint32_t len)
{
    for (size_t i = 0; i < s->nruns; i++) {
        const ObjRun *r = &s->runs[i];
        if (offset >= r->offset && (uint64_t)offset + len <= (uint64_t)r->offset + r->len)
            return true;
    }
    return false;
}

void obj_add_fixup(ObjFile *obj, size_t seg, uint32_t offset, ObjFixupKind kind, Expr *expr,
                   const SrcPos *pos)
{
    ObjSegment *s = &obj->segs[seg];
    s->fixups = xgrow(s->fixups, &s->fixups_cap, s->nfixups + 1, sizeof *s->fixups);
    ObjFixup *f = &s->fixups[s->nfixups++];
    f->offset = offset;
    f->kind = kind;
    f->pos = *pos;
    f->expr = expr;
}

static size_t add_import(ObjFile *obj, StrId name, ObjAddrSize addrsize, const SrcPos *pos)
{
    obj->imports = xgrow(obj->imports, &obj->imports_cap, obj->nimports + 1, sizeof *obj->imports);
    ObjImport *im = &obj->imports[obj->nimports];
    im->name = name;
    im->addrsize = addrsize;
    im->pos = *pos;
    return obj->nimports++;
}

size_t obj_add_import(ObjFile *obj, const char *name, ObjAddrSize addrsize, const SrcPos *pos)
{
    return add_import(obj, strpool_intern(&obj->pool, name), addrsize, pos);
}

static void add_export(ObjFile *obj, StrId name, ObjAddrSize addrsize, ObjExportKind kind,
                       Expr *expr, const SrcPos *pos)
{
    obj->exports = xgrow(obj->exports, &obj->exports_cap, obj->nexports + 1, sizeof *obj->exports);
    ObjExport *ex = &obj->exports[obj->nexports++];
    ex->name = name;
    ex->addrsize = addrsize;
    ex->kind = kind;
    ex->pos = *pos;
    ex->expr = expr;
}

void obj_add_export(ObjFile *obj, const char *name, ObjAddrSize addrsize, ObjExportKind kind,
                    Expr *expr, const SrcPos *pos)
{
    add_export(obj, strpool_intern(&obj->pool, name), addrsize, kind, expr, pos);
}

static void add_label(ObjFile *obj, StrId name, Expr *expr, const SrcPos *pos)
{
    obj->labels = xgrow(obj->labels, &obj->labels_cap, obj->nlabels + 1, sizeof *obj->labels);
    ObjLabel *lb = &obj->labels[obj->nlabels++];
    lb->name = name;
    lb->pos = *pos;
    lb->expr = expr;
}

void obj_add_label(ObjFile *obj, const char *name, Expr *expr, const SrcPos *pos)
{
    add_label(obj, strpool_intern(&obj->pool, name), expr, pos);
}

static ObjAssert *add_assert(ObjFile *obj, ObjAssertKind kind, ObjAssertAction action,
                             Expr *expr, const SrcPos *pos)
{
    obj->asserts = xgrow(obj->asserts, &obj->asserts_cap, obj->nasserts + 1, sizeof *obj->asserts);
    ObjAssert *as = &obj->asserts[obj->nasserts++];
    memset(as, 0, sizeof *as);
    as->kind = kind;
    as->action = action;
    as->pos = *pos;
    as->expr = expr;
    as->message = as->segment = strpool_intern(&obj->pool, "");
    return as;
}

void obj_add_assert(ObjFile *obj, ObjAssertAction action, Expr *expr, const char *message,
                    const SrcPos *pos)
{
    StrId id = strpool_intern(&obj->pool, message);
    add_assert(obj, OBJ_ASSERT_EXPR, action, expr, pos)->message = id;
}

void obj_add_page_assert(ObjFile *obj, Expr *expr, const char *segment, uint8_t page,
                         const SrcPos *pos)
{
    StrId id = strpool_intern(&obj->pool, segment);
    ObjAssert *as = add_assert(obj, OBJ_ASSERT_PAGE, OBJ_ASSERT_ERROR, expr, pos);
    as->segment = id;
    as->page = segment[0] ? 0 : page;
}

unsigned obj_fixup_width(ObjFixupKind kind)
{
    switch (kind) {
    case OBJ_FIX_WORD:
    case OBJ_FIX_WRAP16:
        return 2;
    case OBJ_FIX_LONG:
        return 4;
    default:
        return 1;
    }
}

const char *obj_fixup_kind_name(ObjFixupKind kind)
{
    switch (kind) {
    case OBJ_FIX_BYTE: return "BYTE";
    case OBJ_FIX_SBYTE: return "SBYTE";
    case OBJ_FIX_WORD: return "WORD";
    case OBJ_FIX_WRAP16: return "WRAP16";
    case OBJ_FIX_LONG: return "LONG";
    case OBJ_FIX_OFFSET5: return "OFFSET5";
    case OBJ_FIX_DIRECT: return "DIRECT";
    }
    return "?";
}

/* ---- Encoding ---- */

typedef struct Encoder {
    const ObjFile *obj;
    StrPool strings;    /* the string table, in order */
    uint32_t *file_map; /* srcfile id -> 1 + index in the file table, or 0 */
    size_t nfile_map;
    uint32_t *files;    /* the file table: srcfile ids */
    size_t nfiles;
    size_t files_cap;
    bool ok;
} Encoder;

static void put_u8(StrBuf *out, uint8_t v)
{
    sb_appendc(out, (char)v);
}

static void put_u16(StrBuf *out, uint16_t v)
{
    put_u8(out, (uint8_t)(v & 0xFF));
    put_u8(out, (uint8_t)(v >> 8));
}

static void put_u32(StrBuf *out, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        put_u8(out, (uint8_t)((v >> (8 * i)) & 0xFF));
}

static void put_string(Encoder *e, StrBuf *out, StrId name)
{
    const StrPool *pool = &e->obj->pool;
    put_u32(out, strpool_intern_n(&e->strings, strpool_str(pool, name), strpool_len(pool, name)));
}

static void put_pos(Encoder *e, StrBuf *out, const SrcPos *pos)
{
    uint32_t file = 0;
    if (pos->file != 0 && srcfile_name(pos->file)) {
        if (pos->file >= e->nfile_map) {
            size_t n = (size_t)pos->file + 1;
            e->file_map = xrealloc(e->file_map, n * sizeof *e->file_map);
            memset(e->file_map + e->nfile_map, 0, (n - e->nfile_map) * sizeof *e->file_map);
            e->nfile_map = n;
        }
        if (e->file_map[pos->file] == 0) {
            e->files = xgrow(e->files, &e->files_cap, e->nfiles + 1, sizeof *e->files);
            e->files[e->nfiles++] = pos->file;
            e->file_map[pos->file] = (uint32_t)e->nfiles;
        }
        file = e->file_map[pos->file];
    }
    put_u32(out, file);
    put_u32(out, pos->line);
    put_u32(out, pos->col);
}

static void put_expr(Encoder *e, StrBuf *out, const Expr *x, int depth)
{
    if (!e->ok)
        return;
    if (depth > OBJ_MAX_EXPR_DEPTH) {
        diag_error(&x->pos, "expression is nested too deeply for an object file");
        e->ok = false;
        return;
    }
    switch (x->kind) {
    case EXPR_CONST:
        put_u8(out, TAG_CONST);
        put_u32(out, (uint32_t)x->value);
        return;
    case EXPR_SYMBOL:
    case EXPR_SEGMENT: {
        bool import = x->kind == EXPR_SYMBOL;
        if (x->sym >= (import ? e->obj->nimports : e->obj->nsegs))
            break;
        put_u8(out, import ? TAG_IMPORT : TAG_SEGMENT);
        put_u32(out, x->sym);
        return;
    }
    case EXPR_UNARY:
    case EXPR_BINARY:
        if ((unsigned)x->op >= OP_COUNT || op_tags[x->op] == 0 ||
            is_unary_tag(op_tags[x->op]) != (x->kind == EXPR_UNARY))
            break;
        put_u8(out, op_tags[x->op]);
        put_expr(e, out, x->left, depth + 1);
        if (x->kind == EXPR_BINARY)
            put_expr(e, out, x->right, depth + 1);
        return;
    case EXPR_PC:
        break;
    }
    diag_error(&x->pos, "internal error: expression can't be written to an object file");
    e->ok = false;
}

static void encode_segments(Encoder *e, StrBuf *out)
{
    const ObjFile *obj = e->obj;
    put_u32(out, (uint32_t)obj->nsegs);
    for (size_t i = 0; i < obj->nsegs; i++) {
        const ObjSegment *s = &obj->segs[i];
        put_string(e, out, s->name);
        put_u8(out, (uint8_t)s->addrsize);
        put_u8(out, 0); /* flags */
        put_u16(out, 0);
        put_u32(out, s->align);
        put_u32(out, s->size);
        put_u32(out, (uint32_t)s->nruns);
        for (size_t j = 0; j < s->nruns; j++) {
            const ObjRun *r = &s->runs[j];
            put_u32(out, r->offset);
            put_u32(out, r->len);
            sb_appendn(out, (const char *)s->data + r->offset, r->len);
        }
        put_u32(out, (uint32_t)s->nfixups);
        for (size_t j = 0; j < s->nfixups; j++) {
            const ObjFixup *f = &s->fixups[j];
            put_u32(out, f->offset);
            put_u8(out, (uint8_t)f->kind);
            put_pos(e, out, &f->pos);
            put_expr(e, out, f->expr, 1);
        }
    }
}

static void encode_imports(Encoder *e, StrBuf *out)
{
    put_u32(out, (uint32_t)e->obj->nimports);
    for (size_t i = 0; i < e->obj->nimports; i++) {
        const ObjImport *im = &e->obj->imports[i];
        put_string(e, out, im->name);
        put_u8(out, (uint8_t)im->addrsize);
        put_pos(e, out, &im->pos);
    }
}

static void encode_exports(Encoder *e, StrBuf *out)
{
    put_u32(out, (uint32_t)e->obj->nexports);
    for (size_t i = 0; i < e->obj->nexports; i++) {
        const ObjExport *ex = &e->obj->exports[i];
        put_string(e, out, ex->name);
        put_u8(out, (uint8_t)ex->addrsize);
        put_u8(out, (uint8_t)ex->kind);
        put_pos(e, out, &ex->pos);
        put_expr(e, out, ex->expr, 1);
    }
}

static void encode_labels(Encoder *e, StrBuf *out)
{
    put_u32(out, (uint32_t)e->obj->nlabels);
    for (size_t i = 0; i < e->obj->nlabels; i++) {
        const ObjLabel *lb = &e->obj->labels[i];
        put_string(e, out, lb->name);
        put_pos(e, out, &lb->pos);
        put_expr(e, out, lb->expr, 1);
    }
}

static void encode_asserts(Encoder *e, StrBuf *out)
{
    put_u32(out, (uint32_t)e->obj->nasserts);
    for (size_t i = 0; i < e->obj->nasserts; i++) {
        const ObjAssert *as = &e->obj->asserts[i];
        put_u8(out, (uint8_t)as->kind);
        put_u8(out, (uint8_t)as->action);
        put_u16(out, 0);
        put_pos(e, out, &as->pos);
        put_expr(e, out, as->expr, 1);
        if (as->kind == OBJ_ASSERT_PAGE) {
            put_string(e, out, as->segment);
            put_u32(out, as->page);
        } else {
            put_string(e, out, as->message);
        }
    }
}

static void encode_files(Encoder *e, StrBuf *out)
{
    put_u32(out, (uint32_t)e->nfiles);
    for (size_t i = 0; i < e->nfiles; i++)
        put_u32(out, strpool_intern(&e->strings, srcfile_name(e->files[i])));
}

static void encode_strings(Encoder *e, StrBuf *out)
{
    size_t n = strpool_count(&e->strings);
    put_u32(out, (uint32_t)n);
    for (size_t i = 0; i < n; i++) {
        size_t len = strpool_len(&e->strings, (StrId)i);
        put_u32(out, (uint32_t)len);
        sb_appendn(out, strpool_str(&e->strings, (StrId)i), len);
    }
}

bool obj_encode(const ObjFile *obj, StrBuf *out)
{
    Encoder e;
    memset(&e, 0, sizeof e);
    e.obj = obj;
    e.ok = true;
    strpool_init(&e.strings);

    /*
     * Encode the sections that refer to strings and files first; then the
     * file table (which refers to strings), then the strings.
     */
    StrBuf sec[SEC_COUNT + 1];
    for (int i = 0; i <= SEC_COUNT; i++)
        sb_init(&sec[i]);
    encode_segments(&e, &sec[SEC_SEGMENTS]);
    encode_imports(&e, &sec[SEC_IMPORTS]);
    encode_exports(&e, &sec[SEC_EXPORTS]);
    encode_asserts(&e, &sec[SEC_ASSERTS]);
    encode_labels(&e, &sec[SEC_LABELS]);
    encode_files(&e, &sec[SEC_FILES]);
    encode_strings(&e, &sec[SEC_STRINGS]);

    if (e.ok) {
        /* The labels section only if there are labels (ca69 -g). */
        int nsec = obj->nlabels ? SEC_COUNT : SEC_LABELS - 1;
        sb_appendn(out, "CA69", 4);
        put_u16(out, OBJ_MAJOR);
        put_u16(out, OBJ_MINOR);
        put_u32(out, (uint32_t)nsec);
        uint32_t offset = 12 + 12 * (uint32_t)nsec;
        for (int i = 1; i <= nsec; i++) {
            put_u32(out, (uint32_t)i);
            put_u32(out, offset);
            put_u32(out, (uint32_t)sec[i].len);
            offset += (uint32_t)sec[i].len;
        }
        for (int i = 1; i <= nsec; i++)
            sb_appendn(out, sb_cstr(&sec[i]), sec[i].len);
    }

    for (int i = 0; i <= SEC_COUNT; i++)
        sb_free(&sec[i]);
    strpool_free(&e.strings);
    free(e.file_map);
    free(e.files);
    return e.ok;
}

bool obj_write(const ObjFile *obj, const char *path)
{
    StrBuf data = STRBUF_INIT;
    bool ok = obj_encode(obj, &data) && write_file(path, sb_cstr(&data), data.len);
    sb_free(&data);
    return ok;
}

/* ---- Decoding ---- */

typedef struct Decoder {
    const char *name;
    ObjFile *obj;
    const uint8_t *p;   /* the section being read */
    const uint8_t *end;
    const char *section;
    bool failed;
    StrId *strings;     /* the string table, interned in obj->pool */
    size_t nstrings;
    uint32_t *files;    /* the file table: srcfile ids */
    size_t nfiles;
    size_t nsegs;       /* the number of segments the file declares */
} Decoder;

/* Report the first problem found. */
CA69_PRINTF(2, 3) static void bad(Decoder *d, const char *fmt, ...)
{
    if (d->failed)
        return;
    d->failed = true;
    StrBuf sb = STRBUF_INIT;
    va_list ap;
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    diag_error(NULL, "%s: not a valid object file: %s", d->name, sb_cstr(&sb));
    sb_free(&sb);
}

static size_t remaining(const Decoder *d)
{
    return (size_t)(d->end - d->p);
}

/* Whether `n` more bytes are there; reports it if not. */
static bool have(Decoder *d, size_t n)
{
    if (d->failed)
        return false;
    if (remaining(d) < n) {
        bad(d, "the %s section ends too soon", d->section);
        return false;
    }
    return true;
}

static uint32_t get_bytes(Decoder *d, int n)
{
    if (!have(d, (size_t)n))
        return 0;
    uint32_t v = 0;
    for (int i = 0; i < n; i++)
        v |= (uint32_t)d->p[i] << (8 * i);
    d->p += n;
    return v;
}

static uint8_t get_u8(Decoder *d)
{
    return (uint8_t)get_bytes(d, 1);
}

static uint16_t get_u16(Decoder *d)
{
    return (uint16_t)get_bytes(d, 2);
}

static uint32_t get_u32(Decoder *d)
{
    return get_bytes(d, 4);
}

/*
 * A count of entries, each at least `min_size` bytes: a count the section
 * can't hold is reported before anything is allocated for it.
 */
static uint32_t get_count(Decoder *d, size_t min_size)
{
    uint32_t n = get_u32(d);
    if (!d->failed && n > remaining(d) / min_size) {
        bad(d, "the %s section ends too soon", d->section);
        return 0;
    }
    return n;
}

static StrId get_string(Decoder *d)
{
    uint32_t i = get_u32(d);
    if (d->failed)
        return 0;
    if (i >= d->nstrings) {
        bad(d, "string %lu doesn't exist", (unsigned long)i);
        return 0;
    }
    return d->strings[i];
}

/* A name: a string that isn't empty. */
static StrId get_name(Decoder *d, const char *what)
{
    StrId s = get_string(d);
    if (!d->failed && strpool_len(&d->obj->pool, s) == 0)
        bad(d, "%s with an empty name", what);
    return s;
}

static ObjAddrSize get_addrsize(Decoder *d)
{
    uint8_t v = get_u8(d);
    if (v > OBJ_ADDR_DIRECT) {
        bad(d, "address size %u is unknown", v);
        return OBJ_ADDR_ABSOLUTE;
    }
    return (ObjAddrSize)v;
}

static SrcPos get_pos(Decoder *d)
{
    SrcPos pos = SRCPOS_NONE;
    uint32_t file = get_u32(d);
    pos.line = get_u32(d);
    pos.col = get_u32(d);
    if (d->failed || file == 0)
        return pos;
    if (file > d->nfiles)
        bad(d, "source file %lu doesn't exist", (unsigned long)file);
    else
        pos.file = d->files[file - 1];
    return pos;
}

/* An expression; NULL after a problem. Its nodes get position `pos`. */
static Expr *get_expr(Decoder *d, const SrcPos *pos, int depth)
{
    if (depth > OBJ_MAX_EXPR_DEPTH) {
        bad(d, "an expression is nested more than %d deep", OBJ_MAX_EXPR_DEPTH);
        return NULL;
    }
    uint8_t tag = get_u8(d);
    if (d->failed)
        return NULL;
    switch (tag) {
    case TAG_CONST: {
        uint32_t v = get_u32(d);
        return d->failed ? NULL : expr_const(*pos, expr_wrap(v));
    }
    case TAG_IMPORT:
    case TAG_SEGMENT: {
        uint32_t i = get_u32(d);
        bool import = tag == TAG_IMPORT;
        if (d->failed)
            return NULL;
        if (i >= (import ? d->obj->nimports : d->nsegs)) {
            bad(d, "%s %lu doesn't exist", import ? "import" : "segment", (unsigned long)i);
            return NULL;
        }
        return import ? expr_symbol(*pos, i) : expr_segment(*pos, i);
    }
    default:
        break;
    }
    for (int op = 0; op < OP_COUNT; op++) {
        if (op_tags[op] != tag)
            continue;
        Expr *left = get_expr(d, pos, depth + 1);
        if (!left)
            return NULL;
        if (is_unary_tag(tag))
            return expr_unary(*pos, (ExprOp)op, left);
        Expr *right = get_expr(d, pos, depth + 1);
        if (!right) {
            expr_free(left);
            return NULL;
        }
        return expr_binary(*pos, (ExprOp)op, left, right);
    }
    bad(d, "expression tag $%02X is unknown", tag);
    return NULL;
}

static void decode_strings(Decoder *d)
{
    uint32_t n = get_count(d, 4);
    d->strings = xmalloc((n ? n : 1) * sizeof *d->strings);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        uint32_t len = get_u32(d);
        if (!have(d, len))
            return;
        if (memchr(d->p, 0, len)) {
            bad(d, "string %lu contains a NUL byte", (unsigned long)i);
            return;
        }
        d->strings[d->nstrings++] = strpool_intern_n(&d->obj->pool, (const char *)d->p, len);
        d->p += len;
    }
}

static void decode_files(Decoder *d)
{
    uint32_t n = get_count(d, 4);
    d->files = xmalloc((n ? n : 1) * sizeof *d->files);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        StrId name = get_name(d, "a source file");
        if (!d->failed)
            d->files[d->nfiles++] = srcfile_add(strpool_str(&d->obj->pool, name));
    }
}

static void decode_imports(Decoder *d)
{
    ObjFile *obj = d->obj;
    uint32_t n = get_count(d, 17);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        StrId name = get_name(d, "an import");
        ObjAddrSize size = get_addrsize(d);
        SrcPos pos = get_pos(d);
        if (d->failed)
            return;
        for (size_t j = 0; j < obj->nimports; j++) {
            if (obj->imports[j].name == name) {
                bad(d, "'%s' is imported twice", strpool_str(&obj->pool, name));
                return;
            }
        }
        add_import(obj, name, size, &pos);
    }
}

static void decode_fixups(Decoder *d, size_t seg)
{
    ObjSegment *s = &d->obj->segs[seg];
    uint32_t n = get_count(d, 22);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        uint32_t offset = get_u32(d);
        uint8_t kind = get_u8(d);
        SrcPos pos = get_pos(d);
        if (d->failed)
            return;
        if (kind < OBJ_FIX_BYTE || kind > OBJ_FIX_DIRECT) {
            bad(d, "fixup kind %u is unknown", kind);
            return;
        }
        if (!obj_initialized(s, offset, obj_fixup_width((ObjFixupKind)kind))) {
            bad(d, "a fixup at offset %lu is outside the initialized bytes of segment '%s'",
                (unsigned long)offset, strpool_str(&d->obj->pool, s->name));
            return;
        }
        Expr *e = get_expr(d, &pos, 1);
        if (!e)
            return;
        obj_add_fixup(d->obj, seg, offset, (ObjFixupKind)kind, e, &pos);
    }
}

/* The initialized bytes of segment `seg`. */
static void decode_runs(Decoder *d, size_t seg)
{
    ObjSegment *s = &d->obj->segs[seg];
    const char *name = strpool_str(&d->obj->pool, s->name);
    uint32_t n = get_count(d, 9);
    uint32_t end = 0; /* of the last run */
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        uint32_t offset = get_u32(d);
        uint32_t len = get_u32(d);
        if (d->failed)
            return;
        if (len == 0) {
            bad(d, "segment '%s' has an empty run of bytes", name);
            return;
        }
        if (offset < end) {
            bad(d, "the runs of bytes in segment '%s' are out of order or overlap", name);
            return;
        }
        if ((uint64_t)offset + len > s->size) {
            bad(d, "a run of bytes at offset %lu is outside segment '%s'", (unsigned long)offset,
                name);
            return;
        }
        if (!have(d, len))
            return;
        obj_add_run(d->obj, seg, offset, d->p, len);
        d->p += len;
        end = offset + len;
    }
}

static void decode_segments(Decoder *d)
{
    ObjFile *obj = d->obj;
    uint32_t n = get_count(d, 24);
    d->nsegs = n;
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        StrId name = get_name(d, "a segment");
        ObjAddrSize size = get_addrsize(d);
        uint8_t flags = get_u8(d);
        uint16_t reserved = get_u16(d);
        uint32_t align = get_u32(d);
        uint32_t len = get_u32(d);
        if (d->failed)
            return;
        const char *s = strpool_str(&obj->pool, name);
        for (size_t j = 0; j < obj->nsegs; j++) {
            if (obj->segs[j].name == name) {
                bad(d, "segment '%s' appears twice", s);
                return;
            }
        }
        if (flags != 0 || reserved != 0) {
            bad(d, "segment '%s' has flags this version doesn't know", s);
            return;
        }
        if (align == 0 || (align & (align - 1)) != 0) {
            bad(d, "segment '%s' has alignment %lu, which isn't a power of two", s,
                (unsigned long)align);
            return;
        }
        if (len > OBJ_MAX_SEGMENT_SIZE) {
            bad(d, "segment '%s' is larger than 64K", s);
            return;
        }
        size_t seg = add_segment(obj, name, size, align, NULL, len);
        decode_runs(d, seg);
        decode_fixups(d, seg);
    }
}

static void decode_exports(Decoder *d)
{
    ObjFile *obj = d->obj;
    uint32_t n = get_count(d, 19);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        StrId name = get_name(d, "an export");
        ObjAddrSize size = get_addrsize(d);
        uint8_t kind = get_u8(d);
        if (!d->failed && kind != OBJ_EXPORT_LABEL && kind != OBJ_EXPORT_CONSTANT) {
            bad(d, "export kind %u is unknown", kind);
            return;
        }
        SrcPos pos = get_pos(d);
        if (d->failed)
            return;
        for (size_t j = 0; j < obj->nexports; j++) {
            if (obj->exports[j].name == name) {
                bad(d, "'%s' is exported twice", strpool_str(&obj->pool, name));
                return;
            }
        }
        Expr *e = get_expr(d, &pos, 1);
        if (!e)
            return;
        add_export(obj, name, size, (ObjExportKind)kind, e, &pos);
    }
}

static void decode_labels(Decoder *d)
{
    ObjFile *obj = d->obj;
    uint32_t n = get_count(d, 17);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        StrId name = get_name(d, "a label");
        SrcPos pos = get_pos(d);
        if (d->failed)
            return;
        Expr *e = get_expr(d, &pos, 1);
        if (!e)
            return;
        add_label(obj, name, e, &pos);
    }
}

static void decode_asserts(Decoder *d)
{
    uint32_t n = get_count(d, 25);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        uint8_t kind = get_u8(d);
        uint8_t action = get_u8(d);
        uint16_t reserved = get_u16(d);
        SrcPos pos = get_pos(d);
        if (d->failed)
            return;
        if (kind != OBJ_ASSERT_EXPR && kind != OBJ_ASSERT_PAGE) {
            bad(d, "assertion kind %u is unknown", kind);
            return;
        }
        if (action != OBJ_ASSERT_ERROR && action != OBJ_ASSERT_WARNING) {
            bad(d, "assertion action %u is unknown", action);
            return;
        }
        if (reserved != 0) {
            bad(d, "an assertion's reserved field isn't 0");
            return;
        }
        Expr *e = get_expr(d, &pos, 1);
        if (!e)
            return;
        StrId str = get_string(d);
        uint32_t page = kind == OBJ_ASSERT_PAGE ? get_u32(d) : 0;
        if (!d->failed && kind == OBJ_ASSERT_PAGE) {
            bool named = strpool_len(&d->obj->pool, str) > 0;
            if (page > (named ? 0u : 255u))
                bad(d, "a page assertion has page %lu", (unsigned long)page);
        }
        if (d->failed) {
            expr_free(e);
            return;
        }
        ObjAssert *as = add_assert(d->obj, (ObjAssertKind)kind, (ObjAssertAction)action, e, &pos);
        if (kind == OBJ_ASSERT_PAGE) {
            as->segment = str;
            as->page = (uint8_t)page;
        } else {
            as->message = str;
        }
    }
}

bool obj_decode(ObjFile *obj, const char *name, const uint8_t *data, size_t len)
{
    Decoder d;
    memset(&d, 0, sizeof d);
    d.name = name;
    d.obj = obj;
    d.p = data;
    d.end = data + len;
    d.section = "header";

    if (len < 12 || memcmp(data, "CA69", 4) != 0) {
        bad(&d, "it doesn't start with the ca69 object file header");
        return false;
    }
    d.p += 4;
    uint16_t major = get_u16(&d);
    uint16_t minor = get_u16(&d);
    if (major != OBJ_MAJOR) {
        bad(&d, "it is version %u.%u, and only version %d.x is supported", major, minor,
            OBJ_MAJOR);
        return false;
    }

    /* The directory. */
    d.section = "directory";
    uint32_t nsections = get_count(&d, 12);
    const uint8_t *start[SEC_COUNT + 1] = { NULL };
    size_t size[SEC_COUNT + 1] = { 0 };
    for (uint32_t i = 0; i < nsections && !d.failed; i++) {
        uint32_t id = get_u32(&d);
        uint32_t offset = get_u32(&d);
        uint32_t n = get_u32(&d);
        if (d.failed)
            break;
        if ((uint64_t)offset + n > len) {
            bad(&d, "section %lu is outside the file", (unsigned long)id);
            break;
        }
        if (id < 1 || id > SEC_COUNT)
            continue; /* from a later minor version */
        if (start[id]) {
            bad(&d, "the %s section appears twice", section_names[id]);
            break;
        }
        start[id] = data + offset;
        size[id] = n;
    }

    /* The sections, in an order that has what each refers to read first. */
    static const int order[SEC_COUNT] = { SEC_STRINGS, SEC_FILES,   SEC_IMPORTS, SEC_SEGMENTS,
                                          SEC_EXPORTS, SEC_ASSERTS, SEC_LABELS };
    static void (*const decoders[SEC_COUNT + 1])(Decoder *) = {
        NULL, decode_strings, decode_files, decode_segments, decode_imports, decode_exports,
        decode_asserts, decode_labels,
    };
    for (int i = 0; i < SEC_COUNT && !d.failed; i++) {
        int id = order[i];
        static const uint8_t empty[4] = { 0, 0, 0, 0 }; /* an absent section: no entries */
        d.p = start[id] ? start[id] : empty;
        d.end = start[id] ? start[id] + size[id] : empty + sizeof empty;
        d.section = section_names[id];
        decoders[id](&d);
        if (!d.failed && d.p != d.end)
            bad(&d, "the %s section has bytes left over", d.section);
    }

    free(d.strings);
    free(d.files);
    return !d.failed;
}

bool obj_read(ObjFile *obj, const char *path)
{
    StrBuf data = STRBUF_INIT;
    bool ok = read_file(path, &data) &&
              obj_decode(obj, path, (const uint8_t *)sb_cstr(&data), data.len);
    sb_free(&data);
    return ok;
}
