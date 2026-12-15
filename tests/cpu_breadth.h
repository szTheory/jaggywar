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
 * vector-coverage loop skip pending rows. */
enum { FORM_CORPUS = 1, FORM_VECTOR = 2, FORM_PENDING = 4 };

typedef struct {
    const char *name;
    uint16_t mask, value;
    unsigned words;          /* instruction words for the register form; extension words follow the mode */
    const char *evidence;    /* PRM section and corpus family that justify the row */
    unsigned flags;
} breadth_form;

static const breadth_form breadth_forms[] = {
    {"extw Dn", 0xfff8, 0x4880, 1, "PRM EXT; corpus EXT.w", FORM_CORPUS | FORM_VECTOR},
    {"extl Dn", 0xfff8, 0x48c0, 1, "PRM EXT; corpus EXT.l", FORM_CORPUS | FORM_VECTOR}
};
#define BREADTH_FORMS ((unsigned)(sizeof(breadth_forms)/sizeof(breadth_forms[0])))

static inline int breadth_matches(const breadth_form *form, uint32_t opcode)
{ return (opcode & form->mask) == form->value; }

#endif
