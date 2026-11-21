/* ar69: make and change libraries of ca69 object files, as ar65 does. */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/libfile.h"
#include "common/strbuf.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: ar69 [v...] operation library [file...]\n"
          "\n"
          "Operations:\n"
          "  r    Add object files to the library, replacing members of the same\n"
          "       name (the library is made if there is none)\n"
          "  d    Delete the named members\n"
          "  t    List the members (with v, their sizes too)\n"
          "  x    Extract members, each to the file named\n"
          "  v    Be more verbose (before the operation, or as its second letter)\n"
          "\n"
          "Options:\n"
          "  -h, --help       Show this help and exit\n"
          "  -V, --version    Show the version and exit\n",
          out);
}

static unsigned verbosity;

/* Read an existing library; false after reporting an error. */
static bool open_library(LibFile *lib, const char *path)
{
    if (!file_exists(path)) {
        diag_error(NULL, "library '%s' does not exist", path);
        return false;
    }
    return lib_read(lib, path);
}

/*
 * Write the library, after warning about each export that an earlier
 * member exports too (and, with v v, listing each member's exports).
 */
static bool write_library(const LibFile *lib, const char *path)
{
    for (size_t i = 0; i < lib->nmembers; i++) {
        const LibMember *m = &lib->members[i];
        if (verbosity >= 2)
            printf("Member '%s' (%lu export%s):\n", m->name, (unsigned long)m->nexports,
                   m->nexports == 1 ? "" : "s");
        for (size_t j = 0; j < m->nexports; j++) {
            if (verbosity >= 2)
                printf("  %s\n", m->exports[j]);
            for (size_t k = 0; k < i; k++) {
                const LibMember *other = &lib->members[k];
                for (size_t e = 0; e < other->nexports; e++) {
                    if (strcmp(other->exports[e], m->exports[j]) == 0)
                        diag_warning(NULL,
                                     "export '%s' of member '%s' in library '%s' is "
                                     "duplicated in member '%s'",
                                     m->exports[j], other->name, path, m->name);
                }
            }
        }
    }
    fflush(stdout);
    return lib_write(lib, path);
}

static bool add_files(LibFile *lib, const char *path, char **files, int nfiles)
{
    if (file_exists(path)) {
        if (!lib_read(lib, path))
            return false;
    } else if (verbosity >= 1) {
        printf("ar69: Library '%s' will be created.\n", path);
    }
    for (int i = 0; i < nfiles; i++) {
        const char *name = lib_member_name(files[i]);
        if (*name == '\0') {
            diag_error(NULL, "cannot make a member name from '%s'", files[i]);
            return false;
        }
        StrBuf data = STRBUF_INIT;
        bool ok = read_file(files[i], &data) &&
                  lib_add(lib, name, (const uint8_t *)sb_cstr(&data), data.len, files[i]);
        sb_free(&data);
        if (!ok)
            return false;
    }
    return write_library(lib, path);
}

static bool delete_members(LibFile *lib, const char *path, char **names, int nnames)
{
    if (!open_library(lib, path))
        return false;
    for (int i = 0; i < nnames; i++) {
        if (!lib_remove(lib, names[i]))
            diag_warning(NULL, "member '%s' not found in library '%s'", names[i], path);
    }
    return write_library(lib, path);
}

static bool list_members(LibFile *lib, const char *path)
{
    if (!open_library(lib, path))
        return false;
    for (size_t i = 0; i < lib->nmembers; i++) {
        if (verbosity >= 1)
            printf("%5lu ", (unsigned long)lib->members[i].size);
        printf("%s\n", lib->members[i].name);
    }
    return true;
}

static bool extract_members(LibFile *lib, const char *path, char **files, int nfiles)
{
    if (!open_library(lib, path))
        return false;
    for (int i = 0; i < nfiles; i++) {
        const char *name = lib_member_name(files[i]);
        if (*name == '\0') {
            diag_error(NULL, "cannot make a member name from '%s'", files[i]);
            return false;
        }
        size_t m = lib_find(lib, name);
        if (m == lib->nmembers) {
            diag_error(NULL, "member '%s' not found in library '%s'", name, path);
            return false;
        }
        if (!write_file(files[i], lib->members[m].data, lib->members[m].size))
            return false;
    }
    return true;
}

/* Run the operation `op` on the library and files that follow it. */
static void run(char op, char **args, int nargs)
{
    static const char *const no_files[] = {
        ['r'] = "no object files to add",
        ['d'] = "no members to delete",
        ['x'] = "no object files to extract",
    };
    if (nargs < 1) {
        diag_error(NULL, "no library name given");
        return;
    }
    if (op == 't' && nargs > 2) {
        diag_error(NULL, "too many arguments");
        return;
    }
    if (op != 't' && nargs < 2) {
        diag_error(NULL, "%s", no_files[(unsigned char)op]);
        return;
    }
    LibFile lib;
    lib_init(&lib);
    switch (op) {
    case 'r':
        add_files(&lib, args[0], args + 1, nargs - 1);
        break;
    case 'd':
        delete_members(&lib, args[0], args + 1, nargs - 1);
        break;
    case 't':
        list_members(&lib, args[0]);
        break;
    case 'x':
        extract_members(&lib, args[0], args + 1, nargs - 1);
        break;
    default:
        break;
    }
    lib_free(&lib);
}

int main(int argc, char **argv)
{
    diag_set_program("ar69");

    if (argc < 2) {
        usage(stderr);
        return 1;
    }
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("ar69 %s\n", CA69_VERSION_STRING);
            return 0;
        } else if (strcmp(arg, "v") == 0) {
            verbosity++;
            continue;
        }
        /*
         * The operation, as in ar65: only its first letter counts, but for
         * a 'v' second, and it takes the rest of the command line. 'a' and
         * 'l' are ar65's old names for 'r' and 't'.
         */
        char op = arg[0];
        if (op == 'a')
            op = 'r';
        else if (op == 'l')
            op = 't';
        if (op != 'r' && op != 'd' && op != 't' && op != 'x') {
            diag_error(NULL, "unknown operation '%s' (try 'ar69 --help')", arg);
            return 1;
        }
        if (arg[1] == 'v')
            verbosity++;
        run(op, argv + i + 1, argc - i - 1);
        return diag_error_count() ? 1 : 0;
    }
    diag_error(NULL, "no operation given (try 'ar69 --help')");
    return 1;
}
