# spec 特殊功能支持库

跨平台内存读写、调试输出、文本格式化、延迟与硬件特征辅助支持库，支持 Windows x86/x64、Linux x64 与 Android。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
