/* Original instruction-shape probe. No runtime, SDK, firmware or assets.
 * Fill/copy bounded buffers using only original MC68000 forms. */
        .section .text.start,"ax",@progbits
        .globl _start
_start:
        lea     0x1800.l,%a0
        lea     16(%a0),%a1
        move.l  #0x12345678,%d0
        move.w  #3,%d1
fill:
        move.b  %d0,(%a0)+
        dbra    %d1,fill
        lea     -4(%a0),%a0
        moveq   #3,%d1
copy:
        move.b  (%a0)+,%d2
        move.b  %d2,(%a1)+
        dbra    %d1,copy
        lea     0x1800.l,%a0
        move.b  #0x80,%d3
        move.b  %d3,%d4
        move.b  %d4,(%a0)
        move.b  (%a0),%d5
        move.w  %d0,(%a0)
        move.w  (%a0),%d2
        move.w  %d2,(%a0)+
        move.w  (%a0)+,%d3
        move.w  %d3,%d4
        move.l  %d0,(%a0)
        move.l  (%a0),%d2
        move.l  %d2,(%a0)+
        move.l  (%a0)+,%d3
        move.l  %d3,%d4
        addq.l  #1,%a0
        subq.l  #1,%a0
        subq.w  #1,%d1
        subq.l  #1,%d2
        andi.w  #0xff,%d3
        cmpi.w  #0,%d3
        beq.s   equal
        bra.s   failed
equal:
        bne.w   failed
        bcc.s   unsigned_ge
        bra.s   failed
unsigned_ge:
        bcs.w   failed
        bls.s   unsigned_le
        bra.s   failed
unsigned_le:
        bhi.w   failed
        /* Both extension widths are demonstrated for each added condition. */
        beq.w   more
failed:
        stop    #0x2700
more:
        bcc.w   next
        bcs.s   failed
next:
        bls.w   done
        bhi.s   failed
done:
        stop    #0x2700
