/* Opcode classification test: checks the manual-derived table of
 * tests/opcode_classes.c against hand-authored words and the five-class counts.
 *
 * usage: jw-test-opcode-classes [--flip-class]
 * --flip-class is a negative control and must exit 1. */
#include "opcode_classes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint16_t word; jw_opcode_class expected; const char *cite; } spot;
#define L JW_CLASS_LEGAL
#define P JW_CLASS_PRIVILEGED
#define X JW_CLASS_ILLEGAL
#define LA JW_CLASS_LINE_A
#define LF JW_CLASS_LINE_F

/* Authored from the manual pages named in each row (PRM = M68000PRM), not by
 * running the rules. */
static const spot spots[] = {
    {0x4e71, L, "NOP, PRM 4-147"},
    {0x4afc, X, "ILLEGAL traps as an illegal word, PRM 4-107"},
    {0x4e72, P, "STOP, PRM 6-85"},
    {0x4e73, P, "RTE, PRM 6-84"},
    {0x4e70, P, "RESET, PRM 6-83"},
    {0x4e60, P, "MOVE An,USP, PRM 6-21"},
    {0x4e68, P, "MOVE USP,An, PRM 6-21"},
    {0x4e6f, P, "MOVE USP,A7, PRM 6-21"},
    {0x007c, P, "ORI to SR, PRM 6-27"},
    {0x027c, P, "ANDI to SR, PRM 6-2"},
    {0x0a7c, P, "EORI to SR, PRM 6-10"},
    {0x003c, L, "ORI to CCR, PRM 4-153"},
    {0x023c, L, "ANDI to CCR, PRM 4-20"},
    {0x0a3c, L, "EORI to CCR, PRM 4-104"},
    {0x46c0, P, "MOVE D0,SR, PRM 6-19"},
    {0x46fc, P, "MOVE #imm,SR, data modes include immediate, PRM 6-19"},
    {0x46c8, X, "MOVE A0,SR, address register is not a data mode, PRM 6-19"},
    {0x40c0, L, "MOVE SR,D0 is not privileged on the MC68000, PRM 4-125"},
    {0x40c8, X, "MOVE SR,A0, destination must be data alterable, PRM 4-125"},
    {0x42c0, X, "MOVE CCR,D0 exists only on MC68010 and later, PRM 4-122"},
    {0x44c0, L, "MOVE D0,CCR, PRM 4-123"},
    {0x44fc, L, "MOVE #imm,CCR, PRM 4-123"},
    {0x4e7a, X, "MOVEC, MC68010 and later, PRM 6-22"},
    {0x4e7b, X, "MOVEC, MC68010 and later, PRM 6-22"},
    {0x0e10, X, "MOVES, MC68010 and later, PRM 6-24"},
    {0x4e74, X, "RTD, MC68010 and later, PRM 4-166"},
    {0x4848, X, "BKPT, MC68010 and later, PRM 4-53"},
    {0x4e40, L, "TRAP #0, PRM 4-188"},
    {0x4e4f, L, "TRAP #15, PRM 4-188"},
    {0x4e76, L, "TRAPV, PRM 4-191"},
    {0x4e75, L, "RTS, PRM 4-169"},
    {0x4e77, L, "RTR, PRM 4-168"},
    {0x4e50, L, "LINK A0, PRM 4-111"},
    {0x4e58, L, "UNLK A0, PRM 4-194"},
    {0x4808, X, "LINK.L is MC68020 and later; mode 001 is not data alterable for NBCD, PRM 4-111"},
    {0x0108, L, "MOVEP.W (d16,A0),D0, PRM 4-131"},
    {0x01c8, L, "MOVEP.L D0,(d16,A0), PRM 4-131"},
    {0x4880, L, "EXT.W D0, PRM 4-106"},
    {0x48c0, L, "EXT.L D0, PRM 4-106"},
    {0x49c0, X, "EXTB.L D0, MC68020 and later, PRM 4-106"},
    {0x4c00, X, "MULU.L, MC68020 and later, PRM 4-139"},
    {0x4c40, X, "DIVU.L, MC68020 and later, PRM 4-97"},
    {0xe8c0, X, "BFTST group of MC68020 and later, PRM 4-51"},
    {0xe8d0, X, "BFTST (A0), MC68020 and later, PRM 4-51"},
    {0xd100, L, "ADDX.B D0,D0, PRM 4-13"},
    {0xd108, L, "ADDX.B -(A0),-(A0), PRM 4-13"},
    {0xd1c0, L, "ADDA.L D0,A0, PRM 4-7"},
    {0x9100, L, "SUBX.B D0,D0, PRM 4-184"},
    {0xc100, L, "ABCD D0,D0, PRM 4-3"},
    {0xc108, L, "ABCD -(A0),-(A0), PRM 4-3"},
    {0x8100, L, "SBCD D0,D0, PRM 4-171"},
    {0x8140, X, "PACK, MC68020 and later, PRM 4-157"},
    {0x8180, X, "UNPK, MC68020 and later, PRM 4-196"},
    {0xc140, L, "EXG D0,D0, PRM 4-105"},
    {0xc148, L, "EXG A0,A0, PRM 4-105"},
    {0xc188, L, "EXG D0,A0, PRM 4-105"},
    {0xc180, X, "AND D0,D0 is not an encoding: the memory form needs a memory alterable destination, PRM 4-15"},
    {0xb108, L, "CMPM.B (A0)+,(A0)+, PRM 4-81"},
    {0xb100, L, "EOR.B D0,D0, PRM 4-100"},
    {0x1040, X, "MOVEA.B does not exist, PRM 4-119"},
    {0x1048, X, "byte move with an address register operand, PRM 4-116"},
    {0x1208, X, "MOVE.B A0,D1, byte source cannot be an address register, PRM 4-116"},
    {0x3040, L, "MOVEA.W D0,A0, PRM 4-119"},
    {0x2248, L, "MOVEA.L A0,A1, PRM 4-119"},
    {0x1200, L, "MOVE.B D0,D1, PRM 4-116"},
    {0x1e3c, L, "MOVE.B #imm,D7, PRM 4-116"},
    {0x33c0, L, "MOVE.W D0,(xxx).L, PRM 4-116"},
    {0x20bc, L, "MOVE.L #imm,(A0), PRM 4-116"},
    {0x35c0, X, "MOVE.W D0,(d16,PC): PC-relative destinations do not apply, PRM 4-116"},
    {0x39c0, X, "MOVE.W D0,#imm: immediate is not a destination, PRM 4-116"},
    {0x7000, L, "MOVEQ #0,D0, PRM 4-134"},
    {0x7100, X, "MOVEQ with bit 8 set is not an MC68000 encoding, PRM 4-134"},
    {0x50c8, L, "DBT D0,disp (mode 001 of the Scc field is DBcc), PRM 4-90"},
    {0x50fc, X, "Scc #imm is TRAPcc on MC68020 and later, PRM 4-172 and 4-189"},
    {0x51c0, L, "SF D0, PRM 4-172"},
    {0x5008, X, "ADDQ.B #8,A0: no byte on address registers, PRM 4-11"},
    {0x5048, L, "ADDQ.W #8,A0, PRM 4-11"},
    {0x5108, X, "SUBQ.B #8,A0: no byte on address registers, PRM 4-181"},
    {0x503a, X, "ADDQ.B into PC-relative: not alterable, PRM 4-11"},
    {0x6000, L, "BRA, PRM 4-25"},
    {0x61ff, L, "BSR, PRM 4-59"},
    {0x6eff, L, "BGT, PRM 4-25"},
    {0xe000, L, "ASR.B #8,D0, PRM 4-22"},
    {0xe180, L, "ASL.L #8,D0, PRM 4-22"},
    {0xe0d0, L, "ASR.W (A0), PRM 4-22"},
    {0xe0c0, X, "ASR.W D0: the memory form needs a memory alterable operand, PRM 4-22"},
    {0xe1c0, X, "ASL.W D0, same, PRM 4-22"},
    {0x0101, L, "BTST D0,D1, PRM 4-62"},
    {0x013c, L, "BTST D0,#imm: the dynamic test accepts immediate, PRM 4-62"},
    {0x017c, X, "BCHG D0,#imm: not data alterable, PRM 4-28"},
    {0x083c, X, "BTST #n,#imm: the static test does not accept immediate, PRM 4-63"},
    {0x0839, L, "BTST #n,(xxx).L, PRM 4-63"},
    {0x083a, L, "BTST #n,(d16,PC), PRM 4-63"},
    {0x08ba, X, "BCLR #n,(d16,PC): not alterable, PRM 4-31"},
    {0x0c7a, X, "CMPI.W #,(d16,PC): PC-relative does not apply to MC68000, PRM 4-79"},
    {0x0088, X, "ORI.L #,A0: not data alterable, PRM 4-153"},
    {0x0ad0, X, "CAS, MC68020 and later, PRM 4-65"},
    {0x0640, L, "ADDI.W #,D0, PRM 4-9"},
    {0x4100, X, "CHK.L, MC68020 and later, PRM 4-69"},
    {0x4180, L, "CHK.W D0,D0, PRM 4-69"},
    {0x41d0, L, "LEA (A0),A0, PRM 4-110"},
    {0x41c0, X, "LEA D0,A0: not a control mode, PRM 4-110"},
    {0x4ed0, L, "JMP (A0), PRM 4-108"},
    {0x4ed8, X, "JMP (A0)+: not a control mode, PRM 4-108"},
    {0x4eb9, L, "JSR (xxx).L, PRM 4-109"},
    {0x4a48, X, "TST.W A0: address register direct is MC68020 and later, PRM 4-192"},
    {0x4a7a, X, "TST.W (d16,PC): PC-relative does not apply to MC68000, PRM 4-192"},
    {0x4ac0, L, "TAS D0, PRM 4-186"},
    {0x4850, L, "PEA (A0), PRM 4-159"},
    {0x4840, L, "SWAP D0, PRM 4-185"},
    {0x48e7, L, "MOVEM.L regs,-(A7), PRM 4-129"},
    {0x48df, X, "MOVEM.L regs,(A7)+: postincrement is not allowed to memory, PRM 4-129"},
    {0x4cdf, L, "MOVEM.L (A7)+,regs, PRM 4-129"},
    {0x4ce7, X, "MOVEM.L -(A7),regs: predecrement is not allowed from memory, PRM 4-129"},
    {0xc0c0, L, "MULU.W D0,D0, PRM 4-139"},
    {0xc1c0, L, "MULS.W D0,D0, PRM 4-136"},
    {0x80c0, L, "DIVU.W D0,D0, PRM 4-97"},
    {0x81fc, L, "DIVS.W #imm,D0, PRM 4-93"},
    {0x80c8, X, "DIVU.W A0,D0: not a data mode, PRM 4-97"},
    {0xd008, X, "ADD.B A0,D0: no byte on address registers, PRM 4-4"},
    {0xd048, L, "ADD.W A0,D0, PRM 4-4"},
    {0xb008, X, "CMP.B A0,D0, PRM 4-75"},
    {0xb048, L, "CMP.W A0,D0, PRM 4-75"},
    {0xc040, L, "AND.W D0,D0, PRM 4-15"},
    {0xc150, L, "AND.W D0,(A0), PRM 4-15"},
    {0x8000, L, "OR.B D0,D0, PRM 4-150"},
    {0x4200, L, "CLR.B D0, PRM 4-73"},
    {0x4800, L, "NBCD D0, PRM 4-142"},
    {0xa000, LA, "first A-line word, Table 8-2 (8-4)"},
    {0xafff, LA, "last A-line word, Table 8-2 (8-4)"},
    {0xf000, LF, "first F-line word, Table 8-2 (8-4)"},
    {0xffff, LF, "last F-line word, Table 8-2 (8-4)"},
    {0xf200, LF, "coprocessor-interface space is F-line on the MC68000, Table 8-2 (8-4)"},
};
#undef L
#undef P
#undef X
#undef LA
#undef LF
#define SPOTS ((unsigned)(sizeof(spots)/sizeof(spots[0])))

