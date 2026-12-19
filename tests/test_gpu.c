/* The profile-5 GPU through the public route: the 68000 loads an original
 * program into local RAM through the 32-bit alias, sets G_END, G_FLAGS and
 * G_PC, starts it with G_CTRL, polls G_CTRL and reads the result from main
 * RAM. The GPU executes the shared RISC subset, stops itself, and a GPU store
 * to a DSP register faults as the GPU instead of mutating DSP state. */

#include "machine_internal.h"
#include "machine_compare.h"
#include "tom_cry.h"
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

static int ram_long(const jw_machine *machine, uint32_t address, uint32_t *out)
{
    uint8_t bytes[4];
    size_t copied = 0;
    if (jw_machine_read_ram(machine, address, bytes, 4, &copied) != JW_OK || copied != 4)
        return 0;
    *out = ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
        ((uint32_t)bytes[2] << 8) | bytes[3];
    return 1;
}

/* The original program, hand-derived from the shared instruction rows (TRM
 * rev. 8 pp.100-107):
 *   MOVEI #$2000,R1 / LOAD (R1),R2 / MOVEI #7,R3 / ADD R3,R2
 *   MOVEI #$2004,R4 / STORE R2,(R4)
 *   MOVEI #$F02114,R5 / MOVEQ #0,R6 / STORE R6,(R5)   (the GPU stops itself)
 * Seventeen words plus one NOP pad, packed high word first into nine longs. */
static const uint32_t gpu_program[9] = {
    0x98012000u, 0x0000a422u, 0x98030007u, 0x00000062u, 0x98042004u,
    0x0000bc82u, 0x98052114u, 0x00f08c06u, 0xbca6e400u
};

/* The 68000 loads the program through the alias, writes the input, G_END, a
 * zero G_FLAGS, G_PC and the G_CTRL start. */
static void emit_gpu_start(guest *g)
{
    for (unsigned i = 0; i < COUNT(gpu_program); ++i)
        emit_move_long(g, gpu_program[i], JW_GPU_RAM_ALIAS + 4u * i);
    emit_move_long(g, 5, 0x2000);                       /* input */
    emit_move_long(g, 0x00040004, JW_GPU_END_ADDRESS);   /* BIG_INSTR both halves */
    emit_move_long(g, 0, JW_GPU_FLAGS_ADDRESS);
    emit_move_long(g, JW_GPU_RAM_BASE, JW_GPU_PC_ADDRESS);
    emit_move_long(g, 1, JW_GPU_CTRL_ADDRESS);          /* start */
}

/* Poll G_CTRL until the GPU has cleared GPUGO, then stop. */
static void build_gpu_polling(guest *g)
{
    memset(g, 0, sizeof(*g));
    emit_gpu_start(g);
    emit(g, 0x2039); emit_long(g, JW_GPU_CTRL_ADDRESS); /* MOVE.L G_CTRL,D0 */
    emit(g, 0x0c80); emit_long(g, 0x2000);              /* CMPI.L #$2000,D0 */
    emit(g, 0x66f2);                                    /* BNE.S back */
    emit(g, 0x4e72); emit(g, 0x2700);                   /* STOP #$2700 */
}

/* Run the program through the public API and return the result long. */
static int run_gpu_guest(uint32_t *value)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);
    build_gpu_polling(&g);
    CHECK(load(machine, &g));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(machine->gpu.go == 0);
    CHECK(machine->gpu.pc == 0);
    CHECK(machine->gpu.pc_set == 0);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_68000);
    CHECK(ram_long(machine, 0x2004, value));
    jw_machine_destroy(machine);
    return 0;
}

static int end_to_end_program(void)
{
    uint32_t value = 0;
    CHECK(run_gpu_guest(&value) == 0);
    CHECK(value == 0x0cu); /* input 5 plus 7 */
    return 0;
}

/* G_CTRL reads VERSION 2 plus the live GO bit. */
static int g_ctrl_read(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    uint32_t value = 0;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) == 1);
    CHECK(value == 0x2000u);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 1);
    CHECK(machine->gpu.go == 1);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) == 1);
    CHECK(value == 0x2001u);
    jw_machine_destroy(machine);
    return 0;
}

/* The measured cartridge stop: a 32-bit nonzero G_CTRL write with GPUGO clear
 * is accepted, stores the documented control bits and must not start the GPU. */
static int g_ctrl_measured_stop(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    uint32_t value = 0;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u);
    CHECK(machine->gpu.go == 0);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) == 1);
    CHECK(value == 0x00002008u);
    jw_machine_destroy(machine);
    return 0;
}

/* Write `written` to G_CTRL on a fresh profile-5 machine and check the live GO
 * gate and the composed read-back. A fresh machine per case keeps a GO-set
 * write from making a later write fault. */
static int ctrl_write_read(uint32_t written, uint32_t expected_go, uint32_t expected_read)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    uint32_t value = 0;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, written) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, written);
    CHECK(machine->gpu.go == expected_go);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) == 1);
    CHECK(value == expected_read);
    jw_machine_destroy(machine);
    return 0;
}

/* Every documented control bit is stored and readable, high bits and VERSION
 * writes are dropped, and a GO-set write still starts the GPU. */
