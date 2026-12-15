#!/bin/sh
# Check one commit in the recorded container: gate, package, frontend check.
# usage: sh playtest/frontend-check/run.sh COMMIT CACHE_DIR OUTPUT_DIR
# CACHE_DIR keeps the two frontend downloads between runs. OUTPUT_DIR must be
# empty or absent. Keep both outside tracked files.
set -eu
unset CDPATH

if [ "$#" -ne 3 ]; then
    echo 'usage: run.sh COMMIT CACHE_DIR OUTPUT_DIR' >&2
    exit 2
fi
recipe=$(cd -- "$(dirname -- "$0")" && pwd -P)
repository=$(git -C "$recipe" rev-parse --show-toplevel)
commit=$(git -C "$repository" rev-parse --verify "$1^{commit}")
mkdir -p -- "$2" "$3"
cache=$(cd -- "$2" && pwd -P)
output=$(cd -- "$3" && pwd -P)
if [ -n "$(ls -A -- "$output")" ]; then
    echo "Output directory is not empty: $output" >&2
    exit 1
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/jaggywar-frontend.XXXXXXXX")
trap 'rm -rf -- "$work"' EXIT
trap 'exit 1' HUP INT TERM
work=$(cd -- "$work" && pwd -P)

# --no-local transfers only reachable objects, so the container sees no more
# than what the branches and tags of this repository hold.
git clone --quiet --no-local --no-hardlinks "$repository" "$work/source"
git -C "$work/source" checkout --quiet --detach "$commit"

image=jaggywar-frontend-check
uid=$(id -u)
[ "$uid" -ne 0 ] || uid=1000
docker build --platform linux/amd64 --build-arg "JW_UID=$uid" -t "$image" "$recipe"
docker run --platform linux/amd64 --rm --init \
    -v "$work/source:/mnt/source:ro" \
    -v "$recipe:/mnt/recipe:ro" \
    -v "$cache:/mnt/cache" \
    -v "$output:/mnt/output" \
    "$image" sh /mnt/recipe/inside.sh
