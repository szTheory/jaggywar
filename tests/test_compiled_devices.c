/* The three device writes the compiled guest needs, and their refusals. The
 * development profiles accept a 16-bit write to BG ($F00058) and a 32-bit zero
 * write to G_CTRL ($F02114) and D_CTRL ($F1A114) and discard the value. Every
 * other width, value, register and read faults atomically, and the diagnostic
 * profile faults on all three. */
#include "jaggywar/jaggywar.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ORIGIN UINT32_C(0x1000)

typedef struct {
    const char *name;
    uint16_t words[6];
    size_t count;
    uint32_t setup;     /* Instructions stepped before the one under test. */
    uint32_t address;   /* Device address of the access under test. */
    uint32_t sr_after;  /* Accepted rows only. */
} row;

#define W(address, value) {0x33fc, (value), (address) >> 16, (address) & 0xffff}, 4, 0, (address)
#define L(address, value) {0x23fc, (value) >> 16, (value) & 0xffff, (address) >> 16, (address) & 0xffff}, 5, 0, (address)

/* MOVE sets N and Z from the operand and clears V and C. Reset SR is $2700. */
static const row accepted[] = {
    {"move.w #$1234,BG", W(UINT32_C(0xf00058), 0x1234), 0x2700},
    {"move.w #$8000,BG", W(UINT32_C(0xf00058), 0x8000), 0x2708},
    {"move.l #0,G_CTRL", L(UINT32_C(0xf02114), UINT32_C(0)), 0x2704},
    {"move.l #0,D_CTRL", L(UINT32_C(0xf1a114), UINT32_C(0)), 0x2704},
};

/* The palette is present on every profile, so the diagnostic-profile refusal
 * that applies to the development-only devices above does not apply here. A
 * 32-bit write to the 16-bit palette is two word writes at the measured base
 * address: the high word to the first entry and the low word to the second.
 * MOVE.L sets N and Z from the longword and clears V and C. */
static const row accepted_palette[] = {
    {"move.l #$12345678,$F00400", {0x23fc, 0x1234, 0x5678, 0x00f0, 0x0400}, 5, 0, UINT32_C(0xf00400), 0x2700},
    /* The second word at the last entry wraps to entry zero, the mirror the
     * write branch implements. */
    {"move.l #$12345678,$F005FE", {0x23fc, 0x1234, 0x5678, 0x00f0, 0x05fe}, 5, 0, UINT32_C(0xf005fe), 0x2700},
};

