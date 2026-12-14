# Native play on the selected macOS host

The optional C11 host runs the original catch guest through experimental API 2,
development profile 2. The qualified host scope is Darwin arm64 with the external
shared SDL3 3.4.10 SDK/runtime and a GUI-capable desktop/WindowServer session.
The host creates profile 2 at 160×120 and does not offer the 320×240 profile.
SDL remains outside the deterministic core. No runtime, firmware, game from
another project, toolchain, or SDL library is bundled or fetched.

```sh
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DJW_BUILD_NATIVE_HOST=ON -DJW_VERIFICATION_RUN_ID=host-$(uuidgen)
cmake --build build/native
ctest --test-dir build/native -R '^jw_catch_guest_rebuild$' --output-on-failure
cmake --install build/native --component NativeHost --prefix "$PWD/build/native-prefix"
build/native-prefix/bin/jaggywar-host build/native/catch.jgd
```

Installation records the trusted imported shared SDL target directory as an
install RPATH. The selected Homebrew runtime also has an external absolute
install name; relocation does not copy SDL and needs no DYLD_LIBRARY_PATH.
Keep the selected external runtime installed. Core/header/headless/package docs
use the separate Core component. The existing diagnostic archive remains
core/diagnostic-only. The separate combined gameplay archive contains that Core
package plus the exact already-qualified installed host and catch materials.

<!-- gameplay-support-reference: prefix/share/doc/jaggywar/reproducible-evidence.md#gameplay-support-v1 -->
The [versioned gameplay support section](reproducible-evidence.md#gameplay-support-v1)
defines extracted-package paths and the exact client/host command forms. Its
`host_normal` form starts ordinary interactive play; `host_verify` is the fixed,
bounded automated qualification entry, not an interactive session.

The host selects the first currently enumerated physical playback device and
keeps that concrete route until exit. It does not follow later OS default-device
migration. Removal of the selected physical or logical device fails with an
actionable audio-device error before more guest work; unrelated playback and
recording-device events are ignored. If no physical playback device is listed,
connect one and restart. Device selection UI is outside this minimal host.

Usage: jaggywar-host <guest.jgd>

- Left/Right — move
- A — start/restart
- P — pause/resume
- R — reset machine
- Escape/window close — quit

The guest owns all rules, pixels and cues. Pause preserves queued and pending
audio plus the installed in-flight input sample. Focus loss/minimize clears
desired keys and pauses; restore remains paused until fresh P. Held controls
must be released before becoming active again. Input release reaches the guest
at its next complete-field boundary; no paused step is invented. Reset clears
guest keys, audio/timeline and time epoch while preserving host pause state.
Running title is Jaggywar; paused titles start with Paused and the P instruction.
Errors give the operation, full detail and next action in the terminal.

The full 160×120 image uses exact RGB/alpha, nearest scaling and black 4:3
letterboxing. Raw 1,500 Hz/P2048 events become 48 kHz stereo spans at absolute
ceiling positions: exactly 32 frames per event, silence across gaps and a finite
tail. SDL converts to its queried device format. Queued source bytes are not
device or hardware backlog. Calls are at most 4,096 software ticks, lead at most
262,144 ticks, and source queue at most 4,096 stereo frames. A non-draining queue
fails after two active seconds; a host-pump stall over 250 ms auto-pauses.

```sh
cmake -DJW_VERIFY_NATIVE_HOST=ON -DJW_VERIFY_SANITIZERS=ON -P cmake/Verify.cmake
cmake -P cmake/Verify.cmake
```

The first command requires current Debug/Release/sanitizer dummy seams and one
relocated installed Release Cocoa check plus a separate exact extracted Release
gameplay artifact check. The second is the SDL-free offline
core/diagnostic route and makes no native-play qualification. Missing selected
SDK/display/report or skipped tests are failures. The fixed developer
--verify-window entry uses the same executable/production loop with synthetic
events and read-only observations; normal play supplies no probe. Before SDL
initialization the verification entry sets and checks the pinned SDL3 background
application hint and disables activation on showing/raising. During every Cocoa
readback it rejects owned SDL input/keyboard focus while retaining shown,
nonhidden/nonminimized rendering and presentation. It never activates a window
to recover from a timeout. These public SDL hints are documented in the
[pinned headers](https://github.com/libsdl-org/SDL/blob/release-3.4.10/include/SDL3/SDL_hints.h)
and honored by the pinned Cocoa startup/show path. Normal play is unchanged.
Keep the exact
tested binary. Qualification labels dummy audio and establishes neither heard
sound, physical keyboard behavior, compositor scanout, subjective quality,
Jaguar hardware timing, retail compatibility nor unrun platforms/hosted CI.
