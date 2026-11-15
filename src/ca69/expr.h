#ifndef CA69_EXPR_H
#define CA69_EXPR_H

/*
 * Expression trees and their evaluation.
 *
 * Values are 32-bit signed integers. All arithmetic wraps modulo 2^32, so
 * results are the same on every platform. Comparisons and boolean operators
 * yield 1 (true) or 0 (false).
 *
 * Symbols are referred to by an opaque handle assigned by whoever owns the
 * symbol table (see ExprParser.ref_symbol); evaluation asks the environment
 * for their values.
 */

#include <stdbool.h>
#include <stdint.h>

#include "common/srcpos.h"
#include "common/strbuf.h"

typedef enum ExprKind {
    EXPR_CONST,  /* value */
    EXPR_SYMBOL, /* sym */
    EXPR_PC,     /* the program counter, '*' */
    EXPR_UNARY,  /* op left */
    EXPR_BINARY  /* left op right */
} ExprKind;

typedef enum ExprOp {
    /* unary */
    OP_NEG,      /* -x */
    OP_BITNOT,   /* ~x .bitnot */
    OP_NOT,      /* !x .not */
    OP_LOBYTE,   /* .lobyte(x), or <x in byte mode */
    OP_HIBYTE,   /* .hibyte(x), or >x in byte mode */
    OP_BANKBYTE, /* .bankbyte(x), ^x */
    OP_LOWORD,   /* .loword(x) */
    OP_HIWORD,   /* .hiword(x) */
    /* binary */
    OP_MUL,
    OP_DIV,
    OP_MOD,
    OP_BITAND,
    OP_BITXOR,
    OP_SHL,
    OP_SHR,
    OP_ADD,
    OP_SUB,
    OP_BITOR,
    OP_EQ,
    OP_NE,
    OP_LT,
    OP_GT,
    OP_LE,
    OP_GE,
    OP_AND, /* && .and */
    OP_XOR, /* .xor (boolean) */
    OP_OR,  /* || .or */
    OP_MIN, /* .min(a, b) */
    OP_MAX, /* .max(a, b) */
    OP_COUNT
} ExprOp;

typedef struct Expr {
    ExprKind kind;
    ExprOp op;      /* EXPR_UNARY, EXPR_BINARY */
    SrcPos pos;     /* for operators, the position of the operator */
    int32_t value;  /* EXPR_CONST */
    uint32_t sym;   /* EXPR_SYMBOL */
    struct Expr *left;
    struct Expr *right;
} Expr;

Expr *expr_const(SrcPos pos, int32_t value);
Expr *expr_symbol(SrcPos pos, uint32_t sym);
Expr *expr_pc(SrcPos pos);
Expr *expr_unary(SrcPos pos, ExprOp op, Expr *operand);
Expr *expr_binary(SrcPos pos, ExprOp op, Expr *left, Expr *right);

/* Reinterpret 32 bits as a signed value (two's complement). */
int32_t expr_wrap(uint32_t bits);

/* Free a tree; NULL is allowed. */
void expr_free(Expr *e);

/* Supplies the values of symbols and the program counter during evaluation. */
typedef struct ExprEnv {
    /* Return true and set *value if the symbol's value is known. */
    bool (*symbol_value)(void *ctx, uint32_t sym, int32_t *value);
    /* Return true and set *value if the program counter is known. */
    bool (*pc_value)(void *ctx, int32_t *value);
    void *ctx;
} ExprEnv;

typedef enum EvalStatus {
    EVAL_OK,      /* *value is set */
    EVAL_UNKNOWN, /* depends on something not known yet */
    EVAL_ERROR    /* e.g. division by zero */
} EvalStatus;

/*
 * Evaluate an expression. env may be NULL, in which case every symbol and
 * the program counter are unknown. When `report` is true, errors are
 * reported through diag at the offending operator.
 */
EvalStatus expr_eval(const Expr *e, const ExprEnv *env, bool report, int32_t *value);

/* Optional symbol naming for expr_print. */
typedef const char *(*ExprSymbolName)(void *ctx, uint32_t sym);

/*
 * Append a fully parenthesized prefix form, e.g. "(+ 1 (* 2 foo))".
 * Symbols print via `name` when given, otherwise as "sym#N".
 */
void expr_print(StrBuf *out, const Expr *e, ExprSymbolName name, void *ctx);

/* The spelling of an operator, e.g. "+", ".lobyte", "neg". */
const char *expr_op_name(ExprOp op);

#endif