static const row refused[] = {
    {"move.l #0,BG", L(UINT32_C(0xf00058), UINT32_C(0)), 0},
    {"move.w #0,G_CTRL", W(UINT32_C(0xf02114), 0), 0},
    {"move.w #0,D_CTRL", W(UINT32_C(0xf1a114), 0), 0},
    {"move.l #1,G_CTRL", L(UINT32_C(0xf02114), UINT32_C(1)), 0},
    {"move.l #1,D_CTRL", L(UINT32_C(0xf1a114), UINT32_C(1)), 0},
    {"move.l #$80000000,G_CTRL", L(UINT32_C(0xf02114), UINT32_C(0x80000000)), 0},
    {"move.l #$80000000,D_CTRL", L(UINT32_C(0xf1a114), UINT32_C(0x80000000)), 0},
    /* A byte write to the palette stays refused: the device is word-wide and
     * the measured long form is the only wider access it accepts. */
    {"move.b #0,$F00400", {0x13fc, 0x0000, 0x00f0, 0x0400}, 4, 0, UINT32_C(0xf00400), 0},
    /* The long form needs an even base word with room for the second word: a
     * write at the last word would run past the palette and an odd address is
     * not a word cycle, so both fault before any entry changes. */
    {"move.l #0,$F007FE", L(UINT32_C(0xf007fe), UINT32_C(0)), 0},
    {"move.l #0,$F00401", L(UINT32_C(0xf00401), UINT32_C(0)), 0},
    {"move.w #0,$F00056", W(UINT32_C(0xf00056), 0), 0},
    {"move.w #0,$F0005A", W(UINT32_C(0xf0005a), 0), 0},
    {"move.l #0,$F02110", L(UINT32_C(0xf02110), UINT32_C(0)), 0},
    {"move.l #0,$F1A110", L(UINT32_C(0xf1a110), UINT32_C(0)), 0},
    {"move.l #0,$F02116", L(UINT32_C(0xf02116), UINT32_C(0)), 0},
    /* lea BG,A1 then move.b 0(A0),(A1)+ */
    {"move.b d16(A0),(A1)+ to BG", {0x43f9, 0x00f0, 0x0058, 0x12e8, 0x0000}, 5, 1, UINT32_C(0xf00058), 0},
    {"move.b #0 to G_CTRL", {0x43f9, 0x00f0, 0x2114, 0x12e8, 0x0000}, 5, 1, UINT32_C(0xf02114), 0},
    {"move.b #0 to D_CTRL", {0x43f9, 0x00f1, 0xa114, 0x12e8, 0x0000}, 5, 1, UINT32_C(0xf1a114), 0},
    {"move.w BG,D0", {0x3039, 0x00f0, 0x0058}, 3, 0, UINT32_C(0xf00058), 0},
    {"move.l G_CTRL,D0", {0x2039, 0x00f0, 0x2114}, 3, 0, UINT32_C(0xf02114), 0},
    {"move.l D_CTRL,D0", {0x2039, 0x00f1, 0xa114}, 3, 0, UINT32_C(0xf1a114), 0},
};

/* The GPU local RAM long write is accepted only when the aligned base and its
 * four bytes are inside the 4 KiB window; the measured long read is pinned by
 * check_gpu_ram_read. Each row faults at the row address and leaves the machine
 * unchanged. */
static const row refused_gpu_ram[] = {
    {"move.l #0,$F03002", L(UINT32_C(0xf03002), UINT32_C(0)), 0},
    {"move.l #0,$F04000", L(UINT32_C(0xf04000), UINT32_C(0)), 0},
};

/* The palette words an accepted long write stores: the high word at the base
 * address and the low word at the next entry. */
static struct { uint32_t address; uint16_t word[2]; } palette_writes[] = {
    {UINT32_C(0xf00400), {0x1234, 0x5678}},
    {UINT32_C(0xf005fe), {0x1234, 0x5678}},
};

static void put_be32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24); out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8); out[3] = (uint8_t)value;
}

/* A fresh machine holding the row's words at ORIGIN, past its setup. */
static jw_machine *prepare(const row *r, uint32_t profile)
{
    uint8_t image[32 + sizeof(r->words)] = {'J', 'G', 'D', '1', 0, 1, 0, 32};
    jw_config config = {JW_API_VERSION, profile};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    size_t i;
    put_be32(image + 8, profile);
    put_be32(image + 12, ORIGIN);
    put_be32(image + 16, ORIGIN);
    put_be32(image + 20, UINT32_C(0x200000));
    put_be32(image + 24, (uint32_t)(2 * r->count));
    for (i = 0; i < r->count; ++i) {
        image[32 + 2 * i] = (uint8_t)(r->words[i] >> 8);
        image[33 + 2 * i] = (uint8_t)r->words[i];
    }
    if (jw_machine_create(&config, &machine) != JW_OK ||
        jw_machine_load(machine, image, 32 + 2 * r->count) != JW_OK ||
        (r->setup && (jw_machine_advance(machine, r->setup, &input, &result) != JW_OK ||
                      result.actual_steps != r->setup))) {
        jw_machine_destroy(machine);
        return NULL;
    }
    return machine;
}

