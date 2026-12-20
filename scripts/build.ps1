param([string]$Generator = 'Visual Studio 18 2026')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$cm = Get-Command cmake -ErrorAction SilentlyContinue
if ($cm) {
    $cmake = $cm.Source
} else {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Install CMake and a Visual Studio C++ toolchain.' }
    $vs = & $vswhere -latest -products '*' -property installationPath
    $cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (!(Test-Path -LiteralPath $cmake)) { throw 'CMake is unavailable in the Visual Studio installation.' }
}
& $cmake -S $root -B (Join-Path $root 'build') -G $Generator -A x64
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cmake --build (Join-Path $root 'build') --config Release --parallel
exit $LASTEXITCODE
