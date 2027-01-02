# 谷歌网络栈（BoringSSL / Chrome 指纹）预研记录与 TODO

> 状态：**暂缓落地（预研与原型验证已完成，待后续排期实施）**  
> 调研日期：2026-12-31

---

## 1. 背景与定位

在对比分析第三方企业级网络栈（如字节跳动 `sscronet.dll` / Chromium Cronet）后，希望为易镜提供具备以下能力的现代 HTTPS / WSS 网络栈：

- 真正基于 **Google BoringSSL**，内置 Chrome / Edge / Safari / Firefox / OkHttp 指纹预设，以及**全自定义 TLS / HTTP2 参数**；
- **HTTPS 与 WSS (`wss://`) 共用同一套 Chrome BoringSSL 握手栈**（包括 HTTP/1.1 RFC 6455 与 HTTP/2 RFC 8441 扩展 CONNECT）；
- **100% 纯静态单文件编译**（`+crt-static`，零外部 DLL，无闭源版权风险）；
- 高并发异步 Tokio 架构（避免浏览器内核单 IO 线程 + 同源 6 连接上限的性能瓶颈）。

### 为什么不直接链接 `sscronet.dll`

1. 闭源专有二进制（版权与合规风险，无法随开源仓库分发）；
2. `sscronet.lib`（246 KB）只是 Win64 动态 DLL 导入库，无法静态编译，且缺失 Win32 / Linux / Android 目标；
3. 内核受限于 Chromium 单网络 IO 线程与同源连接数限制，高并发 QPS 明显低于 Tokio 异步池。

---

## 2. 原型实测成果（已验证）

技术选型：**Rust + `wreq` (`6.0.0-rc.31`) + `wreq-util` (`3.0.0-rc.14`) + 静态 Google BoringSSL (`btls` / `btls-sys` `0.5.6`)**。

### 2.1 三方横向对比（同机直连易镜编译版 `HTTP服务器` Keep-Alive）

| 维度 | 现有 `internet` (`reqwest` + `rustls 0.23`) | 字节 `sscronet.dll` (旧 Chromium Cronet) | **`wreq` + 静态 Google BoringSSL 原型** |
| :--- | :--- | :--- | :--- |
| **底层 TLS 栈** | `rustls 0.23` (`ring`) | 旧版 Chromium BoringSSL | **最新 Google BoringSSL (`btls-sys 0.5.6`)** |
| **ClientHello 大小** | `327 B` | `517 B` | **`1692–1797 B`**（含后量子密钥共享） |
| **密码套件 / GREASE** | 10 套件，无 GREASE | 15 套件 + GREASE | **15 Chrome 套件 + 套件/扩展全量 GREASE** |
| **证书压缩** | 无 | `[2]` Brotli | **`[2]` Brotli** |
| **ALPS 扩展** | 无 | 旧码点 `17513` | **最新 Chrome 133+ 码点 `17613`** |
| **ECH / 后量子** | 无 | 无 | **GREASE ECH (`0xfe0d`) + `X25519MLKEM768` (`0x11ec`)** |
| **TLS 扩展随机排布** | 无（固定顺序） | 无 | **每次连接自动随机重排（与 Chrome 106+ 一致）** |
| **WSS (`wss://`)** | `tokio-tungstenite` (`rustls`) | 需手工封装流升级 | **同套 Chrome BoringSSL（H1 RFC 6455 + H2 RFC 8441 双模式均抓包实测通过，Text/Binary 回显通过）** |
| **HTTP/2 Akamai 指纹** | `h2` 默认 | Chromium H2 | **`SETTINGS 1:65536;2:0;4:6291456;6:262144`、连接窗口 `15728640`（`WINDOW_UPDATE 15663105`）、伪头 `m,a,s,p`、流依赖 `0:219:E`** |
| **内置预设范围** | 无 | 单一固定版本 | **`Chrome 100–149`、`Edge 101–148`、`Opera 116–131`、`Firefox 109–151`、`Safari 15.3–26.4`、`OkHttp 3.9–5` + 5 大平台** |
| **单协程 1000 次** | 109.0 ms (**9,174 QPS**，Easy 跨 FFI) | 312.2 ms (**3,203 QPS**，Rust FFI) | **96.71 ms (10,340 QPS，纯 Rust)** |
| **8 并发 2000 次** | 47.0 ms (**42,553 QPS**，Easy 跨 FFI) | 554.9 ms (**3,604 QPS**，Rust FFI) | **41.08 ms (48,684 QPS，纯 Rust)** |
| **纯静态单文件体积** | ~4–5 MB | **无法静态编译**（DLL 本体 9.07 MB） | **Win64 `6.32 MB` / Win32 `4.93 MB`** |
| **外部 DLL 依赖** | 仅系统 DLL | 依赖 `sscronet.dll` | **仅系统 DLL（`KERNEL32`/`ws2_32`/`ntdll`/`bcryptprimitives`/`api-ms-win-core-synch-l1-2-0`，无 `vcruntime140`）** |

