#include "ca69/directive.h"

#include <stdlib.h>
#include <string.h>

#include <stdio.h>

#include "ca69/cond.h"
#include "ca69/define.h"
#include "ca69/macro.h"
#include "ca69/scanner.h"
#include "ca69/structs.h"
#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"

/* Compare a name, ignoring case, with a lower-case one. */
static bool same_name(const char *text, const char *lower)
{
    for (; *text && *lower; text++, lower++) {
        char c = *text >= 'A' && *text <= 'Z' ? (char)(*text - 'A' + 'a') : *text;
        if (c != *lower)
            return false;
    }
    return *text == *lower;
}

/* A directive's handler; the current token is the first after its name. */
typedef bool (*DirectiveFn)(Asm *a);

/*
 * Whether `s` is a valid segment name: a letter or '_', then letters,
 * digits and '_' (as in ca65; ld69's config names segments the same way).
 */
static bool valid_segment_name(const char *s)
{
    if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') || *s == '_'))
        return false;
    for (s++; *s; s++) {
        if (!((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z') ||
              (*s >= '0' && *s <= '9') || *s == '_'))
            return false;
    }
    return true;
}

/* ---- Segments and symbols ---- */

/*
 * An address size after a ':' (the current token): `direct` (or `dp`) or
 * `absolute` (or `abs`), in any case.
 */
static bool size_attribute(Asm *a, SymAddrSize *size)
{
    const Token *t = asm_cur(a);
    const char *name = t->kind == TOK_IDENT ? strpool_str(&a->pool, t->str) : "";
    if (same_name(name, "direct") || same_name(name, "dp")) {
        *size = SYM_SIZE_DIRECT;
    } else if (same_name(name, "absolute") || same_name(name, "abs")) {
        *size = SYM_SIZE_ABSOLUTE;
    } else {
        asm_expected(a, "address size (direct or absolute)");
        return false;
    }
    asm_advance(a);
    return true;
}

/*
 * Whether `directive`, which chooses a segment or a region, may be used:
 * not with -A, whose `.org` blocks are the only segments.
 */
static bool segments_allowed(Asm *a, const char *directive)
{
    if (!a->opt.org_blocks)
        return true;
    diag_error(&a->dir_pos, "'%s' can't be used with -A, where each '.org' starts a segment of "
                            "its own", directive);
    return false;
}

/* .segment "NAME"[: direct|absolute] */
static bool dir_segment(Asm *a)
{
    if (!segments_allowed(a, ".segment"))
        return false;
    const Token *t = asm_cur(a);
    if (t->kind != TOK_STRING) {
        asm_expected(a, "segment name (a string)");
        return false;
    }
    const char *seg = strpool_str(&a->pool, t->str);
    if (!valid_segment_name(seg)) {
        diag_error(&t->pos, "'%s' is not a valid segment name", seg);
        return false;
    }
    StrId id = t->str;
    SrcPos pos = t->pos;
    asm_advance(a);
    SymAddrSize size = SYM_SIZE_NONE;
    if (asm_cur(a)->kind == TOK_COLON) {
        asm_advance(a);
        if (!size_attribute(a, &size))
            return false;
    }
    return asm_switch_segment(a, id, size, &pos);
}

typedef enum ListKind { LIST_IMPORT, LIST_FORCE_IMPORT, LIST_EXPORT, LIST_GLOBAL } ListKind;

/*
 * name[: size][, ...] for .import, .forceimport, .export or .global (and
 * their direct forms), whose names have the address size `size` unless they give
 * their own. For .export and .global, `name = expr` also defines a
 * constant.
 */
static bool symbol_list(Asm *a, ListKind kind, SymAddrSize size)
{
    static const char *const verbs[] = { "imported", "imported", "exported",
                                         "declared global" };
    for (;;) {
        Token t = *asm_cur(a);
        if (t.kind == TOK_LOCAL_IDENT) {
            diag_error(&t.pos, "cheap local '%s' can't be %s", strpool_str(&a->pool, t.str),
                       verbs[kind]);
            return false;
        }
        if (t.kind == TOK_COLON) {
            diag_error(&t.pos, "an unnamed label can't be %s", verbs[kind]);
            return false;
        }
        if (t.kind != TOK_IDENT) {
            asm_expected(a, "symbol name");
            return false;
        }
        asm_advance(a);
        SymAddrSize sz = size;
        if (asm_cur(a)->kind == TOK_COLON) {
            asm_advance(a);
            if (!size_attribute(a, &sz))
                return false;
        }
        TokenKind k = asm_cur(a)->kind;
        if (kind >= LIST_EXPORT && (k == TOK_EQ || k == TOK_ASSIGN) && !asm_assignment(a, &t))
            return false;
        switch (kind) {
        case LIST_IMPORT:
        case LIST_FORCE_IMPORT:
            symtab_import(&a->syms, t.str, sz, kind == LIST_FORCE_IMPORT, &t.pos);
            break;
        case LIST_EXPORT:
            symtab_export(&a->syms, t.str, sz, &t.pos);
            break;
        case LIST_GLOBAL:
            symtab_global(&a->syms, t.str, sz, &t.pos);
            break;
        }
        if (asm_cur(a)->kind != TOK_COMMA)
            return true;
        asm_advance(a);
    }
}

/* .import name[: size][, ...] */
static bool dir_import(Asm *a)
{
    return symbol_list(a, LIST_IMPORT, SYM_SIZE_ABSOLUTE);
}

/*
 * .forceimport name[: size][, ...]: imports written to the object even if
 * nothing refers to them, to link library members (as in ca65)
 */
static bool dir_forceimport(Asm *a)
{
    return symbol_list(a, LIST_FORCE_IMPORT, SYM_SIZE_ABSOLUTE);
}

/* .importdp name[, ...]: direct imports */
static bool dir_importdp(Asm *a)
{
    return symbol_list(a, LIST_IMPORT, SYM_SIZE_DIRECT);
}

/* .export name[: size][ = expr][, ...] */
static bool dir_export(Asm *a)
{
    return symbol_list(a, LIST_EXPORT, SYM_SIZE_NONE);
}

/* .exportdp name[ = expr][, ...]: direct exports */
static bool dir_exportdp(Asm *a)
{
    return symbol_list(a, LIST_EXPORT, SYM_SIZE_DIRECT);
}

/* .global name[: size][ = expr][, ...]: exported if defined, else imported */
static bool dir_global(Asm *a)
{
    return symbol_list(a, LIST_GLOBAL, SYM_SIZE_NONE);
}

/* .globaldp name[ = expr][, ...] */
static bool dir_globaldp(Asm *a)
{
    return symbol_list(a, LIST_GLOBAL, SYM_SIZE_DIRECT);
}

/* ---- Data ---- */

/* Emit the bytes of a string, put through the character map if `map`. */
static void emit_string(Asm *a, StrId str, bool map)
{
    const char *s = strpool_str(&a->pool, str);
    size_t len = strpool_len(&a->pool, str);
    for (size_t i = 0; i < len; i++)
        asm_emit_byte(a, map ? a->charmap[(uint8_t)s[i]] : (uint8_t)s[i]);
}

/* What a value_list takes besides values. */
typedef enum ValueStrings {
    NO_STRINGS,
    STRINGS,        /* strings, put through the character map */
    LITERAL_STRINGS /* strings as they are */
} ValueStrings;

/*
 * value[, value...]: emit each value as an operand of `size`, after
 * applying the unary operator `op` (OP_COUNT for none). A value can also
 * be a string, as `strings` says, which gives its characters' bytes.
 */
static bool value_list(Asm *a, OperandSize size, ExprOp op, ValueStrings strings)
{
    for (;;) {
        asm_mark_pc(a);
        const Token *t = asm_cur(a);
        if (strings != NO_STRINGS && t->kind == TOK_STRING) {
            emit_string(a, t->str, strings == STRINGS);
            asm_advance(a);
        } else {
            SrcPos pos = t->pos;
            Expr *e = asm_parse_expr(a);
            if (!e)
                return false;
            if (op != OP_COUNT)
                e = expr_unary(pos, op, e);
            asm_emit_operand(a, size, e, &pos);
        }
        if (asm_cur(a)->kind != TOK_COMMA)
            return true;
        asm_advance(a);
    }
}

/* .byte (.byt) value-or-string[, ...]: bytes, -128 to 255 */
static bool dir_byte(Asm *a)
{
    return value_list(a, OSIZE_BYTE, OP_COUNT, STRINGS);
}

/* .literal value-or-string[, ...]: as .byte, with strings not put through the map */
static bool dir_literal(Asm *a)
{
    return value_list(a, OSIZE_BYTE, OP_COUNT, LITERAL_STRINGS);
}

/* .word, .addr, .dbyt value[, ...]: 16-bit big-endian words */
static bool dir_word(Asm *a)
{
    return value_list(a, OSIZE_WORD, OP_COUNT, NO_STRINGS);
}

/* .dword value[, ...]: 32-bit big-endian values */
static bool dir_dword(Asm *a)
{
    return value_list(a, OSIZE_LONG, OP_COUNT, NO_STRINGS);
}

/* .lobytes value[, ...]: the low byte of each */
static bool dir_lobytes(Asm *a)
{
    return value_list(a, OSIZE_BYTE, OP_LOBYTE, NO_STRINGS);
}

/* .hibytes value[, ...]: the high byte of each */
static bool dir_hibytes(Asm *a)
{
    return value_list(a, OSIZE_BYTE, OP_HIBYTE, NO_STRINGS);
}

/* .asciiz string[, ...]: the strings' bytes, then a 0 */
static bool dir_asciiz(Asm *a)
{
    for (;;) {
        const Token *t = asm_cur(a);
        if (t->kind != TOK_STRING) {
            asm_expected(a, "string");
            return false;
        }
        emit_string(a, t->str, true);
        asm_advance(a);
        if (asm_cur(a)->kind != TOK_COMMA)
            break;
        asm_advance(a);
    }
    asm_emit_byte(a, 0);
    return true;
}

/* ---- Reserved space ---- */

/* An optional fill value, 0 to 255, after a comma; -1 without one. */
static bool fill_arg(Asm *a, int *fill)
{
    *fill = -1;
    if (asm_cur(a)->kind != TOK_COMMA)
        return true;
    asm_advance(a);
    SrcPos pos = asm_cur(a)->pos;
    int32_t v;
    if (!asm_constant(a, "the fill value", &v))
        return false;
    if (v < 0 || v > 255) {
        diag_error(&pos, "the fill value must be from 0 to 255, not %ld", (long)v);
        return false;
    }
    *fill = (int)v;
    return true;
}

/* .res count[, fill]: `count` bytes, uninitialized without `fill` */
static bool dir_res(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    int32_t count;
    int fill;
    if (!asm_constant(a, "the count", &count))
        return false;
    if (count < 0 || count > 0x10000) {
        diag_error(&pos, "the count must be from 0 to 65536, not %ld", (long)count);
        return false;
    }
    if (!fill_arg(a, &fill))
        return false;
    asm_reserve(a, (uint32_t)count, fill, &pos);
    return true;
}

/* .align n[, fill]: pad to a multiple of n, a power of two */
static bool dir_align(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    int32_t n;
    int fill;
    if (!asm_constant(a, "the alignment", &n))
        return false;
    if (n < 1 || n > 0x10000 || (n & (n - 1)) != 0) {
        diag_error(&pos, "the alignment must be a power of two from 1 to $10000, not %ld",
                   (long)n);
        return false;
    }
    if (!fill_arg(a, &fill))
        return false;
    asm_align(a, (uint32_t)n, fill, &pos);
    return true;
}

/* .org addr: absolute addresses from `addr` on, in the current segment */
static bool dir_org(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    int32_t addr;
    if (!asm_constant(a, "the address", &addr))
        return false;
    if (addr < 0 || addr > 0xFFFF) {
        diag_error(&pos, "the address must be from 0 to $FFFF, not %ld", (long)addr);
        return false;
    }
    asm_org(a, (uint16_t)addr);
    return true;
}

/* .reloc: back to addresses relative to the segment */
static bool dir_reloc(Asm *a)
{
    if (!segments_allowed(a, ".reloc"))
        return false;
    asm_reloc(a);
    return true;
}

/* ---- Input files and modes ---- */

/*
 * A file name (a string) for .include or .incbin, found next to the files
 * being read or in one of `ndirs` `dirs`; NULL after reporting an error.
 * Caller frees.
 */
static char *file_arg(Asm *a, const char *what, const char *const *dirs, size_t ndirs)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_STRING) {
        asm_expected(a, "file name (a string)");
        return NULL;
    }
    const char *name = strpool_str(&a->pool, t->str);
    char *path = input_find(&a->input, dirs, ndirs, name);
    if (!path)
        diag_error(&t->pos, "%s '%s' not found", what, name);
    asm_advance(a);
    return path;
}

