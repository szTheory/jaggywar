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

static int gpu_faults(uint16_t word);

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

/* An out-of-range D_MTXA must not index local RAM. A wrapped address can land
 * back inside the window, so the MMULT bound checks the element index: mtxc 3
 * (width 3, stride 1) and mtxa 0xfffffffc make the first element 0x3fffffff,
 * and the step faults with the unwrapped address before reading RAM. MMULT is
 * outside the GPU subset, so the bound is pinned on the DSP and the GPU refuses
 * opcode 54 by table. */
static int mmult_refuses_out_of_range_mtxa(void)
{
    static jw_machine expected;
    const uint32_t word = 0xd822; /* MMULT R1, R2 */
    jw_machine *machine = vector_machine();
    CHECK(machine);

    machine->dsp.mtxc = 3;
    machine->dsp.mtxa = UINT32_C(0xfffffffc);
    machine->dsp.data_org = 0x00050005;
    machine->dsp.pc = JW_DSP_RAM_BASE;
    poke_risc(&machine->dsp, JW_DSP_RAM_BASE, (uint16_t)word);
    expected = *machine;
    expected.state.fault = JW_FAULT_ADDRESS;
    expected.state.fault_processor = JW_PROCESSOR_DSP;
    expected.state.fault_pc = JW_DSP_RAM_BASE;
    /* The record is the formed address; 4 * 0x3fffffff wraps below the base. */
    expected.state.fault_address = JW_DSP_RAM_BASE + UINT32_C(0xfffffffc);
    expected.state.fault_opcode = word;
    expected.state.fault_opcode_valid = 1;
    CHECK(jw_risc_step(machine, &machine->dsp) == 0);
    CHECK(same_machine(machine, &expected));

    /* The GPU refuses opcode 54 by table, at the instruction PC, changing
     * nothing but the fault record. */
    CHECK(gpu_faults((uint16_t)word) == 0);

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

/* The six opcode numbers whose meaning differs between the variants. */
static int is_collision(uint32_t opcode)
{
    return opcode == 32u || opcode == 33u || opcode == 42u ||
        opcode == 48u || opcode == 62u || opcode == 63u;
}

/* The locked GPU subset: exactly these opcodes execute on the GPU. The list is
 * literal, not derived from the decoder, so the check is independent of it. */
static int is_gpu_subset(uint32_t opcode)
{
    static const uint32_t subset[] = {
        0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 23, 24, 25, 29, 30, 31, 34, 35, 36, 37, 38, 39, 41, 45, 47, 51, 52, 53, 57
    };
    for (unsigned i = 0; i < COUNT(subset); ++i)
        if (subset[i] == opcode) return 1;
    return 0;
}

/* The GPU implements exactly the literal subset; every other row faults. */
static int gpu_subset_is_exact(void)
{
    for (uint32_t opcode = 0; opcode < 64u; ++opcode)
        CHECK(jw_risc_op_handler(JW_RISC_GPU, opcode) ==
              (is_gpu_subset(opcode) ? JW_RISC_HANDLER_SHARED : JW_RISC_HANDLER_UNIMPLEMENTED));
    return 0;
}

/* The DSP column did not move: every row is still shared. The six collision
 * names and handlers are pinned by collision_rows(). */
static int dsp_table_unchanged(void)
{
    for (uint32_t opcode = 0; opcode < 64u; ++opcode)
        CHECK(jw_risc_op_handler(JW_RISC_DSP, opcode) == JW_RISC_HANDLER_SHARED);
    return 0;
}

/* Both variants name the six collisions, and the names differ. */
static int collision_names_differ(uint32_t opcode)
{
    const char *d = jw_risc_op_name(JW_RISC_DSP, opcode);
    const char *g = jw_risc_op_name(JW_RISC_GPU, opcode);
    return d && g && strcmp(d, g) != 0;
}

/* The exact per-variant names and handlers of the six rows. */
static int collision_rows(void)
{
    static const struct {
        uint32_t opcode;
        const char *dsp, *gpu;
    } rows[] = {
        {32, "SUBQMOD", "SAT8"}, {33, "SAT16S", "SAT16"}, {42, "SAT32S", "LOADP"},
        {48, "MIRROR", "STOREP"}, {62, "none", "SAT24"}, {63, "ADDQMOD", "PACK/UNPACK"}
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        CHECK(collision_names_differ(rows[i].opcode));
        CHECK(strcmp(jw_risc_op_name(JW_RISC_DSP, rows[i].opcode), rows[i].dsp) == 0);
        CHECK(strcmp(jw_risc_op_name(JW_RISC_GPU, rows[i].opcode), rows[i].gpu) == 0);
        CHECK(jw_risc_op_handler(JW_RISC_DSP, rows[i].opcode) == JW_RISC_HANDLER_SHARED);
        CHECK(jw_risc_op_handler(JW_RISC_GPU, rows[i].opcode) == JW_RISC_HANDLER_UNIMPLEMENTED);
    }
    return 0;
}

/* The declarative rule columns of every row are in range, and every
 * non-collision row carries the same name and rules in both tables. The handler
 * column may differ: the GPU implements only its locked subset and faults the
 * rest. This is the rule-column drift check. */
static int table_invariants(void)
{
    for (uint32_t opcode = 0; opcode < 64u; ++opcode) {
        const char *d = jw_risc_op_name(JW_RISC_DSP, opcode);
        const char *g = jw_risc_op_name(JW_RISC_GPU, opcode);
        const uint32_t dh = jw_risc_op_handler(JW_RISC_DSP, opcode);
        const uint32_t gh = jw_risc_op_handler(JW_RISC_GPU, opcode);
        const uint32_t df = jw_risc_op_rule(JW_RISC_DSP, opcode, JW_RISC_RULE_FLAGS);
        const uint32_t gf = jw_risc_op_rule(JW_RISC_GPU, opcode, JW_RISC_RULE_FLAGS);
        const uint32_t dr = jw_risc_op_rule(JW_RISC_DSP, opcode, JW_RISC_RULE_REG1);
        const uint32_t gr = jw_risc_op_rule(JW_RISC_GPU, opcode, JW_RISC_RULE_REG1);
        const uint32_t di = jw_risc_op_rule(JW_RISC_DSP, opcode, JW_RISC_RULE_IMMEDIATE);
        const uint32_t gi = jw_risc_op_rule(JW_RISC_GPU, opcode, JW_RISC_RULE_IMMEDIATE);
        CHECK(d && g);
        CHECK(dh == JW_RISC_HANDLER_SHARED || dh == JW_RISC_HANDLER_UNIMPLEMENTED);
        CHECK(gh == JW_RISC_HANDLER_SHARED || gh == JW_RISC_HANDLER_UNIMPLEMENTED);
        /* The flags rule is an unsigned enum starting at FLAG_RESULT (0), so
         * the upper bound is the only meaningful range check; a lower bound
         * would compare unsigned against zero and trip GCC's -Wtype-limits. */
        CHECK(df <= FLAG_UNCHANGED);
        CHECK(gf <= FLAG_UNCHANGED);
        CHECK(dr >= R1_SOURCE && dr <= R1_OFFSET);
        CHECK(gr >= R1_SOURCE && gr <= R1_OFFSET);
        CHECK(di >= IMM_NONE && di <= IMM_QUICK_1_32);
        CHECK(gi >= IMM_NONE && gi <= IMM_QUICK_1_32);
        if (is_collision(opcode)) {
            CHECK(strcmp(d, g) != 0);
            CHECK(dh != gh);
        } else {
            CHECK(strcmp(d, g) == 0);
            CHECK(df == gf && dr == gr && di == gi);
            /* The handler column is the subset statement, so only a subset
             * opcode is required to be shared on both variants. */
            if (is_gpu_subset(opcode)) CHECK(dh == gh);
        }
    }
    return 0;
}

/* The exact rule columns of the six collision rows, and of a representative
 * shared row from each rule family. */
static int rule_columns(void)
{
    static const struct {
        uint32_t opcode, variant, flags, reg1, imm;
    } rows[] = {
        {0, JW_RISC_DSP, FLAG_RESULT, R1_SOURCE, IMM_NONE},
        {2, JW_RISC_DSP, FLAG_RESULT, R1_QUICK_1_32, IMM_QUICK_1_32},
        {31, JW_RISC_DSP, FLAG_RESULT, R1_SIGNED_5, IMM_SIGNED_5},
        {38, JW_RISC_DSP, FLAG_UNCHANGED, R1_ZERO, IMM_TWO_WORDS_LOW_FIRST},
        {54, JW_RISC_DSP, FLAG_RESULT, R1_SOURCE, IMM_NONE},
        {32, JW_RISC_GPU, FLAG_Z_ONLY, R1_ZERO, IMM_NONE},
        {33, JW_RISC_GPU, FLAG_Z_ONLY, R1_ZERO, IMM_NONE},
        {42, JW_RISC_GPU, FLAG_UNCHANGED, R1_POINTER, IMM_NONE},
        {48, JW_RISC_GPU, FLAG_UNCHANGED, R1_POINTER, IMM_NONE},
        {62, JW_RISC_GPU, FLAG_Z_ONLY, R1_ZERO, IMM_NONE},
        {63, JW_RISC_GPU, FLAG_UNCHANGED, R1_SUBOP_0_1, IMM_NONE},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        CHECK(jw_risc_op_rule(rows[i].variant, rows[i].opcode, JW_RISC_RULE_FLAGS) ==
              rows[i].flags);
        CHECK(jw_risc_op_rule(rows[i].variant, rows[i].opcode, JW_RISC_RULE_REG1) ==
              rows[i].reg1);
        CHECK(jw_risc_op_rule(rows[i].variant, rows[i].opcode, JW_RISC_RULE_IMMEDIATE) ==
              rows[i].imm);
    }
    return 0;
}

/* Execute one DSP row: set the instance, poke the literal word at the DSP RAM
 * base, set the program counter and call the internal step. */
static int dsp_executes_row(uint16_t word, uint32_t r2, uint32_t acc_hi, uint32_t mod,
                            uint32_t expected_result, uint32_t expected_flags)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);

    machine->dsp.r[2] = r2;
    machine->dsp.acc_hi = acc_hi;
    machine->dsp.mod = mod;
    poke_risc(&machine->dsp, JW_DSP_RAM_BASE, word);
    machine->dsp.pc = JW_DSP_RAM_BASE;
    machine->dsp.data_org = 0x00050005;
    CHECK(jw_risc_step(machine, &machine->dsp) == 1);
    CHECK(!machine->state.fault);
    CHECK(machine->dsp.r[2] == expected_result);
    CHECK(machine->dsp.flags == expected_flags);

    jw_machine_destroy(machine);
    return 0;
}

