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

/* Flags in the order of G_FLAGS bits 0-2 (TRM rev. 8 p.108). */
#define Z 1u
#define C 2u
#define N 4u
#define ALL_FLAGS (Z | C | N)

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

/* The local-RAM long at `address`. */
static uint32_t *local_long(jw_risc *gpu, uint32_t address)
{
    return &gpu->ram[(address - JW_GPU_RAM_BASE) / 4u];
}

/* A reset machine with the GPU tagged, running and in BIG_INSTR order, pointed
 * at the start of its local RAM. */
static jw_machine *gpu_machine(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    if (!machine) return NULL;
    if (jw_machine_reset(machine) != JW_OK) {
        jw_machine_destroy(machine);
        return NULL;
    }
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    return machine;
}

/* One literal-word row: R1 = s, R2 = d, the starting flags, and the expected
 * R2, flags and program-counter advance from the RAM base. `mem` is the MOVEI
 * immediate or the local-RAM long a LOAD or STORE touches; transfer selects
 * which. */
typedef struct row {
    uint16_t word;
    uint32_t s, d, flags_in, result, flags;
    uint32_t next;
    uint32_t mem;
    int transfer; /* 0 none, 1 LOAD, 2 STORE */
} row;

static int row_holds(const row *r)
{
    jw_machine *machine = gpu_machine();
    int held;
    if (!machine) return 0;
    machine->gpu.r[1] = r->s;
    machine->gpu.r[2] = r->d;
    machine->gpu.flags = r->flags_in;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, r->word);
    if (r->word >> 10 == 38u) { /* MOVEI: low word first, then the high word. */
        poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, (uint16_t)r->mem);
        poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 4u, (uint16_t)(r->mem >> 16));
    }
    if (r->transfer) *local_long(&machine->gpu, r->s) = r->mem;
    held = jw_risc_step(machine, &machine->gpu) == 1 &&
        machine->state.fault == JW_FAULT_NONE &&
        machine->gpu.r[2] == r->result && machine->gpu.r[1] == r->s &&
        machine->gpu.flags == r->flags &&
        machine->gpu.pc == JW_GPU_RAM_BASE + r->next;
    if (r->transfer == 2) held = held && *local_long(&machine->gpu, r->s) == r->d;
    jw_machine_destroy(machine);
    return held;
}

/* Literal-word rows for the subset opcodes that take one; MOVETA and MOVEFA
 * are covered by their direct tests instead. */
