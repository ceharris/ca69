#include "common/srcpos.h"

#include <stdlib.h>
#include <string.h>

#include "common/mem.h"

static char **files;
static size_t nfiles;
static size_t capfiles;

uint32_t srcfile_add(const char *name)
{
    for (size_t i = 0; i < nfiles; i++) {
        if (strcmp(files[i], name) == 0)
            return (uint32_t)(i + 1);
    }
    files = xgrow(files, &capfiles, nfiles + 1, sizeof *files);
    files[nfiles++] = xstrdup(name);
    return (uint32_t)nfiles;
}

const char *srcfile_name(uint32_t id)
{
    if (id == 0 || id > nfiles)
        return NULL;
    return files[id - 1];
}

size_t srcfile_count(void)
{
    return nfiles;
}

void srcfile_reset(void)
{
    for (size_t i = 0; i < nfiles; i++)
        free(files[i]);
    free(files);
    files = NULL;
    nfiles = capfiles = 0;
}
