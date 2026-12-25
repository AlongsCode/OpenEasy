# Build native Android support libraries from their existing EDK CMake targets.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string[]]$Libraries,
    [Parameter(Mandatory)][ValidateSet('arm64-v8a', 'armeabi-v7a', 'x86_64')][string]$Abi,
    [Parameter(Mandatory)][string]$Ndk,
    [string]$Root,
    [ValidateRange(1, 1024)][int]$Jobs = 4
)

$ErrorActionPreference = 'Stop'
if (!$Root) { $Root = "$PSScriptRoot\..\thirdrt" }
$Root = (Resolve-Path -LiteralPath $Root).Path
$Ndk = (Resolve-Path -LiteralPath $Ndk).Path
$toolchain = Join-Path $Ndk 'build\cmake\android.toolchain.cmake'
if (!(Test-Path -LiteralPath $toolchain)) { throw "Missing Android toolchain: $toolchain" }
$objcopy = Join-Path $Ndk 'toolchains\llvm\prebuilt\windows-x86_64\bin\llvm-objcopy.exe'
$ninja = (Get-Command ninja.exe -ErrorAction SilentlyContinue | Select-Object -First 1).Source
if (!$ninja) {
    $ninja = Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\*\*\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" -ErrorAction SilentlyContinue |
        Sort-Object FullName -Descending | Select-Object -First 1 -ExpandProperty FullName
}
if (!$ninja) { throw 'Ninja is required for Android CMake builds.' }

foreach ($name in ($Libraries -split ',')) {
    if ($name -notmatch '^[a-zA-Z0-9_]+$') { throw "Invalid library name: $name" }
    $src = Join-Path $Root $name
    $out = Join-Path $src "out\android-$Abi"
    $build = Join-Path $out 'cmake'
    Write-Host "=== android-$Abi / $name ==="
    & cmake -S $src -B $build -G Ninja -DCMAKE_BUILD_TYPE=Release `
        "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_TOOLCHAIN_FILE=$toolchain" `
        "-DANDROID_ABI=$Abi" -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_static `
        -DANDROID_SUPPORT_FLEXIBLE_PAGE_SIZES=ON -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY
    if ($LASTEXITCODE) { throw "$name configure failed (android-$Abi)" }
    & cmake --build $build --target edk_static --parallel $Jobs
    if ($LASTEXITCODE) { throw "$name build failed (android-$Abi)" }

    # Most desktop targets suppress CMake's lib prefix. EasyCL always expects it.
    $raw = "$build\$($name)_static.a"
    if (!(Test-Path -LiteralPath $raw)) { $raw = "$build\lib$($name)_static.a" }
    # NDK CMake includes DWARF even in Release. Keep the link symbols and unwind tables.
    & $objcopy --strip-debug $raw "$out\lib$($name)_static.a"
    if ($LASTEXITCODE) { throw "$name archive staging failed (android-$Abi)" }
}
