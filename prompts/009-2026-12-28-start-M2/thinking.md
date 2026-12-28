The user wants me to:
1. Document the license decision (O11 → D29: MIT-Modern-Variant)
2. Proceed to M2: preprocessor
3. Include SPDX headers on new files only (not retroactively)

Note: the attached LICENSE is the classic MIT text, not the MIT-Modern-Variant text. MIT-Modern-Variant (as in SPDX's identifier `MIT-Modern-Variant`) is a specific SPDX license ID. Let me think about this. SPDX has `MIT` and there's a newer "MIT-Modern-Variant" identifier? Actually, let me recall: SPDX License List has `MIT`, and there is a relatively new identifier... Hmm. Actually I'm not 100% sure `MIT-Modern-Variant` is a valid SPDX identifier. Let me think carefully.

The SPDX License List includes: 0BSD, MIT, Apache-2.0, etc. There was a recent addition of... I recall "MIT-Modern-Variant" isn't in the main SPDX license list as of my knowledge. Hmm, actually there might be. Let me think — there's `MIT`, `MIT-0` (MIT No Attribution), `MIT-CMU`, `MIT-open-group`... Actually I'm fairly confident about these SPDX identifiers related to MIT:
- `MIT`
- `MIT-0` (MIT No Attribution)
- `MIT-CMU`
- `MIT-open-group`

Hmm, "MIT-Modern-Variant" — I'm not certain. The user explicitly says "SPDX's `MIT-Modern-Variant`". I should be careful not to be pedantic but also accurate. Actually, I should probably note this gently: the license text they provided is the classic MIT text (with "All rights reserved" and the permission grant), and the SPDX identifier for that is typically `MIT`. If `MIT-Modern-Variant` is a valid SPDX identifier they've chosen, I should use it as they specified but flag the discrepancy for them to verify.

Actually, let me reconsider. I shouldn't be overly pedantic here. The user made a decision; I should record it. But there is a genuine factual point worth raising briefly: the attached text is the classic MIT wording, and the standard SPDX identifier for classic MIT text is `MIT`. If they want `MIT-Modern-Variant`, that's their call. I'll record D29 with the SPDX identifier as given, and add a one-line note flagging that the attached text matches the classic MIT wording, so they may want to double-check the SPDX identifier or adjust the LICENSE text. That's honest and helpful without being obstructive.

Hmm, but also — should I search? I don't have tools available here (no tools given in this conversation). I'll just note it briefly.

Now, the main work: M2 — preprocessor.

Scope from the brief:
- `#include` directives
- flag `#define` directives, plus `#ifdef`, `#ifndef`, `#endif` for conditional inclusion
- No macro expansion (no `#define` for macros), no `#if` expressions

From my M0/M1 docs:
- D-something: preprocessor scope. language.md §10 says: `#include "file"` and `#include <file>` with documented search path; `#define NAME` (flag only) and `#undef NAME`; `#ifdef`, `#ifndef`, `#else`, `#endif`. Out of scope: object-like macro expansion, `#if` expressions, line markers, multi-line inclusion.

Wait — language.md said `#ifdef`, `#ifndef`, `#else`, `#endif` but the original brief said `#ifdef`, `#ifndef`, `#endif`. I added `#else` in M0/M1 docs. The brief listed: "Support "flag" `#define` directives as well as the `#ifdef`, `#ifndef`, and `#endif` directives for conditional inclusion." I documented `#else` too. I should keep `#else` since I documented it and it's natural — but I should flag it as a scope addition (D-something) or just note it. Actually in M0's language.md I wrote `#ifdef`, `#ifndef`, `#else`, `#endif`. So it's already documented. Good, I'll include `#else` and record it as a deliberate superset in the decision record.

Now the architecture. Key design questions for M2:

1. **Where does the preprocessor sit?** Pipeline: source → pre → lex → ... In M1 the lexer reads directly from SourceManager. For M2, the preprocessor needs to:
   - Process `#include` by reading other files (via SourceManager)
   - Track `#define` flags
   - Handle conditional compilation
   - Provide line markers so diagnostics point at the right file:line

2. **Key insight / architecture decision**: The cleanest approach for a C-like preprocessor with `#include` and conditional blocks, *without* macro expansion, is a **stream/filter** approach: the preprocessor produces a token stream (or a "processed text" stream) that the lexer consumes. Two options:

   a) **Text-level preprocessing**: preprocessor rewrites the source text into a single buffer with line markers, then the lexer lexes it. This is what real C preprocessors do (they emit text). But we don't have `#line` support yet... Actually we could implement line markers internally in SourceManager.

   b) **Token-level filtering**: the preprocessor sits between the lexer and everything downstream, consuming tokens and emitting filtered tokens. This requires the lexer to be driven token-by-token rather than "lex the whole file".

   Option (b) is cleaner and avoids text rewriting, but it means the lexer must expose a single-token API. In M1 I made `LexAll()` return the whole vector. For M2 I need to refactor the lexer to support incremental/lazy token production, or at least lex file-by-file.

   Hmm. Actually, there's a subtlety: directives like `#include` and `#ifdef` are line-oriented, and the `#` is not a token in C--. So the preprocessor must see `#` at the start of a line. If the lexer just produces tokens, `#` would be E0002 "unexpected character". So the preprocessor needs to intercept lines starting with `#` *before* the lexer sees them, or the lexer needs to produce a "hash/pound" token.

   Real C preprocessors work on text. Given we have no macro expansion, the preprocessor is essentially:
   - Read a file
   - Scan line by line for directives
   - For `#include`, recursively process the included file and splice its tokens in
   - For conditionals, track whether we're in a "taking" branch
   - Emit the surviving tokens

   The simplest correct architecture that fits the existing code: **the preprocessor produces a token stream by recursively processing files, and it needs to detect directives at line starts.** To detect directives, it needs to know whether a `#` is at the beginning of a line (ignoring whitespace). The lexer already tracks whitespace/comments.

   Design decision: I'll introduce a **token source / pull-based lexer** so the preprocessor can pull tokens and intercept `#`-led lines. Actually, that's a significant refactor. Let me think about what's minimal but correct and doesn't paint us into a corner.

   Alternative simpler design: **Preprocessor operates on the token stream produced by the lexer, file by file.**
   - `Preprocessor::ProcessFile(path)`:
     - Read file into SourceManager → FileId
     - Lex the whole file → vector<Token>
     - Walk tokens; when we see a "pound" token at line start, handle directive
   - This requires the lexer to emit a `kPound`/`kHash` token instead of E0002 for `#`.

   But then "line start" detection: a directive is a `#` that is the first non-whitespace, non-comment thing on a line. The token stream doesn't tell us about whitespace directly, but we have line/column info. A `#` token at column 1 is a directive start; `#` after whitespace on the same line as the previous token... hmm, we need "first token on the line". Since tokens carry line numbers, we can say: a `#` token is a directive if it is the first token emitted on its line. That's a clean rule and matches C (where `#` must be the first non-whitespace character, comments allowed before it in C99... actually C allows comments before `#`).

   Hmm, but there's a problem: if the lexer reports E0002 for `#` and skips it, we lose it. So the lexer must produce a token for `#`. Let me add `TokenKind::kPound` (or `kHash`). Then the preprocessor interprets it. And if the preprocessor sees a `kPound` that is NOT at line start, or is not a recognized directive, it diagnoses.

   But wait — there's a deeper problem. If the lexer lexes the whole file up front, then a directive line like `#include "foo.h"` would have its *contents* lexed as tokens too (the string literal `"foo.h"` becomes a token). That's fine — the preprocessor just ignores/handles them. But what about a directive line containing something the lexer chokes on? E.g. `#ifdef FOO` — `FOO` lexes as identifier, fine. `#include <stdio.h>` — `<`, `stdio`, `.`, `h`, `>` — the `.` would be E0002 unexpected character! Because `.` is not in our operator set.

   Hmm. That's a real problem. In C, `#include <stdio.h>` works because the preprocessor handles it textually before the compiler proper sees it.

   So: lexing the whole file up front and then preprocessing doesn't work for `#include <...>` with dots. Options:

   - (i) Preprocessor works on raw text lines, strips directive lines, then hands surviving text to the lexer. This is the classic approach and avoids the problem entirely.
   - (ii) Add `.` as a token kind. But `.` isn't in the C-- operator set (no `->`, no member access). Adding it just for includes is wrong.
   - (iii) Lexer has a "raw line mode" callback so the preprocessor can consume directive lines before the lexer sees them.

   Option (i) — text-level preprocessing — is the honest one. The preprocessor reads a file as text, identifies directive lines, handles them, and produces a *filtered text buffer* which is then lexed. Since we have no macro expansion, the filtering is: drop lines that are directives (but handle `#include` by splicing in another file's processed text, and handle conditionals by dropping ranges).

   But then line markers: if we drop lines, the line numbers shift. We need SourceManager to support line markers / virtual files. Hmm, this is getting complex. Let me think about what's actually needed and what's over-engineering.

   Actually, let me reconsider. A cleaner model that handles everything:

   **The preprocessor produces a token stream by processing files recursively, and directive lines are consumed as *text* by the preprocessor before the lexer sees them.** To do that, the preprocessor needs the lexer to be pull-based OR needs to pre-scan.

   Let me go with a design where the preprocessor owns the file reading and directive scanning at the *text* level, and produces a "processed unit" per file that the lexer then lexes. Specifically:

   - `Preprocessor` has a notion of the current "input" being a text buffer with an associated FileId in SourceManager.
   - For each file: read text, scan for directives line by line, and build an *output text buffer* consisting of the surviving source text (with directives removed/replaced).
   - Conditional compilation drops whole line ranges.
   - `#include` splices in the processed text of the included file, with a marker so diagnostics can map back.

   The line-marker problem: if we drop a line, subsequent line numbers in that buffer shift. Diagnostics would report wrong line numbers. To fix properly we need line markers (`#line`-style) which language.md says are out of scope for v1 preprocessor... but that's about *user-facing* `#line` directives, not internal bookkeeping.

   Hmm. This is getting heavy. Let me step back and think about what's the right *scope* for M2 and what design keeps us honest.

   Given the brief: "Support `#include` directives; Support flag `#define` directives as well as `#ifdef`, `#ifndef`, `#endif`". And language.md: no `#if` expressions, no line markers, no multi-line inclusion.

   A pragmatic, correct-for-our-scope design:

   **Token-stream preprocessing with a pull-based lexer.** The lexer gains an incremental API (`NextToken()` returning tokens one at a time, or a callback). The preprocessor pulls tokens; when it encounters a `kPound` token that begins a line, it switches to "directive mode" and consumes the rest of the line as *raw text* from the source (using SourceManager's text + the token's offset) rather than as tokens.

   Wait, but the lexer already lexed... no, if the lexer is pull-based, the preprocessor controls when tokens are produced. When the preprocessor sees `#` at line start, it can tell the lexer "skip to end of line" — but the lexer would still have to lex that line's contents, hitting `.` → E0002.

   Unless: the preprocessor tells the lexer to *suppress diagnostics* for a region, or the lexer has a mode where it returns raw text.

   Cleanest: **the preprocessor works on text, and the lexer works on text.** The preprocessor's job is to produce the *effective text* of the translation unit. Since we have no macro expansion, the effective text is just: the original text with (a) directive lines removed or replaced, (b) `#include` replaced by the included file's effective text, (c) conditionally-compiled-out regions removed.

   And for line numbers: rather than rewriting text and losing line correspondence, I'll have the preprocessor produce a **list of (FileId, line-range) segments** — i.e., the translation unit is a sequence of spans, each span being a contiguous line range of a real file. Then:
   - Diagnostics map through spans.
   - "Line numbers" in diagnostics are real line numbers in the real file.
   - Removal of conditionally-compiled-out code is just omitting spans, not shifting anything.

   This is elegant and avoids text rewriting entirely! The preprocessor doesn't produce text; it produces a **spans model**. The lexer then lexes spans in order.

   But hold on — does the lexer need to lex span-by-span? Yes, and that's fine: `Preprocessor` produces `std::vector<Span>` where `Span = {FileId file, size_t first_line, size_t last_line}` (or byte offsets). Then the driver lexes each span and concatenates token streams.

   Hmm, but there's still the `#include <stdio.h>` problem: the *directive line itself* contains `<stdio.h>` which the lexer would never see because we omit that span. Right! Since directive lines are omitted from the spans, the lexer never lexes them.

   And `#define FLAG` lines are omitted too. And `#ifdef`/`#endif` lines are omitted. So the lexer only ever sees surviving source text. That solves the `.` problem completely.

   Now: how does the preprocessor know which lines are directives without lexing? It scans text line by line: a line whose first non-whitespace character is `#` is a directive line. That's the rule. Simple, textual, correct for our scope. Comments before `#` on the same line — in C, `//` comment then `#define` is allowed. Do we support that? language.md doesn't say. I'll define: a directive is a line whose first non-whitespace, non-comment content begins with `#`. Hmm, that requires comment handling in the preprocessor. Simpler rule for v1: **a directive line is one whose first non-whitespace character is `#`**. If someone writes `// foo` then `#define` on the same line, that's not a directive. Document it. Actually even simpler and safer: first non-whitespace character is `#`. Let me document that as a decision.

   But wait: what about a line like `int x; // #include`? First non-whitespace is `i`, not `#`. Fine. What about a line inside a block comment that starts with `#`? E.g.
   ```
   /*
   #include "foo"
   */
   ```
   Textually, the preprocessor would treat `#include "foo"` as a directive! That's wrong. Real C preprocessors handle this because they tokenize comments first. Hmm.

   This is a real correctness issue with pure-text directive scanning. Options:
   - Use the lexer to identify comments and skip them. But the lexer lexes spans...
   - Accept the limitation and document it: "a line whose first non-whitespace character is `#` is treated as a directive, even inside a block comment." That's bad — it would silently break code with commented-out directives.

   Hmm, actually how bad is it? If someone comments out a `#include` inside a block comment, our preprocessor would *process* it (include the file). That's a real bug but an edge case. C's rule is that `#` must be the first character on the line *after whitespace and comments*.

   Let me think about the cleanest fix that doesn't blow up scope.

   Option: **Two-pass over each file.** Pass 1 (the lexer, in a "directive-scan" mode) tokenizes the file and tells the preprocessor which byte ranges are comments. Too complex for M2.

   Option: **Let the preprocessor do a lightweight comment scan** while scanning lines: track `/* */` state across lines and `//` to end of line. This is ~30 lines of code and handles the common cases. It's textual but comment-aware. I think this is the right call — it's a small, well-contained piece of logic and it makes the directive rule correct.

   Actually, here's a cleaner framing: the preprocessor scans each line and maintains a small state machine for block comments. For each line it computes: the offset of the first non-whitespace, non-comment character. If that's `#`, it's a directive. This is genuinely simple and correct enough.

   Hmm, but there's another wrinkle: a `//` comment inside a string literal, or a `/*` inside a string. E.g. `char *s = "/*";`. The preprocessor's comment scanner would think a block comment started. Ugh. Textual scanning of C source without tokenizing is fundamentally leaky.

   OK. Let me reconsider the architecture once more. What if the **lexer** is the thing that understands comments and strings (it does!), and the preprocessor consumes *tokens* but can request "raw text for the rest of this line"?

   Design: The lexer gets a mode where, upon encountering `#` at the start of a line (i.e., first token on the line), it emits a `kPound` token and then the *preprocessor* takes over for the rest of the line. But the lexer would still lex `<stdio.h>` and hit `.`.

   Unless the lexer, when in "directive" mode, emits raw text instead of tokens. I could add: the lexer has a callback/mode `SetDirectiveMode(bool)` where instead of producing tokens it produces raw line text. That's a small addition and it's *correct* because the lexer already handles comments and strings properly.

   Hmm, but "first token on the line" — the lexer knows this because it tracks the previous token's line. And the lexer already suppresses... no, the lexer doesn't suppress `.`; it reports E0002.

   Let me simplify: **the lexer gains a `kPound` token kind**, and when it emits `kPound` it also records that we're at a directive. Then the preprocessor, seeing `kPound`, needs the rest of the line. It can get it from SourceManager's text using the token's byte offset: read from `offset` to the end of line. That works! The SourceManager has the text; the preprocessor can slice it.

   But the lexer would have *already* reported E0002 for `.` in `<stdio.h>` by the time the preprocessor sees the token... no wait, if the lexer is producing the whole token vector up front (as in M1's `LexAll`), then yes, all diagnostics fire during `LexAll`, before the preprocessor sees anything.

   So for this to work, the lexer must be **pull-based / incremental**: produce one token at a time (or in chunks), and the preprocessor drives it. When the preprocessor sees `kPound`, it stops pulling tokens and reads the rest of the line as text from SourceManager.

   That's a clean design:
   - Lexer: incremental, `bool NextToken(Token*)` or a callback-based `Lex(Token&)`. Keep `LexAll()` as a convenience wrapper for M1 tests? Or refactor M1 tests. The M1 tests use `--dump-tokens` on a whole file; that still works if the driver pulls all tokens.
   - Preprocessor: drives the lexer, interprets directives, handles `#include` recursively, handles conditionals, produces spans or a token stream.

   Hmm, but "the preprocessor reads the rest of the line as text" requires knowing the line end, which requires... the text. SourceManager has it. Fine.

   But there's still the problem: when the preprocessor sees `kPound`, the lexer has already emitted `kPound` and is positioned right after it. The preprocessor then needs to skip to end of line in the *lexer's* cursor. So the lexer needs a "skip to end of line" operation. That's fine — add `Lexer::SkipToEndOfLine()`.

   Wait, but what about the tokens the lexer produces *after* the directive? If the directive is `#include <stdio.h>`, the lexer would produce `kPound`, then... the preprocessor calls `SkipToEndOfLine()` on the lexer, so the lexer never lexes `<stdio.h>`.

   But hold on — does the lexer produce `kPound` and then the preprocessor skips? Yes. And the lexer's E0002 for `.` never fires because we skipped.

   This works and keeps the lexer's correctness (comments, strings) intact. The preprocessor handles directives textually using SourceManager, and the lexer handles everything else correctly.

   Hmm, but is this over-engineering for M2? Let me weigh. The alternative (pure text preprocessing) is simpler to write but has the comment-inside-block-comment and string-literal-contains-`/*` bugs. The incremental-lexer design is more correct and not much more work. Given the project's emphasis on correctness and testability, I'll go with the incremental lexer.

   Actually wait. Let me reconsider once more. There's an even simpler framing that avoids incremental lexer complexity:

   **The preprocessor produces spans; the lexer lexes spans.** The preprocessor scans text to find directive lines. The comment-inside-string problem: a string containing `/*`. Textual scanning would mis-handle. But how likely is that in test code? It's a real bug though.

   Hmm, I keep going back and forth. Let me just decide based on: what does the project value? The docs emphasize correctness, decision records, tests. A textual preprocessor with known-leaky comment scanning would need a decision record documenting the limitation, and would bite later. The incremental lexer is the honest design.

   But the incremental lexer is a refactor of M1 code. The user said "Don't go back to existing files just to add the SPDX headers" — that's about SPDX headers specifically, not about refactoring. Refactoring the lexer for M2 is legitimate. But it does mean changing M1 files (`lexer.hh`, `lexer.cc`, `main.cc`). I should be explicit about that and keep the M1 tests passing.

   Hmm, actually, let me reconsider scope discipline. The user has been pushing back on me doing too much / getting things wrong. M2 is "preprocessor". A big lexer refactor is risk. Let me think about the *minimal* design that is correct for the documented scope.

   Minimal correct design:
   - Preprocessor scans text line-by-line to find directives, with a comment state machine that is *string-aware* (track whether inside a string literal). That's a tiny amount of extra state: a bool `in_string` and the quote char. Actually tracking strings requires handling escapes too. ~20 lines.

   Hmm, that's basically reimplementing a mini-lexer in the preprocessor. Duplicated logic = bug farm.

   OK here's my decision: **incremental (pull-based) lexer, preprocessor drives it.** This is the right architecture, it's not much code, it keeps a single source of truth for "what is a comment / what is a string", and it makes M3 (parser) easier because the parser will also want a token stream.

   Actually hold on. Let me reconsider ONE more time, because there's a subtlety that makes the pull-based design clearly right: in M3 the parser needs tokens. If the preprocessor produces a token vector, the parser consumes it. If the preprocessor produces spans, the lexer produces tokens per span. Either works. The pull-based lexer is needed regardless for the directive-skipping to work cleanly.

   Let me now also think: does the preprocessor need to produce a *token stream* or *spans*?
   - Token stream: preprocessor pulls tokens from lexer(s), filters, concatenates. Diagnostics about "unexpected #endif" etc. Simple. But token stream loses the "line" concept for output... no, tokens carry SourceLocation with real file+line, so diagnostics are fine.
   - Spans: preprocessor decides which line ranges survive; lexer lexes them.

   Token stream is simpler and directly what M3 wants. Go with token stream.

   So: `Preprocessor` produces `std::vector<Token>`. It drives `Lexer` instances. For `#include`, it creates a new Lexer for the included file (via SourceManager) and pulls its tokens, splicing them in.

   Now, directive handling in detail:

   - `#include "file"` — search current file's directory first, then `-I` paths. M2 scope: should I add `-I`? language.md says "with a documented search path". The brief says `#include` directives. Let me support `"file"` (quoted, relative to including file) and `<file>` (angle, system/include paths). For M2, search paths: current file's directory, then any `-I` dirs. Should I add `-I` CLI option in M2? That's a new CLI surface. I think yes, minimally: `-I dir`, repeatable. And document it. Hmm, but adding CLI options means updating usage text and tests. That's fine, it's small.

     Actually, let me check: does the brief mention include search paths? "Support `#include` directives". language.md §10 says "`#include "file"` and `#include <file>` with a documented search path." So I need to define the search path. I'll define: quoted → directory of the including file, then `-I` paths; angle → `-I` paths only (no current-directory). And add `-I` in M2. Also maybe `--include-dir`? Keep `-I` for familiarity. Hmm, but the existing CLI rejects anything starting with `-` as unknown option, so I need to handle `-I`. And `-I` with a separate argument vs `-Idir`. I'll support both `-I dir` and `-Idir`.

   - `#define NAME` — flag. `#undef NAME`.
   - `#ifdef NAME`, `#ifndef NAME`, `#else`, `#endif`.

   Diagnostics needed (new IDs):
   - E0010: unknown directive (e.g. `#pragma`, `#if`) — hmm, should unknown directives be an error? In C, unknown directives are a warning/error. For our scope: `#if`, `#pragma`, `#error` are not supported → error "unsupported preprocessor directive". Let me make it E0010 "unsupported preprocessor directive".
   - E0011: `#endif` without matching `#if`/`#ifdef`/`#ifndef`
   - E0012: unterminated conditional block at end of file (missing `#endif`)
   - E0013: `#include` malformed (expected a header-name)
   - E0014: cannot open include file
   - E0015: `#define` with arguments / macro-like define not supported → "macro-like #define is not supported in v1"? Hmm. `#define NAME(x)` — should we diagnose? The brief says flag defines only. If someone writes `#define MAX(a,b) ...`, we should diagnose rather than silently treat `MAX` as a flag. Let me add E0015: "macro-like #define is not supported in v1".
   - W0001 was reserved for M4 (use before declaration). Keep reserved.
   - Maybe W0002: `#include` of a file that defines nothing? No, over-engineering.
   - What about redefinition of a flag define? `#define FOO` twice — harmless. Skip.
   - `#undef` of an undefined flag — harmless in C. Skip (or note).

   Also: what about `#` not at line start → E0002 already covers it (unexpected character)? No — `#` would now be `kPound` token. So a `#` in the middle of a line, e.g. `int x = 1; # ifdef FOO`, should be diagnosed. Let me add: E0016 "# is not valid outside a directive at the start of a line"? Or reuse E0002 "unexpected character". Hmm, reusing E0002 is fine and avoids ID sprawl. But the message "unexpected character" for `#` is a bit opaque. Let me add a dedicated ID: E0016 "stray '#' is not a directive (directives must start a line)". Hmm. Actually, I think it's cleaner to diagnose `#` not at line start as E0002 unexpected character, since the lexer already does that for unknown chars and `#` is not part of C-- syntax. But the lexer producing `kPound` means it won't hit its default case. So the *preprocessor* must diagnose it. Let me give it its own ID for clarity: E0016.

   Hmm, wait. Let me reconsider: should the lexer produce `kPound` at all, or should the lexer itself decide? The lexer produces tokens; `#` is not a C-- token. If the lexer produces `kPound`, then `--dump-tokens` shows `pound` tokens for directives, which is actually useful for testing. And the preprocessor interprets them. But then a stray `#` produces a `kPound` token that the preprocessor must reject. Fine.

   Alternatively the lexer could diagnose `#` directly as E0002 and never produce a token — but then the preprocessor can't see directives at all. No, the lexer must produce `kPound` so the preprocessor can act.

   Hmm, but actually: if the lexer produces `kPound` for every `#`, and the preprocessor consumes directive lines, then `--dump-tokens` on a file with directives would show... what? The preprocessor filters, so the dump shows the post-preprocessor token stream. That's the right thing for `--dump-tokens` to show (it's "the tokens the compiler sees"). But it might be confusing. Let me think: in M1, `--dump-tokens` showed raw lexer output. In M2, should it show preprocessed tokens? I think yes — that's more useful, and it's what "the token stream" means downstream. But then the M1 tests that feed files with `#`... there are none. OK.

   Hmm, but there's a question: should `--dump-tokens` show the *preprocessed* stream or the *raw* stream? For testing the preprocessor, showing the preprocessed stream is exactly what we want (it proves the right lines survived). I'll make `--dump-tokens` run the preprocessor. And document it.

   Wait, but that changes M1 semantics. The M1 tests use files without directives, so they're unaffected. Good.

   Now: **line/column reporting for directives.** When the preprocessor is reading a directive line, diagnostics should point at the directive. Since the preprocessor knows the byte offset of `#`, it can call `SourceManager::Locate`. Good.

   **Conditional compilation and the "taking" state.** Standard stack-based: for each conditional, push {taken: bool, any_taken: bool}. `#ifdef FOO`: taken = (FOO defined). `#ifndef FOO`: taken = !defined. `#else`: taken = !taken (only if no earlier branch taken... in C, `#else` after `#elif` — we have no `#elif`, so simple). `#endif`: pop.

   For our scope: `#ifdef`/`#ifndef`/`#else`/`#endif`. Nesting allowed. Mismatched → E0011/E0012.

   Important: even in a non-taking branch, we must still *scan* for nested conditionals to balance them, and we must still diagnose errors in skipped blocks? In C, diagnostics in skipped blocks are suppressed. For our scope: when a block is skipped, we should not lex/emit its tokens, but we must still track conditional nesting. Do we diagnose things inside skipped blocks (e.g. an unterminated string)? C says no. I'll suppress lexer diagnostics inside skipped blocks — that requires the lexer to have a "suppress diagnostics" mode, or the preprocessor to not pull tokens from skipped regions. But we can't "not pull" because we need to find the matching `#endif`. Hmm.

   Approach: when skipping, the preprocessor still pulls tokens (to find directive structure) but tells the lexer to suppress diagnostics. Add `Lexer::SetDiagnosticSuppression(bool)` or a flag. Hmm, that's more API. Alternative: the preprocessor, when skipping, scans *textually* for `#ifdef`/`#endif` lines... but that reintroduces textual scanning.

   Cleaner: add a `bool suppress_diagnostics` to the Lexer, settable. Or: the Lexer's Diagnose() goes through the DiagnosticEngine, and the preprocessor can set a "muted" flag on the engine. Hmm.

   Simplest: `Lexer` gains `void set_muted(bool)`. When muted, Diagnose() is a no-op. The preprocessor mutes while skipping. But careful: the lexer must still produce tokens for directive structure (we need `kPound` and the directive name). Yes, tokens still flow; only diagnostics are muted.

   Hmm, is muting the right call? In C, GCC does suppress most diagnostics in skipped blocks but still errors on some things. For our scope, suppressing lexer diagnostics in skipped blocks is reasonable and matches expectations. Document it.

   Actually, hold on. There's a subtlety: if we mute, then a file with a genuinely broken string inside a skipped block produces no diagnostic. That's correct C behavior. Fine.

   But also: what about *semantic* diagnostics in skipped blocks? Out of scope for M2 (no M4 yet).

   OK. Let me also think about `#include` recursion: included files are separate Lexer instances over separate SourceManager entries. Conditional state (`#ifdef`) is per-translation-unit, not per-file — in C, macros/flags are global across includes. So the flag table is shared. Yes: `#define` in an included file affects the includer afterwards. Document.

   Include guards: the classic `#ifndef FOO / #define FOO / #endif` pattern must work. It will, since flags are global and conditionals are balanced.

   **Include cycles**: `#include` of a file that includes itself. Without include guards, infinite recursion. Need a depth limit or cycle detection. Let me add: max include depth (e.g. 200) → E0017 "maximum include depth exceeded"? Or detect actual cycles (same file appearing on the stack) → E0018. Hmm. Real C has implementation limits. For our scope: track the stack of open FileIds; if a file is already on the stack, diagnose E0017 "circular #include". That's a nice, testable diagnostic. But careful: a file could legitimately be included twice from different branches (not circular). Only a true cycle (same file already open) is circular. So: check if FileId is already in the open-includes stack → E0017.

   Hmm, but with include guards, a file included twice is fine (second time the guard is defined, content skipped). With cycle detection by FileId-on-stack, `a.h` including `b.h` including `a.h` → diagnosed. Good.

   Let me add E0017: "circular #include".

   **Now the token stream and `--dump-tokens`.** The driver calls the preprocessor, gets tokens, dumps. Exit code from `diagnostics.any_errors()`.

   **Search paths / `-I`.** Add to CLI. Test with a temp dir? Test cases can create files under `tests/pre/`. Include search: for `<...>`, search `-I` paths. Test: `tests/pre/include-angle/input.c--` with `#include <flag.h>` and `-I tests/pre/include-angle`. Hmm, the `flags` file would need `-I @CASE@`. The `@CASE@` substitution handles that.

   Hmm, wait. Should `#include <...>` also search the current file's directory? In C, `<...>` searches system paths only. I'll define: `<...>` searches `-I` paths only; `"..."` searches the including file's directory first, then `-I` paths. Document.

   **What about the "current file's directory" for the first (main) file?** If the driver is given `tests/pre/foo/input.c--`, the directory is `tests/pre/foo`. Fine.

   Now let me think about what files M2 creates/changes:

   New:
   - `src/pre/preprocessor.hh`, `src/pre/preprocessor.cc`
   - `src/pre/flag_table.hh`? Maybe fold into preprocessor. Let me keep it simple: a `std::map<std::string, ...>` or `std::set<std::string>` inside the preprocessor. Actually a small `FlagTable` could be its own unit for testability, but let's not over-split. I'll put flags in the preprocessor but expose `IsDefined(name)` for future use? Hmm, M4 might want it. Keep internal.
   - `src/support/directive.hh`? No.
   - `tests/pre/*` cases.

   Modified:
   - `src/lex/token.hh` — add `kPound`? Hmm. Actually, does the token model need `kPound`? The preprocessor needs to see `#`. If the lexer produces `kPound`, then yes. But then `--dump-tokens` for a non-directive `#`... the preprocessor diagnoses and drops it.

     Hmm, alternative: the lexer, upon seeing `#`, doesn't produce a token but instead notifies the preprocessor via a callback. That's more coupling. `kPound` token is simpler and testable. Add it.

     But wait: adding `kPound` to `TokenKind` shifts all subsequent enum values and the `kTokenKindNames` array. That's fine as long as I update both. The names array is indexed by kind, so inserting `kPound` after `kEndOfFile`... hmm, ordering. Let me append `kPound` at the *end* of the enum to avoid renumbering? But logically it belongs with punctuation. The enum order is "part of the --dump-tokens output" per the header comment — but the output uses *names*, not numbers, so renumbering is invisible. Still, appending is safer and I noted "append, never reorder". Let me append `kPound` at the end of the enum and the names array. Hmm, but then the names array must also append. Fine.

     Actually, wait. Is `kPound` even the right name? In C it's `#`. Let me call it `kPound` / name `"pound"`. Hmm, or `kHash`. C-- is C-like; `#` is often called "pound" or "hash". I'll use `kPound` / `"pound"`. Hmm, actually for a language where `#` only appears in directives, maybe the token should be `kDirectiveStart`? No, keep it lexical: `kPound`.

   - `src/lex/lexer.hh` / `.cc` — add incremental API (`NextToken`), `kPound` handling, muting, skip-to-end-of-line.
   - `src/main.cc` — wire preprocessor, `-I`, usage text.
   - `src/support/diagnostic_ids.hh` — new IDs.
   - `docs/diagnostics.md` — new rows.
   - `docs/decisions.md` — D29 (license), D30+ (preprocessor decisions).
   - `docs/language.md` — §10 preprocessor details.
   - `docs/testing.md` — maybe.
   - `README.md` — M2 done.
   - `Makefile` — REQUIRED_SRC.
   - `.gitignore`? No.
   - `LICENSE` — the user has it; I don't create it. But I should reference SPDX in new files.

   SPDX header format: `// SPDX-License-Identifier: MIT-Modern-Variant`. The user said MIT-Modern-Variant. I'll use that in new files and note the discrepancy gently.

   Hmm, actually — should I use `MIT-Modern-Variant` or `MIT`? The user explicitly said "SPDX's `MIT-Modern-Variant`". I'll use what they said. But I should flag: the attached LICENSE text is the classic MIT wording; the SPDX identifier that matches that text is normally `MIT`. If they intend `MIT-Modern-Variant`, they may want to update the LICENSE text, or vice versa. I'll note it in one sentence and move on. Actually, let me be careful not to be preachy. One short note.

   Also: the LICENSE has "Copyright © 2026 Edurne Pascual Saez. All rights reserved." — that's fine.

   Now, let me think about how much code to write. This is a big response. The user has been receptive to large detailed responses but has also hit bugs from my over-generation. Let me be careful and precise, and keep the code correct.

   Let me now actually design the incremental lexer API.

   ```cpp
   // lexer.hh
   class Lexer {
    public:
     Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);
     // Pull-based interface used by the preprocessor.
     bool Next(Token* out);          // false at end of input; always emits exactly one kEndOfFile
     void SetMuted(bool muted);      // suppress diagnostics (used while skipping a conditional block)
     void SkipToEndOfLine();          // used after a directive's '#'
     std::vector<Token> LexAll();    // convenience: pull until EOF
    private:
     ...
   };
   ```

   Hmm, `Next(Token*)` returning bool, with the last token being `kEndOfFile`. Then `Next` returns true for EOF and false after? Or returns false when done and the EOF token is produced by `LexAll`? Let me define: `Next` returns true while there are tokens including the final EOF token; returns false once the EOF token has been delivered. Hmm, simpler: `Next(Token*)` returns true if a token was produced; the final produced token is always `kEndOfFile`; after that it returns false forever.

   The preprocessor drives: pull tokens; when it sees `kPound` at a line start, handle the directive.

   Wait — "at a line start". The preprocessor needs to know if the `kPound` is the first token on its line. The token carries `begin.line` and `begin.column`. Rule: `kPound` is a directive iff it is the first token on its line AND the only thing before it on that line was whitespace/comments. Hmm, the "first token on the line" check: track the previous token's end line. If `pound.begin.line != previous_token.end.line`, it's a line start. But comments before `#` on the same line: `// foo` then newline then `#define` — the `//` comment isn't a token, so the `#define` is the first token on its line. Good. And `/* c */ #define FOO` on one line — the `#` is on the same line as the comment but is it the first *token*? Yes (comments produce no tokens). But in C, that's a directive (comment then `#`). Our rule "first token on the line" would treat it as a directive. Is that OK? C says yes, a comment before `#` is allowed. So our rule is actually *more* permissive in a harmless way. But what about `int x; #define FOO` on one line? First token is `int`, so `#` is not first → diagnosed. Good.

   Hmm, but there's a subtlety: what if a line is `  #define FOO` (leading whitespace)? First token on line is `#define`'s `#`... wait, `#define` starts with `#`. The token is `kPound`. Is it the first token on the line? Yes. Good.

   What about a `#` inside a string or char literal? `"#"` → the lexer produces `kStringLiteral`, not `kPound`. Good, no issue.

   What about `#` as the first token but the line is inside a block comment? `/*\n#define FOO\n*/` — the lexer treats `#define FOO` as... the lexer's SkipTrivia handles block comments, so `#define` inside a block comment would be skipped as comment text! Wait, does the M1 lexer skip block comments entirely? Yes, `ScanBlockComment` consumes to `*/`. So tokens inside a block comment are never produced. So `#define` inside a block comment produces no `kPound` token.

   So the incremental lexer design handles the block-comment case correctly for free! Excellent. That settles the architecture: **incremental lexer + preprocessor pulling tokens.** The lexer's existing comment handling means directives inside comments are invisible, which is correct.

   But wait: the preprocessor needs to detect directives. If the lexer skips comments, then a `#define` inside a block comment is invisible → correct. And a `#` in the middle of a line produces `kPound` which the preprocessor diagnoses.

   Now, the "first token on the line" rule. The preprocessor tracks the previous token's line. Let me define in the preprocessor:
   ```
   bool at_line_start = true;  // before any token
   ```
   For each token: if token.kind == kPound and token.begin.line == current_line (where current_line is the line of the last emitted/consumed token)... hmm, need care. Let me track `last_token_end_line`. Initially 0 (or 1?). A `kPound` is a directive iff `pound.begin.line != last_token_end_line`... no. If last token ended on line N and pound begins on line N, and there was no whitespace-only gap... hmm, `int x; #define` — last token `;` ends on line N (end offset on line N), pound begins on line N → same line → not a directive. `#define` alone on line N, previous token ended on line N-1 → different → directive.

   But what about `int x;` then newline then `#define`? Last token `;` end.line = N-1... wait no. Let me use: `last_line` = line of the last token's *begin*. If `pound.begin.line != last_line` → it's a line start → directive. Hmm, but `int x; #define FOO` all on one line: last_line = N, pound.begin.line = N → same → not directive. Good. And:
   ```
   int x;
   #define FOO
   ```
   last_line = 1 (for `;`), pound.begin.line = 2 → different → directive. Good.

   Edge: what if the previous token was on line N and ended on line N, and the pound is on line N but separated by a comment? `int x; /* c */ #define FOO` — same line, not a directive. In C that's... actually in C, `#define` must be the first non-whitespace, non-comment thing on the line. `int x; /* c */ #define FOO` — the `#` is not the first thing, so it's not a directive in C either. Our rule matches.

   Edge: `/* c */\n#define FOO` — comment on line 1, pound on line 2. The comment produces no tokens. last_line: what was the last token before? If the file starts with the comment, last_line = 0 (none). pound.begin.line = 1 → different → directive. Good.

   Hmm, but if last_line is initialized to 0 and the first line of the file is `#define FOO`, then pound.begin.line = 1 != 0 → directive. Good.

   OK, but there's a wrinkle: the "same line" check uses the *begin* line of the previous token. What if the previous token was a multi-line block comment? Comments produce no tokens, so it doesn't matter. What if the previous token was a multi-line string? Not possible (strings can't span lines in our D24). OK.

   Alright, this rule is simple and correct enough. Let me document it: "A `#` is a directive introducer iff it is the first token on its line (whitespace and comments may precede it)."

   Hmm, one more: what about `#` as the first token on a line that is *inside* a conditional block being skipped? Then we still see `kPound` and must handle the directive (for balancing) but suppress diagnostics and not emit tokens. Fine.

   Now, the directive parsing. When the preprocessor sees a directive `kPound`:
   1. Determine if it's a line start (as above). If not → diagnose E0016 (stray `#`), and *do not* emit the token. Also, should we skip the rest of the line? No — a stray `#` is just an error; we continue lexing normally. Hmm, but then `# ifdef FOO` mid-line would be diagnosed and the following tokens lexed normally. That's fine.

      Hmm, actually: if `#` is not at line start, what should happen to the rest? In C it's an error. We diagnose and continue. The tokens after would be lexed normally, likely producing more errors. Acceptable.

   2. If it is a line start: read the rest of the line as text to get the directive name and arguments. How? The preprocessor can use SourceManager's text: from the `#` offset to the end of that line. But the lexer has already advanced past `#`. We need the raw text. SourceManager::Text(file) gives the whole file; the pound token has `begin.offset`. So slice from offset to the newline.

      But careful: for `<file>` includes, the `<...>` contains `.` which the lexer would choke on if we lexed it. Since we read the directive line as *text* from SourceManager and never lex it, we're fine. But wait — the lexer is pull-based and the preprocessor controls it. After seeing `kPound`, the preprocessor calls `lexer.SkipToEndOfLine()` so the lexer doesn't lex the directive's contents.

      Hmm, but `SkipToEndOfLine` — the lexer's cursor is right after `#`. Skip to the next `\n` (don't consume it) or consume it? Let me define: advance past any characters up to and including the next `\n`? Or stop before the `\n`? Doesn't matter much; the lexer's whitespace skipping handles `\n`. Let me skip to the start of the next line (i.e., past the `\n`). Actually simpler: advance until `AtEnd()` or `Current() == '\n'`, then Advance past the `\n` if present. Hmm, but if we stop *at* the `\n`, the next `Next()` call will skip it as whitespace. Either way works. Let me skip past the newline so the lexer's line tracking stays clean. Actually the lexer's line tracking is derived from SourceManager (Locate by offset), not from a counter, so it doesn't matter. I'll skip to just past the `\n`.

      Wait, but there's a problem: what if a directive line contains an unterminated string or something? We skip it as text, so no diagnostic. That's correct (directives are preprocessor territory).

      Hmm, but what about `#include "unterminated`? The preprocessor parses the text; it should diagnose E0013 (malformed include) if there's no closing quote. Good.

   3. Parse the directive name from the raw text: after `#` and optional whitespace, read an identifier. Then the rest is the argument.

   Now, the preprocessor also needs to handle `#define NAME` → add to flag table; `#undef NAME` → remove; `#ifdef NAME` → conditional; etc.

   And unknown directive → E0010.

   What about `#include` inside a skipped block? In C, `#include` inside a false conditional block is not processed. So when skipping, we must NOT process `#include`. But we must still balance conditionals. So: when in a skipped block, handle only the conditional directives (`#ifdef`/`#ifndef`/`#else`/`#endif`) and treat others as... hmm, in C, `#define` inside a skipped block is also not processed. So skip everything except conditional directives. And unknown directives inside skipped blocks: C says they're ignored? Actually GCC warns. For our scope: inside a skipped block, only conditional directives are acted upon; everything else is ignored silently. Document.

   Hmm, this is getting detailed but it's the kind of detail that matters. Let me make sure I handle it.

   Now, **the token stream output**. The preprocessor produces `std::vector<Token>`. Tokens from included files carry their own FileId/line. Good.

   But: should the preprocessor *filter out* the EOF tokens of included files? Yes — each file's lexer produces one EOF token; the preprocessor should drop inner EOF tokens and emit only the final one for the whole translation unit. Otherwise `--dump-tokens` shows spurious EOFs. And M3's parser would see EOF tokens mid-stream, which is wrong.

   So: preprocessor drops `kEndOfFile` tokens from included files, and appends exactly one at the end.

   Hmm, but what about the main file's EOF? Same: drop all, append one.

   Now, **`--dump-tokens` output format**. M1 format: `line:col kind spelling`. Unchanged. Good, M1 tests still pass (no directives in those inputs).

   Wait — one M1 test concern: `tokens/missing-file` expects E0001. Now with the preprocessor, a missing main file still gives E0001. Good.

   Another: `tokens/hex-literal` expects E0009. Still works.

   Now let me think about **include search paths** and how `-I` interacts. CLI: `-I path`. Store in a vector. The preprocessor takes them.

   Search order for `"file"`: directory of the *including* file, then `-I` paths. For `<file>`: `-I` paths only. What about the directory of the main file when it's the includer? Same rule (including file's directory). Good.

   Hmm, what if `-I` is given and the file is `"foo.h"` and it's not in the including dir but is in an `-I` dir? Then found via `-I`. Good.

   Now **tests**. Let me design the M2 test cases:

   - `pre/define-ifdef` — `#define FLAG`, `#ifdef FLAG` → true branch.
   - `pre/ifndef-guard` — classic include guard pattern.
   - `pre/else` — `#else` branch.
   - `pre/nested-conditionals`
   - `pre/undef`
   - `pre/include-quoted-same-dir`
   - `pre/include-angle-I` (needs `-I @CASE@`)
   - `pre/include-cycle` → E0017
   - `pre/missing-include` → E0014 (or whatever)
   - `pre/malformed-include` → E0013
   - `pre/unknown-directive` → E0010
   - `pre/endif-without-if` → E0011
   - `pre/unterminated-conditional` → E0012
   - `pre/stray-pound` → E0016
   - `pre/macro-like-define` → E0015
   - `pre/skipped-block-suppresses-diagnostics` — a skipped block containing `@` (E0002) → no diagnostic
   - `pre/include-search-order`? Maybe fold into include-angle-I.

   That's a lot. Let me trim to a reasonable set. The user has been pushing back on volume occasionally, but tests are cheap and the project values them. Let me pick ~12-14 cases.

   Hmm, I'm now worried about response length. This is going to be very long. Let me be judicious: provide the code files in full (they're the deliverable), and for tests provide a compact table plus the few non-obvious ones inline.

   Actually, let me reconsider the whole thing once more for scope. The user said "proceed to M2". M2 = preprocessor. I should deliver it. But I've been generating a LOT per turn and hitting bugs. Let me make sure the design is tight and the code is correct, and keep prose minimal.

   Let me now write the actual code carefully.

   ### token.hh changes
   Add `kPound` at the end of the enum and `"pound"` at the end of the names array.

   Hmm wait, actually — should `kPound` be in the public token model at all? It's a preprocessor concern. But the lexer produces it. And `--dump-tokens` would show it for stray `#`. I think it's fine and useful. But it slightly pollutes the model. Alternative: the lexer could have a hook. No, `kPound` is simplest. Keep it, document that it only appears for directives/stray `#` and is consumed by the preprocessor.

   Hmm, but actually there's a subtlety with `--dump-tokens`: if the preprocessor consumes directive `kPound` tokens, the dump won't show them. Only stray `#` would show (if the preprocessor emits them... no, the preprocessor diagnoses and drops stray `#` too). So `kPound` never appears in the final dump. Then why have it in the token model? Because the lexer must produce it for the preprocessor. It's internal-ish. That's fine — `TokenKind` is the lexer's output model.

   Hmm, but then `TokenKindName` needs `"pound"` for consistency (and the M1 `tokens/operators` test doesn't include `#`). Fine.

   ### lexer changes

   Current M1 lexer has `LexAll()` returning the whole vector. I need to add a pull API. Let me restructure:

   ```cpp
   class Lexer {
    public:
     Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);
     // Pull interface. Returns false once the end-of-file token has been delivered.
     bool Next(Token* out);
     void SetMuted(bool muted) { muted_ = muted_; }  // careful
     void SkipLine();   // skip the rest of the current directive line
     std::vector<Token> LexAll();
    private:
     bool muted_ = false;
     ...
   };
   ```

   Hmm, `SetMuted(bool muted) { muted_ = muted; }`.

   The `Next` implementation:
   ```cpp
   bool Lexer::Next(Token* out) {
     if (done_) return false;
     SkipTrivia();
     if (AtEnd()) {
       done_ = true;
       Emit(kEndOfFile, pos_, pos_, {});
       *out = tokens_.back();  // or build directly
       return true;
     }
     ScanToken();
     *out = tokens_.back();
     return true;
   }
   ```
   Hmm, `ScanToken` pushes to `tokens_`. Then `Next` copies the last one out. That works but is a bit awkward. Let me have ScanToken push and Next pop/move. Actually simpler: keep `tokens_` as a buffer and `Next` moves the back out.

   Wait, but there's the "invariant: every scan path consumes at least one byte" check in LexAll. Keep that in Next.

   Let me write:
   ```cpp
   bool Lexer::Next(Token* out) {
     if (done_) return false;
     SkipTrivia();
     const std::size_t before = pos_;
     if (AtEnd()) {
       done_ = true;
       Token token;
       token.kind = TokenKind::kEndOfFile;
       token.begin = Location(pos_);
       token.end = Location(pos_);
       token.spelling = std::string_view();
       *out = std::move(token);
       return true;
     }
     ScanToken();
     if (pos_ == before) {
       Diagnose(kIdUnexpectedCharacter, Location(pos_), "unexpected character");
       Advance();
     }
     *out = std::move(tokens_.back());
     tokens_.pop_back();
     return true;
   }
   ```
   Hmm, `tokens_.back()` after ScanToken — ScanToken pushes exactly one token (or zero for the error path). If ScanToken's error path pushed nothing, `tokens_.back()` would be wrong. Let me handle: ScanToken for an unexpected char currently does `Diagnose(...); return;` without emitting. Then `tokens_.back()` is stale/empty. The `pos_ == before` guard in Next handles advancing, but doesn't produce a token. So Next should return false? No — it should keep going. Hmm.

   Let me restructure: `Next` returns false only at EOF. For an unexpected character, we diagnose and skip the byte, then continue to the next token. So:
   ```cpp
   bool Lexer::Next(Token* out) {
     for (;;) {
       if (done_) return false;
       SkipTrivia();
       if (AtEnd()) { ...emit EOF...; return true; }
       const std::size_t before = pos_;
       ScanToken();
       if (pos_ == before) { Diagnose(...); Advance(); continue; }
       *out = std::move(tokens_.back());
       tokens_.pop_back();
       return true;
     }
   }
   ```
   That's clean. But note: an unexpected character produces *no token*, so the dump won't show it. That matches M1 behavior (M1's LexAll had the same guard). Good.

   Hmm, wait: in M1, `ScanOperator`'s default case diagnoses and returns without emitting. And `LexAll` had the `pos_ == before` guard. So M1 behavior: unexpected char → diagnostic, no token. Keep.

   Now `SkipLine()` (for directive bodies): advance to just past the next `\n`, or to end.
   ```cpp
   void Lexer::SkipLine() {
     while (!AtEnd() && Current() != '\n') Advance();
     if (!AtEnd()) Advance();  // consume the newline
   }
   ```
   Hmm, but the lexer's position when SkipLine is called: the preprocessor has seen `kPound` and the lexer is positioned right after `#`. So SkipLine skips to end of line. Good.

   But careful: what if the directive line is the last line without a trailing newline? Then AtEnd after skipping. Fine.

   Now muting. `Diagnose` checks `muted_`.

   Hmm, one concern: should muting also suppress the "unexpected character" diagnostic for `@` inside a skipped block? Yes, that's the point. Good.

   ### preprocessor

   ```cpp
   // src/pre/preprocessor.hh
   namespace cc {

   struct IncludePath {
     std::string dir;   // may be empty
   };

   class Preprocessor {
    public:
     Preprocessor(const SourceManager& sources, DiagnosticEngine& diagnostics,
                  const std::vector<std::string>& include_paths);
     // Processes `path` and returns the translation-unit token stream.
     std::vector<Token> ProcessFile(const std::string& path);
    private:
     ...
   };
   ```

   Hmm, let me think about the structure. The preprocessor needs:
   - SourceManager (to read files)
   - DiagnosticEngine
   - include search paths (vector of strings)
   - flag table: `std::set<std::string>` or `std::map<std::string, bool>`. Use `std::set<std::string>`? Or `std::unordered_set`. Let me use `std::set<std::string>` for determinism (iteration order doesn't matter, but determinism is nice). Actually we never iterate. Use `std::set<std::string>`. Hmm, or a small hash set. Keep `std::set`.
   - conditional stack: `std::vector<Conditional>` where `Conditional = {bool taking; bool any_taking;}`.
   - include stack: `std::vector<FileId>` for cycle detection.

   Processing algorithm:
   ```
   ProcessFile(path):
     file = sources.AddFile(path)
     if file == kNoFile: diagnose E0001 (cannot open input file); return {}  // hmm
     return ProcessCurrentFile(file)
   ```
   Hmm, but for `#include` of a missing file we want E0014 (cannot open include file), distinct from E0001 (cannot open input file)? Or reuse E0001? The message would differ. Let me add E0014 "cannot open include file". Hmm, or just reuse E0001 with a different message? D15 says IDs are stable and the catalogue maps ID→meaning. If the meaning differs, new ID. Let me make E0014 "cannot open include file" — actually, is it worth a separate ID? The fix is the same (provide the file). But the *context* differs (include vs main input). I'll add it; it's clearer for users. Hmm, but ID sprawl... The project values the catalogue. Let me add it.

   Actually, let me reconsider: maybe reuse E0001 for both, with the message carrying the path. The catalogue entry "cannot open input file" would then cover includes too, which is misleading. Better: E0014 "cannot open include file". Keep E0001 for main inputs. Fine.

   Now the core loop:
   ```
   ProcessUnit(file):
     push file on include stack
     lexer = Lexer(sources, file, diagnostics)
     Token token
     while (lexer.Next(&token)):
       if token.kind == kPound:
         handle directive (may push includes, modify flags, conditionals)
       else:
         if taking(): emit token
     lexer produces EOF at end -> we drop it
     pop include stack
   ```
   Hmm, but the "line start" detection for `kPound`. The preprocessor tracks `last_line`. Let me think: for each token produced by the lexer, if it's `kPound`, determine directive-ness. But the preprocessor also needs to know about tokens *inside skipped blocks* for line tracking? No, line tracking is about whether `#` is first on its line.

   Hmm, careful: if we're skipping a block and encounter a `kPound`, we still need to decide if it's a directive (for balancing). The "first token on line" rule applies regardless of skipping. So track `last_token_line` over ALL tokens the lexer produces, including those in skipped blocks. But if we skip tokens (not emitting), we still update `last_token_line`. Yes.

   Wait, but there's a subtlety: if we're skipping and the skipped region contains `#ifdef`, we must balance. And if the skipped region contains a stray `#` (not at line start), we should NOT diagnose (muted). Good.

   Hmm, but what about a `kPound` that IS at line start inside a skipped block, and it's an unknown directive? In C, ignored. We ignore silently. Document.

   Now, the "first token on the line" check. Let me define in the preprocessor:
   ```
   int last_token_line = 0;  // line of the last token seen (any kind)
   ```
   For each token: `bool is_line_start = (token.begin.line != last_token_line); last_token_line = token.begin.line;`

   Hmm, but what about a token that spans lines? Not possible in our model except... a block comment (no token), a string (can't span lines). So fine.

   Hmm, wait: what if the previous token ended on line N and the current begins on line N but there's whitespace? Same line → not a line start. Correct.

   Edge: file starts with `\n#define FOO`. First token is `#` on line 2; last_token_line = 0 → 2 != 0 → line start. Good.

   Edge: `#define FOO` on line 1, last_token_line = 0 → directive. Good.

   OK. But hmm, there's a case: what if a directive line is *empty* after the `#`? E.g. a lone `#`. Then the directive name is empty → diagnose E0010 (unknown/empty directive)? In C, a lone `#` is a null directive (valid, does nothing). For our scope: diagnose? Let me diagnose E0010 "unsupported preprocessor directive" or a new "empty directive". Hmm. C allows `#` alone as a null directive. I'll treat a lone `#` as a null directive (no-op) and document it. Or diagnose. Let me just no-op it and note in decisions. Simpler: treat as no-op (matches C). Hmm, but then `#` alone produces no diagnostic and no token. Fine.

   Hmm, actually, let me reconsider — is it worth supporting the null directive? It's a C thing. For C-- v1, I'll define: a `#` with no following identifier is a no-op (null directive). Document as a decision. Low risk.

   Now directive parsing. Given the raw text of the directive line (from SourceManager), parse:
   - Skip whitespace after `#`
   - Read identifier → directive name
   - Rest → argument text

   For `#include`:
   - Parse the argument: either `"..."` or `<...>`.
   - `"..."`: find the closing `"`. If none → E0013 malformed.
   - `<...>`: find the closing `>`. If none → E0013.
   - Resolve the path: for quoted, try the including file's directory first; for angle, only `-I` paths. Then if not found, try `-I` paths (for quoted).
   - If not found → E0014.
   - Recurse: ProcessUnit(new file).

   Hmm, include cycle detection: maintain `std::vector<FileId> open_files_`. Before processing an include, check if the resolved FileId is already on the stack → E0017 circular. But note: with include guards, a file included twice from *sibling* includes is fine (not on the stack simultaneously). Only if it's an ancestor. Good.

   Hmm, but what about a file including itself directly? `a.h` has `#include "a.h"`. First time: a.h is on the stack (as the current file), so including it again → cycle → E0017. Good.

   Wait, careful: when we start processing the main file, we push it on the stack. Then if it includes itself, the resolved file is the same FileId, already on the stack → E0017. Good.

   But SourceManager::AddFile — does it dedupe? In M1 I made AddFile always append. So including the same file twice creates two FileIds. For cycle detection by FileId, that's fine (a true cycle creates distinct FileIds each time, but the *path* is the same). Hmm! If `a.h` includes `b.h` includes `a.h`, then AddFile creates a new FileId for the second `a.h`. So FileId-based cycle detection fails!

   I need to detect cycles by *path*, not FileId. Or make AddFile dedupe by canonicalized path. Hmm. Canonicalizing paths (resolving `..`, symlinks) is platform work. Let me detect cycles by comparing the *resolved path string* against the include stack of path strings. Simpler: maintain `std::vector<std::string> open_paths_` and check for an exact string match. But the same file reached via different relative paths wouldn't match. For v1, exact string match is acceptable; document the limitation.

   Hmm, alternatively: make SourceManager::AddFile dedupe by path (return the existing FileId for the same path string). Then FileId-based detection works for identical path strings. And it also avoids duplicating file contents. I like dedupe — it's useful generally (M4 might want it). But it changes M1 behavior (AddFile is called once per input in M1, so no visible change).

   Let me do: SourceManager::AddFile dedupes by exact path string (case-sensitive). Then the preprocessor's cycle detection uses the FileId. And for a true cycle, the same FileId appears again → detected.

   Hmm, but wait: if AddFile dedupes, then `#include "a.h"` from two different places returns the same FileId, and the content is lexed twice (once per include site) — that's correct (include guards handle it). And cycle detection: a.h → b.h → a.h. Stack: [a.h, b.h]. Including a.h → a.h already on stack → E0017.

   But hold on: is it right to diagnose a cycle as an *error*? In C, a cycle without include guards is infinite recursion → the compiler errors. With guards, the guard prevents it. But our cycle detection would fire even with guards, because the guard is *inside* the file being re-entered. Let me think: `a.h` contains:
   ```
   #ifndef A_H
   #define A_H
   ...
   #include "b.h"
   #endif
   ```
   `b.h` contains `#include "a.h"`. Processing: a.h (push a.h), `#ifndef A_H` true → `#define A_H`, then `#include "b.h"` → push b.h, b.h has `#include "a.h"` → a.h already on stack → E0017! But this is a *legitimate* include-guard pattern, not an error!

   Hmm. So blanket cycle detection is wrong. Real C compilers handle this via include guards (the guard makes the second inclusion a no-op, so no recursion). But our detection fires before the guard can help... no wait. Let's trace again with guards:
   - Process a.h: push a.h. `#ifndef A_H` → A_H not defined → taking. `#define A_H`. Now A_H is defined.
   - `#include "b.h"`: push b.h. b.h: `#include "a.h"`. a.h is on the stack → we'd diagnose E0017.

   But in real C, this is fine because b.h's `#include "a.h"` re-enters a.h, and a.h's `#ifndef A_H` is now false (A_H defined), so the body is skipped, and a.h's *remaining* content after `#endif` is processed. So a.h is processed twice, but the second time is a no-op. No infinite recursion.

   So a cycle in the *include graph* is not inherently an error if guards break it. Detecting "file already on stack" as an error would break the legitimate guard pattern.

   Hmm. So what's the right behavior? Options:
   1. No cycle detection; rely on include guards. Risk: infinite recursion → stack overflow / hang. Bad.
   2. Cycle detection with a depth limit, and only error if the recursion is genuinely non-terminating. Hard to know statically.
   3. Cycle detection that allows re-entry if the file has already been "entered" and is currently in a state where re-entry is safe... too complex.
   4. Just impose a maximum include depth (like real compilers) and diagnose when exceeded. E.g. max depth 200 → E0018 "maximum include depth exceeded". This is what GCC does (it has a limit). Simple, predictable, testable.

   Hmm, option 4 is pragmatic but the limit is arbitrary. Option 1 with a depth limit is basically what C compilers do.

   Actually, let me reconsider. How do real C preprocessors handle `a.h` ↔ `b.h` mutual includes? They don't error; they rely on guards. If there are no guards, they recurse until the depth limit and then error. So the "correct" behavior is a depth limit.

   For our scope, I think a depth limit is the honest choice, and it's testable. Let me add a decision: maximum include nesting depth, default e.g. 200, diagnosed as E0017 "maximum #include depth exceeded". Hmm, but a test that hits depth 200 needs 200 files or a self-including file. A self-including file (`a.h` includes itself) with no guard → infinite recursion → depth limit hit. That's testable! Create `tests/pre/include-cycle/input.c--` that includes itself... but the input file is the main file; can a main file include itself? Yes: `#include "input.c--"` — wait, the main file is `tests/pre/include-cycle/input.c--`, and it includes `"input.c--"` → resolves to itself → infinite. With a depth limit, we'd get E0017 after 200 iterations. That works but is slow-ish (200 file opens). Fine.

   Hmm, but actually with AddFile dedupe, a self-include returns the same FileId each time, and we'd open the same file 200 times. That's fine.

   Hmm, but is a depth limit the best UX? A user with a genuine cycle gets "maximum depth exceeded" which is confusing. Better message: "circular #include detected"? But that's wrong for the guard case...

   Ugh. Let me think about what's actually most useful and honest.

   Reality: mutual includes between two headers are *normal* in C and rely on guards. So we must NOT error on them. A depth limit is the pragmatic answer. The message should be something like "#include nesting too deep (circular or missing include guards)". Hmm, wordy.

   Alternatively: detect the cycle but only diagnose if the *same file* is included recursively without any intervening conditional that would have stopped it... no, too clever.

   Let me just go with a depth limit. Decision D-something: "Maximum #include nesting depth is 200; exceeding it is diagnosed (E00xx). This is the mechanism that prevents non-terminating inclusion; include guards remain the intended way to structure mutual includes." And the message: "maximum #include depth exceeded". Hmm, or "#include depth limit exceeded".

   Hmm, wait. Actually, let me reconsider whether to even have a limit in M2. The brief says "Support `#include` directives". A depth limit is an implementation detail. Without it, a self-including file hangs. That's bad. So yes, we need *something*. Depth limit is simplest and standard.

   Let me set the limit and make it a decision. I'll pick 200 (GCC's default include depth is 200). Good, that's a real precedent.

   Hmm, but for the test, 200 nested opens of the same file... each open reads the file. 200 reads of a tiny file is fast. Fine.

   Actually, hmm, wait. There's another approach that's cleaner and gives a better diagnostic: detect when the *same FileId* is pushed onto the include stack while already present, AND the file is currently in the middle of being processed (not finished). That IS the guard case though...

   No. Let me just do the depth limit. It's honest, simple, matches GCC, and testable. Move on.

   Hmm, although... let me reconsider once more. With a depth limit of 200 and a self-including file, we get 200 E0017 errors? No — we should diagnose once and stop. Let me: when depth exceeds the limit, diagnose E0017 once and *stop processing that include* (don't recurse further). Then the error count is 1. Good.

   Hmm, but if we stop recursing, the tokens from the deep includes are lost. That's fine; we have an error.

   OK, depth limit it is. Let me also consider: should the limit be configurable? No, hardcode with a decision record. Maybe expose as a constant in the preprocessor.

   Now, let me reconsider the whole "cycle" question once more, because I want to make sure I'm not overcomplicating.

   Simplest correct-enough behavior:
   - Track include depth. If depth > limit → diagnose E00xx once, stop recursing into deeper includes.
   - No path-based cycle detection (mutual includes with guards are legal and common).

   That's clean. Good.

   Hmm, but a test for "circular include" then requires 200 levels. Let me make the test a self-including file. `tests/pre/include-depth/input.c--` containing `#include "input.c--"`? Wait, the main file includes itself by name. The search: quoted include → directory of the including file = `tests/pre/include-depth/`. So `#include "input.c--"` resolves to `tests/pre/include-depth/input.c--` = the main file. Infinite. Depth limit fires.

   Hmm, but the diagnostic message would be "maximum #include depth exceeded" which is accurate. Good.

   Hmm, one concern: the test's `flags` would be `@CASE@/input.c--` and the expected stderr contains E00xx. But the token dump on stdout would be... whatever survived. The test only checks the error ID and exit code. Fine.

   OK let me now also handle: what if an `#include` is inside a skipped conditional block? Not processed. Good (we skip non-conditional directives when not taking).

   Now let me think about **the flag table and `#define` with arguments**. `#define MAX(a,b) ...` → E0015 "macro-like #define is not supported in v1". How to detect: after `#define NAME`, if the next non-whitespace char is `(`, it's macro-like. Diagnose E0015 and... treat as a flag define anyway? Or skip? Let me diagnose and treat `NAME` as a flag (so the rest of the line is ignored). Hmm, or just diagnose and not define. I'll diagnose and define the flag (harmless), and ignore the parameter list. Actually, defining a flag when the user wrote a macro is misleading. Let me diagnose and *not* define. Hmm, but then `#ifdef MAX` is false. Either way it's an error state. I'll diagnose E0015 and not define the flag. Document.

   Hmm, simpler: diagnose E0015 and treat the line as a no-op (don't define). Fine.

   Now `#undef NAME`: remove from flag table. If not defined, no-op (C allows). Document.

   Now, what about `#define` of a name that's used later — fine.

   Now let me think about the **CLI**. Add `-I path`. Options:
   - `-I dir` (separate argument)
   - `-Idir` (attached)

   Parse in the arg loop. Also `--help` mentions `-I`.

   Hmm, the current arg loop rejects anything starting with `-`. Need to handle `-I`. Let me add:
   ```cpp
   } else if (arg.rfind("-I", 0) == 0) {  // C++20 starts_with; C++17 use rfind
   ```
   `-I` with no following argument → error. `-Idir` → dir = arg+2. `-I dir` → next arg.

   Hmm, careful: `-I` alone as the last arg → error "missing argument for -I". Let me add that. Diagnostic ID? It's a usage error → exit 2, message to stderr without an ID? The existing usage errors (`unknown option`, `no input files`) have no ID. Keep consistent: usage errors are plain messages, exit 2. Hmm, but D15 says every diagnostic has an ID. Usage errors aren't catalogue diagnostics. The M1 code already prints `cc--: error: unknown option '%s'` without an ID. Keep consistent. Fine.

   Now, **the driver flow**:
   ```
   run():
     parse args (options, -I paths, inputs)
     if help/version/stages: ...
     if inputs.empty(): usage error, exit 2
     if want_dump_tokens: return dumpTokensForAll(inputs, include_paths)
     else: "not implemented yet", exit 1
   ```
   Hmm, should `--dump-tokens` now run the preprocessor? Yes. And the dump shows post-preprocessor tokens.

   Hmm, but wait: M1's `tokens/*` tests have no directives, so the preprocessor is a pass-through and the dumps are unchanged. Good. But `tokens/missing-file` expects E0001 — the preprocessor must still report E0001 for a missing main file. Good.

   Hmm, one thing: with the preprocessor in the loop, does the main file's E0001 still fire? Yes, ProcessFile → AddFile → kNoFile → E0001.

   Now, **what about multiple input files?** M1 dumps tokens for each. Keep.

   Let me now write the code. I'll aim for clarity and correctness.

   Let me reconsider file layout:
   - `src/pre/preprocessor.hh` / `.cc`
   - Maybe `src/pre/flags.hh`? Keep flags inside the preprocessor to limit file count. Hmm, but the flag table is a distinct concept. Let me keep it in the preprocessor for now; M4 might extract it.

   Actually, I realize I should double-check: does the project want `src/pre/` to exist? The M0 tree listed `src/pre/` as planned. Yes.

   Now let me write the actual code carefully. I'll write out the files.

   Let me think about the Preprocessor API more concretely.

   ```cpp
   // src/pre/preprocessor.hh
   #ifndef CC_PRE_PREPROCESSOR_HH
   #define CC_PRE_PREPROCESSOR_HH

   #include <string>
   #include <string_view>
   #include <vector>

   #include "lex/lexer.hh"
   #include "lex/token.hh"
   #include "support/diagnostic.hh"
   #include "support/source_manager.hh"

   namespace cc {

   // #include nesting limit. GCC uses 200; we match it (docs/decisions.md D3x).
   constexpr int kMaxIncludeDepth = 200;

   class Preprocessor {
    public:
     Preprocessor(const SourceManager& sources, DiagnosticEngine& diagnostics,
                  std::vector<std::string> include_paths);

     // Processes the translation unit rooted at `path`.
     std::vector<Token> ProcessFile(const std::string& path);

    private:
     struct Conditional {
       bool taking;      // is this block being compiled?
       bool any_taking;  // has any branch of this conditional been taken?
     };

     void ProcessUnit(FileId file);
     void HandleDirective(std::string_view name, std::string_view args, SourceLocation location);
     void HandleInclude(std::string_view args, SourceLocation location);
     bool IsDefined(std::string_view name) const;
     void DefineFlag(std::string_view name);
     void ClearFlag(std::string_view name);
     bool Taking() const;
     void Diagnose(const char* id, SourceLocation location, std::string message);

     const SourceManager& sources_;
     DiagnosticEngine& diagnostics_;
     std::vector<std::string> include_paths_;
     std::set<std::string> flags_;
     std::vector<Conditional> conditionals_;
   };
   ```

   Hmm, `ProcessFile` returns the token vector. But for multiple input files, each is a separate translation unit. The driver dumps each.

   Now `ProcessUnit(file)`:
   ```cpp
   void Preprocessor::ProcessUnit(FileId file) {
     Lexer lexer(sources_, file, diagnostics_);
     lexer.SetMuted(!Taking());   // hmm, muting depends on conditional state
     Token token;
     while (lexer.Next(&token)) {
       if (token.kind == TokenKind::kPound) { ... }
       ...
     }
   }
   ```
   Hmm, muting: when inside a skipped block, the lexer should be muted. But the conditional state changes mid-file. So muting must be dynamic. The lexer's `Next` calls `Diagnose` which checks `muted_`. The preprocessor can call `lexer.SetMuted(!Taking())` before each `Next`. That works.

   Hmm, but careful: muting should apply to diagnostics *on the directive line being skipped*. If we're skipping and see a `#`, we handle it (balancing) but suppress diagnostics. If we're skipping and see a stray `#` (not line start), we suppress. Good.

   But there's a subtlety: when we're *taking* and encounter a `#ifdef` that evaluates false, we enter skipping. The tokens after that are suppressed until `#else`/`#endif`. The muting must flip at the right time. Since we call SetMuted before each Next based on current Taking(), it works.

   Hmm, but the `#` token itself: when we see `#ifdef FOO` and FOO is undefined, we push a false conditional. The `#` token was already produced (we're taking at that moment). Fine.

   Let me write ProcessUnit:
   ```cpp
   void Preprocessor::ProcessUnit(FileId file) {
     Lexer lexer(sources_, file, diagnostics_);
     int last_line = 0;

     for (;;) {
       lexer.SetMuted(!Taking());
       Token token;
       if (!lexer.Next(&token)) break;

       const int line = token.begin.line;
       const bool at_line_start = (line != last_line);
       last_line = line;

       if (token.kind == TokenKind::kPound) {
         HandlePound(at_line_start, token);   // may recurse
         continue;
       }

       if (Taking()) {
         output_.push_back(std::move(token));
       }
     }

     // EOF token from this file is dropped; the driver appends one per TU.
   }
   ```
   Hmm, but `output_` is a member? Or local returned? Let me make the preprocessor accumulate into a member `std::vector<Token> output_` and `ProcessFile` returns it (moved). But for multiple TUs, we need to reset per TU. Let me have `ProcessFile` clear `output_` and return it.

   Hmm, but recursion: ProcessUnit for an included file appends to the same `output_`. Good, order preserved.

   Wait, there's an ordering issue with `#include` inside a conditional. If we're skipping, we don't output tokens. If taking, we do. The include splices tokens at the right point. Good.

   Now `HandlePound`:
   ```cpp
   void Preprocessor::HandlePound(bool at_line_start, const Token& token) {
     if (!at_line_start) {
       // Stray '#' mid-line: not a directive.
       if (Taking()) Diagnose(kIdStrayPound, token.begin, "'#' is only valid at the start of a line");
       return;
     }
     // Read the rest of the directive line as text.
     lexer_->SkipLine();   // need access to the current lexer
     ...
   }
   ```
   Hmm, the preprocessor needs the current Lexer to call SkipLine. But ProcessUnit creates the lexer locally. Let me store the current lexer as a member? Or pass it. Since HandleInclude recurses (creating a new Lexer for the included file), the "current lexer" changes. Let me keep a member `Lexer* current_` or pass the lexer by reference to the directive handler.

   Hmm, but recursion: when handling `#include`, we create a new Lexer for the included file and process it fully, then return. The outer lexer is unchanged. So passing the lexer by reference to the directive handler works, as long as the handler doesn't need to mutate the outer lexer after recursion. It does: after `#include`, the outer lexer must SkipLine. Order: read directive text, handle include (recursion), then SkipLine on the outer lexer. Or SkipLine first, then handle include. Either order works as long as we have the right lexer reference.

   Let me pass `Lexer&` to the directive handler. But the handler also needs to know the directive's raw text. It can get it from SourceManager using the token's offset.

   Hmm, getting the raw directive text: `sources_.Text(file)` gives the whole file; slice from `token.begin.offset` to the end of that line. But which file? The token carries `token.begin.file`. Good.

   Let me write a helper: `std::string_view LineText(FileId file, std::size_t offset)` returning the text from offset to the next `\n` (or EOF).

   Actually, SourceManager could expose this. Let me add a method or just do it in the preprocessor using `sources_.Text(file)` and finding the newline.

   Hmm, `Text(file)` returns a string_view of the whole file. Finding the newline: `auto nl = text.find('\n', offset); if (nl == npos) nl = text.size(); return text.substr(offset, nl - offset);`. But `text` is a string_view; `find` works. Good. But careful: `std::string_view::find` returns `npos` (size_t). Fine.

   Wait, but the token's offset is the offset of `#`. The text from there includes `#` and the rest of the line. Good.

   Now parsing the directive name: skip whitespace after `#`, read `[A-Za-z_][A-Za-z0-9_]*`. Then the rest is the argument.

   Let me write:
   ```cpp
   void Preprocessor::HandleDirectiveLine(Lexer& lexer, const Token& pound) {
     const std::string_view line = sources_.Text(pound.begin.file);
     // slice from pound.begin.offset to end of line
     ...
   }
   ```
   Hmm, `sources_.Text(file)` — but `pound.begin.file` is a FileId. Good.

   Hmm, actually there's a wrinkle: the lexer has already consumed the `#` and the preprocessor is about to SkipLine. But if we read the text from SourceManager, we don't need the lexer for the text. We only need the lexer for SkipLine. Good.

   Now, one more: the directive name could be a keyword-like identifier. Fine.

   Let me now think about `#include` argument parsing. The argument text is everything after the directive name on the line. E.g. for `#include "foo.h"`, args = ` "foo.h"`. For `#include <foo.h>`, args = ` <foo.h>`. Parse:
   - Skip leading whitespace.
   - If starts with `"`: find closing `"`. If none → E0013.
   - If starts with `<`: find closing `>`. If none → E0013.
   - Else → E0013.
   - Empty argument → E0013.

   Hmm, what about `#include` with trailing garbage after the closing quote, e.g. `#include "foo.h" extra`? C: error/warning. For our scope: diagnose? Let me diagnose E0013 "malformed #include"? Or ignore trailing? Let me diagnose — it's likely a mistake. Hmm, but that could be noisy. Let me just require the rest of the line after the closing delimiter to be whitespace (or empty); otherwise E0013. Hmm, that might be too strict. Let me keep it simple: parse the header-name, ignore trailing whitespace. If there's non-whitespace after, diagnose E0013. I'll document.

   Hmm, I'm spending a lot on edge cases. Let me simplify the M2 scope decisions and just document them:
   - `#include "name"`: search including file's directory, then `-I` paths.
   - `#include <name>`: search `-I` paths only.
   - Malformed (no closing delimiter, empty, or trailing non-whitespace) → E0013.
   - Not found → E0014.

   Now, path resolution: joining a directory and a name. Use simple string concatenation with `/`. On Windows, `\`? The project uses GNU tools; let me use `/` and note it. Hmm, cross-platform path joining... Let me add a tiny helper `JoinPath(dir, name)` that handles the separator. Keep it simple: if dir is empty, return name; else `dir + "/" + name`. Document that `/` is used (works on Windows APIs too, generally).

   Hmm, the project is being built with GCC/Make on presumably Unix-like. Let me not over-engineer; use `/`.

   Now, **the include search for `"name"`**: first the directory of the *including* file. The including file is `pound.begin.file`. Its directory: derive from `sources_.Path(file)`. If the path has a `/`, take everything before the last `/`; else the path is relative to cwd, so the "directory" is empty (meaning cwd). Hmm, for `tests/pre/foo/input.c--`, the directory is `tests/pre/foo`. For a path like `input.c--` (no slash), the directory is empty → resolving `"foo.h"` would look for `foo.h` relative to cwd. That's correct-ish.

   Let me write `DirectoryOf(path)`:
   ```cpp
   std::string DirectoryOf(const std::string& path) {
     const std::size_t slash = path.find_last_of("/\\");
     if (slash == npos) return std::string();
     return path.substr(0, slash);
   }
   ```
   Handle both `/` and `\`? On Windows, paths might use `\`. Let me handle both for robustness. Hmm, but mixing separators is messy. Let me just handle `/` and `\` via find_last_of("/\\"). Fine.

   Hmm, but if DirectoryOf returns "" for a bare filename, then joining "" with "foo.h" gives "foo.h", resolved relative to cwd. And the harness cd's to the repo root, so that's consistent. Good.

   Now, **dedupe in SourceManager::AddFile**. Let me add it: if a file with the same path string was already added, return its FileId. This makes cycle/depth detection by FileId possible... but I decided to use a depth limit, not FileId detection. Still, dedupe is good (avoids re-reading). Let me add it. It changes M1 behavior subtly but harmlessly.

   Hmm, wait: if AddFile dedupes, then `#include "input.c--"` from the main file returns the same FileId, and we'd process the same file repeatedly. With a depth limit, fine.

   But hold on — there's a subtle issue with dedupe and the *main* file. If the main file is `a.c--` and it includes `"a.c--"`, dedupe returns the same FileId. We process it again (recursively). Depth limit stops it. Fine.

   Hmm, but actually, do I even need dedupe for M2? Not strictly. But it's a good idea and cheap. Let me add it. Actually, wait — adding dedupe changes SourceManager, which is an M1 file. The user said don't go back to existing files *just to add SPDX headers*. Refactoring for M2 is fine. But I should minimize churn. Dedupe is a small, safe addition. Let me include it and note it.

   Hmm, actually, let me reconsider: is dedupe worth the churn? It prevents re-reading the same file multiple times, which matters for performance with many includes. And it's semantically nice. But it also means `Path()` returns the first-added path string, and if the same file is reached via different relative paths, they'd be different FileIds. That's a limitation. For M2, exact-string dedupe is fine.

   Let me include dedupe. Small win.

   Hmm, OK, I realize I'm going very deep. Let me now just write the deliverable. I need to be careful about:
   - Response length (this will be long)
   - Correctness
   - Not breaking M1 tests

   Let me also reconsider: should I really add `kPound` to the token model, or handle `#` entirely in the lexer? If the lexer handles `#` and produces `kPound`, then `--dump-tokens` would show `pound` tokens for stray `#` (if the preprocessor emits them). But the preprocessor drops stray `#` (diagnoses and drops). So `pound` never appears in the final dump. Then why expose `kPound`? Because the lexer must produce it. It's internal to the lex→pre boundary. Fine, keep it in TokenKind (the lexer's output model).

   Hmm, but actually: if `kPound` is in TokenKind and the M1 `tokens/operators` test doesn't include `#`, no change. But I should add a test that `#` produces `pound`... no, the preprocessor consumes it. Skip.

   OK. Let me also think about whether the preprocessor should be the one producing the final EOF token. The driver appends one EOF per TU? Or the preprocessor? Let me have the preprocessor append exactly one EOF token at the end of each TU. Then the driver just dumps. Cleaner.

   Hmm, but ProcessFile is called per input file (TU). So each ProcessFile returns a stream ending with exactly one EOF. Good.

   Wait, but the M1 `tokens/*` tests expect specific dumps. If the preprocessor now appends an EOF, and the lexer also produces an EOF per file... the preprocessor drops inner EOFs and appends one. For a single-file TU with no includes, the dump is unchanged. Good.

   Hmm, but the lexer's EOF token: in M1, `LexAll` appended one EOF. Now `Next` produces an EOF as the last token. The preprocessor drops it (since it's kEndOfFile) and appends its own. So the dump shows one EOF. Position: the lexer's EOF is at the end of the file; the preprocessor's EOF — where? Let me have the preprocessor's EOF use the location of the last token? Or a synthetic location? Hmm. For `tokens/empty`, the M1 test expects `1:1 end-of-file`. If the preprocessor appends an EOF, what location? Let me make the preprocessor append an EOF token with the location of the *last* token's end, or if no tokens, the location of offset 0 in the main file.

   Hmm, this could break the M1 `tokens/empty` test which expects `1:1 end-of-file`. Let me check: empty file → lexer produces EOF at offset 0 → location 1:1. Preprocessor drops it and appends its own. If the preprocessor's EOF has location 1:1, the test passes. If it has a different location, the test breaks.

   To keep M1 tests passing, the preprocessor's appended EOF should match the lexer's. Simplest: the preprocessor appends an EOF token copied from the *last* EOF token it saw from the main file? Hmm, fragile.

   Alternative: don't append a synthetic EOF; instead, let the preprocessor pass through the main file's EOF token (the last one) and drop EOFs from *included* files. But the preprocessor doesn't know which EOF is the "main" one... actually it does: the top-level ProcessUnit is the main file. So: in ProcessUnit, drop EOF tokens from *included* files but keep the main file's EOF. Hmm, but ProcessUnit is called for both main and included files. Let me pass a flag or track depth: at depth 0 (main file), keep the EOF; at depth > 0, drop it.

   Hmm, but then for multiple input files (multiple TUs), each TU's EOF is kept. Good.

   Let me do: `ProcessUnit(file, bool is_top_level)`. If is_top_level, keep the EOF token; else drop. Then the M1 tests are unaffected (single file, top-level, EOF kept at the lexer's location).

   Hmm, but actually, is it cleaner for the preprocessor to always append a canonical EOF? The location would be arbitrary. Keeping the lexer's EOF is more informative. Let me keep the top-level EOF.

   Hmm, wait: but what about the `tokens/missing-file` test? Main file can't be opened → E0001, no tokens, no EOF. The test only checks the error. Fine.

   OK, let me go with: top-level EOF kept, included-file EOFs dropped.

   Hmm, but there's a subtlety: if the main file is empty, the lexer produces EOF at 1:1, kept. Dump: `tokens: 1` + `1:1 end-of-file`. Matches M1.

   Now let me reconsider the `--dump-tokens` output for a file with directives. The dump shows post-preprocessor tokens. For `pre/define-ifdef`, the dump would show the surviving tokens. Good for testing.

   Alright, let me now write everything. I'll try to be concise but complete.

   Actually, hold on. I want to reconsider the scope one more time, because I've been generating enormous responses and the user has hit bugs. Let me make sure M2 is deliverable in one go and correct.

   M2 deliverables:
   1. `src/pre/preprocessor.hh`, `src/pre/preprocessor.cc`
   2. Modify `src/lex/lexer.hh`, `src/lex/lexer.cc` (pull API, kPound, muting, SkipLine)
   3. Modify `src/lex/token.hh` (kPound)
   4. Modify `src/support/source_manager.cc` (dedupe)
   5. Modify `src/main.cc` (-I, wire preprocessor)
   6. Modify `src/support/diagnostic_ids.hh` (new IDs)
   7. Docs: decisions.md (D29 license, D30+ preprocessor), language.md (§10), diagnostics.md, testing.md, README.md
   8. Tests: `tests/pre/*`
   9. Makefile REQUIRED_SRC
   10. SPDX headers on new files

   That's a lot but it's the milestone. Let me write it.

   Let me be careful about the SPDX header format. For C++ files:
   ```cpp
   // SPDX-License-Identifier: MIT-Modern-Variant
   ```
   For shell scripts:
   ```sh
   # SPDX-License-Identifier: MIT-Modern-Variant
   ```
   The user said include headers on new files. New files in M2: `src/pre/preprocessor.hh`, `src/pre/preprocessor.cc`. Tests are data files (no headers). Docs are markdown (no headers typically, but could add). I'll add to the two new source files. Maybe also mention that the user will handle existing files.

   Hmm, should I add SPDX to new *test* files? They're data, not code. Skip.

   Now let me write the code.

   Let me carefully write the lexer changes. Current lexer.hh (M1):
   ```cpp
   class Lexer {
    public:
     Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);
     std::vector<Token> LexAll();
    private:
     ...
   };
   ```
   New:
   ```cpp
   class Lexer {
    public:
     Lexer(const SourceManager& sources, FileId file, DiagnosticEngine& diagnostics);
     // Pull interface. Returns false once the end-of-file token has been delivered.
     bool Next(Token* out);
     void SetMuted(bool muted);
     void SkipLine();
     std::vector<Token> LexAll();  // kept for convenience/tests
    private:
     bool muted_ = false;
     bool done_ = false;
     ...
   };
   ```
   Hmm, do I still need `LexAll`? The driver uses the preprocessor now. But keeping it is harmless and useful. Actually, let me remove it to avoid dead code? The M1 tests use `--dump-tokens` which goes through the preprocessor. So `LexAll` is unused. Let me remove it and keep the lexer lean. Hmm, but removing a public method is churn. Let me keep it — it's a useful convenience and might be used by future tests. Actually, dead code is a smell. Let me remove `LexAll` since nothing calls it. Hmm, but then the "invariant" check moves into Next. Fine.

   Hmm, I'll keep `LexAll` as a thin wrapper over Next — it's 5 lines and genuinely useful for debugging. Eh. Let me remove it to keep the interface minimal. Decision: remove.

   Wait, actually — I realize there might be an issue with removing it: the user has M1 code that compiles. If I remove LexAll and nothing uses it, fine. Let me remove.

   Hmm, but actually I should double check: does anything else use LexAll? Only main.cc's dumpTokensForAll. Which I'm rewriting. So remove LexAll. OK.

   Let me write the new lexer.hh and lexer.cc.

   Actually, this response is going to be extremely long if I write every file in full. Let me be strategic: write the new/changed files in full where they're substantive (preprocessor, lexer changes), and use diffs/patches for small edits (token.hh, source_manager.cc, diagnostic_ids.hh, main.cc, Makefile, docs).

   Given the length constraints, let me prioritize:
   - Full: `src/pre/preprocessor.hh`, `src/pre/preprocessor.cc`, `src/lex/lexer.hh`, `src/lex/lexer.cc`
   - Diffs: token.hh, source_manager.cc, diagnostic_ids.hh, main.cc, Makefile
   - Docs: decisions.md additions, language.md §10, diagnostics.md rows, testing.md note
   - Tests: table + a few inline

   Let me write it.

   One more consideration: the `SetMuted` approach. Is muting the lexer the right mechanism, or should the DiagnosticEngine have a "suppress" concept? Muting at the lexer level is fine for M2 since only lexer diagnostics are in scope. M4 will need its own suppression for skipped blocks. Document that the mechanism is lexer-local for now and will be generalized.

   Hmm, actually, a cleaner general mechanism: the DiagnosticEngine could have a "muted" flag, and the preprocessor mutes/unmutes around skipped blocks. That generalizes to M4 without per-component plumbing. Let me do that instead? It's cleaner. But it changes DiagnosticEngine's API (M1 file). Hmm.

   Let me keep it simple for M2: lexer-local muting. Note in decisions that M4 may generalize. Actually, you know what, let me put it on the DiagnosticEngine — it's the right place conceptually ("suppress diagnostics while conditionally compiling out"), and it avoids the lexer needing a SetMuted that only the preprocessor uses. Hmm, but the lexer's Diagnose goes through the engine anyway. So engine-level muting works and is more general.

   Decision: add `void set_muted(bool)` to DiagnosticEngine, and have `report()` early-return when muted. But careful: the engine still needs to *count* errors? No — if muted, don't count and don't print. That's the point.

   Hmm, but then `any_errors()` wouldn't see muted errors. Correct behavior.

   But wait: there's a subtlety. If the engine is muted globally, and the preprocessor mutes during a skipped block, then diagnostics from *included* files during that block are also muted. Correct.

   And muting is per-Preprocessor-run, but the engine is shared across TUs. The preprocessor mutes/unmutes as it goes; at the end of a TU it should ensure muted is false. Let me have the preprocessor manage it carefully: set muted before each token based on Taking(), and reset to unmuted at the end of ProcessFile.

   Hmm, but if a TU ends while muted (e.g. unterminated conditional), we must unmute. Let me reset in ProcessFile's epilogue.

   OK, engine-level muting. Let me add to diagnostic.hh/cc.

   Hmm, this is M1 file churn. The user said don't churn existing files *just for SPDX*. Functional changes are expected. Fine.

   Let me now write. I'll keep prose minimal and let the code speak, with a short intro and a verification section.

   Let me reconsider the diagnostic IDs for M2:
   - E0010: unsupported preprocessor directive
   - E0011: `#endif` without a matching conditional
   - E0012: unterminated conditional block (missing `#endif`)
   - E0013: malformed `#include`
   - E0014: cannot open include file
   - E0015: macro-like `#define` is not supported in v1
   - E0016: stray `#` not at the start of a line
   - E0017: maximum `#include` depth exceeded

   Hmm, E0017 for depth. And I dropped the "circular include" idea in favor of depth. Let me name E0017 accordingly.

   Wait, I should double check E0011 vs E0012. E0011: `#endif` with no matching `#if`/`#ifdef`/`#ifndef`. E0012: EOF reached while conditionals are open. Also `#else` without a matching conditional → E0011? Let me make E0011 "unbalanced `#else` or `#endif`" or separate. Let me define:
   - E0011: `#endif` or `#else` without a matching opening directive
   Hmm, or separate IDs. Let me keep it simple: E0011 covers `#else`/`#endif` without an opener. Actually, let me split for clarity:
   - E0011: `#endif` without a matching `#ifdef`/`#ifndef`
   - E0012: `#else` without a matching `#ifdef`/`#ifndef`
   - E0013: unterminated conditional block at end of input
   Hmm, that shifts the others. Let me just lay them out:
   - E0010: unsupported preprocessor directive
   - E0011: `#endif` without a matching conditional
   - E0012: `#else` without a matching conditional
   - E0013: unterminated conditional block (missing `#endif`)
   - E0014: malformed `#include`
   - E0015: cannot open include file
   - E0016: macro-like `#define` not supported
   - E0017: stray `#` not at the start of a line
   - E0018: maximum `#include` depth exceeded

   Hmm, that's 9 new IDs (E0010–E0018). Fine.

   Wait, I previously used E0017 for "circular include" in my thinking but changed to depth. Let me finalize the list above. And E0018 for depth.

   Hmm, let me reconsider E0013 "unterminated conditional block". At EOF with open conditionals → diagnose. Where? At the end of the top-level file? Or per file? In C, an `#ifdef` in an included file that's never closed is an error. Let me diagnose at the end of each *file* if conditionals are open? No — conditionals can legitimately span files? No, in C, conditionals must be balanced within a file... actually no, `#ifdef` in a.h and `#endif` in b.h would be weird but legal? Hmm, in practice conditionals are balanced per file. But the preprocessor state is global. Let me diagnose E0013 at the end of the *translation unit* (top-level file) if any conditionals remain open. That's the simplest and catches the common case. Document.

   Hmm, but if an included file leaves a conditional open, the error surfaces at the end of the TU, pointing at... the EOF. Not great location info. Let me track, per open conditional, the location of the opening directive, and report E0013 at that location. Better.

   OK. Let me write.

   Also: should `#else` inside a already-taken block be an error? No, `#else` is normal. Multiple `#else`? In C, that's an error (with `#elif`). For our scope with only `#else`, a second `#else` should be diagnosed. Let me add: E0019? Hmm, ID sprawl. Let me fold: "duplicate `#else`" → could reuse E0012? No, E0012 is "`#else` without opener". A duplicate `#else` is different. Hmm. Let me just not diagnose duplicate `#else` in M2 and note it? No, that's sloppy.

   Ugh, I'm overthinking. Let me add E0019: duplicate `#else`. Hmm, or generalize E0012 to "`#else` is not valid here". That covers both "no opener" and "duplicate". Hmm, vague.

   Let me just add the IDs and move on:
   - E0010 unsupported preprocessor directive
   - E0011 `#endif` without a matching conditional
   - E0012 `#else` without a matching conditional
   - E0013 unterminated conditional block
   - E0014 malformed `#include`
   - E0015 cannot open include file
   - E0016 macro-like `#define` not supported
   - E0017 stray `#`
   - E0018 maximum `#include` depth exceeded
   - E0019 duplicate `#else`

   That's 10 new. OK.

   Hmm, actually, let me reconsider whether duplicate `#else` is worth an ID. It's a rare error. But the project values the catalogue and tests. Let me include it; it's one row.

   Alright. Writing now. I need to be efficient.

   Let me reconsider: am I overcomplicating by adding too many diagnostics? The user might prefer fewer. But the catalogue approach is established. Let me include them but keep the table tight.

   Let me write the response now. I'll structure it:
   1. License decision (D29) + note about SPDX identifier
   2. M2 architecture note (why pull-based lexer)
   3. New/changed source files
   4. Docs updates
   5. Tests
   6. Verification

   Let me keep code blocks accurate.

   Actually, I realize I should double-check one thing about the `#` detection rule and the M1 lexer: does the M1 lexer currently produce E0002 for `#`? Yes (default case in ScanOperator). So adding kPound changes that: `#` now produces kPound instead of E0002. Any M1 test that feeds `#`? No. Good.

   But wait — `tokens/unexpected-character` uses `@`. Still E0002. Good.

   Now, one more: the preprocessor must handle the case where a directive line is the *last* line without a trailing newline. SkipLine handles it.

   And: what if a directive appears at the very start of the file with no newline after? Fine.

   Let me write.

   For the `-I` option parsing in main.cc:
   ```cpp
   } else if (arg.compare(0, 2, "-I") == 0) {
   ```
   Careful: `arg.compare(0,2,"-I")` on a short string. Use `arg.rfind("-I", 0) == 0` (C++17 has string::rfind with pos). Or `arg.substr(0,2) == "-I"`. Let me use a helper `StartsWith(arg, "-I")`. Hmm, C++17 doesn't have starts_with. Use `arg.rfind("-I", 0) == 0`.

   Hmm, but `-I` attached: `-Idir`. And `-I` alone → need next arg. Let me handle:
   ```cpp
   if (arg.rfind("-I", 0) == 0) {
     if (arg.size() > 2) { include_paths.push_back(arg.substr(2)); }
     else { if (++i >= argc) usage error; include_paths.push_back(argv[i]); }
   }
   ```
   Careful with the loop index. The loop is `for (int i = 1; i < argc; ++i)`. Incrementing i inside is OK.

   Hmm, but what about `-I` with an empty value (`-I ` followed by nothing)? Edge. Skip.

   Also: should `-I` be accepted after input files? Yes, order doesn't matter.

   Let me write main.cc changes as a diff-style patch rather than the full file, to save space. Hmm, but the user has to apply it. Full file is safer. The file isn't huge. Let me provide the full main.cc.

   OK, writing now. I'll be as concise as I can while complete.

   Let me reconsider the response length budget. This is turn N of a long project. The user expects substantial output. I'll write it but keep prose tight.

   Let me draft the files.

   --- preprocessor.hh ---
   I'll include SPDX.

   Let me write carefully.

   Actually, one thing I should double-check: `std::set` needs `<set>`. And `std::string_view` needs `<string_view>`.

   Let me write the code now, for real.

   For `HandleInclude`, the recursion: we need to process the included file. But we're inside `ProcessUnit`'s token loop, which holds a `Lexer` on the stack. Recursing into `ProcessUnit` creates another Lexer. That's fine (separate stack frames). But the muting state is on the DiagnosticEngine (shared), so recursion is fine.

   Hmm, but there's a re-entrancy concern: `ProcessUnit` uses a member `Lexer* current_`? No, I'll pass the lexer by reference. Let me structure ProcessUnit to own the lexer locally and pass it to directive handling.

   But `HandleDirectiveLine` needs to call `SkipLine` on the current lexer AND possibly recurse (which processes another file). The recursion happens *inside* HandleInclude, before we SkipLine on the current lexer. Order: parse directive → if include, recurse → then SkipLine. Or SkipLine first then recurse. Either works. Let me SkipLine first (so the current lexer is positioned correctly regardless), then handle the directive. Hmm, but if we SkipLine first, and the directive is an include, the recursion processes the included file, then returns. Fine.

   Wait, but there's a subtlety: if we SkipLine first, the lexer's position advances past the directive line. Then recursion. Then the loop continues with the next token from the *current* lexer. Good.

   Hmm, but actually: do we even need SkipLine if the lexer is pull-based and we control it? Yes — the lexer would otherwise lex `<stdio.h>` and hit `.` → E0002. So SkipLine is essential.

   But hold on: for `#include "foo.h"`, the argument is a string literal, which the lexer would lex fine as kStringLiteral. But for `<stdio.h>`, the `.` breaks. So SkipLine is needed for angle includes at minimum. Let me SkipLine for all directives uniformly. Good.

   Hmm, but there's a catch: what if a directive line contains something the *preprocessor* needs to lex? No, we parse directives as text. Fine.

   OK. Also: after SkipLine, the lexer's `pos_` is at the start of the next line. The next `Next()` call skips whitespace (including the newline we consumed? we consumed it). Fine.

   Hmm, wait: SkipLine consumes the `\n`. So the lexer's pos_ is at the first char of the next line. Good.

   Now, what about a directive line that is the last line with no trailing newline? SkipLine leaves pos_ at end. Next() → AtEnd → EOF. Good.

   Let me write.

   I also need to handle: the `kPound` token for a stray `#` mid-line. The preprocessor diagnoses E0017 and drops the token. But then the lexer continues; the next token might be an identifier etc. Fine.

   Hmm, but if `#` is mid-line and we drop it, what about the rest of the line? It's lexed normally. E.g. `int x = 1; # ifdef FOO` → E0017 for `#`, then `ifdef` lexed as identifier, `FOO` as identifier. Messy but it's an error state. Fine.

   Alright, writing for real now. Let me produce the response.

   I'll keep the test table compact.

   Let me also make sure to update `docs/diagnostics.md` and `docs/decisions.md`.

   Decisions to add:
   - D29: License (MIT-Modern-Variant, SPDX). Note the text/identifier discrepancy.
   - D30: Preprocessor scope (flag defines, no macro expansion).  — already implied by language.md; record formally.
   - D31: Directive detection rule (first token on the line).
   - D32: Include search paths and `-I`.
   - D33: Maximum include depth (200) instead of cycle detection.
   - D34: Diagnostics suppressed inside skipped blocks.
   - D35: Null directive (`#` alone) is a no-op.
   - D36: Macro-like `#define` diagnosed, flag not defined.
   - D37: SourceManager dedupes by path.

   Hmm, that's a lot of decisions. Let me consolidate into fewer, broader ones to avoid sprawl:
   - D29: License
   - D30: Preprocessor scope and directive model (covers D30–D31, D35, D36)
   - D31: Include resolution and depth limit (covers D32–D33)
   - D32: Diagnostics in skipped blocks (D34)
   - D33: Source file identity (dedupe) (D37)

   Hmm, but the project records decisions granularly. Let me do D29–D35 granularly but concisely. Actually, let me group them under a few headings to keep it readable. I'll write D29 through D36 as short entries.

   OK, writing the response now. I need to stop planning and produce.

   Let me be careful about one more thing: the user's harness fix used `tests/${name}`. My docs update should reflect that. And I should confirm their fix is right (it is).

   Also I should acknowledge the LICENSE attachment and the `.txt` note.

   Let me write.

   Given the enormous scope, let me make sure I don't miss: SPDX headers on new files. New files: `src/pre/preprocessor.hh`, `src/pre/preprocessor.cc`. Add `// SPDX-License-Identifier: MIT-Modern-Variant`.

   Alright. Final response.

   Let me write the code files now, carefully.

   I'm going to write this out. Let me be disciplined about length: full code for the two new files and the lexer changes; patches for the rest.

   Actually, for main.cc I'll give the full file since it's the driver and changed meaningfully.

   Let me go.

   One last check on `DiagnosticEngine::set_muted`. If muted, `report()` returns early without counting or printing. The preprocessor toggles it. Need to ensure it's restored. I'll restore in ProcessFile's epilogue (RAII or explicit). Let me use a small RAII guard in the preprocessor to be safe. Hmm, or just explicit reset. Let me use explicit reset at the end of ProcessFile and also handle early returns. There are no early returns in ProcessFile. Fine.

   Hmm, but if an exception propagates... we don't use exceptions. Fine.

   Writing now.

   Let me reconsider `Token::spelling` for kPound: `"#"`. The lexer's ScanOperator default case currently diagnoses E0002 for `#`. I need to add `case '#': kind = kPound; break;` to that switch. Good.

   And TokenKindName gets `"pound"` appended.

   OK writing.

   Let me make sure the enum addition doesn't break the names array indexing. Append `kPound` at the end of the enum and `"pound"` at the end of the array. Good.

   Final answer time.

   Hmm, I realize this response will be very long. Let me try to keep it as tight as possible while complete. I'll use compact formatting.

   Let me write it.
