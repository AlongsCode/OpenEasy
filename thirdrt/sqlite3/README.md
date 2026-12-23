# sqlite3 数据库支持库

基于内嵌 SQLite 3.54.1（`third_party/sqlite3/`，启用 FTS5/RTREE/MATH）的跨平台支持库，支持 Windows x86/x64、Linux x64 与 Android。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
