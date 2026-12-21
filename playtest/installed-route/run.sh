#!/bin/sh
# Installed-route check: run the public input fixture through a pinned,
# digest-checked RetroArch in an isolated container.
#
# usage: sh playtest/installed-route/run.sh COMMIT CACHE_DIR OUTPUT_DIR
#        sh playtest/installed-route/run.sh --self-test
#
# Prints exactly one `outcome: NAME` line on stdout and exits with the
# documented code:
#   pass 0, usage 2, wrong-core-digest 3, wrong-content 4, blank-frame 5,
#   stale-frame 6, missing-input 7, hang 8, error 1
# Diagnostics go to stderr. The prepare step may use network; the run step has
# none. The route is optional/CI-ready, not a required CTest or hosted stage.
set -eu
unset CDPATH

recipe=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd -P)
repository=$(git -C "$recipe" rev-parse --show-toplevel)

print_outcome() {
    printf 'outcome: %s\n' "$1"
    exit "$2"
}

sha256_file() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d' ' -f1
    else
        shasum -a 256 "$1" | cut -d' ' -f1
    fi
}

if [ "${1-}" = "--self-test" ] && [ "$#" -eq 1 ]; then
    mode=self-test
elif [ "$#" -eq 3 ]; then
    mode=run
    commit_arg=$1
    cache_arg=$2
    output_arg=$3
else
    echo 'usage: run.sh COMMIT CACHE_DIR OUTPUT_DIR' >&2
    echo '       run.sh --self-test' >&2
    print_outcome usage 2
fi

if [ "$mode" = run ]; then
    commit=$(git -C "$repository" rev-parse --verify "$commit_arg^{commit}" 2>/dev/null) || {
        echo "Unknown commit: $commit_arg" >&2
        print_outcome usage 2
    }
    mkdir -p -- "$cache_arg" "$output_arg" 2>/dev/null || print_outcome usage 2
    cache=$(cd -- "$cache_arg" && pwd -P)
    output=$(cd -- "$output_arg" && pwd -P)
    if [ -n "$(ls -A -- "$output")" ]; then
        echo "Output directory is not empty: $output" >&2
        print_outcome usage 2
    fi
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/jaggywar-installed-route.XXXXXXXX")
route_image=''
cleanup() {
    if [ -n "$route_image" ]; then
        docker rmi "$route_image" >/dev/null 2>&1 || true
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

image=jaggywar-frontend-check:latest
if ! docker image inspect "$image" >/dev/null 2>&1; then
    docker build --platform linux/amd64 --build-arg "JW_UID=$(id -u)" \
        -t jaggywar-frontend-check "$recipe/../frontend-check" >&2 ||
        print_outcome error 1
fi

# Tag by project/build for this run. Removing the tag on exit leaves the
# cached jaggywar-frontend-check:latest image in place.
tag_suffix="self-test-$$"
if [ "$mode" = run ]; then
    tag_suffix="$(git -C "$repository" rev-parse --short "$commit")-$$"
fi
route_image="jaggywar-installed-route:${tag_suffix}"
docker tag "$image" "$route_image" >/dev/null 2>&1 || print_outcome error 1

# Self-test: inject each fault on synthetic inputs and prove the checker can
# fail. It needs no frontend, core or fixture.
if [ "$mode" = self-test ]; then
    set +e
    docker run --rm --platform linux/amd64 --network none --read-only \
        --cap-drop all --security-opt no-new-privileges \
        --user "$(id -u):$(id -g)" --tmpfs /tmp:rw,size=64m \
        -e PYTHONDONTWRITEBYTECODE=1 \
        -v "$recipe/check.py:/mnt/check.py:ro" \
        "$route_image" python3 -B /mnt/check.py --self-test >&2
    code=$?
    set -e
    if [ "$code" -eq 0 ]; then
        print_outcome pass 0
    fi
    print_outcome error 1
fi

# Prepare (network allowed): clone the commit and build the libretro core and
# the menu_input.jgd fixture as linux/amd64 objects the run container can load.
git clone --quiet --no-local --no-hardlinks "$repository" "$work/source" >&2 \
    || print_outcome error 1
git -C "$work/source" checkout --quiet --detach "$commit" >&2 \
    || print_outcome error 1
docker run --rm --platform linux/amd64 -v "$work/source:/mnt/source" -w /mnt/source \
    "$route_image" sh -c '
        cmake -S /mnt/source -B /mnt/source/build -DCMAKE_BUILD_TYPE=Release \
            -DJW_BUILD_LIBRETRO=ON -DJW_REBUILD_DEVELOPMENT_GUEST=OFF >&2 &&
        cmake --build /mnt/source/build --target jaggywar_libretro \
            jaggywar-wrap-guest jw-test-menu-input -j4 >&2 &&
        ctest --test-dir /mnt/source/build -R "^jw_menu_input_guest_rebuild$" \
            --output-on-failure >&2
    ' || print_outcome error 1

core="$work/source/build/jaggywar_libretro.so"
fixture="$work/source/build/menu_input.jgd"
if [ ! -f "$core" ] || [ ! -f "$fixture" ]; then
    echo 'prepare did not produce the core and fixture' >&2
    print_outcome error 1
fi
core_sha=$(sha256_file "$core") || print_outcome error 1
fixture_sha=$(sha256_file "$fixture") || print_outcome error 1

# Fetch and cache the pinned RetroArch archive (network allowed). The run has
# no network, so the verified archive is copied into the writable run dir.
archive=$cache/RetroArch.7z
ra_url=https://buildbot.libretro.com/stable/1.22.2/linux/x86_64/RetroArch.7z
if [ ! -f "$archive" ]; then
    curl --fail --silent --show-error --location --proto '=https' \
        --proto-redir '=https' --max-time 900 -o "$archive.part" "$ra_url" >&2 &&
        mv "$archive.part" "$archive" || print_outcome error 1
fi
mkdir -p "$work/run" || print_outcome error 1
cp "$archive" "$work/run/RetroArch.7z" || print_outcome error 1

# Run (network none, read-only root, no capabilities, non-root): only the core,
# the fixture, the scenario and a writable run directory are mounted.
set +e
docker run --rm --init --platform linux/amd64 \
    --network none --read-only --cap-drop all --security-opt no-new-privileges \
    --user "$(id -u):$(id -g)" --tmpfs /tmp:rw,size=64m \
    -v "$core:/mnt/core.so:ro" \
    -v "$fixture:/mnt/fixture.jgd:ro" \
    -v "$recipe/scenario.txt:/mnt/scenario.txt:ro" \
    -v "$recipe/check.py:/mnt/check.py:ro" \
    -v "$recipe/inside.sh:/mnt/recipe/inside.sh:ro" \
    -v "$work/run:/mnt/run" \
    "$route_image" sh /mnt/recipe/inside.sh "$core_sha" "$fixture_sha" >&2
code=$?
set -e

case "$code" in
    0) name=pass ;;
    2) name=usage ;;
    3) name=wrong-core-digest ;;
    4) name=wrong-content ;;
    5) name=blank-frame ;;
    6) name=stale-frame ;;
    7) name=missing-input ;;
    8) name=hang ;;
    *) name=error; code=1 ;;
esac
if [ -d "$work/run/cases" ]; then
    cp -R "$work/run/cases" "$output/" 2>/dev/null || true
fi
printf 'commit=%s\noutcome=%s\n' "$commit" "$name" >"$output/summary.txt"
printf 'outcome: %s\n' "$name"
exit "$code"