/* Step the access once and require exactly the expected machine. */
static int check(const row *r, uint32_t profile, int accept)
{
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = prepare(r, profile), *expected = malloc(sizeof(*expected));
    jw_status status;
    size_t i;
    int ok = 0;
    if (!machine || !expected) goto done;
    memcpy(expected, machine, sizeof(*expected));
    status = jw_machine_advance(machine, 1, &input, &result);
    if (accept) {
        expected->state.pc += 2 * (uint32_t)r->count;
        expected->state.sr = r->sr_after;
        ++expected->state.total_steps;
        ++expected->state.retired_instructions;
        ++expected->state.virtual_ticks;
        for (i = 0; i < sizeof(palette_writes) / sizeof(palette_writes[0]); ++i) {
            if (palette_writes[i].address != r->address) continue;
            expected->devices.palette[((r->address - UINT32_C(0xf00400)) & 0x1ff) / 2] =
                palette_writes[i].word[0];
            expected->devices.palette[((r->address + 2 - UINT32_C(0xf00400)) & 0x1ff) / 2] =
                palette_writes[i].word[1];
        }
        ok = status == JW_OK && result.actual_steps == 1 && same_machine(expected, machine);
    } else {
        expected->state.fault = JW_FAULT_ADDRESS;
        expected->state.fault_pc = expected->state.pc;
        expected->state.fault_address = r->address;
        expected->state.fault_opcode = r->words[r->setup ? 3 : 0];
        expected->state.fault_opcode_valid = 1;
        ok = status == JW_GUEST_FAULT && result.actual_steps == 0 && same_machine(expected, machine);
    }
done:
    if (!ok)
        fprintf(stderr, "profile %u: %s was not %s (fault %d at $%06X, pc $%06X, sr $%04X)\n",
                (unsigned)profile, r->name, accept ? "accepted" : "refused",
                machine ? (int)machine->state.fault : -1,
                machine ? (unsigned)machine->state.fault_address : 0u,
                machine ? (unsigned)machine->state.pc : 0u,
                machine ? (unsigned)machine->state.sr : 0u);
    jw_machine_destroy(machine);
    free(expected);
    return ok;
}

/* The measured stop 4 reached the palette through the shared move_step path,
 * not the MOVE.L #imm,abs.l special case. The setup writes a long to RAM and
 * loads A0 with its address and A1 with the palette base; the measured
 * MOVE.L (A0)+,(A1)+ then post-increments both registers by four. `high` and
 * `low` are the two palette words the write must leave, so a wrong expectation
 * (the negative control) fails. */
static int check_move_step_palette(uint32_t profile, uint16_t high, uint16_t low)
{
    static const uint16_t program[] = {
        0x23fc, 0x1234, 0x5678, 0x0000, 0x1800, /* move.l #$12345678,$1800 */
        0x41f9, 0x0000, 0x1800,                 /* lea $1800,A0 */
        0x43f9, 0x00f0, 0x0400,                 /* lea $F00400,A1 */
        0x22d8,                                 /* move.l (A0)+,(A1)+ */
    };
    uint8_t image[32 + sizeof(program)] = {'J', 'G', 'D', '1', 0, 1, 0, 32};
    jw_config config = {JW_API_VERSION, profile};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL, *expected = NULL;
    size_t i;
    int ok = 0;
    put_be32(image + 8, profile);
    put_be32(image + 12, ORIGIN);
    put_be32(image + 16, ORIGIN);
    put_be32(image + 20, UINT32_C(0x200000));
    put_be32(image + 24, (uint32_t)sizeof(program));
    for (i = 0; i < sizeof(program) / sizeof(program[0]); ++i) {
        image[32 + 2 * i] = (uint8_t)(program[i] >> 8);
        image[33 + 2 * i] = (uint8_t)program[i];
    }
    if (jw_machine_create(&config, &machine) != JW_OK ||
        jw_machine_load(machine, image, 32 + sizeof(program)) != JW_OK ||
        jw_machine_advance(machine, 3, &input, &result) != JW_OK ||
        result.actual_steps != 3)
        goto done;
    expected = malloc(sizeof(*expected));
    if (!expected) goto done;
    memcpy(expected, machine, sizeof(*expected));
    expected->state.pc = ORIGIN + (uint32_t)sizeof(program);
    expected->state.sr = 0x2700;
    expected->state.a[0] = UINT32_C(0x1804);
    expected->state.a[1] = UINT32_C(0xf00404);
    expected->devices.palette[0] = high;
    expected->devices.palette[1] = low;
    ++expected->state.total_steps;
    ++expected->state.retired_instructions;
    ++expected->state.virtual_ticks;
    ok = jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
         result.actual_steps == 1 && same_machine(expected, machine);
    if (!ok)
        fprintf(stderr, "profile %u: move.l (A0)+,(A1)+ was not accepted (fault %d at $%06X, pc $%06X, sr $%04X)\n",
                (unsigned)profile, machine ? (int)machine->state.fault : -1,
                machine ? (unsigned)machine->state.fault_address : 0u,
                machine ? (unsigned)machine->state.pc : 0u,
                machine ? (unsigned)machine->state.sr : 0u);
done:
    jw_machine_destroy(machine);
    free(expected);
    return ok;
}

