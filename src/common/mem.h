#ifndef CA69_MEM_H
#define CA69_MEM_H

#include <stddef.h>

/*
 * Allocation helpers. All of them terminate the program with a message on
 * allocation failure, so callers never need to check for NULL.
 */

void *xmalloc(size_t size);
void *xcalloc(size_t count, size_t size);
void *xrealloc(void *ptr, size_t size);
char *xstrdup(const char *s);
char *xstrndup(const char *s, size_t n);

/*
 * Grow a dynamic array so that it can hold at least `need` elements of
 * `elem_size` bytes. `*cap` is updated; the (possibly moved) array is
 * returned. Typical use:
 *
 *     arr = xgrow(arr, &cap, count + 1, sizeof *arr);
 *     arr[count++] = item;
 */
void *xgrow(void *ptr, size_t *cap, size_t need, size_t elem_size);

#endif
