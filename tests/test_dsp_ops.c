/* DSP instruction vectors. Every instruction word is a literal number: opcode
 * times 0x400, plus the reg1 field times 32, plus the reg2 field (TRM rev. 8
 * p.100). Expected values come from the Atari Jaguar Technical Reference Manual
 * rev. 8 ("TRM") and, where TRM is silent or differs, from the amended Software
 * Reference V10 ("V10", printed page numbers). Where neither settles a case the
 * value is the emulator's own policy and its row cites no page. */

#include "dsp_vectors.h"
#include <stdlib.h>

/* ---- accounting: the opcodes that some check has executed ---- */

static unsigned char executed[64];

static void account(uint16_t word)
{
    executed[word >> 10] = 1;
}

/* Every instruction of a program that ran; MOVEI carries two data words. */
static void account_program(const uint16_t *words, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        account(words[i]);
        if (words[i] >> 10 == 38) i += 2;
    }
}

/* One instruction at the start of local RAM with R1 = s and R2 = d. A two
 * operand word names R1 as reg1 and R2 as reg2; a single operand word names R2
 * and a quick word carries its field in reg1. R2 and the flags are checked and
 * R1 must be untouched. */
typedef struct row {
    uint16_t word;
    uint32_t s, d, flags_in, result, flags;
} row;

static int row_holds(const row *r)
{
    jw_machine *machine = vector_machine();
    int held;
    if (!machine) return 0;
    machine->dsp.r[1] = r->s;
    machine->dsp.r[2] = r->d;
    machine->dsp.flags = r->flags_in;
    poke(machine, RAM, r->word);
    held = reaches_spin(machine, 1, RAM + 2) && machine->dsp.r[2] == r->result &&
        machine->dsp.r[1] == r->s && machine->dsp.flags == r->flags;
    if (held) account(r->word);
    jw_machine_destroy(machine);
    return held;
}

static int rows_hold(const char *table, const row *rows, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        if (!row_holds(&rows[i])) {
            fprintf(stderr, "%s:%d: %s row %zu, word %04x\n", __FILE__, __LINE__, table, i,
                    (unsigned)rows[i].word);
            return 0;
        }
    }
    return 1;
}

/* ---- core: instructions the harness itself relies on ---- */

static const row core_rows[] = {
    /* ADD R1,R2 (TRM p.100). */
    {0x0022, 1, 0xffffffffu, 0, 0, Z | C},
    {0x0022, 1, 0x7fffffffu, ALL_FLAGS, 0x80000000u, N},
    /* ADDQ #1,R2 and SUBQ #1,R2 (TRM pp.101, 108). */
    {0x0822, 0, 1, ALL_FLAGS, 2, 0},
    {0x1822, 0, 0, 0, 0xffffffffu, C | N},
    /* MOVEQ #31,R2 keeps the flags (TRM p.104). */
    {0x8fe2, 0, 0, ALL_FLAGS, 31, ALL_FLAGS},
};

/* LOAD (R1),R2 then STORE R2,(R3) in local RAM (TRM pp.103, 107). */
static int core_transfer(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = RAM + 0x800;
    machine->dsp.r[3] = RAM + 0x804;
    machine->dsp.ram[0x800 / 4] = 0x89abcdefu;
    poke(machine, RAM, 0xa422);
    poke(machine, RAM + 2, 0xbc62);
    CHECK(reaches_spin(machine, 2, RAM + 4));
    CHECK(machine->dsp.r[2] == 0x89abcdefu && machine->dsp.ram[0x804 / 4] == 0x89abcdefu);
    jw_machine_destroy(machine);
    return 0;
}

static int core(void)
{
    if (!rows_hold("core", core_rows, COUNT(core_rows))) return 1;
    return core_transfer();
}

/* ---- alu: register-only instructions ---- */

static const row alu_rows[] = {
    /* ADDC R1,R2 (TRM p.100): the sum of both registers and the carry. */
    {0x0422, 1, 1, C, 3, 0},
    {0x0422, 1, 1, 0, 2, 0},
    {0x0422, 0, 0xffffffffu, C, 0, Z | C},
    {0x0422, 0xffffffffu, 0, C, 0, Z | C},
    {0x0422, 0xffffffffu, 0xffffffffu, C, 0xffffffffu, C | N},
    {0x0422, 0, 0x7fffffffu, C, 0x80000000u, N},
    {0x0422, 1, 0xffffffffu, 0, 0, Z | C},

    /* SUB R1,R2 is R2 - R1; C is the borrow and the carry in is not used
     * (TRM p.107). */
    {0x1022, 3, 5, C, 2, 0},
    {0x1022, 5, 3, 0, 0xfffffffeu, C | N},
    {0x1022, 7, 7, 0, 0, Z},
    {0x1022, 1, 0x80000000u, ALL_FLAGS, 0x7fffffffu, 0},
    /* SUBC (TRM p.108): borrow when R2 is less than R1 + C, computed wider
     * than 32 bits. */
    {0x1422, 3, 5, C, 1, 0},
    {0x1422, 3, 3, C, 0xffffffffu, C | N},
    {0x1422, 3, 3, 0, 0, Z},
    {0x1422, 3, 4, C, 0, Z},
    {0x1422, 0xffffffffu, 0, C, 0, Z | C},
    {0x1422, 0xffffffffu, 0xffffffffu, C, 0xffffffffu, C | N},

    /* ADDQT and SUBQT leave the flags alone (TRM pp.101, 108). */
    {0x0c22, 0, 0xffffffffu, 0, 0, 0},
    {0x0c22, 0, 0xffffffffu, ALL_FLAGS, 0, ALL_FLAGS},
    {0x0fe2, 0, 1, 0, 32, 0},
    {0x1c22, 0, 0, 0, 0xffffffffu, 0},
    {0x1c22, 0, 1, ALL_FLAGS, 0, ALL_FLAGS},
    {0x1fe2, 0, 31, ALL_FLAGS, 0, ALL_FLAGS},
    /* A field of 0 means 32: emulator policy. */
    {0x0c02, 0, 1, 0, 33, 0},
    {0x1c02, 0, 33, ALL_FLAGS, 1, ALL_FLAGS},

    /* NEG R2 is 0 - R2 with C as the borrow; 80000000 cannot be negated
     * (TRM p.105). */
    {0x2002, 0, 5, 0, 0xfffffffbu, C | N},
    {0x2002, 0, 0xfffffffbu, 0, 5, C},
    {0x2002, 0, 0, ALL_FLAGS, 0, Z},
    {0x2002, 0, 0x80000000u, 0, 0x80000000u, C | N},

    /* AND, OR, XOR: Z and N from TRM pp.101, 107, 108. TRM leaves C undefined;
     * C = bit 31 of both operands set, V10 pp.91, 98, 104, unchecked on
     * hardware. */
    {0x2422, 0xff00ff00u, 0xf0f0f0f0u, 0, 0xf000f000u, C | N},
    {0x2422, 0x0f000000u, 0xf0000000u, ALL_FLAGS, 0, Z},
    {0x2422, 0x00000001u, 0x80000001u, ALL_FLAGS, 1, 0},
    {0x2422, 0x80000000u, 0x80000000u, 0, 0x80000000u, C | N},
    /* OR: V10 p.98 for C, unchecked on hardware. */
    {0x2822, 0x80000000u, 0x80000000u, 0, 0x80000000u, C | N},
    {0x2822, 1, 0x80000000u, ALL_FLAGS, 0x80000001u, N},
    {0x2822, 0x80000000u, 1, ALL_FLAGS, 0x80000001u, N},
    {0x2822, 0, 0, ALL_FLAGS, 0, Z},
    /* XOR: V10 p.104 for C, unchecked on hardware. */
    {0x2c22, 0x80000000u, 0x80000000u, 0, 0, Z | C},
    {0x2c22, 1, 0x80000000u, ALL_FLAGS, 0x80000001u, N},
    {0x2c22, 0x80000000u, 0xc0000000u, 0, 0x40000000u, C},

    /* NOT R2: C set unless the operand was 0, V10 p.98, unchecked on
     * hardware. */
    {0x3002, 0, 0, ALL_FLAGS, 0xffffffffu, N},
    {0x3002, 0, 0xffffffffu, 0, 0, Z | C},
    {0x3002, 0, 0x7fffffffu, 0, 0x80000000u, C | N},

    /* BTST #n,R2 keeps R2; Z when the bit is clear (TRM p.101). N and C are
     * printed in V10 p.92 as (1<<n) & dst.31, unchecked on hardware; the
     * emulator reads that as bit 31 of the mask and of R2. */
    {0x3402, 0, 0, C | N, 0, Z},
    {0x3402, 0, 1, ALL_FLAGS, 1, 0},
    {0x37e2, 0, 0x80000000u, 0, 0x80000000u, C | N},
    {0x37e2, 0, 0x7fffffffu, C | N, 0x7fffffffu, Z},
    {0x34a2, 0, 0x80000000u, C | N, 0x80000000u, Z},
    {0x34a2, 0, 0x80000020u, ALL_FLAGS, 0x80000020u, 0},

    /* BSET #n,R2: Z and N of the result (TRM p.101). C by the same reading of
     * V10 pp.91-92, unchecked on hardware: only for n = 31 with R2 bit 31
     * set. */
    {0x38a2, 0, 0x80000000u, C, 0x80000020u, N},
    {0x3be2, 0, 0x80000000u, 0, 0x80000000u, C | N},
    {0x3be2, 0, 0, C, 0x80000000u, N},
    {0x3802, 0, 0, ALL_FLAGS, 1, 0},
    /* BCLR #n,R2: C = bit 31 of R2 for every n, V10 p.91, unchecked on
     * hardware. */
    {0x3ca2, 0, 0x80000000u, 0, 0x80000000u, C | N},
    {0x3ca2, 0, 0x80000020u, 0, 0x80000000u, C | N},
    {0x3fe2, 0, 0x80000000u, 0, 0, Z | C},
    {0x3fe2, 0, 0x7fffffffu, C, 0x7fffffffu, 0},
    {0x3fe2, 0, 0xffffffffu, 0, 0x7fffffffu, C},
    {0x3c02, 0, 1, ALL_FLAGS, 0, Z},

    /* ABS R2 (TRM pp.44, 100). */
    {0x5802, 0, 5, ALL_FLAGS, 5, 0},
    {0x5802, 0, 0, ALL_FLAGS, 0, Z},
    {0x5802, 0, 0xfffffffbu, Z | N, 5, C},
    {0x5802, 0, 0x80000001u, N, 0x7fffffffu, C},
    {0x5802, 0, 0x80000000u, 0, 0x80000000u, C | N},

    /* CMP R1,R2: the flags of R2 - R1 and R2 unchanged (TRM p.102). */
    {0x7822, 5, 5, C | N, 5, Z},
    {0x7822, 5, 3, 0, 3, C | N},
    {0x7822, 3, 5, ALL_FLAGS, 5, 0},
    {0x7822, 1, 0x80000000u, ALL_FLAGS, 0x80000000u, 0},
    {0x7822, 0xffffffffu, 0, 0, 0, C},
    /* CMPQ #n,R2: the field is signed, -16 to 15 (TRM p.102). */
    {0x7de2, 0, 15, 0, 15, Z},
    {0x7de2, 0, 0, 0, 0, C | N},
    {0x7e02, 0, 0xfffffff0u, 0, 0xfffffff0u, Z},
    {0x7e02, 0, 0, 0, 0, C},
    {0x7fe2, 0, 0xffffffffu, 0, 0xffffffffu, Z},
    {0x7fe2, 0, 0, 0, 0, C},
    {0x7c02, 0, 5, ALL_FLAGS, 5, 0},

    /* SH R1,R2 (TRM p.106): a positive count shifts right and a negative one
     * left; C is bit 0 of the old value going right and bit 31 going left. */
    {0x5c22, 1, 0x80000001u, 0, 0x40000000u, C},
    {0x5c22, 4, 0xf0000000u, ALL_FLAGS, 0x0f000000u, 0},
    {0x5c22, 31, 0x80000000u, ALL_FLAGS, 1, 0},
    {0x5c22, 0xffffffffu, 0x80000001u, 0, 2, C},
    {0x5c22, 0xfffffffcu, 0x0f000000u, C, 0xf0000000u, N},
    {0x5c22, 0xffffffe1u, 1, C, 0x80000000u, N},
    /* 32 and beyond in either direction gives zero, V10 p.100 and TRM p.106. */
    {0x5c22, 32, 0xffffffffu, 0, 0, Z | C},
    {0x5c22, 32, 0xfffffffeu, C, 0, Z},
    {0x5c22, 33, 1, 0, 0, Z | C},
    {0x5c22, 0xffffffe0u, 0x80000001u, 0, 0, Z | C},
    {0x5c22, 0xffffffe0u, 0x7fffffffu, C, 0, Z},
    {0x5c22, 0xffffffdfu, 0xffffffffu, 0, 0, Z | C},
    {0x5c22, 0x80000000u, 0x80000001u, 0, 0, Z | C},
    {0x5c22, 0x80000000u, 0x7fffffffu, C, 0, Z},
    /* A count of 0 counts as a right shift: emulator policy. */
    {0x5c22, 0, 0x80000001u, 0, 0x80000001u, C | N},
    {0x5c22, 0, 2, ALL_FLAGS, 2, 0},

    /* SHA R1,R2: as SH with the sign shifted in going right (TRM p.106). */
    {0x6822, 4, 0x80000000u, C, 0xf8000000u, N},
    {0x6822, 1, 0x80000001u, 0, 0xc0000000u, C | N},
    {0x6822, 1, 0x7fffffffu, 0, 0x3fffffffu, C},
    {0x6822, 31, 0x80000000u, C, 0xffffffffu, N},
    {0x6822, 0xffffffffu, 0x80000001u, 0, 2, C},
    {0x6822, 0xffffffe0u, 0x80000001u, 0, 0, Z | C},
    {0x6822, 0x80000000u, 0xffffffffu, 0, 0, Z | C},
    /* Right by 32 or more gives all sign bits: emulator policy. */
    {0x6822, 32, 0x80000000u, C, 0xffffffffu, N},
    {0x6822, 32, 0x80000001u, 0, 0xffffffffu, C | N},
    {0x6822, 40, 0x7fffffffu, 0, 0, Z | C},
    /* A count of 0 counts as a right shift: emulator policy. */
    {0x6822, 0, 0x80000001u, 0, 0x80000001u, C | N},

    /* SHLQ #n,R2: the field holds 32 - n, so #1 is field 31 and field 0 is a
     * shift by 32; C is bit 31 of the old value (TRM p.107). */
    {0x63e2, 0, 0x80000001u, 0, 2, C},
    {0x6382, 0, 0x0fffffffu, C, 0xfffffff0u, N},
    {0x6022, 0, 3, C, 0x80000000u, N},
    {0x6002, 0, 0x80000001u, 0, 0, Z | C},
    {0x6002, 0, 0x7fffffffu, C, 0, Z},

    /* SHRQ #n,R2: C is bit 0 of the old value (TRM p.107). */
    {0x6422, 0, 3, 0, 1, C},
    {0x6482, 0, 0x80000000u, C, 0x08000000u, 0},
    {0x67e2, 0, 0x80000000u, C, 1, 0},
    /* A field of 0 means 32: emulator policy. */
    {0x6402, 0, 0x80000001u, 0, 0, Z | C},
    {0x6402, 0, 0x80000000u, C, 0, Z},

    /* SHARQ #n,R2: SHRQ with the sign shifted in (TRM p.106). */
    {0x6c22, 0, 0x80000001u, 0, 0xc0000000u, C | N},
    {0x6c82, 0, 0x80000000u, C, 0xf8000000u, N},
    {0x6fe2, 0, 0x80000000u, C, 0xffffffffu, N},
    /* A field of 0 means 32 and leaves all sign bits: emulator policy. */
    {0x6c02, 0, 0x80000000u, C, 0xffffffffu, N},
    {0x6c02, 0, 0x7fffffffu, 0, 0, Z | C},

    /* ROR R1,R2: the count is the low 5 bits of R1; C is bit 31 of the old
     * value (TRM p.106). */
    {0x7022, 1, 0x80000001u, 0, 0xc0000000u, C | N},
    {0x7022, 1, 1, C, 0x80000000u, N},
    {0x7022, 0, 0x80000000u, 0, 0x80000000u, C | N},
    {0x7022, 32, 0x80000000u, 0, 0x80000000u, C | N},
    {0x7022, 36, 0x0000000fu, C, 0xf0000000u, N},
    {0x7022, 0xffffffffu, 1, C, 2, 0},
    {0x7022, 3, 0, ALL_FLAGS, 0, Z},
    /* RORQ #n,R2, n from 1 to 32 (TRM p.106). */
    {0x7422, 0, 1, C, 0x80000000u, N},
    {0x7482, 0, 0x80000005u, 0, 0x58000000u, C},
    {0x77e2, 0, 0x80000000u, 0, 1, C},
    /* A field of 0 means 32, which leaves the value: emulator policy. */
    {0x7402, 0, 0x80000001u, 0, 0x80000001u, C | N},
    {0x7402, 0, 0x7fffffffu, C, 0x7fffffffu, 0},

    /* MIRROR R2 reverses the bits (TRM p.104). Neither manual defines C: the
     * emulator clears it (policy). */
    {0xc002, 0, 0x12345678u, ALL_FLAGS, 0x1e6a2c48u, 0},
    {0xc002, 0, 1, C, 0x80000000u, N},
    {0xc002, 0, 0, C | N, 0, Z},

    /* MOVE R1,R2 and MOVEQ change no flag (TRM p.104). */
    {0x8822, 0x80000000u, 1, ALL_FLAGS, 0x80000000u, ALL_FLAGS},
    {0x8822, 0, 1, 0, 0, 0},
    {0x8c22, 0, 7, ALL_FLAGS, 1, ALL_FLAGS},
    /* MOVE PC,R2 is the address of this instruction (TRM p.104). */
    {0xcc02, 0, 0, ALL_FLAGS, 0xf1b000u, ALL_FLAGS},

    /* MTOI R1,R2 takes mantissa and sign (TRM p.104). Including the implicit
     * mantissa bit and negating for a negative sign is emulator policy. Z and
     * N follow the result; C is set when it is negative, V10 p.97, unchecked
     * on hardware. */
    {0xdc22, 0x3f800000u, 0, ALL_FLAGS, 0x00800000u, 0},
    {0xdc22, 0xbf800000u, 0, 0, 0xff800000u, C | N},
    {0xdc22, 0x3fc00000u, 0, C, 0x00c00000u, 0},
    {0xdc22, 0xc0400000u, 0, 0, 0xff400000u, C | N},

    /* NORMI R1,R2 (TRM p.105). The value, the index of the highest set bit of
     * R1 minus 23, is emulator policy. Z and N follow the result. C is set
     * when R1 is below 0x10, V10 p.98, which marks that doubtful itself;
     * unchecked on hardware. */
    {0xe022, 0x00800000u, 9, ALL_FLAGS, 0, Z},
    {0xe022, 1, 0, 0, 0xffffffe9u, C | N},
    {0xe022, 0x80000000u, 0, ALL_FLAGS, 8, 0},
    {0xe022, 0x01000000u, 0, C, 1, 0},
    {0xe022, 0x0000000fu, 0, 0, 0xffffffecu, C | N},
    {0xe022, 0x00000010u, 0, C, 0xffffffedu, N},
};

