param(
    [string]$OutRoot = (Join-Path $PSScriptRoot 'out'),
    [string]$TargetDir = (Join-Path $PSScriptRoot '..\..\target'),
    [string]$RustRoot = "",
    [switch]$SkipTests
)

$ErrorActionPreference = "Stop"

function Resolve-Python {
    $candidates = @(
        @{ Exe = "python";  Prefix = @() },
        @{ Exe = "py";      Prefix = @("-3") },
        @{ Exe = "python3"; Prefix = @() }
    )
    foreach ($c in $candidates) {
        $cmd = Get-Command $c.Exe -ErrorAction SilentlyContinue
        if (-not $cmd) { continue }
        try {
            $checkArgs = @($c.Prefix) + @("-c", "import sys; print(sys.version_info[0])")
            $ver = & $cmd.Source @checkArgs 2>$null
            if ($LASTEXITCODE -eq 0 -and ($ver | Out-String).Trim() -eq "3") {
                return @{ Exe = $cmd.Source; Prefix = $c.Prefix }
            }
        } catch { }
    }
    throw "未找到可用的 Python 3（已检查 python / py -3 / python3）。静态库符号隔离依赖 Python 3 与 Rust llvm-tools，请安装 Python 3 并确保加入 PATH。"
}

if ($RustRoot) {
    $env:RUSTUP_HOME = Join-Path $RustRoot 'rustup'
    $env:CARGO_HOME = Join-Path $RustRoot 'cargo'
}
if ($env:CARGO_HOME) { $env:Path = "$(Join-Path $env:CARGO_HOME 'bin');$env:Path" }
$OutRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutRoot)
$TargetDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($TargetDir)
$env:CARGO_TARGET_DIR = $TargetDir

$pythonInfo = Resolve-Python
$workspaceRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$isolateScript = Join-Path $workspaceRoot "tools\isolate_staticlib.py"
if (-not (Test-Path -LiteralPath $isolateScript)) {
    throw "缺少静态库符号隔离脚本: $isolateScript"
}

$demoPublicSymbols = @(
    "demo_rs_ProcessNotifyLib",
    "demo_rs_fnAdd",
    "demo_rs_fnGreet",
    "demo_rs_fnSwapI32",
    "demo_rs_fnXorBytes",
    "demo_rs_fnSumVariadic",
    "demo_rs_fnDoubleArray",
    "demo_rs_fnCheckedDiv",
    "demo_rs_fnTriggerPanic",
    "demo_rs_fnEditAppend",
    "demo_rs_fnEditClear",
    "demo_rs_GetInterface_RustBadge",
    "demo_rs_GetInterface_RustEditBox"
)

# Static CRT (+crt-static) for target builds only (leaves host proc-macro edk-macros dynamic)
$targetFlags = "-C target-feature=+crt-static -D warnings"
$env:CARGO_TARGET_I686_PC_WINDOWS_MSVC_RUSTFLAGS = $targetFlags
$env:CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS = $targetFlags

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

            Write-Host "=== cargo test --workspace --target $($t.Triple) --features static-lib ($($t.Arch)) ==="
            & cargo test --workspace --target $t.Triple --features static-lib
            if ($LASTEXITCODE -ne 0) { throw "cargo test --features static-lib failed for $($t.Triple)" }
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
        $isoArgs = @(
            "-B",
            $isolateScript,
            $libPath,
            $staticOut,
            "--target", $triple,
            "--prefix", "__edk_demo_rs_"
        )
        foreach ($sym in $demoPublicSymbols) {
            $isoArgs += @("--public-symbol", $sym)
        }
        $pyArgs = @($pythonInfo.Prefix) + $isoArgs
        & $pythonInfo.Exe @pyArgs
        if ($LASTEXITCODE -ne 0) {
            throw "demo_rs staticlib symbol isolation failed for $triple (ensure rustup component add llvm-tools)"
        }

        Write-Host "[$arch] Built:"
        Write-Host "  FNE : $fnePath ($((Get-Item $fnePath).Length) B)"
        Write-Host "  LIB : $staticOut ($((Get-Item $staticOut).Length) B)"
    }
} finally {
    Pop-Location
}
