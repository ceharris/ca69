/* tr69: translate legacy 6809 sources into ca69 sources. */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/srcpos.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "tr69/tr69.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: tr69 --dialect NAME [options] file...\n"
          "\n"
          "Translates sources written for a legacy assembler into one ca69 source\n"
          "that assembles and links to the same bytes at the same addresses. The\n"
          "files are read as one source, as the legacy assembler reads them.\n"
          "\n"
          "Options:\n"
          "  --dialect NAME   The legacy assembler: as9 (the Motorola freeware 6809\n"
          "                   assembler), a09 (L. C. Benschop's and Hermann Seib's)\n"
          "                   or asmb (TSC's 6809 assembler under FLEX)\n"
          "  -D, --define NAME[=VALUE]\n"
          "                   (a09) Define NAME before the first line, as a09's -D\n"
          "                   does; VALUE is decimal, $hex or 0xhex, 0 if not given\n"
          "                   (asmb) Give ASMB's command-line parameter &A, &B or &C\n"
          "                   (NAME A, B or C) the text VALUE, empty if not given\n"
          "  -o FILE          Write the translation to FILE (default: the first\n"
          "                   file's name, with its extension replaced by .s)\n"
          "  --dialect-feature NAME\n"
          "                   Read the dialect with an extension: parentheses (as9:\n"
          "                   group terms, within its left-to-right order)\n"
          "  --ld-config FILE Write a linker configuration for the translation to\n"
          "                   FILE: each ORG at its address, the output as S-records\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n"
          "\n"
          "Debugging option (it writes no file):\n"
          "  --dump-lines     Print each line of the translation after the source\n"
          "                   file and line it came from (FILE:LINE and a tab, or\n"
          "                   '-' and a tab for tr69's own lines)\n",
          out);
}

/* Print each line of the translation after the source line it came from. */
static void dump_lines(const Tr69Output *out)
{
    const char *p = sb_cstr(&out->text);
    for (size_t i = 0; i < out->nlines && *p; i++) {
        const char *end = strchr(p, '\n');
        size_t len = end ? (size_t)(end - p) : strlen(p);
        SrcPos pos = out->lines[i];
        if (pos.line)
            printf("%s:%lu\t%.*s\n", srcfile_name(pos.file), (unsigned long)pos.line, (int)len, p);
        else
            printf("-\t%.*s\n", (int)len, p);
        p += len + (end != NULL);
    }
}

/*
 * Parse -D's argument, NAME[=VALUE], into `d`, its name pointing into
 * `arg`'s copy in `*name` (which the caller frees). NAME is as a09
 * writes names; VALUE is decimal, $hex or 0xhex, optionally negative,
 * and 0 if not given. False if it is neither.
 */
static bool parse_define(const char *arg, Tr69Define *d, char **name)
{
    const char *eq = strchr(arg, '=');
    size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
    if (len == 0 || !((arg[0] >= 'A' && arg[0] <= 'Z') || (arg[0] >= 'a' && arg[0] <= 'z')))
        return false;
    for (size_t i = 1; i < len; i++) {
        char c = arg[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '.'))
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

/*
 * Parse -D's argument for the asmb dialect, NAME[=TEXT], NAME being A, B
 * or C (a command-line parameter of ASMB's), into `d`, its name and text
 * pointing into `arg`'s copy in `*name` (which the caller frees).
 */
static bool parse_parameter(const char *arg, Tr69Define *d, char **name)
{
    if (arg[0] < 'A' || arg[0] > 'C' || (arg[1] != '\0' && arg[1] != '='))
        return false;
    *name = xstrdup(arg);
    (*name)[1] = '\0';
    d->name = *name;
    d->value = 0;
    d->text = arg[1] ? *name + 2 : "";
    return true;
}

/* `path` with its extension (if the file name has one) replaced by ".s". */
static char *output_name(const char *path)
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
    sb_append(&sb, ".s");
    return sb_detach(&sb);
}

