#ifndef CA69_COMPILER_H
#define CA69_COMPILER_H

/* Portable wrappers for compiler-specific annotations. */

#if defined(__GNUC__) || defined(__clang__)
#define CA69_PRINTF(fmt_index, first_arg) \
    __attribute__((format(printf, fmt_index, first_arg)))
#else
#define CA69_PRINTF(fmt_index, first_arg)
#endif

#endif
