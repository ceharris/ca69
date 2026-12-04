#ifndef CA69_ASM_H
#define CA69_ASM_H

/*
 * The assembler: reads statements and produces machine code.
 *
 * A statement is
 *
 *     [label:] [mnemonic [operand]]
 *     [label:] directive [arguments]
 *     name = expression
 *
 * Code goes into segments, each a byte buffer laid out on its own. Code
 * before the first `.segment` is in CODE. Segments are relocatable: their
 * addresses are offsets from the start of the segment, which the linker
 * places. Labels are relative to the segment's base (see symtab.h), and
 * operands whose values depend on where segments go, or on imported
 * symbols, are left for the linker (Fixup.link).
 *
 * `.org addr` starts an absolute region of the current segment: the code
 * that follows is assembled for the addresses from `addr` on, and its
 * labels are constants, though its bytes stay in the segment, after the
 * ones before (code that is copied elsewhere to run). `.reloc` goes back
 * to addresses relative to the segment. Each segment has its own region.
 *
 * With AsmOptions.org_blocks (-A), each `.org` instead starts a block: a
 * segment of its own, named from its address (ORG_1000), which the linker
 * places at that address. CODE is then where nothing may go, and segments
 * can't be chosen.
 *
 * An instruction whose operand value is known when it is read gets its
 * size then. One whose size depends on a value that isn't known yet (a
 * forward reference, or an address after such an instruction) becomes a
 * sizable fragment: it starts at its smallest form, and once the whole
 * source has been read, a layout pass enlarges it until its operand fits
 * (relaxation; see docs/PLAN.md). Operands whose size is decided but whose
 * value isn't known yet are recorded as fixups and filled in after layout.
 * Alignment padding whose address isn't known when it is read is a
 * fragment too, whose length layout works out.
 *
 * Bytes reserved without a value (`.res` and `.align` without a fill
 * value) are uninitialized: after layout, each segment lists its runs of
 * initialized bytes.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/expr.h"
#include "ca69/dbginfo.h"
#include "ca69/exprparse.h"
#include "ca69/input.h"
#include "ca69/listing.h"
#include "ca69/symtab.h"
#include "ca69/tokreader.h"
#include "common/opcodes.h"
#include "common/strpool.h"

/* A constant defined before the first line (-D name[=value]). */
typedef struct AsmDefine {
    const char *name;  /* not owned */
    int32_t value;
} AsmDefine;

/*
 * How to assemble. Asm.opt starts as a copy; `.setcpu`, `.feature`,
 * `.case`, `.linecont` and `.localchar` change its `cpu`, `lt_gt_bytes`
 * and `scan` from where they appear, and `.debuginfo` its `debug_info`
 * (the last one deciding, as the object is written at the end).
 */
/* Whether reading the input has stopped before its end. */
typedef enum AsmStop {
    ASM_READING,
    ASM_STOP_END,   /* `.end`: the input ends here */
    ASM_STOP_FATAL  /* `.fatal`: assembly fails here */
} AsmStop;

typedef struct AsmOptions {
    Cpu cpu;
    bool absolute;     /* start CODE with `.org org` */
    uint16_t org;
    bool org_blocks;   /* each `.org` starts a block, a segment of its own
                          (-A; see above) */
    bool setdp;        /* as if `.setdp dp_page` were in effect */
    uint8_t dp_page;   /* direct page assumed for addresses (default 0) */
    bool lt_gt_bytes;  /* unary < and > mean low byte / high byte */
    ScanOptions scan;  /* how text is read: the text features, -i */
    const char *const *include_dirs; /* searched by .include (-I), after
                                        the directories of the files being
                                        read; not owned */
    size_t ninclude_dirs;
    const char *const *bin_include_dirs; /* likewise by .incbin
                                            (--bin-include-dir); not owned */
    size_t nbin_include_dirs;
    bool debug_info;   /* write the debug information into the object (-g) */
    bool listing;      /* record lines for a listing (-l) */
    bool list_expansions; /* list macro expansions' lines (--list-expansions) */
    uint32_t list_bytes;  /* bytes listed a line at most, 0 for no limit
                             (--list-bytes) */
    uint32_t page_length; /* lines a listing page, 0 for no pages
                             (--pagelength) */
    const AsmDefine *defines; /* not owned */
    size_t ndefines;
} AsmOptions;

