@echo off
setlocal
if not defined OUT_DIR exit /b 1
if not exist "%OUT_DIR%" mkdir "%OUT_DIR%"
if /i "%VSCMD_ARG_TGT_ARCH%"=="%~1" goto compile
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" exit /b 1
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%i"
if not defined VSROOT exit /b 1
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=%~1
if errorlevel 1 exit /b 1
:compile
set "CFLAGS=/nologo /c /TC /std:c11 /O2 /utf-8 %~2 /I"..\easycl\third_party\yyjson" /I"src\runtime\json" /FI"yyjson_ert_prefix.h""
cl %CFLAGS% /Fo"%OUT_DIR%\yyjson.obj" "..\easycl\third_party\yyjson\yyjson.c"
if errorlevel 1 exit /b 1
cl %CFLAGS% /Fo"%OUT_DIR%\yyjson_bridge.obj" "src\runtime\json\yyjson_bridge.c"
if errorlevel 1 exit /b 1
lib /nologo /out:"%OUT_DIR%\krnln_native.lib" "%OUT_DIR%\yyjson.obj" "%OUT_DIR%\yyjson_bridge.obj"
exit /b %errorlevel%
