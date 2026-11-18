/* Tests for the expression parser (exprparse) and evaluator (expr). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/exprparse.h"
#include "common/diag.h"
#include "common/mem.h"
#include "test.h"

/*
 * A mock symbol table: each distinct reference, rendered as text
 * ("a::b", "::c", "@x", ":+2"), gets a handle; values can be set by name.
 */
#define MAX_SYMS 32

typedef struct MockSyms {
    char *names[MAX_SYMS];
    bool known[MAX_SYMS];
    int32_t values[MAX_SYMS];
    uint32_t bases[MAX_SYMS]; /* value is bases[i] + values[i] if not 0 */
    bool link[MAX_SYMS];      /* known only at link time, not linear */
    size_t count;
    int32_t pc;
    bool pc_known;
} MockSyms;

static MockSyms syms;
static StrPool pool;
static unsigned errors;
static char *last_error;
static SrcPos last_error_pos;

static void reset(void)
{
    for (size_t i = 0; i < syms.count; i++)
        free(syms.names[i]);
    memset(&syms, 0, sizeof syms);
    errors = 0;
    free(last_error);
    last_error = NULL;
}

static uint32_t mock_lookup(const char *name)
{
    for (size_t i = 0; i < syms.count; i++) {
        if (strcmp(syms.names[i], name) == 0)
            return (uint32_t)(i + 1);
    }
    if (syms.count == MAX_SYMS)
        return 0;
    syms.names[syms.count++] = xstrdup(name);
    return (uint32_t)syms.count;
}

static void define(const char *name, int32_t value)
{
    uint32_t h = mock_lookup(name);
    syms.known[h - 1] = true;
    syms.values[h - 1] = value;
}

/* A symbol whose value is `offset` from the link-time base `base`. */
static void define_rel(const char *name, uint32_t base, int32_t offset)
{
    define(name, offset);
    syms.bases[mock_lookup(name) - 1] = base;
}

/* A symbol known only at link time whose value isn't a linear form. */
static void define_link(const char *name)
{
    syms.link[mock_lookup(name) - 1] = true;
}

static uint32_t mock_ref(void *ctx, const SymRefSyntax *ref, const SrcPos *pos)
{
    (void)ctx;
    (void)pos;
    StrBuf sb = STRBUF_INIT;
    if (ref->kind == SYMREF_UNNAMED) {
        sb_printf(&sb, ":%+d", ref->unnamed);
    } else {
        if (ref->rooted)
            sb_append(&sb, "::");
        for (size_t i = 0; i < ref->nparts; i++) {
            if (i > 0)
                sb_append(&sb, "::");
            sb_append(&sb, strpool_str(&pool, ref->parts[i]));
        }
    }
    uint32_t h = mock_lookup(sb_cstr(&sb));
    sb_free(&sb);
    return h;
}

static EvalStatus mock_value(void *ctx, uint32_t sym, ExprValue *value)
{
    (void)ctx;
    if (sym == 0 || sym > syms.count)
        return EVAL_UNKNOWN;
    if (syms.link[sym - 1])
        return EVAL_LINK;
    if (!syms.known[sym - 1])
        return EVAL_UNKNOWN;
    if (syms.bases[sym - 1])
        *value = expr_value_base(syms.bases[sym - 1], syms.values[sym - 1]);
    else
        *value = expr_value_const(syms.values[sym - 1]);
    return EVAL_OK;
}

static bool mock_pc(void *ctx, int32_t *value)
{
    (void)ctx;
    *value = syms.pc;
    return syms.pc_known;
}

static const char *mock_name(void *ctx, const Expr *leaf)
{
    (void)ctx;
    uint32_t sym = leaf->sym;
    if (leaf->kind != EXPR_SYMBOL)
        return NULL;
    return sym >= 1 && sym <= syms.count ? syms.names[sym - 1] : NULL;
}

/* Segment n is at address n * $1000. */
static EvalStatus mock_segment(void *ctx, uint32_t seg, ExprValue *value)
{
    (void)ctx;
    *value = expr_value_const((int32_t)seg * 0x1000);
    return EVAL_OK;
}

static const ExprEnv env = { mock_value, mock_pc, mock_segment, NULL };

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity < DIAG_ERROR)
        return;
    errors++;
    free(last_error);
    last_error = xstrdup(d->message);
    last_error_pos = d->pos;
}

