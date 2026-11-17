/* od69: print the contents of ca69 object files. */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "common/diag.h"
#include "common/objfile.h"
#include "common/strbuf.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: od69 [options] file...\n"
          "\n"
          "Prints the segments, fixups, imports, exports, assertions and labels of\n"
          "each object file.\n"
          "\n"
          "Options:\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n",
          out);
}

/* Print one object file, after a "name:" line if there are several. */
static void dump(const char *path, bool header)
{
    ObjFile obj;
    obj_init(&obj);
    if (obj_read(&obj, path)) {
        StrBuf out = STRBUF_INIT;
        if (header)
            sb_printf(&out, "%s:\n", path);
        obj_print(&out, &obj);
        fputs(sb_cstr(&out), stdout);
        sb_free(&out);
    }
    obj_free(&obj);
}

int main(int argc, char **argv)
{
    diag_set_program("od69");

    int ninputs = 0;
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("od69 %s\n", CA69_VERSION_STRING);
            return 0;
        } else if (arg[0] == '-' && arg[1] != '\0') {
            diag_error(NULL, "unknown option '%s'", arg);
        } else {
            ninputs++;
        }
    }
    if (diag_error_count() == 0 && ninputs == 0)
        diag_error(NULL, "no input files (try 'od69 --help')");
    if (diag_error_count() != 0)
        return 1;

    bool first = true;
    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0')
            continue;
        if (ninputs > 1 && !first)
            putchar('\n');
        dump(argv[i], ninputs > 1);
        first = false;
    }
    return diag_error_count() ? 1 : 0;
}