static int g_ctrl_control_bits(void)
{
    jw_machine *machine;
    uint32_t value = 0;
    /* Bits 1-4 and 6-11 are stored and read back with VERSION 2. */
    CHECK(ctrl_write_read(0x00000fdeu, 0, 0x00002fdeu) == 0);
    /* Undocumented high bits are accepted, not refused, and dropped. */
    machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 0xdeadbeefu) == 1);
    jw_machine_destroy(machine);
    CHECK(ctrl_write_read(0xdeadbeecu, 0, 0x00002eccu) == 0);
    /* A VERSION write is accepted and does not change the read-back. */
    CHECK(ctrl_write_read(0x00001000u, 0, 0x00002000u) == 0);
    /* The unused bit 5 is discarded. */
    CHECK(ctrl_write_read(0x00000020u, 0, 0x00002000u) == 0);
    /* The stop is clearing GPUGO; there is no separate STOP bit. */
    CHECK(ctrl_write_read(0, 0, 0x00002000u) == 0);
    /* A repeated idle write keeps the same stored bits and read-back. */
    machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) == 1);
    CHECK(value == 0x00002008u);
    CHECK(jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) == 1);
    CHECK(value == 0x00002008u && machine->gpu.go == 0);
    jw_machine_destroy(machine);
    /* GO-set writes still start the GPU, exactly as before. */
    CHECK(ctrl_write_read(0x00000009u, 1, 0x00002009u) == 0);
    CHECK(ctrl_write_read(1u, 1, 0x00002001u) == 0);
    return 0;
}

/* Place `word` in the GPU instance's own local RAM at `address`. BIG_INSTR makes
 * the lower address the high half. */
static void poke_gpu(jw_risc *gpu, uint32_t address, uint16_t word)
{
    uint32_t *slot = &gpu->ram[(address - JW_GPU_RAM_BASE) / 4u];
    *slot = address & 2u ? (*slot & 0xffff0000u) | word
                         : (*slot & 0xffffu) | (uint32_t)word << 16;
}

/* Pack a program's words into `p`'s local RAM from `base`, high half first. */
static void poke_words(jw_risc *p, uint32_t base, const uint16_t *words, size_t count)
{
    const uint32_t ram_base = p->variant == JW_RISC_GPU ? JW_GPU_RAM_BASE : JW_DSP_RAM_BASE;
    for (size_t i = 0; i < count; ++i) {
        const uint32_t address = base + 2u * (uint32_t)i;
        uint32_t *slot = &p->ram[(address - ram_base) / 4u];
        *slot = address & 2u ? (*slot & 0xffff0000u) | words[i]
                             : (*slot & 0xffffu) | (uint32_t)words[i] << 16;
    }
}

/* A GPU store to a DSP register faults as the GPU and mutates no DSP state.
 * The probe is STORE R2,(R1) with R1 = D_MTXC (0xf1a104). */
static int cross_processor_refusal(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK); /* tags the GPU instance */
    machine->gpu.r[1] = 0xf1a104u;
    machine->gpu.r[2] = 0x1234u;
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xbc22u); /* STORE R2,(R1) */
    CHECK(jw_risc_step(machine, &machine->gpu) == 0);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS);
    CHECK(machine->state.fault_address == 0xf1a104u);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_GPU);
    CHECK(machine->gpu.mtxc == 0);
    CHECK(machine->dsp.mtxc == 0);
    CHECK(machine->devices.tx[0] == 0 && machine->devices.tx[1] == 0);
    jw_machine_destroy(machine);
    return 0;
}

/* The GPU register route covers the control registers and local RAM only: a GPU
 * store to the matrix-control mirror (0xf02104) faults as the GPU, so the
 * documented refusal of the matrix and divide registers is pinned. The probe is
 * STORE R2,(R1) with R1 = the GPU-side D_MTXC mirror. */
static int gpu_matrix_register_refusal(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    machine->gpu.r[1] = 0xf02104u;
    machine->gpu.r[2] = 0u;
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xbc22u); /* STORE R2,(R1) */
    CHECK(jw_risc_step(machine, &machine->gpu) == 0);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS);
    CHECK(machine->state.fault_address == 0xf02104u);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_GPU);
    CHECK(machine->gpu.mtxc == 0);
    jw_machine_destroy(machine);
    return 0;
}

/* The GPU local RAM's external view: 16-bit read/write at 0xf03000 with the
 * high half at offset 0, the measured 32-bit write at the same view, 32-bit
 * write-only at 0xf0b000, and every other width, direction or boundary
 * refused. */
static int local_ram_view(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    const uint32_t last = JW_GPU_RAM_BASE + 4u * JW_GPU_RAM_WORDS;
    uint32_t value = 0;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    /* The two 16-bit halves of gpu.ram[0]. */
    CHECK(jw_devices_writable(machine, JW_GPU_RAM_BASE, 2, 0x1234) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_RAM_BASE, 2, 0x1234);
    CHECK(jw_devices_writable(machine, JW_GPU_RAM_BASE + 2, 2, 0x5678) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_RAM_BASE + 2, 2, 0x5678);
    CHECK(machine->gpu.ram[0] == 0x12345678u);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE, 2, &value) == 1 &&
          value == 0x1234u);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE + 2, 2, &value) == 1 &&
          value == 0x5678u);
    /* The 32-bit alias writes the whole long; the 16-bit view reads it back. */
    CHECK(jw_devices_writable(machine, JW_GPU_RAM_ALIAS, 4, 0x9abcdef0u) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_RAM_ALIAS, 4, 0x9abcdef0u);
    CHECK(machine->gpu.ram[0] == 0x9abcdef0u);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE, 2, &value) == 1 &&
          value == 0x9abcu);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE + 2, 2, &value) == 1 &&
          value == 0xdef0u);
    /* The measured 32-bit write at the 16-bit view stores the whole long, and
     * the measured 32-bit read returns it: the aligned base and its four bytes
     * must stay inside the window. */
    CHECK(jw_devices_writable(machine, JW_GPU_RAM_BASE, 4, 0x13572468u) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_RAM_BASE, 4, 0x13572468u);
    CHECK(machine->gpu.ram[0] == 0x13572468u);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE, 2, &value) == 1 &&
          value == 0x1357u);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE + 2, 2, &value) == 1 &&
          value == 0x2468u);
    CHECK(!jw_devices_writable(machine, JW_GPU_RAM_BASE + 2, 4, 0));
    CHECK(!jw_devices_writable(machine, last, 4, 0));
    CHECK(jw_devices_writable(machine, last - 4u, 4, 0) == 1);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE, 4, &value) == 1 &&
          value == 0x13572468u);
    CHECK(!jw_devices_read(machine, &machine->state, JW_GPU_RAM_BASE + 2, 4, &value));
    CHECK(!jw_devices_read(machine, &machine->state, last, 4, &value));
    CHECK(jw_devices_read(machine, &machine->state, last - 4u, 4, &value) == 1);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_ALIAS, 4, &value) == 0);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_RAM_ALIAS, 2, &value) == 0);
    CHECK(!jw_devices_writable(machine, JW_GPU_RAM_BASE, 1, 0));
    CHECK(!jw_devices_writable(machine, JW_GPU_RAM_BASE + 1, 2, 0));
    CHECK(!jw_devices_writable(machine, JW_GPU_RAM_BASE + 2, 1, 0));
    /* The last two even word addresses are accepted; the odd one and the
     * first address past the window are refused. */
    CHECK(jw_devices_writable(machine, last - 4u, 2, 0));
    CHECK(jw_devices_writable(machine, last - 2u, 2, 0));
    CHECK(!jw_devices_writable(machine, last - 1u, 2, 0));
    CHECK(!jw_devices_writable(machine, last, 2, 0));
    CHECK(!jw_devices_writable(machine, JW_GPU_RAM_ALIAS + 4u * JW_GPU_RAM_WORDS, 4, 0));
    jw_machine_destroy(machine);
    return 0;
}