/*
 * What the assembler assumes DP holds (`.setdp`; see docs/PLAN.md). Each
 * operand that may use direct addressing keeps the assumption in effect
 * where it was written.
 */
typedef enum DpKind {
    DP_DEFAULT,  /* no `.setdp`: page `page` (0 unless AsmOptions says
                    otherwise) decides direct addressing of constant
                    addresses, and nothing is checked at link time */
    DP_PAGE,     /* `.setdp page`: constant addresses are checked against
                    `page`; link-time direct references get page assertions */
    DP_SEGMENT   /* `.setdp "SEG"`: the page of segment `seg`, known only
                    when linking; every direct operand gets a page assertion */
} DpKind;

typedef struct AsmDp {
    DpKind kind;
    uint8_t page;  /* DP_DEFAULT, DP_PAGE */
    StrId seg;     /* DP_SEGMENT */
} AsmDp;

/* 6809, relocatable CODE, direct page 0 assumed (no .setdp), lwasm-style < and >. */
void asm_default_options(AsmOptions *opt);

/* What asm_set_feature did. */
typedef enum AsmFeature {
    ASM_FEATURE_SET,
    ASM_FEATURE_UNKNOWN, /* not one of ca69's features */
    ASM_FEATURE_FIXED,   /* org_per_seg, which can't be turned off */
    ASM_FEATURE_IGNORED  /* addrsize, which does nothing (ca65 2.19 warns) */
} AsmFeature;

/*
 * Turn feature `name` (as `.feature` and `--feature` name it, in any
 * case) on or off in `opt`.
 */
AsmFeature asm_set_feature(AsmOptions *opt, const char *name, bool on);

/* The bytes produced by one statement (after asm_assemble). */
typedef struct AsmStmt {
    SrcPos pos;    /* start of the statement */
    size_t seg;    /* its segment, an index into Asm.segs */
    uint16_t addr; /* address of its first byte (outside an `.org` region,
                      its offset in the segment) */
    size_t offset; /* into the segment's code: its offset in the segment */
    size_t len;
    size_t frag;   /* while assembling: the fragment holding its bytes */
    size_t line;   /* the listing line it is listed with (Listing.lines),
                      or LISTING_NONE */
    uint32_t dbg_set; /* the lines active when it started (dbginfo.h), or
                         DBG_NONE */
} AsmStmt;

/* How an operand value is stored, and the values it accepts. */
typedef enum OperandSize {
    OSIZE_NONE,    /* no bytes; the value must be 0 (a zero indexed offset) */
    OSIZE_BYTE,    /* 8 bits: -128 to 255 */
    OSIZE_WORD,    /* 16 bits: -32768 to 65535 */
    OSIZE_LONG,    /* 32 bits: any value */
    OSIZE_DIRECT,  /* low byte of a 16-bit address in the direct page;
                      checked against the page only under .setdp */
    OSIZE_DIRECT_PAGE, /* the same, but always checked against the assumed
                          page (for instructions that only have direct
                          addressing, when the operand isn't forced) */
    OSIZE_SBYTE,   /* signed 8-bit offset: -128 to 127 */
    OSIZE_OFFSET5, /* signed 5-bit offset, -16 to 15, stored in the low 5
                      bits of the byte emitted last (an indexed postbyte) */
    OSIZE_REL8,    /* a 16-bit target address, stored as an 8-bit offset
                      from the end of the operand: -128 to 127 */
    OSIZE_REL16    /* a 16-bit target address, stored as a 16-bit offset
                      from the end of the operand (wrapping around 64K) */
} OperandSize;

/*
 * An operand to be filled in once its value is known. A relative operand
 * (OSIZE_REL8/16) is relative to the address after it.
 */
