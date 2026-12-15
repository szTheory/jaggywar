#!/bin/sh
# Optional rebuild of the recorded compiled C image from the recorded sources.
# usage: sh tools/rebuild-compiled-guest.sh GCC_DIR BINUTILS_DIR
# GCC_DIR holds bin/m68k-elf-gcc and BINUTILS_DIR holds bin/m68k-elf-ld. Set
# JW_M68K_LIBRARY_PATH if those programs need extra shared-library directories
# on macOS, which drops DYLD_LIBRARY_PATH when it starts /bin/sh.
# Nothing is downloaded or installed, and no build output stays behind.
set -eu
# With CDPATH set, cd can print the directory and corrupt the paths below.
unset CDPATH

if [ "$#" -ne 2 ]; then
    echo 'usage: rebuild-compiled-guest.sh GCC_DIR BINUTILS_DIR' >&2
    exit 2
fi
gcc_dir=$(cd "$1" && pwd)
binutils_dir=$(cd "$2" && pwd)
fixtures=$(cd "$(dirname "$0")/../fixtures/compiled" && pwd)
sources=$fixtures/jaguar-tools
if [ -n "${JW_M68K_LIBRARY_PATH:-}" ]; then
    DYLD_LIBRARY_PATH=$JW_M68K_LIBRARY_PATH
    export DYLD_LIBRARY_PATH
fi

recorded() {
    value=$(sed -n "s/^set($1 \"\{0,1\}\([0-9a-f]*\)\"\{0,1\})\$/\1/p" "$fixtures/hello.cmake")
    [ -n "$value" ] || { echo "rebuild: $1 is not recorded" >&2; exit 1; }
    echo "$value"
}
sha256() {
    if command -v sha256sum >/dev/null 2>&1; then
        sha256sum "$1" | cut -d ' ' -f 1
    else
        shasum -a 256 "$1" | cut -d ' ' -f 1
    fi
}
raw_bytes=$(recorded JW_COMPILED_RAW_BYTES)
raw_sha256=$(recorded JW_COMPILED_RAW_SHA256)

work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

gcc=$gcc_dir/bin/m68k-elf-gcc
tool=$binutils_dir/bin/m68k-elf

# The start files use jagc syntax. These edits are all GNU as needs: ';' starts
# a comment, '$' marks hex, '.68000' and '.dc.b' with a string are unknown.
for name in crt0 crt_end; do
    sed -e 's/;/|/g' -e 's/\$\([0-9A-Fa-f][0-9A-Fa-f]*\)/0x\1/g' \
        -e '/^[[:space:]]*\.68000/d' -e "s/\.dc\.b[[:space:]]*'JCRT'/.ascii \"JCRT\"/" \
        "$sources/rt/$name.s" >"$work/$name.s"
    "$tool-as" -m68000 --register-prefix-optional -o "$work/$name.o" "$work/$name.s"
done

gcc_include=$("$gcc" -print-file-name=include)
compile() {
    "$gcc" "-B$binutils_dir/m68k-elf/bin/" -m68000 -Os -ffreestanding -nostdinc \
        -I "$sources/rt/include" -isystem "$gcc_include" "$@"
}
compile -c "$sources/examples/hello.c" -o "$work/hello.o"
compile -fno-tree-loop-distribute-patterns -ffunction-sections \
    -c "$sources/rt/libc.c" -o "$work/libc.o"
libgcc=$("$gcc" -m68000 -print-libgcc-file-name)

"$tool-ld" -Ttext=0x4000 -e c_start --gc-sections -o "$work/image.elf" \
    "$work/crt0.o" "$work/hello.o" "$work/libc.o" "$libgcc" "$work/crt_end.o"
"$tool-objcopy" -O binary "$work/image.elf" "$work/image.bin"

size=$(($(wc -c <"$work/image.bin")))
digest=$(sha256 "$work/image.bin")
echo "libgcc.a SHA-256 $(sha256 "$libgcc")"
echo "ELF SHA-256      $(sha256 "$work/image.elf")"
echo "flat image       $size bytes, SHA-256 $digest"
if [ "$size" != "$raw_bytes" ] || [ "$digest" != "$raw_sha256" ]; then
    echo "rebuild: differs from the recorded $raw_bytes bytes, SHA-256 $raw_sha256" >&2
    exit 1
fi
echo 'rebuild: matches the recorded image'
