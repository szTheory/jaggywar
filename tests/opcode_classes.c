/* Independent classification of every 16-bit opcode word of the plain MC68000.
 *
 * Source (primary): "M68000 Family Programmer's Reference Manual (Includes CPU32
 * Instructions)", document M68000PRM, Motorola Inc., 1992, as published by NXP at
 * https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf (646 pages).
 * SHA-256 of the PDF read for this table:
 *   06e4864b78da0e815054cead9326b7ec9914661f240fd39a455f2061ff47c4e8
 * Page labels are the manual's own. Sections used:
 *   Table 8-2 (page 8-4) and the section 8 format diagrams (8-5 onward): the
 *     meaning of bits 15-12 and the fixed bits of every instruction word;
 *   section 4, one instruction page group each, for the fixed bits, the valid
 *     effective-address modes and their processor footnotes:
 *       ABCD 4-3, ADD 4-4, ADDA 4-7, ADDI 4-9, ADDQ 4-11, ADDX 4-13, AND 4-15,
 *       ANDI 4-18, ANDI to CCR 4-20, ASL/ASR 4-22, Bcc 4-25, BCHG 4-28,
 *       BCLR 4-31, BKPT 4-53 (MC68010 and later), BSET 4-57, BSR 4-59,
 *       BTST 4-62, CHK 4-69, CLR 4-73, CMP 4-75, CMPA 4-77, CMPI 4-79,
 *       CMPM 4-81, DBcc 4-90, DIVS 4-93, DIVU 4-97, EOR 4-100, EORI 4-102,
 *       EORI to CCR 4-104, EXG 4-105, EXT 4-106, ILLEGAL 4-107, JMP 4-108,
 *       JSR 4-109, LEA 4-110, LINK 4-111, LSL/LSR 4-114, MOVE 4-116,
 *       MOVEA 4-119, MOVE from CCR 4-122 (MC68010 and later), MOVE to CCR
 *       4-123, MOVE from SR 4-125 (the MC68000 and MC68008 page), MOVEM 4-129,
 *       MOVEP 4-131, MOVEQ 4-134, MULS 4-136, MULU 4-139, NBCD 4-142,
 *       NEG 4-143, NEGX 4-145, NOP 4-147, NOT 4-148, OR 4-150, ORI 4-153,
 *       PACK 4-157 (MC68020 and later), PEA 4-159, ROL/ROR 4-161,
 *       ROXL/ROXR 4-164, RTD 4-166 (MC68010 and later), RTR 4-168, RTS 4-169,
 *       SBCD 4-171, Scc 4-172, SUB 4-174, SUBA 4-177, SUBI 4-179, SUBQ 4-181,
 *       SUBX 4-184, SWAP 4-185, TAS 4-186, TRAP 4-188, TRAPcc 4-189
 *       (MC68020 and later), TRAPV 4-191, TST 4-192, UNLK 4-194, UNPK 4-196;
 *   section 6 (supervisor instructions): ANDI to SR 6-2, EORI to SR 6-10,
 *     MOVE to SR 6-19, MOVE USP 6-21, MOVEC 6-22 (MC68010 and later),
 *     MOVES 6-24 (MC68010 and later), ORI to SR 6-27, RESET 6-83, RTE 6-84,
 *     STOP 6-85;
 *   the exception vector table entries for vectors 10 and 11 (unassigned A-line
 *     and F-line words).
 *
 * Processor scope: the plain MC68000. Encodings the manual marks for MC68010
 * and later (MOVE from CCR, MOVEC, MOVES, RTD, BKPT), for MC68020 and later
 * (the long multiply and divide at 0x4c00 and 0x4c40, the bit-field group,
 * PACK and UNPK, CHK.L, EXTB, TRAPcc, CAS, CAS2, CMP2, CHK2, CALLM, RTM,
 * LINK.L, address-register direct on byte operations, PC-relative destinations)
 * are illegal here, because the table covers what a plain MC68000 accepts.
 *
 * Choice stated: MOVE from SR is not privileged on the plain MC68000 (page
 * 4-125). The supervisor page for it, 6-17, is headed for MC68EC000, MC68010
 * and later, where it is privileged. The MC68000 reading is used. The
 * alternative would move the 53 MOVE-from-SR words from legal to privileged.
 *
 * Rights: the manual is read as a primary reference and cited by section and
 * page. Bit patterns and effective-address validity are facts. The rows below
 * are written in this project's own words. No text from the manual and no
 * table or code from any emulator was copied or consulted. A differential
 * against a second emulator was not run; if one is ever run it stays outside
 * this tree, offline and development-only. The PDF and its extracted text are
 * not vendored.
 *
 * Method: ordered rows of fixed bits plus effective-address predicates built
 * from the manual's categories (data, memory, control, alterable) over the
 * twelve mode and register encodings; mode 7 registers 5 to 7 are never valid.
 * The first matching row wins and an unmatched word is illegal. */
