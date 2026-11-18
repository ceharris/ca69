#ifndef CA69_STRUCTS_H
#define CA69_STRUCTS_H

/*
 * Structures, unions and enums, as in ca65 (docs/PLAN.md, "Structures as
 * built"):
 *
 *     .struct [name]              .enum [name]
 *     [member] .byte [count]      member [= value]
 *     ...                         ...
 *     .endstruct                  .endenum
 *
 * A named one opens a scope (structure or union, or enum), in which its
 * members are defined; an anonymous one defines them in the current
 * scope. A structure member is a constant, its offset, with a size; its
 * storage is `.byte`/`.byt` (1 byte), `.dbyt`/`.word`/`.addr` (2),
 * `.dword` (4), `.res n`, `.tag` of a structure (its size), or a nested
 * `.struct`/`.union`, each times an optional count. `.org n` sets the
 * next member's offset, without changing the size. In a union, every
 * member is at the same offset, and the size is the largest member's.
 * A named structure nested in another is a structure of its own, whose
 * offsets start at 0, though its size is part of the one around it.
 *
 * An enum member is a constant, the value given or 1 more than the
 * member before (0 for the first).
 *
 * Lines inside are read by struct_line while Asm.nframes > 0;
 * conditionals and macro calls work there as elsewhere.
 *
 * `.tag name[, count]` outside a structure reserves the size of the
 * structure or union `name` (times `count`), uninitialized.
 */

#include <stdbool.h>

#include "ca69/asm.h"

/* `.struct`, `.union`, `.enum` (the directive read) outside a structure. */
bool struct_open(Asm *a, AsmFrameKind kind);

/* `.tag` outside a structure. */
bool struct_tag(Asm *a);

/* `.endstruct`, `.endunion`, `.endenum` outside one: an error. */
bool struct_unexpected_end(Asm *a, AsmFrameKind kind);

/*
 * A line inside a structure, union or enum, from its first token; the
 * caller skips the rest of the line. False after reporting an error.
 */
bool struct_line(Asm *a);

/* At the end of the input: report and close those not ended. */
void struct_end_input(Asm *a);

#endif
