# Jaggywar project instructions

## Start here

OpenGSD work uses the optional private checkout documented in
[planning setup](PLANNING.md). When it is mounted, read
`.planning/AUTONOMY.md`, `.planning/config.json` and the current state and active
workstream before acting. For initial setup, also read
`.planning/bootstrap/START-HERE.md`, `PROJECT-SEED.md` and `EMULATOR-DNA.md`.
Use `sh tools/planning sync` at planning checkpoints. Keep OpenGSD
`commit_docs` disabled so its documentation commits skip the public checkout.

The owner selected **Jaggywar** as the name for an **Atari Jaguar** emulator.
Keep this spelling. Name selection is not trademark clearance.

## Engineering and product direction

- Aim for accurate, performant, useful Jaguar emulation. Keep the full goal
  ambitious and sequence independently verifiable profiles. Identify concrete
  value beside existing emulators without inventing a market gap.
- Prefer portable C for emulator/core implementation. Choose the edition and
  toolchain from actual requirements; reopen C++ or Rust only for a concrete
  need. Prefer a small local implementation or rights-compatible copied snippet
  over a new dependency when it is simpler to maintain. Keep dependency trees
  small and flat; justify genuine dependencies and their lifetime cost.
- Design one deterministic machine with an explicit public API before adapters.
  Define instance lifetime, ownership, errors, supported configurations, content
  admission, logical input sampling, bounded guest work, raw A/V, reset,
  persistent media and optional snapshots. Specify failed-operation state.
- Keep host clocks, files, controller mapping, UI, presentation and durable
  storage outside machine behavior. Optional libretro bridging must not weaken
  the native API. Consider LibFuturo early, and qualify any real route through
  an independent installed consumer; no Jaguar route is qualified by this pack.
- Treat the 68000, TOM GPU/Object Processor/blitter/video, JERRY DSP/timers/I/O,
  shared memory and interrupts as an interacting machine. Check silicon and
  manual revisions. A loop per processor or matching emulator hash is not
  evidence of correct bus timing.
- Separate retail cartridge Jaguar from the Jaguar CD expansion, CoJag arcade,
  prototypes and development hardware. Make PAL/NTSC, boot, cartridge mapping,
  EEPROM, controller/keypad and accessory support explicit. Do not silently
  expand the first profile to every peripheral or content format.
- Admit untrusted content with bounded sizes/work and explicit format/byte-order
  rules. A debugger executable/direct-load path is distinct from retail boot.
- Automate meaningful tests with semantic assertions, boundary/error cases and
  negative controls. Keep deterministic regression checks, independent accuracy
  evidence, performance and subjective/physical qualification distinct.
- Firmware, games, saves, toolchains, test sources and generated binaries each
  need their own provenance and rights review. Public availability or an
  emulator's embedded BIOS does not grant redistribution rights.

## Workflow and communication

Follow `.planning/AUTONOMY.md` when mounted. Carry selected scope through planning,
implementation, required local/CI checks, review, fixes and bounded retests.
Do not add routine acknowledgment gates. Ask only for material scope,
authority, risk, cost, irreversible choices or required milestone boundaries.
Research independent questions and use authorized delegation when it saves
time; otherwise work inline. Preserve explicit stops and resource limits.

For milestone scoping and phase discussions, follow the research and synthesis
policy in `.planning/AUTONOMY.md`: focused subagent fan-out, primary sources,
relevant stakeholder lenses, tradeoffs and an adversarial pass, stopping at
diminishing returns. For verification, CI and release/CD work, follow its
automation and efficiency policy; automate useful checks early and hand off
only conditions that require human judgment or access.

Keep a rolling product roadmap with immediate, near-, mid- and long-term
priorities, source-backed lessons and concise state. At each milestone boundary,
refresh the roadmap from actual results and owner feedback. Fan out on the
remaining high-value options, run an adversarial pass, and scope the strongest
next milestone with its tradeoffs, evidence and selection conditions. Save the
recommendation and rationale before handing off so a fresh session can use them.
Keep proposed next-milestone scope subject to the owner's selection.
Distinguish owner decisions, primary-document facts, code observations,
historical reports, measured results, inference and recommendations. Keep one
canonical local verification command aligned with required CI; inspect measured
critical-path waste after runs without weakening evidence. Release the exact
tested artifact at milestone close when rights and publication authority allow.

Speak plainly as an engineering colleague. Give updates when facts change;
end with the outcome, remaining blocker and next actor. Keep detailed receipts
in project artifacts. Human checks should cover judgments or physical/external
conditions automation cannot establish.

## Self-contained project boundary

Project files and builds must work without private context. Cite public
references directly. Do not copy private-workspace locators/history, private
IDs, personal information, business records, credentials, game inventories,
protected SDK material, firmware, retail games or raw saves into public files.
Keep owner-specific inventories, machine settings, local paths, raw logs and
private test results in ignored `.local/` or outside the checkout. Review
evidence before moving any of it into a public tracked file.
