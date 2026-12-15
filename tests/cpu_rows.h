/* Shared machinery of the hand-derived vector executables: register and RAM
 * rows, the base state, atomic-failure checking and the row and failure runners.
 * Included by tests/test_cpu_pairs.c and tests/test_cpu_breadth.c. Every
 * function is static inline so a translation unit that omits one still builds. */
#ifndef JW_TEST_CPU_ROWS_H
#define JW_TEST_CPU_ROWS_H
#include "jaggywar/jaggywar.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef CHECK
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
#endif

/* Register names; zero ends a list. */
enum { D0 = 1, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5, A6, A7 };
/* What the diagnostic profile does with the same words. */
enum { SAME, OPCODE, STATUS };

typedef struct { uint8_t reg; uint32_t value; } reg_value;
typedef struct { uint32_t address; uint8_t width; uint32_t value; } ram_value;
typedef struct {
    const char *name;
    int diagnostic;
    uint16_t words[5];
    uint32_t sr, sr_after, pc_after;
    reg_value regs[2];             /* changes to the base state before the step */
    ram_value ram[16];
    reg_value regs_after[16];      /* everything the step changes */
    ram_value ram_after[16];
} row;

/* Base state of every row. The instruction is at $1000 and A7 is $8000. */
static const uint32_t base_d[8] = {0x11223344, 0x55667788, 0x99aabbcc, 0x00000003,
                                   0xddeeff00, 0x0000fffe, 0x80000000, 0x00008000};
static const uint32_t base_a[7] = {0x1800, 0x1900, 0x1a00, 0x1b00, 0x1c00, 0x1d00, 0x1e00};

/* Faults of the new forms. A part-way failure commits nothing and reports the
 * first failing address. */
typedef struct {
    const char *name;
    uint16_t words[3];
    reg_value regs[2];
    ram_value ram[1];
    uint32_t pc;                   /* zero means $1000 */
    jw_fault fault;
    uint32_t address;
} failure;

static inline uint32_t *register_field(jw_state *s, unsigned reg)
{
    if (reg <= D7) return &s->d[reg-D0];
    if (reg <= A6) return &s->a[reg-A0];
    return &s->sp;
}
static inline void store(jw_machine *m, uint32_t address, uint32_t width, uint32_t value)
{
    uint32_t i;
    for (i = 0; i < width; ++i) m->ram[address+i] = (uint8_t)(value >> (8*(width-1-i)));
}
static inline void set_up(jw_machine *m, uint32_t profile, const uint16_t *words, unsigned count, uint32_t sr)
{
    unsigned i;
    m->profile_id = profile;
    (void)jw_machine_reset(m);
    m->state.content = JW_LOADED;
    memcpy(m->state.d, base_d, sizeof(base_d));
    memcpy(m->state.a, base_a, sizeof(base_a));
    m->state.sp = 0x8000;
    m->state.pc = 0x1000;
    m->state.sr = sr;
    for (i = 0; i < count; ++i) store(m, 0x1000+2*i, 2, words[i]);
}
static const jw_input pressed = {{JW_PAD_A, JW_PAD_B}};
/* One step that must fault with `fault` and change nothing but the fault fields. */
static inline int failed_atomic(jw_machine *m, jw_machine *before, jw_fault fault)
{
    jw_advance_result r;
    memcpy(before, m, sizeof(*before));
    CHECK(jw_machine_advance(m, 1, &pressed, &r) == JW_GUEST_FAULT && !r.actual_steps);
    CHECK(m->state.fault == fault && m->state.fault_pc == before->state.pc);
    before->state.fault = m->state.fault;
    before->state.fault_pc = m->state.fault_pc;
    before->state.fault_address = m->state.fault_address;
    before->state.fault_opcode = m->state.fault_opcode;
    before->state.fault_opcode_valid = m->state.fault_opcode_valid;
    CHECK(same_machine(m, before));
    return 0;
}
static inline int run_row(jw_machine *m, jw_machine *expected, const row *r, uint32_t profile)
{
    jw_advance_result result;
    unsigned i;
    set_up(m, profile, r->words, 5, r->sr);
    for (i = 0; i < 2 && r->regs[i].reg; ++i) *register_field(&m->state, r->regs[i].reg) = r->regs[i].value;
    for (i = 0; i < 16 && r->ram[i].width; ++i) store(m, r->ram[i].address, r->ram[i].width, r->ram[i].value);
    if (profile == JW_PROFILE_DIAGNOSTIC_NTSC && r->diagnostic != SAME)
        return failed_atomic(m, expected, r->diagnostic == STATUS ? JW_FAULT_STATUS : JW_FAULT_UNSUPPORTED_OPCODE);
    memcpy(expected, m, sizeof(*expected));
    for (i = 0; i < 16 && r->regs_after[i].reg; ++i)
        *register_field(&expected->state, r->regs_after[i].reg) = r->regs_after[i].value;
    for (i = 0; i < 16 && r->ram_after[i].width; ++i)
        store(expected, r->ram_after[i].address, r->ram_after[i].width, r->ram_after[i].value);
    expected->state.sr = r->sr_after;
    expected->state.pc = r->pc_after;
    expected->state.stopped = r->words[0] == 0x4e72;
    memcpy(expected->state.pads, pressed.pads, sizeof(expected->state.pads));
    ++expected->state.total_steps;
    ++expected->state.retired_instructions;
    ++expected->state.virtual_ticks;
    CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK && result.retired_instructions == 1);
    CHECK(same_machine(m, expected));
    return 0;
}

static inline int run_failure(jw_machine *m, jw_machine *before, const failure *f, uint32_t profile)
{
    unsigned i;
    set_up(m, profile, f->words, 3, 0x271f);
    for (i = 0; i < 2 && f->regs[i].reg; ++i) *register_field(&m->state, f->regs[i].reg) = f->regs[i].value;
    if (f->ram[0].width) store(m, f->ram[0].address, f->ram[0].width, f->ram[0].value);
    if (f->pc) {
        m->state.pc = f->pc;
        store(m, f->pc, 2, f->words[0]);
    }
    CHECK(!failed_atomic(m, before, f->fault));
    CHECK(m->state.fault_address == f->address);
    return 0;
}

#endif