/*
 * Parse `text` as one expression. *rest receives the kind of the token
 * after the expression.
 */
static Expr *parse_ex(const char *text, bool lt_gt_bytes, TokenKind *rest)
{
    Scanner s;
    TokenReader r;
    scanner_init(&s, &pool, srcfile_add("<expr>"), text, strlen(text));
    tokreader_init(&r, scanner_token_source, &s);
    ExprParser p = { &r,   &pool, lt_gt_bytes, mock_ref, NULL, NULL,  NULL,
                     NULL, NULL,  NULL,        NULL,     NULL, NULL, false, NULL };
    diag_set_sink(capture_sink, NULL);
    Expr *e = expr_parse(&p);
    diag_set_sink(NULL, NULL);
    if (rest)
        *rest = r.cur.kind;
    return e;
}

/* Parse text that must be a complete expression. */
static Expr *parse(const char *text)
{
    TokenKind rest;
    Expr *e = parse_ex(text, false, &rest);
    if (e && rest != TOK_EOL)
        test_fail_(__FILE__, __LINE__, "'%s': parse stopped at %s", text, token_kind_name(rest));
    return e;
}

static void check_value_(const char *text, bool lt_gt_bytes, int32_t expect, int line)
{
    TokenKind rest;
    Expr *e = parse_ex(text, lt_gt_bytes, &rest);
    if (!e) {
        test_fail_(__FILE__, line, "'%s': parse failed: %s", text,
                   last_error ? last_error : "?");
        return;
    }
    if (rest != TOK_EOL)
        test_fail_(__FILE__, line, "'%s': parse stopped at %s", text, token_kind_name(rest));
    int32_t v = 0;
    EvalStatus st = expr_eval(e, &env, false, &v);
    if (st != EVAL_OK)
        test_fail_(__FILE__, line, "'%s': evaluation status %d", text, (int)st);
    else if (v != expect)
        test_fail_(__FILE__, line, "'%s': got %ld, expected %ld", text, (long)v, (long)expect);
    expr_free(e);
}

#define CHECK_VALUE(text, expect) check_value_((text), false, (expect), __LINE__)
#define CHECK_BYTE_MODE_VALUE(text, expect) check_value_((text), true, (expect), __LINE__)

static void check_tree_(const char *text, const char *expect, int line)
{
    Expr *e = parse(text);
    if (!e) {
        test_fail_(__FILE__, line, "'%s': parse failed: %s", text,
                   last_error ? last_error : "?");
        return;
    }
    StrBuf sb = STRBUF_INIT;
    expr_print(&sb, e, mock_name, NULL);
    if (strcmp(sb_cstr(&sb), expect) != 0)
        test_fail_(__FILE__, line, "'%s': got %s, expected %s", text, sb_cstr(&sb), expect);
    sb_free(&sb);
    expr_free(e);
}

#define CHECK_TREE(text, expect) check_tree_((text), (expect), __LINE__)

/* The text must fail to parse with an error containing `fragment`. */
static void check_parse_error_(const char *text, bool lt_gt_bytes, const char *fragment, int line)
{
    errors = 0;
    Expr *e = parse_ex(text, lt_gt_bytes, NULL);
    if (e) {
        test_fail_(__FILE__, line, "'%s': parsed, expected an error", text);
        expr_free(e);
        return;
    }
    if (errors == 0 || !last_error || !strstr(last_error, fragment))
        test_fail_(__FILE__, line, "'%s': got error \"%s\", expected one containing \"%s\"",
                   text, last_error ? last_error : "(none)", fragment);
}

#define CHECK_PARSE_ERROR(text, fragment) check_parse_error_((text), false, (fragment), __LINE__)

/* ---- tests ---- */

static void test_literals(void)
{
    reset();
    CHECK_VALUE("0", 0);
    CHECK_VALUE("123", 123);
    CHECK_VALUE("$FF", 255);
    CHECK_VALUE("%1010", 10);
    CHECK_VALUE("0FFh", 255);
    CHECK_VALUE("'A'", 65);
    CHECK_VALUE("$7FFFFFFF", INT32_MAX);
    CHECK_VALUE("$FFFFFFFF", -1);
    CHECK_VALUE("$80000000", INT32_MIN);
}

