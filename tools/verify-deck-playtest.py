import argparse
import gzip
import hashlib
import io
import json
import os
import shlex
import signal
import stat
import subprocess
import tarfile
from contextlib import contextmanager
from pathlib import Path
from time import monotonic, sleep
from xml.sax.saxutils import escape

PAYLOAD = {
    "games/Jaggywar Catch.jgd": 65568,
    "libretro/cores/jaggywar_libretro.so": 2 * 1024 * 1024,
    "libretro/info/jaggywar_libretro.info": 8192,
    "es_systems-jaggywar.xml": 8192,
    "STEAM-DECK.md": 32768,
    "NOTICES.md": 32768,
    "LICENSE": 16384,
    "LICENSE-libretro.txt": 8192,
}


def digest(data):
    return hashlib.sha256(data).hexdigest()


@contextmanager
def regular_input(path):
    fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
    with os.fdopen(fd, "rb") as stream:
        if not stat.S_ISREG(os.fstat(stream.fileno()).st_mode):
            raise RuntimeError(f"Expected a regular input file: {path}")
        yield stream


def frontend_digest(path):
    sha = hashlib.sha256()
    remaining = 128 * 1024 * 1024
    with regular_input(path) as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            remaining -= len(chunk)
            if remaining < 0:
                raise RuntimeError(f"Extracted frontend executable is too large: {path}")
            sha.update(chunk)
    return sha.hexdigest()


def extract_candidate(archive, destination, expected_digest):
    archive_limit = 2 * 1024 * 1024
    with regular_input(archive) as source:
        data = source.read(archive_limit + 1)
    if not data or len(data) > archive_limit:
        raise RuntimeError("Expected a bounded playtest archive")
    if digest(data) != expected_digest:
        raise RuntimeError("Playtest archive SHA-256 differs from the expected digest")

    expanded_limit = 3 * 1024 * 1024
    with gzip.GzipFile(fileobj=io.BytesIO(data)) as source:
        expanded = source.read(expanded_limit + 1)
    if len(expanded) > expanded_limit:
        raise RuntimeError("Expanded playtest archive is too large")
    limits = {**PAYLOAD, "SHA256SUMS": 8192}
    files = {}
    with tarfile.open(fileobj=io.BytesIO(expanded), mode="r:") as source:
        for entry in source:
            limit = limits.get(entry.name, 0)
            if entry.name in files or not entry.isfile() or not 0 < entry.size <= limit:
                raise RuntimeError(f"Unexpected archive entry: {entry.name!r}")
            with source.extractfile(entry) as stream:
                files[entry.name] = stream.read()
    if files.keys() != limits.keys():
        raise RuntimeError("Playtest archive inventory differs from the expected files")

    identities = {name: digest(files[name]) for name in PAYLOAD}
    manifest = "".join(f"{sha}  {name}\n" for name, sha in identities.items())
    if files["SHA256SUMS"].decode("ascii") != manifest:
        raise RuntimeError("Payload checksums differ from SHA256SUMS")

    destination.mkdir()
    for name, data in files.items():
        path = destination / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    if any(digest((destination / name).read_bytes()) != sha for name, sha in identities.items()):
        raise RuntimeError("Installed playtest payload does not match the archive")
    return identities


FRONTEND_HASHES = {
    "retroarch": "b2ce657907acee8c8abb615538ca27fefdf26f9a7b4e428d55853c297249b30e",
    "es_de": "25ed25d5bc797a81a95ca9a19db5feaeab105c222ae0508ee71569807403af49",
}


def command(*args, check=True):
    return subprocess.run(args, capture_output=True, check=check, timeout=6)


def wait_until(check, message, seconds=15):
    limit = monotonic() + seconds
    while monotonic() < limit:
        result = check()
        if result:
            return result
        sleep(0.15)
    raise RuntimeError(message)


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


def window(name):
    result = command("xdotool", "search", "--onlyvisible", "--name", name, check=False)
    if result.returncode == 0:
        return result.stdout.decode().splitlines()[0]
    return None


def press(identifier, key):
    command("xdotool", "windowfocus", identifier, "keydown", key)
    sleep(0.20)
    command("xdotool", "keyup", key)


