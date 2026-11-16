#ifndef CA69_DIRECTIVE_H
#define CA69_DIRECTIVE_H

/*
 * Directives (ca65 syntax). So far: .segment "NAME", .import and .export
 * (name lists only). Directive names are case-insensitive.
 */

#include <stdbool.h>

#include "ca69/asm.h"

/*
 * Assemble one directive; the current token is its name. Returns false
 * after reporting an error; the caller skips the rest of the line.
 */
bool directive_assemble(Asm *a);

#endif
