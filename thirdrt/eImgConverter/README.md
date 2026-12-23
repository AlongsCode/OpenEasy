# eImgConverter（图像格式转换支持库）

Rust/EDK 实现，保留原版 GUID 与 10 个图像转换命令（JPG/BMP/TIF/PNG/PPM/PGM/PBM/PCX/PIC/SGI），支持中文路径与原地替换，内置 Photo CD（合成验证）与经典调色板灰度 TIF 读取。支持 Win32/Win64/Linux x64/Android。

- 构建：`.\build.ps1 -Target <triple> -OutDir <dir>`
- 测试：`cargo test --locked`
