#ifndef CA69_LIBFILE_H
#define CA69_LIBFILE_H

/*
 * Libraries: an in-memory model, and its encoding (docs/LIBRARY.md).
 *
 * A library is a list of members, each an object file kept whole (its
 * bytes, as ca69 wrote them) under a name, with the names of the
 * symbols it exports. ar69 makes and changes libraries; ld69 links the
 * members a program needs, decoding them as objects (common/objfile.h).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/strbuf.h"

#define LIB_MAJOR 1
#define LIB_MINOR 0

typedef struct LibMember {
    char *name;        /* not empty, without '/' or '\'; owned */
    uint8_t *data;     /* its object file; owned */
    size_t size;
    char **exports;    /* the names it exports, in its object's order; owned */
    size_t nexports;
} LibMember;

typedef struct LibFile {
    LibMember *members; /* in library order */
    size_t nmembers;
    size_t members_cap;
} LibFile;

void lib_init(LibFile *lib);
void lib_free(LibFile *lib);

/* Whether `data` starts with a library's magic (and so isn't an object). */
bool lib_is_library(const uint8_t *data, size_t len);

/*
 * The member name for a file name: the part after its last '/' or '\'
 * (on every platform). Empty if the name ends with one.
 */
const char *lib_member_name(const char *path);

/* The index of the member named `name`, or lib->nmembers if there is none. */
size_t lib_find(const LibFile *lib, const char *name);

/*
 * Add the object file in `data` as member `name`: in the place of a member
 * of that name, or else at the end. The object is decoded, to check it and
 * to take its exports; `what` names it in messages. Returns false after
 * reporting an error, leaving the library as it was.
 */
bool lib_add(LibFile *lib, const char *name, const uint8_t *data, size_t size,
             const char *what);

/* Remove the member named `name`; false if there is none. */
bool lib_remove(LibFile *lib, const char *name);

/* Append the encoded library to `out`. */
void lib_encode(const LibFile *lib, StrBuf *out);

/*
 * Decode a library into `lib` (initialized and empty). `name` is used in
 * error messages. Returns false after reporting the first problem, if
 * the data isn't a valid library; `lib` then holds what was decoded so
 * far, and must still be freed. The members' objects aren't decoded.
 */
bool lib_decode(LibFile *lib, const char *name, const uint8_t *data, size_t len);

/* Encode and write to a file; false after reporting an error. */
bool lib_write(const LibFile *lib, const char *path);

/* Read and decode a file; false after reporting an error. */
bool lib_read(LibFile *lib, const char *path);

#endif
