#!/usr/bin/env python3
"""Installed-route checker for the public input fixture.

Runs the fixture through the pinned RetroArch and compares the native 160x120
screenshots for neutral, A, Left and Right. Diagnostics go to stderr; the host
entry (run.sh) prints the single `outcome:` line and owns the exit-code
contract:

    pass 0, usage 2, wrong-core-digest 3, wrong-content 4, blank-frame 5,
    stale-frame 6, missing-input 7, hang 8, error 1

The observable is the frame, because JGD1 content logs no checkpoint lines.
"""

import argparse
import hashlib
import os
import shutil
import signal
import stat
import subprocess
import sys
import tempfile
from contextlib import contextmanager
from pathlib import Path
from time import monotonic, sleep

WIDTH = 160
HEIGHT = 120
NEUTRAL_MARKER_X = 8

PASS = 0
ERROR = 1
USAGE = 2
WRONG_CORE = 3
WRONG_CONTENT = 4
BLANK = 5
STALE = 6
MISSING = 7
HANG = 8


def digest(data):
    return hashlib.sha256(data).hexdigest()


@contextmanager
def regular_input(path):
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as stream:
        if not stat.S_ISREG(os.fstat(stream.fileno()).st_mode):
            raise RuntimeError(f"Expected a regular input file: {path}")
        yield stream


def file_digest(path):
    with regular_input(path) as stream:
        return digest(stream.read())


def digest_outcome(path, expected, code):
    """Return the failure code when the digest differs, else None."""
    if not Path(path).is_file():
        return code
    return None if file_digest(path) == expected else code


def command(*args, check=True):
    try:
        return subprocess.run(args, capture_output=True, check=check, timeout=20)
    except subprocess.TimeoutExpired as error:
        raise TimeoutError(f"command timed out: {args[0]}") from error


def wait_until(check, message, seconds=20):
    limit = monotonic() + seconds
    while monotonic() < limit:
        result = check()
        if result:
            return result
        sleep(0.05)
    raise TimeoutError(message)


@contextmanager
def application(args, environment, log):
    with log.open("wb") as output:
        process = subprocess.Popen(args, env=environment, start_new_session=True,
                                   stdout=output, stderr=subprocess.STDOUT)
        try:
            yield process
        finally:
            try:
                os.killpg(process.pid, signal.SIGTERM)
            except ProcessLookupError:
                pass
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                os.killpg(process.pid, signal.SIGKILL)
                process.wait(timeout=5)


def window(name="RetroArch"):
    result = command("xdotool", "search", "--onlyvisible", "--name", name,
                     check=False)
    if result.returncode == 0:
        return result.stdout.decode().splitlines()[0]
    return None


def decode_png(path):
    size = command("identify", "-format", "%w %h", str(path))
    width, height = (int(value) for value in size.stdout.split())
    if (width, height) != (WIDTH, HEIGHT):
        # The software GL path can ignore the native frame cache. Fall back to
        # the documented downscale so the comparison still sees 160x120.
        print(f"native screenshot is {width}x{height}; using downscale fallback",
              file=sys.stderr)
        result = command("convert", str(path), "-sample", "160x120!",
                         "-depth", "8", "rgb:-")
    else:
        result = command("convert", str(path), "-depth", "8", "rgb:-")
    data = result.stdout
    if len(data) != WIDTH * HEIGHT * 3:
        raise RuntimeError("screenshot did not decode to 160x120 RGB")
    return data


def is_cyan(pixel):
    red, green, blue = pixel
    return green > 100 and blue > 100 and red < 100


def marker_x(frame):
    xs = [x for y in range(HEIGHT) for x in range(WIDTH)
          if is_cyan(frame[3 * (y * WIDTH + x):3 * (y * WIDTH + x) + 3])]
    return min(xs) if xs else None


def is_uniform(frame):
    return frame == frame[:3] * (WIDTH * HEIGHT)


