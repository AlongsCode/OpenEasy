# Run in an x86 or x64 Native Tools shell.
param(
    [ValidateSet('win32', 'win64')][string]$Platform = $(if ($env:VSCMD_ARG_TGT_ARCH -eq 'x86') { 'win32' } else { 'win64' }),
    [string]$LegacyFne = '',
    [switch]$Extensions,
    [string]$Work = (Join-Path ([IO.Path]::GetTempPath()) 'easy-ert-test')
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$ert = Join-Path $root "ert\out\ert\$Platform"
$win = Join-Path $root "thirdrt\win32\out\$Platform"
$null = New-Item -ItemType Directory -Force -Path $Work
$program = Join-Path $Work "probe-$Platform"
$flags = @('/nologo', '/std:c++20', '/utf-8', '/MT', '/EHsc', "/I$root\edk\include",
    "$PSScriptRoot\ert_basic_test.cpp", "/Fo$program.obj", 'user32.lib')
$extraFne = @()
$extraLibs = @()
if ($Extensions) {
    $flags += '/DERT_EXTENSIONS'
    foreach ($name in 'eGrid','EChartBar','ExtMenu','iext') {
        $path = Join-Path $root "thirdrt\$name\out\ert\$Platform"
        $extraFne += "$path\$name.fne"
        $extraLibs += "$path\$($name)_static.lib"
    }
    $extraLibs += @('gdiplus.lib','shlwapi.lib','comdlg32.lib','winspool.lib','msimg32.lib','oleaut32.lib')
}
& cl.exe @flags "/Fe$program.exe"
if ($LASTEXITCODE) { throw '编译动态探针失败' }
if ($LegacyFne) {
    & "$program.exe" (Resolve-Path -LiteralPath $LegacyFne).Path
    if ($LASTEXITCODE) { throw '旧核心参照结果不符' }
}
& "$program.exe" "$ert\ert.fne" "$win\win32.fne" @extraFne
if ($LASTEXITCODE) { throw '动态服务验证失败' }
& "$program.exe" "$ert\ert.fne" '--missing'
if ($LASTEXITCODE -ne -1) { throw '缺少窗口服务时未报告运行时错误' }
$libs = @("$ert\ert_static.lib", "$win\win32_static.lib", "$win\win32_static.res",
    'gdi32.lib', 'advapi32.lib', 'shell32.lib', 'comctl32.lib', 'ws2_32.lib', 'userenv.lib',
    'bcrypt.lib', 'ntdll.lib', 'synchronization.lib')
& cl.exe @flags /DERT_STATIC "/Fe$program-static.exe" @libs @extraLibs
if ($LASTEXITCODE) { throw '编译静态探针失败' }
& "$program-static.exe"
if ($LASTEXITCODE) { throw '静态服务验证失败' }
