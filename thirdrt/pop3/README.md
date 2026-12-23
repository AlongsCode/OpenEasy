# pop3 邮件接收支持库

纯 Rust 实现的跨平台 POP3 客户端支持库（支持明文/隐式 TLS、HTTP CONNECT、SOCKS5 及 MIME 解析），保留原版 GUID、33 个命令和 3 个类型，支持 Windows x86/x64 与 Linux x64。

```powershell
.uild.ps1 -Target x86_64-pc-windows-msvc -OutDir out/win64
```

回环回归测试：`python tests/server.py <verify.exe> <pop3.fne>`（Linux 见 [tests/linux.c](tests/linux.c)）。
