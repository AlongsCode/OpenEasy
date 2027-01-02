<#
.SYNOPSIS
    同步 ERT 工具链、支持库、示例和许可证，并校验发行清单。
.DESCRIPTION
    所有支持库按单一目录打包于 libs/<名称>/（含 lib.meta.json、native/<目标>/ 与 android/），
    Linux 工具链 sysroot（CRT/glibc/libstdc++/X11/source_debug）位于 sysroot/linux-x64-glibc/。
    ToBeDel 只分发 easy_migrate.exe 需要的 x86 krnln.fne。
    迁移原有双运行时目录前请另行备份，选择空目录进行第一次同步。
.PARAMETER WithoutMigration
    在独立目录生成不包含转换器和历史库的发行版。
.PARAMETER BuildAndroidLibraries
    按清单重建 Android 两种 ABI 的通用扩展库，使用 -Ndk 或 ANDROID_NDK_HOME。
.PARAMETER BuildJavaEdk
    重建 Java EDK、元数据代理和 Java/Kotlin 示例库。需要 JDK 17、Android SDK 和 KOTLIN_HOME。
.PARAMETER BuildRuntime
    构建 ERT、Win32 和可选的 x86 转换库。Android 需要 NDK。
.PARAMETER BuildMobileTools
    从 mobile_rt/compiler 与 mobile_rt/bindgen 构建 openeasy-mobilec 与 openeasy-bindgen 的 release 二进制。
.EXAMPLE
    .\scripts\sync-bin.ps1
    .\scripts\sync-bin.ps1 -BinDir D:\OpenEasy-clean -WithoutMigration
    .\scripts\sync-bin.ps1 -BuildMobileTools
#>
[CmdletBinding()]
param(
    [string]$BinDir = "",
    [string]$RuntimeStage = "$PSScriptRoot\..\ert\out\ert",
    [string]$LegacyCore = "$PSScriptRoot\..\ert\out\stage\win32\krnln.fne",
    [string]$IdeStage = "",
    [string]$ThirdrtStage = "",
    [string]$ThirdrtRoot = "",
    [string]$GlibcSysrootDir = "",
    [switch]$BuildIde,
    [switch]$BuildEasycl,
    [switch]$BuildRuntime,
    [switch]$BuildJavaEdk,
    [switch]$BuildThirdrt,
    [switch]$BuildAndroidLibraries,
    [switch]$BuildMobileTools,
    [string]$Ndk,
    [switch]$BuildLinuxIde,
    [switch]$WithoutLinuxIde,
    [switch]$ValidateRelease = $true,
    [switch]$WithoutMigration,
    [switch]$Clean,
    [string]$LinuxIdeStage = "",
    [string]$LlvmBin = "",
    [string]$ScaffoldX86 = "",
    [string]$ScaffoldX64 = ""
)

$ErrorActionPreference = 'Stop'
$scriptDir = if ($PSScriptRoot) { $PSScriptRoot } else { Split-Path -Parent $MyInvocation.MyCommand.Path }
$repoRoot = Split-Path -Parent $scriptDir
if (-not $ThirdrtRoot) { $ThirdrtRoot = Join-Path $repoRoot 'thirdrt' }
if ([string]::IsNullOrWhiteSpace($GlibcSysrootDir)) {
    if ($env:EASYCL_GLIBC_SYSROOT -and (Test-Path -LiteralPath $env:EASYCL_GLIBC_SYSROOT)) {
        $GlibcSysrootDir = $env:EASYCL_GLIBC_SYSROOT
    } else {
        $GlibcSysrootDir = Join-Path $repoRoot 'tools\linux-x64-glibc-sysroot'
    }
}
$GlibcSysrootDir = (Resolve-Path -LiteralPath $GlibcSysrootDir).Path

if ([string]::IsNullOrWhiteSpace($BinDir)) {
    $BinDir = Join-Path $repoRoot 'bin'
}
$BinDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($BinDir)
if ($ThirdrtStage) { $ThirdrtStage = (Resolve-Path -LiteralPath $ThirdrtStage).Path }
if ($BuildIde -and $IdeStage) { throw "Choose either -BuildIde or -IdeStage" }
if (($BuildThirdrt -or $BuildAndroidLibraries) -and $ThirdrtStage) { throw "Choose either local library builds or -ThirdrtStage" }
if ($BuildLinuxIde -and $LinuxIdeStage) { throw "Choose either -BuildLinuxIde or -LinuxIdeStage" }
if ($WithoutLinuxIde -and ($BuildLinuxIde -or $LinuxIdeStage)) { throw "Cannot combine -WithoutLinuxIde with -BuildLinuxIde or -LinuxIdeStage" }
$localLinuxIde = Join-Path $repoRoot 'ide_algui\out\linux-x64-glibc'
if (!$WithoutLinuxIde -and !$BuildLinuxIde -and !$LinuxIdeStage -and (Test-Path -LiteralPath $localLinuxIde)) {
    $LinuxIdeStage = $localLinuxIde
}
$thirdrt = Get-Content "$scriptDir\thirdrt.json" -Raw -Encoding UTF8 | ConvertFrom-Json
if ($BuildRuntime -and ($PSBoundParameters.ContainsKey('RuntimeStage') -or $PSBoundParameters.ContainsKey('LegacyCore'))) {
    throw "Choose either -BuildRuntime or prebuilt runtime paths"
}
# 旧目录可能含用户的工程、私有 FNE 或备份，不能递归清空。
$obsolete = @('ert','easycl.exe','static_lib','lib\x64','lib_x64','lib\win64','lib\android',
              'static_lib_x64','static_lib_linux_x64','sysroot\linux-x64-glibc\libc.a',
              'sysroot\linux-x64-glibc\libkrnln_static.a','lib\win32\krnln.fne','libs\krnln')
