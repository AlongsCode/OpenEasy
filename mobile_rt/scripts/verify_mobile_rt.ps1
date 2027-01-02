<#
.SYNOPSIS
    End-to-end verification pipeline for OpenEasy Mobile Native Runtime (Phase 4).
.DESCRIPTION
    Idempotently verifies all 5 layers of the OpenEasy Mobile Native Runtime:
      1. Rust unit tests (cargo test) with strict RUSTFLAGS="-D warnings" across
         miniert, compiler, bindgen, and edk_bridge.
      2. Spec JSON validation (mobile_core.json, mobile_stdlib.json, ebind_schema.json,
         project_templates.json) plus openeasy-mobilec inspect/check/compile on ALL 5
         mobile examples:
           - examples/<checkin>/main.e.txt (single-file shorthand)
           - examples/<posturelab>/<posturelab>.eproj (canonical easy *.win.ez + *.ui.ez)
           - examples/<binddemo>/<binddemo>.eproj (external AAR/HAR zero-reflection direct call)
           - examples/<foundation>/<foundation>.eproj (mobile runtime integration suite)
           - examples/<starter>/<starter>.eproj (frosted glass starter demo)
      3. openeasy-bindgen verification on mobile_rt/harmony (HAR) and a real cached
         Android .aar from the local Gradle cache (unless -SkipBindgenAar).
      4. Node.js HarmonyOS verification (verify_core.mjs + verify_generated_ets.mjs across
         ALL 5 compiler-emitted GeneratedMobileApp.ets pages, including foundation & starter).
      5. Android Gradle unit tests & Debug APK builds (:core, :stdlib, :generated-app,
         :posturelab-easy, :demo-app) unless -SkipAndroidBuild.

    Prints a per-stage timing summary table and exits with a strict non-zero code on any failure.
.PARAMETER SkipAndroidBuild
    Skip Stage 5 (Android Gradle unit tests and APK assembly).
.PARAMETER SkipBindgenAar
    Skip the cached Android .aar extraction sub-check inside Stage 3.
.EXAMPLE
    .\mobile_rt\scripts\verify_mobile_rt.ps1
.EXAMPLE
    .\mobile_rt\scripts\verify_mobile_rt.ps1 -SkipAndroidBuild