> 性能口径备注：`wreq` 与 `reqwest` 底层同属 Tokio + Hyper + h2 架构，吞吐处于同一梯队（两者均领先 `sscronet.dll` 3× ~ 13×）；上表 `wreq` 略高于 `internet` 的 ~10% 主要来自纯 Rust 直跑 vs Easy 语言协程 FFI 桥接开销。

---

## 3. 已验证工具链与构建配方

以下构建配方已在 Windows MSVC（Win64 / Win32）静态 CRT 环境下实测跑通（`btls-sys 0.5.6` 内置 BoringSSL 源码与对应 patch，无需额外拉取子模块）。

### 3.1 依赖配置参考

```toml
wreq = { version = "6.0.0-rc.31", features = [
    "ws", "gzip", "brotli", "zstd", "deflate",
    "cookies", "socks", "multipart", "json", "form", "query", "stream"
] }
wreq-util = { version = "3.0.0-rc.14", features = ["emulation", "emulation-compression"] }
```

### 3.2 Windows（Win64 & Win32）纯静态编译环境

- **基础工具**：Visual Studio MSVC（通过 `vcvarsall.bat x64` / `x64_x86` 初始化环境）、`cmake`、`ninja`（VS CMake 组件自带）、`libclang`（VS LLVM 组件自带）、`perl`（如 Git for Windows 自带 `usr/bin/perl`）、`go`。
- **关键环境变量**：
  - `LIBCLANG_PATH`：指向包含 `libclang.dll` 的目录（供 `btls-sys` 运行 `bindgen`）
  - `CMAKE_GENERATOR=Ninja`（强烈建议，避开 MSBuild 260 字符 `.tlog` 限制且并行编译更快）
  - `CARGO_TARGET_X86_64_PC_WINDOWS_MSVC_RUSTFLAGS="-C target-feature=+crt-static"`
  - `CARGO_TARGET_I686_PC_WINDOWS_MSVC_RUSTFLAGS="-C target-feature=+crt-static"`
- **无 `nasm` 时的零依赖工具链文件**（`win_no_asm.cmake`；若构建机安装了 `nasm`，去掉 `OPENSSL_NO_ASM` 即可开启 Windows x64 AES-NI/AVX2 硬件汇编加速）：
  ```cmake
  set(OPENSSL_NO_ASM ON CACHE BOOL "" FORCE)
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded" CACHE STRING "" FORCE)
  ```
- **实测首次全量编译耗时**：Win64 约 **63 秒**，Win32 约 **69 秒**（增量编译数秒）。

---

## 4. 预研提前踩出的 4 个工程坑与规避方案

