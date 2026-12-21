set(JW_GUEST_ID "menu_input")
set(JW_GUEST_SOURCE "fixtures/development/menu_input.s")
set(JW_GUEST_LAYOUT "fixtures/development/layout.ld")
set(JW_GUEST_HEX "fixtures/development/menu_input.hex")
set(JW_GUEST_RAW_BYTES "39680")
set(JW_GUEST_RAW_SHA256 "e4fe6519f0f28b0c418aab24f06e02ed63ea7126c31aca832434d8e30ed3ffa5")
set(JW_GUEST_ENVELOPE_BYTES "39712")
set(JW_GUEST_ENVELOPE_SHA256 "e5865071c1f78e559fe23620c1dff6d601f53c0ebe240e91c8d0a259a30e85ac")
set(JW_GUEST_SOURCE_SHA256 "f8b84af30b542c40eab00d8f2ba38f4123b975ceb67614cad216d50430b71188")
set(JW_GUEST_LAYOUT_SHA256 "31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582")
set(JW_GUEST_HEX_SHA256 "ba44d2732f079fd94af40436c47336a021aade65be2cdcd4e2a8474edb70540a")
set(JW_GUEST_SOURCE_RIGHTS "Original project-authored assembly for local development and testing")
set(JW_GUEST_ASSET_RIGHTS "Original geometric border and marker pixels - no imported assets")
set(JW_GUEST_IMAGE_RIGHTS "Original instructions data bitmap and JGD1 header - Apache-2.0")
set(JW_GUEST_ORACLE "NXP MC68000 semantics and source-counted software ticks with independent pixel literals")

# Independent source-derived schedule. One committed instruction/IRQ/idle step
# is one software tick, not a 68000 cycle. The boot reuses Catch's clear/border
# sequence without the HUD, so the enable, field and timer ticks move earlier.
# Enable counts as tick1 of64; field at enable+63, disable immediately after.
set(JW_MENU_INPUT_BOOT_ENABLE_TICK 39519)
set(JW_MENU_INPUT_BOOT_FIELD_TICK 39582)
set(JW_MENU_INPUT_BOOT_DISABLE_TICK 39583)
set(JW_MENU_INPUT_TIMER_START_TICK 39585)
set(JW_MENU_INPUT_FIRST_IRQ_TICK 170658)
set(JW_MENU_INPUT_PIT_PERIOD 131072)
set(JW_MENU_INPUT_SAMPLE_JOYSTICK_OFFSET 3)
set(JW_MENU_INPUT_SAMPLE_BUTTONS_OFFSET 4)
# Neutral handler path: two16x16 rects at x8 each cost544 ticks; xy costs55.
set(JW_MENU_INPUT_FIELD_ENABLE_OFFSET 1235)
set(JW_MENU_INPUT_FIELD_OFFSET 1298)
set(JW_MENU_INPUT_FIELD_DISABLE_OFFSET 1299)
# Handler field offset = base + erase step*prev_state + draw step*state + one
# instruction per active control. Each erase/draw x-loop state step adds its
# four-instruction loop plus the six-tick xy step (52+3*x/8); the neutral
# enable lands at 1235 and the field 63 ticks later. Mirrored independently in
# tests/test_menu_input.c as the source-counted field schedule.
set(JW_MENU_INPUT_FIELD_OFFSET_BASE 1298)
set(JW_MENU_INPUT_FIELD_OFFSET_ERASE_PER_STATE 10)
set(JW_MENU_INPUT_FIELD_OFFSET_DRAW_PER_STATE 10)
set(JW_MENU_INPUT_FIELD_OFFSET_ACTIVE_BIT 1)
# Worst case is all three controls held: two rects at x120 cost675 each and the
# combined decode costs14, so the RTE executes at handler offset1444.
set(JW_MENU_INPUT_WORST_HANDLER_INSTRUCTIONS 1444)

# Half-open linked extents proven by source org/size assertions and the map.
set(JW_MENU_INPUT_ENTRY_EXTENT 0x1000 0x1004)
set(JW_MENU_INPUT_OBJECT_EXTENT 0x1100 0x1118)
set(JW_MENU_INPUT_STATE_EXTENT 0x1200 0x1240)
set(JW_MENU_INPUT_SCRATCH_EXTENT 0x1240 0x1244)
set(JW_MENU_INPUT_CODE_EXTENT 0x1300 0x16c2)
set(JW_MENU_INPUT_ASSETS_EXTENT 0x16c2 0x16c2)
set(JW_MENU_INPUT_BITMAP_EXTENT 0x6000 0xab00)
# The disassembly uses only frozen generic forms: MOVEQ; MOVE.B Dn,(An)+;
# MOVE.W #imm,abs.L/abs.L,Dn; MOVE.L Dn,abs.L/abs.L,Dn/#imm,abs.L; LEA abs.L/
# d16(An),An; ADDQ.L/SUBQ.L; CMPI.L; ANDI.W; BRA/BNE/BEQ.W; DBRA; STOP; RTE.
# No new CPU form or emulator input behavior was added.
