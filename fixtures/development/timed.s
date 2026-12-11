/* Original project-authored software-profile timing probe, no external assets.
 * One instruction/IRQ/idle step is one selected software tick, not CPU cycles. */
        .section .text.start,"ax",@progbits
        .globl _start,boot,handler,wait_loop,sample_begin,sample_end
        .globl boot_enable,boot_disable,field_enable,field_disable
        .globl timer_start,audio_enable,audio_disable,return_irq
        .globl state_begin,state_end,object_begin,object_end,bitmap_begin,bitmap_end
        .globl code_begin,code_end,cue_begin,cue_end
_start:
        bra.w   boot
        .org 0x100
object_begin:
        .quad   0x00600002221e0000,0x000100014050b000,4
object_end:
        .org 0x200
state_begin:
updates: .long 0
joystick_sample: .word 0
buttons_sample: .word 0
state_end:
        .org 0x300
code_begin:
boot:
        lea     bitmap_begin.l,%a0
        moveq   #0,%d0
        move.w  #19199,%d1
1:      move.b  %d0,(%a0)+
        dbra    %d1,1b
        lea     bitmap_begin.l,%a0
        moveq   #1,%d3
        moveq   #7,%d1
1:      move.b  %d3,(%a0)+
        dbra    %d1,1b
        move.w  #0,0xf00400.l
        move.w  #0xf83f,0xf00402.l
        move.w  #0x07ff,0xf00404.l
        move.l  #0x11000000,0xf00020.l
        move.l  #handler,0x100.l
boot_enable:
        move.w  #7,0xf00028.l
        move.w  #61,%d6
1:      dbra    %d6,1b
boot_disable:
        move.w  #0,0xf00028.l
        move.w  #511,0xf00052.l
timer_start:
        move.w  #255,0xf00050.l
        move.w  #8,0xf000e0.l
wait_loop:
        stop    #0x2000
        bra.s   wait_loop
handler:
        move.w  #0x808,0xf000e0.l
sample_begin:
        move.w  #0x807e,0xf14000.l
        move.w  0xf14000.l,%d4
        move.w  0xf14002.l,%d5
sample_end:
        lea     joystick_sample.l,%a1
        move.w  %d4,(%a1)+
        move.w  %d5,(%a1)+
        move.l  updates.l,%d0
        addq.l  #1,%d0
        move.l  %d0,updates.l
        moveq   #1,%d3
        andi.w  #2,%d5
        beq.s   pressed
        nop
        bra.s   render
pressed:
        moveq   #2,%d3
        nop
render:
        lea     bitmap_begin.l,%a0
        moveq   #7,%d1
1:      move.b  %d3,(%a0)+
        dbra    %d1,1b
        move.l  #0x00600002,object_begin.l
        move.l  #0x221e0000,object_begin+4.l
field_enable:
        move.w  #7,0xf00028.l
        move.w  #61,%d6
1:      dbra    %d6,1b
field_disable:
        move.w  #0,0xf00028.l
        lea     cue_begin.l,%a2
        moveq   #0,%d0
        moveq   #0,%d2
        move.w  (%a2)+,%d0
        move.l  %d0,0xf1a148.l
        move.w  (%a2)+,%d2
        move.l  %d2,0xf1a14c.l
        move.l  #31,0xf1a150.l
audio_enable:
        move.l  #5,0xf1a154.l
        /* 1 setup +2047 DBRA ticks =2048 until the first full pair. */
        move.w  #2046,%d6
1:      dbra    %d6,1b
        .rept 31
        /* Four rearm ticks, then 1 setup +2043 DBRA ticks =2048.
         * L/R writes at pair+2/+4 precede the next right half edge+1024. */
        move.w  (%a2)+,%d0
        move.l  %d0,0xf1a148.l
        move.w  (%a2)+,%d2
        move.l  %d2,0xf1a14c.l
        move.w  #2042,%d6
1:      dbra    %d6,1b
        .endr
audio_disable:
        move.l  #0,0xf1a154.l
        move.w  #0,0xf000e2.l
return_irq:
        rte
code_end:
        .balign 4
cue_begin:
        .rept 16
        .word 0x4000,0xc000,0xc000,0x4000
        .endr
cue_end:
        /* .org refuses a backward move, asserting that code/table end before
         * the fixed bitmap region, even across assembler relaxation fragments. */
        .org 0x5000
bitmap_begin:
        .space 19200
bitmap_end:
        .if bitmap_end-bitmap_begin != 19200
        .error "timed bitmap extent differs"
        .endif
        .if object_end-object_begin != 24
        .error "timed object extent differs"
        .endif
        .if state_end-state_begin != 8
        .error "timed state extent differs"
        .endif
        .org 0x9b00
