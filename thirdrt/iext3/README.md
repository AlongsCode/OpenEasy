# iext3 扩展界面支持库三

卷帘式菜单与高级选择夹的 Win32 EDK 实现，保留原版 111 个命令槽及属性存档格式。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
