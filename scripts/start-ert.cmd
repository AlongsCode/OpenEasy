@echo off
setlocal
if not defined ANDROID_NDK_HOME if exist "%~dp0..\android-ndk-r27d\source.properties" set "ANDROID_NDK_HOME=%~dp0..\android-ndk-r27d"
if not defined ANDROID_HOME if not defined ANDROID_SDK_ROOT if exist "%LOCALAPPDATA%\Android\Sdk\platform-tools\adb.exe" set "ANDROID_HOME=%LOCALAPPDATA%\Android\Sdk"
start "" /D "%~dp0" "%~dp0EasyLens.exe"