if ($WithoutMigration) { $obsolete += 'ToBeDel','easy_migrate.exe' }
if ($WithoutLinuxIde) { $obsolete += 'EasyLens','libalgui.so' }
if (!$WithoutMigration -and (Test-Path -LiteralPath "$BinDir\ToBeDel")) {
    $other = Get-ChildItem -LiteralPath "$BinDir\ToBeDel" -Force | Where-Object Name -ne 'krnln.fne'
    if ($other) { throw 'ToBeDel 只需要 krnln.fne。请将其他旧文件移出发行目录后再同步。' }
}
foreach ($path in $obsolete) {
    if (Test-Path -LiteralPath "$BinDir\$path") {
        throw "目标目录含旧文件或不同发行配置 $path，请备份后使用空目录。"
    }
}
if ($LinuxIdeStage) {
    foreach ($file in 'EasyLens','libalgui.so') {
        if (!(Test-Path -LiteralPath (Join-Path $LinuxIdeStage $file) -PathType Leaf)) {
            throw "Linux IDE 暂存目录缺少 $file"
        }
    }
}

function Find-VsInstall {
    if ($env:VSINSTALLDIR -and (Test-Path (Join-Path $env:VSINSTALLDIR 'Common7\Tools\VsDevCmd.bat'))) { return $env:VSINSTALLDIR }
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (Test-Path $vswhere) {
        $vs = & $vswhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
        if ($vs) { return $vs }
    }
    throw '请安装 Visual Studio C++ 桌面开发工具，或从 VS 开发者命令行运行。'
}