static void test_precedence(void)
{
    reset();
    CHECK_TREE("1+2*3", "(+ 1 (* 2 3))");
    CHECK_TREE("1*2+3", "(+ (* 1 2) 3)");
    CHECK_VALUE("1+2*3", 7);
    CHECK_VALUE("(1+2)*3", 9);
    /* & ^ << >> bind like *, | binds like + */
    CHECK_TREE("1|2&3", "(| 1 (& 2 3))");
    CHECK_TREE("2+3<<1", "(+ 2 (<< 3 1))");
    CHECK_VALUE("2+3<<1", 8);
    CHECK_TREE("1^2|3", "(| (^ 1 2) 3)");
    /* comparisons below arithmetic, && below comparisons, || below && */
    CHECK_TREE("1+1=2", "(= (+ 1 1) 2)");
    CHECK_TREE("1=1 && 2>1 || 0", "(|| (&& (= 1 1) (> 2 1)) 0)");
    CHECK_TREE("1 .xor 0 && 1", "(&& (.xor 1 0) 1)");
    CHECK_VALUE("1=1 && 2>1", 1);
    /* ! is lowest and applies to the whole expression */
    CHECK_TREE("!1=0", "(! (= 1 0))");
    CHECK_TREE("!0 || 0", "(! (|| 0 0))");
    CHECK_TREE(".not 1 && 1", "(! (&& 1 1))");
    CHECK_VALUE("!1=0", 1);
    CHECK_VALUE("!!7", 1);
}

static void test_associativity(void)
{
    reset();
    CHECK_TREE("10-3-2", "(- (- 10 3) 2)");
    CHECK_VALUE("10-3-2", 5);
    CHECK_VALUE("100/10/5", 2);
    CHECK_VALUE("1<2<3", 1); /* (1<2)<3 = 1<3 */
}

static void test_unary(void)
{
    reset();
    CHECK_VALUE("-5", -5);
    CHECK_VALUE("--5", 5);
    CHECK_VALUE("+5", 5);
    CHECK_VALUE("~0", -1);
    CHECK_VALUE(".bitnot $0F", -16);
    CHECK_VALUE("-$80000000", INT32_MIN); /* wraps */
    CHECK_VALUE("^$123456", 0x12);
    CHECK_TREE("-2*3", "(* (neg 2) 3)");
}

static void test_arithmetic_edges(void)
{
    reset();
    CHECK_VALUE("$7FFFFFFF+1", INT32_MIN);
    CHECK_VALUE("$80000000-1", INT32_MAX);
    CHECK_VALUE("$10000*$10000", 0);
    CHECK_VALUE("-7/2", -3);
    CHECK_VALUE("-7 .mod 2", -1);
    CHECK_VALUE("$80000000/-1", INT32_MIN);
    CHECK_VALUE("$80000000 .mod -1", 0);
    CHECK_VALUE("1<<31", INT32_MIN);
    CHECK_VALUE("1<<32", 0);
    CHECK_VALUE("-8>>1", -4);
    CHECK_VALUE("-1>>40", -1);
    CHECK_VALUE("8>>40", 0);
    CHECK_VALUE("1<<-1", 0);
    CHECK_VALUE("8>>-1", 16);
    CHECK_VALUE("-1<0", 1);
    CHECK_VALUE("$FFFFFFFF<0", 1);
    CHECK_VALUE("5 && 7", 1);
    CHECK_VALUE("5 .xor 7", 0);
    CHECK_VALUE("0 || 0", 0);
}

static void test_functions(void)
{
    reset();
    CHECK_VALUE(".lobyte($1234)", 0x34);
    CHECK_VALUE(".HIBYTE($1234)", 0x12);
    CHECK_VALUE(".bankbyte($123456)", 0x12);
    CHECK_VALUE(".loword($12345678)", 0x5678);
    CHECK_VALUE(".hiword($12345678)", 0x1234);
    CHECK_VALUE(".lobyte(-1)", 0xFF);
    CHECK_VALUE(".min(3, -1)", -1);
    CHECK_VALUE(".max(3, -1)", 3);
    CHECK_VALUE(".max(1+1, 2*3)", 6);
    CHECK_VALUE(".strlen(\"hello\")", 5);
    CHECK_VALUE(".strlen(\"\")", 0);
    CHECK_VALUE(".lobyte($1234) + 1", 0x35);
}

