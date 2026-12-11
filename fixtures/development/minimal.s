        .section .text.start,"ax",@progbits
        .globl _start
        .type _start,@function
_start:
        moveq   #42,%d0
        stop    #0x2700
        .size _start,.-_start
