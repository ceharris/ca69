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

static const struct {
    const char *name; /* lower case */
    DirectiveFn fn;
} directives[] = {
    { ".export", dir_export },
    { ".import", dir_import },
    { ".segment", dir_segment },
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