#>
[CmdletBinding()]
param(
    [switch]$SkipAndroidBuild,
    [switch]$SkipBindgenAar
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
if (Get-Variable -Name PSNativeCommandUseErrorActionPreference -ErrorAction SilentlyContinue) {
    $PSNativeCommandUseErrorActionPreference = $false
}

try {
    [Console]::OutputEncoding = [System.Text.UTF8Encoding]::new($false)
    $OutputEncoding = [System.Text.UTF8Encoding]::new($false)
} catch {
    # Ignore when stdout has no interactive console handle.
}

$MobileRtRoot = Split-Path -Parent $PSScriptRoot
$RepoRoot     = Split-Path -Parent $MobileRtRoot

# Construct non-ASCII example paths via Unicode code points so the script parses
# identically under Windows PowerShell 5.1 (CP936/ANSI default) and PowerShell 7+.
$CheckinDirName       = -join [char[]]@(0x4F53, 0x6001, 0x6253, 0x5361, 0x52A9, 0x624B)
$CheckinFileName      = $CheckinDirName + ".eproj"
$PostureLabName       = -join [char[]]@(0x6613, 0x955C, 0x4F53, 0x6001, 0x5B9E, 0x9A8C, 0x5BA4)
$BindDemoName         = -join [char[]]@(0x5916, 0x90E8, 0x5E93, 0x76F4, 0x8C03, 0x6F14, 0x793A)
$FoundationNameNew    = -join [char[]]@(0x79FB, 0x52A8, 0x8FD0, 0x884C, 0x65F6, 0x7EFC, 0x5408, 0x6D4B, 0x8BD5)
$FoundationNameLegacy = -join [char[]]@(0x5E95, 0x5EA7, 0x80FD, 0x529B, 0x7EFC, 0x5408, 0x6D4B, 0x8BD5)
$StarterNameNew       = -join [char[]]@(0x6BDB, 0x73BB, 0x7483, 0x8D77, 0x6B65, 0x6F14, 0x793A)
$StarterNameLegacy    = -join [char[]]@(0x6DB2, 0x6001, 0x73BB, 0x7483, 0x8D77, 0x6B65, 0x6F14, 0x793A)

$ExamplesRoot      = Join-Path $MobileRtRoot "examples"

function Resolve-ExampleProject {
    param(
        [Parameter(Mandatory = $true)][string]$PrimaryName,
        [Parameter(Mandatory = $true)][string]$LegacyName
    )
    foreach ($candidateName in @($PrimaryName, $LegacyName)) {
        $candDir = Join-Path $ExamplesRoot $candidateName
        if (Test-Path -LiteralPath $candDir) {
            $exactProj = Join-Path $candDir ($candidateName + ".eproj")
            if (Test-Path -LiteralPath $exactProj) {
                return @{ Name = $candidateName; Dir = $candDir; Project = $exactProj }
            }
            $anyProj = Get-ChildItem -LiteralPath $candDir -Filter "*.eproj" -File -ErrorAction SilentlyContinue |
                Select-Object -First 1
            if ($null -ne $anyProj) {
                return @{ Name = $candidateName; Dir = $candDir; Project = $anyProj.FullName }
            }
        }
    }
    $fallbackDir = Join-Path $ExamplesRoot $PrimaryName
    return @{ Name = $PrimaryName; Dir = $fallbackDir; Project = (Join-Path $fallbackDir ($PrimaryName + ".eproj")) }
}

$CheckinDir        = Join-Path $ExamplesRoot $CheckinDirName
$CheckinSource     = Join-Path $CheckinDir $CheckinFileName
$PostureLabDir     = Join-Path $ExamplesRoot $PostureLabName
$PostureLabProject = Join-Path $PostureLabDir ($PostureLabName + ".eproj")
$BindDemoDir       = Join-Path $ExamplesRoot $BindDemoName
$BindDemoProject   = Join-Path $BindDemoDir ($BindDemoName + ".eproj")
$FoundationResolved = Resolve-ExampleProject -PrimaryName $FoundationNameNew -LegacyName $FoundationNameLegacy
$FoundationDir      = $FoundationResolved.Dir
$FoundationProject  = $FoundationResolved.Project
$StarterResolved    = Resolve-ExampleProject -PrimaryName $StarterNameNew -LegacyName $StarterNameLegacy
$StarterDir         = $StarterResolved.Dir
$StarterProject     = $StarterResolved.Project

$CoreSpecPath      = Join-Path $MobileRtRoot "spec\mobile_core.json"
$StdlibSpecPath    = Join-Path $MobileRtRoot "spec\mobile_stdlib.json"
$EbindSchemaPath   = Join-Path $MobileRtRoot "spec\ebind_schema.json"
$TemplatesSpecPath = Join-Path $MobileRtRoot "spec\project_templates.json"

$CheckinAndroidOut    = Join-Path $MobileRtRoot "android\generated-app\src\main\java\com\openeasy\mobile\generated"
$CheckinHarmonyOut    = Join-Path $CheckinDir "out_harmony"
$PostureLabAndroidOut = Join-Path $MobileRtRoot "android\posturelab-easy\src\main\java\com\openeasy\mobile\posturelab"
$PostureLabHarmonyOut = Join-Path $PostureLabDir "out_harmony"
$BindDemoOutRoot      = Join-Path $MobileRtRoot "target\verify_binddemo"
$BindDemoAndroidOut   = Join-Path $BindDemoOutRoot "android"
$BindDemoHarmonyOut   = Join-Path $BindDemoOutRoot "harmony"
$FoundationOutRoot    = Join-Path $MobileRtRoot "target\verify_foundation"
$FoundationAndroidOut = Join-Path $FoundationOutRoot "android"
$FoundationHarmonyOut = Join-Path $FoundationOutRoot "harmony"
$StarterOutRoot       = Join-Path $MobileRtRoot "target\verify_starter"
$StarterAndroidOut    = Join-Path $StarterOutRoot "android"
$StarterHarmonyOut    = Join-Path $StarterOutRoot "harmony"

$BindgenOutRoot = Join-Path $MobileRtRoot "target\verify_bindgen"
$HarmonyRoot    = Join-Path $MobileRtRoot "harmony"
$AndroidRoot    = Join-Path $MobileRtRoot "android"

$StageResults = [System.Collections.Generic.List[pscustomobject]]::new()
$TotalTimer   = [System.Diagnostics.Stopwatch]::StartNew()
$PipelineFailed = $false

function Format-Duration {
    param([double]$Seconds)
    if ($Seconds -lt 60.0) {
        return ("{0:N2}s" -f $Seconds)
    }
    $mins = [math]::Floor($Seconds / 60.0)
    $rem  = $Seconds - ($mins * 60.0)
    return ("{0}m {1:N1}s" -f $mins, $rem)
}

function Invoke-Checked {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [string]$WorkingDirectory = $RepoRoot,
        [string]$Label = ""
    )

    $displayLabel = if ($Label) { $Label } else { "$FilePath $($Arguments -join ' ')" }
    Write-Host "  -> $displayLabel" -ForegroundColor DarkCyan

    Push-Location $WorkingDirectory
    try {
        $global:LASTEXITCODE = 0
        & $FilePath @Arguments
        $code = $LASTEXITCODE
        if ($code -ne 0) {
            throw "Command failed with exit code ${code}: $displayLabel"
        }
    } finally {
        Pop-Location
    }
}

