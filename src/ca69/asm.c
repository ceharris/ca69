#include "ca69/asm.h"

#include <stdlib.h>
#include <string.h>

#include "ca69/insn.h"
#include "ca69/scanner.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"

void asm_default_options(AsmOptions *opt)
{
    memset(opt, 0, sizeof *opt);
    opt->cpu = CPU_6809;
}

/* Start a new fragment for the bytes that follow. */
static void push_frag(Asm *a)
{
    a->frags = xgrow(a->frags, &a->frags_cap, a->nfrags + 1, sizeof *a->frags);
    Frag *f = &a->frags[a->nfrags];
    memset(f, 0, sizeof *f);
    f->offset = a->ncode;
    a->cur_frag = a->nfrags++;
}

/* Record the length of the current fragment, if its bytes are fixed. */
static void close_frag(Asm *a)
{
    Frag *f = &a->frags[a->cur_frag];
    if (!f->sizable)
        f->len = a->ncode - f->offset;
}

void asm_init(Asm *a, const AsmOptions *opt)
{
    memset(a, 0, sizeof *a);
    a->opt = *opt;
    strpool_init(&a->pool);
    symtab_init(&a->syms, &a->pool);
    a->pc = opt->org;
    push_frag(a);
}

void asm_free(Asm *a)
{
    for (size_t i = 0; i < a->nfixups; i++)
        expr_free(a->fixups[i].expr);
    free(a->fixups);
    for (size_t i = 0; i < a->nfrags; i++) {
        expr_free(a->frags[i].sz.imm);
        expr_free(a->frags[i].sz.expr);
    }
    free(a->frags);
    free(a->stmts);
    free(a->code);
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
    if (asm_cur(a)->kind == TOK_EOL)
        asm_advance(a);
}

/*
 * Whether a->pc and a->stmt_pc are real addresses: true until the first
 * sizable instruction, whose size isn't known until layout, and after
 * layout.
 */
static bool addresses_known(const Asm *a)
{
    return a->nsizable == 0 || a->laid_out;
}

/* Make `s` a label at `offset` in Asm.code, in fragment `frag`. */
static void locate(Asm *a, Symbol *s, size_t frag, size_t offset)
{
    s->located = true;
    s->frag = frag;
    s->frag_offset = offset - a->frags[frag].offset;
}

/* ---- Expressions ---- */

static uint32_t ref_symbol(void *ctx, const SymRefSyntax *ref, const SrcPos *pos)
{
    Asm *a = ctx;
    switch (ref->kind) {
    case SYMREF_NAME:
        if (ref->nparts == 1)
            return symtab_ref(&a->syms, ref->parts[0], pos);
        diag_error(pos, "scoped symbol names are not supported yet");
        return 0;
    case SYMREF_CHEAP_LOCAL:
        diag_error(pos, "cheap local labels are not supported yet");
        return 0;
    case SYMREF_UNNAMED:
        diag_error(pos, "unnamed labels are not supported yet");
        return 0;
    }
    return 0;
}

/* A hidden label at the start of the current statement, for '*'. */
static uint32_t statement_label(Asm *a, const SrcPos *pos)
{
    if (a->stmt_sym == 0) {
        a->stmt_sym = symtab_add_hidden(&a->syms, strpool_intern(&a->pool, "*"), pos);
        locate(a, symtab_get(&a->syms, a->stmt_sym), a->stmt_frag, a->stmt_offset);
    }
    return a->stmt_sym;
}

/*
 * Replace each '*' with the statement's address, or if that isn't known
 * until layout, with a label at the statement.
 */