typedef struct Fixup {
    OperandSize size;
    bool link;     /* after asm_assemble: its value is known only when the
                      program is linked, and its bytes are left as 0 */
    size_t frag;   /* the fragment it is in, in its segment */
    size_t offset; /* into the segment's code */
    Expr *expr;    /* owned */
    SrcPos pos;    /* start of the operand expression */
    AsmDp dp;      /* where it was written */
    bool absolute; /* after asm_assemble: in an `.org` region */
    uint32_t addr; /* after asm_assemble: the address of its first byte
                      (outside an `.org` region, its offset) */
} Fixup;

/*
 * One encoding of a sizable instruction: the opcode, then the immediate
 * byte if the instruction has one (aim/oim/eim/tim), then the postbyte if
 * any, then the operand.
 */
typedef struct AsmForm {
    uint16_t opcode;
    int postbyte;      /* -1 if none */
    OperandSize size;  /* of the operand */
} AsmForm;

#define ASM_MAX_FORMS 4

/* A sizable instruction: its forms, smallest first, and its operands. */
typedef struct Sizable {
    AsmForm forms[ASM_MAX_FORMS];
    int nforms;
    Expr *imm;       /* immediate byte, or NULL; owned */
    SrcPos imm_pos;
    Expr *expr;      /* the operand that decides the form; owned */
    SrcPos pos;
    AsmDp dp;        /* where it was written */
} Sizable;

typedef enum FragKind {
    FRAG_CODE,    /* bytes of a fixed size, in the segment's code as they
                     are assembled */
    FRAG_SIZABLE, /* one sizable instruction, whose bytes are added once
                     layout has chosen its form */
    FRAG_SPACE,   /* `len` uninitialized bytes */
    FRAG_ALIGN    /* padding to a multiple of `align`, whose length layout
                     works out; its bytes are added after layout */
} FragKind;

/*
 * A piece of a segment. `.org` and `.reloc` start a new fragment, which
 * begins an address region.
 */
typedef struct Frag {
    FragKind kind;
    size_t offset;  /* of its bytes in the segment's code (after layout,
                       its offset in the segment) */
    size_t len;     /* its length (a sizable instruction's current form) */
    bool absolute;  /* in an `.org` region */
    bool region;    /* starts a region: at `org` if absolute, and otherwise
                       at its offset in the segment */
    uint16_t org;
    uint32_t at;    /* its offset in the segment, set by layout */
    uint32_t addr;  /* address of its first byte (outside an `.org` region,
                       its offset), set by layout */
    Sizable sz;     /* FRAG_SIZABLE */
    uint32_t align; /* FRAG_ALIGN: a power of two */
    int fill;       /* FRAG_ALIGN: the padding's value, or -1 for
                       uninitialized padding */
} Frag;

/* `len` initialized bytes of a segment's code, from `offset`. */
typedef struct AsmRun {
    size_t offset;
    size_t len;
} AsmRun;

/*
 * A segment. Until layout its code is in assembly order, fragment after
 * fragment; after layout (asm_assemble), in address order.
 */
typedef struct AsmSegment {
    StrId name;
    bool direct;      /* its address size is direct (`: direct`) */
    SrcPos pos;       /* its first `.segment` (none for CODE), or a block's
                         `.org` */
    bool block;       /* a block (AsmOptions.org_blocks), at `org` */
    uint16_t org;
    uint32_t base;    /* its SYM_SEGMENT symbol */

    uint8_t *code;
    size_t ncode;
    size_t code_cap;
    Frag *frags;
    size_t nfrags;
    size_t frags_cap;
    Fixup *fixups;
    size_t nfixups;
    size_t fixups_cap;
    size_t cur_frag;  /* the fragment bytes are added to */
    size_t nvariable; /* fragments so far whose length layout works out
                         (FRAG_SIZABLE, FRAG_ALIGN) */
    size_t org_variable; /* such fragments since the last `.org` */
    uint32_t pc;      /* address of the next byte, if addresses are known;
                         otherwise with each sizable instruction's smallest
                         form and no alignment padding */
    uint32_t size;    /* offset of the next byte, likewise */
    bool overflowed;  /* "past $FFFF" has been reported */
    uint32_t align;   /* a power of two: the largest .align, or 1 */
    AsmRun *runs;     /* after layout: its initialized bytes, in order,
                         neither overlapping nor adjacent */
    size_t nruns;
    size_t runs_cap;
} AsmSegment;

