/* ld69: linker for ca69 object files (ld65-style configuration). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"
#include "ld69/config.h"
#include "ld69/link.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: ld69 -C config [options] file.o...\n"
          "\n"
          "Options:\n"
          "  -C, --config FILE  Read the linker configuration from FILE\n"
          "  -o FILE            Name the output file (default a.out)\n"
          "  -m, --mapfile FILE Write a map file to FILE\n"
          "  -vm                Make the map file verbose: list empty segments\n"
          "                     and every export\n"
          "  -Ln FILE           Write a label file (NAME=0xVALUE lines) to FILE:\n"
          "                     every export, then the labels of objects\n"
          "                     assembled with ca69 -g\n"
          "  -h, --help         Show this help and exit\n"
          "  -V, --version      Show the version and exit\n",
          out);
}

/* Link the objects; errors are reported through diag. */
static void link_files(const char *config_path, const char **inputs, size_t ninputs,
                       const char *output, const char *map, bool verbose_map,
                       const char *labels)
{
    Config cfg;
    config_init(&cfg);
    if (config_read(&cfg, config_path)) {
        Linker l;
        link_init(&l, &cfg);
        bool ok = true;
        for (size_t i = 0; i < ninputs; i++)
            ok = link_read_object(&l, inputs[i]) && ok;
        if (ok && link_run(&l) && link_write(&l, output)) {
            if (map)
                link_write_map(&l, map, verbose_map);
            if (labels)
                link_write_labels(&l, labels);
        }
        link_free(&l);
    }
    config_free(&cfg);
}

int main(int argc, char **argv)
{
    diag_set_program("ld69");

    const char *config_path = NULL;
    const char *output = "a.out";
    const char *map = NULL;
    bool verbose_map = false;
    const char *labels = NULL;
    const char **inputs = xcalloc((size_t)argc, sizeof *inputs);
    size_t ninputs = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            free(inputs);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("ld69 %s\n", CA69_VERSION_STRING);
            free(inputs);
            return 0;
        } else if (strcmp(arg, "-C") == 0 || strcmp(arg, "--config") == 0) {
            if (i + 1 < argc)
                config_path = argv[++i];
            else
                diag_error(NULL, "%s needs a file name", arg);
        } else if (strcmp(arg, "-o") == 0) {
            if (i + 1 < argc)
                output = argv[++i];
            else
                diag_error(NULL, "-o needs a file name");
        } else if (strcmp(arg, "-m") == 0 || strcmp(arg, "--mapfile") == 0) {
            if (i + 1 < argc)
                map = argv[++i];
            else
                diag_error(NULL, "%s needs a file name", arg);
        } else if (strcmp(arg, "-Ln") == 0) {
            if (i + 1 < argc)
                labels = argv[++i];
            else
                diag_error(NULL, "-Ln needs a file name");
        } else if (strcmp(arg, "-vm") == 0) {
            verbose_map = true; /* as in ld65, nothing without -m */
        } else if (arg[0] == '-' && arg[1] != '\0') {
            diag_error(NULL, "unknown option '%s'", arg);
        } else {
            inputs[ninputs++] = arg;
        }
    }
    if (diag_error_count() == 0) {
        if (!config_path)
            diag_error(NULL, "no linker configuration (use -C file)");
        else if (ninputs == 0)
            diag_error(NULL, "no input files (try 'ld69 --help')");
    }
    if (diag_error_count() == 0)
        link_files(config_path, inputs, ninputs, output, map, verbose_map, labels);
    free(inputs);
    return diag_error_count() ? 1 : 0;
}
