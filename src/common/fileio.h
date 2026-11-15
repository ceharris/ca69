#ifndef CA69_FILEIO_H
#define CA69_FILEIO_H

#include <stdbool.h>

#include "common/strbuf.h"

/*
 * Append the entire contents of the file at `path` to `out`. On failure,
 * reports an error through diag (naming the file and the reason) and
 * returns false; `out` may then hold partial contents.
 */
bool read_file(const char *path, StrBuf *out);

#endif