/* DSP opcode 62 has no row: the shared default faults, as the DSP. */
static int dsp_faults_62(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);

    poke_risc(&machine->dsp, JW_DSP_RAM_BASE, 0xf802);
    machine->dsp.pc = JW_DSP_RAM_BASE;
    machine->dsp.data_org = 0x00050005;
    CHECK(jw_risc_step(machine, &machine->dsp) == 0);
    CHECK(machine->state.fault == JW_FAULT_UNSUPPORTED_OPCODE);
    CHECK(machine->state.fault_processor == JW_PROCESSOR_DSP);
    CHECK(machine->state.fault_pc == JW_DSP_RAM_BASE);
    CHECK(machine->state.fault_address == JW_DSP_RAM_BASE);
    CHECK(machine->state.fault_opcode == 0xf802);
    CHECK(machine->state.fault_opcode_valid == 1);

    jw_machine_destroy(machine);
    return 0;
}

/* A GPU step of a GPU-only word faults as unimplemented and commits nothing
 * else: the snapshot differs only in the fault record. */
static int gpu_faults(uint16_t word)
{
    static jw_machine expected;
    jw_machine *machine = vector_machine();
    CHECK(machine);

    machine->gpu.data_org = 0x00040004;
    machine->gpu.pc = JW_GPU_RAM_BASE;
    poke_risc(&machine->gpu, JW_GPU_RAM_BASE, word);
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

/* A shared ADD and MOVE produce the same result and flags on both instances:
 * the core is shared, so the differential test is not "everything differs". */
static int shared_rows_agree(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);

    machine->dsp.r[1] = 3; machine->dsp.r[2] = 4;
    poke_risc(&machine->dsp, JW_DSP_RAM_BASE, 0x0022);
    machine->dsp.pc = JW_DSP_RAM_BASE;
    machine->dsp.data_org = 0x00050005;
    CHECK(jw_risc_step(machine, &machine->dsp) == 1);
    CHECK(machine->dsp.r[2] == 7 && machine->dsp.flags == 0);

    machine->gpu.r[1] = 3; machine->gpu.r[2] = 4;
    poke_risc(&machine->gpu, JW_GPU_RAM_BASE, 0x0022);
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.data_org = 0x00040004;
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 7 && machine->gpu.flags == 0);

    machine->dsp.r[1] = 9; machine->dsp.r[2] = 0; machine->dsp.flags = Z;
    poke_risc(&machine->dsp, JW_DSP_RAM_BASE, 0x8822);
    machine->dsp.pc = JW_DSP_RAM_BASE;
    machine->dsp.data_org = 0x00050005;
    CHECK(jw_risc_step(machine, &machine->dsp) == 1);
    CHECK(machine->dsp.r[2] == 9 && machine->dsp.flags == Z);

    machine->gpu.r[1] = 9; machine->gpu.r[2] = 0; machine->gpu.flags = Z;
    poke_risc(&machine->gpu, JW_GPU_RAM_BASE, 0x8822);
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.data_org = 0x00040004;
    CHECK(jw_risc_step(machine, &machine->gpu) == 1);
    CHECK(machine->gpu.r[2] == 9 && machine->gpu.flags == Z);

    jw_machine_destroy(machine);
    return 0;
}

