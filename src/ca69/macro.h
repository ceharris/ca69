#ifndef CA69_MACRO_H
#define CA69_MACRO_H

/*
 * Macros (docs/PLAN.md, "Macros"). `.macro name [param, ...]` ...
 * `.endmacro` stores the body's tokens. A call replays them as a source on
 * the input stack, with each parameter replaced by the call's argument
 * tokens, each `.local` name by a name unique to the call, and
 * `.paramcount` by the number of arguments. Arguments are separated by
 * commas; `{...}` around an argument groups tokens that include commas.
 *
 * `.repeat count[, name]` ... `.endrepeat` stores its body the same way
 * and replays it `count` times, as an INPUT_REPEAT source (input.h) in
 * which the identifier `name` is the pass's number.
 */

#include <stdbool.h>

#include "ca69/asm.h"

/*
 * `.macro` (the current token is the first after it, `pos` the
 * directive's): read the definition through its `.endmacro`. False after
 * reporting an error.
 */
bool macro_define(Asm *a, const SrcPos *pos);

/* The macro called `name`, or NULL. */
AsmMacro *macro_find(Asm *a, StrId name);

/*
 * Call `m` (the current token is the first after its name, at `call`):
 * read the arguments to the end of the line, and start reading the
 * expansion after it. False after reporting an error.
 */
bool macro_call(Asm *a, AsmMacro *m, const SrcPos *call);

/*
 * `.exitmacro` at `pos`: stop reading the innermost macro expansion, and
 * the `.repeat`s inside it.
 */
bool macro_exit(Asm *a, const SrcPos *pos);

/* `.delmacro` (the current token is the name): delete a macro. */
bool macro_delete(Asm *a);

/*
 * `.repeat` (the current token is the first after it, `pos` the
 * directive's): read the body through its `.endrepeat`, and start reading
 * its passes after the line of the `.endrepeat`. False after reporting an
 * error.
 */
bool macro_repeat(Asm *a, const SrcPos *pos);

/* Free the macros' definitions. */
void macro_free_all(Asm *a);

#endif
