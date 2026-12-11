/* Original Jaggywar catch game. Every rule, asset, pixel and cue is guest-owned.
 * One committed instruction/IRQ/idle step is one software tick, not 68000 cycles.
 * State words at1200: updates,mode,paddle,x,y,score,misses,lane,A,event,JOY,BUT.
 * All coordinates are multiples of8; bounded address loops use only proven EA.
 */
.section .text.start,"ax",@progbits
.globl _start,boot,handler,wait_loop,code_begin,code_end
.globl object_begin,object_end,state_begin,state_end,bitmap_begin,bitmap_end
.globl sample_begin,sample_end,boot_enable,boot_disable,timer_start
.globl field_enable,field_disable,miss_audio_enable,catch_cue_enable,catch_disable,miss_disable,return_irq
.globl assets_begin,assets_end
.globl scratch_begin,scratch_end
_start: bra.w boot
.org 0x100
object_begin: .quad 0x00600002221e0000,0x000100014050b000,4
object_end:
.org 0x200
state_begin:
updates: .long 0
mode: .long 0
paddle: .long 72
ball_x: .long 80
ball_y: .long 24
score: .long 0
misses: .long 0
lane: .long 0
held: .long 0
event: .long 0
joy: .long 0
buttons: .long 0
state_end:
/* a0 points at top-left; d0 is palette index. Unrolled rows keep bounds clear. */
.macro rect width,height
.rept \height
 move.w #\width-1,%d1
1: move.b %d0,(%a0)+
 dbra %d1,1b
 lea 160-\width(%a0),%a0
.endr
.endm
/* Resolve x/y entirely in guest. x=8..136, y=24..80; loops bounded17/80.
 * d2 preserves pointer construction's y while d0 is temporary. */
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
.macro paddle_addr
 lea bitmap_begin+96*160.l,%a0
 move.l paddle.l,%d0
1: lea 8(%a0),%a0
 subq.l #8,%d0
 bne.w 1b
.endm
.macro copyglyph
.rept 5
.rept 3
 move.b (%a1)+,%d3
 move.b %d3,(%a0)+
.endr
 lea 157(%a0),%a0
.endr
.endm
/* d0 digit0..9, a0 destination. Ten independently authored glyph tables. */
.macro digit
 cmpi.l #0,%d0
 beq.w .Ld0\@
 cmpi.l #1,%d0
 beq.w .Ld1\@
 cmpi.l #2,%d0
 beq.w .Ld2\@
 cmpi.l #3,%d0
 beq.w .Ld3\@
 cmpi.l #4,%d0
 beq.w .Ld4\@
 cmpi.l #5,%d0
 beq.w .Ld5\@
 cmpi.l #6,%d0
 beq.w .Ld6\@
 cmpi.l #7,%d0
 beq.w .Ld7\@
 cmpi.l #8,%d0
 beq.w .Ld8\@
 lea digit9.l,%a1
 bra.w .Ldc\@
.Ld0\@: lea digit0.l,%a1
 bra.w .Ldc\@
.Ld1\@: lea digit1.l,%a1
 bra.w .Ldc\@
.Ld2\@: lea digit2.l,%a1
 bra.w .Ldc\@
.Ld3\@: lea digit3.l,%a1
 bra.w .Ldc\@
.Ld4\@: lea digit4.l,%a1
 bra.w .Ldc\@
.Ld5\@: lea digit5.l,%a1
 bra.w .Ldc\@
.Ld6\@: lea digit6.l,%a1
 bra.w .Ldc\@
.Ld7\@: lea digit7.l,%a1
 bra.w .Ldc\@
.Ld8\@: lea digit8.l,%a1
 bra.w .Ldc\@
.Ldc\@:
 copyglyph
.endm
.macro hud
 move.l score.l,%d0
 moveq #0,%d2
1: cmpi.l #10,%d0
 bcs.w 2f
 subq.l #8,%d0
 subq.l #2,%d0
 addq.l #1,%d2
 bra.w 1b