static const row gpu_rows[] = {
    /* ADD R1,R2 (TRM p.46): a carry out sets C. */
    {0x0022, 1, 0xffffffffu, 0, 0, Z | C, 2, 0, 0},
    /* ADDQ #1,R2 (TRM pp.45-46). */
    {0x0822, 0, 1, 0, 2, 0, 2, 0, 0},
    /* ADDQ #0,R2: an encoded field of 0 reads as 32 (policy). */
    {0x0802, 0, 1, 0, 33, 0, 2, 0, 0},
    /* SUB R1,R2 (TRM p.57): a borrow sets C. */
    {0x1022, 5, 3, 0, 0xfffffffeu, C | N, 2, 0, 0},
    /* SUBQ #1,R2 (TRM p.57). */
    {0x1822, 0, 0, 0, 0xffffffffu, C | N, 2, 0, 0},
    /* SUBQ #0,R2 reads 32 (policy): 32 - 32 is zero with no borrow. */
    {0x1802, 0, 32, 0, 0, Z, 2, 0, 0},
    /* CMP R1,R2 (TRM p.46): the flags of R2 - R1; R2 unchanged. */
    {0x7822, 5, 3, 0, 3, C | N, 2, 0, 0},
    /* CMPQ #-16,R2 (TRM p.46): C is the unsigned borrow (policy). */
    {0x7e02, 0, 0, 0, 0, C, 2, 0, 0},
    /* CMPQ #0,R2. */
    {0x7c02, 0, 0, 0, 0, Z, 2, 0, 0},
    /* MOVE R1,R2 (TRM p.49): the flags are unchanged. */
    {0x8822, 0x12345678u, 0xffffffffu, ALL_FLAGS, 0x12345678u, ALL_FLAGS, 2, 0, 0},
    /* MOVEQ #31,R2 (TRM p.51). */
    {0x8fe2, 0, 0, ALL_FLAGS, 31, ALL_FLAGS, 2, 0, 0},
    /* MOVEI #$12345678,R2: the low word first, then the high word (TRM p.50). */
    {0x9802, 0, 0, ALL_FLAGS, 0x12345678u, ALL_FLAGS, 6, 0x12345678u, 0},
    /* LOAD (R1),R2 (TRM p.49). */
    {0xa422, JW_GPU_RAM_BASE + 0x100u, 0, ALL_FLAGS, 0x89abcdefu, ALL_FLAGS, 2,
     0x89abcdefu, 1},
    /* LOAD with the low two address bits set: local RAM ignores them and the
     * aligned long is read (policy, docs/native-contract.md). */
    {0xa422, JW_GPU_RAM_BASE + 0x101u, 0, ALL_FLAGS, 0x89abcdefu, ALL_FLAGS, 2,
     0x89abcdefu, 1},
    /* STORE R2,(R1) (TRM p.56). */
    {0xbc22, JW_GPU_RAM_BASE + 0x100u, 0x11223344u, ALL_FLAGS, 0x11223344u, ALL_FLAGS, 2,
     0x89abcdefu, 2},
    /* STORE with the low two address bits set: the aligned long is written. */
    {0xbc22, JW_GPU_RAM_BASE + 0x103u, 0x11223344u, ALL_FLAGS, 0x11223344u, ALL_FLAGS, 2,
     0x89abcdefu, 2},
    /* MOVE PC,R2 (TRM p.50). */
    {0xcc02, 0, 0, ALL_FLAGS, JW_GPU_RAM_BASE, ALL_FLAGS, 2, 0, 0},
    /* JUMP (R1) (TRM p.41): the target and delay slot are checked in
     * taken_jump_runs_slot and never_jump_runs_slot. */
    {0xd020, JW_GPU_RAM_BASE + 0x40u, 0xdeadbeefu, 0, 0xdeadbeefu, 0, 2, 0, 0},
    /* JR +2 taken (TRM pp.39-40). */
    {0xd440, 0, 0xdeadbeefu, 0, 0xdeadbeefu, 0, 2, 0, 0},
    /* JR +2 with a condition that never holds. */
    {0xd45f, 0, 0xdeadbeefu, 0, 0xdeadbeefu, 0, 2, 0, 0},
    /* NOP (TRM p.51). */
    {0xe400, 0, 0xdeadbeefu, ALL_FLAGS, 0xdeadbeefu, ALL_FLAGS, 2, 0, 0},
    /* SUBQT #1,R2 (TRM p.108): as SUBQ, flags unchanged. */
    {0x1c22, 1, 10, ALL_FLAGS, 9, ALL_FLAGS, 2, 0, 0},
    /* SHRQ #1,R2 (TRM p.107): logical right; C is the old bit 0. */
    {0x6422, 1, 3, ALL_FLAGS, 1, C, 2, 0, 0},
    /* ADDQT #1,R2 (TRM p.101): as ADDQ, flags unchanged. */
    {0x0c22, 1, 10, ALL_FLAGS, 11, ALL_FLAGS, 2, 0, 0},
    /* BTST #8,R2 (TRM p.101): bit set clears Z; R2 unchanged. */
    {0x3502, 8, 0x100, ALL_FLAGS, 0x100, 0, 2, 0, 0},
    /* XOR R1,R2 (TRM p.108): Z, N and C from the result and both operands. */
    {0x2c22, 0xf0f0f0f0u, 0x0f0f0f0fu, ALL_FLAGS, 0xffffffffu, N, 2, 0, 0},
    /* LOADB (R1),R2 (TRM p.49): local RAM reads the aligned long (policy). */
    {0x9c22, JW_GPU_RAM_BASE + 0x100u, 0, ALL_FLAGS, 0x89abcdefu, ALL_FLAGS, 2,
     0x89abcdefu, 1},
    /* SHLQ #8,R2 (TRM p.107): the field holds 32 - n; C is the old bit 31. */
    {0x6302, 24, 0x80000000u, ALL_FLAGS, 0, Z | C, 2, 0, 0},
    /* OR R1,R2 (TRM p.105): Z, N and C from the result and both operands. */
    {0x2822, 0xf0f0f0f0u, 0x0000000fu, ALL_FLAGS, 0xf0f0f0ffu, N, 2, 0, 0},
    /* AND R1,R2 (TRM p.101): Z, N and C from the result and both operands. */
    {0x2422, 0xf0f0f0f0u, 0xffff0000u, ALL_FLAGS, 0xf0f00000u, N | C, 2, 0, 0},
    /* SH R1,R2 (TRM p.106): logical shift by the signed count; C is the
     * shifted-out bit. */
    {0x5c22, 1, 3, ALL_FLAGS, 1, C, 2, 0, 0},
    /* RORQ #1,R2 (TRM p.106): rotate right; C is the old bit 31. */
    {0x7422, 1, 3, ALL_FLAGS, 0x80000001u, N, 2, 0, 0},
    /* NEG R2 (TRM p.105): 0 - Rd; C is Rd != 0. */
    {0x2002, 0, 5, ALL_FLAGS, 0xfffffffbu, N | C, 2, 0, 0},
    /* ADDC R1,R2 (TRM p.100): Rd + Rs + C. */
    {0x0422, 1, 2, C, 4, 0, 2, 0, 0},
    /* NOT R2 (TRM p.105): complement; C is Rd != 0. */
    {0x3002, 0, 0, ALL_FLAGS, 0xffffffffu, N, 2, 0, 0},
    /* STOREB R2,(R1) (TRM p.56): local RAM writes the aligned long (policy). */
    {0xb422, JW_GPU_RAM_BASE + 0x100u, 0x11223344u, ALL_FLAGS, 0x11223344u, ALL_FLAGS, 2,
     0x89abcdefu, 2},
};