/* Totals over all 65,536 words, derived from the manual rules and then pinned. */
#define COUNT_LEGAL 45740u
#define COUNT_PRIVILEGED 75u
#define COUNT_ILLEGAL 11529u

static int class_mode(void)
{
    unsigned counts[JW_CLASS_COUNT] = {0}, total = 0, i;
    uint32_t word;
    for (i = 0; i < SPOTS; ++i)
        if (jw_classify_opcode(spots[i].word) != spots[i].expected) {
            fprintf(stderr, "class_mismatch: word=%04x expected=%s got=%s (%s)\n",
                    (unsigned)spots[i].word, jw_class_name(spots[i].expected),
                    jw_class_name(jw_classify_opcode(spots[i].word)), spots[i].cite);
            return 1;
        }
    for (word = 0; word < 65536u; ++word) ++counts[jw_classify_opcode((uint16_t)word)];
    for (i = 0; i < JW_CLASS_COUNT; ++i) total += counts[i];
    printf("classes: legal=%u privileged=%u illegal=%u line-A=%u line-F=%u total=%u spots=%u\n",
           counts[JW_CLASS_LEGAL], counts[JW_CLASS_PRIVILEGED], counts[JW_CLASS_ILLEGAL],
           counts[JW_CLASS_LINE_A], counts[JW_CLASS_LINE_F], total, SPOTS);
    if (total != 65536u || counts[JW_CLASS_LINE_A] != 4096u || counts[JW_CLASS_LINE_F] != 4096u) {
        fprintf(stderr, "class_count: total or line classes wrong\n");
        return 1;
    }
    if (counts[JW_CLASS_LEGAL] != COUNT_LEGAL || counts[JW_CLASS_PRIVILEGED] != COUNT_PRIVILEGED ||
        counts[JW_CLASS_ILLEGAL] != COUNT_ILLEGAL) {
        fprintf(stderr, "class_count: pinned counts differ\n");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 2) { fprintf(stderr, "usage\n"); return 2; }
    if (argc == 2) {
        if (strcmp(argv[1], "--flip-class")) { fprintf(stderr, "usage\n"); return 2; }
        jw_classify_flip(spots[0].word);
    }
    return class_mode();
}