static void test_byte_mode(void)
{
    reset();
    CHECK_BYTE_MODE_VALUE("<$1234", 0x34);
    CHECK_BYTE_MODE_VALUE(">$1234", 0x12);
    CHECK_BYTE_MODE_VALUE(">$1234+1", 0x13); /* unary binds tighter */
    CHECK_BYTE_MODE_VALUE("1 < 2", 1);         /* binary < still compares */
    check_parse_error_("<<1", true, "use 'b5:' to force a 5-bit offset", __LINE__);
}

static void test_size_operators_rejected_in_default_mode(void)
{
    reset();
    CHECK_PARSE_ERROR("<$1234", "forces an operand size");
    CHECK_PARSE_ERROR(">$1234", "forces an operand size");
    CHECK_PARSE_ERROR("1 + <2", "forces an operand size");
    CHECK_VALUE("1 < 2", 1);
    CHECK_VALUE("2 > 1", 1);
    CHECK_VALUE("1 << 4", 16);
}

static void test_symbols(void)
{
    reset();
    define("foo", 5);
    CHECK_VALUE("foo + 1", 6);
    CHECK_TREE("foo*2", "(* foo 2)");
    CHECK_TREE("outer::inner::x + ::top", "(+ outer::inner::x ::top)");
    CHECK_TREE("@loop", "@loop");
    CHECK_TREE(":+", ":+1");
    CHECK_TREE(":++", ":+2");
    CHECK_TREE(":---", ":-3");
    CHECK_TREE(":+ + 1", "(+ :+1 1)");
    CHECK_TREE(":- - :--", "(- :-1 :-2)");

    /* The same reference gets the same handle. */
    Expr *e = parse("foo - foo");
    CHECK(e && e->left->sym == e->right->sym);
    expr_free(e);
}

static void test_unknown_values(void)
{
    reset();
    int32_t v;
    Expr *e = parse("undefined_sym + 1");
    CHECK(e != NULL);
    if (e) {
        CHECK_INT_EQ(expr_eval(e, &env, true, &v), EVAL_UNKNOWN);
        CHECK_INT_EQ(expr_eval(e, NULL, true, &v), EVAL_UNKNOWN);
    }
    expr_free(e);

    e = parse("* + 2");
    CHECK(e != NULL);
    if (e) {
        CHECK_INT_EQ(expr_eval(e, &env, true, &v), EVAL_UNKNOWN);
        syms.pc = 0x1000;
        syms.pc_known = true;
        CHECK_INT_EQ(expr_eval(e, &env, true, &v), EVAL_OK);
        CHECK_INT_EQ(v, 0x1002);
    }
    expr_free(e);
    CHECK_VALUE("* * 2", 0x2000);
}

static void test_eval_errors(void)
{
    reset();
    int32_t v;
    Expr *e = parse("1 + 4 / (2 - 2)");
    CHECK(e != NULL);
    if (e) {
        diag_set_sink(capture_sink, NULL);
        CHECK_INT_EQ(expr_eval(e, &env, true, &v), EVAL_ERROR);
        diag_set_sink(NULL, NULL);
        CHECK_STR_EQ(last_error, "division by zero");
        CHECK_INT_EQ(last_error_pos.col, 7); /* at the '/' */

        errors = 0;
        diag_set_sink(capture_sink, NULL);
        CHECK_INT_EQ(expr_eval(e, &env, false, &v), EVAL_ERROR);
        diag_set_sink(NULL, NULL);
        CHECK_INT_EQ(errors, 0); /* not reported */
    }
    expr_free(e);

    /* An error wins over an unknown value. */
    e = parse("(1 .mod 0) + unknown");
    if (e) {
        CHECK_INT_EQ(expr_eval(e, &env, false, &v), EVAL_ERROR);
    }
    expr_free(e);
}

