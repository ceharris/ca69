#include "ca69/asm.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/blocks.h"
#include "ca69/cond.h"
#include "ca69/define.h"
#include "ca69/directive.h"
#include "ca69/insn.h"
#include "ca69/macro.h"
#include "ca69/scanner.h"
#include "ca69/structs.h"
#include "ca69/tokfunc.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"

void asm_default_options(AsmOptions *opt)
{
    memset(opt, 0, sizeof *opt);
    opt->cpu = CPU_6809;
    scan_options_init(&opt->scan);
    opt->list_bytes = LISTING_DEFAULT_BYTES;
}

/* The features: where each is in AsmOptions, or FEATURE_FIXED or FEATURE_IGNORED. */
#define FEATURE_FIXED ((size_t)-1)
#define FEATURE_IGNORED ((size_t)-2)
static const struct {
    const char *name;
    size_t offset;
} features[] = {
    { "addrsize", FEATURE_IGNORED },
    { "at_in_identifiers", offsetof(AsmOptions, scan.at_in_identifiers) },
    { "c_comments", offsetof(AsmOptions, scan.c_comments) },
    { "dollar_in_identifiers", offsetof(AsmOptions, scan.dollar_in_identifiers) },
    { "leading_dot_in_identifiers", offsetof(AsmOptions, scan.leading_dot_in_identifiers) },
    { "line_continuations", offsetof(AsmOptions, scan.line_continuations) },
    { "loose_char_term", offsetof(AsmOptions, scan.loose_char_term) },
    { "loose_string_term", offsetof(AsmOptions, scan.loose_string_term) },
    { "lt_gt_bytes", offsetof(AsmOptions, lt_gt_bytes) },
    { "missing_char_term", offsetof(AsmOptions, scan.missing_char_term) },
    { "org_per_seg", FEATURE_FIXED },
    { "string_escapes", offsetof(AsmOptions, scan.string_escapes) },
    { "underline_in_numbers", offsetof(AsmOptions, scan.underline_in_numbers) },
};

AsmFeature asm_set_feature(AsmOptions *opt, const char *name, bool on)
{
    for (size_t i = 0; i < sizeof features / sizeof features[0]; i++) {
        const char *f = features[i].name, *n = name;
        while (*f && (*n >= 'A' && *n <= 'Z' ? *n - 'A' + 'a' : *n) == *f)
            f++, n++;
        if (*f || *n)
            continue;
        if (features[i].offset == FEATURE_IGNORED)
            return ASM_FEATURE_IGNORED;
        if (features[i].offset == FEATURE_FIXED)
            return on ? ASM_FEATURE_SET : ASM_FEATURE_FIXED;
        *(bool *)((char *)opt + features[i].offset) = on;
        return ASM_FEATURE_SET;
    }
    return ASM_FEATURE_UNKNOWN;
}

/* ---- Segments ---- */

static AsmSegment *cur_seg(Asm *a)
{
    return &a->segs[a->cur_seg];
}

/* Whether the code being added to a segment is in an `.org` region. */
static bool in_org(const AsmSegment *sg)
{
    return sg->frags[sg->cur_frag].absolute;
}

/*
 * The base of addresses in a fragment: its segment's start, or 0 (none)
 * in an `.org` region.
 */
static uint32_t frag_base(const AsmSegment *sg, const Frag *f)
{
    return f->absolute ? 0 : sg->base;
}

/* The base of addresses in the code being added to a segment. */
static uint32_t region_base(const AsmSegment *sg)
{
    return frag_base(sg, &sg->frags[sg->cur_frag]);
}

/* Start a new fragment for the bytes that follow, in the same region. */
static void push_frag(AsmSegment *sg)
{
    bool absolute = sg->nfrags && in_org(sg);
    sg->frags = xgrow(sg->frags, &sg->frags_cap, sg->nfrags + 1, sizeof *sg->frags);
    Frag *f = &sg->frags[sg->nfrags];
    memset(f, 0, sizeof *f);
    f->offset = sg->ncode;
    f->absolute = absolute;
    sg->cur_frag = sg->nfrags++;
}

/* Record the length of the current fragment, if it holds code as it is assembled. */
static void close_frag(AsmSegment *sg)
{
    Frag *f = &sg->frags[sg->cur_frag];
    if (f->kind == FRAG_CODE)
        f->len = sg->ncode - f->offset;
}

/*
 * Add a fragment of another kind than FRAG_CODE, `len` bytes long for
 * now, followed by a new FRAG_CODE fragment for the bytes after it.
 * Returns its index.
 */
static size_t add_frag(AsmSegment *sg, FragKind kind, size_t len)
{
    close_frag(sg);
    push_frag(sg);
    size_t i = sg->cur_frag;
    sg->frags[i].kind = kind;
    sg->frags[i].len = len;
    sg->pc += (uint32_t)len;
    sg->size += (uint32_t)len;
    push_frag(sg);
    return i;
}

/* Whether a fragment's bytes are initialized. */
static bool frag_initialized(const Frag *f)
{
    return f->kind == FRAG_CODE || f->kind == FRAG_SIZABLE ||
           (f->kind == FRAG_ALIGN && f->fill >= 0);
}

/* Add a segment, first used at `pos`; returns its index. */
static size_t add_segment(Asm *a, StrId name, bool direct, const SrcPos *pos)
{
    a->segs = xgrow(a->segs, &a->segs_cap, a->nsegs + 1, sizeof *a->segs);
    AsmSegment *sg = &a->segs[a->nsegs];
    memset(sg, 0, sizeof *sg);
    sg->name = name;
    sg->direct = direct;
    sg->pos = *pos;
    sg->align = 1;
    sg->base = symtab_add_segment(&a->syms, name, direct ? SYM_SIZE_DIRECT : SYM_SIZE_ABSOLUTE);
    push_frag(sg);
    return a->nsegs++;
}

bool asm_switch_segment(Asm *a, StrId name, SymAddrSize size, const SrcPos *pos)
{
    for (size_t i = 0; i < a->nsegs; i++) {
        AsmSegment *sg = &a->segs[i];
        if (sg->name != name)
            continue;
        if (size != SYM_SIZE_NONE && sg->direct != (size == SYM_SIZE_DIRECT)) {
            const char *n = strpool_str(&a->pool, name);
            const char *is = sg->direct ? "direct" : "absolute";
            diag_error(pos, "segment '%s' is %s, so it can't be %s", n, is,
                       sg->direct ? "absolute" : "direct");
            if (sg->pos.line)
                diag_note(&sg->pos, "segment '%s' was first used here", n);
            return false;
        }
        a->cur_seg = i;
        return true;
    }
    a->cur_seg = add_segment(a, name, size == SYM_SIZE_DIRECT, pos);
    return true;
}

/* Start a region of the current segment: absolute at `addr`, or not. */
static void start_region(Asm *a, bool absolute, uint16_t addr)
{
    AsmSegment *sg = cur_seg(a);
    close_frag(sg);
    push_frag(sg);
    Frag *f = &sg->frags[sg->cur_frag];
    f->region = true;
    f->absolute = absolute;
    f->org = addr;
    sg->pc = absolute ? addr : sg->size;
    sg->org_variable = 0;
}

/*
 * With -A, start a block at `addr`: a segment of its own named from the
 * address, ORG_1000 (ORG_1000_2 and so on for another at the same one).
 */
static void start_block(Asm *a, uint16_t addr)
{
    char name[32];
    snprintf(name, sizeof name, "ORG_%04X", (unsigned)addr);
    StrId id = strpool_intern(&a->pool, name);
    for (unsigned n = 2;; n++) {
        bool taken = false;
        for (size_t i = 0; i < a->nsegs && !taken; i++)
            taken = a->segs[i].name == id;
        if (!taken)
            break;
        snprintf(name, sizeof name, "ORG_%04X_%u", (unsigned)addr, n);
        id = strpool_intern(&a->pool, name);
    }
    a->cur_seg = add_segment(a, id, false, &a->dir_pos);
    AsmSegment *sg = cur_seg(a);
    sg->block = true;
    sg->org = addr;
}

void asm_org(Asm *a, uint16_t addr)
{
    if (a->opt.org_blocks)
        start_block(a, addr);
    start_region(a, true, addr);
}

/*
 * With -A, whether `what` (code, a label, '*') at `pos` is in a block; if
 * not, it is before the first `.org`, which is reported once.
 */
static bool in_block(Asm *a, const char *what, const SrcPos *pos)
{
    if (!a->opt.org_blocks || cur_seg(a)->block)
        return true;
    if (!a->before_block)
        diag_error(pos, "%s before the first '.org' (with -A, a block starts at each '.org', "
                        "which gives its address)", what);
    a->before_block = true;
    return false;
}

