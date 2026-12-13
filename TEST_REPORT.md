# Test Report

## 2026-12-12

Initial native lexer milestone:

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Automated executable: `build-verify/lexer_tests.exe`
- Automated result: 31 PASS, 0 FAIL
- Verified behavior: keywords, types, declarations, band operators, numeric literals,
  strings, nested comments, UTF-8 identifiers, comparison operators, EOF, and diagnostics.
- CLI smoke: `bhasac lex examples/hello.bhasa` emits tokens and source positions.

## 2026-12-12 Parser Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer regression: 31 PASS, 0 FAIL.
- Parser suite: 35 PASS, 0 FAIL.
- Covered: modules, imports, binds, deeds, parameters, records, generics, entry bands,
  conditions, loops, arrays, optional types, precedence, AST structure, invalid syntax,
  declaration recovery, and lexer-to-parser integration.
- CLI smoke: `bhasac parse examples/hello.bhasa`.

## 2026-12-12 Semantic Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer regression: 31 PASS, 0 FAIL.
- Parser suite: 35 PASS, 0 FAIL.
- Semantic suite: 24 PASS, 0 FAIL.
- CTest regression: 3 suites passed, 0 suites failed.
- Covered: valid programs, scope visibility, undefined identifiers, duplicate bindings,
  duplicate deeds, duplicate parameters, duplicate records and fields, generic parameters,
  unknown types, call arity, module resolution, control-flow conditions, and return/binding
  type mismatches.
- CLI smoke: `bhasac check examples/hello.bhasa`.

## 2026-12-12 Type System Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer regression: 31 PASS, 0 FAIL.
- Parser suite: 35 PASS, 0 FAIL.
- Semantic suite: 24 PASS, 0 FAIL.
- Type suite: 20 PASS, 0 FAIL.
- CTest regression: 4 suites passed, 0 suites failed.
- Covered: primitive types, exact assignments, arrays, records, kinds, optionals,
  user-defined types, generic declarations, deed signatures, argument checking,
  result checking, operators, collection consistency, inference, and undefined types.
- CLI smoke: `bhasac typecheck examples/hello.bhasa`.

## 2026-12-12 Typed IR Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer baseline: 31 PASS, 0 FAIL.
- Parser baseline: 35 PASS, 0 FAIL.
- Semantic baseline: 24 PASS, 0 FAIL.
- Type baseline: 20 PASS, 0 FAIL.
- IR suite: 20 PASS, 0 FAIL.
- IR verifier suite: 31 PASS, 0 FAIL.
- CTest regression: 5 suites passed, 0 suites failed.
- IR verification: module, deed, block, and branch-target structure tested.
- CLI smoke: `bhasac ir examples/hello.bhasa`.

## 2026-12-12 Optimization Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer baseline: 31 PASS, 0 FAIL.
- Parser baseline: 35 PASS, 0 FAIL.
- Semantic baseline: 24 PASS, 0 FAIL.
- Type baseline: 20 PASS, 0 FAIL.
- IR/verifier suite: 31 PASS, 0 FAIL.
- Optimizer suite: 24 PASS, 0 FAIL.
- CTest regression: 6 suites passed, 0 suites failed.
- Passes demonstrated: constant folding, constant propagation, DCE, unreachable-block
  elimination, algebraic simplification, copy propagation, CSE, control-flow simplification,
  branch simplification, and redundant-instruction elimination.
- CLI smoke: `bhasac optimize examples/hello.bhasa O0|O1|O2`.

Before/after example:

```text
Before: arith.calc + thread.value%1 thread.value%2
After:  mark.const folded "5"
```

## 2026-12-12 Bytecode Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer baseline: 31 PASS, 0 FAIL.
- Parser baseline: 35 PASS, 0 FAIL.
- Semantic baseline: 24 PASS, 0 FAIL.
- Type baseline: 20 PASS, 0 FAIL.
- IR/verifier baseline: 31 PASS, 0 FAIL.
- Optimizer baseline: 24 PASS, 0 FAIL.
- Bytecode suite: 26 PASS, 0 FAIL.
- VM suite: 19 PASS, 0 FAIL.
- CTest: 7 suites passed, 0 suites failed.
- CLI: `compile`, `emit`, and `disasm` smoke passed.

