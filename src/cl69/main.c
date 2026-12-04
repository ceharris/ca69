/*
 * cl69: assembles and links in one command, as cc65's cl65 does. It
 * runs ca69 for each source and ld69 for the link in its own process,
 * through ca69_main() and ld69_main(), with the command lines it makes
 * for them.
 */

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/driver.h"
#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "ld69/driver.h"
#include "version.h"

static void usage(FILE *out)
{
    fputs("Usage: cl69 [options] file...\n"
          "\n"
          "Assembles each source (*.s, *.s69, *.asm) with ca69, into an object\n"
          "file beside it, then links the objects with the object files and\n"
          "libraries given (*.o, *.obj, *.lib, *.a), in the order given, with\n"
          "ld69, and deletes the objects it made. The options apply to every\n"
          "file, wherever they are written.\n"
          "\n"
          "Options:\n"
          "  -c                 Assemble only: keep the objects, and don't link\n"
          "  -o FILE            Name the output (default: the first file's name\n"
          "                     without its extension); with -c, the object, if\n"
          "                     there is one source\n"
          "  -C, --config FILE  Link with the linker configuration FILE\n"
          "  --cfg-path DIR     Look for the configuration in DIR too\n"
          "  -A, --absolute     Assemble the one source with ca69 -A, each .org\n"
          "                     starting a block, and without -C, link it with\n"
          "                     the configuration that places each block at its\n"
          "                     address\n"
          "  --format FORMAT    With -A and no -C, the output's format: bin, srec or\n"
          "                     ihex (default: by -o's extension, .s19, .srec or\n"
          "                     .mot for srec, .hex or .ihx for ihex, else bin)\n"
          "  --fill N           With -A and no -C, the value of a raw binary's\n"
          "                     bytes between blocks, 0 to 255 (default 0)\n"
          "\n"
          "Options for ca69:\n"
          "  --cpu CPU          Target CPU: 6809 (default) or 6309\n"
          "  --asm-define NAME[=VALUE]\n"
          "                     Define a constant, as ca69's -D does\n"
          "  --feature NAME     Turn on a feature (as .feature)\n"
          "  -I DIR, --asm-include-dir DIR\n"
          "                     Look for .include files in DIR too\n"
          "  --bin-include-dir DIR\n"
          "                     Look for .incbin files in DIR too\n"
          "  -g, --debug-info   Write debug information into the objects\n"
          "  -l FILE, --listing FILE\n"
          "                     Write a listing to FILE (one source only)\n"
          "  --list-bytes N     List at most N bytes for a line\n"
          "  -Wa OPTIONS, --asm-args OPTIONS\n"
          "                     Give ca69 OPTIONS, separated by commas\n"
          "                     (-Wa --dialect,as9)\n"
          "\n"
          "Options for ld69:\n"
          "  -m, --mapfile FILE Write a map file to FILE\n"
          "  -vm                Make the map file verbose\n"
          "  -Ln FILE           Write a label file to FILE\n"
          "  -u, --force-import SYM\n"
          "                     Import SYM, as if an object did\n"
          "  -L, --lib-path DIR Look for libraries in DIR too\n"
          "  --obj FILE         Link the object file FILE\n"
          "  --obj-path DIR     Look for object files in DIR too\n"
          "  --start-addr ADDR  Set %S in the configuration, as ld69's -S does\n"
          "  -e [SYM], --entry [SYM]\n"
          "                     Give the entry point, a symbol or an address, for\n"
          "                     S-records, Intel HEX and FLEX binaries; without SYM,\n"
          "                     the symbol start\n"
          "  -Wl OPTIONS, --ld-args OPTIONS\n"
          "                     Give ld69 OPTIONS, separated by commas\n"
          "                     (-Wl --dbgfile,prog.dbg)\n"
          "\n"
          "  -h, --help         Show this help and exit\n"
          "  -V, --version      Show the version and exit\n",
          out);
}

/* A command line being made for ca69 or ld69. The strings aren't owned. */
typedef struct Args {
    char **v;
    size_t n;
    size_t cap;
} Args;

static void add(Args *a, const char *arg)
{
    a->v = xgrow(a->v, &a->cap, a->n + 2, sizeof *a->v);
    a->v[a->n++] = (char *)arg;
    a->v[a->n] = NULL;
}

static void add2(Args *a, const char *opt, const char *arg)
{
    add(a, opt);
    add(a, arg);
}