void asm_reloc(Asm *a)
{
    if (in_org(cur_seg(a)))
        start_region(a, false, 0);
}

/* SymTab.on_use: record a definition or reference for the debug information. */
static void use_symbol(void *ctx, uint32_t handle, bool def)
{
    Asm *a = ctx;
    dbg_use(&a->dbg, &a->input, handle, def);
}

void asm_init(Asm *a, const AsmOptions *opt)
{
    memset(a, 0, sizeof *a);
    a->opt = *opt;
    strpool_init(&a->pool);
    symtab_init(&a->syms, &a->pool);
    a->syms.on_use = use_symbol;
    a->syms.use_ctx = a;
    dbg_init(&a->dbg);
    listing_init(&a->list, opt->listing, opt->list_expansions, opt->list_bytes);
    a->list.page_length = opt->page_length;
    add_segment(a, strpool_intern(&a->pool, "CODE"), false, &SRCPOS_NONE);
    for (unsigned c = 0; c < 256; c++)
        a->charmap[c] = (uint8_t)c;
    a->dp.kind = opt->setdp ? DP_PAGE : DP_DEFAULT;
    a->dp.page = opt->dp_page;
    if (opt->absolute)
        asm_org(a, opt->org);
}

void asm_setdp_page(Asm *a, uint8_t page)
{
    a->dp.kind = DP_PAGE;
    a->dp.page = page;
    a->dp.seg = 0;
}

void asm_setdp_segment(Asm *a, StrId seg, const SrcPos *pos)
{
    a->dp.kind = DP_SEGMENT;
    a->dp.page = 0;
    a->dp.seg = seg;
    a->setdp_segs = xgrow(a->setdp_segs, &a->setdp_segs_cap, a->nsetdp_segs + 1,
                          sizeof *a->setdp_segs);
    a->setdp_segs[a->nsetdp_segs].seg = seg;
    a->setdp_segs[a->nsetdp_segs].pos = *pos;
    a->nsetdp_segs++;
}

void asm_free(Asm *a)
{
    for (size_t i = 0; i < a->nsegs; i++) {
        AsmSegment *sg = &a->segs[i];
        for (size_t j = 0; j < sg->nfixups; j++)
            expr_free(sg->fixups[j].expr);
        for (size_t j = 0; j < sg->nfrags; j++) {
            expr_free(sg->frags[j].sz.imm);
            expr_free(sg->frags[j].sz.expr);
        }
        free(sg->fixups);
        free(sg->frags);
        free(sg->runs);
        free(sg->code);
    }
    free(a->segs);
    free(a->stmts);
    for (size_t i = 0; i < a->nasserts; i++)
        expr_free(a->asserts[i].expr);
    free(a->asserts);
    free(a->setdp_segs);
    free(a->conds);
    free(a->open_scopes);
    for (size_t i = 0; i < a->nframes; i++)
        expr_free(a->frames[i].base);
    free(a->frames);
    macro_free_all(a);
    define_free_all(a);
    input_free(&a->input);
    listing_free(&a->list);
    dbg_free(&a->dbg);
    symtab_free(&a->syms);
    strpool_free(&a->pool);
    memset(a, 0, sizeof *a);
}

/* ---- Tokens ---- */

const Token *asm_cur(Asm *a)
{
    return &a->in.cur;
}

const Token *asm_peek(Asm *a)
{
    return tokreader_peek(&a->in);
}

void asm_advance(Asm *a)
{
    tokreader_advance(&a->in);
}

static bool at_end_of_line(Asm *a)
{
    TokenKind k = asm_cur(a)->kind;
    return k == TOK_EOL || k == TOK_EOF;
}

bool asm_at_end(Asm *a)
{
    return at_end_of_line(a);
}

bool asm_is_directive(Asm *a, const Token *t, const char *lower)
{
    if (t->kind != TOK_DOT_IDENT)
        return false;
    const char *text = strpool_str(&a->pool, t->str);
    for (; *text && *lower; text++, lower++) {
        char c = *text >= 'A' && *text <= 'Z' ? (char)(*text - 'A' + 'a') : *text;
        if (c != *lower)
            return false;
    }
    return *text == *lower;
}

void asm_expected(Asm *a, const char *what)
{
    const Token *t = asm_cur(a);
    if (t->kind == TOK_INVALID)
        return; /* already reported by the scanner */
    StrBuf sb = STRBUF_INIT;
    if (at_end_of_line(a))
        sb_append(&sb, "end of line");
    else
        token_describe(&sb, &a->pool, t);
    diag_error(&t->pos, "expected %s, found %s", what, sb_cstr(&sb));
    sb_free(&sb);
}

/* Skip the rest of the line, including its TOK_EOL. */
static void skip_line(Asm *a)
{
    while (!at_end_of_line(a))
        asm_advance(a);
    /* After `.end` or `.fatal`, the next line isn't read. */
    if (asm_cur(a)->kind == TOK_EOL && a->stop == ASM_READING)
        asm_advance(a);
}

/*
 * Whether the current segment's pc and a->stmt_pc are real addresses:
 * true until the first fragment whose length isn't known until layout (in
 * an `.org` region, the first since the `.org`), and after layout.
 */
static bool addresses_known(Asm *a)
{
    const AsmSegment *sg = cur_seg(a);
    return a->laid_out || (in_org(sg) ? sg->org_variable : sg->nvariable) == 0;
}

/*
 * Make `s` a label at the start of the current statement: at its address
 * if that is known, and otherwise at its place in the fragments, to be
 * given an address by layout.
 */
static void place_label(Asm *a, Symbol *s)
{
    AsmSegment *sg = cur_seg(a);
    s->base = region_base(sg);
    s->seg = a->cur_seg;
    if (addresses_known(a)) {
        s->known = true;
        s->value = (int32_t)a->stmt_pc;
    } else {
        s->located = true;
        s->frag = a->stmt_frag;
        s->frag_offset = a->stmt_offset - sg->frags[a->stmt_frag].offset;
    }
}

/* A hidden label, called `name` in messages, at the end of segment `seg` so far. */
static uint32_t label_at_end(Asm *a, size_t seg, const char *name, const SrcPos *pos)
{
    uint32_t h = symtab_add_hidden(&a->syms, strpool_intern(&a->pool, name), pos);
    size_t cur = a->cur_seg;
    uint32_t pc = a->stmt_pc;
    size_t frag = a->stmt_frag, offset = a->stmt_offset;
    a->cur_seg = seg;
    AsmSegment *sg = cur_seg(a);
    a->stmt_pc = sg->pc;
    a->stmt_frag = sg->cur_frag;
    a->stmt_offset = sg->ncode;
    place_label(a, symtab_get(&a->syms, h));
    a->cur_seg = cur;
    a->stmt_pc = pc;
    a->stmt_frag = frag;
    a->stmt_offset = offset;
    return h;
}

/* ---- Expressions ---- */

static uint32_t ref_symbol(void *ctx, const SymRefSyntax *ref, const SrcPos *pos)
{
    Asm *a = ctx;
    switch (ref->kind) {
    case SYMREF_NAME: {
        SymPath path = { ref->rooted, ref->nparts, ref->parts };
        return symtab_ref_path(&a->syms, &path, pos);
    }
    case SYMREF_CHEAP_LOCAL:
        return symtab_ref_local(&a->syms, ref->parts[0], pos);
    case SYMREF_UNNAMED:
        return symtab_ref_unnamed(&a->syms, ref->unnamed, pos);
    }
    return 0;
}

/* A hidden label at the start of the current statement, for '*'. */
static uint32_t statement_label(Asm *a, const SrcPos *pos)
{
    if (a->stmt_sym == 0) {
        in_block(a, "'*'", pos);
        a->stmt_sym = symtab_add_hidden(&a->syms, strpool_intern(&a->pool, "*"), pos);
        place_label(a, symtab_get(&a->syms, a->stmt_sym));
    }
    return a->stmt_sym;
}

/*
 * Replace each '*' with the statement's address, or if that isn't a
 * constant known now (it is known only after layout, or it is relocatable),
 * with a label at the statement.
 */
static void bind_pc(Asm *a, Expr *e)
{
    if (!e)
        return;
    if (e->kind == EXPR_PC) {
        if (in_org(cur_seg(a)) && addresses_known(a)) {
            e->kind = EXPR_CONST;
            e->value = (int32_t)a->stmt_pc;
        } else {
            e->kind = EXPR_SYMBOL;
            e->sym = statement_label(a, &e->pos);
        }
    }
    bind_pc(a, e->left);
    bind_pc(a, e->right);
}

