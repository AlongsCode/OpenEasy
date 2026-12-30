param(
    [ValidateSet('i686-pc-windows-msvc', 'x86_64-pc-windows-msvc', 'x86_64-unknown-linux-gnu', 'aarch64-linux-android', 'armv7-linux-androideabi', 'x86_64-linux-android')]
    [string]$Target = "i686-pc-windows-msvc",
    [string]$OutDir = "",
    [string]$TargetDir = "",
    [string]$RustRoot = "",
    [string]$GlibcSysrootDir = "",
    [string]$AndroidNdk = $env:ANDROID_NDK_HOME,
    [switch]$Ert,
    [switch]$Legacy,
    [switch]$Win32Provider
)

$ErrorActionPreference = "Stop"
$scriptDir = if ($PSScriptRoot) { $PSScriptRoot } else { Split-Path -Parent $MyInvocation.MyCommand.Path }
$repoRoot = Split-Path -Parent $scriptDir

if (-not (Get-Command cargo -ErrorAction SilentlyContinue)) {
    $cargoHomeDir = if ($RustRoot) { Join-Path $RustRoot 'cargo' } elseif ($env:CARGO_HOME) { $env:CARGO_HOME } else { Join-Path $HOME '.cargo' }
    $candidateBin = Join-Path $cargoHomeDir "bin"
    if (Test-Path (Join-Path $candidateBin "cargo.exe")) {
        if ($RustRoot -and -not $env:RUSTUP_HOME) { $env:RUSTUP_HOME = Join-Path $RustRoot "rustup" }
        if (-not $env:CARGO_HOME) { $env:CARGO_HOME = $cargoHomeDir }
        $env:Path = "$candidateBin;$env:Path"
    }
}

if ($Legacy -and ($Ert -or $Win32Provider -or $Target -ne 'i686-pc-windows-msvc')) {
    throw '旧工程转换仅使用独立的 x86 krnln.fne'
}
if ($Win32Provider -and ($Ert -or !$Target.EndsWith('-windows-msvc'))) {
    throw 'Win32 支持库需 Windows 目标且独立于 ERT 构建'
}
$isAndroidTarget = $Target.EndsWith('-linux-android') -or $Target.EndsWith('-linux-androideabi')
$Ert = !$Legacy -and !$Win32Provider
$libStem = if ($Ert) { 'ert' } elseif ($Win32Provider) { 'win32' } else { 'krnln' }
$variant = if ($Ert) { 'ert' } elseif ($Win32Provider) { 'win32-provider' } else { '' }
$dynamicFeatures = if ($variant) { @('--features', $variant) } else { @() }
$staticFeatures = if ($variant) { "static-lib,$variant" } else { 'static-lib' }
if ([string]::IsNullOrWhiteSpace($OutDir)) {
    $OutDir = Join-Path $scriptDir "out"
    if ($Legacy) { $OutDir = Join-Path $OutDir 'stage\win32' }
    if ($variant) {
        $platform = switch ($Target) {
            'i686-pc-windows-msvc' { 'win32' }
            'x86_64-pc-windows-msvc' { 'win64' }
            'x86_64-unknown-linux-gnu' { 'linux-x64-glibc' }
            'aarch64-linux-android' { 'android-arm64-v8a' }
            'armv7-linux-androideabi' { 'android-armeabi-v7a' }
            'x86_64-linux-android' { 'android-x86_64' }
        }
        $OutDir = if ($Win32Provider) { Join-Path $repoRoot "thirdrt\win32\out\$platform" } else { Join-Path $OutDir "ert\$platform" }
    }
}
if ([string]::IsNullOrWhiteSpace($TargetDir)) {
    $TargetDir = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { Join-Path $scriptDir "target" }
}
$TargetDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($TargetDir)
$OutDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)

# 仅为目标三元组开启静态 CRT（+crt-static）并映射构建机路径前缀，避免泄露本机路径且不影响宿主 proc-macro（edk-macros）。
$cargoHomeForRemap = if ($RustRoot) { Join-Path $RustRoot 'cargo' } elseif ($env:CARGO_HOME) { $env:CARGO_HOME } else { Join-Path $HOME '.cargo' }
$remapFlags = "--remap-path-prefix=$repoRoot=/src --remap-path-prefix=$TargetDir=/build --remap-path-prefix=$cargoHomeForRemap=/cargo"
$env:CARGO_TARGET_I686_PC_WINDOWS_MSVC_RUSTFLAGS = "-C target-feature=+crt-static $remapFlags"
$env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS = "-C target-feature=+crt-static $remapFlags"
$env:CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_RUSTFLAGS = $remapFlags

