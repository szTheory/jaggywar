# Policy boot (profile 6)

This page is the contract for the profile-6 policy boot. It states an emulator
policy choice, not a retail boot, and it is not a claim that any cartridge runs.
The support boundary stays in the [support page](supported.md); this page states
how the machine enters a cartridge image and how a bounded run from that entry is
classified. The [probe report](policy-boot-probe.md) records how the private
bounded run ended.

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

Every claim in this contract carries one of the labels below: four provenance
labels that state how the claim is grounded, and three status labels that record
the emulator's existing behaviour or a structural property rather than a manual
claim.

- **Documented** — a primary manual, with the exact section, stated as a fact.
- **Policy** — a stated emulator choice the manuals do not settle.
- **Third-party** — cited but not authoritative; a secondary or emulator-derived
  report.
- **Conventional** — widely reported with no primary source.
- **Existing reset behaviour** — the current emulator already produces this state
  at reset; an observation about the model, not a manual claim.
- **Existing behaviour, stated** — current profile behaviour named here rather
  than newly specified.
- **Structural** — a structural property of the policy entry, such as a component
  absent by construction.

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
| D0-D7 | zero | Policy; matches existing reset | `src/machine.c:255-256` | undefined at 68000 reset |
| A0-A6 | zero | Policy; matches existing reset | `src/machine.c:255-256` | `A0 = start` (third-party) |
| USP | zero | Policy | Deterministic entry; the manual leaves the reset value open | unspecified |
| vector table | zeroed | Policy | No boot ROM is executed, so no vectors are installed | boot-ROM or DRAM vectors |
| RAM | cleared | Existing reset behaviour | `src/machine.c:250` | boot-ROM residue |
| devices | reset defaults | Existing reset behaviour | `src/machine.c:251` | boot-ROM-initialised video, OLP, GPU, DSP and I2S |
| synthetic PIT | present | Existing behaviour, stated | Existing profile-5 TOM time base | real TOM timer |
| handoff | absent | Structural | No JWH handoff container is loaded | JWH handoff container |

The ten-class table in this contract assumes profile 6 is created with
`development=1` and `exceptions=1`. The two descriptor fields are
`src/machine_internal.h:91` (`development`) and `:94` (`exceptions`). The
`JW_STOP_OUTPUT` yield is gated on `development` at `src/machine.c:648-651`, and
the exception, user-mode and interrupt gates are at `src/machine.c:363`, `:364`
and `:617-619`. Phase 67 implemented the descriptor with both flags set;
registering profile 6 without either flag would change the yield rule and the
exception/user-mode class. The raw cartridge profile kind also arrived in
Phase 67 as a separate kind, not an add-alongside of the existing direct-load
kinds. The profile-6 descriptor itself
is at `src/machine.c:31-32`.

Profile 6 offers no object-list video: `jw_profile_query` reports
`video_available=0` with zero maximum video dimensions, because the descriptor
accepts no attribute phrase. A guest that enables VMODE therefore cannot produce
a field; the object-list render faults as a policy-configuration gap, not as an
unexpected missing device.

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

The budget for the Phase 69 run was fixed in advance. These figures are the
limits set for it, not a record of what the run enforced. The run was to be
bounded at 4,000,000 work steps summed across calls, a 30-minute wall-clock box,
1 replay and 0 fixes. It stopped before guest execution.

`JW_MAX_WORK_STEPS` is 1,000,000 per call, and `jw_machine_advance` refuses a
larger request with `JW_LIMIT_EXCEEDED` (`src/machine.c:597`), so the harness
must loop; four times the per-call cap is headroom over the single-run admission
cap, not a target.

`JW_STOP_OUTPUT` is a yield on a `development` profile (`src/machine.c:648-651`)
and consumes no blocker slot. A per-call `JW_STOP_BUDGET` means the call reached
its requested step target and the harness continues; it is not total exhaustion.
Total exhaustion — the summed `actual_steps` reaching 4,000,000, or the 30-minute
box expiring — is recorded as an outcome and is never a blocker.

Reproducibility is defined against one replay. A blocker is reproducible when the
private record is complete enough that an independent replay must yield the same
class — the entry state, the step count, the class and the distinguishing
evidence — and the machine is deterministic by construction. A second replay is
outside the budget, so a run is not executed twice to prove it; an incomplete
record is `insufficient evidence`, never a guessed class. `JW_STOP_NO_WORK`,
`JW_STOP_NOT_READY`, `JW_STOP_EXECUTION_UNAVAILABLE` and `JW_STOP_ERROR` are
non-blockers.

