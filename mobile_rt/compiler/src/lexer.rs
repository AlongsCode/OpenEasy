//! Full UTF-8 Chinese & ASCII lexer for Easy (`*.ez`, `*.ui.ez`, and legacy `.e.txt`) source files.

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
    Eq,            // `＝` or `=` (assignment, named UI property, or equality in expressions)
    EqEq,          // `==`
    NotEq,         // `≠`, `!=`, or `<>`
    Gt,            // `>` or `＞`
    Ge,            // `>=`, `≥`, `＞＝`, `>＝`, `＞=`
    Lt,            // `<` or `＜`
    Le,            // `<=`, `≤`, `＜＝`, `<＝`, `＜=`
    Plus,          // `+` or `＋`
    Minus,         // `-` or `－`
    Star,          // `*` or `×`
    Slash,         // `/` or `÷`
    Percent,       // `%`
    PlusAssign,    // `+=` or `＋＝`
    MinusAssign,   // `-=` or `－＝`
    StarAssign,    // `*=` or `×＝`
    SlashAssign,   // `/=` or `÷＝`
    PercentAssign, // `%=`
    PlusPlus,      // `++` or `＋＋`
    MinusMinus,    // `--` or `－－`
    And,           // `且` or `&&`
    Or,            // `或` or `||`
    Bang,          // `!` or `！`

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

        // Numeric literal: hex (0x/0X), binary (0b/0B), decimal integer, float, scientific notation,
        // with optional '_' digit separators between valid digits.
        if ch.is_ascii_digit() {
            lex_number(&chars, &mut i, line, &mut col, &mut tokens, &mut diagnostics);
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
                "非" => TokenKind::Bang,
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
            ('+', Some('=')) | ('＋', Some('=')) | ('+', Some('＝')) | ('＋', Some('＝')) => {
                tokens.push(Token {
                    kind: TokenKind::PlusAssign,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('-', Some('=')) | ('－', Some('=')) | ('-', Some('＝')) | ('－', Some('＝')) => {
                tokens.push(Token {
                    kind: TokenKind::MinusAssign,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('*', Some('=')) | ('×', Some('=')) | ('*', Some('＝')) | ('×', Some('＝')) => {
                tokens.push(Token {
                    kind: TokenKind::StarAssign,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('/', Some('=')) | ('÷', Some('=')) | ('/', Some('＝')) | ('÷', Some('＝')) => {
                tokens.push(Token {
                    kind: TokenKind::SlashAssign,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('%', Some('=')) | ('%', Some('＝')) => {
                tokens.push(Token {
                    kind: TokenKind::PercentAssign,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('+', Some('+')) | ('＋', Some('＋')) => {
                tokens.push(Token {
                    kind: TokenKind::PlusPlus,
                    span: Span::new(line, start_col, start_col + 2),
                });
                i += 2;
                col += 2;
            }
            ('-', Some('-')) | ('－', Some('－')) => {
                tokens.push(Token {
                    kind: TokenKind::MinusMinus,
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

fn lex_number(
    chars: &[char],
    i: &mut usize,
    line: usize,
    col: &mut usize,
    tokens: &mut Vec<Token>,
    diagnostics: &mut Vec<Diagnostic>,
) {
    let len = chars.len();
    let start_col = *col;
    let ch = chars[*i];

    // Helper: scan digits satisfying `pred`, validating '_' separators strictly between digits.
    // Returns `Ok(cleaned_digits)` on success or `Err(msg)` after consuming any malformed tail.
    let scan_digits = |chars: &[char],
                       i: &mut usize,
                       col: &mut usize,
                       pred: fn(char) -> bool,
                       empty_err: &'static str|
     -> Result<String, &'static str> {
        let mut digits = String::new();
        while *i < chars.len() {
            let c = chars[*i];
            if pred(c) {
                digits.push(c);
                *i += 1;
                *col += 1;
            } else if c == '_' {
                if digits.is_empty() || *i + 1 >= chars.len() || !pred(chars[*i + 1]) {
                    *i += 1;
                    *col += 1;
                    while *i < chars.len() && (chars[*i] == '_' || pred(chars[*i])) {
                        *i += 1;
                        *col += 1;
                    }
                    return Err("数字分隔符 '_' 必须位于两个有效数字之间");
                }
                *i += 1;
                *col += 1;
            } else {
                break;
            }
        }
        if digits.is_empty() {
            return Err(empty_err);
        }
        Ok(digits)
    };

    // 1. Hexadecimal integer literal: `0x...` / `0X...`
    if ch == '0' && *i + 1 < len && matches!(chars[*i + 1], 'x' | 'X') {
        *i += 2;
        *col += 2;
        match scan_digits(
            chars,
            i,
            col,
            |c| c.is_ascii_hexdigit(),
            "十六进制字面量缺少有效数字",
        ) {
            Ok(hex_digits) => {
                if *i < len && (chars[*i].is_ascii_alphanumeric() || chars[*i] == '_') {
                    while *i < len && (chars[*i].is_ascii_alphanumeric() || chars[*i] == '_') {
                        *i += 1;
                        *col += 1;
                    }
                    diagnostics.push(Diagnostic::error(
                        "十六进制字面量包含非法字符",
                        Some(Span::new(line, start_col, *col)),
                    ));
                    return;
                }
                let span = Span::new(line, start_col, *col);
                match i64::from_str_radix(&hex_digits, 16) {
                    Ok(v) => tokens.push(Token {
                        kind: TokenKind::Int(v),
                        span,
                    }),
                    Err(_) => diagnostics.push(Diagnostic::error(
                        format!("十六进制整数字面量超出 64 位有符号整数范围 '0x{hex_digits}'"),
                        Some(span),
                    )),
                }
            }
            Err(msg) => {
                while *i < len && (chars[*i].is_ascii_alphanumeric() || chars[*i] == '_') {
                    *i += 1;
                    *col += 1;
                }
                diagnostics.push(Diagnostic::error(
                    msg,
                    Some(Span::new(line, start_col, *col)),
                ));
            }
        }
        return;
    }

    // 2. Binary integer literal: `0b...` / `0B...`
    if ch == '0' && *i + 1 < len && matches!(chars[*i + 1], 'b' | 'B') {
        *i += 2;
        *col += 2;
        match scan_digits(
            chars,
            i,
            col,
            |c| c == '0' || c == '1',
            "二进制字面量缺少有效数字 (0/1)",
        ) {
            Ok(bin_digits) => {
                if *i < len && (chars[*i].is_ascii_alphanumeric() || chars[*i] == '_') {
                    while *i < len && (chars[*i].is_ascii_alphanumeric() || chars[*i] == '_') {
                        *i += 1;
                        *col += 1;
                    }
                    diagnostics.push(Diagnostic::error(
                        "二进制字面量包含非 0/1 数字",
                        Some(Span::new(line, start_col, *col)),
                    ));
                    return;
                }
                let span = Span::new(line, start_col, *col);
                match i64::from_str_radix(&bin_digits, 2) {
                    Ok(v) => tokens.push(Token {
                        kind: TokenKind::Int(v),
                        span,
                    }),
                    Err(_) => diagnostics.push(Diagnostic::error(
                        format!("二进制整数字面量超出 64 位有符号整数范围 '0b{bin_digits}'"),
                        Some(span),
                    )),
                }
            }
            Err(msg) => {
                let has_non_bin_digit = *i < len && chars[*i].is_ascii_digit();
                while *i < len && (chars[*i].is_ascii_alphanumeric() || chars[*i] == '_') {
                    *i += 1;
                    *col += 1;
                }
                let err_msg = if has_non_bin_digit && msg == "二进制字面量缺少有效数字 (0/1)" {
                    "二进制字面量包含非 0/1 数字"
                } else {
                    msg
                };
                diagnostics.push(Diagnostic::error(
                    err_msg,
                    Some(Span::new(line, start_col, *col)),
                ));
            }
        }
        return;
    }

    // 3. Decimal integer, float, or scientific notation
    let mut lexeme = match scan_digits(chars, i, col, |c| c.is_ascii_digit(), "数字字面量无效") {
        Ok(digits) => digits,
        Err(msg) => {
            diagnostics.push(Diagnostic::error(
                msg,
                Some(Span::new(line, start_col, *col)),
            ));
            return;
        }
    };

    let mut is_float = false;

    // Optional fractional part: `.digits` (only when '.' is followed by an ASCII digit)
    if *i + 1 < len && chars[*i] == '.' && chars[*i + 1].is_ascii_digit() {
        is_float = true;
        lexeme.push('.');
        *i += 1;
        *col += 1;
        match scan_digits(chars, i, col, |c| c.is_ascii_digit(), "小数部分缺少数字") {
            Ok(frac) => lexeme.push_str(&frac),
            Err(msg) => {
                diagnostics.push(Diagnostic::error(
                    msg,
                    Some(Span::new(line, start_col, *col)),
                ));
                return;
            }
        }
    } else if *i + 1 < len && chars[*i] == '.' && chars[*i + 1] == '_' {
        // Reject `1._5` rather than silently splitting into `1` `.` `_5` when digits follow
        let look = *i + 2;
        if look < len && chars[look].is_ascii_digit() {
            *i += 2;
            *col += 2;
            while *i < len && (chars[*i].is_ascii_digit() || chars[*i] == '_') {
                *i += 1;
                *col += 1;
            }
            diagnostics.push(Diagnostic::error(
                "数字分隔符 '_' 必须位于两个有效数字之间",
                Some(Span::new(line, start_col, *col)),
            ));
            return;
        }
    }

    // Optional scientific notation exponent: `e[+|-]digits` / `E[+|-]digits`
    if *i < len && matches!(chars[*i], 'e' | 'E') {
        let exp_char = chars[*i];
        let mut j = *i + 1;
        let mut sign_char: Option<char> = None;
        if j < len && matches!(chars[j], '+' | '-') {
            sign_char = Some(chars[j]);
            j += 1;
        }
        if j < len && chars[j].is_ascii_digit() {
            is_float = true;
            lexeme.push(exp_char);
            if let Some(s) = sign_char {
                lexeme.push(s);
            }
            let advance = j - *i;
            *i = j;
            *col += advance;
            match scan_digits(
                chars,
                i,
                col,
                |c| c.is_ascii_digit(),
                "科学计数法指数部分缺少数字",
            ) {
                Ok(exp_digits) => lexeme.push_str(&exp_digits),
                Err(msg) => {
                    diagnostics.push(Diagnostic::error(
                        msg,
                        Some(Span::new(line, start_col, *col)),
                    ));
                    return;
                }
            }
        } else if j < len && chars[j] == '_' {
            let advance = (j + 1) - *i;
            *i = j + 1;
            *col += advance;
            while *i < len && (chars[*i].is_ascii_digit() || chars[*i] == '_') {
                *i += 1;
                *col += 1;
            }
            diagnostics.push(Diagnostic::error(
                "科学计数法指数前不允许使用下划线 '_'",
                Some(Span::new(line, start_col, *col)),
            ));
            return;
        } else if sign_char.is_some() || j >= len || !is_ident_continue(chars[j]) {
            let advance = j - *i;
            *i = j;
            *col += advance;
            diagnostics.push(Diagnostic::error(
                "科学计数法指数部分缺少数字",
                Some(Span::new(line, start_col, *col)),
            ));
            return;
        }
    }

    let span = Span::new(line, start_col, *col);
    if is_float {
        match lexeme.parse::<f64>() {
            Ok(v) if v.is_finite() => tokens.push(Token {
                kind: TokenKind::Float(v, lexeme),
                span,
            }),
            _ => diagnostics.push(Diagnostic::error(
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
如果真 (总分 ≥ 85 且 标题 ≠ “” 且 非 假)
    说明 ＝ \"得分:\" + 到文本 (总分)
如果真结束
";
        let tokens = tokenize(src).expect("tokenize");
        assert!(tokens.iter().any(|t| t.kind == TokenKind::At));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Int(92)));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Ge));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::And));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Bang));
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

    #[test]
    fn lexes_hex_binary_underscore_and_scientific_literals() {
        let src = "\
a ＝ 0xFF
b ＝ 0X1A_2b
c ＝ 0b1010_0101
d ＝ 0B1100
e ＝ 1_000_000
f ＝ 3.14_15
g ＝ 1e-5
h ＝ 2.5E+3
k ＝ 1_000.2_5e1_0
";
        let tokens = tokenize(src).expect("tokenize extended numeric literals");
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Int(0xFF)));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Int(0x1A2B)));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Int(0b1010_0101)));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Int(0b1100)));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Int(1_000_000)));
        assert!(tokens.iter().any(|t| {
            matches!(&t.kind, TokenKind::Float(v, lex) if (*v - 3.1415).abs() < 1e-12 && lex == "3.1415")
        }));
        assert!(tokens.iter().any(|t| {
            matches!(&t.kind, TokenKind::Float(v, lex) if (*v - 1e-5).abs() < 1e-15 && lex == "1e-5")
        }));
        assert!(tokens.iter().any(|t| {
            matches!(&t.kind, TokenKind::Float(v, lex) if (*v - 2500.0).abs() < 1e-9 && lex == "2.5E+3")
        }));
        assert!(tokens.iter().any(|t| {
            matches!(&t.kind, TokenKind::Float(v, lex) if (*v - 1000.25e10).abs() < 1e2 && lex == "1000.25e10")
        }));
    }

    #[test]
    fn rejects_invalid_numeric_literals_with_clear_diagnostics() {
        let bad_cases = [
            ("空十六进制小写", "x ＝ 0x"),
            ("空十六进制大写", "x ＝ 0X"),
            ("空二进制小写", "x ＝ 0b"),
            ("空二进制大写", "x ＝ 0B"),
            ("十六进制前导下划线", "x ＝ 0x_FF"),
            ("十六进制尾随下划线", "x ＝ 0xFF_"),
            ("十六进制双下划线", "x ＝ 0xFF__00"),
            ("十六进制非法字母", "x ＝ 0x1G"),
            ("二进制非01数字", "x ＝ 0b102"),
            ("二进制前导下划线", "x ＝ 0b_10"),
            ("二进制尾随下划线", "x ＝ 0b10_"),
            ("十进制尾随下划线", "x ＝ 1_000_"),
            ("十进制双下划线", "x ＝ 1__000"),
            ("小数点前下划线", "x ＝ 1_.5"),
            ("小数点后下划线", "x ＝ 1._5"),
            ("小数尾随下划线", "x ＝ 3.14_"),
            ("科学计数法缺指数", "x ＝ 1e"),
            ("科学计数法正号缺指数", "x ＝ 2.5E+"),
            ("科学计数法负号缺指数", "x ＝ 1e-"),
            ("科学计数法指数前下划线", "x ＝ 1e_5"),
            ("科学计数法指数尾随下划线", "x ＝ 1e5_"),
        ];

        for (label, src) in bad_cases {
            let res = tokenize(src);
            assert!(
                res.is_err(),
                "expected lex error for case '{label}' ({src}), got Ok({res:?})"
            );
        }
    }

    #[test]
    fn does_not_split_identifier_starting_with_fei() {
        let src = "非常量 ＝ 非 假\n";
        let tokens = tokenize(src).expect("tokenize");
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Ident("非常量".to_string())));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Bang));
        assert!(tokens.iter().any(|t| t.kind == TokenKind::Bool(false)));
    }
}