Expr *asm_parse_expr(Asm *a)
{
    Expr *e = expr_parse(&a->ep);
    bind_pc(a, e);
    return e;
}

static EvalStatus eval(Asm *a, const Expr *e, bool report, int32_t *value)
{
    ExprEnv env = symtab_env(&a->syms);
    return expr_eval(e, &env, report, value);
}

EvalStatus asm_eval(Asm *a, const Expr *e, int32_t *value)
{
    return eval(a, e, false, value);
}

bool asm_constant(Asm *a, const char *what, int32_t *value)
{
    SrcPos pos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    EvalStatus st = asm_eval(a, e, value);
    expr_free(e);
    if (st != EVAL_OK) {
        diag_error(&pos, "%s must be a constant known at this point", what);
        return false;
    }
    return true;
}

/* The symbol `ref` names, without making a reference to it; 0 if none. */
static uint32_t find_symbol(Asm *a, const SymRefSyntax *ref, const SrcPos *pos)
{
    if (ref->kind == SYMREF_CHEAP_LOCAL)
        return symtab_find_local(&a->syms, ref->parts[0]);
    SymPath path = { ref->rooted, ref->nparts, ref->parts };
    return symtab_find_path(&a->syms, &path, pos);
}

bool asm_defined(Asm *a, const SymRefSyntax *ref, const SrcPos *pos)
{
    uint32_t h = find_symbol(a, ref, pos);
    if (h == 0)
        return false;
    SymKind k = symtab_get(&a->syms, h)->kind;
    return k == SYM_LABEL || k == SYM_EQUATE;
}

bool asm_referenced(Asm *a, const SymRefSyntax *ref, const SrcPos *pos)
{
    uint32_t h = find_symbol(a, ref, pos);
    return h != 0 && symtab_get(&a->syms, h)->referenced;
}

void asm_refer_to(Asm *a, const SymRefSyntax *ref, const SrcPos *pos)
{
    ref_symbol(a, ref, pos);
}

bool asm_is_const(Asm *a, Expr *e)
{
    bind_pc(a, e);
    int32_t v;
    return asm_eval(a, e, &v) == EVAL_OK;
}

/* `ref` as written, for messages. */
static void append_ref(Asm *a, const SymRefSyntax *ref, StrBuf *out)
{
    if (ref->rooted)
        sb_append(out, "::");
    for (size_t i = 0; i < ref->nparts; i++) {
        if (i > 0)
            sb_append(out, "::");
        sb_append(out, strpool_str(&a->pool, ref->parts[i]));
    }
}

int asm_addr_size(Asm *a, const SymRefSyntax *ref, const SrcPos *pos)
{
    unsigned errors = diag_error_count();
    uint32_t h = find_symbol(a, ref, pos);
    if (h && symtab_get(&a->syms, h)->kind == SYM_ALIAS)
        h = symtab_get(&a->syms, h)->alias;
    StrBuf name = STRBUF_INIT;
    append_ref(a, ref, &name);
    int size = -1;
    if (h == 0) {
        if (diag_error_count() == errors)
            diag_error(pos, "there is no symbol '%s' to take the address size of",
                       sb_cstr(&name));
        sb_free(&name);
        return -1;
    }
    const Symbol *s = symtab_get(&a->syms, h);
    SymAddrSize as = SYM_SIZE_NONE;
    ExprValue v;
    if (s->kind == SYM_IMPORT)
        as = s->size != SYM_SIZE_NONE ? s->size : SYM_SIZE_ABSOLUTE;
    else if (s->kind == SYM_LABEL && s->base)
        as = symtab_get(&a->syms, s->base)->size; /* its segment's */
    else if (s->kind != SYM_UNDEFINED && symtab_eval(&a->syms, h, &v) == EVAL_OK)
        as = symtab_value_size(&a->syms, &v);
    if (as == SYM_SIZE_NONE) {
        diag_warning(pos, "the address size of '%s' isn't known at this point, so it is 0",
                     sb_cstr(&name));
        size = 0;
    } else {
        size = as == SYM_SIZE_DIRECT ? 1 : 2;
    }
    sb_free(&name);
    return size;
}

static int addr_size_cb(void *ctx, const SymRefSyntax *ref, const SrcPos *pos)
{
    return asm_addr_size(ctx, ref, pos);
}

static bool is_defined_cb(void *ctx, const SymRefSyntax *ref, const SrcPos *pos)
{
    return asm_defined(ctx, ref, pos);
}

static bool is_referenced_cb(void *ctx, const SymRefSyntax *ref, const SrcPos *pos)
{
    return asm_referenced(ctx, ref, pos);
}

static bool is_macro_cb(void *ctx, StrId name)
{
    return macro_find(ctx, name) != NULL;
}

static uint32_t size_of_cb(void *ctx, const SymRefSyntax *ref, const SrcPos *pos)
{
    Asm *a = ctx;
    if (ref->kind == SYMREF_CHEAP_LOCAL)
        return symtab_local_size_of(&a->syms, ref->parts[0], pos);
    SymPath path = { ref->rooted, ref->nparts, ref->parts };
    return symtab_size_of(&a->syms, &path, pos);
}

static bool is_const_cb(void *ctx, Expr *e)
{
    return asm_is_const(ctx, e);
}

static bool value_of_cb(void *ctx, Expr *e, int32_t *value)
{
    return asm_eval(ctx, e, value) == EVAL_OK;
}

/* Whether `name` is an instruction of the current CPU. */
static bool is_mnemonic_cb(void *ctx, StrId name)
{
    Asm *a = ctx;
    const Opcode *op = opcode_find(strpool_str(&a->pool, name));
    return op && op->cpu <= a->opt.cpu;
}

/*
 * Evaluate the target of a relative operand whose addresses have the base
 * `base` (see frag_base) to an address with that base: a constant in an
 * `.org` region, and otherwise an offset from the segment's start. Any
 * other target (an absolute address from relocatable code, or a value
 * with other link-time terms) gives EVAL_LINK: the offset to it depends on
 * where the linker puts things.
 */
static EvalStatus eval_target(Asm *a, uint32_t base, const Expr *e, bool report, int32_t *value)
{
    ExprEnv env = symtab_env(&a->syms);
    ExprValue v;
    EvalStatus st = expr_eval_value(e, &env, report, &v);
    if (st != EVAL_OK)
        return st;
    bool here = base ? v.nterms == 1 && v.terms[0].base == base && v.terms[0].coef == 1
                     : v.nterms == 0;
    if (!here)
        return EVAL_LINK;
    *value = v.value;
    return EVAL_OK;
}

static bool is_relative(OperandSize size)
{
    return size == OSIZE_REL8 || size == OSIZE_REL16;
}

/*
 * Evaluate an operand whose addresses have the base `base`: its target if
 * it is relative, else a constant.
 */
static EvalStatus eval_operand(Asm *a, uint32_t base, OperandSize size, const Expr *e,
                               bool report, int32_t *value)
{
    return is_relative(size) ? eval_target(a, base, e, report, value)
                             : eval(a, e, report, value);
}

/* ---- Output ---- */

/*
 * Check that `len` bytes at offset `at` and address `addr` of a segment
 * fit in 64K, reporting the first that doesn't, once per segment.
 */
static void check_room(Asm *a, AsmSegment *sg, uint32_t at, uint32_t addr, uint64_t len,
                       const SrcPos *pos)
{
    if (sg->overflowed)
        return;
    if (at + len > 0x10000)
        diag_error(pos, "segment '%s' is larger than 64K", strpool_str(&a->pool, sg->name));
    else if (addr + len > 0x10000)
        diag_error(pos, "code extends past address $FFFF");
    else
        return;
    sg->overflowed = true;
}

void asm_emit_byte(Asm *a, uint8_t b)
{
    in_block(a, "code", &a->stmt_pos);
    AsmSegment *sg = cur_seg(a);
    check_room(a, sg, sg->size, sg->pc, 1, &asm_cur(a)->pos);
    sg->code = xgrow(sg->code, &sg->code_cap, sg->ncode + 1, 1);
    sg->code[sg->ncode++] = b;
    sg->pc++;
    sg->size++;
}

void asm_emit_opcode(Asm *a, uint16_t op)
{
    if (op > 0xFF)
        asm_emit_byte(a, (uint8_t)(op >> 8));
    asm_emit_byte(a, (uint8_t)op);
}

/* The number of bytes an operand adds to the instruction. */
static int operand_bytes(OperandSize size)
{
    switch (size) {
    case OSIZE_WORD:
    case OSIZE_REL16:
        return 2;
    case OSIZE_LONG:
        return 4;
    case OSIZE_NONE:
    case OSIZE_OFFSET5:
        return 0;
    default:
        return 1;
    }
}

