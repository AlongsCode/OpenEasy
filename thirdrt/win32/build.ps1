param(
    [ValidateSet('i686-pc-windows-msvc', 'x86_64-pc-windows-msvc')]
    [string]$Target = 'i686-pc-windows-msvc',
    [string]$OutDir = '',
    [string]$TargetDir = '',
    [string]$RustRoot = ''
)

$ErrorActionPreference = 'Stop'
& "$PSScriptRoot\..\..\ert\build.ps1" -Win32Provider @PSBoundParameters
