#ifndef CA69_SYMTAB_H
#define CA69_SYMTAB_H

/*
 * Symbol table: labels, `=` constants and imported symbols in nested
 * scopes, plus cheap locals and unnamed labels.
 *
 * Scopes (`.scope`, `.proc`) nest inside the file's scope, scope 0. Each
 * symbol is in one scope. A scope may have a name, by which `a::b` finds
 * the symbol `b` in it (`a` is looked for in the current scope and then
 * the ones around it, and must have been opened already), and `::b` the
 * symbol `b` in the file's scope. Scopes and symbols have separate names.
 *
 * A name written without a scope, used in a scope, is the symbol of that
 * name in the nearest scope that has one, from the current one outwards
 * (docs/PLAN.md, "Scopes"):
 *
 *   - If that symbol is defined (or imported), the use refers to it at
 *     once, so its value can be used straight away. The scopes from the
 *     current one out to that one get a SYM_ALIAS for the name, so that
 *     defining the name in one of them afterwards is an error (ca65 would
 *     resolve the earlier use to that later definition).
 *   - Otherwise the use makes an undefined symbol in the current scope.
 *     At the end of the input (symtab_end_input), one still undefined is
 *     looked for in the scopes around it, as in ca65, and becomes a
 *     SYM_ALIAS for the one it finds.
 *
 * A name written with a scope (`a::b`, `::b`) is always the one in that
 * scope. Definitions are always in the current scope, or the scope named.
 *
 * A cheap local (`@name`) belongs to the ordinary symbol defined last (a
 * label or `=` constant): each such definition starts a new scope for
 * cheap locals, as in ca65, and a cheap local before the first one is an
 * error. Closing a scope also starts one (as in ca65, where closing a
 * scope defines a symbol for its size). Unnamed labels (`:`) are numbered
 * in the order they are defined, whatever the scope; a reference counts
 * forward or back from the point it is made.
 *
 * Symbols are referred to by handle (1, 2, ...), which is what expression
 * trees store. A reference to a name not defined yet creates an undefined
 * symbol, which a later definition fills in.
 *
 * A variable (`name .set value`) has a constant value, which another
 * `.set` can change. Each `.set` after the first makes a new symbol of the
 * same name in the same scope, which is the one found by name from then
 * on, so each use of the name has the value it had there; a use before
 * the first `.set` has the first value, as in ca65.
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
    SYM_SEGMENT,   /* the start of a relocatable segment (hidden) */
    SYM_ALIAS      /* stands for a symbol of an enclosing scope (`alias`) */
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
    bool referenced; /* used in an expression, named by .referto, or
                        exported, so far (for .referenced, as in ca65) */
    bool variable;  /* a SYM_EQUATE defined with .set, which .set can give
                       a new value: a new symbol of the same name in the
                       same scope (see symtab_define_var) */
    bool exported;
    SrcPos export_pos; /* its first .export */
    bool global;    /* declared .global (until the end of the input) */
    SrcPos global_pos; /* its first .global */
    SymAddrSize size;  /* declared by .import, .export or .global (an
                          import's is never NONE after symtab_end_input);
                          for SYM_SEGMENT, the segment's */
    SrcPos size_pos;   /* where `size` was first declared */
    bool forced;    /* a SYM_IMPORT by .forceimport: written to the object
                       even if nothing refers to it */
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
    uint32_t cheap; /* a cheap local: the cheap-local scope it belongs to
                       (from 1); 0 for any other symbol */
    bool unnamed;   /* an unnamed label */
    int unnamed_ref; /* an unnamed label: how its first reference counts
                        (+2 for :++) */
    uint32_t owner; /* the scope it is in (an index into SymTab.scopes) */
    uint32_t name_next; /* the symbol made before it with the same name, in
                           any scope; 0 for none */
    uint32_t alias; /* SYM_ALIAS: the symbol it stands for (never an alias) */
    bool fixed;     /* named with its scope (`a::b`): not looked for in
                       the scopes around it */
    bool hidden;    /* made by symtab_add_hidden or for a size: not found by
                       name, and not a label of the program */
    uint32_t size_sym; /* a hidden constant holding its size in bytes (for
                          .sizeof): a label's is the bytes of its line, a
                          structure member's the member's; 0 for none */
    uint32_t parent; /* a cheap local: the ordinary symbol whose definition
                        started its scope, or 0 (a scope's end started it,
                        or the definition failed) */
} Symbol;

