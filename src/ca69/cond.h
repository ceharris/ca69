#ifndef CA69_COND_H
#define CA69_COND_H

/*
 * Conditional assembly (docs/PLAN.md, "Conditionals"): `.if`, `.ifdef`,
 * `.ifndef`, `.ifconst`, `.ifnconst`, `.ifblank`, `.ifnblank`, `.ifref`,
 * `.ifnref`, then `.elseif`, `.else` and `.endif`. A condition must be
 * decided when its line is read. Lines in a branch that isn't assembled
 * are skipped, except for these directives, which keep track of nesting.
 * A conditional must end in the file or macro expansion it starts in.
 */

#include <stdbool.h>

#include "ca69/asm.h"

/* Whether lines are being assembled (not skipped). */
bool cond_active(const Asm *a);

/* Whether `t` names a conditional directive. */
bool cond_is_directive(Asm *a, const Token *t);

/*
 * Handle the conditional directive that is the current token, whether or
 * not lines are being assembled; leaves the reader at the end of the line
 * if it reads its arguments. False after reporting an error.
 */
bool cond_directive(Asm *a);

/*
 * At the end of a file: report the conditionals still open in it, and
 * close them.
 */
void cond_end_file(Asm *a);

#endif
