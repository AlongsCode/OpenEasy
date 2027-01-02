# mysql MySQL 支持库

纯 Rust 实现的跨平台 MySQL 客户端支持库（支持 Handshake v10、`mysql_native_password`、`caching_sha2_password`、`sha256_password`），保留原版 53 个命令槽与 2 个数据类型，支持 Windows x86/x64 与 Linux x64。

```powershell
.\build.ps1 -Target x86_64-pc-windows-msvc -OutDir out/win64
```
