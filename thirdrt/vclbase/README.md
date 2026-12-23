# vclbase VCLBase 支持库

VCLBase 18 个组件的 Win32 EDK 实现，依赖同级 `win32_units`。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
