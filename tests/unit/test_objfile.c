/* Tests for object files (objfile): the model, encoding and decoding. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/objfile.h"
#include "test.h"

static unsigned errors;
static char *last_error;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity < DIAG_ERROR)
        return;
    errors++;
    free(last_error);
    last_error = xstrdup(d->message);
}

static void capture(void)
{
    errors = 0;
    free(last_error);
    last_error = NULL;
    diag_set_sink(capture_sink, NULL);
}

static void release(void)
{
    diag_set_sink(NULL, NULL);
}

static SrcPos pos_in(const char *file, uint32_t line, uint32_t col)
{
    SrcPos pos = { srcfile_add(file), line, col };
    return pos;
}

static Expr *num(int32_t v)
{
    return expr_const(SRCPOS_NONE, v);
}

static Expr *bin(ExprOp op, Expr *l, Expr *r)
{
    return expr_binary(SRCPOS_NONE, op, l, r);
}

/* An object using every kind of entry, fixup and expression leaf. */
static void build_sample(ObjFile *obj)
{
    obj_init(obj);
    SrcPos a1 = pos_in("a.s", 1, 1), a3 = pos_in("a.s", 3, 9), a5 = pos_in("a.s", 5, 13);
    SrcPos b1 = pos_in("b.inc", 1, 2);
    size_t putc_ = obj_add_import(obj, "putc", OBJ_ADDR_ABSOLUTE, &a3);
    size_t dpv = obj_add_import(obj, "dp_var", OBJ_ADDR_DIRECT, &b1);

    static const uint8_t code[] = { 0xBD, 0, 0, 0x20, 0, 0x86, 0, 0xA6, 0x80, 0x96, 0,
                                    0x16, 0, 0, 0, 0, 0, 0 };
    size_t cs = obj_add_segment(obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, code, sizeof code);
    static const uint8_t data[] = { 1, 2, 3 };
    size_t ds = obj_add_segment(obj, "DATA", OBJ_ADDR_DIRECT, 256, data, sizeof data);
    obj_add_segment(obj, "EMPTY", OBJ_ADDR_ABSOLUTE, 1, NULL, 0);
    /* Initialized bytes at 4-6 (two runs that join) and 32-34. */
    size_t vs = obj_add_segment(obj, "VARS", OBJ_ADDR_ABSOLUTE, 4, NULL, 40);
    obj_add_run(obj, vs, 4, data, 2);
    obj_add_run(obj, vs, 6, data, 1);
    obj_add_run(obj, vs, 32, data, 3);
    obj_add_fixup(obj, vs, 33, OBJ_FIX_WORD, expr_segment(a1, (uint32_t)vs), &a1);

    obj_add_fixup(obj, cs, 1, OBJ_FIX_WORD, expr_symbol(a5, (uint32_t)putc_), &a5);
    obj_add_fixup(obj, cs, 4, OBJ_FIX_SBYTE,
                  bin(OP_SUB, expr_segment(a5, (uint32_t)ds),
                      bin(OP_ADD, expr_segment(a5, (uint32_t)cs), num(5))),
                  &a5);
    obj_add_fixup(obj, cs, 6, OBJ_FIX_BYTE,
                  expr_unary(a5, OP_HIBYTE, bin(OP_ADD, expr_segment(a5, (uint32_t)ds), num(2))),
                  &b1);
    obj_add_fixup(obj, cs, 8, OBJ_FIX_OFFSET5, num(-3), &SRCPOS_NONE);
    obj_add_fixup(obj, cs, 10, OBJ_FIX_DIRECT, expr_symbol(a5, (uint32_t)dpv), &a5);
    obj_add_fixup(obj, cs, 12, OBJ_FIX_WRAP16, bin(OP_MAX, num(-70000), num(INT32_MIN)), &a5);
    obj_add_fixup(obj, cs, 14, OBJ_FIX_LONG, bin(OP_MUL, num(0x12345), num(-1)), &a5);

    obj_add_export(obj, "start", OBJ_ADDR_ABSOLUTE, OBJ_EXPORT_LABEL,
                   expr_segment(a1, (uint32_t)cs), &a1);
    obj_add_export(obj, "count", OBJ_ADDR_ABSOLUTE, OBJ_EXPORT_CONSTANT, num(42), &SRCPOS_NONE);
    obj_add_export(obj, "zp", OBJ_ADDR_DIRECT, OBJ_EXPORT_LABEL,
                   bin(OP_ADD, expr_segment(b1, (uint32_t)ds), num(1)),
                   &b1);

    obj_add_assert(obj, OBJ_ASSERT_ERROR,
                   bin(OP_LT, expr_segment(a3, (uint32_t)cs), expr_symbol(a3, (uint32_t)putc_)),
                   "CODE is too high", &a3);
    obj_add_assert(obj, OBJ_ASSERT_WARNING, bin(OP_EQ, expr_segment(b1, (uint32_t)vs), num(0)), "",
                   &b1);
    obj_add_page_assert(obj, expr_symbol(a5, (uint32_t)dpv), "", 0x20, &a5);
    obj_add_page_assert(obj, bin(OP_ADD, expr_segment(a5, (uint32_t)ds), num(2)), "DATA", 0x20,
                        &a5);

    /* Debug information (ca69 -g). */
    obj_add_file_size(obj, a1.file, 120);
    obj_add_file_size(obj, b1.file, 0);
    size_t k = obj_add_line(obj, &a1, OBJ_LINE_SOURCE, 0);
    ObjLine *ln = &obj->lines[k];
    obj_add_span(&ln->spans, &ln->nspans, &ln->spans_cap, (uint32_t)cs, 0, 3);
    obj_add_span(&ln->spans, &ln->nspans, &ln->spans_cap, (uint32_t)ds, 1, 2);
    obj_add_line(obj, &b1, OBJ_LINE_MACRO, 2);
    k = obj_add_line(obj, &a5, OBJ_LINE_SOURCE, 1); /* in a .repeat */
    ln = &obj->lines[k];
    obj_add_span(&ln->spans, &ln->nspans, &ln->spans_cap, (uint32_t)cs, 17, 1);
    k = obj_add_scope(obj, "", OBJ_SCOPE_FILE, 0, 18, 0);
    ObjScope *sc = &obj->scopes[k];
    obj_add_span(&sc->spans, &sc->nspans, &sc->spans_cap, (uint32_t)cs, 0, 18);
    k = obj_add_scope(obj, "pr", OBJ_SCOPE_PROC, 1, 4, 2);
    sc = &obj->scopes[k];
    obj_add_span(&sc->spans, &sc->nspans, &sc->spans_cap, (uint32_t)cs, 3, 4);
    obj_add_scope(obj, "pt", OBJ_SCOPE_STRUCT, 1, 3, 0);
    ObjSymbol *sym = obj_add_symbol(obj, "start", OBJ_SYM_LABEL, OBJ_ADDR_ABSOLUTE,
                                    expr_segment(a1, (uint32_t)cs), &a1);
    sym->exported = true;
    sym->size = 3;
    static const uint32_t defs[] = { 0 }, refs[] = { 1, 2 };
    obj_symbol_lines(sym, defs, 1, refs, 2);
    sym = obj_add_symbol(obj, "pr", OBJ_SYM_LABEL, OBJ_ADDR_ABSOLUTE,
                         bin(OP_ADD, expr_segment(a3, (uint32_t)cs), num(3)), &a3);
    sym->size = 4;
    /* The same cheap local name twice. */
    sym = obj_add_symbol(obj, "@loop", OBJ_SYM_LABEL, OBJ_ADDR_ABSOLUTE,
                         bin(OP_ADD, expr_segment(a3, (uint32_t)cs), num(3)), &a3);
    sym->scope = 1;
    sym->parent = 2;
    sym = obj_add_symbol(obj, "@loop", OBJ_SYM_LABEL, OBJ_ADDR_ABSOLUTE,
                         bin(OP_ADD, expr_segment(a5, (uint32_t)cs), num(9)), &a5);
    sym->scope = 1;
    sym->parent = 2;
    obj_add_symbol(obj, "rom", OBJ_SYM_CONSTANT, OBJ_ADDR_ABSOLUTE, num(0xC000), &b1);
    sym = obj_add_symbol(obj, "yy", OBJ_SYM_CONSTANT, OBJ_ADDR_DIRECT, num(1), &b1);
    sym->scope = 2;
    sym->size = 2;
    obj_add_symbol(obj, "later", OBJ_SYM_CONSTANT, OBJ_ADDR_ABSOLUTE, NULL, &b1); /* no value */
    sym = obj_add_symbol(obj, "putc", OBJ_SYM_IMPORT, OBJ_ADDR_ABSOLUTE, NULL, &a3);
    sym->import = (uint32_t)putc_;
    obj_symbol_lines(sym, defs, 1, NULL, 0);
}