static int gpu_subset_rows(void)
{
    for (unsigned i = 0; i < COUNT(gpu_rows); ++i) {
        if (!row_holds(&gpu_rows[i])) {
            fprintf(stderr, "%s:%d: row %u, word %04x\n", __FILE__, __LINE__, i,
                    (unsigned)gpu_rows[i].word);
            return 1;
        }
    }
    return 0;
}

/* One GPU step of `word` faults as unsupported at the instruction PC and changes
 * nothing but the fault record. */
static int opcode_faults_in_step(uint16_t word)
{
    static jw_machine expected;
    jw_machine *machine = gpu_machine();
    CHECK(machine);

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

/* SUBC is outside the locked subset: the 68000 stages it at the GPU RAM base
 * through the alias, starts the GPU, and the public API must report a distinct
 * GPU fault that changes nothing but the fault record. */
static int non_subset_opcode_faults_end_to_end(void)
{
    static guest g;
    jw_advance_result result;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);

    memset(&g, 0, sizeof(g));
    /* SUBC word 0x1422 in the high half, so it lands at JW_GPU_RAM_BASE. */
    emit_move_long(&g, 0x14220000u, JW_GPU_RAM_ALIAS);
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
    CHECK(machine->state.fault_opcode == 0x1422u);
    CHECK(machine->state.fault_opcode_valid == 1u);

    jw_machine_destroy(machine);
    return 0;
}

