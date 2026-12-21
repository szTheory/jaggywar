#!/bin/sh
# Container side of the installed-route check. Verifies and extracts the pinned
# frontend into the writable run directory, then hands the launch and the
# screenshot comparison to check.py. Diagnostics go to stderr; the host entry
# prints the single `outcome:` line.
set -eu

run=/mnt/run
core=/mnt/core.so
fixture=/mnt/fixture.jgd
scenario=/mnt/scenario.txt
check=/mnt/check.py
expected_core=$1
expected_fixture=$2

# The pinned RetroArch 1.22.2 x86-64 archive and its extracted AppRun.
expected_archive=7d62da9a21397d6e1b9490785cedbeafd262781b50115076736fbe8a77ef30e9
expected_apprun=b2ce657907acee8c8abb615538ca27fefdf26f9a7b4e428d55853c297249b30e
archive=$run/RetroArch.7z

# Check the frontend bytes before anything uses them. The run has no network,
# so the archive was copied into the writable run directory by the host entry.
printf '%s  %s\n' "$expected_archive" "$archive" | sha256sum -c - >&2 || {
    echo 'frontend archive digest mismatch' >&2
    exit 1
}

downloads=$run/frontends
mkdir -p "$downloads/outer"
7z x "-o$downloads/outer" "$archive" >&2
image=$(find "$downloads/outer" -type f -name '*.AppImage' | head -1)
if [ -z "$image" ]; then
    echo 'frontend archive has no AppImage' >&2
    exit 1
fi

# The AppImage launcher does not execute under translation, so unpack the
# SquashFS that starts where the ELF launcher ends.
offset=$(python3 -I -c '
import struct, sys
with open(sys.argv[1], "rb") as stream:
    header = stream.read(64)
if header[:6] != b"\x7fELF\x02\x01":
    sys.exit("expected a 64-bit little-endian ELF launcher")
table = struct.unpack_from("<Q", header, 40)[0]
size, count = struct.unpack_from("<HH", header, 58)
print(table + size * count)
' "$image")
unsquashfs -no-progress -o "$offset" -d "$downloads/retroarch" "$image" >&2
printf '%s  %s\n' "$expected_apprun" "$downloads/retroarch/AppRun" | sha256sum -c - >&2 || {
    echo 'frontend executable digest mismatch' >&2
    exit 1
}

# A fresh X display; every case gets fresh config/system/save directories
# under the run root. check.py owns the bounded launches and the comparison.
export DISPLAY=:99
Xvfb :99 -screen 0 640x480x24 >&2 2>&1 &
xvfb=$!
trap 'kill "$xvfb" 2>/dev/null || true' EXIT
i=0
while [ "$i" -lt 200 ]; do
    xdpyinfo -display :99 >/dev/null 2>&1 && break
    sleep 0.05
    i=$((i + 1))
done

set +e
python3 -B "$check" \
    --run-root "$run" \
    --retroarch "$downloads/retroarch/AppRun" \
    --core "$core" \
    --fixture "$fixture" \
    --scenario "$scenario" \
    --expected-core-sha "$expected_core" \
    --expected-fixture-sha "$expected_fixture"
code=$?
set -e
exit "$code"
