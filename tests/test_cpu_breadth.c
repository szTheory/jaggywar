/* Hand-derived vectors for the instruction forms added by the integer breadth
 * work, run on profiles 1 to 3 over real RAM. Expected values come from the
 * Motorola M68000 Family Programmer's Reference Manual (M68000PRM) section 4
 * (instruction details); each group cites its section and none of them is
 * taken from the decoder. Profiles 2 and 3 must produce the stated change and
 * no other; the diagnostic profile refuses the form and changes nothing.
 * A coverage loop then requires a row for every vector form of the form table.
 *
 * usage: jw-test-cpu-breadth [--expect-wrong | --wrong-form | --wrong-divs | --wrong-tas | --wrong-shift |
 *                             --wrong-immediate-ea | --wrong-jsr-pc | --wrong-cmpw |
 *                             --wrong-movem-d16 | --wrong-movem-store | --wrong-bcc-word |
 *                             --wrong-move-post-disp | --wrong-add-post | --wrong-subb-d16 |
 *                             --wrong-add-ea | --wrong-sub-ea |
 *                             --drop-form | --partial-commit]
 *        jw-test-cpu-breadth --audit [--source-dir DIR] [--build-dir DIR]
 *                            [--drop-flag | --duplicate-row | --hide-vector | --drop-digest |
 *                             --wrong-figure | --structure-only | --leave-pending |
 *                             --drop-class-row | --drop-p4-flag]
 * Every flag but --audit alone is a negative control and must exit 1. The audit
 * checks the evidence of every form row, over the final tables only. */
#include "cpu_rows.h"
#include "cpu_breadth.h"
#include "cpu_pairs.h"
#include "m68000_pins.h"
#include "cpu_exceptions.h"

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
/* One register-count shift of D0 by D1 (opcode word with D1 as the count register),
 * and one immediate-count shift of D0. `after` is the whole of D0 afterwards; only
 * the sized low part of D0 may change. */
#define SH(text, word, ccr, d0, d1, after, ccr_after) \
    {.name = text, .diagnostic = OPCODE, .words = {word}, .sr = 0x2700 | (ccr), \
     .sr_after = 0x2700 | (ccr_after), .pc_after = 0x1002, .regs = {{D0, d0}, {D1, d1}}, \
     .regs_after = {{D0, after}}}
