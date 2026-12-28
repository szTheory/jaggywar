# Experimental native contract

Jaggywar provides six experimental software profiles through API version 3: a
diagnostic fixture, two authored direct-load guest profiles at 160×120 and
320×240, a development profile at 160×120 that adds guest-visible exceptions,
a time-base profile (profile 5) that adds exceptions, fixed synthetic raw video
and the JERRY DSP, and a raw cartridge policy boot (profile 6) that admits one
raw big-endian cartridge image. All execute the declared partial 68000, and profile 5 also runs
the [DSP](#profile-5-dsp) and the [GPU](#profile-5-gpu). None boots firmware. Selected OP video and
JERRY serial raw audio are available where queried, except that profile 6 reports no
object-list video. The diagnostic profile's NTSC-oriented
name is a development target, not board, clock, raster or retail compatibility
evidence. No stable ABI is selected. The project is licensed under Apache-2.0. The [support page](supported.md)
states what is and is not supported.

Use the installed `jaggywar/jaggywar.h` with the static `jaggywar` library.
`jw_config` must specify `JW_API_VERSION` (3) and profile 1, 2, 3, 4, 5 or 6.
API versions 1, 2 and unknown values are refused at create: they return `JW_UNSUPPORTED` and clear the machine
output to NULL. Config is borrowed for creation and never retained. All objects and byte spans must be live, sized
and readable/writable as appropriate; output storage must not alias input spans,
other output objects or machine storage. A dangling/non-object pointer is a caller
violation, not an error the C API can detect.

The caller owns a successful opaque machine and serializes all its operations,
including destruction. Distinct instances have independent state. The core reads
no host clocks, files or controller hardware; the caller supplies logical input,
and host adapters own file access, presentation and durable storage. No adapter
dependency is required.

## Profile and storage

Profile 1 is `jaggywar-diagnostic-ntsc`. Its software arena is 2,097,152 bytes,
payload limit 65,536 bytes, envelope limit 65,568 bytes and request limit 1,000,000
diagnostic scheduler steps. These software bounds do not establish a physical
Jaguar memory map or cycle rate. One committed step handles an eligible interrupt,
one supported instruction, or one stopped idle tick, then advances virtual devices.
The queried `allocation_bytes` is the exact `sizeof` instance for profiles 1 to
5: one zeroed allocation containing the fixed arena, retained payload, metadata
and fixed controller, palette, pixel, sample and frame-period storage. Load will
allocate no additional memory. Profile 6, the raw cartridge policy boot, reports
`sizeof` plus a second 2 MiB allocation for the admitted cartridge image, so its
`allocation_bytes` is the total of two allocations; it reports
`max_content_bytes` 2 MiB, `max_payload_bytes` 0, and no media or snapshots.
No content is bundled. Execution is available. Logical pads latch only on committed
work. Serial audio is available. Profile 6 offers no object-list video:
`video_available` is 0 and both maximum video dimensions are 0, because its
descriptor accepts no attribute phrase; a guest that enables VMODE cannot produce
a field, and the object-list render faults.
It has no persistent media. Snapshots are unavailable on every profile.

Profile 2 is `jaggywar-development-direct-load`. It uses the same currently
implemented arena, payload, envelope and work bounds, logical input and selected
video/audio capability. Profiles 1 to 4 and 6 have no persistent media. Profile 2 returns
`JW_STOP_OUTPUT` after the first complete field or stereo pair, after the entire
committed PIT → video → serial tick. Profiles 3, 4 and 6 follow the same rule. Each result contains at most one field and
one pair; simultaneous events order video before audio. A same-tick fault takes
precedence over output: a video fault prevents serial work that tick, while a
serial fault retains any completed field. Even at the exact budget boundary,
output wins over budget. Yields consume no extra guest ticks. Accumulate
`actual_steps` to identify emission ticks, including silent/restarted intervals.
Copy borrowed descriptors' data before continuing unused requested work with the
same input. Buffers expire on the next committed work, reset or successful load;
zero/refused work produces no output and preserves input and backing storage.
Profile 1 keeps latest-field and accumulated-pair behavior. Profile1 reports
16×2 pixels. Profile 2 reports 160×120 with a bounded unscaled indexed or
RGB16 bitmap followed by a silent STOP4. Profile 3 reports 320×240. Every
instance of every profile holds the same 84480-pixel backing storage; read
`allocation_bytes` from the query and assume no particular number. These are maximum
currently implemented output, not a retail raster or a promise that every guest
produces a field. Profiles 2, 3 and 4 admit only a matching JGD1 envelope; none
identifies or special-cases a particular guest. Its original assembly, actual
toolchain rebuild, semantic checkpoint and separate provenance are documented
in the [development guest guide](development-guest.md).

The public state exposes `a[0..6]` for A0–A6, initialized and reset to zero.
Supported profile-2, profile-3, profile-4 and profile-6 address-register instructions update these slots. The
existing `sp` field is the sole representation of A7, with no duplicate slot.

## 320×240 profile

Select 320×240 by setting `jw_config.profile_id` to
`JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240` (3) before `jw_machine_create`.
Discover it with `jw_profile_query`, which returns the name
`jaggywar-development-direct-load-320x240` and the 320×240 maxima. Profile 2
still reports 160×120. The profile is fixed for the life of an instance and there
is no mode setter.

The [envelope](direct-load.md) must name profile 3. A profile-2 instance refuses
a profile-3 envelope with `unsupported_profile`, and a profile-3 instance refuses
envelopes for the other profiles the same way. Profile 3 uses the arena, work
bounds, input, audio and output-stop rules of profile 2. Its video is the
[RGB16 layout](av-diagnostic.md#development-profile3-320240-rgb16-bitmap) only.

The field is progressive native `uint32_t` `0x00RRGGBB` with a stride of 320
pixels, and the low bits of each component are zero. The pixel pointer is
borrowed, so copy the field before further work. The machine writes the consumed
bitmap header back with HEIGHT 0, so the guest must disable video or rewrite the
descriptor before the next field.

The native API and `jaggywar-headless` offer 320×240. The SDL host and the
default libretro core create profile 2.

```sh
build/verify-debug/jaggywar-headless profile --profile 3
build/verify-debug/jaggywar-headless capture --profile 3 --content build/verify-debug/bitmap320.jgd --steps 1000000 --pad0 0 --pad1 0
```

The capture stops at the first field, 230953 steps into the
[authored guest](development-guest.md#320240-rgb16-guest). Its `pixels` array
holds 76800 decimal values in row order, with `video_width` 320, `video_height`
240 and `video_stride` 320.

## Profile 4: guest-visible exceptions

Select it by setting `jw_config.profile_id` to
`JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS` (4) before `jw_machine_create`.
`jw_profile_query` returns the name `jaggywar-development-direct-load-exceptions`.
Its arena, payload and work bounds, logical input, 160×120 video and audio are
those of profile 2, and `JW_API_VERSION` is 3 as for every profile. The profile is fixed for the
life of an instance. The native API, `jaggywar-headless`, the guest wrapper and
the compiled-guest recipe offer it. The SDL host, the default libretro core and
the gameplay example create profile 2, the installed consumer creates profiles
1, 2 and 5, and the [libretro handoff build](libretro.md#diagnostic-cartridge-handoff)
creates profile 5 for handoff content; none of them creates profile 4. The
[envelope](direct-load.md) must name profile 4: an instance of any other
profile refuses it with `unsupported_profile`, and a profile 4 instance refuses
envelopes for the other profiles the same way.

A guest that executes none of the forms below behaves on profile 4 exactly as it
does on profile 2. The test suite checks this by running two guests on both
profiles and comparing the public state at each chunk boundary. Profiles 1 to 3
are unchanged: every condition in this section stays the unchanged fault there,
with the same fault kind, fault record and unchanged state as before.

### What it adds

Profile 4 accepts 32,359 of the 65,536 opcode words, 561 more than profiles 2 and
3: TRAP #0 to #15 (16 words), CHK.W over the 11 data addressing modes (424),
MOVE from SR over the 8 data-alterable modes (50), MOVE to SR over the 11 data
modes besides the immediate form profile 2 already runs (52), MOVE USP in both
directions (16) and ANDI, ORI and EORI to SR (3). It also gives meaning to words
that profiles 1 to 3 refuse as unsupported. The [support page](supported.md#the-68000-cpu)
lists the figures and the instructions that remain unimplemented.

Each source below is delivered through the vector table. An instruction that
raises an exception counts as one retired instruction. TOM interrupt delivery
counts as an interrupt entry. A delivery is complete when the machine has pushed the frame and
loaded the handler address into the program counter; the handler's first
instruction runs on the next step.

| Source | Vector | Stacked program counter |
|---|---|---|
| Illegal instruction word (11,529 words, plain ILLEGAL `0x4afc` among them) | 4 | address of the word |
| Divide by zero (DIVU.W Dn,Dn or a supported DIVS.W form) | 5 | address after the instruction and its extension words |
| CHK.W, taken when the data register word is below zero or above the bound | 6 | address after the instruction and its extension words |
| TRAPV with V set | 7 | address after the instruction |
| Privilege violation (a privileged word in user mode) | 8 | address of the word |
| Line-A word (`0xA000` to `0xAFFF`) | 10 | address of the word |
| Line-F word (`0xF000` to `0xFFFF`) | 11 | address of the word |
| TRAP #0 to #15 | 32 to 47 | address after the instruction |
| TOM level-2 source (PIT/object; profile-5 VI) | 64 | address of the next instruction |

The vector numbers and the stacked-address rules follow the manual. TRAPV with V
clear only advances the program counter.

The frame is six bytes. The status register as it stood when the exception began
(with the condition codes the instruction left) is at the lower address and the
program counter is the long word at +2. Entry sets S, clears T, and decrements the
supervisor stack pointer by six; the handler address is the long word at the vector
number times four, fetched by the machine after the frame is pushed, so a frame
that overlaps its own vector slot is read back as pushed. A vector slot that
holds zero is not a failure: delivery goes to address 0.

### Stack model and modes

`jw_state.sp` is the active A7 and `jw_state.inactive_sp` is the other pointer: the
user pointer while the S bit is set, the supervisor pointer while it is clear. The
two swap whenever S changes, whether through an exception entry, RTE, MOVE to SR or
ANDI, ORI or EORI to SR. On profiles 1 to 3 `sp` is always the supervisor pointer
and `inactive_sp` is zero. Create, load and reset zero `inactive_sp`, so a guest
sets the user pointer with MOVE USP before it enters user mode. MOVE USP, a supervisor
instruction, reads and writes the user pointer, and an exception entry from user
mode pushes its frame on the supervisor stack.

A guest enters user mode when an instruction clears S and leaves it through an
exception. SR writes mask out reserved bits and refuse a result with T set.
RTE refuses a stacked status word with T or reserved bits set. Those refusals
raise `JW_FAULT_STATUS`.

### Privilege

In user mode the 75 privileged words (ORI, ANDI and EORI to SR, MOVE to SR, MOVE
USP, RESET, STOP and RTE) raise vector 8 before any operand is evaluated, with the
program counter of the word stacked. MOVE from SR is not privileged on the MC68000
and executes in either mode. The privileged set is written independently in
`src/legality.c` and in the test classification table, and the two agree on all
65,536 words.

In supervisor mode ORI, ANDI and EORI to SR, MOVE to SR (data addressing modes),
MOVE from SR (data-alterable addressing modes), MOVE USP, STOP and RTE execute.
RTE pops the status word and
then the program counter, restores the status word (swapping the stack pointers
when S changes) and continues at the popped address; a popped status word with bits
outside the implemented set faults with `JW_FAULT_STATUS`, and a frame outside RAM
or a popped odd or out-of-RAM program counter faults with `JW_FAULT_ADDRESS`, in
each case with no state change. RESET is not
implemented: it faults as `JW_FAULT_UNSUPPORTED_OPCODE` in supervisor mode and is a
privilege violation in user mode. STOP and the SR forms validate their successor
fetch, as the other forms added since profile 2 do.

### Failed delivery

If the frame cannot be written (the stack pointer is odd; below 6 for a six-byte
frame or below 14 for the profile-5 group-0 vector-3 frame; or the frame bytes are
not in RAM) or the handler cannot be fetched (its address is odd or outside RAM),
the step fails with `JW_FAULT_EXCEPTION_DELIVERY` (value 6). Only the fault
record changes: the fault program counter is the address of the instruction (for
the timer interrupt, the program counter at the time), the fault address is the
offending stack pointer or handler address, and registers, status, both stack
pointers, RAM and counters are as they were before the step. This is the
failed-operation rule of the other faults. A CHK operand that cannot be read keeps
the unchanged address fault; the delivery fault covers only the frame and the
handler.

### Decided where the manual is silent

The following are modelling choices, written down so they can be revisited; they are
not manual evidence.

- CHK.W sets N from the sign of the data register word, clears Z, V and C, and keeps
  X, whether or not it traps. The manual defines N for the two trapping cases and
  leaves the rest undefined; the clearing of Z, V and C follows the pinned corpus
  (the 100 CHK.W cases of the exceptions slice agree on all four). The hand row whose data register
  word is zero with a negative bound is a modelling choice: the corpus holds no case
  with that word zero and the manual calls Z undefined there.
- Divide by zero clears C and preserves X as specified by the manual. The profile
  preserves the destination and the undefined N, Z and V flags. The pinned corpus
  contains no divide-by-zero case.
- A supervisor-mode STOP with S clear in its immediate operand enters stopped
  user mode, as in the MAME-generated STOP corpus. This edge has no direct
  hardware verification here.
- An exception-taking step is one retired instruction.

### Out of scope

Profile 4 does not deliver address-error or bus-error frames; trace exceptions, interrupt priority changes,
a privileged RESET, the MC68010 and later frame formats and forms, and cycle or bus
timing are not implemented. An odd word or long operand access, or an access outside RAM, keeps the unchanged address fault in profile 4 as in profiles 1 to 3; profile 5 delivers the group-0 vector-3 frame described below, and the trace bit is refused.

### Evidence

- Hand-derived rows from the manual for every added form, each vector and the
  frame bytes, with deliberately wrong expectations that must fail.
- A classification of all 65,536 words in both modes, checked against the independent
  table: 11,529 illegal words raise vector 4, 4,096 line-A words vector 10 and 4,096
  line-F words vector 11, and 75 privileged words raise vector 8 in user mode. The
  sweep starts each word from one fixed state in which V is clear, so TRAPV with V
  set is covered by the hand rows and the corpus slice instead.
- The exceptions corpus slice described under [CPU evidence record](#cpu-evidence-record):
  1,600 compared cases, replayed with both stack pointers and the frame bytes
  compared; the eight profile-2 slices replay a second time on profile 4 and give profile
  2's results for all 21,946 cases. The corpus is one emulator's behavior and the slice
  holds almost no executed RTE case, so the RTE evidence is mostly the privilege
  violation.
- The [exceptions guest](development-guest.md#exceptions-guest), an original assembly
  program that takes twelve exceptions across nine vectors in both modes and whose
  expected log, registers and final frame are literals worked from its assembler
  listing.

None of this is physical-CPU, bus-timing or Jaguar-board evidence.

## Profile 5 TOM time base

Select profile 5 with `JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM` or the headless
`--profile 5` route. It is named
`jaggywar-development-direct-load-tom`, uses API version 3, and requires a
matching profile-5 JGD1 envelope. It includes profile 4's partial 68000, exceptions and supervisor behavior, and adds the group-0 vector-3 address-error frame for an odd width>1 RAM data access. It reports `video_available=1` and
publishes a borrowed 160×120 row-major XRGB8888 field at the existing timing
rollover. Logical input and the existing JERRY serial audio path remain
available. The SDL host and the default libretro core select profile 2. The
[libretro handoff build](libretro.md#diagnostic-cartridge-handoff) creates profile
5 for handoff content.

The synthetic clock uses the manual's counter units and has no physical raster or
timing qualification. Serial audio on this profile follows an NTSC system clock
of 26,590,906 Hz from a secondary source, counting 9 clocks per work step as
emulator policy; see the
[profile 5 serial clock](av-diagnostic.md#profile-5-serial-clock).

The fixed timing below, the 160×120 field and the video register limits in the
table describe direct-loaded content. A diagnostic cartridge handoff also
accepts writes to the TOM timing registers, HP and VP among them, bounds VI by
VP and allows it while video is enabled, and adds a CRY video mode with a
352×240 field.

Without a handoff, HP is fixed at 79, meaning 80
output clocks per half-line; VP is fixed at 239, meaning 240 half-lines per
field. One enabled logical step samples the current coordinate and then advances
the beam. The 19,200th clock completes a timing field and returns the beam to
(0,0); two full timing fields take 38,400 enabled steps. The count tracks only
committed work and cannot exceed total committed steps.

Profile 5 also has the [cartridge EEPROM](#cartridge-eeprom) and runs the DSP
instruction set, described under [Profile 5 DSP](#profile-5-dsp).

| Register | Guest access | Profile-5 contract |
|---|---|---|
| VMODE `0xF00028` | 16-bit write only | `0` disables; `7` enables the fixed RGB16 mode; `0x87` enables the same mode with BGEN. Repeating the current enabled value preserves the beam. Changing between `7` and `0x87` requires disabling first. Other values and widths fault before commit. |
| HP `0xF0002E`, VP `0xF0003E` | No guest read or write | Fixed encodings 79 and 239. Attempts to access them fault. |
| VI `0xF0004E` | 16-bit write only while disabled | Accept odd values 1 through 239. Zero, even, out-of-range, wrong-width and enabled-timebase writes fault before commit. Zero is the private unset sentinel. |
| Palette `0xF00400`–`0xF007FE` | 16-bit read/write; 32-bit write split into two word writes | A 32-bit write at an even address through `0xF007FC` stores the high word at the base and the low word at the next entry; byte, odd-address and past-the-last-word writes fault before commit. The 256 entries are mirrored through the range. |
| INT1 `0xF000E0` | 16-bit read/write | Profile 5 accepts mask `0x0D0D`. Reads report pending VI (bit 0), object (bit 2) and PIT (bit 3), independent of their enable bits. Writes replace VI/object/PIT enables in bits 0/2/3 and acknowledge only VI/object/PIT with bits 8/10/11. Other widths and reserved bits fault before commit. Profiles 1–4 and 6 retain mask `0x0C0C`. |
| INT2 `0xF000E2` | 16-bit write only | A word write sets the existing `priority_restored` bookkeeping flag; vector-64 entry clears it. Reads and other widths fault. This does not model physical interrupt arbitration or resume stalls. |
| Display-window registers | No guest read or write | Fixed profile parameters; writes fault. HBB/HBE=144/16, HDB1/HDB2/HDE=32/32/128 output clocks; VBB/VBE=230/10 and VDB/VDE=16/224 half-lines. |
| OLP `0xF00020` | 32-bit write, word swapped | With a handoff, while the CRY beam runs: any phrase-aligned address (TRM rev. 8 "OLP"); the list may be built afterwards. A line that then finds OLP outside RAM follows the [empty-line policy](#olp-outside-ram-on-the-handoff). Otherwise, with or without a handoff: only while video is disabled, a 16-byte aligned address with room for a 24-byte list. |
| G_FLAGS `0xF02100` | 32-bit write of zero, with or without a handoff, while the GPU is stopped | Accepted and discarded; clears the GPU flags. Nonzero values, other widths and 68000-side reads fault (TRM rev. 8 page 58). The GPU itself loads and stores this register; see [Profile 5 GPU](#profile-5-gpu). |
| G_END `0xF0210C` | 32-bit write while the GPU is stopped | The GPU runs only with `BIG_INSTR` set in both halves; `0x00040004` sets it. Any value is accepted while stopped and checked when the GPU fetches. Reads and writes while running fault (TRM rev. 8 pages 60–61). |
| G_PC `0xF02110` | 32-bit write while the GPU is stopped | Sets the program counter and marks it fresh; a start without a fresh `G_PC` faults. Reads fault because the pipeline value is not modeled. Writes while running fault (TRM rev. 8 page 60). |
| G_CTRL `0xF02114` | 32-bit read/write | On profile 5 the 68000 may write any 32-bit value while the GPU is stopped; bits outside the documented control set are discarded and the documented control bits are stored and read back. Broad read-back is emulator policy where the manual documents a zero read; `VERSION` reads 2 and a VERSION write is ignored. The 16-bit view faults. A zero long write while the GPU runs is accepted and stops the GPU; a nonzero running write still faults. There is no separate STOP bit — the stop is clearing `GPUGO` (TRM rev. 8 pages 61–62). |
| GPU local RAM `0xF03000`–`0xF03FFF` | 16-bit read/write at even addresses; an aligned 32-bit read or write inside the window | One long of local RAM per two words: offset 0 is the high half and offset 2 the low half, the order `BIG_INSTR` fetches. The measured aligned 32-bit read and write return or store the whole long; an unaligned or out-of-window long faults. The GPU fetches its program and data here (TRM rev. 8 "External CPU Access"). |
| GPU local RAM alias `0xF0B000`–`0xF0BFFF` | 32-bit write only on a long boundary | Writes the whole local-RAM long. Reads and other widths fault; the 16-bit view reads it back. |
| D_FLAGS `0xF1A100`, D_END `0xF1A10C`, D_PC `0xF1A110`, D_CTRL `0xF1A114` | 32-bit, with or without a handoff | DSP registers; see [Profile 5 DSP](#profile-5-dsp). |
| DSP local RAM `0xF1B000`–`0xF1CFFF` | 32-bit read and write on a long boundary, with or without a handoff, while the DSP is stopped or running | Stored and read back; cleared by reset and load. The [DSP](#profile-5-dsp) fetches its program and data here. `MOVE.L`, `MOVEA.L` and the forms that read their operand through the device bus, such as `TST.L (An)`, `ADD.L (An),Dn` and `CMP.L d16(An),Dn`, reach it. Read-modify-write forms such as `ADDQ.L` or `OR.L` to memory, `CLR.L`, `MOVEM.L` and stack accesses require RAM and fault there (TRM rev. 8 "Memory Map" page 98, "External CPU Access"). Other widths and unaligned addresses fault. |
| SMODE `0xF1A154` | 32-bit write only, with or without a handoff | Besides `0` and `5`, accepts `5` with any of the RISING, FALLING and EVERYWORD interrupt enables (`0x0D`, `0x15`, `0x1D`, `0x25`, `0x2D`, `0x35`, `0x3D`). Transmission, cadence and restart are those of `5` (TRM rev. 8 and Software Reference "SMODE"). The enables latch the DSP [sound interrupt](#sound-interrupt); the 68000 gets no serial interrupt and the JERRY interrupt control register `0xF10020` faults. |
| Transmit `0xF1A148`, `0xF1A14C` | 32-bit write only, from the 68000 or the DSP | The low 16 bits are kept. `0xF1A14C` plays on the left and `0xF1A148` on the right ([channel order](#channel-order-and-transmit-width)). A long write over a word that has not yet been transferred replaces the held value; the next transfer sends the latest value. TRM rev. 8 page 92 restricts software: the registers "may only be updated when the previous contents have been transferred to the shift register". The manual gives no hardware result for a violating write, so accept-and-replace is emulator policy; the pinned reference stores the new value, corroboration only. |
| BORD1 `0xF0002A` | 16-bit write while disabled; also while the diagnostic handoff CRY beam runs | Low byte is the border red byte; high byte is green. With a handoff installed, a 32-bit write at `0xF0002A` sets BORD1 and BORD2 together. A change while the beam runs takes effect from the next rendered line. |
| BORD2 `0xF0002C` | Same enable rule as BORD1 | Low byte is blue; the high byte must be zero. |
| BG `0xF00058` | 16-bit write only | Accepted while enabled or disabled. Reads remain unsupported. BGEN samples BG after a successful STOP field and uses it for the following field. |

### Address-error frame delivery

Profile 5 delivers the manual's group-0 vector-3 frame for an odd width>1 RAM
data access. The frame is 7 words / 14 bytes in MC68000UM Fig. 6-7 memory order
from the new stack pointer upward: the status word, the access address high and
low words, the instruction register (the faulting instruction's first word), the
status register as it stood at the fault, and the program counter high and low
words. The push order is the reverse.

The status word's R/W bit 4 is 1 for a read and 0 for a write, I/N bit 3 is 0
while processing an instruction, and FC bits 2-0 are 5 for a supervisor data
access and 1 for a user data access; the upper bits are zero as stated emulator
policy. The access address is the recomputed effective address. The stacked PC
is the decode's candidate next PC clamped to `[first word + 2, first word + 10]`,
stated as policy: first word + 6 for the measured three-word `MOVEM.L d16(An)`
form, and first word + 2 for a form whose decode has not advanced.

Only vector 3 uses group 0; every other profile-5 vector keeps the six-byte
frame. RTE keeps its six-byte pop, so a group-0 handler discards the extra 8
bytes. An odd byte access is legal and takes no vector 3, while an odd
instruction fetch, an out-of-RAM even access and an odd device or ROM access keep
`JW_FAULT_ADDRESS`. A double fault, an address error during address-error
processing, is `JW_FAULT_EXCEPTION_DELIVERY` with the hardware halt labeled
unmodeled. Delivery is selected by profile id 5, never by the exceptions flag.

The odd width>1 RAM data access is an owner-accepted API v3 behavior change. The
compatibility test is the `aerr_row` / `aerr_fail` rows in
`tests/cpu_exceptions.h`, the six `--wrong-aerr-*` controls in
`tests/test_exceptions.c`, and the authored `aerr_recovery` guest under
`fixtures/development/`.

Provenance: the frame order and status-word bits follow the NXP M68000 Family
Programmer's Reference Manual, document M68000PRM, Motorola Inc., 1992, Appendix
B Fig. B-2, whose PDF read at
<https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf> has SHA-256
`06e4864b78da0e815054cead9326b7ec9914661f240fd39a455f2061ff47c4e8`; the
section-level rules also follow MC68000UM sections 5.4.4, 6.2.2, 6.2.5, 6.3.9.1,
6.3.10, 6.4, Fig. 6-7 and Table 6-2.

### OLP outside RAM on the handoff

This is emulator policy, not documented hardware behavior. With a cartridge
handoff, while the CRY beam runs, a display line whose fetch from OLP lies
outside RAM shows the background inside the display window and the border
outside it. No object is fetched, nothing is written back, no object interrupt
is raised, and execution continues.

"Outside RAM" includes the cartridge ROM window. The CPU can read it, but the
Object Processor model does not fetch a list from it, so a list placed there is
drawn empty as described above and raises no fault.

The Technical Reference Manual revision 8, the Software Reference Manual and
both Technical References, including the appendix, were searched and give no
behavior for this case. Real hardware may draw something else. A link that
leaves RAM from inside a list, a fetch without a handoff, and every other
object list error still fault. `tests/test_tom_cry.c` holds the regression.

These video registers are write-only; attempts to read them fault. Invalid
widths, reserved values and state-dependent writes fault before the instruction
or its TOM clock commits. The border output is the 24-bit XRGB value made from
the BORD1 red and green bytes and the BORD2 blue byte. RGB16 background values
use the direct RGB16 zero-fill conversion, with unused low component bits zero.

A rising VMODE enable starts from (h=0,v=0) and its own instruction consumes
the first clock. Repeated enabled writes keep the current beam. Disable consumes
no clock, freezes the beam, clears pending VI and retains the configured
compare, VI delivery enable and completed timing-field count. Re-enable restarts
the beam at the origin and retains the field count. Load and reset clear all
timing, pending and VI delivery state and compare configuration. Configure VI
only while disabled, then enable. Mid-field timing changes and visible effects
within a field are deferred.

The device order is PIT, profile-5 TOM clock and field processing, then serial
audio, after the guest
instruction, interrupt entry or progressing STOP idle step commits and a running
[DSP](#profile-5-dsp) has executed its instructions for the step. VI pending
is committed during the TOM clock stage, after PIT, and CPU eligibility is
sampled at the beginning of the next logical step. An enabled pending source is
delivered at level 2 when the current IPL is below 2; entry uses vector 64 and
the existing six-byte frame and banked supervisor stack. INT1 bit 0 controls VI
delivery, while a read of bit 0 reports pending regardless of delivery. A write
of bit 8 acknowledges VI without clearing a pending PIT or object source. The
profile-5 guest and boundary checks cover VI=17 at enabled clock 1360, VI=37 at
clock 2960, entry on the following logical step, and field rollover at clock
19200. These event indices use the fixed 80-clock half-line and 240-half-line
field; they do not establish a physical interrupt or raster timing claim. INT2
is only the write-only `priority_restored` flag described above. Register names
and units follow the [Atari Jaguar Technical Reference Manual, revision 8,
pages 16–17](https://www.hillsoftware.com/files/atari/jaguar/jag_v8.pdf#page=16).

Disabled
video, waiting STOP without another active device, zero-work yield, a call
boundary, and a pre-device CPU/access fault consume no TOM clock. A refused
instruction changes only the sticky fault record; later requested work sees
that fault. A field-stage rendering failure occurs after the logical step and
TOM clock commit, produces no valid field or partial pixel/descriptor write,
and becomes a sticky device fault before serial audio runs.

VI compares on entry to its configured half-line. For VI=17 this occurs on
enabled step 1,360; for VI=37 it occurs on step 2,960. CPU eligibility is
sampled at the beginning of the following step. The private pending latch stays
set until INT1 bit 8 acknowledges it, video is disabled, or the machine is
loaded or reset. It can latch again at the same compare in a later field. This
is a development-profile state assertion, not a hardware interrupt-timing claim.

The field uses 160×120 row-major samples, stride 160, and a native XRGB8888
transport. The sample origin is the first
consumed (h=0,v=0); map coordinates with `x=80*(v mod 2)+h` and
`y=floor(v/2)`. A zero-based field index is assigned to the field that just
completed, after its final coordinate has been consumed; one output result can
carry at most one complete field. A successful field increments public
`video_fields`; serial audio then processes that same step before the machine
returns the output yield.

When neither axis is blanked, active samples require x in [32,128) and y in
[8,112); other samples are border. A sample is blank if either axis is in the
blank interval: x in [144,160) or [0,16), or y in [115,120) or [0,5). Thus
(64,0) is blank, (64,6) is border, and (64,8) is active. These display-window
settings are fixed synthetic profile policy. Register names and their hardware
units follow the [Atari Jaguar Technical Reference Manual, revision 8,
pages 12–17](https://www.hillsoftware.com/files/atari/jaguar/jag_v8.pdf#page=12);
the logical-step conversion and this geometry do not establish physical timing.

An aligned OLP pointing directly at the exact STOP phrase `4` selects the fixed
window renderer. Active fill starts at zero on load/reset. If BGEN is enabled, a successful STOP field
samples BG after rendering; that value affects the next field, never the field
that sampled it. With BGEN clear, the previous fill is preserved. Mixed objects,
clipping, line-buffer behavior and other Object Processor shapes are not
implemented.

The separate opaque bitmap path accepts only the profile-5 direct-RGB16
attribute phrase `0x0000000280A0C000`, a 160×120 header and linked STOP phrase
`4`. It preflights the complete aligned object list and 38,400-byte source
extent before writing pixels or the descriptor. It copies the full plane,
including the corners, then advances the header data pointer by 38,400 bytes and
clears height. Source words pack R5 in bits 15–11, B5 in 10–6 and G6 in 5–0;
the high bits fill the corresponding XRGB component fields and the remaining
low bits stay zero. It does not compose with the STOP background or border.

The clock and private timing-field count have committed when field rendering
fails, but public `video_fields` does not advance. The fault is sticky, no valid
field is returned, serial audio does not tick on that boundary, and pixel and
descriptor storage remain unchanged. Load and reset clear border, background
and active-fill state.

The original test-built STOP and bitmap JGD1 witnesses live in
[`tests/test_tom.c`](../tests/test_tom.c). After building `jw-test-tom` and
`jaggywar-headless`, emit them with
`build/verify-debug/jw-test-tom --emit-fixtures build/verify-debug/tom-fixtures`
and capture one field with
`build/verify-debug/jaggywar-headless capture --profile 5 --content build/verify-debug/tom-fixtures/tom-stop.jgd --steps 1000000 --pad0 0 --pad1 0`.
The STOP and bitmap fields are returned after 19,203 and 19,201 guest steps.
`jw-test-tom --boundaries` checks two STOP fields, delayed BG, the full bitmap
plane, failure ordering and timing arithmetic. These synthetic software
captures do not establish physical raster or hardware accuracy.

## Profile 5 DSP

Profile 5 runs the JERRY DSP instruction set. A guest writes a program
into DSP local RAM and starts it. The program may stop itself after leaving
results for the guest to copy to main RAM, or keep running and produce sound
from the [sound interrupt](#sound-interrupt). This works with or without a cartridge handoff. Profiles 1
to 4 and 6 cannot start the DSP.

| Profile 5 behavior | API 2 | API 3 |
|---|---|---|
| DSP local RAM and D_END | only with a handoff | with or without a handoff |
| Zero write to D_FLAGS | only with a handoff; discarded | with or without a handoff; clears the DSP flags |
| D_PC | could not be written | writable while the DSP is stopped |
| D_CTRL read | faulted | returns the version and GO |
| D_CTRL write of 1 | faulted | starts the DSP |
| Execution | none | the instructions below |

Within API 3, the sound interrupt changed these profile 5 behaviors. Profiles 1
to 4 and 6 keep the earlier channel order and transmit width.

| Profile 5 behavior | Before | Now |
|---|---|---|
| SMODE interrupt enables | needed a handoff and requested nothing | with or without a handoff; latch the DSP sound interrupt |
| Channel order | `0xF1A148` left, `0xF1A14C` right | `0xF1A148` right, `0xF1A14C` left |
| Transmit value above 65535 | faulted | the low 16 bits are kept |
| DSP access to D_FLAGS and the transmit registers | faulted | as below |
| D_CTRL bit 7 | read 0 | reads the sound interrupt latch |

Within API 3, DSP instructions, DSP accesses to main RAM and the cartridge and
DSP registers that used to fault now execute. `BSET`, `BCLR` and `IMULTN` no
longer always clear C, and the accumulator grew from 32 to 40 bits.
`JW_API_VERSION` and the public headers are unchanged.

The DSP registers are written and read as 32-bit long words. Manual pages are
those of the Atari Jaguar Technical Reference Manual, revision 8. The last
column is what this model does; where it is narrower than the manual, that is
emulator policy.

| Register | Manual access | This emulator |
|---|---|---|
| D_RAM `0xF1B000`–`0xF1CFFF` | local read and write memory (pages 43 and 100) | The 68000 reads and writes long words on a long boundary, while the DSP is stopped or running. |
| D_FLAGS `0xF1A100` | read and write (pages 108–109) | The DSP loads and stores Z, C, N (bits 0 to 2), IMASK (bit 3), the sound interrupt enable (bit 5), the sound latch clear (bit 10, which reads 0) and REGPAGE (bit 14). A store can clear IMASK but not set it. Emulator policy: a store with any other bit, the other interrupt sources and DMAEN among them, faults; the 68000 may only write 0, while the DSP is stopped, which clears the flags, IMASK, the enable and REGPAGE and keeps the latch; a 68000 read faults. |
| D_END `0xF1A10C` | write only (pages 109–110) | Emulator policy: a 68000 long write is accepted while the DSP is stopped or running; the full 32 bits are stored and checked at the next fetch, and there is no halt or restart. Word, byte and unaligned writes fault; a value clearing BIG_INSTR in either half faults the DSP with `JW_FAULT_STATUS` at that fetch. The manual states no idle condition for a D_END write (pages 109–110), so the running-accept and the fetch-time fault are policy. |
| D_PC `0xF1A110` | read and write: it may be read at any time and written while the DSP is stopped (page 110) | Emulator policy: writable while the DSP is stopped only; reads are not modeled and fault. |
| D_CTRL `0xF1A114` | read and write (pages 110–111) | Emulator policy: a read gives `0x00002000` plus GO in bit 0 and the sound interrupt latch in bit 7; the 68000 may write 0 or 1 while the DSP is stopped and nothing while it runs; only the DSP's own store of 0 stops it; the other control bits are not modeled. |

A 68000 access that the table does not allow faults the 68000 instruction and
changes nothing but the fault record. Treating 68000 accesses to these registers
as big-endian whatever BIG_IO in D_END says (page 109) is emulator policy.

The DSP alone reaches the following registers, with long loads and stores; a
68000 access to any of them faults.

| Register | DSP access | Effect |
|---|---|---|
| D_MTXC `0xF1A104` | store | `MMULT` width in bits 0–3; bit 4 reads the RAM matrix down a column (page 109). Emulator policy: a value with any other bit is refused. |
| D_MTXA `0xF1A108` | store | Local RAM address of the RAM matrix (page 109). Emulator policy: a long-aligned offset below `0x1000`, bare or with `0xF1B000` added, is accepted; anything else is refused. |
| D_MOD `0xF1A118` | store | Bits set here keep their value in `ADDQMOD` and `SUBQMOD` (page 111). |
| D_DIVCTRL `0xF1A11C` | store | 0 divides integers, 1 divides in 16.16. Emulator policy: other values are refused. |
| D_REMAIN `0xF1A11C` | load | Remainder of the last `DIV`. |
| D_MACHI `0xF1A120` | load | Bits 39–32 of the accumulator, sign-extended (page 111). |

### Memory the DSP reaches

| Target | DSP loads and stores |
|---|---|
| Local RAM `0xF1B000`–`0xF1CFFF` | `LOADB`, `LOADW`, `LOAD` and the matching stores; internal memory moves 32 bits at every width (pages 37, 98, 103 and 107). Neither manual defines the low two address bits; emulator policy ignores them and accesses the aligned long, as the Virtual Jaguar reference does ([virtualjaguar-libretro at cf21e71681b244439e17762811c52b12cd534c64](https://github.com/libretro/virtualjaguar-libretro/tree/cf21e71681b244439e17762811c52b12cd534c64)). |
| Main DRAM `0x000000`–`0x1FFFFF` | Read and write bytes, words on an even address and longs on a long boundary; byte and word loads are zero-extended. No mirrors. |
| Cartridge `0x800000`–`0x9FFFFF`, with a handoff | The same loads; a store faults. |
| D_FLAGS | Long load and store. |
| The registers above | Long, in the listed direction. |
| Transmit `0xF1A148`, `0xF1A14C` | Long store. |
| D_CTRL | Long store of 0, which stops the DSP. |

Everything else, the wave table ROM, TOM, the joystick ports and every other
JERRY register among them, faults.

### Instructions

The DSP has two banks of 32 registers of 32 bits, the Z, C and N flags and a
40-bit accumulator. REGPAGE selects the bank an instruction uses, and IMASK
forces bank 0 (pages 42–43 and 109). An instruction is a 16-bit word: the opcode
in bits 15–10, a first field in bits 9–5 and a second field in bits 4–0 (page
100). `Rs` and `Ra` are named by the first field, `Rd` by the second; `n` is the
first field read as a number. Z and N come from the 32-bit result unless stated.
In the last column TRM is the Technical Reference Manual revision 8 and V10 the
[amended Software Reference V10](https://www.mirari.fr/f3rV?_template=ti-fr); "emulator policy" means the manuals do not settle
it, and the [behavior table](#open-cases-and-how-they-are-settled) says what
this model does.

| Opcode | Syntax | Effect | Flags | Source |
|---|---|---|---|---|
| 0 | `ADD Rs,Rd` | Rd + Rs | Z, N, C carry | TRM 100 |
| 1 | `ADDC Rs,Rd` | Rd + Rs + C | Z, N, C carry | TRM 100 |
| 2 | `ADDQ n,Rd` | Rd + n, n from 1 to 32 | Z, N, C carry | TRM 101 |
| 3 | `ADDQT n,Rd` | as `ADDQ` | unchanged | TRM 101 |
| 4 | `SUB Rs,Rd` | Rd - Rs | Z, N, C borrow | TRM 107 |
| 5 | `SUBC Rs,Rd` | Rd - Rs - C | Z, N, C borrow | TRM 108 |
| 6 | `SUBQ n,Rd` | Rd - n, n from 1 to 32 | Z, N, C borrow | TRM 108 |
| 7 | `SUBQT n,Rd` | as `SUBQ` | unchanged | TRM 108 |
| 8 | `NEG Rd` | 0 - Rd | Z, N, C borrow | TRM 105 |
| 9 | `AND Rs,Rd` | Rd and Rs | Z, N, C | TRM 101; C V10 91 |
| 10 | `OR Rs,Rd` | Rd or Rs | Z, N, C | TRM 105; C V10 98 |
| 11 | `XOR Rs,Rd` | Rd xor Rs | Z, N, C | TRM 108; C V10 104 |
| 12 | `NOT Rd` | complement of Rd | Z, N, C | TRM 105; C V10 98 |
| 13 | `BTST n,Rd` | tests bit n (0 to 31); Rd unchanged | Z (bit clear), N, C | TRM 101; N, C V10 92 |
| 14 | `BSET n,Rd` | sets bit n | Z, N, C | TRM 101; C V10 92 |
| 15 | `BCLR n,Rd` | clears bit n | Z, N, C | TRM 101; C V10 91 |
| 16 | `MULT Rs,Rd` | unsigned product of the low 16 bits | Z, N, C | TRM 105; C V10 97 |
| 17 | `IMULT Rs,Rd` | signed product of the low 16 bits | Z, N, C | TRM 102; C V10 93 |
| 18 | `IMULTN Rs,Rd` | signed product to the accumulator; Rd unchanged; opens a group | Z, N, C | TRM 102; C V10 93 |
| 19 | `RESMAC Rd` | low 32 bits of the accumulator to Rd; closes the group | unchanged | TRM 105 |
| 20 | `IMACN Rs,Rd` | adds the signed product to the accumulator | unchanged | TRM 102 |
| 21 | `DIV Rs,Rd` | unsigned Rd / Rs; remainder to D_REMAIN | unchanged | TRM 42, 102 |
| 22 | `ABS Rd` | magnitude of Rd; `0x80000000` stays | Z, N, C (operand was negative) | TRM 44, 100 |
| 23 | `SH Rs,Rd` | logical shift by the signed count in Rs, positive to the right | Z, N, C (bit 0 going right, bit 31 going left) | TRM 106 |
| 24 | `SHLQ n,Rd` | left by n from 1 to 32; the field holds 32 - n | Z, N, C (old bit 31) | TRM 107 |
| 25 | `SHRQ n,Rd` | logical right by n | Z, N, C (old bit 0) | TRM 107 |
| 26 | `SHA Rs,Rd` | as `SH`, arithmetic going right | as `SH` | TRM 106 |
| 27 | `SHARQ n,Rd` | arithmetic right by n | Z, N, C (old bit 0) | TRM 106 |
| 28 | `ROR Rs,Rd` | rotate right by the low 5 bits of Rs | Z, N, C (old bit 31) | TRM 106 |
| 29 | `RORQ n,Rd` | rotate right by n | Z, N, C (old bit 31) | TRM 106 |
| 30 | `CMP Rs,Rd` | Rd - Rs; Rd unchanged | Z, N, C borrow | TRM 102 |
| 31 | `CMPQ n,Rd` | Rd - n, n from -16 to 15; Rd unchanged | Z, N, C borrow | TRM 102 |
| 32 | `SUBQMOD n,Rd` | Rd - n under D_MOD | Z, N, C borrow before the mask | TRM 99, 108 |
| 33 | `SAT16S Rd` | clamps signed Rd to -32768..32767 | Z, N cleared, C cleared | TRM 106; C emulator policy |
| 34 | `MOVE Rs,Rd` | Rs to Rd | unchanged | TRM 104 |
| 35 | `MOVEQ n,Rd` | n from 0 to 31 | unchanged | TRM 104 |
| 36 | `MOVETA Rs,Rd` | Rs to Rd of the other bank | unchanged | TRM 104 |
| 37 | `MOVEFA Rs,Rd` | Rs of the other bank to Rd | unchanged | TRM 104 |
| 38 | `MOVEI #n,Rd` | the next two words, low word first whatever D_END says | unchanged | TRM 104, 110 |
| 39 | `LOADB (Ra),Rd` | byte at Ra; local RAM reads the aligned long | unchanged | TRM 37, 98, 103; low bits emulator policy |
| 40 | `LOADW (Ra),Rd` | word at Ra; local RAM reads the aligned long | unchanged | TRM 37, 98, 103; low bits emulator policy |
| 41 | `LOAD (Ra),Rd` | long at Ra; local RAM reads the aligned long | unchanged | TRM 103; low bits emulator policy |
| 42 | `SAT32S Rd` | the accumulator's top 8 bits above Rd, clamped to signed 32 bits | Z, N, C cleared | TRM 99, 106; C emulator policy |
| 43 | `LOAD (R14+n),Rd` | long at R14 + 4n | unchanged | TRM 103 |
| 44 | `LOAD (R15+n),Rd` | long at R15 + 4n | unchanged | TRM 103 |
| 45 | `STOREB Rd,(Ra)` | low byte of Rd to Ra; local RAM writes Rd to the aligned long | unchanged | TRM 37, 98, 107; low bits and store data emulator policy |
| 46 | `STOREW Rd,(Ra)` | low word of Rd to Ra; local RAM writes Rd to the aligned long | unchanged | TRM 37, 98, 107; low bits and store data emulator policy |
| 47 | `STORE Rd,(Ra)` | Rd to the long at Ra; local RAM writes Rd to the aligned long | unchanged | TRM 107; low bits emulator policy |
| 48 | `MIRROR Rd` | reverses the bits | Z, N, C cleared | TRM 104; C emulator policy |
| 49 | `STORE Rd,(R14+n)` | Rd to R14 + 4n; n is the first field | unchanged | TRM 107 |
| 50 | `STORE Rd,(R15+n)` | Rd to R15 + 4n | unchanged | TRM 107 |
| 51 | `MOVE PC,Rd` | address of this instruction | unchanged | TRM 104 |
| 52 | `JUMP cc,(Ra)` | jump to the address in Ra | unchanged | TRM 39–41, 103 |
| 53 | `JR cc,offset` | relative jump | unchanged | TRM 39–41, 103 |
| 54 | `MMULT Rs,Rd` | multiplies a row or column, see below | Z, N, C | TRM 42, 104, 109; C emulator policy |
| 55 | `MTOI Rs,Rd` | mantissa and sign of a single-precision value as an integer | Z, N, C | TRM 104; value emulator policy; C V10 97 |
| 56 | `NORMI Rs,Rd` | normalization shift count for Rs | Z, N, C | TRM 105; value emulator policy; C V10 98 |
| 57 | `NOP` | nothing | unchanged | TRM 105 |
| 58 | `LOAD (R14+Rs),Rd` | long at R14 + Rs | unchanged | TRM 103 |
| 59 | `LOAD (R15+Rs),Rd` | long at R15 + Rs | unchanged | TRM 103 |
| 60 | `STORE Rd,(R14+Rs)` | Rd to R14 + Rs; Rs is the first field | unchanged | TRM 107 |
| 61 | `STORE Rd,(R15+Rs)` | Rd to R15 + Rs | unchanged | TRM 107 |
| 62 | none | faults | unchanged | emulator policy |
| 63 | `ADDQMOD n,Rd` | Rd + n under D_MOD | Z, N, C carry before the mask | TRM 99, 101 |

`IMULTN` opens a multiply-accumulate group. `IMACN` may follow any number of
times and `RESMAC` closes it (TRM rev. 8 page 40). Each of the first two is
atomic with the instruction after it, so no interrupt is taken until the group
is closed, also when the group crosses a work step.

`MMULT` runs that sequence as one instruction over 3 to 15 element pairs, the
width in D_MTXC (pages 42 and 109). One row is in bank 1, two signed 16-bit
elements to a register from `Rs` upward, whatever REGPAGE says. The other is in
local RAM from D_MTXA; the step is one location, or with D_MTXC bit 4 the width,
to read a column (what a location holds is under the open cases below). The sum stays in the accumulator and its low
32 bits go to `Rd` in the active bank. `MMULT` may not follow a load or store
(page 42). Emulator policy: a load or store in a jump delay slot does not count,
and an interrupt entry clears the condition, so that an interrupt cannot make an
`MMULT` fault.

The first field of `JR` is a signed offset in words, from -16 to 15, counted
from the instruction after the `JR`. The second field is the condition: bit 0
requires Z clear, bit 1 Z set, bit 2 the selected flag clear and bit 3 the
selected flag set, where bit 4 selects N instead of C. Every set bit must hold,
and 0 always jumps. `JUMP` uses the same conditions and reads Ra when it
executes. The manual defines the codes 0, 1, 2, 4, 5, 6, 8, 9, 10,
20, 21, 22, 24, 25, 26 and 31 and reserves the rest (page 41); faulting on every
reserved code is emulator policy. The condition is evaluated at the jump, and
the instruction after it, the delay slot, runs before the jump takes effect. A
`JR`, `JUMP`, `MOVEI`, `IMULTN`, `MOVE PC` or `MMULT` in the delay slot faults,
also after a jump that is not taken; that is emulator policy.

### Open cases and how they are settled

The manuals leave these open or disagree about them. None of the choices is
checked on hardware, and a program meant for hardware should not rely on any of
them. "V10" rows follow the amended Software Reference where the Technical
Reference Manual leaves a flag undefined.

| Case | This model |
|---|---|
| C of `AND`, `OR`, `XOR` | V10: bit 31 of both operands set. |
| C of `NOT` | V10: set unless the operand was 0. |
| N and C of `BTST`, C of `BSET` | V10 prints a mask of bit n and bit 31 of the destination; this emulator's reading of that expression is bit 31 of both, so they are set only for n = 31 with bit 31 set. |
| C of `BCLR` | V10: bit 31 of the old value. |
| C of `MULT` | V10: set when the result is not 0. |
| C of `IMULT`, `IMULTN` | V10: bit 31 of the old Rd. |
| C of `MTOI` | V10: set when the result is negative. |
| C of `NORMI` | V10: set when Rs is below `0x10`; V10 itself doubts this carry. |
| C of `MIRROR`, `SAT16S`, `SAT32S` | Neither manual states one. Policy: cleared. |
| Quick field 0 in `ADDQ`, `ADDQT`, `SUBQ`, `SUBQT`, `ADDQMOD`, `SUBQMOD`, `SHRQ`, `SHARQ`, `RORQ` and the offset forms | Policy: 32. |
| `SH` or `SHA` with a count of 0 | Policy: the value stays and C is its bit 0, as going right. |
| `SHA` and `SHARQ` right by 32 or more | Policy: every bit becomes the sign. |
| Accumulator after `MULT`, `IMULT` | Policy: unchanged. |
| `SAT32S` and the accumulator | Policy: unchanged. |
| `DIV` timing and remainder | Policy: it completes at once. D_REMAIN is the true remainder, in integer and 16.16 division alike. |
| `DIV` offset bit | The DSP page of the Technical Reference Manual prints bit 1, its GPU page and V10 bit 0. Policy: bit 0, and bit 1 is refused. |
| Divide by zero, or a 16.16 quotient over 32 bits | Fault. |
| `MMULT` packing and RAM layout | Policy: element k is in register `Rs` + k / 2, even k in the low half; a RAM element is the signed low half of its long. |
| `MMULT` carry | Policy: the carry of the last 32-bit addition. |
| D_MTXA forms | Policy: the bare offset or the full local address, long-aligned and in the low 4K. |
| `MMULT` with a width below 3, registers past R31, in a delay slot, inside a group, after a load or store, or an element past the low 4K | Fault. |
| `MMULT` after a load or store in a jump delay slot, a return jump's store among them | Policy: it runs, whether the jump was taken or not. |
| `MMULT` after a D_CTRL stop or an interrupt entry | Policy: both clear the load/store condition, so a handler may start with `MMULT`, and an `MMULT` also runs when an interrupt was taken after a load or store just before it. |
| Value of `MTOI` | Policy: the 23 mantissa bits with the implicit bit, negated when the sign is set. |
| Value of `NORMI` | Policy: the position of the highest set bit minus 23. `NORMI` of 0 faults. |
| Byte, word or long access to local RAM | The 32-bit internal width is TRM 37, 98, 103, 107. Policy: the low two address bits are ignored, so every width reads or writes the aligned long. The full-register store is policy; the Virtual Jaguar reference zero-extends the low byte or word instead. |
| Byte or word access to a register, any access to the wave table ROM | Fault. |
| D_FLAGS REGPAGE read while IMASK is set | Policy: the stored bit, although bank 0 is in use. |
| `MOVE PC` in a delay slot, nonzero unused field | Fault. |
| Registers, flags, accumulator and the registers above at reset | Policy: zero. |
| Write hazards, pipeline stalls and the divider errata | Policy: not modeled. Flag and bank changes apply with the next instruction. |
| Full-state atomicity of an accepted D_END write | Policy: a 68000 long write to D_END changes only the stored register; the value takes effect at the next fetch and nothing else in the machine changes. |
| Instruction timing | Policy: 9 instructions per work step, `MMULT` counting as one. |

### Starting, stopping and scheduling

The DSP runs only with BIG_INSTR set in both halves of D_END; `0x00050005` sets
it together with BIG_IO. A cartridge handoff follows the cartridge's own D_END
write. With BIG_INSTR the word at the lower address executes first.

Emulator policy: a 68000 long write to D_END while the DSP runs is accepted and
takes effect at the next fetch, and the DSP keeps its counter, registers and
state; the manual is silent on the timing (pages 109–110).

The guest writes D_PC, then writes 1 to D_CTRL. The DSP stops when it stores 0
to D_CTRL. It stops at once, its program counter becomes 0 and a pending jump is
dropped; this is emulator policy. Write D_PC again before the next start.
Registers, flags, IMASK, the enable and the latch keep their values until reset
or load, which zero them with local RAM. Hardware prefetches instructions, so a program should follow the stop
store with two `NOP`s.

While GO is set, each work step runs up to 9 DSP instructions, an interrupt
entry counting as one, after the 68000
action (an instruction, an interrupt entry or an idle step) and before the
devices. A start written in a step executes in that step, and a stopped 68000
idles for as long as the DSP runs. The count and the order are emulator policy,
not DSP timing, so a guest should poll GO and not count steps.

There is no call to inspect DSP registers: a guest copies its results to main
RAM, where `jw_machine_read_ram` can read them. On hardware, 68000 reads of DSP
space depend on a bus speed setting (page 141) that this emulator does not
model.

### Sound interrupt

The serial interrupt is DSP interrupt source 1 (TRM rev. 8 pages 38–39, 91–92
and 108–111). With SMODE's enables, RISING latches it at the half period of a
pair, FALLING at the full period and EVERYWORD at both. It is latched also while
the DSP is masked or stopped, and D_CTRL bit 7 reads it.

A running DSP takes a latched interrupt between instructions when the enable is
set and IMASK is clear, but not before a pending delay slot or inside a
multiply-accumulate group. Entry sets IMASK, lowers R31 by 4, stores there the
address of the next instruction minus 2 and continues at `0xF1B010`. It uses one
of the step's 9 instructions. A bad program counter faults before entry, and a
bad R31 faults with nothing changed.

A handler loads D_FLAGS before it changes a flag, adds 2 to the stored address,
and stores D_FLAGS with bit 3 clear and bit 10 set to clear IMASK and the latch
and to restore Z, C and N. It may do that store in the delay slot of its return
jump. Entry forces bank 0, so a handler works in that bank and uses its R31;
code running with REGPAGE set keeps its registers. A DSP
that stops itself inside a handler keeps IMASK set until a zero write to
D_FLAGS, a D_FLAGS store with bit 3 clear by a restarted program, reset or load.
`interrupt_entries` counts 68000 entries only.

A handler on the falling edge writes both transmit words after pair k, and they
are heard in pair k+1. At a rising edge one word of the pair has just been taken
and the other has not, so writing both there splits them across two pairs. A
second write to a word before it is taken replaces the held value, which a
handler that serves a stale latch can do; the next transfer sends the latest
value. This is emulator policy, since TRM rev. 8 page 92 states only the software
restriction. Enable one edge, and set the enable and the latch clear in one store.

### Channel order and transmit width

TRM rev. 8 page 92 calls `0xF1A148` the left transmit word. That is its label on
the I2S interface. The [amended Software Reference V10](https://www.mirari.fr/f3rV?_template=ti-fr) (printed page 79) says that the console's
DAC outputs are swapped. Profile 5 plays the DAC outputs, so `0xF1A148` is heard
on the right and `0xF1A14C` on the left. This is this emulator's reading of the
two documents and is not checked on hardware. Taking the low 16 bits of a
transmit write, so that a sign-extended sample is accepted, applies to profile 5
only.

### Choices made by this emulator

These go beyond the manuals or depart from them. A program meant for hardware
should not rely on any of them.

- The rising edge is at the half period and the falling edge at the full period,
  EVERYWORD latches both, and there is no delay from edge to latch.
- A D_FLAGS store applies at once. The manual warns that a flags write takes
  effect late in the pipeline.
- After a taken jump the stored address is the target minus 2. The manuals do not
  state it.
- R30 is left unchanged. The manuals say the interrupt corrupts it.
- `RESMAC` is accepted directly after `IMULTN`. TRM rev. 8 page 40 allows it and
  the [amended Software Reference V10](https://www.mirari.fr/f3rV?_template=ti-fr) (page 48) allows only `IMACN` there, so a program meant for
  hardware should put an `IMACN` before `RESMAC`.
- Any other instruction inside a multiply-accumulate group faults.
- `IMULTN` in a delay slot faults, so a group cannot continue at a jump target.
- Writing over a transmit word that has not been taken replaces the held value; the next transfer sends the latest value. This is emulator policy, since the manual states only the software restriction.
- D_FLAGS bits other than those listed above are refused.

The [behavior table](#open-cases-and-how-they-are-settled) covers the
instruction cases.

### DSP faults

A DSP fault is reported in the same record as a 68000 fault.
`jw_state.fault_processor` is `JW_PROCESSOR_DSP` for a DSP fault,
`JW_PROCESSOR_GPU` for a GPU fault and `JW_PROCESSOR_68000` otherwise.
`fault_pc` is the address of the instruction, and `fault_opcode` is its word
when `fault_opcode_valid` is set. For a refused interrupt entry, `fault_pc` is
the instruction that would have run next.

| Cause | `fault` | `fault_address` | Opcode valid |
|---|---|---|---|
| BIG_INSTR missing from either half of D_END | `JW_FAULT_STATUS` | `0xF1A10C` | no |
| Program counter odd or outside local RAM | `JW_FAULT_ADDRESS` | the program counter | no |
| `MOVEI` data words outside local RAM | `JW_FAULT_ADDRESS` | the instruction | yes |
| A load or store reaching an address not listed above for it, or a main-DRAM, cartridge or register access that is misaligned (or, for a register, of the wrong width) | `JW_FAULT_ADDRESS` | the data address | yes |
| Store to the cartridge | `JW_FAULT_ADDRESS` | the data address | yes |
| Refused D_MTXC, D_MTXA or D_DIVCTRL value, or a nonzero D_CTRL store | `JW_FAULT_ADDRESS` | the register | yes |
| D_FLAGS store with a bit that is not accepted | `JW_FAULT_ADDRESS` | `0xF1A100` | yes |
| Interrupt entry with R31 - 4 unaligned or outside local RAM | `JW_FAULT_ADDRESS` | R31 - 4 | no |
| `DIV` by zero | `JW_FAULT_DIVIDE_BY_ZERO` | the instruction | yes |
| 16.16 quotient over 32 bits | `JW_FAULT_UNSUPPORTED_OPCODE` | the instruction | yes |
| Opcode 62, reserved condition, nonzero unused field, `NORMI` of 0 | `JW_FAULT_UNSUPPORTED_OPCODE` | the instruction | yes |
| `JR`, `JUMP`, `MOVEI`, `IMULTN`, `MOVE PC` or `MMULT` in a delay slot | `JW_FAULT_UNSUPPORTED_OPCODE` | the instruction | yes |
| `MMULT` width below 3, registers past R31, or after a load or store that [counts](#open-cases-and-how-they-are-settled) | `JW_FAULT_UNSUPPORTED_OPCODE` | the instruction | yes |
| `MMULT` element past the low 4K of local RAM | `JW_FAULT_ADDRESS` | the first such element | yes |
| Broken multiply-accumulate group, or `IMACN` or `RESMAC` outside one | `JW_FAULT_UNSUPPORTED_OPCODE` | the instruction | yes |

The call returns `JW_GUEST_FAULT`. The work step in which the fault occurs
counts, including its 68000 action, but the devices do not tick in it. Earlier
DSP instructions keep their effects and the faulting one changes nothing. The
fault persists until reset or load.

`tests/test_dsp.c` and `tests/test_dsp_ops.c` cover this section. They are
checked against the manuals and this model's own rules, not against hardware.

### Shared RISC core (v0.15)

The DSP interpreter is one `jw_risc` type with a `uint32_t variant` field:
`JW_RISC_DSP` (0) and `JW_RISC_GPU` (1). One interpreter in `src/dsp.c` serves
both instances, and `jw_machine` holds a second `jw_risc gpu` by value beside
the DSP. The GPU instance owns 1024 longs of local RAM from `0xF03000`; its
register route covers the control registers at `0xF02100` and local RAM. The
matrix, modulo and divide registers are not decoded on the GPU.

The shared rules — delay slots, the atomic jump, `MOVEI`, `MMULT` and `IMULTN`
sequences, and the 40-bit accumulator — stay in one implementation. Per-variant
behavior is carried by two 64-row opcode tables and a static variant descriptor.
The static descriptor supplies the local-RAM window, the delay-slot refusal set
(opcode numbers 18, 38, 51, 52, 53 and 54 for the DSP, and 38, 51, 52 and 53
for the GPU), the condition mask, the flag layout and the fault processor. Bank
selection is shared instance state, not a table lookup: `p->imask || !p->regpage
? p->r : p->bank1`. The opcode tables carry declarative flag, register-field and
immediate-rule columns; the shared rows execute through the one switch, and the
GPU's handler column states which rows are shared.

Six opcode numbers name a different instruction on each variant:

| Opcode | DSP | GPU |
|---|---|---|
| 32 | `SUBQMOD` | `SAT8` |
| 33 | `SAT16S` | `SAT16` |
| 42 | `SAT32S` | `LOADP` |
| 48 | `MIRROR` | `STOREP` |
| 62 | none | `SAT24` |
| 63 | `ADDQMOD` | `PACK`/`UNPACK` |

The six GPU rows fault `JW_FAULT_UNSUPPORTED_OPCODE` with `JW_PROCESSOR_GPU` and
change nothing else. The 68000-side GPU register route, the GPU start/stop policy
and the GPU tick are described under [Profile 5 GPU](#profile-5-gpu).

The flag writer is variant-aware. The GPU `G_FLAGS` layout stores Z, C and N in
bits 0–2, IMASK in bit 3, INT_ENA0–4 in bits 4–8, INT_CLR0–4 in bits 9–13,
REGPAGE in bit 14 and DMAEN in bit 15. The seam writer's accepted mask is
`0x7fff`, so a DMAEN write (bit 15) is refused without changing a field; Phase
42 surfaces that refusal as a fault on both sides; see
[Profile 5 GPU](#profile-5-gpu).
The DSP keeps its own accepted mask and its sound enable and latch-clear bits.

#### Placement decision

The shared core stays in `src/dsp.c`. Duplicating the interpreter would let two
behavior tables drift, and the hard rules above are already shared. A
`src/gpu.c` split remains a mechanical refactor if the variant logic outgrows
the file.

The split was revisited at Phase 43's close, after the GPU subset and its bus
landed, against these criteria:

1. GPU-only handlers plus the GPU bus and register decode exceed about 250 lines
   in `src/dsp.c`.
2. More than about three `variant`-conditional paths exist outside the single
   row lookup and dispatch function.
3. `src/dsp.c` exceeds about 900 lines or the shared switch exceeds about 85
   `case` labels.
4. Shared rows fall below about 50% of the 64 opcodes.
5. The GPU needs a different fetch or decode shape that the descriptor cannot
   express.
6. The behavior table can no longer map one table to one file.

Measured before the seam: `src/dsp.c` 625 lines, 71 `case` labels, 6 differing
opcode numbers and 58 shared rows of 64. After the seam it was 861 lines with the
same 71 `case` labels. At Phase 43's close it is 892 lines with 74 `case` labels
and one variant-conditional path outside the row lookup and dispatch (the
variant-aware flags writer). The GPU adds no GPU-only handler code: the six
GPU-only opcodes fault by table, and the GPU bus and register decode live in
`src/devices.c`. Criterion 4 is now met, with 32 shared rows of 64 because the
GPU subset shares only its 32 rows. The other five criteria stay unmet: the file
is below 900 lines, the switch has fewer than 85 `case` labels, one variant path
is below three, the descriptor still expresses the fetch and decode shape, and
one table still maps to one file. The shared switch is unchanged and no second
interpreter exists, so the shared core stays in `src/dsp.c`. A later phase
reconsiders the split if GPU-only handlers are added.

## Profile 5 GPU

Profile 5 runs exactly 32 GPU instructions on the shared RISC core: `MOVEI`,
`MOVEQ`, `MOVE`, `MOVETA`, `MOVEFA`, `ADD`/`ADDC`/`ADDQ`/`ADDQT`, `SUB`/`SUBQ`/`SUBQT`, `CMP`/`CMPQ`, `NEG`, `NOT`, `AND`, `BTST`, `OR`, `XOR`, `SH`, `SHLQ`, `SHRQ`, `RORQ`, `LOADB`, `STOREB`, `JR`/`JUMP` with their
conditions and delay slot, `LOAD` and `STORE` long (a store of 0 to `G_CTRL` is
the stop), `NOP` and `MOVE PC`. Every other opcode faults
`JW_FAULT_UNSUPPORTED_OPCODE` as `JW_PROCESSOR_GPU` and changes nothing but the
fault record. A guest writes a program into GPU local RAM, sets `G_END`, a zero
`G_FLAGS` and a fresh `G_PC`, then writes 1 to `G_CTRL`. The GPU runs before the DSP in the fixed tick and may
stop itself by storing 0 to `G_CTRL`. Results are read from main RAM. This works
with or without a cartridge handoff. Profiles 1 to 4 and 6 cannot start the GPU.
Profiles 2 to 4 and 6 accept and discard a zero `G_CTRL` write as before; profile 1
faults on it.

The GPU manual pages were not re-read while this table was written. A row that
depends on assumption A1, A2, A3 or A4 is labelled policy and names the
assumption and its rationale; no GPU-specific manual page is claimed. A source
row cites the DSP table's page because the shared handler is the same code.

### Registers

The GPU registers are written and read as 32-bit long words. The last column is
what this model does; where it is narrower than the manual, that is emulator
policy.

| Register | Manual access | This emulator |
|---|---|---|
| `G_FLAGS` `0xF02100` | control register read and write | Emulator policy: the GPU loads `flags \| IMASK \| REGPAGE`; a GPU store accepts only Z, C, N, IMASK and REGPAGE (`0x400f`), so INT_ENA0–4, INT_CLR0–4 and DMAEN fault. A store can clear IMASK but not set it. The 68000 may write 0 while the GPU is stopped, which clears the flags, IMASK and REGPAGE; a 68000 read faults. |
| `G_END` `0xF0210C` | write only | Emulator policy: any value is accepted while the GPU is stopped and it is checked when the GPU fetches; `BIG_INSTR` must be set in both halves. |
| `G_PC` `0xF02110` | read and write | Emulator policy: writable while the GPU is stopped only; a read faults because the pipeline value is not modeled. |
| `G_CTRL` `0xF02114` | read and write | Emulator policy: on profile 5 the 68000 may write any 32-bit value while the GPU is stopped; bits outside the documented control set are discarded and the documented control bits are stored and read back. Broad read-back is emulator policy where the manual documents a zero read; `VERSION` reads 2 and a VERSION write is ignored. The 16-bit view faults. A zero long write while the GPU runs is accepted and stops the GPU; a nonzero running write still faults. There is no separate STOP bit — the stop is clearing `GPUGO` (TRM rev. 8 pages 61–62). |
| Local RAM `0xF03000`–`0xF03FFF` | local read and write memory | 16-bit reads and writes at even addresses; an aligned 32-bit read or write inside the window returns or stores the whole long. Offset 0 is the high half and offset 2 the low half; an unaligned or out-of-window long faults. The GPU fetches its program and data here (TRM rev. 8 "External CPU Access"). |
| Local-RAM alias `0xF0B000`–`0xF0BFFF` | — | Emulator policy: a 32-bit write-only view of the same local RAM. |

A 68000 access the table does not allow faults the 68000 instruction and changes
nothing but the fault record.

### Memory the GPU reaches

| Target | GPU loads and stores |
|---|---|
| Local RAM `0xF03000`–`0xF03FFF` | `LOAD` and `STORE` long; emulator policy ignores the low two address bits, so every width reads or writes the aligned long. |
| Main DRAM `0x000000`–`0x1FFFFF` | Long reads and writes on a long boundary. No mirrors. |
| Cartridge `0x800000`–`0x9FFFFF`, with a handoff | Long reads; a store faults. |
| `G_FLAGS` | Long load and store. |
| `G_CTRL` | Long store of 0, which stops the GPU. |
| `G_MTXC` `0xF02104`, `G_MTXA` `0xF02108`, `G_HIDATA` `0xF02118`, `G_REMAIN` `0xF0211C`, and the DSP block | Refused: a load or store faults the GPU. |

Everything else, the wave table ROM, TOM, the joystick ports and every other
register among them, faults.

### Instructions

The GPU executes exactly these 32 rows through the one shared switch. The word
uses the DSP's 16-bit split: the opcode in bits 15–10, a first field in bits 9–5
and a second field in bits 4–0. `Rs` and `Ra` are named by the first field, `Rd`
by the second; `n` is the first field read as a number. Z and N come from the
32-bit result unless stated.

| Opcode | Syntax | Effect | Flags | Basis |
|---|---|---|---|---|
| 0 | `ADD Rs,Rd` | Rd + Rs | Z, N, C carry | A4 policy: shared DSP handler; DSP table cites TRM 100, GPU page not re-read |
| 1 | `ADDC Rs,Rd` | Rd + Rs + C | Z, N, C carry | A4 policy: shared DSP handler; DSP table cites TRM 100, GPU page not re-read |
| 2 | `ADDQ n,Rd` | Rd + n, n from 1 to 32 | Z, N, C carry | A4 policy: shared DSP handler; DSP table cites TRM 101, GPU page not re-read |
| 3 | `ADDQT n,Rd` | as `ADDQ` | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 101, GPU page not re-read |
| 4 | `SUB Rs,Rd` | Rd - Rs | Z, N, C borrow | A4 policy: shared DSP handler; DSP table cites TRM 107, GPU page not re-read |
| 6 | `SUBQ n,Rd` | Rd - n, n from 1 to 32 | Z, N, C borrow | A4 policy: shared DSP handler; DSP table cites TRM 108, GPU page not re-read |
| 7 | `SUBQT n,Rd` | as `SUBQ` | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 108, GPU page not re-read |
| 8 | `NEG Rd` | 0 - Rd | Z, N, C borrow | A4 policy: shared DSP handler; DSP table cites TRM 105, GPU page not re-read |
| 9 | `AND Rs,Rd` | Rd and Rs | Z, N, C | A4 policy: shared DSP handler; DSP table cites TRM 101 and V10 91, GPU page not re-read |
| 10 | `OR Rs,Rd` | Rd or Rs | Z, N, C | A4 policy: shared DSP handler; DSP table cites TRM 105 and V10 98, GPU page not re-read |
| 12 | `NOT Rd` | complement of Rd | Z, N, C | A4 policy: shared DSP handler; DSP table cites TRM 105 and V10 98, GPU page not re-read |
| 11 | `XOR Rs,Rd` | Rd xor Rs | Z, N, C | A4 policy: shared DSP handler; DSP table cites TRM 108 and V10 104, GPU page not re-read |
| 13 | `BTST n,Rd` | tests bit n (0 to 31); Rd unchanged | Z (bit clear), N, C | A4 policy: shared DSP handler; DSP table cites TRM 101 and V10 92, GPU page not re-read |
| 23 | `SH Rs,Rd` | logical shift by the signed count in Rs, positive to the right | Z, N, C (bit 0 going right, bit 31 going left) | A4 policy: shared DSP handler; DSP table cites TRM 106, GPU page not re-read |
| 24 | `SHLQ n,Rd` | left by n from 1 to 32; the field holds 32 - n | Z, N, C (old bit 31) | A4 policy: shared DSP handler; DSP table cites TRM 107, GPU page not re-read |
| 25 | `SHRQ n,Rd` | logical right by n | Z, N, C (old bit 0) | A4 policy: shared DSP handler; DSP table cites TRM 107, GPU page not re-read |
| 29 | `RORQ n,Rd` | rotate right by n | Z, N, C (old bit 31) | A4 policy: shared DSP handler; DSP table cites TRM 106, GPU page not re-read |
| 30 | `CMP Rs,Rd` | Rd - Rs; Rd unchanged | Z, N, C borrow | A4 policy: shared DSP handler; DSP table cites TRM 102, GPU page not re-read |
| 31 | `CMPQ n,Rd` | Rd - n, n from -16 to 15; Rd unchanged | Z, N, C borrow | A4 policy: shared DSP handler; DSP table cites TRM 102, GPU page not re-read |
| 34 | `MOVE Rs,Rd` | Rs to Rd | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 104, GPU page not re-read |
| 35 | `MOVEQ n,Rd` | n from 0 to 31 | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 104, GPU page not re-read |
| 36 | `MOVETA Rs,Rd` | Rs to Rd of the other bank | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 104, GPU page not re-read |
| 37 | `MOVEFA Rs,Rd` | Rs of the other bank to Rd | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 104, GPU page not re-read |
| 38 | `MOVEI #n,Rd` | the next two words, low word first | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 104 and 110, GPU page not re-read |
| 39 | `LOADB (Ra),Rd` | byte at Ra; local RAM reads the aligned long | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 37, 98 and 103, GPU page not re-read |
| 41 | `LOAD (Ra),Rd` | long at Ra | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 103, GPU page not re-read |
| 45 | `STOREB Rd,(Ra)` | low byte of Rd to Ra; local RAM writes Rd to the aligned long | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 37, 98 and 107, GPU page not re-read |
| 47 | `STORE Rd,(Ra)` | Rd to the long at Ra | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 107, GPU page not re-read |
| 51 | `MOVE PC,Rd` | address of this instruction | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 104, GPU page not re-read |
| 52 | `JUMP cc,(Ra)` | jump to the address in Ra | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 39–41 and 103, GPU page not re-read |
| 53 | `JR cc,offset` | relative jump | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 39–41 and 103, GPU page not re-read |
| 57 | `NOP` | nothing | unchanged | A4 policy: shared DSP handler; DSP table cites TRM 105, GPU page not re-read |

### Not supported

| Surface | This emulator |
|---|---|
| The other 32 opcode numbers | Fault `JW_FAULT_UNSUPPORTED_OPCODE` as `JW_PROCESSOR_GPU`; nothing else changes. |
| GPU-only opcodes `SAT8`, `SAT16`, `SAT24`, `PACK`/`UNPACK`, `LOADP`, `STOREP` (32, 33, 42, 48, 62, 63) | Included in the 32; each faults as the GPU. |
| GPU interrupts | Not modeled; a `G_FLAGS` store of INT_ENA or INT_CLR faults. |
| GPU single-step execution | Not executed; `SINGLE_STEP` and `SINGLE_GO` are stored and readable but execute nothing. |
| Blitter execution | Not modeled. |
| External-RAM execution | Not modeled; the GPU fetches only its local RAM. |
| Matrix and divide registers | Refused from the GPU; `MMULT` (54) and `DIV` (21) are outside the subset and fault by table. |

### Policy and open cases

The manuals leave these open or the model chooses a narrower contract. None is
checked on hardware, and a program meant for hardware should not rely on any of
them.

| Case | This model |
|---|---|
| Reset values | Policy: registers, flags, local RAM and the control state are zero; the variant tag is set. |
| `G_END` and BIG_INSTR | Policy: a start with `BIG_INSTR` missing from either half faults `JW_FAULT_STATUS` at `G_END`. |
| PC and stop rules | Policy: a start without a fresh `G_PC` faults `JW_FAULT_STATUS` at `G_PC`; a stop is immediate, clears `GPUGO`, `G_PC` and the fresh-`G_PC` flag, and drops a pending jump. |
| `G_CTRL` read-back | Policy: every documented control bit reads back the stored written value, including the strobe and status bits the manual documents as zero, with `VERSION` read-only 2. A GPU self-stop does not clear the stored control bits; the read uses the live `GO` for bit 0, so a stale stored `GO` cannot reappear. |
| Single-step | Policy: `SINGLE_STEP` and `SINGLE_GO` are stored and readable but execute nothing; no stepping engine runs. |
| Interrupt and bus bits | Policy: `CPUINT`, `GPUINT0`, `INT_LAT0`–`INT_LAT4` and `BUS_HOG` are stored and readable only; no interrupt is raised and no bus arbitration or timing effect is modeled. |
| Accepted widths | Policy: registers are long words; local RAM is long-aligned at every width; main DRAM is long; the 32-bit alias is write-only. |
| Local-RAM low bits and half order | Policy: the low two address bits are ignored; offset 0 is the high half and offset 2 the low half, the order `BIG_INSTR` fetches. |
| Undefined flags | Policy: an opcode whose flags the manual leaves undefined is outside the subset and faults, except where a named instruction row resolves them (for example `AND`, `OR`, `XOR`, `NOT` and `BTST` use the V10 rule; see the instruction table and the DSP open-cases table). |
| `DMAEN` refusal | Policy: a `G_FLAGS` store of DMAEN (0x8000) or an INT_ENA/INT_CLR bit faults; the accepted mask is `0x400f`. |
| 68000 access rules | Policy: the 68000 reads and writes local RAM, writes 0 to `G_FLAGS` and any 32-bit value to `G_CTRL` while stopped, and a zero long write to `G_CTRL` while the GPU runs, which stops the GPU; every other access faults. |
| Quick field 0 in `ADDQ`, `SUBQ`, `ADDQT`, `SUBQT` | Policy: 32. |
| `CMPQ` with a negative field | A3 policy: the field is sign-extended and C is the unsigned borrow after sign extension (`n > Rd`), not a signed comparison; use N for the signed relation. The GPU page was not re-read. |
| Delay-slot set | A2 policy: `MOVEI` (38), `MOVE PC` (51), `JUMP` (52) and `JR` (53) may not run in a delay slot; the MAC and `MMULT` entries of the manual's list are outside the subset and fault by table. The GPU page was not re-read. |
| Condition set | A1 policy: the DSP's conditions — 0, 1, 2, 4, 5, 6, 8, 9, 10, 20, 21, 22, 24, 25, 26 and 31; every reserved code faults. The GPU page was not re-read. |
| `NOP` fields | Policy: a nonzero unused field faults `JW_FAULT_UNSUPPORTED_OPCODE`. |
| `MOVEI` extension fault | Policy: data words outside local RAM fault `JW_FAULT_ADDRESS` at the instruction, with the opcode valid. |
| Matrix and divide refusal | Policy: the GPU cannot reach the matrix, modulo or divide registers; `MMULT` and `DIV` fault by table. |
| Cartridge rules | Policy: with a handoff the GPU reads the cartridge; a store faults. |
| Quantum and tick order | Policy: up to 9 GPU instructions per work step, after the 68000 action and before the DSP. |
| Instruction basis | A4 policy: each instruction row's basis is the shared DSP handler and the DSP table's cited page; the GPU manual pages were not re-read while this table was written. |

### GPU faults

A GPU fault is reported in the same record as a 68000 or DSP fault, with
`jw_state.fault_processor` set to `JW_PROCESSOR_GPU`. `fault_pc` is the address of
the instruction, and `fault_opcode` is its word when `fault_opcode_valid` is set.

| Cause | `fault` | `fault_address` | Opcode valid |
|---|---|---|---|
| BIG_INSTR missing from either half of `G_END` | `JW_FAULT_STATUS` | `0xF0210C` | no |
| Start without a fresh `G_PC` | `JW_FAULT_STATUS` | `0xF02110` | no |
| Program counter odd or outside local RAM | `JW_FAULT_ADDRESS` | the program counter | no |
| `MOVEI` data words outside local RAM | `JW_FAULT_ADDRESS` | the instruction | yes |
| A load or store to an address not listed above, a cartridge store, or a misaligned or wrong-width access | `JW_FAULT_ADDRESS` | the data address | yes |
| Refused `G_FLAGS` value, or a GPU-side nonzero `G_CTRL` store | `JW_FAULT_ADDRESS` | the register | yes |
| An opcode outside the 32-row subset, a reserved condition, a nonzero unused field | `JW_FAULT_UNSUPPORTED_OPCODE` | the instruction | yes |
| `MOVEI`, `MOVE PC`, `JUMP` or `JR` in a delay slot | `JW_FAULT_UNSUPPORTED_OPCODE` | the instruction | yes |

The call returns `JW_GUEST_FAULT`. The work step in which the fault occurs
counts, including its 68000 action, but the devices do not tick in it. Earlier
GPU instructions keep their effects and the faulting one changes nothing. The
fault persists until reset or load.

There is no call to inspect GPU registers: a guest copies its results to main
RAM, where `jw_machine_read_ram` can read them. `tests/test_gpu_ops.c`,
`tests/test_gpu.c` and `tests/test_risc_seam.c` cover this section.

## Profile 6 policy boot

Select profile 6 with `JW_PROFILE_RAW_CARTRIDGE` or the headless `--profile 6`
route. `jw_profile_query` returns the name `jaggywar-raw-cartridge-policy-boot`.
It is a policy boot: the emulator chooses the entry state and executes no boot
ROM.

### Admission

`jw_machine_load` takes one
raw cartridge image of up to 2 MiB
in big-endian byte order, with no envelope. It applies these checks in order,
before any mutation:

1. NULL machine or data: `invalid_argument`.
2. Size above the queried `max_content_bytes`: `limit_exceeded`, without reading
   the data.
3. A JGD1, JWH1, JWH2, ELF or ZIP (`PK`) magic: `unsupported_format`.
4. Shorter than the entry offset (`$2000`) plus one word: `malformed_content`.

A refusal changes nothing. An accepted load copies the image into storage the
instance allocated at create, then resets the machine. The caller's bytes may be
changed or released after the call, and must not overlap the instance.

### Cartridge map

The image is mapped read-only at `$800000`. Instruction fetches and operand
reads succeed inside the admitted length, except that RTS and RTE pop from RAM
only, and a word or long access must be even. Otherwise, a read past the
admitted length, or an instruction's write to the image, faults
`JW_FAULT_ADDRESS`. An exception or interrupt that cannot push its frame or
fetch its handler faults `JW_FAULT_EXCEPTION_DELIVERY` instead.

### Entry state

Load and reset install PC `$802000`, supervisor stack pointer `$1FFFFC` and SR
`$2700`. D0-D7, A0-A6 and the user stack pointer are zero, RAM is cleared (so the
vector table is zeroed), devices hold their reset defaults, the synthetic PIT is
present and there is no handoff. The
[policy boot contract](policy-boot.md#the-policy-entry-state) labels each value
and names the rejected alternative.

The partial 68000 decodes the set that profile 4 accepts, with its exceptions and
user mode. Exception and interrupt frames are pushed to and popped from RAM,
while a handler or a return address may be in RAM or in the image. No profile 5
path is present: no TOM time base, DSP, GPU, cartridge EEPROM or group-0
address-error frame.

### Query

`jw_profile_query` reports `max_content_bytes` 2 MiB, `max_payload_bytes` 0 and
an `allocation_bytes` that totals the machine and its 2 MiB cartridge buffer.
Admission, execution, input and audio are available. `video_available` and both
maximum video dimensions are 0, and there are no media or snapshots.

### Not claimed

Profile 6 does not claim retail boot, firmware, the console's startup handover,
object-list video, persistent media, snapshots, JGD1, JWH, ELF or ZIP content,
an SDL host or libretro route, or any title, playable or compatibility result.
The private probe ended as insufficient evidence; see the
[probe report](policy-boot-probe.md).

## Operation postconditions

| Operation | Success | Refusal/failure |
|---|---|---|
| `jw_profile_query` | Fills profile; name points to library static storage | NULL out is invalid; other errors zero the complete output |
| `jw_machine_create` | Publishes one empty caller-owned machine | NULL config/out invalid; unsupported API/profile refused; allocation failure reported; supplied out becomes NULL |
| `jw_machine_destroy` | Releases the machine; NULL is a no-op | Non-live pointers or double destruction violate caller preconditions |
| `jw_machine_reset` | Zeros arena and progress; retains/restores admitted payload and entry/stack when present | NULL is invalid; no other failure |
| `jw_machine_load` | Copies admitted payload and replaces/reset state | All refusals preserve the complete old state; [exact format and status precedence](direct-load.md) |
| `jw_machine_inspect` | Copies state; returns no borrowed internal storage | NULL pointers invalid; supplied out is zeroed before refusal |
| `jw_machine_read_ram` | Copies at most 256 RAM bytes; no MMIO or internal pointers | Invalid extent/pointers clear copied count, leave destination/state unchanged; NULL destination only with count zero |
| `jw_status_string` | Static status text | Unknown numeric status safely returns `unknown_status` |
| `jw_machine_advance` | Runs bounded supported instructions; loaded zero-work is OK/NO_WORK | Required NULL pointers, budget above 1000000, invalid pad bits, then empty content checked in that order; invalid calls preserve state with zero work. A later guest/device fault may return complete output produced earlier in the call; the fault status remains authoritative and the failed device event publishes no partial output |
| `jw_machine_media_import` | Replaces the 64 save words from 128 bytes | In order: NULL machine, unknown kind or NULL/nonzero span invalid; cartridge-content kind or a profile other than 5 UNSUPPORTED; no loaded content NOT_READY; size other than 128 MALFORMED_CONTENT. A refusal changes nothing |
| `jw_machine_media_export` | Writes the 128-byte save and a written count of 128 | In order: NULL count/machine, unknown kind or NULL/nonzero capacity invalid; cartridge-content kind or a profile other than 5 UNSUPPORTED; no loaded content NOT_READY; capacity below 128 LIMIT_EXCEEDED. A refusal leaves the destination unchanged and a valid written count zero |
| `jw_machine_snapshot_import` | No snapshot format is implemented | Valid span returns UNSUPPORTED; NULL machine or NULL/nonzero span invalid; no parsing/mutation |
| `jw_machine_snapshot_export` | No output is produced | Valid call returns UNSUPPORTED and zero written count; NULL count/machine or NULL/nonzero capacity invalid; destination unchanged |

Reset of an empty machine remains empty. Query/inspection do not mutate it.
Load input must be disjoint from the machine allocation and readable for its
claimed size. Accepted payload bytes are copied, never borrowed after return.
An allocation-failure seam exists only in a separate test library; production has
no mutable global machine state, fault switches or public allocator injection.

Visibility, publication, protected content, paid services and physical
testing retain the project owner's existing decision boundaries.

## Work, input and output

A diagnostic scheduler step is a project-defined unit, not a CPU cycle, Jaguar
clock, frame or wall-time interval. Each step commits an eligible IRQ entry,
otherwise one instruction, or while stopped an idle tick when a configured TOM
timer (`pit0 != 0`), active video or serial-audio mode or a running GPU or DSP can
progress, runs a running [profile 5 GPU](#profile-5-gpu), then a running
[profile 5 DSP](#profile-5-dsp), and then advances virtual devices by one tick. Timer progress does not require its interrupt source
to be enabled. STOP returns WAITING only when another step is requested and there
is no eligible interrupt and none of those devices can progress.
Reaching the requested bound reports BUDGET. Loaded zero-work always returns NO_WORK, even at
a counter limit or after a guest fault. Whole-request headroom is conservatively
reserved in every cumulative counter before execution: insufficient headroom is
LIMIT_EXCEEDED with no mutation. Counters never wrap.

D0–D7 start zero, SR is 0x2700, PC/SP come from the direct-load envelope; profile 6
installs its [policy entry values](#profile-6-policy-boot) instead. Supported
forms are NOP, MOVEQ, MOVE.W/L immediate to abs.l, MOVE.W/L abs.l to Dn, MOVE.L Dn
to abs.l, ADDQ.W/L Dn, CMPI.W/L Dn, BRA/BNE byte/word and supervisor STOP. No other
addressing modes or instructions are implied. RTE and the selected TOM timer IRQ are available; see the
[precise register/frame/tick policy](diagnostic.md#tom-timer-interrupt-and-return-variant). Status must remain non-trace, and supervisor on profiles 1 to 3.
In profiles 2 and 3, STOP and MOVE to SR ignore the unused SR bits and store
them as zero, as the 68000 does; a value that sets T or clears S faults with
`JW_FAULT_STATUS`. The diagnostic profile still faults on unused SR bits in
STOP. RTE refuses a restored value with T or an unused bit in every profile, and
with a clear S in profiles 1 to 3. Profiles 4, 5 and 6 have a user mode, so a
clear S is valid there and T still faults. Architectural semantics follow the linked
[Motorola reference](https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf).

Profiles 2 and 3 implement a partial 68000. In addition to the forms above they
accept exactly the forms below, and every other encoding faults with
`JW_FAULT_UNSUPPORTED_OPCODE`. Profile 4 accepts the same forms and, in the last
eight lines of the list (from `trap`), the forms profiles 2 and 3 do not take; there the
encodings that are illegal, line-A or line-F raise exceptions instead of faulting
(see [Profile 4](#profile-4-guest-visible-exceptions)). The list is generated by
`jw-test-opcode-classes --statement forms` from the tables the decoder is checked
against and compared with this text by a required test. Each line is one
instruction and size (a trailing b, w or l); a branch ending in s takes a byte
displacement and one ending in w a word displacement. `#imm` is an immediate,
`abs` an absolute address, `d16` a signed displacement and `d8(An,Xn)` the
indexed mode. The operand forms after the colon are source,destination pairs.

<!-- jw:cpu-forms:begin -->
- `addal`: An,An; Dn,An; #imm,An
- `addil`: #imm,Dn
- `addiw`: #imm,Dn
- `addl`: (An),Dn; An,Dn; Dn,Dn; d16(An),Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `addql`: #imm,An; #imm,abs.l; #q,(An); #q,(An)+; #q,-(An); #q,d16(An); #q,d8(An,Xn); #q,abs.w; #imm,Dn
- `addw`: Dn,Dn; d16(An),Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `andil`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `andl`: Dn,Dn; d16(An),Dn; (An),Dn; (An)+,Dn; -(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `asrl`: #imm,Dn; Dn,Dn
- `bccs`
- `bcss`
- `bgts`
- `blss`
- `bnes`
- `bpls`
- `bras`
- `braw`
- `btst`: #imm,Dn; Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; Dn,d16(PC); Dn,d8(PC,Xn); Dn,#imm; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L; #imm,d16(PC); #imm,d8(PC,Xn)
- `clrl`: -(An); d16(An); Dn; (An); (An)+; d8(An,Xn); abs.w; abs.l
- `clrw`: Dn; d16(An); -(An); (An); (An)+; d8(An,Xn); abs.w; abs.l
- `cmpal`: An,An
- `cmpil`: #imm,Dn; #imm,(An)
- `cmpiw`: #imm,Dn; #imm,d16(An)
- `cmpl`: An,Dn; d16(An),Dn; #imm,Dn
- `dbf`: Dn,label
- `divuw`: Dn,Dn; #imm,Dn
- `jsr`: (An); abs.l; d16(PC)
- `lea`: abs.l,An; d16(An),An; d8(An,Xn),An; d16(PC),An; (An),An; abs.w,An; d8(PC,Xn),An
- `lsll`: #imm,Dn; Dn,Dn
- `lsrl`: #imm,Dn; Dn,Dn
- `moveal`: An,An; Dn,An; d16(An),An; d16(PC),An; d8(An,Xn),An; -(An),An; abs.w,An; abs.l,An; d8(PC,Xn),An; #imm,An; (An),An; (An)+,An
- `moveaw`: #imm,An; Dn,An; An,An; (An),An; (An)+,An; -(An),An; d16(An),An; d8(An,Xn),An; abs.w,An; abs.l,An; d16(PC),An; d8(PC,Xn),An
- `moveb`: d16(An),(An)+; Dn,d16(An); d8(PC,Xn),Dn; -(An),Dn; d16(An),Dn; Dn,abs.w; Dn,abs.l; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,abs.w; #imm,abs.l; abs.w,Dn; abs.l,Dn; d16(PC),Dn; d8(An,Xn),Dn; (An)+,(An)+; Dn,Dn; (An),Dn; (An)+,Dn; #imm,Dn; Dn,(An); Dn,(An)+
- `movel`: #imm,Dn; #imm,abs.l; (An)+,Dn; (An),Dn; An,(An)+; An,-(An); An,Dn; An,d16(An); Dn,(An); Dn,-(An); Dn,Dn; Dn,abs.l; Dn,d16(An); d16(An),Dn; d16(An),d16(An); (An)+,abs.w; #imm,d16(An); d16(An),-(An); Dn,abs.w; An,abs.w; An,abs.l; #imm,(An); #imm,-(An); #imm,abs.w; (An)+,(An)+; -(An),Dn; d8(An,Xn),Dn; abs.w,Dn; d8(PC,Xn),Dn; #imm,(An)+; An,(An); d16(PC),Dn; Dn,(An)+; abs.l,Dn; (An)+,d16(An); (An)+,abs.l
- `moveml`: (An)+,list; list,-(An); d16(An),regs; regs,d16(An)
- `moveq`: #imm,Dn
- `movew`: #imm,SR; Dn,(An)+; Dn,Dn; Dn,abs.l; d16(An),Dn; Dn,d16(An); (An)+,(An)+; -(An),(An)+; #imm,d16(An); Dn,abs.w; An,abs.w; An,abs.l; #imm,(An); #imm,(An)+; #imm,-(An); #imm,abs.w; An,Dn; -(An),Dn; d8(An,Xn),Dn; abs.w,Dn; d16(PC),Dn; d8(PC,Xn),Dn; (An),Dn; (An)+,Dn; #imm,Dn; Dn,(An); #imm,abs.l; abs.l,Dn; Dn,CCR; (An),CCR; (An)+,CCR; -(An),CCR; d16(An),CCR; d8(An,Xn),CCR; abs.W,CCR; abs.L,CCR; d16(PC),CCR; d8(PC,Xn),CCR; #imm,CCR; Dn,-(An)
- `muluw`: Dn,Dn; d16(An),Dn; #imm,Dn
- `negb`: Dn
- `negl`: Dn
- `nop`
- `notb`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `pea`: abs.w; abs.l; d16(An); d16(PC); (An)
- `rts`
- `stop`: #imm
- `subal`: An,An; Dn,An
- `subiw`: #imm,Dn
- `subl`: An,Dn; Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `subql`: #imm,An; #imm,Dn; #q,(An); #q,(An)+; #q,-(An); #q,d16(An); #q,d8(An,Xn); #q,abs.w; #q,abs.l
- `swap`: Dn
- `tstb`: Dn; (An); (An)+; d16(An); -(An); d8(An,Xn); abs.w; abs.l
- `tstw`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.w; abs.l
- `cmpb`: (An)+,Dn; #imm,Dn
- `subw`: (An)+,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `cmpw`: #imm,Dn; Dn,Dn; An,Dn; d16(An),Dn
- `movemw`: regs,-(An); d16(An),regs; regs,d16(An)
- `clrb`: d16(An); Dn; (An); (An)+; -(An); d8(An,Xn); abs.w; abs.l
- `addqb`: #q,Dn; #q,(An); #q,(An)+; #q,-(An); #q,d16(An); #q,d8(An,Xn); #q,abs.w; #q,abs.l
- `addqw`: #q,(An); #q,(An)+; #q,-(An); #q,d8(An,Xn); #q,abs.w; #q,abs.l; #q,d16(An); #q,An; #imm,Dn
- `subqb`: #q,(An); #q,(An)+; #q,-(An); #q,d16(An); #q,d8(An,Xn); #q,abs.w; #q,abs.l; #q,Dn
- `subqw`: #q,(An); #q,(An)+; #q,-(An); #q,d8(An,Xn); #q,abs.w; #q,abs.l; #q,d16(An); #imm,Dn
- `bmis`
- `cmpmb`: (An)+,(An)+
- `tstl`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.w; abs.l
- `subb`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; d16(An),Dn
- `addb`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `addaw`: #imm,An
- `andiw`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `bhis`
- `beqs`
- `bges`
- `blts`
- `bles`
- `bhiw`
- `blsw`
- `bccw`
- `bcsw`
- `beqw`
- `bgew`
- `bltw`
- `bgtw`
- `blew`
- `bnew`
- `bra`
- `bne`
- `rte`
- `extw`: Dn
- `extl`: Dn
- `addxb`: Dn,Dn; -(An),-(An)
- `addxw`: Dn,Dn; -(An),-(An)
- `addxl`: Dn,Dn; -(An),-(An)
- `subxb`: Dn,Dn; -(An),-(An)
- `subxw`: Dn,Dn; -(An),-(An)
- `subxl`: Dn,Dn; -(An),-(An)
- `abcd`: Dn,Dn; -(An),-(An)
- `sbcd`: Dn,Dn; -(An),-(An)
- `exg`: Dn,Dn; An,An; Dn,An
- `movepw`: d16(An),Dn; Dn,d16(An)
- `movepl`: d16(An),Dn; Dn,d16(An)
- `link`: An,#d16
- `unlk`: An
- `bsrs`
- `bsrw`
- `rtr`
- `andib`: #imm,CCR; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `orib`: #imm,CCR; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `eorib`: #imm,CCR; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `orb`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `orw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `oriw`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `orl`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `oril`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `eorb`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `eorw`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `eoriw`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `eorl`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `eoril`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `andb`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `andw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `notw`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `notl`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `divsw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn
- `negxb`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `negxw`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `negxl`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `nbcd`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `scc`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `bchg`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `bclr`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `bset`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `jmp`: (An); d16(An); d8(An,Xn); abs.W; abs.L; d16(PC); d8(PC,Xn)
- `mulsw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn
- `aslb`: #imm,Dn; Dn,Dn
- `aslw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `asll`: #imm,Dn; Dn,Dn
- `asrb`: #imm,Dn; Dn,Dn
- `asrw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `lslb`: #imm,Dn; Dn,Dn
- `lslw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `lsrb`: #imm,Dn; Dn,Dn
- `lsrw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `rolb`: #imm,Dn; Dn,Dn
- `rolw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `roll`: #imm,Dn; Dn,Dn
- `rorb`: #imm,Dn; Dn,Dn
- `rorw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `rorl`: #imm,Dn; Dn,Dn
- `roxlb`: #imm,Dn; Dn,Dn
- `roxlw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `roxll`: #imm,Dn; Dn,Dn
- `roxrb`: #imm,Dn; Dn,Dn
- `roxrw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `roxrl`: #imm,Dn; Dn,Dn
- `tas`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `trapv`
- `bplw`
- `bmiw`
- `trap`: #n
- `chkw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.w,Dn; abs.l,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn
- `movesr`: SR,Dn; SR,(An); SR,(An)+; SR,-(An); SR,d16(An); SR,d8(An,Xn); SR,abs.w; SR,abs.l
- `movetosr`: Dn,SR; (An),SR; (An)+,SR; -(An),SR; d16(An),SR; d8(An,Xn),SR; abs.w,SR; abs.l,SR; d16(PC),SR; d8(PC,Xn),SR
- `moveusp`: An,USP; USP,An
- `andi`: #imm,SR
- `ori`: #imm,SR
- `eori`: #imm,SR
<!-- jw:cpu-forms:end -->

A7 is an ordinary operand wherever An appears in the LEA, MOVEA, MOVEM, JSR,
CLR.L, add, subtract and compare forms above, in `d16(An)` to `(An)+` (MOVE.B),
in `d16(An)` to Dn and Dn to `(An)+` (MOVE.W), and in every MOVE.L form except
Dn to `(An)+`. Its value lives in `sp`, and a byte step on A7 is two. The other
older MOVE forms stay limited to A0 through A6. Byte MMIO remains unsupported.

The signed branches use N, Z and V and preserve the condition codes. The
required CPU check exercises both displacement widths and directions using
the Motorola condition table. It also tests a direct-loaded compare-and-branch
guest, with a reversed comparison as a failure control.

Eight byte-displacement comparisons come from the
[pinned SingleStepTests Bcc corpus](https://github.com/SingleStepTests/m68000/blob/64b253116a3de04aaac4346c43680960dc9b67e5/v1/Bcc.json.bin)
with SHA-256 `1f3df93507e9be800d8cced3d7f9f59d2b562e3f23b46badc23b5bb459383ed9`.
The test retains the branch opcode, incoming CCR, relative next PC and
zero-based record index. The MIT notice is in `tests/SingleStepTests-MIT.txt`.
These are MAME-generated comparisons of instruction semantics. They do not
qualify physical CPU, prefetch or Jaguar bus timing.

Byte RAM may be odd. Data-register results keep the bits outside the operation
size. MOVE, AND, ANDI, NOT, CLR, SWAP, TST, MULU and DIVU preserve X, set N/Z
from the operand or result (the quotient for DIVU) and clear V/C. ADD, ADDI,
ADDQ, SUB, SUBQ and NEG set X from carry or borrow; CMP, CMPA and CMPI preserve
X. Shifts put the last bit shifted out in C and X and clear V. BTST changes only
Z. LEA accepts the control addressing modes and computes a wrapping 32-bit
address without dereferencing it or changing flags; an absolute short address is
sign-extended, a PC-relative base is the address of the extension word, and an
inaccessible result faults only on later access. MOVEA, ADDA, SUBA and
ADDQ/SUBQ to An preserve CCR. DBRA preserves all flags and upper Dn, decrements
its low word and branches unless that word becomes FFFF; its signed displacement
is relative to opcode+2.

On profiles 1 to 3, DIVU.W with a zero divisor faults with
`JW_FAULT_DIVIDE_BY_ZERO`. No state changes, the fault address is the instruction
address and no 68000 exception is taken; [profile 4](#profile-4-guest-visible-exceptions)
takes the divide-by-zero exception instead. A quotient above FFFF leaves the destination unchanged, sets N and V,
clears Z and C and keeps X. Motorola leaves N and Z undefined there; they
follow the corpus described below.

The forms added for profiles 2 and 3 validate complete extensions, operand
accesses and the successor PC before committing the candidate state and a bounded list of up to
16 writes, applied together. Multiple-register transfers, PEA, JSR, RTS, CLR (all
sizes) and ADDQ.L to abs.L reach RAM only. TST reads its memory operand through
the device bus, so it may read a readable device register, and writes nothing. Failed instructions also preserve input, EA
increments, device state and work counters; only documented fault metadata
changes.

The CPU check compares single instructions with a committed slice,
`tests/data/m68000-slice.bin` (SHA-256
`ceed8abf62bb5d4cc68058e2145e1250d7f0f4f2efc6687a3154eb7032596d01`), extracted
from the
[SingleStepTests m68000 corpus](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5/v1)
at commit `64b253116a3de04aaac4346c43680960dc9b67e5`. It holds 39 families and
6658 compared cases: 200 per family, except where fewer are usable: ADD.w 132,
BTST 40, CMP.w 28, DBcc 72, MOVE.b 51, MOVE.w 113, MOVEA.w 34, MOVEtoSR 6 and
PEA 182. Cases are left out when their addressing mode is not listed, when STOP
or MOVE to SR starts in user mode (privilege), when they raise an address error,
when the written status sets T or clears S, or when they divide by zero.

Slices are additive and immutable: a later slice never changes an earlier one.
The first addition is `tests/data/m68000-breadth-1.bin` (SHA-256
`64d4024b373e9c9cadeb1cb6b3d4009d88e908722cf6ef0fe86343cf449a83f7`) from the
same upstream commit. It holds two families, EXT.w and EXT.l, with 200 compared
cases each. The slice is written by the same script with `--set tracer`; the
harness binds each slice to its own pinned table by order.

The second addition is `tests/data/m68000-breadth-2.bin` (SHA-256
`be98d72a41ccc2da89a7f4c114d0773b59c103999831512311b7252bc3f74e22`) from the
same upstream commit, written with `--set stack`. It holds 18 families with 200
compared cases each, 3,600 in all: ADDX and SUBX in byte, word and long size
(register and predecrement pairs), ABCD, SBCD, EXG, MOVEP in word and long
size, LINK, UNLK (file name UNLINK), BSR, RTR and ANDI, ORI and EORI to CCR.
The only case left out is a raised address error: ADDX.w 817, ADDX.l 829,
SUBX.w 854, SUBX.l 827, UNLINK 1,115, BSR 1,271 and RTR 1,215 cases; every
other reason (addressing mode not listed, privilege, written status, divide by
zero) removes none in these families. The cases are MAME-generated and
MIT-licensed (`tests/SingleStepTests-MIT.txt`) like the other slices.

The third addition is `tests/data/m68000-breadth-3.bin` (SHA-256
`cfd51263e8c9a0c6f3c25e1b4bdeb4dc7e8f9a80b5496f7ca142bc14e57a5e2e`) from the
same upstream commit, written with `--set ea`. It holds 13 families with 200
compared cases each, 2,600 in all: OR, EOR and AND in byte, word and long size
and NOT in each size, each with its immediate-to-effective-address form (ORI,
EORI, ANDI), and DIVS. Every pair is one effective-address mode of one form
(11 data modes, 7 memory-alterable modes or 8 data-alterable modes as the manual
allows) and its compared count is pinned. AND.l+ and NOT.b+ read the AND.l and
NOT.b source files again and leave out the pairs the first slice already lists
(AND.L to Dn from Dn and d16(An), ANDI.L to Dn, NOT.B Dn), so no case is counted
twice. Cases left out are raised address errors only: OR.w 1,062, OR.l 1,077,
EOR.w 985, EOR.l 966, AND.w 1,069, AND.l+ 918, NOT.w 991, NOT.l 1,029 and DIVS 982,
plus 401 AND.l and 388 NOT.b cases of pairs that belong to the first slice
(addressing mode not listed); privilege, written status and divide by zero
remove none. The cases are MAME-generated and MIT-licensed
(`tests/SingleStepTests-MIT.txt`) like the other slices.

The fourth addition is `tests/data/m68000-breadth-4.bin` (SHA-256
`e05a932bc605e07dddc2bd48fa6ab0168a43def2dc1505d585fdd434b96fc82c`) from the
same upstream commit, written with `--set unary`. It holds 12 families with 200
compared cases each, 2,400 in all: NEGX in byte, word and long size, NBCD, Scc
(the condition field is free, so each pair covers all sixteen conditions), BCHG,
BCLR and BSET in the dynamic and static forms, the rest of BTST (BTST+: the
dynamic form over every data mode and the static form over every data mode
except the immediate), JMP over the seven control modes, MULS.W over the 11 data
modes and MOVE to CCR over the 11 data modes. Every pair is one
effective-address mode of one form and its compared count is pinned. BTST+ reads
the BTST source file again and leaves out the pair the first slice already
lists (BTST #imm,Dn). Cases left out are raised address errors only: NEGX.w 963,
NEGX.l 957, JMP 1,228, MULS 952 and MOVE to CCR 996, plus 40 BTST cases of the
pair that belongs to the first slice (addressing mode not listed); privilege,
written status and divide by zero remove none. TAS and TRAPV are not in these
slices because the upstream marks both as not verified. The cases are
MAME-generated and MIT-licensed (`tests/SingleStepTests-MIT.txt`) like the other
slices.

The fifth addition is `tests/data/m68000-breadth-5.bin` (SHA-256
`2c46ac6a3d2e877962747845c3e2f8f095724620bdc4ac94978a7b3f5bf3cf56`) from the
same upstream commit, written with `--set shifts`. It holds 24 families with 200
compared cases each, 4,800 in all: ASL, ASR, LSL, LSR, ROL, ROR, ROXL and ROXR in
byte, word and long size, each with an immediate count and a count in a data
register, and in word size the seven memory-alterable forms that shift by one
bit. The long forms of ASR, LSL and LSR read the first slice's source files again
(ASR.l+, LSL.l+ and LSR.l+) and list only the register-count pair, because the
immediate-count pair belongs to the first slice; the 3,734 cases of those source
files that belong to that pair are left out as addressing mode not listed. Every
pair is one form and its compared count is pinned. Cases left out are raised
address errors of the memory forms only: ASL.w 279, ASR.w 283, LSL.w 262, LSR.w
288, ROL.w 291, ROR.w 297, ROXL.w 272 and ROXR.w 276; privilege, written status
and divide by zero remove none. With the exceptions, MOVEM and arith-ea slices
described below the slices together are 2,822,983 bytes (about 2.69 MiB). The cases are MAME-generated and MIT-licensed
(`tests/SingleStepTests-MIT.txt`) like the other slices.

The sixth addition is `tests/data/m68000-exceptions-1.bin` (SHA-256
`166a838cb731782a59e378f8469f2dc2a565439b45b80eaf8b2fa3733d4f2349`) from the
same upstream commit, written with `--set exceptions`. Unlike the earlier slices
it keeps the cases that end in an exception frame, among them the privilege
violation, and it replays on the exceptions profile (profile 4) with the status
register and both stack pointers of the case as recorded, so user-mode cases stay
in user mode. It holds 16 families with 100 compared cases each, 1,600 in all:
TRAP, TRAPV, line-A, line-F, CHK.W over the 11 data modes, ANDI, ORI and EORI to
SR, MOVE to SR over the 11 data modes, MOVE from SR over the 8 data-alterable
modes, MOVE to and from USP, RESET, STOP in two families (the frame cases and the
executed cases, which end at different program counters) and RTE. Of the 1,600
compared cases 1,106 end in an exception frame and 494 execute; 961 start in
user mode. Each frame case compares the registers, both stack pointers, the
status register, the next program counter (the handler address read from the
vector) and every written RAM word, the six frame bytes included. Cases left out,
by reason: 3,733 of the other kind than the family keeps (the supervisor RESET
cases, which profile 4 does not implement, among them, and the STOP cases that
belong to the other family), 3,013 raised address errors and 18,023 whose
initial, final or restored status register has the trace bit or bits outside
0x271f (the machine refuses those); privilege and divide by zero remove none
because privilege frames are the evidence there and the upstream has no zero
divide frames. Only one RTE case that executes survives the status filter,
because the upstream draws random restored status registers; the RTE evidence of
this slice is therefore almost entirely the privilege violation. The slice is
sampling evidence from one emulator and is not independent silicon evidence.
It covers privilege and frame mechanics for the exception kinds named above;
it holds no trace, address-error or bus-error frame (the address-error cases are
left out and the trace bit is refused by the machine), no zero-divide frame (the
upstream has none) and no plain illegal-word frame beyond the line families.
Its TRAPV cases in particular are sampling only, because the upstream says its
TRAPV cases are not verified; the manual-derived vectors stay the primary
evidence for TRAPV.

The seventh addition is `tests/data/m68000-movem.bin` (SHA-256
`919f8ed4c321a286d9302f9d85c034a00ffa2b671e3927c3485fc3395b11d909`) from the
same upstream commit, written with `--set movem`. It holds two families, 288
compared cases in all: `MOVEM.w` with 145 cases of the `regs,d16(An)` word store
and `MOVEM.l+` with 143 cases of the long store. `MOVEM.l+` reads the `MOVEM.l`
source file again and leaves out the pairs the first slice already lists (the
postincrement load and the predecrement store), so no case is counted twice. The
cases left out are raised address errors only (155 `MOVEM.w` and 167 `MOVEM.l+`)
plus 2,200 and 2,190 cases of pairs that belong to other forms (addressing mode
not listed); privilege, written status and divide by zero remove none. The cases
are MAME-generated and MIT-licensed (`tests/SingleStepTests-MIT.txt`) like the
other slices.

The eighth addition is `tests/data/m68000-arith-ea.bin` (SHA-256
`76eda3d483bdf70bc867be2cf2b26c82e651c54513494bcefa07825ad672e851`) from the
same upstream commit, written with `--set arith-ea`. It holds six families, 1,200
compared cases in all: `ADD.b`, `ADD.w+` and `ADD.l+`, then `SUB.b`, `SUB.w` and
`SUB.l+`, 200 cases each of the register-to-memory form `Dn,<ea>` over the seven
memory-alterable destinations `(An)`, `(An)+`, `-(An)`, `d16(An)`, `d8(An,Xn)`,
`abs.W` and `abs.L`. `ADD.w+`, `ADD.l+` and `SUB.l+` carry the plus suffix because
the base slice already owns the `ADD.w`, `ADD.l` and `SUB.l` source files; they
read those files again and leave out the pairs the base slice already lists, so
no case is counted twice and every family name stays unique. The cases left out
are 11,092 cases of pairs that belong to other forms (addressing mode not listed)
and 1,190 raised address errors of the memory forms; privilege, written status
and divide by zero remove none. It replays on profile 2 and again on profile 4.
The cases are MAME-generated and MIT-licensed (`tests/SingleStepTests-MIT.txt`)
like the other slices; they are sampling evidence, not independent silicon
evidence.

The shifts and rotates follow the manual's operation diagrams. A register count
is the value of the count register modulo 64, an immediate count field of 0 means
8, and a memory form shifts a word in RAM by one bit. A count of 0 leaves the
operand and the extend flag, clears C and V (ROXL and ROXR set C to X), and the
rotates through X use a period of the operand size plus one bit. ASL sets V when
the sign changes at any time during the shift. Counts above the operand size
follow the manual and are also sampled by the corpus, which is MAME-generated, so
the hand-derived boundary vectors (counts 0, 1, the size, size plus one, 31, 32,
33, 63 and 64 of every operation and size) come from a one-bit-at-a-time model of
the manual and not from the decoder.

The manual lists the N and V flags of ABCD and SBCD as Undefined, and it does not
define the result for invalid decimal digits. The decoder follows the corpus for
those: N is bit 7 of the result, V is set by bit 7 of the result against bit 7 of
the uncorrected binary value, and the decimal correction rules are written in
`src/cpu_operand.h`. The hand-derived vectors state the values of those flags,
but they are not accuracy evidence for them; the manual defines only the result,
C, X and Z for valid digits.

After a DIVS overflow, where the quotient does not fit in 16 signed bits, the
destination is unchanged and V is set; N and Z are undefined in the manual there,
so they follow the corpus (N set, Z clear) and the hand vectors state them but do
not present them as manual evidence. On profiles 1 to 3 a zero divisor raises the project's
`JW_FAULT_DIVIDE_BY_ZERO` at the instruction address with no state change, not a
68000 exception; profile 4 takes the exception. Read-modify-write destinations of OR, AND,
EOR, NOT, ADD and SUB, and the immediate forms of OR, AND and EOR, are RAM only: a device
address faults with `JW_FAULT_ADDRESS` and nothing is read or written.

The unary, bit and jump forms follow the same rule. NEGX, NBCD, Scc, TAS and the
modifying bit operations (BCHG, BCLR, BSET) read and write a memory operand in one
instruction, so a memory operand must be RAM: a device or out-of-RAM address
faults with `JW_FAULT_ADDRESS` at that address and nothing, including an (An)+ or
-(An) register update, is committed. NEGX and NBCD leave Z unchanged unless the
result is nonzero and copy C into X; NBCD defines its result, C, X and Z from the
manual and its N and V follow the corpus. Scc writes `0xff` or `0x00` and changes
no flag. A bit operation takes its bit number modulo 32 on a data register and
modulo 8 on memory, and changes only Z. JMP pushes nothing; an odd or out-of-RAM
target faults with no state change. MOVE to CCR writes only the low five bits. On profile 5, an odd width>1 RAM data access delivers the group-0 vector-3 frame instead of `JW_FAULT_ADDRESS`; a device, ROM, instruction-fetch or out-of-RAM access keeps `JW_FAULT_ADDRESS`.

TAS is not in the first five slices and TRAPV only in the exceptions slice, as sampling evidence, because the upstream marks both as
not verified; their evidence is the hand vectors written from the manual. TAS
performs its read-modify-write as an ordinary RAM read then write; the bus
behavior of a locked cycle on this machine's devices is not claimed.
On profiles 2 and 3, TRAPV with V set faults as an unsupported opcode,
`JW_FAULT_UNSUPPORTED_OPCODE` at the instruction with nothing changed, and profile 4
takes the exception instead; with V clear it only advances the program counter.

The check pins the compared count of each listed instruction pair, checks every
opcode against its recorded pair and rejects a repeated case. Some pairs have
little or no corpus evidence: `BRA.W` has no case in the slice, so only its
hand-derived vector covers it, and `MOVE.L #imm,abs.L` has one case.

The harness takes A7 from SSP or USP by the initial S bit, forces S and clears T
and unused bits in the initial SR. Upstream PC values are four bytes past the
instruction address, except that the final PC of STOP is already the next
instruction address. These rules apply to the slices that replay on profile 2.
The exceptions slice replays on profile 4 and keeps the initial status register,
so S and the stack pointer in use come from the case. The slices that replay on
profile 2 are replayed a second time on profile 4 with the same forced supervisor
mode and the same pinned counts: their cases hold no exception, so profile 4 must
give the result profile 2 gives, and it does for all 21,946 compared cases (the
second pass compares both stack pointers as well). Instruction bytes and RAM are used as recorded. It runs through a flat 24-bit memory that exists only in a test build
and is not in the shipped library. To regenerate the slice, download the listed
files into a new directory outside the repository and run

```sh
python3 -I tools/make_m68000_slice.py CORPUS_DIRECTORY tests/data/m68000-slice.bin
python3 -I tools/make_m68000_slice.py --set tracer CORPUS_DIRECTORY tests/data/m68000-breadth-1.bin
python3 -I tools/make_m68000_slice.py --set stack CORPUS_DIRECTORY tests/data/m68000-breadth-2.bin
python3 -I tools/make_m68000_slice.py --set ea CORPUS_DIRECTORY tests/data/m68000-breadth-3.bin
python3 -I tools/make_m68000_slice.py --set unary CORPUS_DIRECTORY tests/data/m68000-breadth-4.bin
python3 -I tools/make_m68000_slice.py --set shifts CORPUS_DIRECTORY tests/data/m68000-breadth-5.bin
python3 -I tools/make_m68000_slice.py --set exceptions CORPUS_DIRECTORY tests/data/m68000-exceptions-1.bin
python3 -I tools/make_m68000_slice.py --set movem CORPUS_DIRECTORY tests/data/m68000-movem.bin
python3 -I tools/make_m68000_slice.py --set arith-ea CORPUS_DIRECTORY tests/data/m68000-arith-ea.bin
```

The script lists the files a set needs with `--list-sources SET`.

The script checks a pinned digest for every source file. The upstream MIT notice
is in `tests/SingleStepTests-MIT.txt`. These are MAME-generated comparisons of
instruction semantics. They are not hardware, prefetch or bus-timing evidence.
Separate hand-derived vectors from the Motorola manual cover each listed
instruction and addressing-mode pair and the refusal cases.

On profiles 1 to 4 and 6, instruction and word/long accesses are explicit big-endian RAM accesses, even aligned and completely inside 0..0x1fffff; an odd word or long RAM data access faults with `JW_FAULT_ADDRESS`. Profile 6 also fetches instructions and reads operands from its [cartridge image](#profile-6-policy-boot), under the same alignment rule; RTS and RTE still pop from RAM only. Profile 5 delivers the group-0 vector-3 frame for an odd width>1 RAM data access; an odd instruction fetch, an out-of-RAM even access and an odd device or ROM access keep `JW_FAULT_ADDRESS`. Addresses above the 24-bit space are rejected, not masked.
Selected TOM timer/interrupt, controller, OP video and serial-audio registers
are additionally mapped; the controller pair also accepts one aligned long read.
Profiles 2, 3, 4 and 6 also accept a 16-bit write of any value
to 0xF00058 (BG) and a 32-bit write of zero to 0xF02114 (G_CTRL) and 0xF1A114
(D_CTRL). The values are discarded. Other widths and values, reads and the
diagnostic profile fault, and no background color or GPU behavior is modeled; on
profiles 1 to 4 and 6 no DSP behavior is either. Profile 5 accepts the BG write in the
same way. Profile 5 accepts any 32-bit `G_CTRL` write while the GPU is stopped,
with the documented control bits stored and read back, and a zero long write
while the GPU runs, which stops it; a nonzero running write faults. Its D_CTRL is
described under
[Profile 5 DSP](#profile-5-dsp). The palette at `0xF00400`–`0xF007FE` is
writable on every profile: a 16-bit write stores one entry, and a 32-bit write
at an even address at or below `0xF007FC` stores the high word at the base
entry and the low word at the next entry, wrapping from the last entry to the
first. A byte write, an odd address and a 32-bit write that would run past the
last word are refused. These are software mappings; no RAM mirroring, physical capacity,
retail reset or cycle accuracy is claimed.
A failed instruction commits no PC/register/RAM write. Its fault record persists
until reset/load. Earlier completed work remains; actual_steps, retired count,
fault PC/opcode/address distinguish partial execution from invalid API calls.
`fault_processor` says which processor they refer to; a
[DSP fault](#dsp-faults) keeps the step it occurs in.

Two separate pad masks declare d-pad, A/B/C, Option, Pause, 0–9, star and hash.
Unknown bits are invalid; opposite directions remain representable. Both ports
latch on each committed step only; the supported guest read sees that step's
candidate masks. Zero/refused/failed-instruction calls do not latch. Selected
standard digital matrix behavior is implemented; electrical timing is unqualified.

Raw video uses native C uint32_t XRGB integers (`0x00RRGGBB`) with dimensions,
stride in pixels, field index, interlace and validity fields. Raw audio
uses native int16_t interleaved samples with frame count, channels, rate and
validity. These are C element layouts, not serialized host-independent byte
formats. Profile1's selected OP path produces complete new16×2 fields as described in the
[A/V contract](av-diagnostic.md#implemented-op-video-subset); serial audio follows the exact software cadence in the same contract.
Profile 2's [160×120 indexed and RGB16 layouts](av-diagnostic.md#development-profile2-authored-guests-and-useful-bitmap)
share the output format, as does profile 3's [320×240 RGB16
layout](av-diagnostic.md#development-profile3-320240-rgb16-bitmap). The source-driven schedule is documented in the
[development guest contract](development-guest.md#useful-timed-source-guest).
Borrowed buffers last until the instance's next committed step (including partial
fault), reset, accepted replacement or destruction. Copy before further work.

### CPU evidence record

The CPU is partial. This record states what the committed corpus slices are, what
was filtered out of them and what they do not establish. Every slice is a file of
`tests/data` extracted by `tools/make_m68000_slice.py` from the pinned upstream
commit `64b253116a3de04aaac4346c43680960dc9b67e5`; each source file is fetched
from `https://raw.githubusercontent.com/SingleStepTests/m68000/64b253116a3de04aaac4346c43680960dc9b67e5/v1/NAME.json.bin`
and its SHA-256 is checked by the script before use. Counts are the totals of the
generator's own report; "filtered" counts are source cases removed before
selection, by reason.

| Slice file | Bytes | SHA-256 | Families | Compared cases | Filtered: mode_not_listed, privilege, address_error, unsupported_status, divide_by_zero |
| --- | --- | --- | --- | --- | --- |
| `m68000-slice.bin` | 771,972 | `ceed8abf62bb5d4cc68058e2145e1250d7f0f4f2efc6687a3154eb7032596d01` | 39 | 6,658 | 67,516, 1,294, 3,275, 937, 0 |
| `m68000-breadth-1.bin` | 44,828 | `64d4024b373e9c9cadeb1cb6b3d4009d88e908722cf6ef0fe86343cf449a83f7` | 2 | 400 | 0, 0, 0, 0, 0 |
| `m68000-breadth-2.bin` | 437,441 | `be98d72a41ccc2da89a7f4c114d0773b59c103999831512311b7252bc3f74e22` | 18 | 3,600 | 0, 0, 6,928, 0, 0 |
| `m68000-breadth-3.bin` | 323,406 | `cfd51263e8c9a0c6f3c25e1b4bdeb4dc7e8f9a80b5496f7ca142bc14e57a5e2e` | 13 | 2,600 | 789, 0, 9,079, 0, 0 |
| `m68000-breadth-4.bin` | 284,946 | `e05a932bc605e07dddc2bd48fa6ab0168a43def2dc1505d585fdd434b96fc82c` | 12 | 2,400 | 40, 0, 5,096, 0, 0 |
| `m68000-breadth-5.bin` | 548,852 | `2c46ac6a3d2e877962747845c3e2f8f095724620bdc4ac94978a7b3f5bf3cf56` | 24 | 4,800 | 3,734, 0, 2,248, 0, 0 |
| `m68000-exceptions-1.bin` | 211,753 | `166a838cb731782a59e378f8469f2dc2a565439b45b80eaf8b2fa3733d4f2349` | 16 | 1,600 | 3,733, 0, 3,013, 18,023, 0 |
| `m68000-movem.bin` | 49,734 | `919f8ed4c321a286d9302f9d85c034a00ffa2b671e3927c3485fc3395b11d909` | 2 | 288 | 4,390, 0, 322, 0, 0 |
| `m68000-arith-ea.bin` | 150,051 | `76eda3d483bdf70bc867be2cf2b26c82e651c54513494bcefa07825ad672e851` | 6 | 1,200 | 11,092, 0, 1,190, 0, 0 |

The nine slices are 2,822,983 bytes in all. The exceptions slice replays on
profile 4 only; the MOVEM and arith-ea slices replay on profile 2 and again on profile 4. The
rights note is the same for every slice: the SingleStepTests
MIT notice shipped as `tests/SingleStepTests-MIT.txt` covers the vendored data.

- The corpus is generated by MAME. It is one emulator's behavior, not a second
  independent implementation, and no second-emulator differential was run.
  Matching it is regression and sampling evidence, not proof of silicon
  behavior.
- TAS is not in the vendored corpus because the upstream marks it as not
  verified. TRAPV is in the exceptions slice as sampling evidence only, for the
  same reason; the evidence of both is the hand-derived vectors from the manual.
- Where the manual leaves a flag undefined, the decoder follows the corpus: N and
  V of ABCD and SBCD, and N and Z of a DIVS overflow. The hand vectors state those
  values but do not present them as manual evidence.
- On profiles 1 to 3 no exception is taken. TRAP, CHK, address-error frames, the
  zero-divide vector and TRAPV with V set do not take a 68000 exception there;
  those cases fault with project fault kinds (`JW_FAULT_UNSUPPORTED_OPCODE`,
  `JW_FAULT_ADDRESS`, `JW_FAULT_DIVIDE_BY_ZERO`). Profile 4 takes TRAP, CHK, the
  zero-divide vector, TRAPV with V set, illegal words, line-A and line-F words and
  the privilege violation through the vector table, and still takes no
  address-error or bus-error frame; see [its section](#profile-4-guest-visible-exceptions). Profile 5 delivers the group-0 vector-3 frame for an odd width>1 RAM data access and still takes no bus-error frame.
- The classification oracle in `tests/opcode_classes.c` is derived by hand from
  the NXP *M68000 Family Programmer's Reference Manual (Includes CPU32
  Instructions)*, document M68000PRM, Motorola Inc., 1992, cited under Opcode
  classification below. The manual is a primary source and is not vendored.

### Opcode classification

The supported set is checked against an independent classification of all 65,536
opcode words of the plain MC68000. The table is `tests/opcode_classes.c`, a test
file that no library target contains and that includes no project header. It was
authored from the *M68000 Family Programmer's Reference Manual (Includes CPU32
Instructions)*, document M68000PRM, Motorola Inc., 1992, as published by NXP at
<https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf>; the PDF read has
SHA-256 `06e4864b78da0e815054cead9326b7ec9914661f240fd39a455f2061ff47c4e8`. Its
header cites the sections and pages behind each rule group. The PDF and its text
are not part of this project. The rows are written in this project's own words
from bit patterns and effective-address validity, which are facts; no text from
the manual and no table or code from any emulator was copied or consulted.

Every word is legal, privileged, illegal, line-A or line-F. The sixth label,
unimplemented, is not authored: it is the set of legal or privileged words that
profiles 2 and 3 do not accept. On profile 4 the same
words, less the 561 it adds, are the unimplemented ones. Encodings the manual marks for later processors
(MOVE from CCR, MOVEC, MOVES, RTD, BKPT, the long multiply and divide, the
bit-field group, PACK and UNPK and others) are illegal here, and MOVE from SR is
not privileged on the plain MC68000. `jw-test-opcode-classes` steps every word
on profiles 1, 2 and 3. It requires that a refused word changes nothing but the
fault record, that every accepted word is legal or privileged, that every
accepted word is matched by an evidence row and every evidence row matches an
accepted word, and that profile 1 accepts exactly its legacy rows. It also steps every word on
profile 4, in supervisor and in user mode, and requires that each illegal word
raises vector 4, each line-A word vector 10, each line-F word vector 11 and each
privileged word in user mode vector 8; that every word profile 4 accepts beyond
profile 2 is matched by exactly one evidence row of the profile 4 table; and that a
refused word changes nothing but the fault record. Every opcode
word of every committed corpus slice must also classify as legal or privileged,
a cross-check from the pinned corpus against the table. No differential
against a second emulator has been run; if one is ever run it stays outside this
tree, offline and development-only. A test compares the generated statements in
this page and in [the support page](supported.md#the-68000-cpu) with the program
output, and requires every document that describes the CPU to call it partial.

## Persistent media versus snapshots

The one media kind with data is `JW_MEDIA_CARTRIDGE_SAVE`, the
[cartridge EEPROM](#cartridge-eeprom) of a profile 5 machine. `media_available`
is 1 on profile 5 only. The save is `JW_CARTRIDGE_SAVE_BYTES` (128) raw bytes:
64 words, each high byte first, with no header. Export and import return
`JW_NOT_READY` on a machine with no loaded content, and each accepted load
erases the words, so import after loading. The bytes carry no content identity:
the host pairs a save with its content. The cartridge-content kind
`JW_MEDIA_CARTRIDGE` accepts nothing and returns `JW_UNSUPPORTED`.

Host durable files remain outside the machine. Import spans are borrowed only
for the call. Export storage is caller-owned and unchanged on refusal; a valid
written-count pointer is cleared even on failure. NULL buffer with zero
size/capacity is a valid argument, and non-NULL buffers of zero extent are
permitted.

Snapshots would require versioned whole-machine state identity and compatible
restore semantics. No identity format, hash, serialization or compatibility
promise exists for them. Every instance, empty or loaded, returns
`JW_UNSUPPORTED` for an otherwise valid snapshot call.

## Cartridge EEPROM

Every profile 5 (`JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM`) machine has the
EEPROM, whether it was loaded from a JGD1 image or from a cartridge handoff, the
internal diagnostic path. Profiles 1 to 4 and 6 have none. The
part identity (NM93C13/C14) and the console wiring come from the public notes
named under the table, not from an inspection of a board. Busy lasts a fixed
number of software ticks and makes no hardware timing claim. The 128 bytes
persist across reset and leave the instance only through
[export](#persistent-media-versus-snapshots).

In the table, "fault" means the guest fault `JW_FAULT_ADDRESS` at the accessed
address, with nothing changed, the chip included. "Clock" is one serial clock,
"pulse" is a chip-select pulse, DI is the chip's data input and DO its data
output.

| Id | Behavior | Source |
|----|----------|--------|
| EE-W1 | A word write to `$F14800` is one clock with DI = bit 0 of the word; the other bits are ignored. | M, T; ignoring the other bits is policy |
| EE-W2 | A word read of `$F14800` is one clock that supplies no DI, and returns 0. | M, T; the value 0 follows M, kept as policy |
| EE-W3 | A word read or write of `$F15000` is a pulse; the read returns 0. | M, T; the value 0 follows M, kept as policy |
| EE-W4 | Bit 0 of a word read of `$F14000` is DO, and 1 also means ready, whatever the joystick output enable holds. | J, M, T; independence of the enable is policy |
| EE-W5 | A byte or longword access to a strobe, or any access to another address in `$F14800`-`$F15FFF`, is a fault. | Policy |
| EE-W6 | Only profile 5 machines have the EEPROM, direct-loaded or handoff-loaded. On profiles 1 to 4 and 6, accesses to `$F14800` and `$F15000` fault and bit 0 of `$F14000` reads 1. | Policy |
| EE-W7 | Only these accesses reach a strobe: a MOVE to memory, the memory source of MOVE and of the `<ea>`-to-register forms (MOVE to CCR or SR and CHK included), and the operand of TST or CMPI. Any other form that accesses memory requires RAM and faults on a strobe, among them CLR, Scc, MOVE from SR, MOVEM and the read-modify-write forms. | Policy |
| EE-C1 | The memory is 64 words of 16 bits. | D |
| EE-C2 | A command is a start bit of 1, two opcode bits and six address bits, most significant first. | D |
| EE-C3 | READ (`10 AAAAAA`): DO is 0 after the ninth clock, then each further clock presents one bit, D15 first; D0 stays until a pulse. | D; holding D0 is policy |
| EE-C4 | Data is clocked out by reading `$F14800`; a write to it during read-out is a fault. | M, T for the reads; the fault is policy |
| EE-C5 | A read of `$F14800` while a start, command or data bit is expected is a fault. | Policy |
| EE-C6 | A clock after D0 is a fault; there is no sequential read. | D describes none; the fault is policy |
| EE-C7 | EWEN (`00 11XXXX`) enables writing and EWDS (`00 00XXXX`) disables it, on the ninth clock; the X bits are ignored. | D; taking effect on the ninth clock is policy |
| EE-C8 | A clock after EWEN or EWDS and before the pulse is a fault. | Policy; D gives nine clocks as a minimum |
| EE-C9 | WRITE (`01 AAAAAA`, then D15 to D0): the pulse starts programming; the word needs no prior erase. | D |
| EE-C10 | ERASE (`11 AAAAAA`): the pulse starts programming and the word becomes `$FFFF`. | D |
| EE-C11 | ERAL (`00 10XXXX`) makes all words `$FFFF`; WRAL (`00 01XXXX`, then 16 bits) makes all words that value; each starts on the pulse. | D |
| EE-C12 | A clock after the last bit of WRITE, ERASE, ERAL or WRAL and before the pulse is a fault. | D requires the pulse first; the fault is policy |
| EE-C13 | With writing disabled, the four programming commands are accepted, their pulse changes nothing and there is no busy time. | D requires EWEN; the absent busy time is policy |
| EE-C14 | READ works whether writing is enabled or not. | D |
| EE-C15 | Writing is disabled at power-up. | D |
| EE-S1 | A pulse is always legal; an incomplete command or data word is discarded with no effect. | D frames commands with chip select; discarding is policy |
| EE-S2 | A clock before the first pulse after power-up or reset is a fault. | Policy |
| EE-S3 | A clock with DI = 0 while the start bit is expected is a fault. | D makes the first 1 the start bit; the fault is policy |
| EE-B1 | After a programming pulse DO is 0 while busy and then 1; no further strobe is needed to see it. | D, J |
| EE-B2 | Busy lasts 1000 guest ticks (one instruction is one tick) after the pulsing instruction. | Policy, below the 10 ms maximum write time in D |
| EE-B3 | A clock while busy is a fault; a pulse while busy does nothing. | Policy |
| EE-B4 | Outside busy time and read-out, DO is 1. | Policy (the line is pulled up) |
| EE-L1 | All words are `$FFFF` when an instance is created and after content is loaded successfully. | Policy |
| EE-L2 | Machine reset keeps the words; the serial interface, write enable and busy time return to their power-up state. | Policy; disabled at power-up is D |
| EE-L3 | The words change when the programming pulse commits; busy only delays the status, so a reset during it keeps the new data. | Policy |
| EE-L4 | An instruction that is refused or faults changes no chip state, also when it had already clocked the chip. An instruction that raises a delivered exception keeps the strobes it performed. | Policy |
| EE-M1 | Export of the save kind gives 128 bytes, word n at bytes 2n (high) and 2n+1 (low), with no header. | Policy |
| EE-M2 | Import replaces all 64 words at once and changes nothing else, including serial phase, write enable and busy time. | Policy |
| EE-M3 | Import and export are accepted while busy, mid-command and after a guest fault; busy time continues; a READ in progress finishes with the word it latched on the ninth clock; an armed command still programs on its pulse, over the imported words; export during busy already holds the new data (see EE-L3). | Policy |
| EE-M4 | A refused export or import writes nothing and changes nothing. | Policy |
| EE-M5 | A profile 5 machine with loaded content accepts the save kind; an empty one returns not-ready and changes nothing; profiles 1 to 4 and 6 return unsupported; each accepted load erases the words. | Policy |

Sources, for facts only:

- D: [NM93C13/C14 datasheet](https://datasheet.sic-components.com/NM93C13%2C14.pdf) (a mirror).
- J: [jagdox EEPROM tutorial](https://www.mulle-kybernetik.com/jagdox/eeprom.html).
- M: [MAME Jaguar driver](https://github.com/mamedev/mame/blob/master/src/mame/atari/jaguar.cpp).
- T: [jaguar-tools at commit 1cb6004](https://github.com/budfolk/jaguar-tools/tree/1cb6004).

"Policy" marks a choice of this project where the sources say nothing or where
a stricter rule was chosen.

## Headless probes

The canonical verification command records its registered scope in each build's
`VerificationScope.cmake`. A `native-and-posix-file-route` build requires the
positive file-backed CLI and A/V capture/evidence cases. A
`native-with-host-admission-unavailable` build keeps the native cases and requires
the CLI refusal path, while listing the unavailable positive route cases in that
manifest. The local refusal seam checks that host admission stops before path
access; it does not qualify Windows runtime file I/O or capture.

```sh
build/verify-debug/jaggywar-headless probe --profile 1 --content build/verify-debug/authored.jgd --steps 0
```

The output includes actual native status, admission, actual steps and stop reason.
Exit codes: 0 query/admission/zero-work success, 2 usage, 3 host I/O, 4 native
refusal, 5 reserved execution unavailable, 6 internal/harness failure, 7 guest fault.
`executed` means at least one instruction retired, including before a later fault. Crashes or timeouts
are failed process evidence, never a native status. Numeric options accept only
decimal digits in uint32_t range; no signs, spaces or trailing text. Commands
require exactly their documented ordered arguments, rejecting duplicates. Paths
are argv elements rather than shell fragments and are excluded from JSON output.
The POSIX reader opens nonblocking then checks the actual descriptor is regular.
Windows host content admission is explicitly unavailable: it returns
`host_unavailable` (exit 3) before opening any path. Native core embedding and
profile query are independent of that host route. A test-only executable exercises
the same refusal branch locally; this does not qualify a Windows runtime.


## Generic bounded execution

```sh
build/verify-debug/jaggywar-headless run --profile 1 --content build/verify-debug/timer.jgd --steps 200 --pad0 16 --pad1 512 --observe 6144:8 --expect 12345678c0de0001
```

Both masks are required decimal uint32 values. Optional RAM observation uses
`ADDRESS:COUNT` (decimal, at most 256 bytes); optional `--expect` requires exactly
two hex digits per observed byte and at least one observed byte. Zero-length
observation remains valid without an expectation. Arguments are ordered and duplicates/refusals
are explicit. The runner uses public load/advance/inspect/read_ram only.

JSON distinguishes retired instructions, IRQ entries, stopped idle ticks, work,
virtual ticks, CPU/TOM/input/fault state and observed hex bytes. These are software
observations. No expectation means `expectation_checked=false`; successful native
execution alone supplies no independently checked guest semantics. Terminal
WAITING with no fault and any expectations matched exits 0; zero-work is a no-op
success; guest faults exit 7, exhausted budget exits 8 and a semantic mismatch
exits 6. A matching early marker cannot override fault/budget. Probe remains a
bounded native-call report, so its successful budget-limited call may exit 0.
Native refusal is exit 4; usage 2, host I/O/unavailable host 3, internal/harness 6.

## Guest controller input

Input availability now means the supported guest can word-write JOYSTICK and
word-read JOYSTICK/JOYBUTS, rather than only inspect a software mask. An aligned
long read of `0xF14000` is accepted on every profile and returns
`(JOYSTICK << 16) | JOYBUTS`; a long read of `0xF14002` stays refused. The current
call's masks are visible to a bus read in that successful step; candidate pads
commit only with actual work. Faulting instructions, zero-work and refused calls
do not latch them. Reset/replacement clears private row/output and input latches.
All21 standard controls on both ports use the independently checked active-low
matrix in the [A/V diagnostic contract](av-diagnostic.md#standard-digital-matrix).
Bit 0 of `$F14000` is a fixed pull-up on profiles 1 to 4 and 6 and the
[EEPROM](#cartridge-eeprom) data output on profile 5; it is bit 16 of the aligned
long read.
Host mapping, physical timing and accessories remain unqualified.


A malformed autonomous OP field returns GUEST_FAULT with fault kind DEVICE after
that step's CPU/IRQ/idle work committed. The failed event publishes no partial
field or RAM header writeback. Earlier completed output may still be returned in
that partial call; check native status and stop reason before treating output as
successful execution. API refusal has zero work and empty result descriptors.
No new field means an empty descriptor, including zero-work with stored pixels.


Raw audio includes complete new stereo pairs. The exact pair rate is
`rate_numerator`/`rate_denominator` in Hz: 48000/(SCLK+1) on profiles 1 to 4 and 6, and
26590906/(64*(SCLK+1)), not reduced, on profile 5, where the clock is
26,590,906 Hz. The legacy `sample_rate` is 0 unless that fraction is a whole
number, which does not happen on profile 5. `ticks_per_frame` is the work steps
per pair only when that is a whole number, else 0. `frame_periods` holds each
pair's whole work steps since the previous pair or the restarting register
write; on profile 5 they differ by at most one step and sum exactly over time.
`cadence_varies` marks a register-driven rate change within one result, never
that spacing difference, and clears the scalar rate and period fields. On
profile 5 the state field `audio_phase` counts system clocks; on profiles 1 to 4
and 6 it counts ticks. No-new-pair results are empty. The profiles 1 to 4 and 6
rate is
software policy. No rate here is a measured clock or a playback claim. The
[serial contract](av-diagnostic.md#implemented-serial-raw-audio) defines long-write
widths, half-edge/restart/overwrite rules, finite storage and borrowed lifetimes.

## Bounded raw capture

`capture` accepts run's ordered profile/content/steps/pad0/pad1 arguments and
optional bounded RAM observation/expectation. It emits actual video/audio integer
arrays and descriptor metadata before destroying its machine. Native OK/BUDGET
is a successful bounded capture with completed=false; raw absence stays explicit.
No expectation means no independent semantic verdict. Faults/refusals still fail,
even if earlier output exists. `run` retains budget exit8 and terminal semantics.
See the [combined guest trace and capture recipe](av-diagnostic.md#original-combined-guest-and-bounded-capture).

### Audio file output

`capture` accepts an optional `--wav PATH` after `--pad1` and before any
`--observe`. The ordered tails are `--wav PATH`, `--wav PATH --observe
ADDRESS:COUNT` and `--wav PATH --observe ADDRESS:COUNT --expect HEXBYTES`.
`run` rejects the option, as does a tail that puts `--observe` first (exit 2).
The token after `--wav` is always the path; it must not begin with `--`, and
such a tail is a usage error (exit 2).

One `advance` call on a development profile yields at the first complete stereo
pair, so this mode loops `advance` calls until the step target, terminal WAITING
or a fault, and accumulates every returned pair. It then writes a canonical
44-byte RIFF/WAVE file with interleaved signed little-endian data:

| Offset | Size | Field | Value |
|-------:|-----:|-------|-------|
| 0 | 4 | `ChunkID` | `RIFF` |
| 4 | 4 | `ChunkSize` | file size minus 8 |
| 8 | 4 | `Format` | `WAVE` |
| 12 | 4 | `Subchunk1ID` | `fmt ` |
| 16 | 4 | `Subchunk1Size` | 16 |
| 20 | 2 | `AudioFormat` | 1 (PCM) |
| 22 | 2 | `NumChannels` | 2 |
| 24 | 4 | `SampleRate` | the integer rate rule below |
| 28 | 4 | `ByteRate` | `SampleRate` times 4 |
| 32 | 2 | `BlockAlign` | 4 |
| 34 | 2 | `BitsPerSample` | 16 |
| 36 | 4 | `Subchunk2ID` | `data` |
| 40 | 4 | `Subchunk2Size` | 4 times the frame count |
| 44 | 4 per frame | `Data` | interleaved L,R signed 16-bit |

The file is 44 + 4 times the frame count bytes. The machine's rate is
fractional, but the header field is an integer, so the tool truncates by a
stated rule: `sample_rate` when it is nonzero, otherwise the floor of
`rate_numerator / rate_denominator`. On profile 5 at SCLK 19 the exact rate is
26590906/1280 = 20774.9265625 Hz, and the header carries 20774 with remainder
186. The header integer is therefore a truncation, not an exact rate;
the JSON keeps the exact fraction in `audio_rate_numerator` and
`audio_rate_denominator`. The JSON reports the accumulated audio arrays and the
accumulated `actual_steps`, `retired_instructions`, `interrupt_entries`,
`idle_ticks` and `virtual_ticks` rather than the last call's slice;
`stop_reason` and the video descriptor describe the last advance call.
`wav_written:true` appears only after a successful write.

The write is bounded by `JW_MAX_AUDIO_FRAMES` (15626), so the largest file is
62,548 bytes. A stream that would exceed the cap stops with `limit_exceeded`,
`wav_written:false`, exit 4 and no file. A capture that collects no frames
writes no file and reports `audio_valid:false`. A file that cannot be written
reports `io_error`, exit 3. A faulted or refused advance writes no file. The path is an
argv element, excluded from JSON output; the caller chooses where this normal
artifact lands.
