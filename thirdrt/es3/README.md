# es3（对象存储支持库）

跨平台纯 Rust S3 v4 兼容对象存储支持库（EDK + `edk::tokio_rt` + `reqwest` + `rustls`），原生支持 Win32 / Win64 / Linux x64 / Android，无缝兼容 **AWS S3、阿里云 OSS、腾讯云 COS、华为云 OBS、七牛云 Kodo、Cloudflare R2 与 MinIO**。

## 核心特性

- **纯 Rust AWS Signature Version 4 签名引擎**：RFC 3986 规范 URI 编码、字典序规范查询串、HMAC-SHA256 签名密钥派生，同时支持 **请求头签名（Authorization）** 与 **查询串预签名 URL（Presigned GET / PUT）**。
- **双寻址模式**：同时支持 **Path-Style**（`https://endpoint/bucket/key`，MinIO / 本地兼容服务默认）与 **Virtual-Hosted-Style**（`https://bucket.endpoint/key`，AWS S3 / 阿里云 OSS / 腾讯云 COS / OBS）。
- **同步 + `@异步/@可错误` 协程双接口**：全部网络操作（建桶、上传/下载字节集与文件、大文件分片上传、删对象、存在性探测、元信息 HEAD、ListObjectsV2 分页列举）均提供同步方法与 `异步*` 协程方法。
- **流式大文件传输与可靠分片上传**：
  - `分片上传文件` / `异步分片上传文件` 自动执行 S3 Multipart Upload（`Initiate` -> 逐片读取上传 -> `CompleteMultipartUpload` XML）；任意分片或合并出错时自动发送 `AbortMultipartUpload` 清理残片。
  - `下载文件` / `异步下载文件` 采用流式分块写入磁盘，内存占用恒定。
- **零外部 XML 依赖**：内置轻量级 XML 实体解码与标签解析器，将 `HEAD` 元信息与 `ListObjectsV2` 列表直接返回为易语言原生 `JSON` 对象。

## 测试与构建

```powershell
cargo test --manifest-path thirdrt/es3/Cargo.toml -- --test-threads=1
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\es3 -Name es3 -Target i686-pc-windows-msvc -OutDir thirdrt\es3\out\win32
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\es3 -Name es3 -Target x86_64-pc-windows-msvc -OutDir thirdrt\es3\out\win64
.\scripts\build-rust-lib.ps1 -LibDir thirdrt\es3 -Name es3 -Target x86_64-unknown-linux-gnu -OutDir thirdrt\es3\out\linux-x64-glibc
```
