<#
.SYNOPSIS
    Cross-compiles openeasy-miniert (libopeneasy_miniert.so) for Android arm64-v8a and x86_64.
.DESCRIPTION
    Uses Android NDK r27d clang wrappers (API 28) to build release shared libraries
    and stages them under:
      out/android/arm64-v8a/libopeneasy_miniert.so
      out/android/x86_64/libopeneasy_miniert.so
#>
param(
    [string]$NdkRoot = $(if ($env:ANDROID_NDK_HOME) { $env:ANDROID_NDK_HOME } else { "D:\OpenEasyToolchain\android-ndk-r27d" }),
    [int]$ApiLevel = 28
)

$ErrorActionPreference = "Stop"

$CrateDir = $PSScriptRoot
$ToolchainBin = Join-Path $NdkRoot "toolchains\llvm\prebuilt\windows-x86_64\bin"

if (-not (Test-Path $ToolchainBin)) {
    throw "Android NDK toolchain bin directory not found: $ToolchainBin"
}

$Targets = @(
    @{
        RustTarget = "aarch64-linux-android"
        Abi        = "arm64-v8a"
        Linker     = Join-Path $ToolchainBin "aarch64-linux-android$ApiLevel-clang.cmd"
        EnvLinker  = "CARGO_TARGET_AARCH64_LINUX_ANDROID_LINKER"
        EnvAr      = "CARGO_TARGET_AARCH64_LINUX_ANDROID_AR"
        EnvFlags   = "CARGO_TARGET_AARCH64_LINUX_ANDROID_RUSTFLAGS"
    },
    @{
        RustTarget = "x86_64-linux-android"
        Abi        = "x86_64"
        Linker     = Join-Path $ToolchainBin "x86_64-linux-android$ApiLevel-clang.cmd"
        EnvLinker  = "CARGO_TARGET_X86_64_LINUX_ANDROID_LINKER"
        EnvAr      = "CARGO_TARGET_X86_64_LINUX_ANDROID_AR"
        EnvFlags   = "CARGO_TARGET_X86_64_LINUX_ANDROID_RUSTFLAGS"
    }
)

$LlvmAr = Join-Path $ToolchainBin "llvm-ar.exe"
$LlvmNm = Join-Path $ToolchainBin "llvm-nm.exe"
$OutRoot = Join-Path $CrateDir "out\android"

Push-Location $CrateDir
try {
    foreach ($t in $Targets) {
        if (-not (Test-Path $t.Linker)) {
            throw "NDK clang wrapper not found: $($t.Linker)"
        }

        Write-Host ""
        Write-Host "=== Building openeasy-miniert for $($t.Abi) ($($t.RustTarget), API $ApiLevel) ===" -ForegroundColor Cyan

        Set-Item -Path "Env:$($t.EnvLinker)" -Value $t.Linker
        if (Test-Path $LlvmAr) {
            Set-Item -Path "Env:$($t.EnvAr)" -Value $LlvmAr
        }
        # Align LOAD segments to 16 KB for Android 15+ 16 KB page-size compatibility.
        Set-Item -Path "Env:$($t.EnvFlags)" -Value "-C link-arg=-Wl,-z,max-page-size=16384"

        & cargo build --release --target $t.RustTarget --manifest-path (Join-Path $CrateDir "Cargo.toml")
        if ($LASTEXITCODE -ne 0) {
            throw "cargo build failed for target $($t.RustTarget) with exit code $LASTEXITCODE"
        }

        $BuiltSo = Join-Path $CrateDir "target\$($t.RustTarget)\release\libopeneasy_miniert.so"
        if (-not (Test-Path $BuiltSo)) {
            throw "Expected shared library not found: $BuiltSo"
        }

        $AbiOutDir = Join-Path $OutRoot $t.Abi
        New-Item -ItemType Directory -Force -Path $AbiOutDir | Out-Null
        $DestSo = Join-Path $AbiOutDir "libopeneasy_miniert.so"
        Copy-Item -Force $BuiltSo $DestSo

        $Info = Get-Item $DestSo
        Write-Host ("Staged: {0} ({1:N0} bytes / {2:N1} KB)" -f $Info.FullName, $Info.Length, ($Info.Length / 1024.0)) -ForegroundColor Green

        if (Test-Path $LlvmNm) {
            $Exports = & $LlvmNm -D --defined-only $DestSo | Select-String -Pattern "Java_com_openeasy_mobile_core_MiniErtNative_|miniert_|mini_ert_notify_sys"
            Write-Host "Exported MiniERT / JNI symbols ($($Exports.Count)):" -ForegroundColor DarkGray
            foreach ($line in $Exports) {
                Write-Host "  $($line.Line)" -ForegroundColor DarkGray
            }
        }
    }
} finally {
    Pop-Location
}

Write-Host ""
Write-Host "=== Android build complete ===" -ForegroundColor Green
Get-ChildItem -Recurse -Filter "*.so" $OutRoot | ForEach-Object {
    Write-Host ("  {0}  ({1:N0} bytes)" -f $_.FullName, $_.Length)
}
