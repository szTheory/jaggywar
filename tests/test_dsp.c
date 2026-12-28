#include "machine_internal.h"
#include "cartridge_handoff.h"
#include "dsp_full.h"
#include "dsp_tone.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

/* A direct-load image whose 68000 program runs from 0x1000. */
#define CODE_BASE UINT32_C(0x1000)

typedef struct guest {
    uint8_t bytes[32 + 4096];
    size_t count;
} guest;

static const jw_input no_input = {{0, 0}};

static void put_be(uint8_t *p, unsigned width, uint32_t value)
{
    while (width--) { p[width] = (uint8_t)value; value >>= 8; }
}

static void emit(guest *g, uint16_t word)
{
    put_be(g->bytes + 32 + g->count, 2, word);
    g->count += 2;
}

static void emit_long(guest *g, uint32_t value)
{
    emit(g, (uint16_t)(value >> 16));
    emit(g, (uint16_t)value);
}

static void emit_move_long(guest *g, uint32_t value, uint32_t address)
{
    emit(g, 0x23fc); emit_long(g, value); emit_long(g, address); /* MOVE.L #,abs.L */
}

/* Through D1: the profile does not accept a memory-to-memory form here. */
static void emit_copy_long(guest *g, uint32_t from, uint32_t to)
{
    emit(g, 0x2239); emit_long(g, from);          /* MOVE.L abs.L,D1 */
    emit(g, 0x21c1); emit(g, (uint16_t)to);       /* MOVE.L D1,abs.W */
}

