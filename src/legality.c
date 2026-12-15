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
