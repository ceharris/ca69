/*
 * Tests for the translator (src/tr69) with the as9 dialect: the text it
 * writes for each kind of line, its line map and linker configuration,
 * and what it reports. tests/as9 checks the bytes against as9's.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/strbuf.h"
#include "test.h"
#include "tr69/tr69.h"

static unsigned errors, warnings;
static StrBuf messages = STRBUF_INIT;

/* Collects "line:col: message" for each warning and error, one per line. */
static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity == DIAG_ERROR || d->severity == DIAG_FATAL)
        errors++;
    else if (d->severity == DIAG_WARNING)
        warnings++;
    else
        return;
    sb_printf(&messages, "%lu:%lu: %s\n", (unsigned long)d->pos.line,
              (unsigned long)d->pos.col, d->message);
}

static Tr69Output out;
static bool parentheses; /* the parentheses feature, for run() */

/* Translate one source; true if it had no errors. */
static bool run(const char *text)
{
    errors = warnings = 0;
    sb_clear(&messages);
    diag_set_sink(capture_sink, NULL);
    Tr69Options opt = { .dialect = TR69_DIALECT_AS9, .parentheses = parentheses };
    Tr69Source src = { "t.asm", text, strlen(text) };
    bool ok = tr69_translate(&opt, &src, 1, &out);
    diag_set_sink(NULL, NULL);
    return ok;
}

static char result[8192];

/* The translation of `text` without tr69's own first lines. */
static const char *body(const char *text)
{
    run(text);
    const char *p = sb_cstr(&out.text);
    size_t line = 0;
    while (line < out.nlines && out.lines[line].line == 0) {
        p = strchr(p, '\n') + 1;
        line++;
    }
    snprintf(result, sizeof result, "%s", p);
    return result;
}

/*
 * The translation of a one-line source (without its line end), and
 * without the lines that start the block at 0 for it.
 */
static const char *one(const char *line)
{
    StrBuf sb = STRBUF_INIT;
    sb_printf(&sb, "%s\n", line);
    body(sb_cstr(&sb));
    sb_free(&sb);
    static const char *const block0[] = {
        "         .segment \"ORG_0000\"\n         .org 0\n",
        "         .SEGMENT \"ORG_0000\"\n         .ORG 0\n",
        "        .SEGMENT \"ORG_0000\"\n        .ORG 0\n",
    };
    for (size_t i = 0; i < sizeof block0 / sizeof *block0; i++) {
        size_t n = strlen(block0[i]);
        if (strncmp(result, block0[i], n) == 0)
            memmove(result, result + n, strlen(result + n) + 1);
    }
    size_t len = strlen(result);
    if (len && result[len - 1] == '\n')
        result[len - 1] = '\0';
    return result;
}

#define CHECK_TEXT(actual, expected)                                                    \
    do {                                                                               \
        const char *a__ = (actual);                                                    \
        const char *e__ = (expected);                                                  \
        if (strcmp(a__, e__) != 0)                                                     \
            test_fail_(__FILE__, __LINE__, "got:\n%s\n--- expected:\n%s\n---", a__, e__); \
    } while (0)

#define CHECK_MESSAGES(expected) CHECK_TEXT(sb_cstr(&messages), expected)

/* Lines, fields and comments. */

static void test_comments(void)
{
    CHECK_TEXT(body("* a comment\n; another\n\n   \n"), "; a comment\n; another\n\n\n");
    CHECK_TEXT(one("         NOP                  no operand: all comment"),
               "         NOP                ; no operand: all comment");
    CHECK_TEXT(one("         NOP ;a comment"), "         NOP ;a comment");
    CHECK_TEXT(one("         NOP x"), "         NOP ; x");
    /* CRLF line ends, as in ExBasROM.asm, and tabs. */
    CHECK_TEXT(one("\tNOP\tok\r"), "        NOP   ; ok");
    CHECK_INT_EQ(warnings + errors, 0);
}

