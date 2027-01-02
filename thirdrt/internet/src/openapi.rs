//! OpenAPI 3.0.3 自动规范生成与无外部资源依赖的内网离线交互式 API 文档页面（`/docs` + `/openapi.json`）。

use std::collections::{BTreeMap, HashSet};

use serde_json::{json, Map, Value};

use crate::http_server::{MiddlewareDef, RouteDef};

#[derive(Clone, Debug)]
pub struct OpenApiDocsConfig {
    pub doc_path: String,
    pub doc_path_trailing: String,
    pub spec_path: String,
    pub title: String,
    pub version: String,
    pub description: String,
}

impl OpenApiDocsConfig {
    pub fn new(doc_path: &str, title: &str, version: &str, description: &str) -> Self {
        let mut norm = doc_path.trim().to_string();
        if norm.is_empty() {
            norm = "/docs".to_string();
        }
        if !norm.starts_with('/') {
            norm.insert(0, '/');
        }
        while norm.len() > 1 && norm.ends_with('/') {
            norm.pop();
        }
        let doc_path_trailing = if norm == "/" {
            "/".to_string()
        } else {
            format!("{norm}/")
        };
        Self {
            doc_path: norm,
            doc_path_trailing,
            spec_path: "/openapi.json".to_string(),
            title: title.trim().to_string(),
            version: version.trim().to_string(),
            description: description.trim().to_string(),
        }
    }
}

/// 将路由模板（如 `/api/user/:id` 或 `/files/*path`）转换为 OpenAPI 路径（`/api/user/{id}`）并提取路径参数名列表。
pub fn normalize_openapi_path(pattern: &str) -> (String, Vec<String>) {
    let mut oa_segs = Vec::new();
    let mut params = Vec::new();
    let mut seen = HashSet::new();

    for raw in pattern.split('/').filter(|s| !s.is_empty()) {
        if let Some(name) = raw.strip_prefix(':') {
            if !name.is_empty() {
                oa_segs.push(format!("{{{name}}}"));
                if seen.insert(name.to_string()) {
                    params.push(name.to_string());
                }
                continue;
            }
        }
        if raw.starts_with('{') && raw.ends_with('}') && raw.len() > 2 {
            let name = &raw[1..raw.len() - 1];
            oa_segs.push(format!("{{{name}}}"));
            if seen.insert(name.to_string()) {
                params.push(name.to_string());
            }
            continue;
        }
        if raw == "*" || raw == "**" || raw.starts_with('*') {
            let trimmed = raw.trim_start_matches('*');
            let name = if trimmed.is_empty() { "wildcard" } else { trimmed };
            oa_segs.push(format!("{{{name}}}"));
            if seen.insert(name.to_string()) {
                params.push(name.to_string());
            }
            continue;
        }
        oa_segs.push(raw.to_string());
    }

    let oa_path = if oa_segs.is_empty() {
        "/".to_string()
    } else {
        format!("/{}", oa_segs.join("/"))
    };
    (oa_path, params)
}

fn parse_route_tags(tags: &str) -> Vec<String> {
    let list: Vec<String> = tags
        .split(|c| c == ',' || c == '|' || c == ';' || c == ' ')
        .map(|s| s.trim())
        .filter(|s| !s.is_empty())
        .map(|s| s.to_string())
        .collect();
    if list.is_empty() {
        vec!["default".to_string()]
    } else {
        list
    }
}

fn tag_hints_auth(tags: &[String]) -> bool {
    tags.iter().any(|t| {
        let low = t.to_ascii_lowercase();
        low.contains("auth")
            || low.contains("jwt")
            || low.contains("bearer")
            || low.contains("token")
            || low.contains("secure")
            || low.contains("protect")
            || t.contains("鉴权")
            || t.contains("认证")
            || t.contains("权限")
    })
}

fn route_has_auth_middleware(
    raw_pattern: &str,
    oa_path: &str,
    tags: &[String],
    middlewares: &[MiddlewareDef],
) -> bool {
    if tag_hints_auth(tags) {
        return true;
    }
    middlewares.iter().any(|mw| {
        let p = mw.prefix.trim();
        p.is_empty() || p == "/" || oa_path.starts_with(p) || raw_pattern.starts_with(p)
    })
}