/* A 68000 long read of `address` faults as the 68000. */
static int cpu_read_faults(uint32_t address)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_advance_result result;
    CHECK(machine);
    memset(&g, 0, sizeof(g));
    emit(&g, 0x2039); emit_long(&g, address); /* MOVE.L abs.L,D0 */
    CHECK(load(machine, &g));
    CHECK(jw_machine_advance(machine, 1, &no_input, &result) == JW_GUEST_FAULT);
    CHECK(result.stop_reason == JW_STOP_GUEST_FAULT);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS);
    CHECK(machine->state.fault_address == address);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_68000);
    jw_machine_destroy(machine);
    return 0;
}

/* A loaded profile-5 machine whose 68000 branches to itself. */
static jw_machine *loaded_machine(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    memset(&g, 0, sizeof(g));
    emit(&g, 0x60fe); /* BRA.S itself */
    return machine && load(machine, &g) ? machine : NULL;
}

/* A machine whose GPU is running a JR-to-itself spin at 0xf03000. */
static jw_machine *running_gpu_machine(void)
{
    jw_machine *machine = loaded_machine();
    if (!machine) return NULL;
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd7e0u);       /* JR to itself */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0xe400u);  /* delay slot */
    return machine;
}

static jw_status step(jw_machine *machine, uint32_t steps)
{
    jw_advance_result result;
    return jw_machine_advance(machine, steps, &no_input, &result);
}

/* The 68000 instruction used to probe a register: address in A1, data in D0. */
#define PROBE_WRITE_LONG 0x2280u /* MOVE.L D0,(A1) */
#define PROBE_WRITE_WORD 0x3280u /* MOVE.W D0,(A1) */
#define PROBE_READ_LONG 0x2011u  /* MOVE.L (A1),D0 */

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
    before.state.fault_processor = machine->state.fault_processor;
    if (!same_machine(machine, &before)) return 0;
    machine->state.fault = 0;
    return 1;
}

/* Put `word` at the GPU's PC and step it once. The GPU is tagged, running and
 * has BIG_INSTR, so only the instruction under test decides the result. */
static int gpu_step(jw_machine *machine, uint16_t word)
{
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, word);
    return jw_risc_step(machine, &machine->gpu);
}

/* A GPU store of `value` to `address` faults at `address` as the GPU and changes
 * nothing but the fault record. STORE R2,(R1). */
static int gpu_refused(jw_machine *machine, uint32_t address, uint32_t value)
{
    static jw_machine before;
    machine->gpu.r[1] = address;
    machine->gpu.r[2] = value;
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xbc22u);
    before = *machine;
    if (jw_risc_step(machine, &machine->gpu) != 0) return 0;
    if (machine->state.fault != JW_FAULT_ADDRESS ||
        machine->state.fault_address != address ||
        machine->state.fault_processor != JW_PROCESSOR_GPU)
        return 0;
    before.state.fault = machine->state.fault;
    before.state.fault_pc = machine->state.fault_pc;
    before.state.fault_address = machine->state.fault_address;
    before.state.fault_opcode = machine->state.fault_opcode;
    before.state.fault_opcode_valid = machine->state.fault_opcode_valid;
    before.state.fault_processor = machine->state.fault_processor;
    if (!same_machine(machine, &before)) return 0;
    machine->state.fault = 0;
    return 1;
}

/* A GPU fetch of `pc` faults as the GPU and changes nothing but the fault
 * record. `opcode_valid` says whether the instruction word was read. */
static int gpu_fetch_refused(jw_machine *machine, uint32_t pc, uint32_t fault_address,
                             uint32_t opcode_valid)
{
    static jw_machine before;
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = pc;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    before = *machine;
    if (jw_risc_step(machine, &machine->gpu) != 0) return 0;
    if (machine->state.fault != JW_FAULT_ADDRESS ||
        machine->state.fault_pc != pc ||
        machine->state.fault_address != fault_address ||
        machine->state.fault_opcode_valid != opcode_valid ||
        machine->state.fault_processor != JW_PROCESSOR_GPU)
        return 0;
    before.state.fault = machine->state.fault;
    before.state.fault_pc = machine->state.fault_pc;
    before.state.fault_address = machine->state.fault_address;
    before.state.fault_opcode = machine->state.fault_opcode;
    before.state.fault_opcode_valid = machine->state.fault_opcode_valid;
    before.state.fault_processor = machine->state.fault_processor;
    if (!same_machine(machine, &before)) return 0;
    machine->state.fault = 0;
    return 1;
}

