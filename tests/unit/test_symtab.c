/* Tests for the symbol table (symtab). */

#include <stdlib.h>
#include <string.h>

#include "ca69/symtab.h"
#include "common/diag.h"
#include "common/mem.h"
#include "test.h"

static StrPool pool;
static SymTab tab;
static unsigned errors;
static char *last_error;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity < DIAG_ERROR)
        return;
    errors++;
    free(last_error);
    last_error = xstrdup(d->message);
}

static void setup(void)
{
    strpool_init(&pool);
    symtab_init(&tab, &pool);
    errors = 0;
    free(last_error);
    last_error = NULL;
    diag_set_sink(capture_sink, NULL);
}

static void teardown(void)
{
    diag_set_sink(NULL, NULL);
    symtab_free(&tab);
    strpool_free(&pool);
}

static SrcPos at(uint32_t line)
{
    SrcPos pos = { 1, line, 1 };
    return pos;
}

static StrId name(const char *s)
{
    return strpool_intern(&pool, s);
}

static uint32_t ref(const char *s, uint32_t line)
{
    SrcPos pos = at(line);
    return symtab_ref(&tab, name(s), &pos);
}

static Symbol *define(const char *s, SymKind kind, uint32_t line)
{
    SrcPos pos = at(line);
    return symtab_define(&tab, name(s), kind, &pos);
}

/* Define `s` as a pending constant: the sum of the named symbols. */
static void define_sum(const char *s, const char *a, const char *b, uint32_t line)
{
    Symbol *sym = define(s, SYM_EQUATE, line);
    SrcPos pos = at(line);
    Expr *e = expr_binary(pos, OP_ADD, expr_symbol(pos, ref(a, line)),
                          expr_symbol(pos, ref(b, line)));
    if (sym)
        sym->expr = e;
    else
        expr_free(e);
}

static void test_reference_then_define(void)
{
    setup();
    uint32_t h = ref("foo", 3);
    CHECK(h != 0);
    CHECK_INT_EQ(ref("foo", 5), h);
    CHECK_INT_EQ(symtab_find(&tab, name("foo")), h);
    CHECK_INT_EQ(symtab_find(&tab, name("bar")), 0);
    CHECK_STR_EQ(symtab_name(&tab, h), "foo");

    int32_t v = 0;
    CHECK(!symtab_value(&tab, h, &v));

    Symbol *s = define("foo", SYM_LABEL, 7);
    CHECK(s != NULL);
    s->known = true;
    s->value = 0x1234;
    CHECK(symtab_value(&tab, h, &v));
    CHECK_INT_EQ(v, 0x1234);
    CHECK_INT_EQ(s->ref_pos.line, 3);
    CHECK_INT_EQ(s->def_pos.line, 7);

    symtab_check(&tab);
    CHECK_INT_EQ(errors, 0);
    teardown();
}

static void test_redefinition(void)
{
    setup();
    CHECK(define("foo", SYM_LABEL, 1) != NULL);
    CHECK(define("foo", SYM_EQUATE, 2) == NULL);
    CHECK_INT_EQ(errors, 1);
    CHECK_STR_EQ(last_error, "'foo' is already defined");
    teardown();
}

static void test_pending_constant(void)
{
    setup();
    define_sum("c", "a", "b", 1);
    uint32_t c = symtab_find(&tab, name("c"));
    int32_t v = 0;
    CHECK(!symtab_value(&tab, c, &v));

    Symbol *a = define("a", SYM_EQUATE, 2);
    a->known = true;
    a->value = 2;
    Symbol *b = define("b", SYM_LABEL, 3);
    b->known = true;
    b->value = 40;
    CHECK(symtab_value(&tab, c, &v));
    CHECK_INT_EQ(v, 42);
    CHECK(symtab_get(&tab, c)->expr == NULL);

    symtab_check(&tab);
    CHECK_INT_EQ(errors, 0);
    teardown();
}

static void test_undefined(void)
{
    setup();
    define_sum("c", "a", "a", 1);
    ref("b", 2);
    symtab_check(&tab);
    CHECK_INT_EQ(errors, 2);
    CHECK_STR_EQ(last_error, "undefined symbol 'b'");
    teardown();
}

static void test_circular(void)
{
    setup();
    define_sum("a", "b", "k", 1);
    define_sum("b", "a", "k", 2);
    define_sum("c", "a", "k", 3); /* depends on the cycle; not reported */
    Symbol *k = define("k", SYM_EQUATE, 4);
    k->known = true;
    int32_t v;
    CHECK(!symtab_value(&tab, symtab_find(&tab, name("a")), &v));
    symtab_check(&tab);
    CHECK_INT_EQ(errors, 2);
    CHECK_STR_EQ(last_error, "circular definition of 'b'");
    teardown();
}

/* Define `s` as a pending constant: a minus b. */
static void define_difference(const char *s, const char *a, const char *b, uint32_t line)
{
    Symbol *sym = define(s, SYM_EQUATE, line);
    SrcPos pos = at(line);
    sym->expr = expr_binary(pos, OP_SUB, expr_symbol(pos, ref(a, line)),
                            expr_symbol(pos, ref(b, line)));
}

