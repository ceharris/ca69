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
 * for their values. A value may depend on addresses that are known only
 * when the program is linked; see ExprValue.
 */

#include <stdbool.h>
#include <stdint.h>

#include "common/srcpos.h"
#include "common/strbuf.h"

typedef enum ExprKind {
    EXPR_CONST,  /* value */
    EXPR_SYMBOL, /* sym */
    EXPR_PC,     /* the program counter, '*' */
    EXPR_SEGMENT, /* sym: the address of a segment, numbered by the
                     environment (in object files: the object's own) */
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
    uint32_t sym;   /* EXPR_SYMBOL, EXPR_SEGMENT */
    struct Expr *left;
    struct Expr *right;
} Expr;

Expr *expr_const(SrcPos pos, int32_t value);
Expr *expr_symbol(SrcPos pos, uint32_t sym);
Expr *expr_pc(SrcPos pos);
Expr *expr_segment(SrcPos pos, uint32_t seg);

/* A copy of a tree; NULL for NULL. */
Expr *expr_copy(const Expr *e);
Expr *expr_unary(SrcPos pos, ExprOp op, Expr *operand);
Expr *expr_binary(SrcPos pos, ExprOp op, Expr *left, Expr *right);

/* Reinterpret 32 bits as a signed value (two's complement). */
int32_t expr_wrap(uint32_t bits);

/* Free a tree; NULL is allowed. */
void expr_free(Expr *e);

typedef enum EvalStatus {
    EVAL_OK,      /* *value is set */
    EVAL_LINK,    /* known only when the program is linked (see ExprValue) */
    EVAL_UNKNOWN, /* depends on something not known yet */
    EVAL_ERROR    /* e.g. division by zero */
} EvalStatus;

/*
 * A value as a linear form: a constant plus a sum of terms, each a
 * coefficient times a *base*, a value known only when the program is
 * linked (such as the address where a segment is placed, or an imported
 * symbol). Bases are handles chosen by the environment. With no terms,
 * the value is a constant.
 *
 * Adding and subtracting values combines their terms, so the difference
 * of two addresses in the same segment is a constant. Multiplying by a
 * constant and negating scale them. Any other operation on a value with
 * terms gives EVAL_LINK: it can only be evaluated by the linker, from
 * the expression tree.
 */
#define EXPR_MAX_TERMS 4

typedef struct ExprTerm {
    uint32_t base;
    int32_t coef; /* never 0 */
} ExprTerm;

typedef struct ExprValue {
    int32_t value; /* the constant part */
    int nterms;
    ExprTerm terms[EXPR_MAX_TERMS];
} ExprValue;

/* A constant, and a base plus a constant offset. */
ExprValue expr_value_const(int32_t value);
ExprValue expr_value_base(uint32_t base, int32_t offset);

/* Supplies the values of symbols and the program counter during evaluation. */
typedef struct ExprEnv {
    /*
     * The value of a symbol: EVAL_OK with *value set (a constant or a
     * linear form), EVAL_LINK if it is known only at link time and isn't
     * a linear form, or EVAL_UNKNOWN.
     */
    EvalStatus (*symbol_value)(void *ctx, uint32_t sym, ExprValue *value);
    /* Return true and set *value if the program counter is known. */
    bool (*pc_value)(void *ctx, int32_t *value);
    /* The address of a segment, as for symbol_value; may be NULL. */
    EvalStatus (*segment_value)(void *ctx, uint32_t seg, ExprValue *value);
    void *ctx;
} ExprEnv;

/*
 * Evaluate an expression to a linear form. env may be NULL, in which case
 * every symbol and the program counter are unknown. When `report` is
 * true, errors are reported through diag at the offending operator.
 *
 * Statuses combine as the worst of an expression's parts: an error, then
 * unknown, then link time. An error that doesn't depend on link-time
 * values (division by a constant zero) is found even when the other
 * operand is known only at link time.
 */
EvalStatus expr_eval_value(const Expr *e, const ExprEnv *env, bool report, ExprValue *value);

/*
 * Evaluate an expression to a constant: as expr_eval_value, but a value
 * with terms gives EVAL_LINK.
 */
EvalStatus expr_eval(const Expr *e, const ExprEnv *env, bool report, int32_t *value);

/*
 * Optional naming of leaves for expr_print: the text for an EXPR_SYMBOL or
 * EXPR_SEGMENT leaf, or NULL for the default.
 */
typedef const char *(*ExprLeafName)(void *ctx, const Expr *leaf);

/*
 * Append a fully parenthesized prefix form, e.g. "(+ 1 (* 2 foo))".
 * Symbols and segments print via `name` when given, otherwise as "sym#N"
 * and "seg#N".
 */
void expr_print(StrBuf *out, const Expr *e, ExprLeafName name, void *ctx);

/* The spelling of an operator, e.g. "+", ".lobyte", "neg". */
const char *expr_op_name(ExprOp op);

#endif
