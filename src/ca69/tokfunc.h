#ifndef CA69_TOKFUNC_H
#define CA69_TOKFUNC_H

/*
 * The token functions (docs/PLAN.md, "Text and tokens (milestone 6)"):
 * `.concat`, `.ident`, `.left`, `.mid`, `.right`, `.sprintf` and
 * `.string`. As in ca65, each runs as soon as it becomes the current
 * token, wherever that is (a statement, an operand, a macro call's
 * arguments, another function's arguments), so they work as a filter on
 * the Asm's token reader. They don't run while Asm.funcs_off is set (a
 * body being stored) or in a line that isn't assembled.
 *
 * `.concat`, `.ident`, `.sprintf` and `.string` leave their result (a
 * string or a name) as the current token in place of their `)`. `.left`,
 * `.mid` and `.right` give a list of tokens, which is read next as an
 * input source (INPUT_RESULT) followed by the token after their `)`.
 *
 * After an error, the rest of the line is skipped and the current token
 * is TOK_INVALID, followed by the line's end.
 */

#include "ca69/tokreader.h"

/* A TokenFilterFn for the Asm `asm_` (an Asm *). */
void tokfunc_filter(void *asm_, TokenReader *r);

#endif