/* MOVE PC,R2 past the start of RAM, behind two NOPs. */
static int move_pc_elsewhere(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.pc = RAM + 0x40;
    poke(machine, RAM + 0x40, NOP_WORD);
    poke(machine, RAM + 0x42, NOP_WORD);
    poke(machine, RAM + 0x44, 0xcc02);
    CHECK(reaches_spin(machine, 3, RAM + 0x46));
    CHECK(machine->dsp.r[2] == RAM + 0x44);
    jw_machine_destroy(machine);
    return 0;
}

/* The banks (TRM pp.42-43, 109) are seen only through guest instructions.
 * D_FLAGS bit 14 is REGPAGE. */
static int bank_switch(void)
{
    /* STORE R2,(R1) selects bank 1; MOVEQ #7,R2; MOVEFA R1,R1 takes the
     * D_FLAGS address from bank 0; MOVEQ #0,R3; STORE R3,(R1) selects bank 0;
     * MOVEQ #3,R4; MOVEFA R2,R5 brings the bank 1 value back. */
    static const uint16_t program[] = {0xbc22, 0x8ce2, 0x9421, 0x8c03, 0xbc23, 0x8c64, 0x9445};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = D_FLAGS;
    machine->dsp.r[2] = 0x4000;
    poke_program(machine, RAM, program, COUNT(program));
    CHECK(reaches_spin(machine, COUNT(program), RAM + 2 * COUNT(program)));
    CHECK(machine->dsp.r[1] == D_FLAGS && machine->dsp.r[2] == 0x4000);
    CHECK(machine->dsp.r[3] == 0 && machine->dsp.r[4] == 3 && machine->dsp.r[5] == 7);
    account_program(program, COUNT(program));
    jw_machine_destroy(machine);
    return 0;
}

static int bank_moves(void)
{
    /* MOVETA R1,R3; MOVEQ #0,R1; MOVEFA R3,R4. */
    static const uint16_t program[] = {0x9023, 0x8c01, 0x9464};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = 0x1234;
    machine->dsp.r[3] = 0x5555;
    machine->dsp.flags = ALL_FLAGS;
    poke_program(machine, RAM, program, COUNT(program));
    CHECK(reaches_spin(machine, COUNT(program), RAM + 2 * COUNT(program)));
    CHECK(machine->dsp.r[1] == 0 && machine->dsp.r[3] == 0x5555 && machine->dsp.r[4] == 0x1234);
    CHECK(machine->dsp.flags == ALL_FLAGS);
    account_program(program, COUNT(program));
    jw_machine_destroy(machine);
    return 0;
}

/* IMASK forces bank 0 although REGPAGE is set (TRM p.43), so MOVETA writes
 * bank 1. Reading bit 14 back while IMASK forces bank 0 is emulator policy. */
static int bank_under_mask(void)
{
    /* STORE R2,(R1) with bits 14 and 3, which leaves IMASK set; MOVEQ #5,R3;
     * MOVETA R3,R4; LOAD (R1),R5; STORE R6,(R1) clears IMASK and keeps bit 14,
     * so bank 1 is active; MOVETA R4,R7 copies its R4 to bank 0. */
    static const uint16_t program[] = {0xbc22, 0x8ca3, 0x9064, 0xa425, 0xbc26, 0x9087};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.imask = 1;
    machine->dsp.r[1] = D_FLAGS;
    machine->dsp.r[2] = 0x4008;
    machine->dsp.r[6] = 0x4000;
    /* Bank 1 is all zero, so STORE would not be reached with a wrong bank. */
    poke_program(machine, RAM, program, COUNT(program));
    CHECK(reaches_spin(machine, COUNT(program), RAM + 2 * COUNT(program)));
    CHECK(machine->dsp.r[3] == 5 && machine->dsp.r[4] == 0);
    CHECK(machine->dsp.r[5] == 0x4008 && machine->dsp.r[7] == 5 && machine->dsp.imask == 0);
    jw_machine_destroy(machine);
    return 0;
}

/* A D_FLAGS load returns REGPAGE (TRM p.109). */
static int bank_bit_reads(void)
{
    /* STORE R2,(R1); MOVEFA R1,R1; LOAD (R1),R2; MOVETA R2,R3. */
    static const uint16_t program[] = {0xbc22, 0x9421, 0xa422, 0x9043};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = D_FLAGS;
    machine->dsp.r[2] = 0x4000;
    poke_program(machine, RAM, program, COUNT(program));
    CHECK(reaches_spin(machine, COUNT(program), RAM + 2 * COUNT(program)));
    CHECK(machine->dsp.r[3] == 0x4000);
    jw_machine_destroy(machine);
    return 0;
}

/* The 68000's zero write to D_FLAGS selects bank 0 again. */
static int bank_cleared_by_cpu(void)
{
    /* STORE R2,(R1) selects bank 1, then MOVEQ #5,R2 there. */
    static const uint16_t first[] = {0xbc22, 0x8ca2};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = D_FLAGS;
    machine->dsp.r[2] = 0x4000;
    poke_program(machine, RAM, first, COUNT(first));
    CHECK(reaches_spin(machine, COUNT(first), RAM + 2 * COUNT(first)));
    machine->dsp.go = 0;
    CHECK(cpu_writes_long(machine, D_FLAGS, 0));
    machine->dsp.go = 1;
    machine->dsp.slot = 0;
    machine->dsp.pc = RAM + 0x40;
    poke(machine, RAM + 0x40, 0x8843); /* MOVE R2,R3 */
    CHECK(reaches_spin(machine, 1, RAM + 0x42));
    CHECK(machine->dsp.r[3] == 0x4000);
    jw_machine_destroy(machine);
    return 0;
}

/* Interrupt entry uses R31 of bank 0 (TRM p.42) with REGPAGE set. */
static int bank_at_interrupt(void)
{
    const uint32_t code = RAM + 0x100u, stack = RAM + 0x900u, handler = RAM + 0x10u;
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.pc = code;
    machine->dsp.r[1] = D_FLAGS;
    machine->dsp.r[2] = 0x4020; /* REGPAGE and the serial interrupt enable */
    machine->dsp.r[31] = stack;
    poke(machine, code, 0xbc22); /* STORE R2,(R1) */
    CHECK(reaches_spin(machine, 1, code + 2));
    CHECK(machine->dsp.enable == 1);
    machine->dsp.latch = 1;
    poke_spin(machine, handler);
    CHECK(step(machine, 1) == JW_OK && !machine->state.fault);
    CHECK(machine->dsp.imask == 1 && machine->dsp.target == handler);
    CHECK(machine->dsp.r[31] == stack - 4u);
    CHECK(machine->dsp.ram[(stack - 4u - RAM) / 4u] >= code);
    CHECK(machine->dsp.ram[(stack - 4u - RAM) / 4u] <= code + 4u);
    jw_machine_destroy(machine);
    return 0;
}

/* One instruction with R1 = r1 that must fault and change nothing. */
static int word_faults(uint16_t word, uint32_t r1, uint32_t r2, jw_fault kind, uint32_t address)
{
    static jw_machine expected;
    jw_machine *machine = vector_machine();
    int matched;
    if (!machine) return 0;
    machine->dsp.r[1] = r1;
    machine->dsp.r[2] = r2;
    machine->dsp.flags = Z | N;
    poke(machine, RAM, word);
    expected = *machine;
    matched = faults_as(machine, &expected, kind, RAM, address, word);
    jw_machine_destroy(machine);
    return matched;
}

