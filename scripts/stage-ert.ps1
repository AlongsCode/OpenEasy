# Build an isolated ERT toolchain from the verified release.
[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Destination,
    [string]$BinDir = "$PSScriptRoot\..\bin",
    [string]$LinuxAlGui = "",
    [string]$LinuxIde = "",
    [string[]]$Libraries = @(),
    [switch]$Android,
    [switch]$IncludeMigration
)
$ErrorActionPreference = 'Stop'
$out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
if (Test-Path -LiteralPath $out) { throw "Choose a new output directory: $out" }
$BinDir = (Resolve-Path -LiteralPath $BinDir).Path
$release = Get-Content "$PSScriptRoot\thirdrt.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$Libraries = @($Libraries -split ',' | Where-Object { $_ })
foreach ($name in $Libraries) {
    if ($name -notin $release.windows -and $name -ne 'algui_gauge') { throw "Unknown library: $name" }
}
$providers = @('ert','win32','algui') + $Libraries
if ($Android) {
    $providers += 'android_memory','android_qr','android_proto','android_media'
    $providers += $release.android_java
}
$entries = Get-Content "$BinDir\ert-manifest.json" -Raw -Encoding UTF8 | ConvertFrom-Json
$required = @('EasyLens.exe','easycl/easycl.exe',
              'libs/ert/lib.meta.json',
              'libs/ert/native/win32/ert.fne','libs/ert/native/win64/ert.fne',
              'libs/ert/native/linux-x64-glibc/libert_static.a',
              'sysroot/linux-x64-glibc/libeasy_source_debug.a')
if ($IncludeMigration) { $required += 'ToBeDel/krnln.fne','easy_migrate.exe' }
if ($Android) { $required += 'libs/ert/native/android-arm64-v8a/libert_static.a','libs/ert/native/android-armeabi-v7a/libert_static.a','libs/ert/native/android-x86_64/libert_static.a' }
foreach ($file in $required) {
    if ($file -notin $entries.path) { throw "Incomplete release manifest. Run sync-bin.ps1 first. Missing: $file" }
}

function Copy-VerifiedFile([string]$Source, [string]$Relative, [string]$Expected) {
    $path = Join-Path $out $Relative
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
    [IO.File]::Copy((Resolve-Path -LiteralPath $Source).Path, $path, $false)
    $hash = (Get-FileHash -LiteralPath $path).Hash
    if ($Expected -and $hash -ne $Expected) { throw "Source release has changed: $Source" }
    [pscustomobject]@{path = $Relative; sha256 = $hash}
}

$samples = @{}
if ($release.example_dirs) {
    foreach ($sample in $release.example_dirs.PSObject.Properties) {
        $dir = $sample.Value
        if ($dir -like '全平台-*') {
            if ($dir -eq '全平台-日和咖啡' -and 'EDataStructure' -notin $Libraries) { continue }
            if ($dir -in '全平台-交互动效','全平台-光影180','全平台-桌面控件套装' -and 'algui_gauge' -notin $Libraries) { continue }
            $samples["examples/$dir/"] = $true
        } elseif (($dir -like '安卓-*' -or $dir -like '移动端-*') -and $Android) {
            $samples["examples/$dir/"] = $true
        }
    }
}

# Use the same artifact list as the full distribution, excluding user files and signing keys.
$manifest = foreach ($item in $entries) {
    $name = $item.path
    if (!$name -or $name -match '(^/|\\|\.\.|:)' -or $item.sha256 -notmatch '^[A-F0-9]{64}$') { throw "Invalid artifact: $name" }
    if ($name -match '^libs/([^/]+)/' -and $Matches[1] -notin $providers) { continue }
    if ($name -like 'ToBeDel/*' -and (!$IncludeMigration -or $name -ne 'ToBeDel/krnln.fne')) { continue }
    if ($name -eq 'easy_migrate.exe' -and !$IncludeMigration) { continue }
    if ($name -match '^(tools/|libs/[^/]+/android/|libs/[^/]+/native/android-)' -and !$Android) { continue }
    if ($name -like 'examples/*' -and ($name -notmatch '^examples/([^/]+)/' -or !$samples.ContainsKey("examples/$($Matches[1])/"))) { continue }
    if ($name -in 'EasyLens','libalgui.so') { continue }
    if ($LinuxAlGui -and $name -eq 'libs/algui/native/linux-x64-glibc/libalgui_static.a') {
        Copy-VerifiedFile "$LinuxAlGui\libalgui_static.a" $name ''
    } elseif ($LinuxAlGui -and $name -match '^sysroot/linux-x64-glibc/(libstdc\+\+\.a|lib(X11|xcb|fontconfig|freetype)\.so)$') {
        Copy-VerifiedFile "$LinuxAlGui\$($Matches[1])" $name ''
    } else {
        $relative = if ($name -eq 'ERT.md') { 'README.md' } else { $name }
        Copy-VerifiedFile "$BinDir\$name" $relative $item.sha256
    }
}
if ($LinuxIde) {
    foreach ($file in 'EasyLens','libalgui.so') {
        $manifest += Copy-VerifiedFile "$LinuxIde\$file" $file ''
    }
}
$manifest += Copy-VerifiedFile "$PSScriptRoot\start-ert.cmd" 'EasyMaxCore-ERT.cmd' ''
$manifest | ConvertTo-Json | Set-Content -LiteralPath "$out\manifest.json" -Encoding UTF8
Write-Host "ERT: $($manifest.Count) files in $out"
