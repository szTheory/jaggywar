#include "machine_internal.h"
#include <stdio.h>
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
    uint8_t bytes[32 + 512];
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
static const uint32_t sum_program[12] = {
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
#define MOVEQ_(n, rd) OP(35, n, rd)
#define MOVEI_(rd) OP(38, 0, rd)
#define LOAD_(ra, rd) OP(41, ra, rd)
#define STORE_(rd, ra) OP(47, ra, rd)
#define JR_(condition, offset) OP(53, (offset) & 31, condition)
#define NOP_ OP(57, 0, 0)

/* Flags in the order of D_FLAGS bits 0-2 (p.108). */
#define Z 1u
#define C 2u
#define N 4u
#define ALL_FLAGS (Z | C | N)

#define RAM 0xf1b000u
#define DATA (RAM + 0x800u)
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

/* A JR with a reserved condition stops at the JR and changes no DSP state. */
static int rejects_condition(uint16_t word, uint32_t flags)
{
    static jw_dsp before;
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.flags = flags;
    machine->dsp.r[1] = 0x12345678;
    poke(machine, RAM, word);
    before = machine->dsp;
    CHECK(step(machine, 1) == JW_GUEST_FAULT);
    CHECK(machine->state.fault == JW_FAULT_UNSUPPORTED_OPCODE);
    CHECK(machine->state.fault_pc == RAM && machine->state.fault_address == RAM);
    CHECK(machine->state.fault_opcode == word && machine->state.fault_opcode_valid == 1);
    CHECK(!memcmp(&before, &machine->dsp, sizeof(before)));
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
        if (rejects_condition(JR_(code, 2), 0)) return 1;
        ++reserved;
    }
    CHECK(reserved == 16);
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

int main(void)
{
    if (arithmetic_vectors() || transfer_vectors() || loop_vector() || condition_vectors() ||
        offset_vectors() || reserved_conditions() || slot_across_steps()) return 1;
    if (polling_guest()) return 1;
    return 0;
}