2:
 move.l %d0,ones.l
 move.l %d2,%d0
 lea bitmap_begin+4*160+92.l,%a0
 digit
 move.l ones.l,%d0
 lea bitmap_begin+4*160+96.l,%a0
 digit
 lea bitmap_begin+4*160+128.l,%a0
 lea redzero.l,%a1
 copyglyph
 move.l misses.l,%d0
 cmpi.l #0,%d0
 beq.w .Lm0\@
 cmpi.l #1,%d0
 beq.w .Lm1\@
 cmpi.l #2,%d0
 beq.w .Lm2\@
 lea redthree.l,%a1
 bra.w .Lmc\@
.Lm0\@: lea redzero.l,%a1
 bra.w .Lmc\@
.Lm1\@: lea redone.l,%a1
 bra.w .Lmc\@
.Lm2\@: lea redtwo.l,%a1
 bra.w .Lmc\@
.Lmc\@: lea bitmap_begin+4*160+132.l,%a0
 copyglyph
.endm
.org 0x240
scratch_begin:
ones: .long 0
scratch_end:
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
 lea bitmap_begin+4*160+88.l,%a0
 lea scoremark.l,%a1
 copyglyph
 lea bitmap_begin+4*160+124.l,%a0
 lea missmark.l,%a1
 copyglyph
 lea bitmap_begin+5*160+12.l,%a0
 lea amark.l,%a1
 copyglyph
 hud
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
 move.l #0,event.l
 /* Erase old dynamic rectangles before changing coordinates. */
 move.l mode.l,%d0
 cmpi.l #0,%d0
 beq.w rules
 paddle_addr
 moveq #0,%d0
 rect 16,4
 move.l mode.l,%d0
 cmpi.l #1,%d0
 bne.w rules
 xy ball_x,ball_y
 moveq #0,%d0
 rect 8,8
rules:
 move.l mode.l,%d0
 cmpi.l #1,%d0
 beq.w play
 andi.w #2,%d5
 bne.w draw
 move.l held.l,%d0
 cmpi.l #0,%d0
 bne.w draw
 /* Fresh start/restart clears the waiting and game-over art. */
 move.l #1,mode.l
 move.l #72,paddle.l
 move.l #80,ball_x.l
 move.l #24,ball_y.l
 move.l #0,score.l
 move.l #0,misses.l
 move.l #0,lane.l
 lea bitmap_begin+5*160+12.l,%a0
 moveq #0,%d0
 rect 3,5
 lea bitmap_begin+52*160+76.l,%a0
 rect 5,5
 hud
 bra.w draw
play:
 andi.w #0x0c00,%d4
 cmpi.w #0x0800,%d4
 beq.w left
 cmpi.w #0x0400,%d4
 beq.w right
 bra.w moved
left:
 move.l paddle.l,%d0
 cmpi.l #8,%d0
 beq.w moved
 subq.l #8,%d0
 move.l %d0,paddle.l
 bra.w moved
right:
 move.l paddle.l,%d0
 cmpi.l #136,%d0
 beq.w moved
 addq.l #8,%d0
 move.l %d0,paddle.l
moved:
 move.l ball_y.l,%d0
 addq.l #8,%d0
 move.l %d0,ball_y.l
 cmpi.l #88,%d0
 bne.w draw
 /* Lane-specific literal bounds implement strict half-open overlap without
  * adding an unsupported arithmetic/EA form to the machine. */
 move.l paddle.l,%d0
 move.l lane.l,%d2
.irp n,0,1,2,3,4,5,6
 cmpi.l #\n,%d2
 beq.w collision\n
.endr
 bra.w collision7

collision0:
 cmpi.l #64,%d0
 bls.w missed
 cmpi.l #88,%d0
 bcc.w missed
 bra.w caught

collision1:
 cmpi.l #8,%d0
 bls.w missed
 cmpi.l #32,%d0
 bcc.w missed
 bra.w caught

