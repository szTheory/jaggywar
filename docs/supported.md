# What Jaggywar supports

The native API is experimental (version 2, no stable ABI). This page is the
single place that states the support boundary; the finer detail lives in the
linked documents, and a statement here is no wider than those documents.

## Boot and content

**Supported:** development direct load. A JGD1 envelope ([format](direct-load.md))
is admitted through the native API into profile 1 (diagnostic), profile 2
(160×120) or profile 3 (320×240), with the entry address and the initial
supervisor stack taken from the envelope. The authored assembly guests and the
compiled C guest all run this way.

**Not supported:** retail boot, reset vectors, ROM or security firmware, any
firmware or BIOS image, cartridge decoding, and loading historical .jag, COFF or
ELF files. No firmware, retail game, save or vendor SDK material is bundled or
needed. The compiled C guest does ship third-party MIT-0 sources; the
[development guide](development-guest.md#compiled-c-guest) names them.

## Video standard

**Supported:** raw software output fields from the selected Object Processor
bitmap subset: 16×2 on profile 1, 160×120 indexed or RGB16 on profile 2 and
320×240 RGB16 on profile 3.

**Not supported:** no PAL or NTSC raster, clock, refresh rate or interlace
behavior is modeled or claimed. The NTSC in profile 1's name is a development
target name, not evidence. Steps and ticks are software units.

## Cartridge and EEPROM

**Supported:** nothing. A cartridge-kind span given to `jw_machine_media_import`
returns `JW_UNSUPPORTED`; media export and snapshot import or export also return
unsupported, and nothing is written.

**Not supported:** cartridge ROM mapping or boot, EEPROM, any persistent save
and snapshots.

## Controls

**Supported:** logical input only. The caller supplies two pad masks. Each port
has the 21 standard digital controls (direction pad, A, B, C, Option, Pause,
digits 0 to 9, star and hash) through the active-low matrix described in the
[A/V contract](av-diagnostic.md#standard-digital-matrix), latched on committed
work. The only host input mappings are the SDL host's (Left, Right, A, P, R,
Escape) and the libretro core's (RetroPad A, Left, Right). Both hosts pass them
to whatever profile-2 guest they run, and only the Catch game is qualified with
them.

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
serial raw audio, and the TOM timer with its interrupt. On profiles 2 and 3 a
16-bit write to the background register and 32-bit zero writes to the GPU and
DSP control registers are accepted and discarded.

**Not supported:** GPU, DSP and blitter behavior, background color, and physical
audio or video accuracy.

## The 68000 CPU

The CPU is partial.

<!-- jw:cpu-summary:begin -->
The partial CPU decoder accepts 8,897 of the 65,536 opcode words on profiles 2 and 3 (8,894 legal and 3 privileged) and 2,733 on profile 1.
The Programmer's Reference Manual defines 36,918 further legal or privileged words for the plain MC68000 that no profile accepts; they are unimplemented and fault.
The other 19,721 words are illegal (11,529), line-A (4,096) or line-F (4,096) and fault too.
Every word that is not accepted faults with `JW_FAULT_UNSUPPORTED_OPCODE` and changes nothing but the fault record.

The accepted set is covered by 130 form rows: 85 pairs of `tests/cpu_pairs.h` and 45 further rows, of which 2 carry a pinned corpus case and 30 a hand-derived vector.
Every accepted word matches a row, every row matches an accepted word, and the classification is the manual-derived table described under Opcode classification in the native contract.

Not-implemented instructions, meaning manual instruction names with at least one legal or privileged word that is not accepted (an instruction listed here may still be partly implemented): ABCD, ADD, ADDA, ADDI, ADDQ, ADDX, AND, ANDI, ANDI to CCR, ANDI to SR, ASL, ASR, BCHG, BCLR, BSET, BSR, BTST, Bcc, CHK, CLR, CMP, CMPA, CMPI, CMPM, DBcc, DIVS, DIVU, EOR, EORI, EORI to CCR, EORI to SR, EXG, JMP, JSR, LEA, LINK, LSL, LSR, MOVE, MOVE USP, MOVE from SR, MOVE to CCR, MOVE to SR, MOVEA, MOVEM, MOVEP, MULS, MULU, NBCD, NEG, NEGX, NOT, OR, ORI, ORI to CCR, ORI to SR, PEA, RESET, ROL, ROR, ROXL, ROXR, RTR, SBCD, SUB, SUBA, SUBI, SUBQ, SUBX, Scc, TAS, TRAP, TRAPV, TST, UNLK.
<!-- jw:cpu-summary:end -->

**Supported:** exactly the instruction and addressing-mode forms listed in the
[native contract](native-contract.md#work-input-and-output) (profiles 2 and 3
accept the list there; profile 1 accepts a narrower diagnostic subset), plus
STOP, RTE and the TOM timer interrupt entry.

**Not supported:** every other encoding faults with
`JW_FAULT_UNSUPPORTED_OPCODE`, changes nothing but the fault record, and is not
taken as a 68000 exception. The full instruction set, user mode, trace, TRAP and
other exception vectors, and cycle or bus timing are not supported. A public
test, `tests/test_compiled_image.c`, decodes the recorded compiled C image and
requires each of its instructions to match a listed instruction and
addressing-mode pair.

## Hosts and platforms

**Supported:** the C API and `jaggywar-headless` on POSIX; `jaggywar-host`
(SDL3 3.4.10, macOS arm64 desktop) and the Linux x86-64 libretro core, both of
which create profile 2 and run profile-2 guests. Only the Catch game has been
qualified on them. That is a statement about evidence, not a restriction the
code enforces, since neither host identifies a guest. See
[native play](native-play.md) and [libretro](libretro.md).

**Not supported:** Windows runtime file access (the host admission route is
refused as unavailable), display timing, and any other host.

## Reading this page

Software semantics and repeatability are separate from physical accuracy. See
[reproducible evidence](reproducible-evidence.md) for what each check does and
does not establish.
