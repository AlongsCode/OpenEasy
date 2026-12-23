#Requires -Version 5.1
param(
    [string] $Sdk = $(if ($env:ANDROID_HOME) { $env:ANDROID_HOME } elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } else { "$env:LOCALAPPDATA\Android\Sdk" }),
    [string] $Edk,
    [string] $HostSource,
    [string] $Lock,
    [string] $Cache = "$HOME\.openeasy\maven\repository"
)
$ErrorActionPreference = 'Stop'
$installed = Test-Path -LiteralPath "$PSScriptRoot\..\openeasy-edk.jar"
$apiRoot = if ($installed) { "$PSScriptRoot\.." } else { "$PSScriptRoot\..\..\edk\java" }
if (!$Lock) {
    $Lock = if ($installed) { "$apiRoot\qr-example\maven.lock.json" } else { "$PSScriptRoot\..\android_qr\maven.lock.json" }
}
& "$apiRoot\build-library.ps1" -Source $PSScriptRoot -Name android_media -Sdk $Sdk -Edk $Edk -HostSource $HostSource -Lock $Lock -Cache $Cache
