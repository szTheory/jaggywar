# Build and verify the Linux x86-64 playtest

Build from the public source revision listed with the playtest evidence. Use
Linux x86-64 with a C11 compiler, CMake 3.20+, GNU tar, gzip and coreutils.
The selected local build uses Ubuntu 22.04 and GCC 11.4. The portable GitHub
Actions job runs the same required Debug and Release checks on Ubuntu 24.04.

```sh
cmake -P cmake/Verify.cmake
sh tools/package-deck-playtest build/verify-release build/jaggywar-steam-deck-playtest.tar.gz
```

The package command consumes the verified Release build and records a SHA-256
for each payload. It emits a reproducible archive with fixed member order,
ownership, modes and timestamps. For byte-identical reproduction, use the
same compiler, linker, CMake and archive tools recorded with the candidate.
The [payload notices](NOTICES.md) record the original guest, assets and
third-party ABI notice.

## Verify the installed frontend route

Obtain these external artifacts and check the downloaded bytes before
extracting. The checked archive and AppImage are the inputs to the route,
with each AppImage's `AppRun` used from its separately extracted payload.

| Input | SHA-256 |
|---|---|
| [RetroArch 1.22.2 x86-64 archive](https://buildbot.libretro.com/stable/1.22.2/linux/x86_64/RetroArch.7z) | `7d62da9a21397d6e1b9490785cedbeafd262781b50115076736fbe8a77ef30e9` |
| [ES-DE 3.5.0 Deck AppImage](https://packages.es-de.org/release/3.5.0/ES-DE_x64_SteamDeck.AppImage) | `25c99841f14bc77272332dfc6bff6b219d3e77734380afbabb72a729f44161dc` |

Extract the RetroArch outer archive with 7-Zip. Use each AppImage's
`--appimage-extract` option from its own empty directory to obtain the two
separate `squashfs-root` trees. The [AppImage extraction guide](https://docs.appimage.org/user-guide/troubleshooting/fuse.html)
covers extraction without a FUSE mount.

The expected SHA-256 values of the extracted `AppRun` executables are
`b2ce657907acee8c8abb615538ca27fefdf26f9a7b4e428d55853c297249b30e`
for RetroArch and
`25ed25d5bc797a81a95ca9a19db5feaeab105c222ae0508ee71569807403af49`
for ES-DE.

The selected verification mode uses Python 3, Xvfb, xdotool, ImageMagick,
Mesa software rendering and PulseAudio. Run it in an isolated Linux test
environment with a task-local PulseAudio null sink. Supply the archive digest
recorded when it was built, the two absolute `AppRun` paths, and a new evidence
directory. This mode creates its own X display.

Set `PULSE_SERVER` to the test server's socket and `PULSE_SINK` to its null sink.
In a disposable Linux session with PulseAudio running, `pactl load-module
module-null-sink sink_name=jaggywar_test` creates a sink whose name is
`jaggywar_test`. Remove the task-owned sink with `pactl unload-module` and its
returned module number when verification exits.

```sh
cmake \
  -DJW_DECK_ARCHIVE="$PWD/build/jaggywar-steam-deck-playtest.tar.gz" \
  -DJW_DECK_SHA256="$archive_sha256" \
  -DJW_DECK_RETROARCH="$retroarch_apprun" \
  -DJW_DECK_ES_DE="$es_de_apprun" \
  -DJW_DECK_EVIDENCE="$PWD/build/deck-evidence" \
  -P cmake/Verify.cmake
```

## Run the check in the recorded container

[`frontend-check/`](frontend-check/) records an x86-64 Linux environment that
does all of the above for one commit. From the repository root:

```sh
sh playtest/frontend-check/run.sh HEAD "$cache_dir" "$output_dir"
```

It needs Docker with `linux/amd64` support and network access for the base
image, Ubuntu packages and the two frontend downloads. `$cache_dir` keeps the
downloads between runs and each is checked against the table above before use.
`$output_dir` must be empty or absent; keep both directories out of tracked
files. The run clones the commit, runs `cmake -P cmake/Verify.cmake`, packages
the Release build and runs the installed check.

`$output_dir` receives the archive, `evidence/` with `result.json` and
screenshots, the gate receipt and `summary.txt`. The result belongs to the
commit named in `summary.txt`, and only when it also says `status=passed`.

The installed check records content, picture and launcher behavior through
the pinned frontends. See the [playtest guide](STEAM-DECK.md) for physical
Steam Deck checks and the user-owned ES-DE setup.

## Optional input-responsive route

[`installed-route/`](installed-route/README.md) is a short, optional check that
runs the public input fixture through the same pinned RetroArch and compares
its native 160x120 frame for neutral, A, Left and Right. It prints one
`outcome:` line with a documented exit code, has deliberate fault modes and a
`--self-test`. It is CI-ready but is not a required CTest or hosted CI stage;
run it by hand or in an optional/scheduled job. The full public-claims refresh
is a later close-out.