1. **WSS 升级请求头净化（重要）**：
   - 实测抓包发现：复用带浏览器默认导航头的 `wreq::Client` 发起 `client.websocket("wss://...")` 时，会把 `sec-fetch-dest: document`、`sec-fetch-mode: navigate`、`accept: text/html...`、`priority: u=0, i` 一并带入 WS 升级头，反而暴露异常。
   - **解法**：WS 握手请求必须显式 `.default_headers(false)`，按真实 Chrome WebSocket 升级头顺序与字段（`Host`、`Connection: Upgrade`、`Pragma: no-cache`、`Cache-Control: no-cache`、`User-Agent`、`Upgrade: websocket`、`Origin`、`Sec-WebSocket-Version: 13`、`Accept-Encoding: gzip, deflate, br, zstd`、`Accept-Language`、`Sec-WebSocket-Key`）构造 `orig_headers`，确保 **TLS + HTTP 升级头双一致**。
2. **`btls-sys` Windows `prefix-symbols` 上游 Bug**：
   - `btls-sys 0.5.6` 在 Windows 上跳过对 `crypto.lib`/`ssl.lib` 的符号加前缀，却仍在 `bindgen` 阶段挂了 `PrefixCallback`，导致全部 C 符号报 `LNK2019 (build_script_main_*)`。
   - **解法**：Windows 目标不启用 `wreq/prefix-symbols`，直接依靠易镜现有的 `scripts/build-rust-lib.ps1` + `scripts/isolate_staticlib.py` 对 `*_static.lib` 统一做静态库符号隔离。
3. **Windows 250/260 字符路径限制**：
   - CMake `TryCompile` 遇到深层 `target` 路径会触发 MSVC `C1083` 或 MSBuild `FTK1011`。
   - **解法**：使用 `CMAKE_GENERATOR=Ninja` 且保持 `CARGO_TARGET_DIR` 在仓库标准短路径（如 `thirdrt/<name>/target`）。
4. **Linux 与 Android 跨平台 C++17 构建前提**：
   - **Linux-x64-glibc**：`tools/linux-x64-glibc-sysroot/` 当前仅有 C 头文件与 libc（缺少 `usr/include/c++` 和 `libstdc++`），而 BoringSSL 含 C++17 源码。后续需向该 sysroot 补充 glibc 2.28 对应的 `libstdc++` 头文件与静态库，或通过 Linux/WSL 原生编译 `lib*_static.a`。
   - **Android 3 ABI**（`arm64-v8a`、`armeabi-v7a`、`x86_64`）：`btls-sys` 已原生支持 `ANDROID_NDK_HOME` 与 `android.toolchain.cmake`；需注意其默认配置 `CMAKE_ANDROID_STL_TYPE=c++_shared`，正式打包前需验证是否切静态 `c++_static` 或确认 APK 侧已包含 `libc++_shared.so`。

---

## 5. 待拍板架构方案（A vs B）

| 选项 | 方案说明 | 优点 | 权衡 |
| :--- | :--- | :--- | :--- |
| **方案 A（统一整合）** | 直接把 `thirdrt/internet` 的 `HTTP客户端` 与 `WebSocket客户端` 底层从 `reqwest`/`tokio-tungstenite(rustls)` 切换到 `wreq` + 静态 BoringSSL；100% 保留原有 341 条命令槽位，新增 `置浏览器指纹` / `置自定义TLS` / `置自定义HTTP2` | 用户体验最统一，无两套重复客户端；老工程零改动升级；最终用户完全不接触 C++ 构建 | `internet` 覆盖 6 平台，维护者编译 `internet` 需一次性配置好 CMake/Ninja/libclang/Linux C++ sysroot/Android NDK BoringSSL 构建环境；跟随 Chrome 更新需发版整个 `internet` |
| **方案 B（独立支持库）** | 保持 `thirdrt/internet` 100% 纯 Rust 零 C++ 依赖；新建独立支持库 `thirdrt/gnet/`（显示名：**谷歌网络栈支持库**），提供 `谷歌HTTP客户端`、`谷歌HTTP响应`、`谷歌WS客户端` | `internet` 永远轻快零 C++ 依赖、新平台（如 macOS/鸿蒙）移植零阻碍；谷歌栈可独立高频追新 Chrome 版本 | 易语言用户会看到两套 HTTP/WS 客户端（`internet` 与 `gnet`） |

