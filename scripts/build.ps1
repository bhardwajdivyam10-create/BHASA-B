param(
    [ValidateSet("Debug", "Release")]
    [string]$Configuration = "Debug"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root "build-verify"
$cmake = "C:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$vsdev = "C:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\Tools\VsDevCmd.bat"

if (-not (Test-Path $cmake)) { throw "CMake not found at $cmake" }
if (-not (Test-Path $vsdev)) { throw "Visual Studio developer shell not found at $vsdev" }

$command = "`"$vsdev`" -arch=x64 -host_arch=x64 && cd /d `"$root`" && `"$cmake`" -S `"$root`" -B `"$build`" -G `"Ninja`" -DCMAKE_BUILD_TYPE=$Configuration && `"$cmake`" --build `"$build`" --config $Configuration && `"$build\lexer_tests.exe`""
cmd.exe /d /c $command