static void test_labels(void)
{
    CHECK_TEXT(body("START    NOP\nLOOP:    BRA  LOOP\nEND\n"),
               "         .SEGMENT \"ORG_0000\"\n"
               "         .ORG 0\n"
               "START:   NOP\n"
               "LOOP:    BRA  LOOP\n"
               "END:\n");
    /* Named like a mnemonic, on any CPU. */
    CHECK_TEXT(body("         ORG  0\nSWI3     RMB  2\nLDQ      RMB  2\n         JMP  [SWI3]\n"),
               "         .SEGMENT \"ORG_0000\"\n"
               "         .ORG 0\n"
               "::SWI3:  .RES 2\n"
               "::LDQ:   .RES 2\n"
               "         JMP  [SWI3]\n");
    CHECK_INT_EQ(errors, 0);
}

static void test_names(void)
{
    run("A.B      EQU  1\nA_B      EQU  2\nA_B_     EQU  3\nX        EQU  A.B\n");
    CHECK_TEXT(body("A.B      EQU  1\nA_B      EQU  2\nA_B_     EQU  3\nX        EQU  A.B\n"),
               "A_B__    =    1\nA_B      =    2\nA_B_     =    3\nX        =    A_B__\n");
    CHECK_TEXT(sb_cstr(&out.text) + strcspn(sb_cstr(&out.text), "\n") + 1,
               "         .setcpu \"6809\"\n"
               "A_B__    =    1\nA_B      =    2\nA_B_     =    3\nX        =    A_B__\n");
    run("V$1      EQU  1\n.L       EQU  V$1\n");
    CHECK(strstr(sb_cstr(&out.text), "         .feature dollar_in_identifiers\n"
                                     "         .feature leading_dot_in_identifiers\n"));
    CHECK_INT_EQ(errors, 0);
}

static void test_name_errors(void)
{
    CHECK(!run("1A       NOP\n"));
    CHECK_MESSAGES("1:1: '1A' can't be a name: it must start with a letter, '_' or '.'\n");
    CHECK(!run("X+1      NOP\n"));
    CHECK_MESSAGES("1:1: as9 takes 'X+1' as a label, but no expression can use it, and ca69 "
                   "can't read it\n");
    CHECK(!run("X        NOP\nX        NOP\n"));
    CHECK_MESSAGES("2:1: 'X' is defined twice\n");
    CHECK(!run("         LDA  #Y\n"));
    CHECK_MESSAGES("1:16: 'Y' is not defined\n");
    CHECK(!run("         FOO  1\n"));
    CHECK_MESSAGES("1:10: as9 has no mnemonic 'FOO'\n");
    CHECK(!run("         LDQ  #1\n"));
    CHECK_MESSAGES("1:10: as9 has no mnemonic 'LDQ'\n");
}

/* Expressions. */

static void test_expressions(void)
{
    CHECK_TEXT(one("X EQU 2+3*4"), "X =   (2+3)*4");
    CHECK_TEXT(one("X EQU 2*3+4"), "X =   2*3+4");
    CHECK_TEXT(one("X EQU 1+2|3&4"), "X =   (1+2|3)&4");
    CHECK_TEXT(one("X EQU 9^3-1"), "X =   9^3-1");
    CHECK_TEXT(one("X EQU 17%5/2"), "X =   17 .mod 5/2");
    CHECK_TEXT(one("X EQU 1-17%5"), "X =   (1-17) .mod 5");
    CHECK_TEXT(one("X EQU -1--2"), "X =   -1--2");
    CHECK_TEXT(one("X EQU @777+%101+$1f+007"), "X =   $1FF+%101+$1f+7");
    CHECK_TEXT(one("X EQU 99999999999"), "X =   $4876E7FF");
    CHECK_TEXT(one("X EQU 'a+''+'\\+' +'\x7f"), "X =   'a'+$27+$5C+' '+$7F");
    CHECK_TEXT(one("X EQU '\xe9"), "X =   (-23)");
    CHECK_INT_EQ(warnings + errors, 0);
    /* '#' is skipped in a term; '+' with no term before it is as 0+. */
    CHECK_TEXT(one("X EQU +#5"), "X =   0+5");
    CHECK_INT_EQ(warnings, 0);
}

