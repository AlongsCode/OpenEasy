[CmdletBinding()]
param(
    [ValidateSet('all', 'windows', 'linux')]
    [string]$Target = 'all',
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'
$scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$repoRoot = (Resolve-Path (Join-Path $scriptDir '..\..')).Path
$outWin = Join-Path $scriptDir 'out\win64'
$outLinux = Join-Path $scriptDir 'out\linux-x64-glibc'

Push-Location $scriptDir
try {
    if (-not $SkipTests) {
        Write-Host '[easy_android] Running unit tests...'
        & cargo test --offline
        if ($LASTEXITCODE -ne 0) { throw "cargo test failed ($LASTEXITCODE)" }
    }

    if ($Target -in 'all', 'windows') {
        Write-Host '[easy_android] Building Windows x64 binaries (+crt-static)...'
        & cargo build --offline --release --target x86_64-pc-windows-msvc --bins
        if ($LASTEXITCODE -ne 0) { throw "Windows build failed ($LASTEXITCODE)" }
        New-Item -ItemType Directory -Force -Path $outWin | Out-Null
        foreach ($bin in 'easy_android.exe', 'easy_java_edk.exe') {
            Copy-Item -Force (Join-Path $scriptDir "target\x86_64-pc-windows-msvc\release\$bin") (Join-Path $outWin $bin)
        }
    }

    if ($Target -in 'all', 'linux') {
        Write-Host '[easy_android] Building Linux x64 ELF binaries (glibc <= 2.28)...'
        $glibcRoot = Join-Path $repoRoot 'tools\linux-x64-glibc-sysroot'
        $linker = Join-Path $glibcRoot 'glibc-clang.cmd'
        if (-not (Test-Path -LiteralPath $linker)) {
            throw "Missing Linux glibc sysroot linker: $linker"
        }
        $oldLinker = $env:CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER
        $oldCc = $env:CC_x86_64_unknown_linux_gnu
        $oldAr = $env:AR_x86_64_unknown_linux_gnu
        $oldRustFlags = $env:CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_RUSTFLAGS
        try {
            $env:CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER = $linker
            $env:CC_x86_64_unknown_linux_gnu = $linker
            $env:AR_x86_64_unknown_linux_gnu = Join-Path $glibcRoot 'glibc-ar.cmd'
            $env:CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_RUSTFLAGS = "-C link-arg=-fuse-ld=lld"
            & cargo build --offline --release --target x86_64-unknown-linux-gnu --bins
            if ($LASTEXITCODE -ne 0) { throw "Linux build failed ($LASTEXITCODE)" }
        } finally {
            $env:CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER = $oldLinker
            $env:CC_x86_64_unknown_linux_gnu = $oldCc
            $env:AR_x86_64_unknown_linux_gnu = $oldAr
            $env:CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_RUSTFLAGS = $oldRustFlags
        }
        New-Item -ItemType Directory -Force -Path $outLinux | Out-Null
        foreach ($bin in 'easy_android', 'easy_java_edk') {
            Copy-Item -Force (Join-Path $scriptDir "target\x86_64-unknown-linux-gnu\release\$bin") (Join-Path $outLinux $bin)
        }
    }

    Write-Host '[easy_android] Build succeeded.'
} finally {
    Pop-Location
}
