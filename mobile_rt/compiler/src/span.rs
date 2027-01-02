//! Source spans, compilation targets, and formatted diagnostics.

use std::fmt;

/// A single concrete compilation target platform.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Target {
    Android,
    Harmony,
}

impl Target {
    /// Canonical lowercase identifier matching `mobile_core.json`.
    pub fn as_str(self) -> &'static str {
        match self {
            Target::Android => "android",
            Target::Harmony => "harmony",
        }
    }

    /// Human-readable display label.
    pub fn display_name(self) -> &'static str {
        match self {
            Target::Android => "Android",
            Target::Harmony => "HarmonyOS",
        }
    }

    /// Chinese conditional compilation keyword for this target.
    pub fn zh_keyword(self) -> &'static str {
        match self {
            Target::Android => "安卓",
            Target::Harmony => "鸿蒙",
        }
    }

    /// Parse target token from source or CLI (`安卓`/`android`/`鸿蒙`/`harmony`/`harmonyos`).
    pub fn parse_loose(raw: &str) -> Option<Self> {
        let trimmed = raw.trim();
        match trimmed {
            "安卓" => Some(Target::Android),
            "鸿蒙" => Some(Target::Harmony),
            other => match other.to_ascii_lowercase().as_str() {
                "android" | "android-compose" => Some(Target::Android),
                "harmony" | "harmonyos" | "harmony-arkui" | "ohos" => Some(Target::Harmony),
                _ => None,
            },
        }
    }
}

impl fmt::Display for Target {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(self.display_name())
    }
}

/// Target selection flag accepted by CLI commands.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TargetSelection {
    Android,
    Harmony,
    Both,
}

impl TargetSelection {
    pub fn parse(raw: &str) -> Result<Self, String> {
        match raw.trim().to_ascii_lowercase().as_str() {
            "android" | "安卓" => Ok(TargetSelection::Android),
            "harmony" | "harmonyos" | "鸿蒙" => Ok(TargetSelection::Harmony),
            "both" | "all" | "双端" => Ok(TargetSelection::Both),
            other => Err(format!(
                "无效的目标平台 '{other}'，可选值: android | harmony | both"
            )),
        }
    }

    pub fn targets(self) -> Vec<Target> {
        match self {
            TargetSelection::Android => vec![Target::Android],
            TargetSelection::Harmony => vec![Target::Harmony],
            TargetSelection::Both => vec![Target::Android, Target::Harmony],
        }
    }
}

/// 1-based source location span on a single line.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub struct Span {
    /// 1-based line number in the original source file.
    pub line: usize,
    /// 1-based Unicode character column where the token starts.
    pub col: usize,
    /// 1-based exclusive end column (at least `col + 1`).
    pub end_col: usize,
}

impl Span {
    pub fn new(line: usize, col: usize, end_col: usize) -> Self {
        let safe_end = if end_col > col { end_col } else { col + 1 };
        Self {
            line,
            col,
            end_col: safe_end,
        }
    }

    pub fn point(line: usize, col: usize) -> Self {
        Self::new(line, col, col + 1)
    }

    pub fn merge(self, other: Span) -> Span {
        if self.line == other.line {
            Span::new(self.line, self.col.min(other.col), self.end_col.max(other.end_col))
        } else if self.line < other.line {
            self
        } else {
            other
        }
    }
}

/// Diagnostic severity level.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Severity {
    Error,
    Warning,
}

impl Severity {
    pub fn label(self) -> &'static str {
        match self {
            Severity::Error => "error",
            Severity::Warning => "warning",
        }
    }
}

/// Structured compiler diagnostic with optional error code, source span, fix hint, and file override.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Diagnostic {
    pub severity: Severity,
    pub code: Option<String>,
    pub message: String,
    pub span: Option<Span>,
    pub hint: Option<String>,
    pub file: Option<String>,
}

impl Diagnostic {
    pub fn error(message: impl Into<String>, span: Option<Span>) -> Self {
        Self {
            severity: Severity::Error,
            code: None,
            message: message.into(),
            span,
            hint: None,
            file: None,
        }
    }