fn build_operation_id(method_lower: &str, oa_path: &str, used: &mut HashSet<String>) -> String {
    let mut base = String::from(method_lower);
    let mut has_seg = false;
    for seg in oa_path.split('/').filter(|s| !s.is_empty()) {
        has_seg = true;
        base.push('_');
        let is_param = seg.starts_with('{') && seg.ends_with('}') && seg.len() > 2;
        if is_param {
            base.push_str("by_");
            let inner = &seg[1..seg.len() - 1];
            push_sanitized_ident(&mut base, inner);
        } else {
            push_sanitized_ident(&mut base, seg);
        }
    }
    if !has_seg {
        base.push_str("_root");
    }
    if used.insert(base.clone()) {
        return base;
    }
    let mut seq = 2usize;
    loop {
        let cand = format!("{base}_{seq}");
        if used.insert(cand.clone()) {
            return cand;
        }
        seq += 1;
    }
}

fn push_sanitized_ident(out: &mut String, s: &str) {
    let mut pushed = false;
    for ch in s.chars() {
        if ch.is_ascii_alphanumeric() || ch == '_' {
            out.push(ch.to_ascii_lowercase());
            pushed = true;
        } else if ch == '-' || ch == '.' {
            out.push('_');
            pushed = true;
        }
    }
    if !pushed {
        out.push_str("seg");
    }
}

fn expand_methods(raw_method: &str) -> Vec<&'static str> {
    match raw_method.trim().to_ascii_uppercase().as_str() {
        "GET" => vec!["get"],
        "POST" => vec!["post"],
        "PUT" => vec!["put"],
        "DELETE" => vec!["delete"],
        "PATCH" => vec!["patch"],
        "HEAD" => vec!["head"],
        "OPTIONS" => vec!["options"],
        "TRACE" => vec!["trace"],
        "ANY" | "*" | "" => vec!["get", "post", "put", "delete", "patch"],
        _ => vec!["get"],
    }
}

