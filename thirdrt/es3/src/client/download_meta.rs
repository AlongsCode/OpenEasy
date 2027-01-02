//! `S3ClientInner` 下载、删除、元信息查询、列举对象与预签名 URL 操作。

use std::path::Path;
use std::sync::Arc;

use chrono::Utc;
use futures_util::StreamExt;
use reqwest::header::{CONTENT_LENGTH, CONTENT_TYPE, ETAG, LAST_MODIFIED};
use reqwest::{Method, StatusCode};
use serde_json::{json, Value};
use tokio::io::AsyncWriteExt;

use crate::sigv4::presign_url;
use crate::xml::{parse_list_objects_v2, strip_etag_quotes};

use super::{
    block_on, complete_async_bin, complete_async_json, empty_list_json, empty_meta_json, tokio_rt,
    S3ClientInner, S3Error,
};

impl S3ClientInner {
    // ------------------------------------------------------------------------
    // 下载字节集
    // ------------------------------------------------------------------------

    async fn get_bytes_inner(&self, key: &str) -> Result<Vec<u8>, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(
                Method::GET,
                &bucket,
                Some(key_trimmed),
                &[],
                None,
                Vec::new(),
            )
            .await?;
        let status = resp.status();
        if status.is_success() {
            resp.bytes()
                .await
                .map(|b| b.to_vec())
                .map_err(|e| S3Error::network(format!("读取对象数据失败: {e}")))
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn get_bytes_sync(&self, key: &str) -> Vec<u8> {
        let res = block_on(self.get_bytes_inner(key));
        self.record_result(res).unwrap_or_default()
    }

    pub fn get_bytes_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步下载字节集",
            async move {
                let res = self.get_bytes_inner(&key).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            complete_async_bin,
        )
    }

    // ------------------------------------------------------------------------
    // 下载文件（流式落盘）
    // ------------------------------------------------------------------------

    async fn get_file_inner(&self, key: &str, save_path: &str) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let path_trimmed = save_path.trim();
        if path_trimmed.is_empty() {
            return Err(S3Error::invalid("保存路径不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(
                Method::GET,
                &bucket,
                Some(key_trimmed),
                &[],
                None,
                Vec::new(),
            )
            .await?;
        let status = resp.status();
        if !status.is_success() {
            let text = resp.text().await.unwrap_or_default();
            return Err(S3Error::http(status, &text));
        }

        if let Some(parent) = Path::new(path_trimmed).parent() {
            if !parent.as_os_str().is_empty() {
                tokio::fs::create_dir_all(parent).await.map_err(|e| {
                    S3Error::io(format!("创建保存目录失败 ({}): {e}", parent.display()))
                })?;
            }
        }
        let mut file = tokio::fs::File::create(path_trimmed)
            .await
            .map_err(|e| S3Error::io(format!("创建本地文件失败 ({path_trimmed}): {e}")))?;
        let mut stream = resp.bytes_stream();
        while let Some(chunk) = stream.next().await {
            let bytes =
                chunk.map_err(|e| S3Error::network(format!("流式读取对象内容失败: {e}")))?;
            file.write_all(&bytes)
                .await
                .map_err(|e| S3Error::io(format!("写入本地文件失败 ({path_trimmed}): {e}")))?;
        }
        file.flush()
            .await
            .map_err(|e| S3Error::io(format!("刷新本地文件失败 ({path_trimmed}): {e}")))?;
        Ok(true)
    }

    pub fn get_file_sync(&self, key: &str, save_path: &str) -> bool {
        let res = block_on(self.get_file_inner(key, save_path));
        self.record_result(res).unwrap_or(false)
    }

    pub fn get_file_async(self: Arc<Self>, key: String, save_path: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步下载文件",
            async move {
                let res = self.get_file_inner(&key, &save_path).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 删除对象
    // ------------------------------------------------------------------------

    async fn delete_object_inner(&self, key: &str) -> Result<bool, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(
                Method::DELETE,
                &bucket,
                Some(key_trimmed),
                &[],
                None,
                Vec::new(),
            )
            .await?;
        let status = resp.status();
        if status.is_success() {
            Ok(true)
        } else {
            let text = resp.text().await.unwrap_or_default();
            Err(S3Error::http(status, &text))
        }
    }

    pub fn delete_object_sync(&self, key: &str) -> bool {
        let res = block_on(self.delete_object_inner(key));
        self.record_result(res).unwrap_or(false)
    }

    pub fn delete_object_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步删除对象",
            async move {
                let res = self.delete_object_inner(&key).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, ok| task.complete_bool(ok),
        )
    }

    // ------------------------------------------------------------------------
    // 对象是否存在 & 取对象元信息（HEAD）
    // ------------------------------------------------------------------------

    async fn head_object_inner(&self, key: &str) -> Result<Value, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let resp = cfg
            .send_signed(
                Method::HEAD,
                &bucket,
                Some(key_trimmed),
                &[],
                None,
                Vec::new(),
            )
            .await?;
        let status = resp.status();
        if status == StatusCode::NOT_FOUND {
            return Ok(empty_meta_json());
        }
        if !status.is_success() {
            let text = resp.text().await.unwrap_or_default();
            return Err(S3Error::http(status, &text));
        }

        let headers = resp.headers();
        let size = headers
            .get(CONTENT_LENGTH)
            .and_then(|v| v.to_str().ok())
            .and_then(|s| s.trim().parse::<u64>().ok())
            .unwrap_or(0);
        let etag = headers
            .get(ETAG)
            .and_then(|v| v.to_str().ok())
            .map(strip_etag_quotes)
            .unwrap_or_default();
        let content_type = headers
            .get(CONTENT_TYPE)
            .and_then(|v| v.to_str().ok())
            .map(|s| s.trim().to_string())
            .unwrap_or_default();
        let last_modified = headers
            .get(LAST_MODIFIED)
            .and_then(|v| v.to_str().ok())
            .map(|s| s.trim().to_string())
            .unwrap_or_default();

        Ok(json!({
            "exists": true,
            "size": size,
            "etag": etag,
            "content_type": content_type,
            "last_modified": last_modified
        }))
    }

