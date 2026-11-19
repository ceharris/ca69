/* tr69: translate legacy 6809 sources into ca69 sources. */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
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
          "                   assembler)\n"
          "  -o FILE          Write the translation to FILE (default: the first\n"
          "                   file's name, with its extension replaced by .s)\n"
          "  --ld-config FILE Write a linker configuration for the translation to\n"
          "                   FILE: each ORG at its address, the output as S-records\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n",
          out);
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
    const char **inputs = xcalloc((size_t)argc, sizeof *inputs);
    size_t ninputs = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            free(inputs);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("tr69 %s\n", CA69_VERSION_STRING);
            free(inputs);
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
                diag_error(NULL, "--dialect needs a dialect's name (as9)");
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
            diag_error(NULL, "tr69 has no dialect '%s' (it has as9)", dialect);
        else if (!ninputs)
            diag_error(NULL, "no input file (try 'tr69 --help')");
    }

    char *default_name = NULL;
    if (diag_error_count() == 0 && !output) {
        default_name = output_name(inputs[0]);
        output = default_name;
    }
    for (size_t i = 0; diag_error_count() == 0 && i < ninputs; i++) {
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
            if (write_file(output, out.text.data, out.text.len) && config)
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
    return diag_error_count() ? 1 : 0;
}
