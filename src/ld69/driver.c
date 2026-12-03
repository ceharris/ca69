/* The ld69 command, as ld69_main(): the linker. */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ld69/driver.h"
#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "ld69/config.h"
#include "ld69/link.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: ld69 -C config [options] file...\n"
          "\n"
          "The files are object files and libraries, linked in the order given; a\n"
          "library links only the members that what comes before it needs.\n"
          "\n"
          "Options:\n"
          "  -C, --config FILE  Read the linker configuration from FILE\n"
          "  -o FILE            Name the output file (default a.out)\n"
          "  -m, --mapfile FILE Write a map file to FILE\n"
          "  -vm                Make the map file verbose: list empty segments\n"
          "                     and every export\n"
          "  -Ln FILE           Write a label file to FILE: every export, then the\n"
          "                     labels of objects assembled with ca69 -g\n"
          "  --label-format FMT Write the label file as FMT: generic (NAME=0xVALUE\n"
          "                     lines, the default) or vice (al 00VALUE .NAME)\n"
          "  --dbgfile FILE     Write a debug file to FILE (cc65's format): the\n"
          "                     files, modules and segments, and the lines, scopes\n"
          "                     and symbols of objects assembled with ca69 -g\n"
          "  -e, --entry SYM    Give the entry point, a symbol or an address, in\n"
          "                     S-records' S9 record, an Intel HEX type 05 record\n"
          "                     and a FLEX binary's transfer address\n"
          "  --lib FILE         Link the library FILE (looked for as a library)\n"
          "  --obj FILE         Link the object file FILE (looked for as an object)\n"
          "  -L, --lib-path DIR Look for libraries in DIR too\n"
          "  --obj-path DIR     Look for object files in DIR too\n"
          "  -u, --force-import SYM[:SIZE]\n"
          "                     Import SYM (SIZE absolute or direct), as if an\n"
          "                     object did\n"
          "  -D, --define SYM[=VALUE]\n"
          "                     Define SYM (VALUE $hex, 0xhex, 0octal or decimal;\n"
          "                     default 0)\n"
          "  -S, --start-addr ADDR\n"
          "                     Set %S in the configuration (default $200, or\n"
          "                     its FEATURES STARTADDRESS)\n"
          "  -h, --help         Show this help and exit\n"
          "  -V, --version      Show the version and exit\n"
          "\n"
          "A file named *.lib or *.a, or given with --lib, is looked for in the\n"
          "current directory, then each -L directory, then the directory in\n"
          "LD69_LIB; one named *.o or *.obj, or given with --obj, likewise with\n"
          "--obj-path and LD69_OBJ. Other names are used as given.\n",
          out);
}

typedef enum InputKind {
    INPUT_ANY,          /* by its name's extension */
    INPUT_LIB,
    INPUT_OBJ
} InputKind;

typedef struct Input {
    const char *name;
    InputKind kind;
} Input;

/* Directories to look for files in. */
typedef struct SearchPath {
    const char **dirs;
    size_t ndirs;
    size_t cap;
} SearchPath;

static void add_dir(SearchPath *p, const char *dir)
{
    if (!dir || !*dir)
        return;
    p->dirs = xgrow(p->dirs, &p->cap, p->ndirs + 1, sizeof *p->dirs);
    p->dirs[p->ndirs++] = dir;
}

/* What an input's name says it is, as ld65 reads extensions. */
static InputKind kind_of(const char *name)
{
    static const char *const libs[] = { "lib", "LIB", "a", "A" };
    static const char *const objs[] = { "o", "O", "obj", "OBJ" };
    const char *dot = strrchr(name, '.');
    if (!dot || strchr(dot, '/') || strchr(dot, '\\'))
        return INPUT_ANY;
    for (int i = 0; i < 4; i++) {
        if (strcmp(dot + 1, libs[i]) == 0)
            return INPUT_LIB;
        if (strcmp(dot + 1, objs[i]) == 0)
            return INPUT_OBJ;
    }
    return INPUT_ANY;
}

/*
 * The file to read for an input: its name, if a file is there, or else
 * the first of the directories that has it. NULL after reporting an error
 * if none does; the caller frees the result.
 */
static char *find_input(const Input *in, const SearchPath *path)
{
    if (file_exists(in->name) || !path)
        return xstrdup(in->name);
    for (size_t i = 0; i < path->ndirs; i++) {
        StrBuf name = STRBUF_INIT;
        sb_printf(&name, "%s/%s", path->dirs[i], in->name);
        if (file_exists(sb_cstr(&name)))
            return sb_detach(&name);
        sb_free(&name);
    }
    diag_error(NULL, "input file '%s' not found", in->name);
    return NULL;
}

typedef struct Options {
    const char *config_path;
    const char *output;
    const char *map;
    bool verbose_map;
    const char *labels;
    LabelFormat label_format;
    const char *dbgfile;
    const char *entry;     /* -e's symbol, or NULL */
    bool has_entry;        /* -e */
    uint32_t entry_addr;   /* -e's address, if not a symbol */
    Input *inputs;
    size_t ninputs;
    SearchPath lib_path;
    SearchPath obj_path;
    const char **forced;
    size_t nforced;
    const char **defines;  /* SYM or SYM=VALUE */
    size_t ndefines;
    bool has_start;        /* -S */
    uint32_t start;
} Options;

