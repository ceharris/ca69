/* The ca69 command, as ca69_main(): the 6809/6309 cross-assembler. */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/asm.h"
#include "ca69/blocks.h"
#include "ca69/listing.h"
#include "ca69/objout.h"
#include "ca69/scanner.h"
#include "ca69/driver.h"
#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "common/strpool.h"
#include "tr69/tr69.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: ca69 [options] file\n"
          "\n"
          "Options:\n"
          "  -o FILE          Write the object file to FILE (default: the input\n"
          "                   file's name, with its extension replaced by .o)\n"
          "  -A, --absolute   Make each .org start a block of its own, which the\n"
          "                   linker places at the .org's address\n"
          "  --cpu CPU        Target CPU: 6809 (default) or 6309\n"
          "  -D NAME[=VALUE]  Define a constant (default 0) before the first line;\n"
          "                   VALUE is decimal, $hex or 0xhex. With --dialect a09,\n"
          "                   the value a09's -D gives, which decides its ifs;\n"
          "                   with --dialect asmb, NAME is A, B or C, and VALUE\n"
          "                   the text of ASMB's command-line parameter &A, &B or\n"
          "                   &C (empty if not given)\n"
          "  --feature NAME   Turn on a feature (as .feature): lt_gt_bytes, or one\n"
          "                   that changes how text is read (the manual lists\n"
          "                   them, in \"Running ca69\")\n"
          "  -i, --ignore-case\n"
          "                   Make names case-insensitive (as .case -)\n"
          "  -I DIR, --include-dir DIR\n"
          "                   Look for .include files in DIR too\n"
          "  --bin-include-dir DIR\n"
          "                   Look for .incbin files in DIR too\n"
          "  -g, --debug-info Write debug information into the object file too: the\n"
          "                   symbols, lines, scopes and files, for ld69's label\n"
          "                   file (-Ln)\n"
          "  -l FILE, --listing FILE\n"
          "                   Write a listing to FILE\n"
          "  --list-bytes N   List at most N bytes for a line: 4 to 255, or 0 for\n"
          "                   no limit (default 12)\n"
          "  --list-expansions\n"
          "                   List the lines of macro expansions\n"
          "  --pagelength N   Split the listing into pages of N lines: 32 to 127,\n"
          "                   or -1 for no pages (the default; .pagelength wins)\n"
          "  --dialect NAME   The file is written for a legacy assembler: as9 (the\n"
          "                   Motorola freeware 6809 assembler), a09 (L. C.\n"
          "                   Benschop's and Hermann Seib's) or asmb (TSC's 6809\n"
          "                   assembler under FLEX). It is translated as tr69\n"
          "                   translates it, and assembled\n"
          "  --dialect-feature NAME\n"
          "                   With --dialect, read the dialect with an extension:\n"
          "                   parentheses (as9: group terms, within its\n"
          "                   left-to-right order)\n"
          "  --ld-config FILE With -A, write a linker configuration for the blocks\n"
          "                   to FILE: each at its address, the output a raw\n"
          "                   binary. With --dialect, one for the translation:\n"
          "                   each ORG at its address, the output as S-records\n"
          "                   (a FLEX binary for asmb)\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n"
          "\n"
          "Debugging options (these write no object file):\n"
          "  --dump-code      Print the segment, address and bytes of each statement\n"
          "  --dump-tokens    Print the tokens of the input file and exit\n",
          out);
}

/* The source to assemble: a file's text, or its translation (--dialect). */
typedef struct Source {
    StrBuf text;
    Tr69Output tr; /* the translation, with --dialect */
    bool translated;
} Source;

/*
 * Read the file at `path` into `src`, translating it from `dialect` if not
 * NULL. False (with the problems reported) if that fails.
 */
static bool load(const char *path, const Tr69Options *dialect, Source *src)
{
    sb_init(&src->text);
    tr69_output_init(&src->tr);
    src->translated = dialect != NULL;
    if (!read_file(path, &src->text))
        return false;
    if (!dialect)
        return true;
    Tr69Source in = { path, sb_cstr(&src->text), src->text.len };
    if (!tr69_translate(dialect, &in, 1, &src->tr))
        return false;
    /* tr69's own lines are the file's, with no line of their own. */
    uint32_t file = srcfile_add(path);
    for (size_t i = 0; i < src->tr.nlines; i++) {
        if (src->tr.lines[i].file == 0)
            src->tr.lines[i].file = file;
    }
    return true;
}

