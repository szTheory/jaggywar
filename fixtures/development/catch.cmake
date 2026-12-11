set(JW_GUEST_ID "catch")
set(JW_GUEST_SOURCE "fixtures/development/catch.s")
set(JW_GUEST_LAYOUT "fixtures/development/layout.ld")
set(JW_GUEST_HEX "fixtures/development/catch.hex")
set(JW_GUEST_RAW_BYTES "39680")
set(JW_GUEST_RAW_SHA256 "152f12ee0591d2d31c13645432f19c8cd4e65196a3d422a38ab5b5b2e0fce5ec")
set(JW_GUEST_ENVELOPE_BYTES "39712")
set(JW_GUEST_ENVELOPE_SHA256 "93a9afcffcff2c6550ae499acc12202c085cf0c541c6c463f13c5de31c5fff0b")
set(JW_GUEST_SOURCE_SHA256 "06817f665c866ab66038f293b155fb2f383dc1cf5866be49401eb0cf3321e189")
set(JW_GUEST_LAYOUT_SHA256 "31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582")
set(JW_GUEST_HEX_SHA256 "b03055ef2b9e92d3707bba1438e02f4c66b0759142ad8fa30b1446b371fb874e")
set(JW_GUEST_SOURCE_RIGHTS "Original project-authored assembly for local development and testing")
set(JW_GUEST_ASSET_RIGHTS "Original geometric art glyph masks and literal stereo cues - no imported assets")
set(JW_GUEST_IMAGE_RIGHTS "Original instructions data bitmap and JGD1 header - distribution license pending owner decision")
set(JW_GUEST_ORACLE "Independent C rules geometry glyph literals audio tables and source-counted software paths")

# Independent instruction arithmetic, not emulator observations. Enable counts
# as tick1 of64; field at enable+63, disable immediately field+1. Every branch,
# DBRA iteration and IRQ entry counts one software tick (not physical cycles).
set(JW_CATCH_BOOT_FIELD_TICK 39858)
set(JW_CATCH_BOOT_ENABLE_TICK 39795)
set(JW_CATCH_BOOT_DISABLE_TICK 39859)
set(JW_CATCH_TIMER_START_TICK 39861)
set(JW_CATCH_FIRST_IRQ_TICK 170934)
set(JW_CATCH_PIT_PERIOD 131072)
set(JW_CATCH_SAMPLE_JOYSTICK_OFFSET 3)
set(JW_CATCH_SAMPLE_BUTTONS_OFFSET 4)
# rect(w,h)=h*(2*w+2); copyglyph=35; xy=4+3*x/8+2*y;
# paddle_addr=2+3*p/8; digit(n)=37+2*min(n+1,9).
# HUD(s,m)=159+6*floor(s/10)+2*(min(floor(s/10)+1,9)+
# min(s%10+1,9)+min(m+1,3)). test_game.c sums every rule/branch path.
set(JW_CATCH_STANDARD_FIELD_OFFSETS
  766 909 941 973 1005 1037 1069 1101 1179 867 893 919 945 971
  997 1023 1167 909 941 973 1005 1037 1069 1101 1199 891 923 955
  987 1019 1051 1083 1205 909 941 973 1005 1037 1069 1101 1013 917)
set(JW_CATCH_VIDEO_ENABLE_FROM_FIELD -63)
set(JW_CATCH_VIDEO_DISABLE_FROM_FIELD 1)
set(JW_CATCH_AUDIO_ENABLE_FROM_FIELD 15)
set(JW_CATCH_AUDIO_PERIOD 2048)
set(JW_CATCH_CATCH_PAIRS 32)
set(JW_CATCH_MISS_PAIRS 16)
# Pair j (one-based) at field+15+2048*j; disable next instruction.
# No-audio RTE field+6. Cue RTE field+15+2048*pairs+4.
set(JW_CATCH_WORST_HANDLER_INSTRUCTIONS 66926)
set(JW_CATCH_RTE_MARGIN_TO_PENDING 64145)
# Worst-path enumeration covers every valid coordinate/lane/score0..99/miss,
# including defensive unreachable score branches; actual reachable maximum8
# is independently enumerated and its11-round witness is played via input.
set(JW_CATCH_REACHABLE_MAX_SCORE 8)
set(JW_CATCH_SCORE99_EXECUTION "Unreachable under fixed lanes speed8 and third-miss stop - source/CPU semantics only")

# Half-open actual linked extents; org rejects backwards overlap and source
# asserts object/state/bitmap sizes. Entire text payload=39680<=65536 bytes.
set(JW_CATCH_ENTRY_EXTENT 0x1000 0x1004)
set(JW_CATCH_OBJECT_EXTENT 0x1100 0x1118)
set(JW_CATCH_STATE_EXTENT 0x1200 0x1230)
set(JW_CATCH_SCRATCH_EXTENT 0x1240 0x1244)
set(JW_CATCH_CODE_EXTENT 0x1300 0x2ab4)
set(JW_CATCH_ASSETS_EXTENT 0x2ab4 0x2c8c)
set(JW_CATCH_BITMAP_EXTENT 0x6000 0xab00)
# Actual disassembly uses only frozen generic forms: MOVEQ; MOVE.B Dn,(An)/
# (An)+ and (An)+,Dn; MOVE.W #imm,Dn/#imm,abs.L/(An)+,Dn/abs.L,Dn;
# MOVE.L Dn,Dn/Dn,abs.L/#imm,abs.L/abs.L,Dn; LEA abs.L/d16(An),An;
# ADDQ.L/SUBQ.L Dn; CMPI.W/L Dn; ANDI.W Dn; BRA/BNE/BEQ/BCC/BCS/BLS.W;
# DBRA; STOP; RTE. No new CPU form or emulator game behavior was added.
