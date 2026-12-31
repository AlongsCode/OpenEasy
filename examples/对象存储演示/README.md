# `es3` 对象存储支持库例程

演示如何使用 `es3`（纯 Rust AWS Signature Version 4 对象存储支持库）生成客户端直传/下载预签名 URL，并在配置真实 MinIO / 阿里云 OSS / 腾讯云 COS / Cloudflare R2 后执行完整的异步建桶、上传、列举、下载与清理流程。

## 默认零依赖运行

不启动任何外部服务即可直接运行，离线生成 Path-Style（MinIO）与 Virtual-Hosted-Style（OSS/COS/AWS）两套标准 SigV4 预签名 GET / PUT URL。

## 联调真实 MinIO 示例

```powershell
# 1. 启动本地 MinIO（可选）
docker run -d --name demo-minio -p 9000:9000 -e MINIO_ROOT_USER=minioadmin -e MINIO_ROOT_PASSWORD=minioadmin minio/minio server /data

# 2. 编译并运行联调模式
bin\easycl\easycl.exe compile examples\对象存储演示\对象存储演示.eproj --x64 --static -o out\es3_demo.exe
$env:S3_LIVE="1"; $env:S3_ENDPOINT="http://127.0.0.1:9000"; $env:S3_ACCESS_KEY="minioadmin"; $env:S3_SECRET_KEY="minioadmin"; $env:S3_BUCKET="openeasy-demo"
out\es3_demo.exe
```
