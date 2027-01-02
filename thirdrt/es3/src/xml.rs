//! 轻量级内置 S3 XML 解析与构造器（无外部 XML 库依赖）。
//!
//! 覆盖：
//! - `ListObjectsV2`（`<ListBucketResult>`）解析；
//! - 分片上传初始化 `<InitiateMultipartUploadResult>`（`<UploadId>`）解析；
//! - 分片上传完成 `<CompleteMultipartUpload>` XML 构造；
//! - 建桶 `<CreateBucketConfiguration>` XML 构造；
//! - S3 错误响应 `<Error>`（`<Code>` / `<Message>`）提取；
//! - 单遍 XML 实体转义/反转义与 ETag 引号清理。

/// `ListObjectsV2` 单条对象条目。
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ListedObject {
    pub key: String,
    pub size: u64,
    pub etag: String,
    pub last_modified: String,
}

/// `ListObjectsV2` 解析结果。
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ListObjectsV2Result {
    pub items: Vec<ListedObject>,
    pub is_truncated: bool,
    pub next_token: String,
}

/// 去除 ETag 首尾空白与外层双引号。
pub fn strip_etag_quotes(raw: &str) -> String {
    let s = raw.trim();
    if s.len() >= 2 && s.starts_with('"') && s.ends_with('"') {
        s[1..s.len() - 1].to_string()
    } else {
        s.to_string()
    }
}

/// 转义 XML 特殊字符。
pub fn xml_escape(input: &str) -> String {
    let mut out = String::with_capacity(input.len() + 16);
    for ch in input.chars() {
        match ch {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '"' => out.push_str("&quot;"),
            '\'' => out.push_str("&apos;"),
            _ => out.push(ch),
        }
    }
    out
}

/// 单遍反转义 XML 实体（支持命名实体与十进制/十六进制数字字符引用）。
pub fn xml_unescape(input: &str) -> String {
    if !input.contains('&') {
        return input.to_string();
    }
    let mut out = String::with_capacity(input.len());
    let mut rest = input;
    while let Some(amp) = rest.find('&') {
        out.push_str(&rest[..amp]);
        let after = &rest[amp + 1..];
        if let Some(semi) = after.find(';') {
            let entity = &after[..semi];
            let decoded = match entity {
                "amp" => Some('&'),
                "lt" => Some('<'),
                "gt" => Some('>'),
                "quot" => Some('"'),
                "apos" => Some('\''),
                _ if entity.starts_with("#x") || entity.starts_with("#X") => {
                    u32::from_str_radix(&entity[2..], 16)
                        .ok()
                        .and_then(char::from_u32)
                }
                _ if entity.starts_with('#') => {
                    entity[1..].parse::<u32>().ok().and_then(char::from_u32)
                }
                _ => None,
            };
            if let Some(ch) = decoded {
                out.push(ch);
                rest = &after[semi + 1..];
                continue;
            }
        }
        out.push('&');
        rest = after;
    }
    out.push_str(rest);
    out
}

fn tag_name_matches(raw_name: &str, target: &str) -> bool {
    if raw_name == target {
        return true;
    }
    if let Some((_, local)) = raw_name.rsplit_once(':') {
        return local == target;
    }
    false
}

/// 在 `xml` 中查找指定标签（兼容命名空间前缀与属性）的全部内部原始片段。
pub fn find_all_tag_blocks<'a>(xml: &'a str, tag: &str) -> Vec<&'a str> {
    let mut out = Vec::new();
    let bytes = xml.as_bytes();
    let mut pos = 0usize;

    while pos < bytes.len() {
        let Some(rel_lt) = xml[pos..].find('<') else {
            break;
        };
        let lt = pos + rel_lt;
        if lt + 1 >= bytes.len() {
            break;
        }
        let next_b = bytes[lt + 1];
        // 跳过注释、CDATA、处理指令与闭合标签
        if next_b == b'!' {
            if xml[lt..].starts_with("<![CDATA[") {
                if let Some(end) = xml[lt + 9..].find("]]>") {
                    pos = lt + 9 + end + 3;
                    continue;
                }
                break;
            }
            if xml[lt..].starts_with("<!--") {
                if let Some(end) = xml[lt + 4..].find("-->") {
                    pos = lt + 4 + end + 3;
                    continue;
                }
                break;
            }
            pos = lt + 2;
            continue;
        }
        if next_b == b'?' || next_b == b'/' {
            pos = lt + 2;
            continue;
        }

        let Some(rel_gt) = xml[lt + 1..].find('>') else {
            break;
        };
        let gt = lt + 1 + rel_gt;
        let open_inner = &xml[lt + 1..gt];
        let self_closing = open_inner.ends_with('/');
        let open_trimmed = if self_closing {
            open_inner[..open_inner.len() - 1].trim_end()
        } else {
            open_inner
        };
        let raw_name = open_trimmed
            .split(|c: char| c.is_ascii_whitespace())
            .next()
            .unwrap_or("");

        if !tag_name_matches(raw_name, tag) {
            pos = gt + 1;
            continue;
        }

        if self_closing {
            out.push("");
            pos = gt + 1;
            continue;
        }

        // 查找匹配的闭合标签（按嵌套深度计数）
        let content_start = gt + 1;
        let mut search = content_start;
        let mut depth = 1usize;
        let mut found_end = None;

        while search < bytes.len() {
            let Some(r) = xml[search..].find('<') else {
                break;
            };
            let p = search + r;
            if p + 1 >= bytes.len() {
                break;
            }
            if xml[p..].starts_with("<![CDATA[") {
                if let Some(end) = xml[p + 9..].find("]]>") {
                    search = p + 9 + end + 3;
                    continue;
                }
                break;
            }
            if xml[p..].starts_with("<!--") {
                if let Some(end) = xml[p + 4..].find("-->") {
                    search = p + 4 + end + 3;
                    continue;
                }
                break;
            }
            let Some(rg) = xml[p + 1..].find('>') else {
                break;
            };
            let pg = p + 1 + rg;
            let inner = &xml[p + 1..pg];
            if let Some(close_raw) = inner.strip_prefix('/') {
                let close_name = close_raw.trim();
                if tag_name_matches(close_name, tag) {
                    depth -= 1;
                    if depth == 0 {
                        found_end = Some((p, pg + 1));
                        break;
                    }
                }
            } else if !inner.ends_with('/') && !inner.starts_with('?') && !inner.starts_with('!') {
                let nested_name = inner
                    .split(|c: char| c.is_ascii_whitespace())
                    .next()
                    .unwrap_or("");
                if tag_name_matches(nested_name, tag) {
                    depth += 1;
                }
            }
            search = pg + 1;
        }

        if let Some((content_end, after_close)) = found_end {
            out.push(&xml[content_start..content_end]);
            pos = after_close;
        } else {
            break;
        }
    }

    out
}

