# Jaggywar libretro core

The optional Linux x86-64 Jaggywar core runs the original Catch game through
the same native machine as the [command-line guest](development-guest.md).
Load the built `jaggywar_libretro.so` and generated development-profile
`catch.jgd` in a libretro frontend. Gameplay qualification covers Catch.
Raw retail cartridge and CD images, firmware, save states, cheats, and running
without content are unsupported. JGD1 content such as Catch has no save RAM.

Press RetroPad **A** to start or restart. RetroPad **Left** and **Right** move the
paddle. Release A before pressing it again. The frontend provides its own
reset and exit controls. Reset returns to the title screen.

Run the independent ABI check alongside the native checks on Linux x86-64.

```sh
cmake -P cmake/Verify.cmake
```

For a standalone build, use the project's `build/` directory so the fixture
generator can write the guest image.

```sh
cmake -S . -B build/libretro -DCMAKE_BUILD_TYPE=Release -DJW_BUILD_LIBRETRO=ON
cmake --build build/libretro
ctest --test-dir build/libretro -R '^jw_libretro_gameplay$' --output-on-failure
cmake --install build/libretro --prefix "$PWD/build/libretro-install" --component Libretro
```

CTest generates `build/libretro/catch.jgd` before running the ABI test.

## Transport and lifecycle

The normal JGD1 route uses profile 2 and offers 160×120 output.
The core negotiates XRGB8888 and provides 160×120 video at 4:3. Each loaded
run samples the first controller port and attempts 131,072 software ticks. It
sends the latest complete field and a batch of interleaved stereo frames at
48 kHz. With JGD1 content that batch is 2,048 frames and the nominal frontend
rate is 23.4375 updates per second; these are software time units. The
[handoff](#diagnostic-cartridge-handoff) times both from the system clock. Guest
stereo values are held for their native period on the frontend sample grid, with
silence outside cue spans. A short batch write drops the unaccepted tail.

The core accepts an in-memory JGD1 span up to 65,568 bytes. The native
machine owns the copied content. Failed content load leaves the core
unloaded. A refused content load and a guest fault each also produce a
user-visible frontend message, distinct from each other; the existing
frontend log line is kept. A guest fault or incompatible output suspends
machine work and delivers black video and silence until reset or unload. A
run bounds guest work, video renders and output storage. There are no
background emulation threads.

## Diagnostic cartridge handoff

The default core accepts JGD1. Configure an x86-64 Linux build with
`-DJW_BUILD_LIBRETRO=ON -DJW_LIBRETRO_CARTRIDGE_HANDOFF=ON` to enable the
experimental `.jwh` handoff alongside it. This mode starts profile 5 from a
bounded CPU and RAM snapshot with a read-only cartridge map. Reset restores
the same handoff with fresh device state and any supplied TOM timing seed.
The bounded CRY path presents a 352×240 field using fixed indexed objects.
A profile-5 handoff machine delivers the group-0 vector-3 address-error frame
for an odd width>1 RAM data access; see the
[profile 5 contract](native-contract.md#profile-5-tom-time-base).
Raw cartridge boot and firmware remain outside this route.

With a handoff loaded, a work step lasts 9/26,590,906 s. The system clock value
26,590,906 Hz is NTSC, from a secondary source, and 9 clocks per step is emulator
policy; see the [profile 5 serial clock](av-diagnostic.md#profile-5-serial-clock).
The reported rate is 26,590,906/1,179,648 (about 22.5414) updates per second, and
each run sends 2,129 or 2,130 stereo frames at 48 kHz. Each guest pair is held
until the next one, with no filtering or interpolation, so small SCLK values
(guest rates above 48 kHz, up to about 415 kHz) drop pairs and alias. Output is
silent after the guest disables the serial clock or faults. A guest write to SCLK
or SMODE restarts the period, even with an unchanged value. The held pair still
expires after its own period and the next one arrives a full period after the
write, so the output can have a short silence in between. This was checked with
the project's own ABI test, not with a real frontend.

A DSP program can produce the sound from the
[sound interrupt](native-contract.md#sound-interrupt). The word at `0xF1A14C` is
the left channel and the word at `0xF1A148` the right, whether the DSP or the
main CPU writes it. This was checked with the project's own ABI test, not with a
real frontend.

The guest can use the cartridge [EEPROM](native-contract.md#cartridge-eeprom).
With a handoff loaded, the core offers it as 128 bytes of
`RETRO_MEMORY_SAVE_RAM`: 64 words, each high byte first, with no header. The
frontend stores and restores the file. A newly loaded handoff starts with every
byte `0xFF`, so fill the buffer after loading content. The guest reads what the
frontend wrote from the next `retro_run`, and the buffer holds the guest's writes
when that call returns, also when the guest faulted during it. Reset keeps the
save. The buffer is valid until the content is unloaded. This was checked with
the project's own ABI test, not with a real frontend.

The frontend log records diagnostic startup, the first actual machine frame
delivered to the frontend, and any guest fault. The guest-fault line names the
faulting processor: `processor=0` is the main CPU and `processor=1` the DSP (see
[DSP faults](native-contract.md#dsp-faults)). A machine frame on its own
does not qualify a commercial title. The opt-in CTest fixture uses original
content to exercise the route. Catch remains the frontend regression in both
builds. The source-only [cartridge smoke launcher](../playtest/run-cartridge-smoke)
records the loaded core digest, startup mode, and whether the output matches
a supplied independently observed nonblack frame mask.

The upstream MIT-licensed [libretro ABI header](https://github.com/libretro/libretro-common/blob/ae22debd425c33fe355ac2e51d9a140d7e8b3fa6/include/libretro.h)
is vendored unchanged with its notice in `src/libretro/libretro.h`.
Its SHA-256 is `469b0fbe2919ca9f5372b48a94ff8af51f70ee00c364798ec70670ecf6b7f9da`.
