set(JW_GUEST_ID "colorcard")
set(JW_GUEST_SOURCE "fixtures/development/colorcard.s")
set(JW_GUEST_LAYOUT "fixtures/development/layout.ld")
set(JW_GUEST_HEX "fixtures/development/colorcard.hex")
set(JW_GUEST_RAW_BYTES "39680")
set(JW_GUEST_RAW_SHA256 "2450223ae04ae209ec7868cb37441f3ee2fec817ef7cc6f68cededc2f853fcc4")
set(JW_GUEST_ENVELOPE_BYTES "39712")
set(JW_GUEST_ENVELOPE_SHA256 "d9cc85c6bf57938b9add5fabcd91d16f17cc11af4a6fa73941d89b8c678ff51e")
set(JW_GUEST_SOURCE_SHA256 "4198368e26899fbf3fb226895059a96c9c2171b6e35f1cb7132ea918e0cf1149")
set(JW_GUEST_LAYOUT_SHA256 "31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582")
set(JW_GUEST_HEX_SHA256 "7c62d95d0fb39015a92315d2eaf0bf137b8ab9c454582a6edc4f77c4d4da7b23")
set(JW_GUEST_SOURCE_RIGHTS "Separately authored original project development diagnostic assembly")
set(JW_GUEST_ASSET_RIGHTS "Original independently drawn four rectangles and input marker - no game or external assets")
set(JW_GUEST_IMAGE_RIGHTS "Original instructions data bitmap and JGD1 header - distribution license pending owner decision")
set(JW_GUEST_ORACLE "Independent per-coordinate literal XRGB rectangle rules active-low state and single stereo pair with source-counted ticks")

# Independent chart schedule. One committed instruction/IRQ/idle is one
# software tick, not physical CPU/bus/raster timing. Source-count arithmetic:
# palette15; bitmap clear9603; four rectangles4*611; marker99; state8; OLP3;
# VMODE setup4 => enable12177.
set(JW_COLORCARD_BOOT_ENABLE_TICK 12177)
set(JW_COLORCARD_BOOT_FIELD_TICK 12240)
set(JW_COLORCARD_BOOT_DISABLE_TICK 12241)
set(JW_COLORCARD_PIT_START_TICK 12256)
set(JW_COLORCARD_FIRST_IRQ_TICK 143329)
set(JW_COLORCARD_PIT_PERIOD 131072)
set(JW_COLORCARD_JOYBUTS_OFFSET 8)
set(JW_COLORCARD_JOYBUTS_PC 0x119e)
# IRQ-relative work: clear3+row/sample5+state9+balanced edge choice9+
# marker98+serial-preparation10+VMODE-preparation4+enable1=139;
# then63 DBRA => field202 and immediate disable203.
set(JW_COLORCARD_FIELD_ENABLE_OFFSET 139)
set(JW_COLORCARD_FIELD_OFFSET 202)
set(JW_COLORCARD_FIELD_DISABLE_OFFSET 203)
set(JW_COLORCARD_AUDIO_ENABLE_FROM_FIELD 11)
set(JW_COLORCARD_PAIR_FROM_FIELD 2059)
set(JW_COLORCARD_AUDIO_DISABLE_FROM_FIELD 2060)
set(JW_COLORCARD_AUDIO_PERIOD 2048)
set(JW_COLORCARD_AUDIO_PAIRS_PER_EDGE 1)
set(JW_COLORCARD_SILENT_RTE_OFFSET 215)
set(JW_COLORCARD_EDGE_RTE_OFFSET 2266)
set(JW_COLORCARD_WORST_HANDLER_INSTRUCTIONS 2266)
set(JW_COLORCARD_RTE_MARGIN_TO_PENDING 128805)

# Half-open linked extents; source org/size assertions reject overlap.
# Long-word clear writes4800*4=19200; rectangles/marker end beforeAB00.
set(JW_COLORCARD_CODE_EXTENT 0x1000 0x128e)
set(JW_COLORCARD_OBJECT_EXTENT 0x1600 0x1618)
set(JW_COLORCARD_STATE_EXTENT 0x1700 0x1706)
set(JW_COLORCARD_BITMAP_EXTENT 0x6000 0xab00)
set(JW_COLORCARD_PAYLOAD_BYTES 39680)
# Actual emitted forms are existing generic MOVEQ; MOVE.W Dn,(An)/(An),Dn/
# Dn,Dn/#imm,Dn; MOVE.L Dn,(An)/(An)+/#imm,Dn; LEA abs.L/d16(An),An;
# ADDQ.W Dn, ANDI.W Dn, CMPI.W Dn,
# DBRA, BRA.W/BNE.W/BEQ.W, STOP and RTE. No game-specific instruction,
# dispatch, state, asset, routine or pixel/audio helper is imported.
