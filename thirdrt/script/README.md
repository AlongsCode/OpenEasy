# script 脚本语言支持组件

基于 Windows Active Scripting（JScript / VBScript）的脚本组件，依赖同级 `win32_units`，保留原版 GUID 与 4 条命令，仅支持 Windows x86/x64。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