static bool check_address(int32_t value, const SrcPos *pos)
{
    if (value < -32768 || value > 0xFFFF) {
        diag_error(pos, "value %ld doesn't fit in 16 bits (-32768 to 65535)", (long)value);
        return false;
    }
    return true;
}

int32_t asm_wrapped_offset(int32_t target, uint32_t base)
{
    uint32_t d = ((uint32_t)target - base) & 0xFFFF;
    return d > 0x7FFF ? (int32_t)d - 0x10000 : (int32_t)d;
}

/*
 * Whether a value is an address in the direct page `dp` assumes; never,
 * under `.setdp "SEG"`, whose page isn't known.
 */
static bool in_direct_page(const AsmDp *dp, int32_t v)
{
    return dp->kind != DP_SEGMENT && v >= -32768 && v <= 0xFFFF &&
           (((uint32_t)v >> 8) & 0xFF) == dp->page;
}

static bool is_direct(OperandSize size)
{
    return size == OSIZE_DIRECT || size == OSIZE_DIRECT_PAGE;
}

/*
 * Check `value` against an operand size and store it at `offset` in
 * `code`; `base` is the address after the operand, and `dp` the direct
 * page assumed there. Reports and returns false if it doesn't fit.
 */
static bool store_operand(const AsmDp *dp, uint8_t *code, OperandSize size, int32_t value,
                          size_t offset, uint32_t base, const SrcPos *pos)
{
    switch (size) {
    case OSIZE_NONE:
        if (value != 0) {
            diag_error(pos, "offset %ld isn't 0", (long)value); /* shouldn't happen */
            return false;
        }
        return true;
    case OSIZE_LONG:
        for (int i = 0; i < 4; i++)
            code[offset + (size_t)i] = (uint8_t)(((uint32_t)value >> (24 - 8 * i)) & 0xFF);
        return true;
    case OSIZE_SBYTE:
        if (value < -128 || value > 127) {
            diag_error(pos, "offset %ld doesn't fit in 8 bits (-128 to 127)", (long)value);
            return false;
        }
        code[offset] = (uint8_t)(value & 0xFF);
        return true;
    case OSIZE_OFFSET5:
        if (value < -16 || value > 15) {
            diag_error(pos, "offset %ld doesn't fit in 5 bits (-16 to 15)", (long)value);
            return false;
        }
        code[offset] |= (uint8_t)(value & 0x1F);
        return true;
    case OSIZE_REL8:
    case OSIZE_REL16: {
        if (!check_address(value, pos))
            return false;
        int32_t d = asm_wrapped_offset(value, base);
        if (size == OSIZE_REL8) {
            if (d < -128 || d > 127) {
                diag_error(pos, "target is %ld bytes away, which doesn't fit in an 8-bit offset "
                           "(-128 to 127)", (long)d);
                return false;
            }
            code[offset] = (uint8_t)(d & 0xFF);
        } else {
            code[offset] = (uint8_t)(((uint32_t)d >> 8) & 0xFF);
            code[offset + 1] = (uint8_t)(d & 0xFF);
        }
        return true;
    }
    case OSIZE_BYTE:
        if (value < -128 || value > 255) {
            diag_error(pos, "value %ld doesn't fit in 8 bits (-128 to 255)", (long)value);
            return false;
        }
        code[offset] = (uint8_t)(value & 0xFF);
        return true;
    case OSIZE_WORD:
    case OSIZE_DIRECT:
    case OSIZE_DIRECT_PAGE:
        if (!check_address(value, pos))
            return false;
        if (size == OSIZE_WORD) {
            code[offset] = (uint8_t)(((uint32_t)value >> 8) & 0xFF);
            code[offset + 1] = (uint8_t)(value & 0xFF);
            return true;
        }
        /*
         * Under `.setdp page`, and for instructions that only have direct
         * addressing, the address must be in the page; under `.setdp
         * "SEG"` the linker checks it (page_assert).
         */
        bool check = dp->kind == DP_PAGE || (dp->kind == DP_DEFAULT && size == OSIZE_DIRECT_PAGE);
        if (check && !in_direct_page(dp, value)) {
            diag_error(pos, "address $%04lX is not in the direct page ($%02X00-$%02XFF)",
                       (unsigned long)(value & 0xFFFF), dp->page, dp->page);
            return false;
        }
        code[offset] = (uint8_t)(value & 0xFF);
        return true;
    }
    return false;
}

/*
 * Add a page assertion for the linker: the direct operand `e` (given
 * away) must be in the page `dp` assumes.
 */
static void page_assert(Asm *a, const AsmDp *dp, Expr *e, const SrcPos *pos)
{
    a->asserts = xgrow(a->asserts, &a->asserts_cap, a->nasserts + 1, sizeof *a->asserts);
    AsmAssert *as = &a->asserts[a->nasserts++];
    memset(as, 0, sizeof *as);
    as->expr = e;
    as->pos = *pos;
    as->page_check = true;
    as->has_seg = dp->kind == DP_SEGMENT;
    as->seg = dp->seg;
    as->page = dp->page;
}

/*
 * Store a value known while assembling; under `.setdp "SEG"`, a direct
 * operand's page is left for the linker to check.
 */
static void store_known(Asm *a, const AsmDp *dp, uint8_t *code, OperandSize size, int32_t value,
                        size_t offset, uint32_t base, const SrcPos *pos)
{
    if (store_operand(dp, code, size, value, offset, base, pos) && is_direct(size) &&
        dp->kind == DP_SEGMENT)
        page_assert(a, dp, expr_const(*pos, value), pos);
}

void asm_emit_operand(Asm *a, OperandSize size, Expr *e, const SrcPos *pos)
{
    AsmSegment *sg = cur_seg(a);
    size_t offset = sg->ncode;
    int n = operand_bytes(size);
    if (size == OSIZE_OFFSET5)
        offset--; /* the byte already emitted */
    for (int i = 0; i < n; i++)
        asm_emit_byte(a, 0);

    /*
     * A relative operand needs its own address too. Values known only at
     * link time are fixups too, kept for the linker.
     */
    int32_t value = 0;
    EvalStatus st = EVAL_UNKNOWN;
    if (!is_relative(size) || addresses_known(a))
        st = eval_operand(a, region_base(sg), size, e, true, &value);
    if (st == EVAL_UNKNOWN || st == EVAL_LINK) {
        sg->fixups = xgrow(sg->fixups, &sg->fixups_cap, sg->nfixups + 1, sizeof *sg->fixups);
        Fixup *f = &sg->fixups[sg->nfixups++];
        memset(f, 0, sizeof *f);
        f->size = size;
        f->frag = sg->cur_frag;
        f->offset = offset;
        f->expr = e;
        f->pos = *pos;
        f->dp = a->dp;
        return;
    }
    if (st == EVAL_OK)
        store_known(a, &a->dp, sg->code, size, value, offset, sg->pc, pos);
    expr_free(e);
}

/*
 * Fill in the fixups whose values are now known; call once the code is in
 * place. The others are marked as left for the linker.
 */
static void resolve_fixups(Asm *a, unsigned errors_before)
{
    for (size_t i = 0; i < a->nsegs; i++) {
        AsmSegment *sg = &a->segs[i];
        for (size_t j = 0; j < sg->nfixups; j++) {
            Fixup *f = &sg->fixups[j];
            int32_t value;
            EvalStatus st = eval_operand(a, f->absolute ? 0 : sg->base, f->size, f->expr, true,
                                         &value);
            uint32_t base = f->addr + (uint32_t)operand_bytes(f->size);
            if (st == EVAL_OK) {
                store_known(a, &f->dp, sg->code, f->size, value, f->offset, base, &f->pos);
            } else if (st == EVAL_LINK) {
                f->link = true;
                /* Under an explicit .setdp, the linker checks the page. */
                if (is_direct(f->size) && f->dp.kind != DP_DEFAULT)
                    page_assert(a, &f->dp, expr_copy(f->expr), &f->pos);
            }
            else if (st == EVAL_UNKNOWN && diag_error_count() == errors_before)
                diag_error(&f->pos, "operand value can't be determined"); /* shouldn't happen */
        }
    }
}

void asm_add_assert(Asm *a, Expr *expr, const SrcPos *pos, bool warning, bool link_only,
                    bool has_message, StrId message)
{
    a->asserts = xgrow(a->asserts, &a->asserts_cap, a->nasserts + 1, sizeof *a->asserts);
    AsmAssert *as = &a->asserts[a->nasserts++];
    memset(as, 0, sizeof *as);
    as->expr = expr;
    as->pos = *pos;
    as->warning = warning;
    as->link_only = link_only;
    as->has_message = has_message;
    as->message = message;
}