/* The non-subset opcodes all fault with the whole-machine diff: only the
 * fault record changes. The subset list is the literal one, not the decoder. */
static int gpu_fault_sweep(void)
{
    for (uint32_t opcode = 0; opcode < 64u; ++opcode) {
        if (opcode == 0u || opcode == 1u || opcode == 2u || opcode == 3u ||
            opcode == 4u || opcode == 6u || opcode == 7u || opcode == 8u ||
            opcode == 9u || opcode == 10u || opcode == 11u || opcode == 12u ||
            opcode == 13u || opcode == 23u || opcode == 24u || opcode == 25u ||
            opcode == 29u || opcode == 30u || opcode == 31u || opcode == 34u ||
            opcode == 35u || opcode == 36u || opcode == 37u || opcode == 38u ||
            opcode == 39u || opcode == 41u || opcode == 45u || opcode == 47u ||
            opcode == 51u || opcode == 52u || opcode == 53u || opcode == 57u)
            continue;
        if (opcode_faults_in_step((uint16_t)(opcode << 10 | 2u))) return 1;
    }
    return 0;
}

/* A nonzero unused field faults before the instruction runs: MOVEI and MOVE PC
 * take reg1 as zero, and NOP takes both fields as zero
 * (docs/native-contract.md policy). */
static int unused_field_faults(void)
{
    return opcode_faults_in_step(0x9822u) || /* MOVEI with reg1 = 1 */
        opcode_faults_in_step(0xcc22u) ||    /* MOVE PC with reg1 = 1 */
        opcode_faults_in_step(0xe420u) ||    /* NOP with reg1 = 1 */
        opcode_faults_in_step(0xe401u);      /* NOP with reg2 = 1 */
}

/* MOVETA R1,R2 (TRM p.104) writes R2 of the other register bank and leaves
 * bank 0 unchanged. The literal word is checked directly because the row
 * harness reads bank 0. */
static int moveta_moves_to_bank1(void)
{
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    machine->gpu.r[1] = 0x12345678u;
    machine->gpu.r[2] = 0xffffffffu;
    machine->gpu.bank1[2] = 0;
    machine->gpu.flags = 0x5u;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0x9022u); /* MOVETA R1,R2 */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.bank1[2] == 0x12345678u);
    CHECK(machine->gpu.r[2] == 0xffffffffu);
    CHECK(machine->gpu.flags == 0x5u);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 2u);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    jw_machine_destroy(machine);
    return 0;
}

/* MOVEFA R1,R2 (TRM p.104) reads R1 of the other register bank into bank 0.
 * The literal word is checked directly because the row harness reads bank 0. */
static int movefa_moves_from_bank1(void)
{
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    machine->gpu.bank1[1] = 0x12345678u;
    machine->gpu.r[2] = 0xffffffffu;
    machine->gpu.flags = 0x5u;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0x9422u); /* MOVEFA R1,R2 */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 0x12345678u);
    CHECK(machine->gpu.bank1[1] == 0x12345678u);
    CHECK(machine->gpu.flags == 0x5u);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 2u);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    jw_machine_destroy(machine);
    return 0;
}

/* A taken JR executes its delay-slot instruction, then reaches +6. */
static int taken_jr_runs_slot(void)
{
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd440u);      /* JR +2, condition 0 */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0x8fe2u); /* MOVEQ #31,R2 in the slot */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 2u);
    CHECK(machine->gpu.slot == 2u);
    CHECK(machine->gpu.target == JW_GPU_RAM_BASE + 6u);
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 31u);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 6u);
    CHECK(machine->gpu.slot == 0u);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    jw_machine_destroy(machine);
    return 0;
}

/* A JR whose condition never holds still runs its slot, then falls through. */
static int never_jr_runs_slot(void)
{
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd45fu); /* JR +2, condition 31 never */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0x8fe2u);
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.slot == 1u);
    CHECK(machine->gpu.target == JW_GPU_RAM_BASE + 6u);
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 31u);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 4u);
    CHECK(machine->gpu.slot == 0u);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    jw_machine_destroy(machine);
    return 0;
}

