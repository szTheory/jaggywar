        .section .text.start,"ax",@progbits
        .globl  _start
        .globl  colorcard_object
        .globl  colorcard_object_end
        .globl  colorcard_state
        .globl  colorcard_state_end
        .globl  colorcard_saved_joybut
        .globl  colorcard_previous_joybut
        .globl  colorcard_sample_count
        .globl  colorcard_bitmap
        .globl  colorcard_bitmap_end

        .equ    TOM_OLP,       0x00f00020
        .equ    TOM_PIT0,      0x00f00050
        .equ    TOM_PIT1,      0x00f00052
        .equ    TOM_INTSTAT,   0x00f000e0
        .equ    TOM_PRIORITY,  0x00f000e2
        .equ    TOM_VMODE,     0x00f00028
        .equ    JOYSTICK,      0x00f14000
        .equ    JOYBUTS,       0x00f14002
        .equ    JERRY_LEFT,    0x00f1a148
        .equ    JERRY_DIV,     0x00f1a150
        .equ    JERRY_MODE,    0x00f1a154

/* This original diagnostic draws a four-color chart and a separate input
 * marker. Its data/state layout is unrelated to any game workload. */
_start:
        lea     0x00f00400.l,%a0
        moveq   #0,%d0
        move.w  %d0,(%a0)
        lea     2(%a0),%a0
        move.w  #0xf800,%d0
        move.w  %d0,(%a0)
        lea     2(%a0),%a0
        move.w  #0x003f,%d0
        move.w  %d0,(%a0)
        lea     2(%a0),%a0
        move.w  #0x07c0,%d0
        move.w  %d0,(%a0)
        lea     2(%a0),%a0
        move.w  #0xffff,%d0
        move.w  %d0,(%a0)

        lea     0x00006000.l,%a0
        moveq   #0,%d0
        move.w  #4799,%d1
.Lclear_bitmap:
        move.l  %d0,(%a0)+
        dbra    %d1,.Lclear_bitmap

        .macro  paint_rect base,color
        lea     \base,%a0
        move.l  #\color,%d0
        move.w  #31,%d3
.Lrect_row\@:
        move.w  #7,%d2
.Lrect_col\@:
        move.l  %d0,(%a0)+
        dbra    %d2,.Lrect_col\@
        lea     128(%a0),%a0
        dbra    %d3,.Lrect_row\@
        .endm

        paint_rect 0x00006f10.l,0x01010101
        paint_rect 0x00006f38.l,0x02020202
        paint_rect 0x00008810.l,0x03030303
        paint_rect 0x00008838.l,0x04040404

        lea     0x00007e68.l,%a0
        move.l  #0x02020202,%d5
        move.w  #15,%d6
.Lboot_marker_rows:
        move.l  %d5,(%a0)+
        move.l  %d5,(%a0)+
        move.l  %d5,(%a0)+
        move.l  %d5,(%a0)+
        lea     144(%a0),%a0
        dbra    %d6,.Lboot_marker_rows

        lea     0x00001700.l,%a1
        move.w  #0xffff,%d0
        move.w  %d0,(%a1)
        lea     2(%a1),%a1
        move.w  %d0,(%a1)
        lea     2(%a1),%a1
        moveq   #0,%d0
        move.w  %d0,(%a1)

        lea     TOM_OLP,%a0
        move.l  #0x16000000,%d0
        move.l  %d0,(%a0)

        lea     TOM_VMODE,%a0
        move.w  #7,%d0
        move.w  #62,%d1
        moveq   #0,%d2
        move.w  %d0,(%a0)
.Lboot_field_wait:
        dbra    %d1,.Lboot_field_wait
        move.w  %d2,(%a0)

        lea     0x00001600.l,%a1
        move.l  #0x00600002,%d0
        move.l  %d0,(%a1)
        lea     4(%a1),%a1
        move.l  #0xc21e0000,%d0
        move.l  %d0,(%a1)

        lea     0x100.l,%a0
        move.l  #colorcard_irq,%d0
        move.l  %d0,(%a0)

        lea     TOM_PIT1,%a0
        move.w  #511,%d0
        move.w  %d0,(%a0)
        lea     TOM_PIT0,%a0
        move.w  #255,%d0
        move.w  %d0,(%a0)
        lea     TOM_INTSTAT,%a0
        move.w  #8,%d0
        move.w  %d0,(%a0)
