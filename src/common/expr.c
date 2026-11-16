#include "common/expr.h"

#include <stdlib.h>
#include <string.h>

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

Expr *expr_segment(SrcPos pos, uint32_t seg)
{
    Expr *e = new_node(EXPR_SEGMENT, pos);
    e->sym = seg;
    return e;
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

Expr *expr_copy(const Expr *e)
{
    if (!e)
        return NULL;
    Expr *c = xmalloc(sizeof *c);
    *c = *e;
    c->left = expr_copy(e->left);
    c->right = expr_copy(e->right);
    return c;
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

/* Combine two statuses: error, then unknown, then link time, then ok. */
static EvalStatus worst(EvalStatus a, EvalStatus b)
{
    return a > b ? a : b;
}

ExprValue expr_value_const(int32_t value)
{
    ExprValue v;
    memset(&v, 0, sizeof v);
    v.value = value;
    return v;
}

ExprValue expr_value_base(uint32_t base, int32_t offset)
{
    ExprValue v = expr_value_const(offset);
    v.nterms = 1;
    v.terms[0].base = base;
    v.terms[0].coef = 1;
    return v;
}

/* Multiply every term by `k`; terms that become 0 are dropped. */
static void scale_terms(ExprValue *v, int32_t k)
{
    int n = 0;
    for (int i = 0; i < v->nterms; i++) {
        int32_t c = expr_wrap((uint32_t)v->terms[i].coef * (uint32_t)k);
        if (c != 0) {
            v->terms[n].base = v->terms[i].base;
            v->terms[n++].coef = c;
        }
    }
    v->nterms = n;
}

/* Add `sign` (1 or -1) times b's terms to a's; false if there are too many. */
static bool add_terms(ExprValue *a, const ExprValue *b, int32_t sign)
{
    for (int i = 0; i < b->nterms; i++) {
        uint32_t c = (uint32_t)b->terms[i].coef * (uint32_t)sign;
        int j = 0;
        while (j < a->nterms && a->terms[j].base != b->terms[i].base)
            j++;
        if (j == a->nterms) {
            if (a->nterms == EXPR_MAX_TERMS)
                return false;
            a->terms[a->nterms].base = b->terms[i].base;
            a->terms[a->nterms++].coef = 0;
        }
        a->terms[j].coef = expr_wrap((uint32_t)a->terms[j].coef + c);
    }
    scale_terms(a, 1); /* drop the terms that cancelled */
    return true;
}

/* Division or modulo by a constant 0, whatever the other operand is. */
static bool divides_by_zero(const Expr *e, const ExprValue *b, bool report)
{
    if ((e->op != OP_DIV && e->op != OP_MOD) || b->nterms != 0 || b->value != 0)
        return false;
    if (report)
        diag_error(&e->pos, "%s by zero", e->op == OP_DIV ? "division" : "modulo");
    return true;
}

/*
 * Apply a binary operator to two values, at least one of which has terms.
 * Returns EVAL_LINK unless the result is a linear form.
 */
static EvalStatus combine_linear(const Expr *e, ExprValue *a, const ExprValue *b,
                                 ExprValue *out)
{
    switch (e->op) {
    case OP_ADD:
    case OP_SUB:
        if (!add_terms(a, b, e->op == OP_ADD ? 1 : -1))
            return EVAL_LINK;
        a->value = expr_wrap(e->op == OP_ADD ? (uint32_t)a->value + (uint32_t)b->value
                                             : (uint32_t)a->value - (uint32_t)b->value);
        *out = *a;
        return EVAL_OK;
    case OP_MUL: {
        const ExprValue *k = a->nterms == 0 ? a : b->nterms == 0 ? b : NULL;
        if (!k)
            return EVAL_LINK;
        *out = k == a ? *b : *a;
        out->value = expr_wrap((uint32_t)out->value * (uint32_t)k->value);
        scale_terms(out, k->value);
        return EVAL_OK;
    }
    default:
        return EVAL_LINK;
    }
}

EvalStatus expr_eval_value(const Expr *e, const ExprEnv *env, bool report, ExprValue *value)
{
    switch (e->kind) {
    case EXPR_CONST:
        *value = expr_value_const(e->value);
        return EVAL_OK;
    case EXPR_SYMBOL:
        if (env && env->symbol_value)
            return env->symbol_value(env->ctx, e->sym, value);
        return EVAL_UNKNOWN;
    case EXPR_SEGMENT:
        if (env && env->segment_value)
            return env->segment_value(env->ctx, e->sym, value);
        return EVAL_UNKNOWN;
    case EXPR_PC: {
        int32_t pc;
        if (env && env->pc_value && env->pc_value(env->ctx, &pc)) {
            *value = expr_value_const(pc);
            return EVAL_OK;
        }
        return EVAL_UNKNOWN;
    }
    case EXPR_UNARY: {
        ExprValue a;
        EvalStatus s = expr_eval_value(e->left, env, report, &a);
        if (s != EVAL_OK)
            return s;
        if (a.nterms == 0) {
            *value = expr_value_const(0);
            return apply_unary(e, a.value, &value->value);
        }
        if (e->op != OP_NEG)
            return EVAL_LINK;
        *value = a;
        value->value = expr_wrap(0u - (uint32_t)a.value);
        scale_terms(value, -1);
        return EVAL_OK;
    }
    case EXPR_BINARY: {
        ExprValue a, b;
        /* Evaluate both sides so every error is reported. */
        EvalStatus sa = expr_eval_value(e->left, env, report, &a);
        EvalStatus sb = expr_eval_value(e->right, env, report, &b);
        EvalStatus s = worst(sa, sb);
        if (s == EVAL_OK && a.nterms == 0 && b.nterms == 0) {
            *value = expr_value_const(0);
            return apply_binary(e, a.value, b.value, report, &value->value);
        }
        if ((s == EVAL_OK || s == EVAL_LINK) && sb == EVAL_OK && divides_by_zero(e, &b, report))
            return EVAL_ERROR;
        return s == EVAL_OK ? combine_linear(e, &a, &b, value) : s;
    }
    }
    return EVAL_ERROR;
}

EvalStatus expr_eval(const Expr *e, const ExprEnv *env, bool report, int32_t *value)
{
    ExprValue v;
    EvalStatus s = expr_eval_value(e, env, report, &v);
    if (s == EVAL_OK && v.nterms > 0)
        return EVAL_LINK;
    if (s == EVAL_OK)
        *value = v.value;
    return s;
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

void expr_print(StrBuf *out, const Expr *e, ExprLeafName name, void *ctx)
{
    switch (e->kind) {
    case EXPR_CONST:
        sb_printf(out, "%ld", (long)e->value);
        break;
    case EXPR_SYMBOL:
    case EXPR_SEGMENT: {
        const char *s = name ? name(ctx, e) : NULL;
        if (s)
            sb_append(out, s);
        else
            sb_printf(out, "%s#%lu", e->kind == EXPR_SYMBOL ? "sym" : "seg",
                      (unsigned long)e->sym);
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