/* A GPU G_FLAGS store of 0x400f sets Z/C/N/REGPAGE and leaves IMASK (the writer
 * only clears it) and every interrupt field alone. */
static int gpu_flags_store(void)
{
    jw_machine *machine = loaded_machine();
    CHECK(machine);
    machine->gpu.imask = 1; /* pre-set: the writer only clears IMASK */
    machine->gpu.r[1] = JW_GPU_FLAGS_ADDRESS;
    machine->gpu.r[2] = 0x400fu;
    CHECK(gpu_step(machine, 0xbc22u) == 1); /* STORE R2,(R1) */
    CHECK(machine->state.fault == JW_FAULT_NONE);
    CHECK(machine->gpu.flags == 0x7u);
    CHECK(machine->gpu.imask == 1u);
    CHECK(machine->gpu.regpage == 1u);
    for (unsigned i = 0; i < 5; ++i) CHECK(machine->gpu.int_ena[i] == 0);
    jw_machine_destroy(machine);
    return 0;
}

/* A GPU G_FLAGS load composes the live flags, IMASK and REGPAGE. */
static int gpu_flags_load(void)
{
    jw_machine *machine = loaded_machine();
    CHECK(machine);
    machine->gpu.flags = 0x5u;
    machine->gpu.imask = 1;
    machine->gpu.regpage = 1;
    machine->gpu.r[1] = JW_GPU_FLAGS_ADDRESS;
    machine->gpu.r[2] = 0xdeadbeefu;
    CHECK(gpu_step(machine, 0xa422u) == 1); /* LOAD (R1),R2 */
    CHECK(machine->state.fault == JW_FAULT_NONE);
    CHECK(machine->gpu.r[2] == 0x400du);
    jw_machine_destroy(machine);
    return 0;
}

/* The GPU bus refuses DMAEN, the interrupt fields, G_END/G_PC, a nonzero G_CTRL
 * store and the DSP registers; the 68000 refuses the same surface. */
static int gpu_bus_refusals(void)
{
    jw_machine *machine = loaded_machine();
    CHECK(machine);
    CHECK(gpu_refused(machine, JW_GPU_FLAGS_ADDRESS, 0x8000u)); /* DMAEN */
    CHECK(gpu_refused(machine, JW_GPU_FLAGS_ADDRESS, 0x0010u)); /* INT_ENA0 */
    CHECK(gpu_refused(machine, JW_GPU_FLAGS_ADDRESS, 0x0200u)); /* INT_CLR0 */
    CHECK(gpu_refused(machine, JW_GPU_END_ADDRESS, 0x00040004u));
    CHECK(gpu_refused(machine, JW_GPU_PC_ADDRESS, JW_GPU_RAM_BASE));
    CHECK(gpu_refused(machine, JW_GPU_CTRL_ADDRESS, 1u));
    CHECK(gpu_refused(machine, 0xf1a104u, 0x1234u)); /* D_MTXC */
    CHECK(gpu_refused(machine, 0xf1a148u, 0x1234u)); /* LTXD */
    /* The GPU register route covers the control registers and local RAM only:
     * the matrix, high-data and remainder registers and the DSP local RAM fault
     * as the GPU. */
    CHECK(gpu_refused(machine, 0xf02108u, 0x1234u)); /* G_MTXA */
    CHECK(gpu_refused(machine, 0xf02118u, 0x1234u)); /* G_HIDATA */
    CHECK(gpu_refused(machine, 0xf0211cu, 0x1234u)); /* G_REMAIN */
    CHECK(gpu_refused(machine, 0xf1b000u, 0x1234u)); /* DSP local RAM */
    CHECK(machine->gpu.mtxc == 0);
    CHECK(machine->devices.tx[0] == 0 && machine->devices.tx[1] == 0);
    /* The 68000 side: a DMAEN or interrupt bit in G_FLAGS, and a blitter write
     * of either width, fault as the 68000. */
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_FLAGS_ADDRESS, 0x8000u));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_FLAGS_ADDRESS, 0x0010u));
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf02200u, 0));
    CHECK(refused(machine, PROBE_WRITE_LONG, 0xf02298u, 0x12345678u));
    CHECK(refused(machine, PROBE_WRITE_WORD, 0xf02200u, 0));
    jw_machine_destroy(machine);
    return 0;
}

/* A fetch address outside the GPU window, and a MOVEI at the last word whose
 * data words would extend past it, fault at the instruction. The odd PC was
 * never fetched, so its record has no valid opcode; the MOVEI word was. */
static int gpu_fetch_refusals(void)
{
    jw_machine *machine = loaded_machine();
    const uint32_t last = JW_GPU_RAM_BASE + 4u * JW_GPU_RAM_WORDS - 2u;
    CHECK(machine);
    CHECK(gpu_fetch_refused(machine, JW_GPU_RAM_BASE + 1u, JW_GPU_RAM_BASE + 1u, 0));
    poke_gpu(&machine->gpu, last, 0x9802u); /* MOVEI #imm,R2 */
    CHECK(gpu_fetch_refused(machine, last, last, 1));
    jw_machine_destroy(machine);
    return 0;
}

/* A 68000 long write the 68000 makes while the GPU runs is accepted and stops
 * the GPU, clearing the execution state like the GPU's own stop. A pending
 * delay slot and jump target are set first so the clear is observable. */
static int accepted_running_stop(jw_machine *machine, uint32_t address, uint32_t value)
{
    machine->gpu.slot = 2;
    machine->gpu.target = JW_GPU_RAM_BASE + 0x10u;
    machine->gpu.last_ls = 1;
    put_be(machine->ram + 0x2000, 2, PROBE_WRITE_LONG);
    machine->state.pc = 0x2000;
    machine->state.a[1] = address;
    machine->state.d[0] = value;
    return step(machine, 1) == JW_OK && machine->state.fault == JW_FAULT_NONE &&
        machine->gpu.go == 0 && machine->gpu.pc == 0 && machine->gpu.slot == 0 &&
        machine->gpu.target == 0 && machine->gpu.last_ls == 0 && machine->gpu.pc_set == 0;
}