static const char *source_text(const Source *src, size_t *len)
{
    const StrBuf *sb = src->translated ? &src->tr.text : &src->text;
    *len = sb->len;
    return sb_cstr(sb);
}

static void unload(Source *src)
{
    sb_free(&src->text);
    tr69_output_free(&src->tr);
}

/* Print one line per token: "line:col kind [payload]". */
static void dump_tokens(const char *path, const Tr69Options *dialect, const ScanOptions *opts)
{
    Source src;
    if (!load(path, dialect, &src)) {
        unload(&src);
        return;
    }

    StrPool pool;
    strpool_init(&pool);
    Scanner scanner;
    size_t len;
    const char *text = source_text(&src, &len);
    scanner_init(&scanner, &pool, srcfile_add(path), text, len);
    scanner_set_options(&scanner, opts);
    if (src.translated)
        scanner_set_line_map(&scanner, src.tr.lines, src.tr.nlines);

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
    unload(&src);
}

/*
 * Parse `-D name[=value]`'s argument into `d` (the name is copied into
 * `*name`, which the caller frees). As in ca65, the value is decimal, $hex
 * or 0xhex, optionally negative, and 0 if not given. False if invalid.
 */
static bool parse_define(const char *arg, AsmDefine *d, char **name)
{
    const char *eq = strchr(arg, '=');
    size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
    if (len == 0 || !((arg[0] >= 'A' && arg[0] <= 'Z') || (arg[0] >= 'a' && arg[0] <= 'z') ||
                      arg[0] == '_'))
        return false;
    for (size_t i = 1; i < len; i++) {
        char c = arg[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '_'))
            return false;
    }
    long long v = 0;
    if (eq) {
        const char *p = eq + 1;
        bool neg = *p == '-';
        if (neg)
            p++;
        int base = 10;
        if (*p == '$') {
            base = 16;
            p++;
        } else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            base = 16;
            p += 2;
        }
        if (*p == '\0')
            return false;
        for (; *p; p++) {
            int digit = *p >= '0' && *p <= '9'   ? *p - '0'
                        : *p >= 'a' && *p <= 'f' ? *p - 'a' + 10
                        : *p >= 'A' && *p <= 'F' ? *p - 'A' + 10
                                                 : 99;
            if (digit >= base)
                return false;
            v = v * base + digit;
            if (v > 0xFFFFFFFFLL)
                return false;
        }
        if (neg)
            v = -v;
    }
    *name = xmalloc(len + 1);
    memcpy(*name, arg, len);
    (*name)[len] = '\0';
    d->name = *name;
    d->value = (int32_t)(uint32_t)(v & 0xFFFFFFFF);
    return true;
}

/* --list-bytes' argument: 0, or 4 to 255. */
static bool parse_list_bytes(const char *arg, uint32_t *n)
{
    unsigned long v = 0;
    if (!*arg)
        return false;
    for (const char *p = arg; *p; p++) {
        if (*p < '0' || *p > '9' || v > 255)
            return false;
        v = v * 10 + (unsigned long)(*p - '0');
    }
    if (v != 0 && (v < 4 || v > 255))
        return false;
    *n = (uint32_t)v;
    return true;
}

/* --pagelength's argument: 32 to 127, or -1 (as in ca65) for no pages, which is 0. */
static bool parse_page_length(const char *arg, uint32_t *n)
{
    if (strcmp(arg, "-1") == 0) {
        *n = 0;
        return true;
    }
    unsigned long v = 0;
    if (!*arg)
        return false;
    for (const char *p = arg; *p; p++) {
        if (*p < '0' || *p > '9' || v > LISTING_MAX_PAGE)
            return false;
        v = v * 10 + (unsigned long)(*p - '0');
    }
    if (v < LISTING_MIN_PAGE || v > LISTING_MAX_PAGE)
        return false;
    *n = (uint32_t)v;
    return true;
}

