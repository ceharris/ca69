#ifndef CA69_INSN_H
#define CA69_INSN_H

/*
 * Instruction operands: parsing and encoding.
 *
 * Every 6809 operand form: inherent, immediate, direct, extended and
 * indexed addressing (including PC-relative and extended indirect),
 * relative branches, register lists (pshs) and register pairs (tfr).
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
