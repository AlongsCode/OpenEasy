# EInterProcess（进程通讯支持库）

Rust/EDK 实现，保留原版 3 个类型与 26 个命令入口（命名管道、邮槽、内存映射文件）。Linux 使用 Unix 域套接字与 `/tmp/easy-ipc-<uid>`（邮槽仅支持本机 `.` / `localhost`，映射起始偏移需为 64 KiB 整数倍）。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