static size_t finish_image(guest *g)
{
    memcpy(g->bytes, "JGD1", 4);
    put_be(g->bytes + 4, 2, 1); put_be(g->bytes + 6, 2, 32);
    put_be(g->bytes + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    put_be(g->bytes + 12, 4, CODE_BASE); put_be(g->bytes + 16, 4, CODE_BASE);
    put_be(g->bytes + 20, 4, 0x200000); put_be(g->bytes + 24, 4, (uint32_t)g->count);
    put_be(g->bytes + 28, 4, 0);
    return 32 + g->count;
}

/* Sums N down to 1 and counts the iterations in the delay slot of the loop:
 *   MOVEI #$F1B100,R10 / LOAD (R10),R1 / MOVEQ #0,R2 / MOVEQ #0,R3
 *   MOVEI #$F1B104,R11
 *   loop: ADD R1,R2 / SUBQ #1,R1 / JR NZ,loop / ADDQ #1,R3
 *   STORE R2,(R11) / ADDQ #4,R11 / STORE R3,(R11)
 *   MOVEI #$F1A114,R12 / MOVEQ #0,R13 / STORE R13,(R12) / NOP x3 */
static uint32_t sum_program[12] = { /* changed only by --wrong-word */
    0x980ab100, 0x00f1a541, 0x8c028c03, 0x980bb104, 0x00f10022, 0x1821d7a1,
    0x0823bd62, 0x088bbd63, 0x980ca114, 0x00f18c0d, 0xbd8de400, 0xe400e400
};
/* 1000*1001/2 and 1000. */
#define SUM_INPUT UINT32_C(1000)
#define SUM_RESULT UINT32_C(0x0007a314)
#define SUM_COUNT UINT32_C(0x000003e8)

/* The 68000 loads the program and N, sets the word order (D_END), clears the
 * flags, sets the program counter and sets DSPGO. */
static void emit_start(guest *g)
{
    for (unsigned i = 0; i < COUNT(sum_program); ++i)
        emit_move_long(g, sum_program[i], 0xf1b000 + 4 * i);
    emit_move_long(g, SUM_INPUT, 0xf1b100);
    emit_move_long(g, 0x00050005, 0xf1a10c);
    emit_move_long(g, 0, 0xf1a100);
    emit_move_long(g, 0xf1b000, 0xf1a110);
    emit_move_long(g, 1, 0xf1a114);
}

/* Poll DSPGO, then copy the two results to RAM and stop. */
static void build_polling(guest *g)
{
    memset(g, 0, sizeof(*g));
    emit_start(g);
    emit(g, 0x2039); emit_long(g, 0xf1a114);      /* MOVE.L D_CTRL,D0 */
    emit(g, 0x0c80); emit_long(g, 0x2000);        /* CMPI.L #$2000,D0 */
    emit(g, 0x66f2);                              /* BNE.S back */
    emit_copy_long(g, 0xf1b104, 0x3000);
    emit_copy_long(g, 0xf1b108, 0x3004);
    emit(g, 0x4e72); emit(g, 0x2700);             /* STOP #$2700 */
}

static jw_machine *create(uint32_t profile)
{
    const jw_config config = {JW_API_VERSION, profile};
    jw_machine *machine = NULL;
    return jw_machine_create(&config, &machine) == JW_OK ? machine : NULL;
}

static int load(jw_machine *machine, guest *g)
{
    const size_t size = finish_image(g);
    return jw_machine_load(machine, g->bytes, size) == JW_OK;
}

/* Advance in calls of `budget` steps until the machine reports waiting. */
static int run_to_waiting(jw_machine *machine, uint32_t budget)
{
    jw_advance_result result;
    for (unsigned call = 0; call < 100000; ++call) {
        if (jw_machine_advance(machine, budget, &no_input, &result) != JW_OK) return 0;
        if (result.stop_reason == JW_STOP_WAITING) return 1;
    }
    return 0;
}

static int ram_long_is(const jw_machine *machine, uint32_t address, uint32_t expected)
{
    uint8_t bytes[4], wanted[4];
    size_t copied = 0;
    put_be(wanted, 4, expected);
    return jw_machine_read_ram(machine, address, bytes, 4, &copied) == JW_OK && copied == 4 &&
        !memcmp(bytes, wanted, 4);
}

/* Instruction vectors. The words are built here, apart from the decoder, and
 * the expected values follow the Atari Jaguar Technical Reference Manual
 * rev. 8: instruction word p.100, instructions and their numbers in the
 * instruction set, flags per instruction, jumps and delay slot pp.39-41. */
#define OP(opcode, reg1, reg2) ((uint16_t)((opcode) << 10 | (reg1) << 5 | (reg2)))
#define ADD_(rs, rd) OP(0, rs, rd)
#define ADDQ_(n, rd) OP(2, (n) & 31, rd)
#define SUBQ_(n, rd) OP(6, (n) & 31, rd)
#define BSET_(n, rd) OP(14, n, rd)
#define BCLR_(n, rd) OP(15, n, rd)
#define IMULTN_(rs, rd) OP(18, rs, rd)
#define RESMAC_(rd) OP(19, 0, rd)
#define IMACN_(rs, rd) OP(20, rs, rd)
#define MOVEQ_(n, rd) OP(35, n, rd)
#define MOVEI_(rd) OP(38, 0, rd)
#define LOAD_(ra, rd) OP(41, ra, rd)
#define STORE_(rd, ra) OP(47, ra, rd)
#define JR_(condition, offset) OP(53, (offset) & 31, condition)
#define NOP_ OP(57, 0, 0)
#define JUMP_(condition, ra) OP(52, ra, condition)

/* Flags in the order of D_FLAGS bits 0-2 (p.108). */
#define Z 1u
#define C 2u
#define N 4u
#define ALL_FLAGS (Z | C | N)

#define RAM 0xf1b000u
#define DATA (RAM + 0x800u)
/* Where the sound interrupt enters (pp.38-39). */
#define HANDLER (RAM + 0x10u)
/* Instructions in one work step under the emulator's policy. */
#define PER_STEP 9u

/* A machine whose 68000 branches to itself, with a DSP ready to be started. */
static jw_machine *vector_machine(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    memset(&g, 0, sizeof(g));
    emit(&g, 0x60fe); /* BRA.S itself */
    if (!machine || !load(machine, &g)) return NULL;
    machine->dsp.data_org = 0x00050005;
    machine->dsp.pc = RAM;
    machine->dsp.go = 1;
    return machine;
}

static void poke(jw_machine *machine, uint32_t address, uint16_t word)
{
    uint32_t *slot = &machine->dsp.ram[(address - RAM) / 4];
    *slot = address & 2 ? (*slot & 0xffff0000u) | word : (*slot & 0xffffu) | (uint32_t)word << 16;
}

static void poke_program(jw_machine *machine, uint32_t address, const uint16_t *words, size_t count)
{
    for (size_t i = 0; i < count; ++i) poke(machine, address + 2 * (uint32_t)i, words[i]);
}

/* A JR to itself and its delay slot. */
static void poke_spin(jw_machine *machine, uint32_t address)
{
    poke(machine, address, JR_(0, -1));
    poke(machine, address + 2, NOP_);
}

static jw_status step(jw_machine *machine, uint32_t steps)
{
    jw_advance_result result;
    return jw_machine_advance(machine, steps, &no_input, &result);
}

/* The 68000 instruction used to probe a register: address in A1, data in D0. */
#define PROBE_WRITE_LONG 0x2280u /* MOVE.L D0,(A1) */
#define PROBE_WRITE_WORD 0x3280u /* MOVE.W D0,(A1) */
#define PROBE_WRITE_BYTE 0x1280u /* MOVE.B D0,(A1) */
#define PROBE_READ_LONG 0x2011u  /* MOVE.L (A1),D0 */
#define PROBE_READ_WORD 0x3011u  /* MOVE.W (A1),D0 */

/* One step whose 68000 instruction is `op`. */
static jw_status probe(jw_machine *machine, uint16_t op, uint32_t address, uint32_t value)
{
    put_be(machine->ram + 0x2000, 2, op);
    machine->state.pc = 0x2000;
    machine->state.a[1] = address;
    machine->state.d[0] = value;
    return step(machine, 1);
}

/* Run one step in which `before` instructions (fewer than PER_STEP) lead into
 * the spin at `spin`. The rest of the step alternates between the JR and its
 * slot, which leaves the program counter on one of the two. */
static int reaches_spin(jw_machine *machine, uint32_t before, uint32_t spin)
{
    const int in_slot = (PER_STEP - before) & 1u;
    poke_spin(machine, spin);
    return step(machine, 1) == JW_OK && !machine->state.fault && machine->dsp.go == 1 &&
        machine->dsp.pc == spin + (in_slot ? 2u : 0u) && machine->dsp.slot == (in_slot ? 2u : 0u) &&
        machine->dsp.target == spin;
}

static int arithmetic_vectors(void)
{
    static const struct {
        uint16_t word;
        uint32_t r1, r2, flags_in, result, flags;
    } rows[] = {
        /* ADD R1,R2: the result is in R2. */
        {ADD_(1, 2), 1, 0xffffffffu, 0, 0, Z | C},
        {ADD_(1, 2), 1, 0x7fffffffu, ALL_FLAGS, 0x80000000u, N},
        {ADD_(1, 2), 1, 1, ALL_FLAGS, 2, 0},
        {ADD_(1, 2), 0xffffffffu, 0xffffffffu, 0, 0xfffffffeu, C | N},
        /* SUBQ n,R2: carry is the borrow. */
        {SUBQ_(1, 2), 0, 0, 0, 0xffffffffu, C | N},
        {SUBQ_(1, 2), 0, 1, ALL_FLAGS, 0, Z},
        {SUBQ_(1, 2), 0, 5, ALL_FLAGS, 4, 0},
        {SUBQ_(31, 2), 0, 31, ALL_FLAGS, 0, Z},
        {ADDQ_(1, 2), 0, 0xffffffffu, 0, 0, Z | C},
        {ADDQ_(31, 2), 0, 1, ALL_FLAGS, 32, 0},
        /* The immediate is 1 to 32 (p.101). That an encoded 0 means 32 is an
         * assumption; the manual does not state the encoding. */
        {ADDQ_(0, 2), 0, 10, ALL_FLAGS, 42, 0},
        {SUBQ_(0, 2), 0, 100, ALL_FLAGS, 68, 0},
        {SUBQ_(0, 2), 0, 31, 0, 0xffffffffu, C | N},
        /* BSET and BCLR: the field is the bit number. TRM leaves C undefined;
         * it follows the amended Software Reference V10 pp.91-92, unchecked on
         * hardware. */
        {BSET_(0, 2), 0, 0, ALL_FLAGS, 1, 0},
        {BSET_(31, 2), 0, 0, 0, 0x80000000u, N},
        {BSET_(31, 2), 0, 0, ALL_FLAGS, 0x80000000u, N},
        {BSET_(0, 2), 0, 0, 0, 1, 0},
        {BCLR_(0, 2), 0, 1, ALL_FLAGS, 0, Z},
        {BCLR_(0, 2), 0, 1, 0, 0, Z},
        {BCLR_(6, 2), 0, 0x00f1b240u, ALL_FLAGS, 0x00f1b200u, 0},
        {BCLR_(6, 2), 0, 0x00f1b240u, 0, 0x00f1b200u, 0},
        /* A bit already in its state: the value stays, Z and N still follow. */
        /* C for bit 31 already set: V10 p.92, unchecked on hardware. */
        {BSET_(31, 2), 0, 0x80000001u, Z | C, 0x80000001u, C | N},
        {BCLR_(3, 2), 0, 0, C | N, 0, Z},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = rows[i].r1;
        machine->dsp.r[2] = rows[i].r2;
        machine->dsp.flags = rows[i].flags_in;
        poke(machine, RAM, rows[i].word);
        CHECK(reaches_spin(machine, 1, RAM + 2));
        CHECK(machine->dsp.r[2] == rows[i].result && machine->dsp.r[1] == rows[i].r1);
        CHECK(machine->dsp.flags == rows[i].flags);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* MOVEQ, MOVEI, LOAD, STORE, JR and NOP leave the flags alone. */
static int transfer_vectors(void)
{
    static const uint16_t program[] = {
        0x980a, 0xb100, 0x00f1,     /* MOVEI #$00F1B100,R10: low word first */
        0xa541,                     /* LOAD (R10),R1 */
        0x980b, 0xb800, 0x00f1,     /* MOVEI #$00F1B800,R11 */
        0x8fe2,                     /* MOVEQ #31,R2 */
        0xbd62                      /* STORE R2,(R11) */
    };
    static const uint32_t word_orders[2] = {0x00050005, 0x00040004};
    for (unsigned order = 0; order < 2; ++order) {
        for (uint32_t flags = 0; flags <= ALL_FLAGS; flags += ALL_FLAGS) {
            jw_machine *machine = vector_machine();
            CHECK(machine);
            machine->dsp.data_org = word_orders[order];
            machine->dsp.flags = flags;
            machine->dsp.ram[0x100 / 4] = 0x89abcdefu;
            poke_program(machine, RAM, program, COUNT(program));
            poke(machine, RAM + 2 * (uint32_t)COUNT(program), NOP_);
            /* Five instructions, MOVEI counting as one, and the NOP. */
            CHECK(reaches_spin(machine, 6, RAM + 2 * (uint32_t)COUNT(program) + 2));
            CHECK(machine->dsp.r[10] == 0x00f1b100 && machine->dsp.r[11] == 0x00f1b800);
            CHECK(machine->dsp.r[1] == 0x89abcdefu && machine->dsp.r[2] == 31);
            CHECK(machine->dsp.ram[0x800 / 4] == 31 && machine->dsp.ram[0x100 / 4] == 0x89abcdefu);
            CHECK(machine->dsp.flags == flags);
            jw_machine_destroy(machine);
        }
    }
    return 0;
}

/* The loop of the sum program for N = 3: 3+2+1 and three iterations. */
static int loop_vector(void)
{
    static const uint16_t program[] = {
        0x0022,     /* ADD R1,R2 */
        0x1821,     /* SUBQ #1,R1 */
        0xd7a1,     /* JR NZ,-3 */
        0x0823      /* ADDQ #1,R3 */
    };
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = 3;
    poke_program(machine, RAM, program, COUNT(program));
    poke_spin(machine, RAM + 8);
    CHECK(step(machine, 4) == JW_OK);
    CHECK(machine->dsp.r[1] == 0 && machine->dsp.r[2] == 6 && machine->dsp.r[3] == 3);
    CHECK(machine->dsp.target == RAM + 8 && machine->dsp.go == 1);
    jw_machine_destroy(machine);
    return 0;
}

/* The defined condition codes (p.41). Bit f of `taken` says whether the jump
 * is taken when the flags are f: Z is 1, C is 2 and N is 4. So Z is clear for
 * the flag values in 0x55, C is clear in 0x33 and N is clear in 0x0f. */
static const struct { uint8_t code, taken; } conditions[] = {
    {0, 0xff},
    {1, 0x55}, {2, 0xaa},                   /* NZ, Z */
    {4, 0x33}, {5, 0x11}, {6, 0x22},        /* NC; NC NZ; NC Z */
    {8, 0xcc}, {9, 0x44}, {10, 0x88},       /* C; C NZ; C Z */
    {20, 0x0f}, {21, 0x05}, {22, 0x0a},     /* NN; NN NZ; NN Z */
    {24, 0xf0}, {25, 0x50}, {26, 0xa0},     /* N; N NZ; N Z */
    {31, 0x00}                              /* never */
};

static int condition_vectors(void)
{
    for (unsigned i = 0; i < COUNT(conditions); ++i) {
        for (uint32_t flags = 0; flags <= ALL_FLAGS; ++flags) {
            const int taken = conditions[i].taken >> flags & 1;
            const uint16_t program[] = {
                JR_(conditions[i].code, 2), ADDQ_(1, 3) /* slot */, ADDQ_(1, 1), ADDQ_(1, 2)
            };
            jw_machine *machine = vector_machine();
            CHECK(machine);
            machine->dsp.flags = flags;
            poke_program(machine, RAM, program, COUNT(program));
            CHECK(reaches_spin(machine, taken ? 3 : 4, RAM + 8));
            CHECK(machine->dsp.r[1] == (taken ? 0u : 1u));
            CHECK(machine->dsp.r[2] == 1 && machine->dsp.r[3] == 1);
            jw_machine_destroy(machine);
        }
    }
    return 0;
}

/* JUMP takes the same conditions and delay slot as JR, to an address held in a
 * register, read at the JUMP (pp.40-41). */
static int jump_vectors(void)
{
    for (unsigned i = 0; i < COUNT(conditions); ++i) {
        for (uint32_t flags = 0; flags <= ALL_FLAGS; ++flags) {
            const int taken = conditions[i].taken >> flags & 1;
            const uint16_t program[] = {
                JUMP_(conditions[i].code, 10), ADDQ_(1, 3) /* slot */, ADDQ_(1, 1), ADDQ_(1, 2)
            };
            jw_machine *machine = vector_machine();
            CHECK(machine);
            machine->dsp.flags = flags;
            machine->dsp.r[10] = RAM + 6;
            poke_program(machine, RAM, program, COUNT(program));
            CHECK(reaches_spin(machine, taken ? 3 : 4, RAM + 8));
            CHECK(machine->dsp.r[1] == (taken ? 0u : 1u));
            CHECK(machine->dsp.r[2] == 1 && machine->dsp.r[3] == 1);
            jw_machine_destroy(machine);
        }
    }

    /* The slot changes the register; the jump keeps the value it read. */
    static const uint16_t program[] = {JUMP_(0, 10), ADDQ_(2, 10), ADDQ_(1, 1), ADDQ_(1, 2)};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[10] = RAM + 6;
    poke_program(machine, RAM, program, COUNT(program));
    CHECK(reaches_spin(machine, 3, RAM + 8));
    CHECK(machine->dsp.r[10] == RAM + 8 && !machine->dsp.r[1] && machine->dsp.r[2] == 1);
    jw_machine_destroy(machine);
    return 0;
}

static int offset_vectors(void)
{
    /* +15 words from the instruction after a JR at 0 is 0x20. */
    jw_machine *machine = vector_machine();
    CHECK(machine);
    poke(machine, RAM, 0xd5e0); /* JR +15 */
    poke(machine, RAM + 2, NOP_);
    for (uint32_t at = RAM + 4; at < RAM + 0x20; at += 2) poke(machine, at, ADDQ_(1, 1));
    poke(machine, RAM + 0x20, ADDQ_(1, 2));
    CHECK(reaches_spin(machine, 3, RAM + 0x22));
    CHECK(machine->dsp.r[1] == 0 && machine->dsp.r[2] == 1);
    jw_machine_destroy(machine);

    /* -16 words from the instruction after a JR at 0x40 is 0x22. */
    machine = vector_machine();
    CHECK(machine);
    machine->dsp.pc = RAM + 0x40;
    poke(machine, RAM + 0x40, 0xd600); /* JR -16 */
    poke(machine, RAM + 0x42, NOP_);
    poke(machine, RAM + 0x20, ADDQ_(1, 1)); /* one word before the target */
    poke(machine, RAM + 0x22, ADDQ_(1, 2));
    CHECK(reaches_spin(machine, 3, RAM + 0x24));
    CHECK(machine->dsp.r[1] == 0 && machine->dsp.r[2] == 1);
    jw_machine_destroy(machine);
    return 0;
}

/* The next work step faults, and the call and the machine must show exactly
 * `expected` plus the counted step and the fault record: nothing else changes
 * and no device ticks. `expected` starts as a copy taken before the step, with
 * the effects of whatever ran before the fault. A further call does no work and
 * reset clears the record. */
static int faults_as(jw_machine *machine, jw_machine *expected, uint32_t processor,
                     jw_fault kind, uint32_t pc, uint32_t address, uint32_t opcode, int opcode_valid)
{
    jw_advance_result result;
    ++expected->state.total_steps;
    ++expected->state.virtual_ticks;
    ++expected->state.retired_instructions;
    expected->state.fault = kind;
    expected->state.fault_processor = processor;
    expected->state.fault_pc = pc;
    expected->state.fault_address = address;
    expected->state.fault_opcode = opcode;
    expected->state.fault_opcode_valid = (uint32_t)opcode_valid;
    /* A budget of exactly one step still reports the fault. */
    if (jw_machine_advance(machine, 1, &no_input, &result) != JW_GUEST_FAULT ||
        result.stop_reason != JW_STOP_GUEST_FAULT || result.actual_steps != 1 ||
        result.retired_instructions != 1 || result.video.valid || result.audio.frames ||
        !same_machine(machine, expected))
        return 0;
    if (jw_machine_advance(machine, 1, &no_input, &result) != JW_GUEST_FAULT ||
        result.actual_steps || !same_machine(machine, expected))
        return 0;
    return jw_machine_reset(machine) == JW_OK && machine->state.fault == JW_FAULT_NONE &&
        machine->state.fault_processor == JW_PROCESSOR_68000;
}

/* A jump with a reserved condition stops at the jump and changes no DSP state. */
static int rejects_condition(uint16_t word, uint32_t flags)
{
    static jw_machine expected;
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.flags = flags;
    machine->dsp.r[1] = 0x12345678;
    poke(machine, RAM, word);
    expected = *machine;
    CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_UNSUPPORTED_OPCODE,
                    RAM, RAM, word, 1));
    jw_machine_destroy(machine);
    return 0;
}

static int reserved_conditions(void)
{
    /* Codes 3 and 16. */
    for (uint32_t flags = 0; flags <= ALL_FLAGS; ++flags)
        if (rejects_condition(0xd403, flags) || rejects_condition(0xd410, flags)) return 1;
    /* Every code missing from the table above is reserved. */
    unsigned next = 0, reserved = 0;
    for (unsigned code = 0; code < 32; ++code) {
        if (next < COUNT(conditions) && conditions[next].code == code) { ++next; continue; }
        if (rejects_condition(JR_(code, 2), 0) || rejects_condition(JUMP_(code, 1), 0)) return 1;
        ++reserved;
    }
    CHECK(reserved == 16);
    return 0;
}

/* One DSP instruction at `pc` that faults at once. R1 is `r1` and R2 is 1. The
 * word is placed when `pc` can hold one, and is reported when it was read. */
typedef struct fault_row {
    uint32_t data_org, pc;
    uint16_t word;
    uint32_t r1;
    jw_fault kind;
    uint32_t address;
    int opcode_valid;
} fault_row;

#define ORDERED 0x00050005u
#define END_REGISTER 0xf1a10cu
/* A wrong word order is found before the first fetch. */
#define BAD_ORDER(value) {value, RAM, NOP_, 0, JW_FAULT_STATUS, END_REGISTER, 0}
#define BAD_PC(pc) {ORDERED, pc, NOP_, 0, JW_FAULT_ADDRESS, pc, 0}
#define BAD_WORD(word) {ORDERED, RAM, word, 0, JW_FAULT_UNSUPPORTED_OPCODE, RAM, 1}
/* The fault address is the data address. */
#define BAD_DATA(word, at) {ORDERED, RAM, word, at, JW_FAULT_ADDRESS, at, 1}

static const fault_row fault_rows[] = {
    BAD_ORDER(0x00000005u),
    BAD_ORDER(0x00050000u),
    BAD_ORDER(0x00010001u),
    BAD_PC(RAM + 1u),
    BAD_PC(RAM - 2u),
    BAD_PC(RAM + 0x2000u),
    /* The second immediate word of this MOVEI is past local RAM. */
    {ORDERED, RAM + 0x1ffcu, MOVEI_(5), 0, JW_FAULT_ADDRESS, RAM + 0x1ffcu, 1},
    BAD_WORD(OP(62, 0, 0)),         /* 0xF800 */
    BAD_WORD(OP(57, 0, 1)),         /* 0xE401: NOP with a field set */
    BAD_WORD(OP(38, 1, 0)),         /* 0x9820: MOVEI with reg1 set */
    BAD_DATA(LOAD_(1, 2), 0xf1d000u),  /* one past local RAM */
    BAD_DATA(LOAD_(1, 2), 0x200000u),
    BAD_DATA(LOAD_(1, 2), 0xf1a148u),
    BAD_DATA(LOAD_(1, 2), 0xf1a114u),
    BAD_DATA(STORE_(2, 1), 0xf1d000u), /* one past local RAM */
    BAD_DATA(STORE_(2, 1), 0x200000u),
    BAD_DATA(STORE_(2, 1), 0xf1a150u),
    BAD_DATA(STORE_(2, 1), 0xf1a114u)  /* R2 is 1: only a zero stops the DSP */
};

/* The row, with its fault expected from `processor`. */
static int row_faults_as(const fault_row *row, uint32_t processor)
{
    static jw_machine expected;
    jw_machine *machine = vector_machine();
    int matched;
    if (!machine) return 0;
    machine->dsp.data_org = row->data_org;
    machine->dsp.pc = row->pc;
    machine->dsp.r[1] = row->r1;
    machine->dsp.r[2] = 1;
    if (!(row->pc & 1u) && row->pc - RAM < 0x2000u) poke(machine, row->pc, row->word);
    expected = *machine;
    matched = faults_as(machine, &expected, processor, row->kind, row->pc, row->address,
                        row->opcode_valid ? row->word : 0u, row->opcode_valid);
    jw_machine_destroy(machine);
    return matched;
}

static int dsp_fault_rows(void)
{
    for (unsigned i = 0; i < COUNT(fault_rows); ++i) {
        if (!row_faults_as(&fault_rows[i], JW_PROCESSOR_DSP)) {
            fprintf(stderr, "%s:%d: fault row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    }
    return 0;
}

/* A JR, JUMP, MOVEI or IMULTN after a JR or JUMP, taken or not: the first jump
 * has run, and the slot and its target stay pending. */
static int slot_faults(void)
{
    static const uint16_t jumps[4] = {
        JR_(0, 2), JR_(31, 2), JUMP_(0, 1), JUMP_(31, 1)  /* always, never */
    };
    static const uint16_t seconds[] = {JR_(0, 0), MOVEI_(5), JUMP_(0, 1), IMULTN_(1, 2)};
    static jw_machine expected;
    for (unsigned jump = 0; jump < COUNT(jumps); ++jump) {
        for (unsigned second = 0; second < COUNT(seconds); ++second) {
            jw_machine *machine = vector_machine();
            CHECK(machine);
            machine->dsp.r[1] = RAM + 6;
            poke(machine, RAM, jumps[jump]);
            poke(machine, RAM + 2, seconds[second]);
            expected = *machine;
            expected.dsp.pc = RAM + 2;
            expected.dsp.slot = jump & 1u ? 1u : 2u;
            expected.dsp.target = RAM + 6;
            CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_UNSUPPORTED_OPCODE,
                            RAM + 2, RAM + 2, seconds[second], 1));
            jw_machine_destroy(machine);
        }
    }
    return 0;
}

/* A running timer and video beam, and one serial pair due in this step. */
static void arm_devices(jw_machine *machine)
{
    machine->state.tom.pit0 = 1;
    machine->state.tom.period = machine->state.tom.countdown = 5;
    machine->state.video_mode = 7;
    machine->state.audio_mode = 5;
    machine->state.audio_divider = 0;
    machine->state.audio_phase = 64 - 9;
    machine->devices.audio_restart = 0;
}

static int fault_order(void)
{
    static jw_machine expected;
    jw_advance_result result;
    jw_machine *machine = vector_machine();
    CHECK(machine);
    arm_devices(machine);
    poke_spin(machine, RAM);
    CHECK(jw_machine_advance(machine, 1, &no_input, &result) == JW_OK && result.audio.frames == 1);
    CHECK(machine->state.tom.countdown == 4 && machine->devices.tom_h == 1);
    jw_machine_destroy(machine);

    /* The same step with a bad second instruction keeps the first one and
     * ticks no device: no timer count, beam position or frame. */
    machine = vector_machine();
    CHECK(machine);
    arm_devices(machine);
    poke(machine, RAM, MOVEQ_(7, 4));
    poke(machine, RAM + 2, OP(62, 0, 0));
    expected = *machine;
    expected.dsp.r[4] = 7;
    expected.dsp.pc = RAM + 2;
    CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_UNSUPPORTED_OPCODE,
                    RAM + 2, RAM + 2, OP(62, 0, 0), 1));
    jw_machine_destroy(machine);
    return 0;
}

