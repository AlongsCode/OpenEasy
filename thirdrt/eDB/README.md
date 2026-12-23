# eDB（数据库操作支持库）

基于 Windows ADO 的 C++/EDK 实现，保留原版 56 个命令、64 个常量及数据库连接/记录集组件，支持 Access（Win32 Jet / Win64 ACE）、SQL Server 及 XML/ADTG 持久记录集（修复原版长整数回读截断）。仅支持 Windows MSVC。

- 构建：`.\scripts\build-thirdrt.ps1 -Platform <win32|win64> -Libraries eDB`
