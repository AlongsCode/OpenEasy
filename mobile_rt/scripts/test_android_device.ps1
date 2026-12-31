<#
.SYNOPSIS
    Live Android device / emulator verification harness for OpenEasy Mobile Native Runtime.
.DESCRIPTION
    Standalone ADB verification script that installs and cold-launches all 3 OpenEasy
    Android Debug APKs one by one on a connected emulator or physical device:
      1. :demo-app        (com.openeasy.mobile.demo)
      2. :generated-app   (com.openeasy.mobile.generated)
      3. :posturelab-easy (com.openeasy.mobile.posturelab)

    For each app, the harness:
      - Installs the Debug APK (unless -SkipInstall is passed)
      - Force-stops the app, clears logcat, and performs a cold launch via `am start -W -S`
      - Verifies the process is alive via `pidof`
      - Dumps the live Compose UI hierarchy via `uiautomator` (lossless UTF-8 pull)
      - Asserts `openeasy-miniert` native runtime banner is present and ZERO `JVM-Fallback`
      - On :demo-app, taps the full core self-check CTA and verifies 8/8 PASS (including
        live runtime `dlopen` of `libopeneasy_edk_sample_fne.so`)
      - On :generated-app and :posturelab-easy, switches to the kernel/record tab and
        verifies the live Rust `openeasy-miniert` banner with zero fallback
      - Asserts ZERO `FATAL EXCEPTION`, `UnsatisfiedLinkError`, `ANR`, or native crash
        signals in `logcat`, and confirms the process remains alive

    Prints a crisp pass/fail summary table and exits non-zero on any failure.
.PARAMETER Serial
    Optional ADB device serial (for example: "emulator-5554"). Auto-detected if omitted.
.PARAMETER SkipInstall
    Skip `adb install -r -t` and test the already-installed APKs on the device.
.PARAMETER LaunchWaitSeconds
    Seconds to wait after Activity launch for initial Jetpack Compose rendering. Default: 3.
.PARAMETER PidTimeoutSeconds
    Maximum seconds to wait for `pidof` to report a running process. Default: 12.
.EXAMPLE
    .\mobile_rt\scripts\test_android_device.ps1
.EXAMPLE
    .\mobile_rt\scripts\test_android_device.ps1 -Serial emulator-5554
#>
[CmdletBinding()]
param(
    [string]$Serial = "",
    [switch]$SkipInstall,
    [int]$LaunchWaitSeconds = 3,
    [int]$PidTimeoutSeconds = 12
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
$AndroidRoot  = Join-Path $MobileRtRoot "android"
$TempDir      = Join-Path ([System.IO.Path]::GetTempPath()) ("openeasy_adb_test_" + $PID)

# Pure-ASCII Unicode codepoint construction for Chinese UI text assertions
# (identical parsing under Windows PowerShell 5.1 and PowerShell 7+).
$TextDemoTitle       = -join [char[]]@(0x0041, 0x006E, 0x0064, 0x0072, 0x006F, 0x0069, 0x0064, 0x0020, 0x539F, 0x751F, 0x8FD0, 0x884C, 0x5E95, 0x5EA7, 0x0020, 0x0028, 0x5B9E, 0x9A8C, 0x6027, 0x0029)
$TextRustConnected   = -join [char[]]@(0x0052, 0x0075, 0x0073, 0x0074, 0x0020, 0x002E, 0x0073, 0x006F, 0x0020, 0x5DF2, 0x8FDE, 0x63A5)
$TextJvmFallbackZh   = -join [char[]]@(0x004A, 0x0056, 0x004D, 0x0020, 0x56DE, 0x9000)
$TextSelfCheckBtn    = -join [char[]]@(0x4E00, 0x952E, 0x8FD0, 0x884C, 0x5168, 0x5957, 0x6838, 0x5FC3, 0x81EA, 0x68C0)
$TextSelfCheckReport = -join [char[]]@(0x5168, 0x6808, 0x81EA, 0x68C0, 0x62A5, 0x544A)
$TextPassedZh        = -join [char[]]@(0x901A, 0x8FC7)
$TextCheckinTitle    = -join [char[]]@(0x4F53, 0x6001, 0x6253, 0x5361, 0x52A9, 0x624B)
$TextKernelTab       = -join [char[]]@(0x5185, 0x6838)
$TextPostureLabTitle = -join [char[]]@(0x6613, 0x955C, 0x4F53, 0x6001, 0x5B9E, 0x9A8C, 0x5BA4)
$TextRecordTab       = -join [char[]]@(0x8BB0, 0x5F55)
$TextAndroidCompose  = -join [char[]]@(0x0041, 0x006E, 0x0064, 0x0072, 0x006F, 0x0069, 0x0064, 0x0020, 0x539F, 0x751F, 0x0020, 0x0043, 0x006F, 0x006D, 0x0070, 0x006F, 0x0073, 0x0065)

$RemoteDumpPath = "/sdcard/openeasy_uidump.xml"

function Format-Duration {
    param([double]$Seconds)
    if ($Seconds -lt 60.0) {
        return ("{0:N2}s" -f $Seconds)
    }
    $mins = [math]::Floor($Seconds / 60.0)
    $rem  = $Seconds - ($mins * 60.0)
    return ("{0}m {1:N1}s" -f $mins, $rem)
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

function Invoke-ProcessUtf8 {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @(),
        [int]$TimeoutMs = 120000
    )

    $psi = [System.Diagnostics.ProcessStartInfo]::new()
    $psi.FileName = $FilePath
    $psi.Arguments = (($Arguments | ForEach-Object { Format-WindowsArgument $_ }) -join " ")
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = [System.Text.UTF8Encoding]::new($false)
    $psi.StandardErrorEncoding = [System.Text.UTF8Encoding]::new($false)

    $proc = [System.Diagnostics.Process]::new()
    $proc.StartInfo = $psi
    try {
        if (-not $proc.Start()) {
            throw "Failed to start process: $FilePath"
        }
        $stdoutTask = $proc.StandardOutput.ReadToEndAsync()
        $stderrTask = $proc.StandardError.ReadToEndAsync()
        $exited = $proc.WaitForExit($TimeoutMs)
        if (-not $exited) {
            try { $proc.Kill() } catch {}
            throw "Process timed out after ${TimeoutMs}ms: $FilePath $($Arguments -join ' ')"
        }
        $stdout = $stdoutTask.GetAwaiter().GetResult()
        $stderr = $stderrTask.GetAwaiter().GetResult()
        return [pscustomobject]@{
            ExitCode = $proc.ExitCode
            Stdout   = $stdout
            Stderr   = $stderr
        }
    } finally {
        $proc.Dispose()
    }
}

function Resolve-AdbPath {
    $candidates = [System.Collections.Generic.List[string]]::new()
    if (-not [string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) {
        $candidates.Add((Join-Path $env:LOCALAPPDATA "Android\Sdk\platform-tools\adb.exe"))
    }
    if (-not [string]::IsNullOrWhiteSpace($env:ANDROID_HOME)) {
        $candidates.Add((Join-Path $env:ANDROID_HOME "platform-tools\adb.exe"))
    }
    if (-not [string]::IsNullOrWhiteSpace($env:ANDROID_SDK_ROOT)) {
        $candidates.Add((Join-Path $env:ANDROID_SDK_ROOT "platform-tools\adb.exe"))
    }

    foreach ($cand in $candidates) {
        if (Test-Path -LiteralPath $cand) {
            return $cand
        }
    }

    $cmd = Get-Command "adb" -ErrorAction SilentlyContinue
    if ($null -ne $cmd -and -not [string]::IsNullOrWhiteSpace($cmd.Source)) {
        return $cmd.Source
    }

    throw "Unable to locate adb.exe. Checked `$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe, ANDROID_HOME, ANDROID_SDK_ROOT, and PATH."
}

function Invoke-Adb {
    param(
        [Parameter(Mandatory = $true)][string]$AdbPath,
        [string]$DeviceSerial = "",
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [switch]$AllowFailure,
        [int]$TimeoutMs = 120000
    )

    $fullArgs = [System.Collections.Generic.List[string]]::new()
    if (-not [string]::IsNullOrWhiteSpace($DeviceSerial)) {
        $fullArgs.Add("-s")
        $fullArgs.Add($DeviceSerial)
    }
    foreach ($a in $Arguments) {
        $fullArgs.Add($a)
    }

    $res = Invoke-ProcessUtf8 -FilePath $AdbPath -Arguments $fullArgs.ToArray() -TimeoutMs $TimeoutMs
    if (-not $AllowFailure -and $res.ExitCode -ne 0) {
        $errDetail = ($res.Stderr + "`n" + $res.Stdout).Trim()
        throw "adb failed (exit $($res.ExitCode)): adb $($fullArgs -join ' ')`n$errDetail"
    }
    return $res
}

function Resolve-DeviceSerial {
    param(
        [Parameter(Mandatory = $true)][string]$AdbPath,
        [string]$RequestedSerial = ""
    )

    $null = Invoke-Adb -AdbPath $AdbPath -Arguments @("start-server") -AllowFailure
    $online = [System.Collections.Generic.List[string]]::new()
    for ($attempt = 0; $attempt -lt 8; $attempt++) {
        $online.Clear()
        $res = Invoke-Adb -AdbPath $AdbPath -Arguments @("devices")
        foreach ($line in ($res.Stdout -split "`r?`n")) {
            $trimmed = $line.Trim()
            if ($trimmed -match '^(\S+)\s+device(\s|$)') {
                $online.Add($Matches[1])
            }
        }
        if (-not [string]::IsNullOrWhiteSpace($RequestedSerial)) {
            if ($online -contains $RequestedSerial) {
                return $RequestedSerial
            }
        } elseif ($online.Count -gt 0) {
            break
        }
        Start-Sleep -Milliseconds 600
    }

    if (-not [string]::IsNullOrWhiteSpace($RequestedSerial)) {
        if ($online -notcontains $RequestedSerial) {
            $avail = if ($online.Count -gt 0) { $online -join ", " } else { "<none>" }
            throw "Requested device serial '$RequestedSerial' is not online. Connected devices: $avail"
        }
        return $RequestedSerial
    }

    if ($online.Count -eq 0) {
        throw "No online Android device or emulator found via 'adb devices'. Start an emulator (e.g. emulator-5554) or connect a device."
    }
    if ($online.Count -eq 1) {
        return $online[0]
    }
    if ($online -contains "emulator-5554") {
        return "emulator-5554"
    }
    throw ("Multiple Android devices connected ({0}); specify one with -Serial <id>." -f ($online -join ", "))
}

function Get-DeviceScreenSize {
    param(
        [Parameter(Mandatory = $true)][string]$AdbPath,
        [Parameter(Mandatory = $true)][string]$DeviceSerial
    )

    $res = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $DeviceSerial -Arguments @("shell", "wm", "size") -AllowFailure
    if ($res.Stdout -match '(\d+)x(\d+)') {
        return @{
            Width  = [int]$Matches[1]
            Height = [int]$Matches[2]
        }
    }
    return @{
        Width  = 1080
        Height = 1920
    }
}

function Invoke-ScrollDown {
    param(
        [Parameter(Mandatory = $true)][string]$AdbPath,
        [Parameter(Mandatory = $true)][string]$DeviceSerial,
        [Parameter(Mandatory = $true)][hashtable]$ScreenSize
    )

    $x  = [int]($ScreenSize.Width / 2)
    $y1 = [int]($ScreenSize.Height * 0.78)
    $y2 = [int]($ScreenSize.Height * 0.24)
    $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $DeviceSerial `
        -Arguments @("shell", "input", "swipe", "$x", "$y1", "$x", "$y2", "320")
    Start-Sleep -Milliseconds 650
}

function Get-UiHierarchyXml {
    param(
        [Parameter(Mandatory = $true)][string]$AdbPath,
        [Parameter(Mandatory = $true)][string]$DeviceSerial,
        [Parameter(Mandatory = $true)][string]$Tag
    )

    $localXml = Join-Path $TempDir ("uidump_" + $Tag + ".xml")
    $lastErr = ""
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $DeviceSerial `
            -Arguments @("shell", "rm", "-f", $RemoteDumpPath) -AllowFailure
        $dumpRes = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $DeviceSerial `
            -Arguments @("shell", "uiautomator", "dump", $RemoteDumpPath) -AllowFailure -TimeoutMs 30000
        if ($dumpRes.ExitCode -eq 0 -and ($dumpRes.Stdout -match 'dumped to:')) {
            $pullRes = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $DeviceSerial `
                -Arguments @("pull", $RemoteDumpPath, $localXml) -AllowFailure -TimeoutMs 20000
            if ($pullRes.ExitCode -eq 0 -and (Test-Path -LiteralPath $localXml)) {
                $xmlText = Get-Content -LiteralPath $localXml -Raw -Encoding UTF8
                if (-not [string]::IsNullOrWhiteSpace($xmlText) -and $xmlText.Contains("<hierarchy")) {
                    return $xmlText
                }
            }
        }
        $lastErr = ($dumpRes.Stdout + " " + $dumpRes.Stderr).Trim()
        Start-Sleep -Milliseconds 800
    }
    throw "Failed to capture uiautomator XML hierarchy ($Tag): $lastErr"
}

