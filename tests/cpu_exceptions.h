/* Hand-derived exception rows of the exceptions profile: the byte-exact frame
 * of every trap-class condition, the delivery failures, and the runners.
 * Every expected byte, vector slot and register value below is written out from
 * the MC68000 manual's exception rules (vector number times four selects the
 * handler; a six-byte frame holds the status register at the lower address and
 * then the program counter long; S is set and T cleared on entry) and is not
 * taken from the implementation. Included by tests/test_exceptions.c. */
#ifndef JW_TEST_CPU_EXCEPTIONS_H
#define JW_TEST_CPU_EXCEPTIONS_H
#include "cpu_rows.h"

typedef struct {
    const char *name;
    uint16_t words[4];
    uint32_t sr, a7;
    uint32_t slot, handler;        /* vector slot address and the handler stored there; zero slot stores nothing */
    reg_value regs[4];             /* changes to the base state before the step */
    ram_value ram[2];
    uint32_t frame;                /* address of the expected frame, zero for none */
    uint8_t bytes[6];              /* the expected frame: SR high, SR low, PC four bytes */
    uint32_t sr_after, pc_after, a7_after;
    reg_value regs_after[4];       /* registers the step changes */
} xrow;

/* A step that must fail with a given fault and change nothing but the record. */
typedef struct {
    const char *name;
    uint16_t words[4];
    uint32_t sr, a7;
    uint32_t slot, handler;
    reg_value regs[4];
    ram_value ram[2];
    jw_fault fault;
    uint32_t address;              /* expected fault_address */
} xfail;

static inline void xrow_setup(jw_machine *m, uint32_t profile, const uint16_t *words, uint32_t sr, uint32_t a7,
                              uint32_t slot, uint32_t handler, const reg_value *regs, const ram_value *ram)
{
    unsigned i;
    set_up(m, profile, words, 4, sr);
    m->state.sp = a7;
    for (i = 0; i < 4 && regs[i].reg; ++i) *register_field(&m->state, regs[i].reg) = regs[i].value;
    for (i = 0; i < 2 && ram[i].width; ++i) store(m, ram[i].address, ram[i].width, ram[i].value);
    if (slot) store(m, slot, 4, handler);
}

/* One step of `r` on profile `profile` must retire exactly one instruction and
 * leave exactly the machine the row states. */
static inline int run_xrow(jw_machine *m, jw_machine *expected, const xrow *r, uint32_t profile)
{
    jw_advance_result result;
    unsigned i;
    xrow_setup(m, profile, r->words, r->sr, r->a7, r->slot, r->handler, r->regs, r->ram);
    memcpy(expected, m, sizeof(*expected));
    for (i = 0; i < 4 && r->regs_after[i].reg; ++i)
        *register_field(&expected->state, r->regs_after[i].reg) = r->regs_after[i].value;
    if (r->frame) memcpy(expected->ram + r->frame, r->bytes, 6);
    expected->state.sr = r->sr_after;
    expected->state.pc = r->pc_after;
    expected->state.sp = r->a7_after;
    memcpy(expected->state.pads, pressed.pads, sizeof(expected->state.pads));
    ++expected->state.total_steps;
    ++expected->state.retired_instructions;
    ++expected->state.virtual_ticks;
    CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK && result.retired_instructions == 1);
    CHECK(same_machine(m, expected));
    return 0;
}

static inline int run_xfail(jw_machine *m, jw_machine *before, const xfail *f, uint32_t profile)
{
    xrow_setup(m, profile, f->words, f->sr, f->a7, f->slot, f->handler, f->regs, f->ram);
    CHECK(!failed_atomic(m, before, f->fault));
    CHECK(m->state.fault_address == f->address);
    CHECK(m->state.fault_opcode == f->words[0] && m->state.fault_opcode_valid == 1);
    return 0;
}

/* Rows. Instruction at $1000, A7 as stated, D and A registers from the base. */
static const xrow xrows[] = {
    /* TRAP #3: vector 32+3 = 35, slot 35*4 = $8C. The stacked PC is $1000+2 =
     * $1002. Frame at $8000-6 = $7FFA: SR $2704 then PC $00001002. */
    {"trap #3", {0x4e43}, 0x2704, 0x8000, 0x8c, 0x2000, {{0}}, {{0}},
     0x7ffa, {0x27, 0x04, 0x00, 0x00, 0x10, 0x02}, 0x2704, 0x2000, 0x7ffa, {{0}}},
    /* TRAP #15: vector 47, slot 47*4 = $BC. SR $2700 stacks as 27 00. */
    {"trap #15", {0x4e4f}, 0x2700, 0x8000, 0xbc, 0x2100, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x2100, 0x7ffa, {{0}}},
    /* TRAP #0: vector 32, slot $80. Condition codes ride along: SR $2710 stacks
     * as 27 10 and S stays set, T stays clear. */
    {"trap #0", {0x4e40}, 0x2710, 0x8000, 0x80, 0x2200, {{0}}, {{0}},
     0x7ffa, {0x27, 0x10, 0x00, 0x00, 0x10, 0x02}, 0x2710, 0x2200, 0x7ffa, {{0}}},
    /* An unset slot (zero) is a valid handler address: the step succeeds and
     * continues at address 0. Vector 33, slot $84. */
    {"trap #1 unset slot", {0x4e41}, 0x2700, 0x8000, 0x84, 0, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x0000, 0x7ffa, {{0}}},
};

/* Delivery failures. Fault_address is the stack pointer for a stack failure and
 * the handler address for a handler failure. */
static const xfail xfails[] = {
    {"trap odd A7", {0x4e43}, 0x2700, 0x8001, 0x8c, 0x2000, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001},
    {"trap A7 below 6", {0x4e43}, 0x2700, 4, 0x8c, 0x2000, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 4},
    {"trap frame crosses the arena end", {0x4e43}, 0x2700, 0x200002, 0x8c, 0x2000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x200002},
    {"trap frame on a device", {0x4e43}, 0x2700, 0x00f00100, 0x8c, 0x2000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x00f00100},
    {"trap odd handler", {0x4e43}, 0x2700, 0x8000, 0x8c, 0x2001, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2001},
    {"trap handler at the arena end", {0x4e43}, 0x2700, 0x8000, 0x8c, 0x200000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x200000},
    {"trap handler last byte", {0x4e43}, 0x2700, 0x8000, 0x8c, 0x1fffff, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x1fffff},
};

#endif
