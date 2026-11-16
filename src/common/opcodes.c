#include "common/opcodes.h"

#include <stdlib.h>
#include <string.h>

#define NO OPCODE_NONE

/* Inherent: the opcode alone. */
#define INH(n, op) { n, CPU_6809, OPND_NONE, 0, op, { NO, NO, NO, NO } }
/* Memory operand; isz is the size of an immediate operand (0 if none). */
#define MEM(n, isz, imm, dir, idx, ext) \
    { n, CPU_6809, OPND_MEMORY, isz, NO, { imm, dir, idx, ext } }
#define REL8(n, op) { n, CPU_6809, OPND_REL8, 0, op, { NO, NO, NO, NO } }
#define REL16(n, op) { n, CPU_6809, OPND_REL16, 0, op, { NO, NO, NO, NO } }
#define PAIR(n, op) { n, CPU_6809, OPND_REG_PAIR, 0, op, { NO, NO, NO, NO } }
#define LIST(n, op) { n, CPU_6809, OPND_REG_LIST, 0, op, { NO, NO, NO, NO } }

/* 6309-only instructions. */
#define INH_6309(n, op) { n, CPU_6309, OPND_NONE, 0, op, { NO, NO, NO, NO } }
#define MEM_6309(n, isz, imm, dir, idx, ext) \
    { n, CPU_6309, OPND_MEMORY, isz, NO, { imm, dir, idx, ext } }
#define PAIR_6309(n, op) { n, CPU_6309, OPND_REG_PAIR, 0, op, { NO, NO, NO, NO } }
/* Immediate byte, then direct, indexed or extended. */
#define IMEM_6309(n, dir, idx, ext) \
    { n, CPU_6309, OPND_IMM_MEMORY, 1, NO, { NO, dir, idx, ext } }
#define BIT_6309(n, op) { n, CPU_6309, OPND_BIT, 0, op, { NO, NO, NO, NO } }
#define TFM_6309(n, op) { n, CPU_6309, OPND_TFM, 0, op, { NO, NO, NO, NO } }

/*
 * Sorted by name (test_opcodes checks this). Aliases: asl/lsl, asld/lsld,
 * bcc/bhs, bcs/blo, and the same for the long branches.
 */
