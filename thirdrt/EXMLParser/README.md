# EXMLParser（XML 解析支持库）

基于内联 pugixml v1.16 的 C++/EDK 实现，保留原版类型与 35 个有效命令，6 个保留槽合并于 `commands/edk_EXMLParser_cmd_reserved.cpp`。支持 Win32/Win64/Linux x64/Android。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64|linux-x64-glibc|android> -Libraries EXMLParser`
