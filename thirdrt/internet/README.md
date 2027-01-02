# internet 互联网支持库

纯 Rust 实现的跨平台网络支持库，保留原版 `0..=24`（SMTP/HTTP读文件/FTP/RAS）并扩展现代 HTTP/1.1/2、HTTPS、gRPC、WebSocket、FTP 客户端/服务端、内存缓存、定时任务、加解密与网页解析。

```powershell
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\internet -Name internet -Target x86_64-pc-windows-msvc -OutDir thirdrt\internet\out\win64
```
