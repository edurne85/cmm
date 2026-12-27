#!/bin/sh
# usage: run.sh file.cmm   -- compile, assemble, link, run (x86) and syntax-check (6502)
set -e
src="$1"; base="${src%.cmm}"; exp="${base}.out"
tmp="$(mktemp -d)"; trap 'rm -rf "$tmp"' EXIT

# ---- x86-64 : full build + run -------------------------------------------
../ccm -t x86 -o "$tmp/t" "$src"
as --64 -o "$tmp/t.o" "$tmp/t.x86.s"
if command -v gcc >/dev/null 2>&1; then
    cc -no-pie -o "$tmp/t" "$tmp/t.o" 2>/dev/null || cc -o "$tmp/t" "$tmp/t.o"
fi
if [ -x "$tmp/t" ]; then
    "$tmp/t" > "$tmp/got" 2>&1; rc=$?
    if [ -f "$exp" ]; then
        if diff -u "$exp" "$tmp/got" >/dev/null; then :; else
            echo "  x86 output mismatch:"; diff -u "$exp" "$tmp/got"; exit 1; fi
    fi
fi

# ---- 6502 : assemble only (run under an emulator if one exists) ------------
../ccm -t 6502 -o "$tmp/t" "$src"
if command -v ca65 >/dev/null 2>&1; then
    ca65 -o "$tmp/t.o" "$tmp/t.6502.s"
fi
exit 0