/* -Wa's and -Wl's list, split at its commas: the pieces are kept in `keep`. */
static void add_list(Args *a, const char *list, Args *keep)
{
    for (const char *p = list;;) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);
        char *arg = xstrndup(p, len);
        add(keep, arg);
        add(a, arg);
        if (!comma)
            break;
        p = comma + 1;
    }
}

typedef enum FileKind {
    FILE_OTHER,
    FILE_SOURCE,
    FILE_LINKED /* an object file or a library */
} FileKind;

/* Where a file name's extension starts (its '.'), or NULL if it has none. */
static const char *extension(const char *name)
{
    const char *base = name;
    for (const char *p = name; *p; p++) {
        if (*p == '/' || *p == '\\' || *p == ':')
            base = p + 1;
    }
    const char *dot = strrchr(base, '.');
    return dot && dot != base ? dot : NULL;
}

/* What a file is, by its extension, in lower or upper case (as cl65). */
static FileKind kind_of(const char *name)
{
    static const char *const sources[] = { ".s", ".S", ".s69", ".S69", ".asm", ".ASM" };
    static const char *const linked[] = { ".o", ".O", ".obj", ".OBJ", ".lib", ".LIB", ".a", ".A" };
    const char *ext = extension(name);
    if (!ext)
        return FILE_OTHER;
    for (size_t i = 0; i < sizeof sources / sizeof sources[0]; i++) {
        if (strcmp(ext, sources[i]) == 0)
            return FILE_SOURCE;
    }
    for (size_t i = 0; i < sizeof linked / sizeof linked[0]; i++) {
        if (strcmp(ext, linked[i]) == 0)
            return FILE_LINKED;
    }
    return FILE_OTHER;
}

/* `name` with its extension, if it has one, replaced by `ext`. Caller frees. */
static char *with_extension(const char *name, const char *ext)
{
    const char *dot = extension(name);
    StrBuf sb = STRBUF_INIT;
    sb_appendn(&sb, name, dot ? (size_t)(dot - name) : strlen(name));
    sb_append(&sb, ext);
    return sb_detach(&sb);
}

/*
 * The objects cl69 made to link, which it deletes once it has linked
 * them or a step has failed; also at exit, should the process end
 * early (when memory runs out, xmalloc exits).
 */
static Args made;

static void delete_made(void)
{
    for (size_t i = 0; i < made.n; i++) {
        remove(made.v[i]);
        free(made.v[i]);
    }
    made.n = 0;
}

/* A file, as given, or else the first of the directories that has it. Caller frees. */
static char *find_config(const char *name, const Args *dirs)
{
    if (file_exists(name))
        return xstrdup(name);
    for (size_t i = 0; i < dirs->n; i++) {
        StrBuf path = STRBUF_INIT;
        sb_printf(&path, "%s/%s", dirs->v[i], name);
        if (file_exists(sb_cstr(&path)))
            return sb_detach(&path);
        sb_free(&path);
    }
    return xstrdup(name);
}

/* A byte's value, decimal, $hex or 0xhex, or -1 if `text` isn't one. */
static int parse_byte(const char *text)
{
    int base = 10;
    const char *p = text;
    if (*p == '$') {
        base = 16;
        p++;
    } else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    }
    if (!*p)
        return -1;
    long value = 0;
    for (; *p; p++) {
        int d;
        if (*p >= '0' && *p <= '9')
            d = *p - '0';
        else if (base == 16 && *p >= 'a' && *p <= 'f')
            d = *p - 'a' + 10;
        else if (base == 16 && *p >= 'A' && *p <= 'F')
            d = *p - 'A' + 10;
        else
            return -1;
        value = value * base + d;
        if (value > 255)
            return -1;
    }
    return (int)value;
}

typedef struct Options {
    bool compile_only;   /* -c */
    bool absolute;       /* -A */
    const char *format;  /* --format */
    int fill;            /* --fill, or -1 */
    const char *output;  /* -o */
    const char *config;  /* -C */
    const char *listing; /* -l */
    Args cfg_path;       /* --cfg-path's directories */
    Args asm_args;       /* ca69's options */
    Args ld_args;        /* ld69's options, before the files */
    Args files;          /* the files to assemble or link, in order */
    Args linked;         /* which of `files` are linked as they are ("" or NULL) */
    Args lists;          /* -Wa's and -Wl's pieces, freed at the end */
    size_t nsources;
} Options;

static void free_options(Options *o)
{
    for (size_t i = 0; i < o->lists.n; i++)
        free(o->lists.v[i]);
    free(o->lists.v);
    free(o->cfg_path.v);
    free(o->asm_args.v);
    free(o->ld_args.v);
    free(o->files.v);
    free(o->linked.v);
}

/* The argument after option argv[*i], or NULL after reporting that it's missing. */
static const char *option_arg(int argc, char **argv, int *i, const char *what)
{
    if (*i + 1 < argc)
        return argv[++*i];
    diag_error(NULL, "%s needs %s", argv[*i], what);
    return NULL;
}

/* An option of cl69's that is one of ca69's or ld69's, given on as it is. */
typedef struct PassedOption {
    const char *name;
    const char *alias;
    const char *to;   /* the tool's spelling */
    const char *what; /* its argument, or NULL if it has none */
    bool ld;          /* ld69's, not ca69's */
} PassedOption;

static const PassedOption passed[] = {
    { "--cpu", NULL, "--cpu", "a CPU (6809 or 6309)", false },
    { "--asm-define", NULL, "-D", "a definition (NAME or NAME=VALUE)", false },
    { "--feature", NULL, "--feature", "a feature name", false },
    { "-I", "--asm-include-dir", "-I", "a directory", false },
    { "--bin-include-dir", NULL, "--bin-include-dir", "a directory", false },
    { "-g", "--debug-info", "-g", NULL, false },
    { "--list-bytes", NULL, "--list-bytes", "a number", false },
    { "-m", "--mapfile", "-m", "a file name", true },
    { "-vm", NULL, "-vm", NULL, true },
    { "-Ln", NULL, "-Ln", "a file name", true },
    { "-u", "--force-import", "-u", "a symbol name", true },
    { "-L", "--lib-path", "-L", "a directory", true },
    { "--obj-path", NULL, "--obj-path", "a directory", true },
    { "--start-addr", NULL, "-S", "an address", true },
};