static void test_relocatable_labels(void)
{
    setup();
    uint32_t seg = symtab_add_segment(&tab, name("CODE"), SYM_SIZE_ABSOLUTE);
    CHECK_INT_EQ(symtab_find(&tab, name("CODE")), 0); /* hidden */
    ExprValue v;
    CHECK_INT_EQ(symtab_eval(&tab, seg, &v), EVAL_OK);
    CHECK_INT_EQ(v.value, 0);
    CHECK_INT_EQ(v.nterms, 1);
    CHECK_INT_EQ(v.terms[0].base, seg);
    CHECK_INT_EQ(v.terms[0].coef, 1);

    Symbol *start = define("start", SYM_LABEL, 1);
    start->known = true;
    start->base = seg;
    start->value = 2;
    Symbol *end = define("end", SYM_LABEL, 2);
    end->known = true;
    end->base = seg;
    end->value = 7;
    uint32_t h = symtab_find(&tab, name("end"));
    CHECK_INT_EQ(symtab_eval(&tab, h, &v), EVAL_OK);
    CHECK_INT_EQ(v.value, 7);
    CHECK_INT_EQ(v.nterms, 1);
    CHECK_INT_EQ(v.terms[0].base, seg);
    int32_t c;
    CHECK(!symtab_value(&tab, h, &c)); /* not a constant */

    /* A difference within the segment is a constant, and is kept. */
    define_difference("size", "end", "start", 3);
    uint32_t size = symtab_find(&tab, name("size"));
    CHECK(symtab_value(&tab, size, &c));
    CHECK_INT_EQ(c, 5);
    CHECK(symtab_get(&tab, size)->expr == NULL);

    /* A relocatable value keeps its expression. */
    define_sum("after", "end", "size", 4);
    uint32_t after = symtab_find(&tab, name("after"));
    CHECK_INT_EQ(symtab_eval(&tab, after, &v), EVAL_OK);
    CHECK_INT_EQ(v.value, 12);
    CHECK_INT_EQ(v.nterms, 1);
    CHECK(symtab_get(&tab, after)->expr != NULL);

    symtab_check(&tab);
    CHECK_INT_EQ(errors, 0);
    teardown();
}

static void import_(const char *s, uint32_t line)
{
    SrcPos pos = at(line);
    symtab_import(&tab, name(s), SYM_SIZE_ABSOLUTE, false, &pos);
}

static void export_(const char *s, uint32_t line)
{
    SrcPos pos = at(line);
    symtab_export(&tab, name(s), SYM_SIZE_NONE, &pos);
}

static void test_imports_and_exports(void)
{
    setup();
    /* An imported symbol is a link-time base. */
    uint32_t f = ref("f", 1);
    import_("f", 2);
    import_("f", 3); /* importing twice is fine */
    ExprValue v;
    CHECK_INT_EQ(symtab_eval(&tab, f, &v), EVAL_OK);
    CHECK_INT_EQ(v.value, 0);
    CHECK_INT_EQ(v.nterms, 1);
    CHECK_INT_EQ(v.terms[0].base, f);
    CHECK_INT_EQ(symtab_get(&tab, f)->def_pos.line, 2);
    CHECK_INT_EQ(errors, 0);

    CHECK(define("f", SYM_LABEL, 4) == NULL);
    CHECK_STR_EQ(last_error, "'f' is imported, so it can't be defined here");
    define("g", SYM_LABEL, 5);
    import_("g", 6);
    CHECK_STR_EQ(last_error, "'g' is defined in this file, so it can't be imported");
    export_("f", 7);
    CHECK_STR_EQ(last_error, "'f' is imported, so it can't be exported");
    export_("h", 8);
    import_("h", 9);
    CHECK_STR_EQ(last_error, "'h' is exported, so it can't be imported");
    CHECK_INT_EQ(errors, 4);

    /* Exported symbols must be defined. */
    errors = 0;
    export_("g", 10);
    export_("g", 11);
    export_("never", 12);
    symtab_check(&tab);
    CHECK_INT_EQ(errors, 2); /* h and never */
    CHECK_STR_EQ(last_error, "exported symbol 'never' is never defined");
    CHECK(symtab_get(&tab, symtab_find(&tab, name("g")))->exported);
    CHECK_INT_EQ(symtab_get(&tab, symtab_find(&tab, name("g")))->export_pos.line, 10);
    teardown();
}

int main(void)
{
    diag_set_program("test_symtab");
    RUN_TEST(test_reference_then_define);
    RUN_TEST(test_redefinition);
    RUN_TEST(test_pending_constant);
    RUN_TEST(test_undefined);
    RUN_TEST(test_circular);
    RUN_TEST(test_relocatable_labels);
    RUN_TEST(test_imports_and_exports);
    free(last_error);
    return test_finish();
}
