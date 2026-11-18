#ifndef CA69_EXPRPARSE_H
#define CA69_EXPRPARSE_H

/*
 * Expression parser, following ca65's grammar and operator precedence
 * (lowest to highest):
 *
 *   1. ! .not                        (prefix)
 *   2. || .or
 *   3. && .and .xor
 *   4. = <> < > <= >=
 *   5. + - | .bitor
 *   6. * / .mod & .bitand ^ .bitxor << .shl >> .shr
 *   7. unary + - ~ .bitnot ^  (and < > in byte mode)
 *
 * Binary operators are left-associative. As in ca65, `!` applies to a whole
 * expression, so `a && !b` must be written `a && (!b)`.
 *
 * Primaries: integers, character constants, symbols (`name`, `a::b`,
 * `::name`, `@local`, unnamed references `:+` / `:--`), `*` (the program
 * counter), parenthesized expressions, and the functions .lobyte, .hibyte,
 * .bankbyte, .loword, .hiword, .min, .max, .strlen and .sizeof, and
 * .defined (.def), .referenced (.ref), .const, .blank, .definedmacro,
 * .ismnemonic (.ismnem), .match, .xmatch, .tcount, .strat and .addrsize,
 * which are decided when they are read (a constant). `.time` is the time
 * (in seconds since 1970) and `.version` ca69's version (major * $100 +
 * minor), as in ca65.
 *
 * Unary `<` and `>`: in byte mode (`.feature lt_gt_bytes`) they are ca65's
 * low-byte and high-byte operators. Otherwise they force operand sizes,
 * which the instruction operand parser handles before calling this parser,
 * so here they are errors.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/expr.h"
#include "ca69/tokreader.h"
#include "common/strpool.h"

#define SYMREF_MAX_PARTS 16

/* How a symbol was written in the source. */
typedef struct SymRefSyntax {
    enum {
        SYMREF_NAME,        /* name, scope::name, ::name */
        SYMREF_CHEAP_LOCAL, /* @name */
        SYMREF_UNNAMED      /* :+ :++ :- ... */
    } kind;
    bool rooted;  /* SYMREF_NAME written with a leading '::' */
    size_t nparts; /* SYMREF_NAME: scope names then the symbol name;
                      SYMREF_CHEAP_LOCAL: one part, including the '@' */
    StrId parts[SYMREF_MAX_PARTS];
    int unnamed;  /* SYMREF_UNNAMED: +1 for :+, -2 for :--, ... */
} SymRefSyntax;

typedef struct ExprParser {
    TokenReader *in;
    StrPool *pool;
    bool lt_gt_bytes; /* unary < and > mean low byte / high byte */

    /*
     * Turn a symbol reference into a handle stored in the tree. Returns 0
     * if the reference is invalid; the callback reports why.
     */
    uint32_t (*ref_symbol)(void *ctx, const SymRefSyntax *ref, const SrcPos *pos);
    void *ctx;

    /*
     * .defined(name): whether `name` (SYMREF_NAME or SYMREF_CHEAP_LOCAL),
     * written at `pos`, is defined at this point; no reference to it is
     * made. NULL if symbols can't be used.
     */
    bool (*is_defined)(void *ctx, const SymRefSyntax *ref, const SrcPos *pos);
    /*
     * .sizeof(name): a symbol whose value is the size of `name`, written
     * at `pos`; 0 if it has none, after the callback reports why. NULL if
     * symbols can't be used.
     */
    uint32_t (*size_of)(void *ctx, const SymRefSyntax *ref, const SrcPos *pos);
    /*
     * .const(expr): whether the value of `e` is a constant known at this
     * point. `e` remains the parser's. NULL if this can't be known.
     */
    bool (*is_const)(void *ctx, Expr *e);
    /*
     * .referenced(name): whether `name`, as for is_defined, has been
     * referenced so far. NULL if symbols can't be used.
     */
    bool (*is_referenced)(void *ctx, const SymRefSyntax *ref, const SrcPos *pos);
    /*
     * .definedmacro(name): whether `name` is a macro (one defined with
     * `.macro`). NULL if there are none.
     */
    bool (*is_macro)(void *ctx, StrId name);
    /*
     * .ismnemonic(name): whether `name` is an instruction of the current
     * CPU. NULL if there are none.
     */
    bool (*is_mnemonic)(void *ctx, StrId name);
    /*
     * The value of `e`, if it is a constant known at this point (for
     * .strat's index); false, without reporting it, if it isn't. `e`
     * remains the parser's. NULL if this can't be known.
     */
    bool (*value_of)(void *ctx, Expr *e, int32_t *value);

    /*
     * The code of each character, for character constants and `.strat`
     * (`.charmap`); NULL for the characters themselves.
     */
    const uint8_t *charmap;
    bool loose_char_term; /* a one-character string is a character constant */

    /*
     * .addrsize(name): the address size of `name`, as for is_defined: 1
     * (direct), 2 (absolute) or 0 (not known); -1 after the callback
     * reports an error. NULL if symbols can't be used.
     */
    int (*addr_size)(void *ctx, const SymRefSyntax *ref, const SrcPos *pos);
} ExprParser;

/*
 * Parse one expression starting at the current token, leaving the reader at
 * the first token after it. Returns NULL after reporting an error. Tokens
 * of kind TOK_INVALID are not reported again.
 */
Expr *expr_parse(ExprParser *p);

/*
 * Parse a symbol name at the current token: a cheap local, or a name with
 * or without scopes (`name`, `a::b`, `::name`). False after reporting an
 * error.
 */
bool expr_parse_name(ExprParser *p, SymRefSyntax *ref);

#endif