/* A nonzero GPU register write the 68000 makes while the GPU runs faults and
 * changes no GPU field; the measured zero G_CTRL write is accepted and stops
 * the GPU. */
static int running_refusals(void)
{
    jw_machine *machine = running_gpu_machine();
    uint32_t first = 0, second = 0;
    CHECK(machine);
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_CTRL_ADDRESS, 1));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_CTRL_ADDRESS, 2));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_END_ADDRESS, 0x00040004u));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_PC_ADDRESS, JW_GPU_RAM_BASE));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_FLAGS_ADDRESS, 0));
    /* G_CTRL reads VERSION 2 plus GO, and re-reading changes nothing. */
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &first) == 1);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &second) == 1);
    CHECK(first == 0x2001u && second == first && machine->gpu.go == 1);
    /* The measured zero long write while running is accepted and stops the GPU,
     * clearing a pending delay slot and jump target. */
    CHECK(accepted_running_stop(machine, JW_GPU_CTRL_ADDRESS, 0));
    jw_machine_destroy(machine);
    return 0;
}

/* A zero G_CTRL write while the GPU is already stopped is not the measured
 * running-stop access, so it must not clear the program-counter state: a later
 * start still uses the G_PC the 68000 wrote. */
static int stopped_zero_ctrl_keeps_pc(void)
{
    jw_machine *machine = loaded_machine();
    CHECK(machine);
    CHECK(jw_devices_writable(machine, JW_GPU_PC_ADDRESS, 4, JW_GPU_RAM_BASE) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_PC_ADDRESS, 4, JW_GPU_RAM_BASE);
    CHECK(machine->gpu.pc_set == 1);
    CHECK(jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 0) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 0);
    CHECK(machine->gpu.go == 0);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE);
    CHECK(machine->gpu.pc_set == 1);
    jw_machine_destroy(machine);
    return 0;
}

/* While the GPU is stopped, the 16-bit view and every unaccepted write or read
 * faults and changes nothing; a 32-bit nonzero control write is accepted. */
static int stopped_refusals(void)
{
    jw_machine *machine = loaded_machine();
    uint32_t value = 0;
    CHECK(machine);
    CHECK(refused(machine, PROBE_WRITE_WORD, JW_GPU_CTRL_ADDRESS, 0));
    CHECK(refused(machine, PROBE_WRITE_WORD, JW_GPU_FLAGS_ADDRESS, 0));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_FLAGS_ADDRESS, 1));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_FLAGS_ADDRESS, 0x4000));
    /* The long control write is accepted while stopped and reads back. */
    CHECK(jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 2) == 1);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 2);
    CHECK(machine->gpu.go == 0);
    CHECK(jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) == 1);
    CHECK(value == 0x2002u);
    CHECK(refused(machine, PROBE_READ_LONG, JW_GPU_FLAGS_ADDRESS, 0));
    CHECK(refused(machine, PROBE_READ_LONG, JW_GPU_PC_ADDRESS, 0));
    jw_machine_destroy(machine);
    return 0;
}

