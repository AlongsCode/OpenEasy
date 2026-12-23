<#
.SYNOPSIS
    提取极简 2 文件 LLVM（clang.exe + lld.exe）到 tools\llvm\bin 并可选打包精简 ZIP。
.DESCRIPTION
    用于 Windows 动态编译（Win32/Win64，零 VS / 零 WinSDK）与 Linux x64 交叉编译。
    源目录若仅有 lld-link.exe（LLVM 多模式单文件拷贝）会自动复制为 lld.exe。
.EXAMPLE
    .\scripts\pack-slim-llvm.ps1 -OutDir .\out\slim-root
    .\scripts\pack-slim-llvm.ps1 -ZipPath .\dist\llvm-slim-win64.zip
#>
[CmdletBinding()]
param(
    [string]$LlvmBin = "",
    [string]$OutDir = "",
    [string]$ZipPath = ""
)

$ErrorActionPreference = 'Stop'

if ([string]::IsNullOrWhiteSpace($OutDir) -and [string]::IsNullOrWhiteSpace($ZipPath)) {
    throw "Specify at least one of -OutDir or -ZipPath."
}

$scriptDir = if ($PSScriptRoot) { $PSScriptRoot } else { Split-Path -Parent $MyInvocation.MyCommand.Path }
$repoRoot = Split-Path -Parent $scriptDir

function Test-LlvmBinDir([string]$Dir) {
    if ([string]::IsNullOrWhiteSpace($Dir) -or !(Test-Path -LiteralPath $Dir -PathType Container)) {
        return $false
    }
    $hasClang = Test-Path -LiteralPath (Join-Path $Dir 'clang.exe') -PathType Leaf
    $hasLld = (Test-Path -LiteralPath (Join-Path $Dir 'lld.exe') -PathType Leaf) -or
              (Test-Path -LiteralPath (Join-Path $Dir 'lld-link.exe') -PathType Leaf)
    return $hasClang -and $hasLld
}

function Find-LlvmBin {
    $candidates = New-Object System.Collections.Generic.List[string]
    if (![string]::IsNullOrWhiteSpace($env:EASYCORE_CLANG)) {
        if (Test-Path -LiteralPath $env:EASYCORE_CLANG -PathType Leaf) {
            $candidates.Add((Split-Path -Parent $env:EASYCORE_CLANG))
        } elseif (Test-Path -LiteralPath $env:EASYCORE_CLANG -PathType Container) {
            $candidates.Add($env:EASYCORE_CLANG)
        }
    }
    $candidates.Add((Join-Path $repoRoot 'bin\tools\llvm\bin'))
    $candidates.Add((Join-Path $repoRoot 'tools\llvm\bin'))
    $clangCmd = Get-Command clang.exe -ErrorAction SilentlyContinue
    if ($clangCmd -and $clangCmd.Source) {
        $candidates.Add((Split-Path -Parent $clangCmd.Source))
    }
    foreach ($pf in @($env:ProgramW6432, $env:ProgramFiles, ${env:ProgramFiles(x86)})) {
        if ([string]::IsNullOrWhiteSpace($pf)) { continue }
        $candidates.Add((Join-Path $pf 'LLVM\bin'))
    }
    foreach ($pf in @($env:ProgramW6432, $env:ProgramFiles, ${env:ProgramFiles(x86)})) {
        if ([string]::IsNullOrWhiteSpace($pf)) { continue }
        $vsRoot = Join-Path $pf 'Microsoft Visual Studio'
        if (Test-Path -LiteralPath $vsRoot -PathType Container) {
            foreach ($year in (Get-ChildItem -LiteralPath $vsRoot -Directory -ErrorAction SilentlyContinue)) {
                foreach ($ed in (Get-ChildItem -LiteralPath $year.FullName -Directory -ErrorAction SilentlyContinue)) {
                    foreach ($sub in 'VC\Tools\Llvm\x64\bin', 'VC\Tools\Llvm\bin') {
                        $candidates.Add((Join-Path $ed.FullName $sub))
                    }
                }
            }
        }
    }
    foreach ($cand in $candidates) {
        if (Test-LlvmBinDir $cand) {
            return (Resolve-Path -LiteralPath $cand).Path
        }
    }
    throw "未找到包含 clang.exe 与 lld.exe/lld-link.exe 的 LLVM bin 目录，请通过 -LlvmBin 或 EASYCORE_CLANG 指定。"
}

function Copy-FileIfDistinct([string]$Source, [string]$Destination) {
    $fullSrc = [IO.Path]::GetFullPath($Source)
    $fullDst = [IO.Path]::GetFullPath($Destination)
    if ($fullSrc -ine $fullDst) {
        [IO.File]::Copy($fullSrc, $fullDst, $true)
    }
}

if ([string]::IsNullOrWhiteSpace($LlvmBin)) {
    $LlvmBin = Find-LlvmBin
} else {
    $LlvmBin = (Resolve-Path -LiteralPath $LlvmBin).Path
    if (!(Test-LlvmBinDir $LlvmBin)) {
        throw "指定目录缺少 clang.exe 或 lld.exe/lld-link.exe: $LlvmBin"
    }
}

$srcClang = Join-Path $LlvmBin 'clang.exe'
$srcLld = Join-Path $LlvmBin 'lld.exe'
if (!(Test-Path -LiteralPath $srcLld -PathType Leaf)) {
    $srcLld = Join-Path $LlvmBin 'lld-link.exe'
}

$tempStage = $null
try {
    if ([string]::IsNullOrWhiteSpace($OutDir)) {
        $tempStage = Join-Path ([IO.Path]::GetTempPath()) ("easy-slim-llvm-" + [Guid]::NewGuid().ToString('N'))
        $destBin = Join-Path $tempStage 'tools\llvm\bin'
    } else {
        $resolvedOut = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutDir)
        if ($resolvedOut -match '(?i)(^|[\\/])tools[\\/]llvm[\\/]bin[\\/]?$') {
            $destBin = $resolvedOut.TrimEnd('\', '/')
        } else {
            $destBin = Join-Path $resolvedOut 'tools\llvm\bin'
        }
    }

    [void][IO.Directory]::CreateDirectory($destBin)
    $dstClang = Join-Path $destBin 'clang.exe'
    $dstLld = Join-Path $destBin 'lld.exe'
    Copy-FileIfDistinct $srcClang $dstClang
    Copy-FileIfDistinct $srcLld $dstLld

    $clangLen = (Get-Item -LiteralPath $dstClang).Length
    $lldLen = (Get-Item -LiteralPath $dstLld).Length
    $rawTotal = $clangLen + $lldLen
    Write-Host ("Source LLVM bin : {0}" -f $LlvmBin)
    Write-Host ("Output dir      : {0}" -f $destBin)
    Write-Host ("  clang.exe     : {0:N0} bytes" -f $clangLen)
    Write-Host ("  lld.exe       : {0:N0} bytes (from {1})" -f $lldLen, (Split-Path -Leaf $srcLld))
    Write-Host ("Raw total       : {0:N0} bytes ({1:N2} MiB)" -f $rawTotal, ($rawTotal / 1MB))

    if (![string]::IsNullOrWhiteSpace($ZipPath)) {
        Add-Type -AssemblyName System.IO.Compression
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $resolvedZip = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ZipPath)
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($resolvedZip))
        if (Test-Path -LiteralPath $resolvedZip) {
            Remove-Item -LiteralPath $resolvedZip -Force
        }
        $zip = [IO.Compression.ZipFile]::Open($resolvedZip, [IO.Compression.ZipArchiveMode]::Create)
        try {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $dstClang, 'tools/llvm/bin/clang.exe', [IO.Compression.CompressionLevel]::Optimal)
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $dstLld, 'tools/llvm/bin/lld.exe', [IO.Compression.CompressionLevel]::Optimal)
        } finally {
            $zip.Dispose()
        }
        $zipLen = (Get-Item -LiteralPath $resolvedZip).Length
        $sha256 = (Get-FileHash -LiteralPath $resolvedZip -Algorithm SHA256).Hash
        Write-Host ("ZIP path        : {0}" -f $resolvedZip)
        Write-Host ("Compressed size : {0:N0} bytes ({1:N2} MiB, {2:P1} of raw)" -f $zipLen, ($zipLen / 1MB), ($zipLen / $rawTotal))
        Write-Host ("ZIP SHA-256     : {0}" -f $sha256)
    }
} finally {
    if ($tempStage -and (Test-Path -LiteralPath $tempStage)) {
        Remove-Item -LiteralPath $tempStage -Recurse -Force -ErrorAction SilentlyContinue
    }
}