/* Read the command line into `o`; false if it was wrong (reported), or for -h and -V. */
static bool parse(int argc, char **argv, Options *o, int *status)
{
    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        const char *v;
        const PassedOption *p = NULL;
        for (size_t j = 0; j < sizeof passed / sizeof passed[0] && !p; j++) {
            if (strcmp(arg, passed[j].name) == 0 || (passed[j].alias && strcmp(arg, passed[j].alias) == 0))
                p = &passed[j];
        }
        if (p) {
            Args *to = p->ld ? &o->ld_args : &o->asm_args;
            if (!p->what)
                add(to, p->to);
            else if ((v = option_arg(argc, argv, &i, p->what)))
                add2(to, p->to, v);
        } else if (strcmp(arg, "-h") == 0 || strcmp(arg, "--help") == 0) {
            usage(stdout);
            *status = 0;
            return false;
        } else if (strcmp(arg, "-V") == 0 || strcmp(arg, "--version") == 0) {
            printf("cl69 %s\n", CA69_VERSION_STRING);
            *status = 0;
            return false;
        } else if (strcmp(arg, "-c") == 0) {
            o->compile_only = true;
        } else if (strcmp(arg, "-A") == 0 || strcmp(arg, "--absolute") == 0) {
            if (!o->absolute)
                add(&o->asm_args, "-A");
            o->absolute = true;
        } else if (strcmp(arg, "--format") == 0) {
            if (!(v = option_arg(argc, argv, &i, "a format (bin, srec or ihex)")))
                continue;
            if (strcmp(v, "bin") != 0 && strcmp(v, "srec") != 0 && strcmp(v, "ihex") != 0)
                diag_error(NULL, "unknown format '%s' (use bin, srec or ihex)", v);
            o->format = v;
        } else if (strcmp(arg, "--fill") == 0) {
            if (!(v = option_arg(argc, argv, &i, "a byte's value")))
                continue;
            o->fill = parse_byte(v);
            if (o->fill < 0)
                diag_error(NULL, "invalid fill value '%s' (use 0 to 255: decimal, $hex or "
                                 "0xhex)", v);
        } else if (strcmp(arg, "-o") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o->output = v;
        } else if (strcmp(arg, "-C") == 0 || strcmp(arg, "--config") == 0) {
            if (!(v = option_arg(argc, argv, &i, "a file name")))
                continue;
            if (o->config)
                diag_error(NULL, "the linker configuration is given twice");
            o->config = v;
        } else if (strcmp(arg, "--cfg-path") == 0) {
            if ((v = option_arg(argc, argv, &i, "a directory")))
                add(&o->cfg_path, v);
        } else if (strcmp(arg, "-l") == 0 || strcmp(arg, "--listing") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name")))
                o->listing = v;
        } else if (strcmp(arg, "-Wa") == 0 || strcmp(arg, "--asm-args") == 0) {
            if ((v = option_arg(argc, argv, &i, "ca69's options")))
                add_list(&o->asm_args, v, &o->lists);
        } else if (strcmp(arg, "-Wl") == 0 || strcmp(arg, "--ld-args") == 0) {
            if ((v = option_arg(argc, argv, &i, "ld69's options")))
                add_list(&o->ld_args, v, &o->lists);
        } else if (strcmp(arg, "-e") == 0 || strcmp(arg, "--entry") == 0) {
            /* The next word is the entry point unless it is an option or
               a file (a symbol or an address has no extension). */
            const char *next = i + 1 < argc ? argv[i + 1] : NULL;
            if (next && next[0] != '-' && kind_of(next) == FILE_OTHER)
                add2(&o->ld_args, "-e", argv[++i]);
            else
                add2(&o->ld_args, "-e", "start");
        } else if (strcmp(arg, "--obj") == 0) {
            if ((v = option_arg(argc, argv, &i, "a file name"))) {
                add(&o->files, v);
                add(&o->linked, "--obj");
            }
        } else if (arg[0] == '-' && arg[1] != '\0') {
            diag_error(NULL, "unknown option '%s'", arg);
        } else {
            FileKind kind = kind_of(arg);
            if (kind == FILE_OTHER) {
                diag_error(NULL, "don't know what to do with '%s' (not a source, object file "
                                 "or library)",
                           arg);
                continue;
            }
            add(&o->files, arg);
            add(&o->linked, kind == FILE_SOURCE ? NULL : "");
            o->nsources += kind == FILE_SOURCE;
        }
    }
    if (diag_error_count())
        return false;
    if (o->nsources > 1 && o->compile_only && o->output)
        diag_error(NULL, "-o names one object, but there are %lu sources",
                   (unsigned long)o->nsources);
    if (o->nsources > 1 && o->listing)
        diag_error(NULL, "-l names one listing, but there are %lu sources",
                   (unsigned long)o->nsources);
    bool blocks = o->absolute && !o->compile_only && !o->config; /* cl69 configures */
    if ((o->format || o->fill >= 0) && !blocks)
        diag_error(NULL, "%s chooses the output of the configuration that cl69 writes for "
                         "-A's blocks: it needs -A, and neither -C nor -c",
                   o->format ? "--format" : "--fill");
    if (o->absolute && !o->compile_only && (o->nsources != 1 || o->files.n != 1))
        diag_error(NULL, "-A links one source alone (with the files it includes), but %s",
                   o->nsources != 1 ? "more than one source is given"
                                    : "object files or libraries are given too");
    if (!o->compile_only && o->files.n && !o->config && !o->absolute)
        diag_error(NULL, "no linker configuration (use -C file, -A, or -c to assemble only)");
    return diag_error_count() == 0;
}

/* Assemble a source into `object`, with -A's configuration into `config`
   unless it is NULL; false if ca69 failed. */
static bool assemble(const Options *o, const char *source, const char *object,
                     const char *config)
{
    Args a = { 0 };
    add(&a, "ca69");
    for (size_t i = 0; i < o->asm_args.n; i++)
        add(&a, o->asm_args.v[i]);
    if (o->listing)
        add2(&a, "-l", o->listing);
    add2(&a, "-o", object);
    if (config)
        add2(&a, "--ld-config", config);
    add(&a, source);
    int status = ca69_main((int)a.n, a.v);
    free(a.v);
    return status == 0;
}

/*
 * The format of -A's output: --format's, or else by the output's
 * extension (in lower or upper case, as sources').
 */
static const char *block_format(const Options *o)
{
    static const char *const by_ext[][2] = {
        { ".s19", "srec" }, { ".srec", "srec" }, { ".mot", "srec" },
        { ".hex", "ihex" }, { ".ihx", "ihex" },
    };
    if (o->format)
        return o->format;
    const char *ext = o->output ? extension(o->output) : NULL;
    for (size_t i = 0; ext && i < sizeof by_ext / sizeof by_ext[0]; i++) {
        const char *e = by_ext[i][0];
        size_t n = strlen(e);
        bool same = strlen(ext) == n;
        for (size_t j = 0; same && j < n; j++)
            same = ext[j] == e[j] || ext[j] == e[j] - 'a' + 'A';
        if (same)
            return by_ext[i][1];
    }
    return "bin";
}