/*
 * Check the assertions whose values are now constants, as ca65 does once
 * the source is read (so a constant defined after the `.assert` counts);
 * mark the others as left for the linker.
 */
static void check_asserts(Asm *a)
{
    for (size_t i = 0; i < a->nasserts; i++) {
        AsmAssert *as = &a->asserts[i];
        if (as->page_check) {
            as->link = true;
            continue;
        }
        int32_t value;
        EvalStatus st = eval(a, as->expr, true, &value);
        if (st == EVAL_ERROR)
            continue;
        if (st != EVAL_OK || as->link_only) {
            as->link = true;
            continue;
        }
        if (value != 0)
            continue;
        const char *msg = as->has_message ? strpool_str(&a->pool, as->message)
                                          : "assertion failed";
        if (as->warning)
            diag_warning(&as->pos, "%s", msg);
        else
            diag_error(&as->pos, "%s", msg);
    }
}

static bool pos_before(const SrcPos *x, const SrcPos *y)
{
    if (x->file != y->file)
        return x->file < y->file;
    return x->line != y->line ? x->line < y->line : x->col < y->col;
}

/*
 * Put the assertions in order of position (file, line, column), since
 * page assertions for operands known only after layout are added then.
 * They are nearly in order already, so a stable insertion sort is quick.
 */
static void sort_asserts(Asm *a)
{
    for (size_t i = 1; i < a->nasserts; i++) {
        AsmAssert as = a->asserts[i];
        size_t j = i;
        for (; j > 0 && pos_before(&as.pos, &a->asserts[j - 1].pos); j--)
            a->asserts[j] = a->asserts[j - 1];
        a->asserts[j] = as;
    }
}

/* A segment that `.setdp "SEG"` names must be direct, if this source has it. */
static void check_setdp_segments(Asm *a)
{
    for (size_t i = 0; i < a->nsetdp_segs; i++) {
        const AsmSetdpSeg *d = &a->setdp_segs[i];
        for (size_t j = 0; j < a->nsegs; j++) {
            if (a->segs[j].name == d->seg && !a->segs[j].direct)
                diag_error(&d->pos, "'.setdp' names segment '%s', which isn't direct",
                           strpool_str(&a->pool, d->seg));
        }
    }
}

bool asm_linked_byte(const Asm *a, size_t seg, size_t offset)
{
    const AsmSegment *sg = &a->segs[seg];
    for (size_t i = 0; i < sg->nfixups; i++) {
        const Fixup *f = &sg->fixups[i];
        size_t n = f->size == OSIZE_OFFSET5 ? 1 : (size_t)operand_bytes(f->size);
        if (f->link && offset >= f->offset && offset - f->offset < n)
            return true;
    }
    return false;
}

bool asm_initialized_byte(const Asm *a, size_t seg, size_t offset)
{
    const AsmSegment *sg = &a->segs[seg];
    for (size_t i = 0; i < sg->nruns; i++) {
        if (offset >= sg->runs[i].offset && offset - sg->runs[i].offset < sg->runs[i].len)
            return true;
    }
    return false;
}

/* ---- Sizable instructions and layout ---- */

static size_t form_len(const Sizable *s, const AsmForm *f)
{
    return opcode_size(f->opcode) + (s->imm ? 1 : 0) + (f->postbyte >= 0 ? 1 : 0) +
           (size_t)operand_bytes(f->size);
}

/*
 * The form of a sizable instruction whose operand is known only at link
 * time: direct if the instruction has direct addressing and the operand is
 * a direct address (a direct import or a label in a direct segment, plus
 * or minus a constant), and otherwise the largest.
 */
static int link_form(Asm *a, const Sizable *s)
{
    if (s->forms[0].size == OSIZE_DIRECT) {
        ExprEnv env = symtab_env(&a->syms);
        ExprValue v;
        if (expr_eval_value(s->expr, &env, false, &v) == EVAL_OK && v.nterms > 0 &&
            symtab_value_size(&a->syms, &v) == SYM_SIZE_DIRECT)
            return 0;
    }
    return s->nforms - 1;
}

/*
 * Evaluate the operand that decides the form of a sizable instruction
 * whose addresses have the base `base`.
 */
static EvalStatus eval_sizable(Asm *a, uint32_t base, const Sizable *s, int32_t *value)
{
    return eval_operand(a, base, s->forms[0].size, s->expr, false, value);
}

/* Whether form `f` of an instruction at `addr` can hold the value `v`. */
static bool form_fits(const Sizable *s, const AsmForm *f, int32_t v, uint32_t addr)
{
    switch (f->size) {
    case OSIZE_NONE:
        return v == 0;
    case OSIZE_OFFSET5:
        return v >= -16 && v <= 15;
    case OSIZE_SBYTE:
        return v >= -128 && v <= 127;
    case OSIZE_DIRECT:
        return in_direct_page(&s->dp, v);
    case OSIZE_REL8: {
        if (v < -32768 || v > 0xFFFF)
            return false;
        int32_t d = asm_wrapped_offset(v, addr + (uint32_t)form_len(s, f));
        return d >= -128 && d <= 127;
    }
    default:
        return true; /* the largest form; its range is checked when it is stored */
    }
}

/*
 * The form to use: the first at least `min_len` bytes long that holds the
 * value `*v` (any such form if the value isn't known), or the largest.
 */
static int choose_form(const Sizable *s, const int32_t *v, uint32_t addr, size_t min_len)
{
    for (int i = 0; i < s->nforms; i++) {
        const AsmForm *f = &s->forms[i];
        if (form_len(s, f) >= min_len && (!v || form_fits(s, f, *v, addr)))
            return i;
    }
    return s->nforms - 1;
}

/* Emit a form of a sizable instruction; its expressions are given away. */
static void emit_form(Asm *a, Sizable *s, int form)
{
    const AsmForm *f = &s->forms[form];
    asm_emit_opcode(a, f->opcode);
    if (s->imm)
        asm_emit_operand(a, OSIZE_BYTE, s->imm, &s->imm_pos);
    if (f->postbyte >= 0)
        asm_emit_byte(a, (uint8_t)f->postbyte);
    asm_emit_operand(a, f->size, s->expr, &s->pos);
    s->imm = NULL;
    s->expr = NULL;
}

void asm_emit_sizable(Asm *a, const AsmForm *forms, int nforms, Expr *imm,
                      const SrcPos *imm_pos, Expr *e, const SrcPos *pos)
{
    Sizable s;
    memset(&s, 0, sizeof s);
    for (int i = 0; i < nforms && i < ASM_MAX_FORMS; i++)
        s.forms[s.nforms++] = forms[i];
    bool relative = is_relative(s.forms[0].size);
    s.imm = imm;
    if (imm)
        s.imm_pos = *imm_pos;
    s.expr = e;
    s.pos = *pos;
    s.dp = a->dp;
    in_block(a, "code", &a->stmt_pos);

    /*
     * A value known only at link time needs the largest form, whatever it
     * turns out to be, unless it is a direct address. After an error, the
     * largest form reports it.
     */
    AsmSegment *sg = cur_seg(a);
    int32_t v;
    EvalStatus st = eval_sizable(a, region_base(sg), &s, &v);
    if (st == EVAL_ERROR || st == EVAL_LINK) {
        emit_form(a, &s, st == EVAL_LINK ? link_form(a, &s) : s.nforms - 1);
        return;
    }
    if (st == EVAL_OK && (!relative || addresses_known(a))) {
        emit_form(a, &s, choose_form(&s, &v, sg->pc, 0));
        return;
    }
    size_t i = add_frag(sg, FRAG_SIZABLE, form_len(&s, &s.forms[0]));
    sg->frags[i].sz = s;
    sg->nvariable++;
    sg->org_variable++;
}

void asm_reserve(Asm *a, uint32_t count, int fill, const SrcPos *pos)
{
    AsmSegment *sg = cur_seg(a);
    if (count == 0)
        return;
    in_block(a, "reserved space", &a->stmt_pos);
    check_room(a, sg, sg->size, sg->pc, count, pos);
    if (fill < 0) {
        add_frag(sg, FRAG_SPACE, count);
        return;
    }
    for (uint32_t i = 0; i < count; i++)
        asm_emit_byte(a, (uint8_t)fill);
}

/* The padding from `addr` to a multiple of `align` (a power of two). */
static uint32_t padding(uint32_t addr, uint32_t align)
{
    return (align - (addr & (align - 1))) & (align - 1);
}