/* A step that ends on a JR leaves the slot pending; the next step runs the
 * slot and then the target. */
static int slot_across_steps(void)
{
    static const uint16_t tail[] = {JR_(0, 2), ADDQ_(1, 3), ADDQ_(1, 1), ADDQ_(1, 2)};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    for (uint32_t at = RAM; at < RAM + 0x10; at += 2) poke(machine, at, NOP_);
    poke_program(machine, RAM + 0x10, tail, COUNT(tail));
    poke_spin(machine, RAM + 0x18);
    CHECK(step(machine, 1) == JW_OK);
    CHECK(machine->dsp.pc == RAM + 0x12 && machine->dsp.slot == 2 && machine->dsp.target == RAM + 0x16);
    CHECK(machine->dsp.r[3] == 0);
    CHECK(step(machine, 1) == JW_OK);
    CHECK(machine->dsp.r[1] == 0 && machine->dsp.r[2] == 1 && machine->dsp.r[3] == 1);
    jw_machine_destroy(machine);
    return 0;
}

/* A stop stored in the delay slot of a taken JR drops the jump, so a restart
 * runs in sequence. */
static int stop_in_slot(void)
{
    static const uint16_t stop[] = {JR_(0, 2), STORE_(13, 12)};
    static const uint16_t next[] = {ADDQ_(1, 1), ADDQ_(1, 2)};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[12] = 0xf1a114;
    poke_program(machine, RAM, stop, COUNT(stop));
    CHECK(step(machine, 1) == JW_OK && !machine->state.fault);
    CHECK(!machine->dsp.go && !machine->dsp.slot && !machine->dsp.target);
    machine->dsp.pc = RAM + 0x20;
    machine->dsp.go = 1;
    poke_program(machine, RAM + 0x20, next, COUNT(next));
    CHECK(reaches_spin(machine, 2, RAM + 0x24));
    CHECK(machine->dsp.r[1] == 1 && machine->dsp.r[2] == 1);
    jw_machine_destroy(machine);
    return 0;
}

static int polling_guest(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    build_polling(&g);
    CHECK(machine && load(machine, &g));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(ram_long_is(machine, 0x3000, SUM_RESULT) && ram_long_is(machine, 0x3004, SUM_COUNT));
    CHECK(!machine->dsp.go);
    jw_machine_destroy(machine);
    return 0;
}

/* Start the DSP and stop the 68000 with no timer, video or audio. */
static void build_plain_stop(guest *g)
{
    memset(g, 0, sizeof(*g));
    emit_start(g);
    emit(g, 0x4e72); emit(g, 0x2700);             /* STOP #$2700 */
}

/* The 68000 stops and the timer wakes it until DSPGO is clear. */
static void build_timer_woken(guest *g)
{
    size_t vector;
    memset(g, 0, sizeof(*g));
    vector = g->count + 2;                        /* handler address, set below */
    emit_move_long(g, 0, 0x100);
    emit(g, 0x33fc); emit(g, 999); emit_long(g, 0xf00050);  /* PIT0 */
    emit(g, 0x33fc); emit(g, 0); emit_long(g, 0xf00052);    /* PIT1 */
    emit(g, 0x33fc); emit(g, 8); emit_long(g, 0xf000e0);    /* INT1: timer */
    emit_start(g);
    emit(g, 0x4e72); emit(g, 0x2000);             /* STOP #$2000 */
    emit(g, 0x60fa);                              /* BRA.S to the STOP */

    put_be(g->bytes + 32 + vector, 4, CODE_BASE + (uint32_t)g->count);
    emit(g, 0x33fc); emit(g, 0x0808); emit_long(g, 0xf000e0); /* acknowledge */
    emit(g, 0x33fc); emit(g, 0); emit_long(g, 0xf000e2);
    emit(g, 0x2039); emit_long(g, 0xf1a114);      /* MOVE.L D_CTRL,D0 */
    emit(g, 0x0c80); emit_long(g, 0x2000);        /* CMPI.L #$2000,D0 */
    emit(g, 0x6620);                              /* BNE.S to the RTE */
    emit(g, 0x33fc); emit(g, 0); emit_long(g, 0xf00050);     /* timer off */
    emit_copy_long(g, 0xf1b104, 0x3000);
    emit_copy_long(g, 0xf1b108, 0x3004);
    emit(g, 0x4e72); emit(g, 0x2700);             /* STOP #$2700 */
    emit(g, 0x4e73);                              /* RTE */
}

static int dsp_results(const jw_machine *machine)
{
    return !machine->dsp.go && machine->dsp.ram[0x104 / 4] == SUM_RESULT &&
        machine->dsp.ram[0x108 / 4] == SUM_COUNT;
}

static int ram_results(const jw_machine *machine)
{
    return ram_long_is(machine, 0x3000, SUM_RESULT) && ram_long_is(machine, 0x3004, SUM_COUNT);
}

static int stopped_guests(void)
{
    static guest g;
    jw_state state;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    build_plain_stop(&g);
    CHECK(machine && load(machine, &g));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(jw_machine_inspect(machine, &state) == JW_OK && state.idle_ticks > 0);
    CHECK(dsp_results(machine));

    build_timer_woken(&g);
    CHECK(load(machine, &g));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    /* Few instructions retired, so the DSP ran while the 68000 was stopped. */
    CHECK(state.retired_instructions < 100 && state.interrupt_entries > 0);
    CHECK(ram_results(machine) && dsp_results(machine));
    jw_machine_destroy(machine);
    return 0;
}

/* The guest's code as a cartridge, entered without the console's boot code. */
static int load_handoff(jw_machine *machine, uint8_t *image, const guest *g)
{
    const uint32_t sp = 0x1000;
    uint8_t *ram = image + JW_HANDOFF_HEADER_BYTES;
    uint8_t *rom = ram + JW_ARENA_BYTES;
    memcpy(image, "JWH1", 4);
    put_be(image + 64, 4, sp);
    put_be(image + 72, 4, JW_HANDOFF_ROM_BASE);
    put_be(image + 76, 4, 0x2700);
    put_be(ram, 4, sp);
    put_be(ram + 4, 4, JW_HANDOFF_ROM_BASE);
    memcpy(rom, g->bytes + 32, g->count);
    return jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK;
}

/* The polling program as cartridge code. Only that code sets up the DSP. */
static int handoff_guest(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    uint8_t *image = calloc(1, JW_HANDOFF_CONTENT_BYTES);
    CHECK(machine && image);
    build_polling(&g);
    CHECK(load_handoff(machine, image, &g));
    CHECK(machine->dsp.data_org == 0);
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(ram_results(machine) && dsp_results(machine));
    free(image);
    jw_machine_destroy(machine);
    return 0;
}

/* A cartridge program that starts the DSP without writing D_END faults in the
 * step of the start write, and that 68000 instruction stays retired. */
