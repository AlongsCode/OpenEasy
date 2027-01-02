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
set "CXXFLAGS=/nologo /c /TP /std:c++20 /O2 /EHsc /utf-8 /W4 /DNOMINMAX /DWIN32_LEAN_AND_MEAN %~2 /I"native\com_variant""
cl %CXXFLAGS% /Fo"%OUT_DIR%\variant_impl.obj" "native\com_variant\variant_impl.cpp"
if errorlevel 1 exit /b 1
cl %CXXFLAGS% /Fo"%OUT_DIR%\variant_host.obj" "native\com_variant\variant_host.cpp"
if errorlevel 1 exit /b 1
cl %CXXFLAGS% /Fo"%OUT_DIR%\variant_safearray.obj" "native\com_variant\variant_safearray.cpp"
if errorlevel 1 exit /b 1
cl %CXXFLAGS% /Fo"%OUT_DIR%\com_object_impl.obj" "native\com_variant\com_object_impl.cpp"
if errorlevel 1 exit /b 1
cl %CXXFLAGS% /Fo"%OUT_DIR%\com_object_media.obj" "native\com_variant\com_object_media.cpp"
if errorlevel 1 exit /b 1
cl %CXXFLAGS% /Fo"%OUT_DIR%\com_object_marshal.obj" "native\com_variant\com_object_marshal.cpp"
if errorlevel 1 exit /b 1
cl %CXXFLAGS% /Fo"%OUT_DIR%\com_object_dispatch.obj" "native\com_variant\com_object_dispatch.cpp"
if errorlevel 1 exit /b 1
lib /nologo /out:"%OUT_DIR%\krnln_com_variant.lib" "%OUT_DIR%\variant_impl.obj" "%OUT_DIR%\variant_host.obj" "%OUT_DIR%\variant_safearray.obj" "%OUT_DIR%\com_object_impl.obj" "%OUT_DIR%\com_object_media.obj" "%OUT_DIR%\com_object_marshal.obj" "%OUT_DIR%\com_object_dispatch.obj"
exit /b %errorlevel%