/* What opened a scope. */
typedef enum SymScopeKind {
    SCOPE_FILE,   /* the file's (scope 0) */
    SCOPE_PLAIN,  /* .scope */
    SCOPE_PROC,   /* .proc */
    SCOPE_STRUCT, /* .struct or .union */
    SCOPE_ENUM    /* .enum */
} SymScopeKind;

typedef struct SymScope {
    StrId name;     /* 0 (the empty string) if it has none */
    uint32_t parent; /* the scope around it (the file's has none: 0) */
    uint32_t name_next; /* the scope made before it with the same name, or 0 */
    SymScopeKind kind;
    bool closed;
    SrcPos pos;     /* where it was opened */
    uint32_t size;  /* a hidden constant: its size in bytes, set when it is
                       closed (symtab_close_scope); 0 for the file's. An
                       enum's has no value: an enum has no size. */
} SymScope;

typedef struct SymTab {
    StrPool *pool;
    Symbol *syms; /* handle h is syms[h - 1] */
    size_t count;
    size_t cap;
    uint32_t *by_name; /* StrId -> the latest symbol of that name, 0 for none
                          (the others follow Symbol.name_next) */
    size_t nby_name;
    uint32_t epoch;
    uint32_t provisional_uses; /* provisional values handed out so far */

    SymScope *scopes; /* scopes[0] is the file's */
    size_t nscopes;
    size_t scopes_cap;
    uint32_t cur_scope;
    uint32_t *scope_by_name; /* StrId -> 1 + the latest scope of that name */
    size_t nscope_by_name;

    uint32_t cheap;           /* cheap locals' scope: the number of ordinary
                                 symbols defined (and scopes closed) so far */
    uint32_t cheap_parent;    /* the symbol whose definition started it, or 0 */
    uint32_t *local_by_name;  /* StrId -> latest cheap local of that name */
    size_t nlocal_by_name;
    uint32_t *unnamed;        /* unnamed labels in order: the defined ones,
                                 then any that forward references need */
    size_t nunnamed;
    size_t unnamed_cap;
    size_t unnamed_defined;   /* how many have been defined */
    /* If set, called as each symbol is defined (`def`; an import at its
       .import) or referred to (in an expression, or by .export or .global),
       after any alias has been resolved: for the debug information. */
    void (*on_use)(void *ctx, uint32_t handle, bool def);
    void *use_ctx;
} SymTab;

void symtab_init(SymTab *t, StrPool *pool);
void symtab_free(SymTab *t);

/* The handle for a name in the file's scope, or 0 if it has never been seen. */
uint32_t symtab_find(const SymTab *t, StrId name);

/*
 * A name with the scopes it is in: `nparts` names, the scopes' then the
 * symbol's, the first scope found from the current scope outwards, or from
 * the file's scope if `rooted` (`::name`).
 */
typedef struct SymPath {
    bool rooted;
    size_t nparts;
    const StrId *parts;
} SymPath;

/*
 * The symbol a use of `name` at `pos` (written without a scope) refers
 * to, as described above, creating an undefined symbol if needed. The
 * first reference's position is remembered for "undefined symbol" errors.
 */
uint32_t symtab_ref(SymTab *t, StrId name, const SrcPos *pos);

/*
 * As symtab_ref, for a name written with its scopes (or a plain name, if
 * `path` has one part and isn't rooted). 0 after reporting an error if a
 * scope it names doesn't exist (yet).
 */
uint32_t symtab_ref_path(SymTab *t, const SymPath *path, const SrcPos *pos);

/*
 * The symbol `path` names, without making a reference (for .defined): a
 * plain name is looked for from the current scope outwards. 0 if there is
 * none; after reporting an error if a scope it names doesn't exist.
 */
uint32_t symtab_find_path(SymTab *t, const SymPath *path, const SrcPos *pos);

Symbol *symtab_get(SymTab *t, uint32_t handle);
const char *symtab_name(const SymTab *t, uint32_t handle);

/*
 * The name of a symbol with the names of the scopes it is in (`pr::inner`),
 * for messages and labels; just its name in the file's scope. Anonymous
 * scopes are left out.
 */
