#!/bin/sh
# Minimal out-of-editor check: clean build, full test suite, editor database.
set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
cd "$root"

make clean
make all
make check
make compile-commands

echo "cc-- $(./build/cc-- --version)"
