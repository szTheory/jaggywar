# Bounded input and raw-output diagnostic

This document separates implemented behavior, public-source facts and software
policy. The selected input, OP, serial and combined fixture/host capture paths are
implemented and checked locally. It does not qualify physical controllers, a retail board, raster,
DAC, host playback or full Jaguar device coverage. The project is licensed under
Apache-2.0 and no firmware, SDK, game or imported asset is needed.

## Standard digital matrix

Guest word writes to JOYSTICK ($F14000) select low-eight row outputs; bit15 enables
them. Word reads of JOYSTICK and JOYBUTS ($F14002) return active-low selected data.
An aligned long read of $F14000 returns both words, (JOYSTICK << 16) | JOYBUTS; a
long read of JOYBUTS stays refused. The long read is accepted on every profile.
These register, strobe, pull-up and output-enable facts are described by the
[Atari TRM revision8, pp.95–96](https://hillsoftware.com/files/atari/jaguar/jag_v8.pdf).
The exact standard-pad matrix below is corroborated by the
[pinned MAME driver source](https://github.com/mamedev/mame/blob/2f6acb4e2fb7f6b8187a5d818a3d38d63775c397/src/mame/atari/jaguar.cpp).
It is not a physical-controller finding from the cited Rev.8 passage.

| Row | Port1 selector | Port2 selector | JOYSTICK bits8..11 / bits12..15 | JOYBUTS bit1 / bit3 | JOYBUTS bit0 / bit2 |
|---|---|---|---|---|---|
| 0 | E | 7 | Up,Down,Left,Right | A | Pause |
| 1 | D | B | star,7,4,1 | B | released identity |
| 2 | B | D | 0,8,5,2 | C | released identity |
| 3 | 7 | E | hash,9,6,3 | Option | released identity |

A zero selector bit activates that row; multiple rows combine by wired-AND.
Disabled outputs or all-one selectors return released key data. For both row0
ports, write $807E. Logical API set bits mean pressed and clear the selected read
bit. Standard identity lines C1/C2/C3 stay high. JOYBUTS bit4 is high as the profile's
NTSC-oriented software policy (MAME config-bit corroboration); this does not
establish a physical video standard. Unused bits are high. JOYSTICK low bits1..7
reflect enabled row outputs. Bit0 is a fixed pull-up on profiles 1 to 4 and 6,
and the [cartridge EEPROM](native-contract.md#cartridge-eeprom) data output on
profile 5. No accessory behavior is inferred from it.

JOYSTICK accepts only word writes with bit15, bit8 and low-eight selectors, and
word or aligned-long reads; the long read of JOYBUTS stays refused. Other
bits/widths, JOYBUTS writes and unsupported reads fault before mutation.
Bit8 is retained as an unqualified external mute latch; it will not mute raw
serial samples before the external receiver. This does not qualify analog mute.

The current call's two logical masks enter the CPU candidate before a guest bus
read. Only a completed instruction/IRQ/idle step commits them. Zero/refused calls
and failed instructions leave old pads/rows unchanged. A later autonomous device
fault can preserve earlier committed input/work, as documented when that route
exists. There is no physical debounce, host mapping or scan-delay model.

`jw_input_matrix` executes actual guest row writes, word reads and stores. A
separate literal oracle covers every21 control on each port, all four selected
rows, other-port release, simultaneous rows/keys, opposite directions and output
gating. Additional cases cover same-step input, invalid/zero/unloaded requests,
failed reads/writes, IRQ/idle sampling, reset/replacement and interleaved machines.
These assertions establish the declared deterministic software scan behavior.

## Implemented OP video subset

Guest long writes program word-swapped OLP ($F00020) while video is disabled.
For logical pointer $1100, store $11000000. VMODE ($F00028) accepts word0/7;
7 selects the implemented RGB16 display path. The palette has256 word entries,
mirrored through $F00400–$F007FE. OLP readback, half writes, active-video OLP
changes, unsupported timing/MEMCON modes/widths/bits fault before mutation.

OLP ordering and conditional stop interrupts follow the register-specific
[amended Software Reference V10, pp.14/24](https://www.mirari.fr/f3rV?_template=ti-fr),
which corrects omissions in the general Rev.8 description. The profile accepts
complete operations and does not model the real 68000 half-write/OP interruption
hazard; it does not qualify physical atomicity or recommend this sequence for a
running physical console. BIGEND/HILO are fixed diagnostic configuration.

One unscaled type0 8bpp bitmap at a16-byte boundary is followed immediately by
exact stop4 (silent) or12 (bit3 interrupt request). Only YPOS0, HEIGHT0..2,
XPOS0..8, depth3, pitch/dwidth/iwidth1 and zero other attributes are supported.
Fields are decoded explicitly from big-endian phrases. Up to two8-byte source
rows select the CLUT; RGB16 red/blue5-bit and green6-bit components expand by
bit replication to native XRGB8888 (`0x00RRGGBB`). Flags/scaling/other object types
and arbitrary lists are unimplemented and fault; traversal is fixed and bounded.

The original literal header/attribute pair at $1100 is
`0011200222008000 000000001004B002`; stop at$1110 is`000000000000000C`.
Source rows at$1120 are`01 02 03 04 05 06 07 08` and the reverse. Palette indices
1..8 are red,green,blue,white,yellow,magenta,cyan,black. First field places these
at row0/x2..9 and reverse at row1/x2..9, with black elsewhere. Complete writeback
is`0011300222000000`: DATA advances to$1130 and HEIGHT becomes0. HEIGHT0 is
consumed/blank with no source fetch; height1 fetches one row, height2 two.

The fixed16×2 noninterlaced crop is software policy. Each committed CPU/IRQ/idle
step is followed by PIT then video work. VMODE writes reset video phase; an
instruction enabling it contributes the first enabled tick. Every64 enabled
ticks completes one field at virtual VC0/2. This is not a physical NTSC raster,
clock conversion, bus schedule, line-buffer retention or analog DAC model.
Raw stride is16 native pixels; field_index starts0. A call spanning several
fields exposes the latest complete field. Flagged stop latches Object pending
(INT1 bit2) even if source disabled; selective source-enable and clear(bit10)
remain independent of timer bits3/11. Eligible enabled Object/timer sources use
the existing modeled level2/vector$40 route.

All field reads and destinations are checked before pixels/header writeback
commit together. A malformed autonomous event reports DEVICE fault after that
step's CPU/IRQ/idle work and tick counters committed. The failed event publishes
nothing and changes no object header/pixels; earlier complete output in that call
may remain visible with fault status. Field phase remains at the last completed
tick on failed event. A guest instruction failure still commits no instruction
writes. Persistent faults clear on reset/accepted replacement.

Video valid means a NEW complete field in that call. No-new/zero/refused results
are empty and never relabel old pixels as new output. Stored palettes/pixels are
owned per instance and reset clears them. Borrowed pixels last until that
instance's next committed step (including partial-fault work), reset, accepted
replacement or destruction. Other-instance operations do not invalidate them;
copy before requesting more work. No physical/presentation qualification follows.

`jw_video_fields` checks every pixel, consumed header, sequential same-machine
palette1 red→blue at exactly two positions, then source swap/XPOS move while blue
persists. A separate fresh-palette vector expects red instead. `jw_video_boundaries`
checks malformed attributes/pointers/second-row accesses without partial event,
exact boundary timing, last source phrase, consumed blank, crop edges, mirrored
palette/intermediate RGB expansion, silent/flagged stop, selective IRQ source,
max counter headroom, whole/partitioned work, reset/refusal and two-instance
borrowed storage. These vectors are authored from documented fields and arithmetic;
matching hashes or emulator output are not the oracle.


## Implemented serial raw audio

The selected pre-external-receiver I2S path accepts long writes to the transmit
words LTXD=$F1A148 and RTXD=$F1A14C, SCLK=$F1A150 (N0..255) and
SMODE=$F1A154 (0 disabled or5 internal/WS-enabled16-bit mode). On profiles 1 to
4 and 6 the guest is the 68000, LTXD plays left and RTXD right, and transmit values
must fit16 bits. On profile 5, with or without a handoff, LTXD plays right and
RTXD left, the low16 bits of a transmit write are kept, the
[DSP](native-contract.md#profile-5-dsp) can drive the transmit words, and SMODE
also accepts5 with serial interrupt enable bits. Those transmit like5 and latch
the DSP [sound interrupt](native-contract.md#sound-interrupt). Unimplemented
widths, reads and modes, and on profiles 1 to 4 and 6 the interrupt bits, fault before
changing state. PWM and SSTAT readback remain unimplemented.
The [TRM Rev8 pp90–92](https://hillsoftware.com/files/atari/jaguar/jag_v8.pdf)
defines this guest-programmable serial path. The
[amended Software Reference V10 p79](https://www.mirari.fr/f3rV?_template=ti-fr)
explains its I2S labels differ intentionally from external DAC channel labels:
"left" for $F1A148 (TRM Rev8 p92) is the I2S label, while the DAC outputs are
swapped. Profile 5 follows the DAC outputs, which is this emulator's reading and
is not checked on hardware
([channel order](native-contract.md#channel-order-and-transmit-width)). Neither
route qualifies analog receiver behavior or JOYSTICK mute.

The holding words, shifters, unconsumed flags and phase are instance-owned.
Before enable, writes are setup. While active, overwriting an unconsumed channel
replaces the held value; the next transfer sends the latest value. That is
emulator policy, since the manual states only the software restriction and not
the hardware result. The RTXD word transfers at
the first rising half-edge,32*(N+1) serial clock units; the LTXD word at the
falling edge,64*(N+1), which emits [left,right] in the profile's channel order.
A unit is a virtual tick on profiles 1
to 4 and 6, and a system clock on profile 5, where each transfer happens on the first
work step that crosses its threshold. The held word repeats without a replacement.
Mode/divider writes reset phase, discard an incomplete pair, retain holding
values and rearm both channels as unconsumed; their instruction-end tick skips
serial decrement. Disable emits nothing; enable restarts a full period. Active
serial keeps STOP idle runnable. Device order is PIT, video, serial after each
committed work step; an earlier event fault stops later events in that tick.

Signed S16 conversion is an API receiver policy preserving all16 source bits:
LTXD/RTXD words 4000/C000 give [16384,-16384] on profiles 1 to 4 and 6, and
[-16384,16384] on profile 5; likewise 2000/A000 gives [8192,-24576] or
[-24576,8192] and 8000/FFFF gives [-32768,-1] or [-1,-32768].
On profiles 1 to 4 and 6 the nominal software transport reference is 3,072,000 virtual
ticks/sec, unrelated to a physical Jaguar clock. On those profiles the pair
period is 64*(N+1) ticks and the exact rate is 48000/(N+1); profile 5 follows the
[system clock](#profile-5-serial-clock) instead.
Uniform output supplies numerator48000, denominatorN+1 and exact period;
legacy sample_rate is the exact integer rate only when divisible, otherwise0
(e.g.48000/7). Every emitted pair also has a uint32 frame_periods entry. Mixed
cadence sets cadence_varies=1 and clears scalar rate/period fields. Per-pair
periods describe active serial cadence, not elapsed time or disable/restart gaps.
Ordinary guest reconfiguration remains independent of host call partitioning.

The fixed buffer holds at most15626 stereo pairs plus15626 cadence entries
(125008 total sample/period bytes). Request-sized cumulative headroom is checked
before mutation; no dynamic allocation or host clock occurs per step. Result
frames counts only complete NEW pairs in that call; zero pairs leaves every
audio descriptor field empty. Earlier complete pairs can remain inspectable on
a later partial fault with fault status. Borrowed sample/period pointers share
the committed-step/reset/replacement/destruction lifetime of video; zero/refused
calls and other-instance mutation preserve their storage.

`jw_audio_transport` checks half/full boundaries, signed extrema, channel handoff,
early overwrite, N0/1/6/255 exact/rational periods, mixed cadence and restart gaps,
concatenated chunked output, full max-work counts with spare-slot/RAM sentinels,
counter saturation, reset/replacement and complete private-buffer refusal/
isolation. Different loaded instances use different words/dividers/input/palette.
Combined seeded event tests check both outputs at one boundary and preserve
prior complete audio on a later malformed OP event. These are diagnostic software
semantics; no physical serial/DAC, playback or timing qualification follows.

### Profile 5 serial clock

On profile 5 the serial clock follows the NTSC system clock, taken as
26,590,906 Hz. That value comes from the public Virtual Jaguar emulator header
(3,579,545 x 52/7 = 26,590,905.71, which rounds to it). It was not measured, and
the reference manual used here does not state it. PAL is not modeled.

A stereo pair lasts 64*(N+1) system clocks and the exact rate is
26590906 / (64*(N+1)) Hz. One work step counts as 9 system clocks. That ratio is
emulator policy, not bus timing. The remainder carries into the next pair, the
RTXD word is taken at the first step that crosses half a period, and a mode or
divider write restarts the period.

| N | Before: work steps per pair, rate in Hz | Now: work steps per pair, rate in Hz |
|---|---|---|
| 0 | 64, 48000/1 | 8 then eight 7s (64 steps per 9 pairs), 26590906/64, about 415,482.9 |
| 8 | 576, 48000/9 | 64, 26590906/576, about 46,164.8 |
| 19 | 1,280, 48000/20 | 142 or 143, 26590906/1280, about 20,774.1 |

Profiles 1 to 4 and 6 keep the "Before" column. On profile 5 transmit words are
consumed about nine times sooner. Overwrites are accepted regardless of the
clock on every profile: a write over a word that has not been taken replaces the
held value.

With a cartridge handoff and the CRY timing HP=844, VP=523, a field is 442,780
system clocks (about 60.054 Hz) and holds 345 or 346 pairs at N=19. The profile 5
field without a handoff (80x240 ticks, 172,800 clocks) holds 2,700 pairs at N=0
and 135 at N=19. It is a synthetic time base, not an NTSC field.

`jw_tom_cry` checks these spacings and field counts, and the handoff libretro
ABI test checks pitch and duration. Neither is physical timing evidence.

## Original combined guest and bounded capture

```sh
cmake -P cmake/Verify.cmake
build/verify-debug/jaggywar-av-diagnostic build/verify-debug/manual-av.jgd
build/verify-debug/jaggywar-headless capture --profile 1 --content build/verify-debug/manual-av.jgd --steps 120 --pad0 0 --pad1 0
build/verify-debug/jaggywar-headless capture --profile 1 --content build/verify-debug/manual-av.jgd --steps 120 --pad0 16 --pad1 0
```

`fixtures/av.c` is a standalone original encoder, with no core/device linkage.
It emits a826-byte JGD1 image: load$1000, entry$1200, object/source$1100–$112F,
code$1200–$1319. The data/code regions do not overlap. Guest instructions write
real palette/object/source/OLP/controller/serial registers. Reading JOYBUTS
compares the controlled released($FFFF) and A-only($FFFD) vectors. Both paths
retire30 instructions, then STOP while devices advance. These examples keep
port2 released; this small guest does not implement a general masked pad driver.

Hand trace: SCLK is written at instruction27, VMODE7 at28, SMODE5 at29, STOP at30.
First complete field is at total step91, first stereo pair at93. At work120,
there is one new field(index0), one stereo pair,90 idle ticks, PC$131A,
SP$200000 and SR$2700. Devices remain runnable, so native stop is BUDGET.
Capture reports completed=false and bounded_capture=true; a successful capture
is not terminal guest completion or independent correctness by itself. Existing
run still exits8 at BUDGET. Native guest/device faults still exit7 even when
previously completed A/V is returned. Usage/I/O/native-refusal/harness distinctions
and bounded regular-file admission remain the same as run.

Released output uses the initial full32-pixel array above and [16384,-16384].
A-only output changes palette index1 to blue at row0/x2 and row1/x9 and emits
[8192,-24576]. Other colors remain nontrivial. Encoder variant1 changes palette
index2 green→cyan (row0/x3,row1/x8), and left sample to12288 released or4096 A-only;
right remains-16384 or-24576. These expected values are independent literal
instruction/scan/palette/serial arithmetic, never generated by the emulator.

The `fault` encoder variant polls actual Object pending after the first field,
then writes unsupported XPOS9. The later field faults with earlier valid pixels
and audio still inspectable. The real capture process must fail; output presence
cannot override the native fault. This is an original negative guest, not a
production test-control switch.

Capture serializes actual public raw descriptors as bounded integer arrays.
`pixels` packs active rows; video_stride reports the native source pitch. Audio
includes signed samples and per-pair nominal periods. No output is represented
by empty arrays/invalid descriptors. Numeric array/format/count/rate/geometry,
work and completion fields are checked together by one generated checker used
for real positive receipts and isolated negative receipts.

`jw_av_fixture_rebuild` produces two identical fresh images plus changed/fault
guests, checks independent header/OLP/stop encodings and actual native outcomes,
and requires a wrong expected array to fail. `jw_av_capture` checks all four
input/guest variants through a real process. `jw_av_evidence_controls` rejects
wrong/constant/absent pixels/samples, swapped channels, cadence/count/format/type
mistakes, missing/malformed receipts, false completion/status, invalid input/work,
incomplete capture, native partial-output fault, crash, one-second timeout and
actual harness failure. Failure outputs/process receipts/checker logs remain in
each ignored build's av-evidence directory; nothing missing/skipped is a pass.

### Full-state DSP audio file

The full-state program from the DSP gate test is also the audio-file fixture.
Its handler keeps the tone tables, so its 40 pairs are the same hand-derived
expectation as the interrupt test. `jw-test-tom --emit-fixtures DIR` writes
`tone.jgd` and `tone-start.txt`; the start is the program's 68000 write count
plus the five register writes (252 today). Pair *m* completes
`ceil(1280*m/9)` steps after the SMODE write, so pair 40 is 5,689 steps after
it and the target is start + 5,689 (5,941 here).

```sh
mkdir -p build/verify-debug/audio-file
build/verify-debug/jw-test-tom --emit-fixtures build/verify-debug/audio-file
start=$(cat build/verify-debug/audio-file/tone-start.txt)
build/verify-debug/jaggywar-headless capture --profile 5 --content build/verify-debug/audio-file/tone.jgd --steps $((start + 5689)) --pad0 0 --pad1 0 --wav build/verify-debug/audio-file/tone.wav
build/verify-debug/jw-test-wav build/verify-debug/audio-file/tone.wav
```

The capture reports `status ok`, `stop_reason output` (or `budget` if the last
pair lands one step early), `total_steps 5941`, `audio_frames 40`,
`audio_sample_rate 0`, `audio_rate_numerator 26590906`,
`audio_rate_denominator 1280` and `wav_written true`. The file is 204 bytes:
the 44-byte header states PCM 1, two channels, 20774 Hz, byte rate 83,096,
block align 4, 16 bits and 160 data bytes, followed by 40 interleaved signed
16-bit little-endian frames. The 20774 Hz field is the floor of
26590906/1280 (remainder 186); the JSON keeps the exact fraction. The
[audio-file rule](native-contract.md#audio-file-output) states the truncation
and the bounds.

`jw-test-wav` prints `wav: ok` after checking every header field and each of
the 40 frames against the shared tables, never against the file. Its
`--expect-wrong-shift`, `--expect-wrong-swap` and `--expect-wrong-offset` modes
run the correct comparison first, then require the mutated expectation to be
rejected with `wrong_expectation: wav-<mode>`. `jw_audio_file` runs the same
fixture, capture, checker and three controls inside the canonical gate.

## Combined-fixture provenance and rights

| Class | Origin and exact evidence | Local use / redistribution |
|---|---|---|
| Encoder and guest program | Original fixtures/av.c; actual source SHA256 and Git revision | Requested local implementation/testing; Apache-2.0 |
| Embedded bitmap and palette | Original literal index rows and RGB values authored in that source | Separate original embedded-asset row; no third-party image/palette imported |
| Generated default/changed/fault images | Actual per-image SHA256,826-byte default size and profile in per-build av-manifest.txt | Derived from original source/assets; Apache-2.0 |
| Compiler/build tools | Existing compiler ID/version and CMake version recorded in manifest | No toolchain downloaded or bundled; their own terms are separate |
| Notices/imported material | None | No firmware/game/SDK/vector-suite/manual content bundled |
| Expected results | Hand trace and literal arrays/signed values above; revised manuals identify architectural facts | Authored expected-result provenance independent of implementation output |

The manifest identifies actual byte artifacts, tools and source independently;
digests establish rebuild identity, not accuracy. Source citations are links to
public documentation, not bundled copies. Physical controller/raster/serial/DAC,
full CPU/devices, retail gameplay and external CI remain unqualified. The
[installed consumer and evidence route](reproducible-evidence.md) now checks the
same public behavior from a relocated install and extracted local artifact.

## Development profile2: authored guests and useful bitmap

The 160×120 layouts below belong to profile 2. Profile 3 has its own
[320×240 layout](#development-profile3-320240-rgb16-bitmap).

Experimental API 3's development profile accepts one unscaled 160×120
type-0 bitmap followed by a silent
STOP4. Both supported layouts use X/Y=0, HEIGHT=120, PITCH=1 and VMODE=7.

| Source | DEPTH | IWIDTH/DWIDTH (phrases) | RELEASE | Source bytes |
|--------|-------|-------------------------|---------|--------------|
| Indexed | 3 | 20 | 1 | 19,200 |
| RGB16 | 4 | 40 | 0 | 38,400 |

Other bitmap flags are zero. Both layouts preflight the list and full source
before committing pixels or writing back the header. A completed field
clears HEIGHT and advances DATA by the full source length.
Indexed palette values use Jaguar RGB16 with red in bits 15–11, blue in
10–6 and green in 5–0.
F800 red,003F green,07C0 blue,F83F yellow,07FF cyan,FFFF white. Public pixels
are native XRGB8888 integers. The native contract reports160x120 maxima for
profile2 and16x2 for profile1.

The RGB16 path reads big-endian color words from guest RAM and uses their
upper output bits directly. The lower output bits are zero. For example,
`0xf800` produces `0x00f80000`. The indexed path uses its established palette
expansion. The headless guest in `tests/test_video.c` checks every RGB16 pixel,
the output event and header writeback, malformed descriptor refusal, and the
RAM extent boundary. This verifies the selected software field layout.
[Atari Technical Reference Manual, rev. 8](https://www.hillsoftware.com/files/atari/jaguar/jag_v8.pdf#page=18) ·
[RGB16 output mapping](https://www.hillsoftware.com/files/atari/jaguar/jag_v8.pdf#page=23)

Profile2 yields after the first complete field or stereo pair, following the
entire committed PIT→video→serial tick and fault precedence. Coincident output
is video then audio. Actual steps accumulate to an exact software event tick;
successful output stop does not mean guest completion. Borrowed buffers must be
copied before the instance's next committed work, reset or accepted load.

Three original assembly guests use that same generic machine/build/capture path:

| Guest | Purpose | Bootstrap field /PIT start | Worst handler through RTE |
|-------|---------|---------------------------|---------------------------|
| timed |Timer, row0 input, marker and32 finite stereo pairs|38492 /38495|65648 ticks|
| catch |Guest-owned paddle, catches/misses, score, game over and restart|39858 /39861|66926 ticks|
| colorcard |Separately authored chart, input marker and one pair per A edge|12240 /12256|2266 ticks|

One selected software tick is one committed instruction, IRQ entry or idle
step, not a physical68000 cycle. PIT0=255/PIT1=511 gives131072 ticks per
update; nominal3072000/131072=23.4375 updates/s is transport policy. Each
handler masks level2 against nesting, selectively clears timer pending,
restores priority and completes RTE before the next deadline. Video is disabled
while guest RAM changes. The guest restores the consumed OP header, enables
exactly64 ticks for one field, then disables on the following instruction.

The bootstrap field precedes sample0. Install the next logical mask after the
preceding field and keep it constant through the next named input read window;
an audio-only yield does not authorize an earlier mask change. Timed/catch read
JOYSTICK/JOYBUTS at IRQ+3/+4. The chart selects port1 row0 and reads JOYBUTS at
IRQ+8. Chunk1/17/257/maximum requests stay inside these mask intervals. Host
controller mapping and clocks remain outside deterministic machine behavior.

Catch uses original geometric art and3x5 glyph masks, a160x120 field, paddle
movement8 with clamp8..136, an8x8 descending square and strict horizontal
half-open overlap. A rising edge starts/restarts; both direction buttons leave
the paddle still. Three misses end play. Fixed lanes and speed limit the actual
maximum reachable score to8: independent bounded reachability and an11-round
real-input witness establish this. The conditional99 cap is defensive source
policy; its unreachable execution is not claimed tested or unlimited play.
Original catch32 and miss16 stereo tables use N31/P2048, legal rearm before the
next half edge and immediate final-pair disable. There is no title/start/move
cue and no host/core game or sound dispatch.

The independent chart has unrelated word state and four32x32 red/green/blue/
white rectangles, plus a16x16 green released/blue pressed marker. JOYBUTS is
FFFF released and FFFD for A. Each new A edge emits exactly one(4096,-4096)
pair; held A and release remain silent. Its single pair is field+2059 and
disables at+2060. Both guests' independent oracles check all19200 pixels,
semantic RAM, literal samples, descriptors and exact source-counted ticks.

The replay route compares complete ordered tick/kind/payload streams, every
public state field and every RAM byte at common checkpoints across fresh/reset,
all four partitions and interleaved instances. Populated borrowed video/audio
survive another instance's work/reset/load and their own zero/refused work;
an unsupported instruction committing zero ticks changes only documented fault
metadata. Capture limits and no-progress outcomes are explicit failures.
Real negative controls alter expected state, pixels, samples, ticks, counts,
descriptors and coincident order immediately before the same comparisons. The
actual headless profile2 output stop includes a complete chart first field,
checked with the chart's own per-coordinate oracle.

The [development image recipe](development-guest.md) separates source, assets,
generated image and pinned tool identities/rights. Catch art/glyphs/cues and
chart geometry/sample words are original project material; no firmware, SDK,
retail game, external font or other protected asset is imported. The existing
GNU Binutils tools are external build inputs, not bundled runtime code. Each
readable hex record matches two clean source builds when provisioned; ordinary
OFF mode verifies recorded bytes without looking up those tools or fetching.
Current canonical receipts bind timed/catch/chart run/mode, source/layout/hex/
spec/recipe/wrapper/raw/envelope/tool identities, checker hashes and actual
positive/negative result logs. Missing/stale/wrong-mode evidence cannot qualify.

These checks establish this selected deterministic software route. They do not
qualify physical timing, retail/general Jaguar compatibility, hosted CI, a
stable ABI or public redistribution. Phase7 retains native presentation and
Phase8 retains final installed gameplay/extracted-game archive acceptance.

## Development profile3: 320×240 RGB16 bitmap

Profile 3 (`jaggywar-development-direct-load-320x240`) accepts one opaque,
contiguous, unscaled type-0 bitmap at X/Y=0 with HEIGHT=240, followed by a
silent STOP4, with PITCH=1 and VMODE=7. It offers RGB16 only.

| Source | DEPTH | IWIDTH/DWIDTH (phrases) | RELEASE | Source bytes |
|--------|-------|-------------------------|---------|--------------|
| RGB16 | 4 | 80 | 0 | 153,600 |

The attribute phrase is `0x000000050140c000` and every other bitmap flag is
zero. Source data must be phrase aligned and end inside the 2 MiB arena, so the
last legal data address is `0x1DA800`. The published field is progressive
XRGB8888, 320×240 with a stride of 320 pixels. Pixel conversion, list and source
preflight, header writeback and output yield follow the profile2 RGB16 rules above.
The source is larger than the 65,536-byte payload limit, so a guest generates it
in RAM.

This is a software field layout. PWIDTH and hardware scanout are not modeled,
and it is not evidence of Jaguar frame timing or game compatibility.
