# shellEx 扩展功能支持库一

基于 Win32 公共控件与窗口子类的提示框、文件拖放、热键与回调指针支持库，保留原版 GUID 与 14 个命令槽，仅支持 Windows x86/x64。

```powershell
cmake -S . -B out/win64 -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build out/win64 --target edk_dynamic edk_static
```
