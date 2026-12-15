/* Hand-derived vectors for the instruction forms added by the integer breadth
 * work, run on profiles 1 to 3 over real RAM. Expected values come from the
 * Motorola M68000 Family Programmer's Reference Manual (M68000PRM) section 4
 * (instruction details); each group cites its section and none of them is
 * taken from the decoder. Profiles 2 and 3 must produce the stated change and
 * no other; the diagnostic profile refuses the form and changes nothing.
 * A coverage loop then requires a row for every vector form of the form table.
 *
 * usage: jw-test-cpu-breadth [--expect-wrong | --wrong-form | --drop-form | --partial-commit]
 * Every flag is a negative control and must exit 1. */
#include "cpu_rows.h"
#include "cpu_breadth.h"

/* Every base register starts as set in cpu_rows.h; the condition codes start
 * from 0x271f (X N Z V C all set) unless a row says otherwise, so each effect
 * on a flag is visible. */
static const row rows[] = {
    /* EXT, PRM section 4: sign-extend the low byte of Dn to a word (EXT.W) or the
     * low word to a long (EXT.L). N and Z come from the sized result, V and C are
     * cleared and X is not affected. */
    {.name = "ext.w D0, negative byte keeps the upper word", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 0x11223380}}, .regs_after = {{D0, 0x1122ff80}}},
    {.name = "ext.w D0, positive byte", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D0, 0x1122337f}}, .regs_after = {{D0, 0x1122007f}}},
    {.name = "ext.w D0, zero byte sets Z from the word although the upper word is nonzero", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}, .regs_after = {{D0, 0x11220000}}},
    {.name = "ext.w D0 keeps X clear and clears V and C", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x270f, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs = {{D0, 0x11223380}}, .regs_after = {{D0, 0x1122ff80}}},
    {.name = "ext.w D7 ignores bit 15 of the source word", .diagnostic = OPCODE,
     .words = {0x4887}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs_after = {{D7, 0}}},
    {.name = "ext.w D6 leaves a set bit 31 and sets Z from the word", .diagnostic = OPCODE,
     .words = {0x4886}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002},
    {.name = "ext.l D1, negative word", .diagnostic = OPCODE,
     .words = {0x48c1}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D1, 0x55668000}}, .regs_after = {{D1, 0xffff8000}}},
    {.name = "ext.l D1, positive word", .diagnostic = OPCODE,
     .words = {0x48c1}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D1, 0x55667fff}}, .regs_after = {{D1, 0x00007fff}}},
    {.name = "ext.l D1, zero word sets Z", .diagnostic = OPCODE,
     .words = {0x48c1}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D1, 0x55660000}}, .regs_after = {{D1, 0}}},
    {.name = "ext.l D4 keeps X clear", .diagnostic = OPCODE,
     .words = {0x48c4}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D4, 0xffffff00}}},
    {.name = "ext.l D7", .diagnostic = OPCODE,
     .words = {0x48c7}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D7, 0xffff8000}}},

    /* ADDX and SUBX, PRM section 4. Result = destination plus or minus source
     * plus or minus X at the operand size; X and C take the carry or borrow, N is
     * the sign of the result, V the two's-complement overflow, and Z is cleared by
     * a nonzero result and otherwise left as it was. Only the sized low part of a
     * Dn changes. */
    {.name = "addx.b D1,D0: 0x44+0x88+0=0xcc, nonzero result clears a set Z, N set, no V or C", .diagnostic = OPCODE,
     .words = {0xd101}, .sr = 0x2704, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233cc}}},
    {.name = "addx.b D3,D0: 0xff+0+X(1)=0x100, zero result keeps a set Z and sets X and C", .diagnostic = OPCODE,
     .words = {0xd103}, .sr = 0x2714, .sr_after = 0x2715, .pc_after = 0x1002,
     .regs = {{D0, 0x112233ff}, {D3, 0}}, .regs_after = {{D0, 0x11223300}}},
    {.name = "addx.b D3,D0: zero result leaves a clear Z clear", .diagnostic = OPCODE,
     .words = {0xd103}, .sr = 0x2710, .sr_after = 0x2711, .pc_after = 0x1002,
     .regs = {{D0, 0x112233ff}, {D3, 0}}, .regs_after = {{D0, 0x11223300}}},
    {.name = "addx.w D1,D0: 0x7fff+1+X(1)=0x8001 overflows, upper word kept", .diagnostic = OPCODE,
     .words = {0xd141}, .sr = 0x2710, .sr_after = 0x270a, .pc_after = 0x1002,
     .regs = {{D0, 0x11227fff}, {D1, 0x55660001}}, .regs_after = {{D0, 0x11228001}}},
    {.name = "addx.l D1,D0: 0x7fffffff+0x7fffffff+0=0xfffffffe, N and V", .diagnostic = OPCODE,
     .words = {0xd181}, .sr = 0x2704, .sr_after = 0x270a, .pc_after = 0x1002,
     .regs = {{D0, 0x7fffffff}, {D1, 0x7fffffff}}, .regs_after = {{D0, 0xfffffffe}}},
    {.name = "addx.l -(A1),-(A2): source then destination decremented by 4, 0x7fffffff+1", .diagnostic = OPCODE,
     .words = {0xd589}, .sr = 0x2704, .sr_after = 0x270a, .pc_after = 0x1002,
     .ram = {{0x18fc, 4, 1}, {0x19fc, 4, 0x7fffffff}},
     .regs_after = {{A1, 0x18fc}, {A2, 0x19fc}}, .ram_after = {{0x19fc, 4, 0x80000000}}},
    {.name = "addx.w -(A1),-(A2): 0x8000+0x8000=0 carries and overflows, zero keeps Z", .diagnostic = OPCODE,
     .words = {0xd549}, .sr = 0x2704, .sr_after = 0x2717, .pc_after = 0x1002,
     .ram = {{0x18fe, 2, 0x8000}, {0x19fe, 2, 0x8000}},
     .regs_after = {{A1, 0x18fe}, {A2, 0x19fe}}, .ram_after = {{0x19fe, 2, 0}}},
    {.name = "addx.b -(A7),-(A0): the byte step on A7 is 2 and the source is taken from the first address", .diagnostic = OPCODE,
     .words = {0xd10f}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .ram = {{0x7ffe, 1, 5}, {0x17ff, 1, 9}},
     .regs_after = {{A7, 0x7ffe}, {A0, 0x17ff}}, .ram_after = {{0x17ff, 1, 0x0f}}},
    {.name = "addx.b -(A0),-(A0): the source register is decremented first, then the destination", .diagnostic = OPCODE,
     .words = {0xd108}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .ram = {{0x17ff, 1, 3}, {0x17fe, 1, 0x10}},
     .regs_after = {{A0, 0x17fe}}, .ram_after = {{0x17fe, 1, 0x13}}},
    {.name = "subx.b D1,D0: 0x44-0x88-1 borrows to 0xbb, N V X C set, set Z cleared", .diagnostic = OPCODE,
     .words = {0x9101}, .sr = 0x2714, .sr_after = 0x271b, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233bb}}},
    {.name = "subx.w D1,D0: 5-4-X(1)=0 keeps a set Z and clears X and C", .diagnostic = OPCODE,
     .words = {0x9141}, .sr = 0x2714, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D0, 0x11220005}, {D1, 0x55660004}}, .regs_after = {{D0, 0x11220000}}},
    {.name = "subx.w D1,D0: zero result leaves a clear Z clear", .diagnostic = OPCODE,
     .words = {0x9141}, .sr = 0x2710, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D0, 0x11220005}, {D1, 0x55660004}}, .regs_after = {{D0, 0x11220000}}},
    {.name = "subx.l D1,D0: 0-0-X(1)=0xffffffff borrows", .diagnostic = OPCODE,
     .words = {0x9181}, .sr = 0x2714, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs = {{D0, 0}, {D1, 0}}, .regs_after = {{D0, 0xffffffff}}},
    {.name = "subx.l -(A1),-(A2): 1-2 borrows", .diagnostic = OPCODE,
     .words = {0x9589}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x18fc, 4, 2}, {0x19fc, 4, 1}},
     .regs_after = {{A1, 0x18fc}, {A2, 0x19fc}}, .ram_after = {{0x19fc, 4, 0xffffffff}}},
    {.name = "subx.w -(A1),-(A2): 0x8000-1=0x7fff overflows", .diagnostic = OPCODE,
     .words = {0x9549}, .sr = 0x2704, .sr_after = 0x2702, .pc_after = 0x1002,
     .ram = {{0x18fe, 2, 1}, {0x19fe, 2, 0x8000}},
     .regs_after = {{A1, 0x18fe}, {A2, 0x19fe}}, .ram_after = {{0x19fe, 2, 0x7fff}}},
    {.name = "subx.b -(A7),-(A0): 1-1=0 keeps Z, byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x910f}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1002,
     .ram = {{0x7ffe, 1, 1}, {0x17ff, 1, 1}},
     .regs_after = {{A7, 0x7ffe}, {A0, 0x17ff}}, .ram_after = {{0x17ff, 1, 0}}},
    /* ABCD and SBCD, PRM section 4 (packed BCD, X included). The result, C, X and Z
     * are the manual's; N and V are Undefined there, so their values here follow
     * the corpus rule written in src/cpu_operand.h and are not accuracy evidence. */
    {.name = "abcd D1,D0: 19+28+X(1)=48, no carry, Z cleared", .diagnostic = OPCODE,
     .words = {0xc101}, .sr = 0x2714, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D0, 0x11223319}, {D1, 0x55667728}}, .regs_after = {{D0, 0x11223348}}},
    {.name = "abcd D1,D0: 99+01=00 with decimal carry, zero keeps Z", .diagnostic = OPCODE,
     .words = {0xc101}, .sr = 0x2704, .sr_after = 0x2715, .pc_after = 0x1002,
     .regs = {{D0, 0x11223399}, {D1, 0x55667701}}, .regs_after = {{D0, 0x11223300}}},
    {.name = "abcd -(A1),-(A2): 45+55+X(1)=101 gives 01 and a carry", .diagnostic = OPCODE,
     .words = {0xc509}, .sr = 0x2714, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x18ff, 1, 0x45}, {0x19ff, 1, 0x55}},
     .regs_after = {{A1, 0x18ff}, {A2, 0x19ff}}, .ram_after = {{0x19ff, 1, 0x01}}},
    {.name = "sbcd D1,D0: 42-19-X(1)=22, no borrow", .diagnostic = OPCODE,
     .words = {0x8101}, .sr = 0x2714, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D0, 0x11223342}, {D1, 0x55667719}}, .regs_after = {{D0, 0x11223322}}},
    {.name = "sbcd D1,D0: 10-20=90 with a borrow", .diagnostic = OPCODE,
     .words = {0x8101}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs = {{D0, 0x11223310}, {D1, 0x55667720}}, .regs_after = {{D0, 0x11223390}}},
    {.name = "sbcd D1,D0: 25-25=00 keeps a set Z", .diagnostic = OPCODE,
     .words = {0x8101}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D0, 0x11223325}, {D1, 0x55667725}}, .regs_after = {{D0, 0x11223300}}},
    {.name = "sbcd -(A1),-(A2): 00-01=99 with a borrow", .diagnostic = OPCODE,
     .words = {0x8509}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x18ff, 1, 1}, {0x19ff, 1, 0}},
     .regs_after = {{A1, 0x18ff}, {A2, 0x19ff}}, .ram_after = {{0x19ff, 1, 0x99}}},
    /* EXG, PRM section 4: the two whole 32-bit registers swap; no flag changes. */
    {.name = "exg D0,D1", .diagnostic = OPCODE,
     .words = {0xc141}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{D0, 0x55667788}, {D1, 0x11223344}}},
    {.name = "exg A0,A1", .diagnostic = OPCODE,
     .words = {0xc149}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{A0, 0x1900}, {A1, 0x1800}}},
    {.name = "exg D0,A7 swaps the stack pointer", .diagnostic = OPCODE,
     .words = {0xc18f}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{D0, 0x8000}, {A7, 0x11223344}}},
    /* MOVEP, PRM section 4: alternate bytes, high-order first, from An plus the
     * signed displacement (an odd base is legal); the bytes between are not
     * touched and no flag changes. */
    {.name = "movep.w (0x10,A0),D1 from an even base", .diagnostic = OPCODE,
     .words = {0x0308, 0x0010}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .ram = {{0x1810, 1, 0xab}, {0x1811, 1, 0xee}, {0x1812, 1, 0xcd}},
     .regs_after = {{D1, 0x5566abcd}}},
    {.name = "movep.w (-15,A0),D1 from an odd base", .diagnostic = OPCODE,
     .words = {0x0308, 0xfff1}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x17f1, 1, 0x12}, {0x17f2, 1, 0xee}, {0x17f3, 1, 0x34}},
     .regs_after = {{D1, 0x55661234}}},
    {.name = "movep.l (0x10,A0),D1", .diagnostic = OPCODE,
     .words = {0x0348, 0x0010}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .ram = {{0x1810, 1, 0x11}, {0x1812, 1, 0x22}, {0x1814, 1, 0x33}, {0x1816, 1, 0x44}},
     .regs_after = {{D1, 0x11223344}}},
    {.name = "movep.w D1,(0x20,A0) leaves the bytes between untouched", .diagnostic = OPCODE,
     .words = {0x0388, 0x0020}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .ram = {{0x1821, 1, 0x5a}},
     .ram_after = {{0x1820, 1, 0x77}, {0x1822, 1, 0x88}}},
    {.name = "movep.l D1,(0x21,A0) to an odd base", .diagnostic = OPCODE,
     .words = {0x03c8, 0x0021}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram_after = {{0x1821, 1, 0x55}, {0x1823, 1, 0x66}, {0x1825, 1, 0x77}, {0x1827, 1, 0x88}}},
    /* LINK and UNLK, PRM section 4: LINK pushes An, copies SP into An and adds the
     * signed displacement to SP; UNLK loads SP from An and pops An. The A7 rows
     * are corpus-measured for the ordering the manual does not state (LINK A7
     * pushes the initial A7; UNLK A7 ends with the loaded value, the stack
     * pointer not stepped again); the slice 2 cases that show them are LINK
     * source case 9 and UNLINK source case 8. */
    {.name = "link A6,#-8", .diagnostic = OPCODE,
     .words = {0x4e56, 0xfff8}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A6, 0x7ffc}, {A7, 0x7ff4}}, .ram_after = {{0x7ffc, 4, 0x1e00}}},
    {.name = "link A7,#-8 pushes the initial A7 (corpus-measured)", .diagnostic = OPCODE,
     .words = {0x4e57, 0xfff8}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7ff4}}, .ram_after = {{0x7ffc, 4, 0x8000}}},
    {.name = "unlk A6", .diagnostic = OPCODE,
     .words = {0x4e5e}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .ram = {{0x1e00, 4, 0x12345678}},
     .regs_after = {{A6, 0x12345678}, {A7, 0x1e04}}},
    {.name = "unlk A7 ends with the loaded value (corpus-measured)", .diagnostic = OPCODE,
     .words = {0x4e5f}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .ram = {{0x8000, 4, 0x2000}}, .regs_after = {{A7, 0x2000}}},
    /* BSR, PRM section 4: push the address after the instruction, then branch
     * relative to the opcode address plus 2. */
    {.name = "bsr.s forward", .diagnostic = OPCODE,
     .words = {0x6106}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1008,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x1002}}},
    {.name = "bsr.s backward", .diagnostic = OPCODE,
     .words = {0x61fc}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x0ffe,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x1002}}},
    {.name = "bsr.w backward pushes the address after the extension word", .diagnostic = OPCODE,
     .words = {0x6100, 0xfff0}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x0ff2,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x1004}}},
    /* RTR, PRM section 4: pop a word and a long; the low five bits of the word
     * become the condition codes and the rest of SR stays. */
    {.name = "rtr with the upper bits of the CCR word set", .diagnostic = OPCODE,
     .words = {0x4e77}, .sr = 0x2718, .sr_after = 0x2705, .pc_after = 0x2000,
     .ram = {{0x8000, 2, 0xffe5}, {0x8002, 4, 0x2000}}, .regs_after = {{A7, 0x8006}}},
    /* ANDI, ORI and EORI to CCR, PRM section 4: the low five bits of the byte
     * immediate (the upper byte of the extension word and bits 5 to 7 are
     * ignored) combine with the CCR; the system byte of SR does not change. */
    {.name = "andi #$e5,CCR: 1f & 05 = 05, upper byte and bits 5-7 ignored", .diagnostic = OPCODE,
     .words = {0x023c, 0xffe5}, .sr = 0x271f, .sr_after = 0x2705, .pc_after = 0x1004},
    {.name = "ori #$95,CCR: 00 | 15 = 15 with S set", .diagnostic = OPCODE,
     .words = {0x003c, 0xff95}, .sr = 0x2700, .sr_after = 0x2715, .pc_after = 0x1004},
    {.name = "eori #$ff,CCR: 1a ^ 1f = 05", .diagnostic = OPCODE,
     .words = {0x0a3c, 0x01ff}, .sr = 0x271a, .sr_after = 0x2705, .pc_after = 0x1004},
    {.name = "andi #$00,CCR keeps the interrupt mask", .diagnostic = OPCODE,
     .words = {0x023c, 0x0000}, .sr = 0x231f, .sr_after = 0x2300, .pc_after = 0x1004},
};

/* Near misses that must fault in every profile: EXT accepts only the register
 * form, so the other effective-address codes of these opcodes stay refused (the
 * address-register code is invalid and the memory codes belong to MOVEM). */
static const uint16_t unlisted[] = {
    0x4888, 0x48c8,                 /* An codes of EXT.W and EXT.L */
    0x48a8, 0x48e8, 0x48d0, 0x4890, /* MOVEM d16(An) and (An) forms */
    0x4e76, 0x4e60, 0x4e74,         /* TRAPV, MOVE USP, RTD: neighbours of RTR and LINK */
    0xc180, 0xd1a0, 0x91a8,         /* the unlisted ADDX, SUBX and EXG opmodes */
    0x027c, 0x007c, 0x0a7c, 0x0a3d, /* the SR immediates and an unlisted immediate form */
};

/* A part-way failure commits nothing and reports the first failing address. */
static const failure failures[] = {
    {.name = "ext.w whose successor is outside RAM", .words = {0x4880}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "ext.l whose successor is outside RAM", .words = {0x48c0}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    /* A multi-write form whose last write fails commits nothing: the first three
     * bytes of MOVEP.L stay as they were and the first failing address is the
     * fourth byte. */
    {.name = "movep.l D1,(0,A0) whose fourth byte is outside RAM", .words = {0x03c8, 0x0000},
     .regs = {{A0, 0x1ffffa}}, .ram = {{0x1ffffa, 1, 0xaa}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "movep.w D1,(0,A0) to a device address", .words = {0x0388, 0x0000},
     .regs = {{A0, 0xf00000}}, .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "movep.w (0,A0),D1 from outside RAM", .words = {0x0308, 0x0000},
     .regs = {{A0, 0x200000}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "link A6 with the stack at address 2", .words = {0x4e56, 0xfff8},
     .regs = {{A7, 2}}, .fault = JW_FAULT_ADDRESS, .address = 0xfffffffe},
    {.name = "bsr.s with the stack at address 2", .words = {0x6106},
     .regs = {{A7, 2}}, .fault = JW_FAULT_ADDRESS, .address = 0xfffffffe},
    {.name = "bsr.w with the stack at address 2", .words = {0x6100, 0x0010},
     .regs = {{A7, 2}}, .fault = JW_FAULT_ADDRESS, .address = 0xfffffffe},
    {.name = "bsr.s to an odd target", .words = {0x6107},
     .fault = JW_FAULT_ADDRESS, .address = 0x1009},
    {.name = "bsr.s to a target outside RAM", .words = {0x617e}, .pc = 0x1ffff0,
     .fault = JW_FAULT_ADDRESS, .address = 0x200070},
    {.name = "unlk A0 from a device address", .words = {0x4e58},
     .regs = {{A0, 0xf00000}}, .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "rtr with a short stack at the end of RAM", .words = {0x4e77},
     .regs = {{A7, 0x1ffffe}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "rtr to an odd return address", .words = {0x4e77},
     .ram = {{0x8002, 4, 0x2001}}, .fault = JW_FAULT_ADDRESS, .address = 0x2001},
    {.name = "addx.l -(A1),-(A2) whose second operand is outside RAM", .words = {0xd589},
     .regs = {{A2, 0x200004}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "addx.w -(A1),-(A2) whose source is at an odd address", .words = {0xd549},
     .regs = {{A1, 0x1901}}, .fault = JW_FAULT_ADDRESS, .address = 0x18ff},
    {.name = "addx.b D1,D0 whose successor is outside RAM", .words = {0xd101}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "subx.l -(A1),-(A2) whose successor is outside RAM", .words = {0x9589}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "abcd D1,D0 whose successor is outside RAM", .words = {0xc101}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "sbcd D1,D0 whose successor is outside RAM", .words = {0x8101}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "exg D0,D1 whose successor is outside RAM", .words = {0xc141}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "unlk A6 whose successor is outside RAM", .words = {0x4e5e}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "link A6 whose extension word is outside RAM", .words = {0x4e56}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "movep.l whose extension word is outside RAM", .words = {0x0348}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "andi to CCR whose extension word is outside RAM", .words = {0x023c}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
};

/* True when `post` equals `before` apart from the fault record. */
static int atomic_equal(const jw_machine *post, jw_machine *before)
{
    before->state.fault = post->state.fault;
    before->state.fault_pc = post->state.fault_pc;
    before->state.fault_address = post->state.fault_address;
    before->state.fault_opcode = post->state.fault_opcode;
    before->state.fault_opcode_valid = post->state.fault_opcode_valid;
    return same_machine(post, before);
}
/* --partial-commit: states a decoder that committed before validating would
 * leave must be reported. Each case runs a form that really faults (the post
 * state is atomic), then damages the post state the way a partial commit would,
 * and the equality check must notice. Exits 1 with not_atomic only when both
 * are noticed. */
static int partial_commit(jw_machine *m, jw_machine *before)
{
    const uint16_t movep[] = {0x03c8, 0x0000}, link[] = {0x4e56, 0xfff8};
    unsigned noticed = 0;
    jw_advance_result r;
    /* MOVEP.L to memory, fourth byte outside RAM: the first three bytes commit. */
    set_up(m, 2, movep, 2, 0x271f);
    m->state.a[0] = 0x1ffffa;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->ram[0x1ffffa] = 0x55;
    m->ram[0x1ffffc] = 0x66;
    m->ram[0x1ffffe] = 0x77;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: movep.l first three bytes committed\n");
        ++noticed;
    }
    /* LINK A6 failing on the push after the register update. */
    set_up(m, 2, link, 2, 0x271f);
    m->state.sp = 2;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[6] = 0xfffffffe;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: link updated A6 before the push failed\n");
        ++noticed;
    }
    (void)r;
    return noticed == 2 ? 1 : 0;
}

/* --expect-wrong, --wrong-form, --drop-form and --partial-commit are negative
 * controls; each must exit 1. */
int main(int argc, char **argv)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *m = NULL, *other = malloc(sizeof(*other));
    uint32_t profile;
    size_t i, j;
    int covered[BREADTH_FORMS] = {0};
    int expect_wrong = argc == 2 && !strcmp(argv[1], "--expect-wrong");
    int wrong_form = argc == 2 && !strcmp(argv[1], "--wrong-form");
    int partial = argc == 2 && !strcmp(argv[1], "--partial-commit");
    int first_addx = -1;
    int drop_form = argc == 2 && !strcmp(argv[1], "--drop-form");
    int dropped = -1;
    CHECK(argc == 1 || expect_wrong || wrong_form || drop_form || partial);
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    if (partial) return partial_commit(m, other);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_addx < 0; ++i)
        if (!strncmp(rows[i].name, "addx", 4)) first_addx = (int)i;
    CHECK(first_addx >= 0);
    for (j = 0; drop_form && j < BREADTH_FORMS; ++j)
        if ((breadth_forms[j].flags & FORM_VECTOR) && !(breadth_forms[j].flags & FORM_PENDING)) {
            dropped = (int)j;
            break;
        }
    CHECK(!drop_form || dropped >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i) {
        row checked = rows[i];
        if (drop_form && breadth_matches(&breadth_forms[dropped], checked.words[0])) continue;
        if ((expect_wrong && !i) || (wrong_form && (int)i == first_addx)) ++checked.regs_after[0].value;
        for (profile = 1; profile <= 3; ++profile)
            if (run_row(m, other, &checked, profile)) {
                if ((expect_wrong && !i) || (wrong_form && (int)i == first_addx))
                    fprintf(stderr, "wrong_expectation\n");
                fprintf(stderr, "row \"%s\" profile %lu: fault=%lu at %08lx pc=%08lx sr=%04lx\n", checked.name,
                        (unsigned long)profile, (unsigned long)m->state.fault,
                        (unsigned long)m->state.fault_address, (unsigned long)m->state.pc,
                        (unsigned long)m->state.sr);
                return 1;
            }
        for (j = 0; j < BREADTH_FORMS; ++j)
            covered[j] |= breadth_matches(&breadth_forms[j], checked.words[0]);
    }
    for (j = 0; j < BREADTH_FORMS; ++j)
        if ((breadth_forms[j].flags & FORM_VECTOR) && !(breadth_forms[j].flags & FORM_PENDING) && !covered[j]) {
            fprintf(stderr, "form_uncovered %s\n", breadth_forms[j].name);
            return 1;
        }
    for (i = 0; i < sizeof(unlisted)/sizeof(unlisted[0]); ++i)
        for (profile = 1; profile <= 3; ++profile) {
            set_up(m, profile, &unlisted[i], 1, 0x271f);
            if (failed_atomic(m, other, JW_FAULT_UNSUPPORTED_OPCODE)) {
                fprintf(stderr, "unlisted %04x profile %lu\n", (unsigned)unlisted[i], (unsigned long)profile);
                return 1;
            }
        }
    for (profile = 2; profile <= 3; ++profile)
        for (i = 0; i < sizeof(failures)/sizeof(failures[0]); ++i)
            if (run_failure(m, other, &failures[i], profile)) {
                fprintf(stderr, "failure \"%s\" profile %lu: fault=%lu at %08lx\n", failures[i].name,
                        (unsigned long)profile, (unsigned long)m->state.fault,
                        (unsigned long)m->state.fault_address);
                return 1;
            }
    jw_machine_destroy(m);
    free(other);
    return 0;
}