/* Evaluate `text` to a linear form, printed as "c +k*#base ...", or "status N". */
static char *linear(const char *text)
{
    StrBuf sb = STRBUF_INIT;
    Expr *e = parse(text);
    if (!e)
        return sb_detach(&sb);
    ExprValue v;
    diag_set_sink(capture_sink, NULL);
    EvalStatus st = expr_eval_value(e, &env, true, &v);
    diag_set_sink(NULL, NULL);
    if (st != EVAL_OK) {
        sb_printf(&sb, "status %d", (int)st);
    } else {
        sb_printf(&sb, "%ld", (long)v.value);
        for (int i = 0; i < v.nterms; i++)
            sb_printf(&sb, " %+ld*#%lu", (long)v.terms[i].coef, (unsigned long)v.terms[i].base);
    }
    expr_free(e);
    return sb_detach(&sb);
}

static void check_linear_(const char *text, const char *expect, int line)
{
    char *got = linear(text);
    if (strcmp(got, expect) != 0)
        test_fail_(__FILE__, line, "'%s': got \"%s\", expected \"%s\"", text, got, expect);
    free(got);
}

#define CHECK_LINEAR(text, expect) check_linear_((text), (expect), __LINE__)

static void test_link_time_values(void)
{
    reset();
    define_rel("a1", 100, 10);
    define_rel("a2", 100, 25);
    define_rel("b1", 200, 4);
    define_link("hb");
    char status_link[16], status_unknown[16], status_error[16];
    snprintf(status_link, sizeof status_link, "status %d", (int)EVAL_LINK);
    snprintf(status_unknown, sizeof status_unknown, "status %d", (int)EVAL_UNKNOWN);
    snprintf(status_error, sizeof status_error, "status %d", (int)EVAL_ERROR);

    /* Differences of addresses from the same base are constants. */
    CHECK_VALUE("a2 - a1", 15);
    CHECK_VALUE("(a2 - a1) * 2 + 1", 31);
    CHECK_VALUE("a1 - a1", 0);
    CHECK_VALUE("-a1 + a2", 15);
    CHECK_VALUE("2 * a2 - a1 - a1", 30);
    CHECK_VALUE("(a1 - a2) * a2 - a2 * (a1 - a2)", 0);

    /* Other linear combinations keep their terms. */
    CHECK_LINEAR("a1", "10 +1*#100");
    CHECK_LINEAR("a1 + 3", "13 +1*#100");
    CHECK_LINEAR("3 + a1", "13 +1*#100");
    CHECK_LINEAR("a1 - b1", "6 +1*#100 -1*#200");
    CHECK_LINEAR("a1 * 3", "30 +3*#100");
    CHECK_LINEAR("-a1", "-10 -1*#100");
    CHECK_LINEAR("a1 * 0", "0");

    /* expr_eval gives only constants. */
    int32_t v;
    Expr *e = parse("a1 + 1");
    if (e)
        CHECK_INT_EQ(expr_eval(e, &env, true, &v), EVAL_LINK);
    expr_free(e);

    /* Anything else is evaluated by the linker. */
    CHECK_LINEAR("a1 * a2", status_link);
    CHECK_LINEAR(".hibyte(a1)", status_link);
    CHECK_LINEAR("a1 < a2", status_link);
    CHECK_LINEAR("a1 / 2", status_link);
    CHECK_LINEAR("~a1", status_link);
    CHECK_LINEAR("hb + 1", status_link);
    CHECK_LINEAR("hb - hb", status_link);

    /* Unknown and error win over link time. */
    CHECK_LINEAR("hb + undefined_sym", status_unknown);
    CHECK_LINEAR("a1 + undefined_sym", status_unknown);
    CHECK_LINEAR("(1 / 0) + hb", status_error);

    /* Division by a constant zero is an error now, whatever it divides. */
    errors = 0;
    CHECK_LINEAR("a1 / 0", status_error);
    CHECK_LINEAR("hb .mod (2 - 2)", status_error);
    CHECK_INT_EQ(errors, 2);
    CHECK_STR_EQ(last_error, "modulo by zero");

    /* Too many different bases: no longer a linear form. */
    define_rel("c1", 1, 0);
    define_rel("c2", 2, 0);
    define_rel("c3", 3, 0);
    define_rel("c4", 4, 0);
    define_rel("c5", 5, 0);
    CHECK_LINEAR("c1 + c2 + c3 + c4 - c1", "0 +1*#2 +1*#3 +1*#4");
    CHECK_LINEAR("c1 + c2 + c3 + c4 + c5", status_link);
}

