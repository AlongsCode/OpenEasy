<#
.SYNOPSIS
    把 EDK 源目录 edk/ 同步到本地 EDK 支持库工程生成器分发目录 dist/EDK支持库工程生成器/，
    并校验 C++ / Rust / 纯 Easy / Mobile MiniERT 四方 ABI 一致性。

.DESCRIPTION
    OpenEasy 中 ert/ 与 thirdrt/<库>/ 已直接引用 edk/（Cargo path 依赖指向
    edk/rust/crates/edk，C++ 库的 EDK_INCLUDE_DIR 指向 edk/include），不再保留 sdk/ 拷贝。

    唯一仍需拷贝的是本地生成器分发目录（dist/ 不入库），它需要随附一份 EDK 供生成的
    独立工程使用：
      dist/EDK支持库工程生成器/{x86,x64}/include 与 rust-sdk/{crates,tools}

    同步范围仅覆盖源码与工具文件（crates/{edk,edk-abi,edk-macros}、tools/ 与 include/edk*），不会删除 Cargo.lock 或 target/。
    每次运行都会调用 scripts/verify_edk_abi.py 交叉校验四方 ABI 定义（即使 dist/ 目录尚未生成也会执行）。

.PARAMETER CheckOnly
    仅做哈希比对与四方 ABI 一致性校验，不写入任何文件。存在漂移或 ABI 不一致时退出码为 1。
.EXAMPLE
    .\scripts\sync-edk.ps1 -CheckOnly
    .\scripts\sync-edk.ps1
#>
[CmdletBinding()]
param(
    [switch]$CheckOnly
)

$ErrorActionPreference = 'Stop'
$ScriptDir = if ($PSScriptRoot) { $PSScriptRoot } else { Split-Path -Parent $MyInvocation.MyCommand.Path }
$RepoRoot = (Resolve-Path (Join-Path $ScriptDir '..')).Path
$EdkRoot = Join-Path $RepoRoot 'edk'
$SrcInclude = Join-Path $EdkRoot 'include'
$SrcRustCrates = Join-Path $EdkRoot 'rust\crates'
$SrcRustTools = Join-Path $EdkRoot 'rust\tools'
$SrcRustWorkspace = Join-Path $EdkRoot 'tools\fne-scaffold\rust-sdk-workspace.toml'

if (-not (Test-Path $SrcInclude)) { throw "缺少主 EDK 头文件目录: $SrcInclude" }
if (-not (Test-Path $SrcRustCrates)) { throw "缺少主 EDK Rust crates 目录: $SrcRustCrates" }
if (-not (Test-Path $SrcRustTools)) { throw "缺少主 EDK Rust tools 目录: $SrcRustTools" }

$script:TotalDrifts = 0
$script:TotalUpdated = 0

function Sync-FileExact {
    param(
        [string]$Label,
        [string]$SrcFile,
        [string]$DstFile
    )
    if (-not (Test-Path $SrcFile)) { return }
    $srcHash = (Get-FileHash -Algorithm SHA256 -Path $SrcFile).Hash
    $needUpdate = $true
    if (Test-Path $DstFile) {
        $dstHash = (Get-FileHash -Algorithm SHA256 -Path $DstFile).Hash
        if ($srcHash -eq $dstHash) { $needUpdate = $false }
    }
    if ($needUpdate) {
        $script:TotalDrifts++
        if ($CheckOnly) {
            Write-Host ("  [DRIFT] {0} -> {1}" -f $Label, $DstFile)
        } else {
            $parent = Split-Path -Parent $DstFile
            if (-not (Test-Path $parent)) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
            Copy-Item -Force -Path $SrcFile -Destination $DstFile
            $script:TotalUpdated++
        }
    }
}

function Sync-TreeExact {
    param(
        [string]$Label,
        [string]$SrcDir,
        [string]$DstDir
    )
    $srcFiles = Get-ChildItem -Path $SrcDir -Recurse -File | Where-Object {
        $_.FullName -notmatch '\\(target|__pycache__)\\' -and $_.Extension -ne '.pyc'
    }
    $srcRelSet = @{}
    $driftsBefore = $script:TotalDrifts
    $updatedBefore = $script:TotalUpdated

    foreach ($sf in $srcFiles) {
        $rel = $sf.FullName.Substring($SrcDir.Length).TrimStart('\', '/')
        $srcRelSet[$rel.ToLowerInvariant()] = $true
        $dstPath = Join-Path $DstDir $rel
        Sync-FileExact -Label "$Label ($rel)" -SrcFile $sf.FullName -DstFile $dstPath
    }

    if (Test-Path $DstDir) {
        $dstFiles = Get-ChildItem -Path $DstDir -Recurse -File | Where-Object {
            $_.FullName -notmatch '\\(target|__pycache__)\\' -and $_.Extension -ne '.pyc'
        }
        foreach ($df in $dstFiles) {
            $rel = $df.FullName.Substring($DstDir.Length).TrimStart('\', '/')
            if (-not $srcRelSet.ContainsKey($rel.ToLowerInvariant())) {
                $script:TotalDrifts++
                if ($CheckOnly) {
                    Write-Host ("  [EXTRA] {0} ({1})" -f $Label, $rel)
                } else {
                    Remove-Item -Force -Path $df.FullName
                    $script:TotalUpdated++
                }
            }
        }
    }

    $diffCount = $script:TotalDrifts - $driftsBefore
    $updCount = $script:TotalUpdated - $updatedBefore
    if ($diffCount -eq 0) {
        Write-Host ("[OK]     {0}" -f $Label)
    } elseif ($CheckOnly) {
        Write-Host ("[DRIFT]  {0} ({1} 处差异)" -f $Label, $diffCount)
    } else {
        Write-Host ("[SYNCED] {0} (更新 {1} 项)" -f $Label, $updCount)
    }
}

Write-Host "=== EDK 源目录: $EdkRoot ==="
if ($CheckOnly) { Write-Host "模式: 仅检测 (-CheckOnly)" } else { Write-Host "模式: 同步写入" }

# dist/EDK支持库工程生成器/{x86,x64}
$distGen = Join-Path $RepoRoot 'dist\EDK支持库工程生成器'
foreach ($arch in @('x86', 'x64')) {
    $archDir = Join-Path $distGen $arch
    if (Test-Path $archDir) {
        Sync-TreeExact -Label "dist/fne-scaffold/$arch/include" -SrcDir $SrcInclude -DstDir (Join-Path $archDir 'include')
        Sync-TreeExact -Label "dist/fne-scaffold/$arch/rust-sdk/crates" -SrcDir $SrcRustCrates -DstDir (Join-Path $archDir 'rust-sdk\crates')
        Sync-TreeExact -Label "dist/fne-scaffold/$arch/rust-sdk/tools" -SrcDir $SrcRustTools -DstDir (Join-Path $archDir 'rust-sdk\tools')
        Sync-FileExact -Label "dist/fne-scaffold/$arch/rust-sdk/Cargo.toml" -SrcFile $SrcRustWorkspace -DstFile (Join-Path $archDir 'rust-sdk\Cargo.toml')
    }
}

# 4-way ABI consistency verification (C++ / Rust / pure Easy / MiniERT)
$AbiVerifyScript = Join-Path $ScriptDir 'verify_edk_abi.py'
if (-not (Test-Path $AbiVerifyScript)) {
    throw "缺少 4 方 ABI 校验脚本: $AbiVerifyScript"
}
$script:AbiExitCode = 0
$pythonCmd = Get-Command python -ErrorAction SilentlyContinue
$pyLauncher = if (-not $pythonCmd) { Get-Command py -ErrorAction SilentlyContinue } else { $null }
if (-not $pythonCmd -and -not $pyLauncher) {
    throw "未找到 Python 解释器（python 或 py），无法执行 $AbiVerifyScript"
}

$prevErrPref = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    if ($pythonCmd) {
        & $pythonCmd.Source -X utf8 $AbiVerifyScript --repo-root $RepoRoot
    } else {
        & $pyLauncher.Source -3 -X utf8 $AbiVerifyScript --repo-root $RepoRoot
    }
    $script:AbiExitCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $prevErrPref
}

Write-Host ""
if ($CheckOnly) {
    if ($script:TotalDrifts -eq 0 -and $script:AbiExitCode -eq 0) {
        Write-Host "CHECK_RESULT=CLEAN (0 处漂移，4 方 ABI 一致性通过)"
        exit 0
    } elseif ($script:TotalDrifts -gt 0 -and $script:AbiExitCode -ne 0) {
        Write-Host "CHECK_RESULT=DRIFT_AND_ABI_MISMATCH (共 $($script:TotalDrifts) 处同步差异，且 4 方 ABI 校验失败)"
        exit 1
    } elseif ($script:AbiExitCode -ne 0) {
        Write-Host "CHECK_RESULT=ABI_MISMATCH (4 方 ABI 校验失败，请修复上述不一致项)"
        exit 1
    } else {
        Write-Host "CHECK_RESULT=DRIFT (共 $($script:TotalDrifts) 处差异，可运行 .\scripts\sync-edk.ps1 自动对齐)"
        exit 1
    }
} else {
    if ($script:AbiExitCode -ne 0) {
        Write-Host "SYNC_FAILED (已同步 $($script:TotalUpdated) 项，但 4 方 ABI 校验失败)"
        exit 1
    }
    Write-Host "SYNC_DONE (共同步 $($script:TotalUpdated) 项，4 方 ABI 一致性通过)"
    exit 0
}