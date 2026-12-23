//! HTML5 DOM 与 CSS 选择器解析（网页解析器）。

use std::sync::RwLock;

use regex::Regex;
use scraper::{Html, Selector};

pub struct HtmlParserInner {
    raw_html: RwLock<String>,
}

impl HtmlParserInner {
    pub fn new() -> Self {
        Self {
            raw_html: RwLock::new(String::new()),
        }
    }

    pub fn parse(&self, html: &str) {
        *self.raw_html.write().unwrap_or_else(|e| e.into_inner()) = html.to_string();
    }

    fn with_doc<F, R>(&self, f: F) -> R
    where
        F: FnOnce(&Html) -> R,
    {
        let src = self.raw_html.read().unwrap_or_else(|e| e.into_inner()).clone();
        let doc = Html::parse_document(&src);
        f(&doc)
    }

    pub fn select_text(&self, css: &str) -> String {
        let Ok(sel) = Selector::parse(css) else {
            return String::new();
        };
        self.with_doc(|doc| {
            doc.select(&sel)
                .next()
                .map(|el| el.text().collect::<Vec<_>>().join("").trim().to_string())
                .unwrap_or_default()
        })
    }

    pub fn select_all_text_json(&self, css: &str) -> String {
        let Ok(sel) = Selector::parse(css) else {
            return "[]".to_string();
        };
        let list: Vec<String> = self.with_doc(|doc| {
            doc.select(&sel)
                .map(|el| el.text().collect::<Vec<_>>().join("").trim().to_string())
                .collect()
        });
        serde_json::to_string(&list).unwrap_or_else(|_| "[]".to_string())
    }

    pub fn select_attr(&self, css: &str, attr: &str) -> String {
        let Ok(sel) = Selector::parse(css) else {
            return String::new();
        };
        self.with_doc(|doc| {
            doc.select(&sel)
                .next()
                .and_then(|el| el.value().attr(attr))
                .unwrap_or("")
                .to_string()
        })
    }

    pub fn select_all_attr_json(&self, css: &str, attr: &str) -> String {
        let Ok(sel) = Selector::parse(css) else {
            return "[]".to_string();
        };
        let list: Vec<String> = self.with_doc(|doc| {
            doc.select(&sel)
                .filter_map(|el| el.value().attr(attr).map(|s| s.to_string()))
                .collect()
        });
        serde_json::to_string(&list).unwrap_or_else(|_| "[]".to_string())
    }

    pub fn select_html(&self, css: &str) -> String {
        let Ok(sel) = Selector::parse(css) else {
            return String::new();
        };
        self.with_doc(|doc| {
            doc.select(&sel)
                .next()
                .map(|el| el.html())
                .unwrap_or_default()
        })
    }

    pub fn select_inner_html(&self, css: &str) -> String {
        let Ok(sel) = Selector::parse(css) else {
            return String::new();
        };
        self.with_doc(|doc| {
            doc.select(&sel)
                .next()
                .map(|el| el.inner_html())
                .unwrap_or_default()
        })
    }

    pub fn select_count(&self, css: &str) -> i32 {
        let Ok(sel) = Selector::parse(css) else {
            return 0;
        };
        self.with_doc(|doc| doc.select(&sel).count() as i32)
    }

    pub fn regex_extract_json(&self, pattern: &str, override_text: Option<&str>) -> String {
        let Ok(re) = Regex::new(pattern) else {
            return "[]".to_string();
        };
        let owned;
        let haystack = match override_text {
            Some(s) if !s.is_empty() => s,
            _ => {
                owned = self.raw_html.read().unwrap_or_else(|e| e.into_inner()).clone();
                &owned
            }
        };
        let has_groups = re.captures_len() > 1;
        let mut results: Vec<serde_json::Value> = Vec::new();
        for cap in re.captures_iter(haystack) {
            if has_groups {
                let groups: Vec<String> = (1..cap.len())
                    .map(|i| cap.get(i).map(|m| m.as_str().to_string()).unwrap_or_default())
                    .collect();
                if groups.len() == 1 {
                    results.push(serde_json::Value::String(groups[0].clone()));
                } else {
                    results.push(serde_json::Value::Array(
                        groups.into_iter().map(serde_json::Value::String).collect(),
                    ));
                }
            } else if let Some(m) = cap.get(0) {
                results.push(serde_json::Value::String(m.as_str().to_string()));
            }
        }
        serde_json::to_string(&results).unwrap_or_else(|_| "[]".to_string())
    }
}
