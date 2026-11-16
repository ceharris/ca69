#ifndef CA69_FILEIO_H
#define CA69_FILEIO_H

#include <stdbool.h>
#include <stddef.h>

#include "common/strbuf.h"

/*
 * Append the entire contents of the file at `path` to `out`. On failure,
 * reports an error through diag (naming the file and the reason) and
 * returns false; `out` may then hold partial contents.
 */
bool read_file(const char *path, StrBuf *out);

/* Whether the file at `path` can be opened for reading; reports nothing. */
bool file_exists(const char *path);

/*
 * Create (or replace) the file at `path` with `len` bytes of `data`. On
 * failure, reports an error through diag, removes a partly written file
 * and returns false.
 */
bool write_file(const char *path, const void *data, size_t len);

#endif