def classify(expected, frame, previous_frame, previous_expected):
    """Return None when the frame matches, else the documented outcome code."""
    if is_uniform(frame):
        return BLANK
    x = marker_x(frame)
    if x == expected:
        return None
    if (previous_frame is not None and frame == previous_frame
            and previous_expected != expected):
        return STALE
    if expected != NEUTRAL_MARKER_X and x == NEUTRAL_MARKER_X:
        return MISSING
    return ERROR


def read_scenario(path):
    cases = []
    with regular_input(path) as stream:
        for line in stream.read().decode("utf-8").splitlines():
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            fields = line.split()
            if len(fields) != 3:
                raise RuntimeError(f"Malformed scenario line: {line!r}")
            name, key, marker = fields
            if not all(character.isalnum() or character in "_-"
                       for character in name):
                raise RuntimeError(f"Unsafe scenario case name: {name!r}")
            try:
                marker_x = int(marker)
            except ValueError:
                raise RuntimeError(f"Malformed scenario marker: {marker!r}")
            cases.append((name, None if key == "-" else key, marker_x))
    if not cases:
        raise RuntimeError("Scenario is empty")
    return cases


CONFIG = '''video_gpu_screenshot = "false"
video_smooth = "false"
config_save_on_exit = "false"
input_driver = "x"
input_player1_a = "x"
input_player1_left = "left"
input_player1_right = "right"
video_fullscreen = "false"
audio_driver = "null"
'''


def run_case(case, launch, run_root, retroarch, core, fixture):
    name, key, _ = case
    base = Path(run_root) / "cases" / name / str(launch)
    for sub in ("home", "config", "data", "system", "save", "screens"):
        (base / sub).mkdir(parents=True, exist_ok=True)
    config = base / "config.cfg"
    config.write_text(CONFIG)
    shot = base / "screens" / "frame.png"
    environment = dict(os.environ, HOME=str(base / "home"),
                       XDG_CONFIG_HOME=str(base / "config"),
                       XDG_DATA_HOME=str(base / "data"),
                       APPDIR=str(Path(retroarch).parent),
                       LIBGL_ALWAYS_SOFTWARE="1")
    args = [str(retroarch), "--verbose", "--log-file", str(base / "retroarch.log"),
            "--config", str(config), "--max-frames=60", "--max-frames-ss",
            f"--max-frames-ss-path={shot}", "-L", str(core), str(fixture)]
    with application(args, environment, base / "process.log") as process:
        if key:
            identifier = wait_until(lambda: window(),
                                    "RetroArch did not create a window")
            command("xdotool", "windowfocus", identifier, "keydown", key,
                    check=False)
        try:
            process.wait(timeout=120)
        except subprocess.TimeoutExpired:
            raise TimeoutError("RetroArch did not exit")
        if key:
            # XTEST key state is global to the X server and needs no window, so
            # release the key unconditionally even after the window is gone.
            command("xdotool", "keyup", key, check=False)
        if process.returncode != 0:
            raise RuntimeError(f"frontend exited {process.returncode}")
    if not shot.is_file():
        raise TimeoutError("RetroArch did not write the native screenshot")
    return decode_png(shot)


def check(args):
    if not args.scenario.is_file():
        print("scenario is missing", file=sys.stderr)
        return USAGE
    core_outcome = digest_outcome(args.core, args.expected_core_sha, WRONG_CORE)
    if core_outcome is not None:
        print("core digest mismatch or missing", file=sys.stderr)
        return core_outcome
    content_outcome = digest_outcome(args.fixture, args.expected_fixture_sha,
                                     WRONG_CONTENT)
    if content_outcome is not None:
        print("content digest mismatch or missing", file=sys.stderr)
        return content_outcome
    try:
        cases = read_scenario(args.scenario)
    except RuntimeError as error:
        print(error, file=sys.stderr)
        return USAGE

    frames = {}
    for case in cases:
        first = run_case(case, 1, args.run_root, args.retroarch, args.core,
                         args.fixture)
        second = run_case(case, 2, args.run_root, args.retroarch, args.core,
                          args.fixture)
        if first != second:
            print(f"{case[0]} frames differ between repeated runs", file=sys.stderr)
            return ERROR
        frames[case[0]] = first

    previous_frame = None
    previous_expected = None
    for name, _, expected in cases:
        outcome = classify(expected, frames[name], previous_frame, previous_expected)
        if outcome is not None:
            print(f"{name} frame did not match its expected marker x={expected}",
                  file=sys.stderr)
            return outcome
        previous_frame = frames[name]
        previous_expected = expected
    return PASS