/*
 * An open conditional (`.if` ... `.endif`). Lines are assembled only
 * while every open conditional's current branch is active.
 */
typedef struct AsmCond {
    SrcPos pos;          /* of its `.if` directive */
    StrId name;          /* `.if`, `.ifdef`, ... as written */
    size_t depth;        /* the input depth of the file it is in */
    bool parent_active;  /* the lines around it are assembled */
    bool active;         /* the current branch is assembled */
    bool taken;          /* a branch has been chosen (or none can be) */
    bool seen_else;
} AsmCond;

/*
 * An `.assert`. `error` and `warning` are checked when the source has
 * been assembled, if the value is a constant then; the rest (and `lderror`
 * and `ldwarning`, always) are left for the linker (`link`).
 *
 * Or, with `page_check`, a page assertion from `.setdp`: the linker
 * checks that the address `expr` is in the page `page`, or with
 * `has_seg`, the page segment `seg` starts in. It is an error if not.
 */
typedef struct AsmAssert {
    Expr *expr;          /* owned */
    SrcPos pos;          /* of the expression */
    bool warning;        /* a warning, not an error */
    bool link_only;      /* lderror or ldwarning */
    StrId message;       /* 0 for none */
    bool has_message;
    bool link;           /* after asm_assemble: left for the linker */
    bool page_check;
    bool has_seg;
    StrId seg;
    uint8_t page;
} AsmAssert;

/* A `.setdp "SEG"`, whose segment must be direct if this source has it. */
typedef struct AsmSetdpSeg {
    StrId seg;
    SrcPos pos;          /* of the segment name */
} AsmSetdpSeg;

/* A macro (macro.h). */
typedef struct AsmMacro {
    StrId name;
    SrcPos pos;          /* of its `.macro` */
    StrId *params;       /* owned */
    size_t nparams;
    StrId *locals;       /* `.local` names; owned */
    size_t nlocals;
    size_t locals_cap;
    Token *body;         /* the body's lines, each ending in TOK_EOL; owned */
    size_t nbody;
    size_t body_cap;
} AsmMacro;

/* A `.define` (define.h). */
typedef struct AsmDefMacro {
    StrId name;
    SrcPos pos;          /* of its name */
    StrId *params;       /* owned */
    size_t nparams;
    Token *body;         /* the rest of its line; owned */
    size_t nbody;
    size_t body_cap;
    bool complete;       /* its body has been read */
} AsmDefMacro;

/* A scope not closed yet: where it started. */
typedef struct AsmOpenScope {
    size_t seg;     /* the segment that was current */
    uint32_t start; /* a hidden label at its start */
} AsmOpenScope;

/* What a structure frame (structs.h) is. */
typedef enum AsmFrameKind {
    FRAME_STRUCT,
    FRAME_UNION,
    FRAME_ENUM
} AsmFrameKind;

/* A `.struct`, `.union` or `.enum` not ended yet (structs.h). */
typedef struct AsmFrame {
    AsmFrameKind kind;
    StrId name;      /* 0 if anonymous; a named one opened a scope */
    SrcPos pos;      /* of its directive */
    int64_t offset;  /* a structure or union: the next member's offset */
    int64_t size;    /* a structure or union: its size so far */
    uint32_t member; /* inside a structure or union: the member it is
                        (`m .struct`), or 0 */
    Expr *base;      /* an enum: the value last given with `=` (NULL for
                        none: 0); owned */
    int32_t count;   /* an enum: the members since then */
} AsmFrame;

/* Entries on the .pushseg, .pushcpu and .pushcharmap stacks at most, as in ca65. */
#define ASM_SEG_STACK 16
#define ASM_CPU_STACK 8
#define ASM_CHARMAP_STACK 16