    pub fn warning(message: impl Into<String>, span: Option<Span>) -> Self {
        Self {
            severity: Severity::Warning,
            code: None,
            message: message.into(),
            span,
            hint: None,
            file: None,
        }
    }

    pub fn with_code(mut self, code: impl Into<String>) -> Self {
        self.code = Some(code.into());
        self
    }

    pub fn with_hint(mut self, hint: impl Into<String>) -> Self {
        self.hint = Some(hint.into());
        self
    }

    pub fn with_file(mut self, file: impl Into<String>) -> Self {
        self.file = Some(file.into());
        self
    }

    /// Render a rustc-style multi-line diagnostic with `file:line:col`, source line, and carets.
    pub fn render(&self, file_name: &str, source: &str) -> String {
        let mut out = String::new();
        out.push_str(self.severity.label());
        if let Some(ref code) = self.code {
            out.push('[');
            out.push_str(code);
            out.push(']');
        }
        out.push_str(": ");
        out.push_str(&self.message);
        out.push('\n');

        if let Some(span) = self.span {
            let line_num = span.line.max(1);
            let col_num = span.col.max(1);
            let gutter_width = line_num.to_string().len();
            let pad = " ".repeat(gutter_width);

            out.push_str(&format!("{pad} --> {file_name}:{line_num}:{col_num}\n"));

            if let Some(src_line) = source.lines().nth(line_num - 1) {
                let clean_line = src_line.trim_end_matches('\r');
                out.push_str(&format!("{pad} |\n"));
                out.push_str(&format!("{line_num} | {clean_line}\n"));

                let prefix_width = display_width_before_col(clean_line, col_num);
                let caret_len = display_width_range(clean_line, col_num, span.end_col).max(1);
                let spaces = " ".repeat(prefix_width);
                let carets = "^".repeat(caret_len);
                out.push_str(&format!("{pad} | {spaces}{carets}\n"));
            }

            if let Some(ref hint) = self.hint {
                out.push_str(&format!("{pad} = hint: {hint}\n"));
            }
        } else if let Some(ref hint) = self.hint {
            out.push_str(&format!("  = hint: {hint}\n"));
        }

        out
    }
}

/// Approximate terminal column width for characters before 1-based char column `col`.
fn display_width_before_col(line: &str, col: usize) -> usize {
    line.chars()
        .take(col.saturating_sub(1))
        .map(char_display_width)
        .sum()
}

/// Approximate terminal column width for `[start_col, end_col)` (1-based char indices).
fn display_width_range(line: &str, start_col: usize, end_col: usize) -> usize {
    let start_idx = start_col.saturating_sub(1);
    let count = end_col.saturating_sub(start_col).max(1);
    let width: usize = line
        .chars()
        .skip(start_idx)
        .take(count)
        .map(char_display_width)
        .sum();
    if width == 0 {
        count
    } else {
        width
    }
}

fn char_display_width(ch: char) -> usize {
    if ch == '\t' {
        4
    } else if ch.is_ascii() {
        1
    } else {
        // CJK wide characters generally occupy 2 cells in monospace terminals.
        2
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn renders_formatted_diagnostic_with_caret_and_hint() {
        let src = ".版本 2\n摘要 ＝ 取MD5 (“abc”)\n";
        let diag = Diagnostic::error("命令 '取MD5' 仅支持 Android 平台", Some(Span::new(2, 6, 9)))
            .with_hint("请使用 .条件判断开始 (安卓) 包裹");
        let rendered = diag.render("src/主页面.win.ez", src);
        assert!(rendered.contains("error: 命令 '取MD5' 仅支持 Android 平台"));
        assert!(rendered.contains("--> src/主页面.win.ez:2:6"));
        assert!(rendered.contains("2 | 摘要 ＝ 取MD5 (“abc”)"));
        assert!(rendered.contains("^^^^"));
        assert!(rendered.contains("= hint: 请使用 .条件判断开始 (安卓) 包裹"));
    }
}
