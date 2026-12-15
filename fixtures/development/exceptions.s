/* Original project-authored exception guest, no external assets and unrelated
 * to any game workload. Tracer: installs two TRAP vectors, drops to user mode,
 * takes a TRAP, computes from the stacked frame and returns with RTE. */
        .section .text.start,"ax",@progbits
        .globl _start,trap1_site,trap1_after,trap0_site,trap0_after
_start:
        move.l  #h_trap0,0x80.l         /* vector 32 */
        move.l  #h_trap1,0x84.l         /* vector 33 */
        lea     0x3000.l,%a5            /* log pointer */
        lea     0x7000.l,%a0
        move.l  %a0,%usp                /* user stack pointer */
        andi.w  #0xdfff,%sr             /* clear S: user mode, SR 0x0700 */
        move.l  #0x1234,%d0
trap1_site:
        trap    #1
trap1_after:
        nop
trap0_site:
        trap    #0
trap0_after:
        nop                             /* never reached: the handler stops */

/* TRAP #1: d0 += stacked PC + (stacked SR << 16), logged. */
h_trap1:
        move.l  2(%sp),%d1
        move.l  (%sp),%d2               /* SR in the upper half */
        clr.w   %d2
        add.l   %d1,%d0
        add.l   %d2,%d0
        move.l  %d0,(%a5)+
        rte

/* TRAP #0: logs the stacked SR, then stops. */
h_trap0:
        move.l  (%sp),%d0
        swap    %d0
        andi.l  #0xffff,%d0             /* the stacked SR alone */
        move.l  %d0,(%a5)+
        stop    #0x2700
