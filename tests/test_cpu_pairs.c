/* One hand-derived vector per listed instruction and addressing-mode pair, run
 * on real RAM in all three profiles. Expected values come from the Motorola
 * M68000 Family Programmer's Reference Manual (M68000PRM) sections 2.2
 * (effective addressing), 4 and 6 (instruction details); they are not taken
 * from the decoder. Profiles 2 and 3 must produce the stated change and no
 * other; the diagnostic profile either shares the form or faults atomically. */
#include "jaggywar/jaggywar.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

/* Register names; zero ends a list. */
enum { D0 = 1, D1, D2, D3, D4, D5, D6, D7, A0, A1, A2, A3, A4, A5, A6, A7 };
/* What the diagnostic profile does with the same words. */
enum { SAME, OPCODE, STATUS };

typedef struct { uint8_t reg; uint32_t value; } reg_value;
typedef struct { uint32_t address; uint8_t width; uint32_t value; } ram_value;
typedef struct {
    const char *name;
    uint16_t mask, match;          /* the listed pair this row covers */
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

/* MOVE sets N and Z from the operand, clears V and C and keeps X. Starting from
 * all five flags set shows each effect. */
static const row rows[] = {
    /* MOVE.L, PRM section 4 "MOVE" */
    {.name = "move.l #imm,D2", .mask = 0xf1ff, .match = 0x203c, .diagnostic = OPCODE,
     .words = {0x243c, 0x8000, 0x0001}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1006,
     .regs_after = {{D2, 0x80000001}}},
    {.name = "move.l (A7),D0", .mask = 0xf1f8, .match = 0x2010, .diagnostic = OPCODE,
     .words = {0x2017}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x8000, 4, 0xcafebabe}}, .regs_after = {{D0, 0xcafebabe}}},
    {.name = "move.l (A7)+,D1", .mask = 0xf1f8, .match = 0x2018, .diagnostic = OPCODE,
     .words = {0x221f}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs_after = {{D1, 0}, {A7, 0x8004}}},
    {.name = "move.l A7,D3", .mask = 0xf1f8, .match = 0x2008, .diagnostic = OPCODE,
     .words = {0x260f}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D3, 0x8000}}},
    {.name = "move.l A0,(A1)+", .mask = 0xf1f8, .match = 0x20c8, .diagnostic = OPCODE,
     .words = {0x22c8}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A1, 0x1904}}, .ram_after = {{0x1900, 4, 0x1800}}},
    {.name = "move.l A7,(A7)+ stores the initial A7", .mask = 0xf1f8, .match = 0x20c8, .diagnostic = OPCODE,
     .words = {0x2ecf}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A7, 0x8004}}, .ram_after = {{0x8000, 4, 0x8000}}},
    {.name = "move.l A7,-(A7) stores the initial A7", .mask = 0xf1f8, .match = 0x2108, .diagnostic = OPCODE,
     .words = {0x2f0f}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x8000}}},
    {.name = "move.l A7,d16(A7)", .mask = 0xf1f8, .match = 0x2148, .diagnostic = OPCODE,
     .words = {0x2f4f, 0xfffc}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram_after = {{0x7ffc, 4, 0x8000}}},
    {.name = "move.l D2,D4", .mask = 0xf1f8, .match = 0x2000, .diagnostic = OPCODE,
     .words = {0x2802}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D4, 0x99aabbcc}}},
    {.name = "move.l D0,(A7)", .mask = 0xf1f8, .match = 0x2080, .diagnostic = OPCODE,
     .words = {0x2e80}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram_after = {{0x8000, 4, 0x11223344}}},
    {.name = "move.l D0,-(A7)", .mask = 0xf1f8, .match = 0x2100, .diagnostic = OPCODE,
     .words = {0x2f00}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x11223344}}},
    {.name = "move.l D0,d16(A7)", .mask = 0xf1f8, .match = 0x2140, .diagnostic = OPCODE,
     .words = {0x2f40, 0x0008}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram_after = {{0x8008, 4, 0x11223344}}},
    {.name = "move.l d16(A7),D0", .mask = 0xf1f8, .match = 0x2028, .diagnostic = OPCODE,
     .words = {0x202f, 0x0010}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x8010, 4, 0x01020304}}, .regs_after = {{D0, 0x01020304}}},
    {.name = "move.l D0,abs.l", .mask = 0xfff8, .match = 0x23c0, .diagnostic = SAME,
     .words = {0x23c0, 0x0000, 0x1800}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .ram_after = {{0x1800, 4, 0x11223344}}},
    {.name = "move.l #imm,abs.l", .mask = 0xffff, .match = 0x23fc, .diagnostic = SAME,
     .words = {0x23fc, 0x1234, 0x5678, 0x0000, 0x1800}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x100a,
     .ram_after = {{0x1800, 4, 0x12345678}}},
    /* MOVEA, PRM section 4 "MOVEA": no condition codes, word sources sign-extend. */
    {.name = "movea.l D2,A7", .mask = 0xf1f8, .match = 0x2040, .diagnostic = OPCODE,
     .words = {0x2e42}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A7, 0x99aabbcc}}},
    {.name = "movea.l A7,A0", .mask = 0xf1f8, .match = 0x2048, .diagnostic = OPCODE,
     .words = {0x204f}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A0, 0x8000}}},
    {.name = "movea.w #imm,A4", .mask = 0xf1ff, .match = 0x307c, .diagnostic = OPCODE,
     .words = {0x387c, 0xfea2}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A4, 0xfffffea2}}},
    {.name = "movea.w #imm,A7", .mask = 0xf1ff, .match = 0x307c, .diagnostic = OPCODE,
     .words = {0x3e7c, 0x7fff}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7fff}}},
    /* MOVE.W */
    {.name = "move.w D0,D1", .mask = 0xf1f8, .match = 0x3000, .diagnostic = OPCODE,
     .words = {0x3200}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D1, 0x55663344}}},
    {.name = "move.w D7,(A7)+", .mask = 0xf1f8, .match = 0x30c0, .diagnostic = OPCODE,
     .words = {0x3ec7}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 2, 0x8000}}},
    {.name = "move.w D0,abs.l", .mask = 0xfff8, .match = 0x33c0, .diagnostic = OPCODE,
     .words = {0x33c0, 0x0000, 0x1800}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .ram_after = {{0x1800, 2, 0x3344}}},
    {.name = "move.w d16(A7),D0", .mask = 0xf1f8, .match = 0x3028, .diagnostic = OPCODE,
     .words = {0x302f, 0x0002}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x8002, 2, 0xf00d}}, .regs_after = {{D0, 0x1122f00d}}},
    /* MOVE.B d16(An),(An)+: a byte step on A7 is 2 (PRM section 2.2.4), and the
     * source address is formed before the destination increment. */
    {.name = "move.b d16(A7),(A7)+", .mask = 0xf1f8, .match = 0x10e8, .diagnostic = OPCODE,
     .words = {0x1eef, 0x0004}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x8004, 1, 0xa5}}, .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 1, 0xa5}}},
    {.name = "move.b d16(A0),(A0)+", .mask = 0xf1f8, .match = 0x10e8, .diagnostic = OPCODE,
     .words = {0x10e8, 0x0003}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1004,
     .ram = {{0x1800, 1, 0xff}}, .regs_after = {{A0, 0x1801}}, .ram_after = {{0x1800, 1, 0}}},
    {.name = "move.b d16(A7),(A0)+", .mask = 0xf1f8, .match = 0x10e8, .diagnostic = OPCODE,
     .words = {0x10ef, 0x0017}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x8017, 1, 0x5a}}, .regs_after = {{A0, 0x1801}}, .ram_after = {{0x1800, 1, 0x5a}}},
    /* LEA, PRM section 4 "LEA": no access and no condition codes. */
    {.name = "lea abs.l,A0", .mask = 0xf1ff, .match = 0x41f9, .diagnostic = OPCODE,
     .words = {0x41f9, 0x0000, 0x62fc}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1006,
     .regs_after = {{A0, 0x62fc}}},
    {.name = "lea abs.l,A7", .mask = 0xf1ff, .match = 0x41f9, .diagnostic = OPCODE,
     .words = {0x4ff9, 0x0020, 0x0000}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1006,
     .regs_after = {{A7, 0x200000}}},
    {.name = "lea d16(A7),A7", .mask = 0xf1f8, .match = 0x41e8, .diagnostic = OPCODE,
     .words = {0x4fef, 0x000c}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x800c}}},
    {.name = "lea d16(A7),A1", .mask = 0xf1f8, .match = 0x41e8, .diagnostic = OPCODE,
     .words = {0x43ef, 0xfffe}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A1, 0x7ffe}}},
    /* Brief extension word, PRM section 2.1: D/A, register, W/L, displacement.
     * Bits 10-8 are ignored by the 68000. */
    {.name = "lea 0(A1,D2.l),A0", .mask = 0xf1f8, .match = 0x41f0, .diagnostic = OPCODE,
     .words = {0x41f1, 0x2800}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A0, 0x99aad4cc}}},
    {.name = "lea -1(A0,A7.w),A7 with extension bits 10-8 set", .mask = 0xf1f8, .match = 0x41f0,
     .diagnostic = OPCODE,
     .words = {0x4ff0, 0xf7ff}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0xffff97ff}}},
    {.name = "lea 4(A7,D5.w),A2", .mask = 0xf1f8, .match = 0x41f0, .diagnostic = OPCODE,
     .words = {0x45f7, 0x5004}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A2, 0x8002}}},
    /* CLR and SWAP, PRM section 4: N and Z, V and C cleared, X kept. */
    {.name = "clr.w D0", .mask = 0xfff8, .match = 0x4240, .diagnostic = OPCODE,
     .words = {0x4240}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs_after = {{D0, 0x11220000}}},
    {.name = "clr.l -(A7)", .mask = 0xfff8, .match = 0x42a0, .diagnostic = OPCODE,
     .words = {0x42a7}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .ram = {{0x7ffc, 4, 0xffffffff}}, .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0}}},
    {.name = "swap D0", .mask = 0xfff8, .match = 0x4840, .diagnostic = OPCODE,
     .words = {0x4840}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D0, 0x33441122}}},
    {.name = "swap D7", .mask = 0xfff8, .match = 0x4840, .diagnostic = OPCODE,
     .words = {0x4847}, .sr = 0x270f, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D7, 0x80000000}}},
    /* MOVEQ and PEA, already supported listed pairs. */
    {.name = "moveq #-1,D3", .mask = 0xf100, .match = 0x7000, .diagnostic = SAME,
     .words = {0x76ff}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D3, 0xffffffff}}},
    {.name = "pea abs.w", .mask = 0xffff, .match = 0x4878, .diagnostic = OPCODE,
     .words = {0x4878, 0x0080}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x80}}},
    {.name = "pea abs.l", .mask = 0xffff, .match = 0x4879, .diagnostic = OPCODE,
     .words = {0x4879, 0x0000, 0x62fc}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1006,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x62fc}}},
};

/* Near misses of the listed pairs. Each must fault in every profile. */
static const uint16_t unlisted[] = {
    0x101f, 0x10df, 0x1ec0,         /* byte moves of older forms keep A0-A6 */
    0x2ec0, 0x301f, 0x3e80, 0x3ed7,
    0x3008, 0x2038, 0x2090, 0x3048, 0x207c, 0x2050, 0x31c0, 0x21c0,
    0x43f8, 0x41fa, 0x4ffa,         /* LEA abs.W and d16(PC) */
    0x4250, 0x4280,                 /* CLR.W (An), CLR.L Dn */
};

static uint32_t *register_field(jw_state *s, unsigned reg)
{
    if (reg <= D7) return &s->d[reg-D0];
    if (reg <= A6) return &s->a[reg-A0];
    return &s->sp;
}
static void store(jw_machine *m, uint32_t address, uint32_t width, uint32_t value)
{
    uint32_t i;
    for (i = 0; i < width; ++i) m->ram[address+i] = (uint8_t)(value >> (8*(width-1-i)));
}
static void set_up(jw_machine *m, uint32_t profile, const uint16_t *words, unsigned count, uint32_t sr)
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
static int refused(jw_machine *m, jw_machine *before, jw_fault fault)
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
static int run_row(jw_machine *m, jw_machine *expected, const row *r, uint32_t profile)
{
    jw_advance_result result;
    unsigned i;
    set_up(m, profile, r->words, 5, r->sr);
    for (i = 0; i < 2 && r->regs[i].reg; ++i) *register_field(&m->state, r->regs[i].reg) = r->regs[i].value;
    for (i = 0; i < 16 && r->ram[i].width; ++i) store(m, r->ram[i].address, r->ram[i].width, r->ram[i].value);
    if (profile == JW_PROFILE_DIAGNOSTIC_NTSC && r->diagnostic != SAME)
        return refused(m, expected, r->diagnostic == STATUS ? JW_FAULT_STATUS : JW_FAULT_UNSUPPORTED_OPCODE);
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

int main(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *m = NULL, *other = malloc(sizeof(*other));
    uint32_t profile;
    size_t i;
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i)
        for (profile = 1; profile <= 3; ++profile) {
            CHECK((rows[i].words[0] & rows[i].mask) == rows[i].match);
            if (run_row(m, other, &rows[i], profile)) {
                fprintf(stderr, "row \"%s\" profile %lu: fault=%lu at %08lx pc=%08lx sr=%04lx\n", rows[i].name,
                        (unsigned long)profile, (unsigned long)m->state.fault,
                        (unsigned long)m->state.fault_address, (unsigned long)m->state.pc,
                        (unsigned long)m->state.sr);
                return 1;
            }
        }
    for (i = 0; i < sizeof(unlisted)/sizeof(unlisted[0]); ++i)
        for (profile = 1; profile <= 3; ++profile) {
            set_up(m, profile, &unlisted[i], 1, 0x271f);
            if (refused(m, other, JW_FAULT_UNSUPPORTED_OPCODE)) {
                fprintf(stderr, "unlisted %04x profile %lu\n", (unsigned)unlisted[i], (unsigned long)profile);
                return 1;
            }
        }
    jw_machine_destroy(m);
    free(other);
    return 0;
}
