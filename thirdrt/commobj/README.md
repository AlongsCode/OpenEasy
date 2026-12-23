# commobj（公用对象支持库）

C++/EDK 实现 `快速文本对象` 与 `快速字节集对象`，保留原版类型与命令槽，86 个保留槽合并于 `commands/edk_commobj_cmd_reserved.cpp`。支持 Win32/Win64/Linux x64/Android。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64|linux-x64-glibc|android> -Libraries commobj`
