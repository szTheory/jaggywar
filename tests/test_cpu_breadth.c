/* Hand-derived vectors for the instruction forms added by the integer breadth
 * work, run on profiles 1 to 3 over real RAM. Expected values come from the
 * Motorola M68000 Family Programmer's Reference Manual (M68000PRM) section 4
 * (instruction details); each group cites its section and none of them is
 * taken from the decoder. Profiles 2 and 3 must produce the stated change and
 * no other; the diagnostic profile refuses the form and changes nothing.
 * A coverage loop then requires a row for every vector form of the form table.
 *
 * usage: jw-test-cpu-breadth [--expect-wrong | --wrong-form | --wrong-divs | --wrong-tas | --drop-form |
 *                             --partial-commit]
 * Every flag is a negative control and must exit 1. */
#include "cpu_rows.h"
#include "cpu_breadth.h"

/* Every base register starts as set in cpu_rows.h; the condition codes start
 * from 0x271f (X N Z V C all set) unless a row says otherwise, so each effect
 * on a flag is visible. */
/* One truth-table row of Scc D0: the condition field, its name, the CCR on entry
 * and the byte Table 3-19 gives. D0 starts as 0x11223344, so only its low byte
 * changes, and the condition codes are not touched. */
#define SCC(cc, text, ccr, byte) \
    {.name = "s" text " D0 with CCR " #ccr ": the low byte becomes " #byte, .diagnostic = OPCODE, \
     .words = {0x50c0 | ((cc) << 8)}, .sr = 0x2700 | (ccr), .sr_after = 0x2700 | (ccr), .pc_after = 0x1002, \
     .regs_after = {{D0, 0x11223300 | (byte)}}}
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

    /* OR, AND, EOR and NOT, PRM section 4 (OR 4-150, AND 4-15, EOR 4-100, NOT
     * 4-148): the sized logical result; N and Z come from the result at the
     * operand size, V and C are cleared and X is not affected. Only the sized low
     * part of a Dn changes. Source extension words precede destination ones. */
    {.name = "or.b D1,D0: 0x44|0x88=0xcc, N set, upper bits kept, X kept, V and C cleared", .diagnostic = OPCODE,
     .words = {0x8001}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233cc}}},
    {.name = "or.b D1,D0 with X clear and V, C set leaves X clear", .diagnostic = OPCODE,
     .words = {0x8001}, .sr = 0x2703, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233cc}}},
    {.name = "or.w D1,D0: 0x3344|0x7788=0x77cc, the upper word is kept", .diagnostic = OPCODE,
     .words = {0x8041}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112277cc}}},
    {.name = "or.l D1,D0: 0x11223344|0x55667788=0x556677cc", .diagnostic = OPCODE,
     .words = {0x8081}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D0, 0x556677cc}}},
    {.name = "or.w D1,D0: a zero word result sets Z although the upper words are nonzero", .diagnostic = OPCODE,
     .words = {0x8041}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D0, 0x11220000}, {D1, 0x55660000}}},
    {.name = "or.b D1,(A0): 0x0f|0x88=0x8f in memory", .diagnostic = OPCODE,
     .words = {0x8310}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x1800, 1, 0x0f}}, .ram_after = {{0x1800, 1, 0x8f}}},
    {.name = "or.w D1,(A1)+: 0x1234|0x7788=0x77bc, A1 steps by 2", .diagnostic = OPCODE,
     .words = {0x8359}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0x1234}}, .regs_after = {{A1, 0x1902}}, .ram_after = {{0x1900, 2, 0x77bc}}},
    {.name = "or.l D1,-(A2): A2 drops by 4 and the long is updated there", .diagnostic = OPCODE,
     .words = {0x83a2}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram = {{0x19fc, 4, 1}}, .regs_after = {{A2, 0x19fc}}, .ram_after = {{0x19fc, 4, 0x55667789}}},
    {.name = "eor.w D1,d16(A0): 0xffff^0x7788=0x8877 at A0+0x10", .diagnostic = OPCODE,
     .words = {0xb368, 0x0010}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x1810, 2, 0xffff}}, .ram_after = {{0x1810, 2, 0x8877}}},
    {.name = "eor.b D1,D0 to a data register: 0x44^0x88=0xcc", .diagnostic = OPCODE,
     .words = {0xb300}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233cc}}},
    {.name = "eor.l D1,(A3)+: the long is inverted by the source, A3 steps by 4", .diagnostic = OPCODE,
     .words = {0xb39b}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x1b00, 4, 0xffffffff}}, .regs_after = {{A3, 0x1b04}}, .ram_after = {{0x1b00, 4, 0xaa998877}}},
    {.name = "and.w D1,D0: 0x3344&0x7788=0x3300", .diagnostic = OPCODE,
     .words = {0xc041}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D0, 0x11223300}}},
    {.name = "and.b D1,d8(A0,D2.L): brief word 0x2804 addresses A0+D2+4", .diagnostic = OPCODE,
     .words = {0xc330, 0x2804}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .regs = {{D2, 2}}, .ram = {{0x1806, 1, 0xf0}}, .ram_after = {{0x1806, 1, 0x80}}},
    {.name = "and.b D1,d8(A0,D2.W): the word index is sign-extended and its upper half ignored", .diagnostic = OPCODE,
     .words = {0xc330, 0x2008}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .regs = {{D2, 0x0001fffe}}, .ram = {{0x1806, 1, 0xf0}}, .ram_after = {{0x1806, 1, 0x80}}},
    {.name = "or.b D1,abs.W: the extension word is the address", .diagnostic = OPCODE,
     .words = {0x8338, 0x1820}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x1820, 1, 0x01}}, .ram_after = {{0x1820, 1, 0x89}}},
    {.name = "and.w D1,abs.L: two extension words give the address", .diagnostic = OPCODE,
     .words = {0xc379, 0x0000, 0x1830}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0xff0f}}, .ram_after = {{0x1830, 2, 0x7708}}},
    {.name = "or.b D1,-(A7): the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x8327}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x7ffe, 1, 0x01}}, .regs_after = {{A7, 0x7ffe}}, .ram_after = {{0x7ffe, 1, 0x89}}},
    {.name = "or.b D1,(A7)+: the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x831f}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x8000, 1, 0x01}}, .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 1, 0x89}}},
    {.name = "and.w d16(PC),D0: the base is the extension word's own address", .diagnostic = OPCODE,
     .words = {0xc07a, 0x0010}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x1012, 2, 0x0ff0}}, .regs_after = {{D0, 0x11220340}}},
    {.name = "or.b d16(PC),D3 with a negative displacement", .diagnostic = OPCODE,
     .words = {0x863a, 0xfff0}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x0ff2, 1, 0x80}}, .regs_after = {{D3, 0x83}}},
    {.name = "or.l d8(PC,D1.W),D2: brief word 0x1706 with bits 10-8 set is read as index D1, displacement 6", .diagnostic = OPCODE,
     .words = {0x84bb, 0x1706}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .regs = {{D1, 4}}, .ram = {{0x100c, 4, 0x00ff00ff}}, .regs_after = {{D2, 0x99ffbbff}}},
    {.name = "or.b #imm,D0: the low byte of the immediate word is used", .diagnostic = OPCODE,
     .words = {0x803c, 0x0c80}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .regs_after = {{D0, 0x112233c4}}},
    {.name = "and.l #imm,D1: two immediate words", .diagnostic = OPCODE,
     .words = {0xc2bc, 0xffff, 0x0f0f}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .regs_after = {{D1, 0x55660708}}},
    /* ORI, ANDI and EORI, PRM section 4: the immediate precedes the destination's
     * extension words; the byte immediate sits in the low byte of its word. */
    {.name = "ori.l #imm,d16(A0): immediate first, then the displacement", .diagnostic = OPCODE,
     .words = {0x00a8, 0x00ff, 0x0f0f, 0x0010}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1008,
     .ram = {{0x1810, 4, 0x01020304}}, .ram_after = {{0x1810, 4, 0x01ff0f0f}}},
    {.name = "andi.w #imm,abs.L: immediate first, then the address", .diagnostic = OPCODE,
     .words = {0x0279, 0xf0f0, 0x0000, 0x1840}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1008,
     .ram = {{0x1840, 2, 0xffff}}, .ram_after = {{0x1840, 2, 0xf0f0}}},
    {.name = "eori.b #imm,D0: the upper byte of the immediate word is ignored", .diagnostic = OPCODE,
     .words = {0x0a00, 0x01ff}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .regs_after = {{D0, 0x112233bb}}},
    {.name = "ori.b #imm,(A7)+: the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x001f, 0x0080}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x8000, 1, 0x01}}, .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 1, 0x81}}},
    {.name = "andi.l #imm,D2: 0x99aabbcc&0x0f0ff0f0", .diagnostic = OPCODE,
     .words = {0x0282, 0x0f0f, 0xf0f0}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .regs_after = {{D2, 0x090ab0c0}}},
    {.name = "not.b D0: 0x44 becomes 0xbb, upper bits kept", .diagnostic = OPCODE,
     .words = {0x4600}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233bb}}},
    {.name = "not.w D1: 0x7788 becomes 0x8877, upper word kept", .diagnostic = OPCODE,
     .words = {0x4641}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D1, 0x55668877}}},
    {.name = "not.l D0", .diagnostic = OPCODE,
     .words = {0x4680}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D0, 0xeeddccbb}}},
    {.name = "not.l D0 of all ones is zero: Z set", .diagnostic = OPCODE,
     .words = {0x4680}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D0, 0xffffffff}}, .regs_after = {{D0, 0}}},
    {.name = "not.w (A0)", .diagnostic = OPCODE,
     .words = {0x4650}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x00ff}}, .ram_after = {{0x1800, 2, 0xff00}}},
    {.name = "not.b (A7)+: the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x461f}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x8000, 1, 0x0f}}, .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 1, 0xf0}}},
    {.name = "not.b -(A7): the byte step on A7 is 2 and an all-ones byte becomes zero", .diagnostic = OPCODE,
     .words = {0x4627}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .ram = {{0x7ffe, 1, 0xff}}, .regs_after = {{A7, 0x7ffe}}, .ram_after = {{0x7ffe, 1, 0}}},
    {.name = "not.l abs.W", .diagnostic = OPCODE,
     .words = {0x46b8, 0x1850}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x1850, 4, 0x0000ffff}}, .ram_after = {{0x1850, 4, 0xffff0000}}},
    /* DIVS.W, PRM section 4 (4-93): a 32-bit dividend over a 16-bit divisor gives
     * a 16-bit quotient in the low word and the remainder in the high word; the
     * remainder takes the dividend's sign. N and Z come from the quotient; V is
     * set when the quotient does not fit in 16 signed bits, and then the
     * destination is unchanged. N and Z after an overflow are undefined in the
     * manual and follow the corpus (N set, Z clear). */
    {.name = "divs.w D1,D0: 100000/7 = 14285 remainder 5", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D0, 100000}, {D1, 7}}, .regs_after = {{D0, 0x000537cd}}},
    {.name = "divs.w D1,D0: 100000/3 = 33333 overflows, D0 unchanged, N and V set, Z and C clear, X kept", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x271a, .pc_after = 0x1002,
     .regs = {{D0, 100000}, {D1, 3}}},
    {.name = "divs.w D1,D0: -7/2 = -3 remainder -1 (the dividend's sign)", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 0xfffffff9}, {D1, 2}}, .regs_after = {{D0, 0xfffffffd}}},
    {.name = "divs.w D1,D0: 7/-2 = -3 remainder 1", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 7}, {D1, 0xfffe}}, .regs_after = {{D0, 0x0001fffd}}},
    {.name = "divs.w D1,D0: -65536/2 = -32768 is the smallest quotient that fits", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 0xffff0000}, {D1, 2}}, .regs_after = {{D0, 0x00008000}}},
    {.name = "divs.w D1,D0: 65536/2 = 32768 overflows", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x271a, .pc_after = 0x1002,
     .regs = {{D0, 0x10000}, {D1, 2}}},
    {.name = "divs.w D1,D0: -65538/2 = -32769 overflows", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x271a, .pc_after = 0x1002,
     .regs = {{D0, 0xfffefffe}, {D1, 2}}},
    {.name = "divs.w D1,D0: 0x80000000/-1 = 2^31 overflows without a host divide trap", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x2700, .sr_after = 0x270a, .pc_after = 0x1002,
     .regs = {{D0, 0x80000000}, {D1, 0xffff}}},
    {.name = "divs.w D1,D0: 1/3 = 0 remainder 1 sets Z", .diagnostic = OPCODE,
     .words = {0x81c1}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D0, 1}, {D1, 3}}, .regs_after = {{D0, 0x00010000}}},
    {.name = "divs.w d16(A0),D0: 100/-10 = -10", .diagnostic = OPCODE,
     .words = {0x81e8, 0x0010}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .regs = {{D0, 100}}, .ram = {{0x1810, 2, 0xfff6}}, .regs_after = {{D0, 0x0000fff6}}},
    {.name = "divs.w (A1)+,D2: 16/3 = 5 remainder 1, A1 steps by 2", .diagnostic = OPCODE,
     .words = {0x85d9}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D2, 16}}, .ram = {{0x1900, 2, 3}}, .regs_after = {{D2, 0x00010005}, {A1, 0x1902}}},
    {.name = "divs.w #imm,D0: 100/5 = 20", .diagnostic = OPCODE,
     .words = {0x81fc, 0x0005}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .regs = {{D0, 100}}, .regs_after = {{D0, 0x00000014}}},
    {.name = "divs.w d16(PC),D0: 10/-3 = -3 remainder 1", .diagnostic = OPCODE,
     .words = {0x81fa, 0x0010}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .regs = {{D0, 10}}, .ram = {{0x1012, 2, 0xfffd}}, .regs_after = {{D0, 0x0001fffd}}},
    /* MULS.W, PRM section 4 (4-133): the signed 16-bit source times the signed low
     * word of Dn gives a 32-bit product in all of Dn (the upper word of Dn and of
     * a register source are ignored). N and Z come from the product; V and C are
     * cleared and X is not affected. */
    {.name = "muls.w D3,D5: -2 x 3 = -6, N set, V and C cleared, X kept", .diagnostic = OPCODE,
     .words = {0xcbc3}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D5, 0xfffffffa}}},
    {.name = "muls.w D1,D0: -3 x 5 = -15", .diagnostic = OPCODE,
     .words = {0xc1c1}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 0x1122fffd}, {D1, 5}}, .regs_after = {{D0, 0xfffffff1}}},
    {.name = "muls.w D1,D0: -32768 x -32768 = 0x40000000, N clear, no overflow flag", .diagnostic = OPCODE,
     .words = {0xc1c1}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D0, 0x8000}, {D1, 0x8000}}, .regs_after = {{D0, 0x40000000}}},
    {.name = "muls.w D1,D0: a zero product sets Z although the upper word of D0 was nonzero", .diagnostic = OPCODE,
     .words = {0xc1c1}, .sr = 0x271b, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D0, 0x12340000}, {D1, 7}}, .regs_after = {{D0, 0}}},
    {.name = "muls.w D1,D0: -32768 x 32767 = 0xc0008000, the upper word of D0 is replaced", .diagnostic = OPCODE,
     .words = {0xc1c1}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 0xabcd8000}, {D1, 0x7fff}}, .regs_after = {{D0, 0xc0008000}}},
    {.name = "muls.w D1,D0: the upper word of the source register is ignored, 3 x 2 = 6", .diagnostic = OPCODE,
     .words = {0xc1c1}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D0, 3}, {D1, 0xffff0002}}, .regs_after = {{D0, 6}}},
    {.name = "muls.w (A0),D1: 30600 x -10 = -306000 (0x7788 x 0xfff6)", .diagnostic = OPCODE,
     .words = {0xc3d0}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0xfff6}}, .regs_after = {{D1, 0xfffb54b0}}},
    {.name = "muls.w (A1)+,D1: 30600 x 2 = 61200, A1 steps by 2", .diagnostic = OPCODE,
     .words = {0xc3d9}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 2}}, .regs_after = {{D1, 0xef10}, {A1, 0x1902}}},
    {.name = "muls.w d16(A0),D1: 30600 x -32768 = 0xc43c0000", .diagnostic = OPCODE,
     .words = {0xc3e8, 0x0010}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x1810, 2, 0x8000}}, .regs_after = {{D1, 0xc43c0000}}},
    {.name = "muls.w #imm,D1: 30600 x 3 = 91800", .diagnostic = OPCODE,
     .words = {0xc3fc, 0x0003}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .regs_after = {{D1, 0x16698}}},
    /* MOVE to CCR, PRM section 4 (4-123): a word from a data mode; only its low
     * five bits (X N Z V C) are written, so the system byte of SR, including the
     * supervisor bit and the interrupt mask, stays. */
    {.name = "move.w D0,CCR: 0xffe5 writes only the low five bits (0x05) and keeps S and the mask", .diagnostic = OPCODE,
     .words = {0x44c0}, .sr = 0x2318, .sr_after = 0x2305, .pc_after = 0x1002,
     .regs = {{D0, 0x1122ffe5}}},
    {.name = "move.w D0,CCR: a source of zero clears every condition code", .diagnostic = OPCODE,
     .words = {0x44c0}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D0, 0xabcd0000}}},
    {.name = "move.w (A0),CCR: 0xffe0 clears the condition codes", .diagnostic = OPCODE,
     .words = {0x44d0}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0xffe0}}},
    {.name = "move.w (A1)+,CCR: A1 steps by 2", .diagnostic = OPCODE,
     .words = {0x44d9}, .sr = 0x2700, .sr_after = 0x2702, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 2}}, .regs_after = {{A1, 0x1902}}},
    {.name = "move.w #imm,CCR: 0xff15 gives X, Z and C", .diagnostic = OPCODE,
     .words = {0x44fc, 0xff15}, .sr = 0x2700, .sr_after = 0x2715, .pc_after = 0x1004},
    /* JMP, PRM section 4 (4-109): the program counter becomes the effective
     * address of a control mode. Nothing is pushed and no flag changes; a
     * PC-relative base is the address of the extension word. */
    {.name = "jmp (A0)", .diagnostic = OPCODE,
     .words = {0x4ed0}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1800},
    {.name = "jmp d16(A0): 0x1800 + 0x10", .diagnostic = OPCODE,
     .words = {0x4ee8, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1810},
    {.name = "jmp d8(A0,D3.W): brief word 0x3004 is A0 + D3(0x10) + 4", .diagnostic = OPCODE,
     .words = {0x4ef0, 0x3004}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1814,
     .regs = {{D3, 0x10}}},
    {.name = "jmp abs.W: the extension word is the target", .diagnostic = OPCODE,
     .words = {0x4ef8, 0x2000}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x2000},
    {.name = "jmp abs.L: two extension words give the target", .diagnostic = OPCODE,
     .words = {0x4ef9, 0x0000, 0x2100}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x2100},
    {.name = "jmp d16(PC): the base is the extension word's own address 0x1002", .diagnostic = OPCODE,
     .words = {0x4efa, 0x0010}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1012},
    {.name = "jmp d8(PC,D3.W): 0x1002 + D3(0x10) + 4", .diagnostic = OPCODE,
     .words = {0x4efb, 0x3004}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1016,
     .regs = {{D3, 0x10}}},
    /* TAS, PRM section 4 (4-189): N is bit 7 of the byte and Z is set when it is
     * zero; V and C are cleared, X is not affected; then bit 7 of the destination
     * byte is set. TAS is not in the vendored corpus (the upstream marks it as not
     * verified), so these vectors, written from the manual, are its evidence. The
     * memory forms read and write RAM only. */
    {.name = "tas D0: byte 0x44 has N and Z clear, V and C cleared, X kept, bit 7 set in the low byte only", .diagnostic = OPCODE,
     .words = {0x4ac0}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233c4}}},
    {.name = "tas D1: a zero byte sets Z and becomes 0x80, X clear stays clear", .diagnostic = OPCODE,
     .words = {0x4ac1}, .sr = 0x270f, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D1, 0x55667700}}, .regs_after = {{D1, 0x55667780}}},
    {.name = "tas D2: byte 0x80 sets N and stays 0x80", .diagnostic = OPCODE,
     .words = {0x4ac2}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs = {{D2, 0x99aabb80}}},
    {.name = "tas D3: byte 0x7f has N clear and becomes 0xff", .diagnostic = OPCODE,
     .words = {0x4ac3}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D3, 0x7f}}, .regs_after = {{D3, 0xff}}},
    {.name = "tas (A0): a zero byte in memory becomes 0x80 and sets Z", .diagnostic = OPCODE,
     .words = {0x4ad0}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .ram = {{0x1800, 1, 0x00}}, .ram_after = {{0x1800, 1, 0x80}}},
    {.name = "tas (A1)+: byte 0x80 sets N, A1 steps by 1", .diagnostic = OPCODE,
     .words = {0x4ad9}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .ram = {{0x1900, 1, 0x80}}, .regs_after = {{A1, 0x1901}}},
    {.name = "tas -(A2): A2 drops by 1 and 0x7f becomes 0xff", .diagnostic = OPCODE,
     .words = {0x4ae2}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram = {{0x19ff, 1, 0x7f}}, .regs_after = {{A2, 0x19ff}}, .ram_after = {{0x19ff, 1, 0xff}}},
    {.name = "tas -(A7): the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x4ae7}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .ram = {{0x7ffe, 1, 0x00}}, .regs_after = {{A7, 0x7ffe}}, .ram_after = {{0x7ffe, 1, 0x80}}},
    {.name = "tas (A7)+: the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x4adf}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002,
     .ram = {{0x8000, 1, 0x00}}, .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 1, 0x80}}},
    {.name = "tas d16(A0): 0x0f becomes 0x8f", .diagnostic = OPCODE,
     .words = {0x4ae8, 0x0010}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x1810, 1, 0x0f}}, .ram_after = {{0x1810, 1, 0x8f}}},
    {.name = "tas d8(A0,D3.W): brief word 0x3004 addresses A0 + 0x10 + 4", .diagnostic = OPCODE,
     .words = {0x4af0, 0x3004}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .regs = {{D3, 0x10}}, .ram = {{0x1814, 1, 0x01}}, .ram_after = {{0x1814, 1, 0x81}}},
    {.name = "tas abs.W: a zero byte becomes 0x80", .diagnostic = OPCODE,
     .words = {0x4af8, 0x1820}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1004,
     .ram_after = {{0x1820, 1, 0x80}}},
    {.name = "tas abs.L: byte 0xff sets N and stays 0xff", .diagnostic = OPCODE,
     .words = {0x4af9, 0x0000, 0x1830}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1006,
     .ram = {{0x1830, 1, 0xff}}},
    /* TRAPV, PRM section 4 (4-191): with V clear nothing happens but the PC
     * advance. With V set the manual takes the TRAPV exception; that is Phase 19,
     * so until then the instruction faults as an unsupported opcode with nothing
     * changed (the failure table holds that row). */
    {.name = "trapv with V clear and CCR 0x00 only advances the PC", .diagnostic = OPCODE,
     .words = {0x4e76}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002},
    {.name = "trapv with V clear and CCR 0x1d (X N Z C) changes nothing", .diagnostic = OPCODE,
     .words = {0x4e76}, .sr = 0x271d, .sr_after = 0x271d, .pc_after = 0x1002},
    /* NEGX, PRM section 4 (4-143): 0 minus the destination minus X at the operand
     * size. X and C take the borrow, N is the sign, V is set when the destination
     * and the result are both negative, and Z is cleared by a nonzero result and
     * otherwise left as it was. */
    {.name = "negx.b D0: 0-0x44-1 = 0xbb, borrow, N set, set Z cleared", .diagnostic = OPCODE,
     .words = {0x4000}, .sr = 0x2714, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233bb}}},
    {.name = "negx.b D0: 0-0-0 = 0 keeps a set Z and no borrow", .diagnostic = OPCODE,
     .words = {0x4000}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}},
    {.name = "negx.b D0: 0-0-0 = 0 leaves a clear Z clear", .diagnostic = OPCODE,
     .words = {0x4000}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}},
    {.name = "negx.b D0: 0-0-X(1) = 0xff, borrow, set Z cleared", .diagnostic = OPCODE,
     .words = {0x4000}, .sr = 0x2714, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}, .regs_after = {{D0, 0x112233ff}}},
    {.name = "negx.b D0: 0-0x80 = 0x80 overflows (V), borrow, N", .diagnostic = OPCODE,
     .words = {0x4000}, .sr = 0x2700, .sr_after = 0x271b, .pc_after = 0x1002,
     .regs = {{D0, 0x11223380}}},
    {.name = "negx.w D1: 0-0x7788-X(1) = 0x8877, the upper word is kept", .diagnostic = OPCODE,
     .words = {0x4041}, .sr = 0x2710, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs_after = {{D1, 0x55668877}}},
    {.name = "negx.l D2: 0-0x99aabbcc = 0x66554434, borrow, no overflow", .diagnostic = OPCODE,
     .words = {0x4082}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .regs_after = {{D2, 0x66554434}}},
    {.name = "negx.l D6: 0-0x80000000 = 0x80000000 overflows", .diagnostic = OPCODE,
     .words = {0x4086}, .sr = 0x2700, .sr_after = 0x271b, .pc_after = 0x1002},
    {.name = "negx.b (A0): 0-1 = 0xff in memory", .diagnostic = OPCODE,
     .words = {0x4010}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1800, 1, 1}}, .ram_after = {{0x1800, 1, 0xff}}},
    {.name = "negx.w -(A1): 0-1-X(1) = 0xfffe, A1 drops by 2", .diagnostic = OPCODE,
     .words = {0x4061}, .sr = 0x2710, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x18fe, 2, 1}}, .regs_after = {{A1, 0x18fe}}, .ram_after = {{0x18fe, 2, 0xfffe}}},
    {.name = "negx.l (A2)+: a zero long with X clear keeps Z, A2 steps by 4", .diagnostic = OPCODE,
     .words = {0x409a}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs_after = {{A2, 0x1a04}}},
    {.name = "negx.w d16(A0): 0-0x8000 = 0x8000 overflows", .diagnostic = OPCODE,
     .words = {0x4068, 0x0010}, .sr = 0x2700, .sr_after = 0x271b, .pc_after = 0x1004,
     .ram = {{0x1810, 2, 0x8000}}},
    {.name = "negx.l abs.W: 0-5 = 0xfffffffb", .diagnostic = OPCODE,
     .words = {0x40b8, 0x1840}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1004,
     .ram = {{0x1840, 4, 5}}, .ram_after = {{0x1840, 4, 0xfffffffb}}},
    /* NBCD, PRM section 4 (4-142): 0 minus the packed BCD byte minus X, a ten's
     * complement. The result, C and X (the decimal borrow) and Z (cleared by a
     * nonzero result, otherwise unchanged) are the manual's; N and V are Undefined
     * there, so their values here follow the corpus rule of src/cpu_operand.h and
     * are not accuracy evidence. */
    {.name = "nbcd D0: 0-19 = 81 with a borrow", .diagnostic = OPCODE,
     .words = {0x4800}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs = {{D0, 0x11223319}}, .regs_after = {{D0, 0x11223381}}},
    {.name = "nbcd D0: 00 with X clear leaves Z unchanged (set) and no borrow", .diagnostic = OPCODE,
     .words = {0x4800}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}},
    {.name = "nbcd D0: 00 with X clear leaves a clear Z clear", .diagnostic = OPCODE,
     .words = {0x4800}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}},
    {.name = "nbcd D0: 0-00-X(1) = 99 with a borrow, Z cleared", .diagnostic = OPCODE,
     .words = {0x4800}, .sr = 0x2714, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}, .regs_after = {{D0, 0x11223399}}},
    {.name = "nbcd D0: 0-99 = 01 with a borrow", .diagnostic = OPCODE,
     .words = {0x4800}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .regs = {{D0, 0x11223399}}, .regs_after = {{D0, 0x11223301}}},
    {.name = "nbcd (A0): 0-10 = 90 with a borrow in memory", .diagnostic = OPCODE,
     .words = {0x4810}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1800, 1, 0x10}}, .ram_after = {{0x1800, 1, 0x90}}},
    {.name = "nbcd -(A7): the byte step on A7 is 2, 00 keeps a set Z", .diagnostic = OPCODE,
     .words = {0x4827}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs_after = {{A7, 0x7ffe}}},
    /* Scc, PRM section 4 (4-175, Table 3-19): the byte is 0xff when the condition
     * is true and 0x00 when false; no flag changes and, on a data register, only
     * the low byte is written. This is a literal truth table of every condition
     * in both outcomes, written from Table 3-19 and not from the decoder. */
    SCC(0, "t", 0x00, 0xff),
    SCC(0, "t", 0x1f, 0xff),
    SCC(1, "f", 0x00, 0x00),
    SCC(1, "f", 0x1f, 0x00),
    SCC(2, "hi", 0x08, 0xff),
    SCC(2, "hi", 0x01, 0x00),
    SCC(2, "hi", 0x04, 0x00),
    SCC(3, "ls", 0x01, 0xff),
    SCC(3, "ls", 0x04, 0xff),
    SCC(3, "ls", 0x0a, 0x00),
    SCC(4, "cc", 0x00, 0xff),
    SCC(4, "cc", 0x01, 0x00),
    SCC(5, "cs", 0x01, 0xff),
    SCC(5, "cs", 0x1e, 0x00),
    SCC(6, "ne", 0x1b, 0xff),
    SCC(6, "ne", 0x04, 0x00),
    SCC(7, "eq", 0x04, 0xff),
    SCC(7, "eq", 0x1b, 0x00),
    SCC(8, "vc", 0x1d, 0xff),
    SCC(8, "vc", 0x02, 0x00),
    SCC(9, "vs", 0x02, 0xff),
    SCC(9, "vs", 0x1d, 0x00),
    SCC(10, "pl", 0x17, 0xff),
    SCC(10, "pl", 0x08, 0x00),
    SCC(11, "mi", 0x08, 0xff),
    SCC(11, "mi", 0x17, 0x00),
    SCC(12, "ge", 0x00, 0xff),
    SCC(12, "ge", 0x0a, 0xff),
    SCC(12, "ge", 0x08, 0x00),
    SCC(12, "ge", 0x02, 0x00),
    SCC(13, "lt", 0x08, 0xff),
    SCC(13, "lt", 0x02, 0xff),
    SCC(13, "lt", 0x00, 0x00),
    SCC(13, "lt", 0x0a, 0x00),
    SCC(14, "gt", 0x00, 0xff),
    SCC(14, "gt", 0x0a, 0xff),
    SCC(14, "gt", 0x04, 0x00),
    SCC(14, "gt", 0x08, 0x00),
    SCC(14, "gt", 0x0e, 0x00),
    SCC(15, "le", 0x04, 0xff),
    SCC(15, "le", 0x08, 0xff),
    SCC(15, "le", 0x02, 0xff),
    SCC(15, "le", 0x00, 0x00),
    SCC(15, "le", 0x0a, 0x00),
    {.name = "st (A0): memory byte 0x12 becomes 0xff", .diagnostic = OPCODE,
     .words = {0x50d0}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .ram = {{0x1800, 1, 0x12}}, .ram_after = {{0x1800, 1, 0xff}}},
    {.name = "sf (A1)+: byte 0x55 becomes 0x00, A1 steps by 1, flags kept", .diagnostic = OPCODE,
     .words = {0x51d9}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .ram = {{0x1900, 1, 0x55}}, .regs_after = {{A1, 0x1901}}, .ram_after = {{0x1900, 1, 0}}},
    {.name = "st -(A7): the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x50e7}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{A7, 0x7ffe}}, .ram_after = {{0x7ffe, 1, 0xff}}},
    {.name = "seq d16(A0) with Z set writes 0xff", .diagnostic = OPCODE,
     .words = {0x57e8, 0x0010}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1004,
     .ram_after = {{0x1810, 1, 0xff}}},
    {.name = "st d8(A0,D3.W): brief word 0x3004", .diagnostic = OPCODE,
     .words = {0x50f0, 0x3004}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs = {{D3, 0x10}}, .ram = {{0x1814, 1, 0x77}}, .ram_after = {{0x1814, 1, 0xff}}},
    {.name = "sf abs.W: byte 0xaa becomes 0x00", .diagnostic = OPCODE,
     .words = {0x51f8, 0x1820}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .ram = {{0x1820, 1, 0xaa}}, .ram_after = {{0x1820, 1, 0}}},
    {.name = "st abs.L: byte 0x11 becomes 0xff", .diagnostic = OPCODE,
     .words = {0x50f9, 0x0000, 0x1830}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram = {{0x1830, 1, 0x11}}, .ram_after = {{0x1830, 1, 0xff}}},
    /* BTST, BCHG, BCLR and BSET, PRM section 4 (4-26, 4-23, 4-25, 4-28): Z is the
     * complement of the tested bit before the change and no other flag changes.
     * The bit number is taken modulo 32 on a data register and modulo 8 on memory
     * or an immediate byte; the static form reads it from the extension word that
     * precedes the destination's extension words. BTST never writes. */
    {.name = "btst D3,D0: bit 3 of 0x44 is clear, Z set, D0 unchanged", .diagnostic = OPCODE,
     .words = {0x0700}, .sr = 0x271b, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs = {{D3, 3}}},
    {.name = "btst D3,D0: bit 2 of 0x44 is set, Z cleared", .diagnostic = OPCODE,
     .words = {0x0700}, .sr = 0x271f, .sr_after = 0x271b, .pc_after = 0x1002,
     .regs = {{D3, 2}}},
    {.name = "bchg D1,D0: bit number 33 is taken modulo 32 (bit 1), clear so Z set, then set", .diagnostic = OPCODE,
     .words = {0x0340}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D1, 33}}, .regs_after = {{D0, 0x11223346}}},
    {.name = "bclr D1,D0: bit number 70 is bit 6 modulo 32, set so Z cleared, then cleared", .diagnostic = OPCODE,
     .words = {0x0380}, .sr = 0x271f, .sr_after = 0x271b, .pc_after = 0x1002,
     .regs = {{D1, 70}}, .regs_after = {{D0, 0x11223304}}},
    {.name = "bset D1,D0: bit number 95 is bit 31 modulo 32, clear so Z set, then set", .diagnostic = OPCODE,
     .words = {0x03c0}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D1, 0x5f}}, .regs_after = {{D0, 0x91223344}}},
    {.name = "bchg D1,(A0): bit number 11 is bit 3 modulo 8 of the memory byte, set so Z cleared", .diagnostic = OPCODE,
     .words = {0x0350}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D1, 11}}, .ram = {{0x1800, 1, 0x08}}, .ram_after = {{0x1800, 1, 0x00}}},
    {.name = "bclr D1,(A1)+: bit number 15 is bit 7 of the byte, A1 steps by 1", .diagnostic = OPCODE,
     .words = {0x0399}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D1, 15}}, .ram = {{0x1900, 1, 0x80}}, .regs_after = {{A1, 0x1901}}, .ram_after = {{0x1900, 1, 0}}},
    {.name = "bset D1,-(A2): bit 0 of a zero byte, Z set, A2 drops by 1", .diagnostic = OPCODE,
     .words = {0x03e2}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D1, 8}}, .ram = {{0x19ff, 1, 0}}, .regs_after = {{A2, 0x19ff}}, .ram_after = {{0x19ff, 1, 1}}},
    {.name = "btst D1,(A0): the memory byte is left as it was", .diagnostic = OPCODE,
     .words = {0x0310}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs = {{D1, 3}}, .ram = {{0x1800, 1, 0x08}}},
    {.name = "btst #5,D0: static bit 5 of 0x44 is clear, Z set", .diagnostic = OPCODE,
     .words = {0x0800, 0x0005}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1004},
    {.name = "bchg #33,D0: the static bit number 33 is bit 1 modulo 32", .diagnostic = OPCODE,
     .words = {0x0840, 0x0021}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1004,
     .regs_after = {{D0, 0x11223346}}},
    {.name = "bclr #0x45,(A0): the static bit number 0x45 is bit 5 modulo 8, set so Z cleared", .diagnostic = OPCODE,
     .words = {0x0890, 0x0045}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1800, 1, 0x20}}, .ram_after = {{0x1800, 1, 0}}},
    {.name = "bset #7,(A7)+: the byte step on A7 is 2", .diagnostic = OPCODE,
     .words = {0x08df, 0x0007}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1004,
     .ram = {{0x8000, 1, 0}}, .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 1, 0x80}}},
    {.name = "bchg #1,d16(A0): the bit number word precedes the displacement", .diagnostic = OPCODE,
     .words = {0x0868, 0x0001, 0x0010}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram = {{0x1810, 1, 0xff}}, .ram_after = {{0x1810, 1, 0xfd}}},
    {.name = "btst #7,d16(PC): the PC base is the displacement word at 0x1004", .diagnostic = OPCODE,
     .words = {0x083a, 0x0007, 0x0010}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram = {{0x1014, 1, 0x80}}},
    {.name = "bclr D1,abs.W: bit 1 of 0x03", .diagnostic = OPCODE,
     .words = {0x03b8, 0x1820}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs = {{D1, 1}}, .ram = {{0x1820, 1, 3}}, .ram_after = {{0x1820, 1, 1}}},
    {.name = "bset #3,abs.L: three extension words", .diagnostic = OPCODE,
     .words = {0x08f9, 0x0003, 0x0000, 0x1830}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1008,
     .ram_after = {{0x1830, 1, 0x08}}},
    {.name = "bchg D1,d8(A0,D3.W): brief word 0x3004", .diagnostic = OPCODE,
     .words = {0x0370, 0x3004}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs = {{D1, 2}, {D3, 0x10}}, .ram = {{0x1814, 1, 0x04}}, .ram_after = {{0x1814, 1, 0}}},
    {.name = "btst D1,#imm: bit number 15 is bit 7 of the immediate byte, set so Z cleared", .diagnostic = OPCODE,
     .words = {0x033c, 0x0081}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs = {{D1, 15}}},
    {.name = "btst D1,d16(PC): bit 0 of a zero byte at 0x1012, Z set", .diagnostic = OPCODE,
     .words = {0x033a, 0x0010}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1004,
     .regs = {{D1, 0}}},
    {.name = "btst #3,(A0): the memory byte is left as it was", .diagnostic = OPCODE,
     .words = {0x0810, 0x0003}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1800, 1, 0x08}}},
};

/* Near misses that must fault in every profile: EXT accepts only the register
 * form, so the other effective-address codes of these opcodes stay refused (the
 * address-register code is invalid and the memory codes belong to MOVEM). */
static const uint16_t unlisted[] = {
    0x4888, 0x48c8,                 /* An codes of EXT.W and EXT.L */
    0x48a8, 0x48e8, 0x48d0, 0x4890, /* MOVEM d16(An) and (An) forms */
    0x4e60, 0x4e74,                 /* MOVE USP, RTD: neighbours of RTR and LINK */
    0xc180, 0xd1a0, 0x91a8,         /* the unlisted ADDX, SUBX and EXG opmodes */
    0x027c, 0x007c, 0x0a7c, 0x0a3d, /* the SR immediates and an unlisted immediate form */
    /* Effective-address modes the manual does not allow stay refused (PRM section 2
     * tables of each instruction): a PC-relative or immediate destination, an
     * address register where only data is allowed, and the encodings of PACK,
     * UNPK and CMPM that share the logical opcodes. */
    0x837a, 0x837c, 0x8340, 0x8348, 0x0008, 0x0208, 0x0a08, 0x003a, 0x0a3a, 0x0a3b,
    0xb13a, 0xb13c, 0xb108, 0xb148, 0x4608, 0x463a, 0x463c, 0x81c8, 0x81fd, 0x80c8,
    0x8008, 0xc008, 0xc048, 0xc1c8,
    0x4ec8, 0x4ed8, 0x4ee0, 0x4efc, 0x44c8, /* JMP An, (An)+, -(An), #imm and MOVE An,CCR */
    0x4ac8, 0x4afa, 0x4afc, 0x4808, 0x4048, 0x40c0, /* TAS An, d16(PC) and the ILLEGAL word; NBCD An; NEGX An; MOVE from SR */
    0x50fa, 0x50fc, 0x50c8, 0x083c, 0x0848, 0x017a, 0x01fc, /* Scc d16(PC) and #imm, DBT; bit operations on #imm, An and PC */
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
    /* DIVS, PRM 4-93: a zero divisor is the project's JW_FAULT_DIVIDE_BY_ZERO at
     * the instruction address (not a 68000 exception before profile 4), with no
     * state change, including an (An)+ source whose increment must not happen. */
    {.name = "divs.w D1,D0 with a zero divisor", .words = {0x81c1}, .regs = {{D1, 0x55660000}},
     .fault = JW_FAULT_DIVIDE_BY_ZERO, .address = 0x1000},
    {.name = "divs.w d16(A0),D0 with a zero divisor read through an extension word", .words = {0x81e8, 0x0010},
     .fault = JW_FAULT_DIVIDE_BY_ZERO, .address = 0x1000},
    {.name = "divs.w (A1)+,D0 with a zero divisor leaves A1 unchanged", .words = {0x81d9},
     .fault = JW_FAULT_DIVIDE_BY_ZERO, .address = 0x1000},
    {.name = "divs.w (A0),D0 from outside RAM", .words = {0x81d0}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    /* Read-modify-write destinations are RAM only: a device address faults with
     * nothing read or written, so a device register is never touched twice. */
    {.name = "ori.b #imm,(A0) at a device address", .words = {0x0010, 0x0001}, .regs = {{A0, 0xf00000}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "andi.w #imm,(A0) at the palette", .words = {0x0250, 0x00ff}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "eor.l D0,(A0) at a device address", .words = {0xb190}, .regs = {{A0, 0xf00050}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00050},
    {.name = "not.w (A0) at a device address", .words = {0x4650}, .regs = {{A0, 0xf00402}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00402},
    {.name = "or.w D0,(A0)+ at the palette leaves A0 unchanged", .words = {0x8158}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "and.l D0,(A0) at the last long of RAM plus 2", .words = {0xc190}, .regs = {{A0, 0x1ffffe}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1ffffe},
    {.name = "eor.w D0,(A0) at an odd address", .words = {0xb150}, .regs = {{A0, 0x1801}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1801},
    {.name = "not.l (A0) at address 0x200000", .words = {0x4690}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "or.w D0,-(A1) whose decremented address is outside RAM leaves A1 unchanged", .words = {0x8161},
     .regs = {{A1, 0x200002}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "or.b D1,abs.W with a negative extension word", .words = {0x8338, 0x8000},
     .fault = JW_FAULT_ADDRESS, .address = 0xffff8000},
    {.name = "or.l #imm,D0 whose immediate crosses the end of RAM", .words = {0x80bc}, .pc = 0x1ffffc,
     .fault = JW_FAULT_ADDRESS, .address = 0x1ffffe},
    {.name = "ori.l #imm,d16(A0) whose immediate crosses the end of RAM", .words = {0x00a8}, .pc = 0x1ffffc,
     .fault = JW_FAULT_ADDRESS, .address = 0x1ffffe},
    {.name = "and.w d16(A0),D0 whose extension word is outside RAM", .words = {0xc068}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "or.b D1,D0 whose successor is outside RAM", .words = {0x8001}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "eor.b D1,D0 whose successor is outside RAM", .words = {0xb300}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "and.w D1,D0 whose successor is outside RAM", .words = {0xc041}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "not.l D0 whose successor is outside RAM", .words = {0x4680}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "divs.w D1,D0 whose successor is outside RAM", .words = {0x81c1}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "ori.b #imm,D0 whose successor is outside RAM", .words = {0x0000, 0x0001}, .pc = 0x1ffffc,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    /* JMP pushes nothing and leaves the machine unchanged when its target cannot
     * be fetched: an odd target, a target outside RAM, a device address and an
     * extension word outside RAM. */
    {.name = "jmp (A0) to an odd target", .words = {0x4ed0}, .regs = {{A0, 0x1801}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1801},
    {.name = "jmp (A0) to a target outside RAM", .words = {0x4ed0}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "jmp abs.L to a device address", .words = {0x4ef9, 0x00f0, 0x0000},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "jmp abs.W with a negative extension word", .words = {0x4ef8, 0x8000},
     .fault = JW_FAULT_ADDRESS, .address = 0xffff8000},
    {.name = "jmp d16(An) whose extension word is outside RAM", .words = {0x4ee8}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    /* MULS and MOVE to CCR read their source through the bus, so an address that
     * is neither RAM nor a device faults at that address with nothing changed. */
    {.name = "muls.w (A0),D1 from outside RAM", .words = {0xc3d0}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "muls.w (A1)+,D1 from outside RAM leaves A1 unchanged", .words = {0xc3d9}, .regs = {{A1, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "move.w (A0),CCR from outside RAM", .words = {0x44d0}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    /* TAS, Scc, NEGX, NBCD and the modifying bit operations are read-modify-write
     * and require RAM (D-06): a device or out-of-RAM address faults at that address
     * with nothing read, written or stepped. TRAPV with V set (CCR 0x1f here) is
     * the unsupported-opcode fault at the instruction, the exception being
     * Phase 19. */
    {.name = "trapv with V set faults as an unsupported opcode at the instruction", .words = {0x4e76},
     .fault = JW_FAULT_UNSUPPORTED_OPCODE, .address = 0x1000},
    {.name = "tas (A0) at a device address", .words = {0x4ad0}, .regs = {{A0, 0xf00000}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "tas (A0) outside RAM", .words = {0x4ad0}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "tas -(A0) whose decremented address is outside RAM leaves A0 unchanged", .words = {0x4ae0},
     .regs = {{A0, 0x200001}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "tas (A0)+ at the palette leaves A0 unchanged", .words = {0x4ad8}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "scc (A0) at a device address", .words = {0x50d0}, .regs = {{A0, 0xf00000}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "scc (A0)+ at the palette leaves A0 unchanged", .words = {0x57d8}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "scc -(A0) whose decremented address is outside RAM leaves A0 unchanged", .words = {0x50e0},
     .regs = {{A0, 0x200001}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "negx.l (A0) at an odd address", .words = {0x4090}, .regs = {{A0, 0x1801}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1801},
    {.name = "negx.w (A0) at the palette", .words = {0x4050}, .regs = {{A0, 0xf00402}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00402},
    {.name = "negx.l (A0)+ at the palette leaves A0 unchanged", .words = {0x4098}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "nbcd (A0) at a device address", .words = {0x4810}, .regs = {{A0, 0xf00000}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "nbcd (A0)+ at the palette leaves A0 unchanged", .words = {0x4818}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "bchg D1,(A0) at a device address", .words = {0x0350}, .regs = {{A0, 0xf00000}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "bclr D1,(A0) at address 0x200000", .words = {0x0390}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "bset #imm,(A0) at a device address", .words = {0x08d0, 0x0001}, .regs = {{A0, 0xf00050}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00050},
    {.name = "bclr D1,-(A0) whose decremented address is outside RAM leaves A0 unchanged", .words = {0x03a0},
     .regs = {{A0, 0x200001}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "btst #imm,(A0) outside RAM", .words = {0x0810, 0x0001}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "bchg #imm,D0 whose bit number word is outside RAM", .words = {0x0840}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "bchg #imm,D0 whose successor is outside RAM", .words = {0x0840, 0x0001}, .pc = 0x1ffffc,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "btst D1,D0 whose successor is outside RAM", .words = {0x0300}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "negx.b D0 whose successor is outside RAM", .words = {0x4000}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "nbcd D0 whose successor is outside RAM", .words = {0x4800}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "scc D0 whose successor is outside RAM", .words = {0x50c0}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "tas D0 whose successor is outside RAM", .words = {0x4ac0}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "muls.w D1,D0 whose successor is outside RAM", .words = {0xc1c1}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "move.w D0,CCR whose successor is outside RAM", .words = {0x44c0}, .pc = 0x1ffffe,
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
    const uint16_t orw[] = {0x8161}, divs[] = {0x81d9};
    const uint16_t tas[] = {0x4ae0}, scc[] = {0x50e0}, negx[] = {0x4098};
    unsigned noticed = 0;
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
    /* OR.W D0,-(A1) failing at the store: the predecrement must not be kept. */
    set_up(m, 2, orw, 1, 0x271f);
    m->state.a[1] = 0x200002;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[1] = 0x200000;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: or.w kept the -(A1) update when the store failed\n");
        ++noticed;
    }
    /* DIVS.W (A1)+,D0 with a zero divisor: the postincrement must not be kept. */
    set_up(m, 2, divs, 1, 0x271f);
    CHECK(!failed_atomic(m, before, JW_FAULT_DIVIDE_BY_ZERO));
    m->state.a[1] += 2;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: divs kept the (A1)+ update after a zero divisor\n");
        ++noticed;
    }
    /* TAS -(A0) failing at the byte store: the predecrement must not be kept. */
    set_up(m, 2, tas, 1, 0x271f);
    m->state.a[0] = 0x200001;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[0] = 0x200000;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: tas kept the -(A0) update when the byte store failed\n");
        ++noticed;
    }
    /* Scc -(A0) failing at the byte store. */
    set_up(m, 2, scc, 1, 0x271f);
    m->state.a[0] = 0x200001;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[0] = 0x200000;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: scc kept the -(A0) update when the byte store failed\n");
        ++noticed;
    }
    /* NEGX.L (A0)+ failing on a device address: the postincrement must not be kept. */
    set_up(m, 2, negx, 1, 0x271f);
    m->state.a[0] = 0xf00400;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[0] += 4;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: negx kept the (A0)+ update after the store failed\n");
        ++noticed;
    }
    return noticed == 7 ? 1 : 0;
}

/* --expect-wrong, --wrong-form, --wrong-divs, --wrong-tas, --drop-form and --partial-commit are negative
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
    int first_addx = -1, first_divs = -1, first_tas = -1;
    int wrong_tas = argc == 2 && !strcmp(argv[1], "--wrong-tas");
    int wrong_divs = argc == 2 && !strcmp(argv[1], "--wrong-divs");
    int drop_form = argc == 2 && !strcmp(argv[1], "--drop-form");
    int dropped = -1;
    CHECK(argc == 1 || expect_wrong || wrong_form || wrong_divs || wrong_tas || drop_form || partial);
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    if (partial) return partial_commit(m, other);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_addx < 0; ++i)
        if (!strncmp(rows[i].name, "addx", 4)) first_addx = (int)i;
    CHECK(first_addx >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_divs < 0; ++i)
        if (!strncmp(rows[i].name, "divs", 4)) first_divs = (int)i;
    CHECK(first_divs >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_tas < 0; ++i)
        if (!strncmp(rows[i].name, "tas", 3)) first_tas = (int)i;
    CHECK(first_tas >= 0);
    for (j = 0; drop_form && j < BREADTH_FORMS; ++j)
        if ((breadth_forms[j].flags & FORM_VECTOR) && !(breadth_forms[j].flags & FORM_PENDING)) {
            dropped = (int)j;
            break;
        }
    CHECK(!drop_form || dropped >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i) {
        row checked = rows[i];
        if (drop_form && breadth_matches(&breadth_forms[dropped], checked.words[0])) continue;
        const int perturbed = (expect_wrong && !i) || (wrong_form && (int)i == first_addx) ||
                              (wrong_divs && (int)i == first_divs) || (wrong_tas && (int)i == first_tas);
        if (perturbed) ++checked.regs_after[0].value;
        for (profile = 1; profile <= 3; ++profile)
            if (run_row(m, other, &checked, profile)) {
                if (perturbed) fprintf(stderr, "wrong_expectation\n");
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
