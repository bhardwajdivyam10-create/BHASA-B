$ErrorActionPreference = 'Stop'

$ProjectRoot = Split-Path -Parent $PSScriptRoot
Set-Location $ProjectRoot

Write-Host '=== BHASA Shell build ===' -ForegroundColor Cyan

# Prefer CMake shipped with the user's Visual Studio installation.
$CMakeCandidates = @(
    (Join-Path ${env:ProgramFiles} 'Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'),
    (Join-Path ${env:ProgramFiles} 'Microsoft Visual Studio\18\Professional\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'),
    (Join-Path ${env:ProgramFiles} 'Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe')
)
$CMakeCommand = Get-Command cmake -ErrorAction SilentlyContinue
$CMake = if ($CMakeCommand) { $CMakeCommand.Source } else { $CMakeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1 }
if (-not $CMake) { throw 'CMake not found. Install the Visual Studio C++ CMake component or add cmake.exe to PATH.' }

$VsDevCandidates = @(
    (Join-Path ${env:ProgramFiles} 'Microsoft Visual Studio\18\Enterprise\Common7\Tools\VsDevCmd.bat'),
    (Join-Path ${env:ProgramFiles} 'Microsoft Visual Studio\18\Professional\Common7\Tools\VsDevCmd.bat'),
    (Join-Path ${env:ProgramFiles} 'Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat')
)
$VsDevCmd = $VsDevCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
$BuildDir = Join-Path $ProjectRoot 'build-shell'

if ($VsDevCmd) {
    $Command = 'call "' + $VsDevCmd + '" -arch=x64 -host_arch=x64 && "' + $CMake + '" -S . -B build-shell -DCMAKE_BUILD_TYPE=Release && "' + $CMake + '" --build build-shell --config Release --parallel 4'
    & cmd.exe /d /c $Command
    if ($LASTEXITCODE -ne 0) { throw "CMake build failed with exit code $LASTEXITCODE" }
} else {
    & $CMake -S . -B build-shell -DCMAKE_BUILD_TYPE=Release
    if ($LASTEXITCODE -ne 0) { throw 'CMake configure failed.' }
    & $CMake --build build-shell --config Release --parallel 4
    if ($LASTEXITCODE -ne 0) { throw 'CMake build failed.' }
}

$ShellExe = @(
    (Join-Path $BuildDir 'Release\bhasa-shell.exe'),
    (Join-Path $BuildDir 'bhasa-shell.exe')
) | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $ShellExe) { throw 'Build finished but bhasa-shell.exe was not found.' }

Write-Host "`nBHASA SHELL BUILD SUCCESSFUL" -ForegroundColor Green
Write-Host "Executable: $ShellExe" -ForegroundColor Green
Write-Host 'Run: .\scripts\run-shell.ps1' -ForegroundColor Yellow
