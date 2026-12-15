/* Breadth form table: one row per accepted instruction and addressing-mode form
 * added by the integer breadth work. It is the shared definition checked by the
 * corpus harness (every pair of a slice after the first must equal one corpus
 * row and the reverse), by the hand-vector executable (every vector row must be
 * exercised) and by the documentation checks. It includes no source header, so
 * a decoder change cannot rewrite its own expectations. */
#ifndef JW_TEST_CPU_BREADTH_H
#define JW_TEST_CPU_BREADTH_H
#include <stdint.h>

/* FORM_CORPUS: a pinned corpus pair covers this form. FORM_VECTOR: a hand-derived
 * vector row must execute it. FORM_PENDING: corpus evidence exists but the
 * decoder has not landed; the agreement test, the statement printer and the
 * vector-coverage loop skip pending rows. FORM_PROFILE1: the diagnostic profile
 * also accepts this form (rows of legacy_forms[]). */
enum { FORM_CORPUS = 1, FORM_VECTOR = 2, FORM_PENDING = 4, FORM_PROFILE1 = 8 };

typedef struct {
    const char *name;
    uint16_t mask, value;
    unsigned words;          /* instruction words for the register form; extension words follow the mode */
    const char *evidence;    /* PRM section and corpus family that justify the row */
    unsigned flags;
} breadth_form;

