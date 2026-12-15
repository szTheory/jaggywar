#!/bin/sh
# Runs inside the container that run.sh starts. It expects the clone at
# /mnt/source, and writable /mnt/cache and /mnt/output.
set -eu

cache=/mnt/cache
output=/mnt/output
# The artifact leak guard rejects a manifest that contains the source path, so
# the path must not be a substring of anything tracked (/work is one).
source_dir=/jwrun/source
results=/jwrun/results
downloads=/jwrun/frontends
mkdir "$results" "$downloads"

retroarch_url=https://buildbot.libretro.com/stable/1.22.2/linux/x86_64/RetroArch.7z
retroarch_sha256=7d62da9a21397d6e1b9490785cedbeafd262781b50115076736fbe8a77ef30e9
es_de_url=https://packages.es-de.org/release/3.5.0/ES-DE_x64_SteamDeck.AppImage
es_de_sha256=25c99841f14bc77272332dfc6bff6b219d3e77734380afbabb72a729f44161dc

finish() {
    status=$?
    trap - EXIT
    if command -v pulseaudio >/dev/null 2>&1; then
        pulseaudio --kill >/dev/null 2>&1 || true
    fi
    if [ -f "$source_dir/build/verification-runs/current.json" ]; then
        cp "$source_dir/build/verification-runs/current.json" "$results/gate-receipt.json" || status=1
    fi
    if [ "$status" -eq 0 ]; then
        echo 'status=passed' >>"$results/summary.txt"
    else
        echo 'status=failed' >>"$results/summary.txt"
    fi
    cp -R "$results/." "$output/" || status=1
    exit "$status"
}
: >"$results/summary.txt"
trap finish EXIT
trap 'exit 1' HUP INT TERM

# Check each download before anything uses it, so a bad input stops the run.
fetch() {
    url=$1
    expected=$2
    file=$cache/${url##*/}
    if [ ! -f "$file" ]; then
        curl --fail --silent --show-error --location --proto '=https' \
            --proto-redir '=https' --max-time 900 -o "$file.part" "$url"
        mv "$file.part" "$file"
    fi
    printf '%s  %s\n' "$expected" "$file" | sha256sum -c -
}
fetch "$retroarch_url" "$retroarch_sha256"
fetch "$es_de_url" "$es_de_sha256"

# The AppImage launchers did not execute under translation, so unpack the
# SquashFS that starts where the ELF launcher ends.
unpack_appimage() {
    offset=$(python3 -I -c '
import struct, sys
with open(sys.argv[1], "rb") as stream:
    header = stream.read(64)
if header[:6] != b"\x7fELF\x02\x01":
    sys.exit("expected a 64-bit little-endian ELF launcher")
table = struct.unpack_from("<Q", header, 40)[0]
size, count = struct.unpack_from("<HH", header, 58)
print(table + size * count)
' "$1")
    unsquashfs -no-progress -o "$offset" -d "$2" "$1" >/dev/null
}

mkdir "$downloads/outer"
7z x "-o$downloads/outer" "$cache/${retroarch_url##*/}" >/dev/null
retroarch_image=$(find "$downloads/outer" -type f -name '*.AppImage')
if [ ! -f "$retroarch_image" ]; then
    echo 'Expected one AppImage in the RetroArch archive' >&2
    exit 1
fi
unpack_appimage "$retroarch_image" "$downloads/retroarch"
unpack_appimage "$cache/${es_de_url##*/}" "$downloads/es-de"

cp -R /mnt/source "$source_dir"
cd "$source_dir"
{
    echo "commit=$(git rev-parse HEAD)"
    echo "tree=$(git rev-parse 'HEAD^{tree}')"
    echo "retroarch_sha256=$retroarch_sha256"
    echo "es_de_sha256=$es_de_sha256"
} >>"$results/summary.txt"

cmake -P cmake/Verify.cmake

archive=$results/jaggywar-steam-deck-playtest.tar.gz
sh tools/package-deck-playtest build/verify-release "$archive"
archive_sha256=$(sha256sum "$archive" | cut -d ' ' -f 1)
echo "archive_sha256=$archive_sha256" >>"$results/summary.txt"

export XDG_RUNTIME_DIR=/jwrun/runtime
mkdir -m 0700 "$XDG_RUNTIME_DIR"
pulseaudio --daemonize=yes --exit-idle-time=-1 -n \
    --load="module-native-protocol-unix socket=$XDG_RUNTIME_DIR/pulse.sock auth-anonymous=1" \
    --load='module-null-sink sink_name=jaggywar_test'
export PULSE_SERVER="unix:$XDG_RUNTIME_DIR/pulse.sock"
export PULSE_SINK=jaggywar_test

cmake \
    -DJW_DECK_ARCHIVE="$archive" \
    -DJW_DECK_SHA256="$archive_sha256" \
    -DJW_DECK_RETROARCH="$downloads/retroarch/AppRun" \
    -DJW_DECK_ES_DE="$downloads/es-de/AppRun" \
    -DJW_DECK_EVIDENCE="$results/evidence" \
    -P cmake/Verify.cmake
