/* Shared DSP program construction for the test binaries. A program is a list
 * of 16-bit instruction words; the caller copies them into local RAM and starts
 * the DSP. The tone address constants are here so a program header that does
 * not include dsp_tone.h still sees them. */
#ifndef JW_TESTS_DSP_CODE_H
#define JW_TESTS_DSP_CODE_H

#include <stddef.h>
#include <stdint.h>

#define DSP_TONE_DIVIDER 19u
#define DSP_TONE_HANDLER 0xf1b010u /* where the sound interrupt enters */
#define DSP_TONE_MAIN 0xf1b080u
#define DSP_TONE_LEFT 0xf1b200u    /* 64-byte aligned with address bit 6 clear */
#define DSP_TONE_RIGHT 0xf1b280u
#define DSP_TONE_FAIL 0xf1b300u    /* stays 0 unless the main program fails */
#define DSP_TONE_STACK 0xf1b800u
#define DSP_TONE_MAX_WRITES 512u
#define DSP_CODE_MAX_WORDS 512u

/* One 32-bit write into DSP RAM. */
typedef struct dsp_tone_write { uint32_t address, value; } dsp_tone_write;

/* A program under construction. `count` counts words; `instructions` counts
 * instruction slots, so MOVEI (three words) is one. `opcodes` records every
 * emitted opcode, `opcode_at` records each slot's opcode so a caller can drop
 * the slots it knows are not executed, and `overflow` is set when a word would
 * exceed capacity. */
typedef struct dsp_tone_code {
    uint16_t words[DSP_CODE_MAX_WORDS];
    uint8_t opcode_at[DSP_CODE_MAX_WORDS];
    size_t count;
    size_t instructions;
    uint64_t opcodes;
    int overflow;
} dsp_tone_code;

/* An instruction word is opcode<<10 | reg1<<5 | reg2. */
static void dsp_tone_op(dsp_tone_code *code, unsigned opcode, unsigned reg1, unsigned reg2)
{
    if (code->overflow || code->count >= DSP_CODE_MAX_WORDS) {
        code->overflow = 1;
        return;
    }
    code->words[code->count++] = (uint16_t)(opcode << 10 | (reg1 & 31u) << 5 | (reg2 & 31u));
    code->opcode_at[code->instructions++] = (uint8_t)opcode;
    code->opcodes |= UINT64_C(1) << opcode;
}

/* MOVEI: the low word of the value comes first. */
static void dsp_tone_movei(dsp_tone_code *code, uint32_t value, unsigned rd)
{
    dsp_tone_op(code, 38, 0, rd);
    if (code->overflow || code->count + 2 > DSP_CODE_MAX_WORDS) {
        code->overflow = 1;
        return;
    }
    code->words[code->count++] = (uint16_t)value;
    code->words[code->count++] = (uint16_t)(value >> 16);
}

/* Writes needed to copy `code` into DSP RAM, two words to a long. */
static size_t dsp_tone_writes_needed(const dsp_tone_code *code)
{
    return (code->count + 1u) / 2u;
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

#endif
