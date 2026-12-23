# 通用 Rust 支持库构建脚本（替代各 thirdrt/* 下重复的 build.ps1）。
param(
    [Parameter(Mandatory)][string]$LibDir,
    [string]$Name = "",
    [string]$Target = "i686-pc-windows-msvc",
    [string]$OutDir = "",
    [string]$TargetDir = "",
    [string]$RustRoot = "D:\rust"
)

$ErrorActionPreference = "Stop"
$LibDir = (Resolve-Path -LiteralPath $LibDir).Path
if ([string]::IsNullOrWhiteSpace($Name)) { $Name = Split-Path -Leaf $LibDir }

if (-not (Get-Command cargo -ErrorAction SilentlyContinue)) {
    $candidateBin = Join-Path $RustRoot "cargo\bin"
    if (Test-Path (Join-Path $candidateBin "cargo.exe")) {
        if (-not $env:RUSTUP_HOME) { $env:RUSTUP_HOME = Join-Path $RustRoot "rustup" }
        if (-not $env:CARGO_HOME) { $env:CARGO_HOME = Join-Path $RustRoot "cargo" }
        $env:Path = "$candidateBin;$env:Path"
    }
}

if ([string]::IsNullOrWhiteSpace($OutDir)) { $OutDir = Join-Path $LibDir "out" }
if ([string]::IsNullOrWhiteSpace($TargetDir)) {
    $TargetDir = if ($env:CARGO_TARGET_DIR) { $env:CARGO_TARGET_DIR } else { Join-Path $LibDir "target" }
}
New-Item -ItemType Directory -Force -Path $OutDir, $TargetDir | Out-Null
$OutDir = (Resolve-Path -LiteralPath $OutDir).Path
$TargetDir = (Resolve-Path -LiteralPath $TargetDir).Path
$env:CARGO_TARGET_DIR = $TargetDir

# 仅对目标三元组启用静态 CRT，避免影响宿主 proc-macro（edk-macros）。
$env:CARGO_TARGET_I686_PC_WINDOWS_MSVC_RUSTFLAGS = "-C target-feature=+crt-static"
$env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS = "-C target-feature=+crt-static"

if ($Target -eq "x86_64-unknown-linux-gnu") {
    $glibcRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\tools\linux-x64-glibc-sysroot")).Path
    if (-not $env:CC_x86_64_unknown_linux_gnu -and (Test-Path "$glibcRoot\glibc-clang.cmd")) {
        $env:CC_x86_64_unknown_linux_gnu = "$glibcRoot\glibc-clang.cmd"
    }
    if (-not $env:AR_x86_64_unknown_linux_gnu -and (Test-Path "$glibcRoot\glibc-ar.cmd")) {
        $env:AR_x86_64_unknown_linux_gnu = "$glibcRoot\glibc-ar.cmd"
    }
}

$extraPublic = @{
    eCompress  = @("ecompress_GetInterface_ZIP")
    eExcel2000 = @("eexcel2000_GetInterface_ExcelApp", "eexcel2000_GetInterface_ExcelWorkbooks", "eexcel2000_GetInterface_ExcelCharts")
    ePPT2000   = @("eppt2000_GetInterface_PPTApp", "eppt2000_GetInterface_PPTPresentations", "eppt2000_GetInterface_PPTPlay")
    eWord2000  = @("eword2000_GetInterface_WordApp", "eword2000_GetInterface_WordDocuments", "eword2000_GetInterface_WordShapes")
}

Push-Location $LibDir
try {
    $meta = & cargo metadata --no-deps --format-version 1 | ConvertFrom-Json
    if ($LASTEXITCODE -ne 0) { throw "无法读取 $LibDir\Cargo.toml" }
    $crate = ($meta.packages[0].targets | Where-Object { $_.kind -contains "lib" -or $_.kind -contains "cdylib" -or $_.kind -contains "staticlib" } | Select-Object -First 1).name.Replace("-", "_")

    $isLinux = $Target -like "*-linux-*"
    if (-not $isLinux) {
        Write-Host "=== Building dynamic $Name.fne ($Target) ==="
        & cargo rustc --release --target $Target --lib --crate-type cdylib
        if ($LASTEXITCODE -ne 0) { throw "cdylib 构建失败 ($Name / $Target)" }
        Copy-Item -Force (Join-Path $TargetDir "$Target\release\$crate.dll") (Join-Path $OutDir "$Name.fne")
    }

    $staticFile = if ($isLinux) { "lib${Name}_static.a" } else { "${Name}_static.lib" }
    $rawStatic  = if ($isLinux) { "lib$crate.a" } else { "$crate.lib" }
    Write-Host "=== Building static $staticFile ($Target) ==="
    & cargo rustc --release --target $Target --features static-lib --lib --crate-type staticlib
    if ($LASTEXITCODE -ne 0) { throw "staticlib 构建失败 ($Name / $Target)" }

    $lower = $Name.ToLowerInvariant()
    $isoArgs = @(
        (Join-Path $PSScriptRoot "isolate_staticlib.py"),
        (Join-Path $TargetDir "$Target\release\$rawStatic"),
        (Join-Path $OutDir $staticFile),
        "--target", $Target,
        "--prefix", "__edk_${lower}_",
        "--commands-tsv", (Join-Path $LibDir "commands.tsv"),
        "--public-symbol", "${lower}_ProcessNotifyLib"
    )
    if (-not $isLinux -and $extraPublic.ContainsKey($Name)) {
        foreach ($sym in $extraPublic[$Name]) {
            $isoArgs += @("--public-symbol", $sym)
        }
    }
    & python @isoArgs
    if ($LASTEXITCODE -ne 0) { throw "$Name 静态库符号隔离失败 ($Target)" }
} finally {
    Pop-Location
}
