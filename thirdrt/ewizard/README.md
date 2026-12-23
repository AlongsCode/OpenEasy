# ewizard（易向导支持库）

Rust/EDK + `eobjparse` 实现，保留原版 16 条命令与 3 个枚举。生成路径可通过 `EWIZARD_OUTPUT` 指定（目标须不存在，未设置时写入临时目录）。仅支持 Windows MSVC。

- 构建：`.\build.ps1 -Target <i686-pc-windows-msvc|x86_64-pc-windows-msvc> -OutDir <dir>`
