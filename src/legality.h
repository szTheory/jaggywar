#ifndef JW_LEGALITY_H
#define JW_LEGALITY_H
#include <stdint.h>

/* Whether the MC68000 treats an instruction word as privileged: executed in
 * user mode it raises the privilege violation exception. Written from the
 * manual's instruction pages and shared with no test table. */
int jw_word_privileged(uint16_t word);
/* Line-A and line-F words raise vectors 10 and 11. */
int jw_word_line_a(uint16_t word);
int jw_word_line_f(uint16_t word);
/* Whether the word is no instruction of the plain MC68000 (and is neither a
 * line-A or line-F word): it raises the Illegal Instruction exception. */
int jw_word_illegal(uint16_t word);
#endif