static int alu_faults(void)
{
    /* NEG, NOT, ABS, MIRROR and MOVE PC with a nonzero reg1 field (TRM p.100
     * asks for zero), NORMI of zero and opcode 62: emulator policy. */
    static const uint16_t words[] = {0x2022, 0x3022, 0x5822, 0xc022, 0xcc22, 0xf800};
    for (unsigned i = 0; i < COUNT(words); ++i) {
        if (!word_faults(words[i], 1, 2, JW_FAULT_UNSUPPORTED_OPCODE, RAM)) {
            fprintf(stderr, "%s:%d: refused word %04x\n", __FILE__, __LINE__, (unsigned)words[i]);
            return 1;
        }
    }
    CHECK(word_faults(0xe022, 0, 2, JW_FAULT_UNSUPPORTED_OPCODE, RAM));
    /* DMAEN, D_FLAGS bit 15, is not modeled: emulator policy. */
    CHECK(word_faults(0xbc22, D_FLAGS, 0x8000, JW_FAULT_ADDRESS, D_FLAGS));
    CHECK(word_faults(0xbc22, D_FLAGS, 0xc000, JW_FAULT_ADDRESS, D_FLAGS));
    return 0;
}

/* MOVE PC in a delay slot, after a taken and an untaken JR +2: emulator
 * policy. The jump has run and its slot stays pending. */
static int move_pc_in_slot(void)
{
    static const uint16_t jumps[2] = {0xd440, 0xd45f}; /* always, never */
    static jw_machine expected;
    for (unsigned i = 0; i < COUNT(jumps); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        poke(machine, RAM, jumps[i]);
        poke(machine, RAM + 2, 0xcc02);
        expected = *machine;
        expected.dsp.pc = RAM + 2;
        expected.dsp.slot = i ? 1u : 2u;
        expected.dsp.target = RAM + 6;
        CHECK(faults_as(machine, &expected, JW_FAULT_UNSUPPORTED_OPCODE, RAM + 2, RAM + 2, 0xcc02));
        jw_machine_destroy(machine);
    }
    return 0;
}

static int alu(void)
{
    if (!rows_hold("alu", alu_rows, COUNT(alu_rows))) return 1;
    return move_pc_elsewhere() || bank_switch() || bank_moves() || bank_under_mask() ||
        bank_bit_reads() || bank_cleared_by_cpu() || bank_at_interrupt() || alu_faults() ||
        move_pc_in_slot();
}

/* ---- memory: every load and store form ----
 *
 * Loads and stores change no flag (TRM pp.103, 107). Test bytes and addresses
 * are the project's own. */

/* The base words: LOADB, LOADW and LOAD (Rs),Rd and STOREB, STOREW and STORE
 * with R1 as the address and R2 as the data (TRM pp.103, 107). */
#define LOADB_1_2 0x9c22u
#define LOADW_1_2 0xa022u
#define LOAD_1_2 0xa422u
#define STOREB_2_AT_1 0xb422u
#define STOREW_2_AT_1 0xb822u
#define STORE_2_AT_1 0xbc22u