$script:cleanedBuildDirs = @{}
function Build-CMakeTarget($project, $directory, $arch, $target) {
    $env:EASY_BUILD_VS = Join-Path (Find-VsInstall) 'Common7\Tools\VsDevCmd.bat'
    $env:EASY_BUILD_SOURCE = if ([IO.Path]::IsPathRooted($project)) { $project } else { Join-Path $repoRoot $project }
    $env:EASY_BUILD_DIR = Join-Path $env:EASY_BUILD_SOURCE $directory
    $normBuildDir = [IO.Path]::GetFullPath($env:EASY_BUILD_DIR)
    $dirKey = $normBuildDir.ToLowerInvariant()
    if ($Clean -and -not $script:cleanedBuildDirs.ContainsKey($dirKey)) {
        if (Test-Path -LiteralPath $normBuildDir) {
            Write-Host "[sync-bin] -Clean: 清理构建目录 $normBuildDir"
            Remove-Item -LiteralPath $normBuildDir -Recurse -Force
        }
        $script:cleanedBuildDirs[$dirKey] = $true
    } elseif (Test-Path -LiteralPath (Join-Path $normBuildDir 'CMakeFiles\rules.ninja')) {
        # 防御 CP936/UTF-8 msvc_deps_prefix 编码错配导致 Ninja 静默忽略全部头文件依赖（v0.0.30 根因）
        $rulesPath = Join-Path $normBuildDir 'CMakeFiles\rules.ninja'
        $strictUtf8 = New-Object Text.UTF8Encoding($false, $true)
        $rulesUtf8Ok = $true
        try {
            [void]$strictUtf8.GetString([IO.File]::ReadAllBytes($rulesPath))
        } catch {
            $rulesUtf8Ok = $false
        }
        if (-not $rulesUtf8Ok) {
            Write-Warning "[sync-bin] 检测到 $rulesPath 非 UTF-8 编码（疑似 CP936 配置残留），自动清理后全量重配: $normBuildDir"
            Remove-Item -LiteralPath $normBuildDir -Recurse -Force
            $script:cleanedBuildDirs[$dirKey] = $true
        }
    }
    cmd /d /c "call `"%EASY_BUILD_VS%`" -arch=$arch >nul && chcp 65001 >nul && cmake -S `"%EASY_BUILD_SOURCE%`" -B `"%EASY_BUILD_DIR%`" -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build `"%EASY_BUILD_DIR%`" --target $target --parallel 6"
    if ($LASTEXITCODE -ne 0) { throw "$target 构建失败" }
}

function Copy-Artifact([string]$Source, [string]$Relative) {
    if (!(Test-Path -LiteralPath $Source -PathType Leaf)) { throw "Missing release input: $Source" }
    $dest = Join-Path $BinDir $Relative
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest))
    [IO.File]::Copy((Resolve-Path -LiteralPath $Source).Path, $dest, $true)
}

# ---- 可选构建步骤 ----
$javaEdk = "$repoRoot\edk\java"
$androidTool = "$repoRoot\tools\easy_android"
$manager = "$repoRoot\out\setup\easy_toolchain.exe"
$pkgTool = "$repoRoot\out\setup\easy_pkg.exe"
if ($BuildIde -or !(Test-Path -LiteralPath $manager)) {
    Build-CMakeTarget 'tools\setup' '..\..\out\setup' 'amd64' 'easy_toolchain'
}
if ($BuildIde -or !(Test-Path -LiteralPath $pkgTool)) {
    Build-CMakeTarget 'tools\setup' '..\..\out\setup' 'amd64' 'easy_pkg'
}
$javaDemo = "$ThirdrtRoot\android_demo"
$javaQr = "$ThirdrtRoot\android_qr"
$javaMedia = "$ThirdrtRoot\android_media"
$javaProto = "$ThirdrtRoot\android_proto"
if ($BuildJavaEdk -or $BuildIde -or !(Test-Path "$androidTool\out\win64\easy_android.exe") -or !(Test-Path "$androidTool\out\win64\easy_java_edk.exe") -or !(Test-Path "$androidTool\out\linux-x64-glibc\easy_android") -or !(Test-Path "$androidTool\out\linux-x64-glibc\easy_java_edk")) {
    & "$androidTool\build.ps1" -SkipTests
    if ($LASTEXITCODE) { throw 'Native Android tools build failed' }
}
if ($BuildJavaEdk -or !(Test-Path "$javaEdk\out\openeasy-scan.jar") -or !(Test-Path "$javaEdk\out\openeasy-edk.jar")) {
    & python -X utf8 "$javaEdk\build.py"
    if ($LASTEXITCODE) { throw 'Java EDK build failed' }
}
if ($BuildJavaEdk -or !(Test-Path "$javaEdk\proxy\out\win32\java_proxy.fne") -or !(Test-Path "$javaEdk\proxy\out\win64\java_proxy.fne")) {
    & "$javaEdk\proxy\build.ps1"
    if ($LASTEXITCODE) { throw 'Java FNE proxy build failed' }
}
if ($BuildJavaEdk -or !(Test-Path "$javaDemo\out\android_memory.aar") -or !(Test-Path "$javaDemo\out\deps\kotlin-stdlib.jar")) {
    & python -X utf8 "$javaDemo\build.py" --edk "$javaEdk\out\openeasy-edk.jar"
    if ($LASTEXITCODE) { throw 'Kotlin example build failed, check KOTLIN_HOME and Android SDK' }
}
if ($BuildJavaEdk -or !(Test-Path "$javaQr\out\android_qr.aar")) {
    & python -X utf8 "$javaQr\build.py" --edk "$javaEdk\out\openeasy-edk.jar"
    if ($LASTEXITCODE) { throw 'Android QR example build failed' }
}
if ($BuildJavaEdk -or !(Test-Path "$javaProto\out\android_proto.jar")) {
    & python -X utf8 "$javaProto\build.py" --edk "$javaEdk\out\openeasy-edk.jar"
    if ($LASTEXITCODE) { throw 'Android Protobuf example build failed' }
}
if ($BuildEasycl) {
    Build-CMakeTarget 'easycl' 'build-x86' 'x86' 'easycl'
}

if ($BuildIde) {
    Build-CMakeTarget 'ide_algui' 'build-x86' 'x86' 'easy_fne_host32'
    Build-CMakeTarget 'ide_algui' 'build-x64' 'amd64' 'easy_ide_algui easy_libview easy_fne_host64 easy_ide_core_test'
    if (!$WithoutMigration) { Build-CMakeTarget 'tools\easy_migrate' 'build-x86' 'x86' 'easy_migrate' }
}

if ($BuildRuntime) {
    foreach ($target in 'i686-pc-windows-msvc','x86_64-pc-windows-msvc') {
        & "$repoRoot\ert\build.ps1" -Ert -Target $target
        & "$ThirdrtRoot\win32\build.ps1" -Target $target
    }
    & "$repoRoot\ert\build.ps1" -Ert -Target x86_64-unknown-linux-gnu -GlibcSysrootDir $GlibcSysrootDir
    foreach ($target in 'aarch64-linux-android','armv7-linux-androideabi','x86_64-linux-android') {
        & "$repoRoot\ert\build.ps1" -Ert -Target $target
    }
    if (!$WithoutMigration) {
        & "$repoRoot\ert\build.ps1" -Legacy -Target i686-pc-windows-msvc -OutDir (Split-Path -Parent $LegacyCore)
    }
}

if ($BuildMobileTools) {
    $hadRustFlags = Test-Path -LiteralPath 'Env:RUSTFLAGS'
    $prevRustFlags = if ($hadRustFlags) { $env:RUSTFLAGS } else { $null }
    try {
        $env:RUSTFLAGS = '-D warnings'
        foreach ($mobileTool in @(
            @{ Name = 'openeasy-mobilec'; Dir = (Join-Path $repoRoot 'mobile_rt\compiler') },
            @{ Name = 'openeasy-bindgen'; Dir = (Join-Path $repoRoot 'mobile_rt\bindgen') }
        )) {
            $manifest = Join-Path $mobileTool.Dir 'Cargo.toml'
            if (!(Test-Path -LiteralPath $manifest -PathType Leaf)) {
                throw "Missing Cargo.toml for $($mobileTool.Name): $manifest"
            }
            Push-Location -LiteralPath $mobileTool.Dir
            try {
                Write-Host "[sync-bin] 构建 $($mobileTool.Name) (release)..."
                & cargo build --release
                if ($LASTEXITCODE) { throw "$($mobileTool.Name) release build failed" }
            } finally {
                Pop-Location
            }
        }
    } finally {
        if ($hadRustFlags) {
            $env:RUSTFLAGS = $prevRustFlags
        } else {
            Remove-Item -LiteralPath 'Env:RUSTFLAGS' -ErrorAction SilentlyContinue
        }
    }
}

$ideOut = if ($IdeStage) { (Resolve-Path -LiteralPath $IdeStage).Path } else { "$repoRoot\ide_algui\build-x64" }
foreach ($oldIde in 'easy_ide_algui.exe','easy_ide_algui') {
    $staleIde = Join-Path $BinDir $oldIde
    if (Test-Path -LiteralPath $staleIde -PathType Leaf) { Remove-Item -LiteralPath $staleIde -Force }
}
foreach ($file in 'EasyLens.exe','easy_fne_host64.exe') {
    Copy-Artifact "$ideOut\$file" $file
}
if (Test-Path -LiteralPath "$ideOut\icudtl.dat" -PathType Leaf) {
    Copy-Artifact "$ideOut\icudtl.dat" 'icudtl.dat'
} elseif (Test-Path -LiteralPath (Join-Path $BinDir 'icudtl.dat') -PathType Leaf) {
    Remove-Item -LiteralPath (Join-Path $BinDir 'icudtl.dat') -Force
}
$libViewSrc = if (Test-Path -LiteralPath "$ideOut\libview\EasyLibView.exe" -PathType Leaf) {
    "$ideOut\libview\EasyLibView.exe"
} else {
    "$ideOut\EasyLibView.exe"
}
Copy-Artifact $libViewSrc 'EasyLibView.exe'
$host32 = if ($IdeStage) { $ideOut } else { "$repoRoot\ide_algui\build-x86" }
Copy-Artifact "$host32\easy_fne_host32.exe" 'easy_fne_host32.exe'
if (!$WithoutMigration) {
    $converter = if ($IdeStage) { $ideOut } else { "$repoRoot\tools\easy_migrate\build-x86" }
    Copy-Artifact "$converter\easy_migrate.exe" 'easy_migrate.exe'
    Copy-Artifact $LegacyCore 'ToBeDel\krnln.fne'
}
foreach ($file in 'easycl.exe','sdkprobe.exe','sdkprobe64.exe') {
    Copy-Artifact "$repoRoot\easycl\build-x86\$file" "easycl\$file"
}
foreach ($bits in 'win32','win64') {
    Copy-Artifact "$RuntimeStage\$bits\ert.fne" "libs\ert\native\$bits\ert.fne"
    Copy-Artifact "$RuntimeStage\$bits\ert_static.lib" "libs\ert\native\$bits\ert_static.lib"
}
foreach ($platform in 'linux-x64-glibc','android-arm64-v8a','android-armeabi-v7a','android-x86_64') {
    Copy-Artifact "$RuntimeStage\$platform\libert_static.a" "libs\ert\native\$platform\libert_static.a"
}

Copy-Artifact "$RuntimeStage\linux-x64-glibc\libeasy_source_debug.a" 'sysroot\linux-x64-glibc\libeasy_source_debug.a'

# Linux x64 glibc 2.28 CRT / libgcc / 共享库与便携 GNU ld 脚本
$glibcCopies = @(
    @{ Sub = 'usr\lib\x86_64-linux-gnu'; Files = @('crt1.o','Scrt1.o','crti.o','crtn.o','libc_nonshared.a') },
    @{ Sub = 'usr\lib\gcc\x86_64-linux-gnu\8'; Files = @('crtbegin.o','crtbeginS.o','crtbeginT.o','crtend.o','crtendS.o','libgcc.a','libgcc_eh.a') },
    @{ Sub = 'lib\x86_64-linux-gnu'; Files = @('ld-linux-x86-64.so.2','libc.so.6','libdl.so.2','libgcc_s.so.1','libm.so.6','libmvec.so.1','libpthread.so.0','librt.so.1','libutil.so.1') }
)
$dirSysrootGlibc = Join-Path $BinDir 'sysroot\linux-x64-glibc'
foreach ($grp in $glibcCopies) {
    foreach ($gf in $grp.Files) {
        $src = Join-Path $GlibcSysrootDir (Join-Path $grp.Sub $gf)
        Copy-Artifact $src "sysroot\linux-x64-glibc\$gf"
    }
}
$ldScripts = @{
    'libc.so'       = "/* GNU ld script (glibc 2.28 portable) */`nOUTPUT_FORMAT(elf64-x86-64)`nGROUP ( libc.so.6 libc_nonshared.a AS_NEEDED ( ld-linux-x86-64.so.2 ) )`n"
    'libdl.so'      = "OUTPUT_FORMAT(elf64-x86-64)`nINPUT ( libdl.so.2 )`n"
    'libgcc_s.so'   = "GROUP ( libgcc_s.so.1 -lgcc )`n"
    'libm.so'       = "/* GNU ld script (glibc 2.28 portable) */`nOUTPUT_FORMAT(elf64-x86-64)`nGROUP ( libm.so.6 AS_NEEDED ( libmvec.so.1 ) )`n"
    'libpthread.so' = "OUTPUT_FORMAT(elf64-x86-64)`nINPUT ( libpthread.so.0 )`n"
    'librt.so'      = "OUTPUT_FORMAT(elf64-x86-64)`nINPUT ( librt.so.1 )`n"
}
$utf8NoBom = New-Object Text.UTF8Encoding $false
foreach ($kv in $ldScripts.GetEnumerator()) {
    [IO.File]::WriteAllText((Join-Path $dirSysrootGlibc $kv.Key), $kv.Value, $utf8NoBom)
}

