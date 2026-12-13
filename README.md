# BHASA-B v0.2.1

**An independently designed programming language by Divyam Bhardwaj.**

BHASA-B is an early-stage general-purpose programming language implemented in C++20.

## Architecture

- Lexer and Parser
- Abstract Syntax Tree
- Semantic Analysis
- Static Type System
- Typed BAND-IR
- IR Optimizer
- Bytecode Compiler
- Bytecode Verification
- BHASA Virtual Machine
- Runtime and Collections

## Current capabilities

- Typed variable declarations
- Integer arithmetic
- Conditions and loops
- Functions and program structure
- Strings and input/output
- Arrays, Maps and Sets
- Records
- Bytecode generation and execution
- Interactive shell
- Calculator and rule-based chatbot examples

## Quick Start

Extract the Windows x64 release archive and open PowerShell in its directory.

Run a source program:

```powershell
.\bhasa.exe run-source .\hello.bhasa
```

Start the interactive shell:

```powershell
.\bhasa-shell.exe
```

Executable paths may differ depending on the release archive.

## Build from source

Requirements:

- Windows 10/11
- C++20 compiler (MSVC recommended)
- CMake
- Ninja

Configure and build:

```powershell
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

## Documentation

- [Installation Guide](INSTALL.md)
- [Architecture](ARCHITECTURE.md)
- [Language Specification](BHASA_B_SPEC.md)
- [Standard Library](STANDARD_LIBRARY.md)
- [Changelog](CHANGELOG.md)

## Current limitations

BHASA-B is not yet self-hosted. Its compiler is implemented in C++20.

A complete package manager, formatter, debugger, language server and mature standard library are still future goals.

## Roadmap

- v0.3: Standard library improvements
- v0.4: Developer tools
- v0.5: Package and module ecosystem
- v1.0: Stable language release
- Future: Self-hosting compiler

## Creator

**Designed and developed by Divyam Bhardwaj.**

BHASA-B is an independently developed programming language project.