void asm_align(Asm *a, uint32_t align, int fill, const SrcPos *pos)
{
    in_block(a, "'.align'", &a->stmt_pos);
    AsmSegment *sg = cur_seg(a);
    if (!in_org(sg) && align > sg->align)
        sg->align = align;
    if (addresses_known(a)) {
        asm_reserve(a, padding(sg->pc, align), fill, pos);
        return;
    }
    size_t i = add_frag(sg, FRAG_ALIGN, 0);
    sg->frags[i].align = align;
    sg->frags[i].fill = fill;
    sg->nvariable++;
    sg->org_variable++;
}

/*
 * Give each fragment its address, and each label whose address depends
 * on layout its provisional value.
 */
static void assign_addresses(Asm *a)
{
    for (size_t i = 0; i < a->nsegs; i++) {
        AsmSegment *sg = &a->segs[i];
        uint32_t at = 0, addr = 0;
        for (size_t j = 0; j < sg->nfrags; j++) {
            Frag *f = &sg->frags[j];
            if (f->region)
                addr = f->absolute ? f->org : at;
            f->at = at;
            f->addr = addr;
            if (f->kind == FRAG_ALIGN)
                f->len = padding(addr, f->align);
            at += (uint32_t)f->len;
            addr += (uint32_t)f->len;
        }
    }
    for (size_t i = 0; i < a->syms.count; i++) {
        Symbol *s = &a->syms.syms[i];
        if (s->located) {
            s->value = (int32_t)(a->segs[s->seg].frags[s->frag].addr + (uint32_t)s->frag_offset);
            s->provisional = true;
        }
    }
}

/*
 * Enlarge a sizable instruction in `sg` whose operand doesn't fit, or
 * whose value turns out to be known only at link time; true if it grew.
 */
static bool relax(Asm *a, const AsmSegment *sg, Frag *f)
{
    int32_t v;
    EvalStatus st = eval_sizable(a, frag_base(sg, f), &f->sz, &v);
    if (st != EVAL_OK && st != EVAL_LINK)
        return false; /* reported later */
    int form = st == EVAL_LINK ? link_form(a, &f->sz)
                               : choose_form(&f->sz, &v, f->addr, f->len);
    size_t len = form_len(&f->sz, &f->sz.forms[form]);
    if (len <= f->len)
        return false;
    f->len = len;
    return true;
}

/*
 * Lay out the code. Each sizable instruction starts at its smallest form;
 * any whose operand doesn't fit is enlarged, and the addresses (and with
 * them alignment padding) are worked out again, until nothing changes.
 * Instructions only grow, so this ends. Then every label's address is
 * final.
 *
 * Each segment has its own addresses, but they are laid out together: a
 * constant used by an instruction in one segment may depend on the sizes
 * of instructions in another.
 */
static void layout(Asm *a)
{
    for (size_t i = 0; i < a->nsegs; i++)
        close_frag(&a->segs[i]);
    bool grew;
    do {
        assign_addresses(a);
        grew = false;
        for (size_t i = 0; i < a->nsegs; i++) {
            AsmSegment *sg = &a->segs[i];
            for (size_t j = 0; j < sg->nfrags; j++) {
                if (sg->frags[j].kind == FRAG_SIZABLE && relax(a, sg, &sg->frags[j]))
                    grew = true;
            }
        }
    } while (grew);

    for (size_t i = 0; i < a->syms.count; i++) {
        Symbol *s = &a->syms.syms[i];
        if (s->located) {
            s->located = false;
            s->provisional = false;
            s->known = true;
        }
    }
    a->laid_out = true;
}

/* Add `len` initialized bytes at `offset` to a segment's runs. */
static void add_run(AsmSegment *sg, size_t offset, size_t len)
{
    if (len == 0)
        return;
    AsmRun *last = sg->nruns ? &sg->runs[sg->nruns - 1] : NULL;
    if (last && last->offset + last->len == offset) {
        last->len += len;
        return;
    }
    sg->runs = xgrow(sg->runs, &sg->runs_cap, sg->nruns + 1, sizeof *sg->runs);
    sg->runs[sg->nruns].offset = offset;
    sg->runs[sg->nruns].len = len;
    sg->nruns++;
}

/*
 * After layout: encode a segment's sizable instructions and filled
 * alignment padding, put its bytes in address order (uninitialized ones
 * 0), and list its runs of initialized bytes.
 */
static void place_segment(Asm *a, size_t seg)
{
    a->cur_seg = seg;
    AsmSegment *sg = &a->segs[seg];
    for (size_t i = 0; i < sg->nfrags; i++) {
        Frag *f = &sg->frags[i];
        if (f->kind != FRAG_SIZABLE && !(f->kind == FRAG_ALIGN && f->fill >= 0))
            continue;
        sg->cur_frag = i;
        sg->pc = f->addr;
        sg->size = f->at;
        f->offset = sg->ncode;
        if (f->kind == FRAG_ALIGN) {
            for (size_t j = 0; j < f->len; j++)
                asm_emit_byte(a, (uint8_t)f->fill);
            continue;
        }
        int32_t v;
        bool known = eval_sizable(a, frag_base(sg, f), &f->sz, &v) == EVAL_OK;
        int form = choose_form(&f->sz, known ? &v : NULL, f->addr, f->len);
        a->dp = f->sz.dp; /* as where it was written */
        emit_form(a, &f->sz, form);
    }

    const Frag *last = &sg->frags[sg->nfrags - 1];
    size_t size = last->at + last->len;
    uint8_t *code = xcalloc(size ? size : 1, 1);
    for (size_t i = 0; i < sg->nfrags; i++) {
        Frag *f = &sg->frags[i];
        if (!frag_initialized(f))
            continue;
        if (f->len) /* sg->code is NULL if nothing was emitted */
            memcpy(code + f->at, sg->code + f->offset, f->len);
        add_run(sg, f->at, f->len);
    }
    for (size_t i = 0; i < sg->nfixups; i++) {
        Fixup *x = &sg->fixups[i];
        const Frag *f = &sg->frags[x->frag];
        size_t in_frag = x->offset - f->offset;
        x->offset = f->at + in_frag;
        x->addr = f->addr + (uint32_t)in_frag;
        x->absolute = f->absolute;
    }
    for (size_t i = 0; i < sg->nfrags; i++)
        sg->frags[i].offset = sg->frags[i].at;
    free(sg->code);
    sg->code = code;
    sg->ncode = sg->code_cap = size;
    sg->pc = last->addr + (uint32_t)last->len;
    sg->size = (uint32_t)size;
}

/*
 * After layout: give each statement its address, and place each
 * segment's code.
 */
static void place_code(Asm *a)
{
    for (size_t i = 0; i < a->nstmts; i++) {
        AsmStmt *st = &a->stmts[i];
        AsmSegment *sg = &a->segs[st->seg];
        const Frag *f = &sg->frags[st->frag];
        uint32_t in_frag = 0;
        if (f->kind == FRAG_CODE)
            in_frag = (uint32_t)(st->offset - f->offset);
        else
            st->len = f->len;
        check_room(a, sg, f->at + in_frag, f->addr + in_frag, st->len, &st->pos);
        st->addr = (uint16_t)(f->addr + in_frag);
        st->offset = f->at + in_frag;
    }
    for (size_t i = 0; i < a->list.nlines; i++) {
        ListLine *l = &a->list.lines[i];
        const Frag *f = &a->segs[l->seg].frags[l->frag];
        l->addr = (uint16_t)(f->addr + (l->offset - f->offset));
        l->absolute = f->absolute;
    }
    for (size_t i = 0; i < a->nsegs; i++)
        place_segment(a, i);
}

/* ---- Statements ---- */

static bool instruction(Asm *a);

/*
 * A name being defined: `tok`, an identifier or a cheap local, or if
 * `path` isn't NULL, a name written with its scopes, at `pos`.
 */
typedef struct DefName {
    const Token *tok;
    const SymPath *path;
    SrcPos pos;
} DefName;

/* Define the label or constant `name`; NULL after reporting an error. */
static Symbol *define_name(Asm *a, const DefName *name, SymKind kind)
{
    if (name->path)
        return symtab_define_path(&a->syms, name->path, kind, &name->pos);
    if (name->tok->kind == TOK_LOCAL_IDENT)
        return symtab_define_local(&a->syms, name->tok->str, kind, &name->pos);
    return symtab_define(&a->syms, name->tok->str, kind, &name->pos);
}

/*
 * name = expression (the current token is the '='). The expression is
 * read before `name` is defined, so a cheap local in it belongs to the
 * scope before.
 */
