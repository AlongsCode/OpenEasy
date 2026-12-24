# Compile the same static EDK entry points used by the desktop support libraries.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string[]]$Libraries,
    [Parameter(Mandatory)][ValidateSet('arm64-v8a','armeabi-v7a','x86_64')][string]$Abi,
    [Parameter(Mandatory)][string]$Ndk,
    [string]$Root,
    [ValidateRange(1, 1024)][int]$Jobs = 4
)
$ErrorActionPreference = 'Stop'
if (!$Root) { $Root = "$PSScriptRoot\..\thirdrt" }
$Root = (Resolve-Path -LiteralPath $Root).Path
$tools = (Resolve-Path -LiteralPath "$Ndk\toolchains\llvm\prebuilt\windows-x86_64\bin").Path
$target = switch ($Abi) {
    'arm64-v8a'   { 'aarch64-linux-android' }
    'armeabi-v7a' { 'armv7-linux-androideabi' }
    'x86_64'      { 'x86_64-linux-android' }
}
$clangTarget = if ($Abi -eq 'armeabi-v7a') { 'armv7a-linux-androideabi28' } else { "$($target)28" }
$suffix = $target.Replace('-', '_')
$cache = Join-Path (Split-Path -Parent $PSScriptRoot) 'out\android-rust'
$isolate = Join-Path $PSScriptRoot 'isolate_staticlib.py'

# Share dependencies across the independent Cargo workspaces. Optimize for APK
# size and avoid redoing full-program LTO for every static library.
$settings = @{
    "CC_$suffix" = "$tools\clang.exe"
    "AR_$suffix" = "$tools\llvm-ar.exe"
    "CFLAGS_$suffix" = "--target=$clangTarget -fPIC"
    CARGO_TARGET_DIR = $cache
    CARGO_BUILD_JOBS = $Jobs
    CARGO_PROFILE_RELEASE_OPT_LEVEL = 's'
    CARGO_PROFILE_RELEASE_LTO = 'off'
    CARGO_PROFILE_RELEASE_CODEGEN_UNITS = '16'
    RUSTFLAGS = '-C relocation-model=pic'
}
$saved = @{}
try {
    foreach ($key in $settings.Keys) {
        $saved[$key] = [Environment]::GetEnvironmentVariable($key)
        [Environment]::SetEnvironmentVariable($key, $settings[$key])
    }
    foreach ($name in $Libraries -split ',') {
        if ($name -notmatch '^[a-zA-Z0-9_]+$') { throw "Invalid support library name: $name" }
        $src = Join-Path $Root $name
        $out = Join-Path $src "out\android-$Abi"
        $manifest = Join-Path $src 'Cargo.toml'
        Write-Host "=== android-$Abi / $name ==="
        $metadata = & cargo metadata --manifest-path $manifest --locked --no-deps --format-version 1 | ConvertFrom-Json
        if ($LASTEXITCODE) { throw "Cannot read $manifest" }
        $lib = @($metadata.packages.targets | Where-Object { 'staticlib' -in $_.crate_types })
        if ($lib.Count -ne 1) { throw "Expected one Rust staticlib target in $manifest" }
        & cargo rustc --manifest-path $manifest --locked --release --target $target --features static-lib --lib --crate-type staticlib
        if ($LASTEXITCODE) { throw "$name compilation failed ($Abi)" }

        # Only retain the command exports and the notification entry point.
        # Localize Rust runtime and dependency symbols before combining libraries.
        $raw = Join-Path $cache "$target\release\lib$($lib[0].name).a"
        $file = Join-Path $out "lib$($name)_static.a"
        $notify = $name.ToLowerInvariant() + '_ProcessNotifyLib'
        & python -B $isolate $raw $file --target $target --commands-tsv "$src\commands.tsv" --public-symbol $notify
        if ($LASTEXITCODE) { throw "$name symbol isolation failed ($Abi)" }
        # The precompiled Rust standard library includes DWARF and LLVM bitcode.
        # Android consumes native relocatable objects, so these can be discarded.
        & "$tools\llvm-objcopy.exe" --strip-debug --remove-section=.llvmbc --remove-section=.llvmcmd $file
        if ($LASTEXITCODE) { throw "$name archive cleanup failed ($Abi)" }
        $exports = & "$tools\llvm-nm.exe" --defined-only --extern-only -j $file
        if ($LASTEXITCODE -or $notify -cnotin $exports) { throw "Missing $notify in $file" }
        foreach ($row in (Get-Content -LiteralPath "$src\commands.tsv" -Encoding UTF8 | Select-Object -Skip 1)) {
            $symbol = $row.Split([char]9)[3]
            if ($symbol -and $symbol -cnotin $exports) { throw "Missing $symbol in $file" }
        }
    }
} finally {
    foreach ($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key, $saved[$key]) }
}