/// 根据服务器当前已注册路由与中间件生成标准 OpenAPI 3.0.3 JSON 规范。
#[allow(clippy::too_many_arguments)]
pub fn generate_openapi_spec(
    routes: &[RouteDef],
    middlewares: &[MiddlewareDef],
    title: &str,
    version: &str,
    description: &str,
    server_url: &str,
    code_key: &str,
    msg_key: &str,
    data_key: &str,
) -> String {
    let eff_title = if title.trim().is_empty() {
        "OpenEasy API"
    } else {
        title.trim()
    };
    let eff_version = if version.trim().is_empty() {
        "1.0.0"
    } else {
        version.trim()
    };
    let eff_server = if server_url.trim().is_empty() {
        "/"
    } else {
        server_url.trim()
    };

    let mut info = Map::new();
    info.insert("title".to_string(), Value::String(eff_title.to_string()));
    info.insert("version".to_string(), Value::String(eff_version.to_string()));
    if !description.trim().is_empty() {
        info.insert(
            "description".to_string(),
            Value::String(description.trim().to_string()),
        );
    }

    let mut all_tags_order: Vec<String> = Vec::new();
    let mut all_tags_seen: HashSet<String> = HashSet::new();
    let mut used_op_ids: HashSet<String> = HashSet::new();
    let mut paths_map: BTreeMap<String, Map<String, Value>> = BTreeMap::new();

    for route in routes {
        let (oa_path, path_params) = normalize_openapi_path(&route.pattern);
        let tags = parse_route_tags(&route.tags);
        for t in &tags {
            if all_tags_seen.insert(t.clone()) {
                all_tags_order.push(t.clone());
            }
        }
        let needs_auth = route_has_auth_middleware(&route.pattern, &oa_path, &tags, middlewares);
        let is_wildcard_method = matches!(
            route.method.trim().to_ascii_uppercase().as_str(),
            "ANY" | "*" | ""
        );

        let path_item = paths_map.entry(oa_path.clone()).or_default();
        for m in expand_methods(&route.method) {
            if is_wildcard_method && path_item.contains_key(m) {
                continue;
            }
            let op_id = build_operation_id(m, &oa_path, &mut used_op_ids);
            let mut op = Map::new();
            op.insert("operationId".to_string(), Value::String(op_id));
            op.insert(
                "summary".to_string(),
                Value::String(format!("{} {}", m.to_ascii_uppercase(), oa_path)),
            );
            op.insert(
                "tags".to_string(),
                Value::Array(tags.iter().cloned().map(Value::String).collect()),
            );

            if !path_params.is_empty() {
                let param_objs: Vec<Value> = path_params
                    .iter()
                    .map(|p| {
                        json!({
                            "name": p,
                            "in": "path",
                            "required": true,
                            "schema": { "type": "string" }
                        })
                    })
                    .collect();
                op.insert("parameters".to_string(), Value::Array(param_objs));
            }

            if matches!(m, "post" | "put" | "patch") {
                op.insert(
                    "requestBody".to_string(),
                    json!({
                        "required": false,
                        "content": {
                            "application/json": {
                                "schema": {
                                    "type": "object",
                                    "additionalProperties": true
                                }
                            }
                        }
                    }),
                );
            }

            let mut ok_props = Map::new();
            ok_props.insert(
                code_key.to_string(),
                json!({ "type": "integer", "example": 0 }),
            );
            ok_props.insert(
                msg_key.to_string(),
                json!({ "type": "string", "example": "ok" }),
            );
            ok_props.insert(
                data_key.to_string(),
                json!({ "type": "object", "additionalProperties": true }),
            );

            let mut responses = Map::new();
            responses.insert(
                "200".to_string(),
                json!({
                    "description": "OK",
                    "content": {
                        "application/json": {
                            "schema": {
                                "type": "object",
                                "properties": Value::Object(ok_props)
                            }
                        }
                    }
                }),
            );

            if needs_auth {
                op.insert("security".to_string(), json!([{ "BearerAuth": [] }]));
                responses.insert(
                    "401".to_string(),
                    json!({
                        "description": "Unauthorized",
                        "content": {
                            "application/json": {
                                "schema": {
                                    "type": "object",
                                    "properties": {
                                        code_key: { "type": "integer", "example": 401 },
                                        msg_key: { "type": "string", "example": "unauthorized" }
                                    }
                                }
                            }
                        }
                    }),
                );
            }

            op.insert("responses".to_string(), Value::Object(responses));
            path_item.insert(m.to_string(), Value::Object(op));
        }
    }

    let mut paths_json = Map::new();
    for (p, item) in paths_map {
        paths_json.insert(p, Value::Object(item));
    }

    let tags_json: Vec<Value> = all_tags_order
        .into_iter()
        .map(|name| json!({ "name": name }))
        .collect();

    let mut doc = Map::new();
    doc.insert("openapi".to_string(), Value::String("3.0.3".to_string()));
    doc.insert("info".to_string(), Value::Object(info));
    doc.insert("servers".to_string(), json!([{ "url": eff_server }]));
    if !tags_json.is_empty() {
        doc.insert("tags".to_string(), Value::Array(tags_json));
    }
    doc.insert("paths".to_string(), Value::Object(paths_json));
    doc.insert(
        "components".to_string(),
        json!({
            "securitySchemes": {
                "BearerAuth": {
                    "type": "http",
                    "scheme": "bearer",
                    "bearerFormat": "JWT"
                }
            }
        }),
    );

    serde_json::to_string_pretty(&Value::Object(doc)).unwrap_or_else(|_| "{}".to_string())
}

fn escape_html(s: &str) -> String {
    let mut out = String::with_capacity(s.len());
    for ch in s.chars() {
        match ch {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '"' => out.push_str("&quot;"),
            '\'' => out.push_str("&#39;"),
            _ => out.push(ch),
        }
    }
    out
}

