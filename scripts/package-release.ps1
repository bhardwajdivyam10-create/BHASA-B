param(
    [string]$Configuration = "Release"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root "build-release"
$release = Join-Path $root "release"
$stage = Join-Path $release "BHASA-B-v0.1.0-preview-windows-x64"
$archive = Join-Path $release "BHASA-B-v0.1.0-preview-windows-x64.zip"
$cmake = "C:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
$vsdev = "C:\Program Files\Microsoft Visual Studio\18\Enterprise\Common7\Tools\VsDevCmd.bat"

if (-not (Test-Path $cmake)) { throw "CMake not found at $cmake" }
if (-not (Test-Path $vsdev)) { throw "Visual Studio developer shell not found at $vsdev" }

$configure = "`"$vsdev`" -arch=x64 -host_arch=x64 && cd /d `"$root`" && `"$cmake`" -S `"$root`" -B `"$build`" -G `"Ninja`" -DCMAKE_BUILD_TYPE=$Configuration"
cmd.exe /d /c $configure
if ($LASTEXITCODE -ne 0) { throw "Release configuration failed" }

$buildCommand = "`"$vsdev`" -arch=x64 -host_arch=x64 && cd /d `"$root`" && `"$cmake`" --build `"$build`" --config $Configuration"
cmd.exe /d /c $buildCommand
if ($LASTEXITCODE -ne 0) { throw "Release build failed" }

New-Item -ItemType Directory -Force $release | Out-Null
if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force (Join-Path $stage "bin") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $stage "examples") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $stage "docs") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $stage "config") | Out-Null
New-Item -ItemType Directory -Force (Join-Path $stage "lib") | Out-Null

Copy-Item (Join-Path $build "bhasac.exe") (Join-Path $stage "bin")
Copy-Item (Join-Path $build "bhasa.exe") (Join-Path $stage "bin")
Copy-Item (Join-Path $build "bhasa_compiler.lib") (Join-Path $stage "lib")

Copy-Item (Join-Path $root "examples\*.bhasa") (Join-Path $stage "examples")
Copy-Item (Join-Path $root "README.md") $stage
Copy-Item (Join-Path $root "INSTALL.md") (Join-Path $stage "docs")
Copy-Item (Join-Path $root "BHASA_B_SPEC.md") (Join-Path $stage "docs")
Copy-Item (Join-Path $root "ARCHITECTURE.md") (Join-Path $stage "docs")
Copy-Item (Join-Path $root "STANDARD_LIBRARY.md") (Join-Path $stage "docs")
Copy-Item (Join-Path $root "CHANGELOG.md") (Join-Path $stage "docs")
Copy-Item (Join-Path $root "TEST_REPORT.md") (Join-Path $stage "docs")
Copy-Item (Join-Path $root "config\bhasa-preview.json") (Join-Path $stage "config")

if (Test-Path $archive) { Remove-Item -Force $archive }
Compress-Archive -Path (Join-Path $stage "*") -DestinationPath $archive
Write-Output $archive
