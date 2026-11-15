#include "ca69/expr.h"

#include <stdlib.h>

#include "common/diag.h"
#include "common/mem.h"

static Expr *new_node(ExprKind kind, SrcPos pos)
{
    Expr *e = xcalloc(1, sizeof *e);
    e->kind = kind;
    e->pos = pos;
    return e;
}

Expr *expr_const(SrcPos pos, int32_t value)
{
    Expr *e = new_node(EXPR_CONST, pos);
    e->value = value;
    return e;
}

Expr *expr_symbol(SrcPos pos, uint32_t sym)
{
    Expr *e = new_node(EXPR_SYMBOL, pos);
    e->sym = sym;
    return e;
}

Expr *expr_pc(SrcPos pos)
{
    return new_node(EXPR_PC, pos);
}

Expr *expr_unary(SrcPos pos, ExprOp op, Expr *operand)
{
    Expr *e = new_node(EXPR_UNARY, pos);
    e->op = op;
    e->left = operand;
    return e;
}

Expr *expr_binary(SrcPos pos, ExprOp op, Expr *left, Expr *right)
{
    Expr *e = new_node(EXPR_BINARY, pos);
    e->op = op;
    e->left = left;
    e->right = right;
    return e;
}

void expr_free(Expr *e)
{
    if (!e)
        return;
    expr_free(e->left);
    expr_free(e->right);
    free(e);
}

/*
 * 32-bit arithmetic with wraparound. Values are converted to uint32_t for
 * the operation (where unsigned overflow is defined) and back.
 */
int32_t expr_wrap(uint32_t u)
{
    return u <= INT32_MAX ? (int32_t)u : (int32_t)(u - 0x80000000u) - INT32_MAX - 1;
}

static int32_t shift_left(int32_t a, int32_t n);

static int32_t shift_right(int32_t a, int32_t n)
{
    if (n < 0)
        return n == INT32_MIN ? 0 : shift_left(a, -n);
    if (n >= 32)
        return a < 0 ? -1 : 0;
    /* Arithmetic shift, written to avoid implementation-defined behavior. */
    if (a >= 0)
        return a >> n;
    return expr_wrap(~(~(uint32_t)a >> n));
}

static int32_t shift_left(int32_t a, int32_t n)
{
    if (n < 0)
        return n == INT32_MIN ? (a < 0 ? -1 : 0) : shift_right(a, -n);
    if (n >= 32)
        return 0;
    return expr_wrap((uint32_t)a << n);
}

static EvalStatus apply_unary(const Expr *e, int32_t a, int32_t *out)
{
    uint32_t u = (uint32_t)a;
    switch (e->op) {
    case OP_NEG: *out = expr_wrap(0u - u); break;
    case OP_BITNOT: *out = expr_wrap(~u); break;
    case OP_NOT: *out = a == 0; break;
    case OP_LOBYTE: *out = (int32_t)(u & 0xFF); break;
    case OP_HIBYTE: *out = (int32_t)((u >> 8) & 0xFF); break;
    case OP_BANKBYTE: *out = (int32_t)((u >> 16) & 0xFF); break;
    case OP_LOWORD: *out = (int32_t)(u & 0xFFFF); break;
    case OP_HIWORD: *out = (int32_t)((u >> 16) & 0xFFFF); break;
    default: return EVAL_ERROR;
    }
    return EVAL_OK;
}

static EvalStatus apply_binary(const Expr *e, int32_t a, int32_t b, bool report, int32_t *out)
{
    uint32_t ua = (uint32_t)a, ub = (uint32_t)b;
    switch (e->op) {
    case OP_MUL: *out = expr_wrap(ua * ub); break;
    case OP_DIV:
    case OP_MOD:
        if (b == 0) {
            if (report)
                diag_error(&e->pos, "%s by zero", e->op == OP_DIV ? "division" : "modulo");
            return EVAL_ERROR;
        }
        if (a == INT32_MIN && b == -1) /* the one case that overflows */
            *out = e->op == OP_DIV ? INT32_MIN : 0;
        else
            *out = e->op == OP_DIV ? a / b : a % b;
        break;
    case OP_BITAND: *out = expr_wrap(ua & ub); break;
    case OP_BITXOR: *out = expr_wrap(ua ^ ub); break;
    case OP_BITOR: *out = expr_wrap(ua | ub); break;
    case OP_SHL: *out = shift_left(a, b); break;
    case OP_SHR: *out = shift_right(a, b); break;
    case OP_ADD: *out = expr_wrap(ua + ub); break;
    case OP_SUB: *out = expr_wrap(ua - ub); break;
    case OP_EQ: *out = a == b; break;
    case OP_NE: *out = a != b; break;
    case OP_LT: *out = a < b; break;
    case OP_GT: *out = a > b; break;
    case OP_LE: *out = a <= b; break;
    case OP_GE: *out = a >= b; break;
    case OP_AND: *out = a != 0 && b != 0; break;
    case OP_XOR: *out = (a != 0) != (b != 0); break;
    case OP_OR: *out = a != 0 || b != 0; break;
    case OP_MIN: *out = a < b ? a : b; break;
    case OP_MAX: *out = a > b ? a : b; break;
    default: return EVAL_ERROR;
    }
    return EVAL_OK;
}

