#!/bin/sh
# Generate a compilation database for the editor from the *actual* build flags.
# usage: gen_compile_commands.sh "<compiler flags>" [output.json]
#
# Assumes source paths contain no whitespace (true for this repository).
set -eu

flags=${1:?usage: gen_compile_commands.sh "<compiler flags>" [output.json]}
out=${2:-compile_commands.json}

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cxx=${CXX:-c++}

tmp="$out.tmp.$$"
{
    printf '[\n'
    first=1
    for src in $(find "$root/src" -name '*.cc' | LC_ALL=C sort); do
        [ "$first" -eq 1 ] || printf ',\n'
        first=0
        obj="$root/build/$(basename "$src").o"
        cmd="$cxx $flags -c $src -o $obj"
        esc=$(printf '%s\n' "$cmd" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g')
        printf '  {\n    "directory": "%s",\n    "file": "%s",\n    "command": "%s"\n  }' \
            "$root" "$src" "$esc"
    done
    printf '\n]\n'
} > "$tmp"

mv "$tmp" "$out"