### 拟议 API 要点（方案 A / B 通用）

- **指纹与协议控制**：
  - `置浏览器指纹 (预设名, 平台名)`：如 `"chrome_136"` / `"chrome_149"` / `"edge_148"` / `"safari_18.5"` / `"firefox_148"` / `"okhttp_5"` + `"windows"` / `"macos"` / `"linux"` / `"android"` / `"ios"`；
  - `置自定义TLS (配置JSON)`：密码套件、曲线/后量子组、签名算法、ALPN、证书压缩、GREASE、ECH、扩展顺序、TLS 最小/最大版本；
  - `置自定义HTTP2 (配置JSON)`：`SETTINGS` 键值对及顺序、初始流/连接窗口、伪头顺序、最大头表大小；
  - `置域名解析覆盖 (域名, IP)`：支持直连指定节点且保持正确 SNI。
- **易用性与异步安全**（与 `internet` 最新设计保持一致）：
  - `请求响应` / `异步请求响应`（`@异步 + @可错误`，网络/超时/连接异常走 `.出错`，HTTP 状态码返回不可变响应对象）；
  - 通用型 `附加请求头`（兼容传统 `Key: Value` 换行文本与原生 `JSON`）+ 智能 `请求体`（自动推断 `Content-Type` 及表单 `&` 编码）；
  - WebSocket 支持 HTTP/1.1 升级与 HTTP/2（RFC 8441）切换、自动净化 Chrome WS 握手头、千级并发低内存缓冲与原生异步 `置自动心跳`。

---

## 6. 后续重启 TODO

- [ ] **决策**：拍板选择 **方案 A（并入 `thirdrt/internet`）** 或 **方案 B（新建独立 `thirdrt/gnet` 谷歌网络栈支持库）**。
- [ ] **补齐跨平台 C++17 构建环境**：
  - [ ] 决定是否在构建机安装 `nasm` 以启用 Windows x64 BoringSSL 汇编加速；
  - [ ] 为 `tools/linux-x64-glibc-sysroot/` 补入 glibc 2.28 对应的 `libstdc++` 头文件与静态库，验证 `x86_64-unknown-linux-gnu` 编译 BoringSSL 静态库；
  - [ ] 在 `scripts/build-android-rust.ps1` 验证 Android 3 ABI（`arm64-v8a` / `armeabi-v7a` / `x86_64`）编译 BoringSSL 及 `libc++` 链接方式；
  - [ ] 在 `scripts/build-rust-lib.ps1` 中为依赖 BoringSSL 的库自动注入 `CMAKE_GENERATOR=Ninja` 与 `LIBCLANG_PATH` 检测。
- [ ] **核心实现**：
  - [ ] 实现 HTTP 客户端（预设指纹 + 自定义 TLS/HTTP2 + 通用型请求头 + 智能请求体 + `@异步/@可错误` 响应对象）；
  - [ ] 实现 WebSocket 客户端（复用 BoringSSL 栈 + Chrome WS 握手头净化 + H1/H2 升级模式 + 原生 `置自动心跳` + 低内存千并发缓冲）。
- [ ] **回归与验收**：
  - [ ] Rust 单元测试：HTTPS / WSS(H1) / WSS(H2) 原始 ClientHello 抓包断言（GREASE、Brotli、ALPS、PQ、扩展排布）、HTTP/2 SETTINGS 断言、WS 升级头净化断言、高并发心跳压测；
  - [ ] 同步构建 Win64 / Win32 / Linux-x64-glibc / Android 产物到 `bin/`，导出 `lib.meta.json`；
  - [ ] 通过 `python -X utf8 scripts/verify_release.py bin`、`python -X utf8 scripts/test_semantics.py --bin bin --desktop-only` 与 Easy 静态编译真机验证。
