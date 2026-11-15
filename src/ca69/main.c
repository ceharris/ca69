/* ca69: 6809/6309 cross-assembler (ca65 syntax). */

#include <stdio.h>
#include <string.h>

#include "common/diag.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: ca69 [options] file\n"
          "\n"
          "Options:\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n",
          out);
}

int main(int argc, char **argv)
{
    diag_set_program("ca69");

    const char *input = NULL;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("ca69 %s\n", CA69_VERSION_STRING);
            return 0;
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
        else
            diag_error(NULL, "assembly is not implemented yet");
    }
    return diag_error_count() ? 1 : 0;
}
