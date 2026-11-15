#include "common/fileio.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "common/diag.h"

bool read_file(const char *path, StrBuf *out)
{
    errno = 0;
    FILE *f = fopen(path, "rb");
    if (!f) {
        diag_error(NULL, "cannot open '%s': %s", path,
                   errno ? strerror(errno) : "unknown error");
        return false;
    }

    char buf[8192];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
        sb_appendn(out, buf, n);

    bool ok = !ferror(f);
    fclose(f);
    if (!ok)
        diag_error(NULL, "error reading '%s'", path);
    return ok;
}