.Lwait_for_interrupt:
        stop    #0x2000
        bra.w   .Lwait_for_interrupt

/* The mask is installed after the preceding field. This handler performs one
 * row-0 sample, saves the literal active-low JOYBUTS word, updates only the
 * marker, publishes one field, and optionally emits one N31 stereo pair. */
colorcard_irq:
        lea     TOM_INTSTAT,%a0
        move.w  #0x0808,%d0
        move.w  %d0,(%a0)

        lea     JOYSTICK,%a0
        move.w  #0x81fe,%d0
        move.w  %d0,(%a0)
        lea     2(%a0),%a0
        move.w  (%a0),%d3

        lea     0x00001700.l,%a1
        move.w  %d3,(%a1)
        lea     2(%a1),%a2
        move.w  (%a2),%d1
        move.w  %d3,(%a2)
        lea     4(%a1),%a2
        move.w  (%a2),%d7
        addq.w  #1,%d7
        move.w  %d7,(%a2)

        move.w  %d3,%d0
        andi.w  #2,%d0
        bne.w   .Lreleased
        move.w  %d1,%d0
        andi.w  #2,%d0
        beq.w   .Lheld
        moveq   #1,%d4
        move.l  #0x03030303,%d5
        bra.w   .Ldraw_marker
.Lheld:
        moveq   #0,%d4
        move.l  #0x03030303,%d5
        bra.w   .Ldraw_marker
.Lreleased:
        moveq   #0,%d4
        moveq   #0,%d2
        moveq   #0,%d1
        moveq   #0,%d6
        move.l  #0x02020202,%d5
        bra.w   .Ldraw_marker
.Ldraw_marker:
        lea     0x00007e68.l,%a0
        move.w  #15,%d6
.Lmarker_rows:
        move.l  %d5,(%a0)+
        move.l  %d5,(%a0)+
        move.l  %d5,(%a0)+
        move.l  %d5,(%a0)+
        lea     144(%a0),%a0
        dbra    %d6,.Lmarker_rows

        lea     JERRY_LEFT,%a0
        move.l  #4096,%d0
        move.l  %d0,(%a0)
        lea     4(%a0),%a0
        move.l  #0x0000f000,%d0
        move.l  %d0,(%a0)
        lea     JERRY_DIV,%a0
        move.l  #31,%d0
        move.l  %d0,(%a0)
        lea     JERRY_MODE,%a3

        moveq   #0,%d2
        lea     TOM_VMODE,%a0
        move.w  #7,%d0
        move.w  #62,%d1
        move.w  %d0,(%a0)
.Lfield_wait:
        dbra    %d1,.Lfield_wait
        move.w  %d2,(%a0)

        lea     0x00001600.l,%a1
        move.l  #0x00600002,%d0
        move.l  %d0,(%a1)
        lea     4(%a1),%a1
        move.l  #0xc21e0000,%d0
        move.l  %d0,(%a1)

        cmpi.w  #1,%d4
        bne.w   .Lno_audio
        move.l  #5,%d0
        move.l  %d0,(%a3)
        move.w  #2046,%d1
.Laudio_pair_wait:
        dbra    %d1,.Laudio_pair_wait
        move.l  %d2,(%a3)
.Lno_audio:
        lea     TOM_PRIORITY,%a0
        moveq   #0,%d0
        move.w  %d0,(%a0)
        rte

        .globl  colorcard_code_end
colorcard_code_end:

        .org    0x600
colorcard_object:
.Lcolorcard_object_start:
        .long   0x00600002,0xc21e0000
        .long   0x00010001,0x4050b000
        .long   0x00000000,0x00000004
colorcard_object_end:
        .if    . - .Lcolorcard_object_start != 24
        .error "color-card object list extent differs from the descriptor contract"
        .endif

        .org    0x700
colorcard_state:
.Lcolorcard_state_start:
colorcard_saved_joybut:
        .word   0xffff
colorcard_previous_joybut:
        .word   0xffff
colorcard_sample_count:
        .word   0
colorcard_state_end:
        .if    . - .Lcolorcard_state_start != 6
        .error "color-card state has an unexpected extent"
        .endif

        .org    0x5000
colorcard_bitmap:
.Lcolorcard_bitmap_start:
        .space  19200,0
colorcard_bitmap_end:

        .if    . - .Lcolorcard_bitmap_start != 19200
        .error "color-card bitmap is not exactly 19200 bytes"
        .endif
