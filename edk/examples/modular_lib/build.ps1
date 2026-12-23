param(
    [ValidateSet("x86", "x64")]
    [string]$Arch = "x86"
)

$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$outDir = Join-Path $here "build\$Arch"
$objFneDir = Join-Path $outDir "obj_fne"
$objStaticDir = Join-Path $outDir "obj_static"
New-Item -ItemType Directory -Force -Path $objFneDir, $objStaticDir | Out-Null

$vsPath = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath
$vcvars = if ($Arch -eq "x86") {
    Join-Path $vsPath "VC\Auxiliary\Build\vcvars32.bat"
} else {
    Join-Path $vsPath "VC\Auxiliary\Build\vcvars64.bat"
}

# 自动扫描所有 .cpp（新命令/新类型/新常量只要放进目录就会自动编入！）
$sources = Get-ChildItem -Path $here -Recurse -Filter "*.cpp" |
    Where-Object { $_.FullName -notlike "*\build\*" } |
    Sort-Object FullName |
    ForEach-Object { "`"$($_.FullName)`"" }
$srcList = $sources -join " "

$fne = Join-Path $outDir "modlib.fne"
$lib = Join-Path $outDir "modlib_static.lib"

Write-Host "=== Building modular_lib ($Arch): $($sources.Count) translation units ==="
cmd /c "`"$vcvars`" >nul && cl /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /c $srcList /Fo:`"$objFneDir\\`" && link /nologo /DLL /OPT:REF /OPT:ICF /OUT:`"$fne`" `"$objFneDir\*.obj`" && cl /nologo /std:c++20 /utf-8 /O2 /MT /EHsc /D__E_STATIC_LIB /c $srcList /Fo:`"$objStaticDir\\`" && lib /nologo /OUT:`"$lib`" `"$objStaticDir\*.obj`""
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "OK: $fne"
Write-Host "OK: $lib"
