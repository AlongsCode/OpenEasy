# eCompress（压缩解压支持库）

Rust/EDK + `zip` 实现，保留原版前 5 个命令槽及 `ZIP压缩` / `ZIP压缩类`，新增 `取ZIP条目数`、`置压缩解压UTF8字符集` 及后台任务池 `*_异步` 方法（Windows 取消操作时返回 0 并保留已写部分）。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc|x86_64-unknown-linux-gnu> -OutDir <dir>`
- 测试：`cargo test --locked`
