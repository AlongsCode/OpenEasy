param(
    [ValidateSet("x86", "x64")]
    [string]$Arch = "x86"
)

$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$outDir = Join-Path $here "build\$Arch"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null

$vsPath = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath
$vcvars = if ($Arch -eq "x86") {
    Join-Path $vsPath "VC\Auxiliary\Build\vcvars32.bat"
} else {
    Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
}

$src = Join-Path $here "demo_lib.cpp"
$fne = Join-Path $outDir "demo_lib.fne"
$obj = Join-Path $outDir "demo_lib_static.obj"
$lib = Join-Path $outDir "demo_lib_static.lib"

Write-Host "=== Building demo_lib ($Arch): .fne + _static.lib ==="
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /LD `"$src`" /Fo:`"$outDir\demo_lib_fne.obj`" /Fe:`"$fne`" && cl /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /D__E_STATIC_LIB /c `"$src`" /Fo:`"$obj`" && lib /nologo /OUT:`"$lib`" `"$obj`""
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "OK: $fne"
Write-Host "OK: $lib"