static void free_options(Options *o)
{
    free(o->inputs);
    free(o->forced);
    free(o->defines);
    free(o->lib_path.dirs);
    free(o->obj_path.dirs);
}

/* Add a forced import, "SYM" or "SYM:SIZE"; false after reporting an error. */
static bool force_import(Linker *l, const char *arg)
{
    const char *colon = strchr(arg, ':');
    ObjAddrSize size = OBJ_ADDR_ABSOLUTE;
    if (colon) {
        const char *s = colon + 1;
        if (strcmp(s, "direct") == 0) {
            size = OBJ_ADDR_DIRECT;
        } else if (strcmp(s, "absolute") != 0 && strcmp(s, "abs") != 0) {
            diag_error(NULL, "address size '%s' is unknown (use absolute or direct)", s);
            return false;
        }
    }
    size_t len = colon ? (size_t)(colon - arg) : strlen(arg);
    if (len == 0) {
        diag_error(NULL, "-u needs a symbol name");
        return false;
    }
    char *name = xstrndup(arg, len);
    link_force_import(l, name, size);
    free(name);
    return true;
}

/*
 * A number as ld65 reads -D's and -S's: $hex, or C's syntax (0x hex, a
 * leading 0 octal, else decimal), from -2^31 to 2^32 - 1. False if it
 * isn't one.
 */
static bool parse_number(const char *text, int32_t *value)
{
    int base = 0;
    if (*text == '$') {
        text++;
        base = 16;
    }
    if (*text == '\0' || *text == '+' || *text == ' ' || (base == 16 && *text == '-'))
        return false;
    char *end;
    long long v = strtoll(text, &end, base);
    if (*end != '\0' || v < INT32_MIN || v > (long long)UINT32_MAX)
        return false;
    *value = (int32_t)(uint32_t)(v & 0xFFFFFFFF);
    return true;
}

/* Whether `name` (of `len` bytes) is a symbol name: a letter or _, then letters, digits or _. */
static bool is_symbol_name(const char *name, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        char c = name[i];
        bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
        if (!alpha && !(i > 0 && c >= '0' && c <= '9'))
            return false;
    }
    return len > 0;
}

/*
 * Define -D's SYM=VALUE, or SYM alone (the value 0), in the configuration;
 * false after reporting an error.
 */
static bool define_symbol(Config *cfg, const char *arg)
{
    const char *eq = strchr(arg, '=');
    size_t len = eq ? (size_t)(eq - arg) : strlen(arg);
    int32_t value = 0;
    if (!is_symbol_name(arg, len) || (eq && !parse_number(eq + 1, &value))) {
        diag_error(NULL, "invalid symbol definition '%s' (use -D SYM or SYM=VALUE)", arg);
        return false;
    }
    char *name = xstrndup(arg, len);
    config_define(cfg, name, value);
    free(name);
    return true;
}

/* Link the inputs; errors are reported through diag. */
static void link_files(const Options *o)
{
    Config cfg;
    config_init(&cfg);
    bool defined = true;
    for (size_t i = 0; i < o->ndefines; i++)
        defined = define_symbol(&cfg, o->defines[i]) && defined;
    if (o->has_start)
        config_set_start_address(&cfg, o->start);
    if (defined && config_read(&cfg, o->config_path)) {
        Linker l;
        link_init(&l, &cfg);
        if (o->entry)
            link_set_entry_symbol(&l, o->entry);
        else if (o->has_entry)
            link_set_entry_address(&l, o->entry_addr);
        bool ok = true;
        for (size_t i = 0; i < o->nforced; i++)
            ok = force_import(&l, o->forced[i]) && ok;
        for (size_t i = 0; i < o->ninputs; i++) {
            const Input *in = &o->inputs[i];
            InputKind kind = in->kind == INPUT_ANY ? kind_of(in->name) : in->kind;
            const SearchPath *path = kind == INPUT_LIB   ? &o->lib_path
                                     : kind == INPUT_OBJ ? &o->obj_path
                                                         : NULL;
            char *file = find_input(in, path);
            ok = file && link_read_file(&l, file) && ok;
            free(file);
        }
        if (ok && link_run(&l) && link_write(&l, o->output)) {
            if (o->map)
                link_write_map(&l, o->map, o->verbose_map);
            if (o->labels)
                link_write_labels(&l, o->labels, o->label_format);
            if (o->dbgfile)
                link_write_dbgfile(&l, o->dbgfile, o->output);
        }
        link_free(&l);
    }
    config_free(&cfg);
}

/* The argument after option `arg`, or NULL after reporting that it's missing. */
static const char *option_arg(int argc, char **argv, int *i, const char *what)
{
    if (*i + 1 < argc)
        return argv[++*i];
    diag_error(NULL, "%s needs %s", argv[*i], what);
    return NULL;
}