static bool assign(Asm *a, const DefName *name)
{
    asm_advance(a);
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    Symbol *s = define_name(a, name, SYM_EQUATE);
    if (!s) {
        expr_free(e);
        return true; /* the statement itself was well formed */
    }
    asm_set_equate(a, s, e);
    return true;
}

void asm_set_equate(Asm *a, Symbol *s, Expr *e)
{
    /* A value that isn't a constant (yet) keeps its expression. */
    int32_t value;
    EvalStatus st = eval(a, e, true, &value);
    if (st == EVAL_OK) {
        s->known = true;
        s->value = value;
    } else if (st == EVAL_ERROR) {
        s->failed = true;
    } else {
        s->expr = e;
        return;
    }
    expr_free(e);
}

/*
 * name .set value (the current token is the `.set`): the value must be a
 * constant known now, as in ca65.
 */
static bool set_variable(Asm *a, const DefName *name)
{
    asm_advance(a);
    int32_t value;
    if (!asm_constant(a, "the value", &value))
        return false;
    Symbol *s;
    if (name->path)
        s = symtab_define_var_path(&a->syms, name->path, &name->pos);
    else if (name->tok->kind == TOK_LOCAL_IDENT)
        s = symtab_define_var_local(&a->syms, name->tok->str, &name->pos);
    else
        s = symtab_define_var(&a->syms, name->tok->str, &name->pos);
    if (s) {
        s->known = true;
        s->value = value;
    }
    return true;
}

bool asm_assignment(Asm *a, const Token *name)
{
    DefName n = { name, NULL, name->pos };
    return assign(a, &n);
}

/* Define a label at the statement; its handle, or 0 after reporting an error. */
static uint32_t define_label(Asm *a, const DefName *name)
{
    Symbol *s = define_name(a, name, SYM_LABEL);
    if (!s)
        return 0;
    in_block(a, "a label", &name->pos);
    place_label(a, s);
    return symtab_handle(&a->syms, s);
}

void asm_open_scope(Asm *a, StrId name, bool proc, const SrcPos *pos)
{
    uint32_t label = 0;
    if (proc) {
        Symbol *s = symtab_define(&a->syms, name, SYM_LABEL, pos);
        if (s) {
            in_block(a, "a label", pos);
            place_label(a, s);
            label = symtab_handle(&a->syms, s);
        }
    }
    uint32_t start = label_at_end(a, a->cur_seg, proc ? ".proc" : ".scope", pos);
    uint32_t scope = symtab_open_scope(&a->syms, name, proc ? SCOPE_PROC : SCOPE_PLAIN, pos);
    if (label) /* the label's size is the scope's, as in ca65 */
        symtab_get(&a->syms, label)->size_sym = a->syms.scopes[scope].size;
    dbg_open_scope(&a->dbg, scope, label, a->nstmts);
    a->open_scopes = xgrow(a->open_scopes, &a->open_scopes_cap, a->nopen_scopes + 1,
                           sizeof *a->open_scopes);
    AsmOpenScope *o = &a->open_scopes[a->nopen_scopes++];
    o->seg = a->cur_seg;
    o->start = start;
}

/* ".proc" or ".scope" */
static const char *scope_directive(bool proc)
{
    return proc ? ".proc" : ".scope";
}

bool asm_close_scope(Asm *a, bool proc, const SrcPos *pos)
{
    const char *end = proc ? ".endproc" : ".endscope";
    if (a->nopen_scopes == 0) {
        diag_error(pos, "'%s' without '%s'", end, scope_directive(proc));
        return false;
    }
    const SymScope *sc = &a->syms.scopes[a->syms.cur_scope];
    bool is_proc = sc->kind == SCOPE_PROC;
    if (is_proc != proc) {
        diag_error(pos, "'%s' can't end a '%s'", end, scope_directive(is_proc));
        diag_note(&sc->pos, "the '%s' was opened here", scope_directive(is_proc));
        return false;
    }
    AsmOpenScope *o = &a->open_scopes[--a->nopen_scopes];
    dbg_close_scope(&a->dbg, a->syms.cur_scope, a->nstmts);
    uint32_t last = label_at_end(a, o->seg, end, pos);
    Expr *size = expr_binary(*pos, OP_SUB, expr_symbol(*pos, last), expr_symbol(*pos, o->start));
    symtab_close_scope(&a->syms, size);
    return true;
}

/* Report the scopes still open at the end of the input. */
static void check_open_scopes(Asm *a)
{
    while (a->nopen_scopes > 0) {
        const SymScope *sc = &a->syms.scopes[a->syms.cur_scope];
        bool is_proc = sc->kind == SCOPE_PROC;
        const char *open = scope_directive(is_proc);
        const char *end = is_proc ? ".endproc" : ".endscope";
        if (sc->name)
            diag_error(&sc->pos, "'%s %s' has no '%s'", open, strpool_str(&a->pool, sc->name),
                       end);
        else
            diag_error(&sc->pos, "this '%s' has no '%s'", open, end);
        a->nopen_scopes--;
        symtab_close_scope(&a->syms, NULL);
    }
}

/*
 * A statement that starts with a name written with its scopes (`a::b:`,
 * `::b = 1`), the current token.
 */
static bool scoped_definition(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    SymRefSyntax ref;
    if (!expr_parse_name(&a->ep, &ref))
        return false;
    SymPath path = { ref.rooted, ref.nparts, ref.parts };
    DefName name = { NULL, &path, pos };
    TokenKind next = asm_cur(a)->kind;
    if (next == TOK_COLON) {
        a->stmt_label = define_label(a, &name);
        asm_advance(a);
        return instruction(a);
    }
    if (next == TOK_EQ || next == TOK_ASSIGN)
        return assign(a, &name);
    if (asm_is_directive(a, asm_cur(a), ".set"))
        return set_variable(a, &name);
    asm_expected(a, "':', '=' or '.set' after the symbol name");
    return false;
}

/*
 * The mnemonic or directive part of a statement; false after reporting an
 * error.
 */
static bool instruction(Asm *a)
{
    const Token *t = asm_cur(a);
    if (at_end_of_line(a))
        return true;
    if (t->kind == TOK_DOT_IDENT)
        return directive_assemble(a);
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "instruction");
        return false;
    }
    AsmMacro *m = macro_find(a, t->str);
    if (m) {
        SrcPos call = t->pos;
        asm_advance(a);
        return macro_call(a, m, &call);
    }
    const char *name = strpool_str(&a->pool, t->str);
    const Opcode *op = opcode_find(name);
    if (!op) {
        diag_error(&t->pos, "unknown instruction '%s'", name);
        return false;
    }
    if (op->cpu > a->opt.cpu) {
        diag_error(&t->pos, "'%s' is a 6309 instruction", name);
        return false;
    }
    asm_advance(a);
    return insn_assemble(a, op);
}

/*
 * Whether `t` names an instruction of the selected CPU. As in ca65, other
 * CPUs' mnemonics (e.g. the 6309's `addr` on a 6809) can be symbol names.
 */
static bool is_mnemonic(Asm *a, const Token *t)
{
    return is_mnemonic_cb(a, t->str);
}

void asm_mark_pc(Asm *a)
{
    AsmSegment *sg = cur_seg(a);
    a->stmt_pc = sg->pc;
    a->stmt_frag = sg->cur_frag;
    a->stmt_offset = sg->ncode;
    a->stmt_sym = 0;
}

/*
 * A line in a branch that isn't assembled: only a conditional directive
 * (after a label, which isn't defined) is acted on, to follow nesting.
 */
static void skipped_line(Asm *a)
{
    TokenKind k = asm_cur(a)->kind;
    if ((k == TOK_IDENT || k == TOK_LOCAL_IDENT) && asm_peek(a)->kind == TOK_COLON) {
        asm_advance(a);
        asm_advance(a);
    }
    if (cond_is_directive(a, asm_cur(a)))
        cond_directive(a);
    skip_line(a);
}

/* Diagnostics in an expansion get a note at each call they are in. */
static void expansion_notes(void *ctx)
{
    Asm *a = ctx;
    for (size_t i = a->input.depth; i-- > 0;) {
        const InputSource *s = &a->input.srcs[i];
        const char *name = s->macro ? strpool_str(&a->pool, s->macro) : "";
        switch (s->kind) {
        case INPUT_MACRO:
            diag_note(&s->call, "in a call of macro '%s'", name);
            break;
        case INPUT_REPEAT:
            diag_note(&s->call, "in pass %lu of this '.repeat'", (unsigned long)s->pass + 1);
            break;
        case INPUT_DEFINE:
            diag_note(&s->call, "in the replacement of '%s'", name);
            break;
        case INPUT_RESULT: /* its tokens are from the line it is in */
        case INPUT_FILE:
            break;
        }
    }
}

