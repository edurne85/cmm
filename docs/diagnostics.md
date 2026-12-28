# Diagnostic catalogue

IDs are stable: once assigned, an ID is never reused or renumbered. A retired ID
is listed here as *retired* rather than reassigned.

## Rendering

`path:line:col: severity ID: message`, or `severity ID: message` when the
diagnostic has no location (docs/decisions.md D27). Notes render like errors but
carry no ID; they are follow-ups, not catalogue entries.

## Catalogue

| ID | Severity | Meaning | First emitted |
|----|----------|---------|---------------|
| E0001 | error | cannot open input file | M1 |
| E0002 | error | unexpected character | M1 |
| E0003 | error | empty character constant | M1 |
| E0004 | error | unterminated character constant | M1 |
| E0005 | error | unterminated string literal | M1 |
| E0006 | error | unrecognized escape sequence | M1 |
| E0007 | error | integer literal does not fit in 64 bits | M1 |
| E0008 | error | unterminated block comment | M1 |
| E0009 | error | hexadecimal integer literal is not supported | M1 |
| E0010 | error | unsupported preprocessor directive | M2 |
| E0011 | error | `#endif` without a matching conditional | M2 |
| E0012 | error | `#else` without a matching conditional | M2 |
| E0013 | error | unterminated conditional block | M2 |
| E0014 | error | malformed `#include` | M2 |
| E0015 | error | cannot open include file | M2 |
| E0016 | error | macro-like `#define` is not supported in v1 | M2 |
| E0017 | error | stray `#` not at the start of a line | M2 |
| E0018 | error | maximum `#include` depth exceeded | M2 |
| E0019 | error | duplicate `#else` | M2 |
| E0020 | error | malformed preprocessor directive | M2 |
| W0001 | warning | use of a name before its declaration | reserved, M4 |

## Adding a diagnostic

1. Assign the next free ID in `src/support/diagnostic_ids.hh`.
2. Add a row here.
3. Add a test that asserts the ID via `expect.err.contains`.
