# Tests issues in M1: Source & lex (2026-12-27)

The code implemented at this stage seems to be working, but the tests are causing some problems again.

- **Model**: `qwen 4`
- **Previous context**: `007-2026-12-27-start-M1-stage`
- **Thinking time**: 309.4 seconds (5m09.4s)
- **Commit hash**: `f04e1c1c1aaaf6b9621dcc81c18fa7a24faf9677dd369bdd28ea1cd71a462dc9`
- **Attachments**: `run.sh` (`tests/harness`)

---

Most of the implementation seems fine, but I encountered a few issues.

First, the `@CASE@` feature in `tests/harness/run.sh` wasn't including the `tests/` chunk of the case's path, causing tests to break. I have attached my fixed version so you can review the fix.

In addition, the tests with an expected `exit` value of `1` are failing due to getting an `exit` value of `0`, so I suspect there is some bug with the reporting of compilation errors. For example, running `make check TEST='tokens/escape-unknown'` prints `  exit: expected 1, got 0` on `stdout` and these lines on `stderr`:

```
tests/harness/run.sh: 110: ACCEPT: parameter not set
make: *** [Makefile:85: check] Error 2
```

Manually running the built compiler with the test's input does print the error message to `stderr` but still exits with a 0 code. For example, running:
`./build/cc-- --dump-tokens tests/tokens/escape-unknown/input.c--; echo $?`
prints this to `stdout`:
```
tokens: 2
1:1 character-constant '\q'
2:1 end-of-file
0
```
(note that the last line comes from the `echo $?` command) and this to `stderr`:
```
tests/tokens/escape-unknown/input.c--:1:2: error E0006: unrecognized escape sequence
```

Review the error-handling code to ensure the correct exit code is returned before moving forward.