/* The input stack has started reading a line: list it. */
static void line_read(void *ctx, const InputLine *line)
{
    Asm *a = ctx;
    const AsmSegment *sg = cur_seg(a);
    listing_line(&a->list, line, (uint32_t)a->input.nfiles, (uint32_t)a->input.nexpansions,
                 a->cur_seg, sg->cur_frag, sg->ncode);
    dbg_line(&a->dbg, &a->input, line);
}

/*
 * Give the label `h`, defined by a statement that started in segment
 * `seg` with `nfrags` fragments, `nvariable` of them variable, and
 * `size` bytes, its size: the bytes the statement put there, as in ca65.
 * A statement that switches segments or regions puts none.
 */
static void label_size(Asm *a, uint32_t h, size_t seg, size_t nfrags, size_t nvariable,
                       uint32_t size)
{
    const AsmSegment *sg = &a->segs[seg];
    bool moved = a->cur_seg != seg;
    for (size_t i = nfrags; i < sg->nfrags && !moved; i++)
        moved = sg->frags[i].region;
    Symbol *s = symtab_get(&a->syms, symtab_add_size(&a->syms, h));
    if (moved || sg->nvariable == nvariable) {
        /* Known now: no fragment in it has a length that layout works out. */
        s->known = true;
        s->value = moved ? 0 : (int32_t)(sg->size - size);
        return;
    }
    SrcPos pos = s->def_pos;
    uint32_t end = label_at_end(a, seg, "end of line", &pos);
    Expr *e = expr_binary(pos, OP_SUB, expr_symbol(pos, end), expr_symbol(pos, h));
    asm_set_equate(a, symtab_get(&a->syms, symtab_get(&a->syms, h)->size_sym), e);
}

/* One line; the current token is its first. */
static void statement(Asm *a)
{
    if (!cond_active(a)) {
        skipped_line(a);
        return;
    }
    if (a->nframes > 0) {
        if (struct_line(a) && !at_end_of_line(a))
            asm_expected(a, "end of line");
        skip_line(a);
        return;
    }
    size_t line = a->list.target; /* before the next line is read */
    uint32_t active = dbg_set(&a->dbg, &a->input); /* the lines active */
    AsmSegment *sg = cur_seg(a);
    asm_mark_pc(a);
    a->stmt_label = 0;
    size_t seg = a->cur_seg;
    size_t start = sg->ncode;
    size_t nfrags = sg->nfrags;
    size_t nvariable = sg->nvariable;
    uint32_t size = sg->size;
    Token first = *asm_cur(a);
    a->stmt_pos = first.pos;
    bool ok = true;

    if (first.kind == TOK_IDENT && macro_find(a, first.str)) {
        ok = instruction(a); /* a call, even before ':' or '=', as in ca65 */
    } else if (first.kind == TOK_DCOLON ||
               (first.kind == TOK_IDENT && !is_mnemonic(a, &first) &&
                asm_peek(a)->kind == TOK_DCOLON)) {
        ok = scoped_definition(a);
    } else if ((first.kind == TOK_IDENT && !is_mnemonic(a, &first)) ||
               first.kind == TOK_LOCAL_IDENT) {
        TokenKind next = asm_peek(a)->kind;
        if (next == TOK_COLON) {
            DefName name = { &first, NULL, first.pos };
            a->stmt_label = define_label(a, &name);
            asm_advance(a);
            asm_advance(a);
            ok = instruction(a);
        } else if (next == TOK_EQ || next == TOK_ASSIGN) {
            asm_advance(a);
            ok = asm_assignment(a, &first);
        } else if (asm_is_directive(a, asm_peek(a), ".set")) {
            asm_advance(a);
            DefName name = { &first, NULL, first.pos };
            ok = set_variable(a, &name);
        } else if (first.kind == TOK_LOCAL_IDENT) {
            asm_advance(a);
            asm_expected(a, "':', '=' or '.set' after a cheap local");
            ok = false;
        } else {
            ok = instruction(a); /* reports the unknown instruction */
        }
    } else if (first.kind == TOK_COLON) {
        Symbol *s = symtab_define_unnamed(&a->syms, &first.pos);
        if (s) {
            in_block(a, "a label", &first.pos);
            place_label(a, s);
        }
        asm_advance(a);
        ok = instruction(a);
    } else {
        ok = instruction(a);
    }

    if (ok && !at_end_of_line(a))
        asm_expected(a, "end of line");
    skip_line(a);
    if (a->stmt_label)
        label_size(a, a->stmt_label, seg, nfrags, nvariable, size);

    /*
     * Record the statement's bytes; addresses are filled in after layout
     * (place_code). A statement that switches segments has none.
     */
    if (a->cur_seg != seg)
        return;
    sg = cur_seg(a);
    bool spaced = sg->nfrags > nfrags && sg->frags[nfrags].kind != FRAG_CODE;
    if (sg->ncode > start || spaced) {
        a->stmts = xgrow(a->stmts, &a->stmts_cap, a->nstmts + 1, sizeof *a->stmts);
        AsmStmt *s = &a->stmts[a->nstmts++];
        memset(s, 0, sizeof *s);
        s->pos = first.pos;
        s->seg = seg;
        s->line = line;
        s->dbg_set = active;
        if (spaced) {
            s->frag = nfrags; /* a sizable instruction, or reserved space */
        } else {
            s->frag = sg->cur_frag;
            s->offset = start;
            s->len = sg->ncode - start;
        }
    }
}

bool asm_assemble(Asm *a, const char *name, const char *text, size_t len)
{
    return asm_assemble_mapped(a, name, text, len, NULL, 0);
}

bool asm_assemble_mapped(Asm *a, const char *name, const char *text, size_t len,
                         const SrcPos *map, size_t nmap)
{
    unsigned errors_before = diag_error_count();

    input_init(&a->input, &a->pool);
    a->input.scan = &a->opt.scan;
    a->input.on_line = line_read;
    a->input.line_ctx = a;
    input_push(&a->input, name, text, len);
    a->main_file = srcfile_add(name);
    dbg_file(&a->dbg, a->main_file, len);
    if (map)
        input_set_line_map(&a->input, map, nmap);
    tokreader_init(&a->in, define_token_source, a);
    ExprParser ep = { &a->in, &a->pool, a->opt.lt_gt_bytes, ref_symbol, a,
                      is_defined_cb, size_of_cb, is_const_cb, is_referenced_cb, is_macro_cb,
                      is_mnemonic_cb, value_of_cb, a->charmap,
                      a->opt.scan.loose_char_term, addr_size_cb };
    a->ep = ep;

    /* -D constants; they don't start a scope for cheap locals. */
    for (size_t i = 0; i < a->opt.ndefines; i++) {
        const AsmDefine *d = &a->opt.defines[i];
        Symbol *s = symtab_define(&a->syms, strpool_intern(&a->pool, d->name), SYM_EQUATE,
                                  &SRCPOS_NONE);
        if (s) {
            s->known = true;
            s->value = d->value;
        }
    }
    a->syms.cheap = 0;
    a->syms.cheap_parent = 0;
    tokreader_set_filter(&a->in, tokfunc_filter, a);

    /*
     * Each file or expansion ends with its own TOK_EOF; then the source
     * around it goes on (`.define` replacements excepted: define.h).
     */
    diag_set_context(expansion_notes, a);
    for (;;) {
        if (a->stop == ASM_STOP_END) {
            /* `.end`: what is being read ends here, and all that it is in. */
            for (;;) {
                cond_end_file(a);
                if (a->input.depth == 1)
                    break;
                input_pop(&a->input);
            }
            break;
        }
        if (a->stop == ASM_STOP_FATAL)
            break;
        if (asm_cur(a)->kind != TOK_EOF) {
            statement(a);
            continue;
        }
        cond_end_file(a);
        if (input_next_pass(&a->input)) {
            asm_advance(a);
            continue;
        }
        if (a->input.depth == 1)
            break;
        input_pop(&a->input);
        asm_advance(a);
    }
    diag_set_context(NULL, NULL);
    input_free(&a->input);
    if (a->stop == ASM_STOP_FATAL)
        return false; /* nothing after it is checked */

    struct_end_input(a);
    directive_end_input(a);
    check_open_scopes(a);
    symtab_end_input(&a->syms);
    layout(a);
    symtab_check(&a->syms);
    place_code(a);
    resolve_fixups(a, errors_before);
    check_asserts(a);
    check_setdp_segments(a);
    if (a->opt.org_blocks)
        blocks_check(a);
    sort_asserts(a);
    return diag_error_count() == errors_before;
}
