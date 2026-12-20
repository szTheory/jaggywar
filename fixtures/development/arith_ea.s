/* Original project-authored ADD/SUB memory-destination guest. It exercises the
 * six families ADD.B/W/L and SUB.B/W/L with a data-register source (D0) and
 * A0 as the destination base, over the seven memory-alterable effective
 * addresses, for 42 cases. Each case logs four 32-bit words: the case index,
 * the captured status register, the value read back from the destination and
 * A0 after the instruction. A5 is the log pointer at 0x3000; A1 holds the
 * destination address for the setup and the read-back. D1 is the zero index
 * register for the brief extension word. D2 captures SR and D3 the value.
 *
 * A MOVE.B or MOVE.W into a data register merges into the low bits, so D3 is
 * cleared before every read-back; a full 32-bit MOVE.L log slot then carries
 * the complete value, including all 32 bits of a long result. The guest never
 * faults and ends with STOP #0x2700. The checker requires exactly 42 entries
 * from a stopped machine, so a short, partial or faulted log fails.
 *
 * Expected values follow the M68000PRM ADD/SUB rules: ADD.B 0x7f+1=0x80,
 * ADD.W 0x7fff+1=0x8000, ADD.L 0x7fffffff+1=0x80000000, each N and V with
 * X=C=0 (SR 0x270a); SUB.B 1-2=0xff, SUB.W 1-2=0xffff, SUB.L 1-2=0xffffffff,
 * each N, C and X with V=0 (SR 0x2719). */
        .section .text.start,"ax",@progbits
        .globl _start

        /* Common setup. The status register is loaded last because the setup
         * instructions change the condition codes. */
        .macro  SETUP idx, size, dest, pattern, src
        lea     0x1900.l,%a0
        moveq   #0,%d1
        moveq   #0,%d2
        lea     \dest,%a1
        move.\size #\pattern,(%a1)
        moveq   #\src,%d0
        move.w  #0x2700,%sr
        .endm

        /* Capture SR immediately, then the read-back and the four log slots. */
        .macro  TAIL idx, size
        move.w  %sr,%d2
        moveq   #0,%d3
        move.\size (%a1),%d3
        move.l  #\idx,(%a5)+
        move.l  %d2,(%a5)+
        move.l  %d3,(%a5)+
        move.l  %a0,(%a5)+
        .endm

        /* A case with no extension word or a 16-bit extension word. */
        .macro  CASE idx, size, opcode, ext, dest, pattern, src
        SETUP   \idx,\size,\dest,\pattern,\src
        .word   \opcode
        .if \ext
        .word   \ext
        .endif
        TAIL    \idx,\size
        .endm

        /* The absolute-long case consumes a 32-bit address extension. */
        .macro  CASEL idx, size, opcode, dest, pattern, src
        SETUP   \idx,\size,\dest,\pattern,\src
        .word   \opcode
        .long   0x00001a00
        TAIL    \idx,\size
        .endm

_start:
        lea     0x3000.l,%a5

        /* ADD.B D0,<ea>: destination 0x7f, source 1. */
        CASE    0,b,0xd110,0,0x1900.l,0x7f,1       /* (A0) */
        CASE    1,b,0xd118,0,0x1900.l,0x7f,1       /* (A0)+ */
        CASE    2,b,0xd120,0,0x18ff.l,0x7f,1       /* -(A0) */
        CASE    3,b,0xd128,0x0004,0x1904.l,0x7f,1  /* 4(A0) */
        CASE    4,b,0xd130,0x1000,0x1900.l,0x7f,1  /* 0(A0,D1.W) */
        CASE    5,b,0xd138,0x1a00,0x1a00.l,0x7f,1  /* abs.W */
        CASEL   6,b,0xd139,0x1a00.l,0x7f,1         /* abs.L */

        /* ADD.W D0,<ea>: destination 0x7fff, source 1. */
        CASE    7,w,0xd150,0,0x1900.l,0x7fff,1
        CASE    8,w,0xd158,0,0x1900.l,0x7fff,1
        CASE    9,w,0xd160,0,0x18fe.l,0x7fff,1
        CASE   10,w,0xd168,0x0004,0x1904.l,0x7fff,1
        CASE   11,w,0xd170,0x1000,0x1900.l,0x7fff,1
        CASE   12,w,0xd178,0x1a00,0x1a00.l,0x7fff,1
        CASEL  13,w,0xd179,0x1a00.l,0x7fff,1

        /* ADD.L D0,<ea>: destination 0x7fffffff, source 1. */
        CASE   14,l,0xd190,0,0x1900.l,0x7fffffff,1
        CASE   15,l,0xd198,0,0x1900.l,0x7fffffff,1
        CASE   16,l,0xd1a0,0,0x18fc.l,0x7fffffff,1
        CASE   17,l,0xd1a8,0x0004,0x1904.l,0x7fffffff,1
        CASE   18,l,0xd1b0,0x1000,0x1900.l,0x7fffffff,1
        CASE   19,l,0xd1b8,0x1a00,0x1a00.l,0x7fffffff,1
        CASEL  20,l,0xd1b9,0x1a00.l,0x7fffffff,1

        /* SUB.B D0,<ea>: destination 1, source 2. */
        CASE   21,b,0x9110,0,0x1900.l,0x01,2
        CASE   22,b,0x9118,0,0x1900.l,0x01,2
        CASE   23,b,0x9120,0,0x18ff.l,0x01,2
        CASE   24,b,0x9128,0x0004,0x1904.l,0x01,2
        CASE   25,b,0x9130,0x1000,0x1900.l,0x01,2
        CASE   26,b,0x9138,0x1a00,0x1a00.l,0x01,2
        CASEL  27,b,0x9139,0x1a00.l,0x01,2

        /* SUB.W D0,<ea>: destination 1, source 2. */
        CASE   28,w,0x9150,0,0x1900.l,0x0001,2
        CASE   29,w,0x9158,0,0x1900.l,0x0001,2
        CASE   30,w,0x9160,0,0x18fe.l,0x0001,2
        CASE   31,w,0x9168,0x0004,0x1904.l,0x0001,2
        CASE   32,w,0x9170,0x1000,0x1900.l,0x0001,2
        CASE   33,w,0x9178,0x1a00,0x1a00.l,0x0001,2
        CASEL  34,w,0x9179,0x1a00.l,0x0001,2

        /* SUB.L D0,<ea>: destination 1, source 2. */
        CASE   35,l,0x9190,0,0x1900.l,0x00000001,2
        CASE   36,l,0x9198,0,0x1900.l,0x00000001,2
        CASE   37,l,0x91a0,0,0x18fc.l,0x00000001,2
        CASE   38,l,0x91a8,0x0004,0x1904.l,0x00000001,2
        CASE   39,l,0x91b0,0x1000,0x1900.l,0x00000001,2
        CASE   40,l,0x91b8,0x1a00,0x1a00.l,0x00000001,2
        CASEL  41,l,0x91b9,0x1a00.l,0x00000001,2

        stop    #0x2700
