# BHASA-B Loops Engine v0.1 — while-loop fix

## Changes
- `src/ir.cpp`: moved while-condition lowering into the loop header block, so the condition is evaluated on every iteration.
- `tests/vm_tests.cpp`: added end-to-end tests for a changing while condition and an initially-false condition.
- `tests/vm_tests.cpp`: made the existing `system_platform()` expectation portable across Windows, macOS, and Linux.
- `src/optimizer.cpp`: added the explicit `<algorithm>` include required for `std::reverse` on GCC.

## Verification
- Built successfully with CMake and GNU C++ 14.2 in this environment.
- All 9 CTest suites passed.
- Compiled and ran `while_demo.bhasa`; actual output:
  1
  2
  3
  99

## Notes
The uploaded source archive did not contain the Windows `build-release` directory. The included source changes have been built and tested on Linux; run the project's MSVC build and CTest commands on Windows as a final platform-specific verification.
