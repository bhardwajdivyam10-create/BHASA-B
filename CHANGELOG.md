# Changelog

## Unreleased

### Runtime input reliability

- Keep `input()` prompt output visible before reading standard input.
- Report `R4003` when standard input reaches EOF instead of returning an empty string.
- Add runtime regression checks for successful line input and standard-input EOF.
- Document the standard-input EOF behavior.

## 0.1.0 - 2026-12-12

### Preview Release

- Added Windows preview packaging, `bhasac --version`, `bhasa --version`, installation
  instructions, configuration metadata, runnable examples, release documentation, and
  a clean release archive workflow.

- Established BHASA B specification draft.
- Established stage-by-stage architecture and C++20 native-tool bootstrap.
- Added project structure and initial build configuration.
- Added the first lexer implementation and lexer test executable.
- Added the independent parser, AST source spans, syntax diagnostics, and parser test executable.
- Added the semantic analysis engine with scope hierarchy, symbol resolution,
  declaration validation, control-flow checks, expression inference, and semantic diagnostics.
- Added the independent static type system with primitive, array, record, kind,
  function/deed, optional, and nominal user-defined type representations.
- Added the original typed BAND-IR module, basic blocks, virtual registers, AST lowerer,
  text printer, and IR verifier.
- Replaced the structural-only IR verifier with a rigorous CFG and definition/use verifier.
- Added the independent BAND-IR optimizer pipeline with O0/O1/O2 levels and
  ten deterministic optimization passes.
- Added the original BBC 1 bytecode generator, serializer, disassembler,
  bytecode verifier, and compile/emit/disasm CLI commands.
- Added the independent BVM runtime with verified BBC loading, typed values,
  frames, calls, arithmetic, comparisons, branches, locals, arrays, repeat execution,
  runtime bounds, and source/BBC CLI execution.
- Added the first standalone C++20 runtime core: tagged values, validated UTF-8 strings,
  immutable array and nominal-record storage, structured errors, and heap lifetime
  diagnostics.
- Unified BVM values with runtime values and added the verified BBC native-call ABI,
  source-level text/array/map/set/record operations, `show` output, and array/map/set
  iteration. Control-flow lowering now resumes statements after conditionals and loops,
  with source-to-BVM regression coverage. String literals now enter the AST as decoded
  contents; the core runtime collections are connected through source-to-BVM integration
  tests. Standard-library modules remain staged follow-up work.
- Completed the collections milestone: arrays now support safe removal, search, shallow
  copy, and structural comparison; maps and sets accept typed scalar keys/items beyond
  strings, with deterministic iteration, insertion/removal/search/copy, map indexing,
  structural equality and stable hashes. Added static generic checks, runtime type/key
  diagnostics, cycle protection, and source-to-BVM regressions. Standard-library module
  imports remain a separate milestone.
- Implemented the Standard Library milestone native surface: Core print/input/type/conversion/assertions,
  Math constants and helpers, Unicode-aware existing string operations plus replace/split/join/trim
  and ASCII case conversion, collection sorting/search/copy/equality, filesystem file/path APIs,
  time and formatting, seeded random generation, system arguments/platform/environment/runtime,
  and testing registration/assert/report support. Added module import parsing fixes, source
  integration tests, runtime unit coverage, and runnable `examples/stdlib_demo.bhasa`.
- Fixed `to_integer(String)` runtime parsing: it now trims ASCII whitespace, accepts
  optional explicit signs, validates decimal digits, rejects empty/invalid/out-of-range
  strings with `R4001`, and passes runtime and source-to-BVM regressions.



## Unreleased - Standard Input Prompt Fix

- Fixed interactive `input()` execution so output queued by `print`/`println` is
  flushed to the console before the VM waits for a line from standard input.
- Added `input_calculator.bhasa` as a keyboard-input example using `input()` and
  `to_integer()`.
