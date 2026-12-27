#!/bin/sh
# Minimal out-of-editor check: clean build, full test suite, editor database.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"

make clean
make all
make check
make compile-commands

# Regression guard for the quoting bug that produced a file named "x86_64'".
test -f compile_commands.json
n_src=$(find src -name '*.cc' | wc -l | tr -d ' ')
n_ent=$(grep -c '"file"' compile_commands.json)
if [ "$n_src" -ne "$n_ent" ]; then
    printf 'ci: compile_commands.json has %s entries for %s sources\n' "$n_ent" "$n_src" >&2
    exit 1
fi

printf 'cc-- %s\n' "$(./build/cc-- --version)"