/* The measured GPU local-RAM stop: the 68000 copies a long from main RAM into
 * the GPU local RAM through the shared move_step path. The setup writes a long
 * to RAM and loads A0 with its address and A1 with the GPU local-RAM base; the
 * measured MOVE.L (A0)+,(A1)+ then post-increments both registers by four and
 * stores the whole long, so the 16-bit view reads `high` at offset 0 and `low`
 * at offset 2. `high` and `low` are the two words the write must leave, so a
 * wrong expectation (the negative control) fails. */
static int check_move_step_gpu_ram(uint32_t profile, uint16_t high, uint16_t low)
{
    static const uint16_t program[] = {
        0x23fc, 0x1234, 0x5678, 0x0000, 0x1800, /* move.l #$12345678,$1800 */
        0x41f9, 0x0000, 0x1800,                 /* lea $1800,A0 */
        0x43f9, 0x00f0, 0x3000,                 /* lea $F03000,A1 */
        0x22d8,                                 /* move.l (A0)+,(A1)+ */
    };
    uint8_t image[32 + sizeof(program)] = {'J', 'G', 'D', '1', 0, 1, 0, 32};
    jw_config config = {JW_API_VERSION, profile};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL, *expected = NULL;
    uint32_t view_high = 0, view_low = 0;
    size_t i;
    int ok = 0;
    put_be32(image + 8, profile);
    put_be32(image + 12, ORIGIN);
    put_be32(image + 16, ORIGIN);
    put_be32(image + 20, UINT32_C(0x200000));
    put_be32(image + 24, (uint32_t)sizeof(program));
    for (i = 0; i < sizeof(program) / sizeof(program[0]); ++i) {
        image[32 + 2 * i] = (uint8_t)(program[i] >> 8);
        image[33 + 2 * i] = (uint8_t)program[i];
    }
    if (jw_machine_create(&config, &machine) != JW_OK ||
        jw_machine_load(machine, image, 32 + sizeof(program)) != JW_OK ||
        jw_machine_advance(machine, 3, &input, &result) != JW_OK ||
        result.actual_steps != 3)
        goto done;
    expected = malloc(sizeof(*expected));
    if (!expected) goto done;
    memcpy(expected, machine, sizeof(*expected));
    expected->state.pc = ORIGIN + (uint32_t)sizeof(program);
    expected->state.sr = 0x2700;
    expected->state.a[0] = UINT32_C(0x1804);
    expected->state.a[1] = UINT32_C(0xf03004);
    expected->gpu.ram[0] = ((uint32_t)high << 16) | low;
    ++expected->state.total_steps;
    ++expected->state.retired_instructions;
    ++expected->state.virtual_ticks;
    ok = jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
         result.actual_steps == 1 && same_machine(expected, machine) &&
         jw_devices_read(machine, &machine->state, UINT32_C(0xf03000), 2, &view_high) &&
         jw_devices_read(machine, &machine->state, UINT32_C(0xf03002), 2, &view_low) &&
         view_high == high && view_low == low;
    if (!ok)
        fprintf(stderr, "profile %u: move.l (A0)+,(A1)+ to GPU RAM was not accepted (fault %d at $%06X, pc $%06X, sr $%04X)\n",
                (unsigned)profile, machine ? (int)machine->state.fault : -1,
                machine ? (unsigned)machine->state.fault_address : 0u,
                machine ? (unsigned)machine->state.pc : 0u,
                machine ? (unsigned)machine->state.sr : 0u);
done:
    jw_machine_destroy(machine);
    free(expected);
    return ok;
}

