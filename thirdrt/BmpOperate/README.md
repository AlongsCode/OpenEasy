# BmpOperate（位图操作支持库）

Rust/EDK 跨平台实现，沿用原版 GUID、1 个数据类型与 35 个命令槽（支持 1/4/8/16/24/32 位未压缩 BI_RGB 位图）。4 个 Windows 专用槽已废弃隐藏（保留原编号、符号与签名，调用返回假/0）。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
- 测试：`cargo test --locked`
