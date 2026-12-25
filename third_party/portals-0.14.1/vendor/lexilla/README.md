# Lexilla vendor source generator

`tools/generate_code_lexers.py` deterministically transforms a pinned upstream
Lexilla source tree into a private-namespace, allocation-bounded companion
source set for Portals. It is an offline source tool: it does not download
anything, invoke a compiler, execute lexers, or write outside the requested
NEW output directory.

## Pinned inputs and fail-closed checks

- `trusted-inputs.json` is the immutable trusted baseline for the pinned Lexilla
  tree. Its SHA256 is
  `909132ecaaff84a18f11b9e76fd0c8b47b66b32bc2146592c24df4f94cb58489`.
- `lexilla-dmis-in-place.patch` is the reviewed in-place DMIS source patch.
- Upstream Lexilla is not vendored here. Pass the pinned source tree explicitly
  with `--lexilla-root`; expected commit, archive URL/SHA256, all 160 input
  hashes, selected 154 inputs (29 lexlib files and 125 lexer files), and the
  applied patch are checked.
- Generation fails closed if the baseline hash, archive/pin metadata, any
  input hash, source selection, patch hunk, replacement count, allocation-form
  audit, module table, namespace audit, license hash, or filesystem check
  fails. Validation failures exit `1` before creating output. A filesystem failure
  during materialization can leave a partial newly created directory; inspect and
  remove that owned partial output before retrying. Invalid CLI arguments
  exit `2`. Existing output paths are refused rather than deleted or
  overwritten. `--dry-run` performs all validation and prints counts without
  creating output. `--help` requires no inputs and does no work.

## Generated output

A NEW output directory receives the transformed `lexlib/` and `lexers/`
sources, `vendor_lexers.cxx`, `manifest.json`, and the upstream `License.txt`.
It does not contain Scintilla public headers; repository/CMake integration owns
those headers, the materialized generated tree, and native build wiring.
`manifest.json` records input/output hashes, exclusion decisions, the DMIS
patch hash, and exact replacement totals.

- **Private namespace:** generated lexlib headers/sources and lexers use the
  private `portals_code_lexilla` namespace. The `Lexilla` identifier token is
  renamed only in code, preserving comments, literals, includes, and the
  upstream license. Lexer files wrap code after their last include; lexlib
  headers already provide namespace scope and are not double-wrapped. Lexlib
  headers are audited for helper code outside the namespace.
- **All 139 modules:** `vendor_lexers.cxx` is a fixed 139-entry module table
  with private module declarations and qualified addresses. All lexer module
  definitions are inside the private wrapper. `createVendorLexer` remains the
  unique `portals::detail` boundary; the public Scintilla `ILexer`/`IDocument`
  ABI is not renamed. No global `lmXXX` module objects remain.
- **Allocation wrappers:** generated code uses RAII budgeted arrays/containers
  and guarded allocation forms rather than raw local `new[]`/`delete[]`.
  Bounded requested heap means allocations requested through the private
  allocator are budgeted; it is not an RSS bound and does not account for OS
  pages, allocator overhead, or retained free memory.
- **Single pass versus restart behavior:** `CodeVendorSinglePassScope` is
  opt-in only around a fresh lexer's single full `Lex(0, EOF)`. Under that
  scope, restart-only history caches in CPP, Python, and Verilog are skipped
  while local active preprocessor definitions and `definitionsChanged` updates
  are preserved. Default editor, restart, incremental, and folding paths retain
  their original history behavior; `SparseState` and `FoldState` are not
  globally disabled.
- **Lazy token arrays:** Inno, Conf, and Crontab unconditionally allocated a
  full-input `char[length + 1]` word buffer. Generated sources replace those
  with token-local budgeted `CodeString` buffers (`clear`, `push_back`, and
  `c_str`), preserving escaping, case conversion, token boundaries, prefix
  tests, and reset cases. There is no truncation or fixed artificial token cap.
  Many ordinary short tokens avoid full-source allocation; one genuinely huge
  token may honestly exhaust the budget.
- **Canonical catalogue limits:** the language/keyword catalogue in
  `vendor/code-language-data` is metadata for canonical names, aliases, and
  keyword facts. Presence in the catalogue is not language qualification,
  complete grammar coverage, streaming accuracy, or runtime availability.
- **Licenses:** upstream `License.txt` is copied byte-for-byte into generated
  output and its hash is checked against the trusted baseline. Comments,
  literals, and upstream notices are preserved by the transform.

## Reproducible commands

Run from the repository root with placeholders replaced by local paths:

```powershell
python tools/generate_code_lexers.py --help
python tools/generate_code_lexers.py --lexilla-root <lexilla-source-tree> --trusted-inputs vendor/lexilla/trusted-inputs.json --dmis-patch vendor/lexilla/lexilla-dmis-in-place.patch --output <new-output-directory> --dry-run
python tools/generate_code_lexers.py --lexilla-root <lexilla-source-tree> --trusted-inputs vendor/lexilla/trusted-inputs.json --dmis-patch vendor/lexilla/lexilla-dmis-in-place.patch --output <new-output-directory>
```

The generator is deterministic for identical inputs. Choose a NEW
`<new-output-directory>` under an existing parent; do not point `--output` at an
existing tree.

Pure-Python negative tests that do not require a compiler:

```powershell
python tests/generate_code_lexers.py --help
python tests/generate_code_lexers.py --lexilla-root <lexilla-source-tree> --readonly
python tests/generate_code_lexers.py --lexilla-root <lexilla-source-tree> --work-root <existing-temp-directory>
```

Read-only mode writes nothing. Full test mode copies the 160 trusted inputs
into a unique temporary directory under `--work-root` (default: the system
temporary directory outside the source tree), mutates only that copy, checks
refusals/counts without touching the input tree, and removes only its own
temporary path. The test driver runs no compiler and performs no network
access.

## Scope and integration limits

This is a generic full-pass source transformer, not per-language semantic
verification. It produces source-sized files and source-sized disk metadata
(per-input hash records in `manifest.json`); it does not perform incremental,
partial, or streaming generation. Native compilation, all-module linking,
runtime language/style equivalence, bounded-heap checks, and coexistence with
the original upstream Lexilla implementation remain separate downstream gates.
Repository documentation links for `tools/generate_code_lexers.py` and
`tests/generate_code_lexers.py`, plus CMake/package integration for the new
generated tree and Scintilla headers, are owned by the integrating change and
are not modified by this vendor directory.

## Reviewed pinned lexer corrections

The generator applies exact-count, fail-closed corrections to six pinned modules:
Asymptote number state (3 anchors), MetaPost number/comment states (5), Magik
decimal state (3), PowerBASIC line-prefix preprocessing (3), Standard ML EOF
styling (1), and Gui4Cli EOF clipping/comment-to-command dispatch (19).
The EOF corrections exclude the lexer's sentinel from styling and never append
source bytes. Other lexer payloads remain unchanged by these grammar transforms.
The generated manifest records each replacement and output hash. Runtime
FULL/PREVIEW/output-one regressions cover these changes; arbitrary editor restarts
and Fold behavior are separate from the fresh complete-pass contract.
