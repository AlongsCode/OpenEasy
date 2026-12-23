# EThread（多线程支持库）

C++/EDK 实现，保留线程创建/等待/关闭及互斥锁共 8 个命令（x86 保留 `SDT_INT` 句柄兼容）。支持 Win32/Win64/Linux x64/Android。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64|linux-x64-glibc|android> -Libraries EThread`
