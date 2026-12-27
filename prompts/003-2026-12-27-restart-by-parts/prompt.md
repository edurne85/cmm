# Full restart - working by parts (2026-12-27)

Earlier responses revealed that trying to tackle the whole project at once is a bit too much for the model. This prompt attempts to restart the process while breaking it down into more managable steps.

- **Model**: `qwen 4`.
- **Thinking time**: 680.2 seconds (11m20.2s)
- **Commit hash**: n/a

**Note**: while prompting, the original header was included by mistake in the prompt. That header is replicated here in the body of the prompt for consistency (so it matches the verbatim text of the prompt sent to the AI model)

---

# Full restart - working by parts (2026-12-27)

Earlier responses revealed that trying to tackle the whole project at once is a bit too much for the model. This prompt attempts to restart the process while breaking it down into more managable steps.

- **Model**: `qwen 4`.
- **Thinking time**:  seconds ()
- **Commit hash**: 

---

"C--" is an informal subset of the C language often used to describe algorythms before coding them into assembly or even machine code. For this project, we'll be using the explicit definitions below:

- Supported operators:
  - Arithmetic: `+`, `-`, `*`, `/`, and `%`
  - Logic and bitwise: `&`, `&&`, `|`, `||`, `!`, `~`, `^`, `<<`, and `>>`
  - Comparison: `<`, `>`, `<=`, `=>`, `==`, and `!=`
  - Assignment: `=`. Compound assignment operators may be added in a later version.
  - Pointer handling: `&` and `*`. `->` shouldn't be relevant for the types supported by the initial version.
- Types:
  - Built-in integer types: (all signed): `char` (8 bits), `short` (16 bits), `int` (32 bits), and `long` (64 bits).
  - Booleans will be handled as basic integer values, regarding zero as falsy and other values as truthy. Keywords `true` and `false` should be supported, translating to all bits set to 1 or 0, respectively.
  - Current version DOES NOT support any floating-point capabilities. This may be added in later versions.
  - Pointers are necessary. Keep pointer arithmetic support to the bare minimum necessary to handle other functionalities.
  - Keep array support to the bare minimum to allow handling zero-terminated strings.
  - No complex types (`struct`, `enum`, `typedef`, etc) needed on this version.
- Structural elements:
  - Function declarations and calls. Must allow full recursion (limited only by hardware capabilities). Rely on hardware stack when available and reasonable, implement software-based solutions when needed.
  - Support conditional `if` - `elseif` - `else` structures.
  - Support simple `while` and `do .. while` loop structures.
  - Support `const` declarations (should be replaced by values in the compiled code).
  - Support global and block scopes for symbols (variables, constants, etc)
- Preprocessor:
  - Support `#include` directives
  - Support "flag" `#define` directives as well as the `#ifdef`, `#ifndef`, and `#endif` directives for conditional inclusion.
  - This version doesn't need support for `#define` for macros.

The initial version will only target the 65x02 architecture, but other architectures may be included later.

Plan an implementation of a C-- compiler that generates assembly code for the target platform(s). The compiler will be built with C/C++ using free software tools such as GCC and GNU Make. For now, produce a detailed plan, but don't write any code yet.
