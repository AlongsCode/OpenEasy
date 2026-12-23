# twain 数码设备支持库

基于 TWAIN DSM 与 Video for Windows / WIC 的扫描与视频采集支持库，依赖同级 `win32_units`，使用独立 GUID `064F904F7E3042C7AB1F506C05BA5A11`（与 `EVectorAFrame` 区分），仅支持 Windows x86/x64。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