static void test_expression_accidents(void)
{
    CHECK_TEXT(one("X EQU (2+3)*4"), "X =   0 ; (2+3)*4");
    CHECK_MESSAGES("1:7: as9 reads no value at '(', and uses 0\n"
                   "1:7: as9 ends the operand at '(', and takes the rest of the line as comment\n");
    CHECK_TEXT(one("X EQU --5"), "X =   -0-5");
    CHECK_MESSAGES("1:8: as9 reads no value at '-', and uses 0\n");
    CHECK_TEXT(one("X EQU $-01"), "X =   0-1");
    CHECK_INT_EQ(warnings, 0);
    CHECK_TEXT(one("X EQU $-10"), "X =   0-10");
    CHECK_MESSAGES("1:7: '$' with no digits after it is 0 in as9\n");
    CHECK_TEXT(one("X EQU '"), "X =   0");
    CHECK_MESSAGES("1:7: a ''' with no character after it is 0 in as9\n");
    CHECK_TEXT(one("         FCB  "), "         .BYTE 0");
    CHECK_MESSAGES("1:15: as9 reads a missing value as 0\n");
    CHECK(!run("X EQU 1/0\n"));
    CHECK_MESSAGES("1:8: division by zero (as9 stops with an arithmetic exception)\n");
}

/* The parentheses feature: '(' and ')' group terms, which are still read
   from left to right. */
static void test_parentheses(void)
{
    parentheses = true;
    CHECK_TEXT(one("X EQU (2+3)*4"), "X =   (2+3)*4");
    CHECK_TEXT(one("X EQU 2+(3*4)"), "X =   2+(3*4)");
    CHECK_TEXT(one("X EQU (2+3*4)"), "X =   ((2+3)*4)");
    CHECK_TEXT(one("X EQU -((1+2))*3 more"), "X =   -((1+2))*3 ; more");
    CHECK_TEXT(one("         LDA  (L+1),X\nL        RMB  1"),
               "         LDA  >(L+1),X\nL:       .RES 1");
    CHECK_INT_EQ(warnings + errors, 0);
    /* The values are known: ORG takes them. */
    CHECK_TEXT(body("X        EQU  1-(2-3)*$10\n         ORG  2+(3*4)\n         ORG  X\n"),
               "X        =    (1-(2-3))*$10\n"
               "         .SEGMENT \"ORG_000E\"\n"
               "         .ORG 2+(3*4)\n"
               "         .SEGMENT \"ORG_0020\"\n"
               "         .ORG X\n");
    /* '*' in a list, as msbasic.s's tokens are made. */
    CHECK_TEXT(body("         ORG  $10\nT        FDB  1,(*-T)/2+$7F\n"),
               "         .SEGMENT \"ORG_0010\"\n"
               "         .ORG $10\n"
               "T:       .WORD 1, ((*-2)-T)/2+$7F\n");
    CHECK_INT_EQ(warnings + errors, 0);
    CHECK(!run("X EQU (1+2\n"));
    CHECK_MESSAGES("1:11: ')' expected, to close the '(' at column 7\n");
    parentheses = false;

    Tr69Options opt = { .dialect = TR69_DIALECT_AS9 };
    CHECK(tr69_set_feature(&opt, "parentheses") && opt.parentheses);
    CHECK(!tr69_set_feature(&opt, "brackets"));
}

/* Directives. */

static void test_data(void)
{
    CHECK_TEXT(body("         ORG  $10\nL        FCB  1, 2,-1,255,'A\n         FDB  L,*,*+1\n"),
               "         .SEGMENT \"ORG_0010\"\n"
               "         .ORG $10\n"
               "L:       .BYTE 1, 2, -1, 255, 'A'\n"
               "         .WORD L, (*-2), (*-4)+1\n");
    CHECK_INT_EQ(warnings + errors, 0);
    /* Bytes the translator can't show fit. */
    CHECK_TEXT(one("         FCB  *,<$1234,1+*"),
               "         .BYTE .LOBYTE(*), .LOBYTE($1234), .LOBYTE(1+(*-2))");
    CHECK_INT_EQ(warnings, 0);
    CHECK_TEXT(one("         FCB  256,-129"), "         .BYTE .LOBYTE(256), .LOBYTE(-129)");
    CHECK_MESSAGES("1:15: $100 doesn't fit in a byte: as9 keeps the low byte\n"
                   "1:19: $FFFFFF7F doesn't fit in a byte: as9 keeps the low byte\n");
    CHECK_TEXT(one("         FCB  1,2 ,3"), "         .BYTE 1, 2 ; ,3");
    CHECK_MESSAGES("1:19: as9 ends the list at the blank before this ','\n");
    CHECK_TEXT(one("         FCB  'R',2"), "         .BYTE 'R' ; ',2");
    CHECK_MESSAGES("1:17: as9 ends the operand at ''', and takes the rest of the line as comment\n");
    CHECK_TEXT(one("         FCB  'R' ok"), "         .BYTE 'R' ; ok");
    CHECK_INT_EQ(warnings, 0);
}

static void test_fcc(void)
{
    CHECK_TEXT(one("         FCC  \"AB\" text"), "         .BYTE \"AB\" ; text");
    CHECK_TEXT(one("         FCC  /\"A\"/"), "         .BYTE $22, \"A\", $22");
    CHECK_TEXT(one("         FCC  ,a\xe9\tb,"), "         .BYTE \"a\", $E9, $09, \"b\"");
    CHECK_TEXT(one("L        FCC  //"), "L:     ; FCC  //");
    CHECK_INT_EQ(warnings + errors, 0);
    CHECK(!run("         FCC  /AB\n"));
    CHECK_MESSAGES("1:15: FCC's text has no closing '/'\n");
}

static void test_space(void)
{
    CHECK_TEXT(one("         RMB  4"), "         .RES 4");
    CHECK_TEXT(one("         ZMB  4"), "         .RES 4, 0");
    CHECK_TEXT(one("         BSZ  4"), "         .RES 4, 0");
    CHECK_TEXT(one("         FILL $FF,4"), "         .RES 4, $FF");
    CHECK_TEXT(one("         FILL 'x, 2 two"), "         .RES 2, 'x' ; two");
    CHECK_INT_EQ(warnings + errors, 0);
    CHECK(!run("         FILL $FF 4\n"));
    CHECK_MESSAGES("1:18: FILL needs a value, a comma and a count\n");
    CHECK(!run("         RMB  N\nN        EQU  2\n"));
    CHECK_MESSAGES("1:15: RMB uses a symbol defined later: as9 takes it as 0 in its first "
                   "pass, and then reports a phasing error or misplaces code\n");
}

static void test_equ(void)
{
    CHECK_TEXT(one("TEN      EQU  10          ten"), "TEN      =    10        ; ten");
    CHECK_TEXT(body("HERE     EQU  *\n"),
               "         .SEGMENT \"ORG_0000\"\n         .ORG 0\nHERE     =    *\n");
    CHECK(!run("         EQU  10\n"));
    CHECK_MESSAGES("1:10: EQU needs a label\n");
    CHECK(!run("X        EQU  X+1\n"));
}

static void test_listing_directives(void)
{
    CHECK_TEXT(one("         OPT  l"), "         .LIST ON");
    CHECK_TEXT(one("         OPT  nol    off"), "         .LIST OFF ; off");
    CHECK_TEXT(one("         OPT  s19"), "       ; OPT  s19");
    CHECK_TEXT(one("         NAM  BASIC"), "       ; NAM  BASIC");
    CHECK_TEXT(one("         TTL  A title"), "       ; TTL  A title");
    CHECK_TEXT(one("         SPC  2"), "       ; SPC  2");
    CHECK_TEXT(one("         PAGE"), "       ; PAGE");
    CHECK_TEXT(one("         END  START"), "       ; END  START");
    CHECK_INT_EQ(warnings + errors, 0);
    CHECK(!run("         OPT  xyz\n"));
    CHECK_MESSAGES("1:15: OPT has no option 'xyz'\n");
}

/* ORG blocks and the linker configuration. */

