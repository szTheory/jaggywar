# Reproduce diagnostic and authored gameplay evidence

## Optional selected native-host qualification

The default commands below remain the SDL-free core/diagnostic route. To require
the selected Darwin arm64 native host, an installed external shared SDL3 3.4.10
runtime/SDK and a GUI-capable desktop are prerequisites:

```sh
cmake -DJW_VERIFY_NATIVE_HOST=ON -DJW_VERIFY_SANITIZERS=ON -P cmake/Verify.cmake
```

This mode requires the same core/guest inventory plus distinct mandatory host
seam stages in Debug, Release and Sanitize. Only Release runs the relocated
installed Cocoa executable; dummy audio is labeled. The early development
window tracer is off, so actual-window evidence is not duplicated per config.
Host stages are bounded to 60 seconds, the window child to 12 seconds within its
15-second software claim, other stages to 120 seconds and the invocation to
600 seconds. Missing/disabled/skip-capable tests, absent/stale/false reports,
unsuccessful children or changed host/checker/guest/runtime hashes fail closed.

Current portable host reports are copied beside each config's canonical
evidence. They bind run/config/compiler/source/workload/runtime and tested
binary/checker identities to the observed raw features, upload/readback/present,
queued cue, cleanup and bounded work/lead metrics. The installed binary, core
exports and portable report pass a private workspace-prefix scan; an injected
known-prefix fixture must fail the same validator. The report also records the
source commit (the 40-hex HEAD the host was built from, or `unknown` when git is
unavailable) and the validator requires it to equal the checkout's HEAD; exact
content identity remains the source digest. Local detailed logs remain
separate. No post-test binary stripping or rebuilding is part of qualification.

The NativeHost install component contains only the exact built host and its
native guide; the Core component contains the library/public header/headless
tool/configuration and diagnostic documentation. Default installation and the
existing installed consumer/archive use Core, keeping that finite diagnostic
artifact honestly core/diagnostic-only. A separate finite combined gameplay
archive qualifies its own extracted public client and the exact copied
installed host. SDL is external, never bundled. Both installed/extracted Cocoa
checks use the fixed pre-init background/no-activation policy, retain shown
readback/presentation and require no owned input focus. Normal play is conventional.

These automated native checks establish adapter semantics and shown-window
presentation. Heard audio, hardware keyboard behavior, compositor scanout,
subjective feel, physical Jaguar timing, broad compatibility and unrun
platforms/hosted CI remain unqualified. The prepared Ubuntu workflow continues
to run only the default core/diagnostic mode, with no SDL/toolchain installation.

Run from a fresh local checkout with CMake 3.20 or later and a C11 compiler:

```sh
cmake -P cmake/Verify.cmake
cmake -DJW_VERIFY_SANITIZERS=ON -P cmake/Verify.cmake
```

The normal command requires Debug and Release. The second also requires the
supported ASan/UBSan configuration; it does not silently omit instrumentation.
Every invocation has a 600-second budget and child/stage limits. Missing,
duplicate, disabled and skip-capable required tests fail discovery; failed,
crashed, timed-out, missing and skipped execution cannot qualify a run. A failed
stage retains its output and unqualified receipt. Do not infer success from an
old directory or a matching image digest.

`build/verification-runs/current.json` identifies this invocation and its actual
configuration, compiler, host, scope, required/unavailable names, stage results
and archive digests. Its `qualified` field becomes true only after every requested
configuration passes. Each uniquely named sibling directory retains the raw
configure/build/discovery/test logs, original fixture manifests, actual consumer
reports, baseline and artifact receipts. Raw logs are preserved; reads/displays
are bounded and any truncation is explicit. Earlier failed runs remain available.
Per-build `Testing/Temporary/LastTest.log` has individual test diagnostics.
Receipt writes reject symlink destinations/ancestors and directory leaves before
publishing through a fresh temporary file and same-directory rename. POSIX
sentinel controls cover the run pointer, artifact pointer and ancestor escape;
these controls do not qualify an unrun filesystem/platform.

## Independent installed consumption

