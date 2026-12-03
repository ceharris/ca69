/* The parts of the translation that don't depend on the dialect. */

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/opcodes.h"
#include "tr69/internal.h"

bool tr69_find_dialect(const char *name, Tr69Dialect *dialect)
{
    if (strcmp(name, "as9") == 0) {
        *dialect = TR69_DIALECT_AS9;
        return true;
    }
    if (strcmp(name, "a09") == 0) {
        *dialect = TR69_DIALECT_A09;
        return true;
    }
    if (strcmp(name, "asmb") == 0) {
        *dialect = TR69_DIALECT_ASMB;
        return true;
    }
    return false;
}

const char *tr69_dialect_name(Tr69Dialect dialect)
{
    switch (dialect) {
    case TR69_DIALECT_A09:
        return "a09";
    case TR69_DIALECT_ASMB:
        return "asmb";
    case TR69_DIALECT_AS9:
        break;
    }
    return "as9";
}

const char *tr69_features_note(Tr69Dialect dialect)
{
    return dialect == TR69_DIALECT_AS9 ? "it has parentheses" : "it has none";
}

bool tr69_parse_parameter(const char *arg, Tr69Define *d, char **name)
{
    if (arg[0] < 'A' || arg[0] > 'C' || (arg[1] != '\0' && arg[1] != '='))
        return false;
    *name = xstrdup(arg);
    (*name)[1] = '\0';
    d->name = *name;
    d->value = 0;
    d->text = arg[1] ? *name + 2 : "";
    return true;
}

bool tr69_set_feature(Tr69Options *opt, const char *name)
{
    /* a09 and ASMB have parentheses of their own, and no features. */
    if (opt->dialect == TR69_DIALECT_AS9 && strcmp(name, "parentheses") == 0) {
        opt->parentheses = true;
        return true;
    }
    return false;
}

void tr69_output_init(Tr69Output *out)
{
    sb_init(&out->text);
    out->lines = NULL;
    out->nlines = out->cap = 0;
    sb_init(&out->config);
}

void tr69_output_free(Tr69Output *out)
{
    sb_free(&out->text);
    free(out->lines);
    sb_free(&out->config);
    tr69_output_init(out);
}

static void add_line(Tr69Output *out, SrcPos pos)
{
    out->lines = xgrow(out->lines, &out->cap, out->nlines + 1, sizeof *out->lines);
    out->lines[out->nlines++] = pos;
}

size_t tr_column(const char *s, size_t off)
{
    size_t col = 0;
    for (size_t i = 0; i < off; i++)
        col = s[i] == '\t' ? (col / 8 + 1) * 8 : col + 1;
    return col;
}

static void report(Tr *t, DiagSeverity sev, size_t col, const char *fmt, va_list ap)
    CA69_PRINTF(4, 0);

static void report(Tr *t, DiagSeverity sev, size_t col, const char *fmt, va_list ap)
{
    SrcPos pos = t->pos;
    pos.col = col == SIZE_MAX ? 0 : (uint32_t)col + 1;
    diag_vreport(sev, &pos, fmt, ap);
}

void tr_error(Tr *t, size_t col, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    report(t, DIAG_ERROR, col, fmt, ap);
    va_end(ap);
}

void tr_warning(Tr *t, size_t col, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    report(t, DIAG_WARNING, col, fmt, ap);
    va_end(ap);
}

/* Output lines. */

void tr_append(Tr *t, const char *text, size_t len)
{
    sb_appendn(&t->cur, text, len);
    for (size_t i = 0; i < len; i++)
        t->col = text[i] == '\t' ? (t->col / 8 + 1) * 8 : t->col + 1;
}

void tr_fieldn(Tr *t, size_t col, const char *text, size_t len)
{
    size_t want = col;
    if (t->cur.len && want < t->col + 1)
        want = t->col + 1;
    while (t->col < want) {
        sb_appendc(&t->cur, ' ');
        t->col++;
    }
    tr_append(t, text, len);
}

void tr_field(Tr *t, size_t col, const char *text)
{
    tr_fieldn(t, col, text, strlen(text));
}

void tr_comment(Tr *t, size_t col, const char *text, size_t len)
{
    while (len && (text[len - 1] == ' ' || text[len - 1] == '\t'))
        len--;
    if (!len)
        return;
    if (text[0] == ';') {
        tr_fieldn(t, col, text, len);
        return;
    }
    tr_field(t, col >= 2 ? col - 2 : col, "; ");
    tr_append(t, text, len);
}

void tr_end_line(Tr *t)
{
    while (t->cur.len && (t->cur.data[t->cur.len - 1] == ' ' || t->cur.data[t->cur.len - 1] == '\t'))
        t->cur.len--;
    sb_appendn(&t->body, sb_cstr(&t->cur), t->cur.len);
    sb_appendc(&t->body, '\n');
    t->map = xgrow(t->map, &t->mapcap, t->nmap + 1, sizeof *t->map);
    t->map[t->nmap++] = t->map_at ? *t->map_at : t->pos;
    sb_clear(&t->cur);
    t->col = 0;
}