/// 生成无外部资源依赖、内网离线可用的单页交互式 OpenAPI 3.0.3 文档查看与在线调试器 HTML。
pub fn render_openapi_docs_html(title: &str, spec_path: &str) -> String {
    let safe_title = escape_html(if title.trim().is_empty() {
        "OpenEasy API Docs"
    } else {
        title.trim()
    });
    let safe_spec_json =
        serde_json::to_string(spec_path).unwrap_or_else(|_| "\"/openapi.json\"".to_string());
    let safe_spec_href = escape_html(spec_path);

    let template = r##"<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width, initial-scale=1" />
<title>__TITLE__</title>
<style>
  :root {
    --bg: #0f172a;
    --panel: #1e293b;
    --panel-2: #0b1220;
    --border: #334155;
    --text: #e2e8f0;
    --muted: #94a3b8;
    --accent: #38bdf8;
    --get: #2563eb;
    --post: #16a34a;
    --put: #d97706;
    --delete: #dc2626;
    --patch: #7c3aed;
    --other: #475569;
  }
  * { box-sizing: border-box; }
  body {
    margin: 0;
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, "PingFang SC", "Microsoft YaHei", sans-serif;
    background: var(--bg);
    color: var(--text);
    line-height: 1.5;
  }
  a { color: var(--accent); text-decoration: none; }
  a:hover { text-decoration: underline; }
  header {
    background: linear-gradient(135deg, #0b1220 0%, #172554 100%);
    border-bottom: 1px solid var(--border);
    padding: 20px 28px;
  }
  .header-top {
    max-width: 1120px;
    margin: 0 auto;
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
  }
  .title-wrap h1 { margin: 0; font-size: 24px; font-weight: 700; display: inline-flex; align-items: center; gap: 10px; }
  .pill {
    font-size: 12px;
    padding: 2px 9px;
    border-radius: 999px;
    background: rgba(56, 189, 248, 0.16);
    border: 1px solid rgba(56, 189, 248, 0.4);
    color: #7dd3fc;
    font-weight: 600;
  }
  .desc { margin: 6px 0 0; color: var(--muted); font-size: 14px; }
  .toolbar {
    max-width: 1120px;
    margin: 16px auto 0;
    display: flex;
    flex-wrap: wrap;
    gap: 10px;
    align-items: center;
  }
  input[type="text"], input[type="password"], textarea {
    background: var(--panel-2);
    border: 1px solid var(--border);
    border-radius: 6px;
    color: var(--text);
    padding: 8px 10px;
    font-size: 13px;
    font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
  }
  input:focus, textarea:focus { outline: none; border-color: var(--accent); }
  .toolbar input { flex: 1 1 240px; }
  .btn {
    border: 1px solid var(--border);
    background: #1d4ed8;
    color: #fff;
    padding: 8px 14px;
    border-radius: 6px;
    cursor: pointer;
    font-size: 13px;
    font-weight: 600;
  }
  .btn:hover { background: #2563eb; }
  .btn-secondary { background: var(--panel); color: var(--text); }
  .btn-secondary:hover { background: #283548; }
  main { max-width: 1120px; margin: 22px auto 64px; padding: 0 20px; }
  .tag-section { margin-bottom: 22px; }
  .tag-header {
    display: flex;
    align-items: center;
    justify-content: space-between;
    padding: 10px 14px;
    background: var(--panel);
    border: 1px solid var(--border);
    border-radius: 8px;
    cursor: pointer;
    user-select: none;
  }
  .tag-header h2 { margin: 0; font-size: 16px; display: flex; align-items: center; gap: 8px; }
  .tag-body { margin-top: 8px; display: flex; flex-direction: column; gap: 8px; }
  .tag-body.collapsed { display: none; }
  .op-card {
    border: 1px solid var(--border);
    border-radius: 8px;
    background: rgba(30, 41, 59, 0.7);
    overflow: hidden;
  }
  .op-head {
    display: flex;
    align-items: center;
    gap: 12px;
    padding: 10px 14px;
    cursor: pointer;
  }
  .op-head:hover { background: rgba(51, 65, 85, 0.35); }
  .method {
    min-width: 68px;
    text-align: center;
    padding: 3px 8px;
    border-radius: 5px;
    font-size: 12px;
    font-weight: 700;
    color: #fff;
    text-transform: uppercase;
    letter-spacing: 0.4px;
  }
  .m-get { background: var(--get); }
  .m-post { background: var(--post); }
  .m-put { background: var(--put); }
  .m-delete { background: var(--delete); }
  .m-patch { background: var(--patch); }
  .m-other { background: var(--other); }
  .op-path {
    font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
    font-size: 14px;
    font-weight: 600;
    color: #f8fafc;
    word-break: break-all;
  }
  .op-path .param-tok { color: #fbbf24; }
  .op-meta { margin-left: auto; display: flex; align-items: center; gap: 8px; color: var(--muted); font-size: 12px; }
  .lock-badge {
    font-size: 11px;
    padding: 2px 7px;
    border-radius: 4px;
    background: rgba(245, 158, 11, 0.16);
    border: 1px solid rgba(245, 158, 11, 0.4);
    color: #fcd34d;
  }
  .op-panel {
    display: none;
    border-top: 1px solid var(--border);
    padding: 14px 16px 16px;
    background: var(--panel-2);
  }
  .op-panel.open { display: block; }
  .grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(220px, 1fr)); gap: 10px; margin-bottom: 12px; }
  .field label { display: block; font-size: 12px; color: var(--muted); margin-bottom: 4px; }
  .field input, .field textarea { width: 100%; }
  .req-star { color: #f87171; margin-left: 3px; }
  .resp-box {
    margin-top: 12px;
    border: 1px solid var(--border);
    border-radius: 6px;
    padding: 10px 12px;
    background: #060b16;
  }
  .resp-bar { display: flex; align-items: center; gap: 10px; font-size: 12px; margin-bottom: 8px; }
  .status-ok { color: #4ade80; font-weight: 700; }
  .status-err { color: #f87171; font-weight: 700; }
  pre {
    margin: 0;
    white-space: pre-wrap;
    word-break: break-word;
    font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace;
    font-size: 12px;
    color: #cbd5e1;
    max-height: 360px;
    overflow: auto;
  }
  .empty { text-align: center; padding: 48px 16px; color: var(--muted); }
</style>
</head>
<body>
<header>
  <div class="header-top">
    <div class="title-wrap">
      <h1><span id="api-title">__TITLE__</span> <span id="api-ver" class="pill">1.0.0</span> <span class="pill">OpenAPI 3.0.3</span></h1>
      <p id="api-desc" class="desc"></p>
    </div>
    <div>
      <a class="btn btn-secondary" href="__SPEC_HREF__" target="_blank" rel="noopener">OpenAPI JSON</a>
    </div>
  </div>
  <div class="toolbar">
    <input id="filter-input" type="text" placeholder="Filter endpoints by path, method, tag..." />
    <input id="bearer-input" type="password" placeholder="Bearer Token (optional, auto-sent as Authorization header)" />
    <button id="toggle-token" class="btn btn-secondary" type="button">Show/Hide Token</button>
  </div>
</header>
<main id="app"><div class="empty">Loading OpenAPI specification...</div></main>
<script>
(function() {
  const SPEC_URL = __SPEC_JSON__;
  const app = document.getElementById('app');
  const filterInput = document.getElementById('filter-input');
  const bearerInput = document.getElementById('bearer-input');
  const toggleToken = document.getElementById('toggle-token');
  let specData = null;

  try {
    const saved = sessionStorage.getItem('openeasy_openapi_bearer');
    if (saved) bearerInput.value = saved;
  } catch (_) {}
  bearerInput.addEventListener('input', () => {
    try { sessionStorage.setItem('openeasy_openapi_bearer', bearerInput.value); } catch (_) {}
  });
  toggleToken.addEventListener('click', () => {
    bearerInput.type = bearerInput.type === 'password' ? 'text' : 'password';
  });

  function esc(s) {
    return String(s == null ? '' : s)
      .replace(/&/g, '&amp;').replace(/</g, '&lt;')
      .replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }
  function methodClass(m) {
    const k = m.toLowerCase();
    return ['get','post','put','delete','patch'].includes(k) ? ('m-' + k) : 'm-other';
  }
  function formatPath(p) {
    return esc(p).replace(/\{([^}]+)\}/g, '<span class="param-tok">{$1}</span>');
  }

  function render() {
    if (!specData) return;
    const kw = (filterInput.value || '').trim().toLowerCase();
    const groups = new Map();
    const paths = specData.paths || {};
    const methodsOrder = ['get','post','put','delete','patch','head','options','trace'];

    for (const [path, item] of Object.entries(paths)) {
      if (!item || typeof item !== 'object') continue;
      for (const m of methodsOrder) {
        const op = item[m];
        if (!op) continue;
        const tags = (Array.isArray(op.tags) && op.tags.length) ? op.tags : ['default'];
        const searchHay = (m + ' ' + path + ' ' + (op.summary || '') + ' ' + tags.join(' ')).toLowerCase();
        if (kw && !searchHay.includes(kw)) continue;
        for (const tag of tags) {
          if (!groups.has(tag)) groups.set(tag, []);
          groups.get(tag).push({ method: m.toUpperCase(), path, op });
        }
      }
    }

    if (groups.size === 0) {
      app.innerHTML = '<div class="empty">No matching endpoints registered.</div>';
      return;
    }

    app.innerHTML = '';
    for (const [tag, ops] of groups.entries()) {
      const sec = document.createElement('section');
      sec.className = 'tag-section';
      sec.innerHTML =
        '<div class="tag-header"><h2>' + esc(tag) + ' <span class="pill">' + ops.length + '</span></h2><span class="muted">▾</span></div>' +
        '<div class="tag-body"></div>';
      const body = sec.querySelector('.tag-body');
      sec.querySelector('.tag-header').addEventListener('click', () => body.classList.toggle('collapsed'));

      for (const entry of ops) {
        const card = buildOpCard(entry);
        body.appendChild(card);
      }
      app.appendChild(sec);
    }
  }

  function buildOpCard(entry) {
    const { method, path, op } = entry;
    const params = Array.isArray(op.parameters) ? op.parameters : [];
    const hasBody = !!op.requestBody || ['POST','PUT','PATCH'].includes(method);
    const hasAuth = Array.isArray(op.security) && op.security.length > 0;
    const respCodes = Object.keys(op.responses || {}).join(', ');

    const card = document.createElement('div');
    card.className = 'op-card';
    card.innerHTML =
      '<div class="op-head">' +
        '<span class="method ' + methodClass(method) + '">' + esc(method) + '</span>' +
        '<span class="op-path">' + formatPath(path) + '</span>' +
        '<span class="op-meta">' +
          (hasAuth ? '<span class="lock-badge">Bearer Auth</span>' : '') +
          '<span>' + esc(op.operationId || '') + '</span>' +
        '</span>' +
      '</div>' +
      '<div class="op-panel">' +
        '<div class="grid param-grid"></div>' +
        '<div class="grid">' +
          '<div class="field"><label>Query String (optional, e.g. page=1&amp;size=20)</label><input type="text" class="q-input" placeholder="key=value&amp;..." /></div>' +
          '<div class="field"><label>Extra Headers (optional, one Key: Value per line)</label><textarea rows="2" class="h-input" placeholder="X-Custom: value"></textarea></div>' +
        '</div>' +
        (hasBody ? '<div class="field" style="margin-bottom:12px"><label>Request Body (JSON)</label><textarea rows="4" class="b-input">{}</textarea></div>' : '') +
        '<div style="display:flex;align-items:center;gap:10px;flex-wrap:wrap">' +
          '<button type="button" class="btn try-btn">Try it out &rarr; Send</button>' +
          '<span style="font-size:12px;color:var(--muted)">Responses: ' + esc(respCodes || '200') + '</span>' +
        '</div>' +
        '<div class="resp-box" style="display:none">' +
          '<div class="resp-bar"><span class="resp-status"></span><span class="resp-time" style="color:var(--muted)"></span><span class="resp-url" style="color:var(--muted);margin-left:auto"></span></div>' +
          '<pre class="resp-headers" style="margin-bottom:8px;color:#94a3b8"></pre>' +
          '<pre class="resp-body"></pre>' +
        '</div>' +
      '</div>';

    const head = card.querySelector('.op-head');
    const panel = card.querySelector('.op-panel');
    head.addEventListener('click', () => panel.classList.toggle('open'));

    const pGrid = card.querySelector('.param-grid');
    if (params.length === 0) {
      pGrid.style.display = 'none';
    } else {
      for (const p of params) {
        const f = document.createElement('div');
        f.className = 'field';
        f.innerHTML = '<label>' + esc(p.name) + ' (' + esc(p.in || 'path') + ')' + (p.required ? '<span class="req-star">*</span>' : '') + '</label>' +
          '<input type="text" data-param="' + esc(p.name) + '" placeholder="' + esc(p.name) + '" />';
        pGrid.appendChild(f);
      }
    }

    card.querySelector('.try-btn').addEventListener('click', async () => {
      let url = path;
      for (const inp of card.querySelectorAll('input[data-param]')) {
        const name = inp.getAttribute('data-param');
        const val = inp.value.trim();
        url = url.replace('{' + name + '}', encodeURIComponent(val || name));
      }
      const q = (card.querySelector('.q-input').value || '').trim().replace(/^\?/, '');
      if (q) url += (url.includes('?') ? '&' : '?') + q;

      const serverBase = (specData.servers && specData.servers[0] && specData.servers[0].url) ? specData.servers[0].url : '/';
      if (serverBase && serverBase !== '/') {
        url = serverBase.replace(/\/$/, '') + url;
      }

      const headers = {};
      const token = (bearerInput.value || '').trim();
      if (token) headers['Authorization'] = token.toLowerCase().startsWith('bearer ') ? token : ('Bearer ' + token);
      const rawH = (card.querySelector('.h-input').value || '').split('\n');
      for (const line of rawH) {
        const idx = line.indexOf(':');
        if (idx > 0) headers[line.slice(0, idx).trim()] = line.slice(idx + 1).trim();
      }

      const opts = { method, headers };
      const bodyEl = card.querySelector('.b-input');
      if (bodyEl && !['GET','HEAD'].includes(method)) {
        const txt = bodyEl.value;
        if (txt.trim().length > 0) {
          if (!Object.keys(headers).some(k => k.toLowerCase() === 'content-type')) {
            headers['Content-Type'] = 'application/json';
          }
          opts.body = txt;
        }
      }

      const box = card.querySelector('.resp-box');
      const stEl = card.querySelector('.resp-status');
      const tmEl = card.querySelector('.resp-time');
      const urlEl = card.querySelector('.resp-url');
      const rhEl = card.querySelector('.resp-headers');
      const rbEl = card.querySelector('.resp-body');
      box.style.display = 'block';
      stEl.textContent = 'Sending...';
      stEl.className = 'resp-status';
      tmEl.textContent = '';
      urlEl.textContent = method + ' ' + url;
      rhEl.textContent = '';
      rbEl.textContent = '';

      const t0 = performance.now();
      try {
        const res = await fetch(url, opts);
        const dt = Math.round(performance.now() - t0);
        stEl.textContent = res.status + ' ' + res.statusText;
        stEl.className = 'resp-status ' + (res.ok ? 'status-ok' : 'status-err');
        tmEl.textContent = dt + ' ms';
        const hLines = [];
        res.headers.forEach((v, k) => hLines.push(k + ': ' + v));
        rhEl.textContent = hLines.join('\n');
        const text = await res.text();
        try {
          rbEl.textContent = JSON.stringify(JSON.parse(text), null, 2);
        } catch (_) {
          rbEl.textContent = text || '(empty body)';
        }
      } catch (err) {
        stEl.textContent = 'Network Error';
        stEl.className = 'resp-status status-err';
        rbEl.textContent = String(err);
      }
    });

    return card;
  }

  filterInput.addEventListener('input', render);

  fetch(SPEC_URL)
    .then(r => { if (!r.ok) throw new Error('HTTP ' + r.status); return r.json(); })
    .then(data => {
      specData = data;
      if (data.info) {
        if (data.info.title) {
          document.getElementById('api-title').textContent = data.info.title;
          document.title = data.info.title;
        }
        if (data.info.version) document.getElementById('api-ver').textContent = data.info.version;
        if (data.info.description) document.getElementById('api-desc').textContent = data.info.description;
      }
      render();
    })
    .catch(err => {
      app.innerHTML = '<div class="empty">Failed to load ' + esc(SPEC_URL) + ': ' + esc(err) + '</div>';
    });
})();
</script>
</body>
</html>
"##;

    template
        .replace("__TITLE__", &safe_title)
        .replace("__SPEC_HREF__", &safe_spec_href)
        .replace("__SPEC_JSON__", &safe_spec_json)
}