static void bind_pc(Asm *a, Expr *e)
{
    if (!e)
        return;
    if (e->kind == EXPR_PC) {
        if (addresses_known(a)) {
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

/* ---- Output ---- */

void asm_emit_byte(Asm *a, uint8_t b)
{
    if (a->pc > 0xFFFF && !a->overflowed) {
        diag_error(&asm_cur(a)->pos, "code extends past address $FFFF");
        a->overflowed = true;
    }
    a->code = xgrow(a->code, &a->code_cap, a->ncode + 1, 1);
    a->code[a->ncode++] = b;
    a->pc++;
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

/* Whether a value is an address in the assumed direct page. */
static bool in_direct_page(const Asm *a, int32_t v)
{
    return v >= -32768 && v <= 0xFFFF && (((uint32_t)v >> 8) & 0xFF) == a->opt.dp_page;
}

/*
 * Check `value` against an operand size and store it at `offset`; `base`
 * is the address after the operand. Reports and returns false if it
 * doesn't fit.
 */
static bool store_operand(Asm *a, OperandSize size, int32_t value, size_t offset,
                          uint32_t base, const SrcPos *pos)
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
            a->code[offset + (size_t)i] = (uint8_t)(((uint32_t)value >> (24 - 8 * i)) & 0xFF);
        return true;
    case OSIZE_SBYTE:
        if (value < -128 || value > 127) {
            diag_error(pos, "offset %ld doesn't fit in 8 bits (-128 to 127)", (long)value);
            return false;
        }
        a->code[offset] = (uint8_t)(value & 0xFF);
        return true;
    case OSIZE_OFFSET5:
        if (value < -16 || value > 15) {
            diag_error(pos, "offset %ld doesn't fit in 5 bits (-16 to 15)", (long)value);
            return false;
        }
        a->code[offset] |= (uint8_t)(value & 0x1F);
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
            a->code[offset] = (uint8_t)(d & 0xFF);
        } else {
            a->code[offset] = (uint8_t)(((uint32_t)d >> 8) & 0xFF);
            a->code[offset + 1] = (uint8_t)(d & 0xFF);
        }
        return true;
    }
    case OSIZE_BYTE:
        if (value < -128 || value > 255) {
            diag_error(pos, "value %ld doesn't fit in 8 bits (-128 to 255)", (long)value);
            return false;
        }
        a->code[offset] = (uint8_t)(value & 0xFF);
        return true;
    case OSIZE_WORD:
    case OSIZE_DIRECT:
    case OSIZE_DIRECT_PAGE:
        if (!check_address(value, pos))
            return false;
        if (size == OSIZE_WORD) {
            a->code[offset] = (uint8_t)(((uint32_t)value >> 8) & 0xFF);
            a->code[offset + 1] = (uint8_t)(value & 0xFF);
            return true;
        }
        if ((a->opt.setdp || size == OSIZE_DIRECT_PAGE) && !in_direct_page(a, value)) {
            diag_error(pos, "address $%04lX is not in the direct page ($%02X00-$%02XFF)",
                       (unsigned long)(value & 0xFFFF), a->opt.dp_page, a->opt.dp_page);
            return false;
        }
        a->code[offset] = (uint8_t)(value & 0xFF);
        return true;
    }
    return false;
}

void asm_emit_operand(Asm *a, OperandSize size, Expr *e, const SrcPos *pos)
{
    size_t offset = a->ncode;
    int n = operand_bytes(size);
    if (size == OSIZE_OFFSET5)
        offset--; /* the byte already emitted */
    for (int i = 0; i < n; i++)
        asm_emit_byte(a, 0);

    /* A relative operand needs its own address too. */
    bool relative = size == OSIZE_REL8 || size == OSIZE_REL16;
    int32_t value = 0;
    EvalStatus st = EVAL_UNKNOWN;
    if (!relative || addresses_known(a))
        st = eval(a, e, true, &value);
    if (st == EVAL_UNKNOWN) {
        a->fixups = xgrow(a->fixups, &a->fixups_cap, a->nfixups + 1, sizeof *a->fixups);
        Fixup *f = &a->fixups[a->nfixups++];
        f->size = size;
        f->frag = a->cur_frag;
        f->offset = offset;
        f->expr = e;
        f->pos = *pos;
        return;
    }
    if (st == EVAL_OK)
        store_operand(a, size, value, offset, a->pc, pos);
    expr_free(e);
}

/* Fill in the fixups; call once the code is in place. */
static void resolve_fixups(Asm *a, unsigned errors_before)
{
    for (size_t i = 0; i < a->nfixups; i++) {
        Fixup *f = &a->fixups[i];
        int32_t value;
        EvalStatus st = eval(a, f->expr, true, &value);
        uint32_t base = a->opt.org + (uint32_t)f->offset + (uint32_t)operand_bytes(f->size);
        if (st == EVAL_OK)
            store_operand(a, f->size, value, f->offset, base, &f->pos);
        else if (st == EVAL_UNKNOWN && diag_error_count() == errors_before)
            diag_error(&f->pos, "operand value can't be determined"); /* shouldn't happen */
    }
}

/* ---- Sizable instructions and layout ---- */

static size_t form_len(const Sizable *s, const AsmForm *f)
{
    return opcode_size(f->opcode) + (s->imm ? 1 : 0) + (f->postbyte >= 0 ? 1 : 0) +
           (size_t)operand_bytes(f->size);
}

/* Whether form `f` of an instruction at `addr` can hold the value `v`. */
static bool form_fits(const Asm *a, const Sizable *s, const AsmForm *f, int32_t v, uint32_t addr)
{
    switch (f->size) {
    case OSIZE_NONE:
        return v == 0;
    case OSIZE_OFFSET5:
        return v >= -16 && v <= 15;
    case OSIZE_SBYTE:
        return v >= -128 && v <= 127;
    case OSIZE_DIRECT:
        return in_direct_page(a, v);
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
static int choose_form(const Asm *a, const Sizable *s, const int32_t *v, uint32_t addr,
                       size_t min_len)
{
    for (int i = 0; i < s->nforms; i++) {
        const AsmForm *f = &s->forms[i];
        if (form_len(s, f) >= min_len && (!v || form_fits(a, s, f, *v, addr)))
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
    bool relative = false;
    for (int i = 0; i < nforms && i < ASM_MAX_FORMS; i++) {
        s.forms[s.nforms++] = forms[i];
        relative = relative || forms[i].size == OSIZE_REL8;
    }
    s.imm = imm;
    if (imm)
        s.imm_pos = *imm_pos;
    s.expr = e;
    s.pos = *pos;

    int32_t v;
    EvalStatus st = eval(a, e, false, &v);
    if (st == EVAL_ERROR) {
        emit_form(a, &s, s.nforms - 1); /* reports the error */
        return;
    }
    if (st == EVAL_OK && (!relative || addresses_known(a))) {
        emit_form(a, &s, choose_form(a, &s, &v, a->pc, 0));
        return;
    }
    close_frag(a);
    push_frag(a);
    Frag *f = &a->frags[a->cur_frag];
    f->sizable = true;
    f->sz = s;
    f->len = form_len(&s, &s.forms[0]);
    a->pc += (uint32_t)f->len;
    a->nsizable++;
    push_frag(a);
}

/*
 * Give each fragment its address, and each label whose address depends
 * on layout its provisional value. Returns the address after the code.
 */
static uint32_t assign_addresses(Asm *a)
{
    uint32_t addr = a->opt.org;
    for (size_t i = 0; i < a->nfrags; i++) {
        a->frags[i].addr = addr;
        addr += (uint32_t)a->frags[i].len;
    }
    for (size_t i = 0; i < a->syms.count; i++) {
        Symbol *s = &a->syms.syms[i];
        if (s->located) {
            s->value = (int32_t)(a->frags[s->frag].addr + (uint32_t)s->frag_offset);
            s->provisional = true;
        }
    }
    return addr;
}

/* Enlarge a sizable instruction whose operand doesn't fit; true if it grew. */
static bool relax(Asm *a, Frag *f)
{
    int32_t v;
    if (eval(a, f->sz.expr, false, &v) != EVAL_OK)
        return false; /* reported later */
    size_t len = form_len(&f->sz, &f->sz.forms[choose_form(a, &f->sz, &v, f->addr, f->len)]);
    if (len == f->len)
        return false;
    f->len = len;
    return true;
}

/*
 * Lay out the code. Each sizable instruction starts at its smallest form;
 * any whose operand doesn't fit is enlarged, and the addresses are worked
 * out again, until nothing changes. Sizes only grow, so this ends. Then
 * every label's address is final. Returns the address after the code.
 */
static uint32_t layout(Asm *a)
{
    close_frag(a);
    uint32_t end;
    bool grew;
    do {
        end = assign_addresses(a);
        grew = false;
        for (size_t i = 0; i < a->nfrags; i++) {
            if (a->frags[i].sizable && relax(a, &a->frags[i]))
                grew = true;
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
    return end;
}

/*
 * After layout: give each statement its address, encode the sizable
 * instructions, and put every fragment's bytes in address order.
 */
static void place_code(Asm *a, uint32_t end)
{
    for (size_t i = 0; i < a->nstmts; i++) {
        AsmStmt *st = &a->stmts[i];
        const Frag *f = &a->frags[st->frag];
        uint32_t addr = f->addr;
        if (f->sizable)
            st->len = f->len;
        else
            addr += (uint32_t)(st->offset - f->offset);
        if (addr + st->len > 0x10000 && !a->overflowed) {
            diag_error(&st->pos, "code extends past address $FFFF");
            a->overflowed = true;
        }
        st->addr = (uint16_t)addr;
        st->offset = addr - a->opt.org;
    }

    for (size_t i = 0; i < a->nfrags; i++) {
        Frag *f = &a->frags[i];
        if (!f->sizable)
            continue;
        a->cur_frag = i;
        a->pc = f->addr;
        int32_t v;
        bool known = eval(a, f->sz.expr, false, &v) == EVAL_OK;
        int form = choose_form(a, &f->sz, known ? &v : NULL, f->addr, f->len);
        f->offset = a->ncode;
        emit_form(a, &f->sz, form);
    }

    size_t size = end - a->opt.org;
    uint8_t *code = xmalloc(size ? size : 1);
    for (size_t i = 0; i < a->nfrags; i++) {
        Frag *f = &a->frags[i];
        if (f->len) /* a->code is NULL if nothing was emitted */
            memcpy(code + (f->addr - a->opt.org), a->code + f->offset, f->len);
    }
    for (size_t i = 0; i < a->nfixups; i++) {
        Fixup *x = &a->fixups[i];
        const Frag *f = &a->frags[x->frag];
        x->offset = f->addr - a->opt.org + (x->offset - f->offset);
    }
    for (size_t i = 0; i < a->nfrags; i++)
        a->frags[i].offset = a->frags[i].addr - a->opt.org;
    free(a->code);
    a->code = code;
    a->ncode = a->code_cap = size;
    a->pc = end;
}

/* ---- Statements ---- */

/* name = expression (the current token is the '=') */
static bool assignment(Asm *a, const Token *name)
{
    asm_advance(a);
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    Symbol *s = symtab_define(&a->syms, name->str, SYM_EQUATE, &name->pos);
    if (!s) {
        expr_free(e);
        return true; /* the statement itself was well formed */
    }
    int32_t value;
    EvalStatus st = eval(a, e, true, &value);
    if (st == EVAL_OK) {
        s->known = true;
        s->value = value;
    } else if (st == EVAL_ERROR) {
        s->failed = true;
    } else {
        s->expr = e;
        return true;
    }
    expr_free(e);
    return true;
}

static void define_label(Asm *a, const Token *name)
{
    Symbol *s = symtab_define(&a->syms, name->str, SYM_LABEL, &name->pos);
    if (!s)
        return;
    if (addresses_known(a)) {
        s->known = true;
        s->value = (int32_t)a->stmt_pc;
    } else {
        locate(a, s, a->stmt_frag, a->stmt_offset);
    }
}

/* The mnemonic part of a statement; false after reporting an error. */
static bool instruction(Asm *a)
{
    const Token *t = asm_cur(a);
    if (at_end_of_line(a))
        return true;
    if (t->kind == TOK_DOT_IDENT) {
        diag_error(&t->pos, "directives are not supported yet ('%s')",
                   strpool_str(&a->pool, t->str));
        return false;
    }
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "instruction");
        return false;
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
    const Opcode *op = opcode_find(strpool_str(&a->pool, t->str));
    return op && op->cpu <= a->opt.cpu;
}

/* One line; the current token is its first. */
static void statement(Asm *a)
{
    a->stmt_pc = a->pc;
    a->stmt_frag = a->cur_frag;
    a->stmt_offset = a->ncode;
    a->stmt_sym = 0;
    size_t start = a->ncode;
    size_t nfrags = a->nfrags;
    Token first = *asm_cur(a);
    bool ok = true;

    if (first.kind == TOK_IDENT && !is_mnemonic(a, &first)) {
        TokenKind next = asm_peek(a)->kind;
        if (next == TOK_COLON) {
            define_label(a, &first);
            asm_advance(a);
            asm_advance(a);
            ok = instruction(a);
        } else if (next == TOK_EQ || next == TOK_ASSIGN) {
            asm_advance(a);
            ok = assignment(a, &first);
        } else {
            ok = instruction(a); /* reports the unknown instruction */
        }
    } else if (first.kind == TOK_LOCAL_IDENT) {
        diag_error(&first.pos, "cheap local labels are not supported yet");
        ok = false;
    } else if (first.kind == TOK_COLON) {
        diag_error(&first.pos, "unnamed labels are not supported yet");
        ok = false;
    } else {
        ok = instruction(a);
    }

    if (ok && !at_end_of_line(a))
        asm_expected(a, "end of line");
    skip_line(a);

    /* Addresses are filled in after layout (place_code). */
    if (a->ncode > start || a->nfrags > nfrags) {
        a->stmts = xgrow(a->stmts, &a->stmts_cap, a->nstmts + 1, sizeof *a->stmts);
        AsmStmt *s = &a->stmts[a->nstmts++];
        memset(s, 0, sizeof *s);
        s->pos = first.pos;
        if (a->nfrags > nfrags) {
            s->frag = nfrags; /* a sizable instruction */
        } else {
            s->frag = a->cur_frag;
            s->offset = start;
            s->len = a->ncode - start;
        }
    }
}

bool asm_assemble(Asm *a, const char *name, const char *text, size_t len)
{
    unsigned errors_before = diag_error_count();

    Scanner scanner;
    scanner_init(&scanner, &a->pool, srcfile_add(name), text, len);
    tokreader_init(&a->in, scanner_token_source, &scanner);
    ExprParser ep = { &a->in, &a->pool, a->opt.lt_gt_bytes, ref_symbol, a };
    a->ep = ep;

    while (asm_cur(a)->kind != TOK_EOF)
        statement(a);

    uint32_t end = layout(a);
    symtab_check(&a->syms);
    place_code(a, end);
    resolve_fixups(a, errors_before);
    return diag_error_count() == errors_before;
}
