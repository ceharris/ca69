#ifndef CA69_DIRECTIVE_H
#define CA69_DIRECTIVE_H

/*
 * Directives (ca65 syntax), other than conditionals (cond.h) and those
 * inside structures (structs.h). Directive names are case-insensitive.
 */

#include <stdbool.h>

#include "ca69/asm.h"

/*
 * Assemble one directive; the current token is its name. Returns false
 * after reporting an error; the caller skips the rest of the line.
 */
bool directive_assemble(Asm *a);

/* At the end of the input: warn of `.pushseg` and `.pushcpu` not popped. */
void directive_end_input(Asm *a);

#endif
