The user wants M1: lexer + diagnostics. Note the four open decisions weren't answered — they said "proceed", and my last message said "Answer those (or tell me to proceed on the recommendations and record them as Accepted)". They said "Proceed to implement Stage M1" — that's implicit acceptance of the recommendations. I should record O1, O2, D1, O11 as decided per recommendations... but O11 (license) can't be decided by me — a license is a legal choice. I should flag that SPDX headers are blocked until they choose; I'll proceed without SPDX headers (as M0 did) and note it.

Actually, careful: the user said "Proceed to implement Stage M1". I'll take that as accepting O1 (C-exact), O2 (`else if` only), D1 (`>=`), and note O11 still open → no SPDX headers yet, and the lexer must handle bytes ≥0x80 as opaque.

Now I need to produce the M1 file set. Let me design carefully.

Scope per my own plan:
- `src/support/source_manager` — files, line/column, `#line` markers
- `src/support/diagnostic` — IDs, categories, notes
- `src/lex/token.hh`, `src/lex/lexer.cc/hh`
- `--dump-tokens` CLI
- tests: `tests/tokens/`, `tests/diag/`
- docs updates: `docs/language.md`, `docs/decisions.md`, maybe new `docs/diagnostics.md` (catalogue created at M1 per D15!)

Important: D15 says the catalogue is `docs/diagnostics.md`, created at M1 alongside the first real diagnostic. So I must create it.

Also the DoD requires: builds clean under warning policy, tests for new behaviour, decisions updated, docs updated, no VS Code problems, one milestone one commit.

Also the harness needs extension for new test categories. The harness contract is generic: `flags`, `exit`, `expect`, `expect.err`, `expect.contains`, `expect.err.contains`, `stdin`, `skip`. For token dumping tests, we want to run `cc-- --dump-tokens file`. The `flags` file gives extra args; but the input file path varies. I need a way to reference the case directory. My harness says "paths inside `flags` are interpreted relative to the repo root". Hmm, that's awkward for test-local input files. Better: add support for a `input` file in the case dir, or allow `@DIR@` substitution. Let me think about the cleanest minimal approach.

Option: harness supports an optional `input` file in the case directory; if present, its path (relative to repo root: `tests/<category>/<name>/input.c--`) is substituted for a `@INPUT@` placeholder in `flags`. That's a clean, documented mechanism. Actually simpler: substitute `@CASE@` with the case dir path, and let flags reference `@CASE@/input.c--`.

Hmm, but I want to keep the harness change small and documented. Let me add two things:
1. `@CASE@` placeholder in `flags` → replaced with the case directory path (relative to root, e.g. `tests/tokens/plus-plus`).
2. Optional `input` file? That's more machinery. Let me just use `@CASE@`.

Actually, even simpler and more robust: harness sets an env var and passes `--dump-tokens` with the case's input file. But generic substitution is fine and documented.

Let me decide: I'll add `@CASE@` substitution to the harness. Keep it minimal: `flags=$(sed "s|@CASE@|$case_dir_rel|g" ...)`. Since flags is a single line read with `$(cat ...)`, do the substitution in shell parameter expansion: `flags=${flags//@CASE@/$name}` — but that's bash (pattern substitution `//` is bash 4+ / not POSIX). POSIX sh can't do that portably. Use sed:

```sh
flags=$(sed "s|@CASE@|$name|g" "$case_dir/flags")
```
But `$name` could contain `|`? No, directory names won't. Use `$case_dir` without trailing slash — `tests/tokens/plus-plus`. Careful: sed replacement with `&` or `\` in name — not a concern for our names. Fine.

Wait, `$name` is like `tokens/plus-plus` (I strip `tests/` prefix). So `@CASE@` → `tests/tokens/plus-plus`. Then flags line: `--dump-tokens @CASE@/input.c--`. Good.

Now, also for diag tests we want to check diagnostic IDs. Diagnostics go to stderr with a format like:

```
tests/tokens/bad-char/input.c--:3:12: error E0001: unrecognized character
```

Hmm, but for tests we want stable matching. `expect.err.contains` does substring matching with `grep -F`, which works fine for `E0001` etc. But file paths in diagnostics make golden files brittle if absolute. Using the relative path `tests/tokens/...` is fine since harness cd's to root.

Actually, do we want file:line:col in diagnostics at M1? Yes — SourceManager tracks it. But the lexer at M1 processes... hmm. At M1 we have no preprocessor, so the source file is read directly. Include handling is M2.

Let me now design the components concretely.

### Files

New:
- `src/support/source_manager.hh/.cc` — loads files into memory, maps byte offset → line/column, produces `SourceLocation` (file id, line, column, offset).
- `src/support/diagnostic.hh/.cc` — DiagnosticEngine: emits diagnostics with ID, severity, location, message; counts errors; supports notes; formats to stderr (or stdout for --dump?).
- `src/lex/token.hh` — TokenKind enum, Token struct (kind, text/spelling, value for numeric, location).
- `src/lex/lexer.hh/.cc` — the lexer itself.
- `docs/diagnostics.md` — catalogue.
- Tests.

Modified:
- `src/main.cc` — add `--dump-tokens`, wire up.
- `Makefile` — maybe nothing (SOURCES wildcard picks up `src/*/*.cc`; `src/lex/*.cc` matches `src/*/*.cc`). Good, no Makefile change needed. But REQUIRED_SRC could add new files. Let me update REQUIRED_SRC to include the new headers/sources? It's a "fail loudly" guard. I could list them. Maybe better to make it a directory-presence check. I'll add the new files explicitly — it's consistent.

Hmm, careful about scope creep. Let me keep REQUIRED_SRC updated with the new required files.

- `docs/decisions.md` — record O1, O2, D1 as Accepted (per recommendations), add new decisions D21+ for things M1 forces: diagnostic ID assignment policy, token set, escape sequence support, file extension, SourceManager line/col base (1-based), UTF-8 handling, `-W` flags? etc.
- `docs/language.md` — update: character literals & escapes (Provisional → defined), tokens, diagnostics section.
- `docs/testing.md` — document `@CASE@` and new categories.
- `README.md` — milestone status M1 done.
- `tests/cli/stages/expect.contains` maybe needs updating if `--dump-tokens` appears in help. Yes! `--help` output will now list `--dump-tokens`, and the `cli/help` test's expect.contains checks for `usage: cc--`, `--version`, `--stages`. Adding a line is fine (contains-based). But maybe add `--dump-tokens` to the help test. Good idea.

Also: what exit code when the input has errors? D16: `1` compilation failed (diagnostics emitted). So `--dump-tokens` with a bad file → exit 1. Good, testable.

### Token set

Keywords: `char`, `short`, `int`, `long`, `if`, `else`, `while`, `do`, `for`, `break`, `continue`, `return`, `const`, `true`, `false`, `void`? The brief lists types char/short/int/long, pointers. `void` is needed for function return types per language.md ("`void` | function return type only"). So include `void` keyword. Also `unsigned`? Deferred (O4) — but if a user writes `unsigned`, we should diagnose at M4, not lex weirdly. At M1 the lexer just produces identifiers; unknown identifiers are fine. Hmm, but should the lexer warn on `unsigned`? No — that's semantic. Keep lexer dumb.

Punctuators: from the brief: `+ - * / %`, `& && | || ! ~ ^ << >>`, `< > <= >= == !=`, `=`, and for the structure: `( ) { } ; ,`? Comma operator is deferred (O3) but comma is needed as a separator in declarations/parameter lists — `void f(int a, int b)`. So `,` must be a token (as a separator, not an operator). Also `[ ]` for arrays. Also `:`? No (no labels/switch/`?:`). `->` not supported.

So punctuators: `(`, `)`, `[`, `]`, `{`, `}`, `;`, `,`, and operators.

Numeric literals: decimal only in v1 per language.md ("No suffixes, no bases other than decimal in v1"). Hmm — that's a real limitation but it's what language.md says. Character literals with escapes.

Wait — language.md §3 says "Integer literals are decimal; ... No suffixes, no bases other than decimal in v1, no character-literal escapes beyond ...". So M1 lexer: decimal integers, character literals with escapes `\\ \' \" \n \t \r \0 \xHH`. Should `\xHH` be in the lexer or later? The escape processing is arguably lexical. Let me handle escapes in the lexer (produce the value), since language.md lists them. Actually, careful: `\xHH` in C is greedy (consumes all hex digits). Defining that is a language decision. Let me define: `\x` followed by 1–2 hex digits? Or exactly 2? C requires at least one and is greedy. For C-- v1 simplicity: define `\xHH` as exactly two hex digits? That's non-standard but simple and documented. Hmm, better to follow C: greedy, but bounded by value range? Let me just define it as "one or more hex digits, value taken modulo 2^width" — no, width isn't known at lex time.

Simplest defensible choice for M1: support the simple escapes `\a \b \f \n \r \t \v \\ \' \"` and `\x` followed by exactly one or two hex digits (documented as a deliberate restriction; more hex digits → diagnostic W?). Hmm, I'm overdesigning.

Let me look at what language.md currently says: "no character-literal escapes beyond `\\`, `\'`, `\"`, `\n`, `\t`, `\r`, `\0`, `\xHH`". So the documented set is: `\\ \' \" \n \t \r \0 \xHH`. I'll implement exactly that set and diagnose unknown escapes as an error (E-id). For `\xHH`: define as exactly two hex digits (documented restriction, recorded as a new decision D2x). That's clean, testable, and matches the doc. And I'll note in language.md that `\x` takes exactly two hex digits (a deliberate divergence from C's greedy rule) — record as decision.

Hmm, but wait. Is `\0` an escape for NUL? In C, `\0` is an octal escape. We're only supporting `\0` as NUL and no other octal escapes. Document it: octal escapes other than `\0` are not supported in v1; `\0` means NUL. Good.

Also what about unterminated character literals, unknown characters (e.g. `@`), and bytes ≥ 0x80? language.md says bytes ≥ 0x80 are opaque inside literals/comments; but as a bare character outside a literal they're not valid C-- source. The lexer should diagnose "unexpected byte" — but careful, comments! `//` and `/* */` comments — are they supported? The language doc doesn't mention comments! C-- as a C subset obviously has comments. language.md §1 mentions "comments" ("treats bytes ≥ 0x80 as opaque inside string and character literals and comments"). So comments exist. Must support `//` and `/* */` at M1. Unterminated block comment → error.

Also string literals: needed for strings (M7), but the lexer should handle them at M1 since they're just tokens. language.md §9 string literals. Include string literal tokenizing with escape processing? String escape processing producing bytes — at M1 we can tokenize strings and record the raw text plus decoded bytes. Hmm, do we want to store decoded bytes in the Token? For M1 `--dump-tokens` we want to show kind + spelling + value. Let me keep Token minimal: kind, start location, end location, and for literals: the decoded value (for numbers: the numeric value; for chars/strings: bytes). Storing arbitrary bytes in a token requires a buffer. Maybe simpler: Token holds kind, location range, and a `std::string_view` spelling (into the source buffer) plus, for numeric literals, a parsed value... but parsing a 64-bit decimal value can overflow (long is 64 bits). Overflow diagnostic — is that M1 or M4? Value range checking is arguably semantic. But the literal `99999999999999999999` overflows 64 bits. I'd say: M1 lexer parses decimal into unsigned 64-bit and diagnoses overflow beyond 64 bits (E-id), storing the bit pattern. That's testable and keeps M4 simpler. Record as a decision.

Hmm, but careful: is it the lexer's job? In real compilers it's often semantic. But since we store the value in the token, doing it at lex time is fine and gives early diagnostics. Let me do it and document: "decimal integer literals are parsed to 64 bits; a literal whose value does not fit in 64 bits is diagnosed (E00xx)".

Hmm, actually, maybe I should keep M1 purely lexical and defer value parsing to M4 semantic? The `--dump-tokens` output would then show spelling only. But it's nice to catch overflow. I think parsing at lex time is defensible and simpler to test. But there's a subtlety: negative literals are unary minus applied to a positive literal (language.md), so the lexer never sees a negative number. Good.

Let me decide the Token representation:

```cpp
enum class TokenKind { ... };
struct Token {
  TokenKind kind;
  SourceLocation begin;
  SourceLocation end;   // one past the last byte
  // payload depends on kind:
  //  kNumber: uint64_t bits
  //  kCharConstant / kStringLiteral: std::string bytes?
};
```

Using std::string in every token is wasteful but fine for M1. Alternatively keep a `std::string_view spelling` into the source buffer and a separate decoded-literal buffer owned by the lexer. For M1 simplicity and clarity, I'll store:
- `std::string_view spelling` (raw text, into the source buffer) — useful for identifiers and for diagnostics.
- `uint64_t number` for numeric literals.
- `std::string bytes` for character/string literal contents (decoded).

Hmm, two representations. Let me simplify: Token has `TokenKind kind`, `SourceLocation begin`, `SourceLocation end`, `std::string_view text` (raw slice), and `Literal literal` where Literal is a small struct {enum {None, Number, Character, String}; uint64_t number; std::string bytes;}. That's getting heavy.

Given "keep it simple, this is M1", maybe:

```cpp
struct Token {
  TokenKind kind;
  SourceLocation begin;
  SourceLocation end;
  std::string_view spelling;  // raw source text of the token
  uint64_t number = 0;        // valid when kind == kNumber
  std::string bytes;          // decoded contents for character/string literals
};
```

That's fine and honest. Memory: strings for literals only. OK.

Actually, hold on. Let me reconsider scope. The user wants M1: lexer + diagnostics. Deliverables per my own milestone table: "Lexer, source manager, diagnostics, `--dump-tokens`" and tests `tests/tokens/`, `tests/diag/`. Plus `docs/diagnostics.md` catalogue.

I should not balloon this. Let me produce a focused but complete file set:

1. `src/support/source_manager.hh` / `.cc`
2. `src/support/diagnostic.hh` / `.cc`
3. `src/lex/token.hh` (kinds + Token + keyword table + `kind_name`)
4. `src/lex/lexer.hh` / `.cc`
5. `src/main.cc` (modified: `--dump-tokens`, `--dump-tokens-file`? no; wire diagnostics; exit codes)
6. `docs/diagnostics.md` (new)
7. tests: `tests/tokens/*`, `tests/diag/*`
8. harness: `@CASE@` substitution
9. docs updates: decisions.md (new decisions), language.md (tokens/escapes/diagnostics), testing.md (`@CASE@`, categories), README (status), abi unaffected.

Let me also think about whether the lexer should be a standalone testable unit — yes, but our tests are black-box via the CLI (`--dump-tokens`). That's the harness contract. Good: no unit-test framework needed; tests drive the binary. That matches D18/golden approach.

Now `--dump-tokens` output format. Needs to be stable and greppable. Design:

```
tokens: 12
  1:1  keyword        "char"
```

Hmm. Let me design a format that's easy to assert on and stable:

```
<line>:<col> <kind> [<spelling>]
```

Maybe:

```
tokens 3
0001  1:1   keyword        char
```

Simplest robust: one token per line:

```
1:1 keyword char
```

But for numbers we want the value. And for the end location? Let me include end location to test spans. Format:

`<line>:<col>-<endline>:<endcol> <kind> <spelling>`

Hmm, columns for multi-line tokens (block comments, strings with newlines) matter.

Let me go with a fixed-column format:

```
  1:1-1:4   keyword          char
  2:1-2:3   identifier        abc
```

And a trailing summary line? The harness compares exact stdout via `expect` files — but exact golden files for token dumps will churn as we add token kinds. `expect.contains` is looser. For M1 tests, I think exact `expect` golden files are actually good (they document the format), but they'll churn when we add `for`/`break` etc. (no new token kinds at M1 though — M1 lexes everything). Actually token kinds are fixed at M1; churn comes later (M2 preprocessor directives, M3 nothing new). Fine, use exact `expect` for a few representative cases and `expect.contains` for error-message cases.

Wait, but there's a wrinkle: the token dump includes the file path in diagnostics, and the path is `tests/tokens/foo/input.c--` — stable. Good.

Let me define the dump format precisely:

```
cc-- tokens: <n>
<location> <kind> <spelling>
```

Hmm, the header line with count is nice for `expect.contains` tests ("tokens: 5"). Let me include it.

Actually let me keep it dead simple and stable:

```
tokens: 6
1:1 keyword char
1:6 identifier abc
...
```

For a number token, print the decoded value too? e.g. `1:1 number 42 [value=42]`. Hmm. Let me print spelling only, plus value for numbers when it differs... no. Let me print: `<line>:<col> <kind> <spelling>` and for numeric tokens append `= <value>`? I worry about over-engineering the display.

Decision: format is

```
tokens: <count>
<line>:<col> <kind> <raw spelling>
```

where `<raw spelling>` is the exact source text. For numbers, the value is derivable from the spelling (decimal only), so no need to print it. Except for overflow diagnostics which are errors anyway. And character escapes: spelling shows `\n` raw, value is the byte. Printing the raw spelling is enough for M1; decoded values matter at M4/M7. Hmm, but then we can't test escape decoding at M1 via --dump-tokens. We could test it via a diagnostic? No.

Maybe add `--dump-tokens` printing decoded bytes for character/string literals as escapes. That's more useful and testable. Let me include a value field only when it differs from a trivial reading... no, conditional fields are bad for goldens.

OK here's a cleaner idea: print three fields always: `line:col`, `kind`, and `spelling` (raw). Plus for character and string literals, print the decoded length? Meh.

I'll keep `line:col kind spelling` and note that decoded values are tested at M4/M7. Actually — hmm, escape decoding *is* lexer work, and I want a test that `\n` decodes to byte 0x0A. Without a way to observe it, the feature is untested.

Compromise: print the decoded value for character/string tokens as a quoted, escaped string. So format:

```
tokens: 4
1:1 keyword char
2:1 character 'a'
```

Ugh, formatting. Let me settle: fields separated by single spaces, and the spelling field is quoted when it contains whitespace? No — always unquoted raw spelling is simplest but ambiguous for identifiers with... identifiers can't contain spaces. Comments can contain spaces (block comment spanning lines). Strings can contain spaces.

Final decision on format — use a simple, unambiguous, line-oriented format:

```
tokens: 5
1:1 keyword char
2:1 number 42
3:5 character '\n'
4:1 string "a b"
5:9 eof <end of file>
```

Where for `character` and `string` the field shows the decoded bytes rendered with C-style escapes, and for everything else it shows the raw spelling. Hmm, inconsistent but pragmatic...

No. Let me be principled: print `line:col kind spelling` where spelling is the RAW source text, always verbatim, and add a separate optional flag `--dump-tokens-values` that prints decoded values? Too many flags.

Simplest principled thing: the dump prints the raw spelling for every token, and for `character`/`string` tokens it additionally prints the decoded byte count? No.

You know what — I'm way overthinking a debug output format. Let me do this:

```
tokens: 5
1:1  keyword    char
2:1  number     42
3:1  character  'a'      bytes=61
4:1  string     "ab"     bytes=6162
5:1  eof
```

No. Clean final answer:

Line format: `<line>:<col> <kind> <spelling>` where `<spelling>` is the raw source text of the token, verbatim (for eof: the empty string, so the line ends after the kind). Plus a summary line `tokens: N` first. And I'll test escape decoding by... adding the decoded value to the character/string kinds only, documented as such.

FINE. Decision (final, documented in docs/testing.md): the dump format is

```
tokens: <n>
<line>:<col> <kind> <spelling>
```

- `<spelling>` is the raw source text, verbatim, for every token except `eof` (empty).
- For `character` and `string` tokens the spelling is the raw literal including quotes — escape decoding is therefore visible only indirectly.

And to make escape decoding testable at M1, I'll add the decoded bytes to the dump for those two kinds as a trailing `hex:` field. Hmm, but then the field count varies per line, which is fine for a human-readable dump and for `expect.contains` tests, and goldens will show it.

Hmm, actually, wait. Let me reconsider: is escape decoding even M1 work? The lexer produces tokens; decoding escapes is naturally lexer work. But I could defer *value* computation to M4 (semantic) and keep M1 purely syntactic: token kinds + raw spelling + number parsing. Then escapes are tested at M4 when values matter. That's cleaner separation and less M1 surface. But then an *invalid* escape (`\q`) — is that a lex error or semantic? In C it's a warning/error at translation. I'd put "unrecognized escape sequence" as a lexer diagnostic (E-id) since it's about the literal's syntax. And unknown escape → error means the lexer must inspect escapes anyway, so it will naturally decode them.

OK: lexer decodes escapes, diagnoses unknown ones, and the dump shows raw spelling. To keep escape decoding testable I'll show, for character/string tokens, the decoded bytes as a hex string. I'll document the format in docs/testing.md. Done deliberating.

Hmm, let me simplify the format one final time to reduce risk:

```
tokens: 4
1:1 keyword char
1:6 number 42
1:10 character '\n'
```

and skip the hex field; instead test escapes via a *diagnostic*: an unterminated/invalid escape produces a diagnostic, and... no, that doesn't test decoding.

I'll include the hex field. It's one extra field on two kinds. Moving on.

Actually no — simpler and uniform: make the dump print the spelling verbatim for all kinds, and add a *separate* CLI flag `--dump-tokens-values`? No more flags.

