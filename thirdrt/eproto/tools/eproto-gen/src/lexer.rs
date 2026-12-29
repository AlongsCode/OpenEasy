//! 纯 Rust `.proto` 词法分析器（支持 `//`、`/* ... */`、单双引号字符串、数字、符号）。

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum TokenKind {
    Ident(String),
    IntLit(i64),
    FloatLit(String),
    StrLit(String),
    Symbol(char),
    Eof,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Token {
    pub kind: TokenKind,
    pub line: usize,
    pub col: usize,
}

pub fn tokenize(src: &str) -> Result<Vec<Token>, String> {
    let input = src.strip_prefix('\u{FEFF}').unwrap_or(src);
    let chars: Vec<char> = input.chars().collect();
    let len = chars.len();
    let mut i = 0usize;
    let mut line = 1usize;
    let mut col = 1usize;
    let mut tokens = Vec::new();

    while i < len {
        let ch = chars[i];
        // 空白字符
        if ch.is_whitespace() {
            if ch == '\n' {
                line += 1;
                col = 1;
            } else {
                col += 1;
            }
            i += 1;
            continue;
        }

        // 单行注释 //
        if ch == '/' && i + 1 < len && chars[i + 1] == '/' {
            i += 2;
            col += 2;
            while i < len && chars[i] != '\n' {
                i += 1;
                col += 1;
            }
            continue;
        }

        // 多行注释 /* ... */
        if ch == '/' && i + 1 < len && chars[i + 1] == '*' {
            let start_line = line;
            let start_col = col;
            i += 2;
            col += 2;
            let mut closed = false;
            while i + 1 < len {
                if chars[i] == '*' && chars[i + 1] == '/' {
                    i += 2;
                    col += 2;
                    closed = true;
                    break;
                }
                if chars[i] == '\n' {
                    line += 1;
                    col = 1;
                } else {
                    col += 1;
                }
                i += 1;
            }
            if !closed {
                return Err(format!("第 {start_line} 行第 {start_col} 列：未闭合的多行注释 /*"));
            }
            continue;
        }

        // 字符串字面量 "..." 或 '...'
        if ch == '"' || ch == '\'' {
            let quote = ch;
            let start_line = line;
            let start_col = col;
            i += 1;
            col += 1;
            let mut s = String::new();
            let mut closed = false;
            while i < len {
                let c = chars[i];
                i += 1;
                col += 1;
                if c == quote {
                    closed = true;
                    break;
                }
                if c == '\\' && i < len {
                    let esc = chars[i];
                    i += 1;
                    col += 1;
                    match esc {
                        'n' => s.push('\n'),
                        'r' => s.push('\r'),
                        't' => s.push('\t'),
                        '\\' => s.push('\\'),
                        '"' => s.push('"'),
                        '\'' => s.push('\''),
                        '0' => s.push('\0'),
                        other => {
                            s.push('\\');
                            s.push(other);
                        }
                    }
                } else {
                    if c == '\n' {
                        line += 1;
                        col = 1;
                    }
                    s.push(c);
                }
            }
            if !closed {
                return Err(format!("第 {start_line} 行第 {start_col} 列：未闭合的字符串字面量"));
            }
            // 按 Protobuf 词法规范合并相邻字符串字面量
            if let Some(Token {
                kind: TokenKind::StrLit(prev),
                ..
            }) = tokens.last_mut()
            {
                prev.push_str(&s);
            } else {
                tokens.push(Token {
                    kind: TokenKind::StrLit(s),
                    line: start_line,
                    col: start_col,
                });
            }
            continue;
        }

        // 标识符
        if ch.is_ascii_alphabetic() || ch == '_' || !ch.is_ascii() {
            let start_line = line;
            let start_col = col;
            let mut ident = String::new();
            while i < len {
                let c = chars[i];
                if c.is_ascii_alphanumeric() || c == '_' || !c.is_ascii() {
                    ident.push(c);
                    i += 1;
                    col += 1;
                } else {
                    break;
                }
            }
            tokens.push(Token {
                kind: TokenKind::Ident(ident),
                line: start_line,
                col: start_col,
            });
            continue;
        }

        // 数字（含负号引导的整数/十六进制/浮点）
        let is_neg_num = ch == '-' && i + 1 < len && chars[i + 1].is_ascii_digit();
        if ch.is_ascii_digit() || is_neg_num {
            let start_line = line;
            let start_col = col;
            let mut raw = String::new();
            if ch == '-' {
                raw.push('-');
                i += 1;
                col += 1;
            }
            if i + 1 < len && chars[i] == '0' && (chars[i + 1] == 'x' || chars[i + 1] == 'X') {
                raw.push(chars[i]);
                raw.push(chars[i + 1]);
                i += 2;
                col += 2;
                while i < len && chars[i].is_ascii_hexdigit() {
                    raw.push(chars[i]);
                    i += 1;
                    col += 1;
                }
                let neg = raw.starts_with('-');
                let hex_part = raw.trim_start_matches('-').trim_start_matches("0x").trim_start_matches("0X");
                let mag = i64::from_str_radix(hex_part, 16)
                    .map_err(|_| format!("第 {start_line} 行第 {start_col} 列：无效十六进制整数 {raw}"))?;
                tokens.push(Token {
                    kind: TokenKind::IntLit(if neg { -mag } else { mag }),
                    line: start_line,
                    col: start_col,
                });
                continue;
            }
            let mut is_float = false;
            while i < len && (chars[i].is_ascii_digit() || chars[i] == '.') {
                if chars[i] == '.' {
                    is_float = true;
                }
                raw.push(chars[i]);
                i += 1;
                col += 1;
            }
            if i < len && (chars[i] == 'e' || chars[i] == 'E') {
                is_float = true;
                raw.push(chars[i]);
                i += 1;
                col += 1;
                if i < len && (chars[i] == '+' || chars[i] == '-') {
                    raw.push(chars[i]);
                    i += 1;
                    col += 1;
                }
                while i < len && chars[i].is_ascii_digit() {
                    raw.push(chars[i]);
                    i += 1;
                    col += 1;
                }
            }
            if is_float {
                tokens.push(Token {
                    kind: TokenKind::FloatLit(raw),
                    line: start_line,
                    col: start_col,
                });
            } else {
                let v = raw
                    .parse::<i64>()
                    .map_err(|_| format!("第 {start_line} 行第 {start_col} 列：无效整数 {raw}"))?;
                tokens.push(Token {
                    kind: TokenKind::IntLit(v),
                    line: start_line,
                    col: start_col,
                });
            }
            continue;
        }

        // 单字符符号
        tokens.push(Token {
            kind: TokenKind::Symbol(ch),
            line,
            col,
        });
        i += 1;
        col += 1;
    }

    tokens.push(Token {
        kind: TokenKind::Eof,
        line,
        col,
    });
    Ok(tokens)
}
