# downlib（网络传送支持库）

Rust/EDK 实现，保留原版 66 个命令槽与 5 个类型，并在表尾追加「等待完成」异步方法及复制/析构命令。支持 HTTP/HTTPS Range 分段（断点格式 `DLR1`，最多 16 路）与被动模式 FTP；暂未覆盖 MMS/RTSP/FTPS。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
- 测试：`cargo test --locked`
