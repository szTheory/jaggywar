/* Instruction-word legality of the plain MC68000, written from the instruction
 * pages of "M68000 Family Programmer's Reference Manual (Includes CPU32
 * Instructions)", document M68000PRM, Motorola Inc., 1992 (NXP): section 4
 * (one page per instruction, with its fixed bits and its valid effective-address
 * modes), section 6 (supervisor instructions) and Table 8-2 (page 8-4, the
 * meaning of bits 15-12). Encodings the manual marks for the MC68010 and later
 * or the MC68020 and later are not instructions of this processor. Only facts
 * and bit patterns are recorded here, in this project's own words and structure;
 * no manual text is copied. The word space is walked by the four-bit line
 * number, then by the fields of that line. */
#include "legality.h"

/* Effective-address validity sets over the twelve encodings of the manual: one
 * bit for each of Dn, An, (An), (An)+, -(An), (d16,An), (d8,An,Xn), then
 * absolute short, absolute long, (d16,PC), (d8,PC,Xn) and the immediate. */
enum {
    EA_DN = 1u << 0, EA_AN = 1u << 1, EA_IND = 1u << 2, EA_POST = 1u << 3, EA_PRE = 1u << 4,
    EA_D16 = 1u << 5, EA_IDX = 1u << 6, EA_ABSW = 1u << 8, EA_ABSL = 1u << 9,
    EA_PCD = 1u << 10, EA_PCI = 1u << 11, EA_IMM = 1u << 12
};
#define EA_ALL (EA_DN|EA_AN|EA_IND|EA_POST|EA_PRE|EA_D16|EA_IDX|EA_ABSW|EA_ABSL|EA_PCD|EA_PCI|EA_IMM)
#define EA_DATA (EA_ALL & ~EA_AN)
#define EA_MEMORY (EA_DATA & ~EA_DN)
#define EA_CONTROL (EA_IND|EA_D16|EA_IDX|EA_ABSW|EA_ABSL|EA_PCD|EA_PCI)
#define EA_ALTERABLE (EA_DN|EA_AN|EA_IND|EA_POST|EA_PRE|EA_D16|EA_IDX|EA_ABSW|EA_ABSL)
#define EA_DATA_ALTERABLE (EA_ALTERABLE & ~EA_AN)
#define EA_MEMORY_ALTERABLE (EA_DATA_ALTERABLE & ~EA_DN)
#define EA_MOVEM_TO_MEMORY (EA_IND|EA_PRE|EA_D16|EA_IDX|EA_ABSW|EA_ABSL)
#define EA_MOVEM_FROM_MEMORY (EA_CONTROL|EA_POST)

/* Whether the six-bit mode and register field names an encoding in `set`. */
static int ea_in(unsigned field, unsigned set)
{
    const unsigned mode = (field >> 3) & 7u, reg = field & 7u;
    if (mode == 7u) return reg <= 4u && (set & (1u << (8u + reg)));
    return (set & (1u << mode)) != 0;
}


/* The privileged instructions of the MC68000 (programmer's reference manual,
 * supervisor instructions): ORI, ANDI and EORI to SR, MOVE to SR over the data
 * addressing modes, MOVE USP in both directions, RESET, STOP and RTE. MOVE from
 * SR is not privileged on this processor. */
int jw_word_privileged(uint16_t word)
{
    if (word == 0x007c || word == 0x027c || word == 0x0a7c) return 1;
    if ((word & 0xffc0) == 0x46c0) {
        /* Data addressing modes: no address register direct; mode 7 stops at
         * the immediate form (register field 4). */
        const unsigned mode = (word >> 3) & 7u, reg = word & 7u;
        return mode != 1 && (mode != 7 || reg <= 4);
    }
    if ((word & 0xfff0) == 0x4e60) return 1;
    return word == 0x4e70 || word == 0x4e72 || word == 0x4e73;
}

/* Line-A words (top four bits 1010) and line-F words (1111) are the manual's
 * emulator and coprocessor-reserved opcode lines: they raise their own vectors. */
int jw_word_line_a(uint16_t word) { return (word & 0xf000) == 0xa000; }
int jw_word_line_f(uint16_t word) { return (word & 0xf000) == 0xf000; }

/* Line 0: immediate arithmetic and logic, static and dynamic bit operations and
 * MOVEP. */
static int legal_line0(unsigned w)
{
    const unsigned size = (w >> 6) & 3u, field = w & 63u, mode = (w >> 3) & 7u;
    if (w & 0x100u) {
        if (mode == 1u) return 1;                       /* MOVEP */
        return ea_in(field, size == 0 ? EA_DATA : EA_DATA_ALTERABLE);
    }
    switch ((w >> 9) & 7u) {
    case 4: return ea_in(field, size == 0 ? (EA_DATA & ~EA_IMM) : EA_DATA_ALTERABLE);
    case 7: return 0;                                   /* MOVES: MC68010 and later */
    case 0: case 1: case 5:                             /* ORI, ANDI, EORI */
        if (w == 0x003cu || w == 0x023cu || w == 0x0a3cu) return 1;   /* to CCR */
        if (w == 0x007cu || w == 0x027cu || w == 0x0a7cu) return 1;    /* to SR */
        /* fall through */
    default:                                            /* SUBI, ADDI, CMPI */
        return size != 3u && ea_in(field, EA_DATA_ALTERABLE);
    }
}

