# Jaggywar

An Atari Jaguar emulator project with one deterministic native machine and an
original authored catch game. A partial supervisor-mode 68000, selected
TOM timer/interrupt/Object Processor video and JERRY serial output run the
guest-owned rules, pixels and finite cues through experimental API 3/profile 2.
The independent public replay checks the entire declared software output; the
selected macOS host adds bounded shown-window presentation. Full CPU/device
coverage, physical timing/playback, retail boot and general game compatibility
remain unqualified. The [support page](docs/supported.md) states what is and is
not supported.

Profile 6 is a policy boot that admits one raw cartridge image into a labelled
entry state and claims no running title; see the
[support page](docs/supported.md#profile-6-policy-boot).

Core prerequisites: a C11 compiler and CMake 3.20 or newer; no SDL, firmware,
retail game or downloaded toolchain. Selected native-host qualification also
requires existing external SDL3 3.4.10 and a Darwin arm64 desktop session.

```sh
cmake -P cmake/Verify.cmake
build/verify-debug/jaggywar-headless profile --profile 1
build/verify-debug/jaggywar-diagnostic timer build/verify-debug/manual.jgd
build/verify-debug/jaggywar-headless run --profile 1 --content build/verify-debug/manual.jgd --steps 200 --pad0 16 --pad1 512 --observe 6144:8 --expect 12345678c0de0001
build/verify-debug/jaggywar-av-diagnostic build/verify-debug/manual-av.jgd
build/verify-debug/jaggywar-headless capture --profile 1 --content build/verify-debug/manual-av.jgd --steps 120 --pad0 16 --pad1 0
cmake --install build/verify-debug --prefix "$PWD/build/local-install"
```

The canonical command builds/checks Debug and Release, validates the required
inventory and propagates failures. Add supported ASan/UBSan coverage with
`cmake -DJW_VERIFY_SANITIZERS=ON -P cmake/Verify.cmake`.
Each build records its verification scope in `VerificationScope.cmake`: POSIX
includes the positive file-backed CLI/A/V route, while Windows records native
coverage, the required host-admission refusal case and the file-route cases that
are unavailable. The refusal seam does not qualify Windows runtime file I/O or
capture.
Tests assert hand-traced instruction, RAM, timer, frame and replay outcomes;
changed guests and deliberately wrong expectations must change/fail results.
Missing/skipped output, malformed JSON, crash, timeout and harness failure are
rejected, with failure logs retained in ignored build directories.

The runner uses fixed logical input and bounded guest work, with RAM observations
limited to 256 bytes. Steps/ticks are software units, not Jaguar cycles or host
time. It reports retired instructions, interrupt entries and idle ticks separately.
A matching marker cannot override a fault or exhausted work budget. No expectation
means the runner reports observations without an independent semantic verdict.

The [A/V diagnostic](docs/av-diagnostic.md) documents original fixture rebuilds,
full pixel/sample traces, source revisions and separate rights records. Capture
success means bounded fault-free observation; native BUDGET is completed=false,
and missing output cannot pass semantic qualification.

The [native contract](docs/native-contract.md) defines ownership, failure state,
CLI exits and capability limits. The [diagnostic ledger](docs/diagnostic.md)
provides source/rebuild/hand-trace provenance; per-build manifests record actual
source/image digests and tool identities. The [reproduction guide](docs/reproducible-evidence.md)
explains the independently built relocated consumer, exact local archive,
fresh run receipts, bounded host samples and failure controls. Software semantics
and repeatability remain distinct from physical accuracy and gameplay.

## 320×240 headless bitmap

Profile 3 is an explicit native opt-in for a 320×240 RGB16 field. Query it, then
capture the authored guest's full field that the canonical command builds:

```sh
build/verify-debug/jaggywar-headless profile --profile 3
build/verify-debug/jaggywar-headless capture --profile 3 --content build/verify-debug/bitmap320.jgd --steps 1000000 --pad0 0 --pad1 0
```

The [native contract](docs/native-contract.md#320240-profile) describes
selection and output. The SDL host and libretro core do not offer this profile.

## Profile 4: guest-visible exceptions

Profile 4 is an explicit native opt-in for guests that take 68000 exceptions: TRAP,
TRAPV, CHK, divide by zero, illegal, line-A and line-F words and the privilege
violation reach guest handlers through the vector table, with user and
supervisor mode. Query it, then run the authored exceptions guest the canonical
command builds:

```sh
build/verify-debug/jaggywar-headless profile --profile 4
build/verify-debug/jaggywar-headless run --profile 4 --content build/verify-debug/exceptions.jgd --steps 1000000 --pad0 0 --pad1 0 --observe 12288:216
```

The guest takes twelve exceptions and stops after 232 software steps; the
observed bytes are its log. The [native contract](docs/native-contract.md#profile-4-guest-visible-exceptions)
defines the frame, the vectors, the failed-delivery fault and what profile 4 leaves out of scope (address and bus errors, trace). The SDL host and libretro core do not offer
this profile, and profiles 1 to 3 keep faulting on these conditions.

## Profile 5: the DSP

Profile 5 is an explicit opt-in that adds a synthetic TOM time base and runs
programs on the JERRY DSP, which can produce the serial audio itself. Hearing DSP
sound currently needs the native API, with your own code playing the returned
samples, or the diagnostic
[libretro handoff build](docs/libretro.md#diagnostic-cartridge-handoff); the SDL
host and the default libretro core create profile 2. Timing and sound are not
checked on hardware; see the [support page](docs/supported.md#graphics-and-audio-hardware)
and the [DSP contract](docs/native-contract.md#profile-5-dsp). Profile 5 also
delivers the manual's group-0 vector-3 address-error frame for an odd width>1 RAM
data access; see the [profile 5 contract](docs/native-contract.md#profile-5-tom-time-base).

## Compiled C guest

The canonical command also runs a recorded, independently authored C program on
the emulated 68000. Headless, it stops within 100000 software steps with `JCOK`
and the result 355149, and its final ball state matches a host compile of the
same source. This is development direct load, not retail boot, with no video
standard, cartridge, EEPROM, controller or accessory claim. CPU coverage is
still partial. The [compiled guest guide](docs/development-guest.md#compiled-c-guest)
records the sources, tools, run commands and terms.

## Linux libretro play

The optional Linux x86-64 [libretro core](docs/libretro.md) runs the original
Catch game. The canonical command includes the independent ABI gameplay check
on Linux x86-64.

The [Steam Deck playtest guide](playtest/STEAM-DECK.md) covers the standalone
RetroArch and ES-DE route. The [verification guide](playtest/VERIFICATION.md)
describes how to build and check a local playtest archive.

## Authored gameplay and local delivery

The selected full local command is:

```sh
cmake -DJW_VERIFY_NATIVE_HOST=ON -DJW_VERIFY_SANITIZERS=ON -P cmake/Verify.cmake
```

Its Release gameplay artifact is separate from the existing Core/diagnostic
artifact. It carries the public package, exact installed host, original catch
image/source/recipe/provenance, standalone public client and guides. The host
runtime remains external. Extracted-only replay checks all 43 fields, 112
stereo pairs and 155 ordered events; a different fixed input has its own
43/80/123 outcome. The fixed developer window check stays shown in the
background, checks readback/presentation and refuses owned keyboard focus.
Ordinary interactive play keeps conventional activation and keyboard controls.

<!-- gameplay-support-reference: prefix/share/doc/jaggywar/reproducible-evidence.md#gameplay-support-v1 -->
Use the [versioned packaged support instructions](docs/reproducible-evidence.md#gameplay-support-v1)
for exact explicit-prefix configure/build/replay and host commands, payload
paths, runtime requirements, rights categories and unqualified limits. In an
extracted package use the [packaged support section](prefix/share/doc/jaggywar/reproducible-evidence.md#gameplay-support-v1).
The machine-readable current artifact/receipt and final owner-local identity
are retained by the local verification/delivery records; this README does not
freeze a mutable build path or archive digest.

The API is experimental with no stable ABI. See the
[planning setup](PLANNING.md) for optional OpenGSD access and where
to keep local inputs and evidence. The public build and tests are self-contained.

## License

Jaggywar is licensed under the [Apache License 2.0](LICENSE). Third-party files
keep their own terms: the libretro API header
(`src/libretro/libretro.h`, MIT), the SingleStepTests notice in
`tests/SingleStepTests-MIT.txt` and the compiled guest in `fixtures/compiled`
(MIT-0 sources; the linked image also contains libgcc, see its
[notices](fixtures/compiled/NOTICES.md)). External tools and runtimes are not bundled.
