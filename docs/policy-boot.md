# Policy boot (profile 6)

This page is the contract for the profile-6 policy boot. It states an emulator
policy choice, not a retail boot, and it is not a claim that any cartridge runs.
The support boundary stays in the [support page](supported.md); this page states
how the machine enters a cartridge image and how a bounded run from that entry is
classified.

## The reset source

- **The 68000 reads its reset vectors from address zero.** At reset the 68000
  reads the initial supervisor stack pointer from `$000000` and the initial
  program counter from `$000004` (Documented; MC68000UM §5.5 p.5-29 and §6.3.1
  p.6-11).
- **Those reads reach the boot ROM, not the cartridge.** Until `MEMCON1` is
  written, the 2 MiB boot-ROM window repeats every 2 MiB, so the two reset reads
  come from the boot ROM at `$E00000` and `$E00004` rather than from the cartridge
  (Documented; TRM rev. 8 p.9).
- **The cartridge is shadowed at reset.** The cartridge image mapped at `$800000`
  is shadowed until the memory configuration changes (Documented; TRM rev. 8
  p.9).
- **The boot ROM contents are undocumented.** The boot ROM's contents and the
  values it supplies as reset vectors are explicitly undocumented (Documented;
  TRM rev. 8 p.133).
- **A cartridge has no honest "from reset" meaning.** Because the reset vectors
  come from the boot ROM, the honest starting state for a cartridge is the state
  the boot ROM hands over, which is third-party-reported and never labelled
  primary (Third-party). The documented program start is `$802000` (Documented;
  TechRef V10 p.32 and TechOver V10 p.14), adopted here as Policy.

## Provenance labels

Every claim in this contract carries one of four labels:

- **Documented** — a primary manual, with the exact section, stated as a fact.
- **Policy** — a stated emulator choice the manuals do not settle.
- **Third-party** — cited but not authoritative; a secondary or emulator-derived
  report.
- **Conventional** — widely reported with no primary source.

Documented, Policy, Third-party and Conventional stay distinct. Documented is
used for the reset mechanics and the manual's section citations; Policy for the
entry values this model chooses; Third-party for the boot-ROM handover values
reported by other emulators; Conventional for any widely-reported value with no
primary source. A third-party handover value is never relabelled Documented or
primary.

## The policy entry state

The policy entry state is enumerated field by field. Each row names the policy
value, its label, the basis and the rejected alternative, so the rejected choice
stays visible rather than deleted.

| Field | Policy value | Label | Basis | Rejected alternative |
|---|---|---|---|---|
| PC | `$802000` | Documented; program start adopted as policy | TechRef V10 p.32; TechOver V10 p.14 | `$800404` header read (third-party; not the entry) |
| SSP | `$1FFFFC` | Policy; Atari development-system recommendation | TechOver V10 p.14 | `$4000` (third-party retail report) |
| SR | `$2700` | Policy; 68000 documented reset SR | MC68000UM §5.5 p.5-29 | `$2000` (third-party handover, IPL 0) |
| D0-D7 | zero | Policy; matches existing reset | `src/machine.c:187-188` | undefined at 68000 reset |
| A0-A6 | zero | Policy; matches existing reset | `src/machine.c:187-188` | `A0 = start` (third-party) |
| USP | zero | Policy | Deterministic entry; the manual leaves the reset value open | unspecified |
| vector table | zeroed | Policy | No boot ROM is executed, so no vectors are installed | boot-ROM or DRAM vectors |
| RAM | cleared | Existing reset behaviour | `src/machine.c:182` | boot-ROM residue |
| devices | reset defaults | Existing reset behaviour | `src/machine.c:183` | boot-ROM-initialised video, OLP, GPU, DSP and I2S |
| synthetic PIT | present | Existing behaviour, stated | Existing profile-5 TOM time base | real TOM timer |
| handoff | absent | Structural | No JWH handoff container is loaded | JWH handoff container |

The ten-class table in this contract assumes profile 6 is created with
`development=1` and `exceptions=1`. The two descriptor fields are
`src/machine_internal.h:87` (`development`) and `:90` (`exceptions`). The
`JW_STOP_OUTPUT` yield is gated on `development` at `src/machine.c:580-584`, and
the exception, user-mode and interrupt gates are at `src/machine.c:291`, `:295`
and `:507`. Phase 67 implements the descriptor; registering profile 6 without
either flag changes the yield rule and the exception/user-mode class. The raw
cartridge profile kind also arrives in Phase 67 as a separate kind, not an
add-alongside of the existing direct-load kinds.

## Known divergences from a real handover

Every knowing difference from a real handover is named here, each with the state
a real handover installs and the state the policy boot installs instead.

| Difference | A real handover | The policy boot |
|---|---|---|
| Stack pointer | `$4000` (third-party retail report) | `$1FFFFC` (policy) |
| Status register | `$2000` with IPL 0 (third-party handover) | `$2700` with IPL 7 (policy) |
| A0 | the start address (`A0 = start`, third-party) | zero |
| Boot ROM | executed from its reset vectors | not executed |
| Normal-path device state | video, vector `$100`, OLP, GPU and DSP residency, I2S installed by the boot ROM | reset defaults |
| Memory map | reset-time ROM0 overlay | fixed post-MEMCON1 map |
| Vector table | installed by the boot ROM | zeroed |
| Timer | the real TOM timer | the synthetic PIT |

A fault attributable to any row above is `boot_state_divergence`, not a decode or
mapping bug: the guest is reading or writing state the real handover installs and
the policy boot omits. A row is recorded and handed off, not closed by modelling
the boot ROM in this milestone.

## Bounded run: budget and stopping rules

The Phase 69 run is bounded at 4,000,000 work steps across calls, a 30-minute
wall-clock box, 1 replay and 0 fixes, and total exhaustion is recorded as an
outcome, never a blocker.

## Blocker classification (ten outcomes)

A run ends in exactly one of ten outcomes, each with the evidence that
distinguishes it and the decision it triggers.

## Non-blocker outcomes

Yields, per-call budget stops, total exhaustion and harness errors are recorded
dispositions, not blockers.

## Predicted first blocker

The pre-registered prediction is a device-register or exception surface, with
`boot_state_divergence` as the runner-up.

## Rights position and enforcement

No boot ROM, firmware or BIOS image is bundled or needed, and
`tools/check-public-tree` enforces the position.
