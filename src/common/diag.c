#include "common/diag.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

static const char *program_name = "ca69";
static DiagSink current_sink;
static void *current_ctx;
static unsigned error_count;
static unsigned warning_count;

static const char *const severity_names[] = {
    [DIAG_NOTE] = "note",
    [DIAG_WARNING] = "warning",
    [DIAG_ERROR] = "error",
    [DIAG_FATAL] = "fatal error",
};

static void stderr_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    StrBuf sb = STRBUF_INIT;
    diag_format(&sb, d);
    fprintf(stderr, "%s\n", sb_cstr(&sb));
    sb_free(&sb);
}

void diag_set_program(const char *name)
{
    program_name = name;
}

void diag_set_sink(DiagSink sink, void *ctx)
{
    current_sink = sink;
    current_ctx = ctx;
}

void diag_reset(void)
{
    error_count = 0;
    warning_count = 0;
}

void diag_format(StrBuf *out, const Diag *d)
{
    const char *file = srcfile_name(d->pos.file);
    if (file) {
        sb_append(out, file);
        if (d->pos.line) {
            sb_printf(out, ":%lu", (unsigned long)d->pos.line);
            if (d->pos.col)
                sb_printf(out, ":%lu", (unsigned long)d->pos.col);
        }
    } else {
        sb_append(out, program_name);
    }
    sb_printf(out, ": %s: %s", severity_names[d->severity], d->message);
}

static DiagContextFn context_fn;
static void *context_ctx;
static bool in_context;

void diag_set_context(DiagContextFn fn, void *ctx)
{
    context_fn = fn;
    context_ctx = ctx;
}

void diag_vreport(DiagSeverity sev, const SrcPos *pos, const char *fmt, va_list ap)
{
    StrBuf msg = STRBUF_INIT;
    sb_vprintf(&msg, fmt, ap);

    Diag d = { sev, pos ? *pos : SRCPOS_NONE, sb_cstr(&msg) };
    if (sev == DIAG_WARNING)
        warning_count++;
    else if (sev >= DIAG_ERROR)
        error_count++;

    if (current_sink)
        current_sink(&d, current_ctx);
    else
        stderr_sink(&d, NULL);
    sb_free(&msg);

    if ((sev == DIAG_WARNING || sev == DIAG_ERROR) && context_fn && !in_context) {
        in_context = true;
        context_fn(context_ctx);
        in_context = false;
    }

    if (sev == DIAG_FATAL)
        exit(EXIT_FAILURE);
}

void diag_report(DiagSeverity sev, const SrcPos *pos, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vreport(sev, pos, fmt, ap);
    va_end(ap);
}

void diag_note(const SrcPos *pos, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vreport(DIAG_NOTE, pos, fmt, ap);
    va_end(ap);
}

void diag_warning(const SrcPos *pos, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vreport(DIAG_WARNING, pos, fmt, ap);
    va_end(ap);
}

void diag_error(const SrcPos *pos, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vreport(DIAG_ERROR, pos, fmt, ap);
    va_end(ap);
}

void diag_fatal(const SrcPos *pos, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    diag_vreport(DIAG_FATAL, pos, fmt, ap);
    va_end(ap);
    exit(EXIT_FAILURE); /* not reached */
}

unsigned diag_error_count(void)
{
    return error_count;
}

unsigned diag_warning_count(void)
{
    return warning_count;
}
