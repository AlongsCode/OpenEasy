<#
.SYNOPSIS
    Cross-compiles openeasy-edk-plugin-starter (libopeneasy_edk_plugin_starter.so) for Android arm64-v8a and x86_64.
.DESCRIPTION
    Uses Android NDK clang wrappers with Android 15+ 16 KB ELF LOAD segment alignment
    (-Wl,-z,max-page-size=16384) to produce standalone zero-dependency EDK-ABI shared
    libraries staged under:
      out/android/arm64-v8a/libopeneasy_edk_plugin_starter.so
      out/android/x86_64/libopeneasy_edk_plugin_starter.so
.EXAMPLE
    .\build-android.ps1
.EXAMPLE
    .\build-android.ps1 -NdkRoot "D:\OpenEasyToolchain\android-ndk-r27d" -ApiLevel 28
#>
[CmdletBinding()]
param(
    [string]$NdkRoot = $(
        if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME }
        elseif ($env:ANDROID_NDK_ROOT) { $env:ANDROID_NDK_ROOT }
        else { "" }
    ),

    [int]$ApiLevel = 28,

    [ValidateSet("arm64-v8a", "x86_64")]
    [string[]]$Abis = @("arm64-v8a", "x86_64"),

    [string]$OutDir = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

if ([string]::IsNullOrWhiteSpace($NdkRoot)) {
    throw "Android NDK path not provided. Set ANDROID_NDK_HOME or pass -NdkRoot <path>."
}

$CrateDir = $PSScriptRoot
$ToolchainBin = Join-Path $NdkRoot "toolchains\llvm\prebuilt\windows-x86_64\bin"
if (-not (Test-Path -LiteralPath $ToolchainBin)) {
    throw "Android NDK toolchain bin directory not found: $ToolchainBin"
}

$TargetMap = @{
    "arm64-v8a" = @{
        RustTarget = "aarch64-linux-android"
        Abi        = "arm64-v8a"
        Linker     = Join-Path $ToolchainBin "aarch64-linux-android$ApiLevel-clang.cmd"
        EnvLinker  = "CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER"
        EnvAr      = "CARGO_TARGET_AARCH64_LINUX_ANDROID_AR"
        EnvFlags   = "CARGO_TARGET_AARCH64_LINUX_ANDROID_RUSTFLAGS"
    }
    "x86_64" = @{
        RustTarget = "x86_64-linux-android"
        Abi        = "x86_64"
        Linker     = Join-Path $ToolchainBin "x86_64-linux-android$ApiLevel-clang.cmd"
        EnvLinker  = "CARGO_TARGET_X86_64_LINUX_ANDROID_LINKER"
        EnvAr      = "CARGO_TARGET_X86_64_LINUX_ANDROID_AR"
        EnvFlags   = "CARGO_TARGET_X86_64_LINUX_ANDROID_RUSTFLAGS"
    }
}

$LlvmAr = Join-Path $ToolchainBin "llvm-ar.exe"
$LlvmNm = Join-Path $ToolchainBin "llvm-nm.exe"
$OutRoot = if ([string]::IsNullOrWhiteSpace($OutDir)) {
    Join-Path $CrateDir "out\android"
} else {
    $OutDir
}
$ManifestPath = Join-Path $CrateDir "Cargo.toml"

Push-Location $CrateDir
try {
    foreach ($abi in $Abis) {
        $t = $TargetMap[$abi]
        if (-not (Test-Path -LiteralPath $t.Linker)) {
            throw "NDK clang wrapper not found: $($t.Linker)"
        }

        Write-Host ""
        Write-Host "=== Building openeasy-edk-plugin-starter for $($t.Abi) ($($t.RustTarget), API $ApiLevel) ===" -ForegroundColor Cyan

        Set-Item -Path "Env:$($t.EnvLinker)" -Value $t.Linker
        if (Test-Path -LiteralPath $LlvmAr) {
            Set-Item -Path "Env:$($t.EnvAr)" -Value $LlvmAr
        }
        # Align ELF LOAD segments to 16 KB for Android 15+ page-size compliance.
        Set-Item -Path "Env:$($t.EnvFlags)" -Value "-C link-arg=-Wl,-z,max-page-size=16384"

        & cargo build --release --target $t.RustTarget --manifest-path $ManifestPath
        if ($LASTEXITCODE -ne 0) {
            throw "cargo build failed for target $($t.RustTarget) with exit code $LASTEXITCODE"
        }

        $BuiltSo = Join-Path $CrateDir "target\$($t.RustTarget)\release\libopeneasy_edk_plugin_starter.so"
        if (-not (Test-Path -LiteralPath $BuiltSo)) {
            throw "Expected shared library not found: $BuiltSo"
        }

        $AbiOutDir = Join-Path $OutRoot $t.Abi
        New-Item -ItemType Directory -Force -Path $AbiOutDir | Out-Null
        $DestSo = Join-Path $AbiOutDir "libopeneasy_edk_plugin_starter.so"
        Copy-Item -Force -LiteralPath $BuiltSo -Destination $DestSo

        $Info = Get-Item -LiteralPath $DestSo
        Write-Host ("Staged: {0} ({1:N0} bytes / {2:N1} KB)" -f $Info.FullName, $Info.Length, ($Info.Length / 1024.0)) -ForegroundColor Green

        if (Test-Path -LiteralPath $LlvmNm) {
            $Exports = & $LlvmNm -D --defined-only $DestSo | Select-String -Pattern "GetNewInf|NotifyLib|edk_cmd_"
            Write-Host "Exported EDK-ABI symbols ($($Exports.Count)):" -ForegroundColor DarkGray
            foreach ($line in $Exports) {
                Write-Host "  $($line.Line)" -ForegroundColor DarkGray
            }
        }
    }
} finally {
    Pop-Location
}

Write-Host ""
Write-Host "=== Android EDK plugin build complete ===" -ForegroundColor Green
Get-ChildItem -Recurse -Filter "*.so" -LiteralPath $OutRoot | ForEach-Object {
    Write-Host ("  {0} ({1:N0} bytes)" -f $_.FullName, $_.Length)
}