if ($BuildLinuxIde) {
    $LinuxIdeStage = Join-Path $repoRoot 'ide_algui\out\linux-x64-glibc'
    $buildScript = wsl.exe --exec wslpath -a "$scriptDir\build-linux-ide.sh"
    $out = wsl.exe --exec wslpath -a "$LinuxIdeStage"
    $lib = wsl.exe --exec wslpath -a "$dirSysrootGlibc"
    $ertStatic = wsl.exe --exec wslpath -a (Join-Path $BinDir 'libs\ert\native\linux-x64-glibc\libert_static.a')
    if (!$buildScript -or !$out -or !$lib -or !$ertStatic) { throw 'WSL path translation failed' }
    & wsl.exe --exec env "EASY_IDE_ERT_STATIC=$ertStatic" bash $buildScript $out $lib
    if ($LASTEXITCODE) { throw "Linux IDE build failed" }
}

# 可选 Linux 桌面 IDE
if ($LinuxIdeStage -and (Test-Path -LiteralPath $LinuxIdeStage)) {
    foreach ($lf in 'EasyLens', 'libalgui.so') {
        Copy-Artifact "$LinuxIdeStage\$lf" $lf
    }
}

# 可选构建支持库
if ($BuildThirdrt) {
    $env:EASY_BUILD_VS = Join-Path (Find-VsInstall) 'Common7\Tools\VsDevCmd.bat'
    foreach ($bits in 'x86','x64') {
        $arch = if ($bits -eq 'x86') { 'x86' } else { 'amd64' }
        foreach ($provider in 'algui','algui_gauge') {
            Build-CMakeTarget "$ThirdrtRoot\$provider" "build-$bits" $arch "${provider}_static ${provider}_fne"
        }
    }
    $env:EASY_THIRD_SCRIPT = Join-Path $scriptDir 'build-thirdrt.ps1'
    $env:EASY_THIRD_ROOT = $ThirdrtRoot
    $env:EASY_THIRD_CRT = $dirSysrootGlibc
    foreach ($platform in 'win32','win64','linux-x64-glibc') {
        $arch = if ($platform -eq 'win32') { 'x86' } else { 'amd64' }
        cmd /d /c "call `"%EASY_BUILD_VS%`" -arch=$arch >nul && chcp 65001 >nul && powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"%EASY_THIRD_SCRIPT%`" -Platform $platform -Root `"%EASY_THIRD_ROOT%`" -LinuxLibDir `"%EASY_THIRD_CRT%`""
        if ($LASTEXITCODE) { throw "thirdrt build failed ($platform)" }
    }
}

if ($BuildThirdrt -or $BuildAndroidLibraries) {
    & "$scriptDir\build-thirdrt.ps1" -Platform android -Root $ThirdrtRoot -Ndk $Ndk
}