    pub fn object_exists_sync(&self, key: &str) -> bool {
        let res = block_on(self.head_object_inner(key))
            .map(|v| v.get("exists").and_then(Value::as_bool).unwrap_or(false));
        self.record_result(res).unwrap_or(false)
    }

    pub fn object_exists_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步对象是否存在",
            async move {
                let res = self.head_object_inner(&key).await.map(|v| {
                    v.get("exists").and_then(Value::as_bool).unwrap_or(false)
                });
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            |task, exists| task.complete_bool(exists),
        )
    }

    pub fn head_object_sync(&self, key: &str) -> Value {
        let res = block_on(self.head_object_inner(key));
        self.record_result(res).unwrap_or_else(|_| empty_meta_json())
    }

    pub fn head_object_async(self: Arc<Self>, key: String) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步取对象元信息",
            async move {
                let res = self.head_object_inner(&key).await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            complete_async_json,
        )
    }

    // ------------------------------------------------------------------------
    // 列举对象（ListObjectsV2）
    // ------------------------------------------------------------------------

    async fn list_objects_inner(
        &self,
        prefix: Option<&str>,
        max_keys: Option<i32>,
        next_token: Option<&str>,
    ) -> Result<Value, S3Error> {
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;

        let max_keys_str;
        let mut query: Vec<(&str, &str)> = vec![("list-type", "2")];
        if let Some(p) = prefix.filter(|s| !s.is_empty()) {
            query.push(("prefix", p));
        }
        if let Some(mk) = max_keys.filter(|&n| n > 0) {
            max_keys_str = mk.clamp(1, 1000).to_string();
            query.push(("max-keys", max_keys_str.as_str()));
        }
        if let Some(tok) = next_token.filter(|s| !s.is_empty()) {
            query.push(("continuation-token", tok));
        }

        let resp = cfg
            .send_signed(Method::GET, &bucket, None, &query, None, Vec::new())
            .await?;
        let status = resp.status();
        let body = resp.text().await.unwrap_or_default();
        if !status.is_success() {
            return Err(S3Error::http(status, &body));
        }

        let parsed = parse_list_objects_v2(&body);
        let items: Vec<Value> = parsed
            .items
            .into_iter()
            .map(|it| {
                json!({
                    "key": it.key,
                    "size": it.size,
                    "etag": it.etag,
                    "last_modified": it.last_modified
                })
            })
            .collect();
        Ok(json!({
            "items": items,
            "is_truncated": parsed.is_truncated,
            "next_token": parsed.next_token
        }))
    }

    pub fn list_objects_sync(
        &self,
        prefix: Option<&str>,
        max_keys: Option<i32>,
        next_token: Option<&str>,
    ) -> Value {
        let res = block_on(self.list_objects_inner(prefix, max_keys, next_token));
        self.record_result(res).unwrap_or_else(|_| empty_list_json())
    }

    pub fn list_objects_async(
        self: Arc<Self>,
        prefix: Option<String>,
        max_keys: Option<i32>,
        next_token: Option<String>,
    ) -> i64 {
        let _ = tokio_rt();
        edk::tokio_rt::spawn_async_fallible(
            "对象存储客户端.异步列举对象",
            async move {
                let res = self
                    .list_objects_inner(prefix.as_deref(), max_keys, next_token.as_deref())
                    .await;
                self.record_result(res).map_err(|e| (e.code, e.message))
            },
            complete_async_json,
        )
    }

    // ------------------------------------------------------------------------
    // 预签名 URL（纯本地 SigV4 计算，零网络 I/O）
    // ------------------------------------------------------------------------

    fn presign_inner(
        &self,
        method: &str,
        key: &str,
        expires_secs: Option<i32>,
        content_type: Option<&str>,
    ) -> Result<String, S3Error> {
        let key_trimmed = key.trim_start_matches('/');
        if key_trimmed.is_empty() {
            return Err(S3Error::invalid("对象键不能为空"));
        }
        let cfg = self.get_cfg()?;
        let bucket = cfg.resolve_bucket(None)?;
        let expires = match expires_secs {
            Some(s) if s > 0 => (s as u32).clamp(1, 604_800),
            _ => 3600,
        };
        let host = cfg.endpoint.host_header(Some(&bucket), cfg.path_style);
        let canonical_uri = cfg
            .endpoint
            .canonical_uri(Some(&bucket), Some(key_trimmed), cfg.path_style);

        let mut extra_headers: Vec<(&str, &str)> = Vec::new();
        if let Some(ct) = content_type.map(str::trim).filter(|s| !s.is_empty()) {
            extra_headers.push(("content-type", ct));
        }

        let signed = presign_url(
            method,
            &cfg.endpoint.scheme,
            &host,
            &canonical_uri,
            &[],
            &extra_headers,
            expires,
            &cfg.access_key,
            &cfg.secret_key,
            &cfg.region,
            Utc::now(),
        );
        Ok(signed.url)
    }

    pub fn presign_get_url(&self, key: &str, expires_secs: Option<i32>) -> String {
        let res = self.presign_inner("GET", key, expires_secs, None);
        self.record_result(res).unwrap_or_default()
    }

    pub fn presign_put_url(
        &self,
        key: &str,
        expires_secs: Option<i32>,
        content_type: Option<&str>,
    ) -> String {
        let res = self.presign_inner("PUT", key, expires_secs, content_type);
        self.record_result(res).unwrap_or_default()
    }
}
