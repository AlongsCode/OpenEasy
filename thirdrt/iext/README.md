# iext 扩展界面支持库一

超级列表框、树型框、状态条、工具条与透明标签的 Win32 EDK 实现，同时作为 ERT Windows 扩展提供者（`-DEASY_SUPPORT_ERT=ON`）。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```

基础验证目标：`list_view_basic_test`、`paint_basic_test`（`EXCLUDE_FROM_ALL`）。
