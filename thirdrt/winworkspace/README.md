# winworkspace Windows 工作区支持库

纯 Win32 实现的多文档客户区（MDI）、停靠面板、停靠管理器与可浮动自绘菜单条支持库，仅支持 Windows x86/x64。

示例见 `examples/winworkspace_demo.e` 与 `examples/winworkspace_ide.e`（工作台例程编译后按 GBK 格式读写原版 17 段 `.e` 工程）。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
