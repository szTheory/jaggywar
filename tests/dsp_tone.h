/* An original DSP sound program and its tables, shared by the native DSP test
 * and the libretro handoff test. A handler on the sound interrupt plays one
 * table entry per channel per serial pair, a tone of about 1.3 kHz at divider
 * 19, while the main program loops over a multiply-accumulate group. It needs
 * no library: the caller copies the writes into DSP RAM and then sets SCLK,
 * D_END, D_PC, D_CTRL and SMODE. */
#ifndef JW_TESTS_DSP_TONE_H
#define JW_TESTS_DSP_TONE_H

#include "dsp_code.h"
#include "dsp_tone_tables.h"

#define DSP_TONE_MAX_PADDING 64u

/* One register bank, so the handler keeps R20 to R31 to itself:
 *   R20, R21 table pointers      R22, R23 left and right output registers
 *   R24 1, R27 0                 R31 the stack; R25, R26, R28-R30 scratch
 * `padding` NOPs, at most DSP_TONE_MAX_PADDING, move the main loop against the
 * serial clock. Returns the number of writes, which does not depend on the
 * table contents. */
static size_t dsp_tone_build(unsigned padding, const uint32_t *left, const uint32_t *right,
                             dsp_tone_write *writes)
{
    dsp_tone_code handler = {0}, program = {0};
    size_t count = 0, loop_operand;

    /* Save the flags first, with IMASK to be cleared and the latch dropped. */
    dsp_tone_movei(&handler, 0xf1a100, 30);
    dsp_tone_op(&handler, 41, 30, 29);      /* LOAD (R30),R29 */
    dsp_tone_op(&handler, 15, 3, 29);       /* BCLR #3,R29 */
    dsp_tone_op(&handler, 14, 10, 29);      /* BSET #10,R29 */
    dsp_tone_op(&handler, 41, 31, 28);      /* LOAD (R31),R28 */
    dsp_tone_op(&handler, 2, 2, 28);        /* ADDQ #2,R28 */
    dsp_tone_op(&handler, 2, 4, 31);        /* ADDQ #4,R31 */
    for (unsigned channel = 0; channel < 2; ++channel) {
        const unsigned pointer = 20 + channel;
        dsp_tone_op(&handler, 41, pointer, 25);      /* LOAD (ptr),R25 */
        dsp_tone_op(&handler, 18, 24, 25);           /* IMULTN R24,R25 */
        dsp_tone_op(&handler, 20, 27, 25);           /* IMACN R27,R25: adds 0 */
        dsp_tone_op(&handler, 19, 0, 26);            /* RESMAC R26 */
        dsp_tone_op(&handler, 47, 22 + channel, 26); /* STORE R26,(out) */
        dsp_tone_op(&handler, 2, 4, pointer);        /* ADDQ #4,ptr */
        dsp_tone_op(&handler, 15, 6, pointer);       /* BCLR #6,ptr: wrap */
    }
    dsp_tone_op(&handler, 52, 28, 0);       /* JUMP (R28) */
    dsp_tone_op(&handler, 47, 30, 29);      /* STORE R29,(R30), in the slot */

    dsp_tone_movei(&program, DSP_TONE_STACK, 31);
    dsp_tone_op(&program, 35, 1, 24);       /* MOVEQ #1,R24 */
    dsp_tone_op(&program, 35, 0, 27);       /* MOVEQ #0,R27 */
    dsp_tone_movei(&program, DSP_TONE_LEFT, 20);
    dsp_tone_movei(&program, DSP_TONE_RIGHT, 21);
    dsp_tone_movei(&program, 0xf1a14c, 22); /* left on profile 5 */
    dsp_tone_movei(&program, 0xf1a148, 23); /* right */
    dsp_tone_movei(&program, 0xf1a100, 10);
    dsp_tone_movei(&program, 0x420, 9);     /* enable and latch clear */
    dsp_tone_op(&program, 47, 10, 9);       /* STORE R9,(R10) */
    /* 1000 * -3000 + 1234 * 5678 = 4006652. */
    dsp_tone_movei(&program, 1000, 1);
    dsp_tone_movei(&program, (uint32_t)-3000, 2);
    dsp_tone_movei(&program, 1234, 3);
    dsp_tone_movei(&program, 5678, 4);
    dsp_tone_movei(&program, (uint32_t)-4006652, 6);
    loop_operand = program.count;
    dsp_tone_movei(&program, 0, 7);         /* the loop top, set below */
    dsp_tone_movei(&program, DSP_TONE_FAIL, 11);
    dsp_tone_op(&program, 35, 0, 8);        /* MOVEQ #0,R8: loop count */
    dsp_tone_op(&program, 35, 1, 12);       /* MOVEQ #1,R12 */
    program.words[loop_operand + 1] = (uint16_t)(DSP_TONE_MAIN + 2u * (uint32_t)program.count);
    program.words[loop_operand + 2] = (uint16_t)(DSP_TONE_MAIN >> 16);
    for (unsigned i = 0; i < padding; ++i) dsp_tone_op(&program, 57, 0, 0);
    dsp_tone_op(&program, 18, 1, 2);        /* IMULTN R1,R2 */
    dsp_tone_op(&program, 20, 3, 4);        /* IMACN R3,R4 */
    dsp_tone_op(&program, 19, 0, 5);        /* RESMAC R5 */
    dsp_tone_op(&program, 0, 6, 5);         /* ADD R6,R5: zero if right */
    dsp_tone_op(&program, 53, 3, 1);        /* JR NZ,fail */
    dsp_tone_op(&program, 57, 0, 0);
    dsp_tone_op(&program, 52, 7, 0);        /* JUMP (R7) */
    dsp_tone_op(&program, 2, 1, 8);         /* ADDQ #1,R8, in the slot */
    /* Reached by the JR when the group or its flags are wrong, or by falling
     * through when an interrupt broke the jump. */
    dsp_tone_op(&program, 47, 11, 12);      /* STORE R12,(R11) */
    dsp_tone_op(&program, 53, 31, 0);       /* JR to itself */
    dsp_tone_op(&program, 57, 0, 0);

    if (handler.overflow || program.overflow ||
        count + dsp_tone_writes_needed(&handler) + dsp_tone_writes_needed(&program) + 32u >
            DSP_TONE_MAX_WRITES)
        return 0;
    count = dsp_tone_append(writes, count, DSP_TONE_HANDLER, &handler);
    count = dsp_tone_append(writes, count, DSP_TONE_MAIN, &program);
    for (unsigned i = 0; i < 16; ++i, ++count) {
        writes[count].address = DSP_TONE_LEFT + 4u * i;
        writes[count].value = left[i];
    }
    for (unsigned i = 0; i < 16; ++i, ++count) {
        writes[count].address = DSP_TONE_RIGHT + 4u * i;
        writes[count].value = right[i];
    }
    return count;
}

#endif
