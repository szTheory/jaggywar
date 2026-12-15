#ifndef JW_LEGALITY_H
#define JW_LEGALITY_H
#include <stdint.h>

/* Whether the MC68000 treats an instruction word as privileged: executed in
 * user mode it raises the privilege violation exception. Written from the
 * manual's instruction pages and shared with no test table. */
int jw_word_privileged(uint16_t word);
#endif
