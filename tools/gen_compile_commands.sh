#!/bin/sh
# Generate a compilation database for the editor from the *actual* build flags.
#
# usage: gen_compile_commands.sh "<compiler flags>" [output.json]
#
# The flags argument must be a single, quote-free string. The Makefile passes
# "$(CXX) $(ALL_CXXFLAGS)", and ALL_CXXFLAGS is kept free of quotes and spaces
# by writing build information to a generated header rather than -D macros.
set -eu

die() { printf 'gen_compile_commands: %s\n' "$1" >&2; exit 2; }

flags=${1-}
out=${2:-compile_commands.json}

[ -n "$flags" ] || die 'no compiler flags given'
case "$flags" in
    *\"*|*\') die "compiler flags must not contain quote characters: $flags" ;;
esac
case "$out" in
    *\"*|*\') die "refusing to write to a path mangled by shell quoting: $out" ;;
esac

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cxx=${CXX:-c++}

tmp="$out.tmp.$$"
entries=0
{
    printf '[\n'
    first=1
    for src in $(find "$root/src" -name '*.cc' | LC_ALL=C sort); do
        [ "$first" -eq 1 ] || printf ',\n'
        first=0
        entries=$((entries + 1))
        obj="$root/build/$(basename "$src").o"
        cmd="$cxx $flags -c $src -o $obj"
        esc=$(printf '%s\n' "$cmd" | sed -e 's/\\/\\\\/g' -e 's/"/\\"/g')
        printf '  {\n    "directory": "%s",\n    "file": "%s",\n    "command": "%s"\n  }' \
            "$root" "$src" "$esc"
    done
    printf '\n]\n'
} > "$tmp"

mv "$tmp" "$out"
printf 'wrote %s (%s source file%s)\n' "$out" "$entries" "$([ "$entries" -eq 1 ] && echo '' || echo s)"