int ld69_main(int argc, char **argv)
{
    diag_reset();
    diag_set_program("ld69");

    Options o;
    memset(&o, 0, sizeof o);
    o.output = "a.out";
    o.inputs = xcalloc((size_t)argc, sizeof *o.inputs);
    o.forced = xcalloc((size_t)argc, sizeof *o.forced);
    o.defines = xcalloc((size_t)argc, sizeof *o.defines);
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        const char *v;
        if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            free_options(&o);
            return 0;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("ld69 %s\n", CA69_VERSION_STRING);
            free_options(&o);
            return 0;
        } else if (strcmp(arg, "-C") == 0 || strcmp(arg, "--config") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o.config_path = v;
        } else if (strcmp(arg, "-o") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o.output = v;
        } else if (strcmp(arg, "-m") == 0 || strcmp(arg, "--mapfile") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o.map = v;
        } else if (strcmp(arg, "-Ln") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o.labels = v;
        } else if (strcmp(arg, "--dbgfile") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o.dbgfile = v;
        } else if (strcmp(arg, "--label-format") == 0) {
            if (!(v = option_arg(argc, argv, &i, "a format"))) {
                /* reported */
            } else if (strcmp(v, "generic") == 0) {
                o.label_format = LABELS_GENERIC;
            } else if (strcmp(v, "vice") == 0) {
                o.label_format = LABELS_VICE; /* as -vm, nothing without -Ln */
            } else {
                diag_error(NULL, "unknown label-file format '%s' (use generic or vice)", v);
            }
        } else if (strcmp(arg, "-e") == 0 || strcmp(arg, "--entry") == 0) {
            int32_t a;
            if (!(v = option_arg(argc, argv, &i, "a symbol or an address"))) {
                /* reported */
            } else if (o.has_entry) {
                diag_error(NULL, "the entry point is given twice");
            } else if (is_symbol_name(v, strlen(v))) {
                o.has_entry = true;
                o.entry = v;
            } else if (parse_number(v, &a) && (uint32_t)a <= 0xFFFF) {
                o.has_entry = true;
                o.entry_addr = (uint32_t)a;
            } else {
                diag_error(NULL, "invalid entry point '%s' (use a symbol, or an address "
                                 "from $0000 to $FFFF)",
                           v);
            }
        } else if (strcmp(arg, "-vm") == 0) {
            o.verbose_map = true; /* as in ld65, nothing without -m */
        } else if (strcmp(arg, "--lib") == 0 || strcmp(arg, "--obj") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o.inputs[o.ninputs++] = (Input){ v, arg[2] == 'l' ? INPUT_LIB : INPUT_OBJ };
        } else if (strcmp(arg, "-L") == 0 || strcmp(arg, "--lib-path") == 0) {
            if ((v = option_arg(argc, argv, &i, "a directory")))
                add_dir(&o.lib_path, v);
        } else if (strcmp(arg, "--obj-path") == 0) {
            if ((v = option_arg(argc, argv, &i, "a directory")))
                add_dir(&o.obj_path, v);
        } else if (strcmp(arg, "-u") == 0 || strcmp(arg, "--force-import") == 0) {
            if ((v = option_arg(argc, argv, &i, "a symbol name")))
                o.forced[o.nforced++] = v;
        } else if (strncmp(arg, "-D", 2) == 0 && arg[2] != '\0') {
            o.defines[o.ndefines++] = arg + 2;  /* -DSYM[=VALUE], as ld65's -D */
        } else if (strcmp(arg, "-D") == 0 || strcmp(arg, "--define") == 0) {
            if ((v = option_arg(argc, argv, &i, "SYM or SYM=VALUE")))
                o.defines[o.ndefines++] = v;
        } else if (strcmp(arg, "-S") == 0 || strcmp(arg, "--start-addr") == 0) {
            int32_t a;
            if (!(v = option_arg(argc, argv, &i, "an address"))) {
                /* reported */
            } else if (o.has_start) {
                diag_error(NULL, "the start address is given twice");
            } else if (!parse_number(v, &a) || (uint32_t)a > 0xFFFF) {
                diag_error(NULL, "invalid start address '%s' (use $0000 to $FFFF)", v);
            } else {
                o.has_start = true;
                o.start = (uint32_t)a;
            }
        } else if (arg[0] == '-' && arg[1] != '\0') {
            diag_error(NULL, "unknown option '%s'", arg);
        } else {
            o.inputs[o.ninputs++] = (Input){ arg, INPUT_ANY };
        }
    }
    /* After the options' directories, the environment's. */
    add_dir(&o.lib_path, getenv("LD69_LIB"));
    add_dir(&o.obj_path, getenv("LD69_OBJ"));
    if (diag_error_count() == 0) {
        if (!o.config_path)
            diag_error(NULL, "no linker configuration (use -C file)");
        else if (o.ninputs == 0)
            diag_error(NULL, "no input files (try 'ld69 --help')");
    }
    if (diag_error_count() == 0)
        link_files(&o);
    free_options(&o);
    return diag_error_count() ? 1 : 0;
}
