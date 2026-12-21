# Installed-route check

One short, optional check that runs the public input fixture
(`menu_input.jgd`) through a pinned, digest-checked RetroArch 1.22.2 and
turns its native 160x120 screenshot into a verdict. The fixture writes the
joystick control word, reads `JOYSTICK`/`JOYBUTS`, and draws a 16x16 cyan
marker whose left edge is `x = 8 + 16*state` for neutral (0), A (1), Left (2)
and Right (4).

The route is **optional and CI-ready, not a required CTest or hosted CI
stage**. Run it by hand, or wire it into an optional/scheduled job when
measured benefit justifies the cost. The full public-claims refresh is a later
close-out.

JGD1 content logs no checkpoint lines, so the observable is the frame, never a
log assertion. The prepare step may use the network; the run step has none.

## Requirements

- Docker with `linux/amd64` support (Apple Silicon runs it under translation).
- The pinned `jaggywar-frontend-check:latest` image, or its
  [`Dockerfile`](../frontend-check/Dockerfile) so the route can build it.
- The pinned [RetroArch 1.22.2 x86-64 archive](https://buildbot.libretro.com/stable/1.22.2/linux/x86_64/RetroArch.7z)
  in the cache directory, or network access in the prepare step to download it.
  The archive and its extracted `AppRun` are checked against
  `7d62da9a...ef30e9` and `b2ce6579...9b30e` before use.

## Run the check

From the repository root:

```sh
sh playtest/installed-route/run.sh COMMIT CACHE_DIR OUTPUT_DIR
sh playtest/installed-route/run.sh --self-test
```

`COMMIT` is any revision reachable from the cloned repository's refs; `HEAD` is
typical. `CACHE_DIR` keeps the RetroArch
download between runs. `OUTPUT_DIR` must be empty or absent and receives
`summary.txt` and the per-case screenshots. Use a distinct output directory per
run so concurrent runs do not collide.

The check builds the libretro core and `menu_input.jgd` as linux/amd64 objects
inside the pinned image, verifies their SHA-256, then runs RetroArch with
`--max-frames=60 --max-frames-ss` in a network-free, read-only,
capability-dropped, non-root container with fresh config/system/save/screenshot
directories per launch. Each case runs twice and must produce byte-identical
pixels.

## Outcomes and exit codes

Exactly one `outcome: NAME` line is printed on stdout; diagnostics go to stderr.

| Outcome | Code | Meaning |
|---|---|---|
| `pass` | 0 | All four cases matched their expected marker positions. |
| `usage` | 2 | Wrong arguments, non-empty output, or missing/empty scenario. |
| `wrong-core-digest` | 3 | The core's SHA-256 differs from the expected digest. |
| `wrong-content` | 4 | The fixture's SHA-256 differs from the expected digest. |
| `blank-frame` | 5 | A captured frame is uniform. |
| `stale-frame` | 6 | A held case reused the previous case's frame. |
| `missing-input` | 7 | A held case left the marker at the neutral position. |
| `hang` | 8 | A bounded wait or the frontend run timed out. |
| `error` | 1 | Any other failure (prepare, extraction, unexpected frame). |

Every wait and child process has a bounded deadline; a timed-out wait or a
frontend that never exits maps to `hang`.

## Fault modes and self-test

`--self-test` injects each fault on a synthetic or mutated input and asserts
its outcome and exit code, so it fails independently of whether the emulator
currently renders correctly:

- wrong core digest → `wrong-core-digest` 3;
- wrong content → `wrong-content` 4;
- blank frame → `blank-frame` 5;
- stale frame → `stale-frame` 6;
- missing input → `missing-input` 7;
- hang (a bounded wait that times out) → `hang` 8.

It also carries a planted-wrong control: a correct frame is accepted and a
deliberately wrong expected marker position is rejected. If any fault is not
detected, the self-test names it on stderr and exits non-zero.

## Isolation

The run container uses `--network none --read-only --cap-drop all
--security-opt no-new-privileges --user "$(id -u):$(id -g)" --tmpfs
/tmp:rw,size=64m` and mounts only the core, the fixture, the scenario and a
writable run directory. It never mounts the source tree, `.local/` or
`.planning/`.

## Image hygiene

The route reuses the cached `jaggywar-frontend-check:latest` image and builds a
per-run tag only when that cached image is absent. It tags it
per run as `jaggywar-installed-route:<commit>-<pid>` (or `self-test-<pid>`),
and removes only that tag on exit, so the cached image is preserved. Every
container runs with `--rm`, so no stopped containers are left behind. Any
future variant that builds an image must tag it by project/build and remove
only what it created.

## Native screenshot and fallback

`video_gpu_screenshot=false` and `video_smooth=false` make `--max-frames-ss`
use the core's native 160x120 frame cache. If the software GL path ignores the
native cache and the PNG is not 160x120, the checker prints a note and falls
back to `convert -sample 160x120!` so the comparison still sees native-size
pixels.
