/* An original DSP sound program and its tables, shared by the native DSP test
 * and the libretro handoff test. A handler on the sound interrupt plays one
 * table entry per channel per serial pair, a tone of about 1.3 kHz at divider
 * 19, while the main program loops over a multiply-accumulate group. It needs
 * no library: the caller copies the writes into DSP RAM and then sets SCLK,
 * D_END, D_PC, D_CTRL and SMODE. */
#ifndef JW_TESTS_DSP_TONE_H
#define JW_TESTS_DSP_TONE_H

#include <stddef.h>
#include <stdint.h>

#define DSP_TONE_DIVIDER 19u
#define DSP_TONE_HANDLER 0xf1b010u /* where the sound interrupt enters */
#define DSP_TONE_MAIN 0xf1b080u
#define DSP_TONE_LEFT 0xf1b200u    /* 64-byte aligned with address bit 6 clear */
#define DSP_TONE_RIGHT 0xf1b280u
#define DSP_TONE_FAIL 0xf1b300u    /* stays 0 unless the main program fails */
#define DSP_TONE_STACK 0xf1b800u
#define DSP_TONE_MAX_PADDING 64u
#define DSP_TONE_MAX_WRITES 128u

/* 16 signed 16-bit samples, sign-extended: a triangle and a ramp. */
static const uint32_t dsp_tone_left[16] = {
    0x00000000u, 0x00002000u, 0x00004000u, 0x00006000u,
    0x00007fffu, 0x00006000u, 0x00004000u, 0x00002000u,
    0x00000000u, 0xffffe000u, 0xffffc000u, 0xffffa000u,
    0xffff8000u, 0xffffa000u, 0xffffc000u, 0xffffe000u
};
static const uint32_t dsp_tone_right[16] = {
    0xffff8000u, 0xffff9000u, 0xffffa000u, 0xffffb000u,
    0xffffc000u, 0xffffd000u, 0xffffe000u, 0xfffff000u,
    0x00000000u, 0x00001000u, 0x00002000u, 0x00003000u,
    0x00004000u, 0x00005000u, 0x00006000u, 0x00007fffu
};

/* One 32-bit write into DSP RAM. */
typedef struct dsp_tone_write { uint32_t address, value; } dsp_tone_write;

typedef struct dsp_tone_code {
    uint16_t words[128];
    size_t count;
} dsp_tone_code;

/* An instruction word is opcode<<10 | reg1<<5 | reg2. */
static void dsp_tone_op(dsp_tone_code *code, unsigned opcode, unsigned reg1, unsigned reg2)
{
    code->words[code->count++] = (uint16_t)(opcode << 10 | (reg1 & 31u) << 5 | (reg2 & 31u));
}

/* MOVEI: the low word of the value comes first. */
static void dsp_tone_movei(dsp_tone_code *code, uint32_t value, unsigned rd)
{
    dsp_tone_op(code, 38, 0, rd);
    code->words[code->count++] = (uint16_t)value;
    code->words[code->count++] = (uint16_t)(value >> 16);
}

/* The word at the lower address is the high half; an odd end is a NOP. */
static size_t dsp_tone_append(dsp_tone_write *writes, size_t count, uint32_t address,
                              const dsp_tone_code *code)
{
    for (size_t i = 0; i < code->count; i += 2) {
        const uint32_t low = i + 1 < code->count ? code->words[i + 1] : 57u << 10;
        writes[count].address = address + 2u * (uint32_t)i;
        writes[count].value = (uint32_t)code->words[i] << 16 | low;
        ++count;
    }
    return count;
}

/* One register bank, so the handler keeps R20 to R31 to itself:
 *   R20, R21 table pointers      R22, R23 left and right output registers
 *   R24 1, R27 0                 R31 the stack; R25, R26, R28-R30 scratch
 * `padding` NOPs, at most DSP_TONE_MAX_PADDING, move the main loop against the
 * serial clock. Returns the number of writes, which does not depend on the
 * table contents. */
static size_t dsp_tone_build(unsigned padding, const uint32_t *left, const uint32_t *right,
                             dsp_tone_write *writes)
{
    dsp_tone_code handler = {{0}, 0}, program = {{0}, 0};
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