/* Combine two statuses: an error wins over unknown, which wins over ok. */
static EvalStatus worst(EvalStatus a, EvalStatus b)
{
    return a > b ? a : b;
}

EvalStatus expr_eval(const Expr *e, const ExprEnv *env, bool report, int32_t *value)
{
    switch (e->kind) {
    case EXPR_CONST:
        *value = e->value;
        return EVAL_OK;
    case EXPR_SYMBOL:
        if (env && env->symbol_value && env->symbol_value(env->ctx, e->sym, value))
            return EVAL_OK;
        return EVAL_UNKNOWN;
    case EXPR_PC:
        if (env && env->pc_value && env->pc_value(env->ctx, value))
            return EVAL_OK;
        return EVAL_UNKNOWN;
    case EXPR_UNARY: {
        int32_t a;
        EvalStatus s = expr_eval(e->left, env, report, &a);
        return s == EVAL_OK ? apply_unary(e, a, value) : s;
    }
    case EXPR_BINARY: {
        int32_t a, b;
        /* Evaluate both sides so every error is reported. */
        EvalStatus s = worst(expr_eval(e->left, env, report, &a),
                             expr_eval(e->right, env, report, &b));
        return s == EVAL_OK ? apply_binary(e, a, b, report, value) : s;
    }
    }
    return EVAL_ERROR;
}

static const char *const op_names[OP_COUNT] = {
    [OP_NEG] = "neg",          [OP_BITNOT] = "~",        [OP_NOT] = "!",
    [OP_LOBYTE] = ".lobyte",   [OP_HIBYTE] = ".hibyte",  [OP_BANKBYTE] = ".bankbyte",
    [OP_LOWORD] = ".loword",   [OP_HIWORD] = ".hiword",  [OP_MUL] = "*",
    [OP_DIV] = "/",            [OP_MOD] = ".mod",        [OP_BITAND] = "&",
    [OP_BITXOR] = "^",         [OP_SHL] = "<<",          [OP_SHR] = ">>",
    [OP_ADD] = "+",            [OP_SUB] = "-",           [OP_BITOR] = "|",
    [OP_EQ] = "=",             [OP_NE] = "<>",           [OP_LT] = "<",
    [OP_GT] = ">",             [OP_LE] = "<=",           [OP_GE] = ">=",
    [OP_AND] = "&&",           [OP_XOR] = ".xor",        [OP_OR] = "||",
    [OP_MIN] = ".min",         [OP_MAX] = ".max",
};

const char *expr_op_name(ExprOp op)
{
    return (unsigned)op < OP_COUNT && op_names[op] ? op_names[op] : "?";
}

void expr_print(StrBuf *out, const Expr *e, ExprSymbolName name, void *ctx)
{
    switch (e->kind) {
    case EXPR_CONST:
        sb_printf(out, "%ld", (long)e->value);
        break;
    case EXPR_SYMBOL: {
        const char *s = name ? name(ctx, e->sym) : NULL;
        if (s)
            sb_append(out, s);
        else
            sb_printf(out, "sym#%lu", (unsigned long)e->sym);
        break;
    }
    case EXPR_PC:
        sb_appendc(out, '*');
        break;
    case EXPR_UNARY:
        sb_printf(out, "(%s ", expr_op_name(e->op));
        expr_print(out, e->left, name, ctx);
        sb_appendc(out, ')');
        break;
    case EXPR_BINARY:
        sb_printf(out, "(%s ", expr_op_name(e->op));
        expr_print(out, e->left, name, ctx);
        sb_appendc(out, ' ');
        expr_print(out, e->right, name, ctx);
        sb_appendc(out, ')');
        break;
    }
}