#include "opcode_classes.h"
#include <stdint.h>

/* The twelve effective-address encodings, one bit each. */
enum {
    E_DN = 1 << 0, E_AN = 1 << 1, E_IND = 1 << 2, E_POST = 1 << 3, E_PRE = 1 << 4,
    E_D16 = 1 << 5, E_D8 = 1 << 6, E_ABSW = 1 << 7, E_ABSL = 1 << 8,
    E_PCD = 1 << 9, E_PCX = 1 << 10, E_IMM = 1 << 11,
    E_ALL = (1 << 12) - 1,
    /* Manual categories, in the manual's words: data excludes address-register
     * direct; memory excludes both register-direct modes; control is the
     * modes that name a memory location without changing a register; alterable
     * excludes PC-relative and immediate. */
    E_DATA = E_ALL & ~E_AN,
    E_MEMORY = E_ALL & ~(E_DN | E_AN),
    E_CONTROL = E_IND | E_D16 | E_D8 | E_ABSW | E_ABSL | E_PCD | E_PCX,
    E_ALTER = E_DN | E_AN | E_IND | E_POST | E_PRE | E_D16 | E_D8 | E_ABSW | E_ABSL,
    E_DATA_ALT = E_DATA & E_ALTER,
    E_MEM_ALT = E_MEMORY & E_ALTER,
    /* MOVEM register to memory: control alterable plus predecrement. */
    E_MOVEM_OUT = (E_CONTROL & E_ALTER) | E_PRE,
    /* MOVEM memory to register: control plus postincrement. */
    E_MOVEM_IN = E_CONTROL | E_POST,
    E_NO_AN_ALL = E_ALL & ~E_AN
};

typedef struct {
    uint16_t mask, value;
    uint16_t source;        /* allowed encodings of the low six bits, 0 = unchecked */
    uint16_t destination;   /* allowed encodings of bits 11-6 as register, mode; 0 = unchecked */
    uint8_t cls;
    const char *name;
} rule;

#define L JW_CLASS_LEGAL
#define P JW_CLASS_PRIVILEGED
#define X JW_CLASS_ILLEGAL
/* Three sizes (byte, word, long) of a row whose size field is bits 7-6. */
#define SIZED(base, ea, c, nm) \
    {0xffc0, (base), (ea), 0, (c), (nm)}, \
    {0xffc0, (base) + 0x40, (ea), 0, (c), (nm)}, \
    {0xffc0, (base) + 0x80, (ea), 0, (c), (nm)}
/* The same for the register-field forms of groups 5, 8, 9, 11, 12 and 13, whose
 * size or operation-mode field is bits 8-6 and whose register is bits 11-9. */
#define OPMODES3(base, ea, c, nm) \
    {0xf1c0, (base), (ea), 0, (c), (nm)}, \
    {0xf1c0, (base) + 0x40, (ea), 0, (c), (nm)}, \
    {0xf1c0, (base) + 0x80, (ea), 0, (c), (nm)}