/* A JUMP whose condition never holds still runs its slot, then falls through. */
static int never_jump_runs_slot(void)
{
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    machine->gpu.r[1] = JW_GPU_RAM_BASE + 0x40u;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd03fu);      /* JUMP (R1), condition 31 never */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0x8fe2u);
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.slot == 1u);
    CHECK(machine->gpu.target == JW_GPU_RAM_BASE + 0x40u);
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 31u);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 4u);
    CHECK(machine->gpu.slot == 0u);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    jw_machine_destroy(machine);
    return 0;
}

/* A taken JUMP executes its delay-slot instruction, then reaches the address in
 * R1. */
static int taken_jump_runs_slot(void)
{
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    machine->gpu.r[1] = JW_GPU_RAM_BASE + 0x40u;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd020u);      /* JUMP (R1), condition 0 */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0x8fe2u); /* MOVEQ #31,R2 in the slot */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 2u);
    CHECK(machine->gpu.slot == 2u);
    CHECK(machine->gpu.target == JW_GPU_RAM_BASE + 0x40u);  /* pins the target */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 31u);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 0x40u);
    CHECK(machine->gpu.slot == 0u);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    jw_machine_destroy(machine);
    return 0;
}

/* A LOAD and a STORE in a delay slot execute. */
static int slot_load_store(void)
{
    static const uint16_t words[2] = {0xa422u, 0xbc22u}; /* LOAD, STORE */
    for (unsigned i = 0; i < COUNT(words); ++i) {
        jw_machine *machine = gpu_machine();
        CHECK(machine);
        machine->gpu.r[1] = JW_GPU_RAM_BASE + 0x100u;
        machine->gpu.r[2] = 0x11223344u;
        *local_long(&machine->gpu, JW_GPU_RAM_BASE + 0x100u) = 0x89abcdefu;
        poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd440u);
        poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, words[i]);
        CHECK(jw_risc_step(machine, &machine->gpu) == 1);
        CHECK(jw_risc_step(machine, &machine->gpu) == 1);
        CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 6u);
        CHECK(machine->gpu.r[2] == (i ? 0x11223344u : 0x89abcdefu));
        CHECK(*local_long(&machine->gpu, JW_GPU_RAM_BASE + 0x100u) ==
              (i ? 0x11223344u : 0x89abcdefu));
        CHECK(machine->state.fault == JW_FAULT_NONE);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* An instruction in the GPU's illegal-in-slot set faults at the slot PC and
 * changes nothing but the fault record. The JR before it has already run. */
static int illegal_in_slot(uint16_t word)
{
    static jw_machine expected;
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd440u);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, word);
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    expected = *machine;
    expected.state.fault = JW_FAULT_UNSUPPORTED_OPCODE;
    expected.state.fault_processor = JW_PROCESSOR_GPU;
    expected.state.fault_pc = JW_GPU_RAM_BASE + 2u;
    expected.state.fault_address = JW_GPU_RAM_BASE + 2u;
    expected.state.fault_opcode = word;
    expected.state.fault_opcode_valid = 1;
    CHECK(jw_risc_step(machine, &machine->gpu) == 0);
    CHECK(same_machine(machine, &expected));
    jw_machine_destroy(machine);
    return 0;
}

/* The GPU's stop is a store of 0 to G_CTRL: it clears GO, the PC and the
 * fresh-PC flag and changes no flag. */
