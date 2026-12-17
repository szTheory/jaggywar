/* DSP instruction vectors. Every instruction word is a literal number: opcode
 * times 0x400, plus the reg1 field times 32, plus the reg2 field (TRM rev. 8
 * p.100). Expected values come from the Atari Jaguar Technical Reference Manual
 * rev. 8 ("TRM") and, where TRM is silent or differs, from the amended Software
 * Reference V10 ("V10", printed page numbers). Where neither settles a case the
 * value is the emulator's own policy and its row cites no page. */

#include "dsp_vectors.h"
#include <stdlib.h>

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
    return reaches_spin(machine, 1, RAM + 2) && machine->dsp.r[1] == address &&
        machine->dsp.flags == ALL_FLAGS;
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
        /* Local RAM off a long boundary: emulator policy. */
        CHECK(access_faults(all[i], 0xf1b801, 0x11223344u));
        CHECK(access_faults(all[i], 0xf1b802, 0x11223344u));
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
        jw_machine_destroy(machine);
    }
    return 0;
}

static int memory(void)
{
    return plain_accesses() || store_neighbors() || flags_accesses() || host_sees_copy() ||
        memory_faults() || cartridge_accesses() || indexed_accesses() || indexed_faults() ||
        indexed_bank() || slot_accesses();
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

static const struct {
    const char *name;
    int (*run)(void);
} groups[] = {{"core", core}, {"alu", alu}, {"memory", memory}};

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
    if (argc == 3 && !strcmp(argv[1], "--group")) {
        for (unsigned i = 0; i < COUNT(groups); ++i)
            if (!strcmp(argv[2], groups[i].name)) return groups[i].run();
        return 2;
    }
    if (argc != 1) return 2;
    for (unsigned i = 0; i < COUNT(groups); ++i)
        if (groups[i].run()) return 1;
    return 0;
}