/* .include "file": read the file's lines next */
static bool dir_include(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    char *path = file_arg(a, "include file", a->opt.include_dirs, a->opt.ninclude_dirs);
    if (!path)
        return false;
    /*
     * The rest of the line must be empty; the included file's tokens come
     * after its end. (Nothing has looked past it yet.)
     */
    TokenKind k = asm_cur(a)->kind;
    if (k != TOK_EOL && k != TOK_EOF) {
        free(path);
        return true; /* the caller reports what follows */
    }
    if (a->input.nfiles >= INPUT_MAX_FILES) {
        diag_error(&pos, "includes are nested more than %d deep", INPUT_MAX_FILES);
        free(path);
        return false;
    }
    StrBuf text = STRBUF_INIT;
    bool ok = read_file(path, &text);
    if (ok) {
        input_push(&a->input, path, sb_cstr(&text), text.len);
        dbg_file(&a->dbg, srcfile_add(path), text.len);
    }
    sb_free(&text);
    free(path);
    return ok;
}

/* .incbin "file"[, start[, size]]: the file's bytes */
static bool dir_incbin(Asm *a)
{
    char *path = file_arg(a, "file", a->opt.bin_include_dirs, a->opt.nbin_include_dirs);
    if (!path)
        return false;
    StrBuf data = STRBUF_INIT;
    bool ok = read_file(path, &data);
    if (ok)
        dbg_file(&a->dbg, srcfile_add(path), data.len);
    free(path);
    size_t start = 0, size = data.len;
    for (int i = 0; ok && i < 2 && asm_cur(a)->kind == TOK_COMMA; i++) {
        asm_advance(a);
        SrcPos at = asm_cur(a)->pos;
        int32_t v;
        size_t limit = i == 0 ? data.len : data.len - start;
        if (!asm_constant(a, i == 0 ? "the start" : "the size", &v)) {
            ok = false;
        } else if (v < 0 || (uint32_t)v > limit) {
            diag_error(&at, "the %s must be from 0 to %lu (the file has %lu bytes), not %ld",
                       i == 0 ? "start" : "size", (unsigned long)limit,
                       (unsigned long)data.len, (long)v);
            ok = false;
        } else if (i == 0) {
            start = (size_t)v;
            size = data.len - start;
        } else {
            size = (size_t)v;
        }
    }
    if (ok) {
        const uint8_t *bytes = (const uint8_t *)sb_cstr(&data);
        for (size_t i = 0; i < size; i++)
            asm_emit_byte(a, bytes[start + i]);
    }
    sb_free(&data);
    return ok;
}