function Invoke-WithDenyWarningsRustFlags {
    param([Parameter(Mandatory = $true)][scriptblock]$Body)

    $hadRustFlags  = Test-Path Env:\RUSTFLAGS
    $prevRustFlags = if ($hadRustFlags) { $env:RUSTFLAGS } else { $null }
    try {
        if ([string]::IsNullOrWhiteSpace($prevRustFlags)) {
            $env:RUSTFLAGS = "-D warnings"
        } elseif ($prevRustFlags -match '(^|\s)-D\s+warnings(\s|$)') {
            $env:RUSTFLAGS = $prevRustFlags
        } else {
            $env:RUSTFLAGS = "$prevRustFlags -D warnings"
        }
        & $Body
    } finally {
        if ($hadRustFlags) {
            $env:RUSTFLAGS = $prevRustFlags
        } else {
            Remove-Item Env:\RUSTFLAGS -ErrorAction SilentlyContinue
        }
    }
}

function Format-WindowsArgument {
    param([AllowEmptyString()][string]$Value)
    if ($null -eq $Value -or $Value.Length -eq 0) {
        return '""'
    }
    if ($Value -notmatch '[\s"]') {
        return $Value
    }
    $escaped = $Value -replace '(\\*)"', '$1$1\"'
    $escaped = $escaped -replace '(\\+)$', '$1$1'
    return '"' + $escaped + '"'
}

function Invoke-CheckedUtf8Output {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [string]$WorkingDirectory = $RepoRoot,
        [string]$Label = ""
    )

    $displayLabel = if ($Label) { $Label } else { "$FilePath $($Arguments -join ' ')" }
    Write-Host "  -> $displayLabel" -ForegroundColor DarkCyan

    $psi = [System.Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $FilePath
    $psi.Arguments = (($Arguments | ForEach-Object { Format-WindowsArgument $_ }) -join " ")
    $psi.WorkingDirectory = $WorkingDirectory
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [System.Text.UTF8Encoding]::new($false)
    $psi.StandardErrorEncoding = [System.Text.UTF8Encoding]::new($false)

    $proc = [System.Diagnostics.Process]::new()
    $proc.StartInfo = $psi
    try {
        if (-not $proc.Start()) {
            throw "Failed to launch process: $displayLabel"
        }
        $stdoutTask = $proc.StandardOutput.ReadToEndAsync()
        $stderrTask = $proc.StandardError.ReadToEndAsync()
        $proc.WaitForExit()
        $stdout = $stdoutTask.GetAwaiter().GetResult()
        $stderr = $stderrTask.GetAwaiter().GetResult()
        if ($proc.ExitCode -ne 0) {
            if (-not [string]::IsNullOrWhiteSpace($stderr)) {
                Write-Host $stderr -ForegroundColor Red
            }
            throw "Command failed with exit code $($proc.ExitCode): $displayLabel"
        }
        return $stdout
    } finally {
        $proc.Dispose()
    }
}

function Resolve-CargoBinary {
    param(
        [Parameter(Mandatory = $true)][string]$CrateDir,
        [Parameter(Mandatory = $true)][string]$BinaryName
    )

    $exeName = if ($env:OS -eq "Windows_NT") { "$BinaryName.exe" } else { $BinaryName }
    $debugBin = Join-Path $CrateDir "target\debug\$exeName"
    if (Test-Path $debugBin) {
        return $debugBin
    }
    $releaseBin = Join-Path $CrateDir "target\release\$exeName"
    if (Test-Path $releaseBin) {
        return $releaseBin
    }
    throw "Expected compiled binary '$exeName' not found under $(Join-Path $CrateDir 'target')"
}

function Assert-JsonFileValid {
    param([Parameter(Mandatory = $true)][string]$Path)

    if (-not (Test-Path $Path)) {
        throw "Expected JSON file not found: $Path"
    }
    $raw = Get-Content -LiteralPath $Path -Raw -Encoding UTF8
    if ([string]::IsNullOrWhiteSpace($raw)) {
        throw "JSON file is empty: $Path"
    }
    return ($raw | ConvertFrom-Json)
}

function Find-CachedAndroidAar {
    $gradleHome = if ($env:GRADLE_USER_HOME) {
        $env:GRADLE_USER_HOME
    } else {
        Join-Path $env:USERPROFILE ".gradle"
    }
    $filesRoot = Join-Path $gradleHome "caches\modules-2\files-2.1"
    if (-not (Test-Path $filesRoot)) {
        return $null
    }

    # Prefer well-known compact AndroidX artifacts with deterministic classes.jar layouts.
    $preferredGroups = @(
        "androidx.activity\activity",
        "androidx.core\core-ktx",
        "androidx.annotation\annotation-experimental",
        "androidx.lifecycle\lifecycle-runtime"
    )
    foreach ($rel in $preferredGroups) {
        $groupDir = Join-Path $filesRoot $rel
        if (Test-Path $groupDir) {
            $hit = Get-ChildItem -Path $groupDir -Recurse -File -Filter "*.aar" -ErrorAction SilentlyContinue |
                Sort-Object FullName |
                Select-Object -First 1
            if ($null -ne $hit) {
                return $hit.FullName
            }
        }
    }

    $fallback = Get-ChildItem -Path $filesRoot -Recurse -File -Filter "*.aar" -ErrorAction SilentlyContinue |
        Select-Object -First 1
    if ($null -ne $fallback) {
        return $fallback.FullName
    }
    return $null
}

function Invoke-Stage {
    param(
        [Parameter(Mandatory = $true)][int]$Index,
        [Parameter(Mandatory = $true)][string]$Name,
        [Parameter(Mandatory = $true)][scriptblock]$Body,
        [switch]$Skipped,
        [string]$SkipReason = ""
    )

    $tag = "Stage $Index"
    if ($Skipped) {
        Write-Host ""
        Write-Host "=== [$tag] $Name (SKIPPED: $SkipReason) ===" -ForegroundColor Yellow
        $StageResults.Add([pscustomobject]@{
            Stage    = "$tag - $Name"
            Status   = "SKIP"
            Duration = "0.00s"
            Detail   = $SkipReason
        })
        return
    }

    Write-Host ""
    Write-Host "=== [$tag] $Name ===" -ForegroundColor Cyan
    $sw = [System.Diagnostics.Stopwatch]::StartNew()
    try {
        $detail = & $Body
        $sw.Stop()
        $detailStr = if ($detail -is [string] -and -not [string]::IsNullOrWhiteSpace($detail)) {
            $detail
        } else {
            "OK"
        }
        Write-Host ("[PASS] {0}: {1} ({2})" -f $tag, $Name, (Format-Duration $sw.Elapsed.TotalSeconds)) -ForegroundColor Green
        $StageResults.Add([pscustomobject]@{
            Stage    = "$tag - $Name"
            Status   = "PASS"
            Duration = (Format-Duration $sw.Elapsed.TotalSeconds)
            Detail   = $detailStr
        })
    } catch {
        $sw.Stop()
        $errMsg = $_.Exception.Message
        Write-Host ("[FAIL] {0}: {1} ({2})" -f $tag, $Name, (Format-Duration $sw.Elapsed.TotalSeconds)) -ForegroundColor Red
        Write-Host "       $errMsg" -ForegroundColor Red
        $StageResults.Add([pscustomobject]@{
            Stage    = "$tag - $Name"
            Status   = "FAIL"
            Duration = (Format-Duration $sw.Elapsed.TotalSeconds)
            Detail   = $errMsg
        })
        throw
    }
}

Write-Host "========================================================================" -ForegroundColor White
Write-Host "  OpenEasy Mobile Native Runtime - End-to-End Verification Pipeline"     -ForegroundColor White
Write-Host "  Root: $MobileRtRoot"                                                    -ForegroundColor DarkGray
Write-Host "========================================================================" -ForegroundColor White