The required installed test installs the already built library, public header,
headless executable, package configuration and docs. It moves the prefix to a
path with spaces, removes the old location, copies only the standalone client
sources and configures a new build. Lookup and imported paths must stay inside
the explicit relocated prefix; package registries and default search paths
cannot rescue it. Negative controls remove config/header/library, poison lookup,
try a private header and attempt sibling/symlink scratch escapes.

The package uses CMake's
[installed target export and relocatable config pattern](https://cmake.org/cmake/help/v3.20/guide/importing-exporting/index.html),
with [package-config helpers](https://cmake.org/cmake/help/v3.20/module/CMakePackageConfigHelpers.html).
Only `Jaggywar::jaggywar` is exported. The source API and exact package version
`0.0.0` are experimental; the planning milestone label does not select a release
version or stable ABI. The instrumented client explicitly enables the same
sanitizer compile/link options as its installed static archive.

## Authored development guest evidence

The checked-in source, build-recipe identity and recorded-byte fixture are
authoritatively pinned in `fixtures/development/provenance.cmake`; the current
recipe digest is repeated in each generated manifest. The production recipe
rechecks those identities, records tool and output hashes, and runs the image
through the public v3 API to a literal D0=42 checkpoint. Required controls
exercise changed source, layout, byte receipts, image digests, tool identity
and target, child-process failure and timeout, outside-root output, symlink
output, preflight log-directory and stdout/stderr leaf symlinks, and a wrong
semantic expectation. Failure logs and each unique build directory stay under
`build/` for inspection.

The default route uses recorded bytes and requires no assembler, network access,
or toolchain lookup. The opt-in route requires the already provisioned pinned
Binutils tools and rebuilds the small guest twice into new directories; it does
not rebuild Binutils. It does not fall back to recorded bytes if a tool or build
step fails.

Run the provisioned acceptance, including Debug, Release and supported
ASan/UBSan, with:

```sh
cmake -DJW_REBUILD_DEVELOPMENT_GUEST=ON \
  -DJW_GUEST_TOOLS_DIR=build/guest-toolchain/obj \
  -DJW_VERIFY_SANITIZERS=ON -P cmake/Verify.cmake
```

Then run the unchanged offline acceptance to establish the default mode:

```sh
cmake -P cmake/Verify.cmake
```

The focused provisioned controls can also run in the tracer build:

```sh
cmake -S . -B build/phase05 -DCMAKE_BUILD_TYPE=Debug -DBUILD_TESTING=ON \
  -DJW_REBUILD_DEVELOPMENT_GUEST=ON \
  -DJW_GUEST_TOOLS_DIR=build/guest-toolchain/obj
cmake --build build/phase05
ctest --test-dir build/phase05 --output-on-failure --no-tests=error \
  -R '^jw_(development_guest(_rebuild|_boundaries|_controls)?|verification_controls)$'
```

The canonical installed check uses the current relocated public client and
image, validates the literal D0=42 checkpoint, then supplies expected D0=41 to
the same image and requires a post-execution semantic mismatch. Missing,
truncated and profile-1 images are recorded as input/format refusals. CTest
orders this case after guest creation and installed-package setup. Its report
and report-control logs are separate from the existing diagnostic report.

Each canonical receipt records the selected mode and current source, tool, raw
image, wrapped image, rights and negative-control metadata. Per-build
`development-guest-manifest.txt`, `controls-manifest.txt`, and the relocated
client's run-specific `installed qualification/development reports/<run-id>/development-report.json` are copied into the
matching `build/verification-runs/<run-id>/{debug,release,sanitize}/` folder.
The current pointer remains `build/verification-runs/current.json`; failed
stages retain their logs and leave the receipt unqualified. The required
inventory includes `jw_development_guest_rebuild`,
`jw_development_guest_boundaries`, and `jw_development_guest_controls` on the
supported POSIX file/evidence route. The control suite checks production
preflight log-directory and stdout/stderr leaf symlink refusals with preserved
outside sentinels. Its compiler-flag-specific helpers and symlink controls are
listed as unavailable in the Windows native/refusal inventory; pure API, guest,
and boundary tests remain required there. This policy does not qualify Windows
runtime or define Windows file-I/O behavior. The supported host route also
requires `jw_installed_development_guest` and `jw_installed_evidence_controls`.
These checks do not qualify gameplay, physical Jaguar
accuracy, hosted CI, or toolchain provenance beyond pinned local identities.

The local archive contains `prefix/`, `consumer/`, `diagnostic/`, `evidence/` and
`manifest.json`. A consumer of an independently extracted copy can run:

```sh
cmake -S /path/to/unpacked/consumer -B /path/to/client-build \
  -DJW_PREFIX=/path/to/unpacked/prefix -DCMAKE_BUILD_TYPE=Release
cmake --build /path/to/client-build
/path/to/client-build/jaggywar-installed-client /path/to/unpacked/diagnostic/av-a.jgd
/path/to/client-build/jaggywar-installed-client /path/to/unpacked/diagnostic/av-a.jgd --benchmark
```

Use absolute paths for the explicit prefix; quote paths containing spaces.
The consumer uses only the installed public API and bounded regular-file input.
It needs neither this source tree nor a private header. The full automated route
also creates a new build from the extracted archive and reruns the real client.

## What the semantic and replay checks establish

The original [A/V guest and independent hand trace](av-diagnostic.md) define the
oracle. At 120 software steps it retires 30 instructions, idles 90 ticks, produces
one complete 16×2 XRGB field and one S16 stereo pair, and remains at BUDGET rather
than terminal completion. Released input yields `[16384,-16384]`; A-only yields
`[8192,-24576]` and changes exactly the two declared red pixels to blue. All 32
pixels, samples, cadence, metadata and meaningful public state fields are checked.
Borrowed data is copied before the next committed call or destruction.

Fresh, reset and 1/29/61/2/27-step partitioned runs must match the independent
oracle and each other. This is software repeatability evidence. The literal
oracle establishes the declared source-backed diagnostic semantics; physical
Jaguar timing, raster, serial DAC, controller wiring and board accuracy remain
unqualified. The diagnostic profile has no persistent media and snapshots are
unavailable, so no hidden persistent media state participates in these runs.

The same checker used by successful installed qualification rejects wrong,
constant, absent, malformed and wrongly typed output, including numeric-key
objects masquerading as arrays. Actual wrong-format input, a guest/device fault
after earlier valid A/V, process crash, one-second timeout and harness failure
are separately observed and rejected. A valid-looking report cannot override a
failed process. Baseline and archive checkers also reject stale/failed receipts.

## Bounded host measurements

`diagnostic-av-released-120` runs the complete untimed semantic gate, then exactly
five fresh create/load/120-step/validate repetitions. Every repetition uses the
same literal semantic helper. The POSIX monotonic host clock stays in the client;
no clock or file access enters machine behavior. Reports separate create, load,
advance-and-output-consumption and final validation nanoseconds, plus clock
resolution and compiler/configuration/OS/architecture. Input/image identity is
recorded separately. Cleanup and initial file I/O are outside those intervals.

There is no speed threshold or automatic resampling. Unsupported timing is
explicitly unmeasured. Intervals below clock resolution produce
`inadequate_resolution`, retain raw samples and do not qualify throughput.
Negative intervals, missing repetitions, wrong work and failed semantics reject
the evidence. Software steps are never converted into physical Jaguar MHz.

The local 2026-11-10 normal-run observation used AppleClang 21.0.0.21000101,
CMake 4.4.3, Darwin arm64, Debug/Release and a reported 1,000 ns clock resolution.
The five Release advance/consume intervals were 1,000 ns each, while some final
validation intervals were zero. That sample set is resolution-limited; it is no
general emulator speed claim. Current raw values remain in each run's baseline.
Resident memory, power, presentation latency, gameplay and other hosts were not
measured.

The corresponding normal canonical route took 17 seconds. CTest accounted for
7.88 seconds Debug and 7.32 seconds Release. The copied installed client took
0.78/0.74 seconds, package controls 1.38/1.38, installed evidence 0.53/0.47,
baseline 0.55/0.52 and archive qualification/controls 1.60/1.25. Install/configure
were below the one-second stage timer; the Debug copied-client build crossed one
second. The earlier raw A/V and progress failure controls each cost about one
second. These are one-run observations, not latency guarantees.

Process/configuration and required negative controls dominate this tiny guest.
Separate Debug/Release and test-seam builds have distinct failure coverage;
the second independent client build proves archive consumption. There are no
runtime fetches, new frameworks or speculative matrix cells. No cache or extra
concurrency is justified by this short run; preserve evidence before optimizing.

## Exact local artifact and rights

`build/verify-release/ArtifactCurrent.json` points to the local Release archive
relative to that build directory and records its exact SHA256. Debug and
instrumented artifacts are separately labeled. Only an archive from a qualified
current canonical run is a local delivery candidate. It is not a published release.

Packaging starts from the already qualified installed bytes and diagnostic,
with a finite file allowlist. It records normalized paths, sizes/digests, relevant
source identity and dirty status, actual tools/configuration and oracle provenance.
Members are inspected before extraction; paths, links, duplicates, count and
expanded sizes are bounded. Extracted files must match the manifest and a new
public-only client must pass. The original archive is rehashed afterward.
Tamper controls use isolated copies; failed artifacts are retained as unqualified
by the enclosing run. This harness qualifies locally authored bundles, not an
arbitrary external-archive import service.

The portable manifest separately records original source/guest, original embedded
bitmap/palette, generated image, generated binaries, compiler/tools and notices.
No protected SDK, firmware, retail game or imported asset is included. Project
material is licensed under Apache-2.0 and binary redistribution review remains pending; public
availability of reference documents supplies no redistribution permission.
No publication or release channel is chosen here.

## Prepared CI and unrun scope

The workflow runs on a push to `main`, on pull requests and on manual dispatch.
A newer push to a pull request cancels its older run. Each commit pushed to
`main` and each manual dispatch on `main` has its own concurrency group, so
those runs are neither cancelled nor replaced. A newer manual dispatch on any
other branch cancels the older dispatch run for that branch. Known gaps: a push to a branch
with no open pull request gets no run, and neither does a pull request with a
merge conflict. Hosted behavior of these triggers is shown only by a hosted run.

On Linux x86-64 the gate first runs a handoff lane in `build/verify-handoff`:
the prepared-CI, support-document and Git-attribute checks, then a build with
`JW_LIBRETRO_CARTRIDGE_HANDOFF` on and its original libretro tests. It fails if
a named test is missing, skipped or not run. The Debug and Release trees keep
the option off. The prepared-CI test fails on any host if the lane's guard,
stages, option or test names leave `cmake/Verify.cmake`.

The pull-request workflow invokes the identical normal command on one ubuntu-24.04
build job. It has pinned official actions, read-only contents permission, bounded time
and a nonbinary evidence allowlist. Failure evidence uses the documented
[`!cancelled()` condition](https://docs.github.com/en/actions/reference/workflows-and-actions/expressions)
and [artifact retention inputs](https://docs.github.com/en/actions/tutorials/store-and-share-data).
Local source-policy and weakening checks validate this constrained file; they are
not GitHub's YAML parser or an actual hosted run.

A pull request also checks the required test inventory against its base commit.
`cmake/CheckRequiredInventory.cmake` configures the base tree and the head with
the same options and fails when a name leaves the required set, so a green run
cannot be bought by dropping a test. It runs before the gate and costs seconds.
Each build job then writes the gate's own stage seconds to the run summary with
`cmake/GateTimings.cmake`, so the critical path is visible on the run page
without a second job or an API call.

The tested local POSIX route includes file-backed CLI/A/V, installed consumption,
baseline and archive checks. The Windows native/refusal configuration lists
positive file/package routes and `jw_development_guest_controls` as unavailable;
native API, guest execution and boundary tests remain required. The excluded
control suite depends on POSIX compiler flags and symlink creation. This inventory
does not imply a Windows I/O subsystem or Windows runtime qualification. No full
CPU/devices, physical board, retail boot, gameplay, PAL, expansions, host
playback, adapter or stable ABI claim follows from this diagnostic milestone.

## Platform and release gates

Pull requests run Linux only. A passing pull request is not evidence for macOS or
Windows. Its one branch-protection check is `required`, which passes only when
every pull-request job succeeded.

`platform.yml` runs the same verification command on macOS 15 (arm64) and
Windows Server 2025 (MSVC). `platform-weekly.yml` calls it each week, skipping a
scheduled run only when its latest completed run succeeded on the same `main`
commit, and on manual dispatch, which never skips. GitHub disables schedules in a public
repository after 60 days without activity.

A release must pass `release-gate.yml`: it runs Linux, macOS and Windows on the
caller's commit, reuses no earlier result, and fails if any of the three is
failed, skipped or missing. A publish workflow calls it as a job and makes its
publishing job `needs:` that job and check out the job's `sha` output, the
commit that was verified. No workflow here publishes, tags or creates a
release. The Windows run omits the file-route tests named above, so it is
narrower evidence than the Linux and macOS runs.

## Gameplay support v1

This section defines the separate `jaggywar-gameplay-local.tar.gz` local
Release artifact. The Core/diagnostic archive above remains unchanged in purpose.
The gameplay package adds the exact qualified installed host, original catch
image/source materials, public gameplay consumer and NativeHost guide. It
contains no SDL, Binutils, compiler, Apple/system library, SDK, firmware, retail
game, save or private checker. Archive members/types/count/size/digests are
validated before extraction; all extracted payload bytes must match the finite
manifest afterward. The host is copied with its installed RPATH intact and
never stripped, signed, rebuilt or reinstalled after qualification.

Set `PACKAGE` to the absolute directory of an independently extracted package
and `WORK` to an unrelated fresh writable directory. Quote both values when
assigning paths containing spaces. CMake and a C11 compiler are needed for the
public client. `JW_PREFIX` is explicit; lookup cannot fall back to a checkout,
registry, environment package or private header. These marked command forms are
the exact finite argv executed by automated extracted qualification:

<!-- gameplay-command: configure -->
```sh
cmake -S "$PACKAGE/consumer" -B "$WORK/client build" "-DJW_PREFIX=$PACKAGE/prefix" -DCMAKE_BUILD_TYPE=Release
```
<!-- gameplay-command: build -->
```sh
cmake --build "$WORK/client build"
```
<!-- gameplay-command: client -->
```sh
"$WORK/client build/jaggywar-gameplay-client" "$PACKAGE/guest/catch.jgd" --check
```
<!-- gameplay-command: host_verify -->
```sh
SDL_VIDEO_DRIVER=cocoa SDL_AUDIO_DRIVER=dummy "$PACKAGE/prefix/bin/jaggywar-host" --verify-window "$PACKAGE/guest/catch.jgd"
```

The host verification command requires the selected Darwin arm64 desktop and
existing external shared SDL3 3.4.10. Qualification clears all DYLD library,
fallback-library, inserted-library, framework, fallback-framework, root,
image-suffix and versioned-library overrides before launching that command.
It is bounded to 12 seconds and reports a software claim no longer than 15
seconds. Its pre-init hint policy suppresses application activation and showing/
raising activation; every Cocoa readback requires a shown, nonhidden,
nonminimized window and no owned SDL input/keyboard focus. Failure or timeout
never triggers automatic foreground activation. Readback/present are software
observations, not compositor scanout or physical display evidence. Dummy audio
keeps this check distinct from heard sound and physical-device qualification.

For ordinary interactive play, the same extracted host/image have this fixed
CLI shape. Automated acceptance validates the shape without starting an
unbounded session; normal play supplies no verification probe or background
hint policy. The [native guide](native-play.md) describes controls and pause/
focus/reset/device behavior:

<!-- gameplay-command: host_normal -->
```sh
"$PACKAGE/prefix/bin/jaggywar-host" "$PACKAGE/guest/catch.jgd"
```

The normative package-relative paths are:

<!-- gameplay-path: prefix=prefix -->
<!-- gameplay-path: consumer=consumer -->
<!-- gameplay-path: image=guest/catch.jgd -->
<!-- gameplay-path: assembly=source/fixtures/development/catch.s -->
<!-- gameplay-path: hex=source/fixtures/development/catch.hex -->
<!-- gameplay-path: spec=source/fixtures/development/catch.cmake -->
<!-- gameplay-path: layout=source/fixtures/development/layout.ld -->
<!-- gameplay-path: provenance=source/fixtures/development/provenance.cmake -->
<!-- gameplay-path: recipe=source/cmake/BuildDevelopmentGuest.cmake -->
<!-- gameplay-path: wrapper=source/tools/wrap_guest.c -->
<!-- gameplay-path: header=source/include/jaggywar/jaggywar.h -->

| Material | Package-relative location |
|---|---|
| Public package and client source | `prefix/`, `consumer/` |
| Current original guest image | `guest/catch.jgd` |
| Assembly, readable bytes and software spec | `source/fixtures/development/catch.s`, `catch.hex`, `catch.cmake` |
| Layout, provenance and readable minimal-byte header | `source/fixtures/development/layout.ld`, `provenance.cmake`, `minimal_bytes.h` |
| Source-to-image recipe | `source/cmake/BuildDevelopmentGuest.cmake` |
| Wrapper and its public API header | `source/tools/wrap_guest.c`, `source/include/jaggywar/jaggywar.h` |
| Normalized rights and successful observations | `evidence/provenance.json`, `evidence/gameplay.json`, `evidence/host.json` |
| Exact finite file identities | `manifest.json` |

The installed public header is `prefix/include/jaggywar/jaggywar.h`; the client
includes `jaggywar/jaggywar.h`. Recipe-relative source paths remain under
`source/fixtures`, `source/cmake`, `source/tools` and `source/include`.
The public client's image replay is the packaged executable reproduction path.
The bundled source-to-image recipe is a separate trusted-source/checker route
requiring the pinned external tools for an actual rebuild; its checker contract
is documented in the development guide. Packaging does not silently fetch or
rebuild those tools or claim the public replay client implements that different
checker contract. Current recorded-fixture validation is explicitly labeled;
the historical actual-two-clean-build evidence is separately retained.

The standard script is bootstrap plus 42 input samples, with A at samples 0/41,
Left at 9–14 and released input elsewhere. It checks every pixel/state word,
literal stereo sample, cadence, software tick and event order: 43 fields,
112 pairs, 155 events. Changing only sample 9 to Right has its own 43/80/123
oracle, divergence at update 10, miss at 17 and third miss at 33. Catch/miss
cues are 32/16 pairs. Silence and return intervals are checked; source-counted
software timing is never converted into Jaguar silicon accuracy or throughput.
The wrong-expectation mode completes the entire standard replay before a named
final mismatch, so an argument/admission failure cannot count as that control.

The small structured support contract below is checked against these marked
commands/paths, the actual manifest, external runtime policy and rights records.
It authorizes only local owner delivery. Source, original art/cues, generated
image, compiler, external Binutils, generated binaries and external SDL have
separate provenance categories; project material is Apache-2.0 and binary redistribution review remains
pending. Public reference availability grants no redistribution rights.

<!-- gameplay-support-v1 -->
```json
{
  "schema": 1,
  "archive_kind": "jaggywar-gameplay-local",
  "api_version": 3, "profile_id": 2, "samples": 42, "fields": 43, "pairs": 112, "events": 155,
  "paths": {
    "prefix": "prefix", "consumer": "consumer", "image": "guest/catch.jgd",
    "assembly": "source/fixtures/development/catch.s", "hex": "source/fixtures/development/catch.hex",
    "spec": "source/fixtures/development/catch.cmake", "layout": "source/fixtures/development/layout.ld",
    "provenance": "source/fixtures/development/provenance.cmake", "recipe": "source/cmake/BuildDevelopmentGuest.cmake",
    "wrapper": "source/tools/wrap_guest.c", "header": "source/include/jaggywar/jaggywar.h"
  },
  "commands": {
    "configure": ["cmake", "-S", "@PACKAGE@/consumer", "-B", "@WORK@/client build", "-DJW_PREFIX=@PACKAGE@/prefix", "-DCMAKE_BUILD_TYPE=Release"],
    "build": ["cmake", "--build", "@WORK@/client build"],
    "client": ["@WORK@/client build/jaggywar-gameplay-client", "@PACKAGE@/guest/catch.jgd", "--check"],
    "host_verify": ["@PACKAGE@/prefix/bin/jaggywar-host", "--verify-window", "@PACKAGE@/guest/catch.jgd"],
    "host_normal": ["@PACKAGE@/prefix/bin/jaggywar-host", "@PACKAGE@/guest/catch.jgd"]
  },
  "runtime": {"name": "SDL3", "version": "3.4.10", "external": true, "bundled": false},
  "qualification": {
    "background_policy": true, "activate": false, "owned_input_focus": false,
    "local_extracted_client": true, "local_shown_cocoa": true, "dummy_audio": true,
    "hosted_ci": false, "physical_jaguar": false
  },
  "rights": {
    "local_delivery_only": true, "publication_authorized": false, "license": "Apache-2.0",
    "provenance_categories": ["source", "art", "generated_image", "compiler", "toolchain", "binaries", "external_runtime"]
  },
  "unqualified": ["hosted_ci", "physical_jaguar", "physical_keyboard", "heard_sound", "scanout", "subjective_feel", "retail_boot", "general_compatibility", "other_hosts"]
}
```
<!-- /gameplay-support-v1 -->

`GameplayArtifactCurrent.json` is distinct from `ArtifactCurrent.json` and binds
the exact local combined archive to its current successful configure/build/
client/window children and current source/prefix/guest/host/runtime/consumer
identities. Complete payload binaries/text/exports and positive reports undergo
the same private-prefix byte scan; known-prefix copies must fail that validator.
Malformed/stale/failed/changed evidence cannot qualify. Controls use isolated
copies; raw logs and failed/control artifacts stay outside the payload. Final
mutable hashes/paths belong in local planning delivery records after the final
canonical run. Prepared CI is not a hosted-run result; physical Jaguar,
hardware keyboard/heard sound/compositor scanout/subjective quality, retail/
general compatibility and other hosts remain unqualified.

<!-- jw:measured-progress:begin -->
## Measured replay progress

A bounded software replay of one reference cartridge image runs in a container
with no network and fixed inputs. It measures how far the emulated machine gets;
it is a software result, not confirmed on hardware, and it does not establish
cycle accuracy.

The replay's last completed run is 222 and its last changed run is 231. The
v0.17 continuation ended at a non-family 68000 instruction form; the v0.18
continuation accepted that form and the measured follow-on form and stopped at a
DSP execution/halt-state access; the v0.19 continuation accepted that access and
one further measured 68000 decode form and stopped at 68000 address-error frame delivery
that the emulator then did not model. Phase 62 now models that access on
profile 5 as the manual's group-0 vector-3 frame, and Phase 63 ships the public
recovery guest; the new public capability is that frame plus the guest, not a
continuation replay, and no address or opcode is published. The Phase 61 probe
returned capability-only: rows 6 and 7
veto and row 10 withholds, so the continuation did not run. The 2-replay / 2-stop budget is unspent: 0 of 2 replays, 0 of 2 stops, 0 fixes and 0 decode fixes. The advance is a zero-field advance, not progress. The same image's
title marker is near guest field 1838 and its playable marker is at guest field
3060; both are beyond the estimated guest field 591 for the last completed run,
so no title-screen or playable claim is made.

One run is a 131,072-tick work budget, not a guest field. The measured basis is
the projection's fields-per-run ratio over 100 runs on the deterministic NTSC
handoff fixture, 2.66 guest fields per run. Applying that ratio to the native
run indices gives an estimate, not a renumbering: native run 222 is about guest
field 591 and native run 231 is about guest field 614. The title marker near
guest field 1838 is about 1,247 guest fields beyond the last completed run.
These figures are estimates derived from the measured ratio; a run is never
subtracted from a guest field.

The two terms are not interchangeable: the last completed run is the visible
progress record, and the last changed run names where the stop occurred.

- "Last completed run" is the highest run index the replay finished.
- "Last changed run" is the run whose state changed before the stop, entered but not completed.

The private raw-replay token `last_changed_run` is the frame-changing run,
recorded in the ledger as `last_completed_run`; the public
`native_run.last_changed` is the fault run. The collision is in the token, not the value.

The reference observations, from one reference emulator and not independent
validation: A and B advance both probed screens; C advances screen 2; Option and
Pause advance neither; Up and Down were not tried. The title marker is a
frame-similarity marker, not a semantic menu, and the playable landmark's check
was changed after seeing data.

The private end record names the exact access; the public statement carries only
its class and the furthest completed run. Replay and stop counts are derived from the run
ledger, not hand-written.
<!-- jw:measured-progress:end -->