static int stop_store(void)
{
    jw_machine *machine = gpu_machine();
    CHECK(machine);
    machine->gpu.go = 1;
    machine->gpu.pc_set = 1;
    machine->gpu.flags = ALL_FLAGS;
    machine->gpu.r[5] = JW_GPU_CTRL_ADDRESS;
    machine->gpu.r[6] = 0;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xbca6u); /* STORE R6,(R5) */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    CHECK(machine->gpu.go == 0u);
    CHECK(machine->gpu.pc == 0u);
    CHECK(machine->gpu.pc_set == 0u);
    CHECK(machine->gpu.flags == ALL_FLAGS);
    jw_machine_destroy(machine);
    return 0;
}

/* ---- negative controls ---- */

static int wrong_expectation(const char *marker)
{
    fprintf(stderr, "wrong_expectation: %s\n", marker);
    return 1;
}

/* The ADD row's expected result is off by one; the correct step rejects it. */
static int expect_wrong_result(void)
{
    row changed = gpu_rows[0];
    ++changed.result;
    return row_holds(&changed) ? 0 : wrong_expectation("result");
}

/* The ADDQ row is given the word for #2 where it expects #1. */
static int wrong_word(void)
{
    row changed = gpu_rows[1];
    changed.word = 0x0842u; /* ADDQ #2,R2 */
    return row_holds(&changed) ? 0 : wrong_expectation("word");
}

/* A non-subset GPU opcode must name the GPU; the control expects the DSP. */
static int expect_wrong_fault(void)
{
    jw_machine *machine = gpu_machine();
    int wrong;
    CHECK(machine);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0x1402u); /* SUBC */
    wrong = jw_risc_step(machine, &machine->gpu) == 0 &&
        machine->state.fault_processor == JW_PROCESSOR_DSP;
    jw_machine_destroy(machine);
    return wrong ? 0 : wrong_expectation("fault");
}

/* Opcode 5 is outside the subset; the control expects its GPU row shared. */
static int expect_wrong_subset(void)
{
    const int shared = jw_risc_op_handler(JW_RISC_GPU, 5) == JW_RISC_HANDLER_SHARED;
    return shared ? 0 : wrong_expectation("subset");
}

/* MOVE PC may not run in a delay slot; the control expects it to execute. */
static int expect_wrong_delay_slot(void)
{
    jw_machine *machine = gpu_machine();
    int executed;
    CHECK(machine);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd440u);      /* JR +2 */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0xcc02u); /* MOVE PC in the slot */
    executed = jw_risc_step(machine, &machine->gpu) == 1 &&
        jw_risc_step(machine, &machine->gpu) == 1;
    jw_machine_destroy(machine);
    return executed ? 0 : wrong_expectation("delay-slot");
}

/* A taken JUMP targets the address in R1; the control expects the fall-through
 * address, the target a broken JUMP would use. */
static int expect_wrong_jump(void)
{
    jw_machine *machine = gpu_machine();
    int wrong;
    CHECK(machine);
    machine->gpu.r[1] = JW_GPU_RAM_BASE + 0x40u;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd020u);      /* JUMP (R1) */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0x8fe2u); /* slot MOVEQ */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    wrong = machine->gpu.target == JW_GPU_RAM_BASE + 2u;
    jw_machine_destroy(machine);
    return wrong ? 0 : wrong_expectation("jump");
}

/* Copy the literal row for `word` into `out`; 0 when the row is absent. */
static int find_row(uint16_t word, row *out)
{
    for (unsigned i = 0; i < COUNT(gpu_rows); ++i)
        if (gpu_rows[i].word == word) { *out = gpu_rows[i]; return 1; }
    return 0;
}

/* The SUBQT row's expected result is off by one; the correct step rejects it. */
static int wrong_subqt(void)
{
    row changed;
    if (!find_row(0x1c22u, &changed)) return 0;
    ++changed.result;
    return row_holds(&changed) ? 0 : wrong_expectation("subqt");
}

/* The SHRQ row's expected flags are wrong; the correct step rejects it. */
static int wrong_shrq(void)
{
    row changed;
    if (!find_row(0x6422u, &changed)) return 0;
    changed.flags = 0;
    return row_holds(&changed) ? 0 : wrong_expectation("shrq");
}

