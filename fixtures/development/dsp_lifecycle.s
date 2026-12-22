/* Original Jaggywar DSP-lifecycle fixture. Every instruction and data word is
 * guest-owned. The 68000 loads a short DSP program into local RAM, starts the
 * DSP, rewrites D_END while it runs, observes DSPGO through a D_CTRL read, lets
 * the DSP stop itself with a store of 0 to D_CTRL, rewrites D_END and D_PC
 * while stopped, restarts, and copies the observed words to main RAM.
 * Result words at 0x3000: GO after start, stage while running, GO after the
 * mid-run D_END rewrite, status after the self-stop, run-1 counter/stage/done,
 * GO after the restart, run-2 counter/done. The 68000 never writes D_CTRL to
 * stop the DSP; only the DSP's own store of 0 stops it. The 68000 uses only the
 * forms already proven at profile 5: MOVE.L #imm,abs.L; MOVE.L abs.L,Dn;
 * MOVE.L Dn,abs.W; CMPI.L #imm,Dn; BNE.S; STOP.
 * The DSP program is data, not assembler output: two 16-bit instruction words
 * per long, the first word in the high half. MOVEI carries its low word first.
 * The loop is SUBQ #1,R4 / JR NZ / NOP delay; a count of 3000 keeps the DSP
 * running past the 68000's mid-run rewrite and stops it well inside the
 * checker's work cap.
 */
.section .text.start,"ax",@progbits
.globl _start,entry,code_end,dsp_program,dsp_program_end
_start:
    bra.w entry
entry:
    /* Load the DSP program longs into local RAM at 0xF1B000. */
    move.l #0x980ab200,0xf1b000
    move.l #0x00f1a541,0xf1b004
    move.l #0x0821bd41,0xf1b008
    move.l #0x980bb204,0xf1b00c
    move.l #0x00f18c22,0xf1b010
    move.l #0xbd62980c,0xf1b014
    move.l #0xb20800f1,0xf1b018
    move.l #0x8c03bd83,0xf1b01c
    move.l #0x98040bb8,0xf1b020
    move.l #0x00001824,0xf1b024
    move.l #0xd7c1e400,0xf1b028
    move.l #0x8c42bd62,0xf1b02c
    move.l #0x8c23bd83,0xf1b030
    move.l #0x980da114,0xf1b034
    move.l #0x00f18c0e,0xf1b038
    move.l #0xbdaee400,0xf1b03c
    move.l #0xe400e400,0xf1b040
    /* Clear the run counter, then configure and start the DSP. */
    move.l #0,0xf1b200
    move.l #0x00050005,0xf1a10c
    move.l #0,0xf1a100
    move.l #0xf1b000,0xf1a110
    move.l #1,0xf1a114
    /* Record DSPGO from a D_CTRL read (through D1, as the profile accepts). */
    move.l 0xf1a114,%d1
    move.l %d1,0x3000
    /* Wait until the DSP has written stage 1, so it is genuinely running. */
poll_stage:
    move.l 0xf1b204,%d0
    cmpi.l #1,%d0
    bne.s poll_stage
    /* Rewrite D_END while the DSP runs: BIG_INSTR stays set. */
    move.l #0x00040004,0xf1a10c
    /* Record the stage and DSPGO observed after the mid-run rewrite. */
    move.l 0xf1b204,%d1
    move.l %d1,0x3004
    move.l 0xf1a114,%d1
    move.l %d1,0x3008
    /* Wait for the DSP's own store of 0 to D_CTRL to stop it. */
poll_stop1:
    move.l 0xf1a114,%d0
    cmpi.l #0x2000,%d0
    bne.s poll_stop1
    move.l 0xf1a114,%d1
    move.l %d1,0x300c
    /* Record the run-1 counter, stage and done markers. */
    move.l 0xf1b200,%d1
    move.l %d1,0x3010
    move.l 0xf1b204,%d1
    move.l %d1,0x3014
    move.l 0xf1b208,%d1
    move.l %d1,0x3018
    /* Rewrite D_END and D_PC while stopped, then restart. */
    move.l #0x00050005,0xf1a10c
    move.l #0xf1b000,0xf1a110
    move.l #1,0xf1a114
    move.l 0xf1a114,%d1
    move.l %d1,0x301c
    /* Wait for the second self-stop, then record run-2 counter and done. */
poll_stop2:
    move.l 0xf1a114,%d0
    cmpi.l #0x2000,%d0
    bne.s poll_stop2
    move.l 0xf1b200,%d1
    move.l %d1,0x3020
    move.l 0xf1b208,%d1
    move.l %d1,0x3024
    stop #0x2700
code_end:
dsp_program:
    /* MOVEI R10,0xF1B200 / LOAD R1,(R10) / ADDQ #1,R1 / STORE R1,(R10) */
    .long 0x980ab200,0x00f1a541,0x0821bd41
    /* MOVEI R11,0xF1B204 / MOVEQ #1,R2 / STORE R2,(R11) */
    .long 0x980bb204,0x00f18c22,0xbd62980c
    /* MOVEI R12,0xF1B208 / MOVEQ #0,R3 / STORE R3,(R12) */
    .long 0xb20800f1,0x8c03bd83
    /* MOVEI R4,3000 / SUBQ #1,R4 / JR NZ,SUBQ / NOP delay */
    .long 0x98040bb8,0x00001824,0xd7c1e400
    /* MOVEQ #2,R2 / STORE R2,(R11) / MOVEQ #1,R3 / STORE R3,(R12) */
    .long 0x8c42bd62,0x8c23bd83
    /* MOVEI R13,0xF1A114 / MOVEQ #0,R14 / STORE R14,(R13) / NOP / NOP */
    .long 0x980da114,0x00f18c0e,0xbdaee400,0xe400e400
dsp_program_end:
