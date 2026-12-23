# Assembled development guest

This guide records the source-to-image path for experimental API version 3 and
profile 2, `jaggywar-development-direct-load`, beginning with two original
68000 instructions linked for the software direct-load envelope. The authored
guests are original project material. The [Compiled C guest](#compiled-c-guest)
section ships upstream MIT-0 sources and links libgcc under the GNU General
Public License version 3 or later with the GCC Runtime Library Exception 3.1.
Nothing here boots retail firmware, uses a vendor or Atari Jaguar SDK or
contains a commercial game; the third-party jaguar-tools start files, C library
and example named in that section are not an SDK in that sense. The
[native contract](native-contract.md) describes the common API; the
[JGD1 format](direct-load.md) specifies admission and refusal order.

## Source, layout and independent expectation

[`fixtures/development/minimal.s`](../fixtures/development/minimal.s) contains:

```asm
        moveq   #42,%d0
        stop    #0x2700
```

[`fixtures/development/layout.ld`](../fixtures/development/layout.ld) places
`_start` at `0x1000`. GNU objdump checks the linked instruction addresses and
decoding. GNU objcopy produces an eight-byte raw payload:

```text
address   bytes                 meaning
0x1000    70 2a                 MOVEQ #42,D0 (2 instruction bytes)
0x1002    4e 72 27 00           STOP #$2700 (4 instruction bytes)
0x1006    00 00                 linker alignment fill
```

The instruction span is six bytes; the payload extent is eight. The fill is
part of the admitted payload but not executable code, so the final PC is
`0x1006`, not `0x1008`. The envelope loads and enters at `0x1000`, with initial
supervisor stack `0x200000`.

The independent semantic expectation follows the
[NXP/Motorola M68000 Family Programmer's Reference Manual](https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf):
MOVEQ sign-extends its 8-bit immediate into D0, so D0 becomes `0x0000002a`;
STOP loads SR=`0x2700`, advances over its four-byte instruction and stops
fetching. With `jw_machine_advance` asked for three project-defined work steps,
the public result is `JW_OK` with `JW_STOP_WAITING`, two actual/retired steps,
two virtual ticks, no idle ticks and no interrupt entries. Inspection reports
D0=`0x2a`, PC=`0x1006`, SP=`0x200000`, SR=`0x2700`, and `stopped=1`. D1–D7 and
A0–A6 stay zero; A7 has only the existing `sp` representation. The guest does
not produce video or audio output. These are software execution assertions,
not physical Jaguar timing evidence.

## Rebuild routes

The ordinary local build uses the readable bytes in
[`minimal_bytes.h`](../fixtures/development/minimal_bytes.h), which were
generated from the actual assembler output. It builds a native wrapper and
validates the recorded source/layout/recipe identities; it does not run an
assembler or establish a fresh cross-tool rebuild.

```sh
cmake -S . -B build/guest-recorded -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/guest-recorded
ctest --test-dir build/guest-recorded --output-on-failure --no-tests=error \
  -R '^jw_development_guest(_rebuild)?$'
```

The actual acceptance route uses the already-provisioned tools in
`build/guest-toolchain/obj`. It never downloads or rebuilds Binutils. It
assembles, links, inspects, extracts and wraps the source twice into fresh
directories, compares both results with each other and the readable recorded
image, then executes the generated envelope through the public API:

```sh
cmake -S . -B build/guest-actual -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
  -DJW_REBUILD_DEVELOPMENT_GUEST=ON \
  -DJW_GUEST_TOOLS_DIR=build/guest-toolchain/obj
cmake --build build/guest-actual
ctest --test-dir build/guest-actual --output-on-failure --no-tests=error \
  -R '^jw_development_guest(_rebuild)?$'
```

The recipe resolves a relative tool directory from the checkout. Its checked
programs are `gas/as-new -m68000`, `ld/ld-new` using the committed linker
script, `binutils/objcopy -O binary`, and `binutils/objdump` for layout
inspection. Every child has a finite timeout and retained stdout/stderr. A
successful `development-guest-manifest.txt` says
`mode=actual-two-clean-build` and names the two fresh `guest-a` and `guest-b`
directories. With the default recorded route it instead says
`mode=recorded-fixture-validation` and `actual_rebuild=false`.

For each run, the manifest and logs live below the selected build directory:

```text
development-guest-manifest.txt
development-builds/run-<run-id>/tool-identity/
development-builds/run-<run-id>/guest-a/logs/
development-builds/run-<run-id>/guest-b/logs/
development-builds/run-<run-id>/semantic-control/
```

The semantic-control directory retains the deliberate wrong-D0 expectation
failure. Tool, assembler, linker, extraction, wrapper and semantic failures
remain in their named logs, and each invocation uses a new run directory.
Generated object, ELF, raw and `.jgd` files are local build outputs, not source
artifacts to commit.

## Recorded identities and rights

The source and tool identities below describe the recorded successful
provisioned build. The recipe verifies these file hashes and target reports
before using the tools. The SHA256 values identify exact inputs and outputs;
they do not establish software correctness or distribution permission.

| Input or output | Identity |
|---|---|
| Assembly source | `minimal.s`, SHA256 `027545b3e1cf289a87b44954d33e243bdf2810eab915e093fdab0e77a16f3f59` |
| Linker layout | `layout.ld`, SHA256 `31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582` |
| Build recipe | `BuildDevelopmentGuest.cmake`; current SHA256 is authoritative in [`provenance.cmake`](../fixtures/development/provenance.cmake) and emitted as `recipe_sha256` in each manifest |
| Wrapper source | `wrap_guest.c`; current SHA256 is authoritative in [`provenance.cmake`](../fixtures/development/provenance.cmake) and emitted as `wrapper_sha256` in each manifest |
| Readable assembled-byte header | `minimal_bytes.h`, SHA256 `1214aed73166302845632ba34d1a2df58411e99897839e9275bacb81e0cab74a` |
| GNU Binutils source archive | [binutils-2.47.tar.xz](https://ftp.gnu.org/gnu/binutils/binutils-2.47.tar.xz), SHA256 `154ab23b60070e8f27013c22977f1129425d67d1e8acd6e13010e617811e4cff` |
| Assembler executable | GNU `as-new`, reports `2.47.20260726`, SHA256 `b71b5646ca1e0c36d1ed37d9b5e4164ca46ed2b57f2fbc5067c3bc94839f73f5` |
| Linker executable | GNU `ld-new`, reports `2.47.20260726`, `m68kelf`, SHA256 `935ba88418c7264b00e6d75df86be69d0fee612f0f4cda57e6ceb27a28e63c4d` |
| Object copy executable | GNU `objcopy`, reports `2.47.20260726`, `elf32-m68k`, SHA256 `64efb96596d8e0b8cc1c6d518e4948fd05fc4def01547747dc72877184275e07` |
| Object dump executable | GNU `objdump`, reports `2.47.20260726`, `m68k`, SHA256 `fb3f4f464f33f2e16fe45914257f3bf77b73f22379599acefec01c9c81766b4a` |
| Raw payload | 8 bytes, SHA256 `8492d2cfe7c1d03298021d4f6d525545694aa62b4705985b4fab507d3b3e3895`; code span 6 bytes |
| Wrapped envelope | 40 bytes, SHA256 `6c27b7df92955cb313888bc60ce549cc50f4c69d367e8a2cc6d4b5ac15f76a7f` |

The MOVEQ/STOP source is original project-authored material for local
development and testing. In this minimal guest no firmware, game, SDK runtime
or external asset is included, and the Compiled C guest section covers its own
third-party material. The generated image consists of these
instructions, two linker alignment bytes and the JGD1 header. The source and
generated image are licensed under Apache-2.0. GNU Binutils is an external build input
with its own GPL/LGPL and bundled-notice obligations. The tools are not linked
into Jaggywar or bundled with the image. The project license does not
derive from the tool license. The architectural oracle is the linked NXP /
Motorola manual; GNU disassembly verifies the selected layout, while the
software step count is Jaggywar policy.

## Host and qualification boundary

The selected later host dependency is SDL 3.4.10 as a system SDK/runtime for
local macOS arm64. It is optional to the core build and mandatory actual-window
evidence for the selected later playability claim. This guest/API phase does
not install SDL or implement a host feature. No other host is qualified.

This checkpoint does not establish retail boot, a complete 68000, complete
TOM/GPU/Object Processor/blitter or JERRY/DSP behavior, physical bus or device
timing, gameplay, broad compatibility or publication rights. Those claims
require their later scoped evidence; this profile proves only bounded admission
and the authored two-instruction public-API path. The timed extension below is
separate evidence for the selected useful output and scheduler behavior.

The 68000 here is partial: the [support page](supported.md#the-68000-cpu) states
the exact set of opcode words it accepts and the instructions it lacks.

## Useful timed source guest

[`timed.s`](../fixtures/development/timed.s) is an original assembly probe. It
clears its own19200-byte bitmap, draws an eight-pixel yellow title marker, then
publishes160×120 raw XRGB fields through the selected type0 unscaled8bpp object
and silent STOP4. On each PIT update it samples standard-pad row0 once, changes
the marker to cyan while A is held, publishes one field, emits32 alternating
stereo pairs and returns from the interrupt. The expected pixels, samples and
ticks are independently asserted in `tests/test_timed_guest.c`.

The [explicit spec](../fixtures/development/timed.cmake) binds source, existing
layout, readable hexadecimal payload, raw image and JGD1 identities, separate
rights and source-derived schedule/extents. The existing pinned Binutils tools
build twice in fresh directories when `JW_REBUILD_DEVELOPMENT_GUEST=ON`. OFF
validates recorded hex without looking up tools or accessing the network. This
route adds no toolchain or package. Source, data and generated image are original
development material; it is licensed under Apache-2.0,
and publication remains an owner decision. External tool notices and obligations remain separate.

`BuildDevelopmentGuest.cmake` accepts repository-owned `JW_GUEST_SPEC` and a
built `JW_GUEST_CHECKER` executable. The checker receives `IMAGE --check` and
`IMAGE --expect-wrong`; the latter must execute and reject a deliberately wrong
expectation with a semantic marker. Metadata IDs are `timed`, `catch`,
`menu_input`, `colorcard`, `bitmap320`, `exceptions`, `arith_ea` or `aerr_recovery`; source/hex names match the ID and use the existing `layout.ld`.
Required keys cover source/layout/hex SHA256, raw/envelope lengths and SHA256,
source/asset/image rights and independent oracle provenance. The recipe emits
`ID.jgd` and `ID-guest-manifest.txt`, with fresh named build/log evidence, actual
tool identities, section/symbol disassembly and link maps. The minimal route
retains its defaults and existing manifest keys. Spec files are trusted
repository metadata, not admitted content. The wrapper accepts exact two-digit
hex tokens and bounds payload and whitespace work before writing output.
A spec may set `JW_GUEST_PROFILE` to `2`, `3`, `4` or `5`. The recipe passes it to
the wrapper as `--profile` and defaults to a profile-2 envelope when the key is absent.
See the [profile 5 TOM contract](native-contract.md#profile-5-tom-time-base) for
its register and timing limits.

The software PIT period is `(255+1)*(511+1)=131072` ticks. At the nominal
3072000 transport ticks/s this is23.4375 updates/s; this is not physical Jaguar
clock, raster, bus or latency qualification. A field takes64 enabled software
ticks, including its enable instruction; the next instruction disables video.
Serial N31 gives a2048-tick period: right words are consumed at1024, full pairs
at2048. Subsequent left/right writes at pair+2/+4 precede the next half edge.
After pair32 the very next instruction disables serial, preventing held tails.

The timed source starts PIT at tick38495 after its bootstrap field at38492.
First IRQ entry is169568; JOYSTICK/JOYBUTS read at IRQ+3/+4, field atIRQ+99,
serial enable atIRQ+109 and RTE atIRQ+65648. Both input branches take equal work.
The next pending deadline is131071 ticks after IRQ entry, leaving65423 ticks
after RTE. No nesting or coalesced update occurs in the asserted workloads.

## Public output and safe capture windows

Profile2 returns `JW_STOP_OUTPUT` after one complete field or pair, following
the complete committed PIT→video→serial tick and authoritative faults. An output
stop succeeds without consuming the unused requested budget. Accumulate
`actual_steps` for exact event ticks; copy borrowed pixels/samples before any
further work. Coincident events order video before audio. Profile1 keeps its
16×2/latest-field and accumulated-audio policy.

Apply sample0 input after the bootstrap field, then input k+1 after field k.
Hold it through the next two-read sample window and drain intervening audio
without changing it. The timed source has only the two named input reads in its
code extent. Public replay checks chunk1,17,257 and the maximum request against
the same complete ordered tick/kind/payload stream and literal expected fields,
samples and state. Chunk size never defines a guest input boundary.

`tests/guest_capture.h` is reusable public-API test transport. It admits supplied
bytes into a new profile2 machine, bounds total work to a caller limit no greater
than64000000, copies fields/pairs, reports capacity/API/shape/no-progress errors
and accounts for remaining work across output yields. Fixed storage limits are
4096 events/pairs and64 fields of at most19200 pixels. The helper owns no guest
rules, addresses, masks, renderer, expected output or oracle. Close a live capture
before loading it again; overflow errors stop capture and never silently drop
events. Physical presentation remains outside this software evidence.

## Level-based input fixture

[`menu_input.s`](../fixtures/development/menu_input.s) is an original assembly
fixture for profile 2, `jaggywar-development-direct-load`. Unlike the catch
game, it keeps no accumulating game state: it samples the public
JOYSTICK/JOYBUTS matrix once per PIT update, decodes A, Left and Right into a
checked state word at `0x1204`, erases the previous 16×16 marker and draws a
cyan marker at `x = 8 + 16*state`, `y = 24`, then publishes exactly one 160×120
field per PIT update. The state word is `0` neutral, `1` for A, `2` for Left and
`4` for Right, so the marker sits at `x` 8, 24, 40 and 72 respectively. The
frame is a function of the currently held input only: holding a control across
two updates leaves one marker, not two.

`tests/test_menu_input.c` builds an independent `picture(state)` oracle from C
geometry and the palette rules, then compares every pixel of the captured field
and the state word for neutral, A, Left and Right, plus the neutral control and
the repeat-hold case. It also asserts the field index equals the update count
and that each field tick matches the source-counted schedule
`170658 + (updates-1)*131072 + (1298 + 10*prev_state + 10*state + active_bits)`,
so a stale or blank frame cannot pass as an input response. `--limits` reads the
manifest's link maps and asserts the half-open extents declared in
[`menu_input.cmake`](../fixtures/development/menu_input.cmake); the recorded
route pins the source/hex/raw/envelope identities instead. `--expect-wrong`
perturbs one expected marker pixel and must exit 1 with the
`JW_GUEST_SEMANTIC_MISMATCH` marker. This fixture makes no title, playable or
physical-timing claim.

## 320×240 RGB16 guest

[`bitmap320.s`](../fixtures/development/bitmap320.s) is an original assembly
guest for profile 3, `jaggywar-development-direct-load-320x240`. It loads and
enters at `0x1000` with supervisor stack `0x200000`. It fills a 153,600-byte
RGB16 bitmap at `0x20000` in RAM, writes four corner words, points the object
processor at its list at `0x1100`, enables video for one field, disables it and
stops. It draws no imported asset and produces no audio.

| Input or output | Identity |
|---|---|
| Assembly source | `bitmap320.s`, SHA256 `aa738e07ad43916909a874e6ab1739effb8ed9643cdadeec44a0d0a984947391` |
| Linker layout | `layout.ld`, SHA256 `31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582` |
| Readable payload | `bitmap320.hex`, SHA256 `a776a557fb9cacbd83c0a1a465f96a4a2f3ab8a9d0ad8729d924a92a6680ffba` |
| Raw payload | 612 bytes, SHA256 `645afa354c569a738aa71d7a9dc2a58db8273c017e21ea0c4a6a926e56234bb1` |
| Wrapped envelope | 644 bytes, SHA256 `8573a32f5023b07d86699bb7bae91f5fc3241e55997d9fed5a41dc8488ea5c8e` |

The [spec](../fixtures/development/bitmap320.cmake) is the authoritative record.
The oracle in `tests/test_bitmap320.c` computes every pixel from the source
listing without reading renderer output. The word stored at (x, y) is
`v = (7 * (320*y + x)) mod 65536`, except `0xf800` at (0,0), `0x003f` at
(319,0), `0x07c0` at (0,239) and `0x8220` at (319,239). RGB16 holds red in bits
15–11, blue in 10–6 and green in 5–0, so the published pixel is
`((v>>11)&31)*8 << 16 | (v&63)*4 << 8 | ((v>>6)&31)*8`.

One committed instruction is one software step. Four setup instructions, 240
rows of 962 fill instructions, four corner writes, the object-list pointer write
and the video enable make 230890 steps. The field follows 63 ticks after the
enable, at step 230953. These are software units, not Jaguar timing.

The recorded route checks the source, layout and hex identities and wraps the
readable bytes without running an assembler:

```sh
cmake -S . -B build/guest-recorded -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/guest-recorded
ctest --test-dir build/guest-recorded --output-on-failure --no-tests=error \
  -R '^jw_bitmap320_(guest_rebuild|guest|capture)$'
```

The actual route assembles and links the source twice with the same pinned tools
as the other guests. Configure it with `-DJW_REBUILD_DEVELOPMENT_GUEST=ON` and
`-DJW_GUEST_TOOLS_DIR` as in [rebuild routes](#rebuild-routes), then run the same
tests. The POSIX capture test is not registered on Windows.

The source, pattern and generated image are original project material for local
development and testing. They are licensed under Apache-2.0. External tool notices and obligations remain separate.

## DSP lifecycle guest

[`dsp_lifecycle.s`](../fixtures/development/dsp_lifecycle.s) is an original
assembly guest for profile 5, `jaggywar-development-direct-load-tom`. It loads
and enters at `0x1000` with supervisor stack `0x200000`. The 68000 loads a short
DSP program into local RAM, starts the DSP with `D_CTRL=1`, rewrites `D_END`
while it runs, observes DSPGO through a `D_CTRL` read, waits for the DSP's own
store of 0 to `D_CTRL` to stop it, rewrites `D_END` and `D_PC` while stopped,
restarts, and copies ten lifecycle words to main RAM at `0x3000`. The 68000
never writes `D_CTRL` to stop the DSP. It draws no asset and produces no video
or audio.

| Input or output | Identity |
|---|---|
| Assembly source | `dsp_lifecycle.s`, SHA256 `9df3c3897dca5b2dcd9ac1ff53a12bdeec99c396ae40bea8ef4076c6a9bd0bd1` |
| Linker layout | `layout.ld`, SHA256 `31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582` |
| Readable payload | `dsp_lifecycle.hex`, SHA256 `eef6447482c14945cd51ffb2c5df67e0a33bd08f06a44c63cef877c0349a0f6d` |
| Raw payload | 480 bytes, SHA256 `d300931b68c660a0babe37fd5f263758bc0ccda7493debbf08d9709abf62fc6c` |
| Wrapped envelope | 512 bytes, SHA256 `7cb552c32f0a71d80727d53f3509f70dabc7dc9cf948d1bcddd10f5a9cbeceeb` |

The [spec](../fixtures/development/dsp_lifecycle.cmake) is the authoritative
record. The oracle is source-counted: the ten words at `0x3000` are
`0x2001, 1, 0x2001, 0x2000, 1, 2, 1, 0x2001, 2, 1`. The DSP program increments
a run counter, writes stage 1 before its loop and stage 2 after it, clears and
then sets a done marker, and stops itself. A loop count of 3000 keeps it running
past the 68000's mid-run rewrite; each iteration is `SUBQ / JR / NOP`, so the
two runs stay well inside the checker's 100,000-step cap. The checker
`tests/test_dsp_lifecycle.c` uses only the public API: `jw_machine_create` with
the TOM profile, `jw_machine_load`, bounded `jw_machine_advance` chunks and
`jw_machine_read_ram`. A static source-order proof walks the 68000 code in whole
instructions and requires exactly three `D_END` writes with a differing mid-run
value. In source order the guest must write `D_CTRL=1`, read `D_CTRL` (in either
destination-register form), perform the mid-run rewrite, read `D_CTRL` again,
and only then reach the `CMPI.L #0x2000` self-stop poll, which places the rewrite
while the DSP runs; an opcode word in the DSP data region is also rejected. The
mid-run rewrite is a semantic no-op for this value because BIG_INSTR stays set,
so the source-order proof is what distinguishes the workload; `--neutral` patches
the rewrite to NOPs and must be rejected by that proof while its lifecycle words
still match.
`--expect-wrong` exits 1 with `JW_GUEST_SEMANTIC_MISMATCH:`.

The recorded route checks the source, layout and hex identities and wraps the
readable bytes without running an assembler:

```sh
cmake -S . -B build/guest-recorded -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/guest-recorded
ctest --test-dir build/guest-recorded --output-on-failure --no-tests=error \
  -R '^jw_dsp_lifecycle_(guest_rebuild|guest|neutral)$'
```

The actual route assembles and links the source twice with the same pinned tools
as the other guests. Configure it with `-DJW_REBUILD_DEVELOPMENT_GUEST=ON` and
`-DJW_GUEST_TOOLS_DIR` as in [rebuild routes](#rebuild-routes), then run the same
tests.

The source, data words and generated image are original project material for
local development and testing. They are licensed under Apache-2.0. External tool
notices and obligations remain separate.

## Exceptions guest

[`exceptions.s`](../fixtures/development/exceptions.s) is an original assembly
guest for profile 4, `jaggywar-development-direct-load-exceptions`. It loads and
enters at `0x1000`, installs nine vector slots (4, 5, 6, 7, 8, 10, 11, 32 and 33)
and a user stack pointer with MOVE USP, then takes twelve exceptions. In
supervisor mode these are a TRAP, a TRAPV with V set (a TRAPV with V clear takes
none), two CHK.W traps (a third CHK.W within bounds takes none), DIVU.W and DIVS.W
by zero, a line-A word, a line-F word and the plain ILLEGAL word. It also reads
and writes the status register and the user stack pointer there. It then clears S
with ANDI to SR and, in user mode, takes a TRAP and a privilege violation (MOVE to
USP), reads the status register (MOVE from SR is not privileged) and ends with a
TRAP whose handler logs the checksum and stops. Every handler logs its vector, the
stacked status word and the stacked program counter and returns with RTE; the
last one stops instead. The line-A, line-F, illegal and privilege handlers step
the stacked program counter past the two-byte word first. It draws no asset and
produces no video or audio.

| Input or output | Identity |
|---|---|
| Assembly source | `exceptions.s`, SHA256 `201dad93dca1bb3981939c6361886516f58111addb1fcb1cdbee2a243cabe9b5` |
| Linker layout | `layout.ld`, SHA256 `31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582` |
| Readable payload | `exceptions.hex`, SHA256 `197c2ceabe5a0ac2d65369b386b74ef143ee02b1abec24ba1abaea4236358243` |
| Raw payload | 556 bytes, SHA256 `3e4e4d49933cc6d9d5e951edd98644fb2649aa006977c2454a280480a2f33d85` |
| Wrapped envelope | 588 bytes, SHA256 `4a9f7fdc226c2a00d0ffec392e194f7ffba130bf960b69435224eea71044d480` |

The [spec](../fixtures/development/exceptions.cmake) is the authoritative record.
The oracle, `tests/test_exceptions_guest.c`, holds the whole 54-word log, the
final registers, the vector table and the last frame as literals worked from the
assembler listing and the manual's frame layout, not copied from machine output.
The guest finishes in 232 software steps, the count of its executed instructions,
and the checker also requires identical end states when the same image runs in
chunks of 1, 17, 257 and 1,000,000 steps and after a reset. Two controls prove the
checker can fail: `IMAGE --expect-wrong` runs with one logged word wrongly expected and must exit 1
with the `JW_GUEST_SEMANTIC_MISMATCH` marker, and a corrupted headless report must
fail the same way. As a contrast, the same payload with its header rewritten to
profile 2 or 3 loads and runs its setup, then faults with
`JW_FAULT_UNSUPPORTED_OPCODE` at the first exception-class instruction (MOVE to
USP) with the log still empty, and the profile 4 envelope itself is refused on
profiles 1 to 3 with `unsupported_profile`.

Divide by zero clears C, keeps X and preserves the undefined N, Z and V bits.
CHK.W clears Z, V and C under the profile's rule for those undefined bits. See the
[contract](native-contract.md#profile-4-guest-visible-exceptions).

The recorded route checks the source, layout and hex identities and wraps the
readable bytes without running an assembler:

```sh
cmake -S . -B build/guest-recorded -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/guest-recorded
ctest --test-dir build/guest-recorded --output-on-failure --no-tests=error \
  -R '^jw_exceptions_guest(_rebuild)?$'
```

The actual route assembles and links the source twice with the same pinned tools
as the other guests. Configure it with `-DJW_REBUILD_DEVELOPMENT_GUEST=ON` and
`-DJW_GUEST_TOOLS_DIR=<tools directory>` as in [rebuild routes](#rebuild-routes),
then run the same tests. `jw_exceptions_guest_headless` runs the image through
`jaggywar-headless` on POSIX and is not registered on Windows.

The source, log words and generated image are original project material for local
development and testing. They are licensed under Apache-2.0. External tool notices and obligations remain separate.

## Address-error recovery guest

[`aerr_recovery.s`](../fixtures/development/aerr_recovery.s) is an original
assembly guest for profile 5, `jaggywar-development-direct-load-tom`. It installs
vector 3 only, at `0x0C`, sets `A3 = 0x1800`, and performs a three-word
`MOVEM.L 1(A3),D2-D3`, an odd long read at `0x1801`. The emulated machine
delivers the manual's group-0 vector-3 frame: 7 words / 14 bytes at
`initial_stack - 14`. The handler logs the seven frame words plus a validation
word, discards the extra 8 bytes with `ADDQ.L #8,SP`, and returns with RTE; the
resume path then logs a resume marker. The guest's `after_access` listing
address is the stacked PC, so the frame pins the first word + 6 stacked-PC
offset. It draws no asset and produces no video or audio.

| Input or output | Identity |
|---|---|
| Assembly source | `aerr_recovery.s`, SHA256 `8ba984322c0da6f09c20450789b64068d539caaace61342d0b7b35cc46f5bbf8` |
| Linker layout | `layout.ld`, SHA256 `31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582` |
| Readable payload | `aerr_recovery.hex`, SHA256 `f450f792934108994eae2f569d2258d2fda7c2a44f58aa61c8593111f99e4cb4` |
| Raw payload | 268 bytes, SHA256 `b5166f79ffedacd10cc47e276df7bd306a206d6988b66ff5395a18c70657cf13` |
| Wrapped envelope | 300 bytes, SHA256 `ed921b958b8f34494a3adfa868820d8ea0c2ac94c22ad40c593dfee281fa8f06` |

The [spec](../fixtures/development/aerr_recovery.cmake) is the authoritative
record. The oracle, `tests/test_aerr_recovery.c`, holds the twelve-word log as
authored literals worked from the assembler listing and the manual's frame
layout, not copied from machine output. The PRM-fixed values are the status
word's R/W, I/N and FC bits, the access address recomputed from the guest's own
base and displacement, and the frame address `initial_stack - 14`; the stated
policy is that the stacked PC is the instruction-register address plus 6, inside
the accepted `[2,10]` clamp. A neutral control patches the displacement word to
`0x0000`, so the access is even, no vector 3 is taken and no frame is written. A
planted-wrong control flips the expected instruction-register log word and must
exit 1 with `JW_GUEST_SEMANTIC_MISMATCH`; the stacked PC is also pinned to
instruction register + 4 and + 8, and each must fail the same way, so the oracle
cannot be satisfied by copying the emulator's own output. `jw_aerr_recovery_headless`
runs the image through `jaggywar-headless` on POSIX and is not registered on
Windows.

The source, log words and generated image are original project material for local
development and testing. They are licensed under Apache-2.0. External tool notices and obligations remain separate.

## ADD/SUB memory-destination guest

[`arith_ea.s`](../fixtures/development/arith_ea.s) is an original assembly guest
for profile 4, `jaggywar-development-direct-load-exceptions`. It loads and enters at
`0x1000` with supervisor stack `0x200000` and exercises 42 cases in six families
× seven memory-alterable destinations: ADD.B, ADD.W, ADD.L, SUB.B, SUB.W and
SUB.L with a data-register source (D0) and A0 as the destination base, over
`(An)`, `(An)+`, `-(An)`, `d16(An)`, `d8(An,Xn)`, `abs.W` and `abs.L`. Profile 4
is the public route because the guest logs the status register and MOVE from SR
is a profile-4 addition. Each case adds or subtracts and logs the sized result,
the captured status register and the destination memory.

The 42-entry log starts at `0x3000`; each entry is four 32-bit `move.l` slots in
memory order: the case index, the captured SR, the value read back at operand
size after D3 is cleared, and A0 after the instruction. The stride is 16 bytes,
so the log ends at `0x32a0`, where A5 finishes. The guest ends with
`STOP #0x2700`. The oracle, `tests/test_arith_ea_guest.c`, holds the whole
168-word log as literals worked from the assembler listing and the manual's
ADD/SUB rules, not copied from machine output. The checker also requires
identical end states when the same image runs in chunks of 1, 17, 257 and
1,000,000 steps and after a reset. `IMAGE --expect-wrong` runs with one logged
word wrongly expected and must exit 1 with the `JW_GUEST_SEMANTIC_MISMATCH`
marker.

| Input or output | Identity |
|---|---|
| Assembly source | `arith_ea.s`, SHA256 `095085274a9f3b9c91f19e2e39e3f28c75d064dbf3d64b45fac7db708f600f39` |
| Linker layout | `layout.ld`, SHA256 `31d2d8128ed0623ed26f858d4c2d3f29bfafaf733456993c3b93a6265849a582` |
| Readable payload | `arith_ea.hex`, SHA256 `c0effdb1a2f875a2b0ed7aa469a25b9b07e0667f30ecb3d628eb9f7eab7314f3` |
| Raw payload | 2032 bytes, SHA256 `e5e6291ea7fe46717c8d4922a6bc9374744424a6485f36251dfd7a8b9195b997` |
| Wrapped envelope | 2064 bytes, SHA256 `59557c852c8916b9df7f540e273efc2f3c524354bd1d6313e8f0b2cde77311d9` |

The [spec](../fixtures/development/arith_ea.cmake) is the authoritative record.
The recorded route checks the source, layout and hex identities and wraps the
readable bytes without running an assembler:

```sh
cmake -S . -B build/guest-recorded -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON
cmake --build build/guest-recorded
ctest --test-dir build/guest-recorded --output-on-failure --no-tests=error \
  -R '^jw_arith_ea_guest(_rebuild)?$'
```

The actual route assembles and links the source twice with the same pinned tools
as the other guests. Configure it with `-DJW_REBUILD_DEVELOPMENT_GUEST=ON` and
`-DJW_GUEST_TOOLS_DIR=<tools directory>` as in [rebuild routes](#rebuild-routes),
then run the same tests. Both clean builds must equal each other and the
recorded raw and envelope.

The two-operand ADD/SUB matrix is not closed. Register-destination ADD/SUB,
ADDA/SUBA, CMP and the immediate forms remain unimplemented and are not
exercised or claimed by this guest. The register-destination ADD/SUB cells are
the remaining source-form matrix, not part of this guest.

The source, log words and generated image are original project material for local
development and testing. They are licensed under Apache-2.0. External tool notices and obligations remain separate.

## Original catch game and packaged evidence

The later original catch guest extends the same profile without embedding game
rules in the host/core. The guest samples the standard-pad matrix once per PIT
update, moves a 16-pixel paddle by eight pixels, advances an 8-pixel falling
object through fixed lanes and implements strict half-open overlap. A starts
from the title and restarts after three misses; each catch scores one.
The standard replay catches at updates 9 and 17, reaches the third miss
at 41 and freshly restarts at 42. Changing only sample 9 from Left to Right
diverges at update 10, misses at 17 and ends on its third miss at 33, with the
same later restart input. These are separately asserted outcomes.

Original geometric borders, paddle/ball art, glyphs and palettes live in
`catch.s`. Catch cues are eight repetitions of four stereo pairs (32 total);
miss cues are eight repetitions of two pairs (16 total). Nominal cadence is
1,500 Hz, 48,000/32, one pair every 2,048 software ticks, with real zero samples
and finite disable/return intervals. Bootstrap publishes at tick 39,858, the
first interrupt enters at 170,934, and PIT period is 131,072 software ticks.
Instruction-path arithmetic and independent full pixels/state/audio/order
checks establish software semantics, not silicon timing. The defensive score
99 branch is unreachable in the selected motion/lane/three-miss rules; no score
99 execution or host state patching is claimed.

<!-- gameplay-support-reference: prefix/share/doc/jaggywar/reproducible-evidence.md#gameplay-support-v1 -->
The [versioned packaged support section](reproducible-evidence.md#gameplay-support-v1)
lists the exact `guest/catch.jgd`, original assembly/hex/spec/layout/provenance,
recipe/wrapper/header and public consumer paths. Recipe-relative paths are
preserved beneath `source/`. The public consumer builds against the extracted
prefix and checks the supplied image with no checkout/private oracle fallback.
Source-to-image rebuilding is a separate pinned-tool route: the recorded
actual-two-clean-build evidence remains separately attributed; default fixture
validation and packaging do not rerun or fetch the tools. The bundled recipe
retains its documented semantic-checker contract; the installed replay client
is not asserted to be a drop-in source-build checker.

Original source/art/cues, generated image, compiler, external Binutils,
generated Core/host binaries and external SDL runtime have distinct provenance
and rights records. Tools/runtime/system files and protected content are not
bundled. Project material is licensed under Apache-2.0. Binary redistribution review,
publication and release-channel decisions remain open.

## Compiled C guest

This is development direct load, not retail boot. No video standard, cartridge, EEPROM, controller or accessory behavior is claimed.

The guest is an independently authored C program, `examples/hello.c`, that
moves eight balls for 200 steps and returns a sum of their final positions. It
has no picture or controls. It stops Tom and Jerry and sets the background
colour; those three writes are accepted and discarded, and no GPU, DSP or
background behavior is claimed. Steps are software units, not Jaguar cycles.

### Sources and tools

The sources come from [jaguar-tools](https://github.com/budfolk/jaguar-tools) at
revision `d1ed211e505f66b8a651c4a9da3fe6d3cf21757f` and are committed unedited
under [`fixtures/compiled/jaguar-tools`](../fixtures/compiled/jaguar-tools):
`examples/hello.c`, `rt/crt0.s`, `rt/crt_end.s`, `rt/libc.c` and four headers.
Their digests are in [`hello.cmake`](../fixtures/compiled/hello.cmake) and are
checked before the guest is wrapped.

| Tool | Identity |
|---|---|
| GCC | Homebrew `m68k-elf-gcc` 16.2.0, arm64 Tahoe bottle SHA256 `5dee058453b8d2a9054914b5709c45897af9765926b775c1a5f0349df04d74a7` |
| Binutils | Homebrew `m68k-elf-binutils` 2.47, arm64 Tahoe bottle SHA256 `b6e009de7d9ac6019bded258de92fbf01c5315deb84296320b076c29d9643c57` |

### Build and link

The start files are written for `jagc`. GNU `as` needs four syntax edits and no
instruction changes: `;` comments become `|`, `$` hex numbers become `0x`,
`.68000` lines are deleted and `.dc.b 'JCRT'` becomes `.ascii "JCRT"`. This block
reproduces `tools/rebuild-compiled-guest.sh`. Run it from an empty working
directory, with `$GCC` and `$BINUTILS` naming the two tool directories and `$SRC`
the recorded `jaguar-tools` directory:

```sh
as68k() {
  "$BINUTILS/bin/m68k-elf-as" -m68000 --register-prefix-optional "$@"
}
cc68k() {
  "$GCC/bin/m68k-elf-gcc" "-B$BINUTILS/m68k-elf/bin/" -m68000 -Os -ffreestanding -nostdinc \
    -I "$SRC/rt/include" -isystem "$("$GCC/bin/m68k-elf-gcc" -print-file-name=include)" "$@"
}
for name in crt0 crt_end; do
  sed -e 's/;/|/g' -e 's/\$\([0-9A-Fa-f][0-9A-Fa-f]*\)/0x\1/g' \
      -e '/^[[:space:]]*\.68000/d' -e "s/\.dc\.b[[:space:]]*'JCRT'/.ascii \"JCRT\"/" \
      "$SRC/rt/$name.s" >"$name.s"
done
as68k -o crt0.o crt0.s
as68k -o crt_end.o crt_end.s
cc68k -c "$SRC/examples/hello.c" -o hello.o
cc68k -fno-tree-loop-distribute-patterns -ffunction-sections -c "$SRC/rt/libc.c" -o libc.o
LIBGCC=$("$GCC/bin/m68k-elf-gcc" -m68000 -print-libgcc-file-name)
$BINUTILS/bin/m68k-elf-ld -Ttext=0x4000 -e c_start --gc-sections -o image.elf \
  crt0.o hello.o libc.o "$LIBGCC" crt_end.o
$BINUTILS/bin/m68k-elf-objcopy -O binary image.elf image.bin
```

The flat image keeps the linker's own zero-filled gap before `.data`; `.bss` is
not stored.

| Output | Identity |
|---|---|
| `libgcc.a` (m68000) | SHA256 `66b2cdf781314e57b6e6a76645a228901d4e4ab897d6121034908e5a749f1018` |
| Linked ELF | SHA256 `10f0db5b213280139acdaedd68bb77a6818215c1573cc70f763e9b0ddf2d57a6`, entry `0x4134` |
| Flat image | 8956 bytes, SHA256 `ae2f679afbbc0a62f06f4520cd7ef176790dbffa403a26009d9e78eb2de591a9` |
| [`hello.hex`](../fixtures/compiled/hello.hex) | SHA256 `716b6d10f383d24bacdd8621d372a3e64172e99ea0947fb7462075d7cd0e4427` |
| Envelope (profile 2) | 8988 bytes, SHA256 `204e389bde2df6f1f36f50479b50f99b3b31905f623c5075801efc37ed723165` |

### Run

The canonical command builds the tools. The image loads at `0x4000` and enters
at `0x4134`, both given in decimal:

```sh
build/verify-debug/jaggywar-wrap-guest --emit-hex fixtures/compiled/hello.hex build/verify-debug/hello.jgd --load 16384 --entry 16692
build/verify-debug/jaggywar-headless run --profile 2 --content build/verify-debug/hello.jgd --steps 100000 --pad0 0 --pad1 0 --observe 25324:16 --expect 4a434f4b00056b4d0000000000000001
```

Within the 100000-step bound the program stops with `JCOK`, the return value
355149, zero and a run count of one at address 25324. The test suite also
compares the eight balls that follow with a host compile of the same `hello.c`.
A separate test, `tests/test_compiled_image.c`, decodes the recorded image and
checks all 251 instructions against the 85 supported instruction and
addressing-mode pairs.

### Optional rebuild

The required checks use the recorded bytes and need no cross toolchain. With the
two tool directories unpacked, this rebuilds the image and compares its size and
SHA256 with the recorded values. It downloads nothing.

```sh
sh tools/rebuild-compiled-guest.sh "$GCC" "$BINUTILS"
```

If the unpacked macOS programs need extra shared libraries, list their
directories in `JW_M68K_LIBRARY_PATH`.

### Terms

The image combines MIT-0 modules (the upstream start files, C library and
example program) with libgcc under the GNU General Public License version 3 or
later with the GCC Runtime Library Exception, version 3.1.
[`NOTICES.md`](../fixtures/compiled/NOTICES.md) carries both notices;
[`COPYING.RUNTIME`](../fixtures/compiled/COPYING.RUNTIME) and
[`COPYING3`](../fixtures/compiled/COPYING3) are the full texts.