static char *print(const Expr *e)
{
    StrBuf sb = STRBUF_INIT;
    expr_print(&sb, e, NULL, NULL);
    return sb_detach(&sb);
}

static void check_pos_(const SrcPos *a, const SrcPos *b, int line)
{
    if (a->file != b->file || a->line != b->line || a->col != b->col)
        test_fail_(__FILE__, line, "position %s:%lu:%lu, expected %s:%lu:%lu",
                   srcfile_name(a->file) ? srcfile_name(a->file) : "-", (unsigned long)a->line,
                   (unsigned long)a->col, srcfile_name(b->file) ? srcfile_name(b->file) : "-",
                   (unsigned long)b->line, (unsigned long)b->col);
}

static void check_expr_(const Expr *a, const Expr *b, int line)
{
    char *pa = print(a), *pb = print(b);
    if (strcmp(pa, pb) != 0)
        test_fail_(__FILE__, line, "expression %s, expected %s", pa, pb);
    free(pa);
    free(pb);
}

#define CHECK_POS(a, b) check_pos_((a), (b), __LINE__)
#define CHECK_EXPR(a, b) check_expr_((a), (b), __LINE__)

static void check_spans(const ObjSpan *a, size_t na, const ObjSpan *b, size_t nb)
{
    CHECK_INT_EQ(na, nb);
    for (size_t i = 0; i < na && i < nb; i++) {
        CHECK_INT_EQ(a[i].seg, b[i].seg);
        CHECK_INT_EQ(a[i].offset, b[i].offset);
        CHECK_INT_EQ(a[i].size, b[i].size);
    }
}

/* Check that two objects are the same. */
static void check_same(const ObjFile *x, const ObjFile *y)
{
    CHECK_INT_EQ(x->nsegs, y->nsegs);
    for (size_t i = 0; i < x->nsegs && i < y->nsegs; i++) {
        const ObjSegment *a = &x->segs[i], *b = &y->segs[i];
        CHECK_STR_EQ(strpool_str(&x->pool, a->name), strpool_str(&y->pool, b->name));
        CHECK_INT_EQ(a->addrsize, b->addrsize);
        CHECK_INT_EQ(a->align, b->align);
        CHECK_INT_EQ(a->size, b->size);
        CHECK(a->size == b->size && memcmp(a->data, b->data, a->size) == 0);
        CHECK_INT_EQ(a->nruns, b->nruns);
        for (size_t j = 0; j < a->nruns && j < b->nruns; j++) {
            CHECK_INT_EQ(a->runs[j].offset, b->runs[j].offset);
            CHECK_INT_EQ(a->runs[j].len, b->runs[j].len);
        }
        CHECK_INT_EQ(a->nfixups, b->nfixups);
        for (size_t j = 0; j < a->nfixups && j < b->nfixups; j++) {
            CHECK_INT_EQ(a->fixups[j].offset, b->fixups[j].offset);
            CHECK_INT_EQ(a->fixups[j].kind, b->fixups[j].kind);
            CHECK_POS(&a->fixups[j].pos, &b->fixups[j].pos);
            CHECK_EXPR(a->fixups[j].expr, b->fixups[j].expr);
        }
    }
    CHECK_INT_EQ(x->nimports, y->nimports);
    for (size_t i = 0; i < x->nimports && i < y->nimports; i++) {
        const ObjImport *a = &x->imports[i], *b = &y->imports[i];
        CHECK_STR_EQ(strpool_str(&x->pool, a->name), strpool_str(&y->pool, b->name));
        CHECK_INT_EQ(a->addrsize, b->addrsize);
        CHECK_POS(&a->pos, &b->pos);
    }
    CHECK_INT_EQ(x->nexports, y->nexports);
    for (size_t i = 0; i < x->nexports && i < y->nexports; i++) {
        const ObjExport *a = &x->exports[i], *b = &y->exports[i];
        CHECK_STR_EQ(strpool_str(&x->pool, a->name), strpool_str(&y->pool, b->name));
        CHECK_INT_EQ(a->addrsize, b->addrsize);
        CHECK_INT_EQ(a->kind, b->kind);
        CHECK_POS(&a->pos, &b->pos);
        CHECK_EXPR(a->expr, b->expr);
    }
    CHECK_INT_EQ(x->nsyms, y->nsyms);
    for (size_t i = 0; i < x->nsyms && i < y->nsyms; i++) {
        const ObjSymbol *a = &x->syms[i], *b = &y->syms[i];
        CHECK_STR_EQ(strpool_str(&x->pool, a->name), strpool_str(&y->pool, b->name));
        CHECK_INT_EQ(a->kind, b->kind);
        CHECK_INT_EQ(a->addrsize, b->addrsize);
        CHECK_INT_EQ(a->exported, b->exported);
        CHECK_INT_EQ(a->scope, b->scope);
        CHECK_INT_EQ(a->parent, b->parent);
        CHECK_INT_EQ(a->size, b->size);
        CHECK_POS(&a->pos, &b->pos);
        CHECK_INT_EQ(a->ndefs, b->ndefs);
        CHECK_INT_EQ(a->nrefs, b->nrefs);
        for (size_t j = 0; j < a->ndefs + a->nrefs && j < b->ndefs + b->nrefs; j++)
            CHECK_INT_EQ(a->lines[j], b->lines[j]);
        CHECK_INT_EQ(a->expr != NULL, b->expr != NULL);
        if (a->expr && b->expr)
            CHECK_EXPR(a->expr, b->expr);
        CHECK_INT_EQ(a->import, b->import);
    }
    CHECK_INT_EQ(x->nlines, y->nlines);
    for (size_t i = 0; i < x->nlines && i < y->nlines; i++) {
        const ObjLine *a = &x->lines[i], *b = &y->lines[i];
        CHECK_POS(&a->pos, &b->pos);
        CHECK_INT_EQ(a->type, b->type);
        CHECK_INT_EQ(a->count, b->count);
        check_spans(a->spans, a->nspans, b->spans, b->nspans);
    }
    CHECK_INT_EQ(x->nscopes, y->nscopes);
    for (size_t i = 0; i < x->nscopes && i < y->nscopes; i++) {
        const ObjScope *a = &x->scopes[i], *b = &y->scopes[i];
        CHECK_STR_EQ(strpool_str(&x->pool, a->name), strpool_str(&y->pool, b->name));
        CHECK_INT_EQ(a->kind, b->kind);
        CHECK_INT_EQ(a->parent, b->parent);
        CHECK_INT_EQ(a->size, b->size);
        CHECK_INT_EQ(a->sym, b->sym);
        check_spans(a->spans, a->nspans, b->spans, b->nspans);
    }
    CHECK_INT_EQ(x->nfile_sizes, y->nfile_sizes);
    for (size_t i = 0; i < x->nfile_sizes && i < y->nfile_sizes; i++) {
        CHECK_INT_EQ(x->file_sizes[i].file, y->file_sizes[i].file);
        CHECK_INT_EQ(x->file_sizes[i].size, y->file_sizes[i].size);
    }
    CHECK_INT_EQ(x->nasserts, y->nasserts);
    for (size_t i = 0; i < x->nasserts && i < y->nasserts; i++) {
        const ObjAssert *a = &x->asserts[i], *b = &y->asserts[i];
        CHECK_INT_EQ(a->kind, b->kind);
        CHECK_INT_EQ(a->action, b->action);
        CHECK_POS(&a->pos, &b->pos);
        CHECK_EXPR(a->expr, b->expr);
        CHECK_STR_EQ(strpool_str(&x->pool, a->message), strpool_str(&y->pool, b->message));
        CHECK_STR_EQ(strpool_str(&x->pool, a->segment), strpool_str(&y->pool, b->segment));
        CHECK_INT_EQ(a->page, b->page);
    }
}

static bool decode(ObjFile *obj, const StrBuf *data)
{
    obj_init(obj);
    return obj_decode(obj, "test.o", (const uint8_t *)sb_cstr(data), data->len);
}

static void test_round_trip(void)
{
    ObjFile a, b;
    build_sample(&a);
    StrBuf enc = STRBUF_INIT, enc2 = STRBUF_INIT;
    CHECK(obj_encode(&a, &enc));
    capture();
    CHECK(decode(&b, &enc));
    release();
    CHECK_INT_EQ(errors, 0);
    check_same(&a, &b);

    /* Encoding the decoded object gives the same bytes. */
    CHECK(obj_encode(&b, &enc2));
    CHECK(enc.len == enc2.len && memcmp(enc.data, enc2.data, enc.len) == 0);

    sb_free(&enc);
    sb_free(&enc2);
    obj_free(&a);
    obj_free(&b);
}