/* The ADDQT row's expected result is off by one; the correct step rejects it. */
static int wrong_addqt(void)
{
    row changed;
    if (!find_row(0x0c22u, &changed)) return 0;
    ++changed.result;
    return row_holds(&changed) ? 0 : wrong_expectation("addqt");
}

/* The BTST row's expected flags are wrong; the correct step rejects it. */
static int wrong_btst(void)
{
    row changed;
    if (!find_row(0x3502u, &changed)) return 0;
    changed.flags = ALL_FLAGS;
    return row_holds(&changed) ? 0 : wrong_expectation("btst");
}

/* MOVETA must write the other bank; the control expects bank 0 to change. */
static int wrong_moveta(void)
{
    jw_machine *machine = gpu_machine();
    int wrong;
    CHECK(machine);
    machine->gpu.r[1] = 0x12345678u;
    machine->gpu.r[2] = 0xffffffffu;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0x9022u); /* MOVETA R1,R2 */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    wrong = machine->gpu.r[2] == 0x12345678u;
    jw_machine_destroy(machine);
    return wrong ? 0 : wrong_expectation("moveta");
}

/* The XOR row's expected result is wrong; the correct step rejects it. */
static int wrong_xor(void)
{
    row changed;
    if (!find_row(0x2c22u, &changed)) return 0;
    changed.result = 0;
    return row_holds(&changed) ? 0 : wrong_expectation("xor");
}

/* The LOADB row's expected value is wrong; the correct step rejects it. */
static int wrong_loadb(void)
{
    row changed;
    if (!find_row(0x9c22u, &changed)) return 0;
    changed.result = 0x89abcdeeu;
    return row_holds(&changed) ? 0 : wrong_expectation("loadb");
}

/* The SHLQ row's expected result is wrong; the correct step rejects it. */
static int wrong_shlq(void)
{
    row changed;
    if (!find_row(0x6302u, &changed)) return 0;
    changed.result = 1;
    return row_holds(&changed) ? 0 : wrong_expectation("shlq");
}

/* The OR row's expected result is wrong; the correct step rejects it. */
static int wrong_or(void)
{
    row changed;
    if (!find_row(0x2822u, &changed)) return 0;
    changed.result = 0;
    return row_holds(&changed) ? 0 : wrong_expectation("or");
}

/* The AND row's expected result is wrong; the correct step rejects it. */
static int wrong_and(void)
{
    row changed;
    if (!find_row(0x2422u, &changed)) return 0;
    changed.result = 0;
    return row_holds(&changed) ? 0 : wrong_expectation("and");
}

/* The SH row's expected flags are wrong; the correct step rejects it. */
static int wrong_sh(void)
{
    row changed;
    if (!find_row(0x5c22u, &changed)) return 0;
    changed.flags = 0;
    return row_holds(&changed) ? 0 : wrong_expectation("sh");
}

/* The RORQ row's expected result is wrong; the correct step rejects it. */
static int wrong_rorq(void)
{
    row changed;
    if (!find_row(0x7422u, &changed)) return 0;
    changed.result = 1;
    return row_holds(&changed) ? 0 : wrong_expectation("rorq");
}

/* The NEG row's expected result is wrong; the correct step rejects it. */
static int wrong_neg(void)
{
    row changed;
    if (!find_row(0x2002u, &changed)) return 0;
    changed.result = 5;
    return row_holds(&changed) ? 0 : wrong_expectation("neg");
}

/* The ADDC row's expected result ignores the carry-in; the correct step
 * rejects it. */
static int wrong_addc(void)
{
    row changed;
    if (!find_row(0x0422u, &changed)) return 0;
    changed.result = 3;
    return row_holds(&changed) ? 0 : wrong_expectation("addc");
}

