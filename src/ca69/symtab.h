#ifndef CA69_SYMTAB_H
#define CA69_SYMTAB_H

/*
 * Symbol table: a single global scope of labels, `=` constants and imported
 * symbols (scopes come later), plus cheap locals and unnamed labels.
 *
 * A cheap local (`@name`) belongs to the ordinary symbol defined last (a
 * label or `=` constant): each such definition starts a new scope for
 * cheap locals, as in ca65, and a cheap local before the first one is an
 * error. Unnamed labels (`:`) are numbered in the order they are defined;
 * a reference counts forward or back from the point it is made.
 *
 * Symbols are referred to by handle (1, 2, ...), which is what expression
 * trees store. A reference to a name not defined yet creates an undefined
 * symbol, which a later definition fills in.
 *
 * A constant whose expression can't be evaluated when it is defined (it
 * refers to symbols defined later) keeps the expression and is evaluated
 * when its value is first asked for.
 *
 * An imported symbol is defined in another module; like a segment's start
 * (below), it evaluates to itself as a link-time base. An exported symbol
 * must be defined in this file. A symbol declared `.global` is exported if
 * this file defines it, and imported otherwise.
 *
 * Imports, exports and segments have an address size, direct or absolute.
 * An import's is declared; a segment's is its attribute. An export's is
 * declared, or else that of its value (symtab_value_size).
 *
 * In relocatable code, a label's address is known only as an offset from
 * the start of its segment, which is placed by the linker. Each segment
 * has a hidden symbol of kind SYM_SEGMENT, which evaluates to itself as a
 * link-time base (see ExprValue), and the label's value is the offset
 * from that base.
 *
 * A label whose address depends on the size of instructions before it
 * isn't known until layout. While layout is in progress, the assembler
 * gives it a provisional address in each pass; constants that depend on
 * provisional addresses are evaluated again each time rather than kept.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/expr.h"
#include "common/srcpos.h"
#include "common/strpool.h"

typedef enum SymKind {
    SYM_UNDEFINED, /* referenced but not (yet) defined */
    SYM_LABEL,     /* name: */
    SYM_EQUATE,    /* name = expr */
    SYM_IMPORT,    /* .import name */
    SYM_SEGMENT    /* the start of a relocatable segment (hidden) */
} SymKind;

typedef enum SymAddrSize {
    SYM_SIZE_NONE,     /* not declared */
    SYM_SIZE_ABSOLUTE,
    SYM_SIZE_DIRECT
} SymAddrSize;

typedef struct Symbol {
    StrId name;
    SymKind kind;
    SrcPos def_pos; /* where it was defined (or imported) */
    SrcPos ref_pos; /* its first reference, if any */
    bool exported;
    SrcPos export_pos; /* its first .export */
    bool global;    /* declared .global (until the end of the input) */
    SrcPos global_pos; /* its first .global */
    SymAddrSize size;  /* declared by .import, .export or .global (an
                          import's is never NONE after symtab_end_input);
                          for SYM_SEGMENT, the segment's */
    SrcPos size_pos;   /* where `size` was first declared */
    bool known;     /* value is set */
    int32_t value;
    uint32_t base;  /* a label in a relocatable segment: the segment's
                       SYM_SEGMENT symbol, `value` being the offset from
                       it; 0 for an absolute address */
    Expr *expr;     /* SYM_EQUATE whose value isn't a constant (yet); owned */
    bool failed;    /* evaluating expr reported an error */
    bool busy;      /* being evaluated (detects circular definitions) */
    uint32_t mark;  /* visit mark for dependency searches */
    size_t seg;     /* a label: its segment (see asm.h) */
    bool located;   /* a label at an address known only after layout: */
    size_t frag;    /*   its fragment and offset (see asm.h) */
    size_t frag_offset;
    bool provisional; /* `value` is its address in the current layout pass */
    uint32_t scope; /* a cheap local: the scope it belongs to (from 1); 0
                       for any other symbol */
    bool unnamed;   /* an unnamed label */
    int unnamed_ref; /* an unnamed label: how its first reference counts
                        (+2 for :++) */
} Symbol;