static uint32_t u32_at(const StrBuf *sb, size_t offset)
{
    const uint8_t *p = (const uint8_t *)sb->data + offset;
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* Compare `n` bytes at `offset` with a hex string such as "01 02". */
static void check_bytes_(const StrBuf *sb, size_t offset, const char *hex, int line)
{
    StrBuf got = STRBUF_INIT;
    size_t n = (strlen(hex) + 1) / 3;
    for (size_t i = 0; i < n; i++)
        sb_printf(&got, i ? " %02x" : "%02x",
                  offset + i < sb->len ? (unsigned)(uint8_t)sb->data[offset + i] : 0x100u);
    if (strcmp(sb_cstr(&got), hex) != 0)
        test_fail_(__FILE__, line, "bytes at %lu: %s, expected %s", (unsigned long)offset,
                   sb_cstr(&got), hex);
    sb_free(&got);
}

#define CHECK_BYTES(sb, offset, hex) check_bytes_((sb), (offset), (hex), __LINE__)

/* The encoding pinned down byte by byte, as docs/OBJECT.md describes it. */
static void test_layout(void)
{
    ObjFile obj;
    obj_init(&obj);
    StrBuf enc = STRBUF_INIT;
    CHECK(obj_encode(&obj, &enc));
    /* Header, then six directory entries, then the sections in id order. */
    CHECK_INT_EQ(enc.len, 12 + 6 * 12 + 8 + 4 + 4 + 4 + 4 + 4);
    CHECK_BYTES(&enc, 0, "43 41 36 39 01 00 00 00 06 00 00 00");
    CHECK_BYTES(&enc, 12, "01 00 00 00 54 00 00 00 08 00 00 00"); /* strings at 84 */
    CHECK_BYTES(&enc, 24, "02 00 00 00 5c 00 00 00 04 00 00 00");
    CHECK_BYTES(&enc, 72, "06 00 00 00 6c 00 00 00 04 00 00 00");
    /* The string table always has the empty string first. */
    CHECK_BYTES(&enc, 84, "01 00 00 00 00 00 00 00");
    sb_clear(&enc);
    obj_free(&obj);

    /*
     * Each section of the debug information is written only if it has
     * entries: a scope and a symbol add the scopes and symbols (ids 9 and
     * 7), in id order.
     */
    obj_init(&obj);
    obj_add_scope(&obj, "", OBJ_SCOPE_FILE, 0, 2, 0);
    obj_add_symbol(&obj, "x", OBJ_SYM_CONSTANT, OBJ_ADDR_DIRECT, num(1), &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    CHECK_BYTES(&enc, 0, "43 41 36 39 01 00 00 00 08 00 00 00");
    CHECK_BYTES(&enc, 84, "07 00 00 00");
    CHECK_BYTES(&enc, 96, "09 00 00 00");
    size_t syms = u32_at(&enc, 88), scopes = u32_at(&enc, 100);
    CHECK_BYTES(&enc, syms,
                "01 00 00 00 "             /* one symbol */
                "01 00 00 00 02 01 02 00 " /* "x", a constant, direct, a value */
                "00 00 00 00 00 00 00 00 " /* scope 0, no parent */
                "00 00 00 00 "             /* no size */
                "00 00 00 00 00 00 00 00 00 00 00 00 " /* no position */
                "00 00 00 00 00 00 00 00 " /* no lines */
                "01 01 00 00 00");         /* 1 */
    CHECK_BYTES(&enc, scopes,
                "01 00 00 00 "             /* one scope */
                "00 00 00 00 00 00 00 00 " /* "", the file's */
                "00 00 00 00 02 00 00 00 " /* no parent, 2 bytes */
                "00 00 00 00 00 00 00 00"); /* no symbol, no spans */
    sb_clear(&enc);
    obj_free(&obj);

    /* A segment with one fixup: jsr f+1. */
    obj_init(&obj);
    size_t f = obj_add_import(&obj, "f", OBJ_ADDR_ABSOLUTE, &SRCPOS_NONE);
    static const uint8_t code[] = { 0xBD, 0, 0 };
    size_t seg = obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, code, 3);
    obj_add_fixup(&obj, seg, 1, OBJ_FIX_WORD,
                  bin(OP_ADD, expr_symbol(SRCPOS_NONE, (uint32_t)f), num(1)), &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    size_t segs = u32_at(&enc, 12 + 2 * 12 + 4);
    CHECK_INT_EQ(u32_at(&enc, 12 + 2 * 12), 3);
    CHECK_BYTES(&enc, segs,
                "01 00 00 00 "                         /* one segment */
                "01 00 00 00 00 00 00 00 "             /* "CODE", absolute, flags */
                "01 00 00 00 03 00 00 00 "             /* align 1, 3 bytes */
                "01 00 00 00 00 00 00 00 03 00 00 00 " /* one run: offset 0, 3 bytes */
                "bd 00 00 "
                "01 00 00 00 01 00 00 00 03 "          /* one fixup: offset 1, WORD */
                "00 00 00 00 00 00 00 00 00 00 00 00 " /* no position */
                "27 02 00 00 00 00 01 01 00 00 00");    /* (+ import#0 1) */
    size_t strings = u32_at(&enc, 12 + 4);
    CHECK_BYTES(&enc, strings, "03 00 00 00 00 00 00 00 04 00 00 00 43 4f 44 45 01 00 00 00 66");
    sb_clear(&enc);
    obj_free(&obj);

    /* An assertion: a warning, "f = 2", no message. */
    obj_init(&obj);
    f = obj_add_import(&obj, "f", OBJ_ADDR_ABSOLUTE, &SRCPOS_NONE);
    obj_add_assert(&obj, OBJ_ASSERT_WARNING,
                   bin(OP_EQ, expr_symbol(SRCPOS_NONE, (uint32_t)f), num(2)), "", &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    size_t asserts = u32_at(&enc, 12 + 5 * 12 + 4);
    CHECK_INT_EQ(u32_at(&enc, 12 + 5 * 12), 6);
    CHECK_BYTES(&enc, asserts,
                "01 00 00 00 "                         /* one assertion */
                "01 02 00 00 "                         /* an expression, warning */
                "00 00 00 00 00 00 00 00 00 00 00 00 " /* no position */
                "2a 02 00 00 00 00 01 02 00 00 00 "    /* (= import#0 2) */
                "00 00 00 00");                        /* no message */
    sb_clear(&enc);
    obj_free(&obj);

    /* A page assertion: f in page $20. */
    obj_init(&obj);
    f = obj_add_import(&obj, "f", OBJ_ADDR_DIRECT, &SRCPOS_NONE);
    obj_add_page_assert(&obj, expr_symbol(SRCPOS_NONE, (uint32_t)f), "", 0x20, &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    asserts = u32_at(&enc, 12 + 5 * 12 + 4);
    CHECK_BYTES(&enc, asserts,
                "01 00 00 00 "                         /* one assertion */
                "02 01 00 00 "                         /* a page, error */
                "00 00 00 00 00 00 00 00 00 00 00 00 " /* no position */
                "02 00 00 00 00 "                      /* import#0 */
                "00 00 00 00 "                         /* no segment */
                "20 00 00 00");                        /* page $20 */
    sb_free(&enc);
    obj_free(&obj);
}

/* Patch a little-endian u16 or u32. */
static void put16(StrBuf *sb, size_t offset, uint16_t v)
{
    sb->data[offset] = (char)(v & 0xFF);
    sb->data[offset + 1] = (char)(v >> 8);
}

static void append32(StrBuf *sb, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        sb_appendc(sb, (char)((v >> (8 * i)) & 0xFF));
}

/* Decode and expect failure with an error containing `fragment`. */
static void check_rejected_(const StrBuf *data, const char *fragment, int line)
{
    ObjFile obj;
    capture();
    bool ok = decode(&obj, data);
    release();
    if (ok)
        test_fail_(__FILE__, line, "decoded, expected \"%s\"", fragment);
    else if (errors != 1 || !last_error || !strstr(last_error, fragment))
        test_fail_(__FILE__, line, "%u errors, last \"%s\", expected \"%s\"", errors,
                   last_error ? last_error : "", fragment);
    obj_free(&obj);
}

#define CHECK_REJECTED(data, fragment) check_rejected_((data), (fragment), __LINE__)

static void test_versions(void)
{
    ObjFile obj;
    obj_init(&obj);
    StrBuf enc = STRBUF_INIT;
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);

    put16(&enc, 6, 7); /* a later minor version is fine */
    capture();
    CHECK(decode(&obj, &enc));
    release();
    obj_free(&obj);

    put16(&enc, 4, 2);
    CHECK_REJECTED(&enc, "it is version 2.7, and only version 1.x is supported");
    put16(&enc, 4, 1);
    enc.data[0] = 'X';
    CHECK_REJECTED(&enc, "it doesn't start with the ca69 object file header");
    StrBuf small = STRBUF_INIT;
    sb_appendn(&small, "CA69", 4);
    CHECK_REJECTED(&small, "it doesn't start with the ca69 object file header");
    sb_free(&small);
    sb_free(&enc);
}

/* A file made of the given sections, in order. */
typedef struct Section {
    uint32_t id;
    StrBuf data;
} Section;

static void make_file(StrBuf *out, Section *secs, int n)
{
    sb_appendn(out, "CA69\1\0\0\0", 8);
    append32(out, (uint32_t)n);
    uint32_t offset = 12 + 12 * (uint32_t)n;
    for (int i = 0; i < n; i++) {
        append32(out, secs[i].id);
        append32(out, offset);
        append32(out, (uint32_t)secs[i].data.len);
        offset += (uint32_t)secs[i].data.len;
    }
    for (int i = 0; i < n; i++) {
        sb_appendn(out, sb_cstr(&secs[i].data), secs[i].data.len);
        sb_free(&secs[i].data);
    }
}

/* A strings section holding "" and "CODE". */
static void code_strings(Section *s)
{
    s->id = 1;
    sb_init(&s->data);
    append32(&s->data, 2);
    append32(&s->data, 0);
    append32(&s->data, 4);
    sb_append(&s->data, "CODE");
}

/* A segments section: CODE, 2 bytes, one BYTE fixup at offset 0 with `expr`. */
static void code_segment(Section *s, const char *expr, size_t len)
{
    s->id = 3;
    sb_init(&s->data);
    append32(&s->data, 1);
    append32(&s->data, 1);
    sb_appendn(&s->data, "\0\0\0\0", 4);
    append32(&s->data, 1);
    append32(&s->data, 2);
    append32(&s->data, 1); /* one run */
    append32(&s->data, 0);
    append32(&s->data, 2);
    sb_appendn(&s->data, "\0\0", 2);
    append32(&s->data, 1);
    append32(&s->data, 0);
    sb_appendc(&s->data, 1);
    for (int i = 0; i < 12; i++)
        sb_appendc(&s->data, 0);
    sb_appendn(&s->data, expr, len);
}

/*
 * A segments section: CODE, 4 bytes, with the runs given as offset and
 * length pairs (their bytes 0), and no fixups.
 */
static void runs_segment(Section *s, const uint32_t *runs, int nruns)
{
    s->id = 3;
    sb_init(&s->data);
    append32(&s->data, 1);
    append32(&s->data, 1);
    sb_appendn(&s->data, "\0\0\0\0", 4);
    append32(&s->data, 1);
    append32(&s->data, 4);
    append32(&s->data, (uint32_t)nruns);
    for (int i = 0; i < nruns; i++) {
        append32(&s->data, runs[2 * i]);
        append32(&s->data, runs[2 * i + 1]);
        for (uint32_t j = 0; j < runs[2 * i + 1]; j++)
            sb_appendc(&s->data, 0);
    }
    append32(&s->data, 0);
}

static void test_runs(void)
{
    StrBuf file = STRBUF_INIT;
    Section secs[2];
    static const uint32_t ok[] = { 0, 1, 1, 1, 3, 1 };
    code_strings(&secs[0]);
    runs_segment(&secs[1], ok, 3);
    make_file(&file, secs, 2);
    ObjFile obj;
    capture();
    CHECK(decode(&obj, &file));
    release();
    CHECK_INT_EQ(obj.segs[0].nruns, 2); /* adjacent runs are joined */
    CHECK_INT_EQ(obj.segs[0].runs[0].len, 2);
    CHECK(obj_initialized(&obj.segs[0], 0, 2));
    CHECK(!obj_initialized(&obj.segs[0], 1, 2));
    CHECK(obj_initialized(&obj.segs[0], 3, 1));
    obj_free(&obj);
    sb_clear(&file);

    static const uint32_t empty[] = { 0, 0 };
    code_strings(&secs[0]);
    runs_segment(&secs[1], empty, 1);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "segment 'CODE' has an empty run of bytes");
    sb_clear(&file);

    static const uint32_t order[] = { 2, 1, 0, 1 };
    code_strings(&secs[0]);
    runs_segment(&secs[1], order, 2);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "the runs of bytes in segment 'CODE' are out of order or overlap");
    sb_clear(&file);

    static const uint32_t overlap[] = { 0, 2, 1, 1 };
    code_strings(&secs[0]);
    runs_segment(&secs[1], overlap, 2);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "out of order or overlap");
    sb_clear(&file);

    static const uint32_t outside[] = { 3, 2 };
    code_strings(&secs[0]);
    runs_segment(&secs[1], outside, 1);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "a run of bytes at offset 3 is outside segment 'CODE'");
    sb_free(&file);

    /* Fixups must be in initialized bytes. */
    StrBuf enc = STRBUF_INIT;
    obj_init(&obj);
    size_t seg = obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, NULL, 4);
    obj_add_run(&obj, seg, 0, (const uint8_t *)"\0\0", 2);
    obj_add_fixup(&obj, seg, 1, OBJ_FIX_WORD, num(1), &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "a fixup at offset 1 is outside the initialized bytes of segment 'CODE'");
    sb_free(&enc);
}