static void test_org(void)
{
    CHECK_TEXT(body("         NOP\nLAST     ORG  $DB00\n         ORG  $DB00\n"),
               "         .SEGMENT \"ORG_0000\"\n"
               "         .ORG 0\n"
               "         NOP\n"
               "LAST:\n"
               "         .SEGMENT \"ORG_DB00\"\n"
               "         .ORG $DB00\n"
               "         .SEGMENT \"ORG_DB00_2\"\n"
               "         .ORG $DB00\n");
    CHECK_TEXT(sb_cstr(&out.config),
               "# Linker configuration for the translation of t.asm,\n"
               "# written by tr69: each ORG block in a memory area of its own, from its\n"
               "# address to $FFFF, and the output as S-records.\n"
               "MEMORY {\n"
               "    ORG_0000:   start = $0000, size = $10000, file = %O;\n"
               "    ORG_DB00:   start = $DB00, size = $2500, file = \"\";\n"
               "    ORG_DB00_2: start = $DB00, size = $2500, file = \"\";\n"
               "}\n"
               "SEGMENTS {\n"
               "    ORG_0000:   load = ORG_0000, type = rw;\n"
               "    ORG_DB00:   load = ORG_DB00, type = bss;\n"
               "    ORG_DB00_2: load = ORG_DB00_2, type = bss;\n"
               "}\n"
               "FILES {\n"
               "    %O: format = srec;\n"
               "}\n");
    CHECK_TEXT(body("base     equ  $100\n         org  base+$10\n"),
               "base     =    $100\n         .segment \"ORG_0110\"\n         .org base+$10\n");
    CHECK(!run("         ORG  L\nL        NOP\n"));
    CHECK_MESSAGES("1:15: ORG uses a symbol defined later: as9 takes it as 0 in its first "
                   "pass, and then reports a phasing error or misplaces code\n");
    CHECK(!run("L        NOP\n         ORG  L\n"));
    CHECK_MESSAGES("2:15: tr69 needs to know ORG's address: write it with numbers, "
                   "characters, and EQUs of those\n");
    CHECK(!run("         ORG  $10000\n"));
    CHECK_MESSAGES("1:15: ORG's address, $10000, is outside $0000-$FFFF\n");
}

/* Instructions. */

static void test_instructions(void)
{
    static const char *const same[] = {
        "LDA  #1",     "LDD  #$1234", "LDA  $40",    "LDA  <$1234", "LDA  >$40",
        "LDA  ,X",     "LDA  0,X",    "LDA  -5,Y",   "LDA  <5,U",   "LDA  >5,S",
        "LDA  ,X+",    "LDA  ,X++",   "LDA  ,-X",    "LDA  ,--X",   "LDA  A,X",
        "LDA  B,Y",    "LDA  D,U",    "LDA  [,X]",   "LDA  [5,X]",  "LDA  [D,X]",
        "LDA  [,X++]", "LDA  [$1234]", "LDA  5,PC",  "LDA  $1234,PCR", "LEAX 1,X",
        "BRA  $1000",  "LBRA $1000",  "PSHS A,B,X",  "PULS CC,DP,PC", "TFR  X,Y",
        "EXG  A,B",    "ANDCC #$FE",  "JMP  $1234",  "CLR  $40",
    };
    StrBuf line = STRBUF_INIT;
    for (size_t i = 0; i < sizeof same / sizeof *same; i++) {
        sb_clear(&line);
        sb_printf(&line, "         %s", same[i]);
        CHECK_TEXT(one(sb_cstr(&line)), sb_cstr(&line));
        CHECK_INT_EQ(errors + warnings, 0);
    }
    sb_free(&line);

#define INSN(text, expected) CHECK_TEXT(one(text), expected)
    INSN("         CPX  #1", "         CMPX #1");
    INSN("         cpx  1,x", "         cmpx 1,x");
    INSN("         SYS  3     call", "         SWI      ; call\n         .BYTE 3");
    INSN("         SYS  *", "         SWI\n         .BYTE .LOBYTE(*-1)");
    INSN("         LDA  #'A", "         LDA  #'A'");
    INSN("         LDA  #$1234", "         LDA  #.LOBYTE($1234)");
    INSN("         LDX  #<$1234", "         LDX  #$1234");
    INSN("         LDA  [<$1234]", "         LDA  [$1234]");
    INSN("         CLR  #$40", "         CLR  $40");
    INSN("         LDA  $40 ,X", "         LDA  $40 ; ,X");
    INSN("         NOP  ,X", "         NOP ; ,X");
    CHECK_INT_EQ(warnings + errors, 0);
}

