# BHASA B Language Specification

Version: 0.1.0 Preview

## 1. Identity

BHASA B is a statically typed, native systems language for readable data-flow programs.
Its visual identity is a woven signal:

- **B**: the language name and short name.
- **Bands**: executable regions enclosed by `<| ... |>` instead of braces.
- **Threads**: compositions that run through a pipeline, marked `~>`.
- **Marks**: declarations and ownership transitions are explicit.
- **Slate and saffron**: planned developer-tool colors; slate represents compiler structure,
  saffron represents executable intent.

BHASA B does not copy the lexical, grammatical, or structural design of an existing language.
Its source form is defined by bands, bind marks, deed declarations, and result-first control flow.

## 2. Lexical Rules

- Source is UTF-8 text.
- Filenames use `.bhasa`.
- Whitespace between tokens is insignificant.
- Line comments begin with `;` and end at the line boundary.
- Nested block comments begin with `@[` and end with `]@`.
- Character literals use single quotes and string literals use double quotes.
- Numeric literals are decimal integers or decimal fractions. Underscores may separate digits.
- Identifiers begin with a Unicode letter or `_`, followed by Unicode letters, digits, or `_`.
- Keywords are reserved and case-sensitive.

## 3. Core Syntax

```bhasa
module greeting

bind title: String <- "BHASA B"
fixed orbit: Integer <- 42

deed greet(name: String) -> String
  <|
    yield "Namaste " + name
  |>

main
  <|
    when title != ""
      <| show title |>
    else
      <| show "unnamed" |>

    bind count: Integer <- 3
    repeat count
      <| show greet("B") |>
  |>
```

### 3.1 Variables and Constants

`bind name: Type <- expression` creates a mutable value.
`fixed name: Type <- expression` creates an immutable value.

### 3.2 Deeds

`deed name(parameters) -> Type` declares a function. Its executable band is enclosed by `<| ... |>`.
The statement `yield expression` transfers a result.

### 3.3 Conditions

`when condition <| ... |> otherwise <| ... |>`.
`otherwise` is used as the fallback arm. `else` is retained as a lexer alias during 0.x.

### 3.4 Loops

`repeat count` executes a band count times.
`while condition` executes while true.
`for value in collection` iterates a collection.
Collections use `seq[...]`, records use `record Name <| field: Type ... |>`.
Arrays and maps can also be read with `collection[index]`; map indexing uses a key
of the declared key type.

### 3.5 Records and Types

```bhasa
record Person
  <|
    name: String
    age: Integer
  |>
```

User-defined types are nominal. Generic declarations use `kind name<T>`.

### 3.6 Optional Values

Optional values use `Maybe<T>`. `none` represents absence. `present(value)` creates presence.

### 3.7 Modules and Imports

```bhasa
module app.main
use math [abs, floor]
use collections
```

### 3.8 Errors

```bhasa
attempt
  <| risky() |>
recover cause
  <| show cause.message |>
finally
  <| close_resource() |>
```

### 3.9 Concurrency

`spawn deed_call` creates a task. `await task` suspends for completion.
Channels use `relay<T>` and do not expose arbitrary shared-memory pointers.

### 3.10 Ownership

Default bindings transfer through resource ownership rules:

- `own` declares exclusive ownership.
- `borrow` declares a scoped read or mutable borrow.
- `share` creates an immutable runtime share.
- `release` explicitly ends a resource.

At Stage 1 these keywords are reserved, but ownership analysis starts in later milestones.

## 4. Operators

| Operator | Meaning |
|---|---|
| `<-` | bind/result assignment |
| `->` | return or data type |
| `=>` | pattern result |
| `~>` | pipeline composition |
| `+ - * / %` | arithmetic |
| `== != < <= > >=` | comparisons |
| `&& \|\| !` | logical operations |
| `&` | borrow/reference |
| `?` | optional marker in type syntax |
| `::` | qualified name |
| `.` | field access |
| `, : ;` | separators |

## 5. Type System

Core types: `Integer`, `Decimal`, `Boolean`, `Character`, `String`, `Array`, `Record`,
`Function`, `Maybe<T>`, `Void`, and user-defined nominal types.

`Integer` is 64-bit signed. `Decimal` is an implementation-defined binary64 value.
Booleans are exactly `true` and `false`. Strings are immutable UTF-8 sequences.
Arrays are mutable, ordered, bounds-checked sequences. `Map<K, V>` associates keys with
values, and `Set<T>` stores unique values. Generic collection types are invariant.

### 5.1 Collection Semantics

Source programs must declare concrete generic types for empty collections before typed
operations, for example `bind scores: Map<Integer, String> <- map_new()` or
`bind values: Array<Integer> <- []`. The type checker validates array element operations,
map keys and values, set items, and map indexes. An untyped empty array, `map_new()`, or
`set_new()` cannot be used for element/key/value-typed operations.