static void test_sections(void)
{
    /* Unknown sections are skipped; absent ones are empty. */
    Section secs[3];
    code_strings(&secs[0]);
    code_segment(&secs[1], "\x01\x05\0\0\0", 5);
    secs[2].id = 99;
    sb_init(&secs[2].data);
    sb_append(&secs[2].data, "anything");
    StrBuf file = STRBUF_INIT;
    make_file(&file, secs, 3);
    ObjFile obj;
    capture();
    CHECK(decode(&obj, &file));
    release();
    CHECK_INT_EQ(obj.nsegs, 1);
    CHECK_INT_EQ(obj.segs[0].nfixups, 1);
    CHECK_INT_EQ(obj.segs[0].fixups[0].expr->value, 5);
    CHECK_INT_EQ(obj.nimports, 0);
    obj_free(&obj);
    sb_clear(&file);

    code_strings(&secs[0]);
    code_strings(&secs[1]);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "the strings section appears twice");
    sb_clear(&file);

    /* Leftover bytes. */
    code_strings(&secs[0]);
    sb_appendc(&secs[0].data, 0);
    make_file(&file, secs, 1);
    CHECK_REJECTED(&file, "the strings section has bytes left over");
    sb_clear(&file);

    /* A section past the end of the file. */
    code_strings(&secs[0]);
    make_file(&file, secs, 1);
    file.len -= 1;
    CHECK_REJECTED(&file, "section 1 is outside the file");
    sb_free(&file);
}

