/* ca69: 6809/6309 cross-assembler (ca65 syntax). */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "ca69/asm.h"
#include "ca69/scanner.h"
#include "common/diag.h"
#include "common/fileio.h"
#include "common/strbuf.h"
#include "common/strpool.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: ca69 [options] file\n"
          "\n"
          "Options:\n"
          "  --cpu CPU        Target CPU: 6809 (default) or 6309\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n"
          "\n"
          "Debugging options:\n"
          "  --dump-code      Print the segment, offset and bytes of each statement\n"
          "  --dump-tokens    Print the tokens of the input file and exit\n",
          out);
}

/* Print one line per token: "line:col kind [payload]". */
static void dump_tokens(const char *path)
{
    StrBuf src = STRBUF_INIT;
    if (!read_file(path, &src)) {
        sb_free(&src);
        return;
    }

    StrPool pool;
    strpool_init(&pool);
    Scanner scanner;
    scanner_init(&scanner, &pool, srcfile_add(path), sb_cstr(&src), src.len);

    StrBuf line = STRBUF_INIT;
    Token tok;
    do {
        scanner_next(&scanner, &tok);
        sb_clear(&line);
        sb_printf(&line, "%lu:%lu ", (unsigned long)tok.pos.line, (unsigned long)tok.pos.col);
        token_describe(&line, &pool, &tok);
        puts(sb_cstr(&line));
    } while (tok.kind != TOK_EOF);

    sb_free(&line);
    strpool_free(&pool);
    sb_free(&src);
}

/*
 * Assemble a file. Until the object format exists (later in milestone 2)
 * there is no output file; --dump-code prints "line: segment offset bytes"
 * per statement, with ".." for bytes the linker fills in.
 */
static void assemble(const char *path, Cpu cpu, bool dump)
{
    StrBuf src = STRBUF_INIT;
    if (!read_file(path, &src)) {
        sb_free(&src);
        return;
    }

    AsmOptions opt;
    asm_default_options(&opt);
    opt.cpu = cpu;
    Asm a;
    asm_init(&a, &opt);
    if (asm_assemble(&a, path, sb_cstr(&src), src.len) && dump) {
        StrBuf line = STRBUF_INIT;
        for (size_t i = 0; i < a.nstmts; i++) {
            const AsmStmt *st = &a.stmts[i];
            const AsmSegment *sg = &a.segs[st->seg];
            sb_clear(&line);
            sb_printf(&line, "%lu: %s %04X", (unsigned long)st->pos.line,
                      strpool_str(&a.pool, sg->name), (unsigned)st->addr);
            for (size_t j = 0; j < st->len; j++) {
                if (asm_linked_byte(&a, st->seg, st->offset + j))
                    sb_append(&line, " ..");
                else
                    sb_printf(&line, " %02x", sg->code[st->offset + j]);
            }
            puts(sb_cstr(&line));
        }
        sb_free(&line);
    }
    asm_free(&a);
    sb_free(&src);
}

int main(int argc, char **argv)
{
    diag_set_program("ca69");

    const char *input = NULL;
    bool want_tokens = false;
    bool want_code = false;
    Cpu cpu = CPU_6809;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("ca69 %s\n", CA69_VERSION_STRING);
            return 0;
        } else if (strcmp(arg, "--dump-tokens") == 0) {
            want_tokens = true;
        } else if (strcmp(arg, "--cpu") == 0) {
            const char *name = i + 1 < argc ? argv[++i] : NULL;
            if (name && strcmp(name, "6809") == 0)
                cpu = CPU_6809;
            else if (name && strcmp(name, "6309") == 0)
                cpu = CPU_6309;
            else
                diag_error(NULL, "--cpu needs 6809 or 6309");
        } else if (strcmp(arg, "--dump-code") == 0) {
            want_code = true;
        } else if (arg[0] == '-' && arg[1] != '\0') {
            diag_error(NULL, "unknown option '%s'", arg);
        } else if (input) {
            diag_error(NULL, "more than one input file given");
        } else {
            input = arg;
        }
    }

    if (diag_error_count() == 0) {
        if (!input)
            diag_error(NULL, "no input file (try 'ca69 --help')");
        else if (want_tokens)
            dump_tokens(input);
        else
            assemble(input, cpu, want_code);
    }
    return diag_error_count() ? 1 : 0;
}