/* A start needs a fresh G_PC and a G_END with BIG_INSTR in both halves. */
static int start_faults(void)
{
    {
        jw_machine *machine = running_gpu_machine();
        CHECK(machine);
        machine->gpu.pc_set = 0;
        CHECK(step(machine, 1) == JW_GUEST_FAULT);
        CHECK(machine->state.fault == JW_FAULT_STATUS);
        CHECK(machine->state.fault_address == JW_GPU_PC_ADDRESS);
        CHECK(machine->state.fault_processor == JW_PROCESSOR_GPU);
        jw_machine_destroy(machine);
    }
    {
        jw_machine *machine = running_gpu_machine();
        CHECK(machine);
        machine->gpu.data_org = 0;
        CHECK(step(machine, 1) == JW_GUEST_FAULT);
        CHECK(machine->state.fault == JW_FAULT_STATUS);
        CHECK(machine->state.fault_address == JW_GPU_END_ADDRESS);
        CHECK(machine->state.fault_processor == JW_PROCESSOR_GPU);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* A GPU store of 0 to G_CTRL is the only stop: it clears GO, the PC and the
 * fresh-PC flag, so a later start without a new G_PC faults. */
static int immediate_self_stop(void)
{
    jw_machine *machine = loaded_machine();
    CHECK(machine);
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    machine->gpu.r[5] = JW_GPU_CTRL_ADDRESS;
    machine->gpu.r[6] = 0;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xbca6u); /* STORE R6,(R5) */
    CHECK(jw_risc_run(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.go == 0);
    CHECK(machine->gpu.pc == 0);
    CHECK(machine->gpu.pc_set == 0);
    /* Running the stopped GPU before GO is set is not a start: it does
     * nothing and faults nothing. */
    CHECK(jw_risc_run(machine, &machine->gpu) == 1);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    /* A later start without a fresh G_PC faults at the program counter. */
    machine->gpu.go = 1;
    CHECK(jw_risc_run(machine, &machine->gpu) == 0);
    CHECK(machine->state.fault == JW_FAULT_STATUS);
    CHECK(machine->state.fault_address == JW_GPU_PC_ADDRESS);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_GPU);
    jw_machine_destroy(machine);
    return 0;
}

/* The GPU runs in the same step as the 68000 action that starts it: the
 * fourteenth 68000 instruction is the G_CTRL start, and the result is already in
 * main RAM after that one call, not a later one. */
static int same_step_start(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_advance_result result;
    uint32_t value = 0;
    CHECK(machine);
    build_gpu_polling(&g);
    CHECK(load(machine, &g));
    /* Nine alias loads, the input, G_END, G_FLAGS, G_PC and the G_CTRL start. */
    CHECK(jw_machine_advance(machine, 14, &no_input, &result) == JW_OK);
    CHECK(result.actual_steps == 14);
    CHECK(machine->gpu.go == 0);
    CHECK(ram_long(machine, 0x2004, &value) && value == 0x0cu);
    jw_machine_destroy(machine);
    return 0;
}

/* The GPU runs before the DSP in the fixed tick: both store to main RAM 0x3000
 * and the DSP's value wins, while the GPU's second address keeps its own. */
static int run_order_pair(uint32_t *at3000, uint32_t *at3004)
{
    static const uint16_t gpu_program_words[] = {
        0x9801, 0x3000, 0x0000,  /* MOVEI #0x3000,R1 */
        0x9802, 0x1111, 0x0000,  /* MOVEI #0x1111,R2 */
        0xbc22,                  /* STORE R2,(R1): 0x3000 = 0x1111 */
        0x9801, 0x3004, 0x0000,  /* MOVEI #0x3004,R1 */
        0xbc22,                  /* STORE R2,(R1): 0x3004 = 0x1111 */
        0x9805, 0x2114, 0x00f0,  /* MOVEI #0xf02114,R5 */
        0x8c06,                  /* MOVEQ #0,R6 */
        0xbca6                   /* STORE R6,(R5): stop */
    };
    static const uint16_t dsp_program_words[] = {
        0x9801, 0x3000, 0x0000,  /* MOVEI #0x3000,R1 */
        0x9802, 0x2222, 0x0000,  /* MOVEI #0x2222,R2 */
        0xbc22,                  /* STORE R2,(R1): 0x3000 = 0x2222 */
        0x9805, 0xa114, 0x00f1,  /* MOVEI #0xf1a114,R5 */
        0x8c06,                  /* MOVEQ #0,R6 */
        0xbca6                   /* STORE R6,(R5): stop */
    };
    jw_machine *machine = loaded_machine();
    jw_advance_result result;
    CHECK(machine);
    poke_words(&machine->gpu, JW_GPU_RAM_BASE, gpu_program_words, COUNT(gpu_program_words));
    poke_words(&machine->dsp, JW_DSP_RAM_BASE, dsp_program_words, COUNT(dsp_program_words));
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    machine->dsp.data_org = 0x00040004u;
    machine->dsp.pc = JW_DSP_RAM_BASE;
    machine->dsp.go = 1;
    CHECK(jw_machine_advance(machine, 1, &no_input, &result) == JW_OK);
    CHECK(machine->gpu.go == 0 && machine->dsp.go == 0);
    CHECK(ram_long(machine, 0x3000, at3000) && ram_long(machine, 0x3004, at3004));
    jw_machine_destroy(machine);
    return 0;
}

static int dsp_gpu_order(void)
{
    uint32_t at3000 = 0, at3004 = 0;
    CHECK(run_order_pair(&at3000, &at3004) == 0);
    CHECK(at3000 == 0x2222u);
    CHECK(at3004 == 0x1111u);
    return 0;
}

/* A stopped 68000 idles while the GPU runs and reports waiting only after the
 * GPU stops. */
static int stopped_68000_idles(void)
{
    jw_machine *machine = loaded_machine();
    jw_advance_result result;
    CHECK(machine);
    machine->state.stopped = 1;
    machine->state.sr = 0x2700;
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xd7e0u);      /* JR to itself */
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0xe400u); /* delay slot */
    CHECK(jw_devices_active(machine) == 1);
    CHECK(jw_machine_advance(machine, 1, &no_input, &result) == JW_OK);
    CHECK(result.stop_reason == JW_STOP_BUDGET);
    CHECK(result.idle_ticks == 1 && machine->state.idle_ticks == 1);
    CHECK(machine->gpu.go == 1);
    CHECK(jw_machine_advance(machine, 5, &no_input, &result) == JW_OK);
    CHECK(result.stop_reason == JW_STOP_BUDGET);
    CHECK(result.idle_ticks == 5);
    CHECK(machine->gpu.go == 1);
    /* Replace the spin with a self-stop: the GPU stores 0 to G_CTRL. */
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0x9805u);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 2u, 0x2114u);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 4u, 0x00f0u);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 6u, 0x8c06u);
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE + 8u, 0xbca6u);
    CHECK(jw_machine_advance(machine, 1, &no_input, &result) == JW_OK);
    CHECK(machine->gpu.go == 0);
    CHECK(jw_machine_advance(machine, 1, &no_input, &result) == JW_OK);
    CHECK(result.stop_reason == JW_STOP_WAITING);
    jw_machine_destroy(machine);
    return 0;
}

/* The same GPU program reaches the same machine when advanced in 1-, 2-, 7-step
 * and maximum-budget chunks. */
static int gpu_budgets_agree(void)
{
    static guest g;
    static const uint32_t budgets[4] = {1, 2, 7, JW_MAX_WORK_STEPS};
    jw_machine *reference = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    build_gpu_polling(&g);
    CHECK(reference && machine && load(reference, &g));
    CHECK(run_to_waiting(reference, JW_MAX_WORK_STEPS));
    for (unsigned i = 0; i < COUNT(budgets); ++i) {
        CHECK(load(machine, &g));
        CHECK(run_to_waiting(machine, budgets[i]));
        CHECK(same_machine(machine, reference));
    }
    jw_machine_destroy(machine);
    jw_machine_destroy(reference);
    return 0;
}

/* Reset restores the GPU to a zeroed, tagged instance, and both the reset
 * replay and a second load reach the same machine as a separately loaded and run
 * fresh machine. The reference is loaded and run once and never reset or reloaded
 * after loading, so each comparison is against a different machine, not the one
 * under test. */