static void test_bad_expressions(void)
{
    StrBuf file = STRBUF_INIT;
    Section secs[2];

    code_strings(&secs[0]);
    code_segment(&secs[1], "\x02\x07\0\0\0", 5);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "import 7 doesn't exist");
    sb_clear(&file);

    code_strings(&secs[0]);
    code_segment(&secs[1], "\x03\x01\0\0\0", 5);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "segment 1 doesn't exist");
    sb_clear(&file);

    code_strings(&secs[0]);
    code_segment(&secs[1], "\x18\x01\0\0\0\0", 6);
    make_file(&file, secs, 2);
    CHECK_REJECTED(&file, "expression tag $18 is unknown");
    sb_clear(&file);

    /* Nesting: 1000 levels are fine, 1001 aren't. */
    for (int depth = 1000; depth <= 1001; depth++) {
        StrBuf expr = STRBUF_INIT;
        for (int i = 1; i < depth; i++)
            sb_appendc(&expr, 0x10); /* negation */
        sb_appendn(&expr, "\x01\x05\0\0\0", 5);
        code_strings(&secs[0]);
        code_segment(&secs[1], sb_cstr(&expr), expr.len);
        make_file(&file, secs, 2);
        if (depth == 1000) {
            ObjFile obj;
            capture();
            CHECK(decode(&obj, &file));
            release();
            obj_free(&obj);
        } else {
            CHECK_REJECTED(&file, "an expression is nested more than 1000 deep");
        }
        sb_clear(&file);
        sb_free(&expr);
    }
    sb_free(&file);

    /* The encoder checks expressions too. */
    ObjFile obj;
    obj_init(&obj);
    size_t seg = obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, (const uint8_t *)"\0", 1);
    obj_add_fixup(&obj, seg, 0, OBJ_FIX_BYTE, expr_symbol(SRCPOS_NONE, 0), &SRCPOS_NONE);
    StrBuf enc = STRBUF_INIT;
    capture();
    CHECK(!obj_encode(&obj, &enc));
    release();
    CHECK_STR_EQ(last_error, "internal error: expression can't be written to an object file");
    obj_free(&obj);

    obj_init(&obj);
    seg = obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, (const uint8_t *)"\0", 1);
    Expr *e = num(1);
    for (int i = 1; i < 1001; i++)
        e = expr_unary(SRCPOS_NONE, OP_NEG, e);
    obj_add_fixup(&obj, seg, 0, OBJ_FIX_BYTE, e, &SRCPOS_NONE);
    capture();
    CHECK(!obj_encode(&obj, &enc));
    release();
    CHECK_STR_EQ(last_error, "expression is nested too deeply for an object file");
    obj_free(&obj);
    sb_free(&enc);
}

static void test_bad_entries(void)
{
    /* Each object breaks one rule. */
    ObjFile obj;
    StrBuf enc = STRBUF_INIT;
    static const uint8_t two[] = { 0, 0 };

    obj_init(&obj);
    size_t seg = obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, two, 2);
    obj_add_fixup(&obj, seg, 1, OBJ_FIX_WORD, num(1), &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "a fixup at offset 1 is outside the initialized bytes of segment 'CODE'");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 3, two, 2);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "segment 'CODE' has alignment 3, which isn't a power of two");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, two, 2);
    obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, two, 2);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "segment 'CODE' appears twice");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_segment(&obj, "", OBJ_ADDR_ABSOLUTE, 1, two, 2);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "a segment with an empty name");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_import(&obj, "f", OBJ_ADDR_ABSOLUTE, &SRCPOS_NONE);
    obj_add_import(&obj, "f", OBJ_ADDR_ABSOLUTE, &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "'f' is imported twice");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_export(&obj, "x", OBJ_ADDR_ABSOLUTE, OBJ_EXPORT_CONSTANT, num(1), &SRCPOS_NONE);
    obj_add_export(&obj, "x", OBJ_ADDR_ABSOLUTE, OBJ_EXPORT_CONSTANT, num(2), &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "'x' is exported twice");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_import(&obj, "f", (ObjAddrSize)2, &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "address size 2 is unknown");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_export(&obj, "x", OBJ_ADDR_ABSOLUTE, (ObjExportKind)3, num(1), &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "export kind 3 is unknown");
    sb_clear(&enc);

    obj_init(&obj);
    seg = obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, two, 2);
    obj_add_fixup(&obj, seg, 0, (ObjFixupKind)8, num(1), &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "fixup kind 8 is unknown");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_assert(&obj, (ObjAssertAction)3, num(1), "", &SRCPOS_NONE);
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "assertion action 3 is unknown");
    sb_clear(&enc);

    obj_init(&obj);
    obj_add_assert(&obj, OBJ_ASSERT_ERROR, num(1), "", &SRCPOS_NONE);
    obj.asserts[0].kind = (ObjAssertKind)3;
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "assertion kind 3 is unknown");
    sb_clear(&enc);

    /* A page with a segment name must be 0. */
    obj_init(&obj);
    obj_add_page_assert(&obj, num(1), "DP", 0, &SRCPOS_NONE);
    obj.asserts[0].page = 2;
    CHECK(obj_encode(&obj, &enc));
    obj_free(&obj);
    CHECK_REJECTED(&enc, "a page assertion has page 2");
    sb_free(&enc);
}

