/* Pinned family and pair counts of each committed corpus slice. The compared
 * count of each family and pair lives here, never in the data, so regenerating
 * a slice cannot lower it. Slice N of the table is the Nth slice argument of
 * jw-test-m68000. Rows are copied from `make_m68000_slice.py --emit-pins SET`
 * and reviewed; they are never typed from memory. */
#ifndef JW_TEST_M68000_PINS_H
#define JW_TEST_M68000_PINS_H
#include <stdint.h>

#define MAX_PAIRS 32u
/* One listed instruction pair: a mask and value on the opcode word and its exact
 * compared count. Mask FF00 is a byte displacement, so the low byte is nonzero. */
typedef struct { uint16_t mask, value, cases; } pair_rule;
/* `bias` turns the upstream next prefetch address into the next instruction
 * address; `exact_status` compares SR as written by the instruction. */
typedef struct {
    const char *name;
    uint32_t pinned, bias;
    int exact_status;
    pair_rule pairs[MAX_PAIRS];
} family_rule;
typedef struct { const family_rule *families; unsigned count; } slice_rule;

/* Slice 0: tests/data/m68000-slice.bin (set base). */
static const family_rule base_families[] = {
    {"ADDA.l", 200, 4, 0, {{0xf1f8,0xd1c8,100}, {0xf1f8,0xd1c0,100}}},
    {"ADD.l", 200, 4, 0, {
        {0xfff8,0x0680,10}, {0xf1f8,0xd090,37}, {0xf1f8,0xd088,37}, {0xf1f8,0xd080,37},
        {0xf1f8,0xd0a8,37}, {0xf1f8,0x5088,36}, {0xf1ff,0x50b9,6}}},
    {"ADD.w", 132, 4, 0, {{0xfff8,0x0640,12}, {0xf1f8,0xd040,120}}},
    {"AND.l", 200, 4, 0, {{0xfff8,0x0280,19}, {0xf1f8,0xc080,91}, {0xf1f8,0xc0a8,90}}},
    {"ASR.l", 200, 4, 0, {{0xf1f8,0xe080,200}}},
    {"Bcc", 200, 4, 0, {
        {0xff00,0x6400,29}, {0xff00,0x6500,29}, {0xff00,0x6e00,29}, {0xff00,0x6300,29},
        {0xff00,0x6600,28}, {0xff00,0x6a00,28}, {0xff00,0x6000,28}, {0xffff,0x6000,0}}},
    {"BTST", 40, 4, 0, {{0xfff8,0x0800,40}}},
    {"CLR.l", 200, 4, 0, {{0xfff8,0x42a0,200}}},
    {"CLR.w", 200, 4, 0, {{0xfff8,0x4240,200}}},
    {"CMPA.l", 200, 4, 0, {{0xf1f8,0xb1c8,200}}},
    {"CMP.l", 200, 4, 0, {{0xfff8,0x0c80,30}, {0xf1f8,0xb088,85}, {0xf1f8,0xb0a8,85}}},
    {"CMP.w", 28, 4, 0, {{0xfff8,0x0c40,28}}},
    {"DBcc", 72, 4, 0, {{0xfff8,0x51c8,72}}},
    {"DIVU", 200, 4, 0, {{0xf1f8,0x80c0,200}}},
    {"JSR", 200, 4, 0, {{0xfff8,0x4e90,160}, {0xffff,0x4eb9,40}}},
    {"LEA", 200, 4, 0, {{0xf1ff,0x41f9,67}, {0xf1f8,0x41e8,67}, {0xf1f8,0x41f0,66}}},
    {"LSL.l", 200, 4, 0, {{0xf1f8,0xe188,200}}},
    {"LSR.l", 200, 4, 0, {{0xf1f8,0xe088,200}}},
    {"MOVEA.l", 200, 4, 0, {{0xf1f8,0x2048,100}, {0xf1f8,0x2040,100}}},
    {"MOVEA.w", 34, 4, 0, {{0xf1ff,0x307c,34}}},
    {"MOVE.b", 51, 4, 0, {{0xf1f8,0x10e8,51}}},
    {"MOVE.l", 200, 4, 0, {
        {0xf1ff,0x203c,8}, {0xffff,0x23fc,1}, {0xf1f8,0x2018,17}, {0xf1f8,0x2010,17},
        {0xf1f8,0x20c8,17}, {0xf1f8,0x2108,17}, {0xf1f8,0x2008,17}, {0xf1f8,0x2148,17},
        {0xf1f8,0x2080,17}, {0xf1f8,0x2100,17}, {0xf1f8,0x2000,17}, {0xfff8,0x23c0,5},
        {0xf1f8,0x2140,17}, {0xf1f8,0x2028,16}}},
    {"MOVE.w", 113, 4, 0, {{0xf1f8,0x30c0,29}, {0xf1f8,0x3000,53}, {0xfff8,0x33c0,6}, {0xf1f8,0x3028,25}}},
    {"MOVEM.l", 200, 4, 0, {{0xfff8,0x4cd8,100}, {0xfff8,0x48e0,100}}},
    {"MOVE.q", 200, 4, 0, {{0xf100,0x7000,200}}},
    {"MOVEtoSR", 6, 4, 1, {{0xffff,0x46fc,6}}},
    {"MULU", 200, 4, 0, {{0xf1f8,0xc0c0,100}, {0xf1f8,0xc0e8,100}}},
    {"NEG.b", 200, 4, 0, {{0xfff8,0x4400,200}}},
    {"NEG.l", 200, 4, 0, {{0xfff8,0x4480,200}}},
    {"NOP", 200, 4, 0, {{0xffff,0x4e71,200}}},
    {"NOT.b", 200, 4, 0, {{0xfff8,0x4600,200}}},
    {"PEA", 182, 4, 0, {{0xffff,0x4878,109}, {0xffff,0x4879,73}}},
    {"RTS", 200, 4, 0, {{0xffff,0x4e75,200}}},
    {"STOP", 200, 0, 1, {{0xffff,0x4e72,200}}},
    {"SUBA.l", 200, 4, 0, {{0xf1f8,0x91c8,100}, {0xf1f8,0x91c0,100}}},
    {"SUB.l", 200, 4, 0, {{0xf1f8,0x9088,50}, {0xf1f8,0x9080,50}, {0xf1f8,0x5188,50}, {0xf1f8,0x5180,50}}},
    {"SWAP", 200, 4, 0, {{0xfff8,0x4840,200}}},
    {"TST.b", 200, 4, 0, {{0xfff8,0x4a00,200}}},
    {"TST.w", 200, 4, 0, {{0xfff8,0x4a40,200}}}
};

/* Slice 1: tests/data/m68000-breadth-1.bin (set tracer). */
static const family_rule tracer_families[] = {
    {"EXT.w", 200, 4, 0, {{0xfff8,0x4880,200}}},
    {"EXT.l", 200, 4, 0, {{0xfff8,0x48c0,200}}}
};

/* Slice 2: tests/data/m68000-breadth-2.bin (set stack). */
static const family_rule stack_families[] = {
    {"ADDX.b", 200, 4, 0, {{0xf1f8,0xd100,100}, {0xf1f8,0xd108,100}}},
    {"ADDX.w", 200, 4, 0, {{0xf1f8,0xd140,100}, {0xf1f8,0xd148,100}}},
    {"ADDX.l", 200, 4, 0, {{0xf1f8,0xd180,100}, {0xf1f8,0xd188,100}}},
    {"SUBX.b", 200, 4, 0, {{0xf1f8,0x9100,100}, {0xf1f8,0x9108,100}}},
    {"SUBX.w", 200, 4, 0, {{0xf1f8,0x9140,100}, {0xf1f8,0x9148,100}}},
    {"SUBX.l", 200, 4, 0, {{0xf1f8,0x9180,100}, {0xf1f8,0x9188,100}}},
    {"ABCD", 200, 4, 0, {{0xf1f8,0xc100,100}, {0xf1f8,0xc108,100}}},
    {"SBCD", 200, 4, 0, {{0xf1f8,0x8100,100}, {0xf1f8,0x8108,100}}},
    {"EXG", 200, 4, 0, {{0xf1f8,0xc140,67}, {0xf1f8,0xc148,67}, {0xf1f8,0xc188,66}}},
    {"MOVEP.w", 200, 4, 0, {{0xf1f8,0x0108,100}, {0xf1f8,0x0188,100}}},
    {"MOVEP.l", 200, 4, 0, {{0xf1f8,0x0148,100}, {0xf1f8,0x01c8,100}}},
    {"LINK", 200, 4, 0, {{0xfff8,0x4e50,200}}},
    {"UNLINK", 200, 4, 0, {{0xfff8,0x4e58,200}}},
    {"BSR", 200, 4, 0, {{0xff00,0x6100,194}, {0xffff,0x6100,6}}},
    {"RTR", 200, 4, 0, {{0xffff,0x4e77,200}}},
    {"ANDItoCCR", 200, 4, 0, {{0xffff,0x023c,200}}},
    {"ORItoCCR", 200, 4, 0, {{0xffff,0x003c,200}}},
    {"EORItoCCR", 200, 4, 0, {{0xffff,0x0a3c,200}}}
};

#define PIN_COUNT(table) ((unsigned)(sizeof(table)/sizeof((table)[0])))
static const slice_rule slice_table[] = {
    {base_families, PIN_COUNT(base_families)},
    {tracer_families, PIN_COUNT(tracer_families)},
    {stack_families, PIN_COUNT(stack_families)}
};
#define SLICES PIN_COUNT(slice_table)

#endif