Map keys and set items must be `Integer`, finite `Decimal`, `Boolean`, `Character`, or
`String`. Decimal `-0.0` and `0.0` are the same key/item; non-finite decimals are rejected.
Keys/items use stable type-tagged canonical identity. Iterating a map or set follows that
canonical order, not insertion order; String keys/items retain UTF-8 byte-lexicographic
order. Arrays retain insertion order.

Equality is structural: arrays compare ordered elements; maps compare key/value contents;
sets compare membership; records compare nominal type and fields. Equal values have equal
stable runtime hashes. Map/set keys and items are limited to the hashable scalar types above,
so mutations cannot invalidate stored key identity.

`array_copy`, `map_copy`, and `set_copy` create a new outer collection with shallow element
or value references. Nested aggregates remain shared. Arrays, maps, and sets are reference
values when assigned; mutation through an alias is visible to all aliases. Runtime mutation
rejects reference cycles. Source-level static types are enforced at compile time; runtime
map/set operations also reject inconsistent established key, value, or item kinds.

The current source-callable collection intrinsics are:

| Intrinsic | Result and behavior |
|---|---|
| `array_size(a)` / `collection_length(c)` | `Integer` count |
| `array_set(a, i, v)` / `array_push(a, v)` | Mutate an array; return `Void` |
| `array_remove(a, i)` | Remove and return the indexed element |
| `array_contains(a, v)` / `array_index_of(a, v)` | Deep search; index returns `-1` if absent |
| `array_copy(a)` | Shallow array copy |
| `map_new()` / `set_new()` | Construct an empty collection; annotate its binding |
| `map_set(m, k, v)` / `map_get(m, k)` | Insert/update or fetch; missing fetch is a runtime error |
| `map_contains(m, k)` / `map_remove(m, k)` | Membership / remove and report whether present |
| `map_keys(m)` / `map_copy(m)` | Typed key array / shallow map copy |
| `set_add(s, v)` / `set_contains(s, v)` | Insert uniquely / test membership |
| `set_remove(s, v)` / `set_items(s)` / `set_copy(s)` | Remove, get a typed array, or shallow-copy |

Array and map indexes are read operations. Array writes/removal use the checked intrinsics;
map writes/removal use their corresponding keyed intrinsics. Invalid indexes and key/type
mismatches produce runtime diagnostics rather than unchecked access.

## 6. Compiler Pipeline

Source reader -> lexer -> parser -> AST -> semantics -> symbol resolution -> type checking
-> typed IR -> IR verification -> optimization -> bytecode generation -> bytecode verification
-> VM execution -> runtime services.

## 7. Initial CLI

The Stage-1 lexer will expose:

- `bhasac lex <file.bhasa>`: emit token names and source spans.
- `bhasac lex-tests`: run lexer tests.
- `bhasac parse <file.bhasa>`: lex and construct the syntax AST.
- `bhasac check <file.bhasa>`: lex, parse, and run semantic declaration/resolution analysis.
- `bhasac typecheck <file.bhasa>`: run the complete semantic and static type analysis pipeline.
- `bhasac ir <file.bhasa>`: lower a valid module to BHASA BAND-IR.

## 10. BAND-IR 0.1

BAND-IR is the original typed intermediate representation for BHASA B. It is not
LLVM-compatible and does not reuse LLVM instruction names or syntax.

- A module is a named collection of deed functions.
- A deed function has typed parameters, a typed result, and named basic blocks.
- A basic block is a sequence of explicit instructions.
- Virtual registers hold typed intermediate values.
- Locals use named local slots with type and source scope information.
- Constants use source text and typed constant values.
- `mark.const` creates a literal value.
- `copy.value` copies a value.
- `arith.calc` performs arithmetic.
- `compare.test` performs comparisons and logical tests.
- `thread.put` / `thread.get` operate on local slots.
- `array.weave`, `array.fetch`, and `array.place` operate on arrays.
- `deed.invoke` calls a deed.
- `branch.test` branches on a typed condition to two named blocks.
- `band.jump` transfers to a named block.
- `deed.yield` and `deed.finish` terminate deed results.
- Every instruction retains a source line, column, and span.

## 11. Optimization (0.1)

BHASA B supports optimization levels O0, O1, and O2.

- O0 performs no transformations.
- O1 performs folding, propagation, algebraic simplification, copy and CSE,
  dead-code removal, control-flow simplification, branch simplification,
  and unreachable-block elimination.
- O2 adds redundant-instruction elimination.

