/* The shared RISC seam: one opcode executes identically on the DSP and GPU
 * instances through the internal step, the GPU's 1024-long local-RAM window is
 * enforced, and reset zeroes and tags the whole GPU instance. The test calls
 * jw_risc_step directly; there is no scheduler, start/stop or GPU program. */

#include "dsp_vectors.h"

/* Place `word` in the instance's own local RAM at `address`, selecting the base
 * from its variant. Unlike dsp_vectors.h's poke, this does not hard-code the DSP
 * base or the dsp field. BIG_INSTR makes the lower address the high half. */
static void poke_risc(jw_risc *p, uint32_t address, uint16_t word)
{
    const uint32_t base = p->variant == JW_RISC_GPU ? JW_GPU_RAM_BASE : JW_DSP_RAM_BASE;
    uint32_t *slot = &p->ram[(address - base) / 4u];
    *slot = address & 2u ? (*slot & 0xffff0000u) | word : (*slot & 0xffffu) | (uint32_t)word << 16;
}

/* ADD r1,r2 (0x0022): r[2] = 4 + 3 = 7, flags clear, PC advances by 2. The same
 * literal word must decode and execute alike on both instances. */
static int shared_add_agrees(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);

    machine->dsp.r[1] = 3;
    machine->dsp.r[2] = 4;
    poke_risc(&machine->dsp, JW_DSP_RAM_BASE, 0x0022);
    machine->dsp.pc = JW_DSP_RAM_BASE;
    machine->dsp.data_org = 0x00050005;
    CHECK(jw_risc_step(machine, &machine->dsp) == 1);
    CHECK(machine->dsp.r[2] == 7);
    CHECK(machine->dsp.flags == 0);
    CHECK(machine->dsp.pc == JW_DSP_RAM_BASE + 2u);

    machine->gpu.r[1] = 3;
    machine->gpu.r[2] = 4;
    poke_risc(&machine->gpu, JW_GPU_RAM_BASE, 0x0022);
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.data_org = 0x00040004;
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 7);
    CHECK(machine->gpu.flags == 0);
    CHECK(machine->gpu.pc == JW_GPU_RAM_BASE + 2u);

    jw_machine_destroy(machine);
    return 0;
}

/* The GPU window is exactly 1024 longs from JW_GPU_RAM_BASE: the last word
 * (0xf03ffe) executes, and the first address past it (0xf04000) faults as the
 * GPU, not the DSP. */
static int gpu_ram_boundary(void)
{
    jw_machine *machine = vector_machine();
    const uint32_t last = JW_GPU_RAM_BASE + 4u * JW_GPU_RAM_WORDS - 2u;
    const uint32_t past = JW_GPU_RAM_BASE + 4u * JW_GPU_RAM_WORDS;
    CHECK(machine);

    poke_risc(&machine->gpu, last, NOP_WORD);
    machine->gpu.pc = last;
    machine->gpu.data_org = 0x00040004;
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.pc == past);
    CHECK(!machine->state.fault);

    machine->gpu.pc = past;
    CHECK(jw_risc_step(machine, &machine->gpu) == 0);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_GPU);
    CHECK(machine->state.fault_pc == past);

    jw_machine_destroy(machine);
    return 0;
}

/* A dirtied GPU instance returns to all-zero except its variant tag: reset
 * memsets the whole instance, not only the tag. The DSP stays variant 0. */
static int reset_zeroes_gpu(void)
{
    jw_machine *machine = vector_machine();
    jw_risc expected;
    CHECK(machine);

    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.ram[0] = 0x11223344u;
    machine->gpu.int_ena[0] = 1;
    memset(&expected, 0, sizeof expected);
    expected.variant = JW_RISC_GPU;

    jw_devices_reset(machine);
    CHECK(memcmp(&machine->gpu, &expected, sizeof expected) == 0);
    CHECK(machine->gpu.variant == JW_RISC_GPU);
    CHECK(machine->dsp.variant == JW_RISC_DSP);

    jw_machine_destroy(machine);
    return 0;
}

int main(void)
{
    if (shared_add_agrees() || gpu_ram_boundary() || reset_zeroes_gpu()) return 1;
    return 0;
}