static const Opcode table[] = {
    INH("abx", 0x3A),
    MEM("adca", 1, 0x89, 0x99, 0xA9, 0xB9),
    MEM("adcb", 1, 0xC9, 0xD9, 0xE9, 0xF9),
    MEM_6309("adcd", 2, 0x1089, 0x1099, 0x10A9, 0x10B9),
    PAIR_6309("adcr", 0x1031),
    MEM("adda", 1, 0x8B, 0x9B, 0xAB, 0xBB),
    MEM("addb", 1, 0xCB, 0xDB, 0xEB, 0xFB),
    MEM("addd", 2, 0xC3, 0xD3, 0xE3, 0xF3),
    MEM_6309("adde", 1, 0x118B, 0x119B, 0x11AB, 0x11BB),
    MEM_6309("addf", 1, 0x11CB, 0x11DB, 0x11EB, 0x11FB),
    PAIR_6309("addr", 0x1030),
    MEM_6309("addw", 2, 0x108B, 0x109B, 0x10AB, 0x10BB),
    IMEM_6309("aim", 0x02, 0x62, 0x72),
    MEM("anda", 1, 0x84, 0x94, 0xA4, 0xB4),
    MEM("andb", 1, 0xC4, 0xD4, 0xE4, 0xF4),
    MEM("andcc", 1, 0x1C, NO, NO, NO),
    MEM_6309("andd", 2, 0x1084, 0x1094, 0x10A4, 0x10B4),
    PAIR_6309("andr", 0x1034),
    MEM("asl", 0, NO, 0x08, 0x68, 0x78),
    INH("asla", 0x48),
    INH("aslb", 0x58),
    INH_6309("asld", 0x1048),
    MEM("asr", 0, NO, 0x07, 0x67, 0x77),
    INH("asra", 0x47),
    INH("asrb", 0x57),
    INH_6309("asrd", 0x1047),
    BIT_6309("band", 0x1130),
    REL8("bcc", 0x24),
    REL8("bcs", 0x25),
    BIT_6309("beor", 0x1134),
    REL8("beq", 0x27),
    REL8("bge", 0x2C),
    REL8("bgt", 0x2E),
    REL8("bhi", 0x22),
    REL8("bhs", 0x24),
    BIT_6309("biand", 0x1131),
    BIT_6309("bieor", 0x1135),
    BIT_6309("bior", 0x1133),
    MEM("bita", 1, 0x85, 0x95, 0xA5, 0xB5),
    MEM("bitb", 1, 0xC5, 0xD5, 0xE5, 0xF5),
    MEM_6309("bitd", 2, 0x1085, 0x1095, 0x10A5, 0x10B5),
    MEM_6309("bitmd", 1, 0x113C, NO, NO, NO),
    REL8("ble", 0x2F),
    REL8("blo", 0x25),
    REL8("bls", 0x23),
    REL8("blt", 0x2D),
    REL8("bmi", 0x2B),
    REL8("bne", 0x26),
    BIT_6309("bor", 0x1132),
    REL8("bpl", 0x2A),
    REL8("bra", 0x20),
    REL8("brn", 0x21),
    REL8("bsr", 0x8D),
    REL8("bvc", 0x28),
    REL8("bvs", 0x29),
    MEM("clr", 0, NO, 0x0F, 0x6F, 0x7F),
    INH("clra", 0x4F),
    INH("clrb", 0x5F),
    INH_6309("clrd", 0x104F),
    INH_6309("clre", 0x114F),
    INH_6309("clrf", 0x115F),
    INH_6309("clrw", 0x105F),
    MEM("cmpa", 1, 0x81, 0x91, 0xA1, 0xB1),
    MEM("cmpb", 1, 0xC1, 0xD1, 0xE1, 0xF1),
    MEM("cmpd", 2, 0x1083, 0x1093, 0x10A3, 0x10B3),
    MEM_6309("cmpe", 1, 0x1181, 0x1191, 0x11A1, 0x11B1),
    MEM_6309("cmpf", 1, 0x11C1, 0x11D1, 0x11E1, 0x11F1),
    PAIR_6309("cmpr", 0x1037),
    MEM("cmps", 2, 0x118C, 0x119C, 0x11AC, 0x11BC),
    MEM("cmpu", 2, 0x1183, 0x1193, 0x11A3, 0x11B3),
    MEM_6309("cmpw", 2, 0x1081, 0x1091, 0x10A1, 0x10B1),
    MEM("cmpx", 2, 0x8C, 0x9C, 0xAC, 0xBC),
    MEM("cmpy", 2, 0x108C, 0x109C, 0x10AC, 0x10BC),
    MEM("com", 0, NO, 0x03, 0x63, 0x73),
    INH("coma", 0x43),
    INH("comb", 0x53),
    INH_6309("comd", 0x1043),
    INH_6309("come", 0x1143),
    INH_6309("comf", 0x1153),
    INH_6309("comw", 0x1053),
    MEM("cwai", 1, 0x3C, NO, NO, NO),
    INH("daa", 0x19),
    MEM("dec", 0, NO, 0x0A, 0x6A, 0x7A),
    INH("deca", 0x4A),
    INH("decb", 0x5A),
    INH_6309("decd", 0x104A),
    INH_6309("dece", 0x114A),
    INH_6309("decf", 0x115A),
    INH_6309("decw", 0x105A),
    MEM_6309("divd", 1, 0x118D, 0x119D, 0x11AD, 0x11BD),
    MEM_6309("divq", 2, 0x118E, 0x119E, 0x11AE, 0x11BE),
    IMEM_6309("eim", 0x05, 0x65, 0x75),
    MEM("eora", 1, 0x88, 0x98, 0xA8, 0xB8),
    MEM("eorb", 1, 0xC8, 0xD8, 0xE8, 0xF8),
    MEM_6309("eord", 2, 0x1088, 0x1098, 0x10A8, 0x10B8),
    PAIR_6309("eorr", 0x1036),
    PAIR("exg", 0x1E),
    MEM("inc", 0, NO, 0x0C, 0x6C, 0x7C),
    INH("inca", 0x4C),
    INH("incb", 0x5C),
    INH_6309("incd", 0x104C),
    INH_6309("ince", 0x114C),
    INH_6309("incf", 0x115C),
    INH_6309("incw", 0x105C),
    MEM("jmp", 0, NO, 0x0E, 0x6E, 0x7E),
    MEM("jsr", 0, NO, 0x9D, 0xAD, 0xBD),
    REL16("lbcc", 0x1024),
    REL16("lbcs", 0x1025),
    REL16("lbeq", 0x1027),
    REL16("lbge", 0x102C),
    REL16("lbgt", 0x102E),
    REL16("lbhi", 0x1022),
    REL16("lbhs", 0x1024),
    REL16("lble", 0x102F),
    REL16("lblo", 0x1025),
    REL16("lbls", 0x1023),
    REL16("lblt", 0x102D),
    REL16("lbmi", 0x102B),
    REL16("lbne", 0x1026),
    REL16("lbpl", 0x102A),
    REL16("lbra", 0x16),
    REL16("lbrn", 0x1021),
    REL16("lbsr", 0x17),
    REL16("lbvc", 0x1028),
    REL16("lbvs", 0x1029),
    MEM("lda", 1, 0x86, 0x96, 0xA6, 0xB6),
    MEM("ldb", 1, 0xC6, 0xD6, 0xE6, 0xF6),
    BIT_6309("ldbt", 0x1136),
    MEM("ldd", 2, 0xCC, 0xDC, 0xEC, 0xFC),
    MEM_6309("lde", 1, 0x1186, 0x1196, 0x11A6, 0x11B6),
    MEM_6309("ldf", 1, 0x11C6, 0x11D6, 0x11E6, 0x11F6),
    MEM_6309("ldmd", 1, 0x113D, NO, NO, NO),
    MEM_6309("ldq", 4, 0xCD, 0x10DC, 0x10EC, 0x10FC),
    MEM("lds", 2, 0x10CE, 0x10DE, 0x10EE, 0x10FE),
    MEM("ldu", 2, 0xCE, 0xDE, 0xEE, 0xFE),
    MEM_6309("ldw", 2, 0x1086, 0x1096, 0x10A6, 0x10B6),
    MEM("ldx", 2, 0x8E, 0x9E, 0xAE, 0xBE),
    MEM("ldy", 2, 0x108E, 0x109E, 0x10AE, 0x10BE),
    MEM("leas", 0, NO, NO, 0x32, NO),
    MEM("leau", 0, NO, NO, 0x33, NO),
    MEM("leax", 0, NO, NO, 0x30, NO),
    MEM("leay", 0, NO, NO, 0x31, NO),
    MEM("lsl", 0, NO, 0x08, 0x68, 0x78),
    INH("lsla", 0x48),
    INH("lslb", 0x58),
    INH_6309("lsld", 0x1048),
    MEM("lsr", 0, NO, 0x04, 0x64, 0x74),
    INH("lsra", 0x44),
    INH("lsrb", 0x54),
    INH_6309("lsrd", 0x1044),
    INH_6309("lsrw", 0x1054),
    INH("mul", 0x3D),
    MEM_6309("muld", 2, 0x118F, 0x119F, 0x11AF, 0x11BF),
    MEM("neg", 0, NO, 0x00, 0x60, 0x70),
    INH("nega", 0x40),
    INH("negb", 0x50),
    INH_6309("negd", 0x1040),
    INH("nop", 0x12),
    IMEM_6309("oim", 0x01, 0x61, 0x71),
    MEM("ora", 1, 0x8A, 0x9A, 0xAA, 0xBA),
    MEM("orb", 1, 0xCA, 0xDA, 0xEA, 0xFA),
    MEM("orcc", 1, 0x1A, NO, NO, NO),
    MEM_6309("ord", 2, 0x108A, 0x109A, 0x10AA, 0x10BA),
    PAIR_6309("orr", 0x1035),
    LIST("pshs", 0x34),
    INH_6309("pshsw", 0x1038),
    LIST("pshu", 0x36),
    INH_6309("pshuw", 0x103A),
    LIST("puls", 0x35),
    INH_6309("pulsw", 0x1039),
    LIST("pulu", 0x37),
    INH_6309("puluw", 0x103B),
    MEM("rol", 0, NO, 0x09, 0x69, 0x79),
    INH("rola", 0x49),
    INH("rolb", 0x59),
    INH_6309("rold", 0x1049),
    INH_6309("rolw", 0x1059),
    MEM("ror", 0, NO, 0x06, 0x66, 0x76),
    INH("rora", 0x46),
    INH("rorb", 0x56),
    INH_6309("rord", 0x1046),
    INH_6309("rorw", 0x1056),
    INH("rti", 0x3B),
    INH("rts", 0x39),
    MEM("sbca", 1, 0x82, 0x92, 0xA2, 0xB2),
    MEM("sbcb", 1, 0xC2, 0xD2, 0xE2, 0xF2),
    MEM_6309("sbcd", 2, 0x1082, 0x1092, 0x10A2, 0x10B2),
    PAIR_6309("sbcr", 0x1033),
    INH("sex", 0x1D),
    INH_6309("sexw", 0x14),
    MEM("sta", 0, NO, 0x97, 0xA7, 0xB7),
    MEM("stb", 0, NO, 0xD7, 0xE7, 0xF7),
    BIT_6309("stbt", 0x1137),
    MEM("std", 0, NO, 0xDD, 0xED, 0xFD),
    MEM_6309("ste", 0, NO, 0x1197, 0x11A7, 0x11B7),
    MEM_6309("stf", 0, NO, 0x11D7, 0x11E7, 0x11F7),
    MEM_6309("stq", 0, NO, 0x10DD, 0x10ED, 0x10FD),
    MEM("sts", 0, NO, 0x10DF, 0x10EF, 0x10FF),
    MEM("stu", 0, NO, 0xDF, 0xEF, 0xFF),
    MEM_6309("stw", 0, NO, 0x1097, 0x10A7, 0x10B7),
    MEM("stx", 0, NO, 0x9F, 0xAF, 0xBF),
    MEM("sty", 0, NO, 0x109F, 0x10AF, 0x10BF),
    MEM("suba", 1, 0x80, 0x90, 0xA0, 0xB0),
    MEM("subb", 1, 0xC0, 0xD0, 0xE0, 0xF0),
    MEM("subd", 2, 0x83, 0x93, 0xA3, 0xB3),
    MEM_6309("sube", 1, 0x1180, 0x1190, 0x11A0, 0x11B0),
    MEM_6309("subf", 1, 0x11C0, 0x11D0, 0x11E0, 0x11F0),
    PAIR_6309("subr", 0x1032),
    MEM_6309("subw", 2, 0x1080, 0x1090, 0x10A0, 0x10B0),
    INH("swi", 0x3F),
    INH("swi2", 0x103F),
    INH("swi3", 0x113F),
    INH("sync", 0x13),
    TFM_6309("tfm", 0x1138),
    PAIR("tfr", 0x1F),
    IMEM_6309("tim", 0x0B, 0x6B, 0x7B),
    MEM("tst", 0, NO, 0x0D, 0x6D, 0x7D),
    INH("tsta", 0x4D),
    INH("tstb", 0x5D),
    INH_6309("tstd", 0x104D),
    INH_6309("tste", 0x114D),
    INH_6309("tstf", 0x115D),
    INH_6309("tstw", 0x105D),
};

#define TABLE_SIZE (sizeof table / sizeof table[0])

/* Longer than any mnemonic, so a longer name can't match. */
#define MAX_NAME 8

static int compare_name(const void *key, const void *entry)
{
    return strcmp((const char *)key, ((const Opcode *)entry)->name);
}

const Opcode *opcode_find(const char *name)
{
    char lower[MAX_NAME + 1];
    size_t i;
    for (i = 0; name[i]; i++) {
        if (i == MAX_NAME)
            return NULL;
        char c = name[i];
        lower[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    lower[i] = '\0';
    return bsearch(lower, table, TABLE_SIZE, sizeof table[0], compare_name);
}

const Opcode *opcode_table(size_t *count)
{
    *count = TABLE_SIZE;
    return table;
}