FINAL:
```
tokens: <n>
<line>:<col> <kind> <spelling>
```
spelling verbatim raw text; for `eof`, spelling is empty (line is `<line>:<col> eof`). Escape decoding is exercised by M4 tests, and at M1 I test that invalid escapes are diagnosed. I'll note in docs/testing.md that decoded values become observable at M4 via `--dump-ast`-era tooling.

Hmm, but "untested feature" bugs me. Compromise that costs nothing: for character/string tokens, spelling is printed verbatim AND the harness test can use a diagnostic-free path...

No. Decision made: verbatim spelling only. Escape *validity* (unknown escapes, unterminated literals) is tested at M1 via diagnostics; escape *values* are tested at M4. This is a clean, defensible split and I'll say so explicitly in the response so the user can object.

Hmm, wait. Actually there's a neater option: `--dump-tokens` could print, for character/string tokens, the spelling verbatim — and I add a test where an escape sequence is invalid → diagnostic. Plus at M4 we test values. Yes. Done.

Now let me think about diagnostics design.

### Diagnostic engine

```cpp
enum class Severity { kNote, kWarning, kError, kFatal };

struct Diagnostic {
  std::string id;        // "E0001" / "W0001"
  Severity severity;
  SourceLocation location;
  std::string message;
  std::vector<Diagnostic> notes;  // follow-ups
};

class DiagnosticEngine {
 public:
  explicit DiagnosticEngine(bool warnings_as_errors = false);
  void report(const Diagnostic&);
  bool HaveErrors() const;
  int error_count() const;
};
```

Keep it small. Formatting:

```
tests/tokens/unterminated-char/input.c--:3:12: error E0002: unterminated character literal
note: ...
```

Style: `file:line:col: severity ID: message`. Severity words: `error`, `warning`, `note`. For fatal: `fatal error`? D16 says exit 3 internal error — ICEs abort, not diagnostics. Keep severities: note, warning, error. Maybe add `fatal` for unrecoverable lex state (e.g. input too large?). Skip fatal for now; error is enough. Actually, an ICE would be `cc--: internal error: ...` + abort. Add a helper `internal_error()` that prints and aborts? That's D13 policy. Let me include a minimal `ICE` path in main? Hmm, keep M1 focused: no ICE path yet, but the diagnostic engine supports severity `kError` and we note that ICEs abort (D13). I'll add a `Fatal` severity used for "cannot open input file"? No — that's a normal error (E-id) with exit 1.

Hmm: file-not-found → error, exit 1 (compilation failed). Yes.

Also need: error limit? "cap reported errors per translation unit" was in my plan. Add a max-errors count (e.g. 20) with a final "too many errors" note? For M1 keep a simple cap constant and document. Let me include `kMaxDiagnostics` = 20 and emit a final error? That could confuse tests. Let me skip the cap at M1 and note it as deferred (parser panic mode at M3 needs it). Hmm, my plan said "cap reported errors per translation unit". I'll add the cap in the diagnostic engine with a documented constant, and a test? A test would need 20+ errors — easy: a file with many unknown characters. Eh, skip the cap; record as deferred to M3 (error recovery). Simpler. Actually, no cap means a pathological file floods output; the harness captures it anyway. Fine, defer.

### Source manager

```cpp
class SourceManager {
 public:
  // Returns a file id, or -1 with a diagnostic if the file cannot be read.
  FileId AddFile(const std::string& path);
  std::string_view spelling(FileId) const;  // whole-file text
  SourceLocation Locate(FileId, size_t offset) const;  // offset -> line/col
  ...
};
```

For M1: read files as bytes; store line-start offsets per file; locate maps offset→(line 1-based, column 1-based in bytes). Include `#line` markers? That's M2 (preprocessor line tracking). language.md mentions `#line` out of scope for v1 preprocessor. So SourceManager at M1 just does file→text and offset→location. Keep the API ready for M2 (FileId, buffers) without implementing includes.

Column semantics: byte column, 1-based. Document: "columns count bytes, not UTF-8 code points" — record as a decision (D2x). language.md says bytes ≥0x80 are opaque; so byte columns are consistent.

Reading files: binary read (fopen "rb", fread). Handle: missing file → diagnostic E0001? Let's assign IDs.

### Diagnostic ID allocation

D15: `E####` errors, `W####` warnings. Catalogue `docs/diagnostics.md`. Allocate:

- E0001 file-not-found / cannot-open-input
- E0002 unrecognized character (unexpected byte, e.g. `@`)
- E0003 unterminated character literal
- E0004 unrecognized escape sequence
- E0005 unterminated block comment
- E0006 character constant too large / empty character constant? (`''`) → E0006 empty character constant
- E0007 integer literal does not fit in 64 bits
- E0008 unterminated string literal? (strings: do we support at M1?)
- E0009 ...

Hmm, do I support string literals at M1? language.md §9 has string literals; M7 is "pointers, arrays, strings". The lexer can produce string tokens at M1 (it's lexical). I'll include string literals in the lexer with basic escape handling, and diagnose unterminated strings. That gives E-ids for them. But string escape semantics (e.g. `\x` in strings) same rules.

Also: what about a `"` inside a character literal etc. — not M1's concern (semantic).

Let me define the ID ranges: reserve E0001–E0099 for lexer/source, and note the catalogue will assign per-area ranges later? That's a good idea for stability: reserve ranges by subsystem. Let me do:
- E0001–E0019: source manager / I/O
- E0020–E0059: lexical
- E0060–...: preprocessor (M2)
- etc.

Hmm, that's premature structuring but cheap and documented. Actually simpler: allocate sequentially as they arise and keep the catalogue as the source of truth. Sequential is fine; gaps are OK. But reserving ranges avoids renumbering later. I'll do sequential-with-documentation and note that IDs are never reused (a retired ID stays retired). That's the important invariant. Let me just allocate sequentially and state the invariant in docs/diagnostics.md.

Let me now enumerate M1 diagnostics:

Errors:
- E0001 cannot open input file (`file-not-found`)
- E0002 unexpected byte / unrecognized character
- E0003 empty character constant (`''`)
- E0004 unterminated character constant
- E0005 unrecognized escape sequence
- E0006 unterminated string literal  — hmm, do I want strings at M1? Let me include; it's ~20 lines.
- E0007 unterminated block comment
- E0008 integer literal out of range (does not fit 64 bits)
- E0009 empty file? No.
- Maybe E0009: character constant with a newline? covered by unterminated.

Warnings:
- W0001 ... hmm, what warnings does M1 produce? Maybe none. D6 (use before declaration) is M4. Could M1 warn about anything? Possibly "empty translation unit"? No. Let me have zero warnings at M1 and note that W0001 is reserved for M4 (use-before-declaration). Or produce a warning for `\x` with fewer than two hex digits → that's an error per our definition (exactly two required). Hmm, `\x4` — is that an error? Our rule: `\x` must be followed by exactly two hex digits. So `\x4'` → after `\x4` comes `'` which is not a hex digit → E0005 unrecognized escape? Better: a dedicated message "malformed \x escape" → reuse E0005 with a different message? IDs should map 1:1 to catalogue entries. Let me make E0005 = "unrecognized escape sequence" and cover `\x` with too few/many hex digits under a separate ID? "too many hex digits" — if we require exactly two, then `\x414` → the third hex digit... we'd lex `\x41` then `4` as a separate character constant char → then "unexpected character"? Messy but it's an error either way. Let me define E0005 for unknown escape chars and E0006 for malformed `\x` escape (wrong number of hex digits), diagnosed when `\x` is not followed by exactly two hex digits *and* the following text isn't a valid terminator... ugh.

Simplify: `\x` must be followed by exactly two hex digits; if not, diagnose E0006 "malformed hexadecimal escape". Deterministic: look at the next two bytes; if both are hex digits, consume; else diagnose and consume just the `\x`? or the `\` only? Define: diagnose E0006 and treat the escape as the two characters `\x` (value 0x5C? or skip?). For recovery, consume `\x` and continue. Document.

Hmm, but `\x4'` — next two bytes are `4` and `'`; `'` isn't hex → E0006, then we continue scanning after `\x`, see `'` → closes the char constant → then the char constant value... The lexer would produce a character token with value 0x5C? Let's define: on E0006 the escape contributes the byte `0x5C` (backslash)? Or contributes nothing? Simplest: the escape sequence is dropped (contributes no bytes) and lexing continues. Hmm, but for `\x4` we could reasonably interpret `\x4` as... no. Drop it. Document: "a malformed escape contributes no bytes to the literal's value".

Hmm, this is getting deep. Alternative simpler rule that avoids E0006 entirely: allow `\x` followed by one or two hex digits (greedy up to 2), value = the digits. Then `\x4` is valid (value 4), `\x41` valid, `\x414` → `\x41` then `4` → then in a char constant, after `'a'`... whatever. This removes a diagnostic and matches C's "at least one hex digit" loosely. But C is greedy unbounded; we bound at 2. Document as a deliberate restriction: "`\x` is followed by one or two hex digits (at most 2); longer sequences are not supported". Then `\x414` yields character `A` followed by digit `4` → in a char constant that's "character constant too large"? That'd be another diagnostic (E: character constant has more than one character). Hmm, do we diagnose multi-char constants? In C they're implementation-defined/int. For C-- v1: diagnose "character constant contains more than one character"? That's arguably semantic (value must fit char). Let me add E0007 "character constant contains more than one character"? Or leave to M4.

I think I'm gold-plating. Let me cut: **M1 lexer supports character and string literals with the escape set from language.md, where `\x` takes exactly one or two hex digits.** Diagnostics at M1:

- E0001 cannot open input file
- E0002 unexpected character (byte with no lexical meaning)
- E0003 empty character constant
- E0004 unterminated character constant
- E0005 unterminated string literal
- E0006 unrecognized escape sequence
- E0007 integer literal does not fit in 64 bits
- E0008 unterminated block comment

Warnings: none at M1 (W0001 reserved for M4 use-before-declaration; note in catalogue).

Hmm, "empty character constant" `''` — is that E0003? Yes.

Also: what about a newline inside a character constant → E0004 unterminated (with note pointing at the newline?). Notes: keep simple, maybe no notes at M1. The engine supports notes; tests can add later.

Wait — should `\x` with one hex digit be allowed? If language.md says `\xHH` (two digits), then one digit is malformed. Let me update language.md to say `\x` takes one or two hex digits. I'm updating language.md anyway (tokens section). Fine — record as decision D2x: "hexadecimal escapes take one or two hex digits (C-- restriction); this is a documented divergence from C's unbounded greedy rule."

Hmm, actually C requires at least one hex digit and takes as many as possible. Our restriction to ≤2 is a real divergence but harmless and simple. OK.

Now, `--dump-tokens` and exit codes: if any errors → exit 1 (D16). Warnings don't affect exit code (no warnings at M1). Should there be a `-Werror`-ish flag for user code? Defer (O8-ish). Note: our own build uses -Werror; user code warnings → later.

Also: what about multiple input files at M1? `cc-- --dump-tokens a.c-- b.c--` → dump tokens for each? Or reject multiple? Keep: process each input file in order, dumping tokens; exit 1 if any errors. Hmm, but "compilation" of multiple TUs is M2+ (linking). For M1, `--dump-tokens` with N files → dump each. Simplest: loop. But then the "no input files" path stays. Fine.

Also `--dump-tokens` needs the file to exist; if not → E0001 + exit 1.

Let me also keep `--help` listing `--dump-tokens`, and the `cli/help` test updated to contain `--dump-tokens`.

Now: should the lexer handle `#` directives? No — M2. If a `#` appears, E0002 unexpected character. Good, and testable.

### Token kinds enumeration

```cpp
enum class TokenKind {
  kEndOfFile,
  kIdentifier,
  kKeyword,
  kNumber,
  kCharacterConstant,
  kStringLiteral,
  // punctuators / operators
  kPlus, kMinus, kStar, kSlash, kPercent,
  kAmp, kAmpAmp, kBar, kBarBar, kBang, kTilde, kCaret,
  kShl, kShr,
  kLess, kGreater, kLessEq, kGreaterEq, kEqEq, kNotEq,
  kAssign,
  kLParen, kRParen, kLBrack, kRBrack, kLBrace, kRBrace, kSemi, kComma,
};
```

Keyword set: `char short int long void const if else while do for break continue return true false`. Also `unsigned`? deferred — treat as identifier (M4 can diagnose later, or we could reserve). Keep as identifier; note in language.md that `unsigned` is not a keyword in v1.

Hmm — `true`/`false` are keywords per D2. Yes, include.

Should keywords be distinguished from identifiers in the token stream? Yes: `kKeyword` with the spelling identifying which. Or separate kinds per keyword? Separate kinds are easier for the parser but bloat the enum. Common approach: one `kKeyword` kind + a keyword id. For `--dump-tokens` we print `keyword char`. Let me do: `TokenKind::kKeyword` and store the keyword spelling; the dump prints kind name + spelling. For the parser (M3) we can map spelling→keyword enum via a table. Simpler: keep `kKeyword` and a helper `KeywordOf(std::string_view)`. Hmm, but then every token's spelling is a string_view — fine.

Actually, cleaner for later: give keywords their own kinds? That's ~15 more enum entries and makes `--dump-tokens` print nice names. But then the dump for `char` prints `keyword-char`? Meh. I'll go with `kKeyword` + spelling, and a `keyword_id()` helper in token.hh for M3. Hmm, do I need the helper at M1? No. Skip it; M3 adds it. Keep M1 lean: `kKeyword` + spelling.

Wait, but there's a subtlety: `--dump-tokens` printing `keyword char` vs `identifier char`. If a user names a variable `char`... not allowed (keyword). Fine.

Now the lexer core. Let me write it carefully with the warning flags in mind (-Wconversion, -Wsign-conversion, -Wswitch-enum, -Wcast-qual, -Wundef, -Wdouble-promotion, -Wformat=2).

-Wswitch-enum: any `switch` on TokenKind must handle all enumerators or have a default... Actually -Wswitch-enum warns if a switch over an enum doesn't handle every enumerator (even with a default? I believe -Wswitch-enum warns when there's no case for some enumerator, regardless of default). To be safe, in `kind_name()` I'll use a table array indexed by kind rather than a switch. Table: `constexpr const char* kTokenKindNames[]` indexed by static_cast<int>(kind). That avoids switch entirely. Good.

-Wconversion: careful with char→int, size_t arithmetic, etc. Use explicit casts where needed.

Let me write the lexer:

```cpp
// src/lex/lexer.hh
#ifndef CC_LEX_LEXER_HH
#define CC_LEX_LEXER_HH

#include <cstddef>
#include <string>
#include <vector>

#include "lex/token.hh"
#include "support/diagnostic.hh"
#include "support/source_manager.hh"

namespace cc {

// Lexes one translation unit's worth of tokens from a single source file.
class Lexer {
 public:
  Lexer(const SourceManager& sources, DiagnosticEngine& diagnostics);
  // Reads the whole file into the source manager and lexes it.
  // Returns the tokens; diagnostics are reported through the engine.
  std::vector<Token> LexFile(const std::string& path);

 private:
  ...
};

}
#endif
```

Hmm, ownership: SourceManager holds buffers; the lexer needs the buffer + line table. Let me define SourceManager with:

```cpp
using FileId = int;
constexpr FileId kNoFile = -1;

struct SourceLocation {
  FileId file = kNoFile;
  int line = 0;      // 1-based
  int column = 0;    // 1-based, bytes
  std::size_t offset = 0;  // byte offset in the file
};

class SourceManager {
 public:
  SourceManager(DiagnosticEngine& diagnostics);  // hmm, coupling
  FileId ReadFile(const std::string& path);   // kNoFile + diagnostic on failure
  std::string_view Text(FileId) const;
  SourceLocation Locate(FileId, std::size_t offset) const;
 private:
  struct FileData { std::string path; std::string text; std::vector<std::size_t> line_starts; };
  std::vector<FileData> files_;
  DiagnosticEngine& diagnostics_;
};
```

Coupling SourceManager to DiagnosticEngine is fine for M1 (documented). Or the lexer could check for kNoFile and report. Let me have ReadFile return kNoFile and the *caller* (main) report E0001. Cleaner separation: SourceManager is a pure data structure; DiagnosticEngine reports. But Locate needs the file to exist. I'll have main do: `FileId f = sources.ReadFile(path); if (f == kNoFile) { diagnostics.Report(...E0001...); }`. Good — SourceManager stays simple.

Reading a file: use std::ifstream in binary mode, read all bytes. Handle read errors. Keep it simple with ifstream + seekg/tellg or read in chunks. Use `std::ifstream in(path, std::ios::binary); if (!in) return kNoFile;` then `std::ostringstream`/read. Simple:

```cpp
std::ifstream in(path.c_str(), std::ios::binary);
if (!in) return kNoFile;
std::string text;
in.read(...)?
```
Use `std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>())`. With -Wconversion, char→char fine. OK. But istreambuf_iterator is a bit archaic; fine and simple. Also detect `in.bad()`.

Line table: scan text for '\n', record offsets of each line start (offset after each \n) plus 0. Then Locate: binary search line_starts for the greatest ≤ offset → line = index+1, column = offset - line_start + 1.

Careful with \r\n: keep bytes as-is; column counts bytes including \r. Document.

Now the lexer implementation. Let me write it as a class with a cursor over the text.

```cpp
class Lexer {
 public:
  Lexer(std::string_view text, SourceLocation base, DiagnosticEngine& diag);
```

Hmm, SourceLocation base: for M1, line 1 col 1 offset 0 relative to the file. Locate() gives absolute locations. Let me have the lexer hold `FileId file_` and use `sources_.Locate(file_, offset)` to build locations. That requires the lexer to hold a const SourceManager&. Fine.

Design:

```cpp
class Lexer {
 public:
  Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);
  std::vector<Token> LexAll();
 private:
  void LexToken();  // appends to tokens_
  ...
};
```

Let me write concrete code. I need to be careful about -Wconversion etc. Let me draft:

token.hh:

```cpp
#ifndef CC_LEX_TOKEN_HH
#define CC_LEX_TOKEN_HH

#include <cstdint>
#include <string_view>

#include "support/source_manager.hh"

namespace cc {

// Token kinds produced by the lexer. The order is part of the --dump-tokens
// output and of the diagnostics catalogue; append, never reorder.
enum class TokenKind : int {
  kEndOfFile = 0,
  kIdentifier,
  kKeyword,
  kNumber,
  kCharacterConstant,
  kStringLiteral,
  // operators and punctuation
  kPlus, kMinus, kStar, kSlash, kPercent,
  kAmp, kAmpAmp, kBar, kBarBar, kBang, kTilde, kCaret,
  kLess, kLessEqual, kGreater, kGreaterEqual, kEqualEqual, kNotEqual,
  kLeftShift, kRightShift,
  kAssign,
  kLeftParen, kRightParen, kLeftBracket, kRightBracket,
  kLeftBrace, kRightBrace, kSemicolon, kComma,
};

// Name used by --dump-tokens for each kind. Indexed by TokenKind.
extern const char* const kTokenKindNames[];
constexpr int kTokenKindCount = static_cast<int>(TokenKind::kPunctuatorCount?) ...
```

Hmm, counting: I can compute `sizeof(kTokenKindNames)/sizeof(...)` in the .cc and expose a function `const char* TokenKindName(TokenKind)`. Let me expose:

```cpp
// Returns the --dump-tokens name for a kind. Never returns null.
const char* TokenKindName(TokenKind kind);
```
implemented with a table + bounds check. With -Wswitch-enum not applying (table). Also a helper `bool IsKeyword(std::string_view)`? The lexer needs the keyword table. Put the keyword table in token.hh/cc:

```cpp
// True if `word` is a C-- keyword.
bool IsKeyword(std::string_view word);
```

And the keyword list lives in token.cc (or a `keywords` table). Keep in token.cc.

Token struct:

```cpp
struct Token {
  TokenKind kind = TokenKind::kEndOfFile;
  SourceLocation begin;
  SourceLocation end;    // one past the last consumed byte
  std::string_view spelling;  // raw source text; empty for kEndOfFile
  std::uint64_t number = 0;   // valid when kind == kNumber
};
```

Note: `spelling` is a string_view into the source manager's buffer — document the lifetime (tokens outlive? the SourceManager must outlive the tokens). Fine, document.

Now the lexer. Let me write the scanning logic:

```cpp
std::vector<Token> Lexer::LexAll() {
  std::vector<Token> tokens;
  for (;;) {
    SkipSpaceAndComments();  // reports unterminated block comment
    if (AtEnd()) { EmitEof(); break; }
    size_t start = pos_;
    TokenKind kind;
    switch (Current()) { ... }
  }
}
```

Better structure: a `ScanToken()` that dispatches on the current byte:

- isspace-like: space, \t, \n, \r, \v, \f → skip (in SkipTrivia).
- identifier start: `[A-Za-z_]` and bytes ≥ 0x80? language.md: bytes ≥0x80 opaque inside literals/comments. Outside, are they identifiers? C says extended identifier chars are allowed but we shouldn't. Diagnose E0002 unexpected character for bytes ≥0x80 outside literals. Hmm, but "opaque inside comments" — comments can contain them, fine. Inside string/char literals, they're just bytes. OK.
- digit → number.
- `'` → character constant.
- `"` → string literal.
- punctuators: two-char operators first (`<<`, `>>`, `&&`, `||`, `<=`, `>=`, `==`, `!=`), then single.
- `#` → E0002 (preprocessor arrives at M2). Actually should the lexer diagnose `#` specially with a nicer message ("preprocessor directives are not supported yet")? That'd be a temporary diagnostic that disappears at M2. Better to give the generic E0002 "unexpected character" and let M2 handle it. Hmm, but a friendlier message helps users. Keep generic; note in docs that M2 will add directive handling.

