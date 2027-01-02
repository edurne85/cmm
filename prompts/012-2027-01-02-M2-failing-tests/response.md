You're not clueless — `free(): invalid size` is a precise signal, and combined with the exit codes it points at one root cause. Let me lay out the pattern, because it is too regular to be coincidence.

## What the exit codes tell us

| Test | Input | Tokens the lexer emits | Failure |
|---|---|---|---|
| `tokens/unexpected-character` | `@` | **zero** | SIGSEGV (139) |
| `tokens/hex-literal` | `0x1F` | **zero** | SIGSEGV (139) |
| `tokens/unterminated-char` | `'a` | **zero** | SIGSEGV (139) |
| `tokens/unterminated-string` | `"abc` | **zero** | SIGSEGV (139) |
| `pre/skipped-block-suppresses` | contains `'\q'` | **one** | `free(): invalid size` (134) |
| `tokens/escape-unknown` | `'\q'` | one | passes |
| `tokens/number-overflow` | long decimal | one | passes |
| `tokens/unterminated-comment` | `/* abc` | **zero** | passes ← the anomaly |

The two failure modes are the two halves of the same bug:

- **Zero-token file:** `Lexer::Next` reads `tokens_.back()` from a vector that has never allocated. `_M_start` is `nullptr`, so `back()` computes `*(nullptr - 1)` → SIGSEGV.
- **Non-zero-token file:** the vector *has* allocated. `back()` reads `_M_start[-1]` — readable heap metadata, so no crash — and then `pop_back()` moves `_M_finish` **one element below the allocation**. The next `push_back` writes there, overwriting the preceding chunk's header. glibc notices at the next `free()` → `free(): invalid size` + SIGABRT. `tokens/escape-unknown` and `tokens/number-overflow` pass only by luck: they push exactly one token and never push again, so nothing is written below the buffer.

This is the `Next()` from two rounds ago, the one I flagged as defect #6 and then replaced. The guard is what prevents it:

```cpp
    const std::size_t count = tokens_.size();
    ScanToken();
    if (pos_ == before) { ...; continue; }
    if (tokens_.size() == count) { continue; }   // <-- ScanToken diagnosed, emitted nothing
    *out = std::move(tokens_.back());
    tokens_.pop_back();
```

**Check in ten seconds:** `grep -n "tokens_.back\|tokens_.size() == count" src/lex/lexer.cc`. If the second line is absent, that's the whole story.

## The anomaly, and why it matters

Under this diagnosis `tokens/unterminated-comment` should crash exactly like the other three zero-token cases — it doesn't. So either its `input.c--` differs from the manifest (worth knowing before we trust the rest of the corpus), or there is a second bug hiding behind the first. Please paste `tests/tokens/unterminated-comment/input.c--` and its `flags` when you get a moment. I'd rather find out now than have it surface in M4.

## Confirm without trusting my reasoning

Don't take the diagnosis on faith — ASan will name the line:

```sh
make clean
make CXXFLAGS="-O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer"
./build/cc-- --dump-tokens tests/tokens/unexpected-character/input.c--; echo "exit=$?"
```

If the hypothesis is right you get a heap-buffer-underflow report pointing at `lexer.cc`. If ASan is unavailable, `gdb --args ./build/cc-- --dump-tokens tests/tokens/hex-literal/input.c--` then `bt` at the crash.

Rebuild without the sanitizer before running the suite afterwards: `make clean && make && make check`.

## The `--dump-tokens` gap is my manifest error

That one is unambiguous and it's mine. In the M1 table I wrote *"Every `tokens/*` case uses `flags` = `--dump-tokens @CASE@/input.c--`"*, but in the M2 table I wrote *"Every `pre/*` case uses `flags` = `@CASE@/input.c--`"* — I dropped `--dump-tokens` for the whole new category. Hence "most of them" needed the manual fix. Your fix is correct; add this to `docs/testing.md` so the next category doesn't repeat it:

```markdown
## `flags` is not optional

Every case directory has a `flags` file. For lexer/preprocessor cases the default
content is `--dump-tokens @CASE@/input.c--`; omitting it makes the driver take the
"compilation is not implemented yet" path, which coincidentally satisfies cases
that expect exit 1 and silently weakens them.
```

That coincidence is worth noting explicitly: four of these tests would have reported `ok` on the exit-status check alone if the crash hadn't produced 139. A test that passes for the wrong reason is worse than one that fails.

## After the fix

Expect **42 passed**. If `pre/skipped-block-suppresses` still fails, it will fail as a *diagnostic* mismatch rather than a crash, and that would be a real preprocessor bug — send me the output.

I'll hold M3 until the suite is green and the `unterminated-comment` anomaly is explained.