def capture(identifier, output):
    command("import", "-window", identifier, str(output))
    frame = command("convert", str(output), "-sample", "160x120!", "-depth", "8", "rgb:-").stdout
    if len(frame) != 160 * 120 * 3:
        raise RuntimeError("X11 screenshot did not convert to 160x120 RGB")
    return frame


def pixels(frame, x, y):
    offset = 3 * (160 * y + x)
    return frame[offset:offset + 3]


def title_visible(frame):
    r, g, b = pixels(frame, 13, 5)
    return min(r, g, b) > 130 and max(pixels(frame, 80, 98)) < 90


def active_visible(frame):
    r, g, b = pixels(frame, 80, 98)
    return g > 130 and b > 130 and r < 90 and max(pixels(frame, 13, 5)) < 100


def play(case):
    game = wait_until(lambda: window("RetroArch"), "RetroArch did not create a window")
    wait_until(lambda: title_visible(capture(game, case / "title.png")), "Catch title not visible")
    for _ in range(4):
        press(game, "x")
        sleep(0.10)
        if active_visible(capture(game, case / "active.png")):
            break
    else:
        raise RuntimeError("Catch did not respond to start with an active paddle")
    press(game, "Escape")
    wait_until(lambda: not window("RetroArch"), "RetroArch window did not close normally")


def assert_retro_log(log, core, guest):
    output = log.read_text(errors="replace")
    for expected in (f'\"{core}\"', f'\"{guest}\"', "XRGB8888", "Started synchronous audio driver",
                     "RetroArch 1.22.2", "[PulseAudio]", "[Core] Unloading game"):
        if expected not in output:
            raise RuntimeError(f"RetroArch log missing {expected}")


def executable_script(path, content):
    path.write_text("#!/bin/sh\n" + content + "\n")
    path.chmod(0o700)