#define SHI(text, word, ccr, d0, after, ccr_after) \
    {.name = text, .diagnostic = OPCODE, .words = {word}, .sr = 0x2700 | (ccr), \
     .sr_after = 0x2700 | (ccr_after), .pc_after = 0x1002, .regs = {{D0, d0}}, \
     .regs_after = {{D0, after}}}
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
    /* JSR d16(PC), PRM section 4: the displacement is relative to the extension
     * word, the return address is the instruction plus 4, and the target is
     * taken before the push. */
    {.name = "jsr d16(PC) forward pushes the address after the extension word", .diagnostic = OPCODE,
     .words = {0x4eba, 0x0008}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x100a,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x00001004}}},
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
    /* MULU.W and DIVU.W with an immediate source, PRM section 4 (4-133 and
     * 4-93): the word immediate is the source. The unsigned multiply puts the
     * 32-bit product in all of Dn; the unsigned divide puts the remainder in
     * the high word and the quotient in the low word. N and Z come from the
     * result, V and C are cleared and X is not affected. */
    {.name = "muluw #2,D3: 3 x 2 = 6, N and Z clear, V and C cleared, X kept", .diagnostic = OPCODE,
     .words = {0xc6fc, 0x0002}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs_after = {{D3, 0x00000006}}},
    {.name = "divuw #2,D3: 6/2 = 3 remainder 0", .diagnostic = OPCODE,
     .words = {0x86fc, 0x0002}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs = {{D3, 0x00000006}}, .regs_after = {{D3, 0x00000003}}},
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
     * advance. With V set the manual takes the TRAPV exception; that is later exception work,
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

    /* Shifts and rotates, PRM section 4 (ASL, ASR, LSL, LSR, ROL, ROR, ROXL, ROXR).
     * Every expected value below comes from a reference model of the manual's
     * operation diagrams that moves one bit position at a time, count times, and
     * shares no code or method with the decoder (which uses closed forms and
     * modular arithmetic). The counts are the boundaries of each operand size:
     * 0, 1, the size, size plus 1, 31, 32, 33, 63 and 64 (the register value 64
     * acts as 0 because the count is the register modulo 64); a nonzero upper part
     * of D1 shows that only its low six bits count. Count 0 leaves the operand,
     * clears C and V and keeps X (ROXL and ROXR give C the value of X). ASL sets V
     * when the sign changes at any time during the shift. A count of at least the
     * size gives zero (ASL, LSL, LSR) or all sign bits (ASR); the last bit out is
     * C and X only when the count is not above the size. The rotates use the count
     * modulo the size (modulo size plus one through X). The named boundary rows are
     * derived by hand in their comments. The upper bits of D0 are kept for byte
     * and word sizes. */
    SH("asl.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe320, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x18),
    SH("asl.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe320, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x14),
    SH("asl.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe320, 0x00, 0x12345640, 0x00000001, 0x12345680, 0x0a),
    SH("asl.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe320, 0x0f, 0x123456ff, 0x00000001, 0x123456fe, 0x19),
    SH("asl.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe320, 0x10, 0x12345600, 0x00000008, 0x12345600, 0x04),
    SH("asl.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe320, 0x1f, 0x12345681, 0x00012308, 0x12345600, 0x17),
    SH("asl.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe320, 0x0f, 0x123456ff, 0x00012309, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe320, 0x00, 0x12345640, 0x00000009, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe320, 0x1f, 0x12345681, 0x0000001f, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe320, 0x10, 0x12345600, 0x0000001f, 0x12345600, 0x04),
    SH("asl.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe320, 0x00, 0x12345640, 0x00000020, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe320, 0x0f, 0x123456ff, 0x00012320, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe320, 0x10, 0x12345600, 0x00012321, 0x12345600, 0x04),
    SH("asl.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe320, 0x1f, 0x12345681, 0x00000021, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe320, 0x0f, 0x123456ff, 0x0000003f, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe320, 0x00, 0x12345640, 0x0000003f, 0x12345600, 0x06),
    SH("asl.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe320, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x18),
    SH("asl.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe320, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x14),
    SHI("asl.b #1,D0: operand 0x40, CCR in 0x00", 0xe300, 0x00, 0x12345640, 0x12345680, 0x0a),
    SHI("asl.b #1,D0: operand 0x0, CCR in 0x10", 0xe300, 0x10, 0x12345600, 0x12345600, 0x04),
    SHI("asl.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe100, 0x1f, 0x12345681, 0x12345600, 0x17),
    SHI("asl.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe100, 0x00, 0x12345640, 0x12345600, 0x06),
    SH("asl.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe360, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x18),
    SH("asl.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe360, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x14),
    SH("asl.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe360, 0x00, 0x12344000, 0x00000001, 0x12348000, 0x0a),
    SH("asl.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe360, 0x0f, 0x1234ffff, 0x00000001, 0x1234fffe, 0x19),
    SH("asl.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe360, 0x10, 0x12340000, 0x00000010, 0x12340000, 0x04),
    SH("asl.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe360, 0x1f, 0x12348001, 0x00012310, 0x12340000, 0x17),
    SH("asl.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe360, 0x0f, 0x1234ffff, 0x00012311, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe360, 0x00, 0x12344000, 0x00000011, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe360, 0x1f, 0x12348001, 0x0000001f, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe360, 0x10, 0x12340000, 0x0000001f, 0x12340000, 0x04),
    SH("asl.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe360, 0x00, 0x12344000, 0x00000020, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe360, 0x0f, 0x1234ffff, 0x00012320, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe360, 0x10, 0x12340000, 0x00012321, 0x12340000, 0x04),
    SH("asl.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe360, 0x1f, 0x12348001, 0x00000021, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe360, 0x0f, 0x1234ffff, 0x0000003f, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe360, 0x00, 0x12344000, 0x0000003f, 0x12340000, 0x06),
    SH("asl.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe360, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x18),
    SH("asl.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe360, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x14),
    SHI("asl.w #1,D0: operand 0x4000, CCR in 0x00", 0xe340, 0x00, 0x12344000, 0x12348000, 0x0a),
    SHI("asl.w #1,D0: operand 0x0, CCR in 0x10", 0xe340, 0x10, 0x12340000, 0x12340000, 0x04),
    SHI("asl.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe140, 0x1f, 0x12348001, 0x12340100, 0x02),
    SHI("asl.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe140, 0x00, 0x12344000, 0x12340000, 0x06),
    SH("asl.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe3a0, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x18),
    SH("asl.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe3a0, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x14),
    SH("asl.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe3a0, 0x00, 0x40000000, 0x00000001, 0x80000000, 0x0a),
    SH("asl.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe3a0, 0x0f, 0xffffffff, 0x00000001, 0xfffffffe, 0x19),
    SH("asl.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe3a0, 0x10, 0x00000000, 0x0000001f, 0x00000000, 0x04),
    SH("asl.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe3a0, 0x1f, 0x80000001, 0x0001231f, 0x80000000, 0x0a),
    SH("asl.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe3a0, 0x0f, 0xffffffff, 0x00012320, 0x00000000, 0x17),
    SH("asl.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe3a0, 0x00, 0x40000000, 0x00000020, 0x00000000, 0x06),
    SH("asl.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe3a0, 0x1f, 0x80000001, 0x00000021, 0x00000000, 0x06),
    SH("asl.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe3a0, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x04),
    SH("asl.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe3a0, 0x00, 0x40000000, 0x0000003f, 0x00000000, 0x06),
    SH("asl.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe3a0, 0x0f, 0xffffffff, 0x0001233f, 0x00000000, 0x06),
    SH("asl.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe3a0, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x14),
    SH("asl.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe3a0, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x18),
    SHI("asl.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe380, 0x00, 0x40000000, 0x80000000, 0x0a),
    SHI("asl.l #1,D0: operand 0x0, CCR in 0x10", 0xe380, 0x10, 0x00000000, 0x00000000, 0x04),
    SHI("asl.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe180, 0x1f, 0x80000001, 0x00000100, 0x02),
    SHI("asl.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe180, 0x00, 0x40000000, 0x00000000, 0x06),
    SH("asr.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe220, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x18),
    SH("asr.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe220, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x14),
    SH("asr.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe220, 0x00, 0x12345640, 0x00000001, 0x12345620, 0x00),
    SH("asr.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe220, 0x0f, 0x123456ff, 0x00000001, 0x123456ff, 0x19),
    SH("asr.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe220, 0x10, 0x12345600, 0x00000008, 0x12345600, 0x04),
    SH("asr.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe220, 0x1f, 0x12345681, 0x00012308, 0x123456ff, 0x19),
    SH("asr.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe220, 0x0f, 0x123456ff, 0x00012309, 0x123456ff, 0x19),
    SH("asr.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe220, 0x00, 0x12345640, 0x00000009, 0x12345600, 0x04),
    SH("asr.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe220, 0x1f, 0x12345681, 0x0000001f, 0x123456ff, 0x19),
    SH("asr.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe220, 0x10, 0x12345600, 0x0000001f, 0x12345600, 0x04),
    SH("asr.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe220, 0x00, 0x12345640, 0x00000020, 0x12345600, 0x04),
    SH("asr.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe220, 0x0f, 0x123456ff, 0x00012320, 0x123456ff, 0x19),
    SH("asr.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe220, 0x10, 0x12345600, 0x00012321, 0x12345600, 0x04),
    SH("asr.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe220, 0x1f, 0x12345681, 0x00000021, 0x123456ff, 0x19),
    SH("asr.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe220, 0x0f, 0x123456ff, 0x0000003f, 0x123456ff, 0x19),
    SH("asr.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe220, 0x00, 0x12345640, 0x0000003f, 0x12345600, 0x04),
    SH("asr.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe220, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x18),
    SH("asr.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe220, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x14),
    SHI("asr.b #1,D0: operand 0x40, CCR in 0x00", 0xe200, 0x00, 0x12345640, 0x12345620, 0x00),
    SHI("asr.b #1,D0: operand 0x0, CCR in 0x10", 0xe200, 0x10, 0x12345600, 0x12345600, 0x04),
    SHI("asr.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe000, 0x1f, 0x12345681, 0x123456ff, 0x19),
    SHI("asr.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe000, 0x00, 0x12345640, 0x12345600, 0x04),
    SH("asr.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe260, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x18),
    SH("asr.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe260, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x14),
    SH("asr.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe260, 0x00, 0x12344000, 0x00000001, 0x12342000, 0x00),
    SH("asr.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe260, 0x0f, 0x1234ffff, 0x00000001, 0x1234ffff, 0x19),
    SH("asr.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe260, 0x10, 0x12340000, 0x00000010, 0x12340000, 0x04),
    SH("asr.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe260, 0x1f, 0x12348001, 0x00012310, 0x1234ffff, 0x19),
    SH("asr.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe260, 0x0f, 0x1234ffff, 0x00012311, 0x1234ffff, 0x19),
    SH("asr.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe260, 0x00, 0x12344000, 0x00000011, 0x12340000, 0x04),
    SH("asr.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe260, 0x1f, 0x12348001, 0x0000001f, 0x1234ffff, 0x19),
    SH("asr.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe260, 0x10, 0x12340000, 0x0000001f, 0x12340000, 0x04),
    SH("asr.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe260, 0x00, 0x12344000, 0x00000020, 0x12340000, 0x04),
    SH("asr.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe260, 0x0f, 0x1234ffff, 0x00012320, 0x1234ffff, 0x19),
    SH("asr.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe260, 0x10, 0x12340000, 0x00012321, 0x12340000, 0x04),
    SH("asr.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe260, 0x1f, 0x12348001, 0x00000021, 0x1234ffff, 0x19),
    SH("asr.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe260, 0x0f, 0x1234ffff, 0x0000003f, 0x1234ffff, 0x19),
    SH("asr.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe260, 0x00, 0x12344000, 0x0000003f, 0x12340000, 0x04),
    SH("asr.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe260, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x18),
    SH("asr.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe260, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x14),
    SHI("asr.w #1,D0: operand 0x4000, CCR in 0x00", 0xe240, 0x00, 0x12344000, 0x12342000, 0x00),
    SHI("asr.w #1,D0: operand 0x0, CCR in 0x10", 0xe240, 0x10, 0x12340000, 0x12340000, 0x04),
    SHI("asr.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe040, 0x1f, 0x12348001, 0x1234ff80, 0x08),
    SHI("asr.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe040, 0x00, 0x12344000, 0x12340040, 0x00),
    SH("asr.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe2a0, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x18),
    SH("asr.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe2a0, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x14),
    SH("asr.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe2a0, 0x00, 0x40000000, 0x00000001, 0x20000000, 0x00),
    SH("asr.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe2a0, 0x0f, 0xffffffff, 0x00000001, 0xffffffff, 0x19),
    SH("asr.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe2a0, 0x10, 0x00000000, 0x0000001f, 0x00000000, 0x04),
    SH("asr.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe2a0, 0x1f, 0x80000001, 0x0001231f, 0xffffffff, 0x08),
    SH("asr.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe2a0, 0x0f, 0xffffffff, 0x00012320, 0xffffffff, 0x19),
    SH("asr.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe2a0, 0x00, 0x40000000, 0x00000020, 0x00000000, 0x04),
    SH("asr.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe2a0, 0x1f, 0x80000001, 0x00000021, 0xffffffff, 0x19),
    SH("asr.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe2a0, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x04),
    SH("asr.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe2a0, 0x00, 0x40000000, 0x0000003f, 0x00000000, 0x04),
    SH("asr.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe2a0, 0x0f, 0xffffffff, 0x0001233f, 0xffffffff, 0x19),
    SH("asr.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe2a0, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x14),
    SH("asr.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe2a0, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x18),
    SHI("asr.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe280, 0x00, 0x40000000, 0x20000000, 0x00),
    SHI("asr.l #1,D0: operand 0x0, CCR in 0x10", 0xe280, 0x10, 0x00000000, 0x00000000, 0x04),
    SHI("asr.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe080, 0x1f, 0x80000001, 0xff800000, 0x08),
    SHI("asr.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe080, 0x00, 0x40000000, 0x00400000, 0x00),
    SH("lsl.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe328, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x18),
    SH("lsl.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe328, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x14),
    SH("lsl.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe328, 0x00, 0x12345640, 0x00000001, 0x12345680, 0x08),
    SH("lsl.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe328, 0x0f, 0x123456ff, 0x00000001, 0x123456fe, 0x19),
    SH("lsl.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe328, 0x10, 0x12345600, 0x00000008, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe328, 0x1f, 0x12345681, 0x00012308, 0x12345600, 0x15),
    SH("lsl.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe328, 0x0f, 0x123456ff, 0x00012309, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe328, 0x00, 0x12345640, 0x00000009, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe328, 0x1f, 0x12345681, 0x0000001f, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe328, 0x10, 0x12345600, 0x0000001f, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe328, 0x00, 0x12345640, 0x00000020, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe328, 0x0f, 0x123456ff, 0x00012320, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe328, 0x10, 0x12345600, 0x00012321, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe328, 0x1f, 0x12345681, 0x00000021, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe328, 0x0f, 0x123456ff, 0x0000003f, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe328, 0x00, 0x12345640, 0x0000003f, 0x12345600, 0x04),
    SH("lsl.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe328, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x18),
    SH("lsl.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe328, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x14),
    SHI("lsl.b #1,D0: operand 0x40, CCR in 0x00", 0xe308, 0x00, 0x12345640, 0x12345680, 0x08),
    SHI("lsl.b #1,D0: operand 0x0, CCR in 0x10", 0xe308, 0x10, 0x12345600, 0x12345600, 0x04),
    SHI("lsl.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe108, 0x1f, 0x12345681, 0x12345600, 0x15),
    SHI("lsl.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe108, 0x00, 0x12345640, 0x12345600, 0x04),
    SH("lsl.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe368, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x18),
    SH("lsl.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe368, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x14),
    SH("lsl.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe368, 0x00, 0x12344000, 0x00000001, 0x12348000, 0x08),
    SH("lsl.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe368, 0x0f, 0x1234ffff, 0x00000001, 0x1234fffe, 0x19),
    SH("lsl.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe368, 0x10, 0x12340000, 0x00000010, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe368, 0x1f, 0x12348001, 0x00012310, 0x12340000, 0x15),
    SH("lsl.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe368, 0x0f, 0x1234ffff, 0x00012311, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe368, 0x00, 0x12344000, 0x00000011, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe368, 0x1f, 0x12348001, 0x0000001f, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe368, 0x10, 0x12340000, 0x0000001f, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe368, 0x00, 0x12344000, 0x00000020, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe368, 0x0f, 0x1234ffff, 0x00012320, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe368, 0x10, 0x12340000, 0x00012321, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe368, 0x1f, 0x12348001, 0x00000021, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe368, 0x0f, 0x1234ffff, 0x0000003f, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe368, 0x00, 0x12344000, 0x0000003f, 0x12340000, 0x04),
    SH("lsl.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe368, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x18),
    SH("lsl.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe368, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x14),
    SHI("lsl.w #1,D0: operand 0x4000, CCR in 0x00", 0xe348, 0x00, 0x12344000, 0x12348000, 0x08),
    SHI("lsl.w #1,D0: operand 0x0, CCR in 0x10", 0xe348, 0x10, 0x12340000, 0x12340000, 0x04),
    SHI("lsl.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe148, 0x1f, 0x12348001, 0x12340100, 0x00),
    SHI("lsl.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe148, 0x00, 0x12344000, 0x12340000, 0x04),
    SH("lsl.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe3a8, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x18),
    SH("lsl.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe3a8, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x14),
    SH("lsl.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe3a8, 0x00, 0x40000000, 0x00000001, 0x80000000, 0x08),
    SH("lsl.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe3a8, 0x0f, 0xffffffff, 0x00000001, 0xfffffffe, 0x19),
    SH("lsl.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe3a8, 0x10, 0x00000000, 0x0000001f, 0x00000000, 0x04),
    SH("lsl.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe3a8, 0x1f, 0x80000001, 0x0001231f, 0x80000000, 0x08),
    SH("lsl.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe3a8, 0x0f, 0xffffffff, 0x00012320, 0x00000000, 0x15),
    SH("lsl.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe3a8, 0x00, 0x40000000, 0x00000020, 0x00000000, 0x04),
    SH("lsl.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe3a8, 0x1f, 0x80000001, 0x00000021, 0x00000000, 0x04),
    SH("lsl.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe3a8, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x04),
    SH("lsl.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe3a8, 0x00, 0x40000000, 0x0000003f, 0x00000000, 0x04),
    SH("lsl.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe3a8, 0x0f, 0xffffffff, 0x0001233f, 0x00000000, 0x04),
    SH("lsl.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe3a8, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x14),
    SH("lsl.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe3a8, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x18),
    SHI("lsl.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe388, 0x00, 0x40000000, 0x80000000, 0x08),
    SHI("lsl.l #1,D0: operand 0x0, CCR in 0x10", 0xe388, 0x10, 0x00000000, 0x00000000, 0x04),
    SHI("lsl.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe188, 0x1f, 0x80000001, 0x00000100, 0x00),
    SHI("lsl.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe188, 0x00, 0x40000000, 0x00000000, 0x04),
    SH("lsr.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe228, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x18),
    SH("lsr.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe228, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x14),
    SH("lsr.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe228, 0x00, 0x12345640, 0x00000001, 0x12345620, 0x00),
    SH("lsr.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe228, 0x0f, 0x123456ff, 0x00000001, 0x1234567f, 0x11),
    SH("lsr.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe228, 0x10, 0x12345600, 0x00000008, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe228, 0x1f, 0x12345681, 0x00012308, 0x12345600, 0x15),
    SH("lsr.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe228, 0x0f, 0x123456ff, 0x00012309, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe228, 0x00, 0x12345640, 0x00000009, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe228, 0x1f, 0x12345681, 0x0000001f, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe228, 0x10, 0x12345600, 0x0000001f, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe228, 0x00, 0x12345640, 0x00000020, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe228, 0x0f, 0x123456ff, 0x00012320, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe228, 0x10, 0x12345600, 0x00012321, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe228, 0x1f, 0x12345681, 0x00000021, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe228, 0x0f, 0x123456ff, 0x0000003f, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe228, 0x00, 0x12345640, 0x0000003f, 0x12345600, 0x04),
    SH("lsr.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe228, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x18),
    SH("lsr.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe228, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x14),
    SHI("lsr.b #1,D0: operand 0x40, CCR in 0x00", 0xe208, 0x00, 0x12345640, 0x12345620, 0x00),
    SHI("lsr.b #1,D0: operand 0x0, CCR in 0x10", 0xe208, 0x10, 0x12345600, 0x12345600, 0x04),
    SHI("lsr.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe008, 0x1f, 0x12345681, 0x12345600, 0x15),
    SHI("lsr.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe008, 0x00, 0x12345640, 0x12345600, 0x04),
    SH("lsr.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe268, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x18),
    SH("lsr.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe268, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x14),
    SH("lsr.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe268, 0x00, 0x12344000, 0x00000001, 0x12342000, 0x00),
    SH("lsr.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe268, 0x0f, 0x1234ffff, 0x00000001, 0x12347fff, 0x11),
    SH("lsr.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe268, 0x10, 0x12340000, 0x00000010, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe268, 0x1f, 0x12348001, 0x00012310, 0x12340000, 0x15),
    SH("lsr.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe268, 0x0f, 0x1234ffff, 0x00012311, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe268, 0x00, 0x12344000, 0x00000011, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe268, 0x1f, 0x12348001, 0x0000001f, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe268, 0x10, 0x12340000, 0x0000001f, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe268, 0x00, 0x12344000, 0x00000020, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe268, 0x0f, 0x1234ffff, 0x00012320, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe268, 0x10, 0x12340000, 0x00012321, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe268, 0x1f, 0x12348001, 0x00000021, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe268, 0x0f, 0x1234ffff, 0x0000003f, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe268, 0x00, 0x12344000, 0x0000003f, 0x12340000, 0x04),
    SH("lsr.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe268, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x18),
    SH("lsr.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe268, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x14),
    SHI("lsr.w #1,D0: operand 0x4000, CCR in 0x00", 0xe248, 0x00, 0x12344000, 0x12342000, 0x00),
    SHI("lsr.w #1,D0: operand 0x0, CCR in 0x10", 0xe248, 0x10, 0x12340000, 0x12340000, 0x04),
    SHI("lsr.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe048, 0x1f, 0x12348001, 0x12340080, 0x00),
    SHI("lsr.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe048, 0x00, 0x12344000, 0x12340040, 0x00),
    SH("lsr.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe2a8, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x18),
    SH("lsr.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe2a8, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x14),
    SH("lsr.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe2a8, 0x00, 0x40000000, 0x00000001, 0x20000000, 0x00),
    SH("lsr.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe2a8, 0x0f, 0xffffffff, 0x00000001, 0x7fffffff, 0x11),
    SH("lsr.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe2a8, 0x10, 0x00000000, 0x0000001f, 0x00000000, 0x04),
    SH("lsr.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe2a8, 0x1f, 0x80000001, 0x0001231f, 0x00000001, 0x00),
    SH("lsr.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe2a8, 0x0f, 0xffffffff, 0x00012320, 0x00000000, 0x15),
    SH("lsr.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe2a8, 0x00, 0x40000000, 0x00000020, 0x00000000, 0x04),
    SH("lsr.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe2a8, 0x1f, 0x80000001, 0x00000021, 0x00000000, 0x04),
    SH("lsr.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe2a8, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x04),
    SH("lsr.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe2a8, 0x00, 0x40000000, 0x0000003f, 0x00000000, 0x04),
    SH("lsr.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe2a8, 0x0f, 0xffffffff, 0x0001233f, 0x00000000, 0x04),
    SH("lsr.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe2a8, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x14),
    SH("lsr.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe2a8, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x18),
    SHI("lsr.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe288, 0x00, 0x40000000, 0x20000000, 0x00),
    SHI("lsr.l #1,D0: operand 0x0, CCR in 0x10", 0xe288, 0x10, 0x00000000, 0x00000000, 0x04),
    SHI("lsr.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe088, 0x1f, 0x80000001, 0x00800000, 0x00),
    SHI("lsr.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe088, 0x00, 0x40000000, 0x00400000, 0x00),
    SH("roxl.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe330, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x19),
    SH("roxl.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe330, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x15),
    SH("roxl.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe330, 0x00, 0x12345640, 0x00000001, 0x12345680, 0x08),
    SH("roxl.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe330, 0x0f, 0x123456ff, 0x00000001, 0x123456fe, 0x19),
    SH("roxl.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe330, 0x10, 0x12345600, 0x00000008, 0x12345680, 0x08),
    SH("roxl.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe330, 0x1f, 0x12345681, 0x00012308, 0x123456c0, 0x19),
    SH("roxl.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe330, 0x0f, 0x123456ff, 0x00012309, 0x123456ff, 0x08),
    SH("roxl.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe330, 0x00, 0x12345640, 0x00000009, 0x12345640, 0x00),
    SH("roxl.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe330, 0x1f, 0x12345681, 0x0000001f, 0x1234561c, 0x00),
    SH("roxl.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe330, 0x10, 0x12345600, 0x0000001f, 0x12345608, 0x00),
    SH("roxl.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe330, 0x00, 0x12345640, 0x00000020, 0x12345604, 0x00),
    SH("roxl.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe330, 0x0f, 0x123456ff, 0x00012320, 0x123456ef, 0x19),
    SH("roxl.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe330, 0x10, 0x12345600, 0x00012321, 0x12345620, 0x00),
    SH("roxl.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe330, 0x1f, 0x12345681, 0x00000021, 0x12345670, 0x00),
    SH("roxl.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe330, 0x0f, 0x123456ff, 0x0000003f, 0x123456ff, 0x08),
    SH("roxl.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe330, 0x00, 0x12345640, 0x0000003f, 0x12345640, 0x00),
    SH("roxl.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe330, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x19),
    SH("roxl.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe330, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x15),
    SHI("roxl.b #1,D0: operand 0x40, CCR in 0x00", 0xe310, 0x00, 0x12345640, 0x12345680, 0x08),
    SHI("roxl.b #1,D0: operand 0x0, CCR in 0x10", 0xe310, 0x10, 0x12345600, 0x12345601, 0x00),
    SHI("roxl.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe110, 0x1f, 0x12345681, 0x123456c0, 0x19),
    SHI("roxl.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe110, 0x00, 0x12345640, 0x12345620, 0x00),
    SH("roxl.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe370, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x19),
    SH("roxl.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe370, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x15),
    SH("roxl.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe370, 0x00, 0x12344000, 0x00000001, 0x12348000, 0x08),
    SH("roxl.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe370, 0x0f, 0x1234ffff, 0x00000001, 0x1234fffe, 0x19),
    SH("roxl.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe370, 0x10, 0x12340000, 0x00000010, 0x12348000, 0x08),
    SH("roxl.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe370, 0x1f, 0x12348001, 0x00012310, 0x1234c000, 0x19),
    SH("roxl.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe370, 0x0f, 0x1234ffff, 0x00012311, 0x1234ffff, 0x08),
    SH("roxl.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe370, 0x00, 0x12344000, 0x00000011, 0x12344000, 0x00),
    SH("roxl.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe370, 0x1f, 0x12348001, 0x0000001f, 0x12347000, 0x00),
    SH("roxl.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe370, 0x10, 0x12340000, 0x0000001f, 0x12342000, 0x00),
    SH("roxl.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe370, 0x00, 0x12344000, 0x00000020, 0x12341000, 0x00),
    SH("roxl.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe370, 0x0f, 0x1234ffff, 0x00012320, 0x1234bfff, 0x19),
    SH("roxl.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe370, 0x10, 0x12340000, 0x00012321, 0x12348000, 0x08),
    SH("roxl.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe370, 0x1f, 0x12348001, 0x00000021, 0x1234c000, 0x19),
    SH("roxl.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe370, 0x0f, 0x1234ffff, 0x0000003f, 0x1234f7ff, 0x19),
    SH("roxl.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe370, 0x00, 0x12344000, 0x0000003f, 0x12340200, 0x00),
    SH("roxl.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe370, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x19),
    SH("roxl.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe370, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x15),
    SHI("roxl.w #1,D0: operand 0x4000, CCR in 0x00", 0xe350, 0x00, 0x12344000, 0x12348000, 0x08),
    SHI("roxl.w #1,D0: operand 0x0, CCR in 0x10", 0xe350, 0x10, 0x12340000, 0x12340001, 0x00),
    SHI("roxl.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe150, 0x1f, 0x12348001, 0x123401c0, 0x00),
    SHI("roxl.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe150, 0x00, 0x12344000, 0x12340020, 0x00),
    SH("roxl.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe3b0, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x19),
    SH("roxl.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe3b0, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x15),
    SH("roxl.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe3b0, 0x00, 0x40000000, 0x00000001, 0x80000000, 0x08),
    SH("roxl.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe3b0, 0x0f, 0xffffffff, 0x00000001, 0xfffffffe, 0x19),
    SH("roxl.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe3b0, 0x10, 0x00000000, 0x0000001f, 0x40000000, 0x00),
    SH("roxl.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe3b0, 0x1f, 0x80000001, 0x0001231f, 0xe0000000, 0x08),
    SH("roxl.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe3b0, 0x0f, 0xffffffff, 0x00012320, 0x7fffffff, 0x11),
    SH("roxl.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe3b0, 0x00, 0x40000000, 0x00000020, 0x20000000, 0x00),
    SH("roxl.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe3b0, 0x1f, 0x80000001, 0x00000021, 0x80000001, 0x19),
    SH("roxl.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe3b0, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x15),
    SH("roxl.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe3b0, 0x00, 0x40000000, 0x0000003f, 0x08000000, 0x00),
    SH("roxl.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe3b0, 0x0f, 0xffffffff, 0x0001233f, 0xdfffffff, 0x19),
    SH("roxl.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe3b0, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x15),
    SH("roxl.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe3b0, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x19),
    SHI("roxl.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe390, 0x00, 0x40000000, 0x80000000, 0x08),
    SHI("roxl.l #1,D0: operand 0x0, CCR in 0x10", 0xe390, 0x10, 0x00000000, 0x00000001, 0x00),
    SHI("roxl.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe190, 0x1f, 0x80000001, 0x000001c0, 0x00),
    SHI("roxl.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe190, 0x00, 0x40000000, 0x00000020, 0x00),
    SH("roxr.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe230, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x19),
    SH("roxr.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe230, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x15),
    SH("roxr.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe230, 0x00, 0x12345640, 0x00000001, 0x12345620, 0x00),
    SH("roxr.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe230, 0x0f, 0x123456ff, 0x00000001, 0x1234567f, 0x11),
    SH("roxr.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe230, 0x10, 0x12345600, 0x00000008, 0x12345601, 0x00),
    SH("roxr.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe230, 0x1f, 0x12345681, 0x00012308, 0x12345603, 0x11),
    SH("roxr.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe230, 0x0f, 0x123456ff, 0x00012309, 0x123456ff, 0x08),
    SH("roxr.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe230, 0x00, 0x12345640, 0x00000009, 0x12345640, 0x00),
    SH("roxr.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe230, 0x1f, 0x12345681, 0x0000001f, 0x12345638, 0x00),
    SH("roxr.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe230, 0x10, 0x12345600, 0x0000001f, 0x12345610, 0x00),
    SH("roxr.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe230, 0x00, 0x12345640, 0x00000020, 0x12345602, 0x00),
    SH("roxr.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe230, 0x0f, 0x123456ff, 0x00012320, 0x123456f7, 0x19),
    SH("roxr.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe230, 0x10, 0x12345600, 0x00012321, 0x12345604, 0x00),
    SH("roxr.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe230, 0x1f, 0x12345681, 0x00000021, 0x1234560e, 0x00),
    SH("roxr.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe230, 0x0f, 0x123456ff, 0x0000003f, 0x123456ff, 0x08),
    SH("roxr.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe230, 0x00, 0x12345640, 0x0000003f, 0x12345640, 0x00),
    SH("roxr.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe230, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x19),
    SH("roxr.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe230, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x15),
    SHI("roxr.b #1,D0: operand 0x40, CCR in 0x00", 0xe210, 0x00, 0x12345640, 0x12345620, 0x00),
    SHI("roxr.b #1,D0: operand 0x0, CCR in 0x10", 0xe210, 0x10, 0x12345600, 0x12345680, 0x08),
    SHI("roxr.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe010, 0x1f, 0x12345681, 0x12345603, 0x11),
    SHI("roxr.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe010, 0x00, 0x12345640, 0x12345680, 0x08),
    SH("roxr.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe270, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x19),
    SH("roxr.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe270, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x15),
    SH("roxr.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe270, 0x00, 0x12344000, 0x00000001, 0x12342000, 0x00),
    SH("roxr.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe270, 0x0f, 0x1234ffff, 0x00000001, 0x12347fff, 0x11),
    SH("roxr.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe270, 0x10, 0x12340000, 0x00000010, 0x12340001, 0x00),
    SH("roxr.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe270, 0x1f, 0x12348001, 0x00012310, 0x12340003, 0x11),
    SH("roxr.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe270, 0x0f, 0x1234ffff, 0x00012311, 0x1234ffff, 0x08),
    SH("roxr.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe270, 0x00, 0x12344000, 0x00000011, 0x12344000, 0x00),
    SH("roxr.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe270, 0x1f, 0x12348001, 0x0000001f, 0x1234000e, 0x00),
    SH("roxr.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe270, 0x10, 0x12340000, 0x0000001f, 0x12340004, 0x00),
    SH("roxr.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe270, 0x00, 0x12344000, 0x00000020, 0x12340000, 0x15),
    SH("roxr.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe270, 0x0f, 0x1234ffff, 0x00012320, 0x1234fffd, 0x19),
    SH("roxr.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe270, 0x10, 0x12340000, 0x00012321, 0x12340001, 0x00),
    SH("roxr.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe270, 0x1f, 0x12348001, 0x00000021, 0x12340003, 0x11),
    SH("roxr.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe270, 0x0f, 0x1234ffff, 0x0000003f, 0x1234ffef, 0x19),
    SH("roxr.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe270, 0x00, 0x12344000, 0x0000003f, 0x12340004, 0x00),
    SH("roxr.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe270, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x19),
    SH("roxr.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe270, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x15),
    SHI("roxr.w #1,D0: operand 0x4000, CCR in 0x00", 0xe250, 0x00, 0x12344000, 0x12342000, 0x00),
    SHI("roxr.w #1,D0: operand 0x0, CCR in 0x10", 0xe250, 0x10, 0x12340000, 0x12348000, 0x08),
    SHI("roxr.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe050, 0x1f, 0x12348001, 0x12340380, 0x00),
    SHI("roxr.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe050, 0x00, 0x12344000, 0x12340040, 0x00),
    SH("roxr.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe2b0, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x19),
    SH("roxr.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe2b0, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x15),
    SH("roxr.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe2b0, 0x00, 0x40000000, 0x00000001, 0x20000000, 0x00),
    SH("roxr.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe2b0, 0x0f, 0xffffffff, 0x00000001, 0x7fffffff, 0x11),
    SH("roxr.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe2b0, 0x10, 0x00000000, 0x0000001f, 0x00000002, 0x00),
    SH("roxr.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe2b0, 0x1f, 0x80000001, 0x0001231f, 0x00000007, 0x00),
    SH("roxr.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe2b0, 0x0f, 0xffffffff, 0x00012320, 0xfffffffe, 0x19),
    SH("roxr.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe2b0, 0x00, 0x40000000, 0x00000020, 0x80000000, 0x08),
    SH("roxr.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe2b0, 0x1f, 0x80000001, 0x00000021, 0x80000001, 0x19),
    SH("roxr.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe2b0, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x15),
    SH("roxr.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe2b0, 0x00, 0x40000000, 0x0000003f, 0x00000001, 0x00),
    SH("roxr.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe2b0, 0x0f, 0xffffffff, 0x0001233f, 0xfffffffb, 0x19),
    SH("roxr.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe2b0, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x15),
    SH("roxr.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe2b0, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x19),
    SHI("roxr.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe290, 0x00, 0x40000000, 0x20000000, 0x00),
    SHI("roxr.l #1,D0: operand 0x0, CCR in 0x10", 0xe290, 0x10, 0x00000000, 0x80000000, 0x08),
    SHI("roxr.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe090, 0x1f, 0x80000001, 0x03800000, 0x00),
    SHI("roxr.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe090, 0x00, 0x40000000, 0x00400000, 0x00),
    SH("rol.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe338, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x18),
    SH("rol.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe338, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x14),
    SH("rol.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe338, 0x00, 0x12345640, 0x00000001, 0x12345680, 0x08),
    SH("rol.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe338, 0x0f, 0x123456ff, 0x00000001, 0x123456ff, 0x09),
    SH("rol.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe338, 0x10, 0x12345600, 0x00000008, 0x12345600, 0x14),
    SH("rol.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe338, 0x1f, 0x12345681, 0x00012308, 0x12345681, 0x19),
    SH("rol.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe338, 0x0f, 0x123456ff, 0x00012309, 0x123456ff, 0x09),
    SH("rol.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe338, 0x00, 0x12345640, 0x00000009, 0x12345680, 0x08),
    SH("rol.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe338, 0x1f, 0x12345681, 0x0000001f, 0x123456c0, 0x18),
    SH("rol.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe338, 0x10, 0x12345600, 0x0000001f, 0x12345600, 0x14),
    SH("rol.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe338, 0x00, 0x12345640, 0x00000020, 0x12345640, 0x00),
    SH("rol.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe338, 0x0f, 0x123456ff, 0x00012320, 0x123456ff, 0x09),
    SH("rol.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe338, 0x10, 0x12345600, 0x00012321, 0x12345600, 0x14),
    SH("rol.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe338, 0x1f, 0x12345681, 0x00000021, 0x12345603, 0x11),
    SH("rol.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe338, 0x0f, 0x123456ff, 0x0000003f, 0x123456ff, 0x09),
    SH("rol.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe338, 0x00, 0x12345640, 0x0000003f, 0x12345620, 0x00),
    SH("rol.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe338, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x18),
    SH("rol.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe338, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x14),
    SHI("rol.b #1,D0: operand 0x40, CCR in 0x00", 0xe318, 0x00, 0x12345640, 0x12345680, 0x08),
    SHI("rol.b #1,D0: operand 0x0, CCR in 0x10", 0xe318, 0x10, 0x12345600, 0x12345600, 0x14),
    SHI("rol.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe118, 0x1f, 0x12345681, 0x12345681, 0x19),
    SHI("rol.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe118, 0x00, 0x12345640, 0x12345640, 0x00),
    SH("rol.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe378, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x18),
    SH("rol.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe378, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x14),
    SH("rol.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe378, 0x00, 0x12344000, 0x00000001, 0x12348000, 0x08),
    SH("rol.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe378, 0x0f, 0x1234ffff, 0x00000001, 0x1234ffff, 0x09),
    SH("rol.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe378, 0x10, 0x12340000, 0x00000010, 0x12340000, 0x14),
    SH("rol.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe378, 0x1f, 0x12348001, 0x00012310, 0x12348001, 0x19),
    SH("rol.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe378, 0x0f, 0x1234ffff, 0x00012311, 0x1234ffff, 0x09),
    SH("rol.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe378, 0x00, 0x12344000, 0x00000011, 0x12348000, 0x08),
    SH("rol.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe378, 0x1f, 0x12348001, 0x0000001f, 0x1234c000, 0x18),
    SH("rol.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe378, 0x10, 0x12340000, 0x0000001f, 0x12340000, 0x14),
    SH("rol.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe378, 0x00, 0x12344000, 0x00000020, 0x12344000, 0x00),
    SH("rol.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe378, 0x0f, 0x1234ffff, 0x00012320, 0x1234ffff, 0x09),
    SH("rol.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe378, 0x10, 0x12340000, 0x00012321, 0x12340000, 0x14),
    SH("rol.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe378, 0x1f, 0x12348001, 0x00000021, 0x12340003, 0x11),
    SH("rol.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe378, 0x0f, 0x1234ffff, 0x0000003f, 0x1234ffff, 0x09),
    SH("rol.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe378, 0x00, 0x12344000, 0x0000003f, 0x12342000, 0x00),
    SH("rol.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe378, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x18),
    SH("rol.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe378, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x14),
    SHI("rol.w #1,D0: operand 0x4000, CCR in 0x00", 0xe358, 0x00, 0x12344000, 0x12348000, 0x08),
    SHI("rol.w #1,D0: operand 0x0, CCR in 0x10", 0xe358, 0x10, 0x12340000, 0x12340000, 0x14),
    SHI("rol.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe158, 0x1f, 0x12348001, 0x12340180, 0x10),
    SHI("rol.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe158, 0x00, 0x12344000, 0x12340040, 0x00),
    SH("rol.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe3b8, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x18),
    SH("rol.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe3b8, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x14),
    SH("rol.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe3b8, 0x00, 0x40000000, 0x00000001, 0x80000000, 0x08),
    SH("rol.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe3b8, 0x0f, 0xffffffff, 0x00000001, 0xffffffff, 0x09),
    SH("rol.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe3b8, 0x10, 0x00000000, 0x0000001f, 0x00000000, 0x14),
    SH("rol.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe3b8, 0x1f, 0x80000001, 0x0001231f, 0xc0000000, 0x18),
    SH("rol.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe3b8, 0x0f, 0xffffffff, 0x00012320, 0xffffffff, 0x09),
    SH("rol.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe3b8, 0x00, 0x40000000, 0x00000020, 0x40000000, 0x00),
    SH("rol.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe3b8, 0x1f, 0x80000001, 0x00000021, 0x00000003, 0x11),
    SH("rol.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe3b8, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x14),
    SH("rol.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe3b8, 0x00, 0x40000000, 0x0000003f, 0x20000000, 0x00),
    SH("rol.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe3b8, 0x0f, 0xffffffff, 0x0001233f, 0xffffffff, 0x09),
    SH("rol.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe3b8, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x14),
    SH("rol.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe3b8, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x18),
    SHI("rol.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe398, 0x00, 0x40000000, 0x80000000, 0x08),
    SHI("rol.l #1,D0: operand 0x0, CCR in 0x10", 0xe398, 0x10, 0x00000000, 0x00000000, 0x14),
    SHI("rol.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe198, 0x1f, 0x80000001, 0x00000180, 0x10),
    SHI("rol.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe198, 0x00, 0x40000000, 0x00000040, 0x00),
    SH("ror.b D1,D0 by D1=0x12300: operand 0x81, CCR in 0x1f", 0xe238, 0x1f, 0x12345681, 0x00012300, 0x12345681, 0x18),
    SH("ror.b D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe238, 0x10, 0x12345600, 0x00000000, 0x12345600, 0x14),
    SH("ror.b D1,D0 by D1=0x1: operand 0x40, CCR in 0x00", 0xe238, 0x00, 0x12345640, 0x00000001, 0x12345620, 0x00),
    SH("ror.b D1,D0 by D1=0x1: operand 0xff, CCR in 0x0f", 0xe238, 0x0f, 0x123456ff, 0x00000001, 0x123456ff, 0x09),
    SH("ror.b D1,D0 by D1=0x8: operand 0x0, CCR in 0x10", 0xe238, 0x10, 0x12345600, 0x00000008, 0x12345600, 0x14),
    SH("ror.b D1,D0 by D1=0x12308: operand 0x81, CCR in 0x1f", 0xe238, 0x1f, 0x12345681, 0x00012308, 0x12345681, 0x19),
    SH("ror.b D1,D0 by D1=0x12309: operand 0xff, CCR in 0x0f", 0xe238, 0x0f, 0x123456ff, 0x00012309, 0x123456ff, 0x09),
    SH("ror.b D1,D0 by D1=0x9: operand 0x40, CCR in 0x00", 0xe238, 0x00, 0x12345640, 0x00000009, 0x12345620, 0x00),
    SH("ror.b D1,D0 by D1=0x1f: operand 0x81, CCR in 0x1f", 0xe238, 0x1f, 0x12345681, 0x0000001f, 0x12345603, 0x10),
    SH("ror.b D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe238, 0x10, 0x12345600, 0x0000001f, 0x12345600, 0x14),
    SH("ror.b D1,D0 by D1=0x20: operand 0x40, CCR in 0x00", 0xe238, 0x00, 0x12345640, 0x00000020, 0x12345640, 0x00),
    SH("ror.b D1,D0 by D1=0x12320: operand 0xff, CCR in 0x0f", 0xe238, 0x0f, 0x123456ff, 0x00012320, 0x123456ff, 0x09),
    SH("ror.b D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe238, 0x10, 0x12345600, 0x00012321, 0x12345600, 0x14),
    SH("ror.b D1,D0 by D1=0x21: operand 0x81, CCR in 0x1f", 0xe238, 0x1f, 0x12345681, 0x00000021, 0x123456c0, 0x19),
    SH("ror.b D1,D0 by D1=0x3f: operand 0xff, CCR in 0x0f", 0xe238, 0x0f, 0x123456ff, 0x0000003f, 0x123456ff, 0x09),
    SH("ror.b D1,D0 by D1=0x3f: operand 0x40, CCR in 0x00", 0xe238, 0x00, 0x12345640, 0x0000003f, 0x12345680, 0x09),
    SH("ror.b D1,D0 by D1=0x40: operand 0x81, CCR in 0x1f", 0xe238, 0x1f, 0x12345681, 0x00000040, 0x12345681, 0x18),
    SH("ror.b D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe238, 0x10, 0x12345600, 0x00012340, 0x12345600, 0x14),
    SHI("ror.b #1,D0: operand 0x40, CCR in 0x00", 0xe218, 0x00, 0x12345640, 0x12345620, 0x00),
    SHI("ror.b #1,D0: operand 0x0, CCR in 0x10", 0xe218, 0x10, 0x12345600, 0x12345600, 0x14),
    SHI("ror.b #8,D0 (field 0): operand 0x81, CCR in 0x1f", 0xe018, 0x1f, 0x12345681, 0x12345681, 0x19),
    SHI("ror.b #8,D0 (field 0): operand 0x40, CCR in 0x00", 0xe018, 0x00, 0x12345640, 0x12345640, 0x00),
    SH("ror.w D1,D0 by D1=0x12300: operand 0x8001, CCR in 0x1f", 0xe278, 0x1f, 0x12348001, 0x00012300, 0x12348001, 0x18),
    SH("ror.w D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe278, 0x10, 0x12340000, 0x00000000, 0x12340000, 0x14),
    SH("ror.w D1,D0 by D1=0x1: operand 0x4000, CCR in 0x00", 0xe278, 0x00, 0x12344000, 0x00000001, 0x12342000, 0x00),
    SH("ror.w D1,D0 by D1=0x1: operand 0xffff, CCR in 0x0f", 0xe278, 0x0f, 0x1234ffff, 0x00000001, 0x1234ffff, 0x09),
    SH("ror.w D1,D0 by D1=0x10: operand 0x0, CCR in 0x10", 0xe278, 0x10, 0x12340000, 0x00000010, 0x12340000, 0x14),
    SH("ror.w D1,D0 by D1=0x12310: operand 0x8001, CCR in 0x1f", 0xe278, 0x1f, 0x12348001, 0x00012310, 0x12348001, 0x19),
    SH("ror.w D1,D0 by D1=0x12311: operand 0xffff, CCR in 0x0f", 0xe278, 0x0f, 0x1234ffff, 0x00012311, 0x1234ffff, 0x09),
    SH("ror.w D1,D0 by D1=0x11: operand 0x4000, CCR in 0x00", 0xe278, 0x00, 0x12344000, 0x00000011, 0x12342000, 0x00),
    SH("ror.w D1,D0 by D1=0x1f: operand 0x8001, CCR in 0x1f", 0xe278, 0x1f, 0x12348001, 0x0000001f, 0x12340003, 0x10),
    SH("ror.w D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe278, 0x10, 0x12340000, 0x0000001f, 0x12340000, 0x14),
    SH("ror.w D1,D0 by D1=0x20: operand 0x4000, CCR in 0x00", 0xe278, 0x00, 0x12344000, 0x00000020, 0x12344000, 0x00),
    SH("ror.w D1,D0 by D1=0x12320: operand 0xffff, CCR in 0x0f", 0xe278, 0x0f, 0x1234ffff, 0x00012320, 0x1234ffff, 0x09),
    SH("ror.w D1,D0 by D1=0x12321: operand 0x0, CCR in 0x10", 0xe278, 0x10, 0x12340000, 0x00012321, 0x12340000, 0x14),
    SH("ror.w D1,D0 by D1=0x21: operand 0x8001, CCR in 0x1f", 0xe278, 0x1f, 0x12348001, 0x00000021, 0x1234c000, 0x19),
    SH("ror.w D1,D0 by D1=0x3f: operand 0xffff, CCR in 0x0f", 0xe278, 0x0f, 0x1234ffff, 0x0000003f, 0x1234ffff, 0x09),
    SH("ror.w D1,D0 by D1=0x3f: operand 0x4000, CCR in 0x00", 0xe278, 0x00, 0x12344000, 0x0000003f, 0x12348000, 0x09),
    SH("ror.w D1,D0 by D1=0x40: operand 0x8001, CCR in 0x1f", 0xe278, 0x1f, 0x12348001, 0x00000040, 0x12348001, 0x18),
    SH("ror.w D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe278, 0x10, 0x12340000, 0x00012340, 0x12340000, 0x14),
    SHI("ror.w #1,D0: operand 0x4000, CCR in 0x00", 0xe258, 0x00, 0x12344000, 0x12342000, 0x00),
    SHI("ror.w #1,D0: operand 0x0, CCR in 0x10", 0xe258, 0x10, 0x12340000, 0x12340000, 0x14),
    SHI("ror.w #8,D0 (field 0): operand 0x8001, CCR in 0x1f", 0xe058, 0x1f, 0x12348001, 0x12340180, 0x10),
    SHI("ror.w #8,D0 (field 0): operand 0x4000, CCR in 0x00", 0xe058, 0x00, 0x12344000, 0x12340040, 0x00),
    SH("ror.l D1,D0 by D1=0x12300: operand 0x80000001, CCR in 0x1f", 0xe2b8, 0x1f, 0x80000001, 0x00012300, 0x80000001, 0x18),
    SH("ror.l D1,D0 by D1=0x0: operand 0x0, CCR in 0x10", 0xe2b8, 0x10, 0x00000000, 0x00000000, 0x00000000, 0x14),
    SH("ror.l D1,D0 by D1=0x1: operand 0x40000000, CCR in 0x00", 0xe2b8, 0x00, 0x40000000, 0x00000001, 0x20000000, 0x00),
    SH("ror.l D1,D0 by D1=0x1: operand 0xffffffff, CCR in 0x0f", 0xe2b8, 0x0f, 0xffffffff, 0x00000001, 0xffffffff, 0x09),
    SH("ror.l D1,D0 by D1=0x1f: operand 0x0, CCR in 0x10", 0xe2b8, 0x10, 0x00000000, 0x0000001f, 0x00000000, 0x14),
    SH("ror.l D1,D0 by D1=0x1231f: operand 0x80000001, CCR in 0x1f", 0xe2b8, 0x1f, 0x80000001, 0x0001231f, 0x00000003, 0x10),
    SH("ror.l D1,D0 by D1=0x12320: operand 0xffffffff, CCR in 0x0f", 0xe2b8, 0x0f, 0xffffffff, 0x00012320, 0xffffffff, 0x09),
    SH("ror.l D1,D0 by D1=0x20: operand 0x40000000, CCR in 0x00", 0xe2b8, 0x00, 0x40000000, 0x00000020, 0x40000000, 0x00),
    SH("ror.l D1,D0 by D1=0x21: operand 0x80000001, CCR in 0x1f", 0xe2b8, 0x1f, 0x80000001, 0x00000021, 0xc0000000, 0x19),
    SH("ror.l D1,D0 by D1=0x21: operand 0x0, CCR in 0x10", 0xe2b8, 0x10, 0x00000000, 0x00000021, 0x00000000, 0x14),
    SH("ror.l D1,D0 by D1=0x3f: operand 0x40000000, CCR in 0x00", 0xe2b8, 0x00, 0x40000000, 0x0000003f, 0x80000000, 0x09),
    SH("ror.l D1,D0 by D1=0x1233f: operand 0xffffffff, CCR in 0x0f", 0xe2b8, 0x0f, 0xffffffff, 0x0001233f, 0xffffffff, 0x09),
    SH("ror.l D1,D0 by D1=0x12340: operand 0x0, CCR in 0x10", 0xe2b8, 0x10, 0x00000000, 0x00012340, 0x00000000, 0x14),
    SH("ror.l D1,D0 by D1=0x40: operand 0x80000001, CCR in 0x1f", 0xe2b8, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x18),
    SHI("ror.l #1,D0: operand 0x40000000, CCR in 0x00", 0xe298, 0x00, 0x40000000, 0x20000000, 0x00),
    SHI("ror.l #1,D0: operand 0x0, CCR in 0x10", 0xe298, 0x10, 0x00000000, 0x00000000, 0x14),
    SHI("ror.l #8,D0 (field 0): operand 0x80000001, CCR in 0x1f", 0xe098, 0x1f, 0x80000001, 0x01800000, 0x10),
    SHI("ror.l #8,D0 (field 0): operand 0x40000000, CCR in 0x00", 0xe098, 0x00, 0x40000000, 0x00400000, 0x00),

    /* Boundary values named by hand; each derivation is in its comment. */
    /* ASL.L 0x40000000 by 1: the sign changes, V set */
    SH("asl.l D1,D0 by 1: ASL.L 0x40000000 by 1", 0xe3a0, 0x00, 0x40000000, 0x00000001, 0x80000000, 0x0a),
    /* ASL.L 0xc0000000 by 1: the sign stays, V clear, C and X set */
    SH("asl.l D1,D0 by 1: ASL.L 0xc0000000 by 1", 0xe3a0, 0x00, 0xc0000000, 0x00000001, 0x80000000, 0x19),
    /* ASL.L 1 by 31: the sign changes on the last step, V set */
    SH("asl.l D1,D0 by 31: ASL.L 1 by 31", 0xe3a0, 0x00, 0x00000001, 0x0000001f, 0x80000000, 0x0a),
    /* ASL.L 0 by 40: nothing ever changes, V clear, Z set, C and X clear */
    SH("asl.l D1,D0 by 40: ASL.L 0 by 40", 0xe3a0, 0x1f, 0x00000000, 0x00000028, 0x00000000, 0x04),
    /* ASL.L 0x80000000 by 32: C is the last bit out, V set */
    SH("asl.l D1,D0 by 32: ASL.L 0x80000000 by 32", 0xe3a0, 0x00, 0x80000000, 0x00000020, 0x00000000, 0x06),
    /* ASL.L 0x80000001 by 32: C is bit 0, V set */
    SH("asl.l D1,D0 by 32: ASL.L 0x80000001 by 32", 0xe3a0, 0x00, 0x80000001, 0x00000020, 0x00000000, 0x17),
    /* ASL.L 0x80000001 by 33: C and X clear, result 0, V set */
    SH("asl.l D1,D0 by 33: ASL.L 0x80000001 by 33", 0xe3a0, 0x10, 0x80000001, 0x00000021, 0x00000000, 0x06),
    /* ASR.L negative by 31: all ones, C set */
    SH("asr.l D1,D0 by 31: ASR.L negative by 31", 0xe2a0, 0x00, 0x80000000, 0x0000001f, 0xffffffff, 0x08),
    /* ASR.L negative by 32: all ones, C and X set */
    SH("asr.l D1,D0 by 32: ASR.L negative by 32", 0xe2a0, 0x00, 0x80000000, 0x00000020, 0xffffffff, 0x19),
    /* ASR.L negative by 40: all ones, C and X set */
    SH("asr.l D1,D0 by 40: ASR.L negative by 40", 0xe2a0, 0x00, 0xfffffff0, 0x00000028, 0xffffffff, 0x19),
    /* ASR.L positive by 40: zero, C and X clear */
    SH("asr.l D1,D0 by 40: ASR.L positive by 40", 0xe2a0, 0x1f, 0x7fffffff, 0x00000028, 0x00000000, 0x04),
    /* ASR.B negative by 9: 0xff, C and X set, upper bits kept */
    SH("asr.b D1,D0 by 9: ASR.B negative by 9", 0xe220, 0x00, 0x12345681, 0x00000009, 0x123456ff, 0x19),
    /* LSL.L by exactly 32: C is bit 0, result 0 */
    SH("lsl.l D1,D0 by 32: LSL.L by exactly 32", 0xe3a8, 0x00, 0x80000001, 0x00000020, 0x00000000, 0x15),
    /* LSL.L by 33: C and X clear, result 0 */
    SH("lsl.l D1,D0 by 33: LSL.L by 33", 0xe3a8, 0x1f, 0x80000001, 0x00000021, 0x00000000, 0x04),
    /* LSR.L by exactly 32: C is bit 31, result 0 */
    SH("lsr.l D1,D0 by 32: LSR.L by exactly 32", 0xe2a8, 0x00, 0x80000001, 0x00000020, 0x00000000, 0x15),
    /* LSR.L by 33: C and X clear, result 0 */
    SH("lsr.l D1,D0 by 33: LSR.L by 33", 0xe2a8, 0x1f, 0x80000001, 0x00000021, 0x00000000, 0x04),
    /* LSL.W by 16: C is bit 0, the word is 0, the upper word is kept */
    SH("lsl.w D1,D0 by 16: LSL.W by 16", 0xe368, 0x00, 0x1234c001, 0x00000010, 0x12340000, 0x15),
    /* LSR.B by 9: C and X clear */
    SH("lsr.b D1,D0 by 9: LSR.B by 9", 0xe228, 0x1f, 0x123456c1, 0x00000009, 0x12345600, 0x04),
    /* ROL.L by 32: operand unchanged, C is bit 0, X kept */
    SH("rol.l D1,D0 by 32: ROL.L by 32", 0xe3b8, 0x10, 0x80000001, 0x00000020, 0x80000001, 0x19),
    /* ROR.L by 64 acts as 0: operand unchanged, C and V cleared, X kept */
    SH("ror.l D1,D0 by 64: ROR.L by 64 acts as 0", 0xe2b8, 0x1f, 0x80000001, 0x00000040, 0x80000001, 0x18),
    /* ROR.L by 32: operand unchanged, C is bit 31 */
    SH("ror.l D1,D0 by 32: ROR.L by 32", 0xe2b8, 0x00, 0x80000001, 0x00000020, 0x80000001, 0x09),
    /* ROL.L by 33: the same as by 1 */
    SH("rol.l D1,D0 by 33: ROL.L by 33", 0xe3b8, 0x00, 0x80000001, 0x00000021, 0x00000003, 0x01),
    /* ROR.L by 33: the same as by 1 */
    SH("ror.l D1,D0 by 33: ROR.L by 33", 0xe2b8, 0x00, 0x80000001, 0x00000021, 0xc0000000, 0x09),
    /* ROL.B by 8: unchanged, C is bit 0 */
    SH("rol.b D1,D0 by 8: ROL.B by 8", 0xe338, 0x00, 0x123456a5, 0x00000008, 0x123456a5, 0x09),
    /* ROL.W by 16: unchanged, C is bit 0 */
    SH("rol.w D1,D0 by 16: ROL.W by 16", 0xe378, 0x00, 0x1234a5c3, 0x00000010, 0x1234a5c3, 0x09),
    /* ROXL.L by 32 with X set: 33-bit period, X and C take the bit rotated out */
    SH("roxl.l D1,D0 by 32: ROXL.L by 32 with X set", 0xe3b0, 0x10, 0x80000001, 0x00000020, 0xc0000000, 0x19),
    /* ROXL.L by 33 with X set: back to the start, C = X */
    SH("roxl.l D1,D0 by 33: ROXL.L by 33 with X set", 0xe3b0, 0x10, 0x80000001, 0x00000021, 0x80000001, 0x19),
    /* ROXL.L by 33 with X clear: back to the start */
    SH("roxl.l D1,D0 by 33: ROXL.L by 33 with X clear", 0xe3b0, 0x00, 0x80000001, 0x00000021, 0x80000001, 0x08),
    /* ROXR.L by 33 with X set: back to the start */
    SH("roxr.l D1,D0 by 33: ROXR.L by 33 with X set", 0xe2b0, 0x10, 0x80000001, 0x00000021, 0x80000001, 0x19),
    /* ROXR.L by 63: 63 mod 33 = 30 steps */
    SH("roxr.l D1,D0 by 63: ROXR.L by 63", 0xe2b0, 0x10, 0x80000001, 0x0000003f, 0x0000000e, 0x00),
    /* ROXL.B by 9: 9-bit period, the start again */
    SH("roxl.b D1,D0 by 9: ROXL.B by 9", 0xe330, 0x10, 0x123456a5, 0x00000009, 0x123456a5, 0x19),
    /* ROXR.W by 17: 17-bit period, the start again */
    SH("roxr.w D1,D0 by 17: ROXR.W by 17", 0xe270, 0x00, 0x1234a5c3, 0x00000011, 0x1234a5c3, 0x08),
    /* ROXL.L by 0 with X set: operand unchanged, C takes X, X kept */
    SH("roxl.l D1,D0 by 0: ROXL.L by 0 with X set", 0xe3b0, 0x10, 0x12345678, 0x00000000, 0x12345678, 0x11),
    /* ROXR.B by 0 with X clear: C clear, upper bits kept */
    SH("roxr.b D1,D0 by 0: ROXR.B by 0 with X clear", 0xe230, 0x00, 0x123456ff, 0x00000000, 0x123456ff, 0x08),
    /* ASL.W by 0: unchanged, V and C cleared, X kept */
    SH("asl.w D1,D0 by 0: ASL.W by 0", 0xe360, 0x1f, 0x1234ffff, 0x00000000, 0x1234ffff, 0x18),

    /* The memory forms shift a word by one bit; the condition codes are those of
     * the register form with count 1. Each mode of each operation appears once;
     * the address register steps by two for (An)+ and -(An). */
    {.name = "asl.w (A0): word 0x8001, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe1d0}, .sr = 0x271f, .sr_after = 0x2713, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0x0002}}},
    {.name = "asl.w (A1)+: word 0xc001, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe1d9}, .sr = 0x2710, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0x8002}}},
    {.name = "asl.w -(A2): word 0xffff, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe1e2}, .sr = 0x271f, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0xfffe}}},
    {.name = "asl.w d16(A3): word 0x8000, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe1eb, 0x0010}, .sr = 0x2710, .sr_after = 0x2717, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0x0000}}},
    {.name = "asl.w d8(A4,D5.W): word 0x4000, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe1f4, 0x5010}, .sr = 0x271f, .sr_after = 0x270a, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x8000}}},
    {.name = "asl.w abs.W: word 0x0001, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe1f8, 0x1820}, .sr = 0x2710, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x0002}}},
    {.name = "asl.w abs.L: word 0x7fff, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe1f9, 0x0000, 0x1830}, .sr = 0x271f, .sr_after = 0x270a, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0xfffe}}},
    {.name = "asr.w (A0): word 0x8001, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe0d0}, .sr = 0x270f, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0xc000}}},
    {.name = "asr.w (A1)+: word 0xc001, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe0d9}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0xe000}}},
    {.name = "asr.w -(A2): word 0xffff, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe0e2}, .sr = 0x270f, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0xffff}}},
    {.name = "asr.w d16(A3): word 0x8000, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe0eb, 0x0010}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0xc000}}},
    {.name = "asr.w d8(A4,D5.W): word 0x4000, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe0f4, 0x5010}, .sr = 0x270f, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x2000}}},
    {.name = "asr.w abs.W: word 0x0001, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe0f8, 0x1820}, .sr = 0x2700, .sr_after = 0x2715, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x0000}}},
    {.name = "asr.w abs.L: word 0x7fff, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe0f9, 0x0000, 0x1830}, .sr = 0x270f, .sr_after = 0x2711, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0x3fff}}},
    {.name = "lsl.w (A0): word 0x8001, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe3d0}, .sr = 0x2710, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0x0002}}},
    {.name = "lsl.w (A1)+: word 0xc001, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe3d9}, .sr = 0x271f, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0x8002}}},
    {.name = "lsl.w -(A2): word 0xffff, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe3e2}, .sr = 0x2710, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0xfffe}}},
    {.name = "lsl.w d16(A3): word 0x8000, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe3eb, 0x0010}, .sr = 0x271f, .sr_after = 0x2715, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0x0000}}},
    {.name = "lsl.w d8(A4,D5.W): word 0x4000, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe3f4, 0x5010}, .sr = 0x2710, .sr_after = 0x2708, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x8000}}},
    {.name = "lsl.w abs.W: word 0x0001, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe3f8, 0x1820}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x0002}}},
    {.name = "lsl.w abs.L: word 0x7fff, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe3f9, 0x0000, 0x1830}, .sr = 0x2710, .sr_after = 0x2708, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0xfffe}}},
    {.name = "lsr.w (A0): word 0x8001, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe2d0}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0x4000}}},
    {.name = "lsr.w (A1)+: word 0xc001, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe2d9}, .sr = 0x270f, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0x6000}}},
    {.name = "lsr.w -(A2): word 0xffff, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe2e2}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0x7fff}}},
    {.name = "lsr.w d16(A3): word 0x8000, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe2eb, 0x0010}, .sr = 0x270f, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0x4000}}},
    {.name = "lsr.w d8(A4,D5.W): word 0x4000, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe2f4, 0x5010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x2000}}},
    {.name = "lsr.w abs.W: word 0x0001, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe2f8, 0x1820}, .sr = 0x270f, .sr_after = 0x2715, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x0000}}},
    {.name = "lsr.w abs.L: word 0x7fff, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe2f9, 0x0000, 0x1830}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0x3fff}}},
    {.name = "roxl.w (A0): word 0x8001, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe5d0}, .sr = 0x271f, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0x0003}}},
    {.name = "roxl.w (A1)+: word 0xc001, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe5d9}, .sr = 0x2710, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0x8003}}},
    {.name = "roxl.w -(A2): word 0xffff, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe5e2}, .sr = 0x271f, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0xffff}}},
    {.name = "roxl.w d16(A3): word 0x8000, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe5eb, 0x0010}, .sr = 0x2710, .sr_after = 0x2711, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0x0001}}},
    {.name = "roxl.w d8(A4,D5.W): word 0x4000, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe5f4, 0x5010}, .sr = 0x271f, .sr_after = 0x2708, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x8001}}},
    {.name = "roxl.w abs.W: word 0x0001, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe5f8, 0x1820}, .sr = 0x2710, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x0003}}},
    {.name = "roxl.w abs.L: word 0x7fff, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe5f9, 0x0000, 0x1830}, .sr = 0x271f, .sr_after = 0x2708, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0xffff}}},
    {.name = "roxr.w (A0): word 0x8001, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe4d0}, .sr = 0x270f, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0x4000}}},
    {.name = "roxr.w (A1)+: word 0xc001, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe4d9}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0x6000}}},
    {.name = "roxr.w -(A2): word 0xffff, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe4e2}, .sr = 0x270f, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0x7fff}}},
    {.name = "roxr.w d16(A3): word 0x8000, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe4eb, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0x4000}}},
    {.name = "roxr.w d8(A4,D5.W): word 0x4000, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe4f4, 0x5010}, .sr = 0x270f, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x2000}}},
    {.name = "roxr.w abs.W: word 0x0001, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe4f8, 0x1820}, .sr = 0x2700, .sr_after = 0x2715, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x0000}}},
    {.name = "roxr.w abs.L: word 0x7fff, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe4f9, 0x0000, 0x1830}, .sr = 0x270f, .sr_after = 0x2711, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0x3fff}}},
    {.name = "rol.w (A0): word 0x8001, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe7d0}, .sr = 0x2710, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0x0003}}},
    {.name = "rol.w (A1)+: word 0xc001, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe7d9}, .sr = 0x271f, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0x8003}}},
    {.name = "rol.w -(A2): word 0xffff, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe7e2}, .sr = 0x2710, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0xffff}}},
    {.name = "rol.w d16(A3): word 0x8000, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe7eb, 0x0010}, .sr = 0x271f, .sr_after = 0x2711, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0x0001}}},
    {.name = "rol.w d8(A4,D5.W): word 0x4000, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe7f4, 0x5010}, .sr = 0x2710, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x8000}}},
    {.name = "rol.w abs.W: word 0x0001, CCR in 0x1f", .diagnostic = OPCODE,
     .words = {0xe7f8, 0x1820}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x0002}}},
    {.name = "rol.w abs.L: word 0x7fff, CCR in 0x10", .diagnostic = OPCODE,
     .words = {0xe7f9, 0x0000, 0x1830}, .sr = 0x2710, .sr_after = 0x2718, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0xfffe}}},
    {.name = "ror.w (A0): word 0x8001, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe6d0}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1002,
     .ram = {{0x1800, 2, 0x8001}}, .ram_after = {{0x1800, 2, 0xc000}}},
    {.name = "ror.w (A1)+: word 0xc001, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe6d9}, .sr = 0x270f, .sr_after = 0x2709, .pc_after = 0x1002,
     .ram = {{0x1900, 2, 0xc001}}, .regs_after = {{A1, 0x00001902}},
     .ram_after = {{0x1900, 2, 0xe000}}},
    {.name = "ror.w -(A2): word 0xffff, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe6e2}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1002,
     .ram = {{0x19fe, 2, 0xffff}}, .regs_after = {{A2, 0x000019fe}},
     .ram_after = {{0x19fe, 2, 0xffff}}},
    {.name = "ror.w d16(A3): word 0x8000, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe6eb, 0x0010}, .sr = 0x270f, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1b10, 2, 0x8000}}, .ram_after = {{0x1b10, 2, 0x4000}}},
    {.name = "ror.w d8(A4,D5.W): word 0x4000, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe6f4, 0x5010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .ram = {{0x1c0e, 2, 0x4000}}, .ram_after = {{0x1c0e, 2, 0x2000}}},
    {.name = "ror.w abs.W: word 0x0001, CCR in 0x0f", .diagnostic = OPCODE,
     .words = {0xe6f8, 0x1820}, .sr = 0x270f, .sr_after = 0x2709, .pc_after = 0x1004,
     .ram = {{0x1820, 2, 0x0001}}, .ram_after = {{0x1820, 2, 0x8000}}},
    {.name = "ror.w abs.L: word 0x7fff, CCR in 0x00", .diagnostic = OPCODE,
     .words = {0xe6f9, 0x0000, 0x1830}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1006,
     .ram = {{0x1830, 2, 0x7fff}}, .ram_after = {{0x1830, 2, 0xbfff}}},
    /* CMP.W Dn,Dn, PRM section 4: the low words are compared as unsigned
     * 16-bit operands. 0x3344-0x7788 borrows to 0xbbbc: N set, Z clear, V clear
     * (the signed result is in range), C set, and X keeps its value. */
    {.name = "cmp.w D2,D0: 0x3344-0x7788 borrows, N and C set, V and X clear", .diagnostic = OPCODE,
     .words = {0xb042}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1002,
     .regs = {{D2, 0x55667788}}},
    {.name = "cmp.w A0,D0: 0x1234-0x1800 borrows, N and C set, V and X clear", .diagnostic = OPCODE,
     .words = {0xb048}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1002,
     .regs = {{D0, 0x00001234}}},
    {.name = "cmp.w 4(A0),D0: 0x3344-0x7788 borrows, N and C set, V and X clear", .diagnostic = OPCODE,
     .words = {0xb068, 0x0004}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1004,
     .ram = {{0x1804, 2, 0x7788}}},
    {.name = "cmp.w D2,D0: equal operands set Z and clear N, V, C and X", .diagnostic = OPCODE,
     .words = {0xb042}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D0, 0x3344}, {D2, 0x3344}}},
    {.name = "cmp.w D2,D0: 0x8000-0x0001 overflows to 0x7fff, V set and N, Z, C, X clear", .diagnostic = OPCODE,
     .words = {0xb042}, .sr = 0x2700, .sr_after = 0x2702, .pc_after = 0x1002,
     .regs = {{D0, 0x8000}, {D2, 0x0001}}},
    /* MOVEM.W/L d16(An),regs, PRM section 4: the displacement is relative to
     * An, the register list follows it, the word form sign-extends into the
     * full register and the base register keeps its value. */
    {.name = "movem.w 4(A0),D0/D1: 0x1234 and 0xffff sign-extended, A0 unchanged", .diagnostic = OPCODE,
     .words = {0x4ca8, 0x0004, 0x0003}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram = {{0x1804, 2, 0x1234}, {0x1806, 2, 0xffff}},
     .regs_after = {{D0, 0x00001234}, {D1, 0xffffffff}}},
    {.name = "movem.l 4(A0),D0: 0x12345678, A0 unchanged", .diagnostic = OPCODE,
     .words = {0x4ce8, 0x0004, 0x0001}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram = {{0x1804, 4, 0x12345678}}, .regs_after = {{D0, 0x12345678}}},
    /* MOVEM.W/L regs,d16(An), PRM section 4: the register list mask precedes
     * the displacement, the mask runs D0 to A7 at increasing addresses, the base
     * register keeps its value and the word form stores the low half of each
     * register. */
    {.name = "movem.w D0,4(A0): 0x3344 stored, A0 unchanged", .diagnostic = OPCODE,
     .words = {0x48a8, 0x0001, 0x0004}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram_after = {{0x1804, 2, 0x3344}}},
    /* A full word mask stores D0 through A7 at increasing addresses: the
     * control-mode order and the 16-write bound. */
    {.name = "movem.w full mask: D0 at 0x1800 through A7 at 0x181e", .diagnostic = OPCODE,
     .words = {0x48a8, 0xffff, 0x0000}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram_after = {{0x1800, 2, 0x3344}, {0x1802, 2, 0x7788}, {0x1804, 2, 0xbbcc}, {0x1806, 2, 0x0003},
                   {0x1808, 2, 0xff00}, {0x180a, 2, 0xfffe}, {0x180c, 2, 0x0000}, {0x180e, 2, 0x8000},
                   {0x1810, 2, 0x1800}, {0x1812, 2, 0x1900}, {0x1814, 2, 0x1a00}, {0x1816, 2, 0x1b00},
                   {0x1818, 2, 0x1c00}, {0x181a, 2, 0x1d00}, {0x181c, 2, 0x1e00}, {0x181e, 2, 0x8000}}},
    /* A base register in the list stores its initial value and is not updated.
     * The low three bits of the opcode name the base, so 0x48a9 is A1. */
    {.name = "movem.w D0/A1,0(A1): A1 stores 0x1900 at 0x1902 and stays 0x1900", .diagnostic = OPCODE,
     .words = {0x48a9, 0x0201, 0x0000}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006,
     .regs = {{A1, 0x1900}},
     .ram_after = {{0x1900, 2, 0x3344}, {0x1902, 2, 0x1900}}},
    /* A zero mask stages no write and retires. */
    {.name = "movem.w empty mask: no write, PC 0x1006", .diagnostic = OPCODE,
     .words = {0x48a8, 0x0000, 0x0000}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006},
    /* The long form stores all 32 bits and advances by 4 per register. */
    {.name = "movem.l D0/A7,2(A0): 0x11223344 at 0x1802 and 0x00008000 at 0x1806", .diagnostic = OPCODE,
     .words = {0x48e8, 0x8001, 0x0002}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1006,
     .ram_after = {{0x1802, 4, 0x11223344}, {0x1806, 4, 0x00008000}}},
    /* MOVE.L (A7)+,d16(A4), PRM section 4 MOVE: the source is read and A7
     * steps by four, then the destination displacement word forms A4+4. The
     * base register keeps its value and N comes from the longword. */
    {.name = "move.l (A7)+,4(A4): longword to 0x1c04 and A7 advances", .diagnostic = OPCODE,
     .words = {0x295f, 0x0004}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x8000, 4, 0x89abcdef}},
     .ram_after = {{0x1c04, 4, 0x89abcdef}}, .regs_after = {{A7, 0x8004}}},
    /* ADD.W Dn,(An)+, PRM section 4 ADD: the destination word is read, the
     * source register is added and the result is staged at the same address;
     * A1 then steps by two. N and V come from the word result. */
    {.name = "add.w D0,(A1)+: 0x7fff+1 writes 0x8000 and A1 advances", .diagnostic = OPCODE,
     .words = {0xd159}, .sr = 0x2700, .sr_after = 0x270a, .pc_after = 0x1002,
     .regs = {{D0, 0x11227fff}}, .ram = {{0x1900, 2, 0x0001}},
     .ram_after = {{0x1900, 2, 0x8000}}, .regs_after = {{A1, 0x1902}}},
    /* SUB.B d16(An),Dn, PRM section 4 SUB: the displacement word forms A4+4,
     * the source byte is read there and subtracted from D0's low byte. The
     * borrow sets X and C, N comes from the result and only the low byte of D0
     * changes. */
    {.name = "sub.b d16(A4),D0: 0x44-0x50 borrows and writes 0xf4", .diagnostic = OPCODE,
     .words = {0x902c, 0x0004}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1004,
     .ram = {{0x1c04, 1, 0x50}}, .regs_after = {{D0, 0x112233f4}}},
    {.name = "sub.b d16(A4),D0: 0x44-0x44 sets Z and clears the borrow", .diagnostic = OPCODE,
     .words = {0x902c, 0x0004}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1004,
     .ram = {{0x1c04, 1, 0x44}}, .regs_after = {{D0, 0x11223300}}},
    {.name = "sub.b d16(A4),D0: 0x80-0x01 overflows into 0x7f", .diagnostic = OPCODE,
     .words = {0x902c, 0x0004}, .sr = 0x2700, .sr_after = 0x2702, .pc_after = 0x1004,
     .regs = {{D0, 0x11223380}}, .ram = {{0x1c04, 1, 0x01}}, .regs_after = {{D0, 0x1122337f}}},
    /* SUBI.W #imm,Dn, PRM section 4 SUBI: the immediate subtracts from the low
     * word and the upper word is preserved. 0x8000-1 overflows into 0x7fff with
     * V set, N clear, no borrow and X clear. */
    {.name = "subi.w #1,D1 overflows and keeps the upper word", .diagnostic = OPCODE,
     .words = {0x0441, 0x0001}, .sr = 0x2700, .sr_after = 0x2702, .pc_after = 0x1004,
     .regs = {{D1, 0x55668000}}, .regs_after = {{D1, 0x55667fff}}},
    /* MOVE.L (An)+,abs.L, PRM section 4 MOVE: the source longword is read at A0
     * and A0 advances by 4 before the absolute-long destination is stored. MOVE
     * sets N and Z from the value and clears V and C, leaving X untouched. */
    {.name = "move.l (A0)+,abs.l stores the longword and postincrements A0", .diagnostic = OPCODE,
     .words = {0x23d8, 0x0000, 0x2000}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1006,
     .ram = {{0x1800, 4, 0x89abcdef}}, .ram_after = {{0x2000, 4, 0x89abcdef}},
     .regs_after = {{A0, 0x1804}}},
    /* MOVE.W D0,-(A7), PRM section 4 MOVE: the source word is read from D0, A7
     * steps down by two and the word is written at the new stack pointer. MOVE
     * sets N and Z from the value and clears V and C, leaving X untouched. */
    {.name = "move.w D0,-(A7) pushes the word and predecrements A7", .diagnostic = OPCODE,
     .words = {0x3f00}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs = {{D0, 0x12348000}}, .ram_after = {{0x7ffe, 2, 0x8000}},
     .regs_after = {{A7, 0x7ffe}}},
    /* BPL.W and BMI.W, PRM section 4 Bcc: the 16-bit displacement follows the
     * opcode word (the byte form has a non-zero low byte). N is the only
     * condition used, the flags are unchanged, and a not-taken branch resumes
     * after the displacement word. */
    {.name = "bmi.w taken: N set branches to 0x1012", .diagnostic = OPCODE,
     .words = {0x6b00, 0x0010}, .sr = 0x2708, .sr_after = 0x2708, .pc_after = 0x1012},
    {.name = "bmi.w not taken: N clear resumes at 0x1004", .diagnostic = OPCODE,
     .words = {0x6b00, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004},
    {.name = "bpl.w taken: N clear branches to 0x1012", .diagnostic = OPCODE,
     .words = {0x6a00, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1012},
    {.name = "bpl.w not taken: N set resumes at 0x1004", .diagnostic = OPCODE,
     .words = {0x6a00, 0x0010}, .sr = 0x2708, .sr_after = 0x2708, .pc_after = 0x1004},
    /* ADD.B/W/L Dn,<ea> and SUB.B/W/L Dn,<ea>, PRM section 4 "ADD" and "SUB".
     * These hand-derived hazard vectors pin the family's sized flags, extension
     * word order, A7 byte step, read-modify-write ordering, same-numeric source
     * and destination fields, destination-first subtraction and write size.
     * Source D0 unless a row says otherwise; every row starts with a clear
     * condition code so each flag effect is visible. */
    /* Same-numeric fields and a byte result that sets N and V: source D1 adds
     * to the byte at A1, leaving A1 itself unchanged. 0x7f+0x01=0x80. */
    {.name = "add.b D1,(A1): 0x7f+0x01 writes 0x80 with N and V, A1 stays 0x1900", .diagnostic = OPCODE,
     .words = {0xd311}, .sr = 0x2700, .sr_after = 0x270a, .pc_after = 0x1002,
     .regs = {{D1, 0x0000007f}}, .ram = {{0x1900, 1, 0x01}},
     .ram_after = {{0x1900, 1, 0x80}}},
    /* The byte step on A7 is two: 0x44+0x01=0x45 and A7 0x8000 becomes 0x8002. */
    {.name = "add.b D0,(A7)+: 0x44+0x01 writes 0x45 and the A7 byte step is 2", .diagnostic = OPCODE,
     .words = {0xd11f}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .ram = {{0x8000, 1, 0x01}}, .ram_after = {{0x8000, 1, 0x45}},
     .regs_after = {{A7, 0x8002}}},
    /* Predecrement before the access: A1 drops to 0x18ff, the byte there is
     * read and 0x44+0xff carries out, setting X and C. */
    {.name = "add.b D0,-(A1): A1 becomes 0x18ff and 0x44+0xff writes 0x43 with X and C", .diagnostic = OPCODE,
     .words = {0xd121}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x18ff, 1, 0xff}}, .ram_after = {{0x18ff, 1, 0x43}},
     .regs_after = {{A1, 0x18ff}}},
    /* Word overflow: 0x7fff+1 writes 0x8000 and sets N and V. */
    {.name = "add.w D0,(A1): 0x7fff+1 writes 0x8000 with N and V", .diagnostic = OPCODE,
     .words = {0xd151}, .sr = 0x2700, .sr_after = 0x270a, .pc_after = 0x1002,
     .regs = {{D0, 0x00000001}}, .ram = {{0x1900, 2, 0x7fff}},
     .ram_after = {{0x1900, 2, 0x8000}}},
    /* The d16 extension word is consumed before the destination read, so the
     * word is read and written at A1+4, not at A1 or the extension word. */
    {.name = "add.w D0,d16(A1): 0x0001+2 writes 0x0003 at A1+4 and A1 stays 0x1900", .diagnostic = OPCODE,
     .words = {0xd169, 0x0004}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs = {{D0, 0x00000002}}, .ram = {{0x1904, 2, 0x0001}},
     .ram_after = {{0x1904, 2, 0x0003}}},
    /* The brief extension word 0x1004 is index D1.W plus displacement 4, so the
     * address is A0 0x1800 + 4 + 4 = 0x1808; the read and the write both land
     * there, proving the extension word is not the operand. */
    {.name = "add.w D0,d8(A0,D1): 0x0001+2 writes 0x0003 at 0x1808", .diagnostic = OPCODE,
     .words = {0xd170, 0x1004}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs = {{D0, 0x00000002}, {D1, 0x00000004}}, .ram = {{0x1808, 2, 0x0001}},
     .ram_after = {{0x1808, 2, 0x0003}}},
    /* Long write size: the whole longword at A1 changes and no flag is set. */
    {.name = "add.l D0,(A1): 0x00000001+0x11223344 writes 0x11223345", .diagnostic = OPCODE,
     .words = {0xd191}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .ram = {{0x1900, 4, 0x00000001}}, .ram_after = {{0x1900, 4, 0x11223345}}},
    /* Destination-first subtraction: 0x80000000-1 writes 0x7fffffff, setting V
     * with C and X clear (subtracting 0x80000000 from 1 would not overflow). */
    {.name = "sub.l D0,(A1): 0x80000000-1 writes 0x7fffffff with V and no borrow", .diagnostic = OPCODE,
     .words = {0x9191}, .sr = 0x2700, .sr_after = 0x2702, .pc_after = 0x1002,
     .regs = {{D0, 0x00000001}}, .ram = {{0x1900, 4, 0x80000000}},
     .ram_after = {{0x1900, 4, 0x7fffffff}}},
    /* A one-byte write: 0x01-0x44 borrows to 0xbd, setting X, N and C, and the
     * neighbouring bytes are untouched. */
    {.name = "sub.b D0,(A1): 0x01-0x44 writes 0xbd with X, N and C", .diagnostic = OPCODE,
     .words = {0x9111}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .ram = {{0x1900, 1, 0x01}}, .ram_after = {{0x1900, 1, 0xbd}}},
};

/* Near misses that must fault in every profile: EXT accepts only the register
 * form, so the other effective-address codes of these opcodes stay refused (the
 * address-register code is invalid and the memory codes belong to MOVEM). The
 * MOVEM displacement store forms are implemented; the remaining (An) forms
 * stay refused. */
static const uint16_t unlisted[] = {
    0x4888, 0x48c8,                 /* An codes of EXT.W and EXT.L */
    0x48d0, 0x4890,                 /* MOVEM (An) forms */
    0x4e60, 0x4e74,                 /* MOVE USP, RTD: neighbours of RTR and LINK */
    0xc180,                         /* the unlisted ADDX and EXG opmode */
    0x027c, 0x007c, 0x0a7c, 0x0a3d, /* the SR immediates and an unlisted immediate form */
    /* Effective-address modes the manual does not allow stay refused (PRM section 2
     * tables of each instruction): a PC-relative or immediate destination, an
     * address register where only data is allowed, and the encodings of PACK,
     * UNPK and unimplemented CMPM sizes that share the logical opcodes. */
    0x837a, 0x837c, 0x8340, 0x8348, 0x0008, 0x0208, 0x0a08, 0x003a, 0x0a3a, 0x0a3b,
    0xb13a, 0xb13c, 0xb148, 0xb188, 0x4608, 0x463a, 0x463c, 0x81c8, 0x81fd, 0x80c8,
    0x8008, 0xc008, 0xc048, 0xc1c8,
    0x4ec8, 0x4ed8, 0x4ee0, 0x4efc, 0x44c8, /* JMP An, (An)+, -(An), #imm and MOVE An,CCR */
    0x4ac8, 0x4afa, 0x4afc, 0x4808, 0x4048, 0x40c0, /* TAS An, d16(PC) and the ILLEGAL word; NBCD An; NEGX An; MOVE from SR */
    0x50fa, 0x50fc, 0x50c8, 0x083c, 0x0848, 0x017a, 0x01fc, /* Scc d16(PC) and #imm, DBT; bit operations on #imm, An and PC */
};

/* A part-way failure commits nothing and reports the first failing address. */
static const failure failures[] = {
    /* The first word write is inside the arena and the second is not, so the
     * whole store must commit nothing. */
    {.name = "movem.w whose second write is outside RAM", .words = {0x48a8, 0x0003, 0x0000},
     .regs = {{A0, 0x1ffffe}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "movem.l whose second write is outside RAM", .words = {0x48e8, 0x0003, 0x0000},
     .regs = {{A0, 0x1ffffc}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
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
    /* The immediate form advances PC by two while reading the source word; the
     * fault must still report the instruction address, not the source word. */
    {.name = "divu.w #0,D0 with a zero divisor faults at the instruction", .words = {0x80fc, 0x0000},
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
     * and require RAM: a device or out-of-RAM address faults at that address
     * with nothing read, written or stepped. TRAPV with V set (CCR 0x1f here) is
     * the unsupported-opcode fault at the instruction, the exception being
     * later exception work. */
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
    /* Shift failures. The memory forms are read-modify-write and require RAM: a
     * device, odd or out-of-RAM word faults at that address and nothing is read,
     * written or stepped. A register shift or a memory shift whose successor lies
     * outside RAM commits nothing either. */
    {.name = "asl.w (A0) at a device address", .words = {0xe1d0}, .regs = {{A0, 0xf00000}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "lsr.w (A0) at an odd address", .words = {0xe2d0}, .regs = {{A0, 0x1801}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1801},
    {.name = "roxl.w (A0) at address 0x200000", .words = {0xe5d0}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "ror.w (A0)+ at the palette leaves A0 unchanged", .words = {0xe6d8}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "asr.w -(A0) whose decremented address is outside RAM leaves A0 unchanged", .words = {0xe0e0},
     .regs = {{A0, 0x200002}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "rol.w abs.L at a device address", .words = {0xe7f9, 0x00f0, 0x0000},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "lsl.w abs.W with a negative extension word", .words = {0xe3f8, 0x8000},
     .fault = JW_FAULT_ADDRESS, .address = 0xffff8000},
    {.name = "roxr.w d16(A0) whose extension word is outside RAM", .words = {0xe4e8}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "asl.w (A0) whose successor is outside RAM", .words = {0xe1d0}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "asl.l D1,D0 whose successor is outside RAM", .words = {0xe3a0}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "lsr.b #imm,D0 whose successor is outside RAM", .words = {0xe208}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "roxl.w D1,D0 whose successor is outside RAM", .words = {0xe370}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    /* SUB.B d16(An),Dn reaches its source through the shared register_step
     * displacement path: the extension word is fetched and the operand read
     * before anything commits, so either failure faults at the instruction and
     * changes nothing. */
    {.name = "sub.b d16(A0),D0 whose extension word is outside RAM", .words = {0x9028}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "sub.b d16(A4),D0 whose operand is outside RAM", .words = {0x902c, 0x0000},
     .regs = {{A4, 0x200000}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    /* ADD/SUB Dn,<ea> read-modify-write destinations are RAM only and the
     * operand must lie wholly in RAM at the operand size: a device address, an
     * odd word or long, a long crossing the end of RAM, a postincrement that
     * starts outside RAM and a predecrement that wraps to 0xffffffff all fault
     * at the first failing address with nothing read, written or stepped. */
    {.name = "add.b D0,(A0) at a device address", .words = {0xd110},
     .regs = {{A0, 0xf00000}}, .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "add.w D0,(A0) at an odd address", .words = {0xd150},
     .regs = {{A0, 0x1901}}, .fault = JW_FAULT_ADDRESS, .address = 0x1901},
    {.name = "add.l D0,(A0) at the last long of RAM plus 2", .words = {0xd190},
     .regs = {{A0, 0x1ffffe}}, .fault = JW_FAULT_ADDRESS, .address = 0x1ffffe},
    {.name = "add.w D0,(A0)+ outside RAM leaves A0 unchanged", .words = {0xd158},
     .regs = {{A0, 0x200000}}, .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "sub.b D0,-(A0) whose decremented address wraps leaves A0 unchanged", .words = {0x9120},
     .regs = {{A0, 0}}, .fault = JW_FAULT_ADDRESS, .address = 0xffffffff},
    {.name = "add.b D0,abs.L outside RAM", .words = {0xd139, 0x0020, 0x0000},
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
    const uint16_t shift_pre[] = {0xe1e0}, shift_post[] = {0xe6d8};
    const uint16_t addw[] = {0xd158}, subb[] = {0x9120};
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
    /* ASL.W -(A0) failing at the word store: the predecrement must not be kept. */
    set_up(m, 2, shift_pre, 1, 0x271f);
    m->state.a[0] = 0x200002;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[0] = 0x200000;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: asl kept the -(A0) update when the word store failed\n");
        ++noticed;
    }
    /* ROR.W (A0)+ failing on a device address: the postincrement must not be kept. */
    set_up(m, 2, shift_post, 1, 0x271f);
    m->state.a[0] = 0xf00400;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[0] += 2;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: ror kept the (A0)+ update after the store failed\n");
        ++noticed;
    }
    /* ADD.W D0,(A0)+ failing on the read: the postincrement must not be kept. */
    set_up(m, 2, addw, 1, 0x271f);
    m->state.a[0] = 0x200000;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[0] += 2;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: add kept the (A0)+ update when the read failed\n");
        ++noticed;
    }
    /* SUB.B D0,-(A0) failing on the read: the predecrement must not be kept. */
    set_up(m, 2, subb, 1, 0x271f);
    m->state.a[0] = 0;
    CHECK(!failed_atomic(m, before, JW_FAULT_ADDRESS));
    m->state.a[0] = 0xffffffff;
    if (!atomic_equal(m, before)) {
        fprintf(stderr, "not_atomic: sub kept the -(A0) update when the read failed\n");
        ++noticed;
    }
    return noticed == 11 ? 1 : 0;
}

/* The two immediate-EA rows against a wrong expectation: MULU.W leaves D3 at
 * 3 and DIVU.W leaves D3 at 6. The correct expectation must hold on profiles
 * 2 and 3 first, and the wrong one must not. */
static int wrong_immediate_ea(jw_machine *m, jw_machine *before)
{
    static const uint16_t opcodes[] = {0xc6fc, 0x86fc};
    static const uint32_t unchanged[] = {3, 6};
    size_t i, j;
    for (i = 0; i < sizeof(opcodes)/sizeof(opcodes[0]); ++i) {
        const row *found = NULL;
        row checked;
        for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
            if (rows[j].words[0] == opcodes[i]) { found = &rows[j]; break; }
        if (!found) return 2;
        checked = *found;
        for (uint32_t profile = 2; profile <= 3; ++profile)
            if (run_row(m, before, &checked, profile)) return 2;
        checked.regs_after[0].value = unchanged[i];
        if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    }
    fprintf(stderr, "wrong_expectation: immediate-ea\n");
    return 1;
}

/* The JSR d16(PC) row against wrong expectations: a pushed return address of
 * 0x1002 and a target of 0x1008. The correct expectation must hold on
 * profiles 2 and 3 first, and the wrong ones must not. */
static int wrong_jsr_pc(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x4eba) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.ram_after[0].value = 0x00001002;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    checked = *found;
    checked.pc_after = 0x1008;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: jsr-pc\n");
    return 1;
}

/* The CMP.W Dn,Dn row against a wrong expectation: the flags stay at the
 * entry value. The correct expectation must hold on profiles 2 and 3 first,
 * and the wrong one must not. */
static int wrong_cmpw(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0xb042) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.sr_after = 0x2700;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: cmpw\n");
    return 1;
}

/* The two MOVEM d16 rows against wrong expectations: the word load not
 * sign-extended, and the base register advanced by the transfer. The correct
 * expectation must hold on profiles 2 and 3 first, and the wrong ones must
 * not. */
static int wrong_movem_d16(jw_machine *m, jw_machine *before)
{
    const row *word = NULL, *long_row = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j) {
        if (rows[j].words[0] == 0x4ca8) word = &rows[j];
        if (rows[j].words[0] == 0x4ce8) long_row = &rows[j];
    }
    if (!word || !long_row) return 2;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, word, profile) || run_row(m, before, long_row, profile)) return 2;
    checked = *word;
    checked.regs_after[1].value = 0x0000ffff; /* D1 not sign-extended */
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    checked = *word;
    checked.regs_after[2].reg = A0;           /* the base advanced by the transfer */
    checked.regs_after[2].value = 0x00001808;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: movem-d16\n");
    return 1;
}

/* The MOVEM store rows against three planted-wrong expectations: the mask order
 * reversed to the predecrement A7-to-D0 order, the displacement and mask read
 * in the wrong order, and the base register updated by a postincrement store.
 * Each wrong row is the actual output of the mistake it names. The correct
 * expectations must hold on profiles 2 and 3 first, and every wrong one must
 * not. */
static int wrong_movem_store(jw_machine *m, jw_machine *before)
{
    const row *word = NULL, *full = NULL, *long_row = NULL;
    row checked;
    size_t j;
    unsigned i;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j) {
        if (rows[j].words[0] == 0x48a8 && rows[j].words[1] == 0x0001 && rows[j].words[2] == 0x0004)
            word = &rows[j];
        if (rows[j].words[0] == 0x48a8 && rows[j].words[1] == 0xffff) full = &rows[j];
        if (rows[j].words[0] == 0x48e8) long_row = &rows[j];
    }
    if (!word || !full || !long_row) return 2;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, word, profile) || run_row(m, before, full, profile) ||
            run_row(m, before, long_row, profile)) return 2;
    /* Mask order reversed: 0x1800 holds A7's 0x8000 and 0x181e D0's 0x3344. */
    checked = *full;
    for (i = 0; i < 16; ++i) checked.ram_after[i].value = full->ram_after[15-i].value;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    /* Displacement and mask swapped: an implementation that reads the
     * displacement first takes the mask word 0x0002 as displacement 2 and the
     * displacement word 0x0004 as the mask D2, which stores 0xbbcc at 0x1802.
     * The correct expectation stores D1's 0x7788 at 0x1804. */
    checked = *word;
    checked.words[1] = 0x0002; checked.words[2] = 0x0004;
    checked.ram_after[0].address = 0x1802; checked.ram_after[0].value = 0xbbcc;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    checked.ram_after[0].address = 0x1804; checked.ram_after[0].value = 0x7788;
    if (run_row(m, before, &checked, 2) || run_row(m, before, &checked, 3)) return 2;
    /* Base updated by a postincrement store: A0 ends at 0x1820. */
    checked = *full;
    checked.regs_after[0].reg = A0;
    checked.regs_after[0].value = 0x1820;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: movem-store\n");
    return 1;
}

/* The BMI.W row against a wrong expectation: N is set, so the branch is taken
 * to 0x1012 and a not-taken 0x1004 must not match. The correct expectation
 * must hold on profiles 2 and 3 first, and the wrong one must not. */
static int wrong_bcc_word(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x6b00) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.pc_after = 0x1004;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: bcc-word\n");
    return 1;
}

/* The MOVE.L (An)+,d16(An) row against a wrong expectation: an implementation
 * that treats the displacement destination as plain (An) consumes no extension
 * word (PC 0x1002) and stores at A4 itself (0x1c00). The correct expectation
 * must hold on profiles 2 and 3 first, and the wrong one must not. */
static int wrong_move_post_disp(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x295f) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.pc_after = 0x1002;
    checked.ram_after[0].address = 0x1c00;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: move-post-disp\n");
    return 1;
}

/* The ADD.W Dn,(An)+ row against a wrong expectation: an implementation that
 * treats the postincrement destination as plain (An) leaves A1 at 0x1900
 * instead of 0x1902. The correct expectation must hold on profiles 2 and 3
 * first, and the wrong one must not. */
static int wrong_add_post(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0xd159) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.regs_after[0].reg = 0;
    checked.regs_after[0].value = 0;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: add-post\n");
    return 1;
}

/* The ADD.B D1,(A1) row against a wrong expectation: a decoder that writes the
 * source into the destination byte instead of the sum would leave 0x7f, not
 * 0x80, and set no flag. The correct expectation must hold on profiles 2 and 3
 * first, and the wrong one must not. */
static int wrong_add_ea(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0xd311) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.ram_after[0].value = 0x7f;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: add-ea\n");
    return 1;
}

/* The SUB.L D0,(A1) row against a wrong expectation: an implementation that
 * subtracts the destination from the source (0x00000001-0x80000000) writes
 * 0x80000001 and sets X and C, not V alone. The correct expectation must hold
 * on profiles 2 and 3 first, and the wrong one must not. */
static int wrong_sub_ea(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x9191) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.sr_after = 0x2711;
    checked.ram_after[0].value = 0x80000001;
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: sub-ea\n");
    return 1;
}

/* The SUBI.W #imm,Dn row against a wrong expectation: the overflow result
 * misread as 0x55667ffe. The correct expectation must hold on profiles 2 and 3
 * first, and the wrong one must not. */
static int wrong_subi(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x0441) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.regs_after[0].value = 0x55667ffe;   /* deliberately wrong */
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: subi\n");
    return 1;
}

/* The MOVE.L (An)+,abs.L row against a wrong expectation: the postincrement
 * misread as no advance (A0 stays 0x1800). The correct expectation must hold on
 * profiles 2 and 3 first, and the wrong one must not. */
static int wrong_move_post_absl(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x23d8) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.regs_after[0].value = 0x1800;   /* deliberately wrong */
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: move-post-absl\n");
    return 1;
}

/* The MOVE.W Dn,-(An) row against a wrong expectation: the predecrement
 * misread as no step (A7 stays 0x8000). The correct expectation must hold on
 * profiles 2 and 3 first, and the wrong one must not. */
static int wrong_move_word_pre(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x3f00) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    checked.regs_after[0].value = 0x8000;   /* deliberately wrong */
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: move-word-pre\n");
    return 1;
}

/* The SUB.B d16(A4),D0 row against two wrong expectations. An implementation
 * that treats the displacement source as plain (An) consumes no extension word
 * (PC 0x1002) and reads at A4 itself (0x1c00, zero), so D0 is unchanged and no
 * flag is set. An implementation that subtracts the extension word 0x0004
 * instead of the byte at A4+4 writes 0x40 and sets no flag. The correct
 * expectation must hold on profiles 2 and 3 first, and neither wrong one may. */
static int wrong_subb_d16(jw_machine *m, jw_machine *before)
{
    const row *found = NULL;
    row checked;
    size_t j;
    for (j = 0; j < sizeof(rows)/sizeof(rows[0]); ++j)
        if (rows[j].words[0] == 0x902c) { found = &rows[j]; break; }
    if (!found) return 2;
    checked = *found;
    for (uint32_t profile = 2; profile <= 3; ++profile)
        if (run_row(m, before, &checked, profile)) return 2;
    /* (An) misread: no extension word consumed, the byte is read at A4
     * (0x1c00, zero), so the low byte stays 0x44 and no flag is set. */
    checked.pc_after = 0x1002;
    checked.sr_after = 0x2700;
    checked.regs_after[0].reg = D0;
    checked.regs_after[0].value = 0x11223344;
    memset(checked.ram_after, 0, sizeof(checked.ram_after));
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    /* Extension-word misread: the extension word 0x0004 is subtracted instead
     * of the byte at A4+4, so the low byte becomes 0x40 and no flag is set. */
    checked = *found;
    checked.pc_after = 0x1004;
    checked.sr_after = 0x2700;
    checked.regs_after[0].reg = D0;
    checked.regs_after[0].value = 0x11223340;
    memset(checked.ram_after, 0, sizeof(checked.ram_after));
    if (!run_row(m, before, &checked, 2) || !run_row(m, before, &checked, 3)) return 0;
    fprintf(stderr, "wrong_expectation: subb-d16\n");
    return 1;
}


/* ---- Final evidence audit (--audit) ------------------------------------ */

#ifndef JW_AUDIT_SOURCE_DIR
#define JW_AUDIT_SOURCE_DIR "."
#endif
#ifndef JW_AUDIT_BUILD_DIR
#define JW_AUDIT_BUILD_DIR "."
#endif
#define AUDIT_FORMS (BREADTH_FORMS + 2u)
#define AUDIT_FIRST_SLICE 1u
#define AUDIT_MAX_TEXT (4u << 20)

enum { AUDIT_NONE, AUDIT_DROP_FLAG, AUDIT_DUPLICATE_ROW, AUDIT_HIDE_VECTOR, AUDIT_DROP_DIGEST,
       AUDIT_WRONG_FIGURE, AUDIT_STRUCTURE_ONLY, AUDIT_LEAVE_PENDING, AUDIT_DROP_CLASS_ROW,
       AUDIT_DROP_P4_FLAG };

/* The whole of a text file below a directory, or NULL. */
static char *audit_read(const char *directory, const char *name)
{
    char path[1024];
    FILE *file;
    long size;
    char *text;
    if (snprintf(path, sizeof(path), "%s/%s", directory, name) >= (int)sizeof(path)) return NULL;
    file = fopen(path, "rb");
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) || (size = ftell(file)) < 0 || (unsigned long)size > AUDIT_MAX_TEXT ||
        fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return NULL;
    }
    text = malloc((size_t)size + 1);
    if (!text || fread(text, 1, (size_t)size, file) != (size_t)size) {
        free(text);
        fclose(file);
        return NULL;
    }
    text[size] = 0;
    fclose(file);
    return text;
}

/* Write a scratch copy of a document into the build directory; the copy is read back
 * from there so the check sees only the scratch file. */
static char *audit_scratch(const char *directory, const char *name, const char *text)
{
    char path[1024];
    FILE *file;
    if (snprintf(path, sizeof(path), "%s/%s", directory, name) >= (int)sizeof(path)) return NULL;
    file = fopen(path, "wb");
    if (!file) return NULL;
    if (fwrite(text, 1, strlen(text), file) != strlen(text)) {
        fclose(file);
        return NULL;
    }
    fclose(file);
    return audit_read(directory, name);
}

/* A copy of `text` with the first `find` replaced by `replace`, or NULL when absent. */
static char *audit_replace(const char *text, const char *find, const char *replace)
{
    const char *at = strstr(text, find);
    size_t head, tail;
    char *out;
    if (!at) return NULL;
    head = (size_t)(at - text);
    tail = strlen(at + strlen(find));
    out = malloc(head + strlen(replace) + tail + 1);
    if (!out) return NULL;
    memcpy(out, text, head);
    memcpy(out + head, replace, strlen(replace));
    memcpy(out + head + strlen(replace), at + strlen(find), tail + 1);
    return out;
}

static int audit_fail(const char *marker, const char *what)
{
    fprintf(stderr, "%s: %s\n", marker, what);
    return 1;
}

/* The next run of digits at or after *cursor, ignoring thousands separators; 0 when none. */
static int audit_number(const char **cursor, unsigned long *value)
{
    const char *p = *cursor;
    while (*p && (*p < '0' || *p > '9')) ++p;
    if (!*p) return 0;
    *value = 0;
    while ((*p >= '0' && *p <= '9') || (*p == ',' && p[1] >= '0' && p[1] <= '9')) {
        if (*p != ',') *value = *value * 10 + (unsigned long)(*p - '0');
        ++p;
    }
    *cursor = p;
    return 1;
}

static int audit_is_hex64(const char *p)
{
    unsigned i;
    for (i = 0; i < 64; ++i)
        if (!((p[i] >= '0' && p[i] <= '9') || (p[i] >= 'a' && p[i] <= 'f'))) return 0;
    return p[64] == '`';
}

/* (a) Every row of the breadth and baseline tables carries an evidence flag. */
static int audit_a(const breadth_form *forms, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        if (!(forms[i].flags & (FORM_CORPUS | FORM_VECTOR))) {
            fprintf(stderr, "audit_a: form %s carries no evidence flag\n", forms[i].name);
            return 1;
        }
    for (i = 0; i < BASELINE_EXTRAS; ++i)
        if (!(baseline_extras[i].flags & (FORM_CORPUS | FORM_VECTOR))) {
            fprintf(stderr, "audit_a: baseline form %s carries no evidence flag\n", baseline_extras[i].name);
            return 1;
        }
    printf("audit_a ok: %u breadth rows and %u baseline rows each carry an evidence flag\n", count,
           (unsigned)BASELINE_EXTRAS);
    return 0;
}

/* (b) Each corpus-flagged row equals exactly one pinned pair of the profile 2 slices after
 * the first, and each such pair equals exactly one corpus-flagged row. */
static int audit_b(const breadth_form *forms, unsigned count)
{
    unsigned s, f, i, k, rows_checked = 0, pairs_checked = 0, aliases = 0;
    for (k = 0; k < count; ++k) {
        unsigned matches = 0;
        if (!(forms[k].flags & FORM_CORPUS)) continue;
        ++rows_checked;
        for (s = AUDIT_FIRST_SLICE; s < SLICES; ++s)
            for (f = 0; f < slice_table[s].count && slice_table[s].profile != 4; ++f)
                for (i = 0; i < MAX_PAIRS && slice_table[s].families[f].pairs[i].mask; ++i) {
                    const pair_rule *pair = &slice_table[s].families[f].pairs[i];
                    if (pair->cases && pair->mask == forms[k].mask && pair->value == forms[k].value) ++matches;
                }
        if (matches != 1) {
            fprintf(stderr, "audit_b: corpus row %s equals %u pinned pairs, not one\n", forms[k].name, matches);
            return 1;
        }
    }
    for (s = AUDIT_FIRST_SLICE; s < SLICES; ++s)
        for (f = 0; f < slice_table[s].count && slice_table[s].profile != 4; ++f) {
            const family_rule *family = &slice_table[s].families[f];
            size_t length = strlen(family->name);
            for (i = 0; i < MAX_PAIRS && family->pairs[i].mask; ++i) {
                unsigned matches = 0;
                if (!family->pairs[i].cases) continue;
                ++pairs_checked;
                for (k = 0; k < count; ++k)
                    if ((forms[k].flags & FORM_CORPUS) && forms[k].mask == family->pairs[i].mask &&
                        forms[k].value == family->pairs[i].value) ++matches;
                if (matches != 1) {
                    fprintf(stderr, "audit_b: slice %u family %s pair %04x/%04x equals %u corpus rows, not one\n",
                            s, family->name, (unsigned)family->pairs[i].mask, (unsigned)family->pairs[i].value,
                            matches);
                    return 1;
                }
                if (length && family->name[length - 1] == '+') ++aliases;
            }
        }
    printf("audit_b ok: %u corpus rows and %u pinned pairs of the profile 2 slices from %u pair one to one (%u pairs of alias families)\n",
           rows_checked, pairs_checked, AUDIT_FIRST_SLICE, aliases);
    return 0;
}

/* (b) for the exceptions profile: the rows of the two profile 4 tables (the added words and
 * the exemption classes) against the pinned pairs of the slices that replay on profile 4.
 * Each row flagged FORM_CORPUS equals exactly one nonzero pair, each nonzero pair equals
 * exactly one corpus-flagged row and every row carries a flag. A family named .run repeats
 * the pair of its .frame sibling (one source file, two final-program-counter conventions)
 * and counts with it. `dropped` is the class row a control removes; `unflagged` the row a
 * control strips of its corpus flag. Neither is applied when negative. */
static int audit_b_profile4(int dropped, int unflagged)
{
    breadth_form forms[P4_ADDED_ROWS + P4_CLASS_ROWS];
    unsigned count = 0, s, f, i, k, rows_checked = 0, pairs_checked = 0, twins = 0, class_rows = 0;
    for (i = 0; i < P4_ADDED_ROWS; ++i) forms[count++] = p4_added_rows[i];
    for (i = 0; i < P4_CLASS_ROWS; ++i) {
        if ((int)i == dropped) continue;
        forms[count++] = p4_class_rows[i];
        ++class_rows;
    }
    if (unflagged >= 0) forms[unflagged].flags &= ~(unsigned)FORM_CORPUS;
    for (k = 0; k < count; ++k) {
        unsigned matches = 0;
        if (!(forms[k].flags & (FORM_CORPUS | FORM_VECTOR))) {
            fprintf(stderr, "audit_b: profile 4 row %s carries no evidence flag\n", forms[k].name);
            return 1;
        }
        if (!(forms[k].flags & FORM_CORPUS)) continue;
        ++rows_checked;
        for (s = 0; s < SLICES; ++s)
            for (f = 0; f < slice_table[s].count && slice_table[s].profile == 4; ++f) {
                const family_rule *family = &slice_table[s].families[f];
                const size_t length = strlen(family->name);
                if (length > 4 && !strcmp(family->name + length - 4, ".run")) continue;
                for (i = 0; i < MAX_PAIRS && family->pairs[i].mask; ++i)
                    if (family->pairs[i].cases && family->pairs[i].mask == forms[k].mask &&
                        family->pairs[i].value == forms[k].value) ++matches;
            }
        if (matches != 1) {
            fprintf(stderr, "audit_b: profile 4 corpus row %s equals %u pinned pairs, not one\n", forms[k].name,
                    matches);
            return 1;
        }
    }
    for (s = 0; s < SLICES; ++s)
        for (f = 0; f < slice_table[s].count && slice_table[s].profile == 4; ++f) {
            const family_rule *family = &slice_table[s].families[f];
            const size_t length = strlen(family->name);
            const int twin = length > 4 && !strcmp(family->name + length - 4, ".run");
            for (i = 0; i < MAX_PAIRS && family->pairs[i].mask; ++i) {
                unsigned matches = 0;
                if (!family->pairs[i].cases) continue;
                for (k = 0; k < count; ++k)
                    if ((forms[k].flags & FORM_CORPUS) && forms[k].mask == family->pairs[i].mask &&
                        forms[k].value == family->pairs[i].value) ++matches;
                if (matches != 1) {
                    fprintf(stderr, "audit_b: slice %u family %s pair %04x/%04x equals %u corpus rows, not one\n", s,
                            family->name, (unsigned)family->pairs[i].mask, (unsigned)family->pairs[i].value, matches);
                    return 1;
                }
                if (twin) ++twins;
                else ++pairs_checked;
            }
        }
    printf("audit_b ok: %u profile 4 corpus rows and %u pinned pairs pair one to one (%u twin pairs of run families); class_rows=%u\n",
           rows_checked, pairs_checked, twins, class_rows);
    return 0;
}

/* (c) Every vector-flagged breadth row is executed by a vector row on profiles 2 and 3 and
 * refused on profile 1. `hidden` removes the rows of one form from the run. */
static int audit_c(jw_machine *m, jw_machine *other, const breadth_form *forms, unsigned count, int hidden)
{
    unsigned char executed2[AUDIT_FORMS] = {0}, executed3[AUDIT_FORMS] = {0}, refused1[AUDIT_FORMS] = {0};
    unsigned i, k, vector_forms = 0, ran = 0;
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i) {
        int skip = 0;
        for (k = 0; k < count; ++k)
            if ((int)k == hidden && breadth_matches(&forms[k], rows[i].words[0])) skip = 1;
        if (skip) continue;
        if (run_row(m, other, &rows[i], 2) || run_row(m, other, &rows[i], 3) || run_row(m, other, &rows[i], 1)) {
            fprintf(stderr, "audit_c: row \"%s\" does not run\n", rows[i].name);
            return 1;
        }
        ++ran;
        for (k = 0; k < count; ++k)
            if (breadth_matches(&forms[k], rows[i].words[0])) {
                executed2[k] = executed3[k] = 1;
                if (rows[i].diagnostic != SAME) refused1[k] = 1;
            }
    }
    for (k = 0; k < count; ++k) {
        if (!(forms[k].flags & FORM_VECTOR) || (forms[k].flags & FORM_PENDING)) continue;
        ++vector_forms;
        if (!executed2[k] || !executed3[k]) {
            fprintf(stderr, "audit_c: vector row %s is not executed on profiles 2 and 3\n", forms[k].name);
            return 1;
        }
        if (!refused1[k] && !(forms[k].flags & FORM_PROFILE1)) {
            fprintf(stderr, "audit_c: vector row %s is not refused on profile 1\n", forms[k].name);
            return 1;
        }
    }
    printf("audit_c ok: %u vector rows executed on profiles 2 and 3 and refused on profile 1 by %u rows\n",
           vector_forms, ran);
    return 0;
}

/* (d) The contract records one digest per slice, and each recorded digest is a digest the
 * generated corpus command checks. */
static int audit_d(const char *contract, const char *command_script)
{
    const char *line = contract;
    unsigned recorded = 0;
    while ((line = strstr(line, "\n| `m68000-")) != NULL) {
        const char *end = strchr(line + 1, '\n');
        const char *p = line + 1;
        int found = 0;
        char digest[65];
        if (!end) end = line + strlen(line);
        while (p + 65 <= end) {
            if (*p == '`' && audit_is_hex64(p + 1)) {
                memcpy(digest, p + 1, 64);
                digest[64] = 0;
                found = 1;
                break;
            }
            ++p;
        }
        if (found) {
            ++recorded;
            if (!strstr(command_script, digest)) {
                fprintf(stderr, "audit_d: a recorded slice digest is not checked by the corpus command: %s\n", digest);
                return 1;
            }
        }
        line = end;
    }
    if (recorded != SLICES) {
        fprintf(stderr, "audit_d: the contract records %u slice digests for %u slices\n", recorded, (unsigned)SLICES);
        return 1;
    }
    printf("audit_d ok: %u slices and %u recorded slice digests\n", (unsigned)SLICES, recorded);
    return 0;
}

/* (e) The row counts recomputed from the tables equal the figures of the generated statement. */
static int audit_e(const char *page, const breadth_form *forms, unsigned count)
{
    const char *cursor = strstr(page, "The accepted set is covered by ");
    unsigned long shown_rows, shown_pairs, shown_further, shown_corpus, shown_vector;
    unsigned long rows_total, further = 0, corpus = 0, vector = 0, i;
    if (!cursor || !audit_number(&cursor, &shown_rows) || !audit_number(&cursor, &shown_pairs) ||
        !audit_number(&cursor, &shown_further) || !audit_number(&cursor, &shown_corpus) ||
        !audit_number(&cursor, &shown_vector)) {
        fprintf(stderr, "audit_e: the statement block has no row figures\n");
        return 1;
    }
    for (i = 0; i < BASELINE_EXTRAS; ++i) {
        ++further;
        if (baseline_extras[i].flags & FORM_CORPUS) ++corpus;
        if (baseline_extras[i].flags & FORM_VECTOR) ++vector;
    }
    for (i = 0; i < LEGACY_FORMS; ++i) {
        ++further;
        if (legacy_forms[i].flags & FORM_CORPUS) ++corpus;
        if (legacy_forms[i].flags & FORM_VECTOR) ++vector;
    }
    for (i = 0; i < count; ++i) {
        if (forms[i].flags & FORM_PENDING) continue;
        ++further;
        if (forms[i].flags & FORM_CORPUS) ++corpus;
        if (forms[i].flags & FORM_VECTOR) ++vector;
    }
    rows_total = PAIRS + further;
    if (shown_rows != rows_total || shown_pairs != PAIRS || shown_further != further || shown_corpus != corpus ||
        shown_vector != vector) {
        fprintf(stderr, "audit_e: tables give R=%lu P=%lu further=%lu C=%lu V=%lu, the statement shows %lu %lu %lu %lu %lu\n",
                rows_total, (unsigned long)PAIRS, further, corpus, vector, shown_rows, shown_pairs, shown_further,
                shown_corpus, shown_vector);
        return 1;
    }
    printf("audit_e ok: R=%lu P=%lu further=%lu C=%lu V=%lu equal the statement\n", rows_total,
           (unsigned long)PAIRS, further, corpus, vector);
    return 0;
}

/* (f) The generated corpus command replays every slice: it lists all of them and none is
 * structure-only. */
static int audit_f(const char *command_script)
{
    const char *command = strstr(command_script, "COMMAND");
    const char *p;
    unsigned listed = 0;
    if (!command) return audit_fail("audit_f", "the generated corpus script has no command");
    if (strstr(command, "--structure-only")) return audit_fail("audit_f", "a slice is structure-only");
    for (p = command; (p = strstr(p, "tests/data/m68000-")) != NULL; ++p) ++listed;
    if (listed != SLICES) {
        fprintf(stderr, "audit_f: the corpus command lists %u slices for %u\n", listed, (unsigned)SLICES);
        return 1;
    }
    printf("audit_f ok: no slice is structure-only; the command replays %u slices\n", listed);
    return 0;
}

/* (g) No row waits for a decoder. */
static int audit_g(const breadth_form *forms, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        if (forms[i].flags & FORM_PENDING) {
            fprintf(stderr, "audit_g: form %s is pending\n", forms[i].name);
            return 1;
        }
    for (i = 0; i < BASELINE_EXTRAS; ++i)
        if (baseline_extras[i].flags & FORM_PENDING) {
            fprintf(stderr, "audit_g: baseline form %s is pending\n", baseline_extras[i].name);
            return 1;
        }
    printf("audit_g ok: no row is pending\n");
    return 0;
}

/* The evidence limits of every family, from the pin table: the selected count, the number of
 * pairs and the smallest pinned pair count. Printed for the phase summary, not asserted. */
static void audit_limits(void)
{
    unsigned s, f, i;
    for (s = 0; s < SLICES; ++s)
        for (f = 0; f < slice_table[s].count; ++f) {
            const family_rule *family = &slice_table[s].families[f];
            unsigned pairs_listed = 0, smallest = 0xffffu, zero = 0;
            for (i = 0; i < MAX_PAIRS && family->pairs[i].mask; ++i) {
                ++pairs_listed;
                if (!family->pairs[i].cases) ++zero;
                else if (family->pairs[i].cases < smallest) smallest = family->pairs[i].cases;
            }
            printf("limits slice=%u family=%s selected=%lu pairs=%u smallest_pair=%u empty_pairs=%u\n", s,
                   family->name, (unsigned long)family->pinned, pairs_listed, smallest == 0xffffu ? 0u : smallest, zero);
        }
}

static int audit(int argc, char **argv)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    const char *source_dir = JW_AUDIT_SOURCE_DIR, *build_dir = JW_AUDIT_BUILD_DIR;
    breadth_form forms[AUDIT_FORMS];
    unsigned count = BREADTH_FORMS;
    int control = AUDIT_NONE, hidden = -1, status = 0, i;
    char *contract, *page, *command_script;
    jw_machine *m = NULL, *other = malloc(sizeof(*other));
    for (i = 2; i < argc; ++i) {
        if (!strcmp(argv[i], "--source-dir") && i + 1 < argc) source_dir = argv[++i];
        else if (!strcmp(argv[i], "--build-dir") && i + 1 < argc) build_dir = argv[++i];
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--drop-flag")) control = AUDIT_DROP_FLAG;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--duplicate-row")) control = AUDIT_DUPLICATE_ROW;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--hide-vector")) control = AUDIT_HIDE_VECTOR;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--drop-digest")) control = AUDIT_DROP_DIGEST;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--wrong-figure")) control = AUDIT_WRONG_FIGURE;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--structure-only")) control = AUDIT_STRUCTURE_ONLY;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--leave-pending")) control = AUDIT_LEAVE_PENDING;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--drop-class-row")) control = AUDIT_DROP_CLASS_ROW;
        else if (control == AUDIT_NONE && !strcmp(argv[i], "--drop-p4-flag")) control = AUDIT_DROP_P4_FLAG;
        else return audit_fail("audit_usage", "unknown argument");
    }
    (void)&pair_matches; /* the pair table's helper is unused here; its header stays unchanged */
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    memcpy(forms, breadth_forms, sizeof(breadth_forms));
    if (control == AUDIT_DROP_FLAG) forms[0].flags &= ~(unsigned)(FORM_CORPUS | FORM_VECTOR);
    if (control == AUDIT_LEAVE_PENDING) forms[0].flags |= FORM_PENDING;
    if (control == AUDIT_DUPLICATE_ROW) {
        unsigned k;
        for (k = 0; k < count && !(forms[k].flags & FORM_CORPUS); ++k) {}
        CHECK(k < count);
        forms[count++] = forms[k];
    }
    if (control == AUDIT_HIDE_VECTOR) {
        unsigned k;
        for (k = 0; k < count && (!(forms[k].flags & FORM_VECTOR) || (forms[k].flags & FORM_PENDING)); ++k) {}
        CHECK(k < count);
        hidden = (int)k;
    }
    contract = audit_read(source_dir, "docs/native-contract.md");
    page = audit_read(source_dir, "docs/supported.md");
    command_script = audit_read(build_dir, "CpuCorpus.cmake");
    if (!contract || !page || !command_script) return audit_fail("audit_input", "a document or the generated corpus script is unreadable");
    if (control == AUDIT_DROP_DIGEST) {
        /* The first slice row of the evidence table loses its digest. */
        char *copy = audit_replace(contract, "| `m68000-slice.bin` | 771,972 | `ceed8abf62bb5d4cc68058e2145e1250d7f0f4f2efc6687a3154eb7032596d01`",
                                   "| `m68000-slice.bin` | 771,972 | `removed`");
        CHECK(copy);
        free(contract);
        contract = audit_scratch(build_dir, "audit-contract.md", copy);
        free(copy);
        CHECK(contract);
    }
    if (control == AUDIT_WRONG_FIGURE) {
        char *copy = audit_replace(page, " of which ", " of which 9");
        CHECK(copy);
        free(page);
        page = audit_scratch(build_dir, "audit-supported.md", copy);
        free(copy);
        CHECK(page);
    }
    if (control == AUDIT_STRUCTURE_ONLY) {
        char *copy = audit_replace(command_script, "\n  RESULT_VARIABLE", " --structure-only 5\n  RESULT_VARIABLE");
        CHECK(copy);
        free(command_script);
        command_script = audit_scratch(build_dir, "audit-corpus.cmake", copy);
        free(copy);
        CHECK(command_script);
    }
    if (control == AUDIT_DROP_CLASS_ROW || control == AUDIT_DROP_P4_FLAG) {
        /* These two controls change only the profile 4 rows: run only the audit that reads them. */
        status = audit_b_profile4(control == AUDIT_DROP_CLASS_ROW ? 0 : -1, control == AUDIT_DROP_P4_FLAG ? 0 : -1);
        free(contract);
        free(page);
        free(command_script);
        jw_machine_destroy(m);
        free(other);
        return status ? 1 : 0;
    }
    status |= audit_a(forms, count);
    status |= audit_b(forms, count);
    status |= audit_b_profile4(-1, -1);
    status |= audit_c(m, other, forms, count, hidden);
    status |= audit_d(contract, command_script);
    status |= audit_e(page, forms, count);
    status |= audit_f(command_script);
    status |= audit_g(forms, count);
    if (!status && control == AUDIT_NONE) audit_limits();
    free(contract);
    free(page);
    free(command_script);
    jw_machine_destroy(m);
    free(other);
    return status ? 1 : 0;
}

/* --expect-wrong, --wrong-form, --wrong-divs, --wrong-tas, --wrong-shift, --drop-form and --partial-commit are negative
 * controls; each must exit 1. */
int main(int argc, char **argv)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *m = NULL, *other;
    uint32_t profile;
    size_t i, j;
    int covered[BREADTH_FORMS] = {0};
    int expect_wrong = argc == 2 && !strcmp(argv[1], "--expect-wrong");
    int wrong_form = argc == 2 && !strcmp(argv[1], "--wrong-form");
    int partial = argc == 2 && !strcmp(argv[1], "--partial-commit");
    int first_addx = -1, first_divs = -1, first_tas = -1, first_shift = -1;
    int wrong_tas = argc == 2 && !strcmp(argv[1], "--wrong-tas");
    int wrong_shift = argc == 2 && !strcmp(argv[1], "--wrong-shift");
    int wrong_divs = argc == 2 && !strcmp(argv[1], "--wrong-divs");
    int wrong_immediate = argc == 2 && !strcmp(argv[1], "--wrong-immediate-ea");
    int wrong_jsr = argc == 2 && !strcmp(argv[1], "--wrong-jsr-pc");
    int wrong_cmpw_flag = argc == 2 && !strcmp(argv[1], "--wrong-cmpw");
    int wrong_movem = argc == 2 && !strcmp(argv[1], "--wrong-movem-d16");
    int wrong_movem_store_flag = argc == 2 && !strcmp(argv[1], "--wrong-movem-store");
    int wrong_bcc_word_flag = argc == 2 && !strcmp(argv[1], "--wrong-bcc-word");
    int wrong_move_post_disp_flag = argc == 2 && !strcmp(argv[1], "--wrong-move-post-disp");
    int wrong_add_post_flag = argc == 2 && !strcmp(argv[1], "--wrong-add-post");
    int wrong_subb_d16_flag = argc == 2 && !strcmp(argv[1], "--wrong-subb-d16");
    int wrong_add_ea_flag = argc == 2 && !strcmp(argv[1], "--wrong-add-ea");
    int wrong_sub_ea_flag = argc == 2 && !strcmp(argv[1], "--wrong-sub-ea");
    int wrong_subi_flag = argc == 2 && !strcmp(argv[1], "--wrong-subi");
    int wrong_move_post_absl_flag = argc == 2 && !strcmp(argv[1], "--wrong-move-post-absl");
    int wrong_move_word_pre_flag = argc == 2 && !strcmp(argv[1], "--wrong-move-word-pre");
    int drop_form = argc == 2 && !strcmp(argv[1], "--drop-form");
    int dropped = -1;
    if (argc >= 2 && !strcmp(argv[1], "--audit")) return audit(argc, argv);
    CHECK(argc == 1 || expect_wrong || wrong_form || wrong_divs || wrong_tas || wrong_shift || drop_form || partial ||
          wrong_immediate || wrong_jsr || wrong_cmpw_flag || wrong_movem || wrong_movem_store_flag ||
          wrong_bcc_word_flag || wrong_move_post_disp_flag || wrong_add_post_flag || wrong_subb_d16_flag ||
          wrong_add_ea_flag || wrong_sub_ea_flag || wrong_subi_flag ||
          wrong_move_post_absl_flag || wrong_move_word_pre_flag);
    other = malloc(sizeof(*other)); /* after the audit dispatch, which allocates its own */
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    if (partial) return partial_commit(m, other);
    if (wrong_immediate) return wrong_immediate_ea(m, other);
    if (wrong_jsr) return wrong_jsr_pc(m, other);
    if (wrong_cmpw_flag) return wrong_cmpw(m, other);
    if (wrong_movem) return wrong_movem_d16(m, other);
    if (wrong_movem_store_flag) return wrong_movem_store(m, other);
    if (wrong_bcc_word_flag) return wrong_bcc_word(m, other);
    if (wrong_move_post_disp_flag) return wrong_move_post_disp(m, other);
    if (wrong_add_post_flag) return wrong_add_post(m, other);
    if (wrong_subb_d16_flag) return wrong_subb_d16(m, other);
    if (wrong_add_ea_flag) return wrong_add_ea(m, other);
    if (wrong_sub_ea_flag) return wrong_sub_ea(m, other);
    if (wrong_subi_flag) return wrong_subi(m, other);
    if (wrong_move_post_absl_flag) return wrong_move_post_absl(m, other);
    if (wrong_move_word_pre_flag) return wrong_move_word_pre(m, other);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_addx < 0; ++i)
        if (!strncmp(rows[i].name, "addx", 4)) first_addx = (int)i;
    CHECK(first_addx >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_divs < 0; ++i)
        if (!strncmp(rows[i].name, "divs", 4)) first_divs = (int)i;
    CHECK(first_divs >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_tas < 0; ++i)
        if (!strncmp(rows[i].name, "tas", 3)) first_tas = (int)i;
    CHECK(first_tas >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]) && first_shift < 0; ++i)
        if (!strncmp(rows[i].name, "asl", 3)) first_shift = (int)i;
    CHECK(first_shift >= 0);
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
                              (wrong_divs && (int)i == first_divs) || (wrong_tas && (int)i == first_tas) ||
                              (wrong_shift && (int)i == first_shift);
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
