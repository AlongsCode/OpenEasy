//! Full UTF-8 Chinese & ASCII lexer for OpenEasy Mobile `.e.txt` source files.

use crate::span::{Diagnostic, Span};

/// Classification of a single lexical token.
#[derive(Debug, Clone, PartialEq)]
pub enum TokenKind {
    Ident(String),
    Int(i64),
    Float(f64, String),
    Str(String),
    Bool(bool),

    // Punctuation & delimiters
    Dot,
    At,
    Comma,
    Colon,
    Semicolon,
    LParen,
    RParen,
    LBrace,
    RBrace,
    LBracket,
    RBracket,
    Newline,

    // Operators
    Eq,     // `＝` or `=` (assignment, named UI property, or equality in expressions)
    EqEq,   // `==`
    NotEq,  // `≠`, `!=`, or `<>`
    Gt,     // `>` or `＞`
    Ge,     // `>=`, `≥`, `＞＝`, `>＝`, `＞=`
    Lt,     // `<` or `＜`
    Le,     // `<=`, `≤`, `＜＝`, `<＝`, `＜=`
    Plus,   // `+` or `＋`
    Minus,  // `-` or `－`
    Star,   // `*` or `×`
    Slash,  // `/` or `÷`
    Percent,// `%`
    And,    // `且` or `&&`
    Or,     // `或` or `||`
    Bang,   // `!` or `！`

    Eof,
}

/// A lexical token paired with its 1-based source [`Span`].
#[derive(Debug, Clone, PartialEq)]
pub struct Token {
    pub kind: TokenKind,
    pub span: Span,
}

