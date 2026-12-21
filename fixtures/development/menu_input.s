/* Original Jaggywar menu-input fixture. Every rule, pixel and cue is guest-owned.
 * The frame is a stable function of the currently held logical input, not of
 * elapsed runs: the handler samples the public controller matrix once, decodes
 * A/Left/Right into a checked state word, moves a cyan marker and publishes one
 * field. State words at 0x1200: updates,state,joy,buttons,marker_x,marker_y,prev_x.
 * The scratch word at 0x1240 keeps the previous state so the erase and draw are
 * independent of branch history. All coordinates are multiples of 8; the loop
 * bounds keep every EA form inside the frozen generic set.
 */
.section .text.start,"ax",@progbits
.globl _start,boot,handler,wait_loop,code_begin,code_end
.globl object_begin,object_end,state_begin,state_end,bitmap_begin,bitmap_end
.globl sample_begin,sample_end,boot_enable,boot_disable,timer_start
.globl field_enable,field_disable,return_irq
.globl scratch_begin,scratch_end
_start: bra.w boot
.org 0x100
object_begin: .quad 0x00600002221e0000,0x000100014050b000,4
object_end:
.org 0x200
state_begin:
updates: .long 0
state: .long 0
joy: .long 0
buttons: .long 0
marker_x: .long 8
marker_y: .long 24
prev_x: .long 8
.space 36
state_end:
scratch_begin:
prev_state: .long 0
scratch_end:
/* a0 points at top-left; d0 is palette index. Unrolled rows keep bounds clear. */
.macro rect width,height
.rept \height
 move.w #\width-1,%d1
1: move.b %d0,(%a0)+
 dbra %d1,1b
 lea 160-\width(%a0),%a0
.endr
.endm
/* Resolve x/y entirely in guest. x=8..136, y=24; the x loop is bounded15. */
.macro xy xstate,ystate
 lea bitmap_begin.l,%a0
 move.l \xstate\().l,%d0
1: lea 8(%a0),%a0
 subq.l #8,%d0
 bne.w 1b
 move.l \ystate\().l,%d2
 subq.l #1,%d2
1: lea 160(%a0),%a0
 dbra %d2,1b
.endm
.org 0x300
code_begin:
boot:
 lea bitmap_begin.l,%a0
 moveq #0,%d0
 move.w #19199,%d1
1: move.b %d0,(%a0)+
 dbra %d1,1b
 moveq #1,%d0
 lea bitmap_begin+16*160+4.l,%a0
 rect 152,1
 lea bitmap_begin+115*160+4.l,%a0
 rect 152,1
 lea bitmap_begin+17*160+4.l,%a0
 move.w #97,%d1
1: move.b %d0,(%a0)
 lea 151(%a0),%a0
 move.b %d0,(%a0)
 lea 9(%a0),%a0
 dbra %d1,1b
 move.w #0,0xf00400.l
 move.w #0xffff,0xf00402.l
 move.w #0xf83f,0xf00404.l
 move.w #0x07ff,0xf00406.l
 move.w #0xf800,0xf00408.l
 move.l #0x11000000,0xf00020.l
 move.l #handler,0x100.l
boot_enable:
 move.w #7,0xf00028.l
 move.w #61,%d6
1: dbra %d6,1b
boot_disable:
 move.w #0,0xf00028.l
 move.w #511,0xf00052.l
timer_start:
 move.w #255,0xf00050.l
 move.w #8,0xf000e0.l
wait_loop: stop #0x2000
 bra.w wait_loop
handler:
 move.w #0x808,0xf000e0.l
sample_begin:
 move.w #0x807e,0xf14000.l
 move.w 0xf14000.l,%d4
 move.w 0xf14002.l,%d5
sample_end:
 move.l %d4,joy.l
 move.l %d5,buttons.l
 move.l updates.l,%d0
 addq.l #1,%d0
 move.l %d0,updates.l
 /* A is JOYBUTS bit1 clear, Left JOYSTICK bit0x0400 clear, Right bit0x0800
  * clear. bit0=A, bit1=Left, bit2=Right; neutral is zero. */
 moveq #0,%d2
 move.l %d5,%d3
 andi.w #2,%d3
 bne.w .Lno_a
 addq.l #1,%d2
.Lno_a:
 move.l %d4,%d3
 andi.w #0x0400,%d3
 bne.w .Lno_left
 addq.l #2,%d2
.Lno_left:
 move.l %d4,%d3
 andi.w #0x0800,%d3
 bne.w .Lno_right
 addq.l #4,%d2
.Lno_right:
 move.l %d2,state.l
 /* Erase the marker at x=8+16*prev_state. */
 moveq #8,%d1
 move.l prev_state.l,%d3
 cmpi.l #0,%d3
 beq.w .Lprev_done
.Lprev_loop:
 addq.l #8,%d1
 addq.l #8,%d1
 subq.l #1,%d3
 bne.w .Lprev_loop
.Lprev_done:
 move.l %d1,prev_x.l
 xy prev_x,marker_y
 moveq #0,%d0
 rect 16,16
 /* Draw the marker at x=8+16*state. Palette index3 is the cyan marker. */
 moveq #8,%d1
 move.l state.l,%d3
 cmpi.l #0,%d3
 beq.w .Lcur_done
.Lcur_loop:
 addq.l #8,%d1
 addq.l #8,%d1
 subq.l #1,%d3
 bne.w .Lcur_loop
.Lcur_done:
 move.l %d1,marker_x.l
 xy marker_x,marker_y
 moveq #3,%d0
 rect 16,16
 move.l state.l,%d0
 move.l %d0,prev_state.l
publish:
 move.l #0x00600002,object_begin.l
 move.l #0x221e0000,object_begin+4.l
field_enable:
 move.w #7,0xf00028.l
 move.w #61,%d6
1: dbra %d6,1b
field_disable:
 move.w #0,0xf00028.l
 move.w #0,0xf000e2.l
return_irq: rte
code_end:
.org 0x5000
bitmap_begin: .space 19200
bitmap_end:
.if bitmap_end-bitmap_begin != 19200
.error "menu_input bitmap extent"
.endif
.if state_end-state_begin != 64
.error "menu_input state extent"
.endif
.if scratch_end-scratch_begin != 4
.error "menu_input scratch extent"
.endif
.if object_end-object_begin != 24
.error "menu_input object extent"
.endif
.org 0x9b00