static int handoff_without_order(void)
{
    static guest g;
    static jw_machine expected;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    uint8_t *image = calloc(1, JW_HANDOFF_CONTENT_BYTES);
    CHECK(machine && image);
    memset(&g, 0, sizeof(g));
    emit_move_long(&g, RAM, 0xf1a110);
    emit_move_long(&g, 1, 0xf1a114);
    CHECK(load_handoff(machine, image, &g));
    CHECK(step(machine, 1) == JW_OK);
    expected = *machine;
    expected.state.pc += 10;
    expected.dsp.go = 1;
    CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_STATUS, RAM, END_REGISTER, 0, 0));
    free(image);
    jw_machine_destroy(machine);
    return 0;
}

static int budgets_agree(void)
{
    static guest g;
    static const uint32_t budgets[3] = {1, 2, 7};
    void (*const builders[2])(guest *) = {build_polling, build_timer_woken};
    for (unsigned which = 0; which < 2; ++which) {
        jw_machine *reference = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
        jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
        builders[which](&g);
        CHECK(reference && machine && load(reference, &g));
        CHECK(run_to_waiting(reference, JW_MAX_WORK_STEPS) && ram_results(reference));
        for (unsigned i = 0; i < COUNT(budgets); ++i) {
            CHECK(load(machine, &g));
            /* A second load starts from the same machine as a first one. */
            CHECK(run_to_waiting(machine, budgets[i]));
            CHECK(same_machine(machine, reference));
        }
        jw_machine_destroy(machine);
        jw_machine_destroy(reference);
    }
    return 0;
}

static int interleaved_instances(void)
{
    static guest first, second;
    jw_machine *a = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_machine *b = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_advance_result result;
    int waiting_a = 0, waiting_b = 0;
    build_polling(&first);
    build_timer_woken(&second);
    CHECK(a && b && load(a, &first) && load(b, &second));
    for (unsigned call = 0; call < 100000 && !(waiting_a && waiting_b); ++call) {
        CHECK(jw_machine_advance(a, 7, &no_input, &result) == JW_OK);
        waiting_a = result.stop_reason == JW_STOP_WAITING;
        CHECK(jw_machine_advance(b, 7, &no_input, &result) == JW_OK);
        waiting_b = result.stop_reason == JW_STOP_WAITING;
    }
    CHECK(waiting_a && waiting_b && ram_results(a) && ram_results(b));
    jw_machine_destroy(a);
    jw_machine_destroy(b);
    return 0;
}

/* The probe faults at `address` and changes nothing but the fault record. The
 * record is cleared again for the next probe. */
static int refused(jw_machine *machine, uint16_t op, uint32_t address, uint32_t value)
{
    static jw_machine before;
    put_be(machine->ram + 0x2000, 2, op);
    machine->state.pc = 0x2000;
    machine->state.a[1] = address;
    machine->state.d[0] = value;
    before = *machine;
    if (step(machine, 1) != JW_GUEST_FAULT || machine->state.fault != JW_FAULT_ADDRESS ||
        machine->state.fault_address != address ||
        machine->state.fault_processor != JW_PROCESSOR_68000)
        return 0;
    before.state.fault = machine->state.fault;
    before.state.fault_pc = machine->state.fault_pc;
    before.state.fault_address = machine->state.fault_address;
    before.state.fault_opcode = machine->state.fault_opcode;
    before.state.fault_opcode_valid = machine->state.fault_opcode_valid;
    if (!same_machine(machine, &before)) return 0;
    machine->state.fault = 0;
    return 1;
}

/* An accepted D_END write changes only the stored register. Call the gate and
 * the store directly: a stepped probe would advance the 68000 and run the DSP,
 * so full-state comparison belongs to this pair, never across a step. */
static int end_write_atomic(jw_machine *machine, uint32_t value)
{
    static jw_machine before;
    jw_state candidate = machine->state;
    before = *machine;
    if (!jw_devices_writable(machine, 0xf1a10c, 4, value)) return 0;
    jw_devices_write(machine, &candidate, 0xf1a10c, 4, value);
    if (machine->dsp.data_org != value) return 0;
    before.dsp.data_org = value;
    return same_machine(machine, &before);
}

static int access_while_running(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    poke_spin(machine, RAM);
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a110, DATA));
    /* Word, byte and unaligned writes to D_END still fault while running. */
    CHECK(refused(machine, PROBE_WRITE_WORD, 0xf1a10c, 0x0005));
    CHECK(refused(machine, PROBE_WRITE_BYTE, 0xf1a10c, 0x05));
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a10e, 0x00050005));
    /* The 68000 may write D_END while the DSP runs. The value is stored and
     * checked at the next fetch, so a BIG_INSTR-set value leaves the DSP in
     * its spin. */
    CHECK(probe(machine, PROBE_WRITE_LONG, 0xf1a10c, 0x00040004) == JW_OK);
    CHECK(machine->dsp.data_org == 0x00040004 && machine->dsp.go == 1 && !machine->state.fault);
    CHECK(machine->dsp.pc == RAM + 2 && machine->dsp.slot == 2 && machine->dsp.target == RAM);
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a100, 0));
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a114, 0));
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a114, 1));
    CHECK(probe(machine, PROBE_WRITE_LONG, DATA, 0x13572468) == JW_OK);
    CHECK(probe(machine, PROBE_READ_LONG, DATA, 0) == JW_OK && machine->state.d[0] == 0x13572468);
    CHECK(probe(machine, PROBE_READ_LONG, 0xf1a114, 0) == JW_OK && machine->state.d[0] == 0x2001);
    CHECK(machine->dsp.go == 1 && !machine->state.fault);
    jw_machine_destroy(machine);
    return 0;
}

static int access_while_idle(void)
{
    static jw_risc before;
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.go = 0;
    CHECK(probe(machine, PROBE_READ_LONG, 0xf1a114, 0) == JW_OK && machine->state.d[0] == 0x2000);
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a114, 2));
    CHECK(refused(machine, PROBE_WRITE_WORD, 0xf1a114, 0));
    CHECK(refused(machine, PROBE_READ_WORD, 0xf1a114, 0));
    CHECK(refused(machine, PROBE_READ_LONG, 0xf1a110, 0));
    /* Word, byte and unaligned writes to D_END fault while stopped too. */
    CHECK(refused(machine, PROBE_WRITE_WORD, 0xf1a10c, 0x0005));
    CHECK(refused(machine, PROBE_WRITE_BYTE, 0xf1a10c, 0x05));
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a10e, 0x00050005));
    /* The long D_END write is accepted while stopped as well. */
    CHECK(probe(machine, PROBE_WRITE_LONG, 0xf1a10c, 0x00040004) == JW_OK);
    CHECK(machine->dsp.data_org == 0x00040004 && machine->dsp.go == 0 && !machine->state.fault);
    CHECK(refused(machine, PROBE_READ_LONG, 0xf1a100, 0));
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf1a100, 1));
    /* The stop write changes no DSP state. */
    machine->dsp.pc = DATA;
    machine->dsp.r[1] = 5;
    before = machine->dsp;
    CHECK(probe(machine, PROBE_WRITE_LONG, 0xf1a114, 0) == JW_OK);
    CHECK(!memcmp(&before, &machine->dsp, sizeof(before)));
    /* A zero written to the flags clears them, IMASK and the enable. It has no
     * latch clear bit set, so a latched interrupt stays. */
    machine->dsp.flags = ALL_FLAGS;
    machine->dsp.imask = machine->dsp.enable = machine->dsp.latch = 1;
    CHECK(probe(machine, PROBE_WRITE_LONG, 0xf1a100, 0) == JW_OK && machine->dsp.flags == 0);
    CHECK(!machine->dsp.imask && !machine->dsp.enable && machine->dsp.latch == 1);
    jw_machine_destroy(machine);
    return 0;
}

/* The gate accepts a running D_END write whatever the value; the store changes
 * only dsp.data_org and leaves the run flag, program counter and spin alone. */
static int end_write_while_running(void)
{
    static const uint32_t values[] = {0x00040004u, 0x00050005u, 0x00010005u, 0x00050001u};
    for (unsigned i = 0; i < COUNT(values); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        const uint32_t pc = machine->dsp.pc, slot = machine->dsp.slot, target = machine->dsp.target;
        CHECK(end_write_atomic(machine, values[i]));
        CHECK(machine->dsp.go == 1 && machine->dsp.pc == pc && machine->dsp.slot == slot &&
              machine->dsp.target == target);
        jw_machine_destroy(machine);
    }
    jw_machine *machine = vector_machine();
    CHECK(machine);
    poke_spin(machine, RAM);
    CHECK(probe(machine, PROBE_WRITE_LONG, 0xf1a10c, 0x00040004) == JW_OK);
    CHECK(machine->dsp.go == 1 && !machine->state.fault);
    jw_machine_destroy(machine);
    return 0;
}

/* A value that clears BIG_INSTR in either half is accepted by the gate and
 * faults the DSP at its next fetch; the run flag stays set. */