/* An object with a 2-byte segment and the file's scope, for test_bad_debug_info. */
static void debug_base(ObjFile *obj)
{
    static const uint8_t two[] = { 0, 0 };
    obj_init(obj);
    obj_add_segment(obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, two, 2);
    obj_add_scope(obj, "", OBJ_SCOPE_FILE, 0, 2, 0);
}

/* Encode `obj`, free it, and expect decoding to fail with `fragment`. */
static void check_debug_rejected_(ObjFile *obj, const char *fragment, int line)
{
    StrBuf enc = STRBUF_INIT;
    CHECK(obj_encode(obj, &enc));
    obj_free(obj);
    check_rejected_(&enc, fragment, line);
    sb_free(&enc);
}

#define CHECK_DEBUG_REJECTED(obj, fragment) check_debug_rejected_((obj), (fragment), __LINE__)

/* Each object breaks one rule of the debug information. */
static void test_bad_debug_info(void)
{
    ObjFile obj;
    debug_base(&obj);
    size_t k = obj_add_line(&obj, &SRCPOS_NONE, OBJ_LINE_SOURCE, 0);
    ObjLine *ln = &obj.lines[k];
    obj_add_span(&ln->spans, &ln->nspans, &ln->spans_cap, 0, 1, 2);
    CHECK_DEBUG_REJECTED(&obj, "a span at offset 1 of 2 bytes isn't in segment 'CODE'");

    debug_base(&obj);
    ObjScope *sc = &obj.scopes[0];
    obj_add_span(&sc->spans, &sc->nspans, &sc->spans_cap, 1, 0, 1);
    CHECK_DEBUG_REJECTED(&obj, "segment 1 doesn't exist");

    debug_base(&obj);
    obj_add_line(&obj, &SRCPOS_NONE, (ObjLineType)1, 0);
    CHECK_DEBUG_REJECTED(&obj, "line type 1 is unknown");

    debug_base(&obj);
    obj_add_scope(&obj, "s", (ObjScopeKind)5, 1, 0, 0);
    CHECK_DEBUG_REJECTED(&obj, "scope kind 5 is unknown");

    debug_base(&obj);
    obj.scopes[0].kind = OBJ_SCOPE_PLAIN;
    CHECK_DEBUG_REJECTED(&obj, "scope 0 is not the file's");

    debug_base(&obj);
    obj_add_scope(&obj, "s", OBJ_SCOPE_PLAIN, 2, 0, 0);
    CHECK_DEBUG_REJECTED(&obj, "scope 1 is the file's, or in a scope after it");

    debug_base(&obj);
    obj.scopes[0].sym = 1;
    CHECK_DEBUG_REJECTED(&obj, "scope 0 is named by a symbol that doesn't exist");

    debug_base(&obj);
    obj_add_symbol(&obj, "x", (ObjSymKind)4, OBJ_ADDR_ABSOLUTE, num(1), &SRCPOS_NONE);
    CHECK_DEBUG_REJECTED(&obj, "symbol kind 4 is unknown");

    debug_base(&obj);
    obj_add_symbol(&obj, "x", OBJ_SYM_LABEL, OBJ_ADDR_ABSOLUTE, num(1), &SRCPOS_NONE)->scope = 1;
    CHECK_DEBUG_REJECTED(&obj, "symbol 'x' is in a scope or belongs to a symbol that doesn't exist");

    debug_base(&obj);
    obj_add_symbol(&obj, "x", OBJ_SYM_LABEL, OBJ_ADDR_ABSOLUTE, num(1), &SRCPOS_NONE)->parent = 1;
    CHECK_DEBUG_REJECTED(&obj, "symbol 'x' is in a scope or belongs to a symbol that doesn't exist");

    debug_base(&obj);
    static const uint32_t one[] = { 1 };
    obj_symbol_lines(obj_add_symbol(&obj, "x", OBJ_SYM_LABEL, OBJ_ADDR_ABSOLUTE, num(1),
                                    &SRCPOS_NONE),
                     NULL, 0, one, 1);
    CHECK_DEBUG_REJECTED(&obj, "line 1 doesn't exist");

    debug_base(&obj);
    obj_add_symbol(&obj, "x", OBJ_SYM_IMPORT, OBJ_ADDR_ABSOLUTE, NULL, &SRCPOS_NONE);
    CHECK_DEBUG_REJECTED(&obj, "import 0 doesn't exist");

    debug_base(&obj);
    obj_add_file_size(&obj, 0, 10);
    CHECK_DEBUG_REJECTED(&obj, "source file 0 doesn't exist");
}

/* Truncated or corrupted files are rejected cleanly (run with ASan). */
static void test_damage(void)
{
    ObjFile a;
    build_sample(&a);
    StrBuf enc = STRBUF_INIT;
    CHECK(obj_encode(&a, &enc));
    obj_free(&a);

    for (size_t len = 0; len < enc.len; len++) {
        StrBuf part = STRBUF_INIT;
        sb_appendn(&part, enc.data, len);
        ObjFile obj;
        capture();
        bool ok = decode(&obj, &part);
        release();
        if (ok || errors != 1)
            test_fail_(__FILE__, __LINE__, "truncated to %lu bytes: ok %d, %u errors",
                       (unsigned long)len, ok, errors);
        obj_free(&obj);
        sb_free(&part);
    }

    for (size_t i = 0; i < enc.len; i++) {
        static const uint8_t flips[] = { 0x01, 0x80, 0xFF };
        for (size_t k = 0; k < sizeof flips; k++) {
            enc.data[i] = (char)(enc.data[i] ^ flips[k]);
            ObjFile obj;
            capture();
            bool ok = decode(&obj, &enc);
            release();
            if (ok ? errors != 0 : errors != 1)
                test_fail_(__FILE__, __LINE__, "byte %lu ^ %02x: ok %d, %u errors",
                           (unsigned long)i, flips[k], ok, errors);
            obj_free(&obj);
            enc.data[i] = (char)(enc.data[i] ^ flips[k]);
        }
    }
    sb_free(&enc);
}

