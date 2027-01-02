# Stage M2 test issues (2027-01-01)

Tests for the preprocessor required some manual fixing. One of them still fails, as well as a few other tests from M1 stage (likely a regression).

- **Model**: `qwen 4`
- **Previous context**: `011-2026-12-28-M2-more-compile-errors`
- **Thinking time**: 1066.1 seconds (17m46.1s)
- **Commit hash**: `7cd0d0c3b2820f870944cf862ffdeac86e9128be2ffa596dd1da813820fcffb5`
- **Attachments**: `make_check.stdout.txt`

---

The project finally compiles again so I was able to move forward into validating the tests. I had to apply a manual fix on most of them by adding `--dump-tokens` to their `flags` files, otherwise all the positive test cases would fail because the compiler exits with code `1` and the `compilation is not implemented yet` error message. The test `pre/skipped-block-suppresses` still fails, as well as four of the `tokens` tests that were passing before implementing the preprocessor. I'm attaching the output from `make check` as a text file for reference.

I suspect the failures of the `tokens` tests are caused by some regression issue introduced when the lexer was updated to be pull-based (those tests were passing right before that). For the issue with `pre/skipped-block-supresses`, I'd assume there is some problem somewhere in the code, but I couldn't find where the offending call to `free()` is being triggered, so I'm rather clueless.
