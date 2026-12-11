# Original authored diagnostic

This direct-load fixture exercises a declared software profile, independently of
retail boot, firmware, game compatibility or hardware timing. It contains no
imported program, ROM, SDK, vector suite or asset. The emitter is original C code
in `fixtures/diagnostic.c`; it does not link the core or compute expectations by
executing the emulator.

## Rebuild and semantic trace

```sh
cmake -P cmake/Verify.cmake
build/verify-debug/jaggywar-diagnostic cpu build/verify-debug/manual.jgd 127
```

The CPU variant emits MOVEQ #127,D0; ADDQ.L #1,D0; CMPI.L #128,D0;
BNE.w failure; MOVE.L D0,$1800; STOP #$2700; failure: unsupported $4AFC.
From the [Motorola instruction descriptions](https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf),
D0 becomes 127, then 128; comparison preserves D0 and sets Z. BNE is untaken.
The store writes bytes `00 00 00 80`, and STOP leaves PC=$1018, SP=$200000,
SR=$2700 after six retired instructions. The word branch at $100A encodes
`6600 000C`: its base is $100C, failure at $1018. Immediate 41 instead produces
42 and bytes `00 00 00 2A` along the same path. These values are hand-derived
arithmetic/encoding expectations, not captured emulator output.

`jw_fixture_rebuild` generates two fresh identical images and a changed guest,
checks literal encoding samples and semantic results, then deliberately asks for
the wrong marker and requires a semantic failure. The resulting failure log is
retained in each ignored build directory. The emitter bounds its byte buffer,
validates fixups and accepts only a decimal immediate in 0..127. Bad options,
bounds and output failures return nonzero.

## Provenance and rights ledger

| Artifact | Origin and revision evidence | Local use and distribution status |
|---|---|---|
| Encoder/program source | Original `fixtures/diagnostic.c`; Git revision plus separate SHA256 in build manifest | Authored for requested local project/testing; project distribution license remains owner decision |
| Build tools | Existing local C compiler and CMake; actual identities recorded by each build | No toolchain downloaded or bundled; their own licenses remain separate |
| Generated CPU image | Exact 58-byte JGD1 envelope/image; SHA256 and size in `diagnostic-manifest.txt` | Derived from original encoder, no embedded third-party content; redistribution license pending |
| Assets | None | No asset rights imported |
| Notices/imported code | None | No third-party source or notice copied |
| Expected results | Original arithmetic/encoding trace above; Motorola manual is the architectural reference | No imported vector suite or emulator-derived oracle |

`build/verify-debug/diagnostic-manifest.txt` and its Release counterpart contain
actual source and image digests, changed-image digest, compiler ID/version and
CMake version. Digests establish exact/rebuilt bytes; semantic assertions
establish the named software behavior. Neither establishes independent hardware
accuracy. Compiler filesystem paths and private workspace references are excluded.

This ledger covers only the C-emitted profile-1 diagnostic fixtures. The
separate profile-2 GNU-assembled guest uses the pinned external tool recipe and
has its own source, tool, image, rights and semantic record in the
[assembled development guest guide](development-guest.md).

The profile remains a narrow supervisor-only interpreter over a 2 MiB software
arena. Full CPU conformance, retail mappings, cycle/bus timing, graphics/audio,
physical input, protected content and external hosts are unqualified.

## TOM timer, interrupt and return variant

`jaggywar-diagnostic timer PATH [DIVISOR]` emits a second original program.
Default PIT0=3, PIT1=1 gives (3+1)*(1+1)=8 virtual ticks. The program installs
vector 0x40 at RAM $100 pointing to $1040, writes PIT1, enables INT1 source bit 3,
writes PIT0 and STOPs with SR=$2000 at next PC=$1026. The handler stores
$12345678 at $1800, disables PIT0, clears pending through INT1 bit 11, writes
INT2, then RTEs. Main stores $C0DE0001 at $1804 and STOPs at PC=$1034/SR=$2700.
The source variant changes the marker to $12345675+DIVISOR.

The [Jaguar TRM rev.8](https://hillsoftware.com/files/atari/jaguar/jag_v8.pdf)
defines word PIT0/PIT1 at $F00050/$F00052, PIT0 zero disable, product period,
INT1 pending/enable bit 3 and clear bit 11 at $F000E0, INT2 write at $F000E2,
and fixed vector $40 in its errata. Level 2 follows the
[pinned MAME implementation](https://github.com/mamedev/mame/blob/2f6acb4e2fb7f6b8187a5d818a3d38d63775c397/src/mame/atari/jaguar.cpp),
an implementation assumption, not an IPL fact established by that TRM.

The scheduler is explicit software policy: one boundary chooses eligible IRQ,
otherwise instruction, otherwise stopped idle tick while PIT0 is nonzero. Each
committed step advances one virtual tick. Divisor writes restart a full period
at the instruction end and skip decrement on that write's tick. Following ticks
decrement; zero latches pending, reloads the period, and eligibility is sampled
at the next boundary. This first-edge phase is not a physical timing claim.
Priority-restored is bookkeeping set by INT2 and cleared by entry, separate from
IRQ eligibility; no GPU/blitter arbitration is modeled.

Hand trace: four setup instructions, STOP's tick (countdown 7), seven idle ticks,
one IRQ entry, five handler instructions, two resumed-main instructions. Thus
12 retired instructions, one IRQ, seven idle ticks, 20 actual steps/ticks. Entry
writes frame bytes `20 00 00 00 10 26` at $1FFFFA (SR then next PC), sets mask 2,
and RTE restores SP=$200000 and saved state. The marker and frame assertions
are independent of timer-pending inspection. PIT0 disabled, source disabled and
SR-masked variants are run with the same request and assert absent handler,
pending/enable/mask and WAITING/BUDGET separately.

Only named word MMIO is implemented. Write-only reads, reserved INT1 bits,
long MMIO, odd/unmapped addresses, invalid vector/frame/return and unsupported
SR changes fault before instruction/entry writes commit. Max divisors yield
exact period 4294967296 in uint64_t. All timer/counter/input/fault state resets
on reset/load. The timer image has its own digest in the build manifest and the
same original-source/no-assets/no-imports/local-use/license-pending ledger.

The changed timer variant uses divisor 5: period 12, marker $1234567A,
11 idle ticks, 12 retired instructions plus one IRQ and 24 total steps. The
public-API replay test interleaves both programs with different masks on each
pad port, pauses one at its pending-event boundary, resets/faults/destroys the
other and then completes the survivor. It compares named counters, PC/SP/SR,
TOM state, pads and RAM markers. Whole-run and one-step partitions agree;
zero/refused calls do not sample input. This is software instance ownership and
sampling evidence; guest controller scan support remains separate.


The generic headless `run` command accepts any admitted supported program; it
contains no fixture filename/digest/opcode recognition. Its checked process
examples use the public observations and hand-traced markers above, including
changed divisor/immediate and distinct fixed pad masks. A terminal stop and
matched explicit expectation are separate reported conditions.