/* The measured GPU local-RAM long read: the 68000 loads A0 with the local-RAM
 * base and executes MOVE.L (A0),D0, which must return the whole aligned long.
 * `expected` is the long the read must return, so a wrong expectation (the
 * negative control) fails. */
static int check_gpu_ram_read(uint32_t profile, uint32_t expected)
{
    static const uint16_t program[] = {
        0x41f9, 0x00f0, 0x3000, /* lea $F03000,A0 */
        0x2010,                 /* move.l (A0),D0 */
    };
    uint8_t image[32 + sizeof(program)] = {'J', 'G', 'D', '1', 0, 1, 0, 32};
    jw_config config = {JW_API_VERSION, profile};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL, *want = NULL;
    size_t i;
    int ok = 0;
    put_be32(image + 8, profile);
    put_be32(image + 12, ORIGIN);
    put_be32(image + 16, ORIGIN);
    put_be32(image + 20, UINT32_C(0x200000));
    put_be32(image + 24, (uint32_t)sizeof(program));
    for (i = 0; i < sizeof(program) / sizeof(program[0]); ++i) {
        image[32 + 2 * i] = (uint8_t)(program[i] >> 8);
        image[33 + 2 * i] = (uint8_t)program[i];
    }
    if (jw_machine_create(&config, &machine) != JW_OK ||
        jw_machine_load(machine, image, 32 + sizeof(program)) != JW_OK ||
        jw_machine_advance(machine, 1, &input, &result) != JW_OK ||
        result.actual_steps != 1)
        goto done;
    machine->gpu.ram[0] = UINT32_C(0x12345678);
    want = malloc(sizeof(*want));
    if (!want) goto done;
    memcpy(want, machine, sizeof(*want));
    want->state.pc = ORIGIN + (uint32_t)sizeof(program);
    want->state.sr = 0x2700;
    want->state.d[0] = expected;
    ++want->state.total_steps;
    ++want->state.retired_instructions;
    ++want->state.virtual_ticks;
    ok = jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
         result.actual_steps == 1 && same_machine(want, machine);
    if (!ok)
        fprintf(stderr, "profile %u: move.l (A0),D0 from GPU RAM was not accepted (fault %d at $%06X, pc $%06X, sr $%04X)\n",
                (unsigned)profile, machine ? (int)machine->state.fault : -1,
                machine ? (unsigned)machine->state.fault_address : 0u,
                machine ? (unsigned)machine->state.pc : 0u,
                machine ? (unsigned)machine->state.sr : 0u);
done:
    jw_machine_destroy(machine);
    free(want);
    return ok;
}