# Stage 库按发行清单选取，不能遍历复制目录里的旧核心、测试器或导入库。
foreach ($bits in 'win32','win64') {
    $build = if ($bits -eq 'win32') { 'build-x86' } else { 'build-x64' }
    foreach ($lib in @('win32','algui','algui_gauge') + $thirdrt.windows) {
        if ($ThirdrtStage) {
            $canonicalNative = "$ThirdrtStage\libs\$lib\native\$bits"
            if (Test-Path -LiteralPath $canonicalNative -PathType Container) {
                $fne = $canonicalNative
                $static = $canonicalNative
            } else {
                $fne = "$ThirdrtStage\lib\$bits"
                $static = "$ThirdrtStage\static_lib\$bits"
            }
        } else {
            $fne = if ($lib -in 'algui','algui_gauge') {
                "$ThirdrtRoot\$lib\$build"
            } elseif ($lib -in $thirdrt.ert_windows_extensions) {
                "$ThirdrtRoot\$lib\out\ert\$bits"
            } else { "$ThirdrtRoot\$lib\out\$bits" }
            $static = $fne
        }
        Copy-Artifact "$fne\$lib.fne" "libs\$lib\native\$bits\$lib.fne"
        Copy-Artifact "$static\${lib}_static.lib" "libs\$lib\native\$bits\${lib}_static.lib"
        if ($lib -eq 'win32') {
            Copy-Artifact "$static\win32_static.res" "libs\win32\native\$bits\win32_static.res"
        }
    }
}
foreach ($platform in 'linux-x64-glibc','android-arm64-v8a','android-armeabi-v7a','android-x86_64') {
    $libraries = if ($platform -eq 'linux-x64-glibc') { $thirdrt.linux } else { $thirdrt.android }
    foreach ($lib in @('algui') + $libraries) {
        if ($ThirdrtStage) {
            $canonicalNative = "$ThirdrtStage\libs\$lib\native\$platform"
            $source = if (Test-Path -LiteralPath $canonicalNative -PathType Container) {
                $canonicalNative
            } else {
                "$ThirdrtStage\static_lib\$platform"
            }
        } else {
            $source = "$ThirdrtRoot\$lib\out\$platform"
        }
        $archive = "$source\lib${lib}_static.a"
        if ($platform -eq 'android-armeabi-v7a' -and $lib -eq 'algui' -and !(Test-Path -LiteralPath $archive -PathType Leaf)) {
            continue
        }
        Copy-Artifact $archive "libs\$lib\native\$platform\lib${lib}_static.a"
    }
}
if ($ThirdrtStage) {
    $canonicalSysroot = "$ThirdrtStage\sysroot\linux-x64-glibc"
    $guiLinux = if (Test-Path -LiteralPath $canonicalSysroot -PathType Container) {
        $canonicalSysroot
    } else {
        "$ThirdrtStage\static_lib\linux-x64-glibc"
    }
} else {
    $guiLinux = "$ThirdrtRoot\algui\out\linux-x64-glibc"
}
foreach ($file in 'libstdc++.a','libX11.so','libxcb.so','libfontconfig.so','libfreetype.so') {
    Copy-Artifact "$guiLinux\$file" "sysroot\linux-x64-glibc\$file"
}
# Native libraries use the same content-addressed dependency record as Java EDK.
# Only referenced libraries contribute permissions, without loading a Java bridge.
foreach ($lib in $thirdrt.android) {
    $permissions = @($thirdrt.android_permissions.PSObject.Properties |
        Where-Object { $lib -in $_.Value } | ForEach-Object { $_.Name } | Sort-Object)
    if (!$permissions.Count) { continue }
    if ($lib -notmatch '^[A-Za-z_][A-Za-z0-9_]*$') { throw "Invalid Android provider: $lib" }
    $dir = "$BinDir\libs\$lib\android"
    if (Test-Path -LiteralPath "$dir\library.jar") { throw "Android library name conflict: $lib" }
    [void][IO.Directory]::CreateDirectory($dir)
    $data = [ordered]@{ format = 1; id = $lib; permissions = $permissions; files = @{} }
    $utf8 = [Text.UTF8Encoding]::new($false)
    [IO.File]::WriteAllText("$dir\manifest.json", ($data | ConvertTo-Json -Compress), $utf8)
    $hash = (Get-FileHash -LiteralPath "$dir\manifest.json").Hash.ToLowerInvariant()
    $record = '__attribute__((used,retain,section(".openeasy.java"),aligned(1)))' +
        ' static const char package_identity[] = "' + $lib + ':' + $hash + '";'
    [IO.File]::WriteAllText("$dir\native.cpp", $record, $utf8)
}