static const breadth_form breadth_forms[] = {
    {"extw Dn", 0xfff8, 0x4880, 1, "PRM EXT; corpus EXT.w", FORM_CORPUS | FORM_VECTOR},
    {"extl Dn", 0xfff8, 0x48c0, 1, "PRM EXT; corpus EXT.l", FORM_CORPUS | FORM_VECTOR},
    {"addxb Dn,Dn", 0xf1f8, 0xd100, 1, "PRM ADDX; corpus ADDX.b", FORM_CORPUS | FORM_PENDING},
    {"addxb -(An),-(An)", 0xf1f8, 0xd108, 1, "PRM ADDX; corpus ADDX.b", FORM_CORPUS | FORM_PENDING},
    {"addxw Dn,Dn", 0xf1f8, 0xd140, 1, "PRM ADDX; corpus ADDX.w", FORM_CORPUS | FORM_PENDING},
    {"addxw -(An),-(An)", 0xf1f8, 0xd148, 1, "PRM ADDX; corpus ADDX.w", FORM_CORPUS | FORM_PENDING},
    {"addxl Dn,Dn", 0xf1f8, 0xd180, 1, "PRM ADDX; corpus ADDX.l", FORM_CORPUS | FORM_PENDING},
    {"addxl -(An),-(An)", 0xf1f8, 0xd188, 1, "PRM ADDX; corpus ADDX.l", FORM_CORPUS | FORM_PENDING},
    {"subxb Dn,Dn", 0xf1f8, 0x9100, 1, "PRM SUBX; corpus SUBX.b", FORM_CORPUS | FORM_PENDING},
    {"subxb -(An),-(An)", 0xf1f8, 0x9108, 1, "PRM SUBX; corpus SUBX.b", FORM_CORPUS | FORM_PENDING},
    {"subxw Dn,Dn", 0xf1f8, 0x9140, 1, "PRM SUBX; corpus SUBX.w", FORM_CORPUS | FORM_PENDING},
    {"subxw -(An),-(An)", 0xf1f8, 0x9148, 1, "PRM SUBX; corpus SUBX.w", FORM_CORPUS | FORM_PENDING},
    {"subxl Dn,Dn", 0xf1f8, 0x9180, 1, "PRM SUBX; corpus SUBX.l", FORM_CORPUS | FORM_PENDING},
    {"subxl -(An),-(An)", 0xf1f8, 0x9188, 1, "PRM SUBX; corpus SUBX.l", FORM_CORPUS | FORM_PENDING},
    {"abcd Dn,Dn", 0xf1f8, 0xc100, 1, "PRM ABCD; corpus ABCD", FORM_CORPUS | FORM_PENDING},
    {"abcd -(An),-(An)", 0xf1f8, 0xc108, 1, "PRM ABCD; corpus ABCD", FORM_CORPUS | FORM_PENDING},
    {"sbcd Dn,Dn", 0xf1f8, 0x8100, 1, "PRM SBCD; corpus SBCD", FORM_CORPUS | FORM_PENDING},
    {"sbcd -(An),-(An)", 0xf1f8, 0x8108, 1, "PRM SBCD; corpus SBCD", FORM_CORPUS | FORM_PENDING},
    {"exg Dn,Dn", 0xf1f8, 0xc140, 1, "PRM EXG; corpus EXG", FORM_CORPUS | FORM_PENDING},
    {"exg An,An", 0xf1f8, 0xc148, 1, "PRM EXG; corpus EXG", FORM_CORPUS | FORM_PENDING},
    {"exg Dn,An", 0xf1f8, 0xc188, 1, "PRM EXG; corpus EXG", FORM_CORPUS | FORM_PENDING},
    {"movepw d16(An),Dn", 0xf1f8, 0x0108, 2, "PRM MOVEP; corpus MOVEP.w", FORM_CORPUS | FORM_PENDING},
    {"movepw Dn,d16(An)", 0xf1f8, 0x0188, 2, "PRM MOVEP; corpus MOVEP.w", FORM_CORPUS | FORM_PENDING},
    {"movepl d16(An),Dn", 0xf1f8, 0x0148, 2, "PRM MOVEP; corpus MOVEP.l", FORM_CORPUS | FORM_PENDING},
    {"movepl Dn,d16(An)", 0xf1f8, 0x01c8, 2, "PRM MOVEP; corpus MOVEP.l", FORM_CORPUS | FORM_PENDING},
    {"link An,#d16", 0xfff8, 0x4e50, 2, "PRM LINK; corpus LINK", FORM_CORPUS | FORM_PENDING},
    {"unlk An", 0xfff8, 0x4e58, 1, "PRM UNLK; corpus UNLINK", FORM_CORPUS | FORM_PENDING},
    {"bsrs", 0xff00, 0x6100, 1, "PRM BSR; corpus BSR", FORM_CORPUS | FORM_PENDING},
    {"bsrw", 0xffff, 0x6100, 2, "PRM BSR; corpus BSR", FORM_CORPUS | FORM_PENDING},
    {"rtr", 0xffff, 0x4e77, 1, "PRM RTR; corpus RTR", FORM_CORPUS | FORM_PENDING},
    {"andib #imm,CCR", 0xffff, 0x023c, 2, "PRM ANDI to CCR; corpus ANDItoCCR", FORM_CORPUS | FORM_PENDING},
    {"orib #imm,CCR", 0xffff, 0x003c, 2, "PRM ORI to CCR; corpus ORItoCCR", FORM_CORPUS | FORM_PENDING},
    {"eorib #imm,CCR", 0xffff, 0x0a3c, 2, "PRM EORI to CCR; corpus EORItoCCR", FORM_CORPUS | FORM_PENDING}
};
#define BREADTH_FORMS ((unsigned)(sizeof(breadth_forms)/sizeof(breadth_forms[0])))

/* Forms the development decoder accepted before the breadth work and that no row
 * of tests/cpu_pairs.h names. Each has a hand vector in tests/test_cpu_pairs.c. */