int main(int argc, char **argv)
{
    uint32_t profile;
    size_t i;
    int failed = 0;
    if (argc == 2 && !strcmp(argv[1], "--wrong-gpu-ram-long")) {
        /* The measured GPU local-RAM long write against a wrong expectation: an
         * implementation that stores only the high word, only the low word, or
         * the two words reversed must not hold. The correct expectation must
         * hold on profile 5 first, and every wrong one must fail. */
        if (!check_move_step_gpu_ram(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0x1234, 0x5678)) return 2;
        if (check_move_step_gpu_ram(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0, 0x5678)) return 0;
        if (check_move_step_gpu_ram(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0x1234, 0)) return 0;
        if (check_move_step_gpu_ram(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0x5678, 0x1234)) return 0;
        fprintf(stderr, "wrong_expectation: gpu-ram-long\n");
        return 1;
    }
    if (argc == 2 && !strcmp(argv[1], "--wrong-gpu-ram-read")) {
        /* The measured GPU local-RAM long read against a wrong expectation: an
         * implementation that returns only the high word, only the low word, or
         * the two words reversed must not hold. The correct expectation must
         * hold on profile 5 first, and every wrong one must fail. */
        if (!check_gpu_ram_read(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, UINT32_C(0x12345678))) return 2;
        if (check_gpu_ram_read(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, UINT32_C(0x12340000))) return 0;
        if (check_gpu_ram_read(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, UINT32_C(0x00005678))) return 0;
        if (check_gpu_ram_read(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, UINT32_C(0x56781234))) return 0;
        fprintf(stderr, "wrong_expectation: gpu-ram-read\n");
        return 1;
    }
    if (argc == 2 && !strcmp(argv[1], "--wrong-palette-long")) {
        /* The accepted long palette write against a wrong expectation: an
         * implementation that stores only the low word loses the high word at
         * the first entry. The correct expectation must hold on profiles 2 and
         * 3 first, and the wrong one must not. */
        const row *found = &accepted_palette[0];
        if (!check(found, 2, 1) || !check(found, 3, 1)) return 2;
        if (!check_move_step_palette(2, 0x1234, 0x5678) ||
            !check_move_step_palette(3, 0x1234, 0x5678)) return 2;
        palette_writes[0].word[0] = 0;
        if (check(found, 2, 1) || check(found, 3, 1)) return 0;
        if (check_move_step_palette(2, 0, 0x5678) ||
            check_move_step_palette(3, 0, 0x5678)) return 0;
        fprintf(stderr, "wrong_expectation: palette-long\n");
        return 1;
    }
    for (profile = 2; profile <= 4; ++profile) {
        for (i = 0; i < sizeof(accepted) / sizeof(accepted[0]); ++i)
            failed |= !check(&accepted[i], profile, 1);
        for (i = 0; i < sizeof(accepted_palette) / sizeof(accepted_palette[0]); ++i)
            failed |= !check(&accepted_palette[i], profile, 1);
        failed |= !check_move_step_palette(profile, 0x1234, 0x5678);
        for (i = 0; i < sizeof(refused) / sizeof(refused[0]); ++i)
            failed |= !check(&refused[i], profile, 0);
    }
    /* The GPU local-RAM view exists only on profile 5, so the measured long
     * write and its refusals run there. */
    failed |= !check_move_step_gpu_ram(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0x1234, 0x5678);
    failed |= !check_gpu_ram_read(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, UINT32_C(0x12345678));
    for (i = 0; i < sizeof(refused_gpu_ram) / sizeof(refused_gpu_ram[0]); ++i)
        failed |= !check(&refused_gpu_ram[i], JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0);
    for (i = 0; i < sizeof(accepted) / sizeof(accepted[0]); ++i)
        failed |= !check(&accepted[i], 1, 0);
    /* Profile 1's diagnostic decoder accepts the immediate long form but not
     * LEA or postincrement, so the measured move_step path runs only on
     * profiles 2 to 4. The palette itself is present on every profile, so the
     * immediate long rows pin its acceptance on profile 1 too. */
    for (i = 0; i < sizeof(accepted_palette) / sizeof(accepted_palette[0]); ++i)
        failed |= !check(&accepted_palette[i], 1, 1);
    return failed;
}
