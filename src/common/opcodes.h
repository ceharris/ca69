#ifndef CA69_OPCODES_H
#define CA69_OPCODES_H

/*
 * 6809/6309 opcode table, one entry per mnemonic, built from the opcode map
 * and instruction descriptions in the Motorola and Hitachi datasheets.
 * Opcodes with a page prefix are written as 16-bit values: $103F is SWI2
 * (prefix $10, opcode $3F).
 *
 * Shared by the assembler and (later) the object dumper's disassembler.
 */

#include <stddef.h>
#include <stdint.h>

/* CPUs; each one accepts the instructions of the ones before it. */
typedef enum Cpu {
    CPU_6809,
    CPU_6309
} Cpu;

/* What kind of operand an instruction takes. */
typedef enum OperandKind {
    OPND_NONE,     /* inherent: no operand (nop, clra) */
    OPND_MEMORY,   /* some of immediate, direct, indexed, extended */
    OPND_REL8,     /* 8-bit relative branch (bra) */
    OPND_REL16,    /* 16-bit relative branch (lbra) */
    OPND_REG_PAIR, /* two registers (tfr, exg, addr) */
    OPND_REG_LIST, /* register list (pshs, puls) */
    OPND_IMM_MEMORY, /* 6309: immediate byte, then a direct, indexed or
                        extended address (aim #$3f,4,u); uses mem[] */
    OPND_BIT,      /* 6309: register bit and direct-page bit
                      (band a,5,1,$40) */
    OPND_TFM       /* 6309: tfm r0+,r1+; base is the r0+,r1+ opcode and
                      the other forms follow it */
} OperandKind;

/* Addressing modes of an OPND_MEMORY instruction, indexing Opcode.mem. */
typedef enum MemMode {
    MEM_IMM,
    MEM_DIR,
    MEM_IDX,
    MEM_EXT,
    MEM_MODE_COUNT
} MemMode;

#define OPCODE_NONE 0xFFFFu /* the mode doesn't exist for this instruction */

typedef struct Opcode {
    const char *name; /* lower case */
    Cpu cpu;          /* the first CPU that has the instruction */
    OperandKind kind;
    uint8_t imm_size; /* OPND_MEMORY with MEM_IMM: operand bytes (1, 2 or 4) */
    uint16_t base;    /* every kind except OPND_MEMORY and OPND_IMM_MEMORY */
    uint16_t mem[MEM_MODE_COUNT]; /* OPND_MEMORY, OPND_IMM_MEMORY;
                                     OPCODE_NONE if absent */
} Opcode;

/*
 * Find an instruction by mnemonic, ignoring case. Returns NULL when there
 * is no such instruction on any CPU; the caller checks Opcode.cpu.
 */
const Opcode *opcode_find(const char *name);

/* The whole table, sorted by name (for tests and tools). */
const Opcode *opcode_table(size_t *count);

/* Number of bytes in an opcode: 2 for page-prefixed opcodes, else 1. */
static inline size_t opcode_size(uint16_t op)
{
    return op > 0xFF ? 2 : 1;
}

#endif