/* The step has no hidden state: two identical machines give the same result,
 * and the same word from the same saved state gives the same result twice. The
 * same ADD is checked on both instances. */
static int idempotent_step(void)
{
    jw_machine *one = vector_machine();
    jw_machine *two = vector_machine();
    uint32_t result, flags, pc;
    CHECK(one && two);

    one->dsp.r[1] = 3; one->dsp.r[2] = 4;
    two->dsp.r[1] = 3; two->dsp.r[2] = 4;
    poke_risc(&one->dsp, JW_DSP_RAM_BASE, 0x0022);
    poke_risc(&two->dsp, JW_DSP_RAM_BASE, 0x0022);
    one->dsp.pc = two->dsp.pc = JW_DSP_RAM_BASE;
    one->dsp.data_org = two->dsp.data_org = 0x00050005;
    CHECK(jw_risc_step(one, &one->dsp) == 1);
    CHECK(jw_risc_step(two, &two->dsp) == 1);
    CHECK(one->dsp.r[2] == two->dsp.r[2] && one->dsp.flags == two->dsp.flags &&
          one->dsp.pc == two->dsp.pc);

    result = one->dsp.r[2];
    flags = one->dsp.flags;
    pc = one->dsp.pc;
    one->dsp.r[2] = 4; one->dsp.flags = 0; one->dsp.pc = JW_DSP_RAM_BASE;
    CHECK(jw_risc_step(one, &one->dsp) == 1);
    CHECK(one->dsp.r[2] == result && one->dsp.flags == flags && one->dsp.pc == pc);

    one->gpu.r[1] = 3; one->gpu.r[2] = 4;
    two->gpu.r[1] = 3; two->gpu.r[2] = 4;
    poke_risc(&one->gpu, JW_GPU_RAM_BASE, 0x0022);
    poke_risc(&two->gpu, JW_GPU_RAM_BASE, 0x0022);
    one->gpu.pc = two->gpu.pc = JW_GPU_RAM_BASE;
    one->gpu.data_org = two->gpu.data_org = 0x00040004;
    CHECK(jw_risc_step(one, &one->gpu) == 1);
    CHECK(jw_risc_step(two, &two->gpu) == 1);
    CHECK(one->gpu.r[2] == two->gpu.r[2] && one->gpu.flags == two->gpu.flags &&
          one->gpu.pc == two->gpu.pc);

    result = one->gpu.r[2];
    flags = one->gpu.flags;
    pc = one->gpu.pc;
    one->gpu.r[2] = 4; one->gpu.flags = 0; one->gpu.pc = JW_GPU_RAM_BASE;
    CHECK(jw_risc_step(one, &one->gpu) == 1);
    CHECK(one->gpu.r[2] == result && one->gpu.flags == flags && one->gpu.pc == pc);

    jw_machine_destroy(one);
    jw_machine_destroy(two);
    return 0;
}