/* A `.pushcharmap` not popped yet. */
typedef struct AsmCharmap {
    uint8_t map[256]; /* the map it saved */
    SrcPos pos;       /* of the directive */
} AsmCharmap;

/* A `.pushseg` or `.pushcpu` not popped yet: what it saved. */
typedef struct AsmPushed {
    size_t seg;  /* .pushseg: the segment */
    Cpu cpu;     /* .pushcpu: the CPU */
    SrcPos pos;  /* of the directive */
} AsmPushed;

typedef struct Asm {
    AsmOptions opt;
    StrPool pool;
    SymTab syms;

    AsmSegment *segs; /* segs[0] is CODE */
    size_t nsegs;
    size_t segs_cap;
    size_t cur_seg;   /* the segment code goes into */
    AsmStmt *stmts;
    size_t nstmts;
    size_t stmts_cap;
    bool laid_out;    /* layout is done: every address is known */
    bool before_block; /* "before the first '.org'" has been reported (-A) */
    SrcPos stmt_pos;   /* the first token of the statement being assembled */

    /* The current statement, or the value in a list that '*' refers to
       (asm_mark_pc): */
    uint32_t stmt_pc;   /* its address (see AsmSegment.pc) */
    size_t stmt_frag;   /* where it starts: fragment and */
    size_t stmt_offset; /* offset into the segment's code */
    uint32_t stmt_sym;  /* hidden label for '*' in it, or 0 */
    uint32_t stmt_label; /* the label the statement defines, or 0 */
    SrcPos dir_pos;     /* the directive being assembled (directive.c) */
    AsmStop stop;       /* `.end` or `.fatal` has stopped reading */

    InputStack input; /* while assembling: the files being read */
    uint32_t main_file; /* the file assembled (a srcfile id), once asm_assemble has started */
    Listing list;
    DbgInfo dbg;      /* for the debug information (always recorded) */
    AsmMacro *macros;
    size_t nmacros;
    size_t macros_cap;
    uint32_t nexpanded; /* macro calls so far, to make .local names unique */
    AsmDefMacro *defs; /* `.define`s */
    size_t ndefs;
    size_t defs_cap;
    bool defs_off;     /* `.define` names aren't replaced (define.h) */
    unsigned funcs_off; /* if not 0, token functions don't run (tokfunc.h):
                           a body is being stored */
    AsmAssert *asserts;
    size_t nasserts;
    size_t asserts_cap;
    AsmDp dp;         /* the current `.setdp` assumption */
    AsmSetdpSeg *setdp_segs;
    size_t nsetdp_segs;
    size_t setdp_segs_cap;
    AsmOpenScope *open_scopes; /* .proc and .scope not closed yet, innermost last */
    size_t nopen_scopes;
    size_t open_scopes_cap;
    AsmFrame *frames; /* .struct, .union and .enum not ended yet, innermost
                         last; while there are any, lines are read as
                         their members (structs.h) */
    size_t nframes;
    size_t frames_cap;
    AsmPushed seg_stack[ASM_SEG_STACK]; /* .pushseg, the latest last */
    size_t nseg_stack;
    AsmPushed cpu_stack[ASM_CPU_STACK]; /* .pushcpu, the latest last */
    size_t ncpu_stack;
    uint8_t charmap[256]; /* .charmap: each character's code in strings and
                             character constants */
    AsmCharmap charmap_stack[ASM_CHARMAP_STACK]; /* .pushcharmap, the latest last */
    size_t ncharmap_stack;
    AsmCond *conds;   /* open conditionals, innermost last */
    size_t nconds;
    size_t conds_cap;
    TokenReader in;
    ExprParser ep;
} Asm;

void asm_init(Asm *a, const AsmOptions *opt);
void asm_free(Asm *a);

/*
 * Assemble a complete source text. `name` is the file name used in
 * diagnostics, and the directory of `name` is the first place included
 * files are looked for. Returns true if no errors were reported.
 */
bool asm_assemble(Asm *a, const char *name, const char *text, size_t len);