int main(int argc, char **argv)
{
    diag_set_program("tr69");

    const char *output = NULL;
    const char *config = NULL;
    const char *dialect = NULL;
    bool want_lines = false;
    const char **inputs = xcalloc((size_t)argc, sizeof *inputs);
    size_t ninputs = 0;
    const char **features = xcalloc((size_t)argc, sizeof *features);
    size_t nfeatures = 0;
    const char **define_args = xcalloc((size_t)argc, sizeof *define_args);
    size_t ndefine_args = 0;
    Tr69Define *defines = xcalloc((size_t)argc, sizeof *defines);
    char **names = xcalloc((size_t)argc, sizeof *names);
    size_t ndefines = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            free(inputs);
            free(define_args);
            free(features);
            free(names);
            free(defines);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("tr69 %s\n", CA69_VERSION_STRING);
            free(inputs);
            free(define_args);
            free(features);
            free(names);
            free(defines);
            return 0;
        } else if (strcmp(arg, "-o") == 0) {
            if (i + 1 < argc)
                output = argv[++i];
            else
                diag_error(NULL, "-o needs a file name");
        } else if (strcmp(arg, "--ld-config") == 0) {
            if (i + 1 < argc)
                config = argv[++i];
            else
                diag_error(NULL, "--ld-config needs a file name");
        } else if (strcmp(arg, "--dialect") == 0) {
            if (i + 1 < argc)
                dialect = argv[++i];
            else
                diag_error(NULL, "--dialect needs a dialect's name (a09, as9 or asmb)");
        } else if (strcmp(arg, "--dump-lines") == 0) {
            want_lines = true;
        } else if (strncmp(arg, "-D", 2) == 0 || strcmp(arg, "--define") == 0) {
            const char *def = arg[1] == 'D' && arg[2] ? arg + 2 : i + 1 < argc ? argv[++i] : NULL;
            if (!def)
                diag_error(NULL, "-D needs a definition (NAME or NAME=VALUE)");
            else
                define_args[ndefine_args++] = def;
        } else if (strcmp(arg, "--dialect-feature") == 0) {
            if (i + 1 < argc)
                features[nfeatures++] = argv[++i];
            else
                diag_error(NULL, "--dialect-feature needs a feature's name (parentheses)");
        } else if (arg[0] == '-' && arg[1] != '\0') {
            diag_error(NULL, "unknown option '%s'", arg);
        } else {
            inputs[ninputs++] = arg;
        }
    }

    Tr69Options opt;
    memset(&opt, 0, sizeof opt);
    if (diag_error_count() == 0) {
        if (!dialect)
            diag_error(NULL, "no dialect given: name the legacy assembler with --dialect "
                             "(as9)");
        else if (!tr69_find_dialect(dialect, &opt.dialect))
            diag_error(NULL, "tr69 has no dialect '%s' (it has a09, as9 and asmb)", dialect);
        for (size_t i = 0; diag_error_count() == 0 && i < nfeatures; i++) {
            if (!tr69_set_feature(&opt, features[i]))
                diag_error(NULL, "the %s dialect has no feature '%s' (%s)", dialect,
                           features[i], tr69_features_note(opt.dialect));
        }
        if (diag_error_count() == 0 && ndefine_args && opt.dialect == TR69_DIALECT_AS9)
            diag_error(NULL, "-D gives values for the a09 and asmb dialects: the %s dialect "
                             "has none (%s has no -D)", dialect, dialect);
        for (size_t i = 0; diag_error_count() == 0 && i < ndefine_args; i++) {
            const char *def = define_args[i];
            if (opt.dialect == TR69_DIALECT_ASMB) {
                if (parse_parameter(def, &defines[ndefines], &names[ndefines]))
                    ndefines++;
                else
                    diag_error(NULL, "invalid parameter '%s' (use A=TEXT, B=TEXT or C=TEXT, "
                                     "for &A, &B or &C)", def);
            } else if (parse_define(def, &defines[ndefines], &names[ndefines])) {
                ndefines++;
            } else {
                diag_error(NULL, "invalid definition '%s' (use NAME or NAME=VALUE)", def);
            }
        }
        opt.defines = defines;
        opt.ndefines = ndefines;
        if (diag_error_count() == 0 && !ninputs)
            diag_error(NULL, "no input file (try 'tr69 --help')");
    }

    char *default_name = NULL;
    if (diag_error_count() == 0 && !output && !want_lines) {
        default_name = output_name(inputs[0]);
        output = default_name;
    }
    for (size_t i = 0; diag_error_count() == 0 && output && i < ninputs; i++) {
        if (strcmp(inputs[i], output) == 0 || (config && strcmp(inputs[i], config) == 0))
            diag_error(NULL, "'%s' is an input file; name another output with %s", inputs[i],
                       strcmp(inputs[i], output) == 0 ? "-o" : "--ld-config");
    }

    if (diag_error_count() == 0) {
        StrBuf *texts = xcalloc(ninputs, sizeof *texts);
        Tr69Source *srcs = xcalloc(ninputs, sizeof *srcs);
        bool all_read = true;
        for (size_t i = 0; i < ninputs; i++) {
            all_read = read_file(inputs[i], &texts[i]) && all_read;
            srcs[i].name = inputs[i];
            srcs[i].text = sb_cstr(&texts[i]);
            srcs[i].len = texts[i].len;
        }
        Tr69Output out;
        tr69_output_init(&out);
        if (all_read && tr69_translate(&opt, srcs, ninputs, &out)) {
            if (want_lines)
                dump_lines(&out);
            else if (write_file(output, out.text.data, out.text.len) && config)
                write_file(config, out.config.data, out.config.len);
        }
        tr69_output_free(&out);
        for (size_t i = 0; i < ninputs; i++)
            sb_free(&texts[i]);
        free(texts);
        free(srcs);
    }
    free(default_name);
    free(inputs);
    free(define_args);
    free(features);
    for (size_t i = 0; i < ndefines; i++)
        free(names[i]);
    free(names);
    free(defines);
    return diag_error_count() ? 1 : 0;
}
