/* Tests for the opcode table (common/opcodes). */

#include <stdbool.h>
#include <string.h>

#include "common/opcodes.h"
#include "test.h"

static void test_table_is_sorted_and_unique(void)
{
    size_t count;
    const Opcode *t = opcode_table(&count);
    CHECK(count > 0);
    for (size_t i = 1; i < count; i++) {
        if (strcmp(t[i - 1].name, t[i].name) >= 0)
            test_fail_(__FILE__, __LINE__, "'%s' is not before '%s'", t[i - 1].name, t[i].name);
    }
}

static bool valid_opcode(uint16_t op)
{
    return op <= 0xFF || (op >> 8) == 0x10 || (op >> 8) == 0x11;
}

/* Structural rules every entry must follow. */
static void test_entries_are_consistent(void)
{
    size_t count;
    const Opcode *t = opcode_table(&count);
    for (size_t i = 0; i < count; i++) {
        const Opcode *op = &t[i];
        for (const char *c = op->name; *c; c++) {
            if (*c >= 'A' && *c <= 'Z')
                test_fail_(__FILE__, __LINE__, "'%s' is not lower case", op->name);
        }
        CHECK(opcode_find(op->name) == op);
        if (op->kind == OPND_MEMORY || op->kind == OPND_IMM_MEMORY) {
            bool any = false;
            for (int m = 0; m < MEM_MODE_COUNT; m++) {
                if (op->mem[m] != OPCODE_NONE) {
                    any = true;
                    if (!valid_opcode(op->mem[m]))
                        test_fail_(__FILE__, __LINE__, "'%s': bad opcode $%X", op->name,
                                   (unsigned)op->mem[m]);
                }
            }
            if (!any)
                test_fail_(__FILE__, __LINE__, "'%s' has no addressing modes", op->name);
            /* aim and friends: an immediate byte, but no immediate mode. */
            bool has_imm = op->mem[MEM_IMM] != OPCODE_NONE || op->kind == OPND_IMM_MEMORY;
            if (has_imm != (op->imm_size != 0))
                test_fail_(__FILE__, __LINE__, "'%s': immediate size doesn't match its modes",
                           op->name);
            CHECK(op->base == OPCODE_NONE);
        } else {
            if (!valid_opcode(op->base))
                test_fail_(__FILE__, __LINE__, "'%s': bad opcode $%X", op->name,
                           (unsigned)op->base);
            CHECK(op->imm_size == 0);
        }
    }
}

static void test_lookup(void)
{
    const Opcode *op = opcode_find("lda");
    CHECK(op != NULL);
    CHECK_STR_EQ(op->name, "lda");
    CHECK_INT_EQ(op->kind, OPND_MEMORY);
    CHECK_INT_EQ(op->imm_size, 1);
    CHECK_INT_EQ(op->mem[MEM_IMM], 0x86);
    CHECK_INT_EQ(op->mem[MEM_EXT], 0xB6);

    CHECK(opcode_find("LDA") == op);
    CHECK(opcode_find("LdA") == op);
    CHECK(opcode_find("ld") == NULL);
    CHECK(opcode_find("ldaa") == NULL);
    CHECK(opcode_find("") == NULL);
    CHECK(opcode_find("averyveryverylongname") == NULL);

    op = opcode_find("swi2");
    CHECK(op != NULL);
    CHECK_INT_EQ(op->base, 0x103F);
    CHECK_INT_EQ(opcode_size(op->base), 2);
    CHECK_INT_EQ(opcode_size(0x3F), 1);

    op = opcode_find("sta");
    CHECK(op != NULL);
    CHECK(op->mem[MEM_IMM] == OPCODE_NONE);
    CHECK_INT_EQ(op->imm_size, 0);

    op = opcode_find("cmps");
    CHECK(op != NULL);
    CHECK_INT_EQ(op->imm_size, 2);
    CHECK_INT_EQ(op->mem[MEM_DIR], 0x119C);
}

static void test_6309(void)
{
    const Opcode *op = opcode_find("ldq");
    CHECK(op != NULL);
    CHECK_INT_EQ(op->cpu, CPU_6309);
    CHECK_INT_EQ(op->imm_size, 4);
    CHECK_INT_EQ(op->mem[MEM_IMM], 0xCD);
    CHECK_INT_EQ(op->mem[MEM_DIR], 0x10DC);
    CHECK_INT_EQ(opcode_find("lda")->cpu, CPU_6809);
    CHECK_INT_EQ(opcode_find("aim")->kind, OPND_IMM_MEMORY);
    CHECK_INT_EQ(opcode_find("aim")->mem[MEM_IDX], 0x62);
    CHECK_INT_EQ(opcode_find("band")->kind, OPND_BIT);
    CHECK_INT_EQ(opcode_find("tfm")->base, 0x1138);
    CHECK_INT_EQ(opcode_find("addr")->kind, OPND_REG_PAIR);
    CHECK_INT_EQ(opcode_find("divd")->imm_size, 1);
    CHECK_INT_EQ(opcode_find("muld")->imm_size, 2);
}

static void test_aliases(void)
{
    const Opcode *a = opcode_find("asl");
    const Opcode *b = opcode_find("lsl");
    CHECK(a && b && memcmp(a->mem, b->mem, sizeof a->mem) == 0);
    CHECK_INT_EQ(opcode_find("bhs")->base, opcode_find("bcc")->base);
    CHECK_INT_EQ(opcode_find("blo")->base, opcode_find("bcs")->base);
    CHECK_INT_EQ(opcode_find("lbhs")->base, opcode_find("lbcc")->base);
    CHECK_INT_EQ(opcode_find("lblo")->base, opcode_find("lbcs")->base);
    CHECK_INT_EQ(opcode_find("asld")->base, opcode_find("lsld")->base);
}

int main(void)
{
    RUN_TEST(test_table_is_sorted_and_unique);
    RUN_TEST(test_entries_are_consistent);
    RUN_TEST(test_lookup);
    RUN_TEST(test_6309);
    RUN_TEST(test_aliases);
    return test_finish();
}
