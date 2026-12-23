# HtmlView 超文本浏览框

基于 Microsoft WebView2 的超文本浏览框支持库，沿用原版 GUID、13 个命令槽和 10 个事件（`取浏览器对象`/`取文档对象` 已废弃）。依赖同级 `win32_units`，CMake 默认自动下载 WebView2 SDK（也可用 `-DWEBVIEW2_SDK_ROOT=...` 指定）。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