/// 提取首个匹配标签的解码后文本内容（自动处理 CDATA 与 XML 实体）。
pub fn find_tag_text(xml: &str, tag: &str) -> Option<String> {
    let raw = find_all_tag_blocks(xml, tag).into_iter().next()?;
    let trimmed = raw.trim();
    if let Some(stripped) = trimmed.strip_prefix("<![CDATA[") {
        if let Some(inner) = stripped.strip_suffix("]]>") {
            return Some(inner.to_string());
        }
    }
    Some(xml_unescape(raw))
}

/// 解析分片上传初始化响应中的 `<UploadId>`。
pub fn parse_initiate_multipart_upload(xml: &str) -> Result<String, String> {
    let id = find_tag_text(xml, "UploadId")
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
        .ok_or_else(|| "S3 初始化分片上传响应缺少 <UploadId>".to_string())?;
    Ok(id)
}

/// 构造 `CompleteMultipartUpload` 请求体 XML。
pub fn build_complete_multipart_upload(parts: &[(u32, String)]) -> String {
    let mut xml = String::with_capacity(64 + parts.len() * 80);
    xml.push_str("<CompleteMultipartUpload>");
    for (part_number, etag) in parts {
        xml.push_str("<Part><PartNumber>");
        xml.push_str(&part_number.to_string());
        xml.push_str("</PartNumber><ETag>");
        xml.push_str(&xml_escape(etag));
        xml.push_str("</ETag></Part>");
    }
    xml.push_str("</CompleteMultipartUpload>");
    xml
}

/// 构造非 `us-east-1` 区域的 `CreateBucketConfiguration` 请求体 XML。
pub fn build_create_bucket_configuration(region: &str) -> String {
    format!(
        "<CreateBucketConfiguration xmlns=\"http://s3.amazonaws.com/doc/2006-03-01/\"><LocationConstraint>{}</LocationConstraint></CreateBucketConfiguration>",
        xml_escape(region)
    )
}

/// 解析 `ListObjectsV2` 响应 XML。
pub fn parse_list_objects_v2(xml: &str) -> ListObjectsV2Result {
    let is_truncated = find_tag_text(xml, "IsTruncated")
        .map(|s| s.trim().eq_ignore_ascii_case("true"))
        .unwrap_or(false);
    let next_token = find_tag_text(xml, "NextContinuationToken")
        .map(|s| s.trim().to_string())
        .unwrap_or_default();

    let mut items = Vec::new();
    for block in find_all_tag_blocks(xml, "Contents") {
        let key = find_tag_text(block, "Key").unwrap_or_default();
        let size = find_tag_text(block, "Size")
            .and_then(|s| s.trim().parse::<u64>().ok())
            .unwrap_or(0);
        let etag = find_tag_text(block, "ETag")
            .map(|s| strip_etag_quotes(&s))
            .unwrap_or_default();
        let last_modified = find_tag_text(block, "LastModified")
            .map(|s| s.trim().to_string())
            .unwrap_or_default();
        items.push(ListedObject {
            key,
            size,
            etag,
            last_modified,
        });
    }

    ListObjectsV2Result {
        items,
        is_truncated,
        next_token,
    }
}

/// 从 S3 XML 响应体中解析 `<Error>`（返回 `(Code, Message)`）。
pub fn parse_s3_error(xml: &str) -> Option<(String, String)> {
    let err_block = find_all_tag_blocks(xml, "Error").into_iter().next()?;
    let code = find_tag_text(err_block, "Code")
        .map(|s| s.trim().to_string())
        .unwrap_or_default();
    let msg = find_tag_text(err_block, "Message")
        .map(|s| s.trim().to_string())
        .unwrap_or_default();
    if code.is_empty() && msg.is_empty() {
        None
    } else {
        Some((code, msg))
    }
}
