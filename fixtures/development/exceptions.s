/* Original project-authored exception guest, no external assets and unrelated
 * to any game workload. It installs its own vector table, takes TRAP, TRAPV,
 * CHK, divide by zero, line-A, line-F and illegal-instruction exceptions in
 * supervisor mode, drops to user mode, takes a TRAP and a privilege violation
 * there, reads the status register and the user stack pointer, and returns
 * from each handler with RTE. A5 is the log pointer and D7 a running checksum
 * of the stacked status words and program counters; D0, D1 and A0 are scratch
 * in every handler. A frame event logs vector, stacked SR and stacked PC. */
        .section .text.start,"ax",@progbits
        .globl _start,done

        .macro  FRAME vector
        moveq   #\vector,%d0
        move.l  %d0,(%a5)+              /* vector number */
        move.l  (%sp),%d0
        swap    %d0
        andi.l  #0xffff,%d0             /* stacked SR */
        move.l  %d0,(%a5)+
        add.l   %d0,%d7
        move.l  2(%sp),%d1              /* stacked PC */
        move.l  %d1,(%a5)+
        add.l   %d1,%d7
        .endm

        .macro  MARK tag
        moveq   #\tag,%d0
        move.l  %d0,(%a5)+
        .endm

_start:
        move.l  #h_illegal,0x10.l       /* vector 4 */
        move.l  #h_divide,0x14.l        /* vector 5 */
        move.l  #h_chk,0x18.l           /* vector 6 */
        move.l  #h_trapv,0x1c.l         /* vector 7 */
        move.l  #h_privilege,0x20.l     /* vector 8 */
        move.l  #h_linea,0x28.l         /* vector 10 */
        move.l  #h_linef,0x2c.l         /* vector 11 */
        move.l  #h_trap0,0x80.l         /* vector 32 */
        move.l  #h_trap1,0x84.l         /* vector 33 */
        lea     0x3000.l,%a5
        lea     0x7000.l,%a0
        move.l  %a0,%usp
        moveq   #0,%d7
        /* TRAP #1 from supervisor mode. */
        move.w  #0x2700,%sr
        trap    #1
        /* TRAPV with V set takes the exception; with V clear it does not. */
        move.w  #0x2702,%sr
        trapv
        move.w  #0x2700,%sr
        trapv
        MARK    0x41
        /* CHK.W above the bound, with a negative value, and within bounds. */
        moveq   #10,%d2
        moveq   #5,%d3
        move.w  #0x2715,%sr
        chk.w   %d3,%d2
        moveq   #-3,%d2
        move.w  #0x2715,%sr
        chk.w   %d3,%d2
        MARK    0x42
        moveq   #3,%d2
        moveq   #0,%d0
        move.w  #0x2715,%sr
        chk.w   %d3,%d2
        move.w  %sr,%d0
        move.l  %d0,(%a5)+
        /* Divide by zero, unsigned and signed. */
        moveq   #0,%d4
        moveq   #7,%d5
        move.w  #0x2715,%sr
        divu.w  %d4,%d5
        move.w  #0x2715,%sr
        divs.w  %d4,%d5
        /* Line-A, line-F and the plain illegal word. */
        move.w  #0x2700,%sr
        .word   0xa000
        .word   0xf000
        .word   0x4afc
        /* MOVE from SR and MOVE to SR. */
        MARK    0x43
        moveq   #0,%d0
        move.w  #0x2715,%sr
        move.w  %sr,%d0
        move.l  %d0,(%a5)+
        MARK    0x44
        move.l  #0x2709,%d6
        moveq   #0,%d0
        move.w  %d6,%sr
        move.w  %sr,%d0
        move.l  %d0,(%a5)+
        /* MOVE to and from USP in supervisor mode. */
        MARK    0x45
        lea     0x6f00.l,%a2
        move.l  %a2,%usp
        move.l  %usp,%a1
        move.l  %a1,(%a5)+
        lea     0x7000.l,%a2
        move.l  %a2,%usp
        /* User mode: SR 0x0700, user stack 0x7000. */
        MARK    0x46
        move.w  #0x2700,%sr
        andi.w  #0xdfff,%sr
        move.l  %sp,(%a5)+
        trap    #1
        lea     0x1234.l,%a0
        move.l  %a0,%usp                /* privilege violation in user mode */
        MARK    0x47
        moveq   #0,%d0
        move.w  #0x0b,%ccr
        move.w  %sr,%d0                 /* not privileged on the MC68000 */
        move.l  %d0,(%a5)+
        trap    #0
done:
        nop                             /* never reached: the handler stops */

h_trap1:
        FRAME   33
        move.l  %usp,%a0
        move.l  %a0,(%a5)+              /* user stack pointer */
        move.l  %sp,(%a5)+              /* supervisor stack pointer, the frame address */
        rte
h_trapv:
        FRAME   7
        rte
h_chk:
        FRAME   6
        rte
h_divide:
        FRAME   5
        rte
h_linea:
        FRAME   10
        bra.s   resume
h_linef:
        FRAME   11
        bra.s   resume
h_illegal:
        FRAME   4
        bra.s   resume
h_privilege:
        FRAME   8
resume:
        addq.l  #2,%d1                  /* step past the two-byte word */
        move.l  %d1,2(%sp)
        rte
h_trap0:
        FRAME   32
        move.l  %d7,(%a5)+              /* checksum of every stacked SR and PC */
        stop    #0x2700