/* The long at `address` in main DRAM or local RAM, big-endian. */
static uint32_t long_at(const jw_machine *machine, uint32_t address)
{
    const uint8_t *p;
    if (address >= RAM) return machine->dsp.ram[(address - RAM) / 4];
    p = machine->ram + address;
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void set_long(jw_machine *machine, uint32_t address, uint32_t value)
{
    if (address >= RAM) machine->dsp.ram[(address - RAM) / 4] = value;
    else put_be(machine->ram + address, 4, value);
}

/* Run the one instruction `word` with R1 = address; R2 = data before it. */
static int access_runs(jw_machine *machine, uint16_t word, uint32_t address, uint32_t data)
{
    machine->dsp.r[1] = address;
    machine->dsp.r[2] = data;
    machine->dsp.flags = ALL_FLAGS;
    poke(machine, RAM, word);
    if (!reaches_spin(machine, 1, RAM + 2) || machine->dsp.r[1] != address ||
        machine->dsp.flags != ALL_FLAGS)
        return 0;
    account(word);
    return 1;
}

/* A load sees `before`, the long at `at`, and returns `result` in R2. */
static int loads(uint16_t word, uint32_t address, uint32_t at, uint32_t before, uint32_t result)
{
    jw_machine *machine = vector_machine();
    int matched;
    if (!machine) return 0;
    set_long(machine, at, before);
    matched = access_runs(machine, word, address, 0xffffffffu) &&
        machine->dsp.r[2] == result && long_at(machine, at) == before;
    jw_machine_destroy(machine);
    return matched;
}

/* A store of 11223344 turns the long at `at` from `before` into `after`. */
static int stores(uint16_t word, uint32_t address, uint32_t at, uint32_t before, uint32_t after)
{
    jw_machine *machine = vector_machine();
    int matched;
    if (!machine) return 0;
    set_long(machine, at, before);
    matched = access_runs(machine, word, address, 0x11223344u) &&
        machine->dsp.r[2] == 0x11223344u && long_at(machine, at) == after;
    jw_machine_destroy(machine);
    return matched;
}

/* As access_runs(), with the instruction and its spin at `pc` instead of the
 * start of local RAM, so a fixture long at the first local-RAM long survives. */
static int access_runs_at(jw_machine *machine, uint16_t word, uint32_t address, uint32_t data,
                          uint32_t pc)
{
    machine->dsp.r[1] = address;
    machine->dsp.r[2] = data;
    machine->dsp.flags = ALL_FLAGS;
    machine->dsp.pc = pc;
    poke(machine, pc, word);
    if (!reaches_spin(machine, 1, pc + 2) || machine->dsp.r[1] != address ||
        machine->dsp.flags != ALL_FLAGS)
        return 0;
    account(word);
    return 1;
}

static int loads_at(uint16_t word, uint32_t address, uint32_t at, uint32_t before, uint32_t result,
                    uint32_t pc)
{
    jw_machine *machine = vector_machine();
    int matched;
    if (!machine) return 0;
    set_long(machine, at, before);
    matched = access_runs_at(machine, word, address, 0xffffffffu, pc) &&
        machine->dsp.r[2] == result && long_at(machine, at) == before;
    jw_machine_destroy(machine);
    return matched;
}

static int stores_at(uint16_t word, uint32_t address, uint32_t at, uint32_t before, uint32_t after,
                     uint32_t pc)
{
    jw_machine *machine = vector_machine();
    int matched;
    if (!machine) return 0;
    set_long(machine, at, before);
    matched = access_runs_at(machine, word, address, 0x11223344u, pc) &&
        machine->dsp.r[2] == 0x11223344u && long_at(machine, at) == after;
    jw_machine_destroy(machine);
    return matched;
}

typedef struct access {
    uint16_t word;
    uint32_t address, at, before, after; /* `after` is R2 for a load */
} access;

static const access load_rows[] = {
    /* Main DRAM: byte and word loads are zero-extended (TRM p.103). */
    {LOADB_1_2, 0x3000, 0x3000, 0x89abcdefu, 0x89},
    {LOADB_1_2, 0x3003, 0x3000, 0x89abcdefu, 0xef},
    {LOADW_1_2, 0x3002, 0x3000, 0x89abcdefu, 0xcdef},
    {LOAD_1_2, 0x3000, 0x3000, 0x89abcdefu, 0x89abcdefu},
    {LOADB_1_2, 0x1fffff, 0x1ffffc, 0x89abcdefu, 0xef},
    {LOADW_1_2, 0x1ffffe, 0x1ffffc, 0x89abcdefu, 0xcdef},
    {LOAD_1_2, 0x1ffffc, 0x1ffffc, 0x89abcdefu, 0x89abcdefu},
    /* Local RAM is read 32 bits wide at every width (TRM p.103). */
    {LOADB_1_2, 0xf1b800, 0xf1b800, 0x89abcdefu, 0x89abcdefu},
    {LOADW_1_2, 0xf1b800, 0xf1b800, 0x89abcdefu, 0x89abcdefu},
    {LOAD_1_2, 0xf1cffc, 0xf1cffc, 0x89abcdefu, 0x89abcdefu},
    {LOADB_1_2, 0xf1cffc, 0xf1cffc, 0x01234567u, 0x01234567u},
};

static const access store_rows[] = {
    /* Main DRAM, big-endian (TRM p.107). */
    {STOREB_2_AT_1, 0x3000, 0x3000, 0x89abcdefu, 0x44abcdefu},
    {STOREB_2_AT_1, 0x3001, 0x3000, 0x89abcdefu, 0x8944cdefu},
    {STOREW_2_AT_1, 0x3002, 0x3000, 0x89abcdefu, 0x89ab3344u},
    {STORE_2_AT_1, 0x3000, 0x3000, 0x89abcdefu, 0x11223344u},
    {STOREB_2_AT_1, 0x1fffff, 0x1ffffc, 0x89abcdefu, 0x89abcd44u},
    {STOREW_2_AT_1, 0x1ffffe, 0x1ffffc, 0x89abcdefu, 0x89ab3344u},
    {STORE_2_AT_1, 0x1ffffc, 0x1ffffc, 0x89abcdefu, 0x11223344u},
    /* Local RAM is written 32 bits wide at every width (TRM p.107). */
    {STOREB_2_AT_1, 0xf1b800, 0xf1b800, 0x89abcdefu, 0x11223344u},
    {STOREW_2_AT_1, 0xf1b800, 0xf1b800, 0x89abcdefu, 0x11223344u},
    {STORE_2_AT_1, 0xf1cffc, 0xf1cffc, 0x89abcdefu, 0x11223344u},
};

static int plain_accesses(void)
{
    for (unsigned i = 0; i < COUNT(load_rows); ++i) {
        const access *a = &load_rows[i];
        if (!loads(a->word, a->address, a->at, a->before, a->after)) {
            fprintf(stderr, "%s:%d: load row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    }
    for (unsigned i = 0; i < COUNT(store_rows); ++i) {
        const access *a = &store_rows[i];
        if (!stores(a->word, a->address, a->at, a->before, a->after)) {
            fprintf(stderr, "%s:%d: store row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    }
    return 0;
}

/* A byte store reaches no byte of the neighboring longs. */
static int store_neighbors(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    CHECK(access_runs(machine, STOREB_2_AT_1, 0x3004, 0x11223344u));
    CHECK(long_at(machine, 0x3000) == 0 && long_at(machine, 0x3004) == 0x44000000u);
    CHECK(long_at(machine, 0x3008) == 0);
    jw_machine_destroy(machine);
    return 0;
}

static void emit_move_long(guest *g, uint32_t value, uint32_t address)
{
    emit(g, 0x23fc); /* MOVE.L #,abs.L */
    emit(g, (uint16_t)(value >> 16)); emit(g, (uint16_t)value);
    emit(g, (uint16_t)(address >> 16)); emit(g, (uint16_t)address);
}

/* Through the public API: the 68000 loads a DSP program and a long, the DSP
 * copies the long within main DRAM and stops, and the host reads the copy.
 *   MOVEI #$3000,R1 / LOAD (R1),R2 / MOVEI #$3100,R3 / STORE R2,(R3)
 *   MOVEI #$F1A114,R4 / MOVEQ #0,R5 / STORE R5,(R4) / NOP */
static int host_sees_copy(void)
{
    static const uint32_t program[] = {
        0x98013000u, 0x0000a422u, 0x98033100u, 0x0000bc62u,
        0x9804a114u, 0x00f18c05u, 0xbc85e400u
    };
    static const uint8_t wanted[4] = {0x89, 0xab, 0xcd, 0xef};
    static guest g;
    uint8_t bytes[4] = {0};
    size_t copied = 0;
    jw_machine *machine = create();
    memset(&g, 0, sizeof(g));
    emit_move_long(&g, 0x89abcdefu, 0x3000);
    for (unsigned i = 0; i < COUNT(program); ++i)
        emit_move_long(&g, program[i], RAM + 4 * i);
    emit_move_long(&g, 0x00050005, 0xf1a10c);
    emit_move_long(&g, RAM, 0xf1a110);
    emit_move_long(&g, 1, 0xf1a114);
    emit(&g, 0x60fe); /* BRA.S itself */
    CHECK(machine && load(machine, &g));
    CHECK(step(machine, 100) == JW_OK);
    CHECK(jw_machine_read_ram(machine, 0x3100, bytes, 4, &copied) == JW_OK && copied == 4);
    CHECK(!memcmp(bytes, wanted, 4));
    jw_machine_destroy(machine);
    return 0;
}

/* One access that must fault with the data address and change nothing. */
static int access_faults(uint16_t word, uint32_t address, uint32_t data)
{
    if (word_faults(word, address, data, JW_FAULT_ADDRESS, address)) return 1;
    fprintf(stderr, "%s:%d: word %04x at %06x did not fault\n", __FILE__, __LINE__,
            (unsigned)word, (unsigned)address);
    return 0;
}

static int memory_faults(void)
{
    static const uint16_t all[] = {
        LOADB_1_2, LOADW_1_2, LOAD_1_2, STOREB_2_AT_1, STOREW_2_AT_1, STORE_2_AT_1
    };
    for (unsigned i = 0; i < COUNT(all); ++i) {
        /* Just past main DRAM; there is no mirror (emulator policy). */
        CHECK(access_faults(all[i], 0x200000, 0x11223344u));
    }
    /* A word on an odd address and a long off a long boundary (TRM pp.103,
     * 107 require the alignment; faulting is emulator policy). */
    CHECK(access_faults(LOADW_1_2, 0x3001, 0));
    CHECK(access_faults(STOREW_2_AT_1, 0x3001, 1));
    CHECK(access_faults(LOAD_1_2, 0x3001, 0));
    CHECK(access_faults(LOAD_1_2, 0x3002, 0));
    CHECK(access_faults(STORE_2_AT_1, 0x3002, 1));
    /* Registers take long accesses only, and only the modeled ones: all
     * emulator policy. */
    CHECK(access_faults(LOADB_1_2, D_FLAGS, 0));
    CHECK(access_faults(LOADW_1_2, D_FLAGS, 0));
    CHECK(access_faults(STOREB_2_AT_1, D_FLAGS, 0));
    CHECK(access_faults(STOREW_2_AT_1, D_FLAGS, 0));
    CHECK(access_faults(STOREB_2_AT_1, 0xf1a114, 0));
    CHECK(access_faults(STOREW_2_AT_1, 0xf1a114, 0));
    CHECK(access_faults(STOREB_2_AT_1, 0xf1a148, 1));
    CHECK(access_faults(STOREW_2_AT_1, 0xf1a148, 1));
    CHECK(access_faults(STORE_2_AT_1, 0xf1a114, 1));
    CHECK(access_faults(LOAD_1_2, 0xf1a10c, 0));
    CHECK(access_faults(LOAD_1_2, 0xf1a110, 0));
    CHECK(access_faults(LOAD_1_2, 0xf1d000, 0)); /* wave table ROM */
    CHECK(access_faults(LOAD_1_2, 0xf00000, 0)); /* TOM */
    CHECK(access_faults(STORE_2_AT_1, 0xf00000, 1));
    CHECK(access_faults(LOADW_1_2, 0xf14000, 0)); /* joystick */
    CHECK(access_faults(LOAD_1_2, 0xf14000, 0));
    /* No cartridge was handed to this machine. */
    CHECK(access_faults(LOADB_1_2, 0x800000, 0));
    CHECK(access_faults(LOAD_1_2, 0x800000, 0));
    return 0;
}

/* A local-RAM access at any width reads or writes the aligned long. The 32-bit
 * internal transfer is TRM pp.103, 107; ignoring the low two address bits is
 * emulator policy. */
static int local_off_boundary(void)
{
    /* LOADB at offsets 1-3, LOADW at offsets 1-2 and LOAD at offset 1 all see
     * the whole long. */
    CHECK(loads(LOADB_1_2, 0xf1b311u, 0xf1b310u, 0x11223344u, 0x11223344u));
    CHECK(loads(LOADB_1_2, 0xf1b312u, 0xf1b310u, 0x11223344u, 0x11223344u));
    CHECK(loads(LOADB_1_2, 0xf1b313u, 0xf1b310u, 0x11223344u, 0x11223344u));
    CHECK(loads(LOADW_1_2, 0xf1b311u, 0xf1b310u, 0x11223344u, 0x11223344u));
    CHECK(loads(LOADW_1_2, 0xf1b312u, 0xf1b310u, 0x11223344u, 0x11223344u));
    CHECK(loads(LOAD_1_2, 0xf1b311u, 0xf1b310u, 0x11223344u, 0x11223344u));
    /* The width suffix does not narrow a store: the full register lands. */
    CHECK(stores(STOREB_2_AT_1, 0xf1b311u, 0xf1b310u, 0x89abcdefu, 0x11223344u));
    CHECK(stores(STOREW_2_AT_1, 0xf1b312u, 0xf1b310u, 0x89abcdefu, 0x11223344u));
    CHECK(stores(STORE_2_AT_1, 0xf1b311u, 0xf1b310u, 0x89abcdefu, 0x11223344u));
    /* The first long is reached from its upper bytes; the instruction and its
     * spin sit clear of it. */
    CHECK(loads_at(LOADB_1_2, 0xf1b001u, 0xf1b000u, 0x01234567u, 0x01234567u, RAM + 0x100u));
    CHECK(loads_at(LOADW_1_2, 0xf1b002u, 0xf1b000u, 0x01234567u, 0x01234567u, RAM + 0x100u));
    CHECK(stores_at(STORE_2_AT_1, 0xf1b001u, 0xf1b000u, 0x89abcdefu, 0x11223344u, RAM + 0x100u));
    /* The last long is reached from its upper bytes; one byte below the base and
     * the first byte past the end still fault. */
    CHECK(loads(LOADB_1_2, 0xf1cfffu, 0xf1cffcu, 0x01234567u, 0x01234567u));
    CHECK(loads(LOAD_1_2, 0xf1cfffu, 0xf1cffcu, 0x01234567u, 0x01234567u));
    CHECK(access_faults(LOADB_1_2, 0xf1d000u, 0));
    CHECK(access_faults(LOADB_1_2, 0xf1afffu, 0));
    return 0;
}

/* The measured faulting load: 0x9e71 = LOADB (R19),R17 with R19 = 0xf1b311
 * and the aligned long 0x00000000. It must load zero, not fault. */
static int faulting_load(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[19] = 0xf1b311u;
    machine->dsp.r[17] = 0xffffffffu;
    machine->dsp.ram[0x310 / 4] = 0x00000000u;
    poke(machine, RAM, 0x9e71u);
    CHECK(reaches_spin(machine, 1, RAM + 2));
    CHECK(machine->dsp.r[17] == 0);
    account(0x9e71u);
    jw_machine_destroy(machine);
    return 0;
}

/* D_FLAGS still takes a long load and store. */
static int flags_accesses(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    CHECK(access_runs(machine, LOAD_1_2, D_FLAGS, 0));
    CHECK(machine->dsp.r[2] == ALL_FLAGS);
    jw_machine_destroy(machine);

    machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = D_FLAGS;
    machine->dsp.r[2] = 5;
    poke(machine, RAM, STORE_2_AT_1);
    CHECK(reaches_spin(machine, 1, RAM + 2));
    CHECK(machine->dsp.flags == 5);
    jw_machine_destroy(machine);
    return 0;
}

/* The cartridge is read-only and ends at 9FFFFF. */
static int cartridge_accesses(void)
{
    static const access rows[] = {
        /* The first four bytes are the branch word and A5 5A. */
        {LOADB_1_2, 0x800000, 0, 0, 0x60},
        {LOADB_1_2, 0x800001, 0, 0, 0xfe},
        {LOADW_1_2, 0x800000, 0, 0, 0x60fe},
        {LOAD_1_2, 0x800000, 0, 0, 0x60fea55au},
        /* The last four are 01 23 45 67. */
        {LOADB_1_2, 0x9fffff, 0, 0, 0x67},
        {LOADW_1_2, 0x9ffffe, 0, 0, 0x4567},
        {LOAD_1_2, 0x9ffffc, 0, 0, 0x01234567u},
    };
    static const uint32_t targets[] = {0x800000, 0x800004, 0x9ffffc};
    static const uint16_t writes[] = {STOREB_2_AT_1, STOREW_2_AT_1, STORE_2_AT_1};
    static jw_machine expected;
    uint8_t *image = calloc(1, JW_HANDOFF_CONTENT_BYTES);
    CHECK(image);
    put_be(handoff_rom(image) + 2, 2, 0xa55a);
    put_be(handoff_rom(image) + JW_HANDOFF_ROM_BYTES - 4, 4, 0x01234567u);

    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = handoff_machine(image);
        CHECK(machine);
        if (!access_runs(machine, rows[i].word, rows[i].address, 0xffffffffu) ||
            machine->dsp.r[2] != rows[i].after) {
            fprintf(stderr, "%s:%d: cartridge row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    for (unsigned w = 0; w < COUNT(writes) + 1; ++w) {
        for (unsigned t = 0; t < COUNT(targets); ++t) {
            /* The last pass reads past the end instead. */
            const int past = w == COUNT(writes);
            const uint16_t word = past ? LOADB_1_2 : writes[w];
            const uint32_t address = past ? 0xa00000u : targets[t];
            jw_machine *machine = handoff_machine(image);
            CHECK(machine);
            machine->dsp.r[1] = address;
            machine->dsp.r[2] = 0x11223344u;
            poke(machine, RAM, word);
            expected = *machine;
            /* Reset keeps the loaded image, so it can be compared after. */
            CHECK(faults_as(machine, &expected, JW_FAULT_ADDRESS, RAM, address, word));
            CHECK(!memcmp(machine->handoff, image, JW_HANDOFF_CONTENT_BYTES));
            jw_machine_destroy(machine);
        }
    }
    free(image);
    return 0;
}

/* The eight indexed forms. LOAD (R14+n) and (R15+n) count long words, a field
 * of 0 being 32 (TRM p.103; the field's 0 is emulator policy); (R14+Rs) and
 * (R15+Rs) add a byte offset (TRM pp.103, 107). Stores name the offset in reg1
 * and the data in reg2. R1 is the register offset and R2 the loaded or stored
 * register. */
static const struct {
    uint16_t word;
    int store;
    uint32_t r1, r14, r15, address;
} indexed_rows[] = {
    {0xac22, 0, 0, 0x3000, 0x5000, 0x3004},          /* LOAD (R14+1),R2 */
    {0xafe2, 0, 0, 0x3000, 0x5000, 0x307c},          /* LOAD (R14+31),R2 */
    {0xac02, 0, 0, 0x3000, 0x5000, 0x3080},          /* LOAD (R14+32),R2 */
    {0xb042, 0, 0, 0x3000, 0x5000, 0x5008},          /* LOAD (R15+2),R2 */
    {0xc422, 1, 0, 0x3000, 0x5000, 0x3004},          /* STORE R2,(R14+1) */
    {0xc402, 1, 0, 0x3000, 0x5000, 0x3080},          /* STORE R2,(R14+32) */
    {0xc842, 1, 0, 0x3000, 0x5000, 0x5008},          /* STORE R2,(R15+2) */
    {0xe822, 0, 8, 0x3000, 0x5000, 0x3008},          /* LOAD (R14+R1),R2 */
    {0xec22, 0, 12, 0x3000, 0x5000, 0x500c},         /* LOAD (R15+R1),R2 */
    {0xf022, 1, 16, 0x3000, 0x5000, 0x3010},         /* STORE R2,(R14+R1) */
    {0xf422, 1, 20, 0x3000, 0x5000, 0x5014},         /* STORE R2,(R15+R1) */
    /* The sum wraps at 32 bits. */
    {0xe822, 0, 0x3008, 0xfffffffcu, 0x5000, 0x3004},
    {0xf422, 1, 0xfffffffcu, 0x3000, 0x5008, 0x5004},
};

static int indexed_accesses(void)
{
    for (unsigned i = 0; i < COUNT(indexed_rows); ++i) {
        const uint32_t address = indexed_rows[i].address;
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = indexed_rows[i].r1;
        machine->dsp.r[2] = 0x11223344u;
        machine->dsp.r[14] = indexed_rows[i].r14;
        machine->dsp.r[15] = indexed_rows[i].r15;
        machine->dsp.flags = ALL_FLAGS;
        set_long(machine, address, 0x89abcdefu);
        poke(machine, RAM, indexed_rows[i].word);
        if (!reaches_spin(machine, 1, RAM + 2) || machine->dsp.flags != ALL_FLAGS ||
            machine->dsp.r[1] != indexed_rows[i].r1 ||
            machine->dsp.r[2] != (indexed_rows[i].store ? 0x11223344u : 0x89abcdefu) ||
            long_at(machine, address) != (indexed_rows[i].store ? 0x11223344u : 0x89abcdefu)) {
            fprintf(stderr, "%s:%d: indexed row %u, word %04x\n", __FILE__, __LINE__, i,
                    (unsigned)indexed_rows[i].word);
            return 1;
        }
        account(indexed_rows[i].word);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* A misaligned indexed sum faults with the sum. R14 and R15 are `base`. */
static int indexed_faults(void)
{
    static const struct {
        uint16_t word;
        uint32_t r1, base, address;
    } rows[] = {
        {0xac22, 0, 0x3002, 0x3006}, {0xb042, 0, 0x3001, 0x3009},
        {0xc422, 0, 0x3002, 0x3006}, {0xc842, 0, 0x3001, 0x3009},
        {0xe822, 2, 0x3000, 0x3002}, {0xec22, 1, 0x3000, 0x3001},
        {0xf022, 2, 0x3000, 0x3002}, {0xf422, 3, 0x3000, 0x3003},
    };
    static jw_machine expected;
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = rows[i].r1;
        machine->dsp.r[2] = 0x11223344u;
        machine->dsp.r[14] = machine->dsp.r[15] = rows[i].base;
        poke(machine, RAM, rows[i].word);
        expected = *machine;
        if (!faults_as(machine, &expected, JW_FAULT_ADDRESS, RAM, rows[i].address, rows[i].word)) {
            fprintf(stderr, "%s:%d: indexed fault row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

/* R14 comes from the active bank (TRM p.42). STORE R2,(R1) selects bank 1;
 * MOVEI #$3000,R14; LOAD (R14+1),R3; MOVETA R3,R4. */
static int indexed_bank(void)
{
    static const uint16_t program[] = {0xbc22, 0x980e, 0x3000, 0x0000, 0xac23, 0x9064};
    jw_machine *machine = vector_machine();
    CHECK(machine);
    machine->dsp.r[1] = D_FLAGS;
    machine->dsp.r[2] = 0x4000;
    machine->dsp.r[14] = 0x4000;
    set_long(machine, 0x3004, 0x89abcdefu);
    set_long(machine, 0x4004, 0x01234567u);
    poke_program(machine, RAM, program, COUNT(program));
    CHECK(reaches_spin(machine, 4, RAM + 2 * COUNT(program)));
    CHECK(machine->dsp.r[4] == 0x89abcdefu);
    account_program(program, COUNT(program));
    jw_machine_destroy(machine);
    return 0;
}

/* A load and a store in the delay slot of JR +2 execute. */
static int slot_accesses(void)
{
    static const uint16_t words[2] = {LOAD_1_2, STORE_2_AT_1};
    for (unsigned i = 0; i < COUNT(words); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = 0x3000;
        machine->dsp.r[2] = 0x11223344u;
        set_long(machine, 0x3000, 0x89abcdefu);
        poke(machine, RAM, 0xd440);
        poke(machine, RAM + 2, words[i]);
        CHECK(reaches_spin(machine, 2, RAM + 6));
        CHECK(machine->dsp.r[2] == (i ? 0x11223344u : 0x89abcdefu));
        CHECK(long_at(machine, 0x3000) == (i ? 0x11223344u : 0x89abcdefu));
        account(0xd440);
        account(words[i]);
        jw_machine_destroy(machine);
    }
    return 0;
}

static int memory(void)
{
    return plain_accesses() || store_neighbors() || flags_accesses() || host_sees_copy() ||
        local_off_boundary() || faulting_load() || memory_faults() || cartridge_accesses() ||
        indexed_accesses() || indexed_faults() || indexed_bank() || slot_accesses();
}

/* ---- math: multiply, accumulate, saturate, divide, modulo and matrix ----
 *
 * Registers outside the register file are set with STORE and read with LOAD.
 * A refused register value or access is an address fault; a refused
 * instruction is an unsupported-opcode fault: emulator policy. */

#define D_MTXC UINT32_C(0xf1a104)
#define D_MTXA UINT32_C(0xf1a108)
#define D_MOD UINT32_C(0xf1a118)
#define D_DIVCTRL UINT32_C(0xf1a11c) /* D_REMAIN when read */
#define D_MACHI UINT32_C(0xf1a120)

#define PROG (RAM + 0x100u)

/* Point the running DSP at `at` with no jump pending. */
static void restart(jw_machine *machine, uint32_t at)
{
    machine->dsp.pc = at;
    machine->dsp.slot = 0;
}

/* Run a straight-line program at `at` to the spin behind it. */
static int runs(jw_machine *machine, uint32_t at, const uint16_t *words, size_t count)
{
    const uint32_t end = at + 2 * (uint32_t)count;
    restart(machine, at);
    poke_program(machine, at, words, count);
    if (!runs_to_spin(machine, (uint32_t)(count / PER_STEP + 1), end)) return 0;
    account_program(words, count);
    return 1;
}

static int runs_one(jw_machine *machine, uint16_t word)
{
    return runs(machine, PROG, &word, 1);
}

/* STORE R21,(R20). */
static int set_register(jw_machine *machine, uint32_t address, uint32_t value)
{
    static const uint16_t store = 0xbe95;
    machine->dsp.r[20] = address;
    machine->dsp.r[21] = value;
    return runs(machine, RAM + 0x600u, &store, 1);
}

/* LOAD (R20),R22. */
static int register_holds(jw_machine *machine, uint32_t address, uint32_t value)
{
    static const uint16_t load_word = 0xa696;
    machine->dsp.r[20] = address;
    machine->dsp.r[22] = ~value;
    return runs(machine, RAM + 0x600u, &load_word, 1) && machine->dsp.r[22] == value;
}

/* The instruction `word` at PROG must fault and change nothing. Destroys the
 * machine. */
static int next_faults(jw_machine *machine, uint16_t word, jw_fault kind, uint32_t address)
{
    static jw_machine expected;
    int matched;
    restart(machine, PROG);
    poke(machine, PROG, word);
    expected = *machine;
    matched = faults_as(machine, &expected, kind, PROG, address, word);
    jw_machine_destroy(machine);
    return matched;
}

/* MULT R1,R2 and IMULT R1,R2. */
static const row multiply_rows[] = {
    /* MULT: unsigned product of the low halves, N from bit 31 (TRM p.105). C is
     * set when the result is not 0, V10 p.97, unchecked on hardware. */
    {0x4022, 3, 5, 0, 15, C},
    {0x4022, 0, 5, ALL_FLAGS, 0, Z},
    {0x4022, 0xffffu, 0xffffu, Z, 0xfffe0001u, C | N},
    {0x4022, 0xabcd0002u, 0x12340003u, Z | N, 6, C},
    {0x4022, 0x8000u, 0x8000u, ALL_FLAGS, 0x40000000u, C},
    {0x4022, 0x8000u, 0x00010000u, ALL_FLAGS, 0, Z},
    /* IMULT: signed product, Z and N of the result (TRM p.102). C is bit 31 of
     * R2 before the instruction, V10 p.93, unchecked on hardware. */
    {0x4422, 3, 5, ALL_FLAGS, 15, 0},
    {0x4422, 0xffffu, 5, C, 0xfffffffbu, N},
    {0x4422, 5, 0xffffu, C, 0xfffffffbu, N},
    {0x4422, 1, 0x80000002u, 0, 2, C},
    {0x4422, 0, 0x80000000u, 0, 0, Z | C},
    {0x4422, 0xffffu, 0xffffffffu, 0, 1, C},
    {0x4422, 0x8000u, 0x8000u, ALL_FLAGS, 0x40000000u, 0},
    {0x4422, 0x8000u, 0x7fffu, ALL_FLAGS, 0xc0008000u, N},
    {0x4422, 2, 0x80008000u, 0, 0xffff0000u, C | N},
};

/* IMULTN R1,R2 then RESMAC R3 (TRM pp.102, 105). IMULTN's C is bit 31 of R2,
 * V10 p.93, unchecked on hardware; RESMAC leaves the flags. D_MACHI holds the
 * accumulator's top 8 bits, sign-extended (TRM p.111). */
static int products(void)
{
    static const struct {
        uint32_t s, d, flags_in, product, high, flags;
    } rows[] = {
        {3, 5, ALL_FLAGS, 15, 0, 0},
        {1, 0x80000002u, 0, 2, 0, C},
        {0, 0x80000000u, 0, 0, 0, Z | C},
        {0xffffu, 5, C, 0xfffffffbu, 0xffffffffu, N},
        {0x8000u, 0xffff8000u, 0, 0x40000000u, 0, C},
    };
    static const uint16_t program[] = {0x4822, 0x4c03};
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = rows[i].s;
        machine->dsp.r[2] = rows[i].d;
        machine->dsp.flags = rows[i].flags_in;
        if (!runs(machine, PROG, program, COUNT(program)) || machine->dsp.r[3] != rows[i].product ||
            machine->dsp.r[1] != rows[i].s || machine->dsp.r[2] != rows[i].d ||
            machine->dsp.flags != rows[i].flags ||
            !register_holds(machine, D_MACHI, rows[i].high)) {
            fprintf(stderr, "%s:%d: product row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

/* IMULTN R1,R2, `count` - 1 times IMACN R1,R2, then RESMAC R3. */
static int accumulates(jw_machine *machine, unsigned count)
{
    static uint16_t program[513];
    program[0] = 0x4822;
    for (unsigned i = 1; i < count; ++i) program[i] = 0x5022;
    program[count] = 0x4c03;
    return runs(machine, PROG, program, count + 1);
}

/* The accumulator is 40 bits wide (TRM p.99); IMACN and RESMAC leave the flags
 * (TRM pp.102, 105). */
static int long_sums(void)
{
    static const struct {
        uint32_t s, d;
        unsigned count;
        uint32_t low, high, flags;
    } rows[] = {
        /* Four times 40000000 is 1_00000000. */
        {0x8000u, 0x8000u, 4, 0, 1, 0},
        /* Three times -3FFF8000 is FF_40018000; N is IMULTN's. */
        {0x8000u, 0x7fffu, 3, 0x40018000u, 0xffffffffu, N},
        /* 512 times 40000000 wraps the 40 bits to 80_00000000. */
        {0x8000u, 0x8000u, 512, 0, 0xffffff80u, 0},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = rows[i].s;
        machine->dsp.r[2] = rows[i].d;
        machine->dsp.flags = ALL_FLAGS;
        if (!accumulates(machine, rows[i].count) || machine->dsp.r[3] != rows[i].low ||
            machine->dsp.acc != rows[i].low || machine->dsp.flags != rows[i].flags ||
            !register_holds(machine, D_MACHI, rows[i].high)) {
            fprintf(stderr, "%s:%d: long sum row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

/* MULT and IMULT leave the accumulator alone: emulator policy. */
static int multiply_keeps_sum(void)
{
    static const uint16_t words[] = {0x4022, 0x4422};
    for (unsigned i = 0; i < COUNT(words); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = 0x8000u;
        machine->dsp.r[2] = 0x8000u;
        CHECK(accumulates(machine, 4));
        machine->dsp.r[1] = 3;
        machine->dsp.r[2] = 5;
        CHECK(runs_one(machine, words[i]) && machine->dsp.r[2] == 15);
        CHECK(machine->dsp.acc == 0 && register_holds(machine, D_MACHI, 1));
        jw_machine_destroy(machine);
    }
    return 0;
}

static const row saturate_rows[] = {
    /* SAT16S R2 clamps signed 32 bits to -32768..32767; Z when the result is
     * zero and N cleared (TRM p.106, V10 pp.99-100). */
    {0x8402, 0, 0, ALL_FLAGS, 0, Z},
    {0x8402, 0, 0x1234, ALL_FLAGS, 0x1234, 0},
    {0x8402, 0, 0x7fffu, ALL_FLAGS, 0x7fffu, 0},
    {0x8402, 0, 0x8000u, ALL_FLAGS, 0x7fffu, 0},
    {0x8402, 0, 0x7fffffffu, ALL_FLAGS, 0x7fffu, 0},
    {0x8402, 0, 0xffff8000u, ALL_FLAGS, 0xffff8000u, 0},
    {0x8402, 0, 0xffff7fffu, ALL_FLAGS, 0xffff8000u, 0},
    {0x8402, 0, 0x80000000u, ALL_FLAGS, 0xffff8000u, 0},
    {0x8402, 0, 0xffffffffu, ALL_FLAGS, 0xffffffffu, 0},
    /* SAT32S R2 with a zero accumulator: Z and N of the result (TRM p.106, V10
     * p.100). The 40-bit value is then R2 with zeros above it, so bit 31 of R2
     * is not a sign. Neither manual defines C: the emulator clears it
     * (policy). */
    {0xa802, 0, 0, ALL_FLAGS, 0, Z},
    {0xa802, 0, 5, ALL_FLAGS, 5, 0},
    {0xa802, 0, 0x7fffffffu, ALL_FLAGS, 0x7fffffffu, 0},
    {0xa802, 0, 0x80000000u, ALL_FLAGS, 0x7fffffffu, 0},
    {0xa802, 0, 0xffffffffu, ALL_FLAGS, 0x7fffffffu, 0},
};

/* SAT32S R7: the accumulator's top 8 bits above R7, clamped to signed 32 bits
 * (TRM p.99). The accumulator stays. C is set by IMULTN before each row and the
 * emulator clears it (policy). */
static int saturate_sum(void)
{
    static const struct {
        uint32_t s, d;
        unsigned count;
        uint32_t low, high, value, result, flags;
    } rows[] = {
        {3, 0x80000005u, 1, 0x0000000fu, 0, 5, 5, 0},
        {0x8000u, 0x80008000u, 4, 0, 1, 0, 0x7fffffffu, 0},
        {0x8000u, 0x80008000u, 4, 0, 1, 0x80000000u, 0x7fffffffu, 0},
        {0x8000u, 0x80007fffu, 3, 0x40018000u, 0xffffffffu, 0x40018000u, 0x80000000u, N},
        {0x8000u, 0x80007fffu, 3, 0x40018000u, 0xffffffffu, 0xfffffff6u, 0xfffffff6u, N},
        {0x8000u, 0x80007fffu, 3, 0x40018000u, 0xffffffffu, 0x80000000u, 0x80000000u, N},
        {0x8000u, 0x80007fffu, 3, 0x40018000u, 0xffffffffu, 0x7fffffffu, 0x80000000u, N},
        {0x8000u, 0x80007fffu, 3, 0x40018000u, 0xffffffffu, 0, 0x80000000u, N},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        machine->dsp.r[1] = rows[i].s;
        machine->dsp.r[2] = rows[i].d;
        CHECK(accumulates(machine, rows[i].count));
        for (unsigned again = 0; again < 2; ++again) {
            machine->dsp.r[7] = rows[i].value;
            if (!runs_one(machine, 0xa807) || machine->dsp.r[7] != rows[i].result ||
                machine->dsp.flags != rows[i].flags || machine->dsp.acc != rows[i].low ||
                !register_holds(machine, D_MACHI, rows[i].high)) {
                fprintf(stderr, "%s:%d: saturate row %u\n", __FILE__, __LINE__, i);
                return 1;
            }
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

/* D_MOD is 0 after reset (emulator policy), so these act as ADDQ and SUBQ. A
 * field of 0 means 32: emulator policy. */
static const row unmasked_rows[] = {
    {0xfc22, 0, 0xffffffffu, 0, 0, Z | C},
    {0xfc22, 0, 0x7fffffffu, ALL_FLAGS, 0x80000000u, N},
    {0xfc02, 0, 1, ALL_FLAGS, 33, 0},
    {0x8022, 0, 0, 0, 0xffffffffu, C | N},
    {0x8022, 0, 1, ALL_FLAGS, 0, Z},
    {0x8002, 0, 33, ALL_FLAGS, 1, 0},
};

/* ADDQMOD and SUBQMOD #n,R2: bits set in D_MOD keep R2's value; Z and N of the
 * result; C is the carry or borrow before the mask (TRM pp.99, 101, 108). */
static int modulo_rows(void)
{
    static const struct {
        uint16_t word;
        uint32_t mask, d, result, flags;
    } rows[] = {
        /* A 16-byte circular buffer at 30000, wrapping both ways. */
        {0xfc82, 0xfffffff0u, 0x3000c, 0x30000, 0},
        {0xfd02, 0xfffffff0u, 0x3000c, 0x30004, 0},
        {0x8082, 0xfffffff0u, 0x30000, 0x3000c, 0},
        {0x8102, 0xfffffff0u, 0x30004, 0x3000c, 0},
        {0xfc22, 0xfffffff0u, 0x0000000fu, 0, Z},
        {0xfc22, 0xfffffff0u, 0xffffffffu, 0xfffffff0u, C | N},
        {0x8022, 0xfffffff0u, 0, 0x0000000fu, C},
        {0xfc22, 0xffffffffu, 0xffffffffu, 0xffffffffu, C | N},
        {0x8022, 0xffffffffu, 0, 0, Z | C},
        {0xfd02, 0xffffffffu, 0x1234, 0x1234, 0},
        {0xfc22, 0, 0xffffffffu, 0, Z | C},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        CHECK(set_register(machine, D_MOD, rows[i].mask));
        machine->dsp.r[2] = rows[i].d;
        machine->dsp.flags = ALL_FLAGS ^ rows[i].flags;
        if (!runs_one(machine, rows[i].word) || machine->dsp.r[2] != rows[i].result ||
            machine->dsp.flags != rows[i].flags) {
            fprintf(stderr, "%s:%d: modulo row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

static int modulo_reset(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    CHECK(set_register(machine, D_MOD, 0xffffffffu));
    CHECK(jw_machine_reset(machine) == JW_OK);
    machine->dsp.data_org = 0x00050005;
    machine->dsp.go = 1;
    machine->dsp.r[2] = 5;
    CHECK(runs_one(machine, 0xfc22) && machine->dsp.r[2] == 6);
    jw_machine_destroy(machine);
    return 0;
}

/* DIV R1,R2 is R2 / R1, unsigned, and changes no flag (TRM pp.42, 102). */
static const row divide_rows[] = {
    {0x5422, 7, 100, ALL_FLAGS, 14, ALL_FLAGS},
    {0x5422, 2, 0xffffffffu, 0, 0x7fffffffu, 0},
    {0x5422, 7, 5, Z, 0, Z},
    {0x5422, 0xffffffffu, 7, C, 0, C},
    {0x5422, 1, 0xffffffffu, N, 0xffffffffu, N},
    {0x5422, 3, 0, ALL_FLAGS, 0, ALL_FLAGS},
    {0x5442, 0, 9, Z, 1, Z},
};

/* D_DIVCTRL bit 0 selects 16.16, the dividend shifted left 16 (TRM pp.42, 61;
 * V10 p.89, unchecked on hardware; TRM p.111 prints bit 1 for the DSP).
 * D_REMAIN is the true remainder, never the remainder less the divisor, in both
 * modes: emulator policy, for every remainder below. */
static int quotients(void)
{
    static const struct {
        uint32_t offset, s, d, quotient, remainder;
    } rows[] = {
        {0, 7, 100, 14, 2},
        {0, 2, 0xffffffffu, 0x7fffffffu, 1},
        {0, 7, 5, 0, 5},
        {0, 0xffffffffu, 7, 0, 7},
        {0, 0x80000001u, 0xffffffffu, 1, 0x7ffffffeu},
        {1, 0x8000u, 0x18000u, 0x30000u, 0},
        {1, 3, 1, 0x5555u, 1},
        {1, 1, 0xffffu, 0xffff0000u, 0},
        {1, 7, 100, 0x000e4924u, 4},
        {1, 0x10000u, 0xffffffffu, 0xffffffffu, 0},
        {1, 0xffffffffu, 0xffffffffu, 0x10000u, 0},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        CHECK(set_register(machine, D_DIVCTRL, rows[i].offset));
        machine->dsp.r[1] = rows[i].s;
        machine->dsp.r[2] = rows[i].d;
        machine->dsp.flags = ALL_FLAGS;
        if (!runs_one(machine, 0x5422) || machine->dsp.r[2] != rows[i].quotient ||
            machine->dsp.r[1] != rows[i].s || machine->dsp.flags != ALL_FLAGS ||
            !register_holds(machine, D_DIVCTRL, rows[i].remainder)) {
            fprintf(stderr, "%s:%d: quotient row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

static int offset_off_again(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    CHECK(set_register(machine, D_DIVCTRL, 1) && set_register(machine, D_DIVCTRL, 0));
    machine->dsp.r[1] = 7;
    machine->dsp.r[2] = 100;
    CHECK(runs_one(machine, 0x5422) && machine->dsp.r[2] == 14);
    jw_machine_destroy(machine);
    return 0;
}

/* A zero divisor faults in both modes, and so does a 16.16 quotient wider than
 * 32 bits: emulator policy. */
static int divide_faults(void)
{
    static const struct {
        uint32_t offset, s, d;
        jw_fault kind;
    } rows[] = {
        {0, 0, 100, JW_FAULT_DIVIDE_BY_ZERO},
        {0, 0, 0, JW_FAULT_DIVIDE_BY_ZERO},
        {1, 0, 1, JW_FAULT_DIVIDE_BY_ZERO},
        {1, 1, 0x10000u, JW_FAULT_UNSUPPORTED_OPCODE},
        {1, 0xffffu, 0xffffffffu, JW_FAULT_UNSUPPORTED_OPCODE},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        CHECK(set_register(machine, D_DIVCTRL, rows[i].offset));
        machine->dsp.r[1] = rows[i].s;
        machine->dsp.r[2] = rows[i].d;
        machine->dsp.flags = Z | N;
        if (!next_faults(machine, 0x5422, rows[i].kind, PROG)) {
            fprintf(stderr, "%s:%d: divide fault row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    }
    return 0;
}

/* Load the registers of the matrix into bank 1 from R4 up: at most 8 of them,
 * by way of bank 0 and MOVETA. Bank 0 R4 and R5 are left holding decoys. */
static int load_matrix_registers(jw_machine *machine, const uint32_t *values, unsigned count)
{
    static const uint16_t moves[8] = {
        0x9024, 0x9045, 0x9066, 0x9087, 0x90a8, 0x90c9, 0x90ea, 0x910b
    };
    for (unsigned i = 0; i < count; ++i) machine->dsp.r[1 + i] = values[i];
    if (!runs(machine, RAM + 0x600u, moves, count)) return 0;
    machine->dsp.r[4] = 0x00090009u;
    machine->dsp.r[5] = 0x00090009u;
    return 1;
}

/* A DSP with D_MTXC = control, D_MTXA = address and the register matrix 2, 3, 4
 * in bank 1 R4 and R5. The long at RAM offset 400 + 4k is 5 + k, so MMULT
 * R4,R3 gives 56 along a row. */
static jw_machine *matrix_machine(uint32_t control, uint32_t address)
{
    static const uint32_t values[2] = {0x00030002u, 0x7fff0004u};
    jw_machine *machine = vector_machine();
    if (!machine || !set_register(machine, D_MTXC, control) ||
        !set_register(machine, D_MTXA, address) || !load_matrix_registers(machine, values, 2))
        return NULL;
    for (unsigned k = 0; k < 3; ++k) machine->dsp.ram[0x400 / 4 + k] = 5 + k;
    return machine;
}

/* MMULT R4,R3 (TRM pp.42, 104, 109). Element k of the register matrix is in
 * bank 1 register reg1 + k/2, even k in the low half; element k in RAM is the
 * signed low half of the long at base + 4k, or 4k times the width down a column.
 * C is the carry of the last 32-bit addition. Packing, RAM layout and that
 * reading of C are all emulator policy: neither manual states them. */
static const struct {
    uint32_t control, address, regs[8], longs[15], result, high, flags;
} matrix_rows[] = {
    /* 2*5 + 3*6 + 4*7, with the unused upper half of R5 ignored. */
    {0x03, 0x400, {0x00030002u, 0x7fff0004u}, {5, 6, 7}, 0x38, 0, 0},
    /* The same down a column, the address given in full. */
    {0x13, 0xf1b400u, {0x00030002u, 0x7fff0004u}, {5, 6, 7}, 0x38, 0, 0},
    /* -2*5 + 3*6 - 4*7 = -20; the upper halves of the longs are ignored. */
    {0x03, 0x400, {0x0003fffeu, 0x1234fffcu}, {0xabcd0005u, 0xffff0006u, 0x12340007u},
     0xffffffecu, 0xffffffffu, N},
    /* -1 - 1 + 3, negative RAM elements; the last addition carries. */
    {0x03, 0x400, {0x00010001u, 1}, {0x1234ffffu, 0x0000ffffu, 3}, 1, 0, C},
    {0x03, 0x400, {0x00010001u, 1}, {1, 1, 0xfffeu}, 0, 0, Z | C},
    /* Three and four times 40000000: the 40-bit sum stays in the accumulator. */
    {0x03, 0x400, {0x80008000u, 0x00008000u}, {0x8000u, 0x8000u, 0x8000u},
     0xc0000000u, 0, N},
    {0x04, 0x400, {0x80008000u, 0x80008000u}, {0x8000u, 0x8000u, 0x8000u, 0x8000u},
     0, 1, Z | C},
    /* Width 15: the squares of 1 to 15. */
    {0x0f, 0x400,
     {0x00020001u, 0x00040003u, 0x00060005u, 0x00080007u, 0x000a0009u, 0x000c000bu,
      0x000e000du, 0x7fff000fu},
     {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15}, 0x4d8, 0, 0},
    /* The last three longs of the low 4K. */
    {0x03, 0xff4, {0x00030002u, 4}, {5, 6, 7}, 0x38, 0, 0},
};

static int matrices(void)
{
    for (unsigned i = 0; i < COUNT(matrix_rows); ++i) {
        const unsigned width = matrix_rows[i].control & 15u;
        const unsigned stride = matrix_rows[i].control & 16u ? width : 1;
        const uint32_t offset = matrix_rows[i].address & 0xfffu;
        jw_machine *machine = vector_machine();
        CHECK(machine);
        CHECK(set_register(machine, D_MTXC, matrix_rows[i].control));
        CHECK(set_register(machine, D_MTXA, matrix_rows[i].address));
        CHECK(load_matrix_registers(machine, matrix_rows[i].regs, (width + 1) / 2));
        /* Decoys everywhere the matrix is not. */
        for (unsigned k = 0; k < 64 && offset / 4 + k < 0x400; ++k)
            machine->dsp.ram[offset / 4 + k] = 0x55;
        for (unsigned k = 0; k < width; ++k)
            machine->dsp.ram[offset / 4 + k * stride] = matrix_rows[i].longs[k];
        machine->dsp.flags = ALL_FLAGS ^ matrix_rows[i].flags;
        if (!runs_one(machine, 0xd883) || machine->dsp.r[3] != matrix_rows[i].result ||
            machine->dsp.flags != matrix_rows[i].flags ||
            machine->dsp.acc != matrix_rows[i].result || machine->dsp.r[4] != 0x00090009u ||
            !register_holds(machine, D_MACHI, matrix_rows[i].high)) {
            fprintf(stderr, "%s:%d: matrix row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    return 0;
}

/* R30 and R31 hold the last register pair a width of 3 can name. */
static int matrix_top_registers(void)
{
    static const uint16_t moves[] = {0x903e, 0x905f}; /* MOVETA to R30, R31 */
    jw_machine *machine = matrix_machine(3, 0x400);
    CHECK(machine);
    machine->dsp.r[1] = 0x00030002u;
    machine->dsp.r[2] = 4;
    CHECK(runs(machine, RAM + 0x600u, moves, COUNT(moves)));
    CHECK(runs_one(machine, 0xdbc3) && machine->dsp.r[3] == 0x38);
    jw_machine_destroy(machine);
    return 0;
}

/* With REGPAGE set the matrix still comes from bank 1 and the result goes to
 * the active bank, here bank 1 (TRM p.42). */
static int matrix_under_regpage(void)
{
    static const uint16_t select[] = {0xbe95, NOP_WORD};
    static const uint16_t program[] = {0xd883, 0x9066}; /* then MOVETA R3,R6 */
    jw_machine *machine = matrix_machine(3, 0x400);
    CHECK(machine);
    machine->dsp.r[20] = D_FLAGS;
    machine->dsp.r[21] = 0x4000;
    CHECK(runs(machine, RAM + 0x600u, select, COUNT(select)) && machine->dsp.regpage == 1);
    CHECK(runs(machine, PROG, program, COUNT(program)));
    CHECK(machine->dsp.r[6] == 0x38 && machine->dsp.r[3] == 0);
    jw_machine_destroy(machine);
    return 0;
}

/* MMULT directly after SAT32S, two instructions after a load, and after a stop
 * store and a restart all run. That the stop and restart forgets the store is
 * emulator policy. */
static int matrix_after(void)
{
    static const uint16_t after_saturate[] = {0xa802, 0xd883};
    static const uint16_t after_gap[] = {0xa696, NOP_WORD, 0xd883};
    jw_machine *machine = matrix_machine(3, 0x400);
    CHECK(machine);
    CHECK(runs(machine, PROG, after_saturate, COUNT(after_saturate)) && machine->dsp.r[3] == 0x38);
    jw_machine_destroy(machine);

    machine = matrix_machine(3, 0x400);
    CHECK(machine);
    machine->dsp.r[20] = 0x3000;
    CHECK(runs(machine, PROG, after_gap, COUNT(after_gap)) && machine->dsp.r[3] == 0x38);
    jw_machine_destroy(machine);

    machine = matrix_machine(3, 0x400);
    CHECK(machine);
    machine->dsp.r[4] = 0xf1a114; /* STORE R5,(R4) stops the DSP */
    machine->dsp.r[5] = 0;
    restart(machine, PROG);
    poke(machine, PROG, 0xbc85);
    CHECK(step(machine, 1) == JW_OK && !machine->state.fault && machine->dsp.go == 0);
    machine->dsp.go = 1;
    CHECK(runs_one(machine, 0xd883) && machine->dsp.r[3] == 0x38);
    jw_machine_destroy(machine);
    return 0;
}

/* Run 9 instructions, the first step's worth, then require that the tenth, at
 * PROG + 18, faults and changes nothing. */
static int tenth_faults(jw_machine *machine, const uint16_t *words, size_t count, uint16_t word)
{
    static jw_machine expected;
    int matched;
    restart(machine, PROG);
    poke_program(machine, PROG, words, count);
    poke(machine, PROG + 18, word);
    matched = step(machine, 1) == JW_OK && !machine->state.fault && machine->dsp.pc == PROG + 18;
    expected = *machine;
    matched = matched && faults_as(machine, &expected, JW_FAULT_UNSUPPORTED_OPCODE, PROG + 18,
                                   PROG + 18, word);
    jw_machine_destroy(machine);
    return matched;
}

/* MMULT may not follow a load or a store (TRM p.42, V10 p.48), also not one
 * that ran in the previous work step. Faulting is emulator policy. */
static int matrix_after_access(void)
{
    static const uint16_t accesses[] = {
        0x9e96, 0xa296, 0xa696, 0xac36, 0xb036, 0xe836, 0xec36, /* loads */
        0xb695, 0xba95, 0xbe95, 0xc435, 0xc835, 0xf035, 0xf435  /* stores */
    };
    uint16_t program[9];
    for (unsigned i = 0; i < 8; ++i) program[i] = NOP_WORD;
    for (unsigned i = 0; i < COUNT(accesses); ++i) {
        jw_machine *machine = matrix_machine(3, 0x400);
        CHECK(machine);
        machine->dsp.r[1] = 4;
        machine->dsp.r[14] = machine->dsp.r[15] = machine->dsp.r[20] = 0x3000;
        program[8] = accesses[i];
        if (!tenth_faults(machine, program, COUNT(program), 0xd883)) {
            fprintf(stderr, "%s:%d: matrix after access %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    }
    return 0;
}

/* A load or a store in a jump's delay slot does not hold back an MMULT at the
 * target: emulator policy. */
static int matrix_after_slot_access(void)
{
    /* JR +1 with LOAD (R20),R22 or STORE R21,(R20) in its slot, then MMULT. */
    static const uint16_t accesses[] = {0xa696, 0xbe95};
    for (unsigned i = 0; i < COUNT(accesses); ++i) {
        const uint16_t program[] = {0xd420, accesses[i], 0xd883};
        jw_machine *machine = matrix_machine(3, 0x400);
        CHECK(machine);
        machine->dsp.r[20] = 0x3000;
        CHECK(runs(machine, PROG, program, COUNT(program)) && machine->dsp.r[3] == 0x38);
        jw_machine_destroy(machine);
    }
    return 0;
}

/* The next instruction run takes the sound interrupt, with R31 as the stack. */
static void raise_sound_interrupt(jw_machine *machine)
{
    machine->dsp.r[31] = RAM + 0x900u;
    machine->dsp.enable = 1;
    machine->dsp.latch = 1;
}

/* The interrupt is taken just before an MMULT, and the handler returns with the
 * D_FLAGS store in the delay slot of its jump (TRM pp.38-39). The MMULT runs:
 * emulator policy. */
static int matrix_after_return(void)
{
    /* LOAD (R31),R24; ADDQ #2,R24; ADDQ #4,R31; JUMP (R24); STORE R25,(R26). */
    static const uint16_t handler[] = {0xa7f8, 0x0858, 0x089f, 0xd300, 0xbf59};
    jw_machine *machine = matrix_machine(3, 0x400);
    CHECK(machine);
    poke_program(machine, RAM + 0x10u, handler, COUNT(handler));
    machine->dsp.r[25] = 0x420; /* clear the latch, keep the enable */
    machine->dsp.r[26] = D_FLAGS;
    raise_sound_interrupt(machine);
    restart(machine, PROG);
    poke(machine, PROG, 0xd883);
    CHECK(runs_to_spin(machine, 1, PROG + 2));
    CHECK(machine->dsp.r[3] == 0x38 && machine->dsp.r[31] == RAM + 0x900u);
    CHECK(!machine->dsp.imask && !machine->dsp.latch);
    jw_machine_destroy(machine);
    return 0;
}

/* A handler that starts with MMULT runs it although a load ran just before the
 * interrupt: emulator policy. */
static int matrix_at_entry(void)
{
    uint16_t program[9];
    jw_machine *machine = matrix_machine(3, 0x400);
    CHECK(machine);
    for (unsigned i = 0; i < 8; ++i) program[i] = NOP_WORD;
    program[8] = 0xa696; /* LOAD (R20),R22 ends the work step */
    machine->dsp.r[20] = 0x3000;
    restart(machine, PROG);
    poke_program(machine, PROG, program, COUNT(program));
    CHECK(step(machine, 1) == JW_OK && !machine->state.fault && machine->dsp.pc == PROG + 18);
    raise_sound_interrupt(machine);
    poke(machine, RAM + 0x10u, 0xd883);
    CHECK(runs_to_spin(machine, 1, RAM + 0x12u));
    CHECK(machine->dsp.imask == 1 && machine->dsp.r[3] == 0x38);
    jw_machine_destroy(machine);
    return 0;
}

/* No other instruction may follow IMULTN inside its group (V10 p.49). */
static int group_refuses(void)
{
    static const uint16_t words[] = {
        0x4027, 0x4427, 0x5427, 0x8407, 0xa807, 0xfc27, 0x8027, 0xd887
    };
    uint16_t program[9];
    for (unsigned i = 0; i < 8; ++i) program[i] = NOP_WORD;
    program[8] = 0x4822;
    for (unsigned i = 0; i < COUNT(words); ++i) {
        jw_machine *machine = matrix_machine(3, 0x400);
        CHECK(machine);
        machine->dsp.r[1] = 3;
        machine->dsp.r[2] = 5;
        machine->dsp.r[7] = 0x12345678u;
        if (!tenth_faults(machine, program, COUNT(program), words[i])) {
            fprintf(stderr, "%s:%d: in a group, word %04x\n", __FILE__, __LINE__,
                    (unsigned)words[i]);
            return 1;
        }
    }
    return 0;
}

/* A width below 3 (TRM p.109), a register past R31 and an element past the low
 * 4K of RAM (TRM p.141) fault: emulator policy, as is which fault and address. */
static int matrix_faults(void)
{
    static const struct {
        uint32_t control, address;
        uint16_t word;
        jw_fault kind;
        uint32_t fault_address;
    } rows[] = {
        {0x00, 0x400, 0xd883, JW_FAULT_UNSUPPORTED_OPCODE, PROG},
        {0x01, 0x400, 0xd883, JW_FAULT_UNSUPPORTED_OPCODE, PROG},
        {0x02, 0x400, 0xd883, JW_FAULT_UNSUPPORTED_OPCODE, PROG},
        {0x12, 0x400, 0xd883, JW_FAULT_UNSUPPORTED_OPCODE, PROG},
        {0x03, 0x400, 0xdbe3, JW_FAULT_UNSUPPORTED_OPCODE, PROG}, /* from R31 */
        {0x0f, 0x400, 0xdb23, JW_FAULT_UNSUPPORTED_OPCODE, PROG}, /* from R25 */
        {0x03, 0xff8, 0xd883, JW_FAULT_ADDRESS, 0xf1c000},
        {0x03, 0xffc, 0xd883, JW_FAULT_ADDRESS, 0xf1c000},
        {0x13, 0xff4, 0xd883, JW_FAULT_ADDRESS, 0xf1c000},
        {0x1f, 0xf00, 0xd883, JW_FAULT_ADDRESS, 0xf1c02c},
    };
    for (unsigned i = 0; i < COUNT(rows); ++i) {
        jw_machine *machine = matrix_machine(rows[i].control, rows[i].address);
        CHECK(machine);
        if (!next_faults(machine, rows[i].word, rows[i].kind, rows[i].fault_address)) {
            fprintf(stderr, "%s:%d: matrix fault row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    }
    return 0;
}

/* MMULT in the delay slot of a taken and an untaken JR +2: emulator policy. */
static int matrix_in_slot(void)
{
    static const uint16_t jumps[2] = {0xd440, 0xd45f};
    static jw_machine expected;
    for (unsigned i = 0; i < COUNT(jumps); ++i) {
        jw_machine *machine = matrix_machine(3, 0x400);
        CHECK(machine);
        restart(machine, PROG);
        poke(machine, PROG, jumps[i]);
        poke(machine, PROG + 2, 0xd883);
        expected = *machine;
        expected.dsp.pc = PROG + 2;
        expected.dsp.slot = i ? 1u : 2u;
        expected.dsp.target = PROG + 6;
        CHECK(faults_as(machine, &expected, JW_FAULT_UNSUPPORTED_OPCODE, PROG + 2, PROG + 2,
                        0xd883));
        jw_machine_destroy(machine);
    }
    return 0;
}

/* D_MTXC takes bits 0 to 4; D_MTXA a long-aligned offset below 1000, bare or
 * with F1B000 added; D_DIVCTRL 0 or 1 (bit 1 is refused, which TRM p.111 and
 * V10 p.89 disagree on). Refusing everything else is emulator policy. */
static int register_values(void)
{
    static const struct {
        uint32_t address, value;
    } taken[] = {
        {D_MTXC, 0}, {D_MTXC, 0x1f}, {D_MTXA, 0}, {D_MTXA, 0xffc}, {D_MTXA, 0xf1b000u},
        {D_MTXA, 0xf1bffcu}, {D_DIVCTRL, 0}, {D_DIVCTRL, 1}, {D_MOD, 0xffffffffu},
    }, refused[] = {
        {D_MTXC, 0x20}, {D_MTXC, 0x23}, {D_MTXC, 0x80000000u},
        {D_MTXA, 0x1000}, {D_MTXA, 2}, {D_MTXA, 0xf1b002u}, {D_MTXA, 0xf1c000u},
        {D_MTXA, 0xf1a000u}, {D_MTXA, 0x80000000u}, {D_MTXA, 0xffffffffu},
        {D_DIVCTRL, 2}, {D_DIVCTRL, 3}, {D_DIVCTRL, 4}, {D_DIVCTRL, 0x10001u},
        {D_DIVCTRL, 0x80000000u},
    };
    for (unsigned i = 0; i < COUNT(taken); ++i) {
        jw_machine *machine = vector_machine();
        CHECK(machine);
        if (!set_register(machine, taken[i].address, taken[i].value)) {
            fprintf(stderr, "%s:%d: taken value row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
        jw_machine_destroy(machine);
    }
    for (unsigned i = 0; i < COUNT(refused); ++i) {
        if (!word_faults(STORE_2_AT_1, refused[i].address, refused[i].value, JW_FAULT_ADDRESS,
                         refused[i].address)) {
            fprintf(stderr, "%s:%d: refused value row %u\n", __FILE__, __LINE__, i);
            return 1;
        }
    }
    return 0;
}

/* D_MTXC, D_MTXA and D_MOD are write only and D_MACHI read only (TRM pp.109,
 * 111). Long accesses only, and the 68000 reaches none of them: emulator
 * policy. */
static int register_accesses(void)
{
    static const uint32_t registers[] = {D_MTXC, D_MTXA, D_MOD, D_DIVCTRL, D_MACHI};
    static const uint16_t narrow[] = {LOADB_1_2, LOADW_1_2, STOREB_2_AT_1, STOREW_2_AT_1};
    CHECK(access_faults(LOAD_1_2, D_MTXC, 0));
    CHECK(access_faults(LOAD_1_2, D_MTXA, 0));
    CHECK(access_faults(LOAD_1_2, D_MOD, 0));
    CHECK(access_faults(STORE_2_AT_1, D_MACHI, 0));
    for (unsigned r = 0; r < COUNT(registers); ++r) {
        for (unsigned w = 0; w < COUNT(narrow); ++w)
            CHECK(access_faults(narrow[w], registers[r], 1));
        for (unsigned read = 0; read < 2; ++read) {
            jw_machine *machine = vector_machine();
            jw_risc before;
            CHECK(machine);
            machine->dsp.go = 0;
            before = machine->dsp;
            put_be(machine->ram + 0x2000, 2, read ? 0x2011 : 0x2280); /* MOVE.L */
            machine->state.pc = 0x2000;
            machine->state.a[1] = registers[r];
            machine->state.d[0] = 0;
            CHECK(step(machine, 1) == JW_GUEST_FAULT);
            CHECK(machine->state.fault == JW_FAULT_ADDRESS);
            CHECK(machine->state.fault_processor == JW_PROCESSOR_68000);
            CHECK(machine->state.fault_address == registers[r]);
            CHECK(!memcmp(&before, &machine->dsp, sizeof(before)));
            jw_machine_destroy(machine);
        }
    }
    return 0;
}

/* JUMP (R1) with NOP in its slot (TRM p.103). */
static int jump_runs(void)
{
    jw_machine *machine = vector_machine();
    CHECK(machine);
    restart(machine, PROG);
    machine->dsp.r[1] = PROG + 0x20;
    poke(machine, PROG, 0xd020);
    poke(machine, PROG + 2, NOP_WORD);
    CHECK(runs_to_spin(machine, 1, PROG + 0x20));
    account(0xd020);
    account(NOP_WORD);
    jw_machine_destroy(machine);
    return 0;
}

static int math(void)
{
    if (!rows_hold("multiply", multiply_rows, COUNT(multiply_rows)) || products() ||
        long_sums() || multiply_keeps_sum())
        return 1;
    if (!rows_hold("saturate", saturate_rows, COUNT(saturate_rows)) || saturate_sum())
        return 1;
    if (!rows_hold("unmasked", unmasked_rows, COUNT(unmasked_rows)) || modulo_rows() ||
        modulo_reset())
        return 1;
    if (!rows_hold("divide", divide_rows, COUNT(divide_rows)) || quotients() ||
        offset_off_again() || divide_faults())
        return 1;
    /* A single-operand form with a nonzero reg1 field faults: emulator
     * policy. */
    CHECK(word_faults(0x8422, 1, 2, JW_FAULT_UNSUPPORTED_OPCODE, RAM));
    CHECK(word_faults(0xa822, 1, 2, JW_FAULT_UNSUPPORTED_OPCODE, RAM));
    return jump_runs() || register_values() || register_accesses() || matrices() ||
        matrix_top_registers() || matrix_under_regpage() || matrix_after() ||
        matrix_after_access() || matrix_after_slot_access() || matrix_after_return() ||
        matrix_at_entry() || group_refuses() || matrix_faults() || matrix_in_slot();
}

/* Opcodes 0 to 63 each ran somewhere above, except 62, which faults. Only the
 * full run can require this. */
static int accounting(void)
{
    for (unsigned opcode = 0; opcode < COUNT(executed); ++opcode) {
        if (executed[opcode] != (opcode != 62)) {
            fprintf(stderr, "%s:%d: accounting: opcode %u\n", __FILE__, __LINE__, opcode);
            return 1;
        }
    }
    CHECK(word_faults(0xf800, 1, 2, JW_FAULT_UNSUPPORTED_OPCODE, RAM));
    return 0;
}

/* ---- state: split calls, reset and load with the added state ----
 *
 * One program of this project's own, run through the public API. The 68000
 * copies it into local RAM and starts it. It runs a three-pass loop in bank 1
 * that sums past 32 bits, divides in 16.16 mode, steps a masked pointer, runs
 * MMULT and stores its results from 3100. */

static const uint16_t state_program[] = {
    /* Bank 0: R1 = D_FLAGS, R2 = REGPAGE. */
    0x9801, 0xa100, 0x00f1, 0x9802, 0x4000, 0x0000,
    /* D_MTXC = 3, D_MTXA = 800, D_MOD = FFFFFFF0, D_DIVCTRL = 1. */
    0x9804, 0xa104, 0x00f1, 0x8c65, 0xbc85,
    0x9804, 0xa108, 0x00f1, 0x9805, 0x0800, 0x0000, 0xbc85,
    0x9804, 0xa118, 0x00f1, 0x9805, 0xfff0, 0xffff, 0xbc85,
    0x9804, 0xa11c, 0x00f1, 0x8c25, 0xbc85,
    /* The register matrix 2, 3, 4 to R4 and R5 of bank 1, then select it. */
    0x9805, 0x0002, 0x0003, 0x90a4, 0x8c85, 0x90a5, 0xbc22,
    /* R19 = D_FLAGS, R15 = 3000C, R20 = 3 passes, R22 = the loop's address
     * (MOVE PC,R22; ADDQ #4,R22). */
    0x9813, 0xa100, 0x00f1, 0x980f, 0x000c, 0x0003, 0x8c74, 0xcc16, 0x0896,
    /* Loop: four times 8000 * 8000 in one group; RESMAC R7. */
    0x9806, 0x8000, 0x0000, 0x48c6, 0x50c6, 0x50c6, 0x50c6, 0x4c07,
    /* R9 = D_MACHI; SAT32S R10. */
    0x9808, 0xa120, 0x00f1, 0xa509, 0xa80a,
    /* R12 = 100 / 7 in 16.16; R14 = D_REMAIN. */
    0x8ceb, 0x980c, 0x0064, 0x0000, 0x556c, 0x980d, 0xa11c, 0x00f1, 0xa5ae,
    /* ADDQMOD #4,R15; MMULT R4,R3; ADD R3,R16. */
    0xfc8f, 0xd883, 0x0070,
    /* Store R12, R14, R9, R10, R15, R16 and R3 from 3100. */
    0x9811, 0x3100, 0x0000, 0xbe2c, 0x0891, 0xbe2e, 0x0891, 0xbe29, 0x0891,
    0xbe2a, 0x0891, 0xbe2f, 0x0891, 0xbe30, 0x0891, 0xbe23, 0x0891,
    /* Bank 0 counts the pass in R30, then bank 1 again. */
    0x8c12, 0xbe72, 0x083e, 0xbc22,
    /* SUBQ #1,R20; JUMP NE,(R22); NOP. */
    0x1834, 0xd2c1, 0xe400,
    /* MOVEFA R30,R23; STORE R23,(R17); stop through D_CTRL. */
    0x97d7, 0xbe37, 0x9818, 0xa114, 0x00f1, 0x8c19, 0xbf19, 0xe400, 0xe400
};

/* 3100 on, computed by hand: 6553600 / 7 = E4924 remainder 4; four times
 * 40000000 has 1 above bit 31, which SAT32S clamps to 7FFFFFFF; 3000C stepped
 * three times inside its 16 bytes is 30008; MMULT is 2*5 + 3*6 + 4*7 = 38 and
 * three of them are A8; three passes. */
static const uint32_t state_results[8] = {
    0x000e4924u, 4, 1, 0x7fffffffu, 0x30008u, 0xa8u, 0x38u, 3
};

#define STATE_PADDINGS 9u
#define STATE_STEPS 200u

/* The guest, with `padding` NOPs ahead of the program. */
static void build_state(guest *g, unsigned padding)
{
    uint16_t words[STATE_PADDINGS + COUNT(state_program) + 1];
    unsigned count = 0;
    while (count < padding) words[count++] = NOP_WORD;
    for (unsigned i = 0; i < COUNT(state_program); ++i) words[count++] = state_program[i];
    if (count & 1u) words[count++] = NOP_WORD;
    memset(g, 0, sizeof(*g));
    for (unsigned i = 0; i < count; i += 2)
        emit_move_long(g, (uint32_t)words[i] << 16 | words[i + 1], RAM + 2 * i);
    for (unsigned k = 0; k < 3; ++k) emit_move_long(g, 5 + k, RAM + 0x800 + 4 * k);
    emit_move_long(g, 0x00050005, 0xf1a10c);
    emit_move_long(g, RAM, 0xf1a110);
    emit_move_long(g, 1, 0xf1a114);
    emit(g, 0x60fe); /* BRA.S itself */
}

/* Advance to STATE_STEPS in calls of `budget` steps. */
static int run_state(jw_machine *machine, uint32_t budget)
{
    while (machine->state.total_steps < STATE_STEPS) {
        const uint32_t left = STATE_STEPS - (uint32_t)machine->state.total_steps;
        if (step(machine, budget < left ? budget : left) != JW_OK || machine->state.fault) return 0;
    }
    return 1;
}

static int state_finished(const jw_machine *machine)
{
    if (machine->state.fault || machine->dsp.go) return 0;
    for (unsigned i = 0; i < COUNT(state_results); ++i)
        if (long_at(machine, 0x3100 + 4 * i) != state_results[i]) return 0;
    return 1;
}

static int bank1_filled(const jw_risc *d)
{
    for (unsigned i = 0; i < 32; ++i)
        if (d->bank1[i]) return 1;
    return 0;
}

/* Every part of the added state holds something. */
static int added_state_set(const jw_risc *d)
{
    return bank1_filled(d) && d->regpage && d->acc_hi && d->mtxc && d->mtxa && d->mod &&
        d->divctrl && d->remain && d->last_ls;
}

static int split_calls(void)
{
    static guest g;
    static const uint32_t budgets[2] = {7, 1000000};
    int banked = 0, grouped = 0, pending = 0, accessed = 0;
    jw_machine *single = create(), *machine = create();
    CHECK(single && machine);
    for (unsigned padding = 0; padding < STATE_PADDINGS; ++padding) {
        build_state(&g, padding);
        CHECK(load(single, &g));
        while (single->state.total_steps < STATE_STEPS) {
            CHECK(step(single, 1) == JW_OK && !single->state.fault);
            if (!single->dsp.go) continue;
            banked |= single->dsp.regpage && !single->dsp.imask;
            grouped |= single->dsp.mac != 0;
            pending |= single->dsp.slot != 0;
            accessed |= single->dsp.last_ls != 0;
        }
        CHECK(state_finished(single) && bank1_filled(&single->dsp));
        for (unsigned i = 0; i < COUNT(budgets); ++i) {
            CHECK(load(machine, &g) && run_state(machine, budgets[i]));
            CHECK(state_finished(machine) && same_machine(machine, single));
            CHECK(!memcmp(machine->ram, single->ram, sizeof(machine->ram)));
        }
    }
    CHECK(banked && grouped && pending && accessed);
    jw_machine_destroy(single);
    jw_machine_destroy(machine);
    return 0;
}

/* Reset, or load, from a stop with all the added state set: nothing of the DSP
 * is left, and the replay is a fresh machine's. */
static int cleared_state(int reload)
{
    static guest g;
    static const jw_risc zero = {0};
    jw_machine *fresh = create(), *machine = create();
    int found = 0;
    CHECK(fresh && machine);
    for (unsigned padding = 0; padding < STATE_PADDINGS && !found; ++padding) {
        build_state(&g, padding);
        CHECK(load(machine, &g));
        while (!found && machine->state.total_steps < STATE_STEPS) {
            CHECK(step(machine, 1) == JW_OK && !machine->state.fault);
            found = added_state_set(&machine->dsp);
        }
    }
    CHECK(found && machine->dsp.go);
    CHECK(reload ? load(machine, &g) : jw_machine_reset(machine) == JW_OK);
    CHECK(!memcmp(&machine->dsp, &zero, sizeof(zero)));
    CHECK(load(fresh, &g) && run_state(fresh, 1000000) && state_finished(fresh));
    CHECK(run_state(machine, 1000000) && same_machine(machine, fresh));
    jw_machine_destroy(fresh);
    jw_machine_destroy(machine);
    return 0;
}

static int state(void)
{
    return split_calls() || cleared_state(0) || cleared_state(1);
}

/* ---- negative controls ---- */

/* The unchanged core check passes and the changed row must not. */
static int planted(row changed, const char *what)
{
    if (core()) return 2;
    if (row_holds(&changed)) return 0;
    fprintf(stderr, "wrong_expectation: %s\n", what);
    return 1;
}

/* The off-boundary expectation holds, and a byte-extract or low-byte store
 * expectation must not: the planted wrong low-bit policy is rejected. */
static int low_bits_control(void)
{
    if (!loads(LOADB_1_2, 0xf1b311u, 0xf1b310u, 0x11223344u, 0x11223344u) ||
        !stores(STOREB_2_AT_1, 0xf1b311u, 0xf1b310u, 0x89abcdefu, 0x11223344u))
        return 2;
    if (!loads(LOADB_1_2, 0xf1b311u, 0xf1b310u, 0x11223344u, 0x22u) &&
        !stores(STOREB_2_AT_1, 0xf1b311u, 0xf1b310u, 0x89abcdefu, 0x44u)) {
        fprintf(stderr, "wrong_expectation: low-bits\n");
        return 1;
    }
    return 0;
}

static const struct {
    const char *name;
    int (*run)(void);
} groups[] = {{"core", core}, {"alu", alu}, {"memory", memory}, {"math", math},
                {"state", state}};

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--expect-wrong-result")) {
        row changed = core_rows[0];
        ++changed.result;
        return planted(changed, "result");
    }
    if (argc == 2 && !strcmp(argv[1], "--wrong-word")) {
        row changed = core_rows[2];
        changed.word = 0x0842; /* ADDQ #2 where the row expects ADDQ #1 */
        return planted(changed, "word");
    }
    if (argc == 2 && !strcmp(argv[1], "--wrong-low-bits"))
        return low_bits_control();
    if (argc == 3 && !strcmp(argv[1], "--group")) {
        for (unsigned i = 0; i < COUNT(groups); ++i)
            if (!strcmp(argv[2], groups[i].name)) return groups[i].run();
        return 2;
    }
    if (argc != 1) return 2;
    for (unsigned i = 0; i < COUNT(groups); ++i)
        if (groups[i].run()) return 1;
    return accounting();
}