static void test_segment_leaves(void)
{
    reset();
    SrcPos pos = { 1, 1, 1 };
    Expr *e = expr_binary(pos, OP_ADD, expr_segment(pos, 2), expr_const(pos, 5));
    int32_t v = 0;
    CHECK_INT_EQ(expr_eval(e, &env, true, &v), EVAL_OK);
    CHECK_INT_EQ(v, 0x2005);
    ExprEnv no_segments = env;
    no_segments.segment_value = NULL;
    CHECK_INT_EQ(expr_eval(e, &no_segments, true, &v), EVAL_UNKNOWN);
    StrBuf sb = STRBUF_INIT;
    expr_print(&sb, e, NULL, NULL);
    CHECK_STR_EQ(sb_cstr(&sb), "(+ seg#2 5)");
    sb_free(&sb);

    /* Copies are deep. */
    Expr *c = expr_copy(e);
    expr_free(e);
    CHECK_INT_EQ(expr_eval(c, &env, true, &v), EVAL_OK);
    CHECK_INT_EQ(v, 0x2005);
    expr_print(&sb, c, NULL, NULL);
    CHECK_STR_EQ(sb_cstr(&sb), "(+ seg#2 5)");
    sb_free(&sb);
    expr_free(c);
}

static void test_stops_at_end_of_expression(void)
{
    reset();
    TokenKind rest;
    Expr *e = parse_ex("1+2, x", false, &rest);
    CHECK(e != NULL);
    CHECK_INT_EQ(rest, TOK_COMMA);
    expr_free(e);

    e = parse_ex("table,pcr", false, &rest);
    CHECK_INT_EQ(rest, TOK_COMMA);
    expr_free(e);

    e = parse_ex("$10]", false, &rest);
    CHECK_INT_EQ(rest, TOK_RBRACK);
    expr_free(e);
}

static void test_syntax_errors(void)
{
    reset();
    CHECK_PARSE_ERROR("", "expected expression, found end of file");
    CHECK_PARSE_ERROR("\n", "expected expression, found end of line");
    CHECK_PARSE_ERROR("1 +", "expected expression, found end of line");
    CHECK_PARSE_ERROR("(1 + 2", "expected ')', found end of line");
    CHECK_PARSE_ERROR("1 + )", "expected expression, found ')'");
    CHECK_PARSE_ERROR(".foo(1)", "'.foo' is not a function");
    CHECK_PARSE_ERROR(".lobyte 1", "expected '(', found integer 1");
    CHECK_PARSE_ERROR(".min(1)", "expected ',', found ')'");
    CHECK_PARSE_ERROR(".strlen(5)", "expected string, found integer 5");
    CHECK_PARSE_ERROR(":", "unnamed label reference");
    CHECK_PARSE_ERROR(": +", "unnamed label reference");
    CHECK_PARSE_ERROR("\"abc\"", "a string can't be used as a number here");
    CHECK_PARSE_ERROR("a::", "expected identifier, found end of line");
    CHECK_PARSE_ERROR("1 && !0", "expected expression, found '!'");
}

static void test_invalid_token_not_reported_twice(void)
{
    reset();
    errors = 0;
    Expr *e = parse_ex("1 + $", false, NULL);
    CHECK(e == NULL);
    CHECK_INT_EQ(errors, 1); /* only the scanner's report */
}

int main(void)
{
    strpool_init(&pool);
    RUN_TEST(test_literals);
    RUN_TEST(test_precedence);
    RUN_TEST(test_associativity);
    RUN_TEST(test_unary);
    RUN_TEST(test_arithmetic_edges);
    RUN_TEST(test_functions);
    RUN_TEST(test_byte_mode);
    RUN_TEST(test_size_operators_rejected_in_default_mode);
    RUN_TEST(test_symbols);
    RUN_TEST(test_unknown_values);
    RUN_TEST(test_eval_errors);
    RUN_TEST(test_link_time_values);
    RUN_TEST(test_segment_leaves);
    RUN_TEST(test_stops_at_end_of_expression);
    RUN_TEST(test_syntax_errors);
    RUN_TEST(test_invalid_token_not_reported_twice);
    reset();
    strpool_free(&pool);
    return test_finish();
}
