# Run in an x86 or x64 Visual Studio Native Tools shell with CMake and Ninja.
[CmdletBinding()]
param(
    [ValidateSet('eGrid','EChartBar','ExtMenu','iext','EDataStructure')]
    [string[]]$Libraries = @('EChartBar','ExtMenu','eGrid','iext'),
    [string]$BuildRoot = "$PSScriptRoot\build-extensions",
    [ValidateRange(1,64)][int]$Jobs = 4
)
$ErrorActionPreference = 'Stop'
$platform = switch ($env:VSCMD_ARG_TGT_ARCH) {
    'x86' { 'win32' }
    'x64' { 'win64' }
    default { throw 'Use an x86 or x64 Visual Studio Native Tools shell.' }
}
foreach ($name in $Libraries) {
    $source = (Resolve-Path -LiteralPath "$PSScriptRoot\..\$name").Path
    $build = Join-Path $BuildRoot "$platform\$name"
    $out = Join-Path $source "out\ert\$platform"
    & cmake.exe -S $source -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release -DEASY_SUPPORT_ERT=ON
    if ($LASTEXITCODE) { throw "$name ($platform) configuration failed" }
    & cmake.exe --build $build --parallel $Jobs --target edk_dynamic edk_static
    if ($LASTEXITCODE) { throw "$name ($platform) build failed" }
    $null = New-Item -ItemType Directory -Force -Path $out
    foreach ($file in "$name.fne", "$($name)_static.lib") {
        Copy-Item -LiteralPath (Join-Path $build $file) -Destination $out -Force
    }
    Write-Host "Built $name in $out"
}
