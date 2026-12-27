# winworkspace Windows 工作区支持库

纯 Win32 实现的多文档客户区（MDI）、停靠面板、停靠管理器与可浮动自绘菜单条支持库，仅支持 Windows x86/x64。

示例见 `examples/winworkspace_demo.e`（另见纯易语言原版 IDE 工作台工程 `原版易语言IDE工作台.eproj`）。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
