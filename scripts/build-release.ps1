# Build from source into an empty directory, then run the release checks.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Destination,
    [string]$ZipPath,
    [string]$SetupPath,
    [string]$LlvmBin = "",
    [switch]$IncludeLinuxIde,
    [switch]$WithoutMigration
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$dest = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Destination)
if ((Test-Path -LiteralPath $dest) -and
    (!(Test-Path -LiteralPath $dest -PathType Container) -or
     (Get-ChildItem -LiteralPath $dest -Force | Select-Object -First 1))) {
    throw "Choose an empty release directory. Existing files would hide missing outputs: $dest"
}
& "$PSScriptRoot\sync-bin.ps1" -BinDir $dest -LlvmBin $LlvmBin -Clean -BuildIde -BuildEasycl -BuildRuntime -BuildThirdrt -BuildJavaEdk -BuildLinuxIde:$IncludeLinuxIde -WithoutLinuxIde:(!$IncludeLinuxIde) -WithoutMigration:$WithoutMigration -ValidateRelease
$options = @()
if ($WithoutMigration) { $options += '--without-migration' }
& python -X utf8 "$PSScriptRoot\test_matrix.py" --bin $dest --full --ide-test "$root\ide_algui\build-x64\easy_ide_core_test.exe" @options
if ($LASTEXITCODE) { throw "Release regression failed" }
& python -B -X utf8 "$PSScriptRoot/test_android_libraries.py" --bin $dest --link-only
if ($LASTEXITCODE) { throw "Android library verification failed" }
if ($SetupPath) {
    & "$PSScriptRoot\build-setup.ps1" -BinDir $dest -OutputPath $SetupPath -ZipPath $ZipPath -WithoutMigration:$WithoutMigration
    & python -B -X utf8 "$PSScriptRoot\test_setup.py" $SetupPath @options
    if ($LASTEXITCODE) { throw "Setup verification failed" }
} elseif ($ZipPath) {
    & python -X utf8 "$PSScriptRoot\verify_release.py" $dest --zip $ZipPath @options
    if ($LASTEXITCODE) { throw "ZIP creation failed" }
}
Write-Host "Release verified: $dest"
