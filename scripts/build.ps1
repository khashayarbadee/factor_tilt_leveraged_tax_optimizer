# Configures and builds the Release programs in build/. Uses the CMake on the PATH, or the one that ships with
# Visual Studio. CMake picks the newest Visual Studio; name another with -Generator "Visual Studio 17 2022".
param([string]$Generator = '')
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root 'build'
$cm = Get-Command cmake -ErrorAction SilentlyContinue
if ($cm) {
    $cmake = $cm.Source
} else {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (!(Test-Path -LiteralPath $vswhere)) { throw 'Install CMake and a Visual Studio C++ toolchain.' }
    # Look in every install: other Microsoft products that use the same installer have no CMake.
    $cmake = & $vswhere -products '*' -sort -find 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe' |
        Select-Object -First 1
    if (!$cmake) { throw 'No CMake found. Add "C++ CMake tools for Windows" in the Visual Studio Installer, or install CMake.' }
}
# CMake writes notes to the error stream. They must not stop the script; its exit code decides.
$ErrorActionPreference = 'Continue'
$options = @('-S', $root, '-B', $build)
if ($Generator) { $options += @('-G', $Generator, '-A', 'x64') }
& $cmake @options
if ($LASTEXITCODE) { exit $LASTEXITCODE }
& $cmake --build $build --config Release --parallel
exit $LASTEXITCODE