const char *tr_directive(Tr *t, const char *name)
{
    if (!t->upper)
        return name;
    char buf[32];
    size_t i = 0;
    for (; name[i] && i + 1 < sizeof buf; i++)
        buf[i] = name[i] >= 'a' && name[i] <= 'z' ? (char)(name[i] - 'a' + 'A') : name[i];
    /* Kept in the pool, so that it lasts. */
    return strpool_str(&t->pool, strpool_intern_n(&t->pool, buf, i));
}

/* Symbols. */

StrId tr_intern(Tr *t, const char *s, size_t len)
{
    StrId id = strpool_intern_n(&t->pool, s, len);
    if (id >= t->symcap) {
        size_t old = t->symcap;
        t->syms = xgrow(t->syms, &t->symcap, (size_t)id + 1, sizeof *t->syms);
        memset(t->syms + old, 0, (t->symcap - old) * sizeof *t->syms);
    }
    return id;
}

TrSym *tr_sym(Tr *t, StrId id)
{
    return &t->syms[id];
}

/*
 * A name with '.' after its first character, which ca69 can't read,
 * becomes one with '_' there, with more '_'s added while that is
 * another name.
 */
static StrId rename_name(Tr *t, StrId id)
{
    const char *name = strpool_str(&t->pool, id);
    if (!strchr(name + 1, '.'))
        return id;
    StrBuf sb = STRBUF_INIT;
    sb_append(&sb, name);
    for (size_t i = 1; i < sb.len; i++) {
        if (sb.data[i] == '.')
            sb.data[i] = '_';
    }
    StrId out;
    for (;;) {
        out = tr_intern(t, sb.data, sb.len);
        TrSym *s = tr_sym(t, out);
        if (!s->defined && !s->taken)
            break;
        sb_appendc(&sb, '_');
    }
    tr_sym(t, out)->taken = true;
    sb_free(&sb);
    return out;
}

const char *tr_name(Tr *t, StrId id)
{
    TrSym *s = tr_sym(t, id);
    if (!s->out) {
        StrId out = rename_name(t, id);
        tr_sym(t, id)->out = out; /* rename_name may have moved the table */
        s = tr_sym(t, id);
    }
    const char *name = strpool_str(&t->pool, s->out);
    if (strchr(name, '$'))
        t->dollar = true;
    if (name[0] == '.')
        t->dot = true;
    return name;
}

void tr_define(Tr *t, StrId id, bool equ)
{
    tr_define_name(t, tr_name(t, id), equ);
}

void tr_define_name(Tr *t, const char *name, bool equ)
{
    StrBuf sb = STRBUF_INIT;
    /* As in ca65, a mnemonic first on a line is the instruction; a scoped
       name isn't. */
    if (opcode_find(name))
        sb_append(&sb, "::");
    sb_append(&sb, name);
    if (!equ)
        sb_appendc(&sb, ':');
    tr_field(t, 0, sb_cstr(&sb));
    sb_free(&sb);
}

/* Lines. */

void tr_each_line(Tr *t, const Tr69Source *srcs, size_t nsrcs,
                  bool (*fn)(Tr *, const TrLine *), void (*skipped)(Tr *, const TrLine *))
{
    for (size_t s = 0; s < nsrcs; s++) {
        const char *p = srcs[s].text, *end = p + srcs[s].len;
        t->pos.file = srcfile_add(srcs[s].name);
        t->pos.line = 0;
        t->pos.col = 0;
        bool reading = true;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            const char *stop = nl ? nl : end;
            TrLine l = { p, (size_t)(stop - p) };
            if (nl && l.n && l.s[l.n - 1] == '\r')
                l.n--;
            t->pos.line++;
            if (reading)
                reading = fn(t, &l);
            else if (skipped)
                skipped(t, &l);
            p = nl ? nl + 1 : end;
        }
    }
}

/* Blocks. */

void tr_org(Tr *t, uint32_t addr)
{
    unsigned n = 1;
    for (size_t i = 0; i < t->nblocks; i++) {
        if (t->blocks[i].addr == addr)
            n++;
    }
    t->blocks = xgrow(t->blocks, &t->blockcap, t->nblocks + 1, sizeof *t->blocks);
    TrBlock *b = &t->blocks[t->nblocks++];
    b->addr = addr;
    b->bytes = false;
    b->space = false;
    b->optional = false;
    if (n == 1)
        snprintf(b->name, sizeof b->name, "ORG_%04X", (unsigned)addr);
    else
        snprintf(b->name, sizeof b->name, "ORG_%04X_%u", (unsigned)addr, n);

    StrBuf sb = STRBUF_INIT;
    sb_printf(&sb, "%s \"%s\"", tr_directive(t, ".segment"), b->name);
    tr_field(t, t->indent, sb_cstr(&sb));
    tr_end_line(t);
    sb_free(&sb);
}

