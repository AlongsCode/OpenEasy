# ERawSock（网络通讯支持库二）

Rust/EDK 跨平台实现，兼容原版 GUID、20 条命令与 9 个数据类型（Windows 使用 Winsock2 + Npcap `Packet.dll`，Linux 使用 POSIX `SOCK_RAW` + `AF_PACKET`）。修复了原版 `GetAdaptersInfo` 链表 `free` 错位、5 网卡上限、`fnFillEthHeader` 末 2 字节清空及 `fnRecvFrom` 固定 8192 字节等问题。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
- 测试：`cargo test --locked`