/* The flag writer applies only the bits named by the instance's variant. The
 * same value means different things on the DSP and the GPU, and neither call
 * moves the other variant's fields. */
static int flag_writer_is_variant_aware(void)
{
    static jw_machine snapshot;
    jw_machine *machine = vector_machine();
    CHECK(machine);

    /* DSP: bit 5 is the sound enable and bit 10 clears the latch. */
    machine->dsp.enable = 0;
    machine->dsp.latch = 1;
    machine->dsp.imask = 1;
    machine->dsp.flags = 7;
    machine->gpu.int_ena[1] = 0;
    machine->gpu.int_latch[1] = 1;
    jw_risc_write_flags(&machine->dsp, 0x420);
    CHECK(machine->dsp.enable == 1 && machine->dsp.latch == 0);
    CHECK(machine->dsp.flags == 0 && machine->dsp.imask == 0);
    CHECK(machine->gpu.int_ena[1] == 0 && machine->gpu.int_latch[1] == 1);

    /* GPU: the same bits are INT_ENA1 and INT_CLR1. */
    machine->gpu.imask = 1;
    machine->gpu.flags = 7;
    jw_risc_write_flags(&machine->gpu, 0x420);
    CHECK(machine->gpu.int_ena[1] == 1 && machine->gpu.int_latch[1] == 0);
    CHECK(machine->gpu.flags == 0 && machine->gpu.imask == 0);
    CHECK(machine->dsp.enable == 1 && machine->dsp.latch == 0);

    /* Bit 14 sets REGPAGE on both layouts. */
    machine->dsp.regpage = 0;
    machine->gpu.regpage = 0;
    jw_risc_write_flags(&machine->dsp, 0x4000);
    CHECK(machine->dsp.regpage == 1);
    jw_risc_write_flags(&machine->gpu, 0x4000);
    CHECK(machine->gpu.regpage == 1);

    /* DMAEN (bit 15) is outside the GPU accepted mask: no field changes. */
    snapshot = *machine;
    jw_risc_write_flags(&machine->gpu, 0x8000);
    CHECK(same_machine(machine, &snapshot));

    jw_machine_destroy(machine);
    return 0;
}

