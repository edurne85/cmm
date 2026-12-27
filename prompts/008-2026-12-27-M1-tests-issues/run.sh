#!/bin/sh
# cc-- test harness.
#
# A test case is a directory tests/<category>/<name>/ containing any of:
#   flags               one line: extra arguments for cc--
#                     (paths inside are interpreted relative to the repo root)
#   exit                expected exit status (default 0)
#   expect              exact expected stdout
#   expect.err          exact expected stderr
#   expect.contains     one substring per line; every line must appear in stdout
#   expect.err.contains one substring per line; every line must appear in stderr
#   stdin               fed to the program (default: /dev/null)
#   skip                presence skips the case; its contents are the reason
#
# See docs/testing.md. Run a subset with:  make check TEST='cli/*'
set -u

harness_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH= cd -- "$harness_dir/../.." && pwd)
cc_bin=${CC_BIN:-$root/build/cc--}
accept=${ACCEPT:-0}
filter=${TEST:-*}

if [ ! -x "$cc_bin" ]; then
    printf 'error: compiler not found at %s (run make)\n' "$cc_bin" >&2
    exit 1
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/cc--tests.XXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT INT HUP TERM

cd "$root" || exit 1

pass=0
fail=0
skip=0
failed=""

for case_dir in tests/*/*/; do
    [ -d "$case_dir" ] || continue
    name=${case_dir#tests/}
    name=${name%/}

    case "$name" in
        $filter) ;;
        *) continue ;;
    esac

    if [ -f "$case_dir/skip" ]; then
        skip=$((skip + 1))
        printf 'SKIP %s (%s)\n' "$name" "$(cat "$case_dir/skip")"
        continue
    fi

    flags=""
    if [ -f "$case_dir/flags" ]; then
        flags=$(sed "s|@CASE@|tests/${name}|g" "$case_dir/flags")
    fi
    want_status=0
    [ -f "$case_dir/exit" ] && want_status=$(cat "$case_dir/exit")
    stdin_file=/dev/null
    [ -f "$case_dir/stdin" ] && stdin_file="$case_dir/stdin"

    out="$work/stdout"
    err="$work/stderr"
    status=0
    $cc_bin $flags < "$stdin_file" > "$out" 2> "$err" || status=$?

    case_ok=1
    mismatch=0

    if [ "$status" -ne "$want_status" ]; then
        printf '  exit: expected %s, got %s\n' "$want_status" "$status"
        case_ok=0
        mismatch=1
    fi

    for spec in "expect:$out" "expect.err:$err"; do
        expected=${spec%%:*}
        actual=${spec#*:}
        if [ -f "$case_dir/$expected" ]; then
            if ! cmp -s "$actual" "$case_dir/$expected"; then
                printf '  mismatch in %s\n' "$expected"
                diff -u "$case_dir/$expected" "$actual" | sed -n '2,25p'
                case_ok=0
                mismatch=1
            fi
        fi
    done

    for spec in "expect.contains:$out" "expect.err.contains:$err"; do
        expected=${spec%%:*}
        actual=${spec#*:}
        [ -f "$case_dir/$expected" ] || continue
        while IFS= read -r needle; do
            [ -n "$needle" ] || continue
            if ! grep -F -q -- "$needle" "$actual"; then
                printf '  missing from %s: %s\n' "$expected" "$needle"
                case_ok=0
            fi
        done < "$case_dir/$expected"
    done

    if [ "$case_ok" -eq 1 ]; then
        pass=$((pass + 1))
        printf 'ok   %s\n' "$name"
        continue
    fi

    if [ "$ACCEPT" = "1" ]; then
        cp "$out" "$case_dir/expect"
        cp "$err" "$case_dir/expect.err"
        pass=$((pass + 1))
        printf 'ok   %s (accepted -- review the diff)\n' "$name"
        continue
    fi

    fail=$((fail + 1))
    failed="$failed $name"
done

printf '\n%d passed, %d failed, %d skipped\n' "$pass" "$fail" "$skip"
[ -n "$failed" ] && printf 'failed:%s\n' "$failed"
[ "$fail" -eq 0 ] || exit 1
exit 0
