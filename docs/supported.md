# What Jaggywar supports

The native API is experimental (version 3, no stable ABI). This page is the
single place that states the support boundary; the finer detail lives in the
linked documents, and a statement here is no wider than those documents.

## Boot and content

**Supported:** development direct load. A JGD1 envelope ([format](direct-load.md))
is admitted through the native API into profile 1 (diagnostic), profile 2
(160×120), profile 3 (320×240), profile 4 (160×120 with guest-visible
exceptions) or profile 5 (160×120 TOM time base with exceptions), with the
entry address and the initial supervisor stack taken from the envelope. The
authored assembly guests and the compiled C guest all run this way. Profiles 4
and 5 are development profiles for guests that take 68000 exceptions and use
user mode. The native API, `jaggywar-headless`, guest wrapper and
compiled-guest recipe offer them. The SDL host and the default libretro core
create profile 2. The installed consumer also creates profile 5, and so does the
[libretro handoff build](libretro.md#diagnostic-cartridge-handoff) for handoff
content.

**Not supported:** retail boot (profiles 4, 5 and 6 included), reset vectors, ROM or security firmware, any
firmware or BIOS image, cartridge decoding, and loading historical .jag, COFF or
ELF files. No firmware, retail game, save or vendor SDK material is bundled or
needed. The compiled C guest does ship third-party MIT-0 sources; the
[development guide](development-guest.md#compiled-c-guest) names them.

## Profile 6 policy boot

**Supported:** the profile 6 policy boot. `jw_machine_load` and the
`jaggywar-headless` `admit`, `run` and `capture` routes admit one
raw cartridge image of up to 2 MiB
in big-endian byte order. The image is mapped read-only at `$800000`, and reads
are bounded by the admitted length. The machine then starts from a labelled,
emulator-chosen entry state. Its partial 68000
decodes the set that profile 4 accepts, with the same exceptions and user mode.
The [policy boot](policy-boot.md) page states that state field by field with the
bounded-run contract; the page is a policy statement, not a support claim.

**Not supported:** retail boot, firmware, the console's startup handover,
object-list video, persistent media, snapshots, JGD1, JWH, ELF or ZIP content,
the SDL host and the libretro core, and any title, playable or compatibility
claim. The private probe ended as insufficient evidence, and the first guest
blocker is unknown; see the [probe report](policy-boot-probe.md).

## Video standard

**Supported:** raw software output fields from the selected Object Processor
bitmap subset: 16×2 on profile 1, 160×120 indexed or RGB16 on profiles 2 and 4
and 320×240 RGB16 on profile 3. Profile 5 provides a fixed synthetic TOM time
base, a bounded 160×120 STOP window and an opaque RGB16 capture path. The full
[profile-5 contract](native-contract.md#profile-5-tom-time-base) documents its
register policy and field-output boundary.

**Not supported:** no hardware PAL or NTSC raster, clock, refresh rate or
interlace behavior is modeled or claimed. Profile 5's software clock does not
qualify physical timing. The NTSC in profile 1's name is a development target
name, not evidence. Steps and ticks are software units. The exception is the
profile 5 [serial audio rate](#graphics-and-audio-hardware); PAL audio timing is
not modeled and no physical video or audio timing is qualified.

## Cartridge and EEPROM

**Supported:** the 128-byte serial EEPROM on every profile 5 machine, loaded
directly or through the diagnostic cartridge handoff. A guest there can read,
write and erase it, with write enable and disable and busy and ready counted in
software ticks. The behavior, its sources and the choices made where they are
silent are tabled in the [native contract](native-contract.md#cartridge-eeprom).
The native API exports and imports the 128 bytes through `jaggywar.h` as
`JW_MEDIA_CARTRIDGE_SAVE`; both calls need loaded content. The
[libretro core](libretro.md#diagnostic-cartridge-handoff) offers them as save RAM
for handoff content only.

**Not supported:** EEPROM on profiles 1 to 4 and 6, snapshots, cartridge decoding or
boot and hardware timing. The part identity was not checked against a board, and
save RAM was not tried in a real frontend. The cartridge-content media kind
`JW_MEDIA_CARTRIDGE` returns `JW_UNSUPPORTED` from both calls, as do snapshot
import and export, and nothing is written.

## Controls

**Supported:** logical input only. The caller supplies two pad masks. Each port
has the 21 standard digital controls (direction pad, A, B, C, Option, Pause,
digits 0 to 9, star and hash) through the active-low matrix described in the
[A/V contract](av-diagnostic.md#standard-digital-matrix), latched on committed
work. The only host input mappings are the SDL host's (Left, Right, A, P, R,
Escape) and the libretro core's (RetroPad A, Left, Right). Both hosts pass them
to whatever guest they run, and only the Catch game is qualified with them.

**Not supported:** analog or any other controller type, electrical or physical
timing, and a remapping interface.

## Accessories and expansions

**Supported:** none.

**Not supported:** Jaguar CD, link or network hardware, and any other
peripheral or expansion. Retail cartridge Jaguar, Jaguar CD, CoJag arcade,
prototypes and development hardware are separate targets, and none of the last
four is a target of the current profiles.

## Graphics and audio hardware

**Supported:** the selected Object Processor video subset, the selected JERRY
serial raw audio, and the TOM timer interrupt path. Profile 5 adds a bounded
synthetic TOM time base, guest-readable VI pending state, independent INT1
enable and acknowledgment, and level-2 delivery through vector 64. Its fixed
STOP-window and opaque RGB16 field output remain bounded to the documented
synthetic contract. On profiles 2, 3, 4 and 6 a 16-bit write to the background
register and 32-bit zero writes to the GPU and DSP control registers are
accepted and discarded. Profile 5, with or without a handoff, also runs the
[DSP](native-contract.md#profile-5-dsp): the guest loads a program into DSP
local RAM, starts it and reads its results. The DSP instruction set is there by
family: add, subtract, negate, compare and their quick and modulo
forms; logic and bit operations; shifts and rotates; multiply,
multiply-accumulate, matrix multiply (MMULT), divide and saturation; moves,
including between the two register banks, MOVEI and MOVE PC; MTOI, NORMI and
MIRROR; every byte, word and long load and store form; jumps and NOP. The DSP
reads and writes main DRAM and, with a handoff, reads the cartridge. Profile 5,
with or without a handoff, also runs the GPU through its documented register
route: the guest loads a program into GPU local RAM, sets `G_END`, a zero
`G_FLAGS` and a fresh `G_PC`, starts it with `G_CTRL` and reads its results from
main RAM. In this route the 68000 may write any 32-bit value to `G_CTRL` while the GPU is stopped;
documented control bits are stored and readable, `VERSION` reads 2, the 16-bit view faults, and a stop clears `GPUGO`. A zero long write to G_CTRL while the GPU runs is accepted and stops the GPU; a nonzero running write still faults (TRM rev. 8 pages 61–62). The GPU runs
exactly 32 instructions: `MOVEI`, `MOVEQ`, `MOVE`, `MOVETA`, `MOVEFA`,
`ADD`/`ADDC`/`ADDQ`/`ADDQT`, `SUB`/`SUBQ`/`SUBQT`, `CMP`/`CMPQ`, `NEG`, `NOT`, `AND`, `BTST`, `OR`, `XOR`, `SH`, `SHLQ`, `SHRQ`, `RORQ`, `LOADB`, `STOREB`, `JR`/`JUMP` with their conditions and
delay slot, `LOAD` and `STORE` long (a store of 0 to `G_CTRL` is the stop),
`NOP` and `MOVE PC`. Every other opcode faults `JW_FAULT_UNSUPPORTED_OPCODE`
as the GPU. The GPU's register
route covers the control registers and local RAM; the matrix, modulo and divide
registers are refused from the GPU. Cases the manuals leave open follow
[written choices](native-contract.md#policy-and-open-cases) or fault. A DSP program can also take the
[sound interrupt](native-contract.md#sound-interrupt) and produce the serial
audio itself. Profile 5 plays `0xF1A14C` on the left and `0xF1A148` on the
right, a reading of the manuals that is not checked on hardware. Profile 5 serial
audio follows the NTSC system clock of 26,590,906 Hz, a secondary-source value;
profiles 1 to 4 and 6 keep the software rate. See the
[profile 5 serial clock](av-diagnostic.md#profile-5-serial-clock).

**Not supported:** the six GPU-only opcodes (`SAT8`, `SAT16`, `LOADP`, `STOREP`,
`SAT24`, `PACK`/`UNPACK`), every other GPU opcode not in the 32-instruction
subset, the GPU matrix and divide register route, GPU interrupts, GPU single-step
execution (the control bits are stored and readable but execute nothing), blitter behavior, external-RAM execution, DSP interrupt sources other than
the sound interrupt, DSP timers, the DSP wave table ROM, DSP timing, interrupt arbitration or bus stalls, background color outside the profile-5 BGEN fill, and
physical audio or video accuracy. Profile 5's one-value STOP fill does not model the general
background generator. Its programmed VI values and field rollover are software
clock checks, not physical raster qualification; see the [profile-5 contract](native-contract.md#profile-5-tom-time-base).

## The 68000 CPU

The CPU is partial.

<!-- jw:cpu-summary:begin -->
The partial CPU decoder accepts 31,798 of the 65,536 opcode words on profiles 2 and 3 (31,795 legal and 3 privileged), 2,733 on profile 1 and 32,359 on profile 4 (32,285 legal and 74 privileged), which is 561 more than profiles 2 and 3.
The Programmer's Reference Manual defines 14,017 further legal or privileged words for the plain MC68000 that profiles 2 and 3 do not accept; they are unimplemented and fault there, and profile 4 implements 561 of them.
The other 19,721 words are illegal (11,529), line-A (4,096) or line-F (4,096) and fault too on profiles 1 to 3.
On profiles 1 to 3 every word that is not accepted faults with `JW_FAULT_UNSUPPORTED_OPCODE` and changes nothing but the fault record.

On profile 4 the 11,529 illegal words raise vector 4, the 4,096 line-A words vector 10 and the 4,096 line-F words vector 11, and in user mode each of the 75 privileged words raises vector 8.
The 13,456 legal or privileged words it does not accept in supervisor mode, RESET among them, still fault with `JW_FAULT_UNSUPPORTED_OPCODE` and change nothing but the fault record.
The 561 words it adds are covered by 35 form rows of `tests/cpu_exceptions.h` besides 7 rows for the exception classes, and each added word matches exactly one form row.

The accepted set is covered by 886 form rows: 86 pairs of `tests/cpu_pairs.h` and 800 further rows, of which 550 carry a pinned corpus case and 461 a hand-derived vector.
Every accepted word matches a row, every row matches an accepted word, and the classification is the manual-derived table described under Opcode classification in the native contract.

Not-implemented instructions, meaning manual instruction names with at least one legal or privileged word that is not accepted (an instruction listed here may still be partly implemented): ADD, ADDA, ADDI, ANDI to SR, Bcc, CHK, CMP, CMPA, CMPI, CMPM, DBcc, DIVU, EORI to SR, JSR, MOVE, MOVE USP, MOVE from SR, MOVE to SR, MOVEM, MULU, NEG, ORI to SR, PEA, RESET, SUB, SUBA, SUBI, SUBQ, TRAP.

Not-implemented instructions on profile 4, by the same definition: ADD, ADDA, ADDI, Bcc, CMP, CMPA, CMPI, CMPM, DBcc, DIVU, JSR, MOVE, MOVEM, MULU, NEG, PEA, RESET, SUB, SUBA, SUBI, SUBQ.
<!-- jw:cpu-summary:end -->

**Supported:** exactly the instruction and addressing-mode forms listed in the
[native contract](native-contract.md#work-input-and-output) (profiles 2 and 3
accept the list there; profile 1 accepts a narrower diagnostic subset), plus
STOP, RTE and the TOM timer interrupt entry.

On profile 4 the supported set also includes guest-visible exceptions: TRAP
#0 to #15, TRAPV, CHK.W and divide by zero, illegal, line-A and line-F words and the
privilege violation, each delivered through the vector table with the manual's
six-byte frame, in supervisor and user mode with banked stack pointers, plus the
supervisor forms that go with them (MOVE to and from SR, MOVE USP, ORI, ANDI and
EORI to SR) and RTE. The [profile 4 section](native-contract.md#profile-4-guest-visible-exceptions)
gives the vectors, the frame, the failed-delivery fault and the choices made where
the manual is silent.

**Not supported:** on profiles 1 to 3 every encoding outside the list faults with
`JW_FAULT_UNSUPPORTED_OPCODE`, changes nothing but the fault record, and is not
taken as a 68000 exception; user mode, trace, TRAP and the other exception vectors
are not supported there. On profile 4 the legal or privileged words it does not
accept (RESET among them) fault the same way. On profiles 1 to 4 and 6, address-error frames are not delivered
and an odd word or long operand access, or an access outside RAM (profile 6 also reads its cartridge image), keeps `JW_FAULT_ADDRESS`; profile 5 delivers the manual's group-0 vector-3 frame for an odd width>1 RAM data access.
Bus-error frames, trace, interrupt priority changes, the full instruction set and
cycle or bus timing are not supported on any profile. A public
test, `tests/test_compiled_image.c`, decodes the recorded compiled C image and
requires each of its instructions to match a listed instruction and
addressing-mode pair.

## Hosts and platforms

**Supported:** the C API and `jaggywar-headless` on POSIX; `jaggywar-host`
(SDL3 3.4.10, macOS arm64 desktop) and the Linux x86-64 libretro core. The SDL
host and the default libretro core create profile 2 and run profile-2 guests.
Only the Catch game has been qualified on them. That is a statement about
evidence, not a restriction the code enforces, since neither host identifies a
guest. The diagnostic libretro handoff build also creates profile 5 for `.jwh`
content. See
[native play](native-play.md) and [libretro](libretro.md).

**Not supported:** Windows runtime file access (the host admission route is
refused as unavailable), display timing, and any other host.

## Reading this page

Software semantics and repeatability are separate from physical accuracy. See
[reproducible evidence](reproducible-evidence.md) for what each check does and
does not establish.

## Measured progress

In the software replay of one reference cartridge image — not confirmed on
hardware — the emulated machine's last completed run is 222 and its
last changed run is 231. The v0.17 continuation ended at a non-family 68000
instruction form; the v0.18 continuation accepted that form and the measured
follow-on form, and stopped at a DSP execution/halt-state access; the v0.19
continuation accepted that access and one further measured 68000 decode form,
and stopped at 68000 address-error frame delivery that the emulator then did
not model. Phase 62 now models that access on profile 5 as the manual's
group-0 vector-3 frame, and Phase 63 ships the public recovery guest; the new
public capability is that frame plus the guest, not a continuation replay, and
no address or opcode is published. The Phase 61 probe returned capability-only:
rows 6 and 7 veto and row 10 withholds, so the continuation did not run. The 2-replay / 2-stop budget is unspent: 0 of 2 replays, 0 of 2 stops, 0 fixes and 0 decode fixes. The advance is a zero-field advance, not progress. The same
image's title marker is near guest field 1838 and its playable marker is at
guest field 3060; both are beyond the estimated guest field 591 for the last
completed run. Neither marker is reached, and this page makes no title-screen
or playable claim. The private raw-replay token `last_changed_run` is the
frame-changing run, recorded in the ledger as `last_completed_run`; the public
`native_run.last_changed` is the fault run. The collision is in the token, not the value.

One run is a 131,072-tick work budget, not a guest field. At the measured 2.66
guest fields per run (266 fields over 100 runs on the deterministic NTSC handoff
fixture), the estimate is about guest field 591 for native run 222 and about
guest field 614 for native run 231; the title marker near guest field 1838 is
about 1,247 guest fields beyond the last completed run. These are estimates
derived from the measured ratio, not a renumbering of the run index. See
[reproducible evidence](reproducible-evidence.md#measured-replay-progress) for
what the measurement does and does not establish, including the reference input
observations from one reference emulator.
