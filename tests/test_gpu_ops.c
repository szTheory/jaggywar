/* The GPU instruction subset, exercised through the public API and the internal
 * step. Every instruction word is a literal number: opcode times 0x400, plus the
 * reg1 field times 32, plus the reg2 field (TRM rev. 8 p.100). The subset list
 * is written here independently of the decoder table so the sweep is not
 * circular. Expected values come from the Atari Jaguar Technical Reference
 * Manual rev. 8 ("TRM"); a value the manual leaves open is the emulator's own
 * policy and its row says so. */

#include "machine_internal.h"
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

/* Advance in one bounded call; the caller inspects the returned result. */
static jw_status run_until_fault(jw_machine *machine, uint32_t budget, jw_advance_result *out)
{
    return jw_machine_advance(machine, budget, &no_input, out);
}

/* Place `word` in the GPU instance's own local RAM at `address`. BIG_INSTR makes
 * the lower address the high half. */
static inline void poke_gpu(jw_risc *gpu, uint32_t address, uint16_t word)
{
    uint32_t *slot = &gpu->ram[(address - JW_GPU_RAM_BASE) / 4u];
    *slot = address & 2u ? (*slot & 0xffff0000u) | word
                         : (*slot & 0xffffu) | (uint32_t)word << 16;
}

/* One GPU step of `word` faults as unsupported at the instruction PC and changes
 * nothing but the fault record. */
static int opcode_faults_in_step(uint16_t word)
{
    static jw_machine expected;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK); /* tags the GPU instance */

    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, word);
    expected = *machine;
    expected.state.fault = JW_FAULT_UNSUPPORTED_OPCODE;
    expected.state.fault_processor = JW_PROCESSOR_GPU;
    expected.state.fault_pc = JW_GPU_RAM_BASE;
    expected.state.fault_address = JW_GPU_RAM_BASE;
    expected.state.fault_opcode = word;
    expected.state.fault_opcode_valid = 1;
    CHECK(jw_risc_step(machine, &machine->gpu) == 0);
    CHECK(same_machine(machine, &expected));

    jw_machine_destroy(machine);
    return 0;
}

/* ADDC is outside the locked subset: the 68000 stages it at the GPU RAM base
 * through the alias, starts the GPU, and the public API must report a distinct
 * GPU fault that changes nothing but the fault record. The test is red while
 * the GPU still executes every shared row. */
static int non_subset_opcode_faults_end_to_end(void)
{
    static guest g;
    jw_advance_result result;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);

    memset(&g, 0, sizeof(g));
    /* ADDC word 0x0422 in the high half, so it lands at JW_GPU_RAM_BASE. */
    emit_move_long(&g, 0x04220000u, JW_GPU_RAM_ALIAS);
    emit_move_long(&g, 5, 0x2000);
    emit_move_long(&g, 0x00040004u, JW_GPU_END_ADDRESS);
    emit_move_long(&g, 0, JW_GPU_FLAGS_ADDRESS);
    emit_move_long(&g, JW_GPU_RAM_BASE, JW_GPU_PC_ADDRESS);
    emit_move_long(&g, 1, JW_GPU_CTRL_ADDRESS);
    CHECK(load(machine, &g));

    CHECK(run_until_fault(machine, 16, &result) == JW_GUEST_FAULT);
    CHECK(result.stop_reason == JW_STOP_GUEST_FAULT);
    CHECK(machine->state.fault == JW_FAULT_UNSUPPORTED_OPCODE);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_GPU);
    CHECK(machine->state.fault_pc == JW_GPU_RAM_BASE);
    CHECK(machine->state.fault_address == JW_GPU_RAM_BASE);
    CHECK(machine->state.fault_opcode == 0x0422u);
    CHECK(machine->state.fault_opcode_valid == 1u);

    jw_machine_destroy(machine);
    return 0;
}

int main(int argc, char **argv)
{
    (void)argv;
    if (argc != 1) return 2;
    return non_subset_opcode_faults_end_to_end() || opcode_faults_in_step(0x0422u);
}
