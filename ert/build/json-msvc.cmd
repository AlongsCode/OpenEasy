@echo off
setlocal
if /i "%VSCMD_ARG_TGT_ARCH%"=="%~1" goto compile
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" exit /b 1
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT exit /b 1
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=%~1
if errorlevel 1 exit /b 1
:compile
cl /nologo /c /TC /std:c11 /O2 /utf-8 %~2 /I"..\easycl\third_party\yyjson" /Fo"%OUT_DIR%\json.obj" "src\runtime\json\yyjson_bridge.c"
if errorlevel 1 exit /b 1
lib /nologo /out:"%OUT_DIR%\krnln_native.lib" "%OUT_DIR%\json.obj"
exit /b %errorlevel%
