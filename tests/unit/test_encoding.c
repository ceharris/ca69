/*
 * Golden encoding tests: assemble every line of the golden files given on
 * the command line with ca69 and compare the bytes with the expectations
 * recorded there (see tests/golden/README.md).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/asm.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "golden.h"

static char *first_error;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity >= DIAG_ERROR && !first_error)
        first_error = xstrdup(d->message);
}

static void append_bytes(StrBuf *sb, const uint8_t *bytes, size_t n)
{
    for (size_t i = 0; i < n; i++)
        sb_printf(sb, i ? " %02x" : "%02x", bytes[i]);
}

/* Assemble one entry; returns true if ca69 agrees with the expectation. */
static bool check_entry(const GoldenFile *gf, const GoldenEntry *e)
{
    StrBuf src = STRBUF_INIT;
    for (size_t i = 0; i < e->nequ; i++)
        sb_printf(&src, "%s = %s\n", gf->equs[i].name, gf->equs[i].value);
    sb_printf(&src, "%s\n", e->insn);

    AsmOptions opt;
    asm_default_options(&opt);
    opt.cpu = e->cpu == GOLDEN_CPU_6309 ? CPU_6309 : CPU_6809;
    opt.absolute = true;
    opt.org = (uint16_t)e->org;
    if (e->setdp >= 0) {
        opt.setdp = true;
        opt.dp_page = (uint8_t)e->setdp;
    }

    free(first_error);
    first_error = NULL;
    Asm a;
    asm_init(&a, &opt);
    diag_set_sink(capture_sink, NULL);
    bool ok = asm_assemble(&a, "<golden>", sb_cstr(&src), src.len);
    diag_set_sink(NULL, NULL);

    bool pass;
    if (e->error)
        pass = !ok;
    else
        pass = ok && a.segs[0].ncode == e->nbytes &&
               memcmp(a.segs[0].code, e->bytes, e->nbytes) == 0;

    if (!pass) {
        StrBuf msg = STRBUF_INIT;
        sb_append(&msg, "ca69 gives ");
        if (ok)
            append_bytes(&msg, a.segs[0].code, a.segs[0].ncode);
        else
            sb_printf(&msg, "error (%s)", first_error ? first_error : "no message");
        sb_append(&msg, ", expected ");
        if (e->error)
            sb_append(&msg, "error");
        else
            append_bytes(&msg, e->bytes, e->nbytes);
        diag_error(&e->pos, "%s: %s", e->insn, sb_cstr(&msg));
        sb_free(&msg);
    }
    asm_free(&a);
    sb_free(&src);
    return pass;
}

int main(int argc, char **argv)
{
    diag_set_program("test_encoding");
    if (argc < 2) {
        fprintf(stderr, "no golden files given\n");
        return 1;
    }
    int bad_files = 0;
    for (int i = 1; i < argc; i++) {
        GoldenFile gf;
        golden_init(&gf);
        size_t failed = 0;
        if (!golden_load(&gf, argv[i])) {
            failed = 1;
        } else {
            for (size_t j = 0; j < gf.count; j++) {
                if (gf.entries[j].kind != GOLDEN_PENDING && !check_entry(&gf, &gf.entries[j]))
                    failed++;
            }
        }
        printf("%s %s: %zu entries, %zu failed\n", failed ? "FAIL" : "ok  ", argv[i], gf.count,
               failed);
        if (failed)
            bad_files++;
        golden_free(&gf);
    }
    free(first_error);
    return bad_files ? 1 : 0;
}