/* .code, .rodata, .data, .bss: shortcuts for .segment */
static bool shortcut(Asm *a, const char *directive, const char *name)
{
    if (!segments_allowed(a, directive))
        return false;
    return asm_switch_segment(a, strpool_intern(&a->pool, name), SYM_SIZE_NONE, &a->dir_pos);
}

static bool dir_code(Asm *a)
{
    return shortcut(a, ".code", "CODE");
}

static bool dir_rodata(Asm *a)
{
    return shortcut(a, ".rodata", "RODATA");
}

static bool dir_data(Asm *a)
{
    return shortcut(a, ".data", "DATA");
}

static bool dir_bss(Asm *a)
{
    return shortcut(a, ".bss", "BSS");
}

/* .pushseg: save the current segment */
static bool dir_pushseg(Asm *a)
{
    if (a->nseg_stack == ASM_SEG_STACK) {
        diag_error(&a->dir_pos, "'.pushseg' can save at most %d segments", ASM_SEG_STACK);
        return false;
    }
    AsmPushed *p = &a->seg_stack[a->nseg_stack++];
    p->seg = a->cur_seg;
    p->pos = a->dir_pos;
    return true;
}

/* .popseg: continue in the segment the last .pushseg saved */
static bool dir_popseg(Asm *a)
{
    if (a->nseg_stack == 0) {
        diag_error(&a->dir_pos, "'.popseg' without '.pushseg'");
        return false;
    }
    a->cur_seg = a->seg_stack[--a->nseg_stack].seg;
    return true;
}