typedef struct SymTab {
    StrPool *pool;
    Symbol *syms; /* handle h is syms[h - 1] */
    size_t count;
    size_t cap;
    uint32_t *by_name; /* StrId -> handle, 0 for none */
    size_t nby_name;
    uint32_t epoch;
    uint32_t provisional_uses; /* provisional values handed out so far */

    uint32_t scope;           /* cheap locals' scope: the number of ordinary
                                 symbols defined so far */
    uint32_t *local_by_name;  /* StrId -> latest cheap local of that name */
    size_t nlocal_by_name;
    uint32_t *unnamed;        /* unnamed labels in order: the defined ones,
                                 then any that forward references need */
    size_t nunnamed;
    size_t unnamed_cap;
    size_t unnamed_defined;   /* how many have been defined */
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
 * A reference to the cheap local `name` (with its '@') in the current
 * scope. Returns 0 after reporting an error if there is no scope yet.
 */
uint32_t symtab_ref_local(SymTab *t, StrId name, const SrcPos *pos);

/* The cheap local `name` in the current scope, or 0 if it has never been seen. */
uint32_t symtab_find_local(const SymTab *t, StrId name);

/* Define a cheap local in the current scope, as symtab_define does. */
Symbol *symtab_define_local(SymTab *t, StrId name, SymKind kind, const SrcPos *pos);

/*
 * A reference to an unnamed label: `offset` +1 for the next one to be
 * defined (`:+`), +2 for the one after (`:++`), -1 for the last one
 * defined (`:-`), and so on. Returns 0 after reporting an error if there
 * aren't that many before; symtab_check reports forward references with
 * no label.
 */
uint32_t symtab_ref_unnamed(SymTab *t, int offset, const SrcPos *pos);

/* Define the next unnamed label, a label with no value yet. */
Symbol *symtab_define_unnamed(SymTab *t, const SrcPos *pos);

/*
 * Import `name` with the address size `size` (absolute or direct), at
 * `pos`. Importing a symbol twice is allowed; one that is defined in this
 * file or exported is reported as an error.
 *
 * In this and the next two functions, declaring an address size other
 * than one declared before is an error.
 */
void symtab_import(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos);

/*
 * Export `name`, with the address size `size` if not SYM_SIZE_NONE, at
 * `pos`. Exporting an imported symbol is reported as an error;
 * symtab_check reports exported symbols that are never defined.
 */
void symtab_export(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos);

/*
 * Declare `name` global, with the address size `size` if not
 * SYM_SIZE_NONE, at `pos`: symtab_end_input makes it an export or an
 * import.
 */
void symtab_global(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos);

/*
 * Once all input has been read: make each `.global` symbol an export if
 * it is defined, and otherwise an import.
 */
void symtab_end_input(SymTab *t);

/*
 * A new label that can't be found by name (such as the address of a
 * statement for '*'). `name` is used only in messages.
 */
uint32_t symtab_add_hidden(SymTab *t, StrId name, const SrcPos *pos);

/*
 * The start of a relocatable segment called `name`, with the address size
 * `size`: a hidden symbol that labels in the segment are relative to.
 */
uint32_t symtab_add_segment(SymTab *t, StrId name, SymAddrSize size);

/*
 * The value of a symbol, evaluating a pending constant expression if
 * necessary: EVAL_OK with *value set (a constant, or a linear form with
 * link-time terms), EVAL_LINK, or EVAL_UNKNOWN if it isn't known (yet).
 * During layout, the value may be provisional.
 */
EvalStatus symtab_eval(SymTab *t, uint32_t handle, ExprValue *value);

/* As symtab_eval, but true only for a known constant. */
bool symtab_value(SymTab *t, uint32_t handle, int32_t *value);

/*
 * The address size of a value: a constant is direct from 0 to 255, and a
 * link-time base plus a constant has the base's (a direct import or
 * segment's start is direct). SYM_SIZE_NONE for any other value.
 */
SymAddrSize symtab_value_size(const SymTab *t, const ExprValue *v);

/*
 * The address size an exported symbol is written with: the declared one,
 * or else its value's (absolute if that has none). Call after layout.
 */
SymAddrSize symtab_export_size(SymTab *t, uint32_t handle);

/* An evaluation environment with this table's symbols and no PC. */
ExprEnv symtab_env(SymTab *t);

/*
 * Report every undefined symbol (at its first reference, or its .export),
 * every constant that can't be evaluated, and every symbol exported as
 * direct whose value is absolute. Call after layout.
 */
void symtab_check(SymTab *t);

#endif
