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
    /* TRAPV with V set (SR $2702): vector 7, slot 7*4 = $1C. Stacked PC $1002,
     * stacked SR $2702 (the condition codes are untouched). */
    {"trapv V set", {0x4e76}, 0x2702, 0x8000, 0x1c, 0x2300, {{0}}, {{0}},
     0x7ffa, {0x27, 0x02, 0x00, 0x00, 0x10, 0x02}, 0x2702, 0x2300, 0x7ffa, {{0}}},
    /* TRAPV with V clear is a no-operation: only the PC moves to $1002. */
    {"trapv V clear", {0x4e76}, 0x2704, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2704, 0x1002, 0x8000, {{0}}},
    /* CHK.W D1,D0 (0100 000 110 000 001 = $4181): vector 6, slot $18. D0.W $FFFE
     * is -2 and below zero, so it traps; N is set from the sign of D0.W, Z V C
     * are cleared and X is kept: SR $2710 becomes $2718 before the frame is
     * written, so the frame holds 27 18. Stacked PC $1002. */
    {"chk below zero", {0x4181}, 0x2710, 0x8000, 0x18, 0x2400, {{D0, 0xfffe}, {D1, 5}}, {{0}},
     0x7ffa, {0x27, 0x18, 0x00, 0x00, 0x10, 0x02}, 0x2718, 0x2400, 0x7ffa, {{0}}},
    /* D0.W 7 is above the bound 5, so it traps with N clear: $2710 stays $2710. */
    {"chk above bound", {0x4181}, 0x2710, 0x8000, 0x18, 0x2400, {{D0, 7}, {D1, 5}}, {{0}},
     0x7ffa, {0x27, 0x10, 0x00, 0x00, 0x10, 0x02}, 0x2710, 0x2400, 0x7ffa, {{0}}},
    /* D0.W 5 equals the bound and does not trap: SR $271F becomes $2710 (N clear
     * from the positive D0.W, Z V C cleared, X kept), PC $1002, A7 unchanged. */
    {"chk equal to bound", {0x4181}, 0x271f, 0x8000, 0, 0, {{D0, 5}, {D1, 5}}, {{0}},
     0, {0}, 0x2710, 0x1002, 0x8000, {{0}}},
    /* Modelling choice, not manual or corpus evidence: D0.W is 0 and the bound is
     * -1, so 0 is above the bound and it traps. The pinned corpus has no case
     * whose data register word is zero and the manual calls Z undefined, so N
     * follows the sign of D0.W (clear) and Z is cleared by the project's flag
     * rule: stacked SR $2700. */
    {"chk negative bound, zero value", {0x4181}, 0x2700, 0x8000, 0x18, 0x2400, {{D0, 0}, {D1, 0xffff}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x2400, 0x7ffa, {{0}}},
    /* CHK.W (A0)+,D2 (0100 010 110 011 000 = $4598): the bound word $0010 at
     * $1800; D2.W $8000 is -32768 and traps with N set, SR $2700 -> $2708. The
     * post-increment survives the trap: A0 = $1802. Stacked PC $1002. */
    {"chk (a0)+", {0x4598}, 0x2700, 0x8000, 0x18, 0x2400, {{D2, 0x8000}}, {{0x1800, 2, 0x0010}},
     0x7ffa, {0x27, 0x08, 0x00, 0x00, 0x10, 0x02}, 0x2708, 0x2400, 0x7ffa, {{A0, 0x1802}}},
    /* CHK.W #$0010,D0 (0100 000 110 111 100 = $41BC): the extension word makes the
     * instruction four bytes, so the stacked PC is $1004. D0.W $FFFF = -1 traps
     * with N set, SR $2700 -> $2708. */
    {"chk #imm", {0x41bc, 0x0010}, 0x2700, 0x8000, 0x18, 0x2400, {{D0, 0xffff}}, {{0}},
     0x7ffa, {0x27, 0x08, 0x00, 0x00, 0x10, 0x04}, 0x2708, 0x2400, 0x7ffa, {{0}}},
    /* DIVU.W D1,D0 ($80C1) with D1.W 0: vector 5, slot $14. The project leaves the
     * condition codes and D0 unchanged on a zero divisor because the pinned
     * corpus does; the manual says C is cleared and N Z V are undefined, so this
     * row follows the corpus (the oracle for it), not the manual. SR $2715 stacks
     * as 27 15; stacked PC $1002. */
    {"divu by zero", {0x80c1}, 0x2715, 0x8000, 0x14, 0x2500, {{D1, 0x55660000}}, {{0}},
     0x7ffa, {0x27, 0x15, 0x00, 0x00, 0x10, 0x02}, 0x2715, 0x2500, 0x7ffa, {{0}}},
    /* DIVS.W #0,D3 (1000 011 111 111 100 = $87FC): the immediate word makes the
     * instruction four bytes: stacked PC $1004. */
    {"divs #0", {0x87fc, 0x0000}, 0x2700, 0x8000, 0x14, 0x2500, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x04}, 0x2700, 0x2500, 0x7ffa, {{0}}},
    /* DIVS.W (A0)+,D3 ($87D8) with a zero word at $1800: the post-increment stays
     * applied (A0 = $1802) and the stacked PC is $1002. */
    {"divs (a0)+ zero", {0x87d8}, 0x2700, 0x8000, 0x14, 0x2500, {{0}}, {{0x1800, 2, 0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x2500, 0x7ffa, {{A0, 0x1802}}},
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
    /* One case per condition class, with an odd A7 and with an odd handler. */
    {"trapv odd A7", {0x4e76}, 0x2702, 0x8001, 0x1c, 0x2300, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001},
    {"trapv odd handler", {0x4e76}, 0x2702, 0x8000, 0x1c, 0x2301, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2301},
    {"chk odd A7", {0x4181}, 0x2700, 0x8001, 0x18, 0x2400, {{D0, 0xffff}, {D1, 5}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x8001},
    {"chk odd handler", {0x4181}, 0x2700, 0x8000, 0x18, 0x2401, {{D0, 0xffff}, {D1, 5}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x2401},
    {"divu odd A7", {0x80c1}, 0x2700, 0x8001, 0x14, 0x2500, {{D1, 0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001},
    {"divu odd handler", {0x80c1}, 0x2700, 0x8000, 0x14, 0x2501, {{D1, 0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2501},
    {"divs odd A7", {0x87fc, 0}, 0x2700, 0x8001, 0x14, 0x2500, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001},
    {"divs odd handler", {0x87fc, 0}, 0x2700, 0x8000, 0x14, 0x2501, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2501},
    /* A bad operand address stays the unchanged address fault: no exception. */
    {"chk odd operand", {0x4190}, 0x2700, 0x8000, 0x18, 0x2400, {{A0, 0x1801}, {D0, 0xffff}}, {{0}},
     JW_FAULT_ADDRESS, 0x1801},
};

#endif