$examplesBinDir = Join-Path $BinDir 'examples'
if (Test-Path -LiteralPath $examplesBinDir -PathType Container) {
    Get-ChildItem -LiteralPath $examplesBinDir -Force | ForEach-Object {
        Remove-Item -LiteralPath $_.FullName -Recurse -Force
    }
}
$exampleNames = @{}
if ($thirdrt.examples) {
    foreach ($sample in $thirdrt.examples.PSObject.Properties) {
        $name = $sample.Value
        if (!$name -or [IO.Path]::GetFileName($name) -ne $name -or $exampleNames.ContainsKey($name)) {
            throw "Invalid or duplicate example filename: $name"
        }
        $exampleNames[$name] = $true
        Copy-Artifact "$repoRoot\$($sample.Name)" "examples\$name"
    }
}
if ($thirdrt.example_projects) {
    foreach ($sample in $thirdrt.example_projects.PSObject.Properties) {
        $name = $sample.Value
        if (!$name -or [IO.Path]::GetFileName($name) -ne $name -or $exampleNames.ContainsKey($name)) {
            throw "Invalid or duplicate example project filename: $name"
        }
        $exampleNames[$name] = $true
        $projPath = "$repoRoot\$($sample.Name)"
        Copy-Artifact $projPath "examples\$name"
        $projJson = Get-Content -LiteralPath $projPath -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($projJson.sourceDir) {
            $srcRoot = Join-Path ([IO.Path]::GetDirectoryName($projPath)) $projJson.sourceDir
            if (!(Test-Path -LiteralPath $srcRoot -PathType Container)) {
                throw "Missing example project sourceDir: $srcRoot"
            }
            $srcBase = (Resolve-Path -LiteralPath $srcRoot).Path
            Get-ChildItem -LiteralPath $srcBase -Recurse -File | ForEach-Object {
                $rel = $_.FullName.Substring($srcBase.Length).TrimStart('\','/')
                Copy-Artifact $_.FullName "examples\$($projJson.sourceDir)\$rel"
            }
        }
    }
}
if ($thirdrt.example_dirs) {
    foreach ($sample in $thirdrt.example_dirs.PSObject.Properties) {
        $dirName = $sample.Value
        if (!$dirName -or [IO.Path]::GetFileName($dirName) -ne $dirName -or $exampleNames.ContainsKey($dirName)) {
            throw "Invalid or duplicate example dir name: $dirName"
        }
        $exampleNames[$dirName] = $true
        $dirRoot = "$repoRoot\$($sample.Name)"
        if (!(Test-Path -LiteralPath $dirRoot -PathType Container)) {
            throw "Missing example dir: $dirRoot"
        }
        $dirBase = (Resolve-Path -LiteralPath $dirRoot).Path
        Get-ChildItem -LiteralPath $dirBase -Recurse -File | ForEach-Object {
            $rel = $_.FullName.Substring($dirBase.Length).TrimStart('\','/')
            $relNorm = $rel.Replace('\', '/')
            if ($relNorm -match '(^|/)(\.easy|\.openeasy_backup|debug_out|logs|out|out_[^/]+|build|target)(/|$)' -or
                $relNorm -match '\.(bak|exe|pdb|obj|lib|db|sqlite|sqlite3|log|ets)$') {
                return
            }
            Copy-Artifact $_.FullName "examples\$dirName\$rel"
        }
    }
}

$gui = Join-Path $repoRoot 'ide_algui\algui'
Copy-Artifact "$repoRoot\docs\ERT.md" 'ERT.md'
# 易镜内置 AI Agent 知识规范层（AGENTS.md 与 9 套核心 SKILL.md，随易镜 IDE 内置分发）
Copy-Artifact "$repoRoot\tools\ai\AGENTS.md" 'ai\AGENTS.md'
foreach ($oldSkill in 'e26-modern-syntax','e26-attributes','e26-backend-concurrency') {
    $staleSkillDir = Join-Path $BinDir "ai\skills\$oldSkill"
    if (Test-Path -LiteralPath $staleSkillDir -PathType Container) { Remove-Item -LiteralPath $staleSkillDir -Recurse -Force }
}
foreach ($skill in 'algui-ui-design','win32-classic-ui','ert-core-api','compile-self-fix','easy-modern-syntax','easy-attributes','easy-backend-concurrency','git-package-publish','openeasy-mcp-cli') {
    $skillSrc = "$repoRoot\tools\ai\skills\$skill\SKILL.md"
    if (!(Test-Path -LiteralPath $skillSrc -PathType Leaf) -and $skill.StartsWith('easy-')) {
        $legacySkill = 'e26-' + $skill.Substring(5)
        $skillSrc = "$repoRoot\tools\ai\skills\$legacySkill\SKILL.md"
    }
    Copy-Artifact $skillSrc "ai\skills\$skill\SKILL.md"
}
# 清理早期随包分发的 Python 脚本，统一替换为原生 Windows EXE 与 Linux x64 ELF（无 Python 依赖）。
foreach ($oldPy in 'tools\package-android.py','tools\java_libraries.py','tools\android_aar.py',
                   'tools\android_gradle.py','tools\android_project.py','tools\android_adb.py',
                   'tools\android-host\package_apk.py','tools\java-edk\install.py',
                   'tools\java-edk\bridge\generate.py','tools\java-edk\maven\resolve.py',
                   'tools\java-edk\example\build.py','tools\java-edk\qr-example\build.py',
                   'tools\java-edk\proto-example\build.py') {
    $stale = Join-Path $BinDir $oldPy
    if (Test-Path -LiteralPath $stale -PathType Leaf) { Remove-Item -LiteralPath $stale -Force }
}
Copy-Artifact $manager 'tools\easy_toolchain.exe'
Copy-Artifact $pkgTool 'tools\easy_pkg.exe'
$llvmOut = Join-Path $BinDir 'tools\llvm\bin'
$llvmParams = @{ OutDir = $llvmOut }
if (![string]::IsNullOrWhiteSpace($LlvmBin)) { $llvmParams['LlvmBin'] = $LlvmBin }
& "$scriptDir\pack-slim-llvm.ps1" @llvmParams
foreach ($dupLlvm in 'clang-cl.exe','clang++.exe','lld-link.exe','ld.lld.exe') {
    $stale = Join-Path $llvmOut $dupLlvm
    if (Test-Path -LiteralPath $stale -PathType Leaf) { Remove-Item -LiteralPath $stale -Force }
}
Copy-Artifact "$androidTool\out\win64\easy_android.exe" 'tools\easy_android.exe'
Copy-Artifact "$androidTool\out\linux-x64-glibc\easy_android" 'tools\easy_android'
Copy-Artifact "$repoRoot\ert\source_debug\runtime.cpp" 'tools\source_debug\runtime.cpp'
foreach ($header in 'source_debug_wire.hpp','source_debug_values.hpp') {
    Copy-Artifact "$repoRoot\edk\include\edk\$header" "tools\source_debug\$header"
}
foreach ($file in 'gradle\build.gradle','gradle\gradle-wrapper.jar','gradle\gradle-wrapper.properties') {
    Copy-Artifact "$scriptDir\$file" "tools\$file"
}
Copy-Artifact "$repoRoot\edk\include\edk\abi.hpp" 'tools\java-edk\include\edk\abi.hpp'
& python -X utf8 "$javaEdk\prepare_tools.py" "$BinDir\tools\java-edk"
if ($LASTEXITCODE) { throw 'Maven or Android Manifest Merger setup failed' }
Copy-Artifact "$androidTool\out\win64\easy_java_edk.exe" 'tools\java-edk\easy_java_edk.exe'
Copy-Artifact "$androidTool\out\linux-x64-glibc\easy_java_edk" 'tools\java-edk\easy_java_edk'
foreach ($file in 'build-library.ps1','README.md','JAR导入.md','导出AAR.md','bridge\aar.hpp','bridge\bridge.cpp','bridge\bridge.hpp','bridge\EasyAndroid.java',
                  'maven\Resolver.java','merger\MergeManifest.java','merger\licenses\Apache-2.0.txt',
                  'merger\licenses\Kotlin-NOTICE.txt','merger\licenses\README.md') {
    Copy-Artifact "$javaEdk\$file" "tools\java-edk\$file"
}
foreach ($file in 'AndroidManifest.xml','res\values\strings.xml',
                  'src\org\alongscode\example\MemoryMonitor.java','src\org\alongscode\example\MemoryReader.kt') {
    Copy-Artifact "$javaDemo\$file" "tools\java-edk\example\$file"
}
foreach ($file in 'AndroidManifest.xml','maven.txt','maven.lock.json','src\org\alongscode\example\QrCode.java') {
    Copy-Artifact "$javaQr\$file" "tools\java-edk\qr-example\$file"
}
foreach ($file in 'AndroidManifest.xml','build.ps1','src\org\alongscode\media\CameraActivity.java',
                  'src\org\alongscode\media\Media.java','src\org\alongscode\media\Photo.java') {
    Copy-Artifact "$javaMedia\$file" "tools\java-edk\media-example\$file"
}
foreach ($file in 'protobuf.gradle','gradle-src\proto\contact.proto','src\org\alongscode\example\ContactCardStore.java','licenses\protobuf\LICENSE') {
    Copy-Artifact "$javaProto\$file" "tools\java-edk\proto-example\$file"
}
foreach ($file in 'openeasy-edk.jar','openeasy-scan.jar') {
    Copy-Artifact "$javaEdk\out\$file" "tools\java-edk\$file"
}
foreach ($bits in 'win32','win64') {
    Copy-Artifact "$javaEdk\proxy\out\$bits\java_proxy.fne" "tools\java-edk\proxy\$bits\java_proxy.fne"
}
& "$BinDir\tools\java-edk\easy_java_edk.exe" "$javaDemo\out\android_memory.aar" --toolchain $BinDir --dep "$javaDemo\out\deps\kotlin-stdlib.jar" --licenses "$javaDemo\out\licenses"
if ($LASTEXITCODE) { throw 'Failed to install the Java/Kotlin example' }
$qrDependency = (Get-Content -LiteralPath "$javaQr\maven.txt" -Encoding UTF8 -Raw).Trim()
& "$BinDir\tools\java-edk\easy_java_edk.exe" "$javaQr\out\android_qr.aar" --toolchain $BinDir --maven $qrDependency --maven-lock "$javaQr\maven.lock.json" --licenses "$javaQr\licenses"
if ($LASTEXITCODE) { throw 'Failed to install the Maven QR example' }
# Build after resolving the shared, pinned ZXing dependencies.
if ($BuildJavaEdk -or !(Test-Path "$javaMedia\out\android_media.aar")) {
    & "$javaMedia\build.ps1"
    if ($LASTEXITCODE) { throw 'Android media example build failed' }
}
& "$BinDir\tools\java-edk\easy_java_edk.exe" "$javaMedia\out\android_media.aar" --toolchain $BinDir --maven $qrDependency --maven-lock "$javaQr\maven.lock.json" --licenses "$javaQr\licenses"
if ($LASTEXITCODE) { throw 'Failed to install the Android media example' }
& "$BinDir\tools\java-edk\easy_java_edk.exe" "$javaProto\out\android_proto.jar" --toolchain $BinDir --licenses "$javaProto\licenses" --gradle-script "$javaProto\protobuf.gradle" --gradle-sources "$javaProto\gradle-src"
if ($LASTEXITCODE) { throw 'Failed to install the Protobuf example' }
foreach ($name in $thirdrt.android_java) {
    $src = "$ThirdrtRoot\$name"
    Copy-Artifact "$src\README.md" "tools\java-edk\libraries\$name.md"
    $aar = "$src\out\$name.aar"
    $inputs = @(Get-Item -LiteralPath "$src\AndroidManifest.xml","$javaEdk\build-library.ps1","$javaEdk\bridge\EasyAndroid.java","$javaEdk\out\openeasy-edk.jar")
    $inputs += Get-ChildItem -LiteralPath "$src\src" -File -Filter *.java -Recurse
    if ($BuildJavaEdk -or !(Test-Path -LiteralPath $aar) -or
        ($inputs | Where-Object { $_.LastWriteTimeUtc -gt (Get-Item -LiteralPath $aar).LastWriteTimeUtc })) {
        & "$javaEdk\build-library.ps1" -Source $src -Name $name -MinCompileSdk 35
    }
    & "$BinDir\tools\java-edk\easy_java_edk.exe" $aar --toolchain $BinDir
    if ($LASTEXITCODE) { throw "Failed to install $name" }
}
foreach ($file in 'AndroidManifest.xml','MainActivity.java') {
    Copy-Artifact "$gui\examples\mobile\android\$file" "tools\android-host\$file"
}

# 同步移动原生工具链（实验性）：openeasy-mobilec / openeasy-bindgen / spec / sdk / MiniERT .so
$mobileRoot = Join-Path $repoRoot 'mobile_rt'
foreach ($mobileBin in @(
    @{ Name = 'openeasy-mobilec.exe'; CrateDir = (Join-Path $mobileRoot 'compiler') },
    @{ Name = 'openeasy-bindgen.exe'; CrateDir = (Join-Path $mobileRoot 'bindgen') }
)) {
    $releaseExe = Join-Path $mobileBin.CrateDir "target\release\$($mobileBin.Name)"
    $debugExe = Join-Path $mobileBin.CrateDir "target\debug\$($mobileBin.Name)"
    $cargoReleaseExe = if ($env:CARGO_TARGET_DIR) { Join-Path $env:CARGO_TARGET_DIR "release\$($mobileBin.Name)" } else { $null }
    $cargoDebugExe = if ($env:CARGO_TARGET_DIR) { Join-Path $env:CARGO_TARGET_DIR "debug\$($mobileBin.Name)" } else { $null }
    $selectedExe = $null
    if (Test-Path -LiteralPath $releaseExe -PathType Leaf) {
        $selectedExe = $releaseExe
    } elseif ($cargoReleaseExe -and (Test-Path -LiteralPath $cargoReleaseExe -PathType Leaf)) {
        $selectedExe = $cargoReleaseExe
    } elseif (-not $BuildMobileTools -and (Test-Path -LiteralPath $debugExe -PathType Leaf)) {
        $selectedExe = $debugExe
    } elseif (-not $BuildMobileTools -and $cargoDebugExe -and (Test-Path -LiteralPath $cargoDebugExe -PathType Leaf)) {
        $selectedExe = $cargoDebugExe
    }
    if ($selectedExe) {
        Copy-Artifact $selectedExe "tools\$($mobileBin.Name)"
    } elseif ($BuildMobileTools) {
        throw "Missing built mobile tool binary: $releaseExe"
    } else {
        Write-Warning "[sync-bin] 未找到 $($mobileBin.Name)，跳过复制（传入 -BuildMobileTools 可自动构建 release 版本）"
    }
}
$mobileSpecDir = Join-Path $mobileRoot 'spec'
if (Test-Path -LiteralPath $mobileSpecDir -PathType Container) {
    foreach ($specFile in (Get-ChildItem -LiteralPath $mobileSpecDir -File -Filter '*.json')) {
        Copy-Artifact $specFile.FullName "mobile_rt\spec\$($specFile.Name)"
    }
    $dslGrammar = Join-Path $mobileSpecDir 'mobile_dsl_grammar.md'
    if (Test-Path -LiteralPath $dslGrammar -PathType Leaf) {
        Copy-Artifact $dslGrammar 'mobile_rt\spec\mobile_dsl_grammar.md'
    }
} elseif ($BuildMobileTools) {
    throw "Missing mobile spec directory: $mobileSpecDir"
}
$mobileSdkDir = Join-Path $mobileRoot 'sdk'
if (Test-Path -LiteralPath $mobileSdkDir -PathType Container) {
    $sdkBase = (Resolve-Path -LiteralPath $mobileSdkDir).Path
    Get-ChildItem -LiteralPath $sdkBase -Recurse -File | ForEach-Object {
        $rel = $_.FullName.Substring($sdkBase.Length).TrimStart('\', '/')
        $relNorm = $rel.Replace('\', '/')
        if ($relNorm -match '(^|/)(target|out|build|\.git|\.easy|\.openeasy_backup)(/|$)') {
            return
        }
        Copy-Artifact $_.FullName "mobile_rt\sdk\$rel"
    }
} elseif ($BuildMobileTools) {
    throw "Missing mobile sdk directory: $mobileSdkDir"
}
foreach ($abi in 'arm64-v8a','x86_64') {
    $miniertSo = Join-Path $mobileRoot "miniert\out\android\$abi\libopeneasy_miniert.so"
    if (Test-Path -LiteralPath $miniertSo -PathType Leaf) {
        Copy-Artifact $miniertSo "mobile_rt\native\android\$abi\libopeneasy_miniert.so"
    }
}

Copy-Artifact "$RuntimeStage\win32\LICENSE-yyjson.txt" 'licenses\LICENSE-yyjson.txt'
Copy-Artifact "$ThirdrtRoot\iconv\vendor\libiconv\COPYING.LIB" 'licenses\LICENSE-libiconv.txt'
foreach ($dep in 'libtorrent','openssl','boost') {
    Copy-Artifact "$ThirdrtRoot\btdownload\licenses\$dep.txt" "licenses\LICENSE-$dep.txt"
}
Copy-Artifact "$repoRoot\CHANGELOG.md" 'CHANGELOG.md'
Copy-Artifact "$repoRoot\tools\toolchain\LICENSE-llvm.txt" 'licenses\LICENSE-llvm.txt'
Copy-Artifact "$gui\LICENSE" 'licenses\AlGUI\LICENSE'
$notices = "$gui\third_party\NOTICES.md"
Copy-Artifact $notices 'licenses\AlGUI\third_party\NOTICES.md'
$links = [regex]::Matches([IO.File]::ReadAllText($notices), '\]\(([^)]+)\)')
foreach ($link in ($links | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)) {
    if ($link.Contains(':')) { continue }
    if ($link -match '(^/|\\|\.\.)') { throw "Invalid notice path: $link" }
    Copy-Artifact "$gui\third_party\$link" "licenses\AlGUI\third_party\$link"
}

# 同步各支持库配套技能文档 libs/<name>/SKILL.md（随组件更新包与 easy_pkg 一并分发）
if (Test-Path -LiteralPath "$repoRoot\ert\SKILL.md" -PathType Leaf) {
    Copy-Artifact "$repoRoot\ert\SKILL.md" 'libs\ert\SKILL.md'
}
foreach ($libDir in (Get-ChildItem -LiteralPath $ThirdrtRoot -Directory)) {
    $skillFile = Join-Path $libDir.FullName 'SKILL.md'
    $binLibDir = Join-Path $BinDir ("libs\" + $libDir.Name)
    if ((Test-Path -LiteralPath $skillFile -PathType Leaf) -and (Test-Path -LiteralPath $binLibDir -PathType Container)) {
        Copy-Artifact $skillFile ("libs\" + $libDir.Name + "\SKILL.md")
    }
}

# 生成所有支持库的 EDK v2 离线元数据清单 libs/<name>/lib.meta.json
if ([string]::IsNullOrWhiteSpace($ScaffoldX86)) {
    $ScaffoldX86 = Join-Path $repoRoot 'edk\tools\fne-scaffold\build-x86\fne-scaffold.exe'
}
if ([string]::IsNullOrWhiteSpace($ScaffoldX64)) {
    $ScaffoldX64 = Join-Path $repoRoot 'edk\tools\fne-scaffold\build-x64\fne-scaffold.exe'
}
if ((Test-Path -LiteralPath $ScaffoldX86 -PathType Leaf) -and (Test-Path -LiteralPath $ScaffoldX64 -PathType Leaf)) {
    & python -X utf8 "$scriptDir\export_lib_meta.py" $BinDir --scaffold-x86 $ScaffoldX86 --scaffold-x64 $ScaffoldX64
    if ($LASTEXITCODE) { throw "lib.meta.json export failed" }
} else {
    Write-Warning "fne-scaffold.exe not found at $ScaffoldX86 / $ScaffoldX64; skipping lib.meta.json export"
}

if ($ValidateRelease) {
    $options = @('--write-manifest')
    if ($WithoutMigration) { $options += '--without-migration' }
    & python -X utf8 "$scriptDir\verify_release.py" $BinDir @options
    if ($LASTEXITCODE) { throw "Release verification failed" }
}
Write-Host "ERT 已同步至 $BinDir"
