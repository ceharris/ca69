#include "ca69/directive.h"

#include "ca69/scanner.h"
#include "common/diag.h"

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

/* .segment "NAME" */
static bool dir_segment(Asm *a)
{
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
    asm_advance(a);
    if (asm_cur(a)->kind == TOK_COLON) {
        diag_error(&asm_cur(a)->pos, "segment attributes are not supported yet");
        return false;
    }
    asm_switch_segment(a, id);
    return true;
}

/* name[, name...]: call `each` for every name. */
static bool name_list(Asm *a, void (*each)(SymTab *t, StrId name, const SrcPos *pos))
{
    for (;;) {
        const Token *t = asm_cur(a);
        if (t->kind != TOK_IDENT) {
            asm_expected(a, "symbol name");
            return false;
        }
        each(&a->syms, t->str, &t->pos);
        asm_advance(a);
        if (asm_cur(a)->kind != TOK_COMMA)
            return true;
        asm_advance(a);
    }
}

/* .import name[, name...] */
static bool dir_import(Asm *a)
{
    return name_list(a, symtab_import);
}

/* .export name[, name...] */
static bool dir_export(Asm *a)
{
    return name_list(a, symtab_export);
}

/* ---- Data ---- */

/* Emit the bytes of a string, as written. */
static void emit_string(Asm *a, StrId str)
{
    const char *s = strpool_str(&a->pool, str);
    size_t len = strpool_len(&a->pool, str);
    for (size_t i = 0; i < len; i++)
        asm_emit_byte(a, (uint8_t)s[i]);
}

/*
 * value[, value...]: emit each value as an operand of `size`, after
 * applying the unary operator `op` (OP_COUNT for none). If `strings`, a
 * value can also be a string, which gives its characters' bytes.
 */
static bool value_list(Asm *a, OperandSize size, ExprOp op, bool strings)
{
    for (;;) {
        asm_mark_pc(a);
        const Token *t = asm_cur(a);
        if (strings && t->kind == TOK_STRING) {
            emit_string(a, t->str);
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
    return value_list(a, OSIZE_BYTE, OP_COUNT, true);
}

/* .word, .addr, .dbyt value[, ...]: 16-bit big-endian words */
static bool dir_word(Asm *a)
{
    return value_list(a, OSIZE_WORD, OP_COUNT, false);
}

/* .dword value[, ...]: 32-bit big-endian values */
static bool dir_dword(Asm *a)
{
    return value_list(a, OSIZE_LONG, OP_COUNT, false);
}

/* .lobytes value[, ...]: the low byte of each */
static bool dir_lobytes(Asm *a)
{
    return value_list(a, OSIZE_BYTE, OP_LOBYTE, false);
}

/* .hibytes value[, ...]: the high byte of each */
static bool dir_hibytes(Asm *a)
{
    return value_list(a, OSIZE_BYTE, OP_HIBYTE, false);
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
        emit_string(a, t->str);
        asm_advance(a);
        if (asm_cur(a)->kind != TOK_COMMA)
            break;
        asm_advance(a);
    }
    asm_emit_byte(a, 0);
    return true;
}

static const struct {
    const char *name; /* lower case */
    DirectiveFn fn;
} directives[] = {
    { ".addr", dir_word },
    { ".asciiz", dir_asciiz },
    { ".byt", dir_byte },
    { ".byte", dir_byte },
    { ".dbyt", dir_word },
    { ".dword", dir_dword },
    { ".export", dir_export },
    { ".hibytes", dir_hibytes },
    { ".import", dir_import },
    { ".lobytes", dir_lobytes },
    { ".segment", dir_segment },
    { ".word", dir_word },
};

/* Compare a directive name, ignoring case, with a lower-case one. */
static bool same_name(const char *text, const char *lower)
{
    for (; *text && *lower; text++, lower++) {
        char c = *text >= 'A' && *text <= 'Z' ? (char)(*text - 'A' + 'a') : *text;
        if (c != *lower)
            return false;
    }
    return *text == *lower;
}

bool directive_assemble(Asm *a)
{
    Token name = *asm_cur(a);
    const char *text = strpool_str(&a->pool, name.str);
    for (size_t i = 0; i < sizeof directives / sizeof directives[0]; i++) {
        if (same_name(text, directives[i].name)) {
            asm_advance(a);
            return directives[i].fn(a);
        }
    }
    diag_error(&name.pos, "unknown or unsupported directive '%s'", text);
    return false;
}
