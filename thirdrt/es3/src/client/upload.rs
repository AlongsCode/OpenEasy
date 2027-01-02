//! `S3ClientInner` 创建桶与上传操作（字节集上传、单文件上传、分片上传）。

use std::sync::Arc;

use reqwest::header::ETAG;
use reqwest::{Method, StatusCode};
use tokio::io::AsyncReadExt;

use crate::xml::{
    build_complete_multipart_upload, build_create_bucket_configuration,
    parse_initiate_multipart_upload, parse_s3_error,
};

use super::{block_on, guess_content_type, tokio_rt, S3ClientInner, S3Error};

async fn read_chunk(file: &mut tokio::fs::File, max_bytes: usize) -> Result<Vec<u8>, S3Error> {
    let mut buf = Vec::with_capacity(max_bytes.min(1024 * 1024));
    let mut tmp = vec![0u8; 64 * 1024];
    while buf.len() < max_bytes {
        let want = (max_bytes - buf.len()).min(tmp.len());
        let n = file
            .read(&mut tmp[..want])
            .await
            .map_err(|e| S3Error::io(format!("读取本地文件分片失败: {e}")))?;
        if n == 0 {
            break;
        }
        buf.extend_from_slice(&tmp[..n]);
    }
    Ok(buf)
}

impl S3ClientInner {
    // ------------------------------------------------------------------------
    // 创建桶
    // ------------------------------------------------------------------------