/* Lines 1 to 3: MOVE and MOVEA. The line number gives the size: 1 byte, 3 word,
 * 2 long. */
static int legal_move(unsigned w)
{
    const unsigned line = w >> 12, source = w & 63u, destination = ((w >> 3) & 0x38u) | ((w >> 9) & 7u);
    if (destination >> 3 == 1u) return line != 1u && ea_in(source, EA_ALL);
    if (!ea_in(destination, EA_DATA_ALTERABLE)) return 0;
    return ea_in(source, line == 1u ? EA_DATA : EA_ALL);
}

/* Line 4: miscellaneous. */
static int legal_line4(unsigned w)
{
    const unsigned field = w & 63u, mode = (w >> 3) & 7u, size = (w >> 6) & 3u;
    if (w & 0x100u) {
        const unsigned opmode = (w >> 6) & 7u;
        return opmode == 7u ? ea_in(field, EA_CONTROL) : opmode == 6u && ea_in(field, EA_DATA);
    }
    switch ((w >> 9) & 7u) {
    case 0: case 2: case 3:                             /* NEGX, NEG, NOT and the moves */
        if (size == 3u) return (w >> 9 & 7u) == 0 ? ea_in(field, EA_DATA_ALTERABLE) : ea_in(field, EA_DATA);
        return ea_in(field, EA_DATA_ALTERABLE);
    case 1: return size != 3u && ea_in(field, EA_DATA_ALTERABLE);   /* CLR; the move from CCR is later */
    case 4:
        if (size == 0) return ea_in(field, EA_DATA_ALTERABLE);      /* NBCD */
        if (size == 1u) return mode == 0 || (mode != 1u && ea_in(field, EA_CONTROL));   /* SWAP, PEA */
        return mode == 0 || ea_in(field, EA_MOVEM_TO_MEMORY);       /* EXT, MOVEM */
    case 5: return ea_in(field, EA_DATA_ALTERABLE);                 /* TST, TAS */
    case 6: return size >= 2u && ea_in(field, EA_MOVEM_FROM_MEMORY);
    default:
        if (w < 0x4e40u) return 0;
        if (w < 0x4e50u) return 1;                                  /* TRAP */
        if (w < 0x4e60u) return 1;                                  /* LINK, UNLK */
        if (w < 0x4e70u) return 1;                                  /* MOVE USP */
        if (w < 0x4e80u) return w != 0x4e74u && w < 0x4e78u;
        return ea_in(field, EA_CONTROL);                            /* JSR, JMP */
    }
}

/* Lines 8, 9, B, C and D: the two-operand groups with their extended forms. */
static int legal_arith(unsigned w)
{
    const unsigned line = w >> 12, opmode = (w >> 6) & 7u, field = w & 63u, mode = (w >> 3) & 7u;
    const int add_sub = line == 9u || line == 13u;
    if (line == 11u) {
        if (opmode == 3u || opmode == 7u) return ea_in(field, EA_ALL);              /* CMPA */
        if (opmode < 3u) return ea_in(field, opmode == 0 ? EA_DATA : EA_ALL);        /* CMP */
        return mode == 1u || ea_in(field, EA_DATA_ALTERABLE);                       /* CMPM, EOR */
    }
    if (opmode == 3u || opmode == 7u)
        return ea_in(field, add_sub ? EA_ALL : EA_DATA);        /* SUBA, ADDA, DIVU, DIVS, MULU, MULS */
    if (opmode < 3u) return ea_in(field, add_sub && opmode != 0 ? EA_ALL : EA_DATA);
    if (mode < 2u) {
        if (add_sub) return 1;                                  /* SUBX, ADDX */
        if (line == 8u) return opmode == 4u;                    /* SBCD; PACK and UNPK are later */
        return opmode == 4u || (opmode == 5u && mode == 0) || (opmode == 5u && mode == 1u) ||
               (opmode == 6u && mode == 1u);                    /* ABCD, EXG */
    }
    return ea_in(field, EA_MEMORY_ALTERABLE);
}

/* Line E: shifts and rotates; the size field 11 is the memory form. */
static int legal_shift(unsigned w)
{
    return ((w >> 6) & 3u) != 3u || (!(w & 0x800u) && ea_in(w & 63u, EA_MEMORY_ALTERABLE));
}

/* Line 5: ADDQ, SUBQ, Scc and DBcc. */
static int legal_line5(unsigned w)
{
    const unsigned size = (w >> 6) & 3u, field = w & 63u;
    if (size == 3u) return ((w >> 3) & 7u) == 1u || ea_in(field, EA_DATA_ALTERABLE);
    return ea_in(field, size == 0 ? EA_DATA_ALTERABLE : EA_ALTERABLE);
}

int jw_word_illegal(uint16_t word)
{
    unsigned legal;
    if (jw_word_line_a(word) || jw_word_line_f(word) || jw_word_privileged(word)) return 0;
    switch (word >> 12) {
    case 0: legal = (unsigned)legal_line0(word); break;
    case 1: case 2: case 3: legal = (unsigned)legal_move(word); break;
    case 4: legal = (unsigned)legal_line4(word); break;
    case 5: legal = (unsigned)legal_line5(word); break;
    case 6: legal = 1; break;                                   /* Bcc, BRA, BSR */
    case 7: legal = (word & 0x100u) == 0; break;                /* MOVEQ */
    case 14: legal = (unsigned)legal_shift(word); break;
    default: legal = (unsigned)legal_arith(word); break;
    }
    return !legal;
}
