# RegEx 正则表达式支持库

基于内嵌 PCRE2 的跨平台正则表达式支持库，支持 Windows x86/x64、Linux x64 与 Android。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
