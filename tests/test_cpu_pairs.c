/* One hand-derived vector per listed instruction and addressing-mode pair, run
 * on real RAM in all three profiles. Expected values come from the Motorola
 * M68000 Family Programmer's Reference Manual (M68000PRM) sections 2.2
 * (effective addressing), 4 and 6 (instruction details); they are not taken
 * from the decoder. Profiles 2 and 3 must produce the stated change and no
 * other; the diagnostic profile either shares the form or faults atomically.
 * A coverage list then requires a row for each listed pair. */
#include "cpu_rows.h"
#include "cpu_pairs.h"
#include "cpu_breadth.h"

/* MOVE sets N and Z from the operand, clears V and C and keeps X. Starting from
 * all five flags set shows each effect. */
static const row rows[] = {
    /* MOVE.L, PRM section 4 "MOVE" */
    {.name = "move.l #imm,D2", .diagnostic = OPCODE,
     .words = {0x243c, 0x8000, 0x0001}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1006,
     .regs_after = {{D2, 0x80000001}}},
    {.name = "move.l #imm,(A0)+ writes the long before advancing A0",
     .diagnostic = OPCODE, .words = {0x20fc, 0x1234, 0x5678}, .sr = 0x271f,
     .sr_after = 0x2710, .pc_after = 0x1006, .regs_after = {{A0, 0x1804}},
     .ram_after = {{0x1800, 4, 0x12345678}}},
    {.name = "move.l (A7),D0", .diagnostic = OPCODE,
     .words = {0x2017}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x8000, 4, 0xcafebabe}}, .regs_after = {{D0, 0xcafebabe}}},
    {.name = "move.l (A7)+,D1", .diagnostic = OPCODE,
     .words = {0x221f}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs_after = {{D1, 0}, {A7, 0x8004}}},
    {.name = "move.l A7,D3", .diagnostic = OPCODE,
     .words = {0x260f}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D3, 0x8000}}},
    {.name = "move.l A2,(A7) stores the register value and sets N, keeping X",
     .diagnostic = OPCODE, .words = {0x2e8a}, .sr = 0x2717, .sr_after = 0x2718,
     .pc_after = 0x1002, .regs = {{A2, 0x89abcdef}},
     .ram_after = {{0x8000, 4, 0x89abcdef}}},
    {.name = "move.l A6,(A4) stores zero and sets Z, leaving X clear",
     .diagnostic = OPCODE, .words = {0x288e}, .sr = 0x270b, .sr_after = 0x2704,
     .pc_after = 0x1002, .regs = {{A6, 0}, {A4, 0x1960}},
     .ram = {{0x1960, 4, 0xfeedbeef}}, .ram_after = {{0x1960, 4, 0}}},
    {.name = "move.l A0,(A1)+", .diagnostic = OPCODE,
     .words = {0x22c8}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A1, 0x1904}}, .ram_after = {{0x1900, 4, 0x1800}}},
    {.name = "move.l A7,(A7)+ stores the initial A7", .diagnostic = OPCODE,
     .words = {0x2ecf}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A7, 0x8004}}, .ram_after = {{0x8000, 4, 0x8000}}},
    {.name = "move.l A7,-(A7) stores the initial A7", .diagnostic = OPCODE,
     .words = {0x2f0f}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x8000}}},
    {.name = "move.l A7,d16(A7)", .diagnostic = OPCODE,
     .words = {0x2f4f, 0xfffc}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram_after = {{0x7ffc, 4, 0x8000}}},
    {.name = "move.l D2,D4", .diagnostic = OPCODE,
     .words = {0x2802}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D4, 0x99aabbcc}}},
    {.name = "move.l D0,(A7)", .diagnostic = OPCODE,
     .words = {0x2e80}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram_after = {{0x8000, 4, 0x11223344}}},
    {.name = "move.l D0,-(A7)", .diagnostic = OPCODE,
     .words = {0x2f00}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x11223344}}},
    {.name = "move.l D0,d16(A7)", .diagnostic = OPCODE,
     .words = {0x2f40, 0x0008}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram_after = {{0x8008, 4, 0x11223344}}},
    {.name = "move.l d16(A7),D0", .diagnostic = OPCODE,
     .words = {0x202f, 0x0010}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x8010, 4, 0x01020304}}, .regs_after = {{D0, 0x01020304}}},
    {.name = "move.l D0,abs.l", .diagnostic = SAME,
     .words = {0x23c0, 0x0000, 0x1800}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .ram_after = {{0x1800, 4, 0x11223344}}},
    {.name = "move.l #imm,abs.l", .diagnostic = SAME,
     .words = {0x23fc, 0x1234, 0x5678, 0x0000, 0x1800}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x100a,
     .ram_after = {{0x1800, 4, 0x12345678}}},
    /* MOVEA, PRM section 4 "MOVEA": no condition codes, word sources sign-extend. */
    {.name = "movea.l D2,A7", .diagnostic = OPCODE,
     .words = {0x2e42}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A7, 0x99aabbcc}}},
    {.name = "movea.l A7,A0", .diagnostic = OPCODE,
     .words = {0x204f}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A0, 0x8000}}},
    {.name = "movea.l (A7),A1 reads a long without changing A7 or the condition codes",
     .diagnostic = OPCODE, .words = {0x2257}, .sr = 0x271f, .sr_after = 0x271f,
     .pc_after = 0x1002, .ram = {{0x8000, 4, 0x89abcdef}},
     .regs_after = {{A1, 0x89abcdef}}},
    {.name = "movea.l (A7)+,A1 loads before advancing A7",
     .diagnostic = OPCODE, .words = {0x225f}, .sr = 0x271f, .sr_after = 0x271f,
     .pc_after = 0x1002, .ram = {{0x8000, 4, 0x89abcdef}},
     .regs_after = {{A7, 0x8004}, {A1, 0x89abcdef}}},
    {.name = "movea.l (A7)+,A7 writes the loaded value after source postincrement",
     .diagnostic = OPCODE, .words = {0x2e5f}, .sr = 0x271f, .sr_after = 0x271f,
     .pc_after = 0x1002, .ram = {{0x8000, 4, 0x12345678}},
     .regs_after = {{A7, 0x12345678}}},
    /* MOVE.L d16(PC),Dn uses the address of the extension word as its base. */
    {.name = "move.l negative d16(PC),D2 uses the extension address and sign extends",
     .diagnostic = OPCODE, .words = {0x243a, 0xfff6}, .sr = 0x271f,
     .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x0ff8, 4, 0x80000001}}, .regs_after = {{D2, 0x80000001}}},
    {.name = "move.l positive d16(PC),D2 uses the extension address",
     .diagnostic = OPCODE, .words = {0x243a, 0x0010}, .sr = 0x271f,
     .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x1012, 4, 0x81234567}, {0x1014, 4, 0x456789ab}},
     .regs_after = {{D2, 0x81234567}}},
    {.name = "movea.w #imm,A4", .diagnostic = OPCODE,
     .words = {0x387c, 0xfea2}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A4, 0xfffffea2}}},
    {.name = "movea.w #imm,A7", .diagnostic = OPCODE,
     .words = {0x3e7c, 0x7fff}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7fff}}},
    /* MOVE.W */
    {.name = "move.w D0,D1", .diagnostic = OPCODE,
     .words = {0x3200}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D1, 0x55663344}}},
    {.name = "move.w D7,(A7)+", .diagnostic = OPCODE,
     .words = {0x3ec7}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 2, 0x8000}}},
    {.name = "move.w D0,abs.l", .diagnostic = OPCODE,
     .words = {0x33c0, 0x0000, 0x1800}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .ram_after = {{0x1800, 2, 0x3344}}},
    {.name = "move.w d16(A7),D0", .diagnostic = OPCODE,
     .words = {0x302f, 0x0002}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x8002, 2, 0xf00d}}, .regs_after = {{D0, 0x1122f00d}}},
    /* MOVE.B d16(An),(An)+: a byte step on A7 is 2 (PRM section 2.2.4), and the
     * source address is formed before the destination increment. */
    {.name = "move.b d16(A7),(A7)+", .diagnostic = OPCODE,
     .words = {0x1eef, 0x0004}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x8004, 1, 0xa5}}, .regs_after = {{A7, 0x8002}}, .ram_after = {{0x8000, 1, 0xa5}}},
    {.name = "move.b d16(A0),(A0)+", .diagnostic = OPCODE,
     .words = {0x10e8, 0x0003}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1004,
     .ram = {{0x1800, 1, 0xff}}, .regs_after = {{A0, 0x1801}}, .ram_after = {{0x1800, 1, 0}}},
    {.name = "move.b d16(A7),(A0)+", .diagnostic = OPCODE,
     .words = {0x10ef, 0x0017}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x8017, 1, 0x5a}}, .regs_after = {{A0, 0x1801}}, .ram_after = {{0x1800, 1, 0x5a}}},
    {.name = "move.b (A7)+,(A7)+ writes at the incremented source and advances twice",
     .diagnostic = OPCODE, .words = {0x1edf}, .sr = 0x271f, .sr_after = 0x2718,
     .pc_after = 0x1002, .ram = {{0x8000, 1, 0x80}}, .regs_after = {{A7, 0x8004}},
     .ram_after = {{0x8002, 1, 0x80}}},
    /* LEA, PRM section 4 "LEA": no access and no condition codes. */
    {.name = "lea abs.l,A0", .diagnostic = OPCODE,
     .words = {0x41f9, 0x0000, 0x62fc}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1006,
     .regs_after = {{A0, 0x62fc}}},
    {.name = "lea abs.l,A7", .diagnostic = OPCODE,
     .words = {0x4ff9, 0x0020, 0x0000}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1006,
     .regs_after = {{A7, 0x200000}}},
    {.name = "lea -5(PC),A3 uses the extension word address and does not read the target",
     .diagnostic = OPCODE, .words = {0x47fa, 0xfffb}, .sr = 0x271f,
     .sr_after = 0x271f, .pc_after = 0x1004, .regs_after = {{A3, 0x0ffd}}},
    {.name = "lea d16(A7),A7", .diagnostic = OPCODE,
     .words = {0x4fef, 0x000c}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x800c}}},
    {.name = "lea d16(A7),A1", .diagnostic = OPCODE,
     .words = {0x43ef, 0xfffe}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A1, 0x7ffe}}},
    /* Brief extension word, PRM section 2.1: D/A, register, W/L, displacement.
     * Bits 10-8 are ignored by the 68000. */
    {.name = "lea 0(A1,D2.l),A0", .diagnostic = OPCODE,
     .words = {0x41f1, 0x2800}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A0, 0x99aad4cc}}},
    {.name = "lea -1(A0,A7.w),A7 with extension bits 10-8 set",
     .diagnostic = OPCODE,
     .words = {0x4ff0, 0xf7ff}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0xffff97ff}}},
    {.name = "lea 4(A7,D5.w),A2", .diagnostic = OPCODE,
     .words = {0x45f7, 0x5004}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A2, 0x8002}}},
    /* CLR and SWAP, PRM section 4: N and Z, V and C cleared, X kept. */
    {.name = "clr.w D0", .diagnostic = OPCODE,
     .words = {0x4240}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs_after = {{D0, 0x11220000}}},
    {.name = "clr.l -(A7)", .diagnostic = OPCODE,
     .words = {0x42a7}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .ram = {{0x7ffc, 4, 0xffffffff}}, .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0}}},
    {.name = "swap D0", .diagnostic = OPCODE,
     .words = {0x4840}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D0, 0x33441122}}},
    {.name = "swap D7", .diagnostic = OPCODE,
     .words = {0x4847}, .sr = 0x270f, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D7, 0x80000000}}},
    /* PEA (An) calculates the effective address without dereferencing it. */
    {.name = "pea (A7) pushes the original stack pointer and keeps flags",
     .diagnostic = OPCODE, .words = {0x4857}, .sr = 0x271f, .sr_after = 0x271f,
     .pc_after = 0x1002, .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x8000}}},
    /* MOVEQ and absolute PEA. */
    {.name = "moveq #-1,D3", .diagnostic = SAME,
     .words = {0x76ff}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D3, 0xffffffff}}},
    {.name = "pea abs.w", .diagnostic = OPCODE,
     .words = {0x4878, 0x0080}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x80}}},
    {.name = "pea abs.l", .diagnostic = OPCODE,
     .words = {0x4879, 0x0000, 0x62fc}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1006,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x62fc}}},
    /* MOVEM.L, PRM section 4 "MOVEM". To -(An) the mask runs from A7 (bit 0) to
     * D0 (bit 15), each store predecrements, and a listed base register stores
     * its initial value. From (An)+ the mask runs from D0 to A7 upward, and the
     * base register ends at the final address. No condition codes. */
    {.name = "movem.l D2-D3/A2-A6,-(A7)", .diagnostic = OPCODE,
     .words = {0x48e7, 0x303e}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7fe4}},
     .ram_after = {{0x7ffc, 4, 0x1e00}, {0x7ff8, 4, 0x1d00}, {0x7ff4, 4, 0x1c00}, {0x7ff0, 4, 0x1b00},
                   {0x7fec, 4, 0x1a00}, {0x7fe8, 4, 0x00000003}, {0x7fe4, 4, 0x99aabbcc}}},
    {.name = "movem.l A1/A7,-(A7) stores the initial A7", .diagnostic = OPCODE,
     .words = {0x48e7, 0x0041}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7ff8}}, .ram_after = {{0x7ffc, 4, 0x8000}, {0x7ff8, 4, 0x1900}}},
    {.name = "movem.l D0/A0,-(A0) stores the initial A0", .diagnostic = OPCODE,
     .words = {0x48e0, 0x8080}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs_after = {{A0, 0x17f8}}, .ram_after = {{0x17fc, 4, 0x1800}, {0x17f8, 4, 0x11223344}}},
    {.name = "movem.l all sixteen,-(A7)", .diagnostic = OPCODE,
     .words = {0x48e7, 0xffff}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs_after = {{A7, 0x7fc0}},
     .ram_after = {{0x7ffc, 4, 0x8000}, {0x7ff8, 4, 0x1e00}, {0x7ff4, 4, 0x1d00}, {0x7ff0, 4, 0x1c00},
                   {0x7fec, 4, 0x1b00}, {0x7fe8, 4, 0x1a00}, {0x7fe4, 4, 0x1900}, {0x7fe0, 4, 0x1800},
                   {0x7fdc, 4, 0x00008000}, {0x7fd8, 4, 0x80000000}, {0x7fd4, 4, 0x0000fffe},
                   {0x7fd0, 4, 0xddeeff00}, {0x7fcc, 4, 0x00000003}, {0x7fc8, 4, 0x99aabbcc},
                   {0x7fc4, 4, 0x55667788}, {0x7fc0, 4, 0x11223344}}},
    {.name = "movem.l empty mask,-(A7)", .diagnostic = OPCODE,
     .words = {0x48e7, 0x0000}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004},
    {.name = "movem.l (A7)+,D2-D3/A2-A6", .diagnostic = OPCODE,
     .words = {0x4cdf, 0x7c0c}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .ram = {{0x8000, 4, 0x80000001}, {0x8004, 4, 2}, {0x8008, 4, 3}, {0x800c, 4, 4}, {0x8010, 4, 5},
             {0x8014, 4, 6}, {0x8018, 4, 7}},
     .regs_after = {{D2, 0x80000001}, {D3, 2}, {A2, 3}, {A3, 4}, {A4, 5}, {A5, 6}, {A6, 7}, {A7, 0x801c}}},
    {.name = "movem.l (A7)+,D0/A7 keeps the final A7", .diagnostic = OPCODE,
     .words = {0x4cdf, 0x8001}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .ram = {{0x8000, 4, 0xaaaaaaaa}, {0x8004, 4, 0x1234}},
     .regs_after = {{D0, 0xaaaaaaaa}, {A7, 0x8008}}},
    {.name = "movem.l (A0)+,A0-A1", .diagnostic = OPCODE,
     .words = {0x4cd8, 0x0300}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .ram = {{0x1800, 4, 0x1111}, {0x1804, 4, 0x2222}}, .regs_after = {{A0, 0x1808}, {A1, 0x2222}}},
    /* JSR and RTS, PRM section 4: the return address is the following
     * instruction; (A7) is read before the push. No condition codes. */
    {.name = "jsr (A6)", .diagnostic = OPCODE,
     .words = {0x4e96}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1e00,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x1002}}},
    {.name = "jsr (A7)", .diagnostic = OPCODE,
     .words = {0x4e97}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x8000,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x1002}}},
    {.name = "jsr abs.l", .diagnostic = OPCODE,
     .words = {0x4eb9, 0x0000, 0x419e}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x419e,
     .regs_after = {{A7, 0x7ffc}}, .ram_after = {{0x7ffc, 4, 0x1006}}},
    {.name = "rts", .diagnostic = OPCODE,
     .words = {0x4e75}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x2000,
     .ram = {{0x8000, 4, 0x2000}}, .regs_after = {{A7, 0x8004}}},
    /* Bcc and BRA, PRM section 4 and table 3-19: the displacement is relative to
     * the opcode address plus two. */
    {.name = "bcc.s taken", .diagnostic = OPCODE,
     .words = {0x6408}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x100a},
    {.name = "bcs.s taken", .diagnostic = OPCODE,
     .words = {0x6506}, .sr = 0x2701, .sr_after = 0x2701, .pc_after = 0x1008},
    {.name = "bgt.s taken", .diagnostic = OPCODE,
     .words = {0x6e1c}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x101e},
    {.name = "bls.s taken", .diagnostic = OPCODE,
     .words = {0x6302}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1004},
    {.name = "bne.s backward", .diagnostic = SAME,
     .words = {0x66b4}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x0fb6},
    {.name = "bpl.s taken", .diagnostic = OPCODE,
     .words = {0x6a0c}, .sr = 0x2717, .sr_after = 0x2717, .pc_after = 0x100e},
    {.name = "bpl.s not taken", .diagnostic = OPCODE,
     .words = {0x6a0c}, .sr = 0x2708, .sr_after = 0x2708, .pc_after = 0x1002},
    {.name = "bra.s backward", .diagnostic = SAME,
     .words = {0x60fa}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x0ffc},
    {.name = "bra.w", .diagnostic = SAME,
     .words = {0x6000, 0x000a}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x100c},
    /* DBF, PRM section 4 "DBcc": the low word counts down and -1 falls through. */
    {.name = "dbf D0 branches", .diagnostic = OPCODE,
     .words = {0x51c8, 0xfffe}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1000,
     .regs_after = {{D0, 0x11223343}}},
    {.name = "dbf D1 expires", .diagnostic = OPCODE,
     .words = {0x51c9, 0xfffe}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1004,
     .regs = {{D1, 0xabcd0000}}, .regs_after = {{D1, 0xabcdffff}}},
    {.name = "nop", .diagnostic = SAME,
     .words = {0x4e71}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002},
    /* STOP and MOVE to SR, PRM section 6. The implemented bits are T, S, the
     * interrupt mask and CCR ($A71F); the others read as zero. */
    {.name = "stop #$2000", .diagnostic = SAME,
     .words = {0x4e72, 0x2000}, .sr = 0x271f, .sr_after = 0x2000, .pc_after = 0x1004},
    {.name = "stop #$7fff drops unused bits", .diagnostic = STATUS,
     .words = {0x4e72, 0x7fff}, .sr = 0x2700, .sr_after = 0x271f, .pc_after = 0x1004},
    {.name = "stop #$78e0 drops unused bits", .diagnostic = STATUS,
     .words = {0x4e72, 0x78e0}, .sr = 0x271f, .sr_after = 0x2000, .pc_after = 0x1004},
    {.name = "move #$2700,SR", .diagnostic = OPCODE,
     .words = {0x46fc, 0x2700}, .sr = 0x201f, .sr_after = 0x2700, .pc_after = 0x1004},
    {.name = "move #$7fff,SR drops unused bits", .diagnostic = OPCODE,
     .words = {0x46fc, 0x7fff}, .sr = 0x2700, .sr_after = 0x271f, .pc_after = 0x1004},
    {.name = "move #$78e0,SR drops unused bits", .diagnostic = OPCODE,
     .words = {0x46fc, 0x78e0}, .sr = 0x271f, .sr_after = 0x2000, .pc_after = 0x1004},
    /* ADD, ADDA, ADDI and ADDQ, PRM section 4: XNZVC with X equal to C; address
     * register destinations use all 32 bits and keep the condition codes. */
    {.name = "add.l D2,D0", .diagnostic = OPCODE,
     .words = {0xd082}, .sr = 0x271f, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D0, 0xaaccef10}}},
    {.name = "add.l D6,D6 carries and overflows", .diagnostic = OPCODE,
     .words = {0xdc86}, .sr = 0x2700, .sr_after = 0x2717, .pc_after = 0x1002,
     .regs_after = {{D6, 0}}},
    {.name = "add.l A7,D0", .diagnostic = OPCODE,
     .words = {0xd08f}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{D0, 0x1122b344}}},
    {.name = "add.l (A7),D1", .diagnostic = OPCODE,
     .words = {0xd297}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .ram = {{0x8000, 4, 0xffffffff}}, .regs_after = {{D1, 0x55667787}}},
    {.name = "add.l d16(A7),D3", .diagnostic = OPCODE,
     .words = {0xd6af, 0x0010}, .sr = 0x271f, .sr_after = 0x270a, .pc_after = 0x1004,
     .ram = {{0x8010, 4, 0x7fffffff}}, .regs_after = {{D3, 0x80000002}}},
    {.name = "adda.l D2,A7", .diagnostic = OPCODE,
     .words = {0xdfc2}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A7, 0x99ab3bcc}}},
    {.name = "adda.l A7,A0", .diagnostic = OPCODE,
     .words = {0xd1cf}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{A0, 0x9800}}},
    {.name = "add.w D1,D0", .diagnostic = OPCODE,
     .words = {0xd041}, .sr = 0x271f, .sr_after = 0x270a, .pc_after = 0x1002,
     .regs_after = {{D0, 0x1122aacc}}},
    {.name = "addi.w #$0101,D1", .diagnostic = OPCODE,
     .words = {0x0641, 0x0101}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1004,
     .regs_after = {{D1, 0x55667889}}},
    {.name = "addi.w #2,D5 keeps the upper word", .diagnostic = OPCODE,
     .words = {0x0645, 0x0002}, .sr = 0x2700, .sr_after = 0x2715, .pc_after = 0x1004,
     .regs = {{D5, 0xabcdfffe}}, .regs_after = {{D5, 0xabcd0000}}},
    {.name = "addi.l #$2500,D2", .diagnostic = OPCODE,
     .words = {0x0682, 0x0000, 0x2500}, .sr = 0x271f, .sr_after = 0x2708, .pc_after = 0x1006,
     .regs_after = {{D2, 0x99aae0cc}}},
    {.name = "addq.l #1,abs.l", .diagnostic = OPCODE,
     .words = {0x52b9, 0x0000, 0x1800}, .sr = 0x2700, .sr_after = 0x2715, .pc_after = 0x1006,
     .ram = {{0x1800, 4, 0xffffffff}}, .ram_after = {{0x1800, 4, 0}}},
    {.name = "addq.l #8,abs.l", .diagnostic = OPCODE,
     .words = {0x50b9, 0x0000, 0x1800}, .sr = 0x271f, .sr_after = 0x270a, .pc_after = 0x1006,
     .ram = {{0x1800, 4, 0x7ffffff8}}, .ram_after = {{0x1800, 4, 0x80000000}}},
    {.name = "addq.l #8,A7", .diagnostic = OPCODE,
     .words = {0x508f}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A7, 0x8008}}},
    /* SUB, SUBA and SUBQ, PRM section 4: X and C are the borrow. */
    {.name = "subq.l #8,A7", .diagnostic = OPCODE,
     .words = {0x518f}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A7, 0x7ff8}}},
    {.name = "subq.l #1,D0", .diagnostic = OPCODE,
     .words = {0x5380}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{D0, 0x11223343}}},
    {.name = "sub.l D0,D1", .diagnostic = OPCODE,
     .words = {0x9280}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{D1, 0x44444444}}},
    {.name = "sub.l D2,D0 borrows", .diagnostic = OPCODE,
     .words = {0x9082}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .regs_after = {{D0, 0x77777778}}},
    {.name = "sub.l A7,D3", .diagnostic = OPCODE,
     .words = {0x968f}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs_after = {{D3, 0xffff8003}}},
    {.name = "suba.l D0,A0", .diagnostic = OPCODE,
     .words = {0x91c0}, .sr = 0x271f, .sr_after = 0x271f, .pc_after = 0x1002,
     .regs_after = {{A0, 0xeedde4bc}}},
    {.name = "suba.l A7,A7", .diagnostic = OPCODE,
     .words = {0x9fcf}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{A7, 0}}},
    /* CMP, CMPA and CMPI, PRM section 4: NZVC only; X is kept. */
    {.name = "cmp.l A7,D0", .diagnostic = OPCODE,
     .words = {0xb08f}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002},
    {.name = "cmp.l A1,D3 borrows", .diagnostic = OPCODE,
     .words = {0xb689}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1002},
    {.name = "cmp.l d16(A7),D0", .diagnostic = OPCODE,
     .words = {0xb0af, 0x0008}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1004,
     .ram = {{0x8008, 4, 0x11223344}}},
    {.name = "cmpa.l A1,A0", .diagnostic = OPCODE,
     .words = {0xb1c9}, .sr = 0x2710, .sr_after = 0x2719, .pc_after = 0x1002},
    {.name = "cmpa.l A7,A7", .diagnostic = OPCODE,
     .words = {0xbfcf}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002},
    {.name = "cmpi.w #$3344,D0", .diagnostic = SAME,
     .words = {0x0c40, 0x3344}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1004},
    {.name = "cmpi.l #$11223345,D0", .diagnostic = SAME,
     .words = {0x0c80, 0x1122, 0x3345}, .sr = 0x2700, .sr_after = 0x2709, .pc_after = 0x1006},
    /* NEG, PRM section 4: C and X when the result is nonzero, V for the sign
     * value. */
    {.name = "neg.b D0", .diagnostic = OPCODE,
     .words = {0x4400}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs_after = {{D0, 0x112233bc}}},
    {.name = "neg.b D6 of zero", .diagnostic = OPCODE,
     .words = {0x4406}, .sr = 0x271f, .sr_after = 0x2704, .pc_after = 0x1002},
    {.name = "neg.l D0", .diagnostic = OPCODE,
     .words = {0x4480}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs_after = {{D0, 0xeeddccbc}}},
    {.name = "neg.l D6 of the sign value", .diagnostic = OPCODE,
     .words = {0x4486}, .sr = 0x2700, .sr_after = 0x271b, .pc_after = 0x1002},
    /* AND, ANDI, NOT and TST, PRM section 4: N and Z by size, V and C cleared,
     * X kept. */
    {.name = "and.l D4,D1", .diagnostic = OPCODE,
     .words = {0xc284}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D1, 0x55667700}}},
    {.name = "and.l D6,D0 to zero", .diagnostic = OPCODE,
     .words = {0xc086}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs_after = {{D0, 0}}},
    {.name = "and.l d16(A7),D2", .diagnostic = OPCODE,
     .words = {0xc4af, 0x0010}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1004,
     .ram = {{0x8010, 4, 0xffff0000}}, .regs_after = {{D2, 0x99aa0000}}},
    {.name = "andi.l #$ffff,D2", .diagnostic = OPCODE,
     .words = {0x0282, 0x0000, 0xffff}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1006,
     .regs_after = {{D2, 0x0000bbcc}}},
    {.name = "andi.w #$8000,D7", .diagnostic = OPCODE,
     .words = {0x0247, 0x8000}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1004},
    {.name = "not.b D2", .diagnostic = OPCODE,
     .words = {0x4602}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D2, 0x99aabb33}}},
    {.name = "not.b D4", .diagnostic = OPCODE,
     .words = {0x4604}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D4, 0xddeeffff}}},
    {.name = "tst.b D6", .diagnostic = OPCODE,
     .words = {0x4a06}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002},
    {.name = "tst.w D7", .diagnostic = OPCODE,
     .words = {0x4a47}, .sr = 0x2717, .sr_after = 0x2718, .pc_after = 0x1002},
    /* BTST #imm,Dn, PRM section 4: the bit number is modulo 32 and only Z
     * changes. */
    {.name = "btst #0,D3 set", .diagnostic = OPCODE,
     .words = {0x0803, 0x0000}, .sr = 0x271f, .sr_after = 0x271b, .pc_after = 0x1004},
    {.name = "btst #2,D3 clear", .diagnostic = OPCODE,
     .words = {0x0803, 0x0002}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1004},
    {.name = "btst #33,D3 is bit 1", .diagnostic = OPCODE,
     .words = {0x0803, 0x0021}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1004},
    {.name = "btst #31,D6", .diagnostic = OPCODE,
     .words = {0x0806, 0x001f}, .sr = 0x2704, .sr_after = 0x2700, .pc_after = 0x1004},
    /* ASR, LSR and LSL by immediate, PRM section 4: count field 0 means 8, C
     * and X take the last bit out, V is cleared. */
    {.name = "asr.l #8,D6", .diagnostic = OPCODE,
     .words = {0xe086}, .sr = 0x271f, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D6, 0xff800000}}},
    {.name = "asr.l #1,D3", .diagnostic = OPCODE,
     .words = {0xe283}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .regs_after = {{D3, 1}}},
    {.name = "lsr.l #8,D6", .diagnostic = OPCODE,
     .words = {0xe08e}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{D6, 0x00800000}}},
    {.name = "lsr.l #1,D3", .diagnostic = OPCODE,
     .words = {0xe28b}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .regs_after = {{D3, 1}}},
    {.name = "lsl.l #8,D0", .diagnostic = OPCODE,
     .words = {0xe188}, .sr = 0x2700, .sr_after = 0x2711, .pc_after = 0x1002,
     .regs_after = {{D0, 0x22334400}}},
    {.name = "lsl.l #1,D6", .diagnostic = OPCODE,
     .words = {0xe38e}, .sr = 0x2708, .sr_after = 0x2715, .pc_after = 0x1002,
     .regs_after = {{D6, 0}}},
    {.name = "lsl.l #5,D3", .diagnostic = OPCODE,
     .words = {0xeb8b}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{D3, 0x60}}},
    /* MULU.W and DIVU.W, PRM section 4. MULU: 32-bit product, N and Z from it,
     * V and C cleared. DIVU: remainder over quotient, N and Z from the quotient;
     * on overflow Dn is unchanged. N is set and Z cleared on overflow, which the
     * manual leaves undefined and the pinned corpus records. X is kept. */
    {.name = "mulu.w D4,D0", .diagnostic = OPCODE,
     .words = {0xc0c4}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D0, 0x3310bc00}}},
    {.name = "mulu.w $ffff by $ffff", .diagnostic = OPCODE,
     .words = {0xc0c1}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs = {{D0, 0xffff}, {D1, 0xffff}}, .regs_after = {{D0, 0xfffe0001}}},
    {.name = "mulu.w D6,D0 to zero", .diagnostic = OPCODE,
     .words = {0xc0c6}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs_after = {{D0, 0}}},
    {.name = "mulu.w d16(A7),D2", .diagnostic = OPCODE,
     .words = {0xc4ef, 0x000a}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .ram = {{0x800a, 2, 0x0002}}, .regs_after = {{D2, 0x00017798}}},
    {.name = "divu.w D3,D0", .diagnostic = OPCODE,
     .words = {0x80c3}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 100000}}, .regs_after = {{D0, 0x00018235}}},
    {.name = "divu.w quotient $ffff", .diagnostic = OPCODE,
     .words = {0x80c3}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs = {{D0, 0x1ffff}, {D3, 0xabcd0002}}, .regs_after = {{D0, 0x0001ffff}}},
    {.name = "divu.w quotient $10000 overflows", .diagnostic = OPCODE,
     .words = {0x80c3}, .sr = 0x2715, .sr_after = 0x271a, .pc_after = 0x1002,
     .regs = {{D0, 0x20000}, {D3, 2}}},
    {.name = "divu.w quotient zero", .diagnostic = OPCODE,
     .words = {0x80c3}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D0, 2}}, .regs_after = {{D0, 0x00020000}}},
    /* The older MOVE forms, PRM section 4 "MOVE": N and Z follow the moved data,
     * V and C are cleared and X is kept. A byte or word write to a data register
     * leaves the rest of the register alone. */
    {.name = "move.b D0,D2", .diagnostic = OPCODE,
     .words = {0x1400}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs_after = {{D2, 0x99aabb44}}},
    {.name = "move.b (A0),D1", .diagnostic = OPCODE,
     .words = {0x1210}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x1800, 1, 0x80}},
     .regs_after = {{D1, 0x55667780}}},
    {.name = "move.b (A1)+,D3", .diagnostic = OPCODE,
     .words = {0x1619}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .ram = {{0x1900, 1, 0x0}},
     .regs_after = {{D3, 0x0}, {A1, 0x1901}}},
    {.name = "move.b #$7f,D4", .diagnostic = OPCODE,
     .words = {0x183c, 0x007f}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1004,
     .regs_after = {{D4, 0xddeeff7f}}},
    {.name = "move.b D1,(A2)", .diagnostic = OPCODE,
     .words = {0x1481}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram_after = {{0x1a00, 1, 0x88}}},
    {.name = "move.b D5,(A3)+", .diagnostic = OPCODE,
     .words = {0x16c5}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{A3, 0x1b01}},
     .ram_after = {{0x1b00, 1, 0xfe}}},
    {.name = "move.w (A4),D5", .diagnostic = OPCODE,
     .words = {0x3a14}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram = {{0x1c00, 2, 0x1234}},
     .regs_after = {{D5, 0x1234}}},
    {.name = "move.w (A5)+,D6", .diagnostic = OPCODE,
     .words = {0x3c1d}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .ram = {{0x1d00, 2, 0x8001}},
     .regs_after = {{D6, 0x80008001}, {A5, 0x1d02}}},
    {.name = "move.w #0,D7", .diagnostic = OPCODE,
     .words = {0x3e3c, 0x0000}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1004,
     .regs_after = {{D7, 0x0}}},
    {.name = "move.w D0,(A6)", .diagnostic = OPCODE,
     .words = {0x3c80}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .ram_after = {{0x1e00, 2, 0x3344}}},
    {.name = "move.l D2,(A0)+", .diagnostic = OPCODE,
     .words = {0x20c2}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{A0, 0x1804}},
     .ram_after = {{0x1800, 4, 0x99aabbcc}}},
    /* SUBQ.W on a data register, PRM section 4 "SUBQ": only the low word changes
     * and all five flags follow the subtraction. */
    {.name = "subq.w #3,D0", .diagnostic = OPCODE,
     .words = {0x5740}, .sr = 0x271f, .sr_after = 0x2700, .pc_after = 0x1002,
     .regs_after = {{D0, 0x11223341}}},
    {.name = "subq.w #1,D7 to zero", .diagnostic = OPCODE,
     .words = {0x5347}, .sr = 0x2700, .sr_after = 0x2704, .pc_after = 0x1002,
     .regs = {{D7, 0x12340001}},
     .regs_after = {{D7, 0x12340000}}},
    {.name = "subq.w #1,D3 wraps and borrows", .diagnostic = OPCODE,
     .words = {0x5343}, .sr = 0x2700, .sr_after = 0x2719, .pc_after = 0x1002,
     .regs = {{D3, 0x10000}},
     .regs_after = {{D3, 0x1ffff}}},
    /* Bcc, PRM section 4 "Bcc": the target is the address of the displacement word
     * plus the sign-extended displacement. A word form (zero low byte) takes its
     * displacement from the next word and falls through past it. */
    {.name = "bhi.s taken", .diagnostic = OPCODE,
     .words = {0x6206}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1008},
    {.name = "bhi.s not taken", .diagnostic = OPCODE,
     .words = {0x6206}, .sr = 0x2701, .sr_after = 0x2701, .pc_after = 0x1002},
    {.name = "beq.s taken", .diagnostic = OPCODE,
     .words = {0x6706}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1008},
    {.name = "beq.s not taken", .diagnostic = OPCODE,
     .words = {0x6706}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002},
    {.name = "bge.s taken", .diagnostic = OPCODE,
     .words = {0x6c06}, .sr = 0x270a, .sr_after = 0x270a, .pc_after = 0x1008},
    {.name = "bge.s not taken", .diagnostic = OPCODE,
     .words = {0x6c06}, .sr = 0x2708, .sr_after = 0x2708, .pc_after = 0x1002},
    {.name = "blt.s taken", .diagnostic = OPCODE,
     .words = {0x6d06}, .sr = 0x2708, .sr_after = 0x2708, .pc_after = 0x1008},
    {.name = "blt.s not taken", .diagnostic = OPCODE,
     .words = {0x6d06}, .sr = 0x270a, .sr_after = 0x270a, .pc_after = 0x1002},
    {.name = "ble.s taken", .diagnostic = OPCODE,
     .words = {0x6f06}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1008},
    {.name = "ble.s not taken", .diagnostic = OPCODE,
     .words = {0x6f06}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1002},
    {.name = "bhi.w taken", .diagnostic = OPCODE,
     .words = {0x6200, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1012},
    {.name = "bhi.w not taken", .diagnostic = OPCODE,
     .words = {0x6200, 0x0010}, .sr = 0x2701, .sr_after = 0x2701, .pc_after = 0x1004},
    {.name = "bls.w taken", .diagnostic = OPCODE,
     .words = {0x6300, 0x0010}, .sr = 0x2701, .sr_after = 0x2701, .pc_after = 0x1012},
    {.name = "bls.w not taken", .diagnostic = OPCODE,
     .words = {0x6300, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004},
    {.name = "bcc.w taken", .diagnostic = OPCODE,
     .words = {0x6400, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1012},
    {.name = "bcc.w not taken", .diagnostic = OPCODE,
     .words = {0x6400, 0x0010}, .sr = 0x2701, .sr_after = 0x2701, .pc_after = 0x1004},
    {.name = "bcs.w taken", .diagnostic = OPCODE,
     .words = {0x6500, 0x0010}, .sr = 0x2701, .sr_after = 0x2701, .pc_after = 0x1012},
    {.name = "bcs.w not taken", .diagnostic = OPCODE,
     .words = {0x6500, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004},
    {.name = "bne.w taken", .diagnostic = SAME,
     .words = {0x6600, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1012},
    {.name = "bne.w not taken", .diagnostic = SAME,
     .words = {0x6600, 0x0010}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1004},
    {.name = "beq.w taken", .diagnostic = OPCODE,
     .words = {0x6700, 0x0010}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1012},
    {.name = "beq.w not taken", .diagnostic = OPCODE,
     .words = {0x6700, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004},
    {.name = "bge.w taken", .diagnostic = OPCODE,
     .words = {0x6c00, 0x0010}, .sr = 0x270a, .sr_after = 0x270a, .pc_after = 0x1012},
    {.name = "bge.w not taken", .diagnostic = OPCODE,
     .words = {0x6c00, 0x0010}, .sr = 0x2708, .sr_after = 0x2708, .pc_after = 0x1004},
    {.name = "blt.w taken", .diagnostic = OPCODE,
     .words = {0x6d00, 0x0010}, .sr = 0x2708, .sr_after = 0x2708, .pc_after = 0x1012},
    {.name = "blt.w not taken", .diagnostic = OPCODE,
     .words = {0x6d00, 0x0010}, .sr = 0x270a, .sr_after = 0x270a, .pc_after = 0x1004},
    {.name = "bgt.w taken", .diagnostic = OPCODE,
     .words = {0x6e00, 0x0010}, .sr = 0x270a, .sr_after = 0x270a, .pc_after = 0x1012},
    {.name = "bgt.w not taken", .diagnostic = OPCODE,
     .words = {0x6e00, 0x0010}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1004},
    {.name = "ble.w taken", .diagnostic = OPCODE,
     .words = {0x6f00, 0x0010}, .sr = 0x2704, .sr_after = 0x2704, .pc_after = 0x1012},
    {.name = "ble.w not taken", .diagnostic = OPCODE,
     .words = {0x6f00, 0x0010}, .sr = 0x2700, .sr_after = 0x2700, .pc_after = 0x1004},
};

/* Near misses of the listed pairs. Each must fault in every profile. */
static const uint16_t unlisted[] = {
    0x101f, 0x1ec0,                 /* byte moves of older forms keep A0-A6 */
    0x2ec0, 0x301f, 0x3e80, 0x3ed7,
    0x3008, 0x2038, 0x2090, 0x3048, 0x207c, 0x31c0, 0x21c0,
    0x41f8, 0x43f8, 0x41fb, 0x4ffb, /* LEA abs.W and d8(PC,Xn) */
    0x4250, 0x4280,                 /* CLR.W (An), CLR.L Dn */
    0x4890, 0x48a0, 0x48d0, 0x4ce8, /* MOVEM.W and unlisted MOVEM.L modes */
    0x4ea8, 0x4eb8, 0x4eba,         /* JSR d16(An), abs.W and d16(PC) */
    0x6a00, 0x6b02,                 /* BPL.W, BMI */
    0x46c0, 0x40c0,                 /* other status-register moves */
    0xd1a0, 0x91a0,                 /* ADD.L and SUB.L Dn,-(An) */
    0xd150, 0xd1a8, 0xc180,         /* neighbours of ADDX, EXG and RTR */
    0xd000, 0xd048, 0xd0b9, 0xd190, 0xd0c0, 0xd1d0, 0x9040, 0x9090, 0x90a8,
    0xb080, 0xb090, 0xb040, 0xb0c0, 0xb188,
    0x0600, 0x0650, 0x5290, 0x50b8, 0x52b8, 0x5279, 0x4440, 0x4490,
    0x81c8,                         /* DIVS A0 is not a data mode */
    0xc0d0, 0x80e8, 0x80fc,         /* MULU (An), DIVU d16(An) and #imm */
    0x8140, 0x8148, 0xc008,         /* PACK, UNPK, AND.B A0,D0 */
    0x0088, 0x0a48, 0x4608, 0x0a7c, 0x007c, /* ORI.L, EORI.W and NOT.B on A0; EORI, ORI to SR */
    0xb148,                         /* CMPM.W, the address-register neighbour of EOR */
    /* Memory shift forms the manual does not allow: register and address direct, PC-relative, immediate, and
     * bit 11 set (the bit-field opcodes of later processors). */
    0xe0c0, 0xe1c8, 0xe3fa, 0xe4fb, 0xe6fc, 0xe8d0, 0xeac0,
    0x4a10, 0x4a80,
    /* Modes the manual does not allow for the unary, bit, jump and multiply forms. */
    0x4ec8, 0x4ed8, 0x4ee0, 0x4efc, 0xc1c8, 0x4808, 0x4048, 0x44c8, 0x083c, 0x0848, 0x087a,
    0x01fc, 0x017a, 0x50fa, 0x50fc, 0x50c8,
    0x4e40, 0x4afc,                 /* TRAP, ILLEGAL */
};

static const failure failures[] = {
    {.name = "movem push below address zero", .words = {0x48e7, 0xe000}, .regs = {{A7, 8}},
     .fault = JW_FAULT_ADDRESS, .address = 0xfffffffc},
    {.name = "movem pop past the end of RAM", .words = {0x4cd8, 0x0007}, .regs = {{A0, 0x1ffff8}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "movem push into a device", .words = {0x48e0, 0x8000}, .regs = {{A0, 0xf00404}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "movem pop from a device", .words = {0x4cd8, 0x0001}, .regs = {{A0, 0xf00400}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "movem pop past the end of RAM through A7", .words = {0x4cdf, 0x0007}, .regs = {{A7, 0x1ffff8}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "movem push with an odd stack", .words = {0x48e7, 0x8000}, .regs = {{A7, 0x8001}},
     .fault = JW_FAULT_ADDRESS, .address = 0x7ffd},
    {.name = "movem pop with an odd stack", .words = {0x4cdf, 0x0001}, .regs = {{A7, 0x8001}},
     .fault = JW_FAULT_ADDRESS, .address = 0x8001},
    {.name = "movem push with an odd base", .words = {0x48e0, 0x8000}, .regs = {{A0, 0x1801}},
     .fault = JW_FAULT_ADDRESS, .address = 0x17fd},
    {.name = "clr.l into a device", .words = {0x42a0}, .regs = {{A0, 0xf00404}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "clr.l below address zero", .words = {0x42a0}, .regs = {{A0, 2}},
     .fault = JW_FAULT_ADDRESS, .address = 0xfffffffe},
    {.name = "pea with no stack room", .words = {0x4878, 0x0080}, .regs = {{A7, 2}},
     .fault = JW_FAULT_ADDRESS, .address = 0xfffffffe},
    {.name = "move.l D0,-(A7) whose successor is outside RAM", .words = {0x2f00}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "movea.l (A7),A1 from an unmapped device faults atomically", .words = {0x2257},
     .regs = {{A7, 0xf00000}, {A1, 0x12345678}},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00000},
    {.name = "clr.l whose successor is outside RAM", .words = {0x42a7}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "jsr to an odd target", .words = {0x4e90}, .regs = {{A0, 0x1001}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1001},
    {.name = "jsr outside RAM", .words = {0x4eb9, 0x0020, 0x0000},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "jsr with no stack room", .words = {0x4e90}, .regs = {{A7, 2}},
     .fault = JW_FAULT_ADDRESS, .address = 0xfffffffe},
    {.name = "rts to an odd target", .words = {0x4e75}, .ram = {{0x8000, 4, 0x1001}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1001},
    {.name = "rts past the end of RAM", .words = {0x4e75}, .regs = {{A7, 0x1ffffe}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1ffffe},
    {.name = "add.l past the end of RAM", .words = {0xd090}, .regs = {{A0, 0x1ffffe}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1ffffe},
    {.name = "add.l from an odd address", .words = {0xd090}, .regs = {{A0, 0x1801}},
     .fault = JW_FAULT_ADDRESS, .address = 0x1801},
    {.name = "addq.l into a device", .words = {0x52b9, 0x00f0, 0x0400},
     .fault = JW_FAULT_ADDRESS, .address = 0xf00400},
    {.name = "addq.l past the end of RAM", .words = {0x52b9, 0x001f, 0xfffe},
     .fault = JW_FAULT_ADDRESS, .address = 0x1ffffe},
    {.name = "divu by zero", .words = {0x80c6}, .fault = JW_FAULT_DIVIDE_BY_ZERO, .address = 0x1000},
    {.name = "divu by a zero low word", .words = {0x80c1}, .regs = {{D1, 0x12340000}, {D0, 0}},
     .fault = JW_FAULT_DIVIDE_BY_ZERO, .address = 0x1000},
    {.name = "addq.l to an odd address", .words = {0x52b9, 0x0000, 0x1801},
     .fault = JW_FAULT_ADDRESS, .address = 0x1801},
    {.name = "divu by $00010000", .words = {0x80c1}, .regs = {{D1, 0x00010000}},
     .fault = JW_FAULT_DIVIDE_BY_ZERO, .address = 0x1000},
    {.name = "and.l past the end of RAM", .words = {0xc0a8, 0x0000}, .regs = {{A0, 0x200000}},
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "mulu.w from an odd address", .words = {0xc0e8, 0x0001},
     .fault = JW_FAULT_ADDRESS, .address = 0x1801},
    {.name = "stop with trace set", .words = {0x4e72, 0xf8e0}, .fault = JW_FAULT_STATUS, .address = 0x1002},
    {.name = "stop with supervisor clear", .words = {0x4e72, 0x58e0}, .fault = JW_FAULT_STATUS, .address = 0x1002},
    {.name = "move to SR with trace set", .words = {0x46fc, 0xf8e0}, .fault = JW_FAULT_STATUS, .address = 0x1002},
    {.name = "move to SR with supervisor clear", .words = {0x46fc, 0x58e0},
     .fault = JW_FAULT_STATUS, .address = 0x1002},
    {.name = "stop with only trace added", .words = {0x4e72, 0xa700}, .fault = JW_FAULT_STATUS, .address = 0x1002},
    {.name = "stop with $0000", .words = {0x4e72, 0x0000}, .fault = JW_FAULT_STATUS, .address = 0x1002},
    {.name = "move to SR with only trace added", .words = {0x46fc, 0xa700},
     .fault = JW_FAULT_STATUS, .address = 0x1002},
    {.name = "move to SR with $0000", .words = {0x46fc, 0x0000}, .fault = JW_FAULT_STATUS, .address = 0x1002},
};

/* MOVE to SR lowers the mask; a pending TOM interrupt then pushes the stored
 * value and RTE accepts it. */
static int interrupt_after_move_to_status(jw_machine *m, uint32_t profile)
{
    static const uint16_t words[] = {0x46fc, 0x78e0};
    static const uint8_t frame[] = {0x20, 0x00, 0x00, 0x00, 0x10, 0x04};
    jw_advance_result r;
    set_up(m, profile, words, 2, 0x2700);
    m->state.tom.enabled = m->state.tom.pending = 1;
    store(m, 0x100, 4, 0x2000);
    store(m, 0x2000, 2, 0x4e73);
    CHECK(jw_machine_advance(m, 1, &pressed, &r) == JW_OK && r.retired_instructions == 1);
    CHECK(m->state.sr == 0x2000 && !m->state.interrupt_entries);
    CHECK(jw_machine_advance(m, 1, &pressed, &r) == JW_OK && r.interrupt_entries == 1);
    CHECK(m->state.pc == 0x2000 && m->state.sp == 0x7ffa && !memcmp(m->ram+0x7ffa, frame, sizeof(frame)));
    m->state.tom.pending = 0;
    CHECK(jw_machine_advance(m, 1, &pressed, &r) == JW_OK && r.retired_instructions == 1);
    CHECK(m->state.sr == 0x2000 && m->state.pc == 0x1004 && m->state.sp == 0x8000);
    return 0;
}
/* A frame written by the guest with an unused bit is still refused. */
static int rte_refuses_unused_bit(jw_machine *m, jw_machine *before, uint32_t profile)
{
    static const uint16_t words[] = {0x4e73};
    set_up(m, profile, words, 1, 0x2700);
    store(m, 0x8000, 2, 0x2800);
    store(m, 0x8002, 4, 0x2000);
    CHECK(!failed_atomic(m, before, JW_FAULT_STATUS));
    return 0;
}

/* --expect-wrong, --drop-pair and --drop-extra are negative controls; each must exit 1. */
int main(int argc, char **argv)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *m = NULL, *other = malloc(sizeof(*other));
    uint32_t profile;
    size_t i, j;
    int covered[PAIRS] = {0};
    int expect_wrong = argc == 2 && !strcmp(argv[1], "--expect-wrong");
    int drop_pair = argc == 2 && !strcmp(argv[1], "--drop-pair");
    int drop_extra = argc == 2 && !strcmp(argv[1], "--drop-extra");
    int extra_covered[BASELINE_EXTRAS] = {0};
    CHECK(argc == 1 || expect_wrong || drop_pair || drop_extra);
    CHECK(PAIRS == 85);
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    /* Appended to jw_fault, so the earlier values keep their numbers. */
    CHECK(JW_FAULT_DEVICE == 4 && JW_FAULT_DIVIDE_BY_ZERO == 5);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i) {
        row checked = rows[i];
        if (drop_pair && pair_matches(&pairs[0], checked.words[0])) continue;
        if (drop_extra && breadth_matches(&baseline_extras[0], checked.words[0])) continue;
        if (expect_wrong && !i) ++checked.regs_after[0].value;
        for (profile = 1; profile <= 3; ++profile)
            if (run_row(m, other, &checked, profile)) {
                if (expect_wrong && !i) fprintf(stderr, "wrong_expectation\n");
                fprintf(stderr, "row \"%s\" profile %lu: fault=%lu at %08lx pc=%08lx sr=%04lx\n", checked.name,
                        (unsigned long)profile, (unsigned long)m->state.fault,
                        (unsigned long)m->state.fault_address, (unsigned long)m->state.pc,
                        (unsigned long)m->state.sr);
                return 1;
            }
        for (j = 0; j < PAIRS; ++j) covered[j] |= pair_matches(&pairs[j], checked.words[0]);
        for (j = 0; j < BASELINE_EXTRAS; ++j) extra_covered[j] |= breadth_matches(&baseline_extras[j], checked.words[0]);
    }
    for (j = 0; j < PAIRS; ++j)
        if (!covered[j]) {
            fprintf(stderr, "pair_uncovered %s\n", pairs[j].name);
            return 1;
        }
    for (j = 0; j < BASELINE_EXTRAS; ++j)
        if (!extra_covered[j]) {
            fprintf(stderr, "extra_uncovered %s\n", baseline_extras[j].name);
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
    for (profile = 1; profile <= 3; ++profile) {
        CHECK(!rte_refuses_unused_bit(m, other, profile));
        if (profile == JW_PROFILE_DIAGNOSTIC_NTSC) continue;
        CHECK(!interrupt_after_move_to_status(m, profile));
        for (i = 0; i < sizeof(failures)/sizeof(failures[0]); ++i)
            if (run_failure(m, other, &failures[i], profile)) {
                fprintf(stderr, "failure \"%s\" profile %lu: fault=%lu at %08lx\n", failures[i].name,
                        (unsigned long)profile, (unsigned long)m->state.fault,
                        (unsigned long)m->state.fault_address);
                return 1;
            }
    }
    jw_machine_destroy(m);
    free(other);
    return 0;
}