Every pass receives verified BAND-IR and verifies the result before the pipeline continues.
Side-effecting calls and local writes are never removed by DCE.

## 12. BBC Bytecode 1

BHASA B bytecode is the original BBC format. BBC files use the four-byte magic `BBC1`,
16-bit format version 1, a module name, typed constant pool, typed deed metadata,
fixed-width instructions, and source maps.

- A BBC instruction is 16 bytes: one opcode byte, three reserved bytes, and three
  32-bit operands plus a signed 32-bit branch/argument-base field.
- The constant pool supports integer, decimal, string, and Boolean constants.
- Functions declare result type, parameter types, register count, local count, and instructions.
- Branch targets are absolute instruction indexes.
- Deed calls identify a function index, argument count, and argument-register base.
- Unsupported IR instructions are rejected by bytecode lowering and are never silently skipped.
- `compile` writes `.bbc`, `emit` prints disassembly, and `disasm` decodes a `.bbc` file.

## 8. Parser Grammar (0.1)

Parser design decisions:

- The parser is independent of AST execution and type checking.
- `<| ... |>` is an explicit band delimiter for declaration and statement bodies.
- Modules and imports are top-level.
- Declarations include binds, fixed binds, deeds, records, kinds, and `main`.
- Statements include binding, yields, returns, throws, conditions, loops, recovery,
  concurrency, and display expressions.
- Expressions use a precedence ladder: pipeline, logical OR/AND, equality, comparison,
  addition, multiplication, unary, postfix call/member/index, then primary values.
- Parser recovery reports diagnostics and resynchronizes at declaration or statement
  boundaries. It never invents or executes a semantic value.

## 9. Static Type System (0.1)

Type-system design decisions:

- Primitive compatibility is exact; BHASA B does not silently widen Integer to Decimal.
- Records are nominal: two records are compatible only when they have the same declared name.
- Arrays are homogeneous and invariant in their element type.
- Generic kind arguments are invariant; no implicit covariance or contravariance is defined.
- `Maybe<T>` accepts `T`, another compatible `Maybe<T>`, or `none`.
- Deed/function types compare parameter count, parameter types, and return type exactly.
- A binding with a declared type must match its initializer without implicit conversion.
- A binding without a declared type infers one from its initializer.
- `+` supports matching Integer, matching Decimal, or matching String operands.
- Logical operators require Boolean operands. Arithmetic operators require Integer or Decimal,
  except string concatenation is supported with `+`.
- Array indexing requires Integer and yields the array element type. Map indexing
  requires its declared key type and yields the mapped value type.

## 12.1 Standard Library Native Contract

Built-in modules are `Core`, `Math`, `Text`, `Collections`, `Filesystem`, `Time`,
`Random`, `System`, and `Testing`. Import declarations accept and validate these names.
Stage-1 source calls use bare native names and are resolved by the runtime native registry.
Native IDs are append-only. Existing IDs 1–28 remain unchanged; stdlib native IDs begin at 29.

Core functions provide output/input, type inspection and conversion, and assertions.
Math functions support matching numeric types and binary64 trigonometry/logarithms.
Text functions preserve UTF-8 and use scalar indexes for existing slice/find operations;
ASCII case conversion is implemented explicitly and non-ASCII bytes remain unchanged.
Collection utilities reuse RuntimeHeap arrays, maps and sets; predicate-based deed
transformation is not yet part of the native ABI.
Filesystem operations use C++20 filesystem and checked file streams.
Time, random, and system APIs use native C++ libraries and expose deterministic seed support.
Testing functions maintain in-process test registration/report state.

## 13. Runtime and BVM Bridge (0.1 draft)

The runtime is implemented in C++20 as part of the native BHASA B system; it does not
delegate language execution to another runtime. The BVM uses the same `RuntimeValue`
representation as the runtime core.

### Public C++ API

- `RuntimeError(code, message)` carries a stable diagnostic code alongside the message.
- `RuntimeString::from_utf8(bytes)` validates UTF-8 and rejects malformed, overlong,
  surrogate, and out-of-range encodings. `bytes()` returns the original UTF-8 bytes;
  `byte_size()` counts bytes and `length()` counts Unicode scalar values.
- `RuntimeString::concat(other)` concatenates validated strings. `slice(start, count)`
  uses zero-based Unicode scalar indexes, clamps `count` to the remaining string, and
  rejects a start past the string length. `find(needle, start)` returns a zero-based
  Unicode scalar index or no result; an empty needle matches at `start`.
  Equality compares the exact UTF-8 byte sequence; no Unicode normalization is implied.
- String literal delimiters are not part of the resulting value. The parser decodes
  `\n`, `\r`, `\t`, `\\`, and `\"` escapes after lexing.
- `RuntimeValue` represents Void, Integer, Decimal, Boolean, Character, String, Array,
  Map, Set, and Record values. Typed accessors reject the wrong kind with `R0001`.
  Characters are Unicode scalar values; surrogate code points and values above U+10FFFF
  are rejected.
- `RuntimeHeap` creates mutable arrays, maps, sets, and immutable nominal records. Arrays
  support checked indexed reads/writes, append, removal, search, and shallow copy. Maps and
  sets use hashable scalar types (`Integer`, finite `Decimal`, `Boolean`, `Character`, or
  `String`) as keys/items. Decimal signed zero is normalized; non-finite decimal keys are
  rejected. Map/set iteration follows deterministic type-tagged canonical key order.
- `RuntimeValue::equals` implements structural equality for arrays, maps, and sets, and
  nominal field equality for records. `RuntimeValue::hash` returns a stable structural hash
  consistent with equality. Map/set key identity uses canonical encoding rather than relying
  on a lossy hash alone. `array_copy`, `map_copy`, and `set_copy` copy the outer container;
  nested aggregate values remain shared. Runtime map/set values remember their first inserted
  runtime kinds and reject later inconsistent key/value/item kinds with `R2013`.
- Mutable aggregate insertion checks for reference cycles and reports `R2009`. Checked array
  indexes report `R2001`; missing map lookup reports `R2005`; unsupported map/set key values
  report `R2012`. Static source types enforce complete generic parameter compatibility.
- `RuntimeMemorySnapshot` reports aggregate allocations, live aggregates, and an estimated
  aggregate-storage byte count. The estimate excludes allocator metadata and string payloads.

### Source-Level Runtime Operations

The current compiler registers these native operations for source calls:

- Text: `text_length(String) -> Integer`, `text_find(String, String) -> Integer`
  (`-1` when absent), and `text_slice(String, start: Integer, count: Integer) -> String`.
- Arrays: `array_size(Array<T>) -> Integer`, `array_set(Array<T>, Integer, T) -> Void`,
  `array_push(Array<T>, T) -> Void`, `array_remove(Array<T>, Integer) -> T`,
  `array_contains(Array<T>, T) -> Boolean`, `array_index_of(Array<T>, T) -> Integer`
  (`-1` when absent), and `array_copy(Array<T>) -> Array<T>`.
- Maps: `map_new()` creates an empty map whose binding must declare `Map<K, V>`;
  `map_set(Map<K, V>, K, V) -> Void`, `map_get(Map<K, V>, K) -> V`,
  `map_contains(Map<K, V>, K) -> Boolean`, `map_remove(Map<K, V>, K) -> Boolean`,
  `map_keys(Map<K, V>) -> Array<K>`, and `map_copy(Map<K, V>) -> Map<K, V>`.
- Sets: `set_new()` creates an empty set whose binding must declare `Set<T>`;
  `set_add(Set<T>, T) -> Void`, `set_contains(Set<T>, T) -> Boolean`,
  `set_remove(Set<T>, T) -> Boolean`, `set_items(Set<T>) -> Array<T>`, and
  `set_copy(Set<T>) -> Set<T>`.
- Iteration helpers: `collection_length(collection) -> Integer` and
  `collection_at(collection, index: Integer)`, used by `for` lowering. Arrays yield elements;
  maps yield keys; sets yield items. `array[index]` and `map[key]` are checked read operations.
- `show value` is observable through the BVM output buffer. Record values are constructed
  positionally in declaration field order (for example `Person("Asha", 8)`) and support
  checked field reads (for example `person.age`).

BBC opcode `CALL_NATIVE` is `0x63`; it carries a destination register, argument count, native
ID, and base register for a contiguous argument window. BBC format version remains 1, and
existing non-native BBC 1 programs retain their encodings. Native ABI IDs and arities are
defined in the C++ runtime registry and checked by the bytecode verifier before execution.
This bridge is not yet a complete standard library: filesystem, time, random, system,
the package manager and package installation remain unimplemented. Core, Math, Text,
Collections, Filesystem, Time, Random, System, and Testing native APIs are implemented;
predicate-based array filter/map operations remain separate runtime/deed integration work.

Collection native IDs added in this milestone are stable:

| ID | Native |
|---:|---|
| 21 | `array_remove` |
| 22 | `array_contains` |
| 23 | `array_index_of` |
| 24 | `array_copy` |
| 25 | `map_remove` |
| 26 | `map_copy` |
| 27 | `set_remove` |
| 28 | `set_copy` |

Aggregate values are reclaimed by C++ shared ownership when no value refers to them. No
tracing collector is used; cycle prevention keeps reference graphs reclaimable. Optional
runtime values and the full standard-library module set remain future work.