static int end_write_big_instr_clear(void)
{
    static const uint32_t values[] = {0x00050001u, 0x00010005u};
    for (unsigned i = 0; i < COUNT(values); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        poke_spin(machine, RAM);
        CHECK(probe(machine, PROBE_WRITE_LONG, 0xf1a10c, values[i]) == JW_GUEST_FAULT);
        CHECK(machine->state.fault == JW_FAULT_STATUS);
        CHECK(machine->state.fault_address == 0xf1a10c);
        CHECK(machine->state.fault_processor == JW_PROCESSOR_DSP);
        CHECK(!machine->state.fault_opcode_valid);
        CHECK(machine->dsp.data_org == values[i] && machine->dsp.go == 1);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* Writing SCLK or SMODE leaves a latched interrupt. SMODE 5 enables neither
 * edge, so nothing latches it again. */
static int latch_across_serial_writes(void)
{
    static const struct { uint32_t address, value; } writes[] = {{0xf1a150, 19}, {0xf1a154, 0x05}};
    for (unsigned i = 0; i < COUNT(writes); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.go = 0;
        machine->dsp.latch = 1;
        CHECK(probe(machine, PROBE_WRITE_LONG, writes[i].address, writes[i].value) == JW_OK);
        CHECK(probe(machine, PROBE_READ_LONG, 0xf1a114, 0) == JW_OK && machine->state.d[0] == 0x2080);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* A stopped DSP keeps its registers and needs a new program counter. Reset and
 * load clear it. */
static int restart_reset_and_load(void)
{
    static guest g;
    static const jw_risc zero = {0};
    uint32_t registers[32];
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    build_polling(&g);
    CHECK(machine && load(machine, &g) && run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(machine->dsp.r[2] == SUM_RESULT && machine->dsp.r[3] == SUM_COUNT && !machine->dsp.pc);
    memcpy(registers, machine->dsp.r, sizeof(registers));
    machine->state.stopped = 0;
    CHECK(probe(machine, PROBE_WRITE_LONG, 0xf1a114, 1) == JW_GUEST_FAULT);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS && machine->state.fault_pc == 0 &&
          machine->state.fault_address == 0 && !machine->state.fault_opcode_valid);
    CHECK(!memcmp(registers, machine->dsp.r, sizeof(registers)));
    CHECK(jw_machine_reset(machine) == JW_OK && !memcmp(&machine->dsp, &zero, sizeof(zero)));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS) && ram_results(machine));
    CHECK(load(machine, &g) && !memcmp(&machine->dsp, &zero, sizeof(zero)));
    jw_machine_destroy(machine);
    return 0;
}

/* Profiles 1 to 4 have no DSP: profiles 2 to 4 accept and discard the stop
 * write, profile 1 refuses it and all four refuse a start. */
static int earlier_profiles(void)
{
    for (uint32_t profile = 1; profile < JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; ++profile) {
        jw_machine *machine = create(profile);
        CHECK(machine);
        CHECK(jw_devices_writable(machine, 0xf1a114, 4, 0) == (profile != 1));
        CHECK(!jw_devices_writable(machine, 0xf1a114, 4, 1));
        CHECK(!jw_devices_writable(machine, 0xf1a110, 4, RAM));
        CHECK(!jw_devices_writable(machine, RAM, 4, 1));
        /* They also refuse a sign-extended sample. */
        CHECK(!jw_devices_writable(machine, 0xf1a148, 4, 0xffff8000u));
        if (profile != 1) {
            jw_devices_write(machine, &machine->state, 0xf1a114, 4, 0);
            CHECK(machine->dsp.go == 0);
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

/* DSP code for the sound-interrupt guest, assembled here word by word. */
typedef struct dsp_code {
    uint16_t words[64];
    size_t count;
} dsp_code;

static void dsp_word(dsp_code *code, uint16_t word)
{
    code->words[code->count++] = word;
}

static void dsp_movei(dsp_code *code, uint32_t value, unsigned rd)
{
    dsp_word(code, MOVEI_(rd));
    dsp_word(code, (uint16_t)value);        /* low word first */
    dsp_word(code, (uint16_t)(value >> 16));
}

/* The 68000 copies the code to DSP RAM, one MOVE.L per long. */
static void emit_dsp_code(guest *g, const dsp_code *code, uint32_t address)
{
    for (size_t i = 0; i < code->count; i += 2) {
        const uint32_t low = i + 1 < code->count ? code->words[i + 1] : NOP_;
        emit_move_long(g, (uint32_t)code->words[i] << 16 | low, address + 2 * (uint32_t)i);
    }
}

#define SOUND_MAIN (RAM + 0x100u)

/* The sound interrupt's handler writes a constant pair and returns the way the
 * manual shows: it adds 2 to the address on the stack (pp.38-39). The main
 * program only enables the interrupt and loops. Returns the number of 68000
 * instructions up to and including the SMODE write. */
static uint32_t build_sound(guest *g)
{
    dsp_code handler = {{0}, 0}, main_code = {{0}, 0};

    dsp_word(&handler, LOAD_(31, 28));
    dsp_word(&handler, ADDQ_(2, 28));
    dsp_word(&handler, ADDQ_(4, 31));
    dsp_movei(&handler, 0xf1a14c, 2);
    dsp_movei(&handler, 0xf1a148, 3);
    dsp_movei(&handler, 0xffffe000, 4);
    dsp_movei(&handler, 0x00001000, 5);
    dsp_word(&handler, STORE_(4, 2));
    dsp_word(&handler, STORE_(5, 3));
    dsp_movei(&handler, 0xf1a100, 30);
    dsp_movei(&handler, 0x420, 29);
    dsp_word(&handler, JUMP_(0, 28));
    dsp_word(&handler, STORE_(29, 30));     /* delay slot: acknowledge, unmask */

    dsp_movei(&main_code, 0xf1b800, 31);
    dsp_movei(&main_code, 0xf1a100, 10);
    dsp_movei(&main_code, 0x420, 29);       /* enable and latch clear */
    dsp_word(&main_code, STORE_(29, 10));
    dsp_word(&main_code, JR_(0, -1));
    dsp_word(&main_code, NOP_);

    memset(g, 0, sizeof(*g));
    emit_dsp_code(g, &handler, HANDLER);
    emit_dsp_code(g, &main_code, SOUND_MAIN);
    emit_move_long(g, 19, 0xf1a150);
    emit_move_long(g, 0x00050005, 0xf1a10c);
    emit_move_long(g, SOUND_MAIN, 0xf1a110);
    emit_move_long(g, 1, 0xf1a114);
    emit_move_long(g, 0x15, 0xf1a154);      /* transmit, interrupt on the falling edge */
    const uint32_t instructions = (uint32_t)(g->count / 10);
    emit(g, 0x4e72); emit(g, 0x2700);       /* STOP #$2700 */
    return instructions;
}

/* A pair takes 1280 system clocks at SCLK 19, so pair m is complete ceil(1280m/9)
 * steps after the SMODE write. The handler runs after pair 1, and what it writes
 * after a pair is heard in the next one. F1A148 is the right channel. */
static int sound_interrupt_guest(void)
{
    static const uint32_t after[4] = {143, 285, 427, 569};
    static guest g;
    jw_advance_result result;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    const uint32_t start = build_sound(&g);
    CHECK(machine && load(machine, &g));
    for (unsigned m = 0; m < 4; ++m) {
        CHECK(jw_machine_advance(machine, 1000, &no_input, &result) == JW_OK);
        CHECK(result.stop_reason == JW_STOP_OUTPUT && result.audio.frames == 1);
        CHECK(machine->state.total_steps == start + after[m]);
        CHECK(result.audio.rate_numerator == 26590906 && result.audio.rate_denominator == 1280);
        CHECK(result.audio.samples[0] == (m ? -8192 : 0));
        CHECK(result.audio.samples[1] == (m ? 4096 : 0));
    }
    CHECK(!machine->state.fault && machine->dsp.go);
    CHECK(!machine->state.interrupt_entries);
    jw_machine_destroy(machine);
    return 0;
}

/* One step just short of a serial edge at SCLK 0: 64 system clocks per pair,
 * the rising edge at 32 and the falling edge at 64. The DSP is stopped, so only
 * the latch and D_CTRL show the edge. */
static int latch_edges(void)
{
    static const struct { uint32_t mode, rising, falling; } rows[] = {
        {0x05, 0, 0}, {0x0d, 1, 0}, {0x15, 0, 1}, {0x25, 1, 1}
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        for (unsigned edge = 0; edge < 2; ++edge) {
            const uint32_t latched = edge ? rows[i].falling : rows[i].rising;
            jw_machine *machine = vector_machine();
            CHECK(machine);
            machine->dsp.go = 0;
            machine->state.audio_mode = rows[i].mode;
            machine->state.audio_phase = (edge ? 64u : 32u) - 9u;
            CHECK(step(machine, 1) == JW_OK && machine->dsp.latch == latched);
            CHECK(probe(machine, PROBE_READ_LONG, 0xf1a114, 0) == JW_OK &&
                  machine->state.d[0] == (latched ? 0x2080u : 0x2000u));
            jw_machine_destroy(machine);
        }
    }
    return 0;
}

static int flags_register(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    /* Z, C, N, IMASK and the enable read back; the latch clear bit reads 0. */
    machine->dsp.flags = ALL_FLAGS;
    machine->dsp.imask = machine->dsp.enable = machine->dsp.latch = 1;
    machine->dsp.r[1] = 0xf1a100;
    poke(machine, RAM, LOAD_(1, 2));
    CHECK(reaches_spin(machine, 1, RAM + 2));
    CHECK(machine->dsp.r[2] == 0x2f);
    jw_machine_destroy(machine);

    static const struct {
        uint32_t value, imask_before, flags, imask, enable, latch;
    } rows[] = {
        {0x008, 0, 0, 0, 0, 1},   /* a 1 does not set IMASK */
        {0x008, 1, 0, 1, 0, 1},   /* nor clear it */
        {0x000, 1, 0, 0, 0, 1},   /* a 0 clears it */
        {0x02f, 1, 7, 1, 1, 1},   /* without bit 10 the latch stays */
        {0x42f, 1, 7, 1, 1, 0},
        {0x420, 0, 0, 0, 1, 0},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        machine = vector_machine();
        CHECK(machine);
        machine->dsp.imask = rows[i].imask_before;
        machine->dsp.latch = 1;
        machine->dsp.r[1] = 0xf1a100;
        machine->dsp.r[2] = rows[i].value;
        poke(machine, RAM, STORE_(2, 1));
        CHECK(reaches_spin(machine, 1, RAM + 2));
        CHECK(machine->dsp.flags == rows[i].flags && machine->dsp.imask == rows[i].imask);
        CHECK(machine->dsp.enable == rows[i].enable && machine->dsp.latch == rows[i].latch);
        jw_machine_destroy(machine);
    }

    /* Any other bit, alone or beside accepted ones, changes nothing. */
    unsigned refused_bits = 0;
    for (unsigned bit = 0; bit < 32; ++bit) {
        if (0x442fu >> bit & 1u) continue;
        const fault_row alone = BAD_DATA(STORE_(2, 1), 0xf1a100u);
        static jw_machine expected;
        for (uint32_t beside = 0; beside <= 0x442fu; beside += 0x442fu) {
            machine = vector_machine();
            CHECK(machine);
            machine->dsp.imask = machine->dsp.latch = 1;
            machine->dsp.r[1] = alone.r1;
            machine->dsp.r[2] = beside | UINT32_C(1) << bit;
            poke(machine, RAM, alone.word);
            expected = *machine;
            CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_ADDRESS,
                            RAM, alone.address, alone.word, 1));
            jw_machine_destroy(machine);
        }
        ++refused_bits;
    }
    CHECK(refused_bits == 25);
    return 0;
}

#define MAIN_CODE (RAM + 0x100u)
#define STACK_TOP (RAM + 0x900u)

/* A running DSP with the sound interrupt enabled, `count` words at MAIN_CODE
 * after `adds` ADDQs, and a spin at the vector. */
static jw_machine *interrupt_machine(unsigned adds, const uint16_t *tail, size_t count)
{
    jw_machine *machine = vector_machine();
    if (!machine) return NULL;
    machine->dsp.pc = MAIN_CODE;
    machine->dsp.enable = 1;
    machine->dsp.r[31] = STACK_TOP;
    for (unsigned i = 0; i < adds; ++i) poke(machine, MAIN_CODE + 2 * i, ADDQ_(1, 1));
    poke_program(machine, MAIN_CODE + 2 * adds, tail, count);
    poke_spin(machine, HANDLER);
    return machine;
}

/* The entry ran and the handler spins with the latch still set. */
static int entered(const jw_machine *machine, uint32_t pushed)
{
    return !machine->state.fault && machine->dsp.imask == 1 && machine->dsp.latch == 1 &&
        machine->dsp.r[31] == STACK_TOP - 4u &&
        machine->dsp.ram[(STACK_TOP - 4u - RAM) / 4u] == pushed &&
        (machine->dsp.pc == HANDLER || machine->dsp.pc == HANDLER + 2u);
}

/* The latch is set between two steps, so the entry follows the ninth
 * instruction, or its delay slot. */
static int entry_address(void)
{
    static const uint16_t sequential[] = {ADDQ_(1, 1), ADDQ_(1, 1)};
    static const uint16_t movei[] = {MOVEI_(5), 0x1234, 0x5678, ADDQ_(1, 1)};
    static const uint16_t taken[] = {JUMP_(0, 10), ADDQ_(1, 3)};
    static const uint16_t untaken[] = {JUMP_(31, 10), ADDQ_(1, 3), ADDQ_(1, 1)};
    static const uint16_t relative[] = {JR_(0, 2), ADDQ_(1, 3)};
    const struct {
        const uint16_t *tail;
        size_t count;
        uint32_t pushed, slot_runs;
    } rows[] = {
        /* The last executed address. */
        {sequential, COUNT(sequential), MAIN_CODE + 0x10, 0},
        /* MOVEI's last word. */
        {movei, COUNT(movei), MAIN_CODE + 0x14, 0},
        /* The target minus 2, after the slot has run. */
        {taken, COUNT(taken), RAM + 0x23e, 1},
        /* The slot address. */
        {untaken, COUNT(untaken), MAIN_CODE + 0x12, 1},
        /* The same through JR: the target is 2 words past its next instruction. */
        {relative, COUNT(relative), MAIN_CODE + 0x14, 1},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = interrupt_machine(8, rows[i].tail, rows[i].count);
        CHECK(machine);
        machine->dsp.r[10] = RAM + 0x240;
        CHECK(step(machine, 1) == JW_OK && !machine->dsp.imask);
        CHECK((machine->dsp.slot != 0) == (rows[i].slot_runs != 0));
        machine->dsp.latch = 1;
        CHECK(step(machine, 1) == JW_OK);
        if (!entered(machine, rows[i].pushed)) {
            fprintf(stderr, "%s:%d: entry row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        CHECK(machine->dsp.r[3] == rows[i].slot_runs);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* Entry uses one of the step's instructions, so one fewer handler instruction
 * runs in that step. */
static int entry_uses_an_instruction(void)
{
    jw_machine *machine = interrupt_machine(0, NULL, 0);
    CHECK(machine);
    for (unsigned i = 0; i < PER_STEP + 1u; ++i) poke(machine, HANDLER + 2u * i, ADDQ_(1, 5));
    machine->dsp.latch = 1;
    CHECK(step(machine, 1) == JW_OK && !machine->state.fault);
    CHECK(machine->dsp.r[5] == PER_STEP - 1u);
    jw_machine_destroy(machine);
    return 0;
}

/* IMASK or a clear enable holds the interrupt off, and the latch stays. */
static int entry_held_off(void)
{
    for (unsigned masked = 0; masked < 2; ++masked) {
        jw_machine *machine = interrupt_machine(0, NULL, 0);
        CHECK(machine);
        poke_spin(machine, MAIN_CODE);
        machine->dsp.imask = masked;
        machine->dsp.enable = masked;
        machine->dsp.latch = 1;
        CHECK(step(machine, 2) == JW_OK && !machine->state.fault);
        CHECK(machine->dsp.latch == 1 && machine->dsp.r[31] == STACK_TOP);
        CHECK(machine->dsp.pc - MAIN_CODE <= 2u && !machine->dsp.ram[(STACK_TOP - 4u - RAM) / 4u]);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* A stack outside local RAM or misaligned faults before any state changes. */
static int entry_stack_faults(void)
{
    static const uint32_t stacks[] = {RAM, RAM + 0x2004, RAM + 0x802, 0, 2};
    static jw_machine expected;
    for (unsigned i = 0; i < COUNT(stacks); ++i) {
        jw_machine *machine = interrupt_machine(0, NULL, 0);
        CHECK(machine);
        machine->dsp.latch = 1;
        machine->dsp.r[31] = stacks[i];
        expected = *machine;
        CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_ADDRESS,
                        MAIN_CODE, stacks[i] - 4u, 0, 0));
        jw_machine_destroy(machine);
    }
    return 0;
}

/* A bad program counter faults before a latched interrupt is taken. */
static int entry_pc_faults(void)
{
    static const uint32_t counters[] = {0, MAIN_CODE + 1u, RAM - 2u, RAM + 0x2000u};
    static jw_machine expected;
    for (unsigned i = 0; i < COUNT(counters); ++i) {
        jw_machine *machine = interrupt_machine(0, NULL, 0);
        CHECK(machine);
        machine->dsp.latch = 1;
        machine->dsp.pc = counters[i];
        expected = *machine;
        CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_ADDRESS,
                        counters[i], counters[i], 0, 0));
        jw_machine_destroy(machine);
    }
    return 0;
}

/* A handler that stops the DSP leaves IMASK set. */
static int stop_in_handler(void)
{
    jw_machine *machine = interrupt_machine(0, NULL, 0);
    CHECK(machine);
    poke(machine, HANDLER, STORE_(13, 12));
    machine->dsp.r[12] = 0xf1a114;
    machine->dsp.latch = 1;
    CHECK(step(machine, 1) == JW_OK && !machine->state.fault);
    CHECK(!machine->dsp.go && machine->dsp.imask == 1 && machine->dsp.latch == 1);
    jw_machine_destroy(machine);
    return 0;
}

/* DSP stores to the transmit words: the low 16 bits are held, and a later
 * store replaces a word that has not been transferred yet. */
static int transmit_stores(void)
{
    for (unsigned channel = 0; channel < 2; ++channel) {
        const uint32_t address = channel ? 0xf1a14c : 0xf1a148;
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = address;
        machine->dsp.r[2] = 0xffff8000u;
        poke(machine, RAM, STORE_(2, 1));
        CHECK(reaches_spin(machine, 1, RAM + 2));
        CHECK(machine->devices.tx[channel] == 0x8000 && !machine->devices.tx[!channel]);
        machine->dsp.go = 0;
        CHECK(probe(machine, PROBE_WRITE_LONG, address, 0xffffc000u) == JW_OK);
        CHECK(machine->devices.tx[channel] == 0xc000);
        jw_machine_destroy(machine);

        machine = vector_machine();
        CHECK(machine);
        machine->state.audio_mode = 5;
        machine->devices.unconsumed[channel] = 1;
        machine->dsp.r[1] = address;
        machine->dsp.r[2] = 5;
        poke(machine, RAM, STORE_(2, 1));
        CHECK(reaches_spin(machine, 1, RAM + 2));
        CHECK(machine->devices.tx[channel] == 5 && machine->devices.unconsumed[channel] == 1);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* IMULTN, IMACN and RESMAC. Only the signed low 16 bits of each operand are
 * multiplied. RESMAC directly after IMULTN tests emulator policy: the Technical
 * Reference Manual allows it (p.40), the amended Software Reference V10 (p.48)
 * only an IMACN there. IMULTN's C is bit 31 of the second operand, V10 p.93,
 * unchecked on hardware. */
static int multiply_vectors(void)
{
    static const struct { uint32_t a, b, product, flags; } rows[] = {
        {0x8000, 0x8000, 0x40000000u, 0},             /* -32768 squared */
        {0x1234ffffu, 0x00007fffu, 0xffff8001u, N},   /* -1 times 32767 */
        {0x7fff, 0x7fff, 0x3fff0001u, 0},
        {0xffff0000u, 0x1234, 0, Z},
        {0x00010003u, 0xabcd0005u, 15, C},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        for (uint32_t flags = 0; flags <= ALL_FLAGS; flags += ALL_FLAGS) {
            static const uint16_t program[] = {IMULTN_(1, 2), RESMAC_(3)};
            jw_machine *machine = vector_machine();
            CHECK(machine);
            machine->dsp.r[1] = rows[i].a;
            machine->dsp.r[2] = rows[i].b;
            machine->dsp.flags = flags;
            poke_program(machine, RAM, program, COUNT(program));
            CHECK(reaches_spin(machine, 2, RAM + 4));
            CHECK(machine->dsp.r[1] == rows[i].a && machine->dsp.r[2] == rows[i].b);
            CHECK(machine->dsp.r[3] == rows[i].product && machine->dsp.flags == rows[i].flags);
            CHECK(!machine->dsp.mac);
            jw_machine_destroy(machine);
        }
    }

    /* Four times 0x40000000 wraps to 0, then -1 times 32767 is added. IMACN and
     * RESMAC leave the flags of the IMULTN. */
    static const uint16_t program[] = {
        IMULTN_(1, 1), IMACN_(1, 1), IMACN_(1, 1), IMACN_(1, 1), RESMAC_(3),
        IMULTN_(1, 1), IMACN_(1, 1), IMACN_(1, 1), IMACN_(1, 1), IMACN_(4, 5), RESMAC_(6)
    };
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = 0x8000;
    machine->dsp.r[3] = 1;
    machine->dsp.r[4] = 0xffff;
    machine->dsp.r[5] = 0x7fff;
    machine->dsp.flags = ALL_FLAGS;
    poke_program(machine, RAM, program, COUNT(program));
    poke_spin(machine, RAM + 2 * (uint32_t)COUNT(program));
    CHECK(step(machine, 2) == JW_OK && !machine->state.fault);
    CHECK(machine->dsp.r[3] == 0 && machine->dsp.r[6] == 0xffff8001u);
    CHECK(machine->dsp.r[1] == 0x8000 && machine->dsp.r[5] == 0x7fff);
    CHECK(machine->dsp.flags == 0 && !machine->dsp.mac);
    jw_machine_destroy(machine);
    return 0;
}

/* The next step runs `word` with a group open or closed and must fault there. */
static int rejects_sequence(uint16_t word, int open)
{
    static jw_machine expected;
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = 3;
    machine->dsp.r[2] = 5;
    machine->dsp.r[12] = 0xf1a114;          /* a zero stored here would stop */
    poke(machine, RAM, IMULTN_(1, 2));
    poke(machine, RAM + 2, open ? word : RESMAC_(3));
    poke(machine, RAM + 4, word);
    const uint32_t at = open ? RAM + 2 : RAM + 4;
    expected = *machine;
    expected.dsp.pc = at;
    expected.dsp.acc = 15;
    expected.dsp.mac = open ? 1u : 0u;
    if (!open) expected.dsp.r[3] = 15;
    CHECK(faults_as(machine, &expected, JW_PROCESSOR_DSP, JW_FAULT_UNSUPPORTED_OPCODE,
                    at, at, word, 1));
    jw_machine_destroy(machine);
    return 0;
}

static int sequence_faults(void)
{
    static const uint16_t broken[] = {
        NOP_, ADDQ_(1, 1), MOVEQ_(1, 1), MOVEI_(5), JR_(0, 2), JUMP_(0, 1), IMULTN_(1, 2),
        STORE_(13, 12), LOAD_(1, 2), BSET_(1, 2), OP(19, 1, 3) /* RESMAC, first field set */
    };
    for (unsigned i = 0; i < COUNT(broken); ++i)
        if (rejects_sequence(broken[i], 1)) {
            fprintf(stderr, "%s:%d: sequence row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    return rejects_sequence(IMACN_(1, 2), 0) || rejects_sequence(RESMAC_(3), 0);
}

/* A latch set while a group is open waits for its RESMAC, whether the step
 * ended on the IMULTN or on an IMACN. */
static int entry_after_group(void)
{
    static const uint16_t tail[] = {IMULTN_(1, 1), IMACN_(1, 1), RESMAC_(3), ADDQ_(1, 4)};
    for (unsigned adds = 7; adds <= 8; ++adds) {
        jw_machine *machine = interrupt_machine(adds, tail, COUNT(tail));
        CHECK(machine);
        CHECK(step(machine, 1) == JW_OK && machine->dsp.mac == 1);
        machine->dsp.latch = 1;
        CHECK(step(machine, 1) == JW_OK);
        CHECK(entered(machine, MAIN_CODE + 2 * (adds + 2)));
        CHECK(!machine->dsp.mac && !machine->dsp.r[4]);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* The sound program of dsp_tone.h. Pair 1 is silent: nothing was written
 * before it. Pair m from 2 on is what the handler wrote after pair m-1, table
 * entry (m-2) mod 16, and is complete ceil(1280m/9) steps after the SMODE
 * write, as above. */
#define TONE_PAIRS 40u
/* The step of pair 40, counted from the SMODE write: ceil(1280*40/9). */
#define TONE_END 5689u

static const uint32_t silence[16] = {0};

/* The program as a direct-load guest. Returns the number of 68000 instructions
 * up to and including the SMODE write. */
static uint32_t build_tone(guest *g, unsigned padding, const uint32_t *left, const uint32_t *right)
{
    static dsp_tone_write writes[DSP_TONE_MAX_WRITES];
    const size_t count = dsp_tone_build(padding, left, right, writes);
    memset(g, 0, sizeof(*g));
    for (size_t i = 0; i < count; ++i) emit_move_long(g, writes[i].value, writes[i].address);
    emit_move_long(g, DSP_TONE_DIVIDER, 0xf1a150);
    emit_move_long(g, 0x00050005, 0xf1a10c);
    emit_move_long(g, DSP_TONE_MAIN, 0xf1a110);
    emit_move_long(g, 1, 0xf1a114);
    emit_move_long(g, 0x15, 0xf1a154);
    emit(g, 0x4e72); emit(g, 0x2700);       /* STOP #$2700 */
    return (uint32_t)count + 5u;
}

/* The full-state program as a direct-load guest: the program and tables, the
 * longs its memory exercises read, and the matrix longs in local RAM. Returns
 * the number of 68000 instructions up to and including the SMODE write. */
static uint32_t build_full(guest *g, unsigned padding, dsp_full_code *code, uint64_t *opcodes)
{
    static dsp_tone_write writes[DSP_TONE_MAX_WRITES];
    const size_t count = dsp_full_build(padding, dsp_tone_left, dsp_tone_right, writes, code,
                                        opcodes);
    if (!count) return 0;
    memset(g, 0, sizeof(*g));
    for (size_t i = 0; i < count; ++i) emit_move_long(g, writes[i].value, writes[i].address);
    emit_move_long(g, 0x89abcdefu, 0x3000);
    emit_move_long(g, 0x01234567u, 0x3004);
    emit_move_long(g, 0xdeadbeefu, 0x3008);
    emit_move_long(g, 0xcafebabeu, 0x5008);
    emit_move_long(g, 0x0badf00du, 0x500c);
    emit_move_long(g, 5, 0xf1b400);
    emit_move_long(g, 6, 0xf1b404);
    emit_move_long(g, 7, 0xf1b408);
    emit_move_long(g, DSP_TONE_DIVIDER, 0xf1a150);
    emit_move_long(g, 0x00050005, 0xf1a10c);
    emit_move_long(g, DSP_FULL_MAIN, 0xf1a110);
    emit_move_long(g, 1, 0xf1a114);
    emit_move_long(g, 0x15, 0xf1a154);
    emit(g, 0x4e72); emit(g, 0x2700);       /* STOP #$2700 */
    return (uint32_t)count + 13u;           /* five register writes, eight longs */
}

/* What the advance calls returned, added up. */
typedef struct stream {
    size_t frames;
    int16_t samples[2 * TONE_PAIRS];
    uint32_t periods[TONE_PAIRS];
    uint64_t at[TONE_PAIRS]; /* total_steps when the pair was returned */
    uint64_t steps, retired, idle, entries, ticks;
    jw_stop_reason last_stop;
} stream;

/* One call of at most `budget` steps, not past `target`. */
static int stream_call(jw_machine *machine, uint32_t budget, uint64_t target, stream *out)
{
    jw_advance_result result;
    const uint64_t left = target - machine->state.total_steps;
    if (jw_machine_advance(machine, left < budget ? (uint32_t)left : budget, &no_input,
                           &result) != JW_OK || !result.actual_steps)
        return 0;
    out->steps += result.actual_steps;
    out->retired += result.retired_instructions;
    out->idle += result.idle_ticks;
    out->entries += result.interrupt_entries;
    out->ticks += result.virtual_ticks;
    out->last_stop = result.stop_reason;
    if (result.audio.frames > TONE_PAIRS - out->frames ||
        (result.audio.frames && (result.audio.rate_numerator != 26590906 ||
                                 result.audio.rate_denominator != 1280)))
        return 0;
    for (size_t i = 0; i < result.audio.frames; ++i, ++out->frames) {
        memcpy(out->samples + 2 * out->frames, result.audio.samples + 2 * i, 2 * sizeof(*out->samples));
        out->periods[out->frames] = result.audio.frame_periods[i];
        out->at[out->frames] = machine->state.total_steps;
    }
    return 1;
}

static int stream_to(jw_machine *machine, uint32_t budget, uint64_t target, stream *out)
{
    while (machine->state.total_steps < target)
        if (!stream_call(machine, budget, target, out)) return 0;
    return 1;
}

static int same_stream(const stream *a, const stream *b)
{
    return a->frames == b->frames && a->steps == b->steps && a->retired == b->retired &&
        a->idle == b->idle && a->entries == b->entries && a->ticks == b->ticks &&
        !memcmp(a->samples, b->samples, a->frames * 2 * sizeof(*a->samples)) &&
        !memcmp(a->periods, b->periods, a->frames * sizeof(*a->periods)) &&
        !memcmp(a->at, b->at, a->frames * sizeof(*a->at));
}

static int tone_sample(uint32_t word)
{
    return (int)((word & 0xffffu) ^ 0x8000u) - 0x8000;
}

/* Every pair's values, step and period. `shift`, `swap` and `offset` are zero
 * except in the negative controls. */
static int tone_matches(const stream *out, uint32_t start, const uint32_t *left,
                        const uint32_t *right, unsigned shift, int swap, int offset)
{
    uint32_t before = 0;
    if (out->frames != TONE_PAIRS) return 0;
    for (unsigned m = 1; m <= TONE_PAIRS; ++m) {
        const unsigned expected = m + shift;
        const uint32_t end = (1280u * m + 8u) / 9u;
        int wanted[2] = {0, 0};
        if (expected >= 2) {
            wanted[0] = tone_sample(left[(expected - 2u) % 16u]);
            wanted[1] = tone_sample(right[(expected - 2u) % 16u]);
        }
        if (out->samples[2 * m - 2] != wanted[swap] + offset ||
            out->samples[2 * m - 1] != wanted[!swap] + offset ||
            out->periods[m - 1] != end - before || out->at[m - 1] != start + end)
            return 0;
        before = end;
    }
    return 1;
}

/* Play 40 pairs of the program and leave the machine there. */
static int play_tone(jw_machine *machine, const uint32_t *left, const uint32_t *right,
                     uint32_t *start, stream *out)
{
    static guest g;
    *start = build_tone(&g, 0, left, right);
    memset(out, 0, sizeof(*out));
    if (!load(machine, &g) || !stream_to(machine, 1000, *start, out) || !machine->dsp.enable)
        return 0;
    if (!stream_to(machine, 1000, *start + TONE_END, out)) return 0;
    /* The main loop ran and never failed. 39 handler runs leave the left
     * pointer at entry 39 mod 16 = 7. */
    return !machine->state.fault && !machine->dsp.ram[(DSP_TONE_FAIL - RAM) / 4u] &&
        machine->dsp.r[8] > 0 && machine->dsp.r[20] == DSP_TONE_LEFT + 4u * 7u;
}

static int tone_pcm(void)
{
    static stream out;
    uint32_t start;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine && play_tone(machine, dsp_tone_left, dsp_tone_right, &start, &out));
    CHECK(tone_matches(&out, start, dsp_tone_left, dsp_tone_right, 0, 0, 0));
    CHECK(play_tone(machine, silence, silence, &start, &out));
    CHECK(tone_matches(&out, start, silence, silence, 0, 0, 0));
    for (unsigned i = 0; i < 2 * TONE_PAIRS; ++i) CHECK(out.samples[i] == 0);
    jw_machine_destroy(machine);
    return 0;
}

/* 3100 on, computed by hand from the instruction table: the ALU, logic,
 * multiply/divide, shift, compare, modulo, move, load/store, accumulator and
 * float results, then the untaken and taken path markers. Slot 32 is the MOVE
 * PC value, which depends on the program layout and is filled from the code
 * record. */
static const uint32_t full_state_results[DSP_FULL_RESULTS] = {
    0x00000000u, 0x00000003u, 0x00000007u, 0x00000002u,
    0xfffffffdu, 0x00000003u, 0x00000003u, 0xfffffffbu,
    0xf000f000u, 0x80000001u, 0x40000000u, 0xffffffffu,
    0x80000000u, 0x0000000fu, 0xfffffffbu, 0x0000000eu,
    0x00000002u, 0x00000005u, 0x40000000u, 0x00000002u,
    0x00000001u, 0xc0000000u, 0xc0000000u, 0xc0000000u,
    0x80000000u, 0x00000005u, 0x0000000fu, 0x00030008u,
    0x00030008u, 0x00007fffu, 0x12345678u, 0x0000cafeu,
    0x00000000u, /* MOVE PC: replaced by the recorded value */
    0x00000089u, 0x0000cdefu, 0x89abcdefu, 0x01234567u,
    0xcafebabeu, 0xdeadbeefu, 0x0badf00du, 0x7fffffffu,
    0x1e6a2c48u, 0x00800000u, 0x00000000u, 0x00000038u,
    0x00001111u, 0x00002222u
};

/* The memory the stores leave behind: the two big-endian long stores at 3000
 * and 3004, the indexed stores, and the two untouched longs. */
static const struct {
    uint32_t address, value;
} full_state_memory[] = {
    {0x3000, 0x44ab3344u}, {0x3004, 0x11223344u}, {0x3008, 0xdeadbeefu},
    {0x3010, 0x11223344u}, {0x5008, 0x11223344u}, {0x500c, 0x0badf00du},
    {0x5014, 0x11223344u}
};

static int full_bank1_filled(const jw_risc *d)
{
    for (unsigned i = 0; i < 32; ++i)
        if (d->bank1[i]) return 1;
    return 0;
}

/* Play the full-state program and compare every hand-derived result: the DRAM
 * witnesses, the memory effects, the DSP-only state, the handler count, the
 * entry witness, the exact PCM and the executed opcode mask. `offset` is added
 * to the first expected witness, so a planted wrong expectation is rejected by
 * the same comparison. Returns 1 on a match. */
static int full_state_matches(jw_machine *machine, uint32_t start, int offset)
{
    static guest g;
    static stream out;
    static dsp_full_code code;
    uint64_t opcodes = 0;
    const uint64_t defined = (UINT64_C(1) << 62) - 1u; /* opcodes 0-61 */
    const uint64_t wanted_opcodes = defined | UINT64_C(1) << 63;
    uint8_t witness[4];
    size_t copied = 0;
    uint32_t flags;
    memset(&out, 0, sizeof(out));
    if (build_full(&g, 0, &code, &opcodes) != start) return 0;
    if (!load(machine, &g) || !stream_to(machine, 1000, (uint64_t)start + TONE_END, &out))
        return 0;
    if (machine->state.fault || machine->state.total_steps != (uint64_t)start + TONE_END)
        return 0;
    if (out.frames != TONE_PAIRS) return 0;
    if (!tone_matches(&out, start, dsp_tone_left, dsp_tone_right, 0, 0, 0)) return 0;
    if (machine->dsp.ram[(DSP_TONE_FAIL - RAM) / 4u] != 0) return 0;
    if (!ram_long_is(machine, DSP_FULL_ENTRY_COUNT, 39)) return 0;
    if (jw_machine_read_ram(machine, DSP_FULL_ENTRY_WITNESS, witness, 4, &copied) != JW_OK ||
        copied != 4)
        return 0;
    flags = (uint32_t)witness[0] << 24 | (uint32_t)witness[1] << 16 |
        (uint32_t)witness[2] << 8 | witness[3];
    if ((flags & 0x4000u) == 0 || (flags & 0x0008u) == 0) return 0;
    for (unsigned i = 0; i < DSP_FULL_RESULTS; ++i) {
        uint32_t expected = i == code.move_pc_slot ? code.move_pc_value : full_state_results[i];
        if (!i) expected += (uint32_t)offset;
        if (!ram_long_is(machine, DSP_FULL_WITNESS + 4u * i, expected)) {
            fprintf(stderr, "%s:%d: full-state witness %u\n", __FILE__, __LINE__, i);
            return 0;
        }
    }
    for (unsigned i = 0; i < COUNT(full_state_memory); ++i)
        if (!ram_long_is(machine, full_state_memory[i].address, full_state_memory[i].value)) {
            fprintf(stderr, "%s:%d: full-state memory %u\n", __FILE__, __LINE__, i);
            return 0;
        }
    if (!full_bank1_filled(&machine->dsp) || machine->dsp.regpage != 1 ||
        machine->dsp.acc_hi != 0 || machine->dsp.acc != 0x003d22fcu ||
        machine->dsp.mtxc != 3 || machine->dsp.mtxa != 0x400 ||
        machine->dsp.mod != 0xfffffff0u || machine->dsp.divctrl != 0 ||
        machine->dsp.remain != 2 || machine->dsp.last_ls != 0 ||
        machine->dsp.bank1[9] != 0 || machine->dsp.bank1[8] < 3)
        return 0;
    if (opcodes != wanted_opcodes) return 0;
    return 1;
}

/* The full-state program runs through the public API under the sound
 * interrupt. The handler's entry witness, count and the bank-1 pass counter
 * prove the interrupt fired between bank-1 passes. The alignment record is a
 * builder layout invariant under the nine-slot policy: it shows the accumulator
 * group and its D_MACHI read cannot straddle a work step, not that a run
 * measured the split. */
static int full_state_under_interrupt(void)
{
    static guest g;
    static stream out;
    static dsp_full_code code;
    uint64_t opcodes = 0;
    uint8_t witness[4];
    size_t copied = 0;
    uint32_t flags, start;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);
    start = build_full(&g, 0, &code, &opcodes);
    CHECK(start != 0);
    memset(&out, 0, sizeof(out));
    CHECK(load(machine, &g));
    CHECK(stream_to(machine, 1000, (uint64_t)start + TONE_END, &out));
    CHECK(!machine->state.fault);
    CHECK(machine->state.total_steps == (uint64_t)start + TONE_END);
    CHECK(out.last_stop == JW_STOP_OUTPUT || out.last_stop == JW_STOP_BUDGET);
    CHECK(out.frames == TONE_PAIRS);
    CHECK(tone_matches(&out, start, dsp_tone_left, dsp_tone_right, 0, 0, 0));
    CHECK(machine->dsp.ram[(DSP_TONE_FAIL - RAM) / 4u] == 0);
    CHECK(ram_long_is(machine, DSP_FULL_ENTRY_COUNT, 39));
    CHECK(jw_machine_read_ram(machine, DSP_FULL_ENTRY_WITNESS, witness, 4, &copied) == JW_OK &&
          copied == 4);
    flags = (uint32_t)witness[0] << 24 | (uint32_t)witness[1] << 16 |
        (uint32_t)witness[2] << 8 | witness[3];
    CHECK(flags & 0x4000u);  /* REGPAGE: the main body ran in bank 1 */
    CHECK(flags & 0x0008u);  /* IMASK: the handler was entered */
    CHECK(flags & 0x0020u);  /* the sound interrupt enable */
    CHECK(machine->dsp.bank1[8] >= 3u);  /* bank-1 passes between entries */
    CHECK(code.group_offset % 9u == 0u);
    CHECK((1u + code.handler_length) % 9u == 0u);
    CHECK(code.loop_length % 9u == 0u);
    CHECK(code.machi_offset == code.group_offset + 3u);
    CHECK(full_state_matches(machine, start, 0));
    jw_machine_destroy(machine);
    return 0;
}

/* Where a stop between two steps can fall. The latch is set only by the serial
 * clock, so with IMASK clear a set latch at a stop means an edge arrived while
 * the main program was running. */
enum {
    STOP_SLOT = 1, STOP_GROUP = 2, STOP_HANDLER = 4,
    STOP_WAITING_ON_SLOT = 8, STOP_WAITING_ON_GROUP = 16
};

static unsigned stop_kind(const jw_risc *d)
{
    const int waiting = d->latch && !d->imask;
    return (d->slot ? STOP_SLOT : 0u) | (d->mac ? STOP_GROUP : 0u) |
        (d->imask ? STOP_HANDLER : 0u) | (waiting && d->slot ? STOP_WAITING_ON_SLOT : 0u) |
        (waiting && d->mac ? STOP_WAITING_ON_GROUP : 0u);
}

/* Every amount of padding, in calls of 1, 7 and 1000000 steps: the same
 * samples, periods, counters and final state, with the one-step calls shown to
 * stop everywhere that matters. */
static int tone_budgets(void)
{
    static guest g;
    static stream reference, out;
    static const uint32_t budgets[2] = {7, 1000000};
    unsigned covered = 0;
    jw_machine *single = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(single && machine);
    for (unsigned padding = 0; padding <= 17; ++padding) {
        const uint32_t start = build_tone(&g, padding, dsp_tone_left, dsp_tone_right);
        const uint64_t target = start + TONE_END;
        memset(&reference, 0, sizeof(reference));
        CHECK(load(single, &g));
        while (single->state.total_steps < target) {
            CHECK(stream_call(single, 1, target, &reference));
            covered |= stop_kind(&single->dsp);
        }
        CHECK(tone_matches(&reference, start, dsp_tone_left, dsp_tone_right, 0, 0, 0));
        CHECK(!single->state.fault && !single->dsp.ram[(DSP_TONE_FAIL - RAM) / 4u]);
        for (unsigned i = 0; i < COUNT(budgets); ++i) {
            memset(&out, 0, sizeof(out));
            CHECK(load(machine, &g) && stream_to(machine, budgets[i], target, &out));
            CHECK(same_stream(&out, &reference) && same_machine(machine, single));
        }
    }
    CHECK(covered & STOP_SLOT);
    CHECK(covered & STOP_GROUP);
    CHECK(covered & STOP_HANDLER);
    CHECK(covered & STOP_WAITING_ON_SLOT);
    CHECK(covered & STOP_WAITING_ON_GROUP);
    jw_machine_destroy(single);
    jw_machine_destroy(machine);
    return 0;
}

/* Reset, or load, from the first stop showing all of `kind`: no DSP state is
 * left, and the replay is a fresh machine's. */
static int cleared_from(unsigned kind, int reload)
{
    static guest g;
    static stream fresh_out, out;
    static const jw_risc zero = {0};
    jw_machine *fresh = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    const uint32_t start = build_tone(&g, 0, dsp_tone_left, dsp_tone_right);
    const uint64_t target = start + TONE_END;
    memset(&out, 0, sizeof(out));
    memset(&fresh_out, 0, sizeof(fresh_out));
    CHECK(fresh && machine && load(fresh, &g) && load(machine, &g));
    CHECK(stream_to(fresh, 1000000, target, &fresh_out));
    while ((stop_kind(&machine->dsp) & kind) != kind) {
        CHECK(machine->state.total_steps < target);
        CHECK(stream_call(machine, 1, target, &out));
    }
    CHECK(reload ? load(machine, &g) : jw_machine_reset(machine) == JW_OK);
    CHECK(!memcmp(&machine->dsp, &zero, sizeof(zero)));
    memset(&out, 0, sizeof(out));
    CHECK(stream_to(machine, 1000000, target, &out));
    CHECK(tone_matches(&out, start, dsp_tone_left, dsp_tone_right, 0, 0, 0));
    CHECK(same_stream(&out, &fresh_out) && same_machine(machine, fresh));
    jw_machine_destroy(fresh);
    jw_machine_destroy(machine);
    return 0;
}

static int tone_reset_and_load(void)
{
    /* Inside the handler the latch is still set; the other stop has a jump
     * pending. */
    static const unsigned kinds[2] = {STOP_HANDLER, STOP_SLOT};
    for (unsigned i = 0; i < COUNT(kinds); ++i)
        for (int reload = 0; reload < 2; ++reload)
            if (cleared_from(kinds[i], reload)) {
                fprintf(stderr, "%s:%d: kind %u reload %d\n", __FILE__, __LINE__, kinds[i], reload);
                return 1;
            }
    return 0;
}

/* Two instances advanced in turn, each as it runs alone. */
static int tone_instances(void)
{
    static guest guests[2];
    static stream alone[2], out[2];
    jw_machine *solo[2], *machine[2];
    uint32_t start[2];
    start[0] = build_tone(&guests[0], 3, dsp_tone_left, dsp_tone_right);
    start[1] = build_tone(&guests[1], 11, dsp_tone_right, dsp_tone_left);
    for (unsigned i = 0; i < 2; ++i) {
        solo[i] = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
        machine[i] = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
        CHECK(solo[i] && machine[i] && load(solo[i], &guests[i]) && load(machine[i], &guests[i]));
        CHECK(stream_to(solo[i], 1000000, start[i] + TONE_END, &alone[i]));
    }
    CHECK(tone_matches(&alone[0], start[0], dsp_tone_left, dsp_tone_right, 0, 0, 0));
    CHECK(tone_matches(&alone[1], start[1], dsp_tone_right, dsp_tone_left, 0, 0, 0));
    CHECK(memcmp(alone[0].samples, alone[1].samples, sizeof(alone[0].samples)));
    while (machine[0]->state.total_steps < start[0] + TONE_END ||
           machine[1]->state.total_steps < start[1] + TONE_END)
        for (unsigned i = 0; i < 2; ++i)
            if (machine[i]->state.total_steps < start[i] + TONE_END)
                CHECK(stream_call(machine[i], 7, start[i] + TONE_END, &out[i]));
    for (unsigned i = 0; i < 2; ++i) {
        CHECK(same_stream(&out[i], &alone[i]) && same_machine(machine[i], solo[i]));
        jw_machine_destroy(solo[i]);
        jw_machine_destroy(machine[i]);
    }
    return 0;
}

/* Negative controls: each runs a real check against one wrong expectation and
 * must report it. A CHECK that fails first exits without the marker. */
static int wrong_expectation(const char *what)
{
    fprintf(stderr, "wrong_expectation: %s\n", what);
    return 1;
}

static int expect_wrong_result(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    build_timer_woken(&g);
    CHECK(machine && load(machine, &g) && run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(ram_long_is(machine, 0x3004, SUM_COUNT));
    const int matched = ram_long_is(machine, 0x3000, SUM_RESULT + 1); /* 500501 */
    jw_machine_destroy(machine);
    return matched ? 0 : wrong_expectation("result");
}

static int expect_wrong_fault(void)
{
    static const fault_row unknown = BAD_WORD(OP(62, 0, 0));
    CHECK(row_faults_as(&unknown, JW_PROCESSOR_DSP));
    return row_faults_as(&unknown, JW_PROCESSOR_68000) ? 0 : wrong_expectation("fault");
}

/* The old policy: a transmit store over a word not yet transferred faults. The
 * accept-and-replace behavior must not satisfy it. */
static int expect_wrong_transmit_overwrite(void)
{
    for (unsigned channel = 0; channel < 2; ++channel) {
        const uint32_t address = channel ? 0xf1a14c : 0xf1a148;
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->state.audio_mode = 5;
        machine->devices.unconsumed[channel] = 1;
        machine->dsp.r[1] = address;
        machine->dsp.r[2] = 5;
        poke(machine, RAM, STORE_(2, 1));
        const int faulted = step(machine, 1) != JW_OK;
        const uint32_t tx = machine->devices.tx[channel];
        jw_machine_destroy(machine);
        if (faulted) return 0;   /* The old expectation still holds. */
        if (tx != 5) return 2;   /* The new behavior does not hold either. */
    }
    return wrong_expectation("transmit-overwrite");
}

/* The polling guest with ADDQ #2,R3 in the delay slot, not ADDQ #1,R3. */
static int wrong_word(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(sum_program[6] >> 16 == ADDQ_(1, 3));
    sum_program[6] = (sum_program[6] & 0xffffu) | (uint32_t)ADDQ_(2, 3) << 16;
    build_polling(&g);
    CHECK(machine && load(machine, &g) && run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(ram_long_is(machine, 0x3000, SUM_RESULT));
    const int matched = ram_long_is(machine, 0x3004, SUM_COUNT);
    jw_machine_destroy(machine);
    return matched ? 0 : wrong_expectation("word");
}

/* The unchanged comparison passes and the changed one must not. */
static int expect_wrong_pcm(unsigned shift, int swap, int offset, const char *what)
{
    static stream out;
    uint32_t start;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine && play_tone(machine, dsp_tone_left, dsp_tone_right, &start, &out));
    CHECK(tone_matches(&out, start, dsp_tone_left, dsp_tone_right, 0, 0, 0));
    const int matched = tone_matches(&out, start, dsp_tone_left, dsp_tone_right, shift, swap, offset);
    jw_machine_destroy(machine);
    return matched ? 0 : wrong_expectation(what);
}

/* The unchanged full-state comparison passes and the first witness plus one
 * must not. */
static int expect_wrong_full_state(void)
{
    static guest g;
    static dsp_full_code code;
    uint64_t opcodes = 0;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    uint32_t start;
    CHECK(machine);
    start = build_full(&g, 0, &code, &opcodes);
    CHECK(start != 0);
    CHECK(full_state_matches(machine, start, 0));
    const int matched = full_state_matches(machine, start, 1);
    jw_machine_destroy(machine);
    return matched ? 0 : wrong_expectation("full-state");
}

/* The old policy: a running D_END write is refused. The running-accept must not
 * satisfy it. */
static int expect_wrong_end_while_running(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    const int refused_while_running = !jw_devices_writable(machine, 0xf1a10c, 4, 0x00040004);
    jw_machine_destroy(machine);
    return refused_while_running ? 0 : wrong_expectation("end-while-running");
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-pcm-shift"))
        return expect_wrong_pcm(1, 0, 0, "pcm-shift");
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-pcm-swap"))
        return expect_wrong_pcm(0, 1, 0, "pcm-swap");
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-pcm-offset"))
        return expect_wrong_pcm(0, 0, 1, "pcm-offset");
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-result")) return expect_wrong_result();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-fault")) return expect_wrong_fault();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-transmit-overwrite"))
        return expect_wrong_transmit_overwrite();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-full-state"))
        return expect_wrong_full_state();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-end-while-running"))
        return expect_wrong_end_while_running();
    if (argc == 2 && !strcmp(argv[1], "--wrong-word")) return wrong_word();
    if (argc != 1) return 2;
    if (arithmetic_vectors() || transfer_vectors() || loop_vector() || condition_vectors() ||
        offset_vectors() || reserved_conditions() || slot_across_steps() ||
        stop_in_slot()) return 1;
    if (dsp_fault_rows() || slot_faults() || fault_order()) return 1;
    if (jump_vectors() || latch_edges() || flags_register()) return 1;
    if (entry_address() || entry_uses_an_instruction() || entry_held_off() || entry_stack_faults() || entry_pc_faults() || stop_in_handler() ||
        transmit_stores()) return 1;
    if (multiply_vectors() || sequence_faults() || entry_after_group()) return 1;
    if (sound_interrupt_guest() || tone_pcm()) return 1;
    if (full_state_under_interrupt()) return 1;
    if (tone_budgets() || tone_reset_and_load() || tone_instances()) return 1;
    if (polling_guest() || stopped_guests() || handoff_guest() || handoff_without_order() ||
        budgets_agree() ||
        interleaved_instances()) return 1;
    if (access_while_running() || access_while_idle() || end_write_while_running() ||
        end_write_big_instr_clear() || latch_across_serial_writes() || restart_reset_and_load() ||
        earlier_profiles()) return 1;
    return 0;
}
