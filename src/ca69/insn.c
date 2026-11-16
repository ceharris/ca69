#include "ca69/insn.h"

#include <stddef.h>

#include "common/diag.h"

/* An operand size forced by an operator or prefix. */
typedef enum Force {
    FORCE_NONE,
    FORCE_DIRECT,   /* <   dp:  */
    FORCE_EXTENDED, /* >   ext: */
    FORCE_B5,       /* <<  b5:  */
    FORCE_B8,       /*     b8:  */
    FORCE_B16       /*     b16: */
} Force;

typedef struct ForceSpec {
    Force force;
    SrcPos pos;
    const char *spelling; /* as written, for messages */
} ForceSpec;

static const struct {
    const char *name;
    const char *spelling;
    Force force;
} prefixes[] = {
    { "dp", "dp:", FORCE_DIRECT }, { "ext", "ext:", FORCE_EXTENDED },
    { "b5", "b5:", FORCE_B5 },     { "b8", "b8:", FORCE_B8 },
    { "b16", "b16:", FORCE_B16 },
};

static bool ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int ca = (*a >= 'A' && *a <= 'Z') ? *a - 'A' + 'a' : *a;
        int cb = (*b >= 'A' && *b <= 'Z') ? *b - 'A' + 'a' : *b;
        if (ca != cb)
            return false;
    }
    return *a == *b;
}

static bool at_end_of_line(Asm *a)
{
    TokenKind k = asm_cur(a)->kind;
    return k == TOK_EOL || k == TOK_EOF;
}

/*
 * Read a size-forcing operator or prefix at the start of an operand, if
 * there is one. The operators `<`, `>` and `<<` force sizes only when
 * lt_gt_bytes is off; otherwise they are left to the expression parser.
 * A prefix is a name followed immediately by ':' (`b8:`).
 */
static ForceSpec parse_force(Asm *a)
{
    ForceSpec spec = { FORCE_NONE, asm_cur(a)->pos, NULL };
    const Token *t = asm_cur(a);
    if (!a->opt.lt_gt_bytes) {
        switch (t->kind) {
        case TOK_LT: spec.force = FORCE_DIRECT; spec.spelling = "<"; break;
        case TOK_GT: spec.force = FORCE_EXTENDED; spec.spelling = ">"; break;
        case TOK_SHL: spec.force = FORCE_B5; spec.spelling = "<<"; break;
        default: break;
        }
        if (spec.force != FORCE_NONE) {
            asm_advance(a);
            return spec;
        }
    }
    if (t->kind == TOK_IDENT) {
        const Token *next = asm_peek(a);
        if (next->kind != TOK_COLON || next->space_before)
            return spec;
        const char *name = strpool_str(&a->pool, t->str);
        for (size_t i = 0; i < sizeof prefixes / sizeof prefixes[0]; i++) {
            if (ieq(name, prefixes[i].name)) {
                spec.force = prefixes[i].force;
                spec.spelling = prefixes[i].spelling;
                asm_advance(a);
                asm_advance(a);
                break;
            }
        }
    }
    return spec;
}

static bool not_supported_yet(const SrcPos *pos, const char *what)
{
    diag_error(pos, "%s is not supported yet", what);
    return false;
}

static bool immediate(Asm *a, const Opcode *op)
{
    SrcPos pos = asm_cur(a)->pos;
    if (op->mem[MEM_IMM] == OPCODE_NONE) {
        diag_error(&pos, "'%s' doesn't allow immediate addressing", op->name);
        return false;
    }
    if (op->imm_size > 2)
        return not_supported_yet(&pos, "a 32-bit immediate operand");
    asm_advance(a);
    SrcPos epos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    asm_emit_opcode(a, op->mem[MEM_IMM]);
    asm_emit_operand(a, op->imm_size == 1 ? OSIZE_BYTE : OSIZE_WORD, e, &epos);
    return true;
}

/* Whether a known value is an address in the assumed direct page. */
static bool in_direct_page(Asm *a, int32_t v)
{
    return v >= -32768 && v <= 0xFFFF && (((uint32_t)v >> 8) & 0xFF) == a->opt.dp_page;
}

/* Choose direct or extended addressing; false after reporting an error. */
static bool choose_mode(Asm *a, const Opcode *op, const ForceSpec *f, const Expr *e,
                        const SrcPos *pos, MemMode *mode)
{
    bool has_dir = op->mem[MEM_DIR] != OPCODE_NONE;
    bool has_ext = op->mem[MEM_EXT] != OPCODE_NONE;
    if (!has_dir && !has_ext) {
        diag_error(pos, "'%s' needs %s operand", op->name,
                   op->mem[MEM_IMM] != OPCODE_NONE ? "an immediate ('#')" : "an indexed");
        return false;
    }
    switch (f->force) {
    case FORCE_DIRECT:
        *mode = MEM_DIR;
        break;
    case FORCE_EXTENDED:
        *mode = MEM_EXT;
        break;
    case FORCE_NONE: {
        int32_t v;
        bool direct = asm_eval(a, e, &v) == EVAL_OK && in_direct_page(a, v);
        *mode = direct && has_dir ? MEM_DIR : has_ext ? MEM_EXT : MEM_DIR;
        break;
    }
    default:
        diag_error(&f->pos, "'%s' sets the size of an indexed offset; it can't be used here",
                   f->spelling);
        return false;
    }
    if (op->mem[*mode] == OPCODE_NONE) {
        diag_error(pos, "'%s' doesn't allow %s addressing", op->name,
                   *mode == MEM_DIR ? "direct" : "extended");
        return false;
    }
    return true;
}

static bool memory_operand(Asm *a, const Opcode *op)
{
    const Token *t = asm_cur(a);
    SrcPos pos = t->pos;
    if (at_end_of_line(a)) {
        diag_error(&pos, "'%s' needs an operand", op->name);
        return false;
    }
    if (t->kind == TOK_HASH)
        return immediate(a, op);
    if (t->kind == TOK_COMMA || t->kind == TOK_LBRACK)
        return not_supported_yet(&pos, "indexed addressing");

    ForceSpec force = parse_force(a);
    SrcPos epos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    if (asm_cur(a)->kind == TOK_COMMA) {
        expr_free(e);
        return not_supported_yet(&pos, "indexed addressing");
    }
    MemMode mode;
    if (!choose_mode(a, op, &force, e, &pos, &mode)) {
        expr_free(e);
        return false;
    }
    asm_emit_opcode(a, op->mem[mode]);
    asm_emit_operand(a, mode == MEM_DIR ? OSIZE_DIRECT : OSIZE_WORD, e, &epos);
    return true;
}

bool insn_assemble(Asm *a, const Opcode *op, const Token *mnemonic)
{
    switch (op->kind) {
    case OPND_NONE:
        if (!at_end_of_line(a)) {
            diag_error(&asm_cur(a)->pos, "'%s' takes no operand", op->name);
            return false;
        }
        asm_emit_opcode(a, op->base);
        return true;
    case OPND_MEMORY:
        return memory_operand(a, op);
    case OPND_REL8:
    case OPND_REL16:
        return not_supported_yet(&mnemonic->pos, "relative branching");
    case OPND_REG_PAIR:
    case OPND_REG_LIST:
        return not_supported_yet(&mnemonic->pos, "a register operand");
    }
    return false;
}