New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$isLinuxTarget = $Target -eq "x86_64-unknown-linux-gnu"
$oldCc = $env:CC_x86_64_unknown_linux_gnu
$oldAr = $env:AR_x86_64_unknown_linux_gnu
$oldSysroot = $env:KRNLN_CLANG_GLIBC_SYSROOT

$savedAndroidEnv = @{}
if ($isAndroidTarget) {
    if (!$AndroidNdk) { $AndroidNdk = $env:ANDROID_NDK_ROOT }
    if (!$AndroidNdk) { throw '请通过 -AndroidNdk 或 ANDROID_NDK_HOME 指定 Android NDK 根目录' }
    $AndroidNdk = (Resolve-Path -LiteralPath $AndroidNdk).Path
}
Push-Location $scriptDir
try {
    if ($isAndroidTarget) {
        $tools = Join-Path $AndroidNdk 'toolchains\llvm\prebuilt\windows-x86_64\bin'
        $suffix = $Target.Replace('-', '_')
        $clangTarget = if ($Target -eq 'armv7-linux-androideabi') { 'armv7a-linux-androideabi28' } else { "$($Target)28" }
        $clang = (Resolve-Path -LiteralPath (Join-Path $tools 'clang.exe')).Path
        $ar = (Resolve-Path -LiteralPath (Join-Path $tools 'llvm-ar.exe')).Path
        $androidEnv = @{
            "CC_$suffix" = $clang
            "AR_$suffix" = $ar
            "CFLAGS_$suffix" = "--target=$clangTarget -fPIC"
        }
        foreach ($name in $androidEnv.Keys) {
            $savedAndroidEnv[$name] = [Environment]::GetEnvironmentVariable($name)
            [Environment]::SetEnvironmentVariable($name, $androidEnv[$name])
        }
    }
    if ($isLinuxTarget) {
        $glibcRoot = if ($GlibcSysrootDir) {
            (Resolve-Path -LiteralPath $GlibcSysrootDir).Path
        } elseif ($env:EASYCL_GLIBC_SYSROOT -and (Test-Path -LiteralPath $env:EASYCL_GLIBC_SYSROOT)) {
            (Resolve-Path -LiteralPath $env:EASYCL_GLIBC_SYSROOT).Path
        } else {
            Join-Path $repoRoot "tools\linux-x64-glibc-sysroot"
        }
        if (-not $env:CC_x86_64_unknown_linux_gnu) {
            $clangCmd = Join-Path $glibcRoot "glibc-clang.cmd"
            if (Test-Path -LiteralPath $clangCmd -PathType Leaf) {
                $env:CC_x86_64_unknown_linux_gnu = $clangCmd
            } else {
                $clang = Get-Command clang.exe -ErrorAction SilentlyContinue | Select-Object -First 1
                if (-not $clang) { throw "未找到 glibc-clang.cmd 或 clang.exe，无法交叉编译 Linux x64 (glibc)" }
                $env:CC_x86_64_unknown_linux_gnu = $clang.Source
                $env:KRNLN_CLANG_GLIBC_SYSROOT = $glibcRoot
            }
        }
        if (-not $env:AR_x86_64_unknown_linux_gnu) {
            $arCmd = Join-Path $glibcRoot "glibc-ar.cmd"
            if (Test-Path -LiteralPath $arCmd -PathType Leaf) {
                $env:AR_x86_64_unknown_linux_gnu = $arCmd
            } else {
                $ar = Get-Command llvm-ar.exe -ErrorAction SilentlyContinue | Select-Object -First 1
                if (-not $ar) { throw "未找到 glibc-ar.cmd 或 llvm-ar.exe，无法交叉编译 Linux x64 (glibc)" }
                $env:AR_x86_64_unknown_linux_gnu = $ar.Source
            }
        }
    }
    if ($isLinuxTarget -or $isAndroidTarget) {
        Write-Host "=== Building static lib$($libStem)_static.a ($Target) ==="
        & cargo rustc --no-default-features --locked --release --target-dir $TargetDir --target $Target --features $staticFeatures --lib --crate-type staticlib
        if ($LASTEXITCODE -ne 0) { throw "staticlib 构建失败 ($Target)" }
        $libPath = Join-Path $TargetDir "$Target\release\libkrnln.a"
        $staticOut = Join-Path $OutDir "lib$($libStem)_static.a"
        Copy-Item -Force -LiteralPath $libPath -Destination $staticOut
        Copy-Item -Force -LiteralPath (Join-Path $repoRoot "easycl\third_party\yyjson\LICENSE") -Destination (Join-Path $OutDir "LICENSE-yyjson.txt")

        if ($isLinuxTarget) {
            $debugScript = wsl.exe --exec wslpath -a "$scriptDir\source_debug\build-linux.sh"
            $debugOut = wsl.exe --exec wslpath -a $OutDir
            $debugSysroot = wsl.exe --exec wslpath -a $glibcRoot
            if (!$debugScript -or !$debugOut -or !$debugSysroot) { throw 'WSL path translation failed' }
            & wsl.exe --exec bash $debugScript $debugOut $debugSysroot
            if ($LASTEXITCODE) { throw 'Linux source debugger build failed' }
        }

        Write-Host "构建完成:"
        Write-Host "  LIB : $staticOut"
        return
    }

    Write-Host "=== Building dynamic $libStem.fne ($Target) ==="
    $messages = & cargo rustc --no-default-features --locked --release --target-dir $TargetDir --target $Target @dynamicFeatures --lib --crate-type cdylib --message-format=json-render-diagnostics
    if ($LASTEXITCODE -ne 0) { throw "cdylib 构建失败 ($Target)" }
    $dllPath = Join-Path $TargetDir "$Target\release\krnln.dll"
    $fnePath = Join-Path $OutDir "$libStem.fne"
    Copy-Item -Force $dllPath $fnePath
    if ($Legacy) { return }
    if (!$Ert) {
        $resource = $messages | ConvertFrom-Json | Where-Object reason -eq 'build-script-executed' |
            ForEach-Object { Join-Path $_.out_dir 'krnln_rs.res' } | Where-Object { Test-Path -LiteralPath $_ } |
            Select-Object -First 1
        if (!$resource) { throw "Cargo 未生成核心库的 Windows 资源 ($Target)" }
        Copy-Item -LiteralPath $resource -Destination (Join-Path $OutDir "$($libStem)_static.res") -Force
    }

    Write-Host "=== Building static $($libStem)_static.lib ($Target) ==="
    & cargo rustc --no-default-features --locked --release --target-dir $TargetDir --target $Target --features $staticFeatures --lib --crate-type staticlib
    if ($LASTEXITCODE -ne 0) { throw "staticlib 构建失败 ($Target)" }
    $libPath = Join-Path $TargetDir "$Target\release\krnln.lib"
    $staticOut = Join-Path $OutDir "$($libStem)_static.lib"
    if ($Win32Provider) {
        & python -B (Join-Path $repoRoot 'thirdrt\win32\isolate.py') $libPath $staticOut $Target
        if ($LASTEXITCODE -ne 0) { throw "Win32 静态符号隔离失败 ($Target)" }
    } else {
        Copy-Item -Force $libPath $staticOut
    }
    Copy-Item -LiteralPath (Join-Path $repoRoot "easycl\third_party\yyjson\LICENSE") -Destination (Join-Path $OutDir "LICENSE-yyjson.txt")

    Write-Host "构建完成:"
    Write-Host "  FNE : $fnePath"
    Write-Host "  LIB : $staticOut"
} finally {
    Pop-Location
    foreach ($name in $savedAndroidEnv.Keys) {
        [Environment]::SetEnvironmentVariable($name, $savedAndroidEnv[$name])
    }
    $env:CC_x86_64_unknown_linux_gnu = $oldCc
    $env:AR_x86_64_unknown_linux_gnu = $oldAr
    $env:KRNLN_CLANG_GLIBC_SYSROOT = $oldSysroot
}
