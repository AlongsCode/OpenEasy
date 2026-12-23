# Package a validated release with the native Windows installer.
[CmdletBinding()]
param(
    [string]$BinDir = "$PSScriptRoot\..\bin",
    [string]$OutputPath = "$PSScriptRoot\..\dist\EasyMaxCoreSetup.exe",
    [string]$ZipPath,
    [switch]$WithoutMigration,
    [switch]$Slim,
    [string[]]$ExcludeLibs
)
$ErrorActionPreference = 'Stop'
$arguments = @('-B', '-X', 'utf8', "$PSScriptRoot\..\tools\setup\package.py",
    '--bin', $BinDir, '--output', $OutputPath)
if ($WithoutMigration) { $arguments += '--without-migration' }
if ($Slim) { $arguments += '--slim' }
foreach ($lib in $ExcludeLibs) {
    if ($lib) { $arguments += '--exclude-lib', $lib }
}
if ($ZipPath) { $arguments += '--zip', $ZipPath }
& python @arguments
if ($LASTEXITCODE) { throw 'EasyMaxCore setup build failed' }
