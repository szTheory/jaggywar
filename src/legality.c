#include "legality.h"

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

/* First cut: only the three words the manual names as always illegal. */
int jw_word_illegal(uint16_t word)
{
    return word == 0x4afa || word == 0x4afb || word == 0x4afc;
}