static const rule rules[] = {
    /* Group 0: immediates, bit operations, MOVEP. Immediates to CCR and SR
     * first; their size field and the immediate encoding are not data alterable
     * for the ordinary immediate rows below. */
    {0xffff, 0x003c, 0, 0, L, "ORI to CCR"},   {0xffff, 0x007c, 0, 0, P, "ORI to SR"},
    {0xffff, 0x023c, 0, 0, L, "ANDI to CCR"},  {0xffff, 0x027c, 0, 0, P, "ANDI to SR"},
    {0xffff, 0x0a3c, 0, 0, L, "EORI to CCR"},  {0xffff, 0x0a7c, 0, 0, P, "EORI to SR"},
    SIZED(0x0000, E_DATA_ALT, L, "ORI"),
    SIZED(0x0200, E_DATA_ALT, L, "ANDI"),
    SIZED(0x0400, E_DATA_ALT, L, "SUBI"),
    SIZED(0x0600, E_DATA_ALT, L, "ADDI"),
    SIZED(0x0a00, E_DATA_ALT, L, "EORI"),
    SIZED(0x0c00, E_DATA_ALT, L, "CMPI"),
    /* MOVEP: bit 8 set with mode 001. */
    {0xf138, 0x0108, 0, 0, L, "MOVEP"},
    /* Bit operations with the number in a register (bit 8 set). */
    {0xf1c0, 0x0100, E_DATA, 0, L, "BTST"},
    {0xf1c0, 0x0140, E_DATA_ALT, 0, L, "BCHG"},
    {0xf1c0, 0x0180, E_DATA_ALT, 0, L, "BCLR"},
    {0xf1c0, 0x01c0, E_DATA_ALT, 0, L, "BSET"},
    /* Bit operations with an immediate number: the test form does not take an
     * immediate operand. */
    {0xffc0, 0x0800, E_DATA & ~E_IMM, 0, L, "BTST"},
    {0xffc0, 0x0840, E_DATA_ALT, 0, L, "BCHG"},
    {0xffc0, 0x0880, E_DATA_ALT, 0, L, "BCLR"},
    {0xffc0, 0x08c0, E_DATA_ALT, 0, L, "BSET"},
    /* Groups 1, 2 and 3: MOVE and MOVEA. A byte move has no address-register
     * operand; the destination of MOVE is data alterable. */
    {0xf1c0, 0x3040, E_ALL, 0, L, "MOVEA"},
    {0xf1c0, 0x2040, E_ALL, 0, L, "MOVEA"},
    {0xf000, 0x1000, E_NO_AN_ALL, E_DATA_ALT, L, "MOVE"},
    {0xf000, 0x3000, E_ALL, E_DATA_ALT, L, "MOVE"},
    {0xf000, 0x2000, E_ALL, E_DATA_ALT, L, "MOVE"},
    /* Group 4. Single words first. */
    {0xffff, 0x4afc, 0, 0, X, "ILLEGAL"},
    {0xfff0, 0x4e40, 0, 0, L, "TRAP"},
    {0xfff8, 0x4e50, 0, 0, L, "LINK"},
    {0xfff8, 0x4e58, 0, 0, L, "UNLK"},
    {0xfff0, 0x4e60, 0, 0, P, "MOVE USP"},
    {0xffff, 0x4e70, 0, 0, P, "RESET"},
    {0xffff, 0x4e71, 0, 0, L, "NOP"},
    {0xffff, 0x4e72, 0, 0, P, "STOP"},
    {0xffff, 0x4e73, 0, 0, P, "RTE"},
    {0xffff, 0x4e75, 0, 0, L, "RTS"},
    {0xffff, 0x4e76, 0, 0, L, "TRAPV"},
    {0xffff, 0x4e77, 0, 0, L, "RTR"},
    SIZED(0x4000, E_DATA_ALT, L, "NEGX"),
    {0xffc0, 0x40c0, E_DATA_ALT, 0, L, "MOVE from SR"},
    SIZED(0x4200, E_DATA_ALT, L, "CLR"),
    SIZED(0x4400, E_DATA_ALT, L, "NEG"),
    {0xffc0, 0x44c0, E_DATA, 0, L, "MOVE to CCR"},
    SIZED(0x4600, E_DATA_ALT, L, "NOT"),
    {0xffc0, 0x46c0, E_DATA, 0, P, "MOVE to SR"},
    {0xffc0, 0x4800, E_DATA_ALT, 0, L, "NBCD"},
    {0xfff8, 0x4840, 0, 0, L, "SWAP"},
    {0xffc0, 0x4840, E_CONTROL, 0, L, "PEA"},
    {0xfff8, 0x4880, 0, 0, L, "EXT"},
    {0xfff8, 0x48c0, 0, 0, L, "EXT"},
    {0xffc0, 0x4880, E_MOVEM_OUT, 0, L, "MOVEM"},
    {0xffc0, 0x48c0, E_MOVEM_OUT, 0, L, "MOVEM"},
    SIZED(0x4a00, E_DATA_ALT, L, "TST"),
    {0xffc0, 0x4ac0, E_DATA_ALT, 0, L, "TAS"},
    {0xffc0, 0x4c80, E_MOVEM_IN, 0, L, "MOVEM"},
    {0xffc0, 0x4cc0, E_MOVEM_IN, 0, L, "MOVEM"},
    {0xffc0, 0x4e80, E_CONTROL, 0, L, "JSR"},
    {0xffc0, 0x4ec0, E_CONTROL, 0, L, "JMP"},
    {0xf1c0, 0x4180, E_DATA, 0, L, "CHK"},
    {0xf1c0, 0x41c0, E_CONTROL, 0, L, "LEA"},
    /* Group 5. */
    {0xf0f8, 0x50c8, 0, 0, L, "DBcc"},
    {0xf0c0, 0x50c0, E_DATA_ALT, 0, L, "Scc"},
    {0xf1c0, 0x5000, E_ALTER & ~E_AN, 0, L, "ADDQ"},
    {0xf1c0, 0x5040, E_ALTER, 0, L, "ADDQ"},
    {0xf1c0, 0x5080, E_ALTER, 0, L, "ADDQ"},
    {0xf1c0, 0x5100, E_ALTER & ~E_AN, 0, L, "SUBQ"},
    {0xf1c0, 0x5140, E_ALTER, 0, L, "SUBQ"},
    {0xf1c0, 0x5180, E_ALTER, 0, L, "SUBQ"},
    /* Groups 6 and 7. */
    {0xf000, 0x6000, 0, 0, L, "BRANCH"},
    {0xf100, 0x7000, 0, 0, L, "MOVEQ"},
    /* Group 8. */
    {0xf1f0, 0x8100, 0, 0, L, "SBCD"},
    {0xf1c0, 0x80c0, E_DATA, 0, L, "DIVU"},
    {0xf1c0, 0x81c0, E_DATA, 0, L, "DIVS"},
    OPMODES3(0x8000, E_DATA, L, "OR"),
    OPMODES3(0x8100, E_MEM_ALT, L, "OR"),
    /* Group 9. */
    {0xf1f0, 0x9100, 0, 0, L, "SUBX"},
    {0xf1f0, 0x9140, 0, 0, L, "SUBX"},
    {0xf1f0, 0x9180, 0, 0, L, "SUBX"},
    {0xf1c0, 0x90c0, E_ALL, 0, L, "SUBA"},
    {0xf1c0, 0x91c0, E_ALL, 0, L, "SUBA"},
    {0xf1c0, 0x9000, E_ALL & ~E_AN, 0, L, "SUB"},
    {0xf1c0, 0x9040, E_ALL, 0, L, "SUB"},
    {0xf1c0, 0x9080, E_ALL, 0, L, "SUB"},
    OPMODES3(0x9100, E_MEM_ALT, L, "SUB"),
    /* Group 11 (0xb). */
    {0xf1f8, 0xb108, 0, 0, L, "CMPM"},
    {0xf1f8, 0xb148, 0, 0, L, "CMPM"},
    {0xf1f8, 0xb188, 0, 0, L, "CMPM"},
    {0xf1c0, 0xb0c0, E_ALL, 0, L, "CMPA"},
    {0xf1c0, 0xb1c0, E_ALL, 0, L, "CMPA"},
    {0xf1c0, 0xb000, E_ALL & ~E_AN, 0, L, "CMP"},
    {0xf1c0, 0xb040, E_ALL, 0, L, "CMP"},
    {0xf1c0, 0xb080, E_ALL, 0, L, "CMP"},
    OPMODES3(0xb100, E_DATA_ALT, L, "EOR"),
    /* Group 12 (0xc). */
    {0xf1f0, 0xc100, 0, 0, L, "ABCD"},
    {0xf1f8, 0xc140, 0, 0, L, "EXG"},
    {0xf1f8, 0xc148, 0, 0, L, "EXG"},
    {0xf1f8, 0xc188, 0, 0, L, "EXG"},
    {0xf1c0, 0xc0c0, E_DATA, 0, L, "MULU"},
    {0xf1c0, 0xc1c0, E_DATA, 0, L, "MULS"},
    OPMODES3(0xc000, E_DATA, L, "AND"),
    OPMODES3(0xc100, E_MEM_ALT, L, "AND"),
    /* Group 13 (0xd). */
    {0xf1f0, 0xd100, 0, 0, L, "ADDX"},
    {0xf1f0, 0xd140, 0, 0, L, "ADDX"},
    {0xf1f0, 0xd180, 0, 0, L, "ADDX"},
    {0xf1c0, 0xd0c0, E_ALL, 0, L, "ADDA"},
    {0xf1c0, 0xd1c0, E_ALL, 0, L, "ADDA"},
    {0xf1c0, 0xd000, E_ALL & ~E_AN, 0, L, "ADD"},
    {0xf1c0, 0xd040, E_ALL, 0, L, "ADD"},
    {0xf1c0, 0xd080, E_ALL, 0, L, "ADD"},
    OPMODES3(0xd100, E_MEM_ALT, L, "ADD"),
    /* Group 14 (0xe): register shifts and rotates for sizes byte, word, long;
     * the memory forms are word-sized with bit 11 clear. */
    {0xf0c0, 0xe000, 0, 0, L, "SHIFT_REG"},
    {0xf0c0, 0xe040, 0, 0, L, "SHIFT_REG"},
    {0xf0c0, 0xe080, 0, 0, L, "SHIFT_REG"},
    {0xf8c0, 0xe0c0, E_MEM_ALT, 0, L, "SHIFT_MEM"},
};
#undef L
#undef P
#undef X
#define RULES ((unsigned)(sizeof(rules)/sizeof(rules[0])))

