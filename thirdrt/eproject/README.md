# eproject（易工程支持库）

C++/EDK + `eobjparse` 实现，读写 5.9 GBK `.e` 工程文件并调用编译器接口读写程序集源码。`打开易工程` 传空新建 5.9 工程；仅保留原版 17 种段，工程句柄线程绑定，改动需调用 `保存易工程` 落盘。字段详见 [records.md](records.md)。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64> -Libraries eproject`