def main():
    parser = argparse.ArgumentParser()
    for option in ("archive", "retroarch", "es-de", "evidence"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--sha256", required=True)
    args = parser.parse_args()
    root = args.evidence.absolute()
    root.mkdir()
    pack = root / "Installed playtest"
    files = extract_candidate(args.archive, pack, args.sha256)
    for name, identity in FRONTEND_HASHES.items():
        runtime = getattr(args, name).absolute()
        if frontend_digest(runtime) != identity:
            raise RuntimeError(f"The extracted {name} AppRun does not match its pinned executable")
    retroarch, es_de = args.retroarch.absolute(), args.es_de.absolute()
    if os.environ.get("JW_DECK_XVFB") != "1" or not os.environ.get("DISPLAY"):
        raise RuntimeError("Use the selected CMake verification mode to obtain a private Xvfb display")
    if not os.environ.get("PULSE_SERVER"):
        raise RuntimeError("Set PULSE_SERVER to a task-local audio service")
    command("pactl", "info")
    core = pack / "libretro/cores/jaggywar_libretro.so"
    guest = pack / "games/Jaggywar Catch.jgd"
    direct = root / "direct"
    es_case = root / "es-de"
    direct.mkdir()
    es_case.mkdir()
    ra_home = root / "retroarch-home"
    ra_home.mkdir()
    config = root / "Playtest config.cfg"
    config.write_text(f'''
libretro_directory = "{core.parent}"
libretro_info_path = "{pack / 'libretro/info'}"
audio_driver = "pulse"
video_driver = "gl"
input_driver = "x"
video_fullscreen = "false"
video_smooth = "false"
config_save_on_exit = "false"
pause_nonactive = "false"
quit_press_twice = "false"
input_player1_a = "x"
input_exit_emulator = "escape"
'''.lstrip())
    common = dict(os.environ, LIBGL_ALWAYS_SOFTWARE="1")
    ra_env = dict(common, APPDIR=str(retroarch.parent), HOME=str(ra_home),
                  XDG_CONFIG_HOME=str(ra_home / ".config"))
    log = direct / "retroarch.log"
    with application([retroarch, "--verbose", "--log-file", log, "--config", config, "-L", core, guest],
                     ra_env, direct / "process.log") as process:
        play(direct)
        if process.wait(timeout=6):
            raise RuntimeError("Direct RetroArch process exited with an error")
    assert_retro_log(log, core, guest)

    es_home = root / "es-de-home"
    es_home.mkdir()
    (es_home / "ROMs").mkdir()
    settings = es_home / "ES-DE/settings"
    settings.mkdir(parents=True)
    (settings / "es_settings.xml").write_text('<string name="OpenGLVersion" value="3.3" />\n')
    custom = es_home / "ES-DE/custom_systems"
    custom.mkdir()
    seed_games = root / "Existing games"
    seed_games.mkdir()
    seed_guest = seed_games / "Existing.seed"
    seed_guest.write_text("Existing custom entry\n")
    seed_command = root / "Existing Runner.sh"
    seed_result = es_case / "existing-launch.log"
    executable_script(seed_command, f'printf "%s\\n" "$@" > {shlex.quote(str(seed_result))}')
    seed = f'''
<system><name>existing</name><fullname>Z Existing system</fullname>
<path>{escape(str(seed_games))}</path><extension>.seed</extension>
<command>"{escape(str(seed_command))}" %ROM%</command><theme>atarijaguar</theme></system>
'''
    template = (pack / "es_systems-jaggywar.xml").read_text()
    wrapper = root / "RetroArch Runner.sh"
    log = es_case / "retroarch.log"
    executable_script(wrapper, "exec " + shlex.join([
        "env", f"APPDIR={retroarch.parent}", f"HOME={ra_home}",
        f"XDG_CONFIG_HOME={ra_home / '.config'}", str(retroarch),
        "--verbose", "--log-file", str(log),
    ]) + ' "$@"')
    for token, value in {"GAMES": guest.parent, "RETROARCH": wrapper,
                         "CONFIG": config, "CORE": core}.items():
        template = template.replace(f"@{token}@", escape(str(value)))
    xml = custom / "es_systems.xml"
    xml.write_text(f"<systemList>{seed}</systemList>\n")
    merged = xml.read_text().replace("</systemList>", template + "</systemList>")
    xml.write_text(merged)
    es_log = es_case / "es-de.log"
    with application([es_de, "--home", es_home, "--resolution", "1280", "800",
                      "--no-splash", "--no-update-check", "--debug"],
                     dict(common, APPDIR=str(es_de.parent), HOME=str(es_home)), es_log) as process:
        launcher = wait_until(lambda: window("ES-DE"), "ES-DE did not create a window")
        wait_until(lambda: "Total game count: 2" in es_log.read_text(errors="replace"),
                   "ES-DE did not discover both custom systems")
        wait_until(lambda: "Application startup time" in es_log.read_text(errors="replace"),
                   "ES-DE did not finish startup")
        sleep(0.25)
        press(launcher, "Return")
        sleep(0.70)
        press(launcher, "Return")
        play(es_case)
        if process.poll() is not None:
            raise RuntimeError("ES-DE did not stay running after RetroArch exited")
        sleep(0.50)
        capture(launcher, es_case / "returned.png")
        for key in ("BackSpace", "Right", "Return", "Return"):
            press(launcher, key)
            sleep(0.60)
        wait_until(seed_result.is_file, "The existing ES-DE entry did not launch after return")
        if seed_result.read_text().strip() != str(seed_guest) or xml.read_text() != merged:
            raise RuntimeError("Existing custom configuration or launch arguments changed")
    assert_retro_log(log, core, guest)
    output = es_log.read_text(errors="replace")
    if "ES-DE 3.5.0" not in output or "Audio driver: pulseaudio" not in output:
        raise RuntimeError("ES-DE did not report the pinned version and expected audio driver")
    if any(digest((pack / name).read_bytes()) != sha for name, sha in files.items()):
        raise RuntimeError("Installed payload changed during verification")
    (root / "result.json").write_text(json.dumps({
        "archive_sha256": args.sha256, "payload": files,
        "frontend_executable_sha256": FRONTEND_HASHES,
        "direct_play": "passed", "es_de_play_and_return": "passed",
        "existing_custom_entry": "passed",
    }, indent=2) + "\n")
    print("Installed RetroArch and ES-DE qualification passed")


if __name__ == "__main__":
    main()