/* Encoding index of the six low bits as a mode and register, or -1 when the
 * combination is not an effective address on the MC68000. */
static int ea_index(unsigned bits)
{
    unsigned mode = (bits >> 3) & 7, reg = bits & 7;
    if (mode < 7) return (int)mode;
    return reg < 5 ? (int)(7 + reg) : -1;
}

static int rule_matches(const rule *r, uint16_t word)
{
    int index;
    if ((word & r->mask) != r->value) return 0;
    if (r->source) {
        index = ea_index(word & 63u);
        if (index < 0 || !(r->source & (1u << index))) return 0;
    }
    if (r->destination) {
        /* The destination of MOVE has its register in bits 11-9 and its mode in
         * bits 8-6, the reverse of the source field. */
        index = ea_index((((word >> 6) & 7u) << 3) | ((word >> 9) & 7u));
        if (index < 0 || !(r->destination & (1u << index))) return 0;
    }
    return 1;
}

static int flip_active;
static uint16_t flip_word;
void jw_classify_flip(uint16_t word) { flip_active = 1; flip_word = word; }
void jw_classify_unflip(void) { flip_active = 0; }

static const rule *find_rule(uint16_t word)
{
    unsigned i;
    for (i = 0; i < RULES; ++i)
        if (rule_matches(&rules[i], word)) return &rules[i];
    return 0;
}

