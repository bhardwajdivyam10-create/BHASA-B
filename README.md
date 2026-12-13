# BHASA B v0.1.0 Preview

BHASA B is a native C++20 implementation of an original systems and data-flow
programming language. It includes a lexer, parser, AST, semantic analyzer,
static type checker, typed BAND-IR, optimizer, BBC bytecode compiler, and BVM
runtime.

## Preview status

This is a public Preview Release. The compiler and runtime are executable, but
this preview is not a complete language ecosystem:

- Package manager, formatter, debugger, Language Server Protocol, and VS Code
  extension are not included.
- The compiler is not self-hosted.
- Unicode case conversion is ASCII-only.
- Standard-library array filtering and mapping with deed predicates is not
  implemented.
- The package manager and package registry are not implemented.

## Quick start

On Windows, add the extracted `bin` directory to `PATH`, then run:

```powershell
bhasac --version
bhasa --version
bhasac compile examples\hello.bhasa
bhasa run examples\hello.bbc
bhasa run-source examples\hello.bhasa
```

The compiler and runtime commands produce native executable behavior from
`.bhasa` source. They do not transpile BHASA B into Python or JavaScript.

## Commands

```text
bhasac lex file.bhasa
bhasac parse file.bhasa
bhasac check file.bhasa
bhasac typecheck file.bhasa
bhasac ir file.bhasa
bhasac emit file.bhasa
bhasac compile file.bhasa
bhasac disasm file.bbc
bhasac --version

bhasa run file.bbc
bhasa run-source file.bhasa
bhasa --version
```

## Examples

- `examples/hello.bhasa` - basic deed call and repeat loop.
- `examples/stdlib_demo.bhasa` - standard-library native calls.

See `docs\INSTALL.md`, `docs\STANDARD_LIBRARY.md`, `docs\BHASA_B_SPEC.md`,
and `docs\TEST_REPORT.md` in the release archive.
