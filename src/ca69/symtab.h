#ifndef CA69_SYMTAB_H
#define CA69_SYMTAB_H

/*
 * Symbol table: a single global scope of labels and `=` constants (scopes,
 * cheap locals and unnamed labels come with milestone 3).
 *
 * Symbols are referred to by handle (1, 2, ...), which is what expression
 * trees store. A reference to a name not defined yet creates an undefined
 * symbol, which a later definition fills in.
 *
 * A constant whose expression can't be evaluated when it is defined (it
 * refers to symbols defined later) keeps the expression and is evaluated
 * when its value is first asked for.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ca69/expr.h"
#include "common/srcpos.h"
#include "common/strpool.h"

typedef enum SymKind {
    SYM_UNDEFINED, /* referenced but not (yet) defined */
    SYM_LABEL,     /* name: */
    SYM_EQUATE     /* name = expr */
} SymKind;

typedef struct Symbol {
    StrId name;
    SymKind kind;
    SrcPos def_pos; /* where it was defined */
    SrcPos ref_pos; /* its first reference, if any */
    bool known;     /* value is set */
    int32_t value;
    Expr *expr;     /* SYM_EQUATE not evaluated yet; owned */
    bool failed;    /* evaluating expr reported an error */
    bool busy;      /* being evaluated (detects circular definitions) */
    uint32_t mark;  /* visit mark for dependency searches */
} Symbol;

typedef struct SymTab {
    StrPool *pool;
    Symbol *syms; /* handle h is syms[h - 1] */
    size_t count;
    size_t cap;
    uint32_t *by_name; /* StrId -> handle, 0 for none */
    size_t nby_name;
    uint32_t epoch;
} SymTab;

void symtab_init(SymTab *t, StrPool *pool);
void symtab_free(SymTab *t);

/* The handle for a name, or 0 if it has never been seen. */
uint32_t symtab_find(const SymTab *t, StrId name);

/*
 * The handle for a reference to `name` at `pos`, creating an undefined
 * symbol if needed. The first reference's position is remembered for
 * "undefined symbol" errors.
 */
uint32_t symtab_ref(SymTab *t, StrId name, const SrcPos *pos);

Symbol *symtab_get(SymTab *t, uint32_t handle);
const char *symtab_name(const SymTab *t, uint32_t handle);

/*
 * Define `name` at `pos` as a label or constant with no value yet; the
 * caller fills in the value or expression. Returns NULL after reporting an
 * error if the name is already defined.
 */
Symbol *symtab_define(SymTab *t, StrId name, SymKind kind, const SrcPos *pos);

/*
 * The value of a symbol, evaluating a pending constant expression if
 * necessary. Returns false if it isn't known (yet).
 */
bool symtab_value(SymTab *t, uint32_t handle, int32_t *value);

/* An evaluation environment with this table's symbols and no PC. */
ExprEnv symtab_env(SymTab *t);

/*
 * Report every undefined symbol (at its first reference) and every
 * constant that can't be evaluated. Call once all input has been read.
 */
void symtab_check(SymTab *t);

#endif
