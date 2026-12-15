# Experimental native contract

Jaggywar provides three experimental software profiles through API version 2: a
diagnostic fixture and two authored direct-load guest profiles, at 160×120 and
320×240. All execute only the declared narrow 68000 subset. None boots firmware. Selected OP video and
JERRY serial raw audio are available. The diagnostic profile's NTSC-oriented
name is a development target, not board, clock, raster or retail compatibility
evidence. No stable ABI is selected. The project is licensed under Apache-2.0.

Use the installed `jaggywar/jaggywar.h` with the static `jaggywar` library.
`jw_config` must specify `JW_API_VERSION` (2) and profile 1, 2 or 3.
API version 1 and unknown versions return `JW_UNSUPPORTED` and clear the machine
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
The queried `allocation_bytes` is the exact `sizeof` instance: one zeroed allocation
containing the fixed arena, retained payload, metadata and fixed controller, palette,
pixel, sample and frame-period storage. Load will allocate no additional memory.
No content is bundled. Execution is available. Logical pads latch only on committed
work. Selected OP video and serial audio are available.
Persistent media and snapshots remain unavailable.

Profile 2 is `jaggywar-development-direct-load`. It uses the same currently
implemented arena, payload, envelope and work bounds, logical input, selected
video/audio capability and unavailable media/snapshot policy. Profile 2 returns
`JW_STOP_OUTPUT` after the first complete field or stereo pair, after the entire
committed PIT → video → serial tick. Profile 3 follows the same rule. Each result contains at most one field and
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
instance of every profile holds the same 76800-pixel backing storage; read
`allocation_bytes` from the query and assume no particular number. These are maximum
currently implemented output, not a retail raster or a promise that every guest
produces a field. Profiles 2 and 3 admit only a matching JGD1 envelope; neither
identifies nor special-cases a particular guest. Its original assembly, actual
toolchain rebuild, semantic checkpoint and separate provenance are documented
in the [development guest guide](development-guest.md).

The public state exposes `a[0..6]` for A0–A6, initialized and reset to zero.
Supported profile-2 and profile-3 address-register instructions update these slots. The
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
libretro core create profile 2.

```sh
build/verify-debug/jaggywar-headless profile --profile 3
build/verify-debug/jaggywar-headless capture --profile 3 --content build/verify-debug/bitmap320.jgd --steps 1000000 --pad0 0 --pad1 0
```