static void test_instruction_errors(void)
{
    CHECK(!run("         STA  #1\n"));
    CHECK_MESSAGES("1:15: 'sta' has no immediate form\n");
    CHECK(!run("         ANDCC $FE\n"));
    CHECK_MESSAGES("1:16: 'andcc' needs an immediate operand\n");
    CHECK(!run("         LEAX $10\n"));
    CHECK_MESSAGES("1:15: 'leax' needs an indexed operand\n");
    /* as9 takes no extended indirect for an LEA, though a09 does. */
    CHECK(!run("         LEAX [$1234]\n"));
    CHECK_MESSAGES("1:15: 'leax' needs an indexed operand\n");
    CHECK(!run("         LDA  5,Q\n"));
    CHECK_MESSAGES("1:17: an index register (X, Y, U, S, PC or PCR) is needed here\n");
    CHECK(!run("         LDA  [$1234\n"));
    CHECK_MESSAGES("1:21: the indirect operand has no ']'\n");
    CHECK(!run("         TFR  X Y\n"));
    CHECK_MESSAGES("1:16: a ',' is needed after the first register\n");
    CHECK(!run("         PSHS A,Q\n"));
    CHECK_MESSAGES("1:17: 'Q' isn't a register that can be pushed or pulled\n");
}

/* A symbol defined later gets the largest form, as as9 gives it. */
static void test_forward_references(void)
{
    CHECK_TEXT(body("         ORG  0\n"
                    "         LDA  F\n"
                    "         JMP  F+1\n"
                    "         LDA  F,X\n"
                    "         LDA  [F,Y]\n"
                    "         LEAX L,PCR\n"
                    "         LDA  <F\n"
                    "         LDA  <F,X\n"
                    "         LDA  [F]\n"
                    "         LDX  #F\n"
                    "         BRA  L\n"
                    "F        EQU  $40\n"
                    "L        LDA  F\n"
                    "         LDA  F,X\n"
                    "         LEAX L,PCR\n"),
               "         .SEGMENT \"ORG_0000\"\n"
               "         .ORG 0\n"
               "         LDA  >F\n"
               "         JMP  >F+1\n"
               "         LDA  >F,X\n"
               "         LDA  [>F,Y]\n"
               "         LEAX >L,PCR\n"
               "         LDA  <F\n"
               "         LDA  <F,X\n"
               "         LDA  [F]\n"
               "         LDX  #F\n"
               "         BRA  L\n"
               "F        =    $40\n"
               "L:       LDA  F\n"
               "         LDA  F,X\n"
               "         LEAX L,PCR\n");
    CHECK_INT_EQ(errors + warnings, 0);
}

/* Operands as9 reads where ca69 wouldn't. */
static void test_operand_leniencies(void)
{
    CHECK_TEXT(one("         LEAX #1,X"), "         LEAX 1,X");
    CHECK_TEXT(one("         LBRA #$1000"), "         LBRA $1000");
    CHECK_TEXT(one("         LDA  0,X+"), "         LDA  ,X+");
    CHECK_TEXT(one("         LDA  [0,--S]"), "         LDA  [,--S]");
    CHECK_TEXT(one("         LDA  ,PC"), "         LDA  0,PC");
    CHECK_TEXT(one("         LDA  <,X"), "         LDA  <0,X");
    CHECK_TEXT(one("         TFR  PC,D"), "         TFR  PC,D");
    CHECK_INT_EQ(errors + warnings, 0);
    CHECK_TEXT(one("         LDA  ,PCR"), "         LDA  0,PCR");
    CHECK_MESSAGES("1:15: as9 reads the missing offset as 0, the address 0\n");
}