/// Tokenize UTF-8 source text into a sequence of tokens ending with [`TokenKind::Eof`].
pub fn tokenize(source: &str) -> Result<Vec<Token>, Vec<Diagnostic>> {
    let source = source.strip_prefix('\u{FEFF}').unwrap_or(source);
    let chars: Vec<char> = source.chars().collect();
    let len = chars.len();
    let mut i = 0usize;
    let mut line = 1usize;
    let mut col = 1usize;
    let mut tokens: Vec<Token> = Vec::new();
    let mut diagnostics: Vec<Diagnostic> = Vec::new();

    while i < len {
        let ch = chars[i];

        // Skip CR; emit Newline for LF.
        if ch == '\r' {
            i += 1;
            continue;
        }
        if ch == '\n' {
            let span = Span::point(line, col);
            if !matches!(tokens.last().map(|t| &t.kind), Some(TokenKind::Newline)) {
                tokens.push(Token {
                    kind: TokenKind::Newline,
                    span,
                });
            }
            i += 1;
            line += 1;
            col = 1;
            continue;
        }

        // Skip horizontal whitespace (including fullwidth space U+3000).
        if ch == ' ' || ch == '\t' || ch == '\u{3000}' {
            i += 1;
            col += 1;
            continue;
        }

        // Single-quote EasyLanguage line comment: `' ...`
        if ch == '\'' {
            while i < len && chars[i] != '\n' {
                i += 1;
                col += 1;
            }
            continue;
        }

        // C-style line comment: `// ...`
        if ch == '/' && i + 1 < len && chars[i + 1] == '/' {
            while i < len && chars[i] != '\n' {
                i += 1;
                col += 1;
            }
            continue;
        }

        // String literal: ASCII `"..."` or Chinese smart quotes `“...”`
        if ch == '"' || ch == '“' {
            let close_delim = if ch == '"' { '"' } else { '”' };
            let start_col = col;
            let start_line = line;
            i += 1;
            col += 1;
            let mut value = String::new();
            let mut closed = false;

            while i < len {
                let c = chars[i];
                if c == '\n' {
                    break;
                }
                if c == close_delim {
                    i += 1;
                    col += 1;
                    closed = true;
                    break;
                }
                if c == '\\' && i + 1 < len {
                    let next = chars[i + 1];
                    match next {
                        'n' => value.push('\n'),
                        'r' => value.push('\r'),
                        't' => value.push('\t'),
                        '\\' => value.push('\\'),
                        '"' => value.push('"'),
                        '”' => value.push('”'),
                        other => {
                            value.push('\\');
                            value.push(other);
                        }
                    }
                    i += 2;
                    col += 2;
                    continue;
                }
                value.push(c);
                i += 1;
                col += 1;
            }

            if !closed {
                diagnostics.push(Diagnostic::error(
                    format!("字符串字面量未闭合，期望结束引号 '{close_delim}'"),
                    Some(Span::new(start_line, start_col, col)),
                ));
            } else {
                tokens.push(Token {
                    kind: TokenKind::Str(value),
                    span: Span::new(start_line, start_col, col),
                });
            }
            continue;
        }

        // Numeric literal: integer or float
        if ch.is_ascii_digit() {
            let start_col = col;
            let mut lexeme = String::new();
            let mut is_float = false;

            while i < len && chars[i].is_ascii_digit() {
                lexeme.push(chars[i]);
                i += 1;
                col += 1;
            }

            if i + 1 < len && chars[i] == '.' && chars[i + 1].is_ascii_digit() {
                is_float = true;
                lexeme.push('.');
                i += 1;
                col += 1;
                while i < len && chars[i].is_ascii_digit() {
                    lexeme.push(chars[i]);
                    i += 1;
                    col += 1;
                }
            }

            let span = Span::new(line, start_col, col);
            if is_float {
                match lexeme.parse::<f64>() {
                    Ok(v) => tokens.push(Token {
                        kind: TokenKind::Float(v, lexeme),
                        span,
                    }),
                    Err(_) => diagnostics.push(Diagnostic::error(
                        format!("非法的小数字面量 '{lexeme}'"),
                        Some(span),
                    )),
                }
            } else {
                match lexeme.parse::<i64>() {
                    Ok(v) => tokens.push(Token {
                        kind: TokenKind::Int(v),
                        span,
                    }),
                    Err(_) => diagnostics.push(Diagnostic::error(
                        format!("非法的整数字面量 '{lexeme}'"),
                        Some(span),
                    )),
                }
            }
            continue;
        }

        // Identifier or keyword (UTF-8 Chinese or ASCII)
        if is_ident_start(ch) {
            let start_col = col;
            let mut ident = String::new();
            while i < len && is_ident_continue(chars[i]) {
                ident.push(chars[i]);
                i += 1;
                col += 1;
            }
            let span = Span::new(line, start_col, col);
            let kind = match ident.as_str() {
                "真" => TokenKind::Bool(true),
                "假" => TokenKind::Bool(false),
                "且" => TokenKind::And,
                "或" => TokenKind::Or,
                _ => TokenKind::Ident(ident),
            };
            tokens.push(Token { kind, span });
            continue;
        }

        // Multi-character & single-character operators / punctuation
        let start_col = col;
        let next = chars.get(i + 1).copied();

        match (ch, next) {
            ('=', Some('=')) => {
                tokens.push(Token {
                    kind: TokenKind::EqEq,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('!', Some('=')) | ('！', Some('=')) | ('!', Some('＝')) | ('<', Some('>')) | ('＜', Some('＞')) => {
                tokens.push(Token {
                    kind: TokenKind::NotEq,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('>', Some('=')) | ('＞', Some('=')) | ('>', Some('＝')) | ('＞', Some('＝')) => {
                tokens.push(Token {
                    kind: TokenKind::Ge,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('<', Some('=')) | ('＜', Some('=')) | ('<', Some('＝')) | ('＜', Some('＝')) => {
                tokens.push(Token {
                    kind: TokenKind::Le,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('&', Some('&')) => {
                tokens.push(Token {
                    kind: TokenKind::And,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('|', Some('|')) => {
                tokens.push(Token {
                    kind: TokenKind::Or,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            _ => {
                let single = match ch {
                    '.' => Some(TokenKind::Dot),
                    '@' => Some(TokenKind::At),
                    ',' | '，' => Some(TokenKind::Comma),
                    ':' | '：' => Some(TokenKind::Colon),
                    ';' | '；' => Some(TokenKind::Semicolon),
                    '(' | '（' => Some(TokenKind::LParen),
                    ')' | '）' => Some(TokenKind::RParen),
                    '{' | '｛' => Some(TokenKind::LBrace),
                    '}' | '｝' => Some(TokenKind::RBrace),
                    '[' | '［' => Some(TokenKind::LBracket),
                    ']' | '］' => Some(TokenKind::RBracket),
                    '=' | '＝' => Some(TokenKind::Eq),
                    '≠' => Some(TokenKind::NotEq),
                    '>' | '＞' => Some(TokenKind::Gt),
                    '≥' => Some(TokenKind::Ge),
                    '<' | '＜' => Some(TokenKind::Lt),
                    '≤' => Some(TokenKind::Le),
                    '+' | '＋' => Some(TokenKind::Plus),
                    '-' | '－' => Some(TokenKind::Minus),
                    '*' | '×' => Some(TokenKind::Star),
                    '/' | '÷' => Some(TokenKind::Slash),
                    '%' => Some(TokenKind::Percent),
                    '!' | '！' => Some(TokenKind::Bang),
                    _ => None,
                };
                if let Some(kind) = single {
                    tokens.push(Token {
                        kind,
                        span: Span::point(line, start_col),
                    });
                } else {
                    diagnostics.push(Diagnostic::error(
                        format!("无法识别的字符 '{ch}'"),
                        Some(Span::point(line, start_col)),
                    ));
                }
                i += 1;
                col += 1;
            }
        }
    }

    tokens.push(Token {
        kind: TokenKind::Eof,
        span: Span::point(line, col),
    });

    if diagnostics.is_empty() {
        Ok(tokens)
    } else {
        Err(diagnostics)
    }
}

fn is_ident_start(ch: char) -> bool {
    ch == '_' || ch.is_alphabetic()
}

fn is_ident_continue(ch: char) -> bool {
    ch == '_' || ch.is_alphabetic() || ch.is_ascii_digit()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn lexes_chinese_fullwidth_and_ascii_tokens() {
        let src = "\
.版本 2
@状态 总分, 整数型, 92 ' 初始分值
// C++ style comment
如果真 (总分 ≥ 85 且 标题 ≠ “”)
    说明 ＝ \"得分:\" + 到文本 (总分)
如果真结束
";
        let tokens = tokenize(src).expect("tokenize");
        assert!(tokens.iter().any(|t| t.kind == TokenKind::At));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Int(92)));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Ge));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::And));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::NotEq));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Str("得分:".to_string())));
    }

    #[test]
    fn reports_unterminated_string() {
        let src = "x ＝ “未闭合文本\n";
        let errs = tokenize(src).unwrap_err();
        assert_eq!(errs.len(), 1);
        assert!(errs[0].message.contains("未闭合"));
    }
}