const char *symtab_qualified_name(SymTab *t, uint32_t handle);

/*
 * Define `name` at `pos`, in the current scope, as a label or constant
 * with no value yet; the caller fills in the value or expression. Returns
 * NULL after reporting an error if the name is already defined there, or
 * was used there as an enclosing scope's symbol (a SYM_ALIAS).
 */
Symbol *symtab_define(SymTab *t, StrId name, SymKind kind, const SrcPos *pos);

/* As symtab_define, for a name written with its scopes (`a::b`, `::b`). */
Symbol *symtab_define_path(SymTab *t, const SymPath *path, SymKind kind, const SrcPos *pos);

/*
 * `name .set value`: define the variable `name` in the current scope as
 * symtab_define does, or if it is one already, make a new symbol for it
 * (above). Returns the symbol, whose value the caller sets; NULL after
 * reporting an error if `name` is defined otherwise, or exported.
 */
Symbol *symtab_define_var(SymTab *t, StrId name, const SrcPos *pos);

/* As symtab_define_var, for a name written with its scopes. */
Symbol *symtab_define_var_path(SymTab *t, const SymPath *path, const SrcPos *pos);

/* As symtab_define_var, for a cheap local. */
Symbol *symtab_define_var_local(SymTab *t, StrId name, const SrcPos *pos);

/* The handle of a symbol, from its address in the table. */
uint32_t symtab_handle(const SymTab *t, const Symbol *s);

/*
 * Open a scope of kind `kind` (not SCOPE_FILE) inside the current one, at
 * `pos`, called `name` (0 for an anonymous one). A name already used by a
 * scope there is reported as an error; the scope is opened anyway,
 * without a name, so that its end still matches. Returns its index.
 */
uint32_t symtab_open_scope(SymTab *t, StrId name, SymScopeKind kind, const SrcPos *pos);

/*
 * Close the current scope (not the file's), whose size is `size` (owned
 * by the table from now on; NULL for an enum), and continue in the one
 * around it.
 */
void symtab_close_scope(SymTab *t, Expr *size);

/*
 * The scope that `path` names (all its parts are scope names), the first
 * looked for from the current scope outwards unless the path is rooted.
 * False after reporting an error if there is none.
 */
bool symtab_find_scope(SymTab *t, const SymPath *path, const SrcPos *pos, uint32_t *scope);

/*
 * Give the symbol `handle` a size: a new hidden constant, without a value
 * yet, which the caller fills in. Returns its handle.
 */
uint32_t symtab_add_size(SymTab *t, uint32_t handle);

/*
 * .sizeof(path): the hidden constant holding the size of what `path`
 * names, as in ca65: a scope of that name if there is one (looked for as
 * symtab_find_scope does), and otherwise a symbol (as symtab_find_path).
 * A scope's size is set once it is closed. 0 after reporting an error if
 * there is no such scope or symbol, or it has no size: an enum, a symbol
 * that isn't a label or structure member, or a label on the line being
 * assembled.
 */
uint32_t symtab_size_of(SymTab *t, const SymPath *path, const SrcPos *pos);

/* As symtab_size_of, for the cheap local `name` in the current scope. */
uint32_t symtab_local_size_of(SymTab *t, StrId name, const SrcPos *pos);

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
 * `pos`; `forced` for .forceimport, whose import is written to the
 * object even if nothing refers to it. Importing a symbol twice is
 * allowed, but not once with .import and once with .forceimport (as in
 * ca65); one that is defined in this file or exported is reported as
 * an error.
 *
 * In this and the next two functions, declaring an address size other
 * than one declared before is an error.
 */
void symtab_import(SymTab *t, StrId name, SymAddrSize size, bool forced, const SrcPos *pos);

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
 * it is defined, and otherwise an import; then make each symbol still
 * undefined in a scope other than the file's an alias for the symbol of
 * the same name in the nearest scope around it that defines or imports
 * one (an export of it exports that symbol).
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
 * every constant that can't be evaluated, every symbol exported as
 * direct whose value is absolute, and exports from different scopes with
 * the same name (an export's name is its own, without its scopes, as in
 * ca65). Call after layout.
 */
void symtab_check(SymTab *t);

#endif