/* .pushcpu: save the CPU .setcpu selected */
static bool dir_pushcpu(Asm *a)
{
    if (a->ncpu_stack == ASM_CPU_STACK) {
        diag_error(&a->dir_pos, "'.pushcpu' can save at most %d CPUs", ASM_CPU_STACK);
        return false;
    }
    AsmPushed *p = &a->cpu_stack[a->ncpu_stack++];
    p->cpu = a->opt.cpu;
    p->pos = a->dir_pos;
    return true;
}

/* .popcpu: select the CPU the last .pushcpu saved */
static bool dir_popcpu(Asm *a)
{
    if (a->ncpu_stack == 0) {
        diag_error(&a->dir_pos, "'.popcpu' without '.pushcpu'");
        return false;
    }
    a->opt.cpu = a->cpu_stack[--a->ncpu_stack].cpu;
    return true;
}

void directive_end_input(Asm *a)
{
    /* Warnings, as in ca65: one for each stack, at its latest entry. */
    if (a->nseg_stack > 0)
        diag_warning(&a->seg_stack[a->nseg_stack - 1].pos, "this '.pushseg' has no '.popseg'");
    if (a->ncpu_stack > 0)
        diag_warning(&a->cpu_stack[a->ncpu_stack - 1].pos, "this '.pushcpu' has no '.popcpu'");
    if (a->ncharmap_stack > 0)
        diag_warning(&a->charmap_stack[a->ncharmap_stack - 1].pos,
                     "this '.pushcharmap' has no '.popcharmap'");
}

/* .setcpu "6809" or "6309" */
static bool dir_setcpu(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_STRING) {
        asm_expected(a, "CPU name (a string)");
        return false;
    }
    const char *name = strpool_str(&a->pool, t->str);
    if (strcmp(name, "6809") == 0) {
        a->opt.cpu = CPU_6809;
    } else if (strcmp(name, "6309") == 0) {
        a->opt.cpu = CPU_6309;
    } else {
        diag_error(&t->pos, "unknown CPU '%s' (use \"6809\" or \"6309\")", name);
        return false;
    }
    asm_advance(a);
    return true;
}