Let me write the dispatch with a helper for two-character operators.

Now, careful details:

1. Numbers: decimal digits only. Leading zeros? `010` — in C that's octal. We're decimal-only per language.md ("no bases other than decimal in v1"). So `010` is decimal 10 — a documented divergence! Record as a decision (D2x): "integer literals are decimal only; leading zeros do not introduce octal (divergence from C)". That's important and surprising; must be documented and tested. Good catch — this is exactly the kind of thing to surface.

Also `0x` → `0` followed by identifier `x...`? With decimal-only, `0x1F` lexes as number `0` then identifier `x1F`. Hmm, that's confusing. Should we diagnose `0x`? A nicer approach: diagnose "hexadecimal integer literals are not supported in v1" — but that's a language decision (O-list). language.md says decimal only. Should I add a diagnostic for `0x`? It'd be helpful: E00xx "hexadecimal integer literal not supported". But then `0x1F` → error + tokens. Hmm. Given the brief explicitly says only decimal in v1, and users will write hex... Let me add a diagnostic: when a number starts with `0` followed by `x`/`X`, diagnose E0009 "hexadecimal integer literal is not supported in v1". That's friendly and testable. I'll add it. Hmm, is it worth an ID? Yes, it prevents a silent misparse. Add E0009.

Wait, but then what tokens follow? After diagnosing, we could skip the hex digits and produce no number token (error recovery: consume `0x` and the hex digits, emit nothing? or emit the number 0?). Simplest recovery: consume the `0x` prefix and all following hex digits, emit no token (the error is reported). Or emit the number token with value 0 and let the error stand. I'll consume the whole `0x...` run and emit no token — clean recovery, documented.

Hmm, careful: `0x` followed by nothing (e.g. `0x;`) → consume `0x`, no token. Fine.

2. Character constants: `'\n'`. Rules: after `'`, process escapes; expect exactly one character? Multi-char constants → we said defer value checking. But lexically, what do we do with `'ab'`? Produce a character constant token whose spelling is `'ab'`. The value isn't computed at M1 (we store `number` only for kNumber). So `'ab'` lexes fine; M4 diagnoses if it doesn't fit. Hmm, but should the lexer compute the value for character constants? For M1, store spelling only; value computation at M4. But then escape *decoding* is unobservable at M1 (as decided). And E0006 (unrecognized escape) is diagnosed at lex time — that's the testable part. Good.

Unterminated character constant: scan to the closing `'` on the same line; if we hit `\n` or EOF → E0004. Note: C allows multi-line? No, char constants can't span lines (except via escapes). Define: a character constant must close on the same line; a newline inside is E0004 unterminated. Good, testable.

Empty `''` → E0003.

3. String literals: `"..."` with escapes; unterminated at newline or EOF → E0005. Do we support escape sequences in strings the same way? Yes.

4. Comments: `//` to end of line; `/* ... */` nested? C doesn't nest. Define non-nesting; an inner `/*` is just text. Unterminated → E0007.

5. EOF token: always emit exactly one `kEndOfFile` token. Good for the parser.

Now the dump format. Let me finalize:

```
tokens: 5
1:1 keyword char
1:6 identifier abc
...
```

With columns byte-based. For EOF at end of file: `2:1 end-of-file`? spelling empty. Let me print kind names as in the enum but lowercased with dashes? e.g. `end-of-file`, `identifier`, `keyword`, `number`, `character-constant`, `string-literal`, `plus`, `minus`, ... That's nice and stable. Let me define kTokenKindNames with those names.

Hmm, for keywords should we print `keyword` and the spelling? Yes: `1:1 keyword char`.

Format line: `<line>:<column> <kind-name> <spelling>` — but spelling for EOF is empty → trailing space? Better: omit the field entirely when empty. So EOF line is `2:1 end-of-file` with no trailing space. Document.

Should we print end locations? For multi-line tokens (block comments) the end location is informative. Let me print `begin` only and keep it simple; spans matter for M3 (parser). Hmm, testing spans would be nice but the dump can stay simple. Actually, let me include the end location for tokens that span more than one line? Conditional fields are bad. Keep begin only. Fine.

Now, what about the summary line `tokens: N`? Useful. Keep.

Should the dump go to stdout? Yes. Diagnostics to stderr. Exit code: 0 if no errors, 1 if any error (D16). Warnings: 0.

Now main.cc changes:

```cpp
} else if (arg == "--dump-tokens") { want_dump_tokens = true; }
```

And handling: if want_dump_tokens and inputs empty → usage error (exit 2). If want_dump_tokens: for each input, read file; if missing → E0001 diagnostic, error count++; else lex and dump. Return 1 if errors.

Also: should `--dump-tokens` imply anything else? No.

Also update usage text to include `--dump-tokens`, and the `cli/help` test to assert it.

Also `--stages` output: should it now mark `lex` as done? The stages table says "planned in M1". After M1, lex is implemented. Let me update the stage table to show implemented status! That's the "progress dashboard" idea. Add a `bool implemented` field... but constexpr arrays with a bool — fine. Let me change StageInfo to `{name, milestone, status}` where status is "implemented"/"planned". Hmm, simpler: add a field `const char* state` = "done"/"planned". Let me restructure:

```cpp
struct StageInfo { const char* name; const char* state; const char* milestone; };
```
and print `  %-11s %-9s %s`. Then `lex` → done (M1), others planned. This makes `--stages` a real dashboard and tests it. Update `cli/stages` test to check for `done` and `lex`.

Careful: `--stages` printing "done" for lex — and the test expects contains "lex" and "done". Fine.

Hmm, is adding a `state` column scope creep? It's small and directly serves the milestone workflow. Do it.

Now diagnostics engine. Let me write:

diagnostic.hh:

```cpp
#ifndef CC_SUPPORT_DIAGNOSTIC_HH
#define CC_SUPPORT_DIAGNOSTIC_HH

#include <string>
#include <string_view>
#include <vector>

#include "support/source_manager.hh"

namespace cc {

enum class Severity : int { kNote = 0, kWarning, kError };

struct Diagnostic {
  std::string id;              // "E0001", stable; see docs/diagnostics.md
  Severity severity = Severity::kError;
  SourceLocation location;     // kNoFile => location omitted
  std::string message;
  std::vector<Diagnostic> notes;
};

class DiagnosticEngine {
 public:
  DiagnosticEngine();
  // Reports a diagnostic. Errors increment the error count.
  void Report(const Diagnostic& diagnostic);
  int error_count() const { return error_count_; }
  int warning_count() const { return warning_count_; }
  bool any_errors() const { return error_count_ > 0; }
 private:
  void Emit(const Diagnostic& diagnostic, int indent);
  int error_count_ = 0;
  int warning_count_ = 0;
};

// Convenience for building diagnostics?
}
#endif
```

Hmm, SourceManager needed to render file paths. The engine needs a way to map FileId → path. Options: engine holds a pointer to SourceManager (set later), or the engine takes a path-resolver callback, or diagnostics carry the path string. Simplest: DiagnosticEngine has `void set_source_manager(const SourceManager*)` or the engine is constructed with a reference to SourceManager. But SourceManager needs the engine to report file-open failures... circular.

Resolve: SourceManager does NOT report; it returns kNoFile and main reports E0001 with the path. Then the engine needs SourceManager for rendering locations. Let me make the engine hold `const SourceManager* sources_ = nullptr;` set via `set_sources()`. And SourceManager::Locate works without an engine. Clean, no cycle.

But then who owns what? main creates DiagnosticEngine and SourceManager, then `engine.set_sources(&sources)`. Fine.

Rendering format: `path:line:column: severity ID: message`. For a location with kNoFile: `cc--: severity ID: message`? Use `<program>: ` prefix? Let me use `-` or the program name. Define: when location.file == kNoFile, omit the location prefix entirely. Simpler and testable.

Notes: print with `note: ` and no ID? Notes should have IDs too if they're catalogue entries; for M1, notes are plain text without IDs. Define: notes have no ID (empty id → omitted). Format: `path:line:col: note: text`. Hmm, but D15 says every diagnostic has a stable ID. Notes are follow-ups, not catalogue entries. Document: "notes carry no ID; only the primary diagnostic does."

Severity words: `error`, `warning`, `note`.

Also: should the engine deduplicate? No.

Also: cap? Deferred.

Now, do I need a `-Werror`-ish flag for user code? Defer. Note in docs.

Now let me also think: does the diagnostic engine need to write to a specific stream? Use stderr (std::fputs/std::fprintf). For testability, tests capture stderr. Fine. Use `std::fputs`/`fprintf` with `\n`.

Let me write Emit:

```cpp
void DiagnosticEngine::Emit(const Diagnostic& d, int indent) {
  std::string line;
  // location prefix
  if (d.location.file != kNoFile && sources_ != nullptr) {
    const SourceLocation loc = sources_->Locate(d.location.file, d.location.offset);
    ...
  }
}
```

Hmm, storing offset in SourceLocation and re-locating is redundant. Let me have SourceLocation carry line/column directly (resolved at construction) — i.e., the lexer computes locations via Locate() and stores line/column/offset. Then the engine just needs the path for the file id. So DiagnosticEngine needs `SourceManager::Path(FileId)`. Let me add `std::string_view Path(FileId) const` to SourceManager and have the engine hold a pointer to it. Then SourceLocation { FileId file; int line; int column; size_t offset; } is fully resolved. Good.

So:
- SourceManager: owns text buffers + line tables + paths. Methods: `FileId AddFile(path)` (reads, returns kNoFile on failure), `std::string_view Text(FileId)`, `std::string_view Path(FileId)`, `SourceLocation Locate(FileId, offset)`.
- Lexer: takes `const SourceManager&`, FileId, DiagnosticEngine&.
- DiagnosticEngine: holds `const SourceManager*` (optional) for path rendering.

Coupling order: engine ← sources pointer; lexer ← both. main wires. OK.

Wait, SourceManager::AddFile on failure — who reports? main. So AddFile just returns kNoFile. Good, no cycle.

Let me now write all the code carefully.

#### source_manager.hh

```cpp
#ifndef CC_SUPPORT_SOURCE_MANAGER_HH
#define CC_SUPPORT_SOURCE_MANAGER_HH

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace cc {

// Identifies a source file. kNoFile means "no known location".
using FileId = int;
constexpr FileId kNoFile = -1;

// A resolved location in a source file. Line and column are 1-based; column
// counts bytes, not UTF-8 code points (see docs/decisions.md).
struct SourceLocation {
  FileId file = kNoFile;
  int line = 1;
  int column = 1;
  std::size_t offset = 0;
};

// Owns the text of every source file seen so far, and maps byte offsets to
// locations. M1 only reads whole files; #include support arrives at M2.
class SourceManager {
 public:
  // Reads `path` in full. Returns kNoFile if the file cannot be read; the
  // caller reports the diagnostic.
  FileId AddFile(const std::string& path);

  // Full text of a file. Empty for kNoFile.
  std::string_view Text(FileId file) const;

  // Path as given to AddFile. Empty for kNoFile.
  std::string_view Path(FileId file) const;

  // Resolves a byte offset to a 1-based line and byte column.
  SourceLocation Locate(FileId file, std::size_t offset) const;

 private:
  struct FileData {
    std::string path;
    std::string text;
    std::vector<std::size_t> line_starts;  // offset of each line's first byte
  };
  std::vector<FileData> files_;
};

}  // namespace cc

#endif
```

Hmm, `constexpr FileId kNoFile = -1;` at namespace scope in a header → internal linkage per TU (constexpr implies const → internal linkage in C++). That's fine (no ODR issue since it's not extern). OK.

source_manager.cc:

```cpp
#include "support/source_manager.hh"

#include <fstream>
#include <sstream>?
```

Read file:

```cpp
FileId SourceManager::AddFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return kNoFile;
  std::string text;
  // read whole file
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  ...
}
```

Simpler: use std::ostringstream? Or read with a buffer loop:

```cpp
  char buffer[4096];
  while (in.read(buffer, sizeof(buffer)) || in.gcount() > 0) {
    text.append(buffer, static_cast<std::size_t>(in.gcount()));
  }
```
Careful with -Wconversion: gcount() is streamsize (long). static_cast to size_t fine. Loop condition: `in.read(...)` returns stream&, convertible to bool (true if good). After EOF, read sets failbit and gcount may be >0 for the last partial read. Standard idiom:

```cpp
  for (;;) {
    in.read(buffer, sizeof buffer);
    const std::streamsize got = in.gcount();
    if (got > 0) text.append(buffer, static_cast<std::size_t>(got));
    if (got < static_cast<std::streamsize>(sizeof buffer)) break;
  }
```
Hmm, if the file size is an exact multiple of 4096, the last read returns 0 and we break — correct. If read fails (bad), gcount is -1? gcount after a failed read... For a directory or unreadable file, ifstream open fails → we returned kNoFile. OK.

Actually simplest and safe: use `std::ifstream` + `std::string` via iterators:

```cpp
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  if (in.bad()) return kNoFile;
```
But istreambuf_iterator with binary mode preserves bytes. Also need to detect empty vs missing: open failure → kNoFile. Good. But `std::istreambuf_iterator` requires `<iterator>` and `<string>`. Fine. Hmm, -Wconversion: char→char, no conversion issues.

I'll use the buffer loop — more explicit and avoids iterator quirks. Let me write it carefully:

```cpp
FileId SourceManager::AddFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    return kNoFile;
  }
  FileData data;
  data.path = path;
  char buffer[4096];
  for (;;) {
    in.read(buffer, static_cast<std::streamsize>(sizeof buffer));
    const std::streamsize got = in.gcount();
    if (got > 0) {
      data.text.append(buffer, static_cast<std::size_t>(got));
    }
    if (got != static_cast<std::streamsize>(sizeof buffer)) {
      break;
    }
  }
  if (in.bad()) {
    return kNoFile;
  }
  data.line_starts.push_back(0);
  for (std::size_t i = 0; i < data.text.size(); ++i) {
    if (data.text[i] == '\n') {
      data.line_starts.push_back(i + 1);
    }
  }
  files_.push_back(std::move(data));
  return static_cast<FileId>(files_.size() - 1);
}
```

Need `<utility>` for std::move. And `<fstream>`, `<cstddef>`.

Note: an empty file → text empty, line_starts = {0}, Locate(0) → line 1 col 1. Good, and we still emit an EOF token. Test: empty file → `tokens: 1` + eof.

Text():
```cpp
std::string_view SourceManager::Text(FileId file) const {
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) return {};
  return std::string_view(files_[static_cast<std::size_t>(file)].text);
}
```
-Wsign-conversion / -Wconversion: comparing int with size_t → cast. Use a helper `IsValid(FileId)`.

Path() similar.

Locate():
```cpp
SourceLocation SourceManager::Locate(FileId file, std::size_t offset) const {
  SourceLocation loc;
  loc.file = file;
  if (!IsValid(file)) return loc;   // defaults: line 1, column 1
  const FileData& data = files_[static_cast<std::size_t>(file)];
  if (offset > data.text.size()) offset = data.text.size();
  // binary search: greatest line_start <= offset
  auto it = std::upper_bound(data.line_starts.begin(), data.line_starts.end(), offset);
  const std::size_t index = static_cast<std::size_t>(std::distance(data.line_starts.begin(), it) - 1);
  loc.line = static_cast<int>(index) + 1;
  loc.column = static_cast<int>(offset - data.line_starts[index]) + 1;
  loc.offset = offset;
  return loc;
}
```
Need `<algorithm>` for upper_bound. std::distance returns difference_type (ptrdiff_t) → cast. Careful: upper_bound returns end iterator if offset >= all; distance-1 ≥ 0 since line_starts[0]=0 ≤ offset. Good.

#### diagnostic.hh / .cc

```cpp
#ifndef CC_SUPPORT_DIAGNOSTIC_HH
#define CC_SUPPORT_DIAGNOSTIC_HH

#include <string>
#include <vector>

#include "support/source_manager.hh"

namespace cc {

enum class Severity : int { kNote = 0, kWarning, kError };

// A diagnostic with a stable catalogue ID (docs/diagnostics.md).
struct Diagnostic {
  std::string id;
  Severity severity = Severity::kError;
  SourceLocation location;
  std::string message;
  std::vector<Diagnostic> notes;
};

class DiagnosticEngine {
 public:
  DiagnosticEngine() = default;
  // Optional: used to render file paths for locations.
  void set_source_manager(const SourceManager* sources) { sources_ = sources; }
  void report(const Diagnostic& diagnostic);
  int error_count() const { return error_count_; }
  int warning_count() const { return warning_count_; }
  bool any_errors() const { return error_count_ > 0; }
 private:
  void emit(const Diagnostic& diagnostic) const;
  const SourceManager* sources_ = nullptr;
  int error_count_ = 0;
  int warning_count_ = 0;
};

}
#endif
```

Hmm, `report` const? It mutates counters → non-const. Fine.

diagnostic.cc:

```cpp
#include "support/diagnostic.hh"

#include <cstdio>

namespace cc {
namespace {
const char* SeverityName(Severity severity) {
  switch (severity) {
    case Severity::kNote: return "note";
    case Severity::kWarning: return "warning";
    case Severity::kError: return "error";
  }
  return "error";
}
}

void DiagnosticEngine::report(const Diagnostic& diagnostic) {
  if (diagnostic.severity == Severity::kError) ++error_count_;
  else if (diagnostic.severity == Severity::kWarning) ++warning_count_;
  emit(diagnostic);
  for (const Diagnostic& note : diagnostic.notes) emit(note);
}

void DiagnosticEngine::emit(const Diagnostic& diagnostic) const {
  std::string prefix;
  if (diagnostic.location.file != kNoFile && sources_ != nullptr) {
    const std::string_view path = sources_->Path(diagnostic.location.file);
    ...
  }
  std::fprintf(stderr, "%s%s%s%s: %s\n", ...);
}
```

-Wformat=2 with fprintf and non-literal format? The format is a literal here. Fine. But building the prefix into a std::string then printing with `%s` args is fine.

Let me write emit:

```cpp
void DiagnosticEngine::emit(const Diagnostic& diagnostic) const {
  std::string out;
  if (diagnostic.location.file != kNoFile) {
    if (sources_ != nullptr) {
      out += sources_->Path(diagnostic.location.file);
    } else {
      out += "-";
    }
    out += ':';
    out += std::to_string(diagnostic.location.line);
    out += ':';
    out += std::to_string(diagnostic.location.column);
  }
  out += ": ";
  out += SeverityName(diagnostic.severity);
  if (!diagnostic.id.empty()) {
    out += ' ';
    out += diagnostic.id;
    out += ": ";
  }
  out += diagnostic.message;
  out += '\n';
  std::fputs(out.c_str(), stderr);
}
```

Hmm, if location.file != kNoFile but sources_ == nullptr we print "-". Fine.

Wait: `-Wformat=2` might complain about `std::fputs(out.c_str(), stderr)` — no format args, fine. But if out contains `%`... fputs doesn't interpret. Good.

Need `<string>` for std::to_string, and `<cstdio>`.

#### token.hh / token.cc

token.hh as above plus:

```cpp
// Name used by --dump-tokens, indexed by TokenKind. Never null for a valid kind.
const char* TokenKindName(TokenKind kind);
// True if `word` is one of the C-- keywords.
bool IsKeyword(std::string_view word);
```

token.cc:

```cpp
#include "lex/token.hh"

#include <string_view>

namespace cc {

namespace {
constexpr const char* kKeywordNames[] = { ... };  // must match the lexer's table
}

const char* const kTokenKindNames[] = { ... };
```

Hmm, if kTokenKindNames is `extern const char* const []` declared in the header, define in token.cc. But the array size must match the enum. Add a static_assert? `static_assert(std::size(kTokenKindNames) == static_cast<std::size_t>(TokenKind::kTokenKindCount))`. Need a sentinel enumerator for the count. Let me add `kTokenKindCount` as the last enumerator? That's unusual but practical:

```cpp
enum class TokenKind : int {
  ...,
  kTokenKindCount  // sentinel; not a real kind
};
```
With -Wswitch-enum, any switch over TokenKind must handle kTokenKindCount too — but we use a table, not a switch. However, if later code switches on TokenKind, the sentinel forces a case. Hmm, that's actually a feature (compile-time exhaustiveness) but annoying. Alternative: `constexpr std::size_t kTokenKindCount = ...` computed in the .cc. Let me just static_assert in token.cc using sizeof of the array vs a manually maintained count? Fragile.

Simplest: don't static_assert; instead make TokenKindName bounds-check at runtime and return "unknown" for out-of-range. Document that the table must stay in sync with the enum (and add a test that dumps a token of every kind? overkill).

Hmm, but a mismatch silently produces wrong names. Let me add the sentinel enumerator — it's a common, pragmatic trick and gives compile-time checking. I'll name it `kTokenKindSentinel` and static_assert in token.cc. With -Wswitch-enum in future code, a switch would need to handle the sentinel — acceptable and arguably good.

