# Explicit decisions and trigger M0 stage (2026-12-27)

The previous response laid out a solid plan but also highlighted a few open points that should be answered before moving forward. This prompt provides explicit answers and instructs the model to implement the `M0` stage.

- **Model**: `qwen 4`
- **Previous context**: `003-2026-12-27-restart-by-parts`
- **Thinking time**: 1331 seconds (22m11s)
- **Commit hash**: `d2a706aab9ff48857c35f725044f7a597a5e7d90bed7effa829afddc0f4b9936`

---

Regarding $0, I want to add one more criteria to the Definition of done for milestones: No problems reported by VS Code in any new or updated file.

Regarding $1, these are my answers to each pending decision:
- `D1`: The `=>` operator in the original prompt was a typo. The compiler should support the standard `<=` operator instead.
- `D2`: Switch `true` to be `1` so it matches the normalisation of comparisons. Still, any non-zero value must be regarded as truthy in boolean contexts (ie: condition expression for conditionals and loops).
- `D3`: stick to the spec'd integer widths: the aim is to have all four widths available with explicit, simple names.
- `D4`: pointer size may vary between different targets, but for 6502 only 16 bits make sense. For example, a 65816 target is likely to be added later, which would need larger pointers.
- `D5`: `return` is indeed mandatory. It's ok to include `for`, `break`, and `continue` if they don't add too much complexity. Note that later versions are likely to add explicit labels and the `goto` statement.
- `D6`: Declarations may appear anywhere within a block, but trying to use a name before it's declared should trigger at least a warning.
- `D7`: As recommended.
- `D8`: As recommended for now. May be reviewed in later versions (especially once other targets and floating-point support are added).
- `D9`: As recommended.
- `D10`: As recommended for now. Stick to `ca65`'s default `6502` mode for now, other modes (such as `6502X` or `W65C02`) may be added in the future.
- `D11`: As recommended.
- `D12`: As recommended.

Proceed to implement the `M0` stage. Also produce initial versions of the `docs/decisions.md`, `docs/language.md`, and `docs/abi-6502.md` files with the specs and decisions defined so far.