/*
 * Give the configuration that ca69 -A wrote at `path` (a raw binary,
 * filled with $00: see src/ca69/blocks.c) another format and fill.
 */
static bool set_format(const char *path, const char *format, int fill)
{
    StrBuf in = STRBUF_INIT, out = STRBUF_INIT;
    if (!read_file(path, &in))
        return false;
    char fillval[32], format_line[32];
    snprintf(fillval, sizeof fillval, "fillval = $%02X;", (unsigned)fill);
    snprintf(format_line, sizeof format_line, "format = %s;", format);
    static const char *const from[] = { "fillval = $00;", "format = bin;" };
    const char *to[] = { fillval, format_line };
    const char *p = sb_cstr(&in);
    for (size_t i = 0; i < 2; i++) {
        const char *at = strstr(p, from[i]);
        if (!at) { /* ca69 and cl69 disagree */
            diag_error(NULL, "%s: no '%s' to change", path, from[i]);
            sb_free(&in);
            sb_free(&out);
            return false;
        }
        sb_appendn(&out, p, (size_t)(at - p));
        sb_append(&out, to[i]);
        p = at + strlen(from[i]);
    }
    sb_append(&out, p);
    bool ok = write_file(path, out.data, out.len);
    sb_free(&in);
    sb_free(&out);
    return ok;
}

/* Link the objects and the files given; false if ld69 failed. */
static bool link_all(const Options *o, char **objects, const char *blocks_config)
{
    char *config = blocks_config ? xstrdup(blocks_config) : find_config(o->config, &o->cfg_path);
    char *output = NULL;
    Args a = { 0 };
    add(&a, "ld69");
    add2(&a, "-C", config);
    for (size_t i = 0; i < o->ld_args.n; i++)
        add(&a, o->ld_args.v[i]);
    if (o->output) {
        add2(&a, "-o", o->output);
    } else if (extension(o->files.v[0])) {
        output = with_extension(o->files.v[0], "");
        add2(&a, "-o", output);
    }
    for (size_t i = 0; i < o->files.n; i++) {
        if (objects[i]) {
            add(&a, objects[i]);
        } else {
            if (o->linked.v[i][0])
                add(&a, o->linked.v[i]); /* --obj */
            add(&a, o->files.v[i]);
        }
    }
    int status = ld69_main((int)a.n, a.v);
    free(a.v);
    free(output);
    free(config);
    return status == 0;
}

int main(int argc, char **argv)
{
    diag_set_program("cl69");
    atexit(delete_made);

    Options o;
    memset(&o, 0, sizeof o);
    o.fill = -1;
    int status = 1;
    if (!parse(argc, argv, &o, &status)) {
        free_options(&o);
        return status;
    }
    if (o.files.n == 0) {
        diag_warning(NULL, "no input files");
        free_options(&o);
        return 0;
    }

    /* Each source's object; NULL for the files linked as they are. */
    char **objects = xcalloc(o.files.n, sizeof *objects);
    bool ok = true;
    /* With -A and no -C, the configuration ca69 writes for the blocks. */
    char *config = NULL;
    if (o.absolute && !o.compile_only && !o.config) {
        config = with_extension(o.files.v[0], ".cl69.cfg");
        if (file_exists(config)) {
            diag_error(NULL, "'%s' is in the way of the linker configuration for -A, which "
                             "cl69 writes there and deletes", config);
            ok = false;
        } else {
            add(&made, xstrdup(config));
        }
    }
    for (size_t i = 0; ok && i < o.files.n; i++) {
        if (o.linked.v[i])
            continue;
        const char *source = o.files.v[i];
        if (o.compile_only && o.output) {
            ok = assemble(&o, source, o.output, NULL);
            continue;
        }
        char *object = with_extension(source, ".o");
        if (!o.compile_only)
            add(&made, xstrdup(object));
        objects[i] = object;
        ok = assemble(&o, source, object, config);
    }
    if (ok && config)
        ok = set_format(config, block_format(&o), o.fill < 0 ? 0 : o.fill);
    if (ok && !o.compile_only)
        ok = link_all(&o, objects, config);
    free(config);
    delete_made();
    for (size_t i = 0; i < o.files.n; i++)
        free(objects[i]);
    free(objects);
    free(made.v);
    made.v = NULL;
    free_options(&o);
    return ok ? 0 : 1;
}