/* The NOT row's expected result is wrong; the correct step rejects it. */
static int wrong_not(void)
{
    row changed;
    if (!find_row(0x3002u, &changed)) return 0;
    changed.result = 0;
    return row_holds(&changed) ? 0 : wrong_expectation("not");
}

/* The STOREB row's stored value is wrong; the correct step rejects it. */
static int wrong_storeb(void)
{
    row changed;
    if (!find_row(0xb422u, &changed)) return 0;
    changed.d = 0;
    return row_holds(&changed) ? 0 : wrong_expectation("storeb");
}

/* MOVEFA must read the other bank; the control expects bank 0 to be the
 * source and bank 1 unchanged. */
static int wrong_movefa(void)
{
    jw_machine *machine = gpu_machine();
    int wrong;
    CHECK(machine);
    machine->gpu.bank1[1] = 0x12345678u;
    machine->gpu.r[1] = 0xffffffffu;
    machine->gpu.r[2] = 0;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0x9422u); /* MOVEFA R1,R2 */
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    wrong = machine->gpu.r[2] == 0xffffffffu;
    jw_machine_destroy(machine);
    return wrong ? 0 : wrong_expectation("movefa");
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-result")) return expect_wrong_result();
    if (argc == 2 && !strcmp(argv[1], "--wrong-word")) return wrong_word();
    if (argc == 2 && !strcmp(argv[1], "--wrong-subqt")) return wrong_subqt();
    if (argc == 2 && !strcmp(argv[1], "--wrong-shrq")) return wrong_shrq();
    if (argc == 2 && !strcmp(argv[1], "--wrong-addqt")) return wrong_addqt();
    if (argc == 2 && !strcmp(argv[1], "--wrong-btst")) return wrong_btst();
    if (argc == 2 && !strcmp(argv[1], "--wrong-xor")) return wrong_xor();
    if (argc == 2 && !strcmp(argv[1], "--wrong-moveta")) return wrong_moveta();
    if (argc == 2 && !strcmp(argv[1], "--wrong-loadb")) return wrong_loadb();
    if (argc == 2 && !strcmp(argv[1], "--wrong-shlq")) return wrong_shlq();
    if (argc == 2 && !strcmp(argv[1], "--wrong-or")) return wrong_or();
    if (argc == 2 && !strcmp(argv[1], "--wrong-movefa")) return wrong_movefa();
    if (argc == 2 && !strcmp(argv[1], "--wrong-and")) return wrong_and();
    if (argc == 2 && !strcmp(argv[1], "--wrong-sh")) return wrong_sh();
    if (argc == 2 && !strcmp(argv[1], "--wrong-rorq")) return wrong_rorq();
    if (argc == 2 && !strcmp(argv[1], "--wrong-neg")) return wrong_neg();
    if (argc == 2 && !strcmp(argv[1], "--wrong-addc")) return wrong_addc();
    if (argc == 2 && !strcmp(argv[1], "--wrong-not")) return wrong_not();
    if (argc == 2 && !strcmp(argv[1], "--wrong-storeb")) return wrong_storeb();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-fault")) return expect_wrong_fault();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-subset")) return expect_wrong_subset();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-delay-slot")) return expect_wrong_delay_slot();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-jump")) return expect_wrong_jump();
    if (argc != 1) return 2;

    return non_subset_opcode_faults_end_to_end() || gpu_subset_rows() ||
        moveta_moves_to_bank1() || movefa_moves_from_bank1() ||
        gpu_fault_sweep() || unused_field_faults() ||
        taken_jr_runs_slot() || never_jr_runs_slot() ||
        taken_jump_runs_slot() || never_jump_runs_slot() ||
        slot_load_store() || illegal_in_slot(0x9802u) || illegal_in_slot(0xcc02u) ||
        illegal_in_slot(0xd020u) || illegal_in_slot(0xd440u) ||
        opcode_faults_in_step(0xd443u) /* reserved condition 3 */ || stop_store();
}
