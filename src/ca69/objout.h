#ifndef CA69_OBJOUT_H
#define CA69_OBJOUT_H

/*
 * Object output: the object file (common/objfile.h) for an assembled
 * source.
 *
 * - Segments with bytes, or that an expression refers to, are written,
 *   in the order the source first uses them. Fixups the linker fills in
 *   (Fixup.link) become object fixups; relative operands become
 *   `target - (segment + offset of the next byte)`.
 * - Expressions are written as their linear form when they have one
 *   ([CODE] + 5, g - f), and otherwise as trees with `=` constants
 *   substituted and labels written as segment + offset.
 * - Imports are written if an expression uses them, in order of first use.
 *   Exports are written with their values.
 * - With -g (AsmOptions.debug_info), so is the debug information
 *   (dbginfo.h): the symbols (all but unnamed labels and imports the
 *   object hasn't got; a value that names such an import isn't written,
 *   so -g adds no imports); the lines that made bytes or define or use
 *   those symbols, with their spans; the scopes; and the sizes of the
 *   files read. A variable (.set) is one symbol, with its last value and
 *   the lines of all its definitions, as in ca65.
 */

#include <stdbool.h>

#include "ca69/asm.h"
#include "common/objfile.h"

/*
 * Build the object for `a` after a successful asm_assemble, into `obj`
 * (initialized and empty). Returns false after reporting an error.
 */
bool objout_build(Asm *a, ObjFile *obj);

#endif