jw_opcode_class jw_classify_opcode(uint16_t word)
{
    jw_opcode_class result;
    const rule *r;
    if ((word & 0xf000) == 0xa000) return JW_CLASS_LINE_A;
    if ((word & 0xf000) == 0xf000) return JW_CLASS_LINE_F;
    r = find_rule(word);
    result = r ? (jw_opcode_class)r->cls : JW_CLASS_ILLEGAL;
    if (flip_active && word == flip_word)
        result = result == JW_CLASS_ILLEGAL ? JW_CLASS_LEGAL : JW_CLASS_ILLEGAL;
    return result;
}

const char *jw_class_name(jw_opcode_class value)
{
    switch (value) {
    case JW_CLASS_LEGAL: return "legal";
    case JW_CLASS_PRIVILEGED: return "privileged";
    case JW_CLASS_ILLEGAL: return "illegal";
    case JW_CLASS_LINE_A: return "line-A";
    case JW_CLASS_LINE_F: return "line-F";
    default: return "?";
    }
}

static const char *const shift_names[2][4] = {
    {"ASR", "LSR", "ROXR", "ROR"}, {"ASL", "LSL", "ROXL", "ROL"}
};

const char *jw_classify_mnemonic(uint16_t word)
{
    const rule *r;
    if ((word & 0xf000) == 0xa000) return "line-A";
    if ((word & 0xf000) == 0xf000) return "line-F";
    r = find_rule(word);
    if (!r) return "illegal";
    if (!r->name[0]) return "illegal";
    if (r->name[0] == 'S' && r->name[1] == 'H') {
        /* Register forms carry the operation in bits 4-3, memory forms in 10-9. */
        unsigned type = r->name[6] == 'R' ? (word >> 3) & 3u : (word >> 9) & 3u;
        return shift_names[(word >> 8) & 1u][type];
    }
    if (r->name[0] == 'B' && r->name[1] == 'R') {
        unsigned condition = (word >> 8) & 15u;
        return condition == 0 ? "BRA" : condition == 1 ? "BSR" : "Bcc";
    }
    return r->name;
}
