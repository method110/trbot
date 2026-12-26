[CmdletBinding()]
param(
    [string]$OutputDir = (Join-Path $PSScriptRoot 'out'),
    [ValidateRange(1, 16)][int]$Jobs = 4,
    [switch]$TestsOnly,
    [string]$TestMacro
)
$ErrorActionPreference = 'Stop'
$docker = (Get-Command docker.exe -ErrorAction SilentlyContinue).Source
if (-not $docker) { $docker = "$env:ProgramFiles\Docker\Docker\resources\bin\docker.exe" }
if (-not (Test-Path -LiteralPath $docker)) { throw 'Install Docker Desktop and start its Linux engine.' }
$env:PATH = (Split-Path -Parent $docker) + ';' + $env:PATH
$image = 'ghcr.io/geode-sdk/geode:windows-6.1.0@sha256:7df74c5a3006d47b04ffdee966bc9df1528a56993b50a13ed221362fc17789a4'
$baseArgs = @('run', '--rm', '--platform', 'linux/amd64',
    '--mount', "type=bind,source=$PSScriptRoot,target=/src,readonly", '-w', '/src')

$testArgs = @('--network', 'none')
if ($TestMacro) {
    $file = Get-Item -LiteralPath $TestMacro
    if ($file.PSIsContainer) { throw 'TestMacro must be a file.' }
    $testArgs += @('--mount', "type=bind,source=$($file.FullName),target=/sample.txt,readonly")
}
& $docker @baseArgs @testArgs $image bash -ec '
    clang++ -std=c++23 -Wall -Wextra -Werror src/macros/macro.cpp tests/macro_test.cpp -o /tmp/test
    if test -f /sample.txt; then /tmp/test /sample.txt; else /tmp/test; fi'
if ($LASTEXITCODE) { throw 'Docker macro tests failed. Check that the Linux engine is running.' }
if ($TestsOnly) { return }

$out = [System.IO.Directory]::CreateDirectory($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDir)).FullName
& $docker @baseArgs --mount "type=bind,source=$out,target=/out" --mount 'type=volume,source=trbot-win-610,target=/work' -e "CMAKE_BUILD_PARALLEL_LEVEL=$Jobs" $image bash -ec '
    # Disable the SDK update to keep the bindings pinned by the image.
    mv /bindings/.pull-latest-promise /tmp/promise
    export CPM_SOURCE_CACHE=/work/cpm
    cmake -S /src -B /work/win -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_TOOLCHAIN_FILE="$GEODE_CMAKE_TOOLCHAIN" -DSPLAT_DIR="$WIN_CROSS_ROOT/splat" \
        -DHOST_ARCH=x86_64 -DGEODE_DONT_INSTALL_MODS=ON -DCPM_SOURCE_CACHE=/work/cpm
    cmake --build /work/win --target TRBot_PACKAGE
    cp /work/win/method110.trbot.geode /out/'
if ($LASTEXITCODE) { throw 'Windows mod build failed.' }
Write-Output "Built $out\method110.trbot.geode"