function Get-UiVisibleTexts {
    param([Parameter(Mandatory = $true)][string]$XmlText)

    $texts = [System.Collections.Generic.List[string]]::new()
    try {
        [xml]$doc = $XmlText
        $nodes = $doc.SelectNodes("//node")
        if ($null -ne $nodes) {
            foreach ($node in $nodes) {
                $t = [string]$node.GetAttribute("text")
                if (-not [string]::IsNullOrWhiteSpace($t)) {
                    $texts.Add($t)
                }
                $d = [string]$node.GetAttribute("content-desc")
                if (-not [string]::IsNullOrWhiteSpace($d)) {
                    $texts.Add($d)
                }
            }
        }
    } catch {
        # Fallback regex extraction if XML contains unescaped characters.
        foreach ($m in [regex]::Matches($XmlText, '(?:text|content-desc)="([^"]+)"')) {
            $texts.Add([System.Net.WebUtility]::HtmlDecode($m.Groups[1].Value))
        }
    }
    return $texts
}

function Find-UiNodeCenter {
    param(
        [Parameter(Mandatory = $true)][string]$XmlText,
        [Parameter(Mandatory = $true)][string]$MatchText
    )

    try {
        [xml]$doc = $XmlText
        $nodes = $doc.SelectNodes("//node")
        if ($null -eq $nodes) {
            return $null
        }
        $bestFallback = $null
        foreach ($node in $nodes) {
            $t = [string]$node.GetAttribute("text")
            $d = [string]$node.GetAttribute("content-desc")
            $bounds = [string]$node.GetAttribute("bounds")
            if (-not ($bounds -match '^\[(\d+),(\d+)\]\[(\d+),(\d+)\]$')) {
                continue
            }
            $x1 = [int]$Matches[1]; $y1 = [int]$Matches[2]
            $x2 = [int]$Matches[3]; $y2 = [int]$Matches[4]
            if ($x2 -le $x1 -or $y2 -le $y1) {
                continue
            }
            if ($t -eq $MatchText -or $d -eq $MatchText) {
                return @{
                    X = [int](($x1 + $x2) / 2)
                    Y = [int](($y1 + $y2) / 2)
                }
            }
            if ($null -eq $bestFallback -and ($t.Contains($MatchText) -or $d.Contains($MatchText))) {
                $bestFallback = @{
                    X = [int](($x1 + $x2) / 2)
                    Y = [int](($y1 + $y2) / 2)
                }
            }
        }
        return $bestFallback
    } catch {
        return $null
    }
}

