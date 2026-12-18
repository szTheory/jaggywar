/* The two 16-entry sample tables of the original tone program, shared by the
 * tone, full-state and audio-file checks. Values are sign-extended 16-bit
 * samples: a triangle on the left and a ramp on the right. */
#ifndef JW_TESTS_DSP_TONE_TABLES_H
#define JW_TESTS_DSP_TONE_TABLES_H

#include <stdint.h>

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

/* The signed value of the low 16 bits of a table entry. */
#define DSP_TONE_SAMPLE(word) ((int)(((word) & 0xffffu) ^ 0x8000u) - 0x8000)

#endif