static int gpu_reset_replay(void)
{
    static guest g;
    static const jw_risc zero = { .variant = JW_RISC_GPU };
    jw_machine *fresh = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    uint32_t value = 0;
    CHECK(fresh && machine);
    build_gpu_polling(&g);
    CHECK(load(machine, &g));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(ram_long(machine, 0x2004, &value) && value == 0x0cu);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(!memcmp(&machine->gpu, &zero, sizeof zero));
    CHECK(load(fresh, &g));
    CHECK(run_to_waiting(fresh, JW_MAX_WORK_STEPS));
    CHECK(ram_long(fresh, 0x2004, &value) && value == 0x0cu);
    /* Reset restores the direct-load payload, so the guest runs from the start. */
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(ram_long(machine, 0x2004, &value) && value == 0x0cu);
    CHECK(same_machine(machine, fresh));
    /* A second load (which resets as part of loading) reaches the same machine
     * again. */
    CHECK(load(machine, &g));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(same_machine(machine, fresh));
    jw_machine_destroy(fresh);
    jw_machine_destroy(machine);
    return 0;
}

/* Two instances stay byte-isolated, and same_machine sees each GPU field. */
static int instance_isolation(void)
{
    static guest g;
    jw_machine *a = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_machine *b = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    build_gpu_polling(&g);
    CHECK(a && b && load(a, &g) && load(b, &g));
    a->gpu.ram[0] = 1;
    b->gpu.ram[0] = 2;
    CHECK(!same_machine(a, b));
    b->gpu.ram[0] = 1;
    CHECK(same_machine(a, b));
    CHECK(run_to_waiting(a, JW_MAX_WORK_STEPS));
    CHECK(run_to_waiting(b, JW_MAX_WORK_STEPS));
    CHECK(same_machine(a, b));
    a->gpu.pc_set = 1; CHECK(!same_machine(a, b)); a->gpu.pc_set = 0;
    a->gpu.go = 1; CHECK(!same_machine(a, b)); a->gpu.go = 0;
    a->gpu.ram[0] ^= 0x80000000u; CHECK(!same_machine(a, b)); a->gpu.ram[0] ^= 0x80000000u;
    CHECK(same_machine(a, b));
    jw_machine_destroy(a);
    jw_machine_destroy(b);
    return 0;
}

/* Raise a GPU fault (a store to D_MTXC), require processor 2, then clear only
 * the fault kind so a later refusal must overwrite the stale label. */
static int raise_gpu_fault(jw_machine *machine)
{
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    machine->gpu.r[1] = 0xf1a104u;
    machine->gpu.r[2] = 0x1234u;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xbc22u);
    if (jw_risc_step(machine, &machine->gpu) != 0) return 0;
    if (machine->state.fault_processor != JW_PROCESSOR_GPU) return 0;
    machine->state.fault = 0;
    machine->gpu.go = 0;
    return 1;
}

/* A cleared GPU fault must not leave processor 2 on a later 68000 refusal,
 * including the CRY scanline path. */
static int cleared_fault_keeps_68000_label(void)
{
    jw_machine *machine = loaded_machine();
    uint8_t handoff = 0;
    CHECK(machine);
    /* A 68000 refusal after a cleared GPU fault names processor 0. */
    CHECK(raise_gpu_fault(machine));
    CHECK(refused(machine, PROBE_WRITE_LONG, JW_GPU_FLAGS_ADDRESS, 0x8000u));
    /* The CRY scanline path names processor 0 too, not the stale GPU label. */
    CHECK(raise_gpu_fault(machine));
    machine->handoff = &handoff;
    machine->state.video_olp = 0x2001u;
    CHECK(jw_cry_scanline(machine, 0, 0, 0) == 0);
    CHECK(machine->state.fault == JW_FAULT_DEVICE);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_68000);
    machine->handoff = NULL;
    jw_machine_destroy(machine);
    return 0;
}

/* Negative controls: each runs a real check against one wrong expectation. The
 * control returns 0 when the wrong expectation holds (the bug is present) and
 * exits 1 with its marker when the correct code rejects it. */
static int wrong_expectation(const char *marker)
{
    fprintf(stderr, "wrong_expectation: %s\n", marker);
    return 1;
}

/* The old result: input 5 plus 7 read back as 0x0d. */
static int expect_wrong_result(void)
{
    uint32_t value = 0;
    if (run_gpu_guest(&value) != 0) return 2;
    return value == 0x0du ? 0 : wrong_expectation("result");
}

/* A start without a fresh G_PC must fault; the control expects it to succeed. */
static int expect_wrong_start_policy(void)
{
    jw_machine *machine = running_gpu_machine();
    int started;
    CHECK(machine);
    machine->gpu.pc_set = 0;
    started = step(machine, 1) == JW_OK;
    jw_machine_destroy(machine);
    return started ? 0 : wrong_expectation("start-policy");
}

/* A GPU fault must name the GPU; the control expects processor 0 or 1. */
static int expect_wrong_fault(void)
{
    jw_machine *machine = loaded_machine();
    int faulted;
    uint32_t processor;
    CHECK(machine);
    machine->gpu.data_org = 0x00040004u;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.pc_set = 1;
    machine->gpu.go = 1;
    machine->gpu.r[1] = 0xf1a104u;
    machine->gpu.r[2] = 0x1234u;
    poke_gpu(&machine->gpu, JW_GPU_RAM_BASE, 0xbc22u); /* STORE R2,(R1) */
    faulted = jw_risc_step(machine, &machine->gpu) == 0;
    processor = machine->state.fault_processor;
    jw_machine_destroy(machine);
    if (!faulted) return 2;
    return processor != JW_PROCESSOR_GPU ? 0 : wrong_expectation("fault");
}

