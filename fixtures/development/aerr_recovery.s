/* Original project-authored profile-5 address-error recovery guest. Every
 * address, opcode and oracle value in this file is authored here; nothing is
 * copied from a private replay, a local path, a digest or a machine run. The
 * linker script fixes the payload at 0x1000, so every listing address below is
 * stable and the checker's literals are worked from the assembled listing and
 * MC68000UM Fig. 6-7, never from the emulator's output.
 *
 * The guest installs vector 3 only at 0x0C in its own image and installs no
 * other vector. It seeds D2 and D3 with authored sentinels, stores the authored
 * long 0xDEADBEEF at 0x1800, sets the log pointer A5 to 0x3000 and A3 to 0x1800,
 * then makes `move.w #0x2700,%sr` the last instruction before the fault so the
 * stacked SR is an authored literal. The faulting form is the three-word
 * `MOVEM.L 1(A3),D2-D3`: the odd long read at 0x1801 takes a delivered vector-3
 * address error whose frame is 14 bytes, and because the decode consumes both
 * extension words the stacked PC is the first word + 6, the address of the
 * `after_access` label placed immediately after the three words.
 *
 * The handler logs the seven frame words in Fig. 6-7 memory order (status,
 * access high, access low, instruction register, stacked SR, stacked PC high,
 * stacked PC low), validates them against the guest's own literals, logs a
 * validation word, discards the extra eight bytes with `addq.l #8,%sp` and RTEs
 * at the stacked PC. The resume path begins with `lea 0x3024.l,%a5` so its words
 * always occupy log words 9 through 11; it logs a resume marker, a sentinel
 * check and a memory check, never touches SP, and ends at `stop #0x2700`.
 *
 * The log at 0x3000 is twelve 32-bit words, in order:
 *   0 handler marker 0x0000A001
 *   1 status word          2 access address high   3 access address low
 *   4 instruction register 5 stacked SR            6 stacked PC high
 *   7 stacked PC low       8 validation word       9 resume marker
 *  10 sentinel check      11 memory check
 * A completed run logs 1 in the validation word, 2 as the resume marker, 3 when
 * D2 and D3 are unchanged and 4 when the long at 0x1800 is unchanged. Recovery
 * is neither a completed nor a retried access: the sentinels and the target
 * long are intact and the resume path is entered at the stacked PC. */
        .section .text.start,"ax",@progbits
        .globl _start

_start:
        move.l  #h_aerr,0x0c.l          /* vector 3, the only vector installed */
        move.l  #0x11223344,%d2         /* authored sentinel */
        move.l  #0x55667788,%d3         /* authored sentinel */
        move.l  #0xdeadbeef,0x1800.l    /* authored target long */
        lea     0x3000.l,%a5            /* log pointer */
        lea     0x1800.l,%a3            /* access base */
        move.w  #0x2700,%sr             /* last instruction before the fault */
        /* Three-word MOVEM.L 1(A3),D2-D3: opcode, displacement, mask. The odd
         * long read at 0x1801 is delivered as a vector-3 frame at sp-14. */
        .word   0x4ceb
        .word   0x0001
        .word   0x000c
after_access:
        lea     0x3024.l,%a5            /* resume words always at log words 9-11 */
        move.l  #0x00000002,%d0
        move.l  %d0,(%a5)+              /* resume marker */
        moveq   #0,%d0
        cmpi.l  #0x11223344,%d2
        bne.s   sentinel_fail
        cmpi.l  #0x55667788,%d3
        bne.s   sentinel_fail
        moveq   #3,%d0
        bra.s   sentinel_log
sentinel_fail:
        moveq   #0,%d0
sentinel_log:
        move.l  %d0,(%a5)+              /* sentinel check */
        moveq   #0,%d0
        move.l  0x1800.l,%d1
        cmpi.l  #0xdeadbeef,%d1
        bne.s   memory_fail
        moveq   #4,%d0
        bra.s   memory_log
memory_fail:
        moveq   #0,%d0
memory_log:
        move.l  %d0,(%a5)+              /* memory check */
        stop    #0x2700

h_aerr:
        move.l  %sp,%a4                 /* frame base; SP is left untouched */
        move.l  #0x0000a001,%d0
        move.l  %d0,(%a5)+              /* handler marker */

        moveq   #0,%d0
        move.w  (%a4),%d0
        move.l  %d0,(%a5)+              /* status word */
        moveq   #0,%d0
        move.w  2(%a4),%d0
        move.l  %d0,(%a5)+              /* access address high */
        moveq   #0,%d0
        move.w  4(%a4),%d0
        move.l  %d0,(%a5)+              /* access address low */
        moveq   #0,%d0
        move.w  6(%a4),%d0
        move.l  %d0,(%a5)+              /* instruction register */
        moveq   #0,%d0
        move.w  8(%a4),%d0
        move.l  %d0,(%a5)+              /* stacked SR */
        moveq   #0,%d0
        move.w  10(%a4),%d0
        move.l  %d0,(%a5)+              /* stacked PC high */
        moveq   #0,%d0
        move.w  12(%a4),%d0
        move.l  %d0,(%a5)+              /* stacked PC low */

        /* Validate the frame against the guest's own literals. D1 accumulates
         * any mismatch; D0 carries the validation word. */
        moveq   #0,%d1
        move.w  (%a4),%d0
        cmpi.w  #0x0015,%d0
        beq.s   v_access
        moveq   #1,%d1
v_access:
        move.l  2(%a4),%d0
        cmpi.l  #0x00001801,%d0
        beq.s   v_ir
        moveq   #1,%d1
v_ir:
        move.w  6(%a4),%d0
        cmpi.w  #0x4ceb,%d0
        beq.s   v_sr
        moveq   #1,%d1
v_sr:
        move.w  8(%a4),%d0
        cmpi.w  #0x2700,%d0
        beq.s   v_pc
        moveq   #1,%d1
v_pc:
        move.l  10(%a4),%d0
        cmpi.l  #after_access,%d0
        beq.s   v_done
        moveq   #1,%d1
v_done:
        tst.l   %d1
        bne.s   v_fail
        move.l  #0x00000001,%d0
        move.l  %d0,(%a5)+              /* validation word */
        addq.l  #8,%sp                  /* discard the extra eight bytes */
        rte
v_fail:
        move.l  #0x00000000,%d0
        move.l  %d0,(%a5)+              /* validation word */
        stop    #0x2700