collision2:
 cmpi.l #112,%d0
 bls.w missed
 cmpi.l #136,%d0
 bcc.w missed
 bra.w caught

collision3:
 cmpi.l #88,%d0
 bls.w missed
 cmpi.l #112,%d0
 bcc.w missed
 bra.w caught

collision4:
 cmpi.l #112,%d0
 bls.w missed
 cmpi.l #136,%d0
 bcc.w missed
 bra.w caught

collision5:
 cmpi.l #24,%d0
 bls.w missed
 cmpi.l #48,%d0
 bcc.w missed
 bra.w caught

collision6:
 cmpi.l #104,%d0
 bls.w missed
 cmpi.l #128,%d0
 bcc.w missed
 bra.w caught

collision7:
 cmpi.l #40,%d0
 bls.w missed
 cmpi.l #64,%d0
 bcc.w missed
 bra.w caught

caught:
 move.l #1,event.l
 move.l score.l,%d0
 /* Defensive cap; the selected lane/motion/three-miss rules make99
  * unreachable through normal play. Do not add a host state-patching test. */
 cmpi.l #99,%d0
 beq.w spawn
 addq.l #1,%d0
 move.l %d0,score.l
 bra.w spawn
missed:
 move.l #2,event.l
 move.l misses.l,%d0
 addq.l #1,%d0
 move.l %d0,misses.l
 cmpi.l #3,%d0
 bne.w spawn
 move.l #2,mode.l
 move.l #0,ball_y.l
 lea bitmap_begin+52*160+76.l,%a0
 lea xmark.l,%a1
.rept 5
.rept 5
 move.b (%a1)+,%d3
 move.b %d3,(%a0)+
.endr
 lea 155(%a0),%a0
.endr
 bra.w redraw_hud
spawn:
 move.l lane.l,%d2
 addq.l #1,%d2
 cmpi.l #8,%d2
 bne.w setlane
 moveq #0,%d2
setlane:
 move.l %d2,lane.l
 move.l #24,ball_y.l
.irp n,0,1,2,3,4,5,6
 cmpi.l #\n,%d2
 beq.w spawn\n
.endr
 bra.w spawn7

spawn0:
 move.l #80,ball_x.l
 bra.w redraw_hud

spawn1:
 move.l #24,ball_x.l
 bra.w redraw_hud

spawn2:
 move.l #128,ball_x.l
 bra.w redraw_hud

spawn3:
 move.l #104,ball_x.l
 bra.w redraw_hud

spawn4:
 move.l #128,ball_x.l
 bra.w redraw_hud

spawn5:
 move.l #40,ball_x.l
 bra.w redraw_hud

spawn6:
 move.l #120,ball_x.l
 bra.w redraw_hud

spawn7:
 move.l #56,ball_x.l
 bra.w redraw_hud

redraw_hud:
 hud
draw:
 /* Store A edge history from its original public matrix value even in PLAY. */
 move.l buttons.l,%d5
 andi.w #2,%d5
 beq.w down
 move.l #0,held.l
 bra.w edge_done
down: move.l #1,held.l
edge_done:
 move.l mode.l,%d0
 cmpi.l #0,%d0
 beq.w publish
 paddle_addr
 moveq #3,%d0
 rect 16,4
 move.l mode.l,%d0
 cmpi.l #1,%d0
 bne.w publish
 xy ball_x,ball_y
 moveq #2,%d0
 rect 8,8
publish:
 move.l #0x00600002,object_begin.l
 move.l #0x221e0000,object_begin+4.l
field_enable:
 move.w #7,0xf00028.l
 move.w #61,%d6
1: dbra %d6,1b
field_disable:
 move.w #0,0xf00028.l
 move.l event.l,%d0
 cmpi.l #0,%d0
 beq.w return_no_audio
 cmpi.l #1,%d0
 beq.w catch_cue
