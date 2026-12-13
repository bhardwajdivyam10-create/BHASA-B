# BHASA Shell v0.2.0

## What changed
- The default shell now starts an interactive BHASA statement session.
- Shell commands remain available inside the session: `help`, `version`, `pwd`, `ls`, `cd`, `run`, `compile`, and `clear`.
- REPL controls: `:help`, `:reset`, `:quit` (also `exit` / `quit`).
- A simple session can be entered one statement per line, for example:

```text
BHASA> bind x: Integer <- 10
......> show x + 5
15
```

## Important implementation note
This REPL currently rebuilds and re-executes the accumulated session source after each accepted statement to reconstruct variables. It is not yet a live, persistent VM instance. Earlier statements may execute again, so avoid repeating statements with external side effects in the session. A live VM/session API is a future improvement.

## Build on Windows
From the extracted `bhasa_work` folder in PowerShell:

```powershell
.\scripts\build-shell.ps1
.\scripts\run-shell.ps1
```

The project is C++20 and requires a supported C++ compiler and CMake. Linux build and the 9 CTest tests were verified for this source package. Windows/MSVC should be built and tested on the target Windows machine before calling this a Windows-verified release.