/* Each control runs a real check against one wrong expectation. When the
 * correct code rejects the planted expectation, the control reports its marker
 * and exits 1; the generated CMake control asserts exactly that. */
static int wrong_expectation(const char *marker)
{
    fprintf(stderr, "wrong_expectation: %s\n", marker);
    return 1;
}

/* The collision names are not equal: a merged name would make opcode 32 one
 * instruction instead of SUBQMOD on the DSP and SAT8 on the GPU. */
static int expect_same_name(void)
{
    const char *d = jw_risc_op_name(JW_RISC_DSP, 32);
    const char *g = jw_risc_op_name(JW_RISC_GPU, 32);
    CHECK(d && g);
    return strcmp(d, g) == 0 ? 0 : wrong_expectation("same-name");
}

/* The GPU does not execute the DSP's SUBQMOD: the planted expectation is that
 * opcode 32 returns 1 with r[2] = 5 - 1 = 4, and the GPU faults instead. */
static int expect_gpu_executes(void)
{
    jw_machine *machine = vector_machine();
    int executed;
    CHECK(machine);

    machine->gpu.r[2] = 5;
    poke_risc(&machine->gpu, JW_GPU_RAM_BASE, 0x8022);
    machine->gpu.pc = JW_GPU_RAM_BASE;
    machine->gpu.data_org = 0x00040004;
    executed = jw_risc_step(machine, &machine->gpu) == 1 && machine->gpu.r[2] == 4;

    jw_machine_destroy(machine);
    return executed ? 0 : wrong_expectation("gpu-executes");
}

/* The DSP does not execute opcode 62: the planted expectation is that it
 * returns 1, and the shared default faults as unsupported instead. */
static int expect_dsp_executes_62(void)
{
    jw_machine *machine = vector_machine();
    int executed;
    CHECK(machine);

    poke_risc(&machine->dsp, JW_DSP_RAM_BASE, 0xf802);
    machine->dsp.pc = JW_DSP_RAM_BASE;
    machine->dsp.data_org = 0x00050005;
    executed = jw_risc_step(machine, &machine->dsp) == 1;

    jw_machine_destroy(machine);
    return executed ? 0 : wrong_expectation("dsp-executes-62");
}

/* The GPU row does not inherit the DSP handler: opcode 32 is a shared handler
 * on the DSP and unimplemented on the GPU. */
static int expect_gpu_inherits(void)
{
    const int inherited = jw_risc_op_handler(JW_RISC_GPU, 32) ==
        jw_risc_op_handler(JW_RISC_DSP, 32);
    return inherited ? 0 : wrong_expectation("gpu-inherits");
}

/* The shared ADD row is not unimplemented: the planted expectation would hide a
 * shared row behind the GPU-only fault handler. */
static int wrong_shared_row(void)
{
    const int unimplemented =
        jw_risc_op_handler(JW_RISC_DSP, 0) == JW_RISC_HANDLER_UNIMPLEMENTED;
    return unimplemented ? 0 : wrong_expectation("shared-row");
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--expect-same-name")) return expect_same_name();
    if (argc == 2 && !strcmp(argv[1], "--expect-gpu-executes")) return expect_gpu_executes();
    if (argc == 2 && !strcmp(argv[1], "--expect-dsp-executes-62")) return expect_dsp_executes_62();
    if (argc == 2 && !strcmp(argv[1], "--expect-gpu-inherits")) return expect_gpu_inherits();
    if (argc == 2 && !strcmp(argv[1], "--wrong-shared-row")) return wrong_shared_row();
    if (argc != 1) return 2;

    if (shared_add_agrees() || gpu_ram_boundary() ||
        mmult_refuses_out_of_range_mtxa() || reset_zeroes_gpu()) return 1;
    if (collision_rows() || table_invariants() || gpu_subset_is_exact() ||
        dsp_table_unchanged() || rule_columns() || shared_rows_agree() ||
        idempotent_step()) return 1;

    /* The DSP's five rows execute exactly as before; opcode 62 faults. */
    if (dsp_executes_row(0x8022, 5, 0, 0, 4, 0) ||
        dsp_executes_row(0xfc22, 5, 0, 0, 6, 0) ||
        dsp_executes_row(0x8402, 0xffffffffu, 0, 0, 0xffffffffu, 0) ||
        dsp_executes_row(0x8402, 0x00010000u, 0, 0, 0x7fffu, 0) ||
        dsp_executes_row(0x8402, 0, 0, 0, 0, Z) ||
        dsp_executes_row(0xa802, 0x80000000u, 0, 0, 0x7fffffffu, 0) ||
        dsp_executes_row(0xc002, 0x80000000u, 0, 0, 1, 0) ||
        dsp_faults_62()) return 1;

    /* The GPU's six rows fault as unimplemented and move nothing else. */
    if (gpu_faults(0x8022) || gpu_faults(0x8402) || gpu_faults(0xa802) ||
        gpu_faults(0xc002) || gpu_faults(0xf802) || gpu_faults(0xfc22)) return 1;

    if (flag_writer_is_variant_aware()) return 1;

    return 0;
}
