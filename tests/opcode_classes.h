/* Classification of all 65,536 sixteen-bit opcode words of the plain MC68000.
 * Test-only: this table is never linked into a library target and shares no
 * code with the decoder. See tests/opcode_classes.c for its source and rights
 * record. */
#ifndef JW_TEST_OPCODE_CLASSES_H
#define JW_TEST_OPCODE_CLASSES_H
#include <stdint.h>

/* The five classes of the manual. A sixth label, unimplemented, is not a class
 * of this table: a test derives it as legal or privileged words the decoder
 * does not accept. */
typedef enum {
    JW_CLASS_LEGAL,
    JW_CLASS_PRIVILEGED,
    JW_CLASS_ILLEGAL,
    JW_CLASS_LINE_A,
    JW_CLASS_LINE_F,
    JW_CLASS_COUNT
} jw_opcode_class;

jw_opcode_class jw_classify_opcode(uint16_t word);
const char *jw_class_name(jw_opcode_class value);
/* Manual instruction name of the matching rule, or "illegal", "line-A" or
 * "line-F" for words no rule accepts. */
const char *jw_classify_mnemonic(uint16_t word);
/* Control hook: swaps the class of exactly one word between legal (or
 * privileged) and illegal. Pass 0 with 0 to clear. Used only by controls. */
void jw_classify_flip(uint16_t word);
void jw_classify_unflip(void);

#endif
