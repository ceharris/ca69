#include "golden.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"

typedef struct ParseState {
    GoldenFile *gf;
    SrcPos pos;
    GoldenCpu cpu;
    uint32_t org;
    int32_t setdp;
    bool ok;
} ParseState;

static void parse_error(ParseState *st, const char *msg, const char *detail)
{
    if (detail)
        diag_error(&st->pos, "%s: '%s'", msg, detail);
    else
        diag_error(&st->pos, "%s", msg);
    st->ok = false;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s))
        s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1]))
        s[--n] = '\0';
    return s;
}

/* "$hex" or decimal; returns false if malformed or above max. */
static bool parse_number(const char *s, unsigned long max, unsigned long *out)
{
    bool hex = false;
    if (*s == '$') {
        hex = true;
        s++;
    }
    if (*s == '\0')
        return false;
    unsigned long v = 0;
    for (; *s; s++) {
        int c = (unsigned char)*s;
        int digit;
        if (isdigit(c))
            digit = c - '0';
        else if (hex && isxdigit(c))
            digit = tolower(c) - 'a' + 10;
        else
            return false;
        v = v * (hex ? 16 : 10) + (unsigned long)digit;
        if (v > max)
            return false;
    }
    *out = v;
    return true;
}

static void parse_directive(ParseState *st, char *line)
{
    char *save = line + 1; /* skip '@' */
    char *words[4];
    int nwords = 0;
    while (nwords < 4) {
        while (isspace((unsigned char)*save))
            save++;
        if (*save == '\0')
            break;
        words[nwords++] = save;
        while (*save && !isspace((unsigned char)*save))
            save++;
        if (*save)
            *save++ = '\0';
    }
    while (isspace((unsigned char)*save))
        save++;
    if (*save != '\0' || nwords == 0) {
        parse_error(st, "malformed directive", NULL);
        return;
    }

    unsigned long v;
    if (strcmp(words[0], "cpu") == 0 && nwords == 2) {
        if (strcmp(words[1], "6809") == 0)
            st->cpu = GOLDEN_CPU_6809;
        else if (strcmp(words[1], "6309") == 0)
            st->cpu = GOLDEN_CPU_6309;
        else
            parse_error(st, "unknown cpu", words[1]);
    } else if (strcmp(words[0], "org") == 0 && nwords == 2) {
        if (parse_number(words[1], 0xFFFF, &v))
            st->org = (uint32_t)v;
        else
            parse_error(st, "bad @org address", words[1]);
    } else if (strcmp(words[0], "setdp") == 0 && nwords == 2) {
        if (strcmp(words[1], "none") == 0)
            st->setdp = -1;
        else if (parse_number(words[1], 0xFF, &v))
            st->setdp = (int32_t)v;
        else
            parse_error(st, "bad @setdp page", words[1]);
    } else if (strcmp(words[0], "equ") == 0 && nwords == 3) {
        if (!parse_number(words[2], 0xFFFF, &v)) {
            parse_error(st, "bad @equ value", words[2]);
            return;
        }
        GoldenFile *gf = st->gf;
        gf->equs = xgrow(gf->equs, &gf->equcap, gf->nequs + 1, sizeof *gf->equs);
        gf->equs[gf->nequs].name = xstrdup(words[1]);
        gf->equs[gf->nequs].value = xstrdup(words[2]);
        gf->nequs++;
    } else {
        parse_error(st, "unknown or malformed directive", words[0]);
    }
}

/*
 * Find the expectation marker: "=>" or "=!" with whitespace or start of line
 * before it and whitespace or end of line after it. Returns its index or -1.
 */
static long find_marker(const char *line)
{
    for (size_t i = 0; line[i] != '\0'; i++) {
        if (line[i] == '=' && (line[i + 1] == '>' || line[i + 1] == '!') &&
            (i == 0 || isspace((unsigned char)line[i - 1])) &&
            (line[i + 2] == '\0' || isspace((unsigned char)line[i + 2])))
            return (long)i;
    }
    return -1;
}

