#include "ca69/insn.h"

#include <stddef.h>

#include "common/diag.h"

/* ---- Size-forcing operators and prefixes ---- */

/*
 * What was written to force an operand size. Its meaning depends on the
 * operand: `<` forces direct addressing on an address and an 8-bit offset
 * on an indexed operand, for example.
 */
typedef enum Force {
    FORCE_NONE,
    FORCE_LT,  /* <   direct, or 8-bit offset */
    FORCE_GT,  /* >   extended, or 16-bit offset */
    FORCE_SHL, /* <<  5-bit offset */
    FORCE_DP,  /* dp:  direct */
    FORCE_EXT, /* ext: extended */
    FORCE_B5,  /* b5:  5-bit offset */
    FORCE_B8,  /* b8:  8-bit offset */
    FORCE_B16  /* b16: 16-bit offset */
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
    { "dp", "dp:", FORCE_DP }, { "ext", "ext:", FORCE_EXT }, { "b5", "b5:", FORCE_B5 },
    { "b8", "b8:", FORCE_B8 }, { "b16", "b16:", FORCE_B16 },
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

static bool cur_is(Asm *a, TokenKind kind)
{
    return asm_cur(a)->kind == kind;
}

/*
 * Read a size-forcing operator or prefix at the start of an operand (or
 * just inside '['), if there is one. The operators `<`, `>` and `<<` force
 * sizes only when lt_gt_bytes is off; otherwise they are left to the
 * expression parser. A prefix is a name followed immediately by ':'.
 */
static ForceSpec parse_force(Asm *a)
{
    ForceSpec spec = { FORCE_NONE, asm_cur(a)->pos, NULL };
    const Token *t = asm_cur(a);
    if (!a->opt.lt_gt_bytes) {
        switch (t->kind) {
        case TOK_LT: spec.force = FORCE_LT; spec.spelling = "<"; break;
        case TOK_GT: spec.force = FORCE_GT; spec.spelling = ">"; break;
        case TOK_SHL: spec.force = FORCE_SHL; spec.spelling = "<<"; break;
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

static bool offset_force_not_allowed(const ForceSpec *f)
{
    diag_error(&f->pos, "'%s' sets the size of an indexed offset; it can't be used here",
               f->spelling);
    return false;
}

/* ---- Operands as written ---- */

/* Index registers; X, Y, U and S as numbered in the postbyte's RR field. */
enum { REG_X, REG_Y, REG_U, REG_S, REG_PC, REG_PCR, REG_W };

static const struct {
    const char *name;
    int reg;
    Cpu cpu;
} index_registers[] = {
    { "x", REG_X, CPU_6809 },   { "y", REG_Y, CPU_6809 },     { "u", REG_U, CPU_6809 },
    { "s", REG_S, CPU_6809 },   { "pc", REG_PC, CPU_6809 },   { "pcr", REG_PCR, CPU_6809 },
    { "w", REG_W, CPU_6309 },
};

/* Accumulator offsets and their postbyte mode bits. */
static const struct {
    const char *name;
    uint8_t bits;
    Cpu cpu;
} accumulators[] = {
    { "a", 0x06, CPU_6809 }, { "b", 0x05, CPU_6809 }, { "d", 0x0B, CPU_6809 },
    { "e", 0x07, CPU_6309 }, { "f", 0x0A, CPU_6309 }, { "w", 0x0E, CPU_6309 },
};

typedef enum IdxMode {
    IDX_OFFSET, /* n,R or ,R */
    IDX_ACC,    /* A,R  B,R  D,R */
    IDX_INC1,   /* ,R+ */
    IDX_INC2,   /* ,R++ */
    IDX_DEC1,   /* ,-R */
    IDX_DEC2,   /* ,--R */
    IDX_PC,     /* n,PC: n is the offset */
    IDX_PCR     /* n,PCR: n is the target address */
} IdxMode;

/* A non-immediate memory operand. */
typedef struct Operand {
    SrcPos pos;      /* start of the operand */
    bool indirect;   /* in [ ] */
    ForceSpec force;
    Expr *expr;      /* offset or address; NULL if none; owned */
    SrcPos epos;     /* start of expr */
    bool indexed;    /* has ",register" */
    IdxMode mode;
    int reg;
    uint8_t acc_bits; /* IDX_ACC */
    Expr *imm;        /* aim/oim/eim/tim: byte between opcode and address */
    SrcPos imm_pos;
} Operand;

/* Emit an operand's opcode, then the immediate byte of aim/oim/eim/tim. */
static void emit_opcode(Asm *a, Operand *o, uint16_t opcode)
{
    asm_emit_opcode(a, opcode);
    if (o->imm) {
        asm_emit_operand(a, OSIZE_BYTE, o->imm, &o->imm_pos);
        o->imm = NULL;
    }
}

/*
 * Emit an instruction whose size depends on the operand's value, given its
 * forms from smallest to largest; the size is chosen now if the value is
 * known, and otherwise by layout.
 */
static void emit_sizable(Asm *a, Operand *o, const AsmForm *forms, int nforms)
{
    asm_emit_sizable(a, forms, nforms, o->imm, &o->imm_pos, o->expr, &o->epos);
    o->imm = NULL;
    o->expr = NULL;
}

/*
 * An accumulator name followed by ','? Returns its mode bits, or 0. On a
 * 6809, the 6309's E, F and W aren't registers, so `e,x` is a symbol
 * offset.
 */
static uint8_t accumulator_offset(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_IDENT || asm_peek(a)->kind != TOK_COMMA)
        return 0;
    const char *name = strpool_str(&a->pool, t->str);
    for (size_t i = 0; i < sizeof accumulators / sizeof accumulators[0]; i++) {
        if (ieq(name, accumulators[i].name) && accumulators[i].cpu <= a->opt.cpu)
            return accumulators[i].bits;
    }
    return 0;
}

/* The part after the comma of an indexed operand: [- | --] R [+ | ++]. */
static bool parse_index_register(Asm *a, Operand *o)
{
    int pre = 0, post = 0;
    while (pre < 2 && cur_is(a, TOK_MINUS)) {
        pre++;
        asm_advance(a);
    }
    const Token *t = asm_cur(a);
    int reg = -1;
    if (t->kind == TOK_IDENT) {
        const char *name = strpool_str(&a->pool, t->str);
        for (size_t i = 0; i < sizeof index_registers / sizeof index_registers[0]; i++) {
            if (!ieq(name, index_registers[i].name))
                continue;
            if (index_registers[i].cpu > a->opt.cpu) {
                diag_error(&t->pos, "'%s' is a 6309 register", name);
                return false;
            }
            reg = index_registers[i].reg;
        }
    }
    if (reg < 0) {
        asm_expected(a, a->opt.cpu == CPU_6309 ? "index register (X, Y, U, S, W, PC or PCR)"
                                               : "index register (X, Y, U, S, PC or PCR)");
        return false;
    }
    SrcPos reg_pos = t->pos;
    asm_advance(a);
    while (pre == 0 && post < 2 && cur_is(a, TOK_PLUS)) {
        post++;
        asm_advance(a);
    }

    o->indexed = true;
    o->reg = reg;
    bool pc = reg == REG_PC || reg == REG_PCR;
    if (pre || post) {
        o->mode = pre == 1 ? IDX_DEC1 : pre == 2 ? IDX_DEC2 : post == 1 ? IDX_INC1 : IDX_INC2;
        if (pc) {
            diag_error(&reg_pos, "PC can't be auto-incremented or auto-decremented");
            return false;
        }
        if (o->expr || o->acc_bits) {
            diag_error(&o->epos, "auto-increment and auto-decrement can't have an offset");
            return false;
        }
    } else if (o->acc_bits) {
        o->mode = IDX_ACC;
        if (pc || reg == REG_W) {
            diag_error(&reg_pos, "an accumulator offset needs X, Y, U or S");
            return false;
        }
    } else if (pc) {
        o->mode = reg == REG_PC ? IDX_PC : IDX_PCR;
        if (!o->expr) {
            diag_error(&reg_pos, "PC-relative addressing needs an offset");
            return false;
        }
    } else {
        o->mode = IDX_OFFSET;
    }
    return true;
}

/*
 * Parse a non-immediate memory operand:
 *
 *     [force] address                  direct or extended
 *     [force] [offset] , register      indexed
 *     [ [force] address ]              extended indirect
 *     [ [force] [offset] , register ]  indexed indirect
 */
static bool parse_operand(Asm *a, Operand *o)
{
    o->pos = asm_cur(a)->pos;
    if (cur_is(a, TOK_LBRACK)) {
        o->indirect = true;
        asm_advance(a);
    }
    o->force = parse_force(a);
    o->epos = asm_cur(a)->pos;
    o->acc_bits = accumulator_offset(a);
    if (o->acc_bits) {
        asm_advance(a);
    } else if (!cur_is(a, TOK_COMMA)) {
        o->expr = asm_parse_expr(a);
        if (!o->expr)
            return false;
    }
    if (cur_is(a, TOK_COMMA)) {
        asm_advance(a);
        if (!parse_index_register(a, o))
            return false;
    }
    if (o->indirect) {
        if (!cur_is(a, TOK_RBRACK)) {
            asm_expected(a, "']'");
            return false;
        }
        asm_advance(a);
    }
    return true;
}

/* ---- Encoding ---- */

static bool immediate(Asm *a, const Opcode *op)
{
    SrcPos pos = asm_cur(a)->pos;
    if (op->mem[MEM_IMM] == OPCODE_NONE) {
        diag_error(&pos, "'%s' doesn't allow immediate addressing", op->name);
        return false;
    }
    asm_advance(a);
    SrcPos epos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    asm_emit_opcode(a, op->mem[MEM_IMM]);
    OperandSize size = op->imm_size == 1 ? OSIZE_BYTE : op->imm_size == 2 ? OSIZE_WORD : OSIZE_LONG;
    asm_emit_operand(a, size, e, &epos);
    return true;
}

/*
 * Direct or extended addressing. Unforced, an address in the assumed
 * direct page uses direct addressing if the instruction has it.
 */
static bool direct_or_extended(Asm *a, const Opcode *op, Operand *o)
{
    bool has_dir = op->mem[MEM_DIR] != OPCODE_NONE;
    bool has_ext = op->mem[MEM_EXT] != OPCODE_NONE;
    if (!has_dir && !has_ext) {
        diag_error(&o->pos, "'%s' needs %s operand", op->name,
                   op->mem[MEM_IMM] != OPCODE_NONE ? "an immediate ('#')" : "an indexed");
        return false;
    }
    MemMode mode;
    switch (o->force.force) {
    case FORCE_LT:
    case FORCE_DP:
        mode = MEM_DIR;
        break;
    case FORCE_GT:
    case FORCE_EXT:
        mode = MEM_EXT;
        break;
    case FORCE_NONE:
        if (has_dir && has_ext) {
            AsmForm forms[] = { { op->mem[MEM_DIR], -1, OSIZE_DIRECT },
                                { op->mem[MEM_EXT], -1, OSIZE_WORD } };
            emit_sizable(a, o, forms, 2);
            return true;
        }
        mode = has_ext ? MEM_EXT : MEM_DIR;
        break;
    default:
        return offset_force_not_allowed(&o->force);
    }
    if (op->mem[mode] == OPCODE_NONE) {
        diag_error(&o->pos, "'%s' doesn't allow %s addressing", op->name,
                   mode == MEM_DIR ? "direct" : "extended");
        return false;
    }
    emit_opcode(a, o, op->mem[mode]);
    asm_emit_operand(a, mode == MEM_DIR ? OSIZE_DIRECT : OSIZE_WORD, o->expr, &o->epos);
    o->expr = NULL;
    return true;
}

static bool check_indexed_opcode(const Opcode *op, const Operand *o)
{
    if (op->mem[MEM_IDX] != OPCODE_NONE)
        return true;
    diag_error(&o->pos, "'%s' doesn't allow indexed addressing", op->name);
    return false;
}

/* [address]: postbyte $9F and a 16-bit address. */
static bool extended_indirect(Asm *a, const Opcode *op, Operand *o)
{
    if (!check_indexed_opcode(op, o))
        return false;
    switch (o->force.force) {
    case FORCE_NONE:
    case FORCE_GT:
    case FORCE_EXT:
        break;
    case FORCE_LT:
    case FORCE_DP:
        diag_error(&o->force.pos, "there is no direct-page indirect mode; '[address]' is "
                                  "always extended");
        return false;
    default:
        return offset_force_not_allowed(&o->force);
    }
    emit_opcode(a, o, op->mem[MEM_IDX]);
    asm_emit_byte(a, 0x9F);
    asm_emit_operand(a, OSIZE_WORD, o->expr, &o->epos);
    o->expr = NULL;
    return true;
}

typedef enum OffsetSize {
    OFFSET_NONE,
    OFFSET_5,
    OFFSET_8,
    OFFSET_16
} OffsetSize;

/* The offset size forced by the operand, or OFFSET_NONE if unforced. */
static bool forced_offset_size(const Operand *o, OffsetSize *size)
{
    const ForceSpec *f = &o->force;
    switch (f->force) {
    case FORCE_NONE:
        *size = OFFSET_NONE;
        return true;
    case FORCE_DP:
    case FORCE_EXT:
        diag_error(&f->pos, "'%s' selects direct or extended addressing; it can't be used with "
                            "an indexed operand", f->spelling);
        return false;
    default:
        break;
    }
    if (!o->expr) {
        diag_error(&f->pos, "'%s' sets the size of an offset, but there is no offset",
                   f->spelling);
        return false;
    }
    if (f->force == FORCE_SHL || f->force == FORCE_B5) {
        if (o->mode != IDX_OFFSET) {
            diag_error(&f->pos, "there is no 5-bit PC-relative offset");
            return false;
        }
        if (o->indirect) {
            diag_error(&f->pos, "there is no 5-bit indirect offset");
            return false;
        }
        *size = OFFSET_5;
    } else {
        *size = f->force == FORCE_LT || f->force == FORCE_B8 ? OFFSET_8 : OFFSET_16;
    }
    return true;
}

/*
 * Indexed from W (6309): no offset or a 16-bit offset, and auto-increment
 * or decrement by 2. Each has its own postbyte.
 */
static bool indexed_w(Asm *a, const Opcode *op, Operand *o, OffsetSize size)
{
    uint8_t post;
    switch (o->mode) {
    case IDX_INC2:
        post = o->indirect ? 0xD0 : 0xCF;
        break;
    case IDX_DEC2:
        post = o->indirect ? 0xF0 : 0xEF;
        break;
    case IDX_INC1:
    case IDX_DEC1:
        diag_error(&o->pos, "W can only be auto-incremented or auto-decremented by 2 "
                            "(',W++' or ',--W')");
        return false;
    default:
        if (size == OFFSET_5 || size == OFFSET_8) {
            diag_error(&o->force.pos, "an offset from W is always 16 bits");
            return false;
        }
        if (o->expr && size == OFFSET_NONE) {
            /* A zero offset uses ,W. */
            AsmForm forms[] = { { op->mem[MEM_IDX], o->indirect ? 0x90 : 0x8F, OSIZE_NONE },
                                { op->mem[MEM_IDX], o->indirect ? 0xB0 : 0xAF, OSIZE_WORD } };
            emit_sizable(a, o, forms, 2);
            return true;
        }
        if (size == OFFSET_NONE)
            post = o->indirect ? 0x90 : 0x8F;
        else
            post = o->indirect ? 0xB0 : 0xAF;
        break;
    }
    emit_opcode(a, o, op->mem[MEM_IDX]);
    asm_emit_byte(a, post);
    if (o->expr && size == OFFSET_16) {
        asm_emit_operand(a, OSIZE_WORD, o->expr, &o->epos);
        o->expr = NULL;
    }
    return true;
}

static bool indexed(Asm *a, const Opcode *op, Operand *o)
{
    if (!check_indexed_opcode(op, o))
        return false;
    OffsetSize size;
    if (!forced_offset_size(o, &size))
        return false;
    if (o->reg == REG_W)
        return indexed_w(a, op, o, size);

    uint8_t rr = (uint8_t)((o->reg & 3) << 5);
    uint8_t ind = o->indirect ? 0x10 : 0;
    uint8_t post;
    OperandSize osize = OSIZE_WORD;
    switch (o->mode) {
    case IDX_INC1:
    case IDX_DEC1:
        if (o->indirect) {
            diag_error(&o->pos, "indirect auto-increment and auto-decrement must be by 2 "
                                "('[,R++]' or '[,--R]')");
            return false;
        }
        post = (uint8_t)(0x80 | rr | (o->mode == IDX_INC1 ? 0x00 : 0x02));
        break;
    case IDX_INC2:
        post = (uint8_t)(0x81 | rr | ind);
        break;
    case IDX_DEC2:
        post = (uint8_t)(0x83 | rr | ind);
        break;
    case IDX_ACC:
        post = (uint8_t)(0x80 | rr | ind | o->acc_bits);
        break;
    case IDX_OFFSET:
        if (o->expr && size == OFFSET_NONE) {
            /*
             * The smallest size that holds the offset. A zero offset uses
             * the no-offset form (,R), which is the same size as a 5-bit
             * offset and a cycle faster. There is no 5-bit indirect offset.
             */
            uint16_t opcode = op->mem[MEM_IDX];
            AsmForm forms[ASM_MAX_FORMS];
            int n = 0;
            forms[n++] = (AsmForm){ opcode, 0x84 | rr | ind, OSIZE_NONE };
            if (!o->indirect)
                forms[n++] = (AsmForm){ opcode, rr, OSIZE_OFFSET5 };
            forms[n++] = (AsmForm){ opcode, 0x88 | rr | ind, OSIZE_SBYTE };
            forms[n++] = (AsmForm){ opcode, 0x89 | rr | ind, OSIZE_WORD };
            emit_sizable(a, o, forms, n);
            return true;
        }
        switch (size) {
        case OFFSET_NONE: post = (uint8_t)(0x84 | rr | ind); break;
        case OFFSET_5: post = rr; osize = OSIZE_OFFSET5; break;
        case OFFSET_8: post = (uint8_t)(0x88 | rr | ind); osize = OSIZE_SBYTE; break;
        default: post = (uint8_t)(0x89 | rr | ind); break;
        }
        break;
    case IDX_PC:
    case IDX_PCR:
    default: {
        bool pcr = o->mode == IDX_PCR;
        if (size == OFFSET_NONE) {
            /* For PCR, the offset is from the end of the instruction. */
            AsmForm forms[] = {
                { op->mem[MEM_IDX], 0x8C | ind, pcr ? OSIZE_REL8 : OSIZE_SBYTE },
                { op->mem[MEM_IDX], 0x8D | ind, pcr ? OSIZE_REL16 : OSIZE_WORD },
            };
            emit_sizable(a, o, forms, 2);
            return true;
        }
        if (size == OFFSET_8) {
            post = (uint8_t)(0x8C | ind);
            osize = pcr ? OSIZE_REL8 : OSIZE_SBYTE;
        } else {
            post = (uint8_t)(0x8D | ind);
            osize = pcr ? OSIZE_REL16 : OSIZE_WORD;
        }
        break;
    }
    }

    emit_opcode(a, o, op->mem[MEM_IDX]);
    asm_emit_byte(a, post);
    if (o->expr && size != OFFSET_NONE) {
        asm_emit_operand(a, osize, o->expr, &o->epos);
        o->expr = NULL;
    }
    return true;
}

/* Parse and encode a direct, extended or indexed operand; frees o's trees. */
static bool address_operand(Asm *a, const Opcode *op, Operand *o)
{
    bool ok = parse_operand(a, o);
    if (ok) {
        if (o->indexed)
            ok = indexed(a, op, o);
        else if (o->indirect)
            ok = extended_indirect(a, op, o);
        else
            ok = direct_or_extended(a, op, o);
    }
    expr_free(o->expr);
    expr_free(o->imm);
    return ok;
}

static bool memory_operand(Asm *a, const Opcode *op)
{
    if (at_end_of_line(a)) {
        diag_error(&asm_cur(a)->pos, "'%s' needs an operand", op->name);
        return false;
    }
    if (cur_is(a, TOK_HASH))
        return immediate(a, op);

    Operand o = { 0 };
    return address_operand(a, op, &o);
}

/*
 * aim/oim/eim/tim #imm,address (6309): the immediate byte follows the
 * opcode, then the direct, indexed or extended address. The programming
 * reference separates the two with ';', which starts a comment in ca65
 * syntax, so ca69 uses ',' (as lwasm also allows).
 */
static bool immediate_and_memory(Asm *a, const Opcode *op)
{
    if (!cur_is(a, TOK_HASH)) {
        diag_error(&asm_cur(a)->pos, "'%s' needs an immediate value and an address "
                                     "('%s #value,address')", op->name, op->name);
        return false;
    }
    asm_advance(a);
    Operand o = { 0 };
    o.imm_pos = asm_cur(a)->pos;
    o.imm = asm_parse_expr(a);
    if (!o.imm)
        return false;
    if (!cur_is(a, TOK_COMMA)) {
        asm_expected(a, "','");
        expr_free(o.imm);
        return false;
    }
    asm_advance(a);
    return address_operand(a, op, &o);
}

/* ---- Branches ---- */

/* bra target / lbra target: the offset is from the end of the instruction. */
static bool branch(Asm *a, const Opcode *op)
{
    if (at_end_of_line(a)) {
        diag_error(&asm_cur(a)->pos, "'%s' needs a target address", op->name);
        return false;
    }
    ForceSpec force = parse_force(a);
    if (force.force != FORCE_NONE) {
        diag_error(&force.pos, "'%s' can't be used on a branch target; short and long branches "
                               "are separate instructions ('bra' and 'lbra')", force.spelling);
        return false;
    }
    SrcPos epos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    asm_emit_opcode(a, op->base);
    asm_emit_operand(a, op->kind == OPND_REL8 ? OSIZE_REL8 : OSIZE_REL16, e, &epos);
    return true;
}

/* ---- Register operands ---- */

typedef struct RegName {
    const char *name;
    uint8_t code;
    Cpu cpu; /* the first CPU that has it */
} RegName;

/* Look up the current token in a register table; NULL if it isn't one. */
static const RegName *find_register(Asm *a, const RegName *regs, size_t n)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_IDENT)
        return NULL;
    const char *name = strpool_str(&a->pool, t->str);
    for (size_t i = 0; i < n; i++) {
        if (ieq(name, regs[i].name))
            return &regs[i];
    }
    return NULL;
}

/* Push/pull postbyte bits. U and S share bit 6: the other stack's pointer. */
static const RegName stack_registers[] = {
    { "cc", 0x01, CPU_6809 }, { "a", 0x02, CPU_6809 }, { "b", 0x04, CPU_6809 },
    { "d", 0x06, CPU_6809 },  { "dp", 0x08, CPU_6809 }, { "x", 0x10, CPU_6809 },
    { "y", 0x20, CPU_6809 },  { "u", 0x40, CPU_6809 },  { "s", 0x40, CPU_6809 },
    { "pc", 0x80, CPU_6809 },
};

/*
 * pshs/puls/pshu/pulu: a list of registers, or an immediate postbyte
 * (`pshs #$16`). The U-stack instructions have bit 1 of the opcode set.
 */
static bool register_list(Asm *a, const Opcode *op)
{
    if (at_end_of_line(a)) {
        diag_error(&asm_cur(a)->pos, "'%s' needs a register list", op->name);
        return false;
    }
    if (cur_is(a, TOK_HASH)) {
        asm_advance(a);
        SrcPos epos = asm_cur(a)->pos;
        Expr *e = asm_parse_expr(a);
        if (!e)
            return false;
        asm_emit_opcode(a, op->base);
        asm_emit_operand(a, OSIZE_BYTE, e, &epos);
        return true;
    }

    const char *own_stack = (op->base & 0x02) ? "u" : "s";
    uint8_t mask = 0;
    for (;;) {
        const RegName *r =
            find_register(a, stack_registers, sizeof stack_registers / sizeof stack_registers[0]);
        if (!r) {
            asm_expected(a, "register (CC, A, B, D, DP, X, Y, U, S or PC)");
            return false;
        }
        const Token *t = asm_cur(a);
        if (ieq(r->name, own_stack)) {
            diag_error(&t->pos, "'%s' can't push or pull %c, its own stack pointer", op->name,
                       own_stack[0] - 'a' + 'A');
            return false;
        }
        if (mask & r->code)
            diag_warning(&t->pos, "'%s' is already in the register list",
                         strpool_str(&a->pool, t->str));
        mask |= r->code;
        asm_advance(a);
        if (!cur_is(a, TOK_COMMA))
            break;
        asm_advance(a);
    }
    asm_emit_opcode(a, op->base);
    asm_emit_byte(a, mask);
    return true;
}

/*
 * Inter-register postbyte codes (MC6809 datasheet; the 6309 additions from
 * the programming reference). The 6309's zero register, written `0`, is
 * code $C (code $D also means zero).
 */
#define ZERO_REGISTER 0xC

static const RegName pair_registers[] = {
    { "d", 0x0, CPU_6809 },  { "x", 0x1, CPU_6809 },  { "y", 0x2, CPU_6809 },
    { "u", 0x3, CPU_6809 },  { "s", 0x4, CPU_6809 },  { "pc", 0x5, CPU_6809 },
    { "w", 0x6, CPU_6309 },  { "v", 0x7, CPU_6309 },  { "a", 0x8, CPU_6809 },
    { "b", 0x9, CPU_6809 },  { "cc", 0xA, CPU_6809 }, { "dp", 0xB, CPU_6809 },
    { "e", 0xE, CPU_6309 },  { "f", 0xF, CPU_6309 },
};

static bool pair_register(Asm *a, uint8_t *code)
{
    const Token *t = asm_cur(a);
    if (t->kind == TOK_INT && t->value == 0) {
        if (a->opt.cpu < CPU_6309) {
            diag_error(&t->pos, "the zero register ('0') is a 6309 register");
            return false;
        }
        *code = ZERO_REGISTER;
        asm_advance(a);
        return true;
    }
    const RegName *r =
        find_register(a, pair_registers, sizeof pair_registers / sizeof pair_registers[0]);
    if (!r) {
        asm_expected(a, a->opt.cpu == CPU_6309
                            ? "register (A, B, D, E, F, W, CC, DP, X, Y, U, S, V, PC or 0)"
                            : "register (A, B, D, CC, DP, X, Y, U, S or PC)");
        return false;
    }
    if (r->cpu > a->opt.cpu) {
        diag_error(&t->pos, "'%s' is a 6309 register", strpool_str(&a->pool, t->str));
        return false;
    }
    *code = r->code;
    asm_advance(a);
    return true;
}

/*
 * tfr/exg r0,r1 and the 6309's inter-register operations (addr r0,r1 ...):
 * postbyte with r0 in the high nibble and r1 in the low. Registers of
 * different sizes are allowed; the programming reference documents what
 * each CPU does with them.
 */
static bool register_pair(Asm *a, const Opcode *op)
{
    if (at_end_of_line(a)) {
        diag_error(&asm_cur(a)->pos, "'%s' needs two registers", op->name);
        return false;
    }
    uint8_t r0, r1;
    if (!pair_register(a, &r0))
        return false;
    if (!cur_is(a, TOK_COMMA)) {
        asm_expected(a, "','");
        return false;
    }
    asm_advance(a);
    if (!pair_register(a, &r1))
        return false;
    asm_emit_opcode(a, op->base);
    asm_emit_byte(a, (uint8_t)(r0 << 4 | r1));
    return true;
}

/* ---- 6309 bit operations and tfm ---- */

static bool expect_comma(Asm *a)
{
    if (!cur_is(a, TOK_COMMA)) {
        asm_expected(a, "','");
        return false;
    }
    asm_advance(a);
    return true;
}

/* A bit number, 0 to 7, whose value must be known when it is read. */
static bool bit_number(Asm *a, uint8_t *bit)
{
    SrcPos pos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    int32_t v;
    EvalStatus st = asm_eval(a, e, &v);
    expr_free(e);
    if (st != EVAL_OK || v < 0 || v > 7) {
        diag_error(&pos, "a bit number must be a constant from 0 to 7");
        return false;
    }
    *bit = (uint8_t)v;
    return true;
}

/* Bit-manipulation postbyte register codes (programming reference). */
static const RegName bit_registers[] = {
    { "cc", 0, CPU_6309 }, { "a", 1, CPU_6309 }, { "b", 2, CPU_6309 },
};

/*
 * band/biand/bor/bior/beor/bieor/ldbt/stbt r,sBit,dBit,addr (6309).
 * Postbyte: register in bits 7-6, source bit in 5-3, destination bit in
 * 2-0. The address is always direct; unless the size is forced, it must
 * be in the assumed direct page.
 */
static bool bit_operation(Asm *a, const Opcode *op)
{
    if (at_end_of_line(a)) {
        diag_error(&asm_cur(a)->pos, "'%s' needs a register, two bit numbers and an address",
                   op->name);
        return false;
    }
    const RegName *r =
        find_register(a, bit_registers, sizeof bit_registers / sizeof bit_registers[0]);
    if (!r) {
        asm_expected(a, "register (CC, A or B)");
        return false;
    }
    asm_advance(a);
    uint8_t sbit, dbit;
    if (!expect_comma(a) || !bit_number(a, &sbit) || !expect_comma(a) ||
        !bit_number(a, &dbit) || !expect_comma(a))
        return false;

    ForceSpec force = parse_force(a);
    OperandSize size = OSIZE_DIRECT_PAGE;
    switch (force.force) {
    case FORCE_NONE:
        break;
    case FORCE_LT:
    case FORCE_DP:
        size = OSIZE_DIRECT;
        break;
    default:
        diag_error(&force.pos, "'%s' only has direct addressing", op->name);
        return false;
    }
    SrcPos epos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    asm_emit_opcode(a, op->base);
    asm_emit_byte(a, (uint8_t)(r->code << 6 | sbit << 3 | dbit));
    asm_emit_operand(a, size, e, &epos);
    return true;
}

/* tfm's registers, with their inter-register codes. */
static const RegName tfm_registers[] = {
    { "d", 0x0, CPU_6309 }, { "x", 0x1, CPU_6309 }, { "y", 0x2, CPU_6309 },
    { "u", 0x3, CPU_6309 }, { "s", 0x4, CPU_6309 },
};

/* One tfm register and its '+' or '-' (0 if none). */
static bool tfm_register(Asm *a, uint8_t *code, char *step)
{
    const RegName *r =
        find_register(a, tfm_registers, sizeof tfm_registers / sizeof tfm_registers[0]);
    if (!r) {
        asm_expected(a, "register (D, X, Y, U or S)");
        return false;
    }
    *code = r->code;
    asm_advance(a);
    *step = 0;
    if (cur_is(a, TOK_PLUS) || cur_is(a, TOK_MINUS)) {
        *step = cur_is(a, TOK_PLUS) ? '+' : '-';
        asm_advance(a);
    }
    return true;
}

/*
 * tfm r0+,r1+ / r0-,r1- / r0+,r1 / r0,r1+ (6309): four opcodes in that
 * order from op->base, and a postbyte with the registers' codes.
 */
static bool transfer_memory(Asm *a, const Opcode *op)
{
    if (at_end_of_line(a)) {
        diag_error(&asm_cur(a)->pos, "'%s' needs two registers", op->name);
        return false;
    }
    SrcPos pos = asm_cur(a)->pos;
    uint8_t r0, r1;
    char s0, s1;
    if (!tfm_register(a, &r0, &s0) || !expect_comma(a) || !tfm_register(a, &r1, &s1))
        return false;
    int form;
    if (s0 == '+' && s1 == '+')
        form = 0;
    else if (s0 == '-' && s1 == '-')
        form = 1;
    else if (s0 == '+' && s1 == 0)
        form = 2;
    else if (s0 == 0 && s1 == '+')
        form = 3;
    else {
        diag_error(&pos, "tfm's forms are r0+,r1+  r0-,r1-  r0+,r1  and r0,r1+");
        return false;
    }
    asm_emit_opcode(a, (uint16_t)(op->base + form));
    asm_emit_byte(a, (uint8_t)(r0 << 4 | r1));
    return true;
}

bool insn_assemble(Asm *a, const Opcode *op)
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
        return branch(a, op);
    case OPND_REG_PAIR:
        return register_pair(a, op);
    case OPND_REG_LIST:
        return register_list(a, op);
    case OPND_IMM_MEMORY:
        if (at_end_of_line(a)) {
            diag_error(&asm_cur(a)->pos, "'%s' needs an operand", op->name);
            return false;
        }
        return immediate_and_memory(a, op);
    case OPND_BIT:
        return bit_operation(a, op);
    case OPND_TFM:
        return transfer_memory(a, op);
    }
    return false;
}