TrBlock *tr_block(Tr *t)
{
    if (!t->nblocks) {
        tr_org(t, 0);
        tr_field(t, t->indent, tr_directive(t, ".org 0"));
        tr_end_line(t);
    }
    return &t->blocks[t->nblocks - 1];
}

/* The whole translation. */

static void write_config(Tr *t, const Tr69Source *srcs, size_t nsrcs, StrBuf *out)
{
    sb_append(out, "# Linker configuration for the translation of");
    for (size_t i = 0; i < nsrcs; i++)
        sb_printf(out, "%s %s", i ? "," : "", srcs[i].name);
    sb_printf(out, ",\n# written by tr69: each ORG block in a memory area of its own, from its\n"
                   "# address to $FFFF, and the output as %s.\n",
              t->flex ? "a FLEX binary" : "S-records");
    if (t->transfer)
        sb_append(out, "# Link with -e " TR_TRANSFER " for END's transfer address.\n");
    int width = 0;
    for (size_t i = 0; i < t->nblocks; i++) {
        int len = (int)strlen(t->blocks[i].name) + 1;
        if (len > width)
            width = len;
    }
    StrBuf name = STRBUF_INIT;
    sb_append(out, "MEMORY {\n");
    for (size_t i = 0; i < t->nblocks; i++) {
        const TrBlock *b = &t->blocks[i];
        sb_clear(&name);
        sb_printf(&name, "%s:", b->name);
        sb_printf(out, "    %-*s start = $%04X, size = $%04X, file = %s;\n", width,
                  sb_cstr(&name), (unsigned)b->addr, (unsigned)(0x10000 - b->addr),
                  b->bytes ? "%O" : "\"\"");
    }
    sb_append(out, "}\nSEGMENTS {\n");
    for (size_t i = 0; i < t->nblocks; i++) {
        const TrBlock *b = &t->blocks[i];
        sb_clear(&name);
        sb_printf(&name, "%s:", b->name);
        sb_printf(out, "    %-*s load = %s, type = %s%s;\n", width, sb_cstr(&name), b->name,
                  b->bytes ? "rw" : "bss", b->optional ? ", optional = yes" : "");
    }
    sb_printf(out, "}\nFILES {\n    %%O: format = %s;\n}\n", t->flex ? "flex" : "srec");
    sb_free(&name);
}

bool tr69_translate(const Tr69Options *opt, const Tr69Source *srcs, size_t nsrcs,
                    Tr69Output *out)
{
    unsigned errors = diag_error_count();
    Tr t;
    memset(&t, 0, sizeof t);
    t.opt = opt;
    strpool_init(&t.pool);
    tr_intern(&t, "", 0);
    t.indent = 8;

    switch (opt->dialect) {
    case TR69_DIALECT_AS9:
        as9_translate(&t, srcs, nsrcs);
        break;
    case TR69_DIALECT_A09:
        a09_translate(&t, srcs, nsrcs);
        break;
    case TR69_DIALECT_ASMB:
        asmb_translate(&t, srcs, nsrcs);
        break;
    }

    tr69_output_free(out);
    SrcPos none = SRCPOS_NONE;
    sb_append(&out->text, "; Translated by tr69 from");
    for (size_t i = 0; i < nsrcs; i++)
        sb_printf(&out->text, "%s %s", i ? "," : "", srcs[i].name);
    sb_printf(&out->text, " (%s dialect).\n", tr69_dialect_name(opt->dialect));
    add_line(out, none);
    const char *header[] = {
        ".setcpu \"6809\"",
        t.fold_case ? ".case -" : NULL,
        t.dollar ? ".feature dollar_in_identifiers" : NULL,
        t.dot ? ".feature leading_dot_in_identifiers" : NULL,
    };
    for (size_t i = 0; i < sizeof header / sizeof *header; i++) {
        if (!header[i])
            continue;
        for (size_t c = 0; c < t.indent; c++)
            sb_appendc(&out->text, ' ');
        sb_append(&out->text, header[i]);
        sb_appendc(&out->text, '\n');
        add_line(out, none);
    }
    sb_appendn(&out->text, sb_cstr(&t.body), t.body.len);
    for (size_t i = 0; i < t.nmap; i++)
        add_line(out, t.map[i]);
    write_config(&t, srcs, nsrcs, &out->config);

    sb_free(&t.cur);
    sb_free(&t.body);
    free(t.map);
    free(t.blocks);
    free(t.syms);
    strpool_free(&t.pool);
    return diag_error_count() == errors;
}