def make_frame(marker=None, uniform_color=None):
    """Build a synthetic 160x120 RGB frame for the self-test."""
    if uniform_color is not None:
        return bytes(bytes(uniform_color) * (WIDTH * HEIGHT))
    frame = bytearray(WIDTH * HEIGHT * 3)

    def put(x, y, color):
        offset = 3 * (y * WIDTH + x)
        frame[offset:offset + 3] = bytes(color)

    white = (255, 255, 255)
    for x in range(WIDTH):
        put(x, 16, white)
        put(x, 115, white)
    for y in range(HEIGHT):
        put(4, y, white)
        put(155, y, white)
    if marker is not None:
        cyan = (0, 255, 255)
        for y in range(24, 40):
            for x in range(marker, marker + 16):
                put(x, y, cyan)
    return bytes(frame)


def self_test():
    """Inject each fault on a synthetic input and assert its outcome code."""
    failures = []

    def expect(label, got, want):
        if got != want:
            failures.append(f"{label}: got {got}, expected {want}")

    scratch = Path(tempfile.mkdtemp(prefix="jw-installed-route-self-test."))
    try:
        core = scratch / "core.bin"
        core.write_bytes(b"a core")
        content = scratch / "content.jgd"
        content.write_bytes(b"some content")
        expect("wrong core digest",
               digest_outcome(core, digest(b"another core"), WRONG_CORE),
               WRONG_CORE)
        expect("wrong content",
               digest_outcome(content, digest(b"other content"), WRONG_CONTENT),
               WRONG_CONTENT)
        expect("missing core", digest_outcome(scratch / "absent", "0" * 64,
                                              WRONG_CORE), WRONG_CORE)
    finally:
        shutil.rmtree(scratch)

    neutral = make_frame(NEUTRAL_MARKER_X)
    action = make_frame(24)
    left = make_frame(40)
    blank = make_frame(uniform_color=(0, 0, 0))
    expect("blank frame", classify(24, blank, None, None), BLANK)
    expect("stale frame", classify(24, neutral, neutral, NEUTRAL_MARKER_X), STALE)
    expect("missing input",
           classify(24, make_frame(NEUTRAL_MARKER_X), left, 40), MISSING)
    expect("correct frame accepted", classify(24, action, None, None), None)
    expect("neutral frame accepted",
           classify(NEUTRAL_MARKER_X, neutral, None, None), None)
    expect("planted-wrong expected marker rejected",
           classify(40, action, None, None), ERROR)

    try:
        wait_until(lambda: None, "self-test hang", seconds=0.2)
        failures.append("hang: the bounded wait did not time out")
    except TimeoutError:
        pass

    if failures:
        for failure in failures:
            print(f"self-test failed: {failure}", file=sys.stderr)
        return ERROR
    return PASS


def main():
    if "--self-test" in sys.argv[1:]:
        return self_test()
    parser = argparse.ArgumentParser()
    parser.add_argument("--run-root", type=Path, required=True)
    parser.add_argument("--retroarch", type=Path, required=True)
    parser.add_argument("--core", type=Path, required=True)
    parser.add_argument("--fixture", type=Path, required=True)
    parser.add_argument("--scenario", type=Path, required=True)
    parser.add_argument("--expected-core-sha", required=True)
    parser.add_argument("--expected-fixture-sha", required=True)
    args = parser.parse_args()

    try:
        return check(args)
    except TimeoutError as error:
        print(error, file=sys.stderr)
        return HANG
    except Exception as error:  # noqa: BLE001 - one outcome per path
        print(f"check error: {error}", file=sys.stderr)
        return ERROR


if __name__ == "__main__":
    sys.exit(main())
