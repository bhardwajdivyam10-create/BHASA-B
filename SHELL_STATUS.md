# BHASA Shell status

## Interactive REPL preview
- Direct BHASA statement input is enabled.
- Earlier statements are replayed to reconstruct variables between inputs.
- `:help`, `:reset`, `:quit` are supported.
- This is an early REPL: external side effects in earlier statements can repeat.
- This is not a persistent live VM and does not include a graphical IDE.

## Verification in this build environment
- CMake Release build: passed (GNU C++ 14.2).
- CTest: 9/9 passed.
- REPL smoke test: declaration, subsequent variable use, reset, and exit passed.
- Windows/MSVC build has not been run here; use `scripts/build-shell.ps1` on Windows.