## 2026-12-12 BAND-IR Verifier Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer: 31 PASS, 0 FAIL.
- Parser: 35 PASS, 0 FAIL.
- Semantic: 24 PASS, 0 FAIL.
- Type system: 20 PASS, 0 FAIL.
- IR construction and verifier suite: 31 PASS, 0 FAIL.
- CTest: 5 suites passed, 0 suites failed.
- Covered: module/function/block structure, duplicate blocks and functions,
  branch targets, terminators, undefined and duplicate registers, register/local types,
  operand types, deed calls, argument and return types, unreachable blocks,
  malformed instructions, and source-aware diagnostic codes.

## 2026-12-12 BVM Milestone

- Build environment: Visual Studio 2026 MSVC 19.51, C++20, CMake/Ninja.
- Lexer: 31 PASS, 0 FAIL.
- Parser: 35 PASS, 0 FAIL.
- Semantic: 24 PASS, 0 FAIL.
- Type system: 20 PASS, 0 FAIL.
- IR/verifier: 31 PASS, 0 FAIL.
- Optimizer: 24 PASS, 0 FAIL.
- Bytecode: 26 PASS, 0 FAIL.
- VM suite: 19 PASS, 0 FAIL.
- CTest: 8 suites passed, 0 suites failed.
- End-to-end: `bhasac compile examples/hello.bhasa`, `bhasa run-source examples/hello.bhasa`,
  and `bhasa run examples/hello.bbc` completed successfully.
- Correction: the VM executable currently reports 20 assertions, not 19.

## 2026-12-12 Runtime Core Milestone

- Baseline before changes: all 8 existing test executables passed, with 217 assertions
  passed and 0 failed (lexer 35, parser 36, semantic 24, type 20, IR 31, optimizer 25,
  bytecode 26, VM 20). CTest was unavailable on PATH, so each configured executable was
  run directly.
- Added `runtime_tests` for runtime value kinds and checked access, Unicode scalar
  characters, UTF-8 validation and string operations, arrays, nominal records, runtime
  errors, and allocation/lifetime snapshots.
- Runtime suite: 31 PASS, 0 FAIL.
- Complete regression: 9 executables passed, 0 failed; 248 assertions passed, 0 failed.

## 2026-12-12 BVM Runtime Integration

- Build: C++20 Debug build with Visual Studio 18 and CMake/Ninja succeeded.
- Complete regression: 9/9 CTest suites passed.
- Assertion totals: lexer 35, parser 36, semantic 24, type 20, IR 31,
  optimizer 25, bytecode 26, VM 32, runtime 31; 260 passed, 0 failed.
- End-to-end source tests executed native text operations, decoded string escapes,
  mutable arrays, positional record construction and field reads, maps, sets, array
  and set iteration, runtime bounds errors, aggregate allocation/lifetime tracking,
  and continuation after conditionals and loops.
- CLI smoke test: compiled a temporary copy of `examples/hello.bhasa` to BBC, ran
  that BBC with `bhasa run`, and ran the source with `bhasa run-source`. Both printed
  `Namaste B` three times; temporary test files were removed. The smoke test was
  repeated after the control-flow continuation fix and passed.
- This milestone verifies the BVM/runtime bridge and tested source operations. It does
  not mark the planned standard-library modules or package system complete.

## 2026-12-12 Complete Collections Milestone

- Audit baseline: 9/9 CTest suites passed before changes.
- Build: C++20 Debug build with Visual Studio 18 and CMake/Ninja succeeded.
- Complete regression: 9/9 CTest suites passed.
- Assertion totals: lexer 35, parser 36, semantic 24, type 24, IR 31,
  optimizer 25, bytecode 26, VM 35, runtime 58; 294 passed, 0 failed.
- Runtime checks cover deep array/map/set equality and consistent stable hashes,
  scalar key restrictions, decimal signed-zero normalization, set uniqueness,
  collection search/removal/copy, map/set runtime type diagnostics, cycle prevention,
  compatible UTF-8 lexical ordering for string map/set keys, and aggregate lifetime tracking.
- Type checks cover generic maps/sets, map indexing, mismatched keys/items, unsupported
  unhashable types, and rejecting typed operations on untyped empty arrays/maps/sets.
- End-to-end `.bhasa` tests cover array mutation/search/indexing/copy, integer-key map
  insertion/lookup/indexing/removal/copy/iteration, set uniqueness/removal/copy/iteration,
  missing map keys, and continuation through the existing bytecode/BVM pipeline.
- CLI smoke: `bhasac compile` + `bhasa run` and `bhasa run-source` both executed a
  typed map/set program and printed `seven` and `1`.
- BBC remains version 1; collection native IDs 21–28 were appended without changing
  existing native IDs or non-native instruction encodings.

## 2026-12-12 Standard Library Milestone

- Audit baseline: 9/9 CTest suites passed before changes.
- Build: C++20 Debug build with Visual Studio 18 and CMake/Ninja succeeded.
- Complete regression: 9/9 CTest suites passed.
- Assertion totals: lexer 35, parser 36, semantic 24, type 26, IR 31,
  optimizer 25, bytecode 26, VM 39, runtime 68; 310 passed, 0 failed.
- Executable native coverage: Core output/input/type/conversion/assertions, Math helpers,
  Text search/split/join/replace/trim/case/compare, collection sort/find/copy/equality,
  real file read/write/append/list/path operations, time, random, system, and testing.
- Source-to-BVM coverage includes nine built-in import declarations, module-qualified
  import parsing, typed native calls, filesystem I/O, time formatting, platform values,
  random seeding, test registration/reporting, and invalid native arguments.
- Real example: `examples/stdlib_demo.bhasa` compiled and executed through both
  `bhasac compile` → `bhasa run` and `bhasa run-source`.
- Remaining documented limitations: array filtering/mapping predicates require native
  deed/predicate callbacks; full Unicode case mappings remain future work beyond the
  implemented ASCII case conversion. Package manager, formatter, debugger, LSP and
  self-hosting remain separate milestones.

## 2026-12-12 BHASA B v0.1.0 Preview Release

- Windows Release build: Visual Studio 18 MSVC 19.51, C++20, CMake/Ninja.
- Release CTest: 9/9 suites passed, 0 suites failed.
- Release assertion totals: lexer 35, parser 36, semantic 24, type 26, IR 31,
  optimizer 25, bytecode 26, VM 39, runtime 68; 310 passed, 0 failed.
- Packaging: `bhasac.exe`, `bhasa.exe`, C++ static compiler library, examples,
  configuration metadata, README, installation guide, specification, architecture,
  standard-library reference, changelog, and test report.
- Archive: `release\BHASA-B-v0.1.0-preview-windows-x64.zip`.
- Clean-directory verification: the archive was extracted into a separate directory
  that did not contain project build directories or source executables. Packaged
  binaries reported `BHASA B v0.1.0 Preview`.
- Clean compiled/run verification:
  `bhasac compile examples\hello.bhasa` succeeded.
  `bhasa run examples\hello.bbc` printed `Namaste B` three times.
  `bhasa run-source examples\hello.bhasa` printed `Namaste B` three times.
  `bhasac compile examples\stdlib_demo.bhasa` succeeded.
  `bhasa run-source examples\stdlib_demo.bhasa` executed Core, Math, Text, Collections,
  Random, System, Time, Filesystem, and Testing calls and reported `Tests: 1/1 passed`.
- Release verification result: PASS.
- Known Preview limitations: package manager, formatter, debugger, LSP, VS Code extension,
  package registry, and self-hosted compiler are not included; array filter/map predicates
  and complete Unicode case mappings require later implementation; input is line-oriented.

## 2026-12-12 String-to-Integer Runtime Fix

- Fixed `to_integer(String)` in the native runtime. Valid signed decimal strings now
  accept surrounding ASCII whitespace and optional `+` or `-`; at least one digit is
  required; signed 64-bit overflow and invalid trailing characters produce `R4001`.
- Added runtime regressions for `12`, `-42`, `+7`, whitespace, signed minimum,
  empty/whitespace-only input, invalid suffixes, and overflow.
- Added source-to-BVM regressions for positive, negative, whitespace, and invalid
  String-to-Integer conversion.

