$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path -Parent $PSScriptRoot
$Candidates = @(
    (Join-Path $ProjectRoot 'build-shell\Release\bhasa-shell.exe'),
    (Join-Path $ProjectRoot 'build-shell\bhasa-shell.exe')
)
$Exe = $Candidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $Exe) {
    Write-Host 'BHASA Shell is not built yet. Run .\scripts\build-shell.ps1 first.' -ForegroundColor Yellow
    exit 1
}
& $Exe
exit $LASTEXITCODE