$EmittedHarmonyPages = [System.Collections.Generic.List[pscustomobject]]::new()

try {
    # -------------------------------------------------------------------------
    # Stage 1: Rust unit tests with RUSTFLAGS="-D warnings" across all 4 crates
    # -------------------------------------------------------------------------
    Invoke-Stage -Index 1 -Name "Rust Unit Tests (cargo test, -D warnings)" -Body {
        $crates = @(
            @{ Name = "miniert";    Dir = (Join-Path $MobileRtRoot "miniert") },
            @{ Name = "compiler";   Dir = (Join-Path $MobileRtRoot "compiler") },
            @{ Name = "bindgen";    Dir = (Join-Path $MobileRtRoot "bindgen") },
            @{ Name = "edk_bridge"; Dir = (Join-Path $MobileRtRoot "edk_bridge") }
        )

        Invoke-WithDenyWarningsRustFlags {
            foreach ($crate in $crates) {
                $manifest = Join-Path $crate.Dir "Cargo.toml"
                if (-not (Test-Path $manifest)) {
                    throw "Cargo.toml not found for crate '$($crate.Name)': $manifest"
                }
                Invoke-Checked -FilePath "cargo" -Arguments @("test", "--manifest-path", $manifest) `
                    -WorkingDirectory $crate.Dir -Label "cargo test ($($crate.Name)) [RUSTFLAGS=-D warnings]"
            }
        }

        return "4/4 crates passed with -D warnings (miniert, compiler, bindgen, edk_bridge)"
    }

    # -------------------------------------------------------------------------
    # Stage 2: Spec audit + openeasy-mobilec inspect, check & dual-target compile
    # -------------------------------------------------------------------------
    Invoke-Stage -Index 2 -Name "openeasy-mobilec Check & Dual-Target Compile" -Body {
        $null = Assert-JsonFileValid -Path $CoreSpecPath
        $null = Assert-JsonFileValid -Path $StdlibSpecPath
        $null = Assert-JsonFileValid -Path $EbindSchemaPath
        $templatesSpec = Assert-JsonFileValid -Path $TemplatesSpecPath
        $templateIds = @($templatesSpec.templates | ForEach-Object { $_.id })
        foreach ($requiredId in @("AndroidApp", "HarmonyApp", "MobileApp")) {
            if ($templateIds -notcontains $requiredId) {
                throw "project_templates.json missing required template id '$requiredId'"
            }
        }

        $compilerDir = Join-Path $MobileRtRoot "compiler"
        $compilerManifest = Join-Path $compilerDir "Cargo.toml"
        Invoke-WithDenyWarningsRustFlags {
            Invoke-Checked -FilePath "cargo" -Arguments @("build", "--manifest-path", $compilerManifest) `
                -WorkingDirectory $compilerDir -Label "cargo build (openeasy-mobilec) [RUSTFLAGS=-D warnings]"
        }

        $mobilec = Resolve-CargoBinary -CrateDir $compilerDir -BinaryName "openeasy-mobilec"

        if (Test-Path $BindDemoOutRoot) {
            Remove-Item -Recurse -Force $BindDemoOutRoot
        }
        if (Test-Path $FoundationOutRoot) {
            Remove-Item -Recurse -Force $FoundationOutRoot
        }
        if (Test-Path $StarterOutRoot) {
            Remove-Item -Recurse -Force $StarterOutRoot
        }

        $compileTargets = @(
            @{
                Id         = "checkin"
                Input      = $CheckinSource
                AndroidOut = $CheckinAndroidOut
                HarmonyOut = $CheckinHarmonyOut
                RunInspect = $false
            },
            @{
                Id         = "posturelab"
                Input      = $PostureLabProject
                AndroidOut = $PostureLabAndroidOut
                HarmonyOut = $PostureLabHarmonyOut
                RunInspect = $false
            },
            @{
                Id         = "binddemo"
                Input      = $BindDemoProject
                AndroidOut = $BindDemoAndroidOut
                HarmonyOut = $BindDemoHarmonyOut
                RunInspect = $false
            },
            @{
                Id         = "foundation"
                Input      = $FoundationProject
                AndroidOut = $FoundationAndroidOut
                HarmonyOut = $FoundationHarmonyOut
                RunInspect = $true
            },
            @{
                Id         = "starter"
                Input      = $StarterProject
                AndroidOut = $StarterAndroidOut
                HarmonyOut = $StarterHarmonyOut
                RunInspect = $true
            }
        )

        $script:EmittedHarmonyPages.Clear()
        $emittedSummaries = [System.Collections.Generic.List[string]]::new()

        foreach ($target in $compileTargets) {
            if (-not (Test-Path $target.Input)) {
                throw "Mobile example input not found ($($target.Id)): $($target.Input)"
            }

            # 2a. Optional Easy project metadata inspection
            if ($target.RunInspect) {
                $inspectJson = Invoke-CheckedUtf8Output -FilePath $mobilec `
                    -Arguments @("inspect", $target.Input) `
                    -WorkingDirectory $RepoRoot -Label "openeasy-mobilec inspect ($($target.Id))"
                if ([string]::IsNullOrWhiteSpace($inspectJson)) {
                    throw "openeasy-mobilec inspect returned empty output ($($target.Id))"
                }
                $inspectObj = $inspectJson | ConvertFrom-Json
                if ([string]::IsNullOrWhiteSpace($inspectObj.name)) {
                    throw "openeasy-mobilec inspect JSON missing 'name' field ($($target.Id))"
                }
            }

            # 2b. Static & cross-platform spec check (Android + HarmonyOS)
            Invoke-Checked -FilePath $mobilec `
                -Arguments @("check", $target.Input, "--spec", $CoreSpecPath, "--target", "both") `
                -WorkingDirectory $RepoRoot -Label "openeasy-mobilec check ($($target.Id)) --target both"

            # 2c. Ensure output directories exist
            New-Item -ItemType Directory -Force -Path $target.AndroidOut | Out-Null
            New-Item -ItemType Directory -Force -Path $target.HarmonyOut | Out-Null

            # 2d. Emit Android Kotlin/Compose + HarmonyOS ArkUI in a single dual-target compile pass
            Invoke-Checked -FilePath $mobilec `
                -Arguments @(
                    "compile", $target.Input,
                    "--spec", $CoreSpecPath,
                    "--target", "both",
                    "--out-android", $target.AndroidOut,
                    "--out-harmony", $target.HarmonyOut
                ) `
                -WorkingDirectory $RepoRoot -Label "openeasy-mobilec compile ($($target.Id)) --target both"

            $androidTargetFile = Join-Path $target.AndroidOut "GeneratedMobileApp.kt"
            $harmonyTargetFile = Join-Path $target.HarmonyOut "GeneratedMobileApp.ets"

            if (-not (Test-Path $androidTargetFile)) {
                throw "Android emitted Kotlin file not found ($($target.Id)): $androidTargetFile"
            }
            if (-not (Test-Path $harmonyTargetFile)) {
                throw "HarmonyOS emitted ArkTS file not found ($($target.Id)): $harmonyTargetFile"
            }

            $ktSize  = (Get-Item $androidTargetFile).Length
            $etsSize = (Get-Item $harmonyTargetFile).Length
            if ($ktSize -le 0 -or $etsSize -le 0) {
                throw "Emitted files must be non-empty ($($target.Id): kt=$ktSize B, ets=$etsSize B)"
            }

            $script:EmittedHarmonyPages.Add([pscustomobject]@{
                Id   = $target.Id
                Path = $harmonyTargetFile
            })
            $emittedSummaries.Add(("{0}({1:N0}/{2:N0}B)" -f $target.Id, $ktSize, $etsSize))
        }

        return ("4/4 specs + 5/5 examples compiled: " + ($emittedSummaries -join ", "))
    }

    # -------------------------------------------------------------------------
    # Stage 3: openeasy-bindgen HAR + cached Android AAR verification
    # -------------------------------------------------------------------------
    Invoke-Stage -Index 3 -Name "openeasy-bindgen HAR & AAR Verification" -Body {
        $bindgenDir = Join-Path $MobileRtRoot "bindgen"
        $bindgenManifest = Join-Path $bindgenDir "Cargo.toml"
        Invoke-WithDenyWarningsRustFlags {
            Invoke-Checked -FilePath "cargo" -Arguments @("build", "--manifest-path", $bindgenManifest) `
                -WorkingDirectory $bindgenDir -Label "cargo build (openeasy-bindgen) [RUSTFLAGS=-D warnings]"
        }

        $bindgenExe = Resolve-CargoBinary -CrateDir $bindgenDir -BinaryName "openeasy-bindgen"

        if (Test-Path $BindgenOutRoot) {
            Remove-Item -Recurse -Force $BindgenOutRoot
        }
        $harOutDir = Join-Path $BindgenOutRoot "har"
        $aarOutDir = Join-Path $BindgenOutRoot "aar"
        New-Item -ItemType Directory -Force -Path $harOutDir | Out-Null

        # 3a. HarmonyOS HAR binding against mobile_rt/harmony
        Invoke-Checked -FilePath $bindgenExe -Arguments @("har", $HarmonyRoot, "--out", $harOutDir) `
            -WorkingDirectory $RepoRoot -Label "openeasy-bindgen har mobile_rt/harmony"

        $harManifest = Get-ChildItem -Path $harOutDir -Filter "*.ebind.json" -File | Select-Object -First 1
        $harWrapper  = Get-ChildItem -Path $harOutDir -Filter "*ThinBinding.ets" -File | Select-Object -First 1
        $harStub     = Get-ChildItem -Path $harOutDir -Filter "*.e.d.txt" -File | Select-Object -First 1
        if ($null -eq $harManifest -or $null -eq $harWrapper -or $null -eq $harStub) {
            throw "HAR bindgen did not emit all 3 expected files (.ebind.json, *ThinBinding.ets, .e.d.txt) in $harOutDir"
        }
        Assert-JsonFileValid -Path $harManifest.FullName

        # 3b. Real cached Android AAR binding (if available and not skipped)
        $aarSummary = "AAR skipped (-SkipBindgenAar)"
        if (-not $SkipBindgenAar) {
            $cachedAar = Find-CachedAndroidAar
            if ($null -eq $cachedAar) {
                Write-Host "  [INFO] No cached .aar found in local Gradle cache; skipping AAR bindgen check." -ForegroundColor Yellow
                $aarSummary = "AAR skipped (no cached .aar)"
            } else {
                New-Item -ItemType Directory -Force -Path $aarOutDir | Out-Null
                $aarLeaf = Split-Path -Leaf $cachedAar
                Invoke-Checked -FilePath $bindgenExe `
                    -Arguments @("aar", $cachedAar, "--out", $aarOutDir, "--max-classes", "20") `
                    -WorkingDirectory $RepoRoot -Label "openeasy-bindgen aar $aarLeaf"

                $aarManifest = Get-ChildItem -Path $aarOutDir -Filter "*.ebind.json" -File | Select-Object -First 1
                $aarWrapper  = Get-ChildItem -Path $aarOutDir -Filter "*ThinBinding.kt" -File | Select-Object -First 1
                $aarStub     = Get-ChildItem -Path $aarOutDir -Filter "*.e.d.txt" -File | Select-Object -First 1
                if ($null -eq $aarManifest -or $null -eq $aarWrapper -or $null -eq $aarStub) {
                    throw "AAR bindgen did not emit all 3 expected files (.ebind.json, *ThinBinding.kt, .e.d.txt) in $aarOutDir"
                }
                Assert-JsonFileValid -Path $aarManifest.FullName
                $aarSummary = "AAR ok ($aarLeaf)"
            }
        }

        return "HAR ok ($($harManifest.Name)); $aarSummary"
    }

    # -------------------------------------------------------------------------
    # Stage 4: Node.js HarmonyOS Runtime & Generated ArkTS Verification
    # -------------------------------------------------------------------------
    Invoke-Stage -Index 4 -Name "HarmonyOS Node.js Core & Generated ArkTS Audit" -Body {
        $verifyCore = Join-Path $HarmonyRoot "tests\verify_core.mjs"
        $verifyGen  = Join-Path $HarmonyRoot "tests\verify_generated_ets.mjs"

        if (-not (Test-Path $verifyCore)) {
            throw "HarmonyOS core verifier not found: $verifyCore"
        }
        if (-not (Test-Path $verifyGen)) {
            throw "HarmonyOS generated .ets verifier not found: $verifyGen"
        }
        if ($script:EmittedHarmonyPages.Count -eq 0) {
            throw "No compiler-generated HarmonyOS pages recorded from Stage 2"
        }

        Invoke-Checked -FilePath "node" -Arguments @($verifyCore) `
            -WorkingDirectory $RepoRoot -Label "node mobile_rt/harmony/tests/verify_core.mjs"

        $verifiedIds = [System.Collections.Generic.List[string]]::new()
        foreach ($page in $script:EmittedHarmonyPages) {
            if (-not (Test-Path $page.Path)) {
                throw "Compiler-generated HarmonyOS page not found ($($page.Id)): $($page.Path)"
            }
            Invoke-Checked -FilePath "node" -Arguments @($verifyGen, $page.Path) `
                -WorkingDirectory $RepoRoot -Label "node verify_generated_ets.mjs ($($page.Id))"
            $verifiedIds.Add($page.Id)
        }

        return ("verify_core.mjs + verify_generated_ets.mjs passed (" + ($verifiedIds -join ", ") + ")")
    }

    # -------------------------------------------------------------------------
    # Stage 5: Android Gradle Unit Tests & Debug APK Assembly
    # -------------------------------------------------------------------------
    Invoke-Stage -Index 5 -Name "Android Gradle Tests & APK Builds" `
        -Skipped:$SkipAndroidBuild -SkipReason "-SkipAndroidBuild specified" -Body {

        $gradlew = if ($env:OS -eq "Windows_NT") {
            Join-Path $AndroidRoot "gradlew.bat"
        } else {
            Join-Path $AndroidRoot "gradlew"
        }
        if (-not (Test-Path $gradlew)) {
            throw "Gradle wrapper not found: $gradlew"
        }

        $gradleTasks = @(
            ":core:testDebugUnitTest",
            ":stdlib:testDebugUnitTest",
            ":generated-app:assembleDebug",
            ":posturelab-easy:assembleDebug",
            ":demo-app:assembleDebug"
        )
        Invoke-Checked -FilePath $gradlew `
            -Arguments $gradleTasks `
            -WorkingDirectory $AndroidRoot `
            -Label ("gradlew " + ($gradleTasks -join " "))

        $expectedApks = @(
            @{ Name = "generated-app";   Path = (Join-Path $AndroidRoot "generated-app\build\outputs\apk\debug\generated-app-debug.apk") },
            @{ Name = "posturelab-easy"; Path = (Join-Path $AndroidRoot "posturelab-easy\build\outputs\apk\debug\posturelab-easy-debug.apk") },
            @{ Name = "demo-app";        Path = (Join-Path $AndroidRoot "demo-app\build\outputs\apk\debug\demo-app-debug.apk") }
        )

        $apkSummaries = [System.Collections.Generic.List[string]]::new()
        foreach ($apk in $expectedApks) {
            if (-not (Test-Path $apk.Path)) {
                throw "Expected $($apk.Name) APK not found: $($apk.Path)"
            }
            $mb = (Get-Item $apk.Path).Length / 1MB
            $apkSummaries.Add(("{0} ({1:N1} MB)" -f $apk.Name, $mb))
        }

        return ("core & stdlib unit tests passed; APKs: " + ($apkSummaries -join ", "))
    }
} catch {
    $PipelineFailed = $true
} finally {
    $TotalTimer.Stop()

    Write-Host ""
    Write-Host "========================================================================" -ForegroundColor White
    Write-Host "  Verification Summary"                                                   -ForegroundColor White
    Write-Host "========================================================================" -ForegroundColor White

    $colStage = 48
    $colStatus = 8
    $colTime = 10
    Write-Host ("  {0,-$colStage} {1,-$colStatus} {2,-$colTime} {3}" -f "Stage", "Status", "Time", "Details") -ForegroundColor Gray
    Write-Host ("  {0} {1} {2} {3}" -f ("-" * $colStage), ("-" * $colStatus), ("-" * $colTime), ("-" * 36)) -ForegroundColor DarkGray

    foreach ($row in $StageResults) {
        $color = switch ($row.Status) {
            "PASS" { "Green" }
            "SKIP" { "Yellow" }
            default { "Red" }
        }
        Write-Host ("  {0,-$colStage} {1,-$colStatus} {2,-$colTime} {3}" -f $row.Stage, $row.Status, $row.Duration, $row.Detail) -ForegroundColor $color
    }

    Write-Host "------------------------------------------------------------------------" -ForegroundColor DarkGray
    $totalText = Format-Duration $TotalTimer.Elapsed.TotalSeconds
    if ($PipelineFailed) {
        Write-Host "  RESULT: FAILED (Total time: $totalText)" -ForegroundColor Red
        Write-Host "========================================================================" -ForegroundColor White
    } else {
        Write-Host "  RESULT: ALL STAGES PASSED (Total time: $totalText)" -ForegroundColor Green
        Write-Host "========================================================================" -ForegroundColor White
    }
}

if ($PipelineFailed) {
    exit 1
}
exit 0
