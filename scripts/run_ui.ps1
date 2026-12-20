param([int]$Port = 8765)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location -LiteralPath $root
$exe = Join-Path $root 'build\Release\talsopt_ui.exe'
if (!(Test-Path -LiteralPath $exe)) { throw 'Build the C++ project using scripts/build.ps1 first.' }
& $exe --port $Port --data-root data --out-root out/ui
exit $LASTEXITCODE