/*
 * An option's setting: `+`, `-`, `on` or `off`, or (at the end of the
 * line or before a comma) nothing, which is on. False after reporting
 * anything else.
 */
static bool on_off(Asm *a, bool *on)
{
    const Token *t = asm_cur(a);
    *on = true;
    if (t->kind == TOK_PLUS || t->kind == TOK_MINUS) {
        *on = t->kind == TOK_PLUS;
    } else if (t->kind == TOK_IDENT && (same_name(strpool_str(&a->pool, t->str), "on") ||
                                        same_name(strpool_str(&a->pool, t->str), "off"))) {
        *on = same_name(strpool_str(&a->pool, t->str), "on");
    } else if (asm_at_end(a) || t->kind == TOK_COMMA) {
        return true;
    } else {
        asm_expected(a, "'+', '-', 'on' or 'off'");
        return false;
    }
    asm_advance(a);
    return true;
}

/* .feature name [+|-|on|off][, ...]: see asm_set_feature */
static bool dir_feature(Asm *a)
{
    for (;;) {
        const Token *t = asm_cur(a);
        if (t->kind != TOK_IDENT) {
            asm_expected(a, "feature name");
            return false;
        }
        const char *name = strpool_str(&a->pool, t->str);
        SrcPos pos = t->pos;
        asm_advance(a);
        bool on;
        if (!on_off(a, &on))
            return false;
        switch (asm_set_feature(&a->opt, name, on)) {
        case ASM_FEATURE_SET:
            break;
        case ASM_FEATURE_UNKNOWN:
            diag_error(&pos, "ca69 has no feature '%s'", name);
            return false;
        case ASM_FEATURE_FIXED:
            diag_error(&pos, "org_per_seg can't be turned off: each segment has its own "
                       "'.org'");
            return false;
        case ASM_FEATURE_IGNORED:
            diag_warning(&pos, "the feature addrsize does nothing: '.addrsize' always works");
            break;
        }
        a->ep.lt_gt_bytes = a->opt.lt_gt_bytes;
        a->ep.loose_char_term = a->opt.scan.loose_char_term;
        if (asm_cur(a)->kind != TOK_COMMA)
            return true;
        asm_advance(a);
    }
}

/* .case [+|-|on|off]: whether names are case-sensitive (on); off upper-cases them */
static bool dir_case(Asm *a)
{
    bool on;
    if (!on_off(a, &on))
        return false;
    a->opt.scan.ignore_case = !on;
    return true;
}

/* .linecont [+|-|on|off]: the feature line_continuations */
static bool dir_linecont(Asm *a)
{
    return on_off(a, &a->opt.scan.line_continuations);
}

/* .localchar '@' or '?': the character that starts cheap locals */
static bool dir_localchar(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_CHAR) {
        asm_expected(a, "character constant ('@' or '?')");
        return false;
    }
    if (t->value != '@' && t->value != '?') {
        diag_error(&t->pos, "cheap locals can start only with '@' or '?'");
        return false;
    }
    a->opt.scan.local_char = (char)t->value;
    asm_advance(a);
    return true;
}

/* ---- The character map ---- */

/* .charmap index, code: strings and character constants give `code` for character `index` */
static bool dir_charmap(Asm *a)
{
    int32_t v[2];
    for (int i = 0; i < 2; i++) {
        if (i == 1) {
            if (asm_cur(a)->kind != TOK_COMMA) {
                asm_expected(a, "','");
                return false;
            }
            asm_advance(a);
        }
        SrcPos pos = asm_cur(a)->pos;
        if (!asm_constant(a, i == 0 ? "the character" : "its code", &v[i]))
            return false;
        if (v[i] < 0 || v[i] > 255) {
            diag_error(&pos, "%s %ld isn't from 0 to 255", i == 0 ? "the character" : "the code",
                       (long)v[i]);
            return false;
        }
    }
    a->charmap[v[0]] = (uint8_t)v[1];
    return true;
}

/* .pushcharmap: save the character map */
static bool dir_pushcharmap(Asm *a)
{
    if (a->ncharmap_stack == ASM_CHARMAP_STACK) {
        diag_error(&a->dir_pos, "'.pushcharmap' can save at most %d maps", ASM_CHARMAP_STACK);
        return false;
    }
    AsmCharmap *p = &a->charmap_stack[a->ncharmap_stack++];
    memcpy(p->map, a->charmap, sizeof p->map);
    p->pos = a->dir_pos;
    return true;
}

/* .popcharmap: restore the map the last .pushcharmap saved */
static bool dir_popcharmap(Asm *a)
{
    if (a->ncharmap_stack == 0) {
        diag_error(&a->dir_pos, "'.popcharmap' without '.pushcharmap'");
        return false;
    }
    memcpy(a->charmap, a->charmap_stack[--a->ncharmap_stack].map, sizeof a->charmap);
    return true;
}