Hmm, but wait: does -Wswitch-enum warn for switches over an enum class with a case for every enumerator? Yes it requires all enumerators handled. Having a sentinel means future switches need `case kTokenKindSentinel: break;` or a default. GCC's -Wswitch-enum: "warns for enumerators not handled, even with a default case". So a default case does NOT silence it. That would force awkward code later.

Alternative: keep the enum clean and put the count in the table via a trailing sentinel *string* and a separate constexpr count computed as `sizeof(array)/sizeof(array[0]) - 1`? Still needs sync.

Pragmatic resolution: define the enum, then in token.cc:
```cpp
static_assert(static_cast<int>(TokenKind::kLastTokenKind) + 1 == ...);
```
No. Let me just do the runtime bounds check + a comment, and skip the compile-time assert. The `--dump-tokens` tests will catch mismatches for the kinds they exercise. Good enough; note it.

Hmm, actually there IS a clean way: make the name table an array indexed by kind, and add a `static_assert` comparing `std::extent` to a count derived from the enum via a helper that maps each enumerator... circular.

OK: runtime bounds check + tests. Moving on. (I'll mention it in the response as a known papercut.)

Actually — simpler idea that gives compile-time safety without a sentinel: define the table as a `constexpr std::array`? Same sync problem.

Fine, runtime check.

Let me write token.cc:

```cpp
#include "lex/token.hh"

namespace cc {

namespace {

// Keyword table: must match the lexer's keyword recognition.
constexpr const char* const kKeywords[] = {
    "char", "short", "int", "long", "void",
    "const", "if", "else", "while", "do", "for",
    "break", "continue", "return", "true", "false",
};

const char* const kKindNames[] = {
    "end-of-file", "identifier", "keyword", "number",
    "character-constant", "string-literal",
    "plus", "minus", "star", "slash", "percent",
    "amp", "amp-amp", "bar", "bar-bar", "bang", "tilde", "caret",
    "less", "less-equal", "greater", "greater-equal",
    "equal-equal", "not-equal",
    "left-shift", "right-shift",
    "assign",
    "left-paren", "right-paren", "left-bracket", "right-bracket",
    "left-brace", "right-brace", "semicolon", "comma",
};

}  // namespace

const char* TokenKindName(TokenKind kind) {
  const int index = static_cast<int>(kind);
  if (index < 0 || static_cast<std::size_t>(index) >= sizeof(kKindNames)/sizeof(kKindNames[0])) {
    return "?";
  }
  return kKindNames[index];
}

bool IsKeyword(std::string_view word) {
  for (const char* const* p = kKeywords; ...) ...
}
```

Use a loop:
```cpp
bool IsKeyword(std::string_view word) {
  for (const char* keyword : kKeywords) {
    if (word == keyword) return true;
  }
  return false;
}
```
`word == keyword` where keyword is `const char*` → std::string_view has operator== with const char*? Yes, `operator==(basic_string_view, const char*)` exists? There's `operator==(basic_string_view<C,T,tr>, basic_string_view<C,T,tr>)` and comparisons with const char* work via implicit conversion? Actually string_view has constructors from const char* (non-explicit), so `word == keyword` works. Good.

Need `<cstddef>` for size_t in token.hh? token.hh includes <string_view>, <cstdint>. Fine.

#### lexer.hh / lexer.cc

```cpp
#ifndef CC_LEX_LEXER_HH
#define CC_LEX_LEXER_HH

#include <cstddef>
#include <string_view>
#include <vector>

#include "lex/token.hh"
#include "support/diagnostic.hh"
#include "support/source_manager.hh"

namespace cc {

// Turns the bytes of one source file into tokens.
class Lexer {
 public:
  Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);

  // Lexes the whole file. Always appends exactly one end-of-file token.
  std::vector<Token> LexAll();

 private:
  ...
};

}
#endif
```

Implementation details. Let me write it.

```cpp
namespace {

constexpr bool IsIdentifierStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
         (static_cast<unsigned char>(c) >= 0x80);
}
```
Hmm — should bytes ≥0x80 be identifier starts? I decided to diagnose them (E0002 unexpected character) since language.md says they're opaque inside literals/comments only. So IsIdentifierStart should NOT include ≥0x80; instead the "unexpected character" path catches them. Good: keep ASCII-only identifier chars.

```cpp
constexpr bool IsIdentifierChar(char c) {
  return IsIdentifierStart(c) || (c >= '0' && c <= '9');
}
```

Main loop:

```cpp
std::vector<Token> Lexer::LexAll() {
  std::vector<Token> tokens;
  for (;;) {
    SkipTrivia();
    if (AtEnd()) break;
    ScanToken();  // appends one token
  }
  // end-of-file token
  tokens.push_back(MakeToken(TokenKind::kEndOfFile, pos_, pos_, std::string_view()));
  return tokens;
}
```

Wait: ScanToken must always consume at least one byte, else infinite loop. Every path in ScanToken consumes ≥1 byte (including the error path for unexpected characters — consume 1 byte and emit no token? or emit a token?). For an unexpected byte, we diagnose and consume 1 byte, emitting no token. Hmm, but then the token stream skips it. That's fine for error recovery. Alternatively emit a token of kind kUnknown. Let me keep the enum clean (no kUnknown) and just consume+diagnose. Document.

Hmm, but `--dump-tokens` for a file with an error: the unexpected byte produces no token, so the dump shows the gap. Fine.

Let me write ScanToken dispatch:

```cpp
void Lexer::ScanToken() {
  const char c = Current();
  switch (c) {
    case '"': ScanString(); return;
    case '\'': ScanCharacter(); return;
    default: break;
  }
  if (IsDigit(c)) { ScanNumber(); return; }
  if (IsIdentifierStart(c)) { ScanIdentifierOrKeyword(); return; }
  ScanOperator();  // punctuators, with error for unexpected
}
```

-Wswitch-enum doesn't apply to char. But `switch (c)` with cases '"', '\'' and default — fine.

Careful: -Wswitch-enum only affects enums.

ScanNumber:
```cpp
void Lexer::ScanNumber() {
  const std::size_t start = pos_;
  // Hexadecimal prefixes are not supported in v1 (docs/decisions.md D2x).
  if (Current() == '0' && Peek(1) == 'x' || Peek(1)=='X') { diagnose; consume 0x + hex digits; return; }
  while (IsDigit(Current())) Advance();
  ...
}
```
Careful with operator precedence in conditions — use explicit parens.

Value parsing with overflow detection:
```cpp
std::uint64_t value = 0;
bool overflow = false;
for (; !AtEnd() && IsDigit(Current()); ++pos_) {
  const std::uint64_t digit = static_cast<std::uint64_t>(Current() - '0');
  if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) { overflow = true; }
  value = value * 10 + digit;   // wraps on overflow; we only report
}
```
Hmm, if overflow we should still consume the digits (recovery) and report once. Use __builtin_add_overflow? Not portable. Use the check above; on overflow, keep consuming and set the flag (value saturates/wraps but we don't use it). Need `<limits>`.

Simpler: check `if (value > (max - digit)/10) overflow = true; else value = value*10+digit;` and continue consuming digits regardless. Then report E0007 once per literal.

Also leading zeros: `007` → value 7, no diagnostic (decimal only). Test that.

Hex detection: `0x`/`0X` → E0009? Wait, I assigned E0009 to hex. Let me finalize IDs:

- E0001 cannot open input file  (source manager / I/O) — hmm, should I/O get its own range? Let me just use sequential E0001.. as they arise and document the invariant. But mixing I/O and lexical in one range is fine for M1.

Final M1 IDs:
- E0001 cannot open input file
- E0002 unexpected character
- E0003 empty character constant
- E0004 unterminated character constant
- E0005 unterminated string literal
- E0006 unrecognized escape sequence
- E0007 integer literal does not fit in 64 bits
- E0008 unterminated block comment
- E0009 hexadecimal integer literal is not supported in v1

Warnings: none at M1. Note in the catalogue that W0001 is reserved for M4 (use before declaration, D6).

Hmm, should "hexadecimal not supported" be an error or a warning? Error — it can't be interpreted correctly. Error.

Now, what about a number followed immediately by an identifier char, e.g. `123abc`? Lexes as number 123 then identifier `abc`. C would error. Should we diagnose? That's arguably semantic/lexical. Add a diagnostic? "malformed numeric literal"? Hmm, scope. Skip for M1; note as a possible later diagnostic. Actually, it's cheap and useful... but let me not add more IDs than needed. Skip; mention in the response as a candidate for M4.

ScanIdentifierOrKeyword: consume identifier chars; if IsKeyword(spelling) → kKeyword else kIdentifier.

ScanOperator: two-char operators. Approach: look at Current() and Peek(1):

```cpp
// two-character operators
if (matches("<<") || ">>" || "&&" || "||" || "<=" || ">=" || "==" || "!=")
```
Implement with a small table:

```cpp
struct OperatorPair { char first; char second; TokenKind kind; };
```
Or simpler: a switch on Current() returning a possible second char and kind:

```cpp
void Lexer::ScanOperator() {
  const char c = Current();
  const char next = Peek(1);
  ...
}
```

Let me write a table-driven approach for clarity:

```cpp
namespace {
struct TwoCharOperator { char first; char second; TokenKind kind; };
constexpr TwoCharOperator kTwoChar[] = {
    {'<', '<', TokenKind::kLeftShift}, {'>', '>', TokenKind::kRightShift},
    {'&', '&', TokenKind::kAmpAmp}, {'|', '|', TokenKind::kBarBar},
    {'<', '=', TokenKind::kLessEqual}, {'>', '=', TokenKind::kGreaterEqual},
    {'=', '=', TokenKind::kEqualEqual}, {'!', '=', TokenKind::kNotEqual},
};
}
```

Then:
```cpp
void Lexer::ScanOperator() {
  const char c = Current();
  for (const TwoCharOperator& op : kTwoChar) {
    if (op.first == c && op.second == Peek(1)) { ConsumeOperator(op.kind); return; }
  }
  // single-character
  switch (c) {
    case '+': ...
  }
}
```
Hmm, `+` can't be a two-char op in our set (no `++`). `*`, `/`, `%`, `&`, `|`, `!`, `~`, `^`, `<`, `>`, `=`, and punctuation. Note: `!` alone vs `!=`; `&` vs `&&`; `|` vs `||`; `<`/`>` vs `<=`/`>=`/`<<`/`>>`.

Single-char mapping:
```cpp
switch (c) {
  case '+': kind = kPlus; break;
  case '-': kind = kMinus; break;
  case '*': kind = kStar; break;
  case '/': kind = kSlash; break;
  case '%': kind = kPercent; break;
  case '&': kind = kAmp; break;
  case '|': kind = kBar; break;
  case '!': kind = kBang; break;
  case '~': kind = kTilde; break;
  case '^': kind = kCaret; break;
  case '<': kind = kLess; break;
  case '>': kind = kGreater; break;
  case '=': kind = kAssign; break;
  case '(': kind = kLeftParen; break;
  case ')': kind = kRightParen; break;
  case '[': kind = kLeftBracket; break;
  case ']': kind = kRightBracket; break;
  case '{': kind = kLeftBrace; break;
  case '}': kind = kRightBrace; break;
  case ';': kind = kSemicolon; break;
  case ',': kind = kComma; break;
  default: unexpected character (E0002); consume 1 byte; return;
}
ConsumeOperator(kind);
```

That switch has no enum switch, so -Wswitch-enum is fine.

Wait: `/` — comments are handled in SkipTrivia, but a lone `/` not followed by `/` or `*` is kSlash. SkipTrivia must handle `//` and `/*`.

SkipTrivia:
```cpp
void Lexer::SkipTrivia() {
  for (;;) {
    if (AtEnd()) return;
    const char c = Current();
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f') { Advance(); continue; }
    if (c == '/' && Peek(1) == '/') { while (!AtEnd() && Current() != '\n') Advance(); continue; }
    if (c == '/' && Peek(1) == '*') { ScanBlockComment(); continue; }
    return;
  }
}
```

ScanBlockComment: consume `/*`, then scan for `*/`; if EOF or newline? Block comments can span lines in C. Define: must terminate before EOF; newlines allowed. Unterminated at EOF → E0008.

```cpp
void Lexer::ScanBlockComment() {
  const std::size_t start = pos_;
  Advance(); Advance();  // /*
  while (!AtEnd()) {
    if (Current() == '*' && Peek(1) == '/') { Advance(); Advance(); return; }
    Advance();
  }
  // E0008
  Diagnose(E0008, location_of(start), "unterminated block comment");
}
```
Careful: after the loop, pos_ == end. Report at `start`. Good.

Hmm, should an unterminated block comment also swallow the rest of the file? Yes, that's the recovery. Fine.

ScanCharacter:
```cpp
void Lexer::ScanCharacter() {
  const std::size_t start = pos_;
  Advance();  // opening quote
  // scan to closing quote on the same line
  while (!AtEnd() && Current() != '\n') {
    const char c = Current();
    if (c == '\\') { ScanEscape(); continue; }
    if (c == '\'') { Advance(); /* done */ ...; return; }
    Advance();
  }
  // E0004 unterminated
}
```
But we also need E0003 for `''` (empty). Check: after the opening quote, if the next char is `'` → empty constant → E0003, and then? Consume the closing quote and emit no token? Or emit a character-constant token with no value? Diagnose E0003 and treat as an error; emit no token. Hmm, but then the token stream has a hole. Fine.

Wait, careful: `''` — is that "empty character constant"? Yes. Diagnose E0003 and skip to the closing quote (consume both quotes), emit no token.

Also multi-line: if we hit `\n` before the closing quote → E0004. Also EOF → E0004.

Note: escapes inside character constants — ScanEscape diagnoses unknown escapes (E0006) and consumes. Value computation deferred to M4 (so ScanEscape just validates and consumes). Hmm, but then what does ScanEscape do for `\x`? It must consume 1–2 hex digits (or diagnose). For validation only, we consume and check. Since we're not storing the value, we just consume the right number of bytes. Good — that keeps M1 lexical.

But wait: if we don't compute values, is `'\x41'` distinguishable from `'\x4'`? Both consume; `\x4` (one hex digit) is valid per our rule (1–2 digits). Fine.

ScanEscape (validation + consumption):
```cpp
void Lexer::ScanEscape() {
  // current char is '\'
  const std::size_t start = pos_;
  Advance();  // consume backslash
  if (AtEnd()) { /* E0004/E0005 handled by caller? */ }
  const char c = Current();
  switch (c) {
    case '\\': case '\'': case '\"': case 'n': case 't': case 'r': case '0':
      Advance(); return;
    case 'x': case 'X': {
      Advance();
      int digits = 0;
      while (!AtEnd() && IsHexDigit(Current()) && digits < 2) { Advance(); ++digits; }
      if (digits == 0) { Diagnose(E0006 at start, "unrecognized escape sequence"); /* consumed just the backslash */ }
      return;
    }
    default:
      Diagnose(E0006 ...);
      // recovery: consume the escape char too? or just the backslash?
      Advance()?
  }
}
```
Define recovery for unknown escape `\q`: diagnose E0006 and consume only the backslash, leaving `q` to be lexed as an identifier char. That's clean recovery. For `\x` with zero hex digits: E0006 too? Or a distinct message? Let me use E0006 with message "unrecognized escape sequence" for unknown chars, and for `\x` with no hex digits... also E0006? The message could be "malformed hexadecimal escape". Two messages under one ID is allowed (the ID names the condition class). Hmm, D15 says every diagnostic has a stable ID; the catalogue lists ID → meaning. Multiple messages per ID is sloppy. Let me add E0010 "malformed hexadecimal escape sequence" for `\x` not followed by ≥1 hex digit. Or fold into E0006 with a note.

Simplify: E0006 = "unrecognized escape sequence" covers `\q`. For `\x` with no hex digits, use... hmm, `\x'` → after `\x` comes `'` which closes the char constant → then the `'` is consumed as the closing quote and the constant is empty? Messy. Let me just define: `\x` must be followed by one or two hex digits; if not, diagnose E0006 "unrecognized escape sequence" (same ID, message mentions the escape). Hmm.

Cleanest: keep one ID E0006 "unrecognized escape sequence" and let the message be the same string for both cases; the *location* differs. So `\x'` → E0006 at the backslash. That's consistent: "unrecognized escape sequence" for any escape we don't accept. But `\x` followed by zero hex digits — is `\x` "unrecognized"? Arguably yes: the escape `\x` requires hex digits. I'll use E0006 for both, with the same message text. Document in the catalogue: "E0006 unrecognized escape sequence — includes `\x` with no following hex digits."

Hmm, but then what about `\x4` (one digit) — valid per our rule. And `\x414` → `\x41` consumed, then `4` is a separate character → in a char constant `' \x41 4 '`... whatever, errors cascade. Fine.

OK, and what about the backslash at EOF (last byte)? `Advance()` past end → AtEnd() true → then Current() would read out of range. Guard: if AtEnd() after consuming the backslash, report E0006? or E0004 (unterminated)? Let me report E0004/E0005 (unterminated) from the caller since we're at EOF inside a literal. Simplest: in ScanEscape, if AtEnd() after the backslash, return without diagnosing; the caller's loop sees AtEnd() and reports unterminated. Good.

Also `Current()` at end must return something safe (e.g. '\0' or a sentinel). Define `AtEnd()` = pos_ >= text.size(); `Current()` returns '\0' if AtEnd. Then IsDigit('\0') false, IsIdentifierStart('\0') false → falls to ScanOperator default → E0002 unexpected character, and we'd consume a byte past end → infinite loop! Guard: ScanOperator's default case must not consume when AtEnd. But ScanToken is only called when !AtEnd() (LexAll checks). Inside ScanEscape we can reach AtEnd. Let me make Current() return '\0' at end and ensure loops check AtEnd. For ScanOperator default: diagnose E0002 and Advance() — but if AtEnd, we shouldn't. Since ScanToken is called only when !AtEnd, Current() is a real byte. OK. But after Advance in the default case, pos_ may equal size — fine, loop continues, AtEnd → break.

Let me make sure: LexAll loop: `SkipTrivia(); if (AtEnd()) break; ScanToken();` and ScanToken always advances ≥1. ScanOperator default advances 1. Good.

Now, one more: the `\0` escape — we accept `\0` as NUL. And `\01` (octal) → `\0` accepted then `1` is... in a char constant, `1` is just a char → `' \0 1 '` = two chars → we don't diagnose multi-char at M1 (deferred). Fine.

Now `--dump-tokens` output writing. In main.cc:

```cpp
void DumpTokens(const std::vector<Token>& tokens) {
  std::printf("tokens: %zu\n", tokens.size());
  for (const Token& t : tokens) {
    std::printf("%d:%d %s", t.begin.line, t.begin.column, TokenKindName(t.kind));
    if (!t.spelling.empty()) std::printf(" %.*s", (int)t.spelling.size(), ...);
    std::printf("\n");
  }
}
```
-Wformat=2: `%zu` with size_t fine; `%d` with int fine. For the spelling, printing a string_view: use `%.*s` with (int) cast and data(). Careful: spelling may contain NUL bytes? Only inside literals, and we print raw spelling which for a string literal includes quotes — no NULs in source. Fine.

Hmm, `%.*s` with int length: cast size_t→int could truncate for huge literals; guard or use std::fwrite. Let me use `std::fwrite(t.spelling.data(), 1, t.spelling.size(), stdout)` — no format issues. Cleaner. Or `std::printf(" %s", std::string(t.spelling).c_str())` — allocation per token. Use fwrite.

Actually simpler: build the line into a std::string and fputs. Let me do:

```cpp
std::string line;
line += std::to_string(...); ...
```
Meh. Use printf with %s for the spelling via std::string. Performance is irrelevant here. But -Wformat=2 + `%s` with a std::string → must call .c_str(). Fine.

Let me write DumpTokens with fprintf/fprintf to stdout.

Wait — should the dump go to stdout even when there are errors? Yes, dump what we have, then exit 1.

Now main.cc restructuring. Current main.cc has run(). Add:

```cpp
} else if (arg == "--dump-tokens") { want_dump_tokens = true; }
```
and usage line. And handling:

```cpp
if (want_dump_tokens) {
  if (inputs.empty()) { fprintf(stderr, "cc--: error: no input files\n"); return kExitUsage; }
  return CompileTokens(inputs);
}
```

CompileTokens:
```cpp
int CompileTokens(const std::vector<std::string>& inputs) {
  DiagnosticEngine diagnostics;
  SourceManager sources;
  diagnostics.set_source_manager(&sources);
  int status = kExitOk;
  for (const std::string& path : inputs) {
    const FileId file = sources.AddFile(path);
    if (file == kNoFile) {
      DiagnoseMissingFile(diagnostics, path);  // E0001
      status = kExitCompilationFailed;
      continue;
    }
    Lexer lexer(sources, file, diagnostics);
    const std::vector<Token> tokens = lexer.LexAll();
    DumpTokens(tokens);
  }
  return status;
}
```

Hmm, `continue` after a missing file: should we still process other inputs? Yes.

E0001 diagnostic construction: location kNoFile (no location) — or should we point at the path? Use kNoFile location → prints `error E0001: cannot open input file 'path'`? Message includes the path. Let me make the message `cannot open input file 'x'` — hmm, quoting style. Use `cc--: error E0001: cannot open input file 'tests/.../input.c--'`. But our renderer prepends `path:line:col: ` when location.file != kNoFile; with kNoFile it prints just `error E0001: message`. Wait, my emit() prints `": "` then severity then id then message — let me re-check: out starts empty; if location has a file, prefix `path:line:col`; then `out += ": "` always → so with no file we get `: error E0001: msg` with a leading colon! Fix: only add the separator when there's a location prefix. Let me restructure emit:

```cpp
std::string out;
if (has location) { out = path + ":" + line + ":" + col; }
out += ": ";  // only if location?
```
Cleaner:
```cpp
std::string prefix;
if (location.file != kNoFile) prefix = path + ":" + line + ":" + col + ":";
then out = prefix + " " + severity + ...
```
Let me define the final format:

With location: `path:line:col: error E0001: message`
Without location: `error E0001: message`

So: `out = prefix; if (!prefix.empty()) out += " "; out += severity_name; if (!id.empty()) out += " " + id + ": "; out += message;`

Hmm, with location: `path:1:1: error E0001: msg` — note the double space? No: prefix ends with ":" then " " then "error" → `path:1:1: error E0001: msg`. Wait prefix = `path:1:1:` then we add " " → `path:1:1: ` then `error` → `path:1:1: error`. Good, single space. Without location: `` + "error E0001: msg". Good.

So:
```cpp
std::string out;
if (diagnostic.location.file != kNoFile) {
  out = PathPrefix(...);  // "path:line:col:"
  out += ' ';
}
out += SeverityName(...);
if (!id.empty()) { out += ' '; out += id; out += ": "; }
out += message;
out += '\n';
fputs(out.c_str(), stderr);
```

Good.

Now: does the no-input test still pass? `cli/no-input` expects exit 2 and stderr contains "no input files". Unchanged. And `cli/unknown-option` exit 2, "unknown option". Unchanged. Add `cli/help` expect.contains `--dump-tokens`. And new `cli/stages` test with `done`.

Wait — `--stages` output changes: now includes a state column. The `cli/stages` test (which I told them to add) expects contains "pipeline stages", "preprocess", "codegen". Now it should also contain "done" and "lex". Let me update that test's expect.contains to include `lex` and `done`. Hmm, "done" appears in the state column for lex only. Also "planned" appears for others. Let me have the test assert contains: `pipeline stages`, `lex`, `done`, `preprocess`, `planned`. Hmm, careful: "preprocess" contains... no conflict. But `lex` is a substring of... nothing else? "preprocess" doesn't contain "lex". OK. But "keyword"? not in stages. Fine.

Hmm wait, one subtlety: the stages table prints `preprocess` — and the test expects contains "preprocess". Fine.

Now, do I need to update `docs/testing.md` for `@CASE@`? Yes.

Also `.gitignore` — nothing new (build/ ignored).

Now the tests. Let me design the token test cases:

1. `tests/tokens/empty/` — empty input file → `tokens: 1` + eof. Files: `input.c--` (empty), `flags` = `--dump-tokens @CASE@/input.c--`, `expect` (exact).
2. `tests/tokens/operators/` — a file with every operator → expect.
3. `tests/tokens/keywords/` — all keywords.
4. `tests/tokens/numbers/` — decimal, leading zeros, overflow (E0007), hex (E0009).
5. `tests/tokens/identifiers/` — identifiers, `_private`, keyword-vs-identifier.
6. `tests/tokens/escapes/` — valid escapes; unknown escape → E0006.
7. `tests/tokens/unterminated-character/` → E0004.
8. `tests/tokens/unterminated-string/` → E0005.
9. `tests/tokens/unterminated-comment/` → E0008.
10. `tests/tokens/unexpected-character/` → E0002.
11. `tests/tokens/hex-literal/` → E0009.
12. `tests/tokens/missing-file/` → E0001 (flags reference a nonexistent path).
13. `tests/tokens/comments/` — line and block comments.

That's a lot of cases but each is tiny. The harness runs `$cc_bin $flags` — for token tests we need `--dump-tokens <file>`. With `@CASE@` substitution, flags = `--dump-tokens @CASE@/input.c--`.

Hmm, but the harness compares stdout exactly against `expect` when present. For token dumps, exact goldens are good. Let me use `expect` for the well-formed cases and `expect.err.contains` for the error cases (plus `exit`).

Wait, but there's an issue: the harness's `expect` comparison uses the *relative* path in the diagnostic (e.g. `tests/tokens/unterminated-character/input.c--:1:1: error E0004: ...`). Since the harness cd's to root, the path is relative and stable. Good.

Also: for error cases, should stdout still contain the token dump? Yes — we dump tokens then exit 1. The harness only checks `exit` and `expect.err.contains` (no `expect` file → stdout unchecked). Fine.

Let me now write the input files. Keep them minimal and readable.

`tests/tokens/operators/input.c--`:
```
+ - * / % & && | || ! ~ ^ << >> < > <= >= == != = ( ) [ ] { } ; ,
```
Expected dump: many lines. I need to produce the exact expected output... but I can't run it. I should write `expect` files that I'm confident about, or use `expect.contains` instead to reduce brittleness? For token dumps, exact goldens are the point (they document the format). But if I get one column wrong, the test fails and the user has to fix. Risky but that's what `make accept` is for — and I documented that goldens are regenerated by `make accept` and reviewed. Hmm, but a failing first build is bad UX.

Mitigation: write the `expect` files carefully by hand-simulating the lexer. That's error-prone for a big file. Alternative: use `expect.contains` for the big cases (assert a few key lines) and exact `expect` for small, hand-verifiable ones. Hmm, but then the format isn't pinned.

Better mitigation: make the token dump format *simple and predictable* and hand-write goldens for small inputs where I can compute columns exactly. Let me do that: small inputs, exact columns.

Let me hand-compute a few:

`tests/tokens/simple/input.c--` = `char x = 42;` (no trailing newline? with trailing newline). Let me define inputs without trailing newlines to keep columns simple? Or with — the EOF location then is at the position after the last newline.

Let me choose inputs as single lines without trailing newline, e.g. content `char x` → tokens: keyword char (1:1), identifier x (1:6), eof (1:7). Dump:
```
tokens: 3
1:1 keyword char
1:6 identifier x
1:7 end-of-file
```
Note the EOF line has no trailing space (spelling empty → we omit the field). Good, easy to verify.

Hmm, but if the input has no trailing newline, is the EOF at 1:7? text = "char x" (6 bytes), offsets 0..5, EOF at offset 6 → Locate(6): line_starts={0}, offset 6 clamped to size 6? My Locate clamps offset > size to size. offset 6 == size, not >. line_starts[0]=0 ≤ 6 → index 0 → line 1, column = 6-0+1 = 7. Good.

So expected:
```
tokens: 3
1:1 keyword char
1:6 identifier x
1:7 end-of-file
```
Wait, does my dump print a trailing space for EOF? I said omit the field when spelling is empty. So the line is `1:7 end-of-file` with no trailing space. But `.editorconfig` trims trailing whitespace — and my harness writes files via cp on accept. Fine.

Hmm, careful: an empty input file (0 bytes) → text empty, line_starts={0}, EOF at offset 0 → 1:1. Dump: `tokens: 1` + `1:1 end-of-file`. Good.

Let me now write the test inputs and expected outputs. I'll keep each input tiny so I can verify by hand.

Case list (final):

- `tokens/simple`: input `char x` → 3 tokens.
- `tokens/operators`: input with all punctuators, one line, no trailing newline? Multi-char ops: `<<` at some column. Let me write: `+ - * / % & && | || ! ~ ^ << >> <= >= == != < > = ; , ( ) [ ] { }` — hmm, careful: `< >` separated by space → kLess, kGreater. `<=` → kLessEqual. Good. But note `! ~` etc. Let me compute columns... this is a big hand-computation. Risky.

Maybe I should reduce the number of exact-golden cases and rely on `expect.contains` + a few exact ones. Or: accept that some goldens might be slightly off and tell the user to run `make accept` if a column is off? No — I should aim for correctness.

Alternative approach to eliminate hand-computation risk: make the dump format not include columns for the big cases... no.

Let me just carefully hand-compute the ones I include, keeping inputs short (a handful of tokens each). I'll do:

1. `tokens/simple` — `char x` → keyword, identifier, eof.
2. `tokens/numbers` — `0 7 007 18446744073709551615 18446744073709551616` → numbers + E0007. Hmm, mixing error and dump. Let me split: `tokens/numbers-ok` and `tokens/number-overflow`.
3. `tokens/hex` — `0x1F` → E0009.
4. `tokens/keywords` — all 16 keywords on one line → 16 keyword tokens + eof. Columns computable but tedious. Let me instead put one keyword per line? Then each is 1:1 and the dump is `1:1 keyword char`, `2:1 keyword short`, ... Easy to verify! And it also tests line tracking.
5. `tokens/identifiers` — a few identifiers, one per line.
6. `tokens/comments` — line comment, block comment spanning lines.
7. `tokens/escapes-ok` — char/string literals with escapes → but we only print raw spelling, so the dump shows `'\\n'` etc. Raw spelling includes the quotes and backslash. Easy.
8. `tokens/escape-unknown` — `'\q'` → E0006.
9. `tokens/unterminated-char` → E0004.
10. `tokens/unterminated-string` → E0005.
11. `tokens/unterminated-comment` → E0008.
12. `tokens/unexpected-character` — `@` → E0002.
13. `tokens/missing-file` — flags reference a nonexistent file → E0001.
14. `tokens/empty` → 1 token.

That's 14 cases. Reasonable. But writing 14 case dirs with several files each = many files. The user has to create them. That's a lot of content but it's the deliverable. Let me trim to the essential ones and keep each minimal:

Final case list (10 cases):
1. `tokens/empty` — empty input → 1 token (eof).
2. `tokens/simple` — `char x` → keyword, identifier, eof.
3. `tokens/keywords` — all keywords, one per line → tests keyword table + line tracking.
4. `tokens/operators` — all punctuators on one line. (Hand-compute columns... let me do it carefully or use expect.contains.)
5. `tokens/numbers` — decimal + leading zeros + overflow + hex? Split hex out.
6. `tokens/comments` — `//` and `/* */`.
7. `tokens/literals` — char/string with escapes; unknown escape error.
8. `tokens/unterminated` — three separate files? Can't — one input per case. Split into `unterminated-char`, `unterminated-string`, `unterminated-comment`.
9. `tokens/unexpected-character` — `@`.
10. `tokens/missing-file`.

Plus CLI cases: `cli/stages` (new), `cli/help` (update), and maybe `cli/dump-tokens-no-input` → exit 2 "no input files". Hmm, `--dump-tokens` with no input → usage error exit 2. Add case `cli/dump-tokens-no-input`.

OK. Let me now actually write the expected outputs by careful hand computation. To reduce risk, I'll design inputs so columns are trivial (mostly 1:1 per line, or single-line with spaces I can count).

Let me write them.

**tokens/empty**: input file empty (0 bytes). flags: `--dump-tokens @CASE@/input.c--`. expect:
```
tokens: 1
1:1 end-of-file
```

**tokens/simple**: input `char x` (no trailing newline). expect:
```
tokens: 3
1:1 keyword char
1:6 identifier x
1:7 end-of-file
```

**tokens/keywords**: input with each keyword on its own line, no trailing newline on the last? Let me include a trailing newline for realism... but then EOF is at 2:1? Let's see: content = "char\nshort\nint\nlong\nvoid\nconst\nif\nelse\nwhile\ndo\nfor\nbreak\ncontinue\nreturn\ntrue\nfalse" (16 lines, no trailing newline). Lines 1..16, each token at col 1. EOF at offset = total length → line 16, column len("false")+1 = 6. So:
```
tokens: 17
1:1 keyword char
2:1 keyword short
...
16:1 keyword false
16:6 end-of-file
```
That's 17 lines + header. Easy to verify. Good.

Hmm, but wait: does my dump print the EOF line as `16:6 end-of-file` (no trailing space)? Yes.

**tokens/operators**: Let me pick an input and compute. Input (single line, no trailing newline):
`+ - * / % & && | || ! ~ ^ << >> < > <= >= == != = ; , ( ) [ ] { }`

Columns: let me count characters. I'll write it as a sequence and compute offsets:

pos (1-based column) → token:
1: `+`
3: `-`
5: `*`
7: `/`
9: `%`
11: `&`
13: `&&`
17: `|`
19: `||`
23: `!`
25: `~`
27: `^`
29: `<<`
33: `>>`
37: `<`
39: `>`
41: `<=`
44: `>=`
47: `==`
50: `!=`
53: `=`
55: `;`
57: `,`
59: `(`
61: `)`
63: `[`
65: `]`
67: `{`
69: `}`

Let me verify by constructing the string: each token followed by a space. Sequence of tokens: +, -, *, /, %, &, &&, |, ||, !, ~, ^, <<, >>, <, >, <=, >=, ==, !=, =, ;, ,, (, ), [, ], {, }

Lengths: 1,1,1,1,1,1,2,1,2,1,1,1,2,2,1,1,2,2,2,2,1,1,1,1,1,1,1,1,1,1

Sum with spaces between: total = sum(lengths) + (n-1) spaces where n=30 tokens.
sum(lengths) = let's add:
+ :1
- :1 →2
* :1 →3
/ :1 →4
% :1 →5
& :1 →6
&& :2 →8
| :1 →9
|| :2 →11
! :1 →12
~ :1 →13
^ :1 →14
<< :2 →16
>> :2 →18
< :1 →19
> :1 →20
<= :2 →22
>= :2 →24
== :2 →26
!= :2 →28
= :1 →29
; :1 →30
, :1 →31
( :1 →32
) :1 →32+1=33... wait I'm summing lengths only; let me recompute cumulative positions instead.

Positions (column of each token start), 1-based, with a single space between tokens:
- `+` at 1
- `-` at 3
- `*` at 5
- `/` at 7
- `%` at 9
- `&` at 11
- `&&` at 13 (occupies 13-14)
- `|` at 17 (13+2=15 is space, 16? hmm let me redo)

If token at column c has length L, the next token starts at c + L + 1 (the space at c+L).

- `+` L1 at 1 → next at 1+1+1=3
- `-` L1 at 3 → 5
- `*` at 5 → 7
- `/` at 7 → 9
- `%` at 9 → 11
- `&` L1 at 11 → 13
- `&&` L2 at 13 → 13+2+1=16
- `|` L1 at 16 → 18
- `||` L2 at 18 → 21
- `!` at 21 → 23
- `~` at 23 → 25
- `^` at 25 → 27
- `<<` L2 at 27 → 30
- `>>` L2 at 30 → 33
- `<` at 33 → 35
- `>` at 35 → 37
- `<=` L2 at 37 → 40
- `>=` L2 at 40 → 43
- `==` L2 at 43 → 46
- `!=` L2 at 46 → 49
- `=` at 49 → 51
- `;` at 51 → 53
- `,` at 53 → 55
- `(` at 55 → 57
- `)` at 57 → 59
- `[` at 59 → 61
- `]` at 61 → 63
- `{` at 63 → 65
- `}` at 65 → 67

So the input line is: `+ - * / % & && | || ! ~ ^ << >> < > <= >= == != = ; , ( ) [ ] { }` and EOF at 67+1+1 = 69? `}` L1 at 65 → next at 67 which is EOF (no trailing space, no newline). Wait: after `}` at 65 (length 1), the next position is 65+1+1=67 only if there's a space. There's no trailing space in my string (I wrote `{ }` with a space between, and nothing after `}`). So EOF is at 66? Let me recount: the string ends with `}` at column 65. Total length = 65. EOF offset = 65 → line 1, column 66.

Hmm, I need to be careful: my computed sequence assumed a space after every token including the last, which would make the string end with a space. Let me define the input as the tokens joined by single spaces with no trailing space: length = sum(lengths) + 29 spaces.

sum(lengths) with the sequence above: lengths are [1,1,1,1,1,1,2,1,2,1,1,1,2,2,1,1,2,2,2,2,1,1,1,1,1,1,1,1,1,1]. Count = 30 entries? Let me count the token list: +,-,*,/,%,&,&&,|,||,!,~,^,<<,>>, ,>,<=,>=,==,!=,=,;,),(,),[,],{,} = let me count:
1 +
2 -
3 *
4 /
5 %
6 &
7 &&
8 |
9 ||
10 !
11 ~
12 ^
13 <<
14 >>
15 <
16 >
17 <=
18 >=
19 ==
20 !=
21 =
22 ;
23 ,
24 (
25 )
26 [
27 ]
28 {
29 }
That's 29 tokens. lengths: 1×(29 - number of 2-length tokens). Two-length tokens: &&, ||, <<, >>, <=, >=, ==, != = 8 tokens of length 2. So sum = 21×1 + 8×2 = 21+16 = 37. Spaces = 28. Total length = 65. ✓ matches my position computation (last token `}` at 65).

So EOF at column 66, line 1.

Expected dump for `tokens/operators`:
```
tokens: 30
29 tokens...
```
Wait, tokens: 29 real tokens + 1 EOF = 30. Yes, `tokens: 30`.

Lines:
```
tokens: 30
1:1 plus
1:3 minus
1:5 star
1:7 slash
1:9 percent
1:11 amp
1:13 amp-amp
1:16 bar
1:18 bar-bar
1:21 bang
1:23 tilde
1:25 caret
1:27 left-shift
1:30 right-shift
1:33 less
1:35 greater
1:37 less-equal
1:40 greater-equal
1:43 equal-equal
1:46 not-equal
1:49 assign
1:51 semicolon
1:53 comma
1:55 left-paren
1:57 right-paren
1:59 left-bracket
1:61 right-bracket
1:63 left-brace
1:65 right-brace
1:66 end-of-file
```

Let me double check a couple: `&&` at 13, length 2 → occupies 13,14. Next token `|` at 13+2+1 = 16. ✓. `||` at 16 length 2 → next at 16+2+1=19? But I wrote 21. Let me recheck my sequence: after `|` (L1 at 16) → next at 16+1+1=18. So `||` at 18. ✓ (I wrote 18). Then `||` L2 at 18 → next at 18+2+1=21. `!` at 21 ✓. Then `~` at 23 ✓, `^` at 25 ✓, `<<` L2 at 27 → next 30 ✓, `>>` at 30 L2 → next 33 ✓, `<` at 33 L1 → next 35 ✓, `>` at 35 → 37 ✓, `<=` L2 at 37 → 40 ✓, `>=` at 40 L2 → 43 ✓, `==` at 43 L2 → 46 ✓, `!=` at 46 L2 → 49 ✓, `=` at 49 L1 → 51 ✓, `;` at 51 → 53 ✓, `,` at 53 → 55 ✓, `(` at 55 → 57 ✓, `)` at 57 → 59 ✓, `[` at 59 → 61 ✓, `]` at 61 → 63 ✓, `{` at 63 → 65 ✓, `}` at 65 → next 67? No: `}` L1 at 65, and there's no token after it, so EOF at 65+1 = 66 (no space). ✓

Great, that's consistent. I'm fairly confident.

Hmm, one risk: `< >` — when the lexer sees `<` at 33 and next char is ` ` (space), it's not `<<`, `<=`, so kLess. ✓. And `<=` at 37: chars `<`,`=` → kLessEqual ✓. `==` at 43 ✓. `!=` at 46 ✓.

Wait, careful with `! ~`: `!` at 21, next char is space → kBang ✓.

And `& &&`: `&` at 11, next char space → kAmp ✓; `&&` at 13 ✓.

OK.

**tokens/keywords**: 16 keywords, one per line, no trailing newline. Expected:
```
tokens: 17
1:1 keyword char
2:1 keyword short
3:1 keyword int
4:1 keyword long
5:1 keyword void
6:1 keyword const
7:1 keyword if
8:1 keyword else
9:1 keyword while
10:1 keyword do
11:1 keyword for
12:1 keyword break
13:1 keyword continue
14:1 keyword return
15:1 keyword true
16:1 keyword false
16:6 end-of-file
```
`false` is 5 chars at 16:1 → EOF at 16:6. ✓

**tokens/numbers**: Let me do an input testing decimal + leading zeros + a valid max, and a separate overflow case.
input: `0 7 007 18446744073709551615`
Columns: `0` at 1, `7` at 3, `007` at 5, then `18446744073709551615` (20 digits) at 9. Length of the number = 20 → ends at column 28. EOF at 29.
Expected:
```
tokens: 5
1:1 number 0
1:3 number 7
1:5 number 007
1:9 number 18446744073709551615
1:29 end-of-file
```
Check: `0` L1 at 1 → next 3 ✓; `7` at 3 → 5 ✓; `007` L3 at 5 → 5+3+1=9 ✓; number L20 at 9 → 9+20+1=30? Wait: token at column c length L → next at c+L+1 if followed by a space. Here after the 20-digit number there's no trailing space (end of input). So EOF at 9+20 = 29. ✓ (9..28 is the number, EOF at 29.)

Hmm, but the dump prints the raw spelling, so `007` shows as `007` and the value is 7 (not printed). Good — that documents the decimal-only rule visibly.

**tokens/number-overflow**: input `18446744073709551616` (2^64) → E0007 error, exit 1. expect.err.contains: `E0007`. Also stdout would have a dump; we don't check it. flags: `--dump-tokens @CASE@/input.c--`.

Hmm, should the dump still be printed? Yes. Fine.

**tokens/hex-literal**: input `0x1F` → E0009, exit 1. expect.err.contains `E0009`.

**tokens/comments**: input:
```
// line comment
int x; /* block
comment */ int y;
```
Hmm, let me keep it simple. Input (with trailing newline? let me use no trailing newline):
Line 1: `// note`
Line 2: `int x`
Then a block comment spanning lines 2-3? Let me design:

input.c-- content:
```
int x; // trailing
/* multi
line */ int y;
```
Lines: 1: `int x; // trailing`, 2: `/* multi`, 3: `line */ int y;` (no trailing newline).

Tokens: `int` at 1:1, `x` at 1:5, `;` at 1:7, then line comment to EOL; line 2 starts the block comment which ends on line 3 at `*/`; then `int` and `y` and `;`.

Columns: line 3 is `line */ int y;` → `int` at 3:6, `y` at 3:10, `;` at 3:12. EOF at 3:13.
Line 1: `int` 1:1, `x` 1:5, `;` 1:7. Then `// trailing` — space at 8, `//` at 9? Let me count: `int x; // trailing` → i=1,n=2,t=3, space=4, x=5, ;=6, space=7, /=8,/=9, space=10, t=11... So `;` at 1:6, not 1:7! Let me recount: "int x; // trailing": positions 1:'i',2:'n',3:'t',4:' ',5:'x',6:';',7:' ',8:'/',9:'/',... So `int` at 1:1, `x` at 1:5, `;` at 1:6.

Ugh, I mis-stated. Let me simplify the input to avoid errors: use one token per line where possible.

Let me redefine `tokens/comments` input as:
```
int x;
// comment
int y;
/* block */
```
with a trailing newline? Then EOF at line 5 col 1. Hmm, trailing newline adds an empty line 5. Let me avoid trailing newline: content ends with `*/` and no newline.

Lines:
1: `int x;`
2: `// comment`
3: `int y;`
4: `/* block */`

Tokens: `int` 1:1, `x` 1:5, `;` 1:6, then line comment (line 2, whole line), then line 3: `int` 3:1, `y` 3:5, `;` 3:6, then line 4 block comment fully consumed. EOF at 4:11? Line 4 = `/* block */` length 11 → EOF at 4:12.

Expected:
```
tokens: 7
1:1 keyword int
1:5 identifier x
1:6 semicolon
3:1 keyword int
3:5 identifier y
3:6 semicolon
4:12 end-of-file
```
Wait, EOF location: the file is 4 lines without a trailing newline; total bytes = len("int x;")=6 + 1 + len("// comment")=10 + 1 + len("int y;")=6 + 1 + len("/* block */")=11 = 35. EOF offset 35 → line 4, column = 35 - line_start(4) + 1. line_starts: [0, 7, 18, 25]. Line 4 starts at 25. 35-25+1 = 11. So EOF at 4:11, not 12! Because column = offset - line_start + 1 = 35-25+1 = 11. And line 4 has 11 chars (columns 1..11), so EOF is at column 11?? That means EOF is at the same column as the last character `}`... no, at column 11 which is the position of the last char `/`. Hmm, that's wrong — EOF should be *after* the last character.

Wait: line 4 content is `/* block */` occupying columns 1..11 (11 chars). The byte after it is at offset 35, which is line 5 column 1 — but there is no line 5 in line_starts. My Locate clamps: offset 35 > text.size()? text.size() = 35, offsets 0..34. offset 35 == size, not >. line_starts = [0,7,18,25]. upper_bound(35) → end iterator → distance = 4 → index 3 → line 4, column 35-25+1 = 11. So EOF reports 4:11, but the actual end-of-file position is column 12 (one past the last char) — or is it?

Hold on. If the file has no trailing newline, the last byte is at offset 34 (column 11 of line 4). The EOF position (offset 35) is one past the last byte. In terms of line/column, that's line 4, column 12 — because line 4 has 11 bytes (columns 1-11), and offset 35 would be column 12.

My formula gives column = offset - line_start + 1 = 35 - 25 + 1 = 11. That's wrong! Because line_start(4) = 25 is the offset of the first byte of line 4, and column = offset - line_start + 1 gives 35-25+1 = 11 for offset 35. But offset 35 is one past the end; the byte at offset 25 is column 1, so offset 25+k is column k+1. Offset 35 = 25+10 → column 11. But offset 35 should be column 12 if line 4 has 11 bytes (offsets 25..35)? No — line 4 has bytes at offsets 25..35? Let me recompute total size.

"int x;" = 6 bytes (offsets 0-5), newline at 6, "// comment" = 10 bytes (offsets 7-16), newline at 17, "int y;" = 6 bytes (offsets 18-23), newline at 24, "/* block */" = 11 bytes (offsets 25-35). Total = 36 bytes, offsets 0..35. I mis-added: 6+1+10+1+6+1+11 = 36. Yes, 36. So EOF offset = 36. Locate(36): clamp 36 > 36? No, 36 == size(36)? size is 36, so offsets 0..35 are valid bytes; offset 36 == size. line_starts = [0, 7, 18, 25] (offsets of line starts: line1 at 0, line2 at 7, line3 at 18, line4 at 25). upper_bound(36) → end → index 3 → line 4, column 36-25+1 = 12. ✓ Good, EOF at 4:12. Phew.

Let me double check line_starts for this file: text = "int x;\n// comment\nint y;\n/* block */" (no trailing newline). Lengths: 6,1,10,1,6,1,11 = 36. Line starts: line1 at 0, line2 at 0+6+1=7, line3 at 7+10+1=18, line4 at 18+6+1=25. ✓ EOF at 36 → 4:12. ✓

Good, my formula works; I just need to be careful with arithmetic.

Expected for tokens/comments:
```
tokens: 7
1:1 keyword int
1:5 identifier x
1:6 semicolon
3:1 keyword int
3:5 identifier y
3:6 semicolon
4:12 end-of-file
```
Count: int, x, ;, int, y, ; = 6 tokens + eof = 7 ✓.

**tokens/literals**: char and string literals with escapes. Input (one line, no trailing newline):
`'a' '\n' '\\' '\x41' "hi" "\n"`
Columns: let me compute. Tokens:
- `'a'` L3 at 1 → next 1+3+1=5
- `'\n'` L4 at 5 → next 5+4+1=10
- `'\\'` L4 at 10 → next 15
- `'\x41'` L6 at 15 → next 22
- `"hi"` L4 at 22 → next 27
- `"\n"` L4 at 27 → next 32
EOF at 32.

Let me verify lengths: `'a'` = 3 chars ✓. `'\n'` = quote, backslash, n, quote = 4 ✓. `'\\'` = 4 ✓. `'\x41'` = quote, backslash, x, 4, 1, quote = 6 ✓. `"hi"` = 4 ✓. `"\n"` = 4 ✓.

Sum of lengths = 3+4+4+6+4+4 = 25, plus 5 spaces = 30? But I computed EOF at 32. Let me recompute positions: token at c, length L, followed by space → next at c+L+1.
- 1 (L3) → 5
- 5 (L4) → 10
- 10 (L4) → 15
- 15 (L6) → 22
- 22 (L4) → 27
- 27 (L4) → 27+4+1 = 32
EOF at 32. And total length should be 25 + 5 = 30? But positions say the last token ends at 27+3 = 30 (columns 27,28,29,30) → total length 30, EOF offset 30 → column 31. Contradiction!

Let me recompute: last token `"\n"` at column 27, length 4 → occupies columns 27,28,29,30. So the file length is 30, and EOF offset = 30 → Locate(30) → line 1, column 30-0+1 = 31. So EOF at 1:31, not 1:32. I made an arithmetic slip: next-after-last = c+L = 30+... hmm. The rule "next token starts at c+L+1" applies when there IS a space after. For the last token there's no space, so EOF is at c+L = 27+4 = 31? No: c+L = 31 would be the offset one past the end if the token occupies c..c+L-1. Token at column 27 length 4 occupies columns 27,28,29,30 → offsets 26,27,28,29 → one past end = offset 30 → column 31.

I conflated column and offset. Column = offset+1. So a token at column c length L occupies offsets c-1 .. c+L-2, and one-past-end offset = c-1+L = c+L-1 → column c+L. So EOF column = c+L-1+1 = c+L? For the last token at column 27 length 4: EOF column = 27+4 = 31. Hmm, but that formula: EOF is one past the last byte, so if the last byte is at column 30, EOF is at column 31. And 27+4 = 31 ✓.

Let me redo the earlier cases with the correct rule: token at column c, length L, followed by a space → next token at column c+L+1. For the last token (no trailing space), EOF at column c+L.

Redo `tokens/operators`: last token `}` at column 65, length 1 → EOF at column 65+1 = 66 ✓ (matches what I wrote). Good.

Redo `tokens/numbers`: last token (20-digit) at column 9, length 20 → EOF at 9+20 = 29 ✓. Good.

Redo `tokens/keywords`: last keyword `false` at 16:1, length 5 → EOF at 16:6 ✓. Good.

Redo `tokens/literals`: last token `"\n"` at column 27, length 4 → EOF at 27+4 = 31. So EOF at 1:31.

Expected:
```
tokens: 7
1:1 character-constant 'a'
1:5 character-constant '\n'
1:10 character-constant '\\'
1:15 character-constant '\x41'
1:22 string-literal "hi"
1:27 string-literal "\n"
1:31 end-of-file
```
Let me double check the position sequence with the rule next = c+L+1:
1 (L3) → 1+3+1 = 5 ✓
5 (L4) → 5+4+1 = 10 ✓
10 (L4) → 10+4+1 = 15 ✓
15 (L6) → 15+6+1 = 22 ✓
22 (L4) → 22+4+1 = 27 ✓
27 (L4) → EOF at 27+4 = 31 ✓
Great.

Hmm, but wait: `'\\'` — the raw spelling contains a backslash. In the expect file that's fine (literal backslash). And `'\x41'` spelling is `'\x41'`. Good.

But careful: does my dump print the spelling verbatim including quotes? Yes. So the line is `1:1 character-constant 'a'`. ✓

**tokens/escape-unknown**: input `'\q'` → E0006 at 1:1 (the backslash). exit 1. expect.err.contains: `E0006`.

**tokens/unterminated-char**: input `char x = 'a;` → the `'` starts a char constant, scans to EOL/EOF → E0004. exit 1. contains `E0004`.

**tokens/unterminated-string**: input `"abc` → E0005.

**tokens/unterminated-comment**: input `/* abc` → E0008.

**tokens/unexpected-character**: input `@` → E0002. Hmm, `@` is 0x40, not an identifier start, not a digit, not in the operator table → E0002. ✓

**tokens/missing-file**: flags: `--dump-tokens @CASE@/does-not-exist.c--` → E0001, exit 1. contains `E0001`.

Hmm, careful: the harness runs `$cc_bin $flags` with cwd = root, so the path is relative `tests/tokens/missing-file/does-not-exist.c--`. Fine.

**tokens/empty**: input file empty (0 bytes). The user must create an empty file — note: git can track empty files, fine.

Now CLI cases:
- `cli/stages`: flags `--stages`, expect.contains: `pipeline stages`, `lex`, `done`, `preprocess`, `planned`. Hmm, "done" as a substring — the stages output has `lex         done        M1`? Let me define the format. I'll print:
```
cc-- <version>: pipeline stages
  preprocess  planned  M2
  lex         done     M1
```
Hmm, the version string varies (git describe) — the first line contains it, but expect.contains only checks substrings, so fine.

Let me define the columns: `  %-11s %-8s %s` → name, state, milestone. Then `lex` line: `  lex         done     M1`. Hmm, with %-8s for state: "done" padded to 8 → `done    `. Fine.

expect.contains: `pipeline stages`, `lex`, `done`, `preprocess`, `planned`. Careful: does "done" appear elsewhere? No. Does "lex" appear? Yes in the lex row. But also — careful — the word "planned" appears. Fine.

Hmm, one risk: `expect.contains` uses `grep -F` on the whole stdout. "lex" would also match inside... nothing else. OK.

- `cli/dump-tokens-no-input`: flags `--dump-tokens`, exit 2, expect.err.contains `no input files`.

Also update `cli/help/expect.contains` to add `--dump-tokens`.

Now, the harness needs `@CASE@` substitution. Update run.sh:

```sh
flags=""
if [ -f "$case_dir/flags" ]; then
    flags=$(sed "s|@CASE@|tests/${name}|g" "$case_dir/flags")
fi
```
Hmm, `$case_dir` ends with a trailing slash (`tests/tokens/empty/`). Use `$name` (which is `tokens/empty`). So `@CASE@` → `tokens/empty`. Then flags `--dump-tokens @CASE@/input.c--` → `--dump-tokens tokens/empty/input.c--`.

But careful: sed with `|` delimiter and `$name` containing no `|`. Fine. Also if a case name contains sed-special chars in the replacement (`&`, `\`) — our names won't.

Also: should `@CASE@` work in `expect` files too? For diagnostics containing paths, the expected output would contain the case path. E.g. `tests/tokens/unterminated-char/input.c--:1:1: error E0004: ...`. If I use `expect` (exact) for those, the path must match exactly. I could support substitution in expect files too, but let me keep it simple: for error cases use `expect.err.contains` with just the ID (no path). That avoids path brittleness. Good.

Hmm, but should we test that the path is correct? Yes, at least once. Let me add one exact-golden error case where the path matters... e.g. `tokens/unterminated-char` could have an `expect` file with the full `tests/tokens/unterminated-char/input.c--:1:1: error E0004: unterminated character constant`. That pins the diagnostic format. Let me do that for one or two cases to pin the format, and use contains elsewhere.

Hmm, but if the format is pinned exactly and I got a detail wrong, the test fails. Let me pin it for exactly one case (`tokens/unterminated-char`) and use contains for the rest. Actually, pinning the *format* is valuable — that's the point of goldens. Let me pin `tokens/unexpected-character` and `tokens/unterminated-char`? One is enough; I'll pin the unterminated-char one and mention that the format is pinned there.

Hmm, risk: if my E0004 message text differs from what I write in the expect file, it fails. I control both (the code emits the message; the test expects it). I must make them consistent. Let me define messages precisely in docs/diagnostics.md and use them verbatim in both.

Messages (final):
- E0001: `cannot open input file` — hmm, include the path in the message? The location is kNoFile so no prefix. Let me make the message just `cannot open input file 'PATH'`. Then the test's expect.err.contains would be `E0001`. And for the pinned case I'd need the exact message. Let me keep E0001's message simple: `cannot open input file`. And add the path? Without a location prefix, the user needs to know which file. So include the path in the message: `cannot open input file 'tests/.../input.c--'`. Hmm, quoting style: use `'...'`.

Let me simplify: for missing files, report E0001 with location kNoFile and message `cannot open input file '<path>'`. Test contains `E0001`. Fine, no exact golden needed.

- E0002: `unexpected character`
- E0003: `empty character constant`
- E0004: `unterminated character constant`
- E0005: `unterminated string literal`
- E0006: `unrecognized escape sequence`
- E0007: `integer literal does not fit in 64 bits`
- E0008: `unterminated block comment`
- E0009: `hexadecimal integer literal is not supported`

Pinned golden for `tokens/unterminated-char`: input `'a` (just an unterminated char constant). Content: `'a` (2 bytes, no newline). Diagnostic at 1:1 (the opening quote). Expected stderr:
```
tests/tokens/unterminated-char/input.c--:1:1: error E0004: unterminated character constant
```
Wait — my emit format with location: `path:line:col: error E0004: message`. So `tests/tokens/unterminated-char/input.c--:1:1: error E0004: unterminated character constant`. Hmm, is that the format? prefix = `path:1:1:` then ` ` then `error` then ` E0004` then `: ` then message. So: `path:1:1: error E0004: unterminated character constant`. ✓

I'll pin that in `expect.err` (exact). Good — one pinned format case.

Hmm, but exact comparison of stderr requires the file to have no trailing newline issues — the engine appends `\n`. The expect file must contain exactly that line + newline. Fine.

OK, now also: does the lexer report the diagnostic at the opening quote (1:1) for an unterminated char constant? I said report at `start` (the quote). ✓

Now let me also think about whether `--dump-tokens` should print anything for errors. No.

Another consideration: the `cli/no-input` test — with `--dump-tokens` and no input, we print "no input files" and exit 2. ✓ (new case `cli/dump-tokens-no-input`).

Hmm, wait: in my main, the order of checks: unknown option → usage; help → help; version → version; stages → stages; dump-tokens with no inputs → usage error. Let me make sure `--dump-tokens` alone (no inputs) gives exit 2 with "no input files". ✓

Now, docs updates.

**docs/diagnostics.md** (new): catalogue table with ID, severity, meaning, first milestone. Plus the invariants: IDs are never reused or renumbered; notes carry no ID; the format.

**docs/decisions.md**: add D21..D2x for the new decisions:
- D21: O1 resolved → C-exact integer promotions (Accepted). Hmm, O1 was about promotions; the user said "proceed on the recommendations". I should record O1, O2, D1, O11 as decided. But O11 (license) — I can't decide that. I'll record it as still Open and note that SPDX headers are deferred until it's settled. Actually the user said "Proceed to implement Stage M1" after I said "Answer those (or tell me to proceed on the recommendations and record them as Accepted)". So they've accepted the recommendations for O1, O2, D1. O11 (license) has no technical recommendation — I must ask. I'll record O1/O2/D1 as Accepted and leave O11 Open, noting it blocks SPDX headers.

New decisions from M1:
- D21: `=>` typo confirmed → `>=` (that's D1 already). Skip.
- D21: integer promotions C-exact (O1 closed).
- D22: `else if` spelling only (O2 closed).
- D23: integer literals are decimal only; leading zeros do not introduce octal; `0x`/`0X` prefixes are diagnosed (E0009), not parsed.
- D24: character constants must close on the same line; `''` is E0003; multi-character constants are not diagnosed by the lexer (deferred to M4).
- D25: escape sequences: the set from language.md; `\x` takes one or two hex digits (divergence from C's unbounded greedy rule); unknown escapes are E0006.
- D26: comments: `//` and non-nesting `/* */`; unterminated block comment is E0008 and consumes to EOF.
- D27: token dump format (documented in docs/testing.md instead? or a decision). Let me put the dump format in docs/testing.md and reference it.
- D28: byte-based columns; bytes ≥0x80 are not identifier characters outside literals/comments (E0002).
- D29: diagnostic format `path:line:col: severity ID: message`; notes carry no ID.

Hmm, that's a lot of decisions. Let me consolidate into a few coherent ones:
- D21: integer promotions (closes O1).
- D22: `else if` spelling (closes O2).
- D23: numeric literal syntax (decimal only, leading zeros decimal, hex diagnosed).
- D24: character and string literal syntax (same-line rule, escapes, `\x` 1–2 digits).
- D25: comments.
- D26: byte-based columns and non-ASCII outside literals.
- D27: diagnostic rendering format and note policy.

Also update the Open questions table: remove O1, O2 (mark closed/superseded), keep O11.

Hmm, the open questions table has IDs O1..O12. I'll mark O1 and O2 as closed by pointing to D21/D22. Let me restructure: keep the table but change O1/O2 rows to "Closed by D21/D22".

Also D1 needs updating: it currently says "The original brief listed `=>`... It was a typo." Already recorded as Accepted. Good, no change needed. Actually D1 in my M0 doc says the supported set is `< > <= >= == !=` — consistent.

Now **docs/language.md** updates:
- §3 Constants: spell out numeric literal rules (decimal only, no octal from leading zeros, hex diagnosed), character constant rules (same line, `''` error, escapes), string literals.
- New §? Tokens/lexical: identifiers, keywords list, comments.
- §11 Diagnostics: point to docs/diagnostics.md.
- Also update the "Not supported" list? It's fine.

Let me write the language.md changes as a full replacement of the affected sections, or as a patch? Since I'm delivering files, I should give the updated sections. To keep the response manageable, I'll provide full new versions of the changed docs where the change is substantial (language.md §3, §5?), and patches otherwise. Hmm, the user has to apply them. Let me provide full file contents for changed files to avoid ambiguity: language.md is long; providing the whole thing again is a lot of repetition.

Trade-off: I'll provide full contents for new files (diagnostics.md, token.hh/cc, lexer.hh/cc, source_manager.*, diagnostic.*, tests) and for modified files provide the changed sections with clear anchors (e.g. "replace §3 Constants with:"). For main.cc I'll give the full file (it's short). For Makefile: no change needed? REQUIRED_SRC should list the new files. Let me update REQUIRED_SRC to include the new headers/sources — actually, is REQUIRED_SRC worth maintaining? It's a "fail loudly" guard. Adding 6 more paths is fine. Hmm, but it duplicates SOURCES. Alternative: make the guard check that every directory under src/ that contains .cc files also has matching .hh files? Overkill.

Let me simplify REQUIRED_SRC to a directory-level check? Or just extend the list. I'll extend it modestly: add `src/lex/token.hh src/lex/lexer.hh src/lex/lexer.cc src/support/source_manager.hh src/support/source_manager.cc src/support/diagnostic.hh src/support/diagnostic.cc`. Fine.

Actually, maybe better: replace the hardcoded list with a check that the build's SOURCES is non-empty and that each source's header exists? Nah. Extend the list.

Hmm, wait. Is there a simpler guard: `$(if $(SOURCES),,$(error no sources))`. And check that each `src/x/y.cc` has a sibling `y.hh`? Not necessarily true. I'll just extend REQUIRED_SRC.

Now, the Makefile change is small; I'll show just the diff-ish (the REQUIRED_SRC line).

Let me also consider: does `-Wswitch-enum` bite anywhere in my new code? I use tables and `switch (char)` — no enum switches. DiagnosticEngine::SeverityName uses a switch over Severity with all three enumerators → -Wswitch-enum requires all handled; I handle all three plus a trailing return. Good. Actually with a switch covering all enumerators, GCC is happy. The trailing `return "error";` after the switch is unreachable but silences any warning about a missing return. Hmm, -Wreturn-type? All paths return. Fine.

-Wconversion concerns:
- `static_cast<int>(Current() - '0')` — char arithmetic yields int already; fine.
- `static_cast<std::size_t>(got)` where got is streamsize (long) → if got could be negative (-1), the cast is implementation-defined but we only append when got > 0. Fine.
- `files_.size() - 1` → size_t; cast to FileId (int) → `static_cast<FileId>(files_.size() - 1)`. If files_ is empty... we just pushed, so ≥1. Fine.
- `data.line_starts[index]` where index is size_t. Fine.
- In Locate: `offset - data.line_starts[index]` both size_t → fine; cast to int for column: `static_cast<int>(...) + 1`. Could overflow int for huge files — ignore, or use size_t? SourceLocation uses int for line/column. Document.
- `std::printf("%d:%d %s", ...)` with int args ✓.
- `std::printf("tokens: %zu\n", tokens.size())` ✓.

-Wformat=2: `%zu`, `%d`, `%s` all fine. `-Wformat=2` also enables -Wformat-nonliteral etc. Using literals ✓.

-Wcast-qual: we don't cast away const. `std::string_view(files_[i].text)` — text is `std::string`, converting to string_view is fine (not casting away const since we're not const-casting). In a const method, `files_[i].text` is const std::string → string_view from const string ✓.

-Wshadow: avoid shadowing names. Careful with `index`, `line`, etc.

-Wundef: no undefined macros.

-Wdouble-promotion: no floats.

-Wsign-conversion: careful with int/size_t mixes.

Let me now write the lexer code fully and carefully.

```cpp
// src/lex/lexer.hh
#ifndef CC_LEX_LEXER_HH
#define CC_LEX_LEXER_HH

#include <cstddef>
#include <string_view>
#include <vector>

#include "lex/token.hh"
#include "support/diagnostic.hh"
#include "support/source_manager.hh"

namespace cc {

// Turns the bytes of one source file into a token vector.
//
// The lexer is deliberately dumb: it recognises syntax, reports lexical
// diagnostics and never interprets values beyond parsing decimal integer
// literals. Everything else (types, conversions, scopes) is M4.
class Lexer {
 public:
  Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);

  // Lexes the whole file. The returned vector always ends with exactly one
  // end-of-file token.
  std::vector<Token> LexAll();

 private:
  bool AtEnd() const;
  char Current() const;
  char Peek(std::size_t lookahead) const;
  void Advance();
  SourceLocation Location(std::size_t offset) const;
  void Diagnose(std::string id, SourceLocation location, std::string message);

  void SkipTrivia();
  void ScanToken();
  void ScanNumber();
  void ScanIdentifierOrKeyword();
  void ScanOperator();
  void ScanCharacterConstant();
  void ScanStringLiteral();
  void ScanBlockComment();
  void ScanEscape();

  void Emit(TokenKind kind, std::size_t begin, std::size_t end, std::string_view spelling);

  const SourceManager& sources_;
  FileId file_;
  DiagnosticEngine& diagnostics_;
  std::string_view text_;
  std::size_t pos_ = 0;
  std::vector<Token> tokens_;
};

}  // namespace cc

#endif  // CC_LEX_LEXER_HH
```

Hmm, `Emit` takes spelling as string_view — for identifiers we pass a slice of text_. Fine.

Do I need `tokens_` as a member? LexAll can use a local. But Emit appends — make tokens_ a member and LexAll clears/returns it. Simpler: member vector, LexAll returns a copy? Or returns std::move. Let me keep a member and return by value (copy) — fine for M1, or use std::move. Let me just have LexAll build into `tokens_` and return `std::move(tokens_)`. Need <utility>.

Hmm, simpler: make LexAll local and pass a reference to Emit. Eh. Member is fine.

Implementation:

```cpp
// src/lex/lexer.cc
#include "lex/lexer.hh"

#include <string>
#include <utility>

#include "lex/token.hh"

namespace cc {
namespace {

constexpr bool IsDigit(char c) { return c >= '0' && c <= '9'; }
constexpr bool IsHexDigit(char c) {
  return IsDigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
constexpr bool IsIdentifierStart(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
constexpr bool IsIdentifierChar(char c) {
  return IsIdentifierStart(c) || IsDigit(c);
}

// Two-character operators, longest-match first where it matters.
struct OperatorPair {
  char first;
  char second;
  TokenKind kind;
};

constexpr OperatorPair kOperatorPairs[] = {
    {'<', '<', TokenKind::kLeftShift},
    {'>', '>', TokenKind::kRightShift},
    {'&', '&', TokenKind::kAmpAmp},
    {'|', '|', TokenKind::kBarBar},
    {'<', '=', TokenKind::kLessEqual},
    {'>', '=', TokenKind::kGreaterEqual},
    {'=', '=', TokenKind::kEqualEqual},
    {'!', '=', TokenKind::kNotEqual},
};

}  // namespace

Lexer::Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics)
    : sources_(sources), file_(file), diagnostics_(diagnostics), text_(sources.Text(file)), pos_(0) {}

bool Lexer::AtEnd() const { return pos_ >= text_.size(); }
char Lexer::Current() const { return AtEnd() ? '\0' : text_[pos_]; }
char Lexer::Peek(std::size_t lookahead) const {
  return (pos_ + lookahead < text_.size()) ? text_[pos_ + lookahead] : '\0';
}
void Lexer::Advance() { if (!AtEnd()) ++pos_; }
```

Careful: `pos_ + lookahead` could overflow size_t? No.

`Peek(0)` == Current. Fine.

```cpp
SourceLocation Lexer::Location(std::size_t offset) const {
  return sources_.Locate(file_, offset);
}

void Lexer::Diagnose(std::string id, SourceLocation location, std::string message) {
  Diagnostic diagnostic;
  diagnostic.id = std::move(id);
  diagnostic.location = location;
  diagnostic.message = std::move(message);
  diagnostics_.report(diagnostic);
}
```

Hmm, passing std::string by value and moving — fine.

```cpp
void Lexer::Emit(TokenKind kind, std::size_t begin, std::size_t end, std::string_view spelling) {
  Token token;
  token.kind = kind;
  token.begin = Location(begin);
  token.end = Location(end);
  token.spelling = spelling;
  tokens_.push_back(std::move(token));
}
```

Wait, Token has `number` default 0. Fine.

ScanToken dispatch:

```cpp
void Lexer::ScanToken() {
  const char c = Current();
  if (c == '"') { ScanStringLiteral(); return; }
  if (c == '\'') { ScanCharacterConstant(); return; }
  if (IsDigit(c)) { ScanNumber(); return; }
  if (IsIdentifierStart(c)) { ScanIdentifierOrKeyword(); return; }
  ScanOperator();
}
```

Hmm, -Wswitch-enum doesn't apply. But should I use a switch for clarity? if-chain is fine.

LexAll:

```cpp
std::vector<Token> Lexer::LexAll() {
  tokens_.clear();
  pos_ = 0;
  for (;;) {
    SkipTrivia();
    if (AtEnd()) break;
    const std::size_t before = pos_;
    ScanToken();
    // Guarantee progress: every scan path consumes at least one byte.
    if (pos_ == before) {
      Diagnose("E0002", Location(pos_), "unexpected character");  // hmm, id type
      Advance();
    }
  }
  Emit(TokenKind::kEndOfFile, pos_, pos_, std::string_view());
  return std::move(tokens_);
}
```

Hmm, the "guarantee progress" check is a safety net; it shouldn't trigger. But with -Werror and a bug it'd silently produce a diagnostic. It's a reasonable invariant check. But the id string "E0002" hardcoded... Let me define diagnostic IDs as constants in one place. Where? Maybe a `src/support/diagnostic_ids.hh`? Or keep them as string literals at the point of use and document in docs/diagnostics.md. For M1, string literals at use sites + the catalogue doc is fine, but duplication risk. Let me create a small header with constants:

`src/support/diagnostic_ids.hh`:
```cpp
#ifndef CC_SUPPORT_DIAGNOSTIC_IDS_HH
#define CC_SUPPORT_DIAGNOSTIC_IDS_HH
namespace cc {
// Catalogue IDs; see docs/diagnostics.md. IDs are never reused or renumbered.
constexpr const char* const kIdCannotOpenInputFile = "E0001";
...
}
#endif
```
Hmm, `constexpr const char* const` at namespace scope in a header → internal linkage per TU, fine. This gives one place to keep the IDs and makes the catalogue cross-referenceable. I like it. But is it over-engineering for 9 IDs? It's cheap and prevents typos. Let me include it — actually, let me fold the ID constants into `diagnostic.hh`? No, separate is cleaner. Hmm, more files.

Alternative: put the IDs in `token.hh`? No. I'll create `src/support/diagnostic_ids.hh`. Hmm, but then the DoD "no VS Code problems" — fine.

Actually, let me reconsider: keeping IDs as literals at use sites is what most small compilers do, and docs/diagnostics.md is the catalogue. A header adds indirection but guarantees consistency. I'll add the header — it's 15 lines and makes the catalogue authoritative-by-code.

Hmm, but I already have diagnostic.hh. Let me just put the ID constants in `diagnostic.hh` to avoid a new file? Mixing catalogue data into the engine header is a bit off but pragmatic. I'll make a separate tiny header `src/support/diagnostic_ids.hh`. Fine.

Wait — REQUIRED_SRC in the Makefile would need updating again. I'll list it.

OK let me now write everything out. I need to be careful and consistent. Let me also decide: does `Diagnose` take the id as `const char*`? Yes: `void Diagnose(const char* id, SourceLocation location, std::string message)`.

Now ScanNumber:

```cpp
void Lexer::ScanNumber() {
  const std::size_t start = pos_;
  // Hexadecimal prefixes are not part of C-- v1 (docs/decisions.md D23).
  if (Current() == '0' && (Peek(1) == 'x' || Peek(1) == 'X')) {
    pos_ += 2;
    while (!AtEnd() && IsHexDigit(Current())) Advance();
    Diagnose(kIdHexIntegerLiteral, Location(start), "hexadecimal integer literal is not supported");
    return;
  }
  std::uint64_t value = 0;
  bool overflow = false;
  while (!AtEnd() && IsDigit(Current())) {
    const std::uint64_t digit = static_cast<std::uint64_t>(Current() - '0');
    if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
      overflow = true;
    } else {
      value = value * 10 + digit;
    }
    Advance();
  }
  const std::size_t end = pos_;
  Emit(TokenKind::kNumber, start, end, text_.substr(start, end - start));
  if (overflow) {
    Diagnose(kIdIntegerLiteralOverflow, Location(start), "integer literal does not fit in 64 bits");
  }
}
```

Careful: `Current() - '0'` where Current() is char → int arithmetic; cast to uint64_t fine. `(max - digit)/10` — if digit is 0..9 and value ≤ max, the check is correct. Edge: value == max and digit 0 → (max-0)/10 = max/10, value > that → overflow=true. Correct-ish (max*10+0 would overflow, so yes overflow). Good enough; we report once per literal.

Hmm, `text_.substr(start, end-start)` returns string_view? `std::string_view::substr` exists ✓.

Wait: if overflow, we still Emit the token (with a wrapped value) and report. Fine — error recovery.

ScanIdentifierOrKeyword:

```cpp
void Lexer::ScanIdentifierOrKeyword() {
  const std::size_t start = pos_;
  while (!AtEnd() && IsIdentifierChar(Current())) Advance();
  const std::size_t end = pos_;
  const std::string_view spelling = text_.substr(start, end - start);
  Emit(IsKeyword(spelling) ? TokenKind::kKeyword : TokenKind::kIdentifier, start, end, spelling);
}
```

ScanOperator:

```cpp
void Lexer::ScanOperator() {
  const char c = Current();
  for (const OperatorPair& pair : kOperatorPairs) {
    if (pair.first == c && pair.second == Peek(1)) {
      const std::size_t start = pos_;
      Advance();
      Advance();
      Emit(pair.kind, start, pos_, text_.substr(start, pos_ - start));
      return;
    }
  }
  const std::size_t start = pos_;
  Advance();
  TokenKind kind;
  switch (c) {
    case '+': kind = TokenKind::kPlus; break;
    ...
    default:
      // Not an operator: report and drop the byte.
      Diagnose(kIdUnexpectedCharacter, Location(start), "unexpected character");
      return;
  }
  Emit(kind, start, pos_, text_.substr(start, pos_ - start));
}
```

Hmm, `-Wswitch-enum` on `switch (c)` where c is char — not an enum, so no issue. But GCC might warn about... no.

Wait, there's a subtlety: the two-char pair table is checked first. For `<` followed by `<` → kLeftShift ✓. But what about `<<<`? `<` `<` → kLeftShift, then `<` → kLess. Fine.

Also `>>`: `>` `>` → kRightShift ✓.

ScanCharacterConstant:

```cpp
void Lexer::ScanCharacterConstant() {
  const std::size_t start = pos_;
  Advance();  // opening quote
  if (Current() == '\'') {
    // '' is an empty character constant.
    Advance();
    Diagnose(kIdEmptyCharacterConstant, Location(start), "empty character constant");
    return;
  }
  while (!AtEnd()) {
    const char c = Current();
    if (c == '\n') break;
    if (c == '\\') { ScanEscape(); continue; }
    if (c == '\'') {
      Advance();
      Emit(TokenKind::kCharacterConstant, start, pos_, text_.substr(start, pos_ - start));
      return;
    }
    Advance();
  }
  Diagnose(kIdUnterminatedCharacterConstant, Location(start), "unterminated character constant");
}
```

Careful: after ScanEscape consumes, the loop continues. If ScanEscape hit EOF (backslash at end), AtEnd() → loop exits → E0004. Good.

Hmm: `'\` at EOF — ScanEscape: Advance past backslash → AtEnd → return without diagnosing; loop breaks → E0004 ✓.

ScanStringLiteral: same shape with `"` and E0005.

```cpp
void Lexer::ScanStringLiteral() {
  const std::size_t start = pos_;
  Advance();
  while (!AtEnd()) {
    const char c = Current();
    if (c == '\n') break;
    if (c == '\\') { ScanEscape(); continue; }
    if (c == '"') { Advance(); Emit(...); return; }
    Advance();
  }
  Diagnose(kIdUnterminatedStringLiteral, Location(start), "unterminated string literal");
}
```

Note: strings can't span lines in v1? In C they can't (unless concatenated). Define: a string literal must close on the same line (D24). Document. Test: unterminated string → E0005 ✓.

ScanBlockComment:

```cpp
void Lexer::ScanBlockComment() {
  const std::size_t start = pos_;
  Advance();
  Advance();
  while (!AtEnd()) {
    if (Current() == '*' && Peek(1) == '/') {
      Advance();
      Advance();
      return;
    }
    Advance();
  }
  Diagnose(kIdUnterminatedBlockComment, Location(start), "unterminated block comment");
}
```

SkipTrivia:

```cpp
void Lexer::SkipTrivia() {
  for (;;) {
    if (AtEnd()) return;
    const char c = Current();
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f') {
      Advance();
      continue;
    }
    if (c == '/') {
      if (Peek(1) == '/') {
        while (!AtEnd() && Current() != '\n') Advance();
        continue;
      }
      if (Peek(1) == '*') { ScanBlockComment(); continue; }
    }
    return;
  }
}
```

Note: a lone `/` not followed by `/` or `*` → returns, then ScanToken → ScanOperator → kSlash ✓.

Now: is `\v`/`\f` whitespace? Yes, C whitespace. Fine.

Now main.cc. Let me write the full file:

```cpp
// cc-- driver entry point.
//
// M1 implements the lexer and the diagnostic engine. Everything after lexing
// (preprocessing, parsing, code generation) is still a stub.

#include "lex/lexer.hh"
#include "support/diagnostic.hh"
#include "support/diagnostic_ids.hh"
#include "support/source_manager.hh"
#include "support/version.hh"

#include <cstdio>
#include <string>
#include <vector>

namespace {

enum ExitStatus : int { kExitOk = 0, kExitCompilationFailed = 1, kExitUsage = 2, kExitInternalError = 3 };

struct StageInfo { const char* name; const char* state; const char* milestone; };

constexpr StageInfo kStages[] = {
    {"preprocess", "planned", "M2"},
    {"lex", "done", "M1"},
    ...
};
```

Hmm, the stages table: I want to show state. Let me keep the same order as before but add state:

```cpp
constexpr StageInfo kStages[] = {
    {"preprocess", "planned", "M2"},
    {"lex",       "done",    "M1"},
    {"parse",     "planned", "M3"},
    {"sema",      "planned", "M4"},
    {"lower",     "planned", "M5"},
    {"verify",    "planned", "M5"},
    {"optimize",  "planned", "M9"},
    {"codegen",   "planned", "M6"},
    {"emit",      "planned", "M6"},
};
```

printStages:
```cpp
void printStages() {
  std::printf("cc-- %s: pipeline stages\n", cc::versionString());
  for (const StageInfo& stage : kStages) {
    std::printf("  %-11s %-8s %s\n", stage.name, stage.state, stage.milestone);
  }
}
```
-Wformat=2 with %-11s and const char* ✓.

Hmm, `for (const StageInfo& stage : kStages)` — range-for over a constexpr array ✓.

run():

```cpp
int run(int argc, char* argv[]) {
  std::vector<std::string> inputs;
  bool wantHelp = false, wantVersion = false, wantStages = false, wantDumpTokens = false;

  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help") wantHelp = true;
    else if (arg == "--version") wantVersion = true;
    else if (arg == "--stages") wantStages = true;
    else if (arg == "--dump-tokens") wantDumpTokens = true;
    else if (!arg.empty() && arg[0] == '-') {
      std::fprintf(stderr, "cc--: error: unknown option '%s'\n", arg.c_str());
      return kExitUsage;
    } else inputs.push_back(arg);
  }
  ...
}
```

Careful: multiple options at once (e.g. `--version --dump-tokens`)? Precedence: help > version > stages > dump-tokens. Fine.

Handling:
```cpp
  if (wantHelp) { printUsage(stdout); return kExitOk; }
  if (wantVersion) { printVersion(); return kExitOk; }
  if (wantStages) { printStages(); return kExitOk; }
  if (inputs.empty()) {
    std::fprintf(stderr, "cc--: error: no input files\n");
    return kExitUsage;
  }
  if (wantDumpTokens) return DumpTokensForAll(inputs);
  std::fprintf(stderr, "cc--: error: compilation is not implemented yet (%zu input file(s) given; see README.md for milestone status)\n", inputs.size());
  return kExitCompilationFailed;
```

Hmm, ordering: `--dump-tokens` with no inputs → "no input files" exit 2 ✓ (the inputs.empty() check comes first). Good.

DumpTokensForAll:
```cpp
int DumpTokensForAll(const std::vector<std::string>& inputs) {
  cc::DiagnosticEngine diagnostics;
  cc::SourceManager sources;
  diagnostics.set_source_manager(&sources);

  int status = kExitOk;
  for (const std::string& path : inputs) {
    const cc::FileId file = sources.AddFile(path);
    if (file == cc::kNoFile) {
      cc::Diagnostic diagnostic;
      diagnostic.id = cc::kIdCannotOpenInputFile;
      diagnostic.severity = cc::Severity::kError;
      diagnostic.message = std::string("'") + path + "'";
      diagnostics.report(diagnostic);
      status = kExitCompilationFailed;
      continue;
    }
    cc::Lexer lexer(sources, file, diagnostics);
    const std::vector<cc::Token> tokens = lexer.LexAll();
    DumpTokens(tokens);
  }
  return status;
}
```

Hmm, `diagnostic.id = cc::kIdCannotOpenInputFile;` where the constant is `constexpr const char* const` → assigning to std::string ✓.

Message: `cannot open input file 'path'`? Let me set message = "cannot open input file '" + path + "'". But Diagnostic has no helper. Let me add a convenience in main: build the string. Or add a `ReportMissingFile` helper in the diagnostic engine? Keep it in main for M1.

Hmm, cleaner: give DiagnosticEngine a method `void report_error(const char* id, SourceLocation location, std::string message)`? The current API takes a Diagnostic struct. Fine, construct it inline.

DumpTokens:
```cpp
void DumpTokens(const std::vector<cc::Token>& tokens) {
  std::printf("tokens: %zu\n", tokens.size());
  for (const cc::Token& token : tokens) {
    std::printf("%d:%d %s", token.begin.line, token.begin.column, cc::TokenKindName(token.kind));
    if (!token.spelling.empty()) {
      std::printf(" ");
      std::fwrite(token.spelling.data(), 1, token.spelling.size(), stdout);
    }
    std::printf("\n");
  }
}
```
`%zu` with size_t ✓. `-Wformat=2` fine.

Hmm: fwrite of spelling that may contain a NUL? Source files won't contain NULs in M1 (we don't reject them, but tests won't). Fine.

Also: should we flush? printf to stdout is line-buffered/full-buffered; at exit it flushes. Fine.

Now: the `cli/no-input` test expects stderr contains "no input files" ✓.

Now, one more consideration: `--dump-tokens` on a file with lexical errors prints diagnostics to stderr and the dump to stdout, exit 1 ✓.

Let me now write docs/diagnostics.md:

```markdown
# Diagnostic catalogue

IDs are stable: once assigned, an ID is never reused or renumbered. A retired ID
stays retired and is listed here as *retired* rather than reassigned.

Rendering (docs/decisions.md D27):
`path:line:col: severity ID: message`, or `severity ID: message` when the
diagnostic has no location. Notes are rendered like errors but carry no ID.

| ID | Severity | Meaning | First emitted |
|----|----------|---------|---------------|
| E0001 | error | cannot open input file | M1 |
...
```

Also document: warnings W0001 reserved for M4 (use before declaration, D6).

Now docs/decisions.md additions. Let me write the new entries D21–D27 and update the Open questions table.

Let me be careful about the existing decisions doc structure (D1..D20 with gaps: I have D1-D14, D15-D20; note D17 was skipped? In my M0 decisions.md I listed D1..D16, then D18, D19, D20 — D17 is missing! Let me check: I wrote D1-D16, then "## D18 — Golden test acceptance", D19, D20. Indeed D17 is absent (I think I skipped it). Should I fix? I'll note it: add D17 as "reserved/unused" or renumber? Renumbering violates the "IDs are never reused" principle I'm establishing. Let me add a note: "D17 was never assigned; the number is retired." That's consistent with the new invariant. Good — shows attention to detail.

Hmm, actually in the M0 decisions doc, did I include D17? Looking at my message: D1..D16 then D18, D19, D20. Yes, D17 is missing. I'll record it as retired.

Now, new decisions:

D21 — Integer promotions (closes O1): C-exact; char/short promote to int (32-bit) before arithmetic; measured at M8.
D22 — `else if` spelling (closes O2).
D23 — Numeric literal syntax: decimal only; leading zeros are decimal (no octal); `0x`/`0X` diagnosed E0009; no suffixes; values parsed to 64 bits with E0007 on overflow.
D24 — Character and string literals: must close on the same line; `''` → E0003; escapes per D25; multi-character character constants are not diagnosed by the lexer (deferred to M4).
D25 — Escape sequences: supported set; `\x` takes one or two hex digits (divergence from C); unknown escapes → E0006; an escape contributes no bytes on error.
D26 — Comments: `//` and non-nesting `/* */`; unterminated block comment → E0008, consumes to EOF.
D27 — Diagnostic rendering and note policy.
D28 — Byte-based columns; bytes ≥ 0x80 are not identifier characters outside literals and comments (E0002).

Hmm, also: token dump format — document in docs/testing.md, reference from decisions? Let me add D29 — `--dump-tokens` output format (documented in docs/testing.md). Or just put it in testing.md. I'll put the format in docs/testing.md and mention it in decisions as part of D27? Let me add a short D29 pointing to testing.md. Hmm, decisions should hold decisions; the format is a decision. I'll add it briefly.

Let me limit to D21–D28 to keep it manageable, and put the dump format in testing.md.

Also update the Open questions table: mark O1, O2 closed.

Now docs/language.md updates. Sections to change: §3 Constants (rewrite), §11 Diagnostics (point to catalogue), maybe add a §2.0 Lexical structure (identifiers, comments). Let me provide the replacement for §3 and additions.

Given the volume, maybe I should provide full replacement files for language.md? It's long (~150 lines). Providing just the changed sections with clear "replace this section" markers is more readable. I'll do that.

Now, tests. Let me enumerate the test files to create:

tokens/empty: input.c-- (empty), flags, expect
tokens/simple: input.c--, flags, expect
tokens/keywords: input.c--, flags, expect
tokens/operators: input.c--, flags, expect
tokens/numbers: input.c--, flags, expect
tokens/comments: input.c--, flags, expect
tokens/literals: input.c--, flags, expect
tokens/escape-unknown: input.c--, flags, exit, expect.err.contains
tokens/unterminated-char: input.c--, flags, exit, expect.err  ← pinned format
tokens/unterminated-string: input.c--, flags, exit, expect.err.contains
tokens/unterminated-comment: input.c--, flags, exit, expect.err.contains
tokens/unexpected-character: input.c--, flags, exit, expect.err.contains
tokens/hex-literal: input.c--, flags, exit, expect.err.contains
tokens/number-overflow: input.c--, flags, exit, expect.err.contains
tokens/missing-file: flags, exit, expect.err.contains  (no input file!)
cli/stages: flags, expect.contains
cli/dump-tokens-no-input: flags, exit, expect.err.contains

Also update cli/help/expect.contains (add --dump-tokens).

Hmm, `tokens/missing-file` has no input.c-- — that's fine; flags references a nonexistent path.

Also: empty input file — git tracks empty files fine.

Wait, one issue: the harness's `expect` comparison uses `cmp -s "$actual" "$case_dir/expect"`. For `tokens/empty`, expect = "tokens: 1\n1:1 end-of-file\n". ✓

Another: for `tokens/operators` etc., the expect files must have no trailing whitespace issues. The EOF line has no spelling → line ends right after "end-of-file". ✓

Now, `tokens/numbers` input: `0 7 007 18446744073709551615` — I should double check the overflow test uses a value > 2^64-1: `18446744073709551616` = 2^64 ✓.

Hmm, also: should `tokens/numbers` include a value that fits exactly in 64 bits (18446744073709551615 = 2^64-1) ✓ — that's in the input. Good, it tests the boundary without error.

Now, one more thought on `--dump-tokens` and the `number` value: we don't print it. The `007` case documents that leading zeros are decimal. Good. Should we print the value to prove parsing? Not at M1.

Hmm, wait. There's a subtle issue with the `tokens/numbers` test: the input `0 7 007 18446744073709551615` — the last token is a 20-digit number; the dump prints the raw spelling, so it's fine.

Now let me also think about whether the harness needs changes beyond `@CASE@`. The `flags` substitution via sed: `sed "s|@CASE@|tests/${name}|g"`. If `flags` doesn't exist, skip. ✓

Also: should `@CASE@` be substituted in `expect` files? Not needed for M1 (I use contains for errors). Document that `@CASE@` works in `flags` only.

Hmm, actually it might be handy in expect files later. Keep it flags-only for now, documented.

Now, Makefile REQUIRED_SRC update:
```make
REQUIRED_SRC := src/main.cc \
                src/support/version.hh src/support/version.cc \
                src/support/source_manager.hh src/support/source_manager.cc \
                src/support/diagnostic.hh src/support/diagnostic.cc \
                src/support/diagnostic_ids.hh \
                src/lex/token.hh src/lex/token.cc \
                src/lex/lexer.hh src/lex/lexer.cc
```

Also: SOURCES wildcard `src/*.cc src/*/*.cc` picks up src/lex/*.cc and src/support/*.cc ✓.

Now, VS Code / compile_commands: new files are picked up automatically by the generator (it globs src/**/*.cc) ✓. Need to re-run `make compile-commands`.

Let me now also double-check the diagnostic rendering for a diagnostic with location.file == kNoFile: my emit prints `error E0001: cannot open input file '...'`. Wait, with my format: out = "" (no location) then += severity → "error", then " E0001: " → "error E0001: ", then message. So the line is `error E0001: cannot open input file 'path'`. Hmm, should there be a `cc--: ` program-name prefix for location-less diagnostics? GCC prints `cc1: error: ...`. Let me keep it simple: no prefix. Document the format in D27.

Hmm, but then the E0001 test's expect.err.contains = "E0001" ✓ regardless.

Now let me write out all the files. This is a lot of content; let me be organized and complete but not bloated. I'll group:

1. New source files (7): source_manager.hh/.cc, diagnostic.hh/.cc, diagnostic_ids.hh, token.hh/.cc, lexer.hh/.cc — that's 9 files actually.
2. Modified: main.cc, Makefile (REQUIRED_SRC), docs (decisions, language, testing), README.
3. New docs: diagnostics.md.
4. New tests + harness change.

Let me write them carefully now.

One more check on `Token::spelling` lifetime: string_view into SourceManager's buffer. SourceManager must outlive the tokens. In main, `sources` outlives `tokens` within the loop iteration ✓. Document in token.hh.

Also `Token::end` — used for spans; not printed by the dump. Fine.

Let me write the code with correct include guards and namespace cc.

Also: `constexpr bool IsDigit(char c)` in an anonymous namespace in lexer.cc — used in constexpr context? Just functions. Fine.

-Wshadow: in ScanNumber I have a local `value`, `overflow`, `digit` — no shadowing of members. In main.cc, `run` etc. Fine.

Let me double check `-Wconversion` on `static_cast<std::uint64_t>(Current() - '0')`: `Current() - '0'` is int; cast to uint64_t — if Current() < '0' it'd be huge, but we only call it when IsDigit. Fine.

`std::numeric_limits<std::uint64_t>::max()` needs <limits>.

Now, the `Diagnose` signature: `void Diagnose(const char* id, SourceLocation location, std::string message)`. Passing `kIdUnexpectedCharacter` (const char*) ✓.

diagnostic_ids.hh:
```cpp
#ifndef CC_SUPPORT_DIAGNOSTIC_IDS_HH
#define CC_SUPPORT_DIAGNOSTIC_IDS_HH

namespace cc {

// Catalogue IDs. See docs/diagnostics.md; IDs are never reused or renumbered.
constexpr const char* const kIdCannotOpenInputFile = "E0001";
constexpr const char* const kIdUnexpectedCharacter = "E0002";
constexpr const char* const kIdEmptyCharacterConstant = "E0003";
constexpr const char* const kIdUnterminatedCharacterConstant = "E0004";
constexpr const char* const kIdUnterminatedStringLiteral = "E0005";
constexpr const char* const kIdUnrecognizedEscapeSequence = "E0006";
constexpr const char* const kIdIntegerLiteralOverflow = "E0007";
constexpr const char* const kIdUnterminatedBlockComment = "E0008";
constexpr const char* const kIdHexIntegerLiteral = "E0009";

}  // namespace cc

#endif
```

Hmm, `constexpr const char* const` at namespace scope in a header: internal linkage, fine. But `-Wundefined-var-template`? No.

Now let me write the response. Structure:

- Brief note on the four decisions (recorded as Accepted; O11 still open → no SPDX).
- File list / tree addition.
- Files (grouped).
- Test cases.
- Docs updates.
- Verification + what to expect.
- Notes/known papercuts (kKindNames sync, D17 retired, @CASE@).
- Next: M2.

Given length constraints, I'll present files compactly with headers. Let me write it.

Actually, one concern: the response will be very long. That's inherent to the deliverable. I'll try to keep prose minimal and let the files speak.

Let me reconsider the `tokens/keywords` test: 16 keywords, one per line. But `true`/`false` are keywords per D2 ✓. Also should `void` be a keyword? Yes (language.md §2 has void for function return types). Include it.

Wait — is `void` in the language.md type table? Yes: "`void` | function return type only". ✓

Also, should the keyword list include anything else? The brief's structural elements: function declarations/calls, if/elseif/else, while, do-while, const, scopes. Plus for/break/continue (D5). Plus true/false. Plus char/short/int/long/void. That's 16. ✓

Now, `unsigned` is not a keyword (deferred) → lexes as an identifier. Should I test that? Could add to the keywords test... no, keep it clean. Maybe mention in the response that `unsigned` will lex as an identifier until O4 is revisited.

Let me write the final answer now. I'll include:

New files:
- src/support/source_manager.hh / .cc
- src/support/diagnostic.hh / .cc
- src/support/diagnostic_ids.hh
- src/lex/token.hh / .cc
- src/lex/lexer.hh / .cc
- src/main.cc (rewritten)
- docs/diagnostics.md (new)
- tests/...

Modified:
- Makefile (REQUIRED_SRC)
- docs/decisions.md (D17 retired note, D21–D28, open questions)
- docs/language.md (§3 rewrite, §11 pointer, new §2.1 lexical)
- docs/testing.md (@CASE@, categories)
- README.md (status)
- tests/harness/run.sh (@CASE@)
- tests/cli/help/expect.contains (+ --dump-tokens)

Let me write it all out. I need to be careful that the code compiles under the strict flags. Let me mentally compile the tricky bits once more.

source_manager.cc includes: <fstream>, <string>, <vector>, <cstddef>, <utility> (for move). Uses std::ifstream, std::streamsize, std::size_t.

```cpp
#include "support/source_manager.hh"

#include <cstddef>
#include <fstream>
#include <utility>

namespace cc {
namespace {
constexpr int kReadBufferSize = 4096;
}

FileId SourceManager::AddFile(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return kNoFile;
  FileData data;
  data.path = path;
  char buffer[kReadBufferSize];
  for (;;) {
    in.read(buffer, kReadBufferSize);
    const std::streamsize got = in.gcount();
    if (got > 0) data.text.append(buffer, static_cast<std::size_t>(got));
    if (got != kReadBufferSize) break;
  }
  ...
}
```
`in.read(buffer, kReadBufferSize)` — streamsize param; int → streamsize conversion is widening, fine (no -Wconversion issue since int→long is safe? -Wconversion warns about conversions that may alter value; int→streamsize (long) is value-preserving, GCC doesn't warn for int→long? Actually -Wconversion warns for conversions that change signedness or size... int→long is fine (no warning). long→size_t would warn (signedness change) — we use static_cast where needed. `got != kReadBufferSize` compares streamsize with int → fine.

`data.text.append(buffer, static_cast<std::size_t>(got))` ✓.

If the file can't be read (e.g. it's a directory), `in` may still open? Opening a directory with ifstream typically fails on Linux (or read fails). If `in` is good but read fails immediately, got could be -1 → loop breaks (got != 4096) → we'd register an empty file. Acceptable; document? Minor. Let me add `if (in.bad()) return kNoFile;` after the loop. Good.

Locate:
```cpp
SourceLocation SourceManager::Locate(FileId file, std::size_t offset) const {
  SourceLocation location;
  location.file = file;
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) return location;
  const FileData& data = files_[static_cast<std::size_t>(file)];
  if (offset > data.text.size()) offset = data.text.size();
  const auto it = std::upper_bound(data.line_starts.begin(), data.line_starts.end(), offset);
  const std::size_t index = static_cast<std::size_t>(it - data.line_starts.begin()) - 1;
  location.line = static_cast<int>(index) + 1;
  location.column = static_cast<int>(offset - data.line_starts[index]) + 1;
  location.offset = offset;
  return location;
}
```
`it - data.line_starts.begin()` is ptrdiff_t; cast to size_t; subtract 1 — since line_starts[0]==0 ≤ offset, the upper_bound result is at index ≥1, so ≥1-1=0 ✓. But if line_starts is empty (can't be; we always push 0) ✓.

Need <algorithm> for upper_bound.

`static_cast<int>(index) + 1` — index could exceed INT_MAX for huge files; ignore (document? no).

Text/Path:
```cpp
std::string_view SourceManager::Text(FileId file) const {
  if (file < 0 || static_cast<std::size_t>(file) >= files_.size()) return std::string_view();
  return std::string_view(files_[static_cast<std::size_t>(file)].text);
}
```
Converting `const std::string&` → string_view: implicit ✓.

Path similarly returns string_view.

diagnostic.cc:
```cpp
#include "support/diagnostic.hh"

#include <cstdio>
#include <string>

namespace cc {
namespace {
const char* SeverityName(Severity severity) {
  switch (severity) {
    case Severity::kNote: return "note";
    case Severity::kWarning: return "warning";
    case Severity::kError: return "error";
  }
  return "error";
}
}  // namespace

void DiagnosticEngine::report(const Diagnostic& diagnostic) {
  if (diagnostic.severity == Severity::kError) ++error_count_;
  else if (diagnostic.severity == Severity::kWarning) ++warning_count_;
  emit(diagnostic);
  for (const Diagnostic& note : diagnostic.notes) emit(note);
}

void DiagnosticEngine::emit(const Diagnostic& diagnostic) const {
  std::string out;
  if (diagnostic.location.file != kNoFile) {
    out.reserve(64);
    if (sources_ != nullptr) out += sources_->Path(diagnostic.location.file);
    else out += "-";
    out += ':';
    out += std::to_string(diagnostic.location.line);
    out += ':';
    out += std::to_string(diagnostic.location.column);
    out += ':';
    out += ' ';
  }
  out += SeverityName(diagnostic.severity);
  if (!diagnostic.id.empty()) { out += ' '; out += diagnostic.id; out += ": "; }
  out += diagnostic.message;
  out += '\n';
  std::fputs(out.c_str(), stderr);
}
```
-Wshadow: `emit` is a member; local `out` fine. Hmm, `SeverityName` in an anonymous namespace and a member function `emit` — no conflict.

`std::to_string(int)` ✓.

token.cc:
```cpp
#include "lex/token.hh"

#include <cstddef>
#include <string_view>

namespace cc {

namespace {
constexpr const char* const kKeywordNames[] = { ... };
const char* const kKindNames[] = { ... };
}

const char* TokenKindName(TokenKind kind) {
  const int index = static_cast<int>(kind);
  if (index < 0 || static_cast<std::size_t>(index) >= sizeof(kKindNames) / sizeof(kKindNames[0])) {
    return "?";
  }
  return kKindNames[index];
}

bool IsKeyword(std::string_view word) {
  for (const char* keyword : kKeywordNames) {
    if (word == keyword) return true;
  }
  return false;
}
}
```
Careful: the array name `kKeywordNames` for keywords vs `kKindNames` for token kinds — confusingly similar. Rename: `kKeywords[]` and `kTokenKindNames[]`. And expose TokenKindName using kTokenKindNames. Also maybe expose `KeywordCount`? Not needed.

Hmm, should the keyword list be exposed for --dump-tokens or later? M3 needs it. Keep it internal to token.cc for now; expose `IsKeyword`. Fine.

Also, `word == keyword` where word is string_view and keyword is const char*: `operator==(basic_string_view<char>, const char*)`? There's `template<class charT, class traits> bool operator==(basic_string_view<charT,traits>, basic_string_view<charT,traits>)` — the const char* converts implicitly to string_view (non-explicit ctor from const char*) ✓.

Now lexer.cc — let me finalize and check -Wconversion on `pos_ += 2` etc. size_t ✓.

`text_.substr(start, end - start)` ✓.

One thing: `Emit(TokenKind kind, std::size_t begin, std::size_t end, std::string_view spelling)` — the `end` param is used for Location(end). ✓

Now main.cc — let me write the whole thing.

Also: should `--dump-tokens` print a header per file when multiple inputs? Keep simple: one `tokens: N` header per file, in order. Document.

Let me write the response now. I'll aim for completeness but trim commentary.

Also I should mention: run `make compile-commands` after adding files (VS Code DoD).

Let me also double check the `cli/help` test update: add `--dump-tokens` to expect.contains.

And README milestone table: M1 done.

One more: docs/testing.md needs the `@CASE@` documentation and the new `tokens/` category row (it already lists tokens/ M1). Update the categories table: tokens/ "lexer" created M1 → now exists. And add the `@CASE@` note.

Also, the pinned-format test: `tokens/unterminated-char/expect.err` exact. Let me make sure the input is exactly `'a` (2 bytes, no trailing newline). Diagnostic: `tests/tokens/unterminated-char/input.c--:1:1: error E0004: unterminated character constant\n`.

Hmm wait — is the location 1:1? The opening quote is at offset 0 → line 1, column 1 ✓.

OK, writing the final answer. I'll keep the prose tight and organized with headers per file. Given the volume, I'll use compact formatting.

Let me make sure I note the known papercuts:
1. `kTokenKindNames` must stay in sync with `TokenKind` (no compile-time check; runtime bounds check + tests). Could add a static_assert if I add a sentinel... I decided against. Mention it.
2. D17 retired.
3. O11 (license) still open → no SPDX headers yet.
4. `unsigned` lexes as an identifier until O4 is revisited.
5. Multi-character character constants not diagnosed at M1 (deferred to M4).
6. `123abc` lexes as number+identifier; no diagnostic (candidate for M4).

Also mention: after M1, `--stages` shows lex done.

Let me write it.

Actually, regarding length: this is going to be a very long message. I'll try to be efficient: group small files, avoid repeating boilerplate explanations.

One more decision: should I include the `tests/tokens/...` input files' exact bytes? Yes, they're tiny. I'll show them in a table or as fenced blocks with the path as a header.

Let me write.

For the empty input file, note that it must be created as a 0-byte file.

Final check on harness sed substitution when `flags` contains `@CASE@` and the case name has no special chars ✓.

Also: the harness currently does `flags=$(cat "$case_dir/flags")` — command substitution strips trailing newlines ✓. I'll change to the sed version.

Write it.
