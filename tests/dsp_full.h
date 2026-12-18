/* One original DSP program that runs the full Phase 34 state under the sound
 * interrupt. The handler is the tone handler plus an entry-flags witness and a
 * DRAM counter, padded so one entry plus the handler fills whole nine-instruction
 * work steps. The main body executes every defined opcode, both register banks,
 * the 40-bit accumulator and the flags, then loops over the same multiply-
 * accumulate group the tone program uses while the serial clock serves pairs.
 *
 * The program is built for the public API: the caller copies the writes into
 * DSP RAM, then sets SCLK, D_END, D_PC, D_CTRL and SMODE. `dsp_full_build`
 * returns the number of 68000 instructions up to and including the SMODE write
 * (the test's `start`) and fills the alignment record and the executed-opcode
 * mask: opcodes emitted only on the skipped branch or the never-taken fail
 * path are left out, so the mask pins what can execute, not what was written. */
#ifndef JW_TESTS_DSP_FULL_H
#define JW_TESTS_DSP_FULL_H

#include "dsp_code.h"
#include "dsp_tone_tables.h"

/* The full-state program is longer than the gap between the tone program's
 * start and its tables, so it lives above the stack and keeps its own copy of
 * the tables. The handler still enters at DSP_TONE_HANDLER. */
#define DSP_FULL_MAIN 0xf1b900u
#define DSP_FULL_LEFT 0xf1b600u
#define DSP_FULL_RIGHT 0xf1b680u

/* Where the main body stores its hand-derived results: one long per witness. */
#define DSP_FULL_WITNESS 0x3100u
#define DSP_FULL_ENTRY_WITNESS 0x3300u /* D_FLAGS at the last interrupt entry */
#define DSP_FULL_ENTRY_COUNT 0x3304u   /* handler runs */
#define DSP_FULL_RESULTS 47u           /* witness slots the test compares */
#define DSP_FULL_MOVE_PC_SLOT 32u      /* slot holding the MOVE PC result */

/* The alignment record. `group_offset` and `machi_offset` count executed
 * instruction slots from DSP_FULL_MAIN, so the group and its D_MACHI read stay
 * inside one work step. These are layout invariants derived from the builder's
 * nine-slot policy, not measurements of a run. */
typedef struct dsp_full_code {
    size_t handler_length; /* H: handler instructions, one per slot */
    size_t setup_length;   /* straight-line instructions before the loop body */
    size_t skipped;        /* instructions the taken JR skips */
    size_t group_offset;   /* executed offset of IMULTN */
    size_t machi_offset;   /* executed offset of the D_MACHI load */
    size_t loop_length;    /* instructions in the loop body */
    size_t move_pc_slot;   /* witness slot holding the MOVE PC result */
    uint32_t move_pc_value;
    uint64_t opcodes;
} dsp_full_code;

/* STORE Rd,(R16) then ADDQ #4,R16: one witness long and the pointer step. */
static void dsp_full_store(dsp_tone_code *code, unsigned rd)
{
    dsp_tone_op(code, 47, 16, rd);
    dsp_tone_op(code, 2, 4, 16);
}

static size_t dsp_full_build(unsigned padding, const uint32_t *left, const uint32_t *right,
                             dsp_tone_write *writes, dsp_full_code *out, uint64_t *opcodes)
{
    dsp_tone_code handler = {0}, main = {0};
    size_t count = 0, loop_operand, group_straight, group_word, move_pc_word, move_pc_slot;
    size_t skip_start, fail_start;

    /* ---- handler: the tone handler plus the two witnesses ---- */
    dsp_tone_movei(&handler, 0xf1a100, 30);       /* D_FLAGS address */
    dsp_tone_op(&handler, 41, 30, 29);            /* LOAD (R30),R29 */
    dsp_tone_op(&handler, 47, 19, 29);            /* STORE R29,(R19): entry flags */
    dsp_tone_op(&handler, 41, 18, 25);            /* LOAD (R18),R25: counter */
    dsp_tone_op(&handler, 2, 1, 25);              /* ADDQ #1,R25 */
    dsp_tone_op(&handler, 47, 18, 25);            /* STORE R25,(R18) */
    dsp_tone_op(&handler, 15, 3, 29);             /* BCLR #3,R29 */
    dsp_tone_op(&handler, 14, 10, 29);            /* BSET #10,R29 */
    dsp_tone_op(&handler, 41, 31, 28);            /* LOAD (R31),R28 */
    dsp_tone_op(&handler, 2, 2, 28);              /* ADDQ #2,R28 */
    dsp_tone_op(&handler, 2, 4, 31);              /* ADDQ #4,R31 */
    for (unsigned channel = 0; channel < 2; ++channel) {
        const unsigned pointer = 20 + channel;
        dsp_tone_op(&handler, 41, pointer, 25);      /* LOAD (ptr),R25 */
        dsp_tone_op(&handler, 18, 24, 25);           /* IMULTN R24,R25 */
        dsp_tone_op(&handler, 20, 27, 25);           /* IMACN R27,R25 */
        dsp_tone_op(&handler, 19, 0, 26);            /* RESMAC R26 */
        dsp_tone_op(&handler, 47, 22 + channel, 26); /* STORE R26,(out) */
        dsp_tone_op(&handler, 2, 4, pointer);        /* ADDQ #4,ptr */
        dsp_tone_op(&handler, 15, 6, pointer);       /* BCLR #6,ptr: wrap */
    }
    /* 25 instructions so far; 8 NOPs and the return pair make H = 35, so one
     * entry plus the handler is 36 slots, four whole work steps. */
    while (!handler.overflow && handler.instructions < 33) dsp_tone_op(&handler, 57, 0, 0);
    dsp_tone_op(&handler, 52, 28, 0);             /* JUMP (R28) */
    dsp_tone_op(&handler, 47, 30, 29);            /* delay slot: acknowledge */

    /* ---- prologue in bank 0: the handler's inputs, then REGPAGE ---- */
    dsp_tone_movei(&main, DSP_TONE_STACK, 31);
    dsp_tone_movei(&main, DSP_FULL_LEFT, 20);
    dsp_tone_movei(&main, DSP_FULL_RIGHT, 21);
    dsp_tone_movei(&main, 0xf1a14c, 22);          /* left on profile 5 */
    dsp_tone_movei(&main, 0xf1a148, 23);          /* right */
    dsp_tone_op(&main, 35, 1, 24);                /* MOVEQ #1,R24 */
    dsp_tone_op(&main, 35, 0, 27);                /* MOVEQ #0,R27 */
    dsp_tone_movei(&main, DSP_FULL_ENTRY_WITNESS, 19);
    dsp_tone_movei(&main, DSP_FULL_ENTRY_COUNT, 18);
    dsp_tone_movei(&main, 0xf1a100, 10);
    dsp_tone_movei(&main, 0x4420, 9);             /* REGPAGE|ENABLE|CLEAR_LATCH */
    dsp_tone_op(&main, 47, 10, 9);                /* STORE R9,(R10) */

    /* ---- bank 1 setup ---- */
    dsp_tone_movei(&main, DSP_FULL_WITNESS, 16);  /* witness pointer */
    dsp_tone_movei(&main, DSP_TONE_FAIL, 11);
    dsp_tone_op(&main, 35, 1, 12);                /* MOVEQ #1,R12 */
    dsp_tone_movei(&main, 0x3000, 14);            /* indexed base A */
    dsp_tone_movei(&main, 0x5000, 15);            /* indexed base B */

    /* ALU: ADD, ADDC, ADDQT, SUB, SUBC, SUBQ, SUBQT, NEG. */
    dsp_tone_op(&main, 35, 1, 9);
    dsp_tone_movei(&main, 0xffffffffu, 10);
    dsp_tone_op(&main, 0, 9, 10);                 /* ADD -> 0 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 1, 9);
    dsp_tone_op(&main, 35, 0, 10);
    dsp_tone_op(&main, 4, 9, 10);                 /* 0 - 1 borrows: C set */
    dsp_tone_op(&main, 35, 1, 9);
    dsp_tone_op(&main, 35, 1, 10);
    dsp_tone_op(&main, 1, 9, 10);                 /* ADDC -> 3 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 3, 2, 10);                 /* ADDQT #2 -> 7 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 3, 9);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 4, 9, 10);                 /* SUB -> 2 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 3, 9);
    dsp_tone_op(&main, 35, 3, 10);
    dsp_tone_op(&main, 4, 9, 10);                 /* SUB -> 0, C clear */
    dsp_tone_op(&main, 5, 9, 10);                 /* SUBC -> FFFFFFFD */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 6, 2, 10);                 /* SUBQ #2 -> 3 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 7, 2, 10);                 /* SUBQT #2 -> 3 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 8, 0, 10);                 /* NEG -> FFFFFFFB */
    dsp_full_store(&main, 10);

    /* Logic: AND, OR, XOR, NOT, BTST. */
    dsp_tone_movei(&main, 0xff00ff00u, 9);
    dsp_tone_movei(&main, 0xf0f0f0f0u, 10);
    dsp_tone_op(&main, 9, 9, 10);                 /* AND -> F000F000 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x80000000u, 9);
    dsp_tone_op(&main, 35, 1, 10);
    dsp_tone_op(&main, 10, 9, 10);                /* OR -> 80000001 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x80000000u, 9);
    dsp_tone_movei(&main, 0xc0000000u, 10);
    dsp_tone_op(&main, 11, 9, 10);                /* XOR -> 40000000 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 0, 10);
    dsp_tone_op(&main, 12, 0, 10);                /* NOT -> FFFFFFFF */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x80000000u, 10);
    dsp_tone_op(&main, 13, 31, 10);               /* BTST #31 */
    dsp_full_store(&main, 10);                    /* 80000000 */

    /* Multiply and divide: MULT, IMULT, DIV, D_REMAIN, ABS. */
    dsp_tone_op(&main, 35, 3, 9);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 16, 9, 10);                /* MULT -> 15 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0xffffu, 9);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 17, 9, 10);                /* IMULT -> FFFFFFFB */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0xf1a11c, 17);
    dsp_tone_op(&main, 35, 0, 10);
    dsp_tone_op(&main, 47, 17, 10);               /* D_DIVCTRL = 0 */
    dsp_tone_op(&main, 35, 7, 9);
    dsp_tone_movei(&main, 100, 10);
    dsp_tone_op(&main, 21, 9, 10);                /* DIV -> 14 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 41, 17, 10);               /* LOAD D_REMAIN -> 2 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0xfffffffbu, 10);
    dsp_tone_op(&main, 22, 0, 10);                /* ABS -> 5 */
    dsp_full_store(&main, 10);

    /* Shifts and rotates: SH, SHLQ, SHRQ, SHA, SHARQ, ROR, RORQ. */
    dsp_tone_op(&main, 35, 1, 9);
    dsp_tone_movei(&main, 0x80000001u, 10);
    dsp_tone_op(&main, 23, 9, 10);                /* SH -> 40000000 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x80000001u, 10);
    dsp_tone_op(&main, 24, 31, 10);               /* SHLQ #1 -> 2 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 3, 10);
    dsp_tone_op(&main, 25, 1, 10);                /* SHRQ #1 -> 1 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 1, 9);
    dsp_tone_movei(&main, 0x80000001u, 10);
    dsp_tone_op(&main, 26, 9, 10);                /* SHA -> C0000000 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x80000001u, 10);
    dsp_tone_op(&main, 27, 1, 10);                /* SHARQ #1 -> C0000000 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 1, 9);
    dsp_tone_movei(&main, 0x80000001u, 10);
    dsp_tone_op(&main, 28, 9, 10);                /* ROR -> C0000000 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 1, 10);
    dsp_tone_op(&main, 29, 1, 10);                /* RORQ #1 -> 80000000 */
    dsp_full_store(&main, 10);

    /* Compare and modulo: CMP, CMPQ, SUBQMOD, ADDQMOD. */
    dsp_tone_op(&main, 35, 5, 9);
    dsp_tone_op(&main, 35, 5, 10);
    dsp_tone_op(&main, 30, 9, 10);                /* CMP -> Z, R10 = 5 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 15, 10);
    dsp_tone_op(&main, 31, 15, 10);               /* CMPQ #15 -> Z */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0xf1a118, 17);
    dsp_tone_movei(&main, 0xfffffff0u, 10);
    dsp_tone_op(&main, 47, 17, 10);               /* D_MOD = FFFFFFF0 */
    dsp_tone_movei(&main, 0x3000cu, 10);
    dsp_tone_op(&main, 32, 4, 10);                /* SUBQMOD #4 -> 30008 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x30004u, 10);
    dsp_tone_op(&main, 63, 4, 10);                /* ADDQMOD #4 -> 30008 */
    dsp_full_store(&main, 10);

    /* Unary and moves: SAT16S, MOVE, MOVETA, MOVEFA, MOVE PC. */
    dsp_tone_movei(&main, 0x8000u, 10);
    dsp_tone_op(&main, 33, 0, 10);                /* SAT16S -> 7FFF */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x12345678u, 9);
    dsp_tone_op(&main, 34, 9, 10);                /* MOVE -> 12345678 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0xcafeu, 9);
    dsp_tone_op(&main, 36, 9, 10);                /* MOVETA R9,R10 */
    dsp_tone_op(&main, 37, 10, 17);               /* MOVEFA R10,R17 -> CAFE */
    dsp_full_store(&main, 17);
    move_pc_word = main.count;
    move_pc_slot = DSP_FULL_MOVE_PC_SLOT;
    dsp_tone_op(&main, 51, 0, 10);                /* MOVE PC,R10 */
    dsp_full_store(&main, 10);

    /* Loads: LOADB, LOADW, LOAD, LOAD (R14+n), LOAD (R15+n), the indexed
     * forms. The 68000 preloads the longs. */
    dsp_tone_op(&main, 39, 14, 10);               /* LOADB (R14) -> 89 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 2, 2, 14);                 /* R14 = 3002 */
    dsp_tone_op(&main, 40, 14, 10);               /* LOADW -> CDEF */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 6, 2, 14);                 /* R14 = 3000 */
    dsp_tone_op(&main, 41, 14, 10);               /* LOAD -> 89ABCDEF */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 43, 1, 10);                /* LOAD (R14+1) -> 01234567 */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 44, 2, 10);                /* LOAD (R15+2) -> CAFEBABE */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 8, 17);
    dsp_tone_op(&main, 58, 17, 10);               /* LOAD (R14+R17) -> DEADBEEF */
    dsp_full_store(&main, 10);
    dsp_tone_op(&main, 35, 12, 17);
    dsp_tone_op(&main, 59, 17, 10);               /* LOAD (R15+R17) -> 0BADF00D */
    dsp_full_store(&main, 10);

    /* Stores: STOREB, STOREW, STORE (R14+n), STORE (R15+n), the indexed forms. */
    dsp_tone_movei(&main, 0x11223344u, 10);
    dsp_tone_op(&main, 45, 14, 10);               /* STOREB -> 44ABCDEF */
    dsp_tone_op(&main, 2, 2, 14);                 /* R14 = 3002 */
    dsp_tone_op(&main, 46, 14, 10);               /* STOREW -> 44AB3344 */
    dsp_tone_op(&main, 6, 2, 14);                 /* R14 = 3000 */
    dsp_tone_op(&main, 49, 1, 10);                /* STORE (R14+1) -> 3004 */
    dsp_tone_op(&main, 50, 2, 10);                /* STORE (R15+2) -> 5008 */
    dsp_tone_op(&main, 35, 16, 17);
    dsp_tone_op(&main, 60, 17, 10);               /* STORE (R14+R17) -> 3010 */
    dsp_tone_op(&main, 35, 20, 17);
    dsp_tone_op(&main, 61, 17, 10);               /* STORE (R15+R17) -> 5014 */

    /* Accumulator and float helpers: SAT32S, MIRROR, MTOI, NORMI, MMULT. */
    dsp_tone_movei(&main, 0x80000000u, 10);
    dsp_tone_op(&main, 42, 0, 10);                /* SAT32S -> 7FFFFFFF */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x12345678u, 10);
    dsp_tone_op(&main, 48, 0, 10);                /* MIRROR -> 1E6A2C48 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x3f800000u, 9);
    dsp_tone_op(&main, 55, 9, 10);                /* MTOI -> 00800000 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0x00800000u, 9);
    dsp_tone_op(&main, 56, 9, 10);                /* NORMI -> 0 */
    dsp_full_store(&main, 10);
    dsp_tone_movei(&main, 0xf1a104, 17);
    dsp_tone_op(&main, 35, 3, 10);
    dsp_tone_op(&main, 47, 17, 10);               /* D_MTXC = 3 */
    dsp_tone_movei(&main, 0xf1a108, 17);
    dsp_tone_movei(&main, 0x400, 10);
    dsp_tone_op(&main, 47, 17, 10);               /* D_MTXA = 400 */
    dsp_tone_movei(&main, 0x00030002u, 4);
    dsp_tone_movei(&main, 0x7fff0004u, 5);
    dsp_tone_op(&main, 54, 4, 3);                 /* MMULT R4,R3 -> 38 */
    dsp_full_store(&main, 3);

    /* One untaken and one taken JR on a known flag value, with distinct
     * markers. The taken jump skips nine instructions, so the executed offset
     * stays congruent to the straight-line offset modulo nine. */
    dsp_tone_op(&main, 35, 0, 10);
    dsp_tone_op(&main, 2, 1, 10);                 /* R10 = 1, Z clear */
    while (!main.overflow && ((main.instructions % 9u) == 3u || (main.instructions % 9u) == 8u))
        dsp_tone_op(&main, 57, 0, 0);
    dsp_tone_op(&main, 53, 2, 2);                 /* JR Z,+2: not taken */
    dsp_tone_op(&main, 57, 0, 0);                 /* delay slot */
    dsp_tone_movei(&main, 0x1111u, 10);
    dsp_full_store(&main, 10);                    /* untaken marker */
    dsp_tone_op(&main, 53, 10, 1);                /* JR NZ,+10: taken */
    dsp_tone_op(&main, 57, 0, 0);                 /* delay slot */
    skip_start = main.instructions;
    for (unsigned n = 0; n < 9; ++n) dsp_tone_op(&main, 57, 0, 0); /* skipped */
    dsp_tone_movei(&main, 0x2222u, 10);
    dsp_full_store(&main, 10);                    /* taken marker */

    /* Loop registers. */
    dsp_tone_movei(&main, 1000, 1);
    dsp_tone_movei(&main, (uint32_t)-3000, 2);
    dsp_tone_movei(&main, 1234, 3);
    dsp_tone_movei(&main, 5678, 4);
    dsp_tone_movei(&main, (uint32_t)-4006652, 6);
    dsp_tone_op(&main, 35, 0, 8);                 /* pass counter */
    dsp_tone_movei(&main, 0xf1a120, 13);          /* D_MACHI address */
    for (unsigned n = 0; n < padding; ++n) dsp_tone_op(&main, 57, 0, 0);
    loop_operand = main.count;
    dsp_tone_movei(&main, 0, 7);                  /* loop target, patched */
    /* A MOVEI that ran out of room left no slot to patch; stop before either
     * padding loop can spin on a no-op dsp_tone_op. */
    if (main.overflow || loop_operand + 2u >= DSP_CODE_MAX_WORDS) return 0;

    /* Pad so the executed group offset is a multiple of nine: the taken JR
     * skipped nine instructions, so the straight-line index must be too. */
    while (!main.overflow && ((main.instructions - 9u) % 9u) != 0u)
        dsp_tone_op(&main, 57, 0, 0);
    group_straight = main.instructions;
    group_word = main.count;
    {
        const uint32_t target = DSP_FULL_MAIN + 2u * (uint32_t)group_word;
        main.words[loop_operand + 1] = (uint16_t)target;
        main.words[loop_operand + 2] = (uint16_t)(target >> 16);
    }

    /* The nine-instruction loop body: the accumulator group and its read stay
     * in one work step. */
    dsp_tone_op(&main, 18, 1, 2);                 /* IMULTN R1,R2 */
    dsp_tone_op(&main, 20, 3, 4);                 /* IMACN R3,R4 */
    dsp_tone_op(&main, 19, 0, 5);                 /* RESMAC R5 */
    dsp_tone_op(&main, 41, 13, 9);                /* LOAD (R13),R9: D_MACHI */
    dsp_tone_op(&main, 0, 6, 5);                  /* ADD R6,R5: zero if right */
    dsp_tone_op(&main, 53, 3, 1);                 /* JR NZ,fail */
    dsp_tone_op(&main, 57, 0, 0);                 /* delay slot */
    dsp_tone_op(&main, 52, 7, 0);                 /* JUMP (R7) */
    dsp_tone_op(&main, 2, 1, 8);                  /* ADDQ #1,R8, delay slot */
    fail_start = main.instructions;
    dsp_tone_op(&main, 47, 11, 12);               /* fail: STORE R12,(R11) */
    dsp_tone_op(&main, 53, 31, 0);                /* JR to itself */
    dsp_tone_op(&main, 57, 0, 0);

    if (handler.overflow || main.overflow ||
        count + dsp_tone_writes_needed(&handler) + dsp_tone_writes_needed(&main) + 32u >
            DSP_TONE_MAX_WRITES)
        return 0;

    count = dsp_tone_append(writes, count, DSP_TONE_HANDLER, &handler);
    count = dsp_tone_append(writes, count, DSP_FULL_MAIN, &main);
    for (unsigned i = 0; i < 16; ++i, ++count) {
        writes[count].address = DSP_FULL_LEFT + 4u * i;
        writes[count].value = left[i];
    }
    for (unsigned i = 0; i < 16; ++i, ++count) {
        writes[count].address = DSP_FULL_RIGHT + 4u * i;
        writes[count].value = right[i];
    }

    out->handler_length = handler.instructions;
    out->setup_length = group_straight;
    out->skipped = 9;
    out->group_offset = group_straight - 9u;
    out->machi_offset = out->group_offset + 3u;
    out->loop_length = 9;
    out->move_pc_slot = move_pc_slot;
    out->move_pc_value = DSP_FULL_MAIN + 2u * (uint32_t)move_pc_word;
    /* The handler always runs. In the main body, drop the nine slots the taken
     * JR skips and the never-taken fail path. An opcode emitted only in either
     * region therefore cannot satisfy the mask: it must also appear on an
     * executed slot, which is the coverage claim the test makes. */
    out->opcodes = handler.opcodes;
    for (size_t i = 0; i < main.instructions; ++i) {
        if ((i >= skip_start && i < skip_start + 9u) || i >= fail_start) continue;
        out->opcodes |= UINT64_C(1) << main.opcode_at[i];
    }
    if (opcodes) *opcodes = out->opcodes;
    return count;
}

#endif