static void test_operand_errors(void)
{
    static const struct {
        const char *line;
        const char *message;
    } cases[] = {
        { "         LDA  5,X+", "1:15: an increment or decrement takes no offset (as9 allows 0)\n" },
        { "         LDA  ,X+++", "1:16: as9 increments and decrements by 1 or 2 only\n" },
        { "         LDA  ,---X", "1:19: as9 increments and decrements by 1 or 2 only\n" },
        { "         LDA  [,X+]", "1:17: an indirect operand increments or decrements by 2 only\n" },
        { "         LDA  [,-Y]", "1:18: an indirect operand increments or decrements by 2 only\n" },
        { "         LDA  ,-X+", "1:17: as9 can't both increment and decrement\n" },
        { "         LDA  ,PC+", "1:16: as9 can't increment or decrement PC\n" },
        { "         LDA  5,A", "1:17: an index register (X, Y, U, S, PC or PCR) is needed here\n" },
        { "         LDA  A,PC", "1:17: an index register (X, Y, U or S) is needed here\n" },
        { "         TFR  A,X", "1:15: as9 transfers and exchanges only registers of the same "
                               "size\n" },
        { "         EXG  X,PCR", "1:17: PCR can't be transferred or exchanged (PC can)\n" },
        { "         PSHS A,S", "1:17: 'pshs' can't push S\n" },
        { "         PULS S", "1:15: 'puls' can't pull S\n" },
        { "         PSHU U", "1:15: 'pshu' can't push U\n" },
        { "         PULU X,U", "1:17: 'pulu' can't pull U\n" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        StrBuf src = STRBUF_INIT;
        sb_printf(&src, "%s\n", cases[i].line);
        CHECK(!run(sb_cstr(&src)));
        CHECK_MESSAGES(cases[i].message);
        sb_free(&src);
    }
    /* Pushing the other stack's pointer is fine. */
    CHECK(run("         PSHS U\n         PSHU S\n"));
}

/* The line map: each output line's source line. */

static void test_line_map(void)
{
    const char *a = "* first\n         ORG  $100\n         NOP\n";
    const char *b = "         SYS  1\n";
    errors = 0;
    diag_set_sink(capture_sink, NULL);
    Tr69Options opt = { .dialect = TR69_DIALECT_AS9, .parentheses = parentheses };
    Tr69Source srcs[] = { { "a.asm", a, strlen(a) }, { "b.asm", b, strlen(b) } };
    CHECK(tr69_translate(&opt, srcs, 2, &out));
    diag_set_sink(NULL, NULL);
    CHECK_TEXT(sb_cstr(&out.text), "; Translated by tr69 from a.asm, b.asm (as9 dialect).\n"
                                   "         .setcpu \"6809\"\n"
                                   "; first\n"
                                   "         .SEGMENT \"ORG_0100\"\n"
                                   "         .ORG $100\n"
                                   "         NOP\n"
                                   "         SWI\n"
                                   "         .BYTE 1\n");
    static const struct {
        const char *file;
        unsigned line;
    } want[] = { { NULL, 0 }, { NULL, 0 }, { "a.asm", 1 }, { "a.asm", 2 },
                 { "a.asm", 2 }, { "a.asm", 3 }, { "b.asm", 1 }, { "b.asm", 1 } };
    CHECK_INT_EQ(out.nlines, sizeof want / sizeof *want);
    for (size_t i = 0; i < out.nlines && i < sizeof want / sizeof *want; i++) {
        CHECK_INT_EQ(out.lines[i].line, want[i].line);
        const char *name = srcfile_name(out.lines[i].file);
        CHECK(want[i].file ? name && strcmp(name, want[i].file) == 0 : name == NULL);
    }
}

static void test_dialects(void)
{
    Tr69Dialect d;
    CHECK(tr69_find_dialect("as9", &d) && d == TR69_DIALECT_AS9);
    CHECK(!tr69_find_dialect("lwasm", &d));
}

int main(void)
{
    tr69_output_init(&out);
    RUN_TEST(test_comments);
    RUN_TEST(test_labels);
    RUN_TEST(test_names);
    RUN_TEST(test_name_errors);
    RUN_TEST(test_expressions);
    RUN_TEST(test_expression_accidents);
    RUN_TEST(test_parentheses);
    RUN_TEST(test_data);
    RUN_TEST(test_fcc);
    RUN_TEST(test_space);
    RUN_TEST(test_equ);
    RUN_TEST(test_listing_directives);
    RUN_TEST(test_org);
    RUN_TEST(test_instructions);
    RUN_TEST(test_instruction_errors);
    RUN_TEST(test_forward_references);
    RUN_TEST(test_operand_leniencies);
    RUN_TEST(test_operand_errors);
    RUN_TEST(test_line_map);
    RUN_TEST(test_dialects);
    tr69_output_free(&out);
    sb_free(&messages);
    return test_finish();
}
