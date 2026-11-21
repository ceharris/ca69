/* od69: print the contents of ca69 object files. */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/libfile.h"
#include "common/objfile.h"
#include "common/strbuf.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: od69 [options] file...\n"
          "\n"
          "Prints the segments, fixups, imports, exports, assertions and debug\n"
          "information of each object file. For a library, prints its members, with\n"
          "the names they export, then each member as an object file.\n"
          "\n"
          "Options:\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n",
          out);
}

/* Print an object file; false after reporting an error. */
static bool dump_object(StrBuf *out, const char *name, const uint8_t *data, size_t len)
{
    ObjFile obj;
    obj_init(&obj);
    bool ok = obj_decode(&obj, name, data, len);
    if (ok)
        obj_print(out, &obj);
    obj_free(&obj);
    return ok;
}

/*
 * Print a library's index, then each member, after a "lib(member):" line;
 * false after reporting an error.
 */
static bool dump_library(StrBuf *out, const char *path, const uint8_t *data, size_t len)
{
    LibFile lib;
    lib_init(&lib);
    bool ok = lib_decode(&lib, path, data, len);
    if (ok) {
        for (size_t i = 0; i < lib.nmembers; i++) {
            const LibMember *m = &lib.members[i];
            sb_printf(out, "member %s: %lu bytes, ", m->name, (unsigned long)m->size);
            sb_append(out, m->nexports ? "exports" : "no exports");
            for (size_t j = 0; j < m->nexports; j++)
                sb_printf(out, " %s", m->exports[j]);
            sb_appendc(out, '\n');
        }
        for (size_t i = 0; i < lib.nmembers; i++) {
            const LibMember *m = &lib.members[i];
            StrBuf name = STRBUF_INIT;
            sb_printf(&name, "%s(%s)", path, m->name);
            sb_printf(out, "\n%s:\n", sb_cstr(&name));
            ok = dump_object(out, sb_cstr(&name), m->data, m->size);
            sb_free(&name);
            if (!ok)
                break;
        }
    }
    lib_free(&lib);
    return ok;
}

/*
 * Print one object file or library (told apart by their magic), after a
 * "name:" line if there are several files.
 */
static void dump(const char *path, bool header)
{
    StrBuf data = STRBUF_INIT;
    if (read_file(path, &data)) {
        const uint8_t *bytes = (const uint8_t *)sb_cstr(&data);
        StrBuf out = STRBUF_INIT;
        if (header)
            sb_printf(&out, "%s:\n", path);
        bool ok = lib_is_library(bytes, data.len) ? dump_library(&out, path, bytes, data.len)
                                                  : dump_object(&out, path, bytes, data.len);
        if (ok)
            fputs(sb_cstr(&out), stdout);
        sb_free(&out);
    }
    sb_free(&data);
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