/*
 * The default object file name: `path` with its extension (if the file
 * name has one) replaced by ".o". Caller frees.
 */
static char *object_name(const char *path)
{
    const char *base = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':')
            base = p + 1;
    }
    const char *dot = strrchr(base, '.');
    size_t len = dot && dot != base ? (size_t)(dot - path) : strlen(path);
    StrBuf sb = STRBUF_INIT;
    sb_appendn(&sb, path, len);
    sb_append(&sb, ".o");
    return sb_detach(&sb);
}

/*
 * Print "line: segment address bytes" per statement, ".." for bytes the
 * linker fills in; "(N bytes uninitialized)" for reserved space.
 */
static void dump_code(Asm *a)
{
    StrBuf line = STRBUF_INIT;
    for (size_t i = 0; i < a->nstmts; i++) {
        const AsmStmt *st = &a->stmts[i];
        const AsmSegment *sg = &a->segs[st->seg];
        sb_clear(&line);
        sb_printf(&line, "%lu: %s %04X", (unsigned long)st->pos.line,
                  strpool_str(&a->pool, sg->name), (unsigned)st->addr);
        if (st->len && !asm_initialized_byte(a, st->seg, st->offset)) {
            sb_printf(&line, " (%lu byte%s uninitialized)", (unsigned long)st->len,
                      st->len == 1 ? "" : "s");
            puts(sb_cstr(&line));
            continue;
        }
        for (size_t j = 0; j < st->len; j++) {
            if (asm_linked_byte(a, st->seg, st->offset + j))
                sb_append(&line, " ..");
            else
                sb_printf(&line, " %02x", sg->code[st->offset + j]);
        }
        puts(sb_cstr(&line));
    }
    sb_free(&line);
}

/*
 * Assemble a file (translated from `dialect`, if not NULL), and write its
 * object file to `output` (or the default name), or with `dump`, print its
 * code instead; its listing to `listing`, if not NULL; and the linker
 * configuration of its translation to `config`, if not NULL.
 */
static void assemble(const char *path, const Tr69Options *dialect, const char *output,
                     const char *listing, const char *config, const AsmOptions *opt, bool dump)
{
    Source src;
    if (!load(path, dialect, &src)) {
        unload(&src);
        return;
    }

    Asm a;
    asm_init(&a, opt);
    size_t len;
    const char *text = source_text(&src, &len);
    if (src.translated) /* the debug information has the original's size, not the translation's */
        dbg_file(&a.dbg, srcfile_add(path), src.text.len);
    bool ok = src.translated
                  ? asm_assemble_mapped(&a, path, text, len, src.tr.lines, src.tr.nlines)
                  : asm_assemble(&a, path, text, len);
    if (ok) {
        if (dump) {
            dump_code(&a);
        } else {
            ObjFile obj;
            obj_init(&obj);
            char *name = output ? NULL : object_name(path);
            if (objout_build(&a, &obj))
                obj_write(&obj, output ? output : name);
            free(name);
            obj_free(&obj);
        }
        if (listing && diag_error_count() == 0)
            listing_write(&a, path, listing);
        if (config && !dump && diag_error_count() == 0) {
            if (opt->org_blocks) {
                StrBuf cfg;
                sb_init(&cfg);
                blocks_config(&a, path, "bin", 0, &cfg);
                write_file(config, cfg.data, cfg.len);
                sb_free(&cfg);
            } else {
                write_file(config, src.tr.config.data, src.tr.config.len);
            }
        }
    }
    asm_free(&a);
    unload(&src);
}

static void free_options(const char **dirs, const char **bin_dirs, AsmDefine *defines,
                         char **names)
{
    for (size_t i = 0; names[i]; i++)
        free(names[i]);
    free(names);
    free(defines);
    free(dirs);
    free(bin_dirs);
}

