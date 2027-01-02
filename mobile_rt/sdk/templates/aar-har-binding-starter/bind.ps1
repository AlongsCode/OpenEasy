<#
.SYNOPSIS
    One-command wrapper around `openeasy-bindgen` for Android .aar and HarmonyOS .har thin bindings.
.DESCRIPTION
    Generates zero-reflection binding artifacts for OpenEasy Mobile Easy projects:
      - <name>.ebind.json         (machine-readable manifest checked by openeasy-mobilec)
      - <Name>ThinBinding.kt/.ets (zero-reflection Kotlin or strict ArkTS wrapper)
      - <name>.e.d.txt            (Chinese IDE declaration stub)
.EXAMPLE
    .\bind.ps1 -Mode aar -InputPath .\libs\my-sdk.aar -Package com.example.openeasy.bindings -Name my_sdk -OutDir .\bindings
.EXAMPLE
    .\bind.ps1 -Mode har -InputPath .\vendor\ohos-kit -Package "@vendor/ohos-kit" -Name ohos_kit -OutDir .\bindings
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)]
    [ValidateSet("aar", "har")]
    [string]$Mode,

    [Parameter(Mandatory = $true)]
    [string]$InputPath,

    [string]$Package = "",

    [string]$OutDir = "",

    [string]$Name = "",

    [string]$Filter = "",

    [int]$MaxClasses = 0,

    [string]$BindgenExe = ""
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $InputPath)) {
    throw "Input artifact or directory not found: $InputPath"
}

$ResolvedOutDir = if ([string]::IsNullOrWhiteSpace($OutDir)) {
    Join-Path $PSScriptRoot "bindings"
} else {
    $OutDir
}
New-Item -ItemType Directory -Force -Path $ResolvedOutDir | Out-Null

$EffectivePackage = $Package
if ($Mode -eq "aar" -and [string]::IsNullOrWhiteSpace($EffectivePackage)) {
    $EffectivePackage = "com.openeasy.mobile.bindings"
}

function Resolve-BindgenCommand {
    param([string]$ExplicitExe)

    if (-not [string]::IsNullOrWhiteSpace($ExplicitExe)) {
        if (-not (Test-Path -LiteralPath $ExplicitExe)) {
            throw "Specified -BindgenExe not found: $ExplicitExe"
        }
        return @{ File = $ExplicitExe; PrefixArgs = @() }
    }

    $onPath = Get-Command "openeasy-bindgen" -ErrorAction SilentlyContinue
    if ($null -ne $onPath) {
        return @{ File = $onPath.Source; PrefixArgs = @() }
    }

    # Walk upward from this template directory to find mobile_rt/bindgen in the OpenEasy repo.
    $cursor = $PSScriptRoot
    for ($depth = 0; $depth -lt 6; $depth++) {
        $candidateRoot = Join-Path $cursor "bindgen"
        $manifest = Join-Path $candidateRoot "Cargo.toml"
        if (Test-Path -LiteralPath $manifest) {
            $exeName = if ($env:OS -eq "Windows_NT") { "openeasy-bindgen.exe" } else { "openeasy-bindgen" }
            foreach ($profile in @("release", "debug")) {
                $binPath = Join-Path $candidateRoot "target\$profile\$exeName"
                if (Test-Path -LiteralPath $binPath) {
                    return @{ File = $binPath; PrefixArgs = @() }
                }
            }
            return @{
                File       = "cargo"
                PrefixArgs = @("run", "--quiet", "--manifest-path", $manifest, "--")
            }
        }
        $parent = Split-Path -Parent $cursor
        if ([string]::IsNullOrWhiteSpace($parent) -or $parent -eq $cursor) {
            break
        }
        $cursor = $parent
    }

    throw "Unable to locate 'openeasy-bindgen' on PATH or under mobile_rt/bindgen. Build it with 'cargo build --manifest-path mobile_rt/bindgen/Cargo.toml' or pass -BindgenExe."
}

$CmdInfo = Resolve-BindgenCommand -ExplicitExe $BindgenExe

$CliArgs = [System.Collections.Generic.List[string]]::new()
foreach ($p in $CmdInfo.PrefixArgs) {
    $CliArgs.Add($p)
}
$CliArgs.Add($Mode)
$CliArgs.Add($InputPath)
$CliArgs.Add("--out")
$CliArgs.Add($ResolvedOutDir)

if (-not [string]::IsNullOrWhiteSpace($EffectivePackage)) {
    $CliArgs.Add("--package")
    $CliArgs.Add($EffectivePackage)
}
if (-not [string]::IsNullOrWhiteSpace($Name)) {
    $CliArgs.Add("--name")
    $CliArgs.Add($Name)
}
if (-not [string]::IsNullOrWhiteSpace($Filter)) {
    $CliArgs.Add("--filter")
    $CliArgs.Add($Filter)
}
if ($MaxClasses -gt 0) {
    $CliArgs.Add("--max-classes")
    $CliArgs.Add($MaxClasses.ToString())
}

Write-Host "=== Running openeasy-bindgen ($Mode) ===" -ForegroundColor Cyan
Write-Host ("  Tool:   {0}" -f $CmdInfo.File) -ForegroundColor DarkGray
Write-Host ("  Input:  {0}" -f $InputPath) -ForegroundColor DarkGray
Write-Host ("  Output: {0}" -f $ResolvedOutDir) -ForegroundColor DarkGray

& $CmdInfo.File @CliArgs
if ($LASTEXITCODE -ne 0) {
    throw "openeasy-bindgen failed with exit code $LASTEXITCODE"
}

Write-Host ""
Write-Host "=== Generated binding files ===" -ForegroundColor Green
Get-ChildItem -LiteralPath $ResolvedOutDir -File | Sort-Object Name | ForEach-Object {
    Write-Host ("  {0} ({1:N0} bytes)" -f $_.FullName, $_.Length)
}