/*
 * Likewise, a source translated from `name` (tr69), whose line n is
 * reported as map[n - 1] (`nmap` entries) in diagnostics and the listing.
 */
bool asm_assemble_mapped(Asm *a, const char *name, const char *text, size_t len,
                         const SrcPos *map, size_t nmap);

/*
 * After asm_assemble: whether the byte at `offset` in segment `seg`'s
 * code is (part of) an operand that the linker fills in.
 */
bool asm_linked_byte(const Asm *a, size_t seg, size_t offset);

/*
 * After asm_assemble: whether the byte at `offset` in segment `seg`'s
 * code is initialized (not reserved by `.res` or `.align` without a fill
 * value).
 */
bool asm_initialized_byte(const Asm *a, size_t seg, size_t offset);

/* ---- For directives (directive.c) ---- */

/*
 * Continue in the segment called `name`, creating it if this is its first
 * use, with the address size `size` (absolute if SYM_SIZE_NONE). A size
 * other than the segment's is reported at `pos`, and gives false.
 */
bool asm_switch_segment(Asm *a, StrId name, SymAddrSize size, const SrcPos *pos);

/*
 * name = expression, where `name` is an identifier or cheap local and the
 * current token is the '='; false after reporting a syntax error.
 */
bool asm_assignment(Asm *a, const Token *name);

/*
 * .proc name / .scope [name]: open a scope called `name` (0 for none) at
 * `pos`. A .proc's name is also a label at this point, defined before the
 * scope is opened.
 */
void asm_open_scope(Asm *a, StrId name, bool proc, const SrcPos *pos);

/*
 * .endproc / .endscope at `pos`: close the current scope, which must have
 * been opened by .proc if `proc` and by .scope otherwise; false after
 * reporting an error. Its size is the number of bytes put into the
 * segment that was current when it was opened, from then until now.
 */
bool asm_close_scope(Asm *a, bool proc, const SrcPos *pos);

/*
 * Give the constant `s` the value of `e` (owned): a constant if it can
 * be evaluated now, and otherwise the expression, evaluated when its
 * value is needed.
 */
void asm_set_equate(Asm *a, Symbol *s, Expr *e);

/*
 * `.org addr`: assemble the code that follows for the addresses from
 * `addr` on (an absolute region of the current segment).
 */
void asm_org(Asm *a, uint16_t addr);

/* `.reloc`: end the current segment's absolute region, if it is in one. */
void asm_reloc(Asm *a);

/*
 * Make '*' in the expressions that follow mean the current address, not
 * the statement's: in a list of values, each '*' is the address of the
 * value it is in (as in ca65).
 */
void asm_mark_pc(Asm *a);

/*
 * Reserve `count` bytes (at most 65536): with the value `fill` (0 to
 * 255), or uninitialized if `fill` is -1. `pos` is where an error about
 * the space goes.
 */
void asm_reserve(Asm *a, uint32_t count, int fill, const SrcPos *pos);

/*
 * Pad to a multiple of `align` (a power of two, at most $10000) from the
 * segment's start, with `fill` as for asm_reserve, and make the segment's
 * alignment at least `align`. In an `.org` region, pad to a multiple of
 * the address instead; the segment's alignment is left as it is.
 */
void asm_align(Asm *a, uint32_t align, int fill, const SrcPos *pos);

/*
 * `.assert`: add an assertion, taking ownership of `expr`. `message` is
 * the message's string, if `has_message`.
 */
void asm_add_assert(Asm *a, Expr *expr, const SrcPos *pos, bool warning, bool link_only,
                    bool has_message, StrId message);

/* `.setdp page`: assume DP holds `page` from here on. */
void asm_setdp_page(Asm *a, uint8_t page);

/*
 * `.setdp "SEG"`: assume DP holds the page of segment `seg` from here on;
 * `pos` is where the name is, for an error if the segment isn't direct.
 */
void asm_setdp_segment(Asm *a, StrId seg, const SrcPos *pos);

/* ---- For the instruction encoder (insn.c) ---- */

const Token *asm_cur(Asm *a);
const Token *asm_peek(Asm *a);
void asm_advance(Asm *a);

/* Report "expected X, found Y" at the current token. */
void asm_expected(Asm *a, const char *what);

/* Whether the current token ends the statement. */
bool asm_at_end(Asm *a);

/* Whether `t` is the directive `lower` (with its '.'), in any case. */
bool asm_is_directive(Asm *a, const Token *t, const char *lower);

/*
 * Parse an expression; references to '*' become the statement's address
 * (a hidden label if that isn't known until layout).
 */
Expr *asm_parse_expr(Asm *a);

/*
 * Evaluate to a constant without reporting errors; EVAL_LINK if the value
 * is known only at link time.
 */
EvalStatus asm_eval(Asm *a, const Expr *e, int32_t *value);

/*
 * Parse an expression whose value must be a constant known when the line
 * is read; false after reporting an error. `what` names it in messages
 * ("the count").
 */
bool asm_constant(Asm *a, const char *what, int32_t *value);

/*
 * Whether the symbol `ref` (a name, with or without scopes, or a cheap
 * local), written at `pos`, is defined at this point: a label or constant,
 * not an import. Makes no reference to it.
 */
bool asm_defined(Asm *a, const SymRefSyntax *ref, const SrcPos *pos);

/*
 * .addrsize(ref): the address size of the symbol `ref` (as for
 * asm_defined), as in ca65: 1 if direct, 2 if absolute, and 0, after a
 * warning, if it isn't known (yet). -1 after reporting an error if there
 * is no such symbol. An import's is the one declared (absolute if none),
 * a label's in a relocatable segment is the segment's, and any other
 * symbol's is that of its value (symtab_value_size).
 */
int asm_addr_size(Asm *a, const SymRefSyntax *ref, const SrcPos *pos);

/*
 * Whether the symbol `ref` (as for asm_defined) has been referenced so far:
 * used in an expression, named by .referto, or exported (as in ca65).
 */
bool asm_referenced(Asm *a, const SymRefSyntax *ref, const SrcPos *pos);

/* `.referto name`: count `ref` as referenced, as a use of it would. */
void asm_refer_to(Asm *a, const SymRefSyntax *ref, const SrcPos *pos);

/* Whether the value of `e` is a constant known at this point. */
bool asm_is_const(Asm *a, Expr *e);

/* Emit one byte, such as an indexed postbyte. */
void asm_emit_byte(Asm *a, uint8_t b);

/*
 * Emit an opcode from the opcode table: one byte, or for a value above
 * $FF, the page prefix ($10 or $11) followed by the opcode byte.
 */
void asm_emit_opcode(Asm *a, uint16_t op);

/*
 * Emit an operand, now if its value is known and otherwise as a fixup.
 * Takes ownership of `e`. `pos` is where the operand starts. A relative
 * operand (OSIZE_REL8/16) must be the last part of the instruction, since
 * its offset is from the address after it.
 */
void asm_emit_operand(Asm *a, OperandSize size, Expr *e, const SrcPos *pos);

/*
 * Emit an instruction whose size depends on the value of `e`: `forms` are
 * its encodings, smallest first (at most ASM_MAX_FORMS), and each
 * operand size must be one of OSIZE_NONE, OSIZE_OFFSET5, OSIZE_SBYTE,
 * OSIZE_DIRECT and OSIZE_REL8, whose values are limited, or OSIZE_WORD or
 * OSIZE_REL16, which hold any address. If the value can be known now,
 * the smallest form it fits is emitted now; otherwise the instruction
 * becomes a sizable fragment. `imm` (may be NULL) is the immediate byte
 * of aim/oim/eim/tim. Takes ownership of `imm` and `e`.
 */
void asm_emit_sizable(Asm *a, const AsmForm *forms, int nforms, Expr *imm,
                      const SrcPos *imm_pos, Expr *e, const SrcPos *pos);

/*
 * The offset from `base` to `target` in the 64K address space, as stored
 * by OSIZE_REL8/16: -32768 to 32767.
 */
int32_t asm_wrapped_offset(int32_t target, uint32_t base);

#endif