miss_audio:
 lea miss_cue.l,%a2
 moveq #0,%d0
 moveq #0,%d2
 move.w (%a2)+,%d0
 move.l %d0,0xf1a148.l
 move.w (%a2)+,%d2
 move.l %d2,0xf1a14c.l
 move.l #31,0xf1a150.l
miss_audio_enable:
 move.l #5,0xf1a154.l
 move.w #2046,%d6
1: dbra %d6,1b
.rept 15
 move.w (%a2)+,%d0
 move.l %d0,0xf1a148.l
 move.w (%a2)+,%d2
 move.l %d2,0xf1a14c.l
 move.w #2042,%d6
1: dbra %d6,1b
.endr
miss_disable: move.l #0,0xf1a154.l
 bra.w return_no_audio
catch_cue:
 lea catch_cue_data.l,%a2
 moveq #0,%d0
 moveq #0,%d2
 move.w (%a2)+,%d0
 move.l %d0,0xf1a148.l
 move.w (%a2)+,%d2
 move.l %d2,0xf1a14c.l
 move.l #31,0xf1a150.l
catch_cue_enable:
 move.l #5,0xf1a154.l
 move.w #2046,%d6
1: dbra %d6,1b
.rept 31
 move.w (%a2)+,%d0
 move.l %d0,0xf1a148.l
 move.w (%a2)+,%d2
 move.l %d2,0xf1a14c.l
 move.w #2042,%d6
1: dbra %d6,1b
.endr
catch_disable: move.l #0,0xf1a154.l
 bra.w return_no_audio

return_no_audio:
 move.w #0,0xf000e2.l
return_irq: rte
code_end:
.balign 4
assets_begin:
digit0: .byte 2,2,2,2,0,2,2,0,2,2,0,2,2,2,2
digit1: .byte 0,2,0,2,2,0,0,2,0,0,2,0,2,2,2
digit2: .byte 2,2,2,0,0,2,2,2,2,2,0,0,2,2,2
digit3: .byte 2,2,2,0,0,2,2,2,2,0,0,2,2,2,2
digit4: .byte 2,0,2,2,0,2,2,2,2,0,0,2,0,0,2
digit5: .byte 2,2,2,2,0,0,2,2,2,0,0,2,2,2,2
digit6: .byte 2,2,2,2,0,0,2,2,2,2,0,2,2,2,2
digit7: .byte 2,2,2,0,0,2,0,2,0,0,2,0,0,2,0
digit8: .byte 2,2,2,2,0,2,2,2,2,2,0,2,2,2,2
digit9: .byte 2,2,2,2,0,2,2,2,2,0,0,2,2,2,2
redzero: .byte 4,4,4,4,0,4,4,0,4,4,0,4,4,4,4
redone: .byte 0,4,0,4,4,0,0,4,0,0,4,0,4,4,4
redtwo: .byte 4,4,4,0,0,4,4,4,4,4,0,0,4,4,4
redthree: .byte 4,4,4,0,0,4,4,4,4,0,0,4,4,4,4
scoremark: .byte 2,2,2,2,0,0,2,2,2,0,0,2,2,2,2
missmark: .byte 4,0,4,4,4,4,4,4,4,4,0,4,4,0,4
amark: .byte 0,1,0,1,0,1,1,1,1,1,0,1,1,0,1
xmark: .byte 4,0,0,0,4,0,4,0,4,0,0,0,4,0,0,0,4,0,4,0,4,0,0,0,4
.balign 2
catch_cue_data:
.rept 8
 .word 8192,-8192,0,0,-8192,8192,0,0
.endr
miss_cue:
.rept 8
 .word -4096,4096,4096,-4096
.endr
assets_end:
.org 0x5000
bitmap_begin: .space 19200
bitmap_end:
.if bitmap_end-bitmap_begin != 19200
.error "catch bitmap extent"
.endif
.if state_end-state_begin != 48
.error "catch state extent"
.endif
.if object_end-object_begin != 24
.error "catch object extent"
.endif
.org 0x9b00