static const breadth_form baseline_extras[] = {
    {"moveb Dn,Dn", 0xf1f8, 0x1000, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"moveb (An),Dn", 0xf1f8, 0x1010, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"moveb (An)+,Dn", 0xf1f8, 0x1018, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"moveb #imm,Dn", 0xf1ff, 0x103c, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"moveb Dn,(An)", 0xf1f8, 0x1080, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"moveb Dn,(An)+", 0xf1f8, 0x10c0, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"movew (An),Dn", 0xf1f8, 0x3010, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"movew (An)+,Dn", 0xf1f8, 0x3018, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"movew #imm,Dn", 0xf1ff, 0x303c, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"movew Dn,(An)", 0xf1f8, 0x3080, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"movel Dn,(An)+", 0xf1f8, 0x20c0, 1, "PRM MOVE; hand vector", FORM_VECTOR},
    {"subqw #imm,Dn", 0xf1f8, 0x5140, 1, "PRM SUBQ; hand vector", FORM_VECTOR},
    {"andiw #imm,Dn", 0xfff8, 0x0240, 2, "PRM ANDI; hand vector", FORM_VECTOR},
    {"bhis", 0xff00, 0x6200, 1, "PRM Bcc; hand vector", FORM_VECTOR},
    {"beqs", 0xff00, 0x6700, 1, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bges", 0xff00, 0x6c00, 1, "PRM Bcc; hand vector", FORM_VECTOR},
    {"blts", 0xff00, 0x6d00, 1, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bles", 0xff00, 0x6f00, 1, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bhiw", 0xffff, 0x6200, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"blsw", 0xffff, 0x6300, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bccw", 0xffff, 0x6400, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bcsw", 0xffff, 0x6500, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"beqw", 0xffff, 0x6700, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bgew", 0xffff, 0x6c00, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bltw", 0xffff, 0x6d00, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bgtw", 0xffff, 0x6e00, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"blew", 0xffff, 0x6f00, 2, "PRM Bcc; hand vector", FORM_VECTOR},
    {"bnew", 0xffff, 0x6600, 2, "PRM Bcc; hand vector", FORM_VECTOR},
};
#define BASELINE_EXTRAS ((unsigned)(sizeof(baseline_extras)/sizeof(baseline_extras[0])))

/* Every form the diagnostic profile accepts through its original decode chain. */
static const breadth_form legacy_forms[] = {
    {"moveq #imm,Dn", 0xf100, 0x7000, 1, "profile 1 chain; PRM MOVEQ", FORM_PROFILE1},
    {"movel Dn,abs.l", 0xfff8, 0x23c0, 3, "profile 1 chain; PRM MOVE", FORM_PROFILE1},
    {"movel #imm,abs.l", 0xffff, 0x23fc, 5, "profile 1 chain; PRM MOVE", FORM_PROFILE1},
    {"movew #imm,abs.l", 0xffff, 0x33fc, 4, "profile 1 chain; PRM MOVE", FORM_PROFILE1},
    {"movel abs.l,Dn", 0xf1ff, 0x2039, 3, "profile 1 chain; PRM MOVE", FORM_PROFILE1},
    {"movew abs.l,Dn", 0xf1ff, 0x3039, 3, "profile 1 chain; PRM MOVE", FORM_PROFILE1},
    {"addqw #imm,Dn", 0xf1f8, 0x5040, 1, "profile 1 chain; PRM ADDQ", FORM_PROFILE1},
    {"addql #imm,Dn", 0xf1f8, 0x5080, 1, "profile 1 chain; PRM ADDQ", FORM_PROFILE1},
    {"cmpiw #imm,Dn", 0xfff8, 0x0c40, 2, "profile 1 chain; PRM CMPI", FORM_PROFILE1},
    {"cmpil #imm,Dn", 0xfff8, 0x0c80, 3, "profile 1 chain; PRM CMPI", FORM_PROFILE1},
    {"bra", 0xff00, 0x6000, 1, "profile 1 chain; PRM BRA (short, and word with a zero low byte)", FORM_PROFILE1},
    {"bne", 0xff00, 0x6600, 1, "profile 1 chain; PRM Bcc (short, and word with a zero low byte)", FORM_PROFILE1},
    {"rte", 0xffff, 0x4e73, 1, "profile 1 chain; PRM RTE", FORM_PROFILE1},
    {"stop #imm", 0xffff, 0x4e72, 2, "profile 1 chain; PRM STOP", FORM_PROFILE1},
    {"nop", 0xffff, 0x4e71, 1, "profile 1 chain; PRM NOP", FORM_PROFILE1}
};
#define LEGACY_FORMS ((unsigned)(sizeof(legacy_forms)/sizeof(legacy_forms[0])))

static inline int breadth_matches(const breadth_form *form, uint32_t opcode)
{ return (opcode & form->mask) == form->value; }

#endif
