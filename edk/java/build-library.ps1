#Requires -Version 5.1
param(
    [Parameter(Mandatory)][string] $Source,
    [Parameter(Mandatory)][ValidatePattern('^[a-zA-Z_][a-zA-Z_0-9]*$')][string] $Name,
    [string] $Sdk = $(if ($env:ANDROID_HOME) { $env:ANDROID_HOME } elseif ($env:ANDROID_SDK_ROOT) { $env:ANDROID_SDK_ROOT } else { "$env:LOCALAPPDATA\Android\Sdk" }),
    [int] $MinCompileSdk = 28,
    [string] $Edk,
    [string] $HostSource,
    [string] $Lock,
    [string] $Cache = "$HOME\.openeasy\maven\repository"
)
$ErrorActionPreference = 'Stop'
if ($PSVersionTable.PSVersion.Major -lt 6) { Add-Type -AssemblyName System.IO.Compression.FileSystem }
$Source = (Resolve-Path -LiteralPath $Source).Path
if (!$Edk) {
    $Edk = if (Test-Path -LiteralPath "$PSScriptRoot\openeasy-edk.jar") {
        "$PSScriptRoot\openeasy-edk.jar"
    } else { "$PSScriptRoot\out\openeasy-edk.jar" }
}
if (!$HostSource) { $HostSource = "$PSScriptRoot\bridge\EasyAndroid.java" }
$platform = Get-ChildItem -LiteralPath "$Sdk\platforms" -Directory |
    Where-Object { $_.Name -match '^android-(\d+)' -and [int]$Matches[1] -ge $MinCompileSdk -and (Test-Path -LiteralPath "$($_.FullName)\android.jar") } |
    Sort-Object { [int]($_.Name -replace '^android-(\d+).*', '$1') } -Descending | Select-Object -First 1
if (!$platform) { throw "Install Android SDK platform $MinCompileSdk or later." }
$javac = if ($env:JAVA_HOME) { "$env:JAVA_HOME/bin/javac" } else { 'javac' }
$jar = if ($env:JAVA_HOME) { "$env:JAVA_HOME/bin/jar" } else { 'jar' }
$out = New-Item -ItemType Directory -Force "$Source\out"
$work = New-Item -ItemType Directory -Path "$out\$([Guid]::NewGuid())"
try {
    $cp = @("$($platform.FullName)\android.jar", $Edk, "$work\host")
    # Compile the bridge for signatures only. The APK contains the host's copy.
    & $javac -proc:none -encoding UTF-8 --release 8 -cp $cp[0] -d "$work\host" $HostSource
    if ($LASTEXITCODE) { throw "Failed to compile the Java host API." }
    if ($Lock) {
        foreach ($item in (Get-Content -LiteralPath $Lock -Raw | ConvertFrom-Json).PSObject.Properties) {
            $group, $artifact, $version, $ext = $item.Name -split '[:@]'
            $path = "$Cache/$($group.Replace('.', '/'))/$artifact/$version/$artifact-$version.$ext"
            if (!(Test-Path -LiteralPath $path) -or (Get-FileHash -LiteralPath $path).Hash -ne $item.Value) {
                throw "Missing or changed locked artifact $path"
            }
            if ($ext -eq 'aar') {
                $archive = [System.IO.Compression.ZipFile]::OpenRead($path)
                try {
                    $path = "$work\$artifact.jar"
                    [System.IO.Compression.ZipFileExtensions]::ExtractToFile($archive.GetEntry('classes.jar'), $path)
                } finally { $archive.Dispose() }
            }
            $cp += $path
        }
    }
    $sources = (Get-ChildItem -LiteralPath "$Source\src" -Filter *.java -File -Recurse).FullName
    & $javac "-J-Duser.language=en" -proc:none -encoding UTF-8 --release 8 -cp ($cp -join [IO.Path]::PathSeparator) -d "$work\classes" @sources
    if ($LASTEXITCODE) { throw "Failed to compile $Name." }
    & $jar --create --file "$work\classes.jar" --no-manifest --date=2020-01-01T00:00:00Z -C "$work\classes" .
    if ($LASTEXITCODE) { throw "Failed to build classes.jar." }
    & $jar --create --file "$out\$Name.aar" --no-manifest --date=2020-01-01T00:00:00Z -C $work.FullName classes.jar -C $Source AndroidManifest.xml
    if ($LASTEXITCODE) { throw "Failed to build $Name.aar." }
} finally {
    if ($work.Parent.FullName -eq $out.FullName) { Remove-Item -LiteralPath $work.FullName -Recurse -Force }
}
