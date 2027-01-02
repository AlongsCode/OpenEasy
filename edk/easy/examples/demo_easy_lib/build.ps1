<#
.SYNOPSIS
    使用 easycl 构建纯 Easy 支持库示例（demo_easy_lib）及 edk_easy 模块。

.DESCRIPTION
    从同一份纯 Easy 易语言源码构建：
      1. edk_easy.ec（可被其他 Easy 支持库工程通过 "modules" 引用的易语言 EDK 模块）
      2. demo_easy_lib 动态支持库（Windows x86/x64 .dll 与 .fne；Android .so）
      3. demo_easy_lib 静态支持库归档（--static-lib：Windows .lib；Linux/Android .a）

.PARAMETER Arch
    目标架构：all（默认，构建 x86 + x64）、x86、x64、linux-x64、android-arm64。

.PARAMETER Easycl
    可选：显式指定 easycl.exe 路径；省略时自动从仓库 bin/easycl/easycl.exe 查找。

.PARAMETER OutDir
    可选：输出目录，默认输出至 edk/easy/examples/demo_easy_lib/out/（不入库）。

.EXAMPLE
    .\build.ps1
    .\build.ps1 -Arch x64
    .\build.ps1 -Arch linux-x64
#>
[CmdletBinding()]
param(
    [ValidateSet('all', 'x86', 'x64', 'linux-x64', 'android-arm64')]
    [string]$Arch = 'all',
    [string]$Easycl = '',
    [string]$OutDir = ''
)

$ErrorActionPreference = 'Stop'

$ScriptDir = if ($PSScriptRoot) { $PSScriptRoot } else { Split-Path -Parent $MyInvocation.MyCommand.Path }
$EdkEasyDir = (Resolve-Path (Join-Path $ScriptDir '..\..')).Path
$RepoRoot = (Resolve-Path (Join-Path $EdkEasyDir '..\..')).Path

if (-not $Easycl) {
    $Easycl = Join-Path $RepoRoot 'bin\easycl\easycl.exe'
}
if (-not (Test-Path $Easycl)) {
    throw "未找到 easycl 编译器: $Easycl（可先执行 .\scripts\sync-bin.ps1 或通过 -Easycl 指定路径）"
}

if (-not $OutDir) {
    $OutDir = Join-Path $ScriptDir 'out'
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$EdkModuleProj = Join-Path $EdkEasyDir 'edk_easy.eproj'
$DemoProj = Join-Path $ScriptDir 'demo_easy_lib.eproj'

function Invoke-Easycl {
    param([string[]]$CliArgs)
    Write-Host (">> {0} {1}" -f $Easycl, ($CliArgs -join ' '))
    & $Easycl @CliArgs
    if ($LASTEXITCODE -ne 0) {
        throw "easycl 执行失败（退出码 $LASTEXITCODE）"
    }
}

Write-Host "=== [1/2] 构建 edk_easy.ec 易语言 EDK 模块 ==="
$EdkEcOut = Join-Path $OutDir 'edk_easy.ec'
if (Test-Path $EdkEcOut) { Remove-Item -Force -Path $EdkEcOut }
Invoke-Easycl @('compile', $EdkModuleProj, '-o', $EdkEcOut)

$Targets = if ($Arch -eq 'all') { @('x86', 'x64') } else { @($Arch) }

Write-Host "=== [2/2] 构建 demo_easy_lib 纯 Easy 支持库（目标: $($Targets -join ', ')）==="
foreach ($t in $Targets) {
    $tOut = Join-Path $OutDir $t
    New-Item -ItemType Directory -Force -Path $tOut | Out-Null

    switch ($t) {
        'x86' {
            $dll = Join-Path $tOut 'demo_easy_lib.dll'
            $fne = Join-Path $tOut 'demo_easy_lib.fne'
            $lib = Join-Path $tOut 'demo_easy_lib_static.lib'
            Invoke-Easycl @('compile', $DemoProj, '-o', $dll)
            Copy-Item -Force -Path $dll -Destination $fne
            Invoke-Easycl @('compile', $DemoProj, '--static-lib', '-o', $lib)
        }
        'x64' {
            $dll = Join-Path $tOut 'demo_easy_lib.dll'
            $fne = Join-Path $tOut 'demo_easy_lib.fne'
            $lib = Join-Path $tOut 'demo_easy_lib_static.lib'
            Invoke-Easycl @('compile', $DemoProj, '--x64', '-o', $dll)
            Copy-Item -Force -Path $dll -Destination $fne
            Invoke-Easycl @('compile', $DemoProj, '--x64', '--static-lib', '-o', $lib)
        }
        'linux-x64' {
            $libA = Join-Path $tOut 'libdemo_easy_lib_static.a'
            Invoke-Easycl @('compile', $DemoProj, '--linux-x64', '--static-lib', '-o', $libA)
        }
        'android-arm64' {
            $so = Join-Path $tOut 'libdemo_easy_lib.so'
            $libA = Join-Path $tOut 'libdemo_easy_lib_static.a'
            Invoke-Easycl @('compile', $DemoProj, '--android-arm64', '-o', $so)
            Invoke-Easycl @('compile', $DemoProj, '--android-arm64', '--static-lib', '-o', $libA)
        }
    }
}

Write-Host ""
Write-Host "BUILD_OK: 产物已写入 $OutDir"