int ca69_main(int argc, char **argv)
{
    diag_reset();
    diag_set_program("ca69");

    const char *input = NULL;
    const char *output = NULL;
    const char *listing = NULL;
    const char *config = NULL;
    const char *dialect_name = NULL;
    bool want_tokens = false;
    bool want_code = false;
    AsmOptions opt;
    asm_default_options(&opt);
    const char **dirs = xcalloc((size_t)argc, sizeof *dirs);
    const char **bin_dirs = xcalloc((size_t)argc, sizeof *bin_dirs);
    AsmDefine *defines = xcalloc((size_t)argc, sizeof *defines);
    char **names = xcalloc((size_t)argc, sizeof *names);
    const char **features = xcalloc((size_t)argc, sizeof *features);
    size_t nfeatures = 0;
    /* -D's arguments, read once the dialect is known. */
    const char **define_args = xcalloc((size_t)argc, sizeof *define_args);
    size_t ndefine_args = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            free_options(dirs, bin_dirs, defines, names);
            free(features);
            free(define_args);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("ca69 %s\n", CA69_VERSION_STRING);
            free_options(dirs, bin_dirs, defines, names);
            free(features);
            free(define_args);
            return 0;
        } else if (strcmp(arg, "-o") == 0) {
            if (i + 1 < argc)
                output = argv[++i];
            else
                diag_error(NULL, "-o needs a file name");
        } else if (strcmp(arg, "--dump-tokens") == 0) {
            want_tokens = true;
        } else if (strcmp(arg, "-A") == 0 || strcmp(arg, "--absolute") == 0) {
            opt.org_blocks = true;
        } else if (strcmp(arg, "--cpu") == 0) {
            const char *name = i + 1 < argc ? argv[++i] : NULL;
            if (name && strcmp(name, "6809") == 0)
                opt.cpu = CPU_6809;
            else if (name && strcmp(name, "6309") == 0)
                opt.cpu = CPU_6309;
            else
                diag_error(NULL, "--cpu needs 6809 or 6309");
        } else if (strcmp(arg, "--feature") == 0) {
            const char *name = i + 1 < argc ? argv[++i] : NULL;
            AsmFeature f = name ? asm_set_feature(&opt, name, true) : ASM_FEATURE_UNKNOWN;
            if (!name)
                diag_error(NULL, "--feature needs a feature name");
            else if (f == ASM_FEATURE_UNKNOWN)
                diag_error(NULL, "ca69 has no feature '%s'", name);
            else if (f == ASM_FEATURE_IGNORED)
                diag_warning(NULL, "the feature addrsize does nothing: '.addrsize' always works");
        } else if (strcmp(arg, "-i") == 0 || strcmp(arg, "--ignore-case") == 0) {
            opt.scan.ignore_case = true;
        } else if (strncmp(arg, "-D", 2) == 0) {
            const char *def = arg[2] ? arg + 2 : i + 1 < argc ? argv[++i] : NULL;
            if (!def)
                diag_error(NULL, "-D needs a definition (NAME or NAME=VALUE)");
            else
                define_args[ndefine_args++] = def;
        } else if (strcmp(arg, "-I") == 0 || strcmp(arg, "--include-dir") == 0) {
            if (i + 1 < argc)
                dirs[opt.ninclude_dirs++] = argv[++i];
            else
                diag_error(NULL, "%s needs a directory", arg);
        } else if (strcmp(arg, "--bin-include-dir") == 0) {
            if (i + 1 < argc)
                bin_dirs[opt.nbin_include_dirs++] = argv[++i];
            else
                diag_error(NULL, "%s needs a directory", arg);
        } else if (strcmp(arg, "-g") == 0 || strcmp(arg, "--debug-info") == 0) {
            opt.debug_info = true;
        } else if (strcmp(arg, "-l") == 0 || strcmp(arg, "--listing") == 0) {
            if (i + 1 < argc)
                listing = argv[++i];
            else
                diag_error(NULL, "%s needs a file name", arg);
        } else if (strcmp(arg, "--list-bytes") == 0) {
            const char *n = i + 1 < argc ? argv[++i] : NULL;
            if (!n || !parse_list_bytes(n, &opt.list_bytes))
                diag_error(NULL, "--list-bytes needs a number from 4 to 255, or 0 for no limit");
        } else if (strcmp(arg, "--pagelength") == 0) {
            const char *n = i + 1 < argc ? argv[++i] : NULL;
            if (!n || !parse_page_length(n, &opt.page_length))
                diag_error(NULL, "--pagelength needs a number from %d to %d, or -1 for no pages",
                           LISTING_MIN_PAGE, LISTING_MAX_PAGE);
        } else if (strcmp(arg, "--list-expansions") == 0) {
            opt.list_expansions = true;
        } else if (strcmp(arg, "--dialect") == 0) {
            if (i + 1 < argc)
                dialect_name = argv[++i];
            else
                diag_error(NULL, "--dialect needs a dialect's name (a09, as9 or asmb)");
        } else if (strcmp(arg, "--dialect-feature") == 0) {
            if (i + 1 < argc)
                features[nfeatures++] = argv[++i];
            else
                diag_error(NULL, "--dialect-feature needs a feature's name (parentheses)");
        } else if (strcmp(arg, "--ld-config") == 0) {
            if (i + 1 < argc)
                config = argv[++i];
            else
                diag_error(NULL, "--ld-config needs a file name");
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

    opt.include_dirs = dirs;
    opt.bin_include_dirs = bin_dirs;
    opt.listing = listing != NULL;
    opt.defines = defines;
    Tr69Options dialect;
    memset(&dialect, 0, sizeof dialect);
    Tr69Define *dialect_defines = xcalloc(ndefine_args + 1, sizeof *dialect_defines);
    if (dialect_name && !tr69_find_dialect(dialect_name, &dialect.dialect))
        diag_error(NULL, "ca69 has no dialect '%s' (it has a09, as9 and asmb)", dialect_name);
    else if (dialect_name && opt.org_blocks)
        diag_error(NULL, "-A can't be used with --dialect, whose translation has a segment "
                         "for each ORG already");
    else if (config && !dialect_name && !opt.org_blocks)
        diag_error(NULL, "--ld-config writes the configuration of a translation or of -A's "
                         "blocks: it needs --dialect or -A");
    else if (nfeatures && !dialect_name)
        diag_error(NULL, "--dialect-feature changes how a translation reads its source: it "
                         "needs --dialect");
    for (size_t i = 0; diag_error_count() == 0 && i < nfeatures; i++) {
        if (!tr69_set_feature(&dialect, features[i]))
            diag_error(NULL, "the %s dialect has no feature '%s' (%s)", dialect_name,
                           features[i], tr69_features_note(dialect.dialect));
    }
    /* -D defines constants, but with the a09 dialect it gives a09's -D
       values to the translation, which defines them (the assembler doesn't
       again), and with the asmb dialect, the text of ASMB's command-line
       parameters. */
    bool asmb = dialect_name && dialect.dialect == TR69_DIALECT_ASMB;
    size_t nnames = 0;
    for (size_t i = 0; diag_error_count() == 0 && i < ndefine_args; i++) {
        const char *def = define_args[i];
        if (asmb) {
            if (!tr69_parse_parameter(def, &dialect_defines[dialect.ndefines], &names[nnames]))
                diag_error(NULL, "invalid parameter '%s' (use A=TEXT, B=TEXT or C=TEXT, for &A, "
                                 "&B or &C)", def);
            else
                dialect.ndefines++;
        } else if (!parse_define(def, &defines[opt.ndefines], &names[nnames])) {
            diag_error(NULL, "invalid definition '%s' (use NAME or NAME=VALUE)", def);
        } else {
            opt.ndefines++;
        }
        if (names[nnames])
            nnames++;
    }
    if (dialect_name && dialect.dialect == TR69_DIALECT_A09 && opt.ndefines) {
        for (size_t i = 0; i < opt.ndefines; i++) {
            dialect_defines[i].name = defines[i].name;
            dialect_defines[i].value = defines[i].value;
        }
        dialect.ndefines = opt.ndefines;
        opt.ndefines = 0;
    }
    dialect.defines = dialect_defines;
    const Tr69Options *dp = dialect_name ? &dialect : NULL;
    if (diag_error_count() == 0) {
        if (!input)
            diag_error(NULL, "no input file (try 'ca69 --help')");
        else if (want_tokens)
            dump_tokens(input, dp, &opt.scan);
        else
            assemble(input, dp, output, listing, config, &opt, want_code);
    }
    free_options(dirs, bin_dirs, defines, names);
    free(features);
    free(define_args);
    free(dialect_defines);
    return diag_error_count() ? 1 : 0;
}