/* ---- The direct page ---- */

/*
 * .setdp page (0 to 255, a constant known here) or .setdp "SEG" (a
 * segment, whose page the linker knows)
 */
static bool dir_setdp(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind == TOK_STRING) {
        const char *seg = strpool_str(&a->pool, t->str);
        if (!valid_segment_name(seg)) {
            diag_error(&t->pos, "'%s' is not a valid segment name", seg);
            return false;
        }
        asm_setdp_segment(a, t->str, &t->pos);
        asm_advance(a);
        return true;
    }
    SrcPos pos = t->pos;
    int32_t page;
    if (!asm_constant(a, "the direct page", &page))
        return false;
    if (page < 0 || page > 255) {
        diag_error(&pos, "direct page %ld isn't from 0 to 255 (a page number: $20 for "
                   "$2000-$20FF)", (long)page);
        return false;
    }
    asm_setdp_page(a, (uint8_t)page);
    return true;
}

/* ---- Messages ---- */

/* The message of .error, .warning or .out (a string); NULL after an error. */
static const char *message_arg(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_STRING) {
        asm_expected(a, "message (a string)");
        return NULL;
    }
    const char *msg = strpool_str(&a->pool, t->str);
    asm_advance(a);
    return msg;
}

/* .error "message": an error at the directive */
static bool dir_error(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    const char *msg = message_arg(a);
    if (msg)
        diag_error(&pos, "%s", msg);
    return msg != NULL;
}

/* .warning "message": a warning at the directive */
static bool dir_warning(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    const char *msg = message_arg(a);
    if (msg)
        diag_warning(&pos, "%s", msg);
    return msg != NULL;
}

/* .fatal "message": an error at the directive, after which nothing is read */
static bool dir_fatal(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    const char *msg = message_arg(a);
    if (!msg)
        return false;
    diag_error(&pos, "%s", msg);
    a->stop = ASM_STOP_FATAL;
    return true;
}

/*
 * .end: the input ends here, in a file it includes or a macro it calls
 * too. As in ca65, the rest of the line is ignored (`.end start`, as
 * other assemblers write it).
 */
static bool dir_end(Asm *a)
{
    while (!asm_at_end(a))
        asm_advance(a);
    a->stop = ASM_STOP_END;
    return true;
}

/* .debuginfo [+|-|on|off]: as -g; the last one decides */
static bool dir_debuginfo(Asm *a)
{
    bool on;
    if (!on_off(a, &on))
        return false;
    a->opt.debug_info = on;
    return true;
}

/*
 * .assert expr, action[, "message"], where the action is error, warning,
 * lderror or ldwarning, in any case.
 */
static bool dir_assert(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    Expr *e = asm_parse_expr(a);
    if (!e)
        return false;
    if (asm_cur(a)->kind != TOK_COMMA) {
        asm_expected(a, "','");
        expr_free(e);
        return false;
    }
    asm_advance(a);
    static const struct {
        const char *name;
        bool warning;
        bool link_only;
    } actions[] = {
        { "error", false, false },
        { "warning", true, false },
        { "lderror", false, true },
        { "ldwarning", true, true },
    };
    const Token *t = asm_cur(a);
    const char *name = t->kind == TOK_IDENT ? strpool_str(&a->pool, t->str) : "";
    size_t k = 0;
    while (k < sizeof actions / sizeof actions[0] && !same_name(name, actions[k].name))
        k++;
    if (k == sizeof actions / sizeof actions[0]) {
        asm_expected(a, "assertion action (error, warning, lderror or ldwarning)");
        expr_free(e);
        return false;
    }
    asm_advance(a);
    bool has_message = false;
    StrId message = 0;
    if (asm_cur(a)->kind == TOK_COMMA) {
        asm_advance(a);
        t = asm_cur(a);
        if (t->kind != TOK_STRING) {
            asm_expected(a, "message (a string)");
            expr_free(e);
            return false;
        }
        has_message = strpool_len(&a->pool, t->str) > 0;
        message = t->str;
        asm_advance(a);
    }
    asm_add_assert(a, e, &pos, actions[k].warning, actions[k].link_only, has_message, message);
    return true;
}

/* .out "message": print the message */
static bool dir_out(Asm *a)
{
    const char *msg = message_arg(a);
    if (msg)
        printf("%s\n", msg);
    return msg != NULL;
}

/* ---- The listing ---- */

/* .list [on|off|+|-]: show the lines that follow in the listing, or not */
static bool dir_list(Asm *a)
{
    const Token *t = asm_cur(a);
    bool on;
    if (t->kind == TOK_EOL || t->kind == TOK_EOF) {
        on = true; /* as in ca65 */
    } else if (t->kind == TOK_PLUS || t->kind == TOK_MINUS) {
        on = t->kind == TOK_PLUS;
    } else if (t->kind == TOK_IDENT && (same_name(strpool_str(&a->pool, t->str), "on") ||
                                        same_name(strpool_str(&a->pool, t->str), "off"))) {
        on = same_name(strpool_str(&a->pool, t->str), "on");
    } else {
        asm_expected(a, "'on', 'off', '+' or '-'");
        return false;
    }
    if (t->kind != TOK_EOL && t->kind != TOK_EOF)
        asm_advance(a);
    if (on) {
        listing_enable(&a->list);
    } else if (!listing_disable(&a->list)) {
        diag_error(&a->dir_pos, "'.list off' when the listing is already off");
        return false;
    }
    return true;
}

/* .listbytes n|unlimited: list at most n bytes (4 to 255) a line from here on */
static bool dir_listbytes(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind == TOK_IDENT && same_name(strpool_str(&a->pool, t->str), "unlimited")) {
        asm_advance(a);
        a->list.limit = 0;
        return true;
    }
    SrcPos pos = t->pos;
    int32_t n;
    if (!asm_constant(a, "the byte count", &n))
        return false;
    if (n < 4 || n > 255) {
        diag_error(&pos, "the byte count must be from 4 to 255 (or 'unlimited'), not %ld",
                   (long)n);
        return false;
    }
    a->list.limit = (uint32_t)n;
    return true;
}

/* .pagelength n (32 to 127) or .pagelength unlimited: the listing's pages */
static bool dir_pagelength(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind == TOK_IDENT && same_name(strpool_str(&a->pool, t->str), "unlimited")) {
        asm_advance(a);
        a->list.page_length = 0;
        return true;
    }
    SrcPos pos = t->pos;
    int32_t n;
    if (!asm_constant(a, "the page length", &n))
        return false;
    if (n < LISTING_MIN_PAGE || n > LISTING_MAX_PAGE) {
        diag_error(&pos, "the page length must be from %d to %d (or 'unlimited'), not %ld",
                   LISTING_MIN_PAGE, LISTING_MAX_PAGE, (long)n);
        return false;
    }
    a->list.page_length = (uint32_t)n;
    return true;
}

/* ---- Macros ---- */

/* .macro name [param, ...] ... .endmacro */
static bool dir_macro(Asm *a)
{
    SrcPos pos = a->dir_pos;
    return macro_define(a, &pos);
}

/* .endmacro, .local: only in a macro body, where .macro takes them */
static bool dir_endmacro(Asm *a)
{
    diag_error(&a->dir_pos, "'.endmacro' without '.macro'");
    return false;
}

static bool dir_local(Asm *a)
{
    diag_error(&a->dir_pos, "'.local' can only be used in a macro body");
    return false;
}

/* .exitmacro */
static bool dir_exitmacro(Asm *a)
{
    SrcPos pos = a->dir_pos;
    return macro_exit(a, &pos);
}

/* .delmacro name */
static bool dir_delmacro(Asm *a)
{
    return macro_delete(a);
}

/* .repeat count[, name] ... .endrepeat */
static bool dir_repeat(Asm *a)
{
    SrcPos pos = a->dir_pos;
    return macro_repeat(a, &pos);
}

static bool dir_endrepeat(Asm *a)
{
    diag_error(&a->dir_pos, "'.endrepeat' without '.repeat'");
    return false;
}

/* .define name[(param, ...)] tokens; .undefine name (read with defs_off) */
static bool dir_define(Asm *a)
{
    return define_define(a);
}

static bool dir_undefine(Asm *a)
{
    return define_undefine(a);
}

/* ---- Scopes ---- */

/* .proc name */
static bool dir_proc(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "name of the .proc");
        return false;
    }
    StrId name = t->str;
    SrcPos pos = t->pos;
    asm_advance(a);
    asm_open_scope(a, name, true, &pos);
    return true;
}

/* .scope [name] */
static bool dir_scope(Asm *a)
{
    const Token *t = asm_cur(a);
    StrId name = 0;
    SrcPos pos = a->dir_pos;
    if (t->kind == TOK_IDENT) {
        name = t->str;
        pos = t->pos;
        asm_advance(a);
    }
    asm_open_scope(a, name, false, &pos);
    return true;
}

/* .endproc, .endscope */
static bool dir_endproc(Asm *a)
{
    SrcPos pos = a->dir_pos;
    return asm_close_scope(a, true, &pos);
}

static bool dir_endscope(Asm *a)
{
    SrcPos pos = a->dir_pos;
    return asm_close_scope(a, false, &pos);
}

/* .referto name (.refto): count `name` as referenced, as a use would */
static bool dir_referto(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    SymRefSyntax ref;
    if (!expr_parse_name(&a->ep, &ref))
        return false;
    asm_refer_to(a, &ref, &pos);
    return true;
}

