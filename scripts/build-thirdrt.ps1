# Desktop targets use a matching VS developer shell. Android uses the NDK.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('win32','win64','linux-x64-glibc','android','android-arm64-v8a','android-armeabi-v7a','android-x86_64')][string]$Platform,
    [string]$Root,
    [string]$LinuxLibDir,
    [string]$Ndk,
    [string[]]$Libraries,
    [switch]$KeepPch,
    [ValidateRange(1,1024)][int]$Jobs = 6
)
$ErrorActionPreference = 'Stop'
if (!$Root) { $Root = "$PSScriptRoot\..\thirdrt" }
if (!$LinuxLibDir) {
    $canonicalSysroot = "$PSScriptRoot\..\bin\sysroot\linux-x64-glibc"
    $LinuxLibDir = if (Test-Path -LiteralPath $canonicalSysroot -PathType Container) {
        $canonicalSysroot
    } else {
        "$PSScriptRoot\..\bin\static_lib\linux-x64-glibc"
    }
}
$Root = (Resolve-Path -LiteralPath $Root).Path
$manifest = Get-Content "$PSScriptRoot\thirdrt.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$isGlibc = $Platform -eq 'linux-x64-glibc'
$target = @{win32='i686-pc-windows-msvc'; win64='x86_64-pc-windows-msvc'; 'linux-x64-glibc'='x86_64-unknown-linux-gnu'}[$Platform]
$android = $Platform -like 'android*'
$names = if ($android) { $manifest.android } elseif ($isGlibc) { $manifest.linux } else { $manifest.windows }
if ($Libraries) {
    $selection = $Libraries -split ','
    foreach ($item in $selection) {
        if ($item -notin $names) { throw "Unknown library for $Platform - $item" }
    }
    $names = $names | Where-Object { $_ -in $selection }
}
if ($android) {
    if (!$Ndk) { $Ndk = $env:ANDROID_NDK_HOME }
    if (!$Ndk) { $Ndk = $env:ANDROID_NDK_ROOT }
    $hint = "$PSScriptRoot\..\bin\tools\android-ndk.path"
    if (!$Ndk -and (Test-Path -LiteralPath $hint)) {
        $Ndk = (Get-Content -LiteralPath $hint -Encoding UTF8 -Raw).Trim()
        if (![IO.Path]::IsPathRooted($Ndk)) { $Ndk = Join-Path (Split-Path $hint) $Ndk }
    }
    if (!$Ndk -or !(Test-Path -LiteralPath "$Ndk\build\cmake\android.toolchain.cmake")) {
        throw 'Pass -Ndk or set ANDROID_NDK_HOME to an Android NDK directory.'
    }
    $Ndk = (Resolve-Path -LiteralPath $Ndk).Path
    $rust = @($names | Where-Object { Test-Path -LiteralPath "$Root\$_\Cargo.toml" })
    $cpp = @($names | Where-Object { $_ -notin $rust })
    $abis = if ($Platform -eq 'android') { 'arm64-v8a','armeabi-v7a','x86_64' } else { $Platform.Substring(8) }
    foreach ($abi in $abis) {
        $opts = @{ Root = $Root; Abi = $abi; Ndk = $Ndk; Jobs = $Jobs }
        if ($rust.Count) { & "$PSScriptRoot\build-android-rust.ps1" @opts -Libraries $rust }
        if ($cpp.Count) { & "$PSScriptRoot\build-android-cmake.ps1" @opts -Libraries $cpp }
        foreach ($name in $names) {
            $file = "$Root\$name\out\android-$abi\lib$($name)_static.a"
            if (!(Test-Path -LiteralPath $file -PathType Leaf)) { throw "Missing $file" }
        }
    }
    return
}
if (!$isGlibc -and ($env:VSCMD_ARG_TGT_ARCH -ne $(if ($Platform -eq 'win32') {'x86'} else {'x64'}))) {
    throw "Select the matching MSVC environment for $Platform"
}
foreach ($name in $names) {
    $src = Join-Path $Root $name
    $out = Join-Path $src "out\$Platform"
    Write-Host "=== $Platform / $name ==="
    if (!$isGlibc -and $name -in $manifest.ert_windows_extensions) {
        & "$Root\win32\build-extensions.ps1" -Libraries @($name) -Jobs $Jobs
        continue
    }
    if (Test-Path -LiteralPath "$src\Cargo.toml") {
        # Keep each library's Cargo flags and toolchain settings local to that process.
        & powershell.exe -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\build-rust-lib.ps1" -LibDir $src -Name $name -Target $target -OutDir $out
    } elseif ($isGlibc) {
        # C++ libraries using the standard EDK layout share a verified runtime.
        $custom = $name -in 'DeelxRegEx','iconv'
        $cache = if ($custom) { $out } else { Join-Path $Root 'DeelxRegEx\out\linux-x64-glibc' }
        $pkg = Join-Path $cache 'libstdc++-10-dev.deb'
        if (!(Test-Path -LiteralPath $pkg -PathType Leaf)) {
            New-Item -ItemType Directory -Force -Path $cache | Out-Null
            $cachedDeb = Join-Path $Root "DeelxRegEx\out\linux-x64-glibc\libstdc++-10-dev.deb"
            if (Test-Path -LiteralPath $cachedDeb -PathType Leaf) {
                Copy-Item -LiteralPath $cachedDeb -Destination $pkg -Force
            } else {
                # Use the Windows certificate store when WSL lacks a CA bundle.
                $url = 'https://deb.debian.org/debian/pool/main/g/gcc-10/libstdc++-10-dev_10.2.1-6_amd64.deb'
                Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile "$pkg.part"
                Move-Item -LiteralPath "$pkg.part" -Destination $pkg
            }
        }
        $scriptFile = if ($custom) { "$src\build-linux.sh" } else { "$PSScriptRoot\build-linux-cxx.sh" }
        $script = wsl.exe --exec wslpath -a $scriptFile
        $lib = wsl.exe --exec wslpath -a "$LinuxLibDir"
        if (!$script -or !$lib) { throw 'WSL path translation failed' }
        if ($custom) {
            & wsl.exe --exec env "EASY_LINUX_LIB=$lib" bash $script
        } else {
            $sourceDir = wsl.exe --exec wslpath -a "$src"
            $cacheDir = wsl.exe --exec wslpath -a "$cache"
            if (!$sourceDir -or !$cacheDir) { throw 'WSL source/cache path translation failed' }
            & wsl.exe --exec env "EASY_LINUX_LIB=$lib" "JOBS=$Jobs" "EASY_LIB_SRC=$sourceDir" "EASY_GLIBC_CXX_CACHE=$cacheDir" bash $script $name
        }
    } else {
        & cmake -S $src -B $out -G Ninja -DCMAKE_BUILD_TYPE=Release
        if ($LASTEXITCODE) { throw "$name configure failed ($Platform)" }
        # Ninja treats the PCH as a side effect of this object. A previous
        # low-disk build may have removed only the PCH, leaving a stale producer.
        foreach ($kind in 'edk_dynamic','edk_static') {
            $base = "$out\CMakeFiles\$kind.dir\cmake_pch.cxx"
            if ((Test-Path -LiteralPath "$base.obj" -PathType Leaf) -and !(Test-Path -LiteralPath "$base.pch")) {
                Remove-Item -LiteralPath "$base.obj"
            }
        }
        & cmake --build $out --target edk_dynamic edk_static --parallel $Jobs
        if (!$LASTEXITCODE -and !$KeepPch) {
            # Two MSVC PCH files per project and architecture can exceed 20 GB.
            foreach ($kind in 'edk_dynamic','edk_static') {
                $pch = "$out\CMakeFiles\$kind.dir\cmake_pch.cxx.pch"
                if (Test-Path -LiteralPath $pch -PathType Leaf) { Remove-Item -LiteralPath $pch }
            }
        }
    }
    if ($LASTEXITCODE) { throw "$name build failed ($Platform)" }
    $files = if ($isGlibc) { "lib${name}_static.a" } else { "$name.fne","${name}_static.lib" }
    foreach ($file in $files) {
        if (!(Test-Path -LiteralPath "$out\$file" -PathType Leaf)) { throw "Missing $out\$file" }
    }
}