## Blocker classification (ten outcomes)

A run ends in exactly one of ten outcomes, each with the evidence that
distinguishes it and the decision it triggers.

| # | Class | Reachable when | Distinguishing evidence | Decision |
|---|---|---|---|---|
| 1 | Content-admission refusal | `jw_machine_load` returns non-OK before any machine state changes | the status code, the failed check, the size, format and entry values, and that no machine ran | Stop. Admission is incomplete; correct it before any execution claim; not a guest blocker. |
| 2 | Missing instruction | `JW_FAULT_UNSUPPORTED_OPCODE` with `fault_opcode_valid=1` and a word that is legal or privileged in the manual-derived table but outside profile 6's accepted set | `fault_pc`, the opcode word, the image offset and the accepted-set comparison | Stop. Record the opcode class; no decode fix in this milestone; hand off to next-milestone scoping. |
| 3 | Device access refused | `JW_FAULT_ADDRESS` or `JW_FAULT_DEVICE` at a TOM or JERRY register address | the `fault_address` region, the width and alignment decoded from `fault_opcode`, the register-map row and the exact-profile-5 gate | Stop. Record the register family and region; no device model this milestone; hand off. |
| 4 | Mapping error | a refused access at an address that should be valid (RAM or inside the admitted image), a cartridge-window address past the admitted length, or a vector or mapping inconsistency | the address, width, expected region, an independent read of the image bytes and the image offset | Stop. Treat as an emulator defect; fix the map before any further run; re-run only under a new budget decision. |
| 5 | Exception taken to an uninitialized vector | an exception is delivered, the vector slot reads 0, and PC becomes 0 | the zero vector slot via `jw_machine_read_ram`, `pc == 0`, the supervisor SR and the step index | Stop. Record as a policy-entry consequence; do not report a guest decode gap; a vector-table policy belongs to a later milestone. |
| 6 | Entry-state divergence (`boot_state_divergence`) | the guest reads or writes state the real handover installs but the policy boot omits (video, vector `$100`, OLP, GPU or DSP residency, I2S, the MEMCON1 map) | the address or vector, the divergence-table row, the documented normal-path state and the policy table row | Stop. Record the missing handover element; do not model the boot ROM; hand off. |
| 7 | Exception/user-mode model not enabled | a legal exception-gated opcode (TRAP, CHK, privilege) faults as unsupported while profile 6's exceptions flag is 0, a configuration error | the opcode classification, the profile descriptor flag and the absence of vector delivery | Stop. Correct the profile configuration before any classification; re-run only under a new budget decision. |
| 8 | Policy-configuration gap | a blocker caused by the profile's own wiring — a device gate exact to profile 5, a disabled decode set or a wrong descriptor field — and not by a missing model | the profile descriptor or gate, the divergence or policy table row and the fault record | Stop. Correct the configuration; do not widen the model. |
| 9 | Missing-device wait | `JW_STOP_WAITING` with `stopped=1` and no modelled pending source | the STOP instruction, the SR IPL, the enabled and pending TOM, vertical-interrupt or object sources, and no device active | Stop. Record the wait condition and the absent source; do not call it a guest stop; hand off. |
| 10 | Insufficient evidence (default) | the record cannot distinguish: a host timeout, a crash, a non-reproducible result, missing fields or an inconclusive wait with a modelled source | the absence of the required fields | Stop. Record inconclusive; do not guess a class; do not spend beyond the budget. |

`JW_STOP_WAITING` splits into the missing-device wait (class 9) when no source is
modelled and the inconclusive default (class 10) when a modelled source is
pending. The default class is `insufficient evidence` whenever the record cannot
distinguish.

The enum-to-class completeness map below makes sure no fault or stop value falls
through silently:

| Observed value | Classification |
|---|---|
| load returns non-OK | 1 Content-admission refusal |
| `JW_STOP_GUEST_FAULT` + `JW_FAULT_UNSUPPORTED_OPCODE` | 2 Missing instruction only if the word is legal or privileged and outside the accepted set; otherwise 4 Mapping error or 10 Insufficient evidence |
| `JW_STOP_GUEST_FAULT` + `JW_FAULT_ADDRESS` | 3 Device access refused for TOM or JERRY; 4 Mapping error for RAM or cartridge expected-valid or past-image; 5 or 6 for a vector or handler fetch |
| `JW_STOP_GUEST_FAULT` + `JW_FAULT_DEVICE` | 3 Device access refused or 8 Policy-configuration gap |
| `JW_STOP_GUEST_FAULT` + `JW_FAULT_STATUS` | 8 Policy-configuration gap only if an exceptions-enabled profile mishandles a status-register write; otherwise 10 Insufficient evidence. On the 68000 this is a guest fault for illegal SR bits (SR write, RTE, per-step check), not a DSP-only code. |
| `JW_STOP_GUEST_FAULT` + `JW_FAULT_DIVIDE_BY_ZERO` | with `exceptions=1` this should deliver vector 5; if it faults, 7 or 8 |
| `JW_STOP_GUEST_FAULT` + `JW_FAULT_EXCEPTION_DELIVERY` | 5 or 6 (invalid SSP or handler) or 8 Policy-configuration gap |
| `JW_STOP_GUEST_FAULT` with no fault recorded | 10 Insufficient evidence |
| `JW_STOP_WAITING` | 9 Missing-device wait if no modelled source; 10 Insufficient evidence if a modelled source is pending |
| `JW_STOP_BUDGET` | continue (per-call) |
| `JW_STOP_OUTPUT` | yield (continue) |
| `JW_STOP_NO_WORK`, `JW_STOP_NOT_READY`, `JW_STOP_EXECUTION_UNAVAILABLE`, `JW_STOP_ERROR` | non-blocker disposition |
| `JW_FAULT_NONE` and `JW_STOP_NONE` | no fault or stop recorded; a completed run, not a blocker |

The address regions used for classification are: RAM `$000000`–`$1FFFFF`;
cartridge `$800000`–`$9FFFFF`, bounded by the admitted image length; TOM
`$F00000`–`$F0FFFF`; JERRY `$F10000`–`$F1FFFF`; and outside all of these as a
guest fault or a mapping error depending on the expected access. A refused 68000
device access surfaces as `JW_FAULT_ADDRESS`, so classification uses the address
region and the opcode's legal or privileged status, never the fault code alone.

## Non-blocker outcomes

Yields, per-call budget stops, total exhaustion and harness errors are recorded
dispositions, not blockers.

| Outcome | Rule | Disposition |
|---|---|---|
| `JW_STOP_OUTPUT` | yield on a `development` profile; the budget spans calls | continue the run; consumes no blocker slot |
| Per-call `JW_STOP_BUDGET` | the call reached its requested step target | continue; not total exhaustion |
| Total budget exhausted | summed `actual_steps` reached 4,000,000, or the 30-minute box expired | record a negative or inconclusive result; never a blocker |
| `JW_STOP_NO_WORK` | the caller asked for zero steps | non-blocker; host misuse |
| `JW_STOP_NOT_READY` | no content loaded | non-blocker; not reachable after a successful admission |
| `JW_STOP_EXECUTION_UNAVAILABLE` | profile execution unavailable | non-blocker; not reachable on profile 6 |
| `JW_STOP_ERROR` | harness or internal error | non-blocker; failed process evidence |

## Predicted first blocker

**Primary:** device-register or exception surface. The TOM and JERRY gates are
exact to profile 5, so a cartridge that touches a TOM or JERRY register, or that
takes an exception, is the most likely first stop.

**Runner-up:** `boot_state_divergence`. The next most likely stop is a guest that
reads or writes state the real handover installs and the policy boot omits.

The run ended before guest execution, so the prediction is untested; see the
[probe report](policy-boot-probe.md).

## Rights position and enforcement

No boot ROM, no firmware and no BIOS image is bundled or needed, and no signature
or checksum verification is performed or required. The position is enforced by
`tools/check-public-tree`, which applies a 1 MiB size limit, NUL-byte binary
detection and the exact-path allowlist `tools/public-tree-allowlist.txt`, with
planted controls in `tests/TestPublicTree.cmake`.

The residual limitation is recorded: the size and binary block scans the index in
both modes; the allowlisted paths are exempt from the binary check and trusted by
path rather than by content, though they remain subject to the size limit;
historical blobs are not scanned; and a NUL-free binary under 1 MiB evades both
checks.
