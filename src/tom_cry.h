#ifndef JW_TOM_CRY_H
#define JW_TOM_CRY_H

#include "machine_internal.h"

#define JW_CRY_WIDTH 352u
#define JW_CRY_HEIGHT 240u

uint32_t jw_cry_rgb(uint16_t word);

/* Render one active scanline. On a bad object, report its address without
 * committing pixels, bitmap progress, or an object interrupt for this line. */
int jw_cry_scanline(jw_machine *machine, uint32_t vc, unsigned row, int origin_x);

#endif
