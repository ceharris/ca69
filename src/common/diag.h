#ifndef CA69_DIAG_H
#define CA69_DIAG_H

#include <stdarg.h>

#include "common/compiler.h"
#include "common/srcpos.h"
#include "common/strbuf.h"

/*
 * Diagnostics. Messages are formatted GCC-style:
 *
 *     file.s:12:5: error: message
 *
 * and passed to a sink (stderr by default; tests install their own).
 */

typedef enum DiagSeverity {
    DIAG_NOTE,
    DIAG_WARNING,
    DIAG_ERROR,
    DIAG_FATAL
} DiagSeverity;

typedef struct Diag {
    DiagSeverity severity;
    SrcPos pos;
    const char *message;
} Diag;

typedef void (*DiagSink)(const Diag *d, void *ctx);

/* Name used in place of a file position, e.g. "ca69: error: no input file". */
void diag_set_program(const char *name);

/* Install a sink; NULL restores the default stderr sink. */
void diag_set_sink(DiagSink sink, void *ctx);

/*
 * A function called after each warning or error is reported, to add notes
 * about where it happened (such as the macro call it is in). NULL for
 * none.
 */
typedef void (*DiagContextFn)(void *ctx);
void diag_set_context(DiagContextFn fn, void *ctx);

/* Reset the error and warning counters. */
void diag_reset(void);

/* pos may be NULL when there is no source position. */
void diag_report(DiagSeverity sev, const SrcPos *pos, const char *fmt, ...) CA69_PRINTF(3, 4);
void diag_vreport(DiagSeverity sev, const SrcPos *pos, const char *fmt, va_list ap)
    CA69_PRINTF(3, 0);

void diag_note(const SrcPos *pos, const char *fmt, ...) CA69_PRINTF(2, 3);
void diag_warning(const SrcPos *pos, const char *fmt, ...) CA69_PRINTF(2, 3);
void diag_error(const SrcPos *pos, const char *fmt, ...) CA69_PRINTF(2, 3);

/* Reports the message, then exits with a failure status. */
_Noreturn void diag_fatal(const SrcPos *pos, const char *fmt, ...) CA69_PRINTF(2, 3);

/* Fatal errors count as errors. */
unsigned diag_error_count(void);
unsigned diag_warning_count(void);

/* Append the formatted diagnostic (without a trailing newline) to out. */
void diag_format(StrBuf *out, const Diag *d);

#endif