static void parse_expectation(ParseState *st, GoldenEntry *e, char *text)
{
    char *hash = strchr(text, '#');
    if (hash) {
        *hash = '\0';
        e->comment = xstrdup(trim(hash + 1));
    }
    text = trim(text);

    if (e->kind == GOLDEN_OVERRIDE && (!e->comment || e->comment[0] == '\0'))
        parse_error(st, "'=!' override needs a '# reason' comment", NULL);

    if (strcmp(text, "error") == 0) {
        e->error = true;
        return;
    }
    if (*text == '\0') {
        parse_error(st, "missing expected bytes", NULL);
        return;
    }

    char *p = text;
    while (*p) {
        char *tok = p;
        while (*p && !isspace((unsigned char)*p))
            p++;
        size_t len = (size_t)(p - tok);
        while (isspace((unsigned char)*p))
            p++;
        if (len != 2 || !isxdigit((unsigned char)tok[0]) || !isxdigit((unsigned char)tok[1])) {
            tok[len] = '\0';
            parse_error(st, "expected a two-digit hex byte", tok);
            return;
        }
        if (e->nbytes == GOLDEN_MAX_BYTES) {
            parse_error(st, "too many expected bytes", NULL);
            return;
        }
        char hex[3] = { tok[0], tok[1], '\0' };
        e->bytes[e->nbytes++] = (uint8_t)strtoul(hex, NULL, 16);
    }
}

static void parse_test_line(ParseState *st, char *line)
{
    GoldenFile *gf = st->gf;
    gf->entries = xgrow(gf->entries, &gf->cap, gf->count + 1, sizeof *gf->entries);
    GoldenEntry *e = &gf->entries[gf->count++];
    memset(e, 0, sizeof *e);
    e->pos = st->pos;
    e->cpu = st->cpu;
    e->org = st->org;
    e->setdp = st->setdp;
    e->nequ = gf->nequs;
    e->kind = GOLDEN_PENDING;

    long m = find_marker(line);
    if (m < 0) {
        e->insn = xstrdup(trim(line));
        return;
    }
    e->kind = line[m + 1] == '>' ? GOLDEN_EXPECT : GOLDEN_OVERRIDE;
    line[m] = '\0';
    e->insn = xstrdup(trim(line));
    if (e->insn[0] == '\0')
        parse_error(st, "missing instruction", NULL);
    parse_expectation(st, e, line + m + 2);
}

void golden_init(GoldenFile *gf)
{
    memset(gf, 0, sizeof *gf);
}

void golden_free(GoldenFile *gf)
{
    for (size_t i = 0; i < gf->count; i++) {
        free(gf->entries[i].insn);
        free(gf->entries[i].comment);
    }
    for (size_t i = 0; i < gf->nequs; i++) {
        free(gf->equs[i].name);
        free(gf->equs[i].value);
    }
    free(gf->entries);
    free(gf->equs);
    golden_init(gf);
}

bool golden_parse(GoldenFile *gf, const char *name, const char *text)
{
    ParseState st = {
        .gf = gf,
        .pos = { srcfile_add(name), 0, 0 },
        .cpu = GOLDEN_CPU_6809,
        .org = 0x1000,
        .setdp = -1,
        .ok = true,
    };

    const char *p = text;
    while (*p) {
        const char *eol = strchr(p, '\n');
        size_t len = eol ? (size_t)(eol - p) : strlen(p);
        char *raw = xstrndup(p, len);
        st.pos.line++;

        char *line = trim(raw);
        if (line[0] == '\0' || line[0] == '#')
            ; /* blank or comment */
        else if (line[0] == '@')
            parse_directive(&st, line);
        else
            parse_test_line(&st, line);

        free(raw);
        p += len;
        if (*p == '\n')
            p++;
    }
    return st.ok;
}

bool golden_load(GoldenFile *gf, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        diag_error(NULL, "cannot open '%s'", path);
        return false;
    }
    StrBuf sb = STRBUF_INIT;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        sb_appendn(&sb, buf, n);
    bool read_ok = !ferror(f);
    fclose(f);
    if (!read_ok) {
        diag_error(NULL, "error reading '%s'", path);
        sb_free(&sb);
        return false;
    }
    bool ok = golden_parse(gf, path, sb_cstr(&sb));
    sb_free(&sb);
    return ok;
}
