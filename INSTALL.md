# Installing BHASA-B v0.2.1

BHASA-B is an experimental programming language implemented in C++20.

## Windows Binary Installation

1. Open the [BHASA-B Releases page](https://github.com/bhardwajdivyam10-create/BHASA-B/releases).
2. Download the Windows x64 ZIP for the release you want.
3. Extract the archive.
4. Open PowerShell in the extracted folder.
5. Locate the `bin` directory containing the executables.

Run a source program:

```powershell
.\bin\bhasa.exe run-source examples\hello.bhasa
```

Start the interactive shell:

```powershell
.\bin\bhasa-shell.exe
```

The exact executable layout depends on the published release archive. Check the archive contents if paths differ.

## Build from Source on Windows

Requirements:

- Windows 10/11 x64
- Visual Studio C++ build tools with C++20 support
- CMake
- Ninja

Open a PowerShell session with the MSVC compiler environment initialized.

Configure:

```powershell
cmake -S . -B build -G Ninja
```

Build:

```powershell
cmake --build build
```

Run tests:

```powershell
ctest --test-dir build --output-on-failure
```

## Example Programs

The repository contains example `.bhasa` programs, including Hello World, calculator, input and chatbot examples.

Run a source file using:

```powershell
.\build\bhasa.exe run-source .\hello.bhasa
```

Executable locations can vary with the build configuration.

## Current Status

BHASA-B v0.2.1 includes a corrected Windows interactive-input implementation. The maintainer reported 9/9 CTest suites passing on the corrected source build.

BHASA-B is not yet self-hosted and is an early-stage experimental language.