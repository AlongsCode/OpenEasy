param()
$ErrorActionPreference = 'Stop'

$vs = $env:VSINSTALLDIR
if (-not $vs) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $vs = & $vswhere -latest -prerelease -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
}
if (-not $vs) { throw 'Visual Studio C++ tools not found' }
$dev = Join-Path $vs 'Common7\Tools\VsDevCmd.bat'
foreach ($target in 'win32', 'win64') {
    $arch = if ($target -eq 'win32') { 'x86' } else { 'x64' }
    $dir = Join-Path $PSScriptRoot "build-$target"
    $out = Join-Path $PSScriptRoot "out\$target"
    cmd /d /c "call `"$dev`" -arch=$arch >nul && chcp 65001 >nul && cmake -S `"$PSScriptRoot`" -B `"$dir`" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON && cmake --build `"$dir`" && ctest --test-dir `"$dir`" --output-on-failure"
    if ($LASTEXITCODE -ne 0) { throw "Java EDK metadata proxy build failed ($target)" }
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    Copy-Item -LiteralPath "$dir\java_proxy.fne" -Destination $out -Force
}
