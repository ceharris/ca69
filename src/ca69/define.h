#ifndef CA69_DEFINE_H
#define CA69_DEFINE_H

/*
 * `.define` (docs/PLAN.md, "Text and tokens (milestone 6)"): ca65's
 * define-style macros. `.define name[(param, ...)] tokens` stores the
 * rest of its line. From then on the name, wherever an identifier is
 * read, is replaced by those tokens: the assembler reads its tokens
 * through define_token_source, a layer between the input stack and the
 * token reader, so that replacement happens everywhere, as in ca65's
 * scanner, including in lines that are skipped and in bodies being stored
 * (which so keep the replacement as it is then).
 *
 * A call's arguments aren't in parentheses: they are separated by commas,
 * and the last ends at a comma or the end of the line; one in `{}` ends
 * at the `}`, which isn't kept. There must be one for each parameter.
 * A replacement is an input source (INPUT_DEFINE) that ends with the
 * token after the arguments, and is left without a TOK_EOF of its own.
 */

#include <stdbool.h>

#include "ca69/asm.h"

/*
 * A TokenSourceFn (tokreader.h) for an Asm: the next token from the input
 * stack, with `.define` names replaced (unless Asm.defs_off).
 */
void define_token_source(void *asm_, Token *tok);

/*
 * `.define`, whose name is the current token, read with Asm.defs_off
 * set. False after reporting an error.
 */
bool define_define(Asm *a);

/* `.undefine`, likewise. */
bool define_undefine(Asm *a);

/* The `.define` called `name`, or NULL. */
AsmDefMacro *define_find(Asm *a, StrId name);

/* Free the `.define`s. */
void define_free_all(Asm *a);

#endif
