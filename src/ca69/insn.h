#ifndef CA69_INSN_H
#define CA69_INSN_H

/*
 * Instruction operands: parsing and encoding.
 *
 * Supported so far: inherent, immediate, direct and extended addressing.
 * Indexed addressing, relative branches and register operands come in
 * later PRs and are reported as not supported yet.
 */

#include <stdbool.h>

#include "ca69/asm.h"
#include "common/opcodes.h"

/*
 * Assemble one instruction. The current token is the first one after the
 * mnemonic. Returns false after reporting an error; the caller skips the
 * rest of the line.
 */
bool insn_assemble(Asm *a, const Opcode *op, const Token *mnemonic);

#endif
