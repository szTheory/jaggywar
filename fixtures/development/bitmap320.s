/* Original project-authored 320x240 RGB16 software-profile bitmap, no external
 * assets. One instruction step is one selected software tick, not CPU cycles. */
        .section .text.start,"ax",@progbits
        .globl _start,boot,row,pix,field_enable,wait,field_disable
        .globl object_begin,object_end,code_end
_start:
        bra.w   boot
        .org 0x100                      /* 0x1100, 16-byte aligned */
object_begin:
        /* 320x240 RGB16: DATA 0x20000, LINK 0x1110, HEIGHT 240, then STOP. */
        .quad   0x02000002223c0000,0x000000050140c000,4
object_end:
        .org 0x200
boot:
        lea     0x20000.l,%a0
        moveq   #0,%d0
        move.w  #239,%d1
row:    move.w  #319,%d2
pix:    move.w  %d0,(%a0)+
        addq.w  #7,%d0
        dbra    %d2,pix
        dbra    %d1,row
        move.w  #0xf800,0x20000.l       /* (0,0)     red   */
        move.w  #0x003f,0x2027e.l       /* (319,0)   green */
        move.w  #0x07c0,0x45580.l       /* (0,239)   blue  */
        move.w  #0x8220,0x457fe.l       /* (319,239) mixed */
        move.l  #0x11000000,0xf00020.l
field_enable:
        move.w  #7,0xf00028.l
        move.w  #61,%d6
wait:   dbra    %d6,wait
field_disable:
        move.w  #0,0xf00028.l
        stop    #0x2700
code_end:
        .if object_end-object_begin != 24
        .error "bitmap320 object extent differs"
        .endif
