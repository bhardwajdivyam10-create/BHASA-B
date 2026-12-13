# Installing BHASA B v0.1.0 Preview on Windows

## Requirements

- Windows 11 or supported Windows x64 environment
- Microsoft Visual C++ runtime compatible with the release binaries
- A 64-bit command prompt or PowerShell session

## Install

1. Extract `BHASA-B-v0.1.0-preview-windows-x64.zip`.
2. Add the extracted `bin` directory to `PATH`, or invoke `bhasac.exe` and
   `bhasa.exe` by their full paths.
3. Verify the release:

```powershell
.\bin\bhasac.exe --version
.\bin\bhasa.exe --version
```

## Compile and run

```powershell
.\bin\bhasac.exe compile examples\hello.bhasa
.\bin\bhasa.exe run examples\hello.bbc
.\bin\bhasa.exe run-source examples\hello.bhasa
```

Use source execution for development. Use `compile` followed by `run` to verify
BBC bytecode execution.

## Standard-library example

```powershell
.\bin\bhasa.exe run-source examples\stdlib_demo.bhasa
```

The example writes `stdlib-output.txt` in the current working directory and
reports test results through BVM output.
