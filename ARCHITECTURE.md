# BHASA B Architecture

## Implementation Choice

Stage 1 and Stage 2 use C++20 and a native executable toolchain. C++ was selected because
it provides deterministic native builds, explicit memory control, no external runtime
dependencies, and suitable performance on the target Intel i5 hardware. PowerShell is used
only for Windows automation.

BHASA B is not implemented as a wrapper or transpiler. C++ implements the compiler and VM;
BHASA B source retains independent syntax and semantics.

## Repository Layout

```text
BHASA-B/
  include/bhasa/
  src/
  tests/
  tools/
  examples/
  third_party/
  scripts/
  docs/
  CMakeLists.txt
```

## Stage-1 Components

### SourceReader

Reads UTF-8 source bytes, normalizes CRLF for offsets, records original line and column,
and rejects invalid UTF-8 before lexical analysis.

### Lexer

The lexer is an independent, streaming cursor over `SourceText`. It emits `Token` objects
with token kind, text, and 1-based source positions. It reports `LexicalDiagnostic` objects
instead of terminating on the first malformed token.

### Diagnostic Model

Diagnostics have stage, severity, code, message, file, line, column, and span length.
Stages include `source`, `lexer`, `parser`, `semantic`, `types`, `ir`, `bytecode`, `vm`,
and `runtime`.

### Semantic Analyzer

The semantic engine performs two independent passes. The declaration pass creates module,
record, kind, deed, and binding symbols in the root scope and detects duplicate declarations.
The resolution pass creates nested scopes for deed bands and statement bands, resolves
identifiers, validates deed parameters and return expressions, checks control-flow
conditions and collection types, and performs expression type inference.

### Static Type Engine

The type engine is separate from the semantic analyzer and receives the parsed AST after
semantic passes. It maintains a type environment with lexical scopes, resolves AST type
nodes, represents primitive and structured types as `BType` values, and checks expression
and declaration compatibility.

Compatibility is exact: BHASA B performs no implicit Integer-to-Decimal or String-to-other
conversions. Arrays and generic kinds use invariant type arguments. Map keys and set items
are restricted to hashable scalar types; empty arrays/maps/sets require declared generic
types before element-typed operations. Map indexing checks the declared key type and yields
the value type. Records are nominal by record name. `Maybe<T>` accepts presence of `T` or `none`.
Deed types compare parameter and result types exactly. Binding initialization is checked
against declared or inferred types, and arithmetic/logical operators are validated by
operand kind.

### BAND-IR

BAND-IR is a typed, block-oriented representation with the module `IrModule`, deed
functions, named `IrBlock` basic blocks, virtual registers, local slots, and explicit
`IrInstruction` records. AST lowering is implemented by `IrLowerer`. Expressions produce
typed virtual registers; statements create locals, branches, calls, collections, yields,
and jumps. The verifier checks module/function/block structure and branch targets.
Source spans are copied to every instruction and block.
The verifier builds a block-name CFG, computes successors and predecessors, and traverses
reachable blocks from the entry block. It validates function signatures, duplicate names,
block uniqueness and termination, branch targets, register definitions and uses, local slots,
instruction operand shapes and types, deed call signatures, return types, and unreachable
blocks.

## Compiler Pipeline

1. Source reader
2. Independent lexer
3. Recursive parser
4. Immutable AST
5. Semantic analyzer
6. Symbol resolver
7. Type checker
8. Typed IR
9. IR verifier
10. Optimizer
11. Bytecode generator
12. Bytecode verifier
13. Virtual machine
14. Runtime

Each stage is compiled into separate modules and receives interface tests before later stages
depend on it.

## BVM Execution Model

The BVM uses explicit call frames, indexed registers and locals, checked heap objects, and
native runtime bridges. Bytecode calls use a contiguous argument-register window; the
verifier checks native IDs, arity, register ranges, and control-flow targets.

## Memory Model

BHASA B runtime work is staged so ownership and observable behavior are tested before
standard-library functions are exposed:

1. **Runtime core (implemented):** checked tagged values, UTF-8 strings, mutable arrays,
   generic maps and sets, nominal records, structural equality/hash, structured runtime
   errors, and allocation/lifetime snapshots.
2. **BVM integration (implemented):** `VmValue` aliases `RuntimeValue`; BBC `CALL_NATIVE`
   uses a stable native-ID ABI, and runtime failures retain their codes and source locations.
3. **Source operations (implemented):** typed array/map indexing, mutation, insertion,
   removal, search, shallow copy, structural comparison, and array/map/set iteration have
   source-to-bytecode-to-BVM tests.
4. **Library modules (remaining):** Core, Math, Text, Collections, Filesystem, Time, Random,
   System, and Testing native APIs are implemented through the shared native registry.

The runtime uses `std::variant` for primitive payloads and shared aggregate objects. C++ RAII
releases aggregate storage when the last value is gone; the heap retains weak references for
diagnostics only. Arrays are ordered and mutable. Map/set identity is a deterministic,
type-tagged canonical encoding of hashable scalar values (`Integer`, finite `Decimal`,
`Boolean`, `Character`, and `String`); map and set iteration follow that encoding, with
String order remaining UTF-8 byte-lexicographic for compatibility. Decimal
signed zero is normalized. Structural `RuntimeValue::equals` and `RuntimeValue::hash` cover
primitive values, arrays, maps, sets, and nominal records; equal values produce equal hashes.
Copies have independent outer storage but share nested aggregate values. Map/set runtime
objects remember the first inserted key/value/item kinds and reject later mismatches. Mutable
array and map insertion checks the aggregate graph (including record fields) to prevent
reference cycles. Records are immutable. Memory snapshots estimate tracked aggregate storage
and exclude allocator metadata and string payload allocations. The native bridge provides
core operations, not the complete standard library.

## Build and Test Strategy

The primary build command is CMake. PowerShell scripts initialize the Visual Studio
environment and invoke CMake where CMake is not already on `PATH`.

Tests are native executables. Lexer tests are initially self-contained and run without an
external test framework.

### Optimization Engine

The optimizer uses an `IrOptimizationPass` interface and a deterministic
`OptimizationPipeline`. O0 performs no transformations, O1 applies the main safety
preserving pass set, and O2 additionally applies redundant-instruction elimination.
The pipeline verifies input and changed output, reports per-pass names and aggregate
statistics, and never removes side-effecting deed calls or local writes.

### BBC Bytecode Engine

The bytecode stage lowers verified and optionally optimized BAND-IR into a separate
`BbcModule`. It maps IR registers and locals to dense indexes, interns constants,
encodes deed calls, and resolves block names to absolute instruction indexes.
`serialize_bbc` and `deserialize_bbc` provide versioned binary file I/O.
`BytecodeVerifier` independently validates opcodes, operands, constant and function
indexes, branch targets, register/local ranges, call metadata, return rules, and
terminator placement.

