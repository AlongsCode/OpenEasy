# Figures 自定义图形支持库

兼容原版 `Figures` 的 Win32 GDI 图形文档支持库，保留库 GUID、组件与命令编号，依赖同级 `win32_units`。

构建（VS x86/x64 开发者命令行）：

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
