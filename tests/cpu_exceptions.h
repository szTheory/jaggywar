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
#include "cpu_breadth.h"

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
    uint32_t inactive, inactive_after;   /* the stack pointer of the mode not in use, before and after */
    int stopped_after;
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
    uint32_t inactive;             /* the stack pointer of the mode not in use */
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
    m->state.inactive_sp = r->inactive;
    memcpy(expected, m, sizeof(*expected));
    for (i = 0; i < 4 && r->regs_after[i].reg; ++i)
        *register_field(&expected->state, r->regs_after[i].reg) = r->regs_after[i].value;
    if (r->frame) memcpy(expected->ram + r->frame, r->bytes, 6);
    expected->state.sr = r->sr_after;
    expected->state.pc = r->pc_after;
    expected->state.sp = r->a7_after;
    expected->state.inactive_sp = r->inactive_after;
    expected->state.stopped = (uint32_t)r->stopped_after;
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
    m->state.inactive_sp = f->inactive;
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
     0x7ffa, {0x27, 0x04, 0x00, 0x00, 0x10, 0x02}, 0x2704, 0x2000, 0x7ffa, {{0}}, 0, 0, 0},
    /* TRAP #15: vector 47, slot 47*4 = $BC. SR $2700 stacks as 27 00. */
    {"trap #15", {0x4e4f}, 0x2700, 0x8000, 0xbc, 0x2100, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x2100, 0x7ffa, {{0}}, 0, 0, 0},
    /* TRAP #0: vector 32, slot $80. Condition codes ride along: SR $2710 stacks
     * as 27 10 and S stays set, T stays clear. */
    {"trap #0", {0x4e40}, 0x2710, 0x8000, 0x80, 0x2200, {{0}}, {{0}},
     0x7ffa, {0x27, 0x10, 0x00, 0x00, 0x10, 0x02}, 0x2710, 0x2200, 0x7ffa, {{0}}, 0, 0, 0},
    /* An unset slot (zero) is a valid handler address: the step succeeds and
     * continues at address 0. Vector 33, slot $84. */
    {"trap #1 unset slot", {0x4e41}, 0x2700, 0x8000, 0x84, 0, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x0000, 0x7ffa, {{0}}, 0, 0, 0},
    /* TRAPV with V set (SR $2702): vector 7, slot 7*4 = $1C. Stacked PC $1002,
     * stacked SR $2702 (the condition codes are untouched). */
    {"trapv V set", {0x4e76}, 0x2702, 0x8000, 0x1c, 0x2300, {{0}}, {{0}},
     0x7ffa, {0x27, 0x02, 0x00, 0x00, 0x10, 0x02}, 0x2702, 0x2300, 0x7ffa, {{0}}, 0, 0, 0},
    /* TRAPV with V clear is a no-operation: only the PC moves to $1002. */
    {"trapv V clear", {0x4e76}, 0x2704, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2704, 0x1002, 0x8000, {{0}}, 0, 0, 0},
    /* CHK.W D1,D0 (0100 000 110 000 001 = $4181): vector 6, slot $18. D0.W $FFFE
     * is -2 and below zero, so it traps; N is set from the sign of D0.W, Z V C
     * are cleared and X is kept: SR $2710 becomes $2718 before the frame is
     * written, so the frame holds 27 18. Stacked PC $1002. */
    {"chk below zero", {0x4181}, 0x2710, 0x8000, 0x18, 0x2400, {{D0, 0xfffe}, {D1, 5}}, {{0}},
     0x7ffa, {0x27, 0x18, 0x00, 0x00, 0x10, 0x02}, 0x2718, 0x2400, 0x7ffa, {{0}}, 0, 0, 0},
    /* D0.W 7 is above the bound 5, so it traps with N clear: $2710 stays $2710. */
    {"chk above bound", {0x4181}, 0x2710, 0x8000, 0x18, 0x2400, {{D0, 7}, {D1, 5}}, {{0}},
     0x7ffa, {0x27, 0x10, 0x00, 0x00, 0x10, 0x02}, 0x2710, 0x2400, 0x7ffa, {{0}}, 0, 0, 0},
    /* D0.W 5 equals the bound and does not trap: SR $271F becomes $2710 (N clear
     * from the positive D0.W, Z V C cleared, X kept), PC $1002, A7 unchanged. */
    {"chk equal to bound", {0x4181}, 0x271f, 0x8000, 0, 0, {{D0, 5}, {D1, 5}}, {{0}},
     0, {0}, 0x2710, 0x1002, 0x8000, {{0}}, 0, 0, 0},
    /* Modelling choice, not manual or corpus evidence: D0.W is 0 and the bound is
     * -1, so 0 is above the bound and it traps. The pinned corpus has no case
     * whose data register word is zero and the manual calls Z undefined, so N
     * follows the sign of D0.W (clear) and Z is cleared by the project's flag
     * rule: stacked SR $2700. */
    {"chk negative bound, zero value", {0x4181}, 0x2700, 0x8000, 0x18, 0x2400, {{D0, 0}, {D1, 0xffff}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x2400, 0x7ffa, {{0}}, 0, 0, 0},
    /* CHK.W (A0)+,D2 (0100 010 110 011 000 = $4598): the bound word $0010 at
     * $1800; D2.W $8000 is -32768 and traps with N set, SR $2700 -> $2708. The
     * post-increment survives the trap: A0 = $1802. Stacked PC $1002. */
    {"chk (a0)+", {0x4598}, 0x2700, 0x8000, 0x18, 0x2400, {{D2, 0x8000}}, {{0x1800, 2, 0x0010}},
     0x7ffa, {0x27, 0x08, 0x00, 0x00, 0x10, 0x02}, 0x2708, 0x2400, 0x7ffa, {{A0, 0x1802}}, 0, 0, 0},
    /* CHK.W #$0010,D0 (0100 000 110 111 100 = $41BC): the extension word makes the
     * instruction four bytes, so the stacked PC is $1004. D0.W $FFFF = -1 traps
     * with N set, SR $2700 -> $2708. */
    {"chk #imm", {0x41bc, 0x0010}, 0x2700, 0x8000, 0x18, 0x2400, {{D0, 0xffff}}, {{0}},
     0x7ffa, {0x27, 0x08, 0x00, 0x00, 0x10, 0x04}, 0x2708, 0x2400, 0x7ffa, {{0}}, 0, 0, 0},
    /* DIVU.W D1,D0 ($80C1) with D1.W 0: vector 5, slot $14. The manual clears C
     * and leaves X unaffected. The profile preserves undefined N, Z and V.
     * SR $2715 stacks as $2714; stacked PC $1002. */
    {"divu by zero", {0x80c1}, 0x2715, 0x8000, 0x14, 0x2500, {{D1, 0x55660000}}, {{0}},
     0x7ffa, {0x27, 0x14, 0x00, 0x00, 0x10, 0x02}, 0x2714, 0x2500, 0x7ffa, {{0}}, 0, 0, 0},
    /* DIVS.W #0,D3 (1000 011 111 111 100 = $87FC): the immediate word makes the
     * instruction four bytes: stacked PC $1004. */
    {"divs #0", {0x87fc, 0x0000}, 0x2700, 0x8000, 0x14, 0x2500, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x04}, 0x2700, 0x2500, 0x7ffa, {{0}}, 0, 0, 0},
    /* DIVS.W D1,D0 ($81C1) with D1.W 0: vector 5, slot $14; C already clear,
     * D0 unchanged, stacked PC $1002. */
    {"divs by zero", {0x81c1}, 0x2700, 0x8000, 0x14, 0x2500, {{D1, 0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x2500, 0x7ffa, {{0}}, 0, 0, 0},
    /* DIVS.W (A0)+,D3 ($87D8) with a zero word at $1800: the post-increment stays
     * applied (A0 = $1802) and the stacked PC is $1002. */
    {"divs (a0)+ zero", {0x87d8}, 0x2700, 0x8000, 0x14, 0x2500, {{0}}, {{0x1800, 2, 0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x02}, 0x2700, 0x2500, 0x7ffa, {{A0, 0x1802}}, 0, 0, 0},
    /* User and supervisor mode. The columns after the registers are the stack
     * pointer of the mode not in use before and after (the USP while the machine
     * runs in supervisor mode, the supervisor pointer in user mode) and whether
     * the CPU ends up stopped.
     *
     * ANDI #$DFFF,SR ($027C $DFFF) from SR $2700: $2700 & $DFFF = $0700 clears S,
     * so the machine drops to user mode and A7 becomes the user pointer: A7 $8000
     * and the user pointer $7000 trade places. PC $1000+4 = $1004. */
    {"andi to sr drops to user mode", {0x027c, 0xdfff}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x0700, 0x1004, 0x7000, {{0}}, 0x7000, 0x8000, 0},
    /* TRAP #1 from user mode (SR $0004, A7 is the user pointer $7000, the
     * supervisor pointer is $9000): vector 33, slot $84 holds $2000. The frame
     * goes to the supervisor stack: $9000-6 = $8FFA holds SR $0004 then PC
     * $1002. SR becomes $2004 (S set, Z kept); the user pointer $7000 is saved. */
    {"trap #1 from user mode", {0x4e41}, 0x0004, 0x7000, 0x84, 0x2000, {{0}}, {{0}},
     0x8ffa, {0x00, 0x04, 0x00, 0x00, 0x10, 0x02}, 0x2004, 0x2000, 0x8ffa, {{0}}, 0x9000, 0x7000, 0},
    /* RTE in supervisor mode (SR $2700, A7 $8FFA) pops SR $0004 and PC $1002 from
     * the frame above, then the supervisor pointer is $8FFA+6 = $9000 and A7
     * becomes the saved user pointer $7000. */
    {"rte returns to user mode", {0x4e73}, 0x2700, 0x8ffa, 0, 0, {{0}},
     {{0x8ffa, 2, 0x0004}, {0x8ffc, 4, 0x00001002}},
     0, {0}, 0x0004, 0x1002, 0x7000, {{0}}, 0x7000, 0x9000, 0},
    /* RTE to a supervisor-mode SR keeps both pointers: SR $2711 restores with S
     * still set. */
    {"rte stays in supervisor mode", {0x4e73}, 0x2700, 0x8ffa, 0, 0, {{0}},
     {{0x8ffa, 2, 0x2711}, {0x8ffc, 4, 0x00001800}},
     0, {0}, 0x2711, 0x1800, 0x9000, {{0}}, 0x7000, 0x7000, 0},
    /* MOVE A1,USP ($4E61): the user pointer takes A1 = $1900. */
    {"move a1 to usp", {0x4e61}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2700, 0x1002, 0x8000, {{0}}, 0x7000, 0x1900, 0},
    /* MOVE USP,A2 ($4E6A): A2 takes the user pointer $7000. */
    {"move usp to a2", {0x4e6a}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2700, 0x1002, 0x8000, {{A2, 0x7000}}, 0x7000, 0x7000, 0},
    /* In supervisor mode A7 is the supervisor pointer: MOVE A7,USP ($4E67) stores
     * $8000 and MOVE USP,A7 ($4E6F) loads A7 from the user pointer. */
    {"move a7 to usp", {0x4e67}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2700, 0x1002, 0x8000, {{0}}, 0x7000, 0x8000, 0},
    {"move usp to a7", {0x4e6f}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2700, 0x1002, 0x7000, {{0}}, 0x7000, 0x7000, 0},
    /* ORI #$0400,SR ($007C): $2300 | $0400 = $2700. EORI #$2000,SR ($0A7C): $2700 ^
     * $2000 = $0700 drops to user mode. */
    {"ori to sr", {0x007c, 0x0400}, 0x2300, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2700, 0x1004, 0x8000, {{0}}, 0x7000, 0x7000, 0},
    {"eori to sr toggles s", {0x0a7c, 0x2000}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x0700, 0x1004, 0x7000, {{0}}, 0x7000, 0x8000, 0},
    /* Privileged words in user mode (SR $0004, user pointer $7000, supervisor
     * pointer $9000): vector 8, slot $20, stacked PC is the instruction address
     * $1000 (not $1002), nothing else changes. MOVE D0,SR ($46C0) would load D0,
     * RESET ($4E70) is not implemented in supervisor mode; both violate first. */
    {"move d0 to sr in user mode", {0x46c0}, 0x0004, 0x7000, 0x20, 0x2000, {{0}}, {{0}},
     0x8ffa, {0x00, 0x04, 0x00, 0x00, 0x10, 0x00}, 0x2004, 0x2000, 0x8ffa, {{0}}, 0x9000, 0x7000, 0},
    {"reset in user mode", {0x4e70}, 0x0004, 0x7000, 0x20, 0x2000, {{0}}, {{0}},
     0x8ffa, {0x00, 0x04, 0x00, 0x00, 0x10, 0x00}, 0x2004, 0x2000, 0x8ffa, {{0}}, 0x9000, 0x7000, 0},
    /* MOVE D0,SR ($46C0) with D0.W $0004 from SR $2700: SR $0004 clears S, so the
     * stacks trade places: A7 $8000 and the user pointer $7000 swap. */
    {"move d0 to sr drops to user mode", {0x46c0}, 0x2700, 0x8000, 0, 0, {{D0, 4}}, {{0}},
     0, {0}, 0x0004, 0x1002, 0x7000, {{D0, 4}}, 0x7000, 0x8000, 0},
    /* MOVE #$2000,SR ($46FC $2000): S stays set, the pointers stay. PC $1004. */
    {"move #imm to sr keeps s", {0x46fc, 0x2000}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x2000, 0x1004, 0x8000, {{0}}, 0x7000, 0x7000, 0},
    /* MOVE (A0),SR ($46D0): the word at $1800 is $3AF5. The unimplemented bits
     * read as zero: $3AF5 & $A71F = $2215 (S set, mask 2, X C Z flags $15). */
    {"move (a0) to sr masks the unused bits", {0x46d0}, 0x2700, 0x8000, 0, 0, {{0}}, {{0x1800, 2, 0x3af5}},
     0, {0}, 0x2215, 0x1002, 0x8000, {{0}}, 0x7000, 0x7000, 0},
    /* MOVE SR,D0 ($40C0) in user mode with SR $0015: not privileged. The low word
     * of D0 becomes $0015 and the upper word $1122 stays. */
    {"move sr to d0 in user mode", {0x40c0}, 0x0015, 0x7000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x0015, 0x1002, 0x7000, {{D0, 0x11220015}}, 0x9000, 0x9000, 0},
    /* MOVE SR,(A0) ($40D0) writes the word $2711 at $1800. */
    {"move sr to (a0)", {0x40d0}, 0x2711, 0x8000, 0, 0, {{0}}, {{0}},
     0x1800, {0x27, 0x11, 0, 0, 0, 0}, 0x2711, 0x1002, 0x8000, {{0}}, 0x7000, 0x7000, 0},
    /* MOVE SR,-(A7) ($40E7) in supervisor mode pushes at A7-2 = $7FFE. */
    {"move sr to -(a7)", {0x40e7}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0x7ffe, {0x27, 0x00, 0, 0, 0, 0}, 0x2700, 0x1002, 0x7ffe, {{0}}, 0x7000, 0x7000, 0},
    /* STOP #$0004 ($4E72 $0004) in supervisor mode: SR $0004 is user mode, so the
     * stacks trade places, PC is $1004 and the CPU is stopped. */
    {"stop into user mode", {0x4e72, 0x0004}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     0, {0}, 0x0004, 0x1004, 0x7000, {{0}}, 0x7000, 0x8000, 1},
    /* A frame that overlaps the vector slot is read back as pushed: the manual
     * pushes before it fetches the handler. TRAP #0 (slot $80) from user mode,
     * supervisor pointer $86, so the frame is $80..$85 and its first four bytes
     * (SR $0004, PC high word $0000) are the vector: handler $00040000. */
    {"frame over the vector slot", {0x4e40}, 0x0004, 0x7000, 0x80, 0x2000, {{0}}, {{0}},
     0x80, {0x00, 0x04, 0x00, 0x00, 0x10, 0x02}, 0x2004, 0x40000, 0x80, {{0}}, 0x86, 0x7000, 0},
    /* Line-A word $A000 in supervisor mode (SR $2700, A7 $8000): vector 10, slot
     * 10*4 = $28. The stacked PC is the address of the word itself, $1000, not
     * the next word: frame $7FFA = 27 00 00 00 10 00. */
    {"line-a", {0xa000}, 0x2700, 0x8000, 0x28, 0x2000, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2700, 0x2000, 0x7ffa, {{0}}, 0, 0, 0},
    /* Line-F word $F000: vector 11, slot $2C. */
    {"line-f", {0xf000}, 0x2700, 0x8000, 0x2c, 0x2000, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2700, 0x2000, 0x7ffa, {{0}}, 0, 0, 0},
    /* ILLEGAL $4AFC: vector 4, slot $10, the address of the word is stacked. */
    {"illegal 4afc", {0x4afc}, 0x2700, 0x8000, 0x10, 0x2000, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2700, 0x2000, 0x7ffa, {{0}}, 0, 0, 0},
    /* The same three words from user mode (SR $0004, user pointer $7000,
     * supervisor pointer $9000): the frame goes below $9000 at $8FFA with the
     * status register as it was ($0004), and SR becomes $2004. */
    {"line-a in user mode", {0xa000}, 0x0004, 0x7000, 0x28, 0x2000, {{0}}, {{0}},
     0x8ffa, {0x00, 0x04, 0x00, 0x00, 0x10, 0x00}, 0x2004, 0x2000, 0x8ffa, {{0}}, 0x9000, 0x7000, 0},
    {"line-f in user mode", {0xf000}, 0x0004, 0x7000, 0x2c, 0x2000, {{0}}, {{0}},
     0x8ffa, {0x00, 0x04, 0x00, 0x00, 0x10, 0x00}, 0x2004, 0x2000, 0x8ffa, {{0}}, 0x9000, 0x7000, 0},
    {"illegal 4afc in user mode", {0x4afc}, 0x0004, 0x7000, 0x10, 0x2000, {{0}}, {{0}},
     0x8ffa, {0x00, 0x04, 0x00, 0x00, 0x10, 0x00}, 0x2004, 0x2000, 0x8ffa, {{0}}, 0x9000, 0x7000, 0},
    /* MOVE SR,A0 ($40C8) and MOVE SR,#imm ($40FC $0000) are no instructions of the
     * MC68000: the destination is not data alterable. They raise the Illegal
     * Instruction vector 4 (slot $10) with the word's own address stacked. */
    {"move sr to an", {0x40c8}, 0x2700, 0x8000, 0x10, 0x2000, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2700, 0x2000, 0x7ffa, {{0}}, 0, 0, 0},
    {"move sr to #imm", {0x40fc, 0x0000}, 0x2700, 0x8000, 0x10, 0x2000, {{0}}, {{0}},
     0x7ffa, {0x27, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2700, 0x2000, 0x7ffa, {{0}}, 0, 0, 0},
};

/* Delivery failures. Fault_address is the stack pointer for a stack failure and
 * the handler address for a handler failure. */
static const xfail xfails[] = {
    {"trap odd A7", {0x4e43}, 0x2700, 0x8001, 0x8c, 0x2000, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001, 0},
    {"trap A7 below 6", {0x4e43}, 0x2700, 4, 0x8c, 0x2000, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 4, 0},
    {"trap frame crosses the arena end", {0x4e43}, 0x2700, 0x200002, 0x8c, 0x2000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x200002, 0},
    {"trap frame on a device", {0x4e43}, 0x2700, 0x00f00100, 0x8c, 0x2000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x00f00100, 0},
    {"trap odd handler", {0x4e43}, 0x2700, 0x8000, 0x8c, 0x2001, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2001, 0},
    {"trap handler at the arena end", {0x4e43}, 0x2700, 0x8000, 0x8c, 0x200000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x200000, 0},
    {"trap handler last byte", {0x4e43}, 0x2700, 0x8000, 0x8c, 0x1fffff, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x1fffff, 0},
    /* One case per condition class, with an odd A7 and with an odd handler. */
    {"trapv odd A7", {0x4e76}, 0x2702, 0x8001, 0x1c, 0x2300, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001, 0},
    {"trapv odd handler", {0x4e76}, 0x2702, 0x8000, 0x1c, 0x2301, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2301, 0},
    {"chk odd A7", {0x4181}, 0x2700, 0x8001, 0x18, 0x2400, {{D0, 0xffff}, {D1, 5}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x8001, 0},
    {"chk odd handler", {0x4181}, 0x2700, 0x8000, 0x18, 0x2401, {{D0, 0xffff}, {D1, 5}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x2401, 0},
    {"divu odd A7", {0x80c1}, 0x2700, 0x8001, 0x14, 0x2500, {{D1, 0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001, 0},
    {"divu odd handler", {0x80c1}, 0x2700, 0x8000, 0x14, 0x2501, {{D1, 0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2501, 0},
    {"divs odd A7", {0x87fc, 0}, 0x2700, 0x8001, 0x14, 0x2500, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x8001, 0},
    {"divs odd handler", {0x87fc, 0}, 0x2700, 0x8000, 0x14, 0x2501, {{0}}, {{0}}, JW_FAULT_EXCEPTION_DELIVERY, 0x2501, 0},
    /* A bad operand address stays the unchanged address fault: no exception. */
    {"chk odd operand", {0x4190}, 0x2700, 0x8000, 0x18, 0x2400, {{A0, 0x1801}, {D0, 0xffff}}, {{0}},
     JW_FAULT_ADDRESS, 0x1801, 0},
    /* The frame goes to the supervisor stack, so a bad supervisor pointer fails a
     * delivery from user mode, and the failed step has not swapped the stacks. */
    {"trap from user mode, odd supervisor stack", {0x4e41}, 0x0004, 0x7000, 0x84, 0x2000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x9001, 0x9001},
    {"trap from user mode, odd handler", {0x4e41}, 0x0004, 0x7000, 0x84, 0x2001, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x2001, 0x9000},
    {"privilege violation, supervisor stack below 6", {0x46c0}, 0x0004, 0x7000, 0x20, 0x2000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 4, 4},
    /* A line-A word whose slot holds an odd handler fails delivery. */
    {"line-a odd handler", {0xa000}, 0x2700, 0x8000, 0x28, 0x2001, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x2001, 0},
    /* A restored or built status register with T set is refused and nothing moves. */
    {"ori to sr sets trace", {0x007c, 0x8000}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     JW_FAULT_STATUS, 0x1000, 0x7000},
    {"eori to sr sets trace", {0x0a7c, 0x8000}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     JW_FAULT_STATUS, 0x1000, 0x7000},
    {"rte restores trace", {0x4e73}, 0x2700, 0x8000, 0, 0, {{0}}, {{0x8000, 2, 0xa700}, {0x8002, 4, 0x1002}},
     JW_FAULT_STATUS, 0x8000, 0x7000},
    {"rte restores a reserved bit", {0x4e73}, 0x2700, 0x8000, 0, 0, {{0}}, {{0x8000, 2, 0x2800}, {0x8002, 4, 0x1002}},
     JW_FAULT_STATUS, 0x8000, 0x7000},
    {"rte to an odd pc", {0x4e73}, 0x2700, 0x8000, 0, 0, {{0}}, {{0x8000, 2, 0x2700}, {0x8002, 4, 0x1001}},
     JW_FAULT_ADDRESS, 0x1001, 0x7000},
    /* The word at $1800 is $A71F, trace set: refused, and the operand address is
     * the failing address. */
    {"move (a0) to sr sets trace", {0x46d0}, 0x2700, 0x8000, 0, 0, {{0}}, {{0x1800, 2, 0xa71f}},
     JW_FAULT_STATUS, 0x1800, 0x7000},
    {"move d0 to sr sets trace", {0x46c0}, 0x2700, 0x8000, 0, 0, {{D0, 0x8000}}, {{0}},
     JW_FAULT_STATUS, 0x1000, 0x7000},
    {"stop sets trace", {0x4e72, 0x8000}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     JW_FAULT_STATUS, 0x1000, 0x7000},
    /* RESET stays unsupported in supervisor mode. */
    {"reset in supervisor mode", {0x4e70}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     JW_FAULT_UNSUPPORTED_OPCODE, 0x1000, 0x7000},
    /* MOVE SR to an odd address is an address fault and writes nothing. */
    {"move sr to an odd address", {0x40d0}, 0x2700, 0x8000, 0, 0, {{A0, 0x1801}}, {{0}},
     JW_FAULT_ADDRESS, 0x1801, 0x7000},
    /* Group-0 delivery is gated on the profile id, not the exceptions flag this
     * profile also carries: an odd supervisor stack on RTE stays the unchanged
     * address fault here and must not become a delivery. */
    {"rte odd ssp", {0x4e73}, 0x2700, 0x8001, 0, 0, {{0}}, {{0}},
     JW_FAULT_ADDRESS, 0x8001, 0},
};

/* Profile 5 address-error rows. A delivered odd width>1 data access stages the
 * 14-byte group-0 frame of MC68000UM Fig. 6-7 (status word, access address,
 * instruction register, stacked SR, stacked PC), retires one instruction and
 * records no fault. The frame is at A7-14 and every byte below is written from
 * the manual rule, never taken from a run. */
typedef struct {
    const char *name;
    uint16_t words[4];
    uint32_t sr, a7;
    uint32_t slot, handler;        /* vector slot address and the handler stored there; zero slot stores nothing */
    reg_value regs[4];             /* changes to the base state before the step */
    ram_value ram[2];
    uint32_t frame;                /* address of the expected frame, zero for none */
    uint8_t bytes[14];             /* the expected group-0 frame */
    uint32_t sr_after, pc_after, a7_after;
    reg_value regs_after[4];       /* registers the step changes */
    uint32_t inactive, inactive_after;   /* the stack pointer of the mode not in use, before and after */
    int stopped_after;
} aerr_row;

/* A profile-5 access that keeps the address fault. `pc` zero means $1000. An odd
 * instruction fetch faults before any instruction word is fetched, so its
 * `opcode_valid` is 0 and no word is stored at `pc`. */
typedef struct {
    const char *name;
    uint16_t words[4];
    uint32_t sr, a7;
    uint32_t slot, handler;
    reg_value regs[4];
    ram_value ram[2];
    jw_fault fault;
    uint32_t address;              /* expected fault_address */
    uint32_t inactive;             /* the stack pointer of the mode not in use */
    uint32_t pc;                   /* zero means $1000 */
    int opcode_valid;
} aerr_fail;

/* One step of `r` on profile 5 must retire exactly one instruction, record no
 * fault and leave exactly the machine the row states. */
static inline int run_aerr_row(jw_machine *m, jw_machine *expected, const aerr_row *r)
{
    jw_advance_result result;
    unsigned i;
    xrow_setup(m, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, r->words, r->sr, r->a7, r->slot, r->handler,
               r->regs, r->ram);
    m->state.inactive_sp = r->inactive;
    memcpy(expected, m, sizeof(*expected));
    for (i = 0; i < 4 && r->regs_after[i].reg; ++i)
        *register_field(&expected->state, r->regs_after[i].reg) = r->regs_after[i].value;
    if (r->frame) memcpy(expected->ram + r->frame, r->bytes, 14);
    expected->state.sr = r->sr_after;
    expected->state.pc = r->pc_after;
    expected->state.sp = r->a7_after;
    expected->state.inactive_sp = r->inactive_after;
    expected->state.stopped = (uint32_t)r->stopped_after;
    memcpy(expected->state.pads, pressed.pads, sizeof(expected->state.pads));
    ++expected->state.total_steps;
    ++expected->state.retired_instructions;
    ++expected->state.virtual_ticks;
    CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK && result.retired_instructions == 1);
    CHECK(m->state.fault == JW_FAULT_NONE);
    CHECK(same_machine(m, expected));
    return 0;
}

static inline int run_aerr_fail(jw_machine *m, jw_machine *before, const aerr_fail *f)
{
    xrow_setup(m, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, f->words, f->sr, f->a7, f->slot, f->handler,
               f->regs, f->ram);
    m->state.inactive_sp = f->inactive;
    if (f->pc) {
        m->state.pc = f->pc;
        if (f->opcode_valid) store(m, f->pc, 2, f->words[0]);
    }
    CHECK(!failed_atomic(m, before, f->fault));
    CHECK(m->state.fault_address == f->address);
    CHECK(m->state.fault_opcode_valid == (uint32_t)f->opcode_valid);
    if (f->opcode_valid) CHECK(m->state.fault_opcode == f->words[0]);
    return 0;
}

/* Profile-5 address-error rows. Instruction at $1000, A7 $8000, SR $2700
 * unless stated; slot $C holds the even handler $2000, so the frame is at
 * $7FF2. All rows are supervisor data accesses (FC=5) except the user-mode row
 * (stacked SR S clear, FC=1). */
static const aerr_row aerr_rows[] = {
    /* Measured odd long MOVEM.L d16(A4),regs (0100 1100 1110 1100): mask bit 1
     * is D1; the displacement 1 makes the effective address $1801. The decode
     * consumed the displacement and the mask, so the stacked PC is $1006. The
     * first transfer is refused before D1 changes. Status word $0015: R/W=1
     * (read), I/N=0, FC=5. */
    {"odd long movem read", {0x4cec, 0x0001, 0x0002}, 0x2700, 0x8000, 0x0c, 0x2000, {{A4, 0x1800}}, {{0}},
     0x7ff2, {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0x4c, 0xec, 0x27, 0x00, 0x00, 0x00, 0x10, 0x06},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Odd word MOVEM.W (0x4cac): the same shape at width 2, instruction
     * register $4CAC. */
    {"odd word movem read", {0x4cac, 0x0001, 0x0002}, 0x2700, 0x8000, 0x0c, 0x2000, {{A4, 0x1800}}, {{0}},
     0x7ff2, {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0x4c, 0xac, 0x27, 0x00, 0x00, 0x00, 0x10, 0x06},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Odd long read MOVE.L (A0),D1 ($2210): no extension words, so the stacked
     * PC is $1002. D1 keeps its base value. */
    {"odd long read", {0x2210}, 0x2700, 0x8000, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     0x7ff2, {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0x22, 0x10, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Odd CHK.W (A0),D0 ($4190): jw_exception_step's operand path reads the
     * bound word through jw_bus_read, so a profile-5 odd operand read delivers
     * the vector-3 frame. CHK computes its flags only after a successful read,
     * so D0 keeps its base value. */
    {"odd chk operand", {0x4190}, 0x2700, 0x8000, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     0x7ff2, {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0x41, 0x90, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Odd long write MOVE.L D0,(A0) ($2080): R/W=0 and FC=5 make the status
     * word $0005. */
    {"odd long write", {0x2080}, 0x2700, 0x8000, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     0x7ff2, {0x00, 0x05, 0x00, 0x00, 0x18, 0x01, 0x20, 0x80, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Odd long write MOVE.L D0,-(A0) ($2100): the predecrement stages A0 as
     * $1801 in the candidate before the refused write at $1801. The group-0
     * frame is built from the pre-instruction state, so A0 keeps $1805; a frame
     * built from the decode candidate would leave A0 at $1801 and fail here.
     * R/W=0 and FC=5 make the status word $0005. */
    {"odd long write, predecrement", {0x2100}, 0x2700, 0x8000, 0x0c, 0x2000, {{A0, 0x1805}}, {{0}},
     0x7ff2, {0x00, 0x05, 0x00, 0x00, 0x18, 0x01, 0x21, 0x00, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Odd long read-modify-write ADD.L D0,(A0) ($D190): the destination read
     * goes through jw_op_read, so this row fails if that helper stops recording
     * the refused access kind. R/W=1 and FC=5 make the status word $0015. */
    {"odd long add read-modify-write", {0xd190}, 0x2700, 0x8000, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     0x7ff2, {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0xd1, 0x90, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Odd long write CLR.L (A0)+ ($4298): the staged write goes through
     * jw_op_write, so this row fails if that helper stops recording the kind.
     * The postincrement also stages A0 as $1805 in the candidate; the frame is
     * built from the pre-instruction state, so A0 keeps $1801. R/W=0 and FC=5
     * make the status word $0005. */
    {"odd long clear postincrement", {0x4298}, 0x2700, 0x8000, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     0x7ff2, {0x00, 0x05, 0x00, 0x00, 0x18, 0x01, 0x42, 0x98, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* User-mode odd read MOVE.L (A0),D0 ($2010): SR $0004 has S clear, so FC=1
     * and R/W=1 give the status word $0011. The frame goes on the supervisor
     * stack $9000-14 = $8FF2; the user pointer $7000 is banked and the entry SR
     * is $2004. */
    {"user-mode odd read", {0x2010}, 0x0004, 0x7000, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     0x8ff2, {0x00, 0x11, 0x00, 0x00, 0x18, 0x01, 0x20, 0x10, 0x00, 0x04, 0x00, 0x00, 0x10, 0x02},
     0x2004, 0x2000, 0x8ff2, {{0}}, 0x9000, 0x7000, 0},
    /* Empty register list MOVEM.L (0x4cec, mask 0): no transfer is attempted,
     * so even at an odd effective address it is a legal instruction with no
     * frame and no fault. */
    {"empty movem list", {0x4cec, 0x0001, 0x0000}, 0x2700, 0x8000, 0, 0, {{A4, 0x1800}}, {{0}},
     0, {0}, 0x2700, 0x1006, 0x8000, {{0}}, 0, 0, 0},
    /* Odd byte MOVE.B (A0),D0 ($1010): a byte access is legal at any address,
     * so no vector 3. The byte at $1801 is zero: D0 becomes $11223300 and Z is
     * set, SR $2704. */
    {"odd byte is legal", {0x1010}, 0x2700, 0x8000, 0, 0, {{A0, 0x1801}}, {{0}},
     0, {0}, 0x2704, 0x1002, 0x8000, {{D0, 0x11223300}}, 0, 0, 0},
    /* Boundary: the highest odd address below the arena delivers; the access
     * address is $001FFFFF. */
    {"odd address at the arena edge", {0x2010}, 0x2700, 0x8000, 0x0c, 0x2000, {{A0, 0x1fffff}}, {{0}},
     0x7ff2, {0x00, 0x15, 0x00, 0x1f, 0xff, 0xff, 0x20, 0x10, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0x7ff2, {{0}}, 0, 0, 0},
    /* Boundary: an even in-RAM address reads RAM (zero) and takes no vector 3;
     * Z is set. */
    {"even address reads ram", {0x2010}, 0x2700, 0x8000, 0, 0, {{A0, 0xfffe}}, {{0}},
     0, {0}, 0x2704, 0x1002, 0x8000, {{D0, 0}}, 0, 0, 0},
    /* The frame overlaps vector slot 3: the manual pushes the frame before it
     * reads the vector (MC68000UM section 6.3.9.1), so the handler is taken
     * from the pushed bytes. A7 $1a puts the 14-byte frame at $0c, exactly slot
     * 3; the handler is the status word $0015 then the access-address high word
     * $0000, so the PC after delivery is $00150000. The 14 bytes at $0c read
     * back as pushed and A7 ends at $0000000c. */
    {"frame over vector slot 3", {0x2210}, 0x2700, 0x1a, 0, 0, {{A0, 0x1801}}, {{0}},
     0x0c, {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0x22, 0x10, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x00150000, 0x0c, {{0}}, 0, 0, 0},
    /* SSP boundary: an even SSP of $1000 leaves exactly 14 bytes below it, the
     * smallest successful group-0 frame. The frame at $0FF2 is the same
     * measured odd long read. */
    {"ssp exactly 14 bytes", {0x2210}, 0x2700, 0x1000, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     0xff2, {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0x22, 0x10, 0x27, 0x00, 0x00, 0x00, 0x10, 0x02},
     0x2700, 0x2000, 0xff2, {{0}}, 0, 0, 0},
};

/* Access failures on profile 5 that keep the address fault: an odd instruction
 * fetch is not a data access, and an even out-of-RAM or odd device access is
 * outside the conversion's RAM/parity predicate. */
static const aerr_fail aerr_fails[] = {
    /* JMP (An) and JSR (An) set the program counter without checking the
     * target's parity, so a direct JMP (A0) at $1000 would retire and fault only
     * on the following step. This row places the program counter at the odd
     * address directly rather than claiming a one-step JMP. No instruction word
     * is fetched, so fault_opcode_valid is 0. */
    {"odd instruction fetch", {0}, 0x2700, 0x8000, 0, 0, {{0}}, {{0}},
     JW_FAULT_ADDRESS, 0x1801, 0, 0x1801, 0},
    /* MOVE.L (A0),D0 at $200000: even, but at the arena end, so the address
     * fault is kept. */
    {"out-of-ram even read", {0x2010}, 0x2700, 0x8000, 0, 0, {{A0, 0x200000}}, {{0}},
     JW_FAULT_ADDRESS, 0x200000, 0, 0, 1},
    /* MOVE.W D0,(A0) at $00F03001: an odd device write, outside the arena. The
     * diagnostic handoff ROM begins at $00800000, at or above the arena, so its
     * accesses stay faults by the same RAM bound. */
    {"odd device write", {0x3080}, 0x2700, 0x8000, 0, 0, {{A0, 0x00f03001}}, {{0}},
     JW_FAULT_ADDRESS, 0x00f03001, 0, 0, 1},
    /* AERR-03 delivery refusals. A measured odd long read converts to vector 3,
     * then the entry refuses atomically: an odd stack pointer, a stack pointer
     * below the 14-byte frame, a stack pointer inside [6,14), an odd handler and
     * an out-of-RAM handler. Each leaves the machine unchanged but the fault
     * record. A failed vector-3 delivery during conversion is the double fault;
     * the hardware halt is unmodeled, so the delivery fault is the stated
     * policy. */
    {"aerr odd ssp", {0x2210}, 0x2700, 0x8001, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x8001, 0, 0, 1},
    {"aerr ssp below the frame", {0x2210}, 0x2700, 0x000006, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 6, 0, 0, 1},
    /* The old six-byte check would have accepted sp 8 (8 >= 6); the group-0 path
     * requires 14 bytes, so no partial six-byte frame commits. */
    {"aerr ssp inside [6,14)", {0x2210}, 0x2700, 0x000008, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 8, 0, 0, 1},
    {"aerr odd handler", {0x2210}, 0x2700, 0x8000, 0x0c, 0x2001, {{A0, 0x1801}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x2001, 0, 0, 1},
    /* One byte short: an even SSP of $0C has only 12 bytes below it, so the
     * group-0 frame cannot be staged. The old six-byte check would have
     * accepted it. */
    {"aerr ssp 12 bytes", {0x2210}, 0x2700, 0x00000c, 0x0c, 0x2000, {{A0, 0x1801}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x00000c, 0, 0, 1},
    {"aerr handler out of ram", {0x2210}, 0x2700, 0x8000, 0x0c, 0x200000, {{A0, 0x1801}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x200000, 0, 0, 1},
    /* RTE reads its six-byte frame as a data access, so a profile-5 RTE at an
     * odd SSP converts to vector 3 and then refuses the group-0 delivery
     * atomically: the double fault keeps the delivery fault and changes nothing
     * but the fault record. */
    {"rte odd ssp", {0x4e73}, 0x2700, 0x8001, 0x0c, 0x2000, {{0}}, {{0}},
     JW_FAULT_EXCEPTION_DELIVERY, 0x8001, 0, 0, 1},
};

/* The same words on every profile. A profile 1 to 3 machine has no exceptions: a
 * word that raises one on profile 4 faults as an unsupported opcode, or for a
 * zero divisor on profiles 2 and 3 as a divide by zero, at the instruction
 * address, with the machine otherwise unchanged. JW_FAULT_NONE means the word
 * executes as the profile 4 row says (TRAPV with V clear is a no-operation on
 * profiles 2 and 3). */
typedef struct { const char *row; jw_fault profile1, profile23; } xrefusal;
static const xrefusal xrefusals[] = {
    {"trap #3", JW_FAULT_UNSUPPORTED_OPCODE, JW_FAULT_UNSUPPORTED_OPCODE},
    {"trapv V set", JW_FAULT_UNSUPPORTED_OPCODE, JW_FAULT_UNSUPPORTED_OPCODE},
    {"trapv V clear", JW_FAULT_UNSUPPORTED_OPCODE, JW_FAULT_NONE},
    {"chk below zero", JW_FAULT_UNSUPPORTED_OPCODE, JW_FAULT_UNSUPPORTED_OPCODE},
    {"divu by zero", JW_FAULT_UNSUPPORTED_OPCODE, JW_FAULT_DIVIDE_BY_ZERO},
    {"divs by zero", JW_FAULT_UNSUPPORTED_OPCODE, JW_FAULT_DIVIDE_BY_ZERO},
};
/* The plain illegal word, a line-A word and a line-F word fault as unsupported
 * on profiles 1 to 3; their profile 4 behavior is not asserted here. */
static const uint16_t xillegal[] = {0x4afc, 0xa000, 0xf000};

/* MOVE SR to an address register and MOVE SR to an immediate are not words of
 * any profile (neither is a data-alterable destination): profiles 1 to 3 keep
 * their unsupported fault. */
static const uint16_t xmove_sr_refused[] = {0x40c8, 0x40fc};


/* The words profile 4 accepts beyond profile 2, one row per instruction form (561
 * words: TRAP 16, CHK.W 424, MOVE from SR 50, MOVE to SR 52 besides the
 * immediate form profile 2 already runs, MOVE USP 16, and ANDI, ORI and EORI to
 * SR 3). FORM_VECTOR marks a row some hand row of this file executes; FORM_CORPUS
 * marks a row that equals a pair of the exceptions slice with a pinned count above
 * zero (the breadth audit checks both directions).
 * The mask and value pairs are written from the instruction pages of the manual
 * (fixed bits and the data or data-alterable addressing modes). */
static const breadth_form p4_added_rows[] = {
    {"trap #n", 0xfff0, 0x4e40, 1, "PRM TRAP; vectors 32 to 47", FORM_CORPUS | FORM_VECTOR},
    {"chkw Dn,Dn", 0xf1f8, 0x4180, 1, "PRM CHK", FORM_CORPUS | FORM_VECTOR},
    {"chkw (An),Dn", 0xf1f8, 0x4190, 1, "PRM CHK", FORM_CORPUS},
    {"chkw (An)+,Dn", 0xf1f8, 0x4198, 1, "PRM CHK", FORM_CORPUS | FORM_VECTOR},
    {"chkw -(An),Dn", 0xf1f8, 0x41a0, 1, "PRM CHK", FORM_CORPUS},
    {"chkw d16(An),Dn", 0xf1f8, 0x41a8, 2, "PRM CHK", FORM_CORPUS},
    {"chkw d8(An,Xn),Dn", 0xf1f8, 0x41b0, 2, "PRM CHK", FORM_CORPUS},
    {"chkw abs.w,Dn", 0xf1ff, 0x41b8, 2, "PRM CHK", FORM_CORPUS},
    {"chkw abs.l,Dn", 0xf1ff, 0x41b9, 3, "PRM CHK", FORM_CORPUS},
    {"chkw d16(PC),Dn", 0xf1ff, 0x41ba, 2, "PRM CHK", FORM_CORPUS},
    {"chkw d8(PC,Xn),Dn", 0xf1ff, 0x41bb, 2, "PRM CHK", FORM_CORPUS},
    {"chkw #imm,Dn", 0xf1ff, 0x41bc, 2, "PRM CHK", FORM_CORPUS | FORM_VECTOR},
    {"movesr SR,Dn", 0xfff8, 0x40c0, 1, "PRM MOVE from SR", FORM_CORPUS | FORM_VECTOR},
    {"movesr SR,(An)", 0xfff8, 0x40d0, 1, "PRM MOVE from SR", FORM_CORPUS | FORM_VECTOR},
    {"movesr SR,(An)+", 0xfff8, 0x40d8, 1, "PRM MOVE from SR", FORM_CORPUS},
    {"movesr SR,-(An)", 0xfff8, 0x40e0, 1, "PRM MOVE from SR", FORM_CORPUS | FORM_VECTOR},
    {"movesr SR,d16(An)", 0xfff8, 0x40e8, 2, "PRM MOVE from SR", FORM_CORPUS},
    {"movesr SR,d8(An,Xn)", 0xfff8, 0x40f0, 2, "PRM MOVE from SR", FORM_CORPUS},
    {"movesr SR,abs.w", 0xffff, 0x40f8, 2, "PRM MOVE from SR", FORM_CORPUS},
    {"movesr SR,abs.l", 0xffff, 0x40f9, 3, "PRM MOVE from SR", FORM_CORPUS},
    {"movetosr Dn,SR", 0xfff8, 0x46c0, 1, "PRM MOVE to SR", FORM_CORPUS | FORM_VECTOR},
    {"movetosr (An),SR", 0xfff8, 0x46d0, 1, "PRM MOVE to SR", FORM_CORPUS | FORM_VECTOR},
    {"movetosr (An)+,SR", 0xfff8, 0x46d8, 1, "PRM MOVE to SR", FORM_CORPUS},
    {"movetosr -(An),SR", 0xfff8, 0x46e0, 1, "PRM MOVE to SR", FORM_CORPUS},
    {"movetosr d16(An),SR", 0xfff8, 0x46e8, 2, "PRM MOVE to SR", FORM_CORPUS},
    {"movetosr d8(An,Xn),SR", 0xfff8, 0x46f0, 2, "PRM MOVE to SR", FORM_CORPUS},
    {"movetosr abs.w,SR", 0xffff, 0x46f8, 2, "PRM MOVE to SR", FORM_CORPUS},
    {"movetosr abs.l,SR", 0xffff, 0x46f9, 3, "PRM MOVE to SR", FORM_CORPUS},
    {"movetosr d16(PC),SR", 0xffff, 0x46fa, 2, "PRM MOVE to SR", FORM_CORPUS},
    {"movetosr d8(PC,Xn),SR", 0xffff, 0x46fb, 2, "PRM MOVE to SR", FORM_CORPUS},
    {"moveusp An,USP", 0xfff8, 0x4e60, 1, "PRM MOVE USP", FORM_CORPUS | FORM_VECTOR},
    {"moveusp USP,An", 0xfff8, 0x4e68, 1, "PRM MOVE USP", FORM_CORPUS | FORM_VECTOR},
    {"andi #imm,SR", 0xffff, 0x027c, 2, "PRM ANDI to SR", FORM_CORPUS | FORM_VECTOR},
    {"ori #imm,SR", 0xffff, 0x007c, 2, "PRM ORI to SR", FORM_CORPUS | FORM_VECTOR},
    {"eori #imm,SR", 0xffff, 0x0a7c, 2, "PRM EORI to SR", FORM_CORPUS | FORM_VECTOR},
};
#define P4_ADDED_ROWS ((unsigned)(sizeof(p4_added_rows)/sizeof(p4_added_rows[0])))

/* Words outside the added forms whose behavior on profile 4 an exception changes
 * or can change: the line-A and line-F lines, TRAPV, and the privileged words
 * profile 2 already accepts or refuses. A row may match words of profiles 2 and
 * 3, never an added word. */
static const breadth_form p4_class_rows[] = {
    {"line-A", 0xf000, 0xa000, 1, "PRM table 8-2; vector 10", FORM_CORPUS | FORM_VECTOR},
    {"line-F", 0xf000, 0xf000, 1, "PRM table 8-2; vector 11", FORM_CORPUS | FORM_VECTOR},
    {"trapv", 0xffff, 0x4e76, 1, "PRM TRAPV; vector 7", FORM_CORPUS | FORM_VECTOR},
    {"reset", 0xffff, 0x4e70, 1, "PRM RESET; privileged", FORM_CORPUS | FORM_VECTOR},
    {"stop #imm", 0xffff, 0x4e72, 2, "PRM STOP; privileged", FORM_CORPUS | FORM_VECTOR},
    {"rte", 0xffff, 0x4e73, 1, "PRM RTE; privileged", FORM_CORPUS | FORM_VECTOR},
    {"move #imm,SR", 0xffff, 0x46fc, 2, "PRM MOVE to SR; privileged", FORM_CORPUS | FORM_VECTOR},
};
#define P4_CLASS_ROWS ((unsigned)(sizeof(p4_class_rows)/sizeof(p4_class_rows[0])))

static inline const xrow *find_xrow(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof(xrows)/sizeof(xrows[0]); ++i)
        if (!strcmp(xrows[i].name, name)) return &xrows[i];
    return NULL;
}

/* The three behaviors of each word side by side: profile 1, profiles 2 and 3,
 * and profile 4 (which must use the vector slot the row names). */
static inline int run_refusals(jw_machine *m, jw_machine *other)
{
    size_t i;
    uint32_t profile;
    for (i = 0; i < sizeof(xrefusals)/sizeof(xrefusals[0]); ++i) {
        const xrow *r = find_xrow(xrefusals[i].row);
        CHECK(r);
        for (profile = 1; profile <= 4; ++profile) {
            const jw_fault fault = profile == 1 ? xrefusals[i].profile1 : xrefusals[i].profile23;
            int failed;
            if (profile == 4 || fault == JW_FAULT_NONE) failed = run_xrow(m, other, r, profile);
            else {
                xfail f = {0};
                memcpy(f.words, r->words, sizeof(f.words));
                f.name = r->name; f.sr = r->sr; f.a7 = r->a7; f.slot = r->slot; f.handler = r->handler;
                memcpy(f.regs, r->regs, sizeof(f.regs));
                memcpy(f.ram, r->ram, sizeof(f.ram));
                f.fault = fault; f.address = 0x1000;
                failed = run_xfail(m, other, &f, profile);
            }
            if (failed) {
                fprintf(stderr, "refusal \"%s\" profile %lu\n", r->name, (unsigned long)profile);
                return 1;
            }
        }
    }
    for (i = 0; i < sizeof(xillegal)/sizeof(xillegal[0]); ++i)
        for (profile = 1; profile <= 3; ++profile) {
            xfail f = {0};
            f.name = "illegal word"; f.words[0] = xillegal[i]; f.sr = 0x2700; f.a7 = 0x8000;
            f.fault = JW_FAULT_UNSUPPORTED_OPCODE; f.address = 0x1000;
            if (run_xfail(m, other, &f, profile)) {
                fprintf(stderr, "illegal word %04x profile %lu\n", (unsigned)xillegal[i], (unsigned long)profile);
                return 1;
            }
        }
    for (i = 0; i < sizeof(xmove_sr_refused)/sizeof(xmove_sr_refused[0]); ++i)
        for (profile = 1; profile <= 3; ++profile) {
            xfail f = {0};
            f.name = "move sr to a non-alterable destination"; f.words[0] = xmove_sr_refused[i];
            f.sr = 0x2700; f.a7 = 0x8000;
            f.fault = JW_FAULT_UNSUPPORTED_OPCODE; f.address = 0x1000;
            if (run_xfail(m, other, &f, profile)) {
                fprintf(stderr, "move sr word %04x profile %lu\n", (unsigned)xmove_sr_refused[i], (unsigned long)profile);
                return 1;
            }
        }
    return 0;
}

#endif
