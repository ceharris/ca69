#ifndef CA69_INSN_H
#define CA69_INSN_H

/*
 * Instruction operands: parsing and encoding.
 *
 * Supported so far: inherent, immediate, direct, extended and indexed
 * addressing (including PC-relative and extended indirect) and relative
 * branches. Register operands come in a later PR and are reported as not
 * supported yet.
 */

#include <stdbool.h>

#include "ca69/asm.h"
#include "common/opcodes.h"

/*
 * Assemble one instruction. The current token is the first one after the
 * mnemonic. Returns false after reporting an error; the caller skips the
 * rest of the line.
 */
bool insn_assemble(Asm *a, const Opcode *op);

#endif
