/* ld69: linker for ca69 object files (ld65-style configuration). */

#include <stdio.h>
#include <string.h>

#include "common/diag.h"
#include "ld69/config.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: ld69 -C config [options] file.o...\n"
          "\n"
          "Options:\n"
          "  -C, --config FILE  Read the linker configuration from FILE\n"
          "  -o FILE            Name the output file (default a.out)\n"
          "  -h, --help         Show this help and exit\n"
          "  -V, --version      Show the version and exit\n",
          out);
}

int main(int argc, char **argv)
{
    diag_set_program("ld69");

    const char *config_path = NULL;
    const char *output = "a.out";
    int ninputs = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("ld69 %s\n", CA69_VERSION_STRING);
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
        } else if (arg[0] == '-' && arg[1] != '\0') {
            diag_error(NULL, "unknown option '%s'", arg);
        } else {
            ninputs++;
        }
    }
    (void)output; /* written by a later task */

    if (diag_error_count() == 0) {
        if (!config_path)
            diag_error(NULL, "no linker configuration (use -C file)");
        else if (ninputs == 0)
            diag_error(NULL, "no input files (try 'ld69 --help')");
    }
    if (diag_error_count() == 0) {
        Config cfg;
        config_init(&cfg);
        if (config_read(&cfg, config_path))
            diag_error(NULL, "linking is not implemented yet");
        config_free(&cfg);
    }
    return diag_error_count() ? 1 : 0;
}
