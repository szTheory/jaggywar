#ifndef JW_TEST_DSP_VECTORS_H
#define JW_TEST_DSP_VECTORS_H

/* The helpers the DSP instruction vectors need. Instruction words are typed as
 * literal numbers by the tests; nothing here builds one from an opcode. */

#include "machine_internal.h"
#include "cartridge_handoff.h"
#include "machine_compare.h"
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
#define RAM UINT32_C(0xf1b000)
#define D_FLAGS UINT32_C(0xf1a100)

/* Flags in the order of D_FLAGS bits 0-2 (TRM rev. 8 p.108). */
#define Z 1u
#define C 2u
#define N 4u
#define ALL_FLAGS (Z | C | N)

/* Instructions in one work step under the emulator's policy. */
#define PER_STEP 9u

/* Literal words used to build the harness's own spin (TRM rev. 8 pp.103-105):
 * a JR to itself and NOP. */
#define SPIN_WORD 0xd7e0u
#define NOP_WORD 0xe400u

typedef struct guest {
    uint8_t bytes[32 + 2048];
    size_t count;
} guest;

static inline void put_be(uint8_t *p, unsigned width, uint32_t value)
{
    while (width--) { p[width] = (uint8_t)value; value >>= 8; }
}

static inline void emit(guest *g, uint16_t word)
{
    put_be(g->bytes + 32 + g->count, 2, word);
    g->count += 2;
}

static inline jw_machine *create(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *machine = NULL;
    return jw_machine_create(&config, &machine) == JW_OK ? machine : NULL;
}

static inline int load(jw_machine *machine, guest *g)
{
    memcpy(g->bytes, "JGD1", 4);
    put_be(g->bytes + 4, 2, 1); put_be(g->bytes + 6, 2, 32);
    put_be(g->bytes + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    put_be(g->bytes + 12, 4, CODE_BASE); put_be(g->bytes + 16, 4, CODE_BASE);
    put_be(g->bytes + 20, 4, 0x200000); put_be(g->bytes + 24, 4, (uint32_t)g->count);
    put_be(g->bytes + 28, 4, 0);
    return jw_machine_load(machine, g->bytes, 32 + g->count) == JW_OK;
}

/* Where the cartridge bytes sit in a handoff image. */
static inline uint8_t *handoff_rom(uint8_t *image)
{
    return image + JW_HANDOFF_HEADER_BYTES + JW_ARENA_BYTES;
}

/* A machine loaded from `image`, a zeroed JW_HANDOFF_CONTENT_BYTES buffer in
 * which the caller has placed cartridge bytes after the first two. Those two
 * become the 68000's branch to itself. The DSP is ready to be started. */
static inline jw_machine *handoff_machine(uint8_t *image)
{
    const uint32_t sp = 0x1000;
    uint8_t *ram = image + JW_HANDOFF_HEADER_BYTES;
    jw_machine *machine = create();
    memcpy(image, "JWH1", 4);
    put_be(image + 64, 4, sp);
    put_be(image + 72, 4, JW_HANDOFF_ROM_BASE);
    put_be(image + 76, 4, 0x2700);
    put_be(ram, 4, sp);
    put_be(ram + 4, 4, JW_HANDOFF_ROM_BASE);
    put_be(handoff_rom(image), 2, 0x60fe);
    if (!machine ||
        jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) != JW_OK)
        return NULL;
    machine->dsp.data_org = 0x00050005;
    machine->dsp.pc = RAM;
    machine->dsp.go = 1;
    return machine;
}

/* A machine whose 68000 branches to itself, with a DSP ready to be started. */
static inline jw_machine *vector_machine(void)
{
    static guest g;
    jw_machine *machine = create();
    memset(&g, 0, sizeof(g));
    emit(&g, 0x60fe); /* BRA.S itself */
    if (!machine || !load(machine, &g)) return NULL;
    machine->dsp.data_org = 0x00050005;
    machine->dsp.pc = RAM;
    machine->dsp.go = 1;
    return machine;
}

static inline void poke(jw_machine *machine, uint32_t address, uint16_t word)
{
    uint32_t *slot = &machine->dsp.ram[(address - RAM) / 4];
    *slot = address & 2 ? (*slot & 0xffff0000u) | word : (*slot & 0xffffu) | (uint32_t)word << 16;
}

static inline void poke_program(jw_machine *machine, uint32_t address, const uint16_t *words,
                                size_t count)
{
    for (size_t i = 0; i < count; ++i) poke(machine, address + 2 * (uint32_t)i, words[i]);
}

/* A JR to itself and its delay slot. */
static inline void poke_spin(jw_machine *machine, uint32_t address)
{
    poke(machine, address, SPIN_WORD);
    poke(machine, address + 2, NOP_WORD);
}

static inline jw_status step(jw_machine *machine, uint32_t steps)
{
    static const jw_input no_input = {{0, 0}};
    jw_advance_result result;
    return jw_machine_advance(machine, steps, &no_input, &result);
}

/* Run one step in which `before` instructions (fewer than PER_STEP) lead into
 * the spin at `spin`. The rest of the step alternates between the JR and its
 * slot, which leaves the program counter on one of the two. */
static inline int reaches_spin(jw_machine *machine, uint32_t before, uint32_t spin)
{
    const int in_slot = (PER_STEP - before) & 1u;
    poke_spin(machine, spin);
    return step(machine, 1) == JW_OK && !machine->state.fault && machine->dsp.go == 1 &&
        machine->dsp.pc == spin + (in_slot ? 2u : 0u) && machine->dsp.slot == (in_slot ? 2u : 0u) &&
        machine->dsp.target == spin;
}

/* For longer programs: after `steps` work steps the program is on `spin`. */
static inline int runs_to_spin(jw_machine *machine, uint32_t steps, uint32_t spin)
{
    poke_spin(machine, spin);
    return step(machine, steps) == JW_OK && !machine->state.fault && machine->dsp.go == 1 &&
        (machine->dsp.pc == spin || machine->dsp.pc == spin + 2u) && machine->dsp.target == spin;
}

/* One step whose 68000 instruction writes the long `value` at `address`. The
 * 68000 goes back to its branch afterwards. */
static inline int cpu_writes_long(jw_machine *machine, uint32_t address, uint32_t value)
{
    jw_status status;
    put_be(machine->ram + 0x2000, 2, 0x2280); /* MOVE.L D0,(A1) */
    machine->state.pc = 0x2000;
    machine->state.a[1] = address;
    machine->state.d[0] = value;
    status = step(machine, 1);
    machine->state.pc = CODE_BASE;
    return status == JW_OK && !machine->state.fault;
}

/* The next work step faults, and the call and the machine must show exactly
 * `expected` plus the counted step and the fault record: nothing else changes
 * and no device ticks. `expected` starts as a copy taken before the step, with
 * the effects of whatever ran before the fault. A further call does no work and
 * reset clears the record. */
static inline int faults_as(jw_machine *machine, jw_machine *expected, jw_fault kind,
                            uint32_t pc, uint32_t address, uint32_t opcode)
{
    static const jw_input no_input = {{0, 0}};
    jw_advance_result result;
    ++expected->state.total_steps;
    ++expected->state.virtual_ticks;
    ++expected->state.retired_instructions;
    expected->state.fault = kind;
    expected->state.fault_processor = JW_PROCESSOR_DSP;
    expected->state.fault_pc = pc;
    expected->state.fault_address = address;
    expected->state.fault_opcode = opcode;
    expected->state.fault_opcode_valid = 1;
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

#endif
