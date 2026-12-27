# Original / starting prompt (2026-12-26)

This prompt was used to build the initial code for this project.

- **Model**: `qwen 4`.
- **Previous context**: none.
- **Thinking time**: 5649.7 seconds (reported)
- **Commit hash**: `7c3f0f091bd44b18b7efb09bf495860201b0be35955ff30baa9f6043f81af402`

---

"C--" is an informal subset of the C language often used to describe algorythms before coding them into assembly or even machine code. It supports basic arithmetic (`+`, `-`, `*`, `/`, and `%`) operators, logic and bitwise operations (`&`, `&&`, `|`, `||`, `!`, `~`, `^`, `<<`, and `>>`), basic comparisons (`<`, `>`, `<=`, `=>`, `==`, and `!=`), the basic assignment operator (`=`) (but not the compound assignment ones), and basic pointer functionality (`&` and `*` for reference and de-reference) with only byte-based pointer arithmetics.
The language doesn't support any types beyond the built-ins, and even those can depend on support from the target platform.
The language does support function declarations and calls, `if-else` blocks (with `else` and `elseif` chunks being optional), and `while` and `do .. while` loops, which would need to be implemented with comparison and conditional jump operations.

For 6502 platforms, it should support only the integer types `char` (8 bits), `short` (16 bits), `int` (32 bits) and `long` (64 bits); using chained operations and the processor's carry flag to handle operations on larger operands as needed. Some operations (such as multiplication) may need ad-hoc subroutines to work for each integer size: those should only be included once each on the resulting assembly program, and only when needed.

For x86 platforms, it should also support `float` (32 bit single precission IEEE 754 floating point) and `double` (64 bit double precission IEEE 754 floating point).

The C-- language also doesn't support `stdlib` nor any other built-in libraries: these funcionalities would be very dependant on the target platform.

Write a compiler in standard C that takes one or multiple C-- source and builds either 6502 and/or x86 assembly code for them (selected through flags).