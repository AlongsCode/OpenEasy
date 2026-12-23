# iext5 扩展界面支持库五

气球提示框与简单超文本框的 Win32 EDK 实现，依赖同级 `win32_units`，保留原版 60 个命令槽。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
