# eonnx（ONNX 推理支持库）

跨平台纯 Rust ONNX Runtime 推理与计算机视觉前后处理支持库（EDK + `ort 2` + `ndarray` + `image` + `kamadak-exif` + `edk::tokio_rt`），原生支持 Win32 / Win64 / Linux x64 / Android（`arm64-v8a` / `armeabi-v7a` / `x86_64`）。

## 核心特性

- **动态按需加载 `onnxruntime`**：通过 `ort` `load-dynamic` 在运行期按需探测加载 `onnxruntime.dll` / `libonnxruntime.so`；缺少运行时库时安全返回错误而非启动崩溃，支持纯静态编译易语言程序。
- **4 个面向对象数据类型（57 条命令）**：
  - `ONNX会话`：从文件或字节集加载模型、查询输入/输出节点元信息 JSON、同步 `推理` 与 `@异步/@可错误` 协程 `异步推理`（自动在后台线程池运行，不阻塞 UI 主线程）。
  - `ONNX张量`：支持 `float32` / `float16` / `int64` / `int32` / `uint8` / `bool` 张量创建、形状/元素读取、`ArgMax`、JSON 与原始字节集互转，并携带预处理仿射元信息 JSON。
  - `ONNX输入集` / `ONNX输出集`：多输入具名绑定与按名称/索引提取多输出张量。
- **内置纯 Rust 计算机视觉前后处理**：
  - 图像 EXIF 自动转正与等比缩放（`图像转正PNG` / `图像取信息JSON`）；
  - `图像转张量`：支持 `stretch`、`letterbox`、`topdown_affine`（RTMPose / MMPose 1.25× 仿射裁剪）与 `unit` / `imagenet` / `zero_centered` 归一化；
  - `解码YOLO检测`、`解码SimCC姿态`（RTMPose / Halpe26）、`解码YOLO姿态`、`掩码抠图合成PNG` 与 `绘制视觉标注PNG`（抗锯齿线段/虚线/圆点骨骼标注）。

## 测试与构建

```powershell
cargo test --manifest-path thirdrt/eonnx/Cargo.toml
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\eonnx -Name eonnx -Target i686-pc-windows-msvc -OutDir thirdrt\eonnx\out\win32
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\eonnx -Name eonnx -Target x86_64-pc-windows-msvc -OutDir thirdrt\eonnx\out\win64
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\eonnx -Name eonnx -Target x86_64-unknown-linux-gnu -OutDir thirdrt\eonnx\out\linux-x64-glibc
.\scripts\build-android-rust.ps1 -Libraries eonnx -Ndk D:\OpenEasyToolchain\android-ndk-r27d
```
