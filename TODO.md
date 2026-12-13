# TODO

## Completed

- [x] Inspect environment
- [x] Write initial language specification
- [x] Write architecture
- [x] Create project structure
- [x] Implement lexer milestone
- [x] Implement independent parser and AST milestone
- [x] Implement semantic analysis milestone
- [x] Implement independent static type system
- [x] Implement typed BAND-IR generation and verification
- [x] Implement BBC bytecode generation, serialization, disassembly, and verification
- [x] Add the first runtime core: tagged values, UTF-8 strings, arrays/records,
  structured runtime errors, and heap lifetime diagnostics
- [x] Unify BVM and runtime values and add a verified native-call ABI
- [x] Complete source-to-BVM collections: typed map indexing, array/map/set mutation,
  insertion, removal, searching, iteration, copying, structural equality/hash, runtime
  diagnostics, and lifetime tests

## Next

- [x] Implement and test Core, Math, Text, and Collections standard-library natives
- [x] Implement and test Filesystem, Time, Random, System, and Testing natives
- [x] Add source-level standard-library imports and end-to-end `.bhasa` execution
- [ ] Add native deed/predicate callbacks for array filtering and mapping
- [ ] Expand Text uppercase/lowercase beyond ASCII with a complete Unicode mapping
- [ ] Add source reader independent tests
- [ ] Add AST and parser round-trip tests
- [ ] Add developer tools