    async fn create_bucket_inner(&self, bucket: Option<&str>) -> Result<bool, S3Error> {
        let cfg = self.get_cfg()?;
        let target_bucket = cfg.resolve_bucket(bucket)?;
        let (body, ct) = if cfg.region.eq_ignore_ascii_case("us-east-1") {
            (Vec::new(), None)
        } else {
            (
                build_create_bucket_configuration(&cfg.region).into_bytes(),
                Some("application/xml"),
            )
        };
        let resp = cfg
            .send_signed(Method::PUT, &target_bucket, None, &[], ct, body)
            .await?;
        let status = resp.status();
        if status.is_success() {
            Ok(true)
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn create_bucket_sync(&self, bucket: Option<&str>) -> bool {
        let res = block_on(self.create_bucket_inner(bucket));
        self.record_result(res).unwrap_or(false)
    }

    pub fn create_bucket_async(self: Arc<Self>, bucket: Option<String>) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步创建桶",
            async move {
                let res = self.create_bucket_inner(bucket.as_deref()).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 上传字节集
    // ------------------------------------------------------------------------

    async fn put_bytes_inner(
        &self,
        key: &str,
        data: Vec<u8>,
        content_type: Option<&str>,
    ) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let ct = content_type
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or("application/octet-stream");

        let resp = cfg
            .send_signed(Method::PUT, &bucket, Some(key_trimmed), &[], Some(ct), data)
            .await?;
        let status = resp.status();
        if status.is_success() {
            Ok(true)
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn put_bytes_sync(&self, key: &str, data: &[u8], content_type: Option<&str>) -> bool {
        let res = block_on(self.put_bytes_inner(key, data.to_vec(), content_type));
        self.record_result(res).unwrap_or(false)
    }

    pub fn put_bytes_async(
        self: Arc<Self>,
        key: String,
        data: Vec<u8>,
        content_type: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步上传字节集",
            async move {
                let res = self
                    .put_bytes_inner(&key, data, content_type.as_deref())
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 上传文件
    // ------------------------------------------------------------------------

    async fn put_file_inner(
        &self,
        key: &str,
        local_path: &str,
        content_type: Option<&str>,
    ) -> Result<bool, S3Error> {
        let path_trimmed = local_path.trim();
        if path_trimmed.is_empty() {
            return Err(S3Error::invalid("本地文件路径不能为空"));
        }
        let data = tokio::fs::read(path_trimmed)
            .await
            .map_err(|e| S3Error::io(format!("读取本地文件失败 ({path_trimmed}): {e}")))?;
        let ct = content_type
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| guess_content_type(path_trimmed));
        self.put_bytes_inner(key, data, Some(ct)).await
    }

    pub fn put_file_sync(&self, key: &str, local_path: &str, content_type: Option<&str>) -> bool {
        let res = block_on(self.put_file_inner(key, local_path, content_type));
        self.record_result(res).unwrap_or(false)
    }

    pub fn put_file_async(
        self: Arc<Self>,
        key: String,
        local_path: String,
        content_type: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步上传文件",
            async move {
                let res = self
                    .put_file_inner(&key, &local_path, content_type.as_deref())
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 分片上传文件（Multipart Upload + 异常自动 Abort）
    // ------------------------------------------------------------------------

    pub async fn multipart_upload_file_with_part_bytes(
        &self,
        key: &str,
        local_path: &str,
        part_size_bytes: usize,
        content_type: Option<&str>,
    ) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let path_trimmed = local_path.trim();
        if path_trimmed.is_empty() {
            return Err(S3Error::invalid("本地文件路径不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let part_bytes = part_size_bytes.max(1024);
        let ct = content_type
            .map(str::trim)
            .filter(|s| !s.is_empty())
            .unwrap_or_else(|| guess_content_type(path_trimmed));

        let mut file = tokio::fs::File::open(path_trimmed)
            .await
            .map_err(|e| S3Error::io(format!("打开本地文件失败 ({path_trimmed}): {e}")))?;

        // 1. Initiate Multipart Upload: POST /{key}?uploads
        let init_resp = cfg
            .send_signed(
                Method::POST,
                &bucket,
                Some(key_trimmed),
                &[("uploads", "")],
                Some(ct),
                Vec::new(),
            )
            .await?;
        let init_status = init_resp.status();
        let init_body = init_resp.text().await.unwrap_or_default();
        if !init_status.is_success() {
            return Err(S3Error::http(init_status, &init_body));
        }
        let upload_id = parse_initiate_multipart_upload(&init_body).map_err(S3Error::io)?;

        // 2. Upload Parts + 3. Complete Multipart Upload (any error triggers Abort)
        let upload_res: Result<(), S3Error> = async {
            let mut parts: Vec<(u32, String)> = Vec::new();
            let mut part_number: u32 = 1;

            loop {
                let chunk = read_chunk(&mut file, part_bytes).await?;
                if chunk.is_empty() && part_number > 1 {
                    break;
                }
                let is_empty_file = chunk.is_empty() && part_number == 1;
                let pn_str = part_number.to_string();
                let resp = cfg
                    .send_signed(
                        Method::PUT,
                        &bucket,
                        Some(key_trimmed),
                        &[
                            ("partNumber", pn_str.as_str()),
                            ("uploadId", upload_id.as_str()),
                        ],
                        None,
                        chunk,
                    )
                    .await?;
                let status = resp.status();
                if !status.is_success() {
                    let body = resp.text().await.unwrap_or_default();
                    return Err(S3Error::http(status, &body));
                }
                let etag = resp
                    .headers()
                    .get(ETAG)
                    .and_then(|v| v.to_str().ok())
                    .map(|s| s.trim().to_string())
                    .filter(|s| !s.is_empty())
                    .ok_or_else(|| {
                        S3Error::io(format!("分片 {part_number} 上传响应缺少 ETag 头"))
                    })?;
                parts.push((part_number, etag));
                if is_empty_file {
                    break;
                }
                part_number = part_number
                    .checked_add(1)
                    .ok_or_else(|| S3Error::invalid("分片数量超出上限"))?;
            }

            let complete_xml = build_complete_multipart_upload(&parts);
            let comp_resp = cfg
                .send_signed(
                    Method::POST,
                    &bucket,
                    Some(key_trimmed),
                    &[("uploadId", upload_id.as_str())],
                    Some("application/xml"),
                    complete_xml.into_bytes(),
                )
                .await?;
            let comp_status = comp_resp.status();
            let comp_body = comp_resp.text().await.unwrap_or_default();
            if !comp_status.is_success() {
                return Err(S3Error::http(comp_status, &comp_body));
            }
            // S3 协议特性：CompleteMultipartUpload 有可能在 HTTP 200 中返回 <Error> XML
            if parse_s3_error(&comp_body).is_some()
                && !comp_body.contains("CompleteMultipartUploadResult")
            {
                return Err(S3Error::http(StatusCode::INTERNAL_SERVER_ERROR, &comp_body));
            }
            Ok(())
        }
        .await;

        match upload_res {
            Ok(()) => Ok(true),
            Err(err) => {
                // 自动发送 AbortMultipartUpload 清理已上传分片
                let _ = cfg
                    .send_signed(
                        Method::DELETE,
                        &bucket,
                        Some(key_trimmed),
                        &[("uploadId", upload_id.as_str())],
                        None,
                        Vec::new(),
                    )
                    .await;
                Err(err)
            }
        }
    }

    fn resolve_part_bytes(part_size_mb: Option<i32>) -> usize {
        let mb = match part_size_mb {
            Some(v) if v > 0 => v.clamp(1, 512) as usize,
            _ => 5,
        };
        mb * 1024 * 1024
    }

    pub fn multipart_upload_file_sync(
        &self,
        key: &str,
        local_path: &str,
        part_size_mb: Option<i32>,
        content_type: Option<&str>,
    ) -> bool {
        let part_bytes = Self::resolve_part_bytes(part_size_mb);
        let res = block_on(self.multipart_upload_file_with_part_bytes(
            key,
            local_path,
            part_bytes,
            content_type,
        ));
        self.record_result(res).unwrap_or(false)
    }

    pub fn multipart_upload_file_async(
        self: Arc<Self>,
        key: String,
        local_path: String,
        part_size_mb: Option<i32>,
        content_type: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        let part_bytes = Self::resolve_part_bytes(part_size_mb);
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步分片上传文件",
            async move {
                let res = self
                    .multipart_upload_file_with_part_bytes(
                        &key,
                        &local_path,
                        part_bytes,
                        content_type.as_deref(),
                    )
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }
}
