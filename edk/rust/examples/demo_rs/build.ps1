param(
    [string]$OutRoot = (Join-Path $PSScriptRoot 'out'),
    [string]$TargetDir = (Join-Path $PSScriptRoot '..\..\target'),
    [string]$RustRoot = "",
    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"

if ($RustRoot) {
    $env:RUSTUP_HOME = Join-Path $RustRoot 'rustup'
    $env:CARGO_HOME = Join-Path $RustRoot 'cargo'
}
if ($env:CARGO_HOME) { $env:Path = "$(Join-Path $env:CARGO_HOME 'bin');$env:Path" }
$OutRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutRoot)
$TargetDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($TargetDir)
$env:CARGO_TARGET_DIR = $TargetDir

# Static CRT (+crt-static) for target builds only (leaves host proc-macro edk-macros dynamic)
$targetFlags = "-C target-feature=+crt-static -D warnings"
$env:CARGO_TARGET_I686_PC_WINDOWS_MSVC_RUSTFLAGS = $targetFlags
$env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS = $targetFlags

$workspaceRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..")
Push-Location $workspaceRoot
try {
    Write-Host "=== Rust Toolchain ==="
    & rustc --version
    & cargo --version

    $targets = @(
        @{ Triple = "i686-pc-windows-msvc";   Arch = "x86" },
        @{ Triple = "x86_64-pc-windows-msvc"; Arch = "x64" }
    )

    if (-not $SkipTests) {
        foreach ($t in $targets) {
            Write-Host "`n=== cargo test --workspace --target $($t.Triple) ($($t.Arch)) ==="
            & cargo test --workspace --target $t.Triple
            if ($LASTEXITCODE -ne 0) { throw "cargo test failed for $($t.Triple)" }
        }
    }

    foreach ($t in $targets) {
        $triple = $t.Triple
        $arch = $t.Arch
        $archOut = Join-Path $OutRoot $arch
        New-Item -ItemType Directory -Force -Path $archOut | Out-Null

        Write-Host "`n=== Building dynamic demo_rs.fne ($arch / $triple) ==="
        & cargo rustc --manifest-path "examples/demo_rs/Cargo.toml" --release --target $triple --lib --crate-type cdylib
        if ($LASTEXITCODE -ne 0) { throw "cdylib build failed for $triple" }

        $dllPath = Join-Path $TargetDir "$triple\release\demo_rs.dll"
        $fnePath = Join-Path $archOut "demo_rs.fne"
        Copy-Item -Force $dllPath $fnePath

        Write-Host "=== Building static demo_rs_static.lib ($arch / $triple) ==="
        & cargo rustc --manifest-path "examples/demo_rs/Cargo.toml" --release --target $triple --features static-lib --lib --crate-type staticlib
        if ($LASTEXITCODE -ne 0) { throw "staticlib build failed for $triple" }

        $libPath = Join-Path $TargetDir "$triple\release\demo_rs.lib"
        $staticOut = Join-Path $archOut "demo_rs_static.lib"
        Copy-Item -Force $libPath $staticOut

        Write-Host "[$arch] Built:"
        Write-Host "  FNE : $fnePath ($((Get-Item $fnePath).Length) B)"
        Write-Host "  LIB : $staticOut ($((Get-Item $staticOut).Length) B)"
    }
} finally {
    Pop-Location
}