/* ---- Structures (structs.c) ---- */

static bool dir_struct(Asm *a)
{
    return struct_open(a, FRAME_STRUCT);
}

static bool dir_union(Asm *a)
{
    return struct_open(a, FRAME_UNION);
}

static bool dir_enum(Asm *a)
{
    return struct_open(a, FRAME_ENUM);
}

static bool dir_endstruct(Asm *a)
{
    return struct_unexpected_end(a, FRAME_STRUCT);
}

static bool dir_endunion(Asm *a)
{
    return struct_unexpected_end(a, FRAME_UNION);
}

static bool dir_endenum(Asm *a)
{
    return struct_unexpected_end(a, FRAME_ENUM);
}

static const struct {
    const char *name; /* lower case */
    DirectiveFn fn;
} directives[] = {
    { ".addr", dir_word },
    { ".align", dir_align },
    { ".asciiz", dir_asciiz },
    { ".assert", dir_assert },
    { ".bss", dir_bss },
    { ".byt", dir_byte },
    { ".byte", dir_byte },
    { ".case", dir_case },
    { ".charmap", dir_charmap },
    { ".code", dir_code },
    { ".data", dir_data },
    { ".dbyt", dir_word },
    { ".debuginfo", dir_debuginfo },
    { ".define", dir_define },
    { ".delmac", dir_delmacro },
    { ".delmacro", dir_delmacro },
    { ".dword", dir_dword },
    { ".end", dir_end },
    { ".endenum", dir_endenum },
    { ".endmac", dir_endmacro },
    { ".endproc", dir_endproc },
    { ".endrep", dir_endrepeat },
    { ".endrepeat", dir_endrepeat },
    { ".endscope", dir_endscope },
    { ".endstruct", dir_endstruct },
    { ".endunion", dir_endunion },
    { ".endmacro", dir_endmacro },
    { ".enum", dir_enum },
    { ".error", dir_error },
    { ".exitmac", dir_exitmacro },
    { ".exitmacro", dir_exitmacro },
    { ".export", dir_export },
    { ".exportdp", dir_exportdp },
    { ".fatal", dir_fatal },
    { ".feature", dir_feature },
    { ".forceimport", dir_forceimport },
    { ".global", dir_global },
    { ".globaldp", dir_globaldp },
    { ".hibytes", dir_hibytes },
    { ".import", dir_import },
    { ".importdp", dir_importdp },
    { ".incbin", dir_incbin },
    { ".include", dir_include },
    { ".linecont", dir_linecont },
    { ".list", dir_list },
    { ".listbytes", dir_listbytes },
    { ".literal", dir_literal },
    { ".lobytes", dir_lobytes },
    { ".local", dir_local },
    { ".localchar", dir_localchar },
    { ".mac", dir_macro },
    { ".macro", dir_macro },
    { ".org", dir_org },
    { ".out", dir_out },
    { ".pagelen", dir_pagelength },
    { ".pagelength", dir_pagelength },
    { ".popcharmap", dir_popcharmap },
    { ".popcpu", dir_popcpu },
    { ".popseg", dir_popseg },
    { ".proc", dir_proc },
    { ".pushcharmap", dir_pushcharmap },
    { ".pushcpu", dir_pushcpu },
    { ".pushseg", dir_pushseg },
    { ".referto", dir_referto },
    { ".refto", dir_referto },
    { ".reloc", dir_reloc },
    { ".repeat", dir_repeat },
    { ".res", dir_res },
    { ".rodata", dir_rodata },
    { ".scope", dir_scope },
    { ".segment", dir_segment },
    { ".setcpu", dir_setcpu },
    { ".setdp", dir_setdp },
    { ".struct", dir_struct },
    { ".tag", struct_tag },
    { ".undef", dir_undefine },
    { ".undefine", dir_undefine },
    { ".union", dir_union },
    { ".warning", dir_warning },
    { ".word", dir_word },
};

bool directive_assemble(Asm *a)
{
    Token name = *asm_cur(a);
    if (cond_is_directive(a, &name))
        return cond_directive(a);
    const char *text = strpool_str(&a->pool, name.str);
    for (size_t i = 0; i < sizeof directives / sizeof directives[0]; i++) {
        if (same_name(text, directives[i].name)) {
            a->dir_pos = name.pos;
            /*
             * The name after `.define` and `.undefine` isn't replaced.
             * (Nothing peeks past a directive's name before it runs.)
             */
            bool fn_define = directives[i].fn == dir_define || directives[i].fn == dir_undefine;
            a->defs_off = fn_define;
            asm_advance(a);
            a->defs_off = false;
            return directives[i].fn(a);
        }
    }
    diag_error(&name.pos, "unknown or unsupported directive '%s'", text);
    return false;
}