function Wait-ForProcessPid {
    param(
        [Parameter(Mandatory = $true)][string]$AdbPath,
        [Parameter(Mandatory = $true)][string]$DeviceSerial,
        [Parameter(Mandatory = $true)][string]$PackageName,
        [int]$TimeoutSeconds = 12
    )

    $deadline = (Get-Date).AddSeconds($TimeoutSeconds)
    while ((Get-Date) -lt $deadline) {
        $res = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $DeviceSerial `
            -Arguments @("shell", "pidof", $PackageName) -AllowFailure
        $raw = $res.Stdout.Trim()
        if ($raw -match '^(\d+)') {
            return $Matches[1]
        }
        Start-Sleep -Milliseconds 400
    }
    throw "Process '$PackageName' did not start or exited before pidof succeeded (timeout ${TimeoutSeconds}s)."
}

function Assert-NoJvmFallback {
    param(
        [Parameter(Mandatory = $true)][string]$Corpus,
        [Parameter(Mandatory = $true)][string]$ContextLabel
    )

    if ($Corpus -match 'JVM-Fallback' -or $Corpus.Contains($TextJvmFallbackZh)) {
        throw "Detected forbidden JVM-Fallback mode in UI output ($ContextLabel); native libopeneasy_miniert.so must be active."
    }
}

function Assert-CleanLogcat {
    param(
        [Parameter(Mandatory = $true)][string]$AdbPath,
        [Parameter(Mandatory = $true)][string]$DeviceSerial,
        [Parameter(Mandatory = $true)][string]$PackageName,
        [Parameter(Mandatory = $true)][string]$AppPid
    )

    $res = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $DeviceSerial `
        -Arguments @("logcat", "-d", "-v", "brief") -AllowFailure -TimeoutMs 30000
    $logText = $res.Stdout
    $findings = [System.Collections.Generic.List[string]]::new()

    foreach ($line in ($logText -split "`r?`n")) {
        if ($line -match 'FATAL EXCEPTION') {
            $findings.Add($line.Trim())
        } elseif ($line -match 'UnsatisfiedLinkError') {
            $findings.Add($line.Trim())
        } elseif ($line -match ('ANR in ' + [regex]::Escape($PackageName))) {
            $findings.Add($line.Trim())
        } elseif ($line -match 'Application Not Responding' -and $line.Contains($PackageName)) {
            $findings.Add($line.Trim())
        } elseif ($line -match 'Fatal signal' -and ($line.Contains($PackageName) -or $line -match ("\b" + [regex]::Escape($AppPid) + "\b"))) {
            $findings.Add($line.Trim())
        }
    }

    if ($findings.Count -gt 0) {
        $preview = ($findings | Select-Object -First 8) -join "`n  "
        throw "Crash / linkage / ANR error(s) detected in logcat for ${PackageName}:`n  $preview"
    }
}

# =============================================================================
# Main Harness Execution
# =============================================================================

New-Item -ItemType Directory -Force -Path $TempDir | Out-Null

$Results     = [System.Collections.Generic.List[pscustomobject]]::new()
$TotalTimer  = [System.Diagnostics.Stopwatch]::StartNew()
$AnyFailed   = $false
$AdbPath     = ""
$ActiveSerial = ""

try {
    $AdbPath      = Resolve-AdbPath
    $ActiveSerial = Resolve-DeviceSerial -AdbPath $AdbPath -RequestedSerial $Serial
    $ScreenSize   = Get-DeviceScreenSize -AdbPath $AdbPath -DeviceSerial $ActiveSerial

    $modelRes = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Arguments @("shell", "getprop", "ro.product.model") -AllowFailure
    $apiRes   = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Arguments @("shell", "getprop", "ro.build.version.sdk") -AllowFailure
    $abiRes   = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Arguments @("shell", "getprop", "ro.product.cpu.abi") -AllowFailure
    $devModel = $modelRes.Stdout.Trim()
    $devApi   = $apiRes.Stdout.Trim()
    $devAbi   = $abiRes.Stdout.Trim()

    Write-Host "========================================================================" -ForegroundColor White
    Write-Host "  OpenEasy Mobile Native Runtime - Live Android Device Test Harness"      -ForegroundColor White
    Write-Host "  ADB    : $AdbPath"                                                      -ForegroundColor DarkGray
    Write-Host "  Device : $ActiveSerial ($devModel, API $devApi, ABI $devAbi, $($ScreenSize.Width)x$($ScreenSize.Height))" -ForegroundColor DarkGray
    Write-Host "========================================================================" -ForegroundColor White

    # Ensure screen is awake and unlocked before launching apps.
    $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Arguments @("shell", "input", "keyevent", "224") -AllowFailure
    $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Arguments @("shell", "wm", "dismiss-keyguard") -AllowFailure

    $apps = @(
        @{
            Name     = ":demo-app"
            Package  = "com.openeasy.mobile.demo"
            Activity = "com.openeasy.mobile.demo/.MainActivity"
            ApkPath  = (Join-Path $AndroidRoot "demo-app\build\outputs\apk\debug\demo-app-debug.apk")
            Kind     = "demo"
        },
        @{
            Name     = ":generated-app"
            Package  = "com.openeasy.mobile.generated"
            Activity = "com.openeasy.mobile.generated/.MainActivity"
            ApkPath  = (Join-Path $AndroidRoot "generated-app\build\outputs\apk\debug\generated-app-debug.apk")
            Kind     = "generated"
        },
        @{
            Name     = ":posturelab-easy"
            Package  = "com.openeasy.mobile.posturelab"
            Activity = "com.openeasy.mobile.posturelab/.MainActivity"
            ApkPath  = (Join-Path $AndroidRoot "posturelab-easy\build\outputs\apk\debug\posturelab-easy-debug.apk")
            Kind     = "posturelab"
        }
    )

    foreach ($app in $apps) {
        $sw = [System.Diagnostics.Stopwatch]::StartNew()
        Write-Host ""
        Write-Host "=== Testing $($app.Name) ($($app.Package)) ===" -ForegroundColor Cyan

        $appPid       = "-"
        $bannerStatus = "FAIL"
        $uiStatus     = "FAIL"
        $logcatStatus = "FAIL"
        $detailNote   = ""

        try {
            if (-not $SkipInstall) {
                if (-not (Test-Path -LiteralPath $app.ApkPath)) {
                    throw "Debug APK not found: $($app.ApkPath). Run gradlew assembleDebug or verify_mobile_rt.ps1 first."
                }
                Write-Host "  -> Installing APK: $($app.ApkPath)" -ForegroundColor DarkCyan
                $installRes = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                    -Arguments @("install", "-r", "-t", $app.ApkPath) -TimeoutMs 180000
                if ($installRes.Stdout -notmatch 'Success') {
                    throw "APK install did not report Success: $($installRes.Stdout.Trim()) $($installRes.Stderr.Trim())"
                }
            } else {
                Write-Host "  -> Skipping APK install (-SkipInstall)" -ForegroundColor Yellow
            }

            # Cold launch with clean logcat
            $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -Arguments @("shell", "am", "force-stop", $app.Package) -AllowFailure
            $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -Arguments @("logcat", "-c") -AllowFailure

            Write-Host "  -> Cold-launching $($app.Activity)" -ForegroundColor DarkCyan
            $launchRes = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -Arguments @("shell", "am", "start", "-W", "-S", "-n", $app.Activity) -TimeoutMs 60000
            if ($launchRes.Stdout -match 'Error:' -or $launchRes.Stderr -match 'Error:') {
                throw "Activity launch reported an error: $($launchRes.Stdout.Trim()) $($launchRes.Stderr.Trim())"
            }

            $appPid = Wait-ForProcessPid -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -PackageName $app.Package -TimeoutSeconds $PidTimeoutSeconds
            Write-Host "  -> Process alive (PID=$appPid); waiting ${LaunchWaitSeconds}s for Compose UI settle" -ForegroundColor DarkCyan
            Start-Sleep -Seconds $LaunchWaitSeconds

            $corpusBuilder = [System.Text.StringBuilder]::new()
            $xml0 = Get-UiHierarchyXml -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Tag ($app.Kind + "_initial")
            $texts0 = Get-UiVisibleTexts -XmlText $xml0
            $null = $corpusBuilder.AppendLine(($texts0 -join "`n"))

            if ($app.Kind -eq "demo") {
                # 1. Verify native openeasy-miniert banner & zero JVM-Fallback
                $hasMiniErtBanner = ($corpusBuilder.ToString() -match 'openeasy-miniert')
                $selfCheckCenter  = Find-UiNodeCenter -XmlText $xml0 -MatchText $TextSelfCheckBtn

                for ($scrollTry = 1; $scrollTry -le 3 -and (($null -eq $selfCheckCenter) -or (-not $hasMiniErtBanner)); $scrollTry++) {
                    Invoke-ScrollDown -AdbPath $AdbPath -DeviceSerial $ActiveSerial -ScreenSize $ScreenSize
                    $xmlScan = Get-UiHierarchyXml -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Tag ("demo_scan_" + $scrollTry)
                    $scanTexts = Get-UiVisibleTexts -XmlText $xmlScan
                    $null = $corpusBuilder.AppendLine(($scanTexts -join "`n"))
                    if (-not $hasMiniErtBanner -and ($corpusBuilder.ToString() -match 'openeasy-miniert')) {
                        $hasMiniErtBanner = $true
                    }
                    if ($null -eq $selfCheckCenter) {
                        $selfCheckCenter = Find-UiNodeCenter -XmlText $xmlScan -MatchText $TextSelfCheckBtn
                    }
                }

                Assert-NoJvmFallback -Corpus $corpusBuilder.ToString() -ContextLabel ":demo-app initial"
                if (-not $corpusBuilder.ToString().Contains($TextDemoTitle)) {
                    throw ":demo-app initial screen did not display expected app title."
                }
                if (-not $hasMiniErtBanner) {
                    throw ":demo-app UI did not display expected 'openeasy-miniert' native kernel banner."
                }
                if (-not $corpusBuilder.ToString().Contains($TextRustConnected)) {
                    throw ":demo-app UI did not display expected native connected badge."
                }
                $bannerStatus = "openeasy-miniert"

                if ($null -eq $selfCheckCenter) {
                    throw ":demo-app self-check button was not found in uiautomator dump."
                }

                # 2. Trigger full core self-check and verify 8/8 PASS (including dynamic EDK dlopen)
                Write-Host ("  -> Tapping self-check CTA at ({0},{1})" -f $selfCheckCenter.X, $selfCheckCenter.Y) -ForegroundColor DarkCyan
                $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                    -Arguments @("shell", "input", "tap", "$($selfCheckCenter.X)", "$($selfCheckCenter.Y)")
                Start-Sleep -Milliseconds 1800

                $reportBuilder = [System.Text.StringBuilder]::new()
                $xmlAfter = Get-UiHierarchyXml -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Tag "demo_selfcheck_0"
                $null = $reportBuilder.AppendLine(((Get-UiVisibleTexts -XmlText $xmlAfter) -join "`n"))

                for ($s = 1; $s -le 2; $s++) {
                    Invoke-ScrollDown -AdbPath $AdbPath -DeviceSerial $ActiveSerial -ScreenSize $ScreenSize
                    $xmlScrolled = Get-UiHierarchyXml -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Tag ("demo_selfcheck_" + $s)
                    $null = $reportBuilder.AppendLine(((Get-UiVisibleTexts -XmlText $xmlScrolled) -join "`n"))
                }

                $reportCorpus = $reportBuilder.ToString()
                Assert-NoJvmFallback -Corpus $reportCorpus -ContextLabel ":demo-app self-check"

                if (-not $reportCorpus.Contains($TextSelfCheckReport)) {
                    throw ":demo-app self-check report card header did not appear after tapping CTA."
                }
                $expected8of8 = "8/8 " + $TextPassedZh
                $has8of8 = ($reportCorpus -match '8\s*/\s*8') -or $reportCorpus.Contains($expected8of8)
                if (-not $has8of8) {
                    throw ":demo-app self-check did not report 8/8 PASS in UI dump."
                }
                if ($reportCorpus -match '[0-7]\s*/\s*8') {
                    throw ":demo-app self-check reported partial failure (< 8/8)."
                }
                $hasEdkEvidence = ($reportCorpus -match '(?i)libopeneasy_edk_sample_fne|edk_sample_fne|dlopen|EDK')
                if (-not $hasEdkEvidence) {
                    throw ":demo-app self-check report did not include live dynamic EDK .so verification evidence."
                }
                $uiStatus = "8/8 PASS (EDK dlopen)"
                $detailNote = "Self-check 8/8 passed with live EDK dlopen"
            } elseif ($app.Kind -eq "generated") {
                Assert-NoJvmFallback -Corpus $corpusBuilder.ToString() -ContextLabel ":generated-app initial"
                if (-not $corpusBuilder.ToString().Contains($TextCheckinTitle)) {
                    throw ":generated-app initial screen did not display expected app title."
                }

                $kernelTabCenter = Find-UiNodeCenter -XmlText $xml0 -MatchText $TextKernelTab
                if ($null -eq $kernelTabCenter) {
                    throw ":generated-app bottom dock kernel tab not found in uiautomator dump."
                }
                Write-Host ("  -> Switching to kernel tab at ({0},{1})" -f $kernelTabCenter.X, $kernelTabCenter.Y) -ForegroundColor DarkCyan
                $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                    -Arguments @("shell", "input", "tap", "$($kernelTabCenter.X)", "$($kernelTabCenter.Y)")
                Start-Sleep -Milliseconds 1200

                $xmlKernel = Get-UiHierarchyXml -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Tag "generated_kernel"
                $kernelCorpus = (Get-UiVisibleTexts -XmlText $xmlKernel) -join "`n"
                Assert-NoJvmFallback -Corpus $kernelCorpus -ContextLabel ":generated-app kernel tab"
                if ($kernelCorpus -notmatch 'openeasy-miniert') {
                    throw ":generated-app kernel tab did not display expected 'openeasy-miniert' native banner."
                }
                $bannerStatus = "openeasy-miniert"
                $uiStatus     = "UI + Kernel tab OK"
                $detailNote   = "Compose + MiniERT native banner verified"
            } elseif ($app.Kind -eq "posturelab") {
                Assert-NoJvmFallback -Corpus $corpusBuilder.ToString() -ContextLabel ":posturelab-easy initial"
                if (-not $corpusBuilder.ToString().Contains($TextPostureLabTitle)) {
                    throw ":posturelab-easy initial screen did not display expected app title."
                }

                $recordTabCenter = Find-UiNodeCenter -XmlText $xml0 -MatchText $TextRecordTab
                if ($null -eq $recordTabCenter) {
                    throw ":posturelab-easy bottom dock record tab not found in uiautomator dump."
                }
                Write-Host ("  -> Switching to record tab at ({0},{1})" -f $recordTabCenter.X, $recordTabCenter.Y) -ForegroundColor DarkCyan
                $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                    -Arguments @("shell", "input", "tap", "$($recordTabCenter.X)", "$($recordTabCenter.Y)")
                Start-Sleep -Milliseconds 1200

                $xmlRecord = Get-UiHierarchyXml -AdbPath $AdbPath -DeviceSerial $ActiveSerial -Tag "posturelab_record"
                $recordCorpus = (Get-UiVisibleTexts -XmlText $xmlRecord) -join "`n"
                Assert-NoJvmFallback -Corpus $recordCorpus -ContextLabel ":posturelab-easy record tab"
                if ($recordCorpus -notmatch 'openeasy-miniert') {
                    throw ":posturelab-easy record tab did not display expected 'openeasy-miniert' native banner."
                }
                if (-not $recordCorpus.Contains($TextAndroidCompose)) {
                    throw ":posturelab-easy record tab missing Android native platform tag."
                }
                $bannerStatus = "openeasy-miniert"
                $uiStatus     = "UI + Record tab OK"
                $detailNote   = "e26 4-tab UI + MiniERT native banner verified"
            }

            # Verify process is still alive after UI interactions
            $alivePid = Wait-ForProcessPid -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -PackageName $app.Package -TimeoutSeconds 4
            if ($alivePid -ne $appPid) {
                throw "Process PID changed unexpectedly during test ($appPid -> $alivePid), indicating a silent restart/crash."
            }

            # Assert zero FATAL EXCEPTION / UnsatisfiedLinkError / ANR in logcat
            Assert-CleanLogcat -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -PackageName $app.Package -AppPid $appPid
            $logcatStatus = "0 crashes"

            $sw.Stop()
            Write-Host ("[PASS] {0} (PID={1}, {2}, {3})" -f $app.Name, $appPid, $uiStatus, (Format-Duration $sw.Elapsed.TotalSeconds)) -ForegroundColor Green
            $Results.Add([pscustomobject]@{
                App          = $app.Name
                Package      = $app.Package
                PID          = $appPid
                NativeBanner = $bannerStatus
                UiCheck      = $uiStatus
                Logcat       = $logcatStatus
                Duration     = (Format-Duration $sw.Elapsed.TotalSeconds)
                Status       = "PASS"
                Detail       = $detailNote
            })
        } catch {
            $sw.Stop()
            $AnyFailed = $true
            $errMsg = $_.Exception.Message
            Write-Host ("[FAIL] {0}: {1}" -f $app.Name, $errMsg) -ForegroundColor Red
            $Results.Add([pscustomobject]@{
                App          = $app.Name
                Package      = $app.Package
                PID          = $appPid
                NativeBanner = $bannerStatus
                UiCheck      = $uiStatus
                Logcat       = $logcatStatus
                Duration     = (Format-Duration $sw.Elapsed.TotalSeconds)
                Status       = "FAIL"
                Detail       = $errMsg
            })
        } finally {
            $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -Arguments @("shell", "am", "force-stop", $app.Package) -AllowFailure
            $null = Invoke-Adb -AdbPath $AdbPath -DeviceSerial $ActiveSerial `
                -Arguments @("shell", "rm", "-f", $RemoteDumpPath) -AllowFailure
        }
    }
} catch {
    $AnyFailed = $true
    Write-Host ("[FAIL] Harness initialization error: {0}" -f $_.Exception.Message) -ForegroundColor Red
} finally {
    $TotalTimer.Stop()
    if (Test-Path -LiteralPath $TempDir) {
        Remove-Item -Recurse -Force -LiteralPath $TempDir -ErrorAction SilentlyContinue
    }

    Write-Host ""
    Write-Host "========================================================================" -ForegroundColor White
    Write-Host "  Live Android Device Verification Summary ($ActiveSerial)"               -ForegroundColor White
    Write-Host "========================================================================" -ForegroundColor White

    Write-Host ("  {0,-18} {1,-32} {2,-8} {3,-18} {4,-23} {5,-11} {6,-8} {7}" -f "App", "Package", "PID", "NativeBanner", "UI / Self-Check", "Logcat", "Time", "Status") -ForegroundColor Gray
    Write-Host ("  {0} {1} {2} {3} {4} {5} {6} {7}" -f ("-" * 18), ("-" * 32), ("-" * 8), ("-" * 18), ("-" * 23), ("-" * 11), ("-" * 8), ("-" * 6)) -ForegroundColor DarkGray

    foreach ($row in $Results) {
        $color = if ($row.Status -eq "PASS") { "Green" } else { "Red" }
        Write-Host ("  {0,-18} {1,-32} {2,-8} {3,-18} {4,-23} {5,-11} {6,-8} {7}" -f $row.App, $row.Package, $row.PID, $row.NativeBanner, $row.UiCheck, $row.Logcat, $row.Duration, $row.Status) -ForegroundColor $color
        if ($row.Status -ne "PASS" -and -not [string]::IsNullOrWhiteSpace($row.Detail)) {
            Write-Host ("      Detail: {0}" -f $row.Detail) -ForegroundColor Red
        }
    }

    Write-Host "------------------------------------------------------------------------" -ForegroundColor DarkGray
    $totalText = Format-Duration $TotalTimer.Elapsed.TotalSeconds
    if ($AnyFailed -or $Results.Count -eq 0) {
        Write-Host "  RESULT: FAILED (Total time: $totalText)" -ForegroundColor Red
        Write-Host "========================================================================" -ForegroundColor White
    } else {
        Write-Host "  RESULT: ALL $($Results.Count)/$($Results.Count) APPS PASSED (Total time: $totalText)" -ForegroundColor Green
        Write-Host "========================================================================" -ForegroundColor White
    }
}

if ($AnyFailed -or $Results.Count -eq 0) {
    exit 1
}
exit 0
