# btdownload（BT 下载支持库）

C++/EDK + libtorrent 2.0.16（Boost 1.86 + OpenSSL 3.5.10）实现，保留原版 GUID、8 个类型与 28 个命令槽，兼容旧 `EECLBTHANDER` 断点格式（关闭 DHT/PEX/LSD，仅支持 v1 种子）。日志回调在工作线程触发，首参须为平台整数型。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64|linux-x64-glibc> -Libraries btdownload`（`dependencies.cmake` 可通过 `Boost_INCLUDE_DIR`/`OPENSSL_ROOT_DIR`/`FETCHCONTENT_SOURCE_DIR_LT` 复用本地依赖）。