static void test_print(void)
{
    ObjFile obj;
    build_sample(&obj);
    StrBuf out = STRBUF_INIT;
    obj_print(&out, &obj);
    CHECK_STR_EQ(sb_cstr(&out),
                 "segment CODE: absolute, align 1, 18 bytes\n"
                 "  0000: bd 00 00 20 00 86 00 a6 80 96 00 16 00 00 00 00\n"
                 "  0010: 00 00\n"
                 "  fixup 0001 WORD = putc  at a.s:5:13\n"
                 "  fixup 0004 SBYTE = (- [DATA] (+ [CODE] 5))  at a.s:5:13\n"
                 "  fixup 0006 BYTE = (.hibyte (+ [DATA] 2))  at b.inc:1:2\n"
                 "  fixup 0008 OFFSET5 = -3\n"
                 "  fixup 000A DIRECT = dp_var  at a.s:5:13\n"
                 "  fixup 000C WRAP16 = (.max -70000 -2147483648)  at a.s:5:13\n"
                 "  fixup 000E LONG = (* 74565 -1)  at a.s:5:13\n"
                 "segment DATA: direct, align 256, 3 bytes\n"
                 "  0000: 01 02 03\n"
                 "segment EMPTY: absolute, align 1, 0 bytes\n"
                 "segment VARS: absolute, align 4, 40 bytes\n"
                 "  0000-0003: uninitialized\n"
                 "  0004: 01 02 01\n"
                 "  0007-001F: uninitialized\n"
                 "  0020: 01 02 03\n"
                 "  0023-0027: uninitialized\n"
                 "  fixup 0021 WORD = [VARS]  at a.s:1:1\n"
                 "import putc: absolute  at a.s:3:9\n"
                 "import dp_var: direct  at b.inc:1:2\n"
                 "export start: absolute label = [CODE]  at a.s:1:1\n"
                 "export count: absolute constant = 42\n"
                 "export zp: direct label = (+ [DATA] 1)  at b.inc:1:2\n"
                 "assert error: (< [CODE] putc) \"CODE is too high\"  at a.s:3:9\n"
                 "assert warning: (= [VARS] 0)  at b.inc:1:2\n"
                 "assert error: dp_var in page $20  at a.s:5:13\n"
                 "assert error: (+ [DATA] 2) in the page of DATA  at a.s:5:13\n"
                 "file a.s: 120 bytes\n"
                 "file b.inc: 0 bytes\n"
                 "scope 0: file, 18 bytes, spans [CODE] 0000-0011\n"
                 "scope 1 pr: proc in 0, 4 bytes, symbol 1, spans [CODE] 0003-0006\n"
                 "scope 2 pt: struct in 0, 3 bytes\n"
                 "line 0: a.s:1, spans [CODE] 0000-0002, [DATA] 0001-0002\n"
                 "line 1: b.inc:1 macro 2\n"
                 "line 2: a.s:5 repeat 1, spans [CODE] 0011-0011\n"
                 "symbol 0 start: absolute label exported, scope 0, 3 bytes = [CODE] def 0 ref 1 2"
                 "  at a.s:1:1\n"
                 "symbol 1 pr: absolute label, scope 0, 4 bytes = (+ [CODE] 3)  at a.s:3:9\n"
                 "symbol 2 @loop: absolute label, scope 1, of 1 = (+ [CODE] 3)  at a.s:3:9\n"
                 "symbol 3 @loop: absolute label, scope 1, of 1 = (+ [CODE] 9)  at a.s:5:13\n"
                 "symbol 4 rom: absolute constant, scope 0 = 49152  at b.inc:1:2\n"
                 "symbol 5 yy: direct constant, scope 2, 2 bytes = 1  at b.inc:1:2\n"
                 "symbol 6 later: absolute constant, scope 0  at b.inc:1:2\n"
                 "symbol 7 putc: absolute import, scope 0 = putc def 0  at a.s:3:9\n");
    sb_free(&out);
    obj_free(&obj);
}

static void test_files(void)
{
    ObjFile a, b;
    build_sample(&a);
    const char *path = "test_objfile.tmp.o";
    CHECK(obj_write(&a, path));
    obj_init(&b);
    capture();
    CHECK(obj_read(&b, path));
    release();
    check_same(&a, &b);
    obj_free(&a);
    obj_free(&b);
    remove(path);

    obj_init(&b);
    capture();
    CHECK(!obj_read(&b, path));
    release();
    CHECK(last_error && strstr(last_error, "cannot open 'test_objfile.tmp.o'"));
    obj_free(&b);
}

/*
 * The file table starts with the object's files (the main file first),
 * even one that no position names; then the others positions name. The
 * decoder gives the whole table.
 */
static void test_main_file(void)
{
    ObjFile a, b;
    obj_init(&a);
    obj_add_file(&a, srcfile_add("main.s"));
    obj_add_file(&a, srcfile_add("main.s")); /* once */
    SrcPos inc = pos_in("inc.s", 3, 1);
    obj_add_import(&a, "putc", OBJ_ADDR_ABSOLUTE, &inc);
    CHECK_INT_EQ(a.nfiles, 1);
    StrBuf enc = STRBUF_INIT;
    CHECK(obj_encode(&a, &enc));
    capture();
    CHECK(decode(&b, &enc));
    release();
    CHECK_INT_EQ(b.nfiles, 2);
    CHECK_STR_EQ(srcfile_name(b.files[0]), "main.s");
    CHECK_STR_EQ(srcfile_name(b.files[1]), "inc.s");
    CHECK_INT_EQ(b.imports[0].pos.file, srcfile_add("inc.s"));
    sb_free(&enc);
    obj_free(&a);
    obj_free(&b);

    /* An object with no files has an empty table. */
    obj_init(&a);
    CHECK(obj_encode(&a, &enc));
    CHECK(decode(&b, &enc));
    CHECK_INT_EQ(b.nfiles, 0);
    sb_free(&enc);
    obj_free(&a);
    obj_free(&b);
}

int main(void)
{
    diag_set_program("test_objfile");
    RUN_TEST(test_round_trip);
    RUN_TEST(test_layout);
    RUN_TEST(test_versions);
    RUN_TEST(test_sections);
    RUN_TEST(test_runs);
    RUN_TEST(test_bad_expressions);
    RUN_TEST(test_bad_entries);
    RUN_TEST(test_bad_debug_info);
    RUN_TEST(test_damage);
    RUN_TEST(test_print);
    RUN_TEST(test_files);
    RUN_TEST(test_main_file);
    free(last_error);
    return test_finish();
}