/* The old half order: offset 0 is the low half. */
static int expect_wrong_half_order(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    int swapped;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    jw_devices_write(machine, &machine->state, JW_GPU_RAM_BASE, 2, 0x1234);
    jw_devices_write(machine, &machine->state, JW_GPU_RAM_BASE + 2, 2, 0x5678);
    swapped = machine->gpu.ram[0] == 0x56781234u;
    jw_machine_destroy(machine);
    return swapped ? 0 : wrong_expectation("half-order");
}

/* The old order: the GPU's value wins at 0x3000 instead of the DSP's. */
static int expect_wrong_order(void)
{
    uint32_t at3000 = 0, at3004 = 0;
    if (run_order_pair(&at3000, &at3004) != 0) return 2;
    return at3000 == 0x1111u ? 0 : wrong_expectation("order");
}

/* The old isolation: two machines with different GPU RAM compare equal. */
static int expect_wrong_isolation(void)
{
    static guest g;
    jw_machine *a = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    jw_machine *b = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    int equal;
    build_gpu_polling(&g);
    CHECK(a && b && load(a, &g) && load(b, &g));
    a->gpu.ram[0] = 1;
    b->gpu.ram[0] = 2;
    equal = same_machine(a, b);
    jw_machine_destroy(a);
    jw_machine_destroy(b);
    return equal ? 0 : wrong_expectation("isolation");
}

/* The old acceptance: a 32-bit nonzero G_CTRL write while the GPU is stopped
 * is refused. The control expects the refusal and exits 1 once the widened
 * acceptance stores the measured write. */
static int expect_wrong_ctrl_refusal(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    int accepted;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    accepted = jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u) == 1;
    jw_machine_destroy(machine);
    return accepted ? wrong_expectation("ctrl-accept") : 0;
}

/* The old read-back: with the acceptance gate refusing the measured write, the
 * read stays 0x2000. The control is differential: under the pre-fix contract
 * the gate refuses 0x00000008 and this returns 0; with the widened contract the
 * gate accepts and it exits 1 only when the stored control bit reads 0x2008. */
static int expect_wrong_ctrl_read_back(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    int accepted;
    uint32_t value = 0;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    accepted = jw_devices_writable(machine, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u);
    if (accepted == 0) {
        jw_machine_destroy(machine);
        return 0;
    }
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u);
    if (jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) != 1)
        value = 0;
    jw_machine_destroy(machine);
    return value == 0x00002008u ? wrong_expectation("ctrl-read-back") : 0;
}

/* The old GO handling: a nonzero control write stored a truthy go. The control
 * expects go to stay clear for the measured 0x00000008 stop write. */
static int expect_wrong_go_split(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    int split;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 0x00000008u);
    split = machine->gpu.go == 0;
    jw_machine_destroy(machine);
    return split ? wrong_expectation("go-split") : 0;
}

/* The old single-step handling: a truthy go from bit 4 and a read that drops
 * the stored SINGLE_GO bit. The control expects a stopped GPU and the stored
 * bits read back as 0x2018. */
static int expect_wrong_single_go(void)
{
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    int split, stored;
    uint32_t value = 0;
    CHECK(machine);
    CHECK(jw_machine_reset(machine) == JW_OK);
    jw_devices_write(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, 0x00000018u);
    if (jw_devices_read(machine, &machine->state, JW_GPU_CTRL_ADDRESS, 4, &value) != 1)
        value = 0;
    split = machine->gpu.go == 0;
    stored = value == 0x00002018u;
    jw_machine_destroy(machine);
    return split && stored ? wrong_expectation("single-go") : 0;
}

/* The measured zero running write must stop the GPU and clear the execution
 * state; the control expects the old refusal or a stale delay slot. */
static int expect_wrong_ctrl_running_zero(void)
{
    jw_machine *machine = running_gpu_machine();
    int wrong;
    CHECK(machine);
    machine->gpu.slot = 2;
    machine->gpu.target = JW_GPU_RAM_BASE + 0x10u;
    machine->gpu.last_ls = 1;
    put_be(machine->ram + 0x2000, 2, PROBE_WRITE_LONG);
    machine->state.pc = 0x2000;
    machine->state.a[1] = JW_GPU_CTRL_ADDRESS;
    machine->state.d[0] = 0;
    wrong = step(machine, 1) == JW_GUEST_FAULT || machine->gpu.slot != 0;
    jw_machine_destroy(machine);
    return wrong ? 0 : wrong_expectation("ctrl-running-zero");
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-result")) return expect_wrong_result();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-start-policy"))
        return expect_wrong_start_policy();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-fault")) return expect_wrong_fault();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-half-order"))
        return expect_wrong_half_order();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-order")) return expect_wrong_order();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-isolation"))
        return expect_wrong_isolation();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-ctrl-refusal"))
        return expect_wrong_ctrl_refusal();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-ctrl-read-back"))
        return expect_wrong_ctrl_read_back();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-go-split"))
        return expect_wrong_go_split();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-single-go"))
        return expect_wrong_single_go();
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-ctrl-running-zero"))
        return expect_wrong_ctrl_running_zero();
    if (argc != 1) return 2;
    return end_to_end_program() || g_ctrl_read() || g_ctrl_measured_stop() ||
        g_ctrl_control_bits() || cross_processor_refusal() ||
        gpu_matrix_register_refusal() ||
        local_ram_view() || cpu_read_faults(JW_GPU_RAM_BASE + 2) ||
        cpu_read_faults(JW_GPU_RAM_ALIAS) ||
        cpu_read_faults(JW_GPU_PC_ADDRESS) || gpu_flags_store() ||
        gpu_flags_load() || gpu_bus_refusals() || gpu_fetch_refusals() ||
        running_refusals() ||
        stopped_refusals() || stopped_zero_ctrl_keeps_pc() || start_faults() || immediate_self_stop() ||
        same_step_start() || dsp_gpu_order() || stopped_68000_idles() ||
        gpu_budgets_agree() || gpu_reset_replay() || instance_isolation() ||
        cleared_fault_keeps_68000_label();
}