The capture stops at the first field, 230953 steps into the
[authored guest](development-guest.md#320240-rgb16-guest). Its `pixels` array
holds 76800 decimal values in row order, with `video_width` 320, `video_height`
240 and `video_stride` 320.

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
| `jw_machine_media_import` | No supported media kind is implemented | Valid cartridge-kind span returns UNSUPPORTED; NULL machine, unknown kind or NULL/nonzero span invalid; no parsing/mutation |
| `jw_machine_media_export` | No output is produced | Valid call returns UNSUPPORTED and zero written count; NULL count/machine, unknown kind or NULL/nonzero capacity invalid; destination unchanged |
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
timer (`pit0 != 0`) or active video or serial-audio mode can progress, then advances
virtual devices by one tick. Timer progress does not require its interrupt source
to be enabled. STOP returns WAITING only when another step is requested and there
is no eligible interrupt and none of those devices can progress.
Reaching the requested bound reports BUDGET. Loaded zero-work always returns NO_WORK, even at
a counter limit or after a guest fault. Whole-request headroom is conservatively
reserved in every cumulative counter before execution: insufficient headroom is
LIMIT_EXCEEDED with no mutation. Counters never wrap.

D0–D7 start zero, SR is 0x2700, PC/SP come from the direct-load envelope. Supported
forms are NOP, MOVEQ, MOVE.W/L immediate to abs.l, MOVE.W/L abs.l to Dn, MOVE.L Dn
to abs.l, ADDQ.W/L Dn, CMPI.W/L Dn, BRA/BNE byte/word and supervisor STOP. No other
addressing modes or instructions are implied. RTE and the selected TOM timer IRQ are available; see the
[precise register/frame/tick policy](diagnostic.md#tom-timer-interrupt-and-return-variant). Status must remain supervisor, non-trace, with only mask/CCR bits;
unsupported status changes fault. Architectural semantics follow the linked
[Motorola reference](https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf).

Profiles 2 and 3 additionally accept MOVE.B/W/L Dn to Dn, immediate to Dn, Dn to
`(An)`/`(An)+`, and `(An)`/`(An)+` to Dn; LEA abs.L and signed d16(An);
SUBQ.W/L Dn; ADDQ/SUBQ.L An; ANDI.W immediate to Dn; DBRA word displacement;
and BHI/BLS/BCC/BCS/BEQ/BGE/BLT/BGT/BLE byte/word displacement. New address modes use A0–A6
only; `sp` is the sole A7 representation. Other shapes, including memory to
memory, predecrement, indexed modes and byte MMIO, remain unsupported.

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

Byte RAM may be odd. MOVE and ANDI preserve X and upper Dn bits outside their
size, set N/Z from that size and clear V/C. SUBQ updates X from borrow; CMP
preserves X. LEA computes a wrapping 32-bit address without dereferencing it
or changing flags; an inaccessible result faults only on later access.
Address-register quick operations preserve CCR. DBRA preserves all flags and
upper Dn, decrements its low word and branches unless that word becomes FFFF;
its signed displacement is relative to opcode+2. All additions validate complete
extensions, operand accesses and the successor PC before committing the candidate
state and at most one write. Failed instructions also preserve input, EA increments,
device state and work counters; only documented fault metadata changes.

Instruction and word/long accesses are explicit big-endian RAM accesses, even aligned and completely
inside 0..0x1fffff. Addresses above the 24-bit space are rejected, not masked.
Selected TOM timer/interrupt, controller, OP video and serial-audio word-registers
are additionally mapped. These are software mappings; no RAM mirroring, physical
capacity, retail reset or cycle accuracy is claimed.
A failed instruction commits no PC/register/RAM write. Its fault record persists
until reset/load. Earlier completed work remains; actual_steps, retired count,
fault PC/opcode/address distinguish partial execution from invalid API calls.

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

## Persistent media versus snapshots

Cartridge media identity will depend on the admitted content/profile and selected
media kind. Snapshots additionally require versioned whole-machine state identity
and compatible restore semantics. Neither identity format, hash, serialization
nor compatibility promise exists while unsupported. Host durable files remain
outside the machine. Import spans are borrowed only for the call. Export storage
is caller-owned and unchanged on refusal; a valid written-count pointer is cleared
even on failure. NULL buffer with zero size/capacity is a valid unsupported query.
Non-NULL buffers of zero extent are permitted. Every instance, empty or loaded,
returns the same unsupported behavior for otherwise valid optional operations.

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
word-read JOYSTICK/JOYBUTS, rather than only inspect a software mask. The current
call's masks are visible to a bus read in that successful step; candidate pads
commit only with actual work. Faulting instructions, zero-work and refused calls
do not latch them. Reset/replacement clears private row/output and input latches.
All21 standard controls on both ports use the independently checked active-low
matrix in the [A/V diagnostic contract](av-diagnostic.md#standard-digital-matrix).
Host mapping, physical timing, EEPROM and accessories remain unqualified.


A malformed autonomous OP field returns GUEST_FAULT with fault kind DEVICE after
that step's CPU/IRQ/idle work committed. The failed event publishes no partial
field or RAM header writeback. Earlier completed output may still be returned in
that partial call; check native status and stop reason before treating output as
successful execution. API refusal has zero work and empty result descriptors.
No new field means an empty descriptor, including zero-work with stored pixels.


Raw audio includes complete new stereo pairs, exact uniform rational rate/period
and per-pair active periods. Mixed rates clear the scalar fields and mark varied
cadence. No-new-pair results are empty. The nominal transport rate is software
policy, not a physical Jaguar clock or playback claim. The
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
