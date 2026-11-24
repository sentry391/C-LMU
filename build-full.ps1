param(
    [Parameter(Mandatory = $true)]
    [string]$SdkPath
)
$ErrorActionPreference = 'Stop'
$sdk = (Resolve-Path -LiteralPath $SdkPath).Path
foreach ($header in @('SharedMemoryInterface.hpp', 'InternalsPlugin.hpp', 'PluginObjects.hpp')) {
    if (-not (Test-Path -LiteralPath (Join-Path $sdk $header) -PathType Leaf)) {
        throw "Missing SDK header: $header"
    }
}
$source = $PSScriptRoot
$build = Join-Path $source 'build-full'
cmake -S "$source" -B "$build" -A x64 "-DLMU_SDK_PATH=$sdk" -DLMU_REQUIRE_SDK=ON
if ($LASTEXITCODE -ne 0) { throw "CMake configuration failed: $LASTEXITCODE" }
cmake --build "$build" --config Release --parallel
if ($LASTEXITCODE -ne 0) { throw "Build failed: $LASTEXITCODE" }
$release = Join-Path $build 'Release'
& (Join-Path $release 'LMUBroadcast_tests.exe')
if ($LASTEXITCODE -ne 0) { throw "Unit tests failed: $LASTEXITCODE" }
Write-Host "Full build with Shared Memory: $release"
