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

void asm_init(Asm *a, const AsmOptions *opt)
{
    memset(a, 0, sizeof *a);
    a->opt = *opt;
    strpool_init(&a->pool);
    symtab_init(&a->syms, &a->pool);
    a->pc = opt->org;
}

void asm_free(Asm *a)
{
    for (size_t i = 0; i < a->nfixups; i++)
        expr_free(a->fixups[i].expr);
    free(a->fixups);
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

/* Replace each '*' with a constant address. */
static void bind_pc(Expr *e, int32_t pc)
{
    if (!e)
        return;
    if (e->kind == EXPR_PC) {
        e->kind = EXPR_CONST;
        e->value = pc;
    }
    bind_pc(e->left, pc);
    bind_pc(e->right, pc);
}

Expr *asm_parse_expr(Asm *a)
{
    Expr *e = expr_parse(&a->ep);
    bind_pc(e, (int32_t)a->stmt_pc);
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

/*
 * Check `value` against an operand size and store it at `offset`.
 * Reports and returns false if it doesn't fit.
 */
/* The number of bytes an operand adds to the instruction. */
static int operand_bytes(OperandSize size)
{
    switch (size) {
    case OSIZE_WORD:
    case OSIZE_REL16:
        return 2;
    case OSIZE_LONG:
        return 4;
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

static bool store_operand(Asm *a, OperandSize size, int32_t value, size_t offset,
                          uint32_t base, const SrcPos *pos)
{
    switch (size) {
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
        if ((a->opt.setdp || size == OSIZE_DIRECT_PAGE) &&
            (((uint32_t)value >> 8) & 0xFF) != a->opt.dp_page) {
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
    if (n == 0)
        offset--; /* OSIZE_OFFSET5: the byte already emitted */
    for (int i = 0; i < n; i++)
        asm_emit_byte(a, 0);
    uint32_t base = a->pc;

    int32_t value;
    EvalStatus st = eval(a, e, true, &value);
    if (st == EVAL_UNKNOWN) {
        a->fixups = xgrow(a->fixups, &a->fixups_cap, a->nfixups + 1, sizeof *a->fixups);
        Fixup *f = &a->fixups[a->nfixups++];
        f->size = size;
        f->offset = offset;
        f->expr = e;
        f->pos = *pos;
        f->base = base;
        return;
    }
    if (st == EVAL_OK)
        store_operand(a, size, value, offset, base, pos);
    expr_free(e);
}

/* Fill in the fixups; call after symtab_check. */
static void resolve_fixups(Asm *a, unsigned errors_before)
{
    for (size_t i = 0; i < a->nfixups; i++) {
        Fixup *f = &a->fixups[i];
        int32_t value;
        EvalStatus st = eval(a, f->expr, true, &value);
        if (st == EVAL_OK)
            store_operand(a, f->size, value, f->offset, f->base, &f->pos);
        else if (st == EVAL_UNKNOWN && diag_error_count() == errors_before)
            diag_error(&f->pos, "operand value can't be determined"); /* shouldn't happen */
    }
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
    if (s) {
        s->known = true;
        s->value = (int32_t)a->stmt_pc;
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
    size_t start = a->ncode;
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

    if (a->ncode > start) {
        a->stmts = xgrow(a->stmts, &a->stmts_cap, a->nstmts + 1, sizeof *a->stmts);
        AsmStmt *s = &a->stmts[a->nstmts++];
        s->pos = first.pos;
        s->addr = (uint16_t)a->stmt_pc;
        s->offset = start;
        s->len = a->ncode - start;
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

    symtab_check(&a->syms);
    resolve_fixups(a, errors_before);
    return diag_error_count() == errors_before;
}
