#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace easy_lang {

enum class TokenKind : uint8_t {
    EndOfFile = 0,
    Newline,
    Comment,

    Ident,
    Number,
    String,
    DateTime,
    ConstRef,   // #常量 / #枚举.成员
    SubAddr,    // &子程序
    BoolTrue,   // 真
    BoolFalse,  // 假

    // Delimiters
    LParen,     // ( / （
    RParen,     // ) / ）
    LBracket,   // [ / ［
    RBracket,   // ] / ］
    LBrace,     // { / ｛
    RBrace,     // } / ｝
    Comma,      // , / ，
    Colon,      // : / ：
    ColonColon, // :: / ：：
    Dot,        // . / ．
    Semicolon,  // ; / ；
    At,         // @

    // Operators
    Equal,        // = / ＝ (statement-level assignment or equality)
    EqualEqual,   // == (always equality, never assignment)
    NotEqual,     // ≠ / <> / !=
    Less,         // < / ＜
    Greater,      // > / ＞
    LessEqual,    // ≤ / <=
    GreaterEqual, // ≥ / >=
    Like,         // ≈ / ?= / ？＝ / ？= / ?＝
    Plus,         // + / ＋
    Minus,        // - / －
    Mul,          // * / × / ＊
    Div,          // / / ÷ / ／
    IDiv,         // \ / ＼
    Mod,          // % / ％
    And,          // && / 且
    Or,           // || / 或
    Not,          // ! / ！ / 非
};

enum class NumberBase : uint8_t {
    Decimal = 10,
    Hex     = 16,
    Binary  = 2,
};

struct Token {
    TokenKind kind = TokenKind::EndOfFile;
    std::string text;      // Normalized value (e.g. unquoted string, underscore-free number, name without #/&)
    uint32_t offset = 0;   // Exact UTF-8 byte offset in source
    uint32_t length = 0;   // Exact UTF-8 byte length in source
    uint32_t line = 1;     // 1-based line number
    uint32_t col = 1;      // 1-based UTF-8 byte column within the line

    // Numeric metadata (meaningful when kind == TokenKind::Number)
    NumberBase number_base = NumberBase::Decimal;
    bool is_float = false;

    [[nodiscard]] std::string_view raw(std::string_view source) const noexcept {
        if (offset > source.size()) return {};
        const size_t avail = source.size() - offset;
        return source.substr(offset, length < avail ? length : avail);
    }
};

struct LexDiagnostic {
    uint32_t offset = 0;
    uint32_t length = 0;
    uint32_t line = 1;
    uint32_t col = 1;
    std::string message;
};

struct LexOptions {
    bool keep_comments = true;                 // Emit TokenKind::Comment tokens
    bool keep_newlines = false;                // Emit TokenKind::Newline tokens
    bool ascii_string_escapes = true;          // Interpret \", \\, \n, \r, \t, \0, \uXXXX inside "..."
    bool allow_english_logic_keywords = false; // Treat ASCII And/Or/Not/Mod as logical/mod operators
};

struct LexResult {
    bool ok = true;
    std::vector<Token> tokens;
    std::vector<LexDiagnostic> diagnostics;
};

[[nodiscard]] size_t utf8_char_length(unsigned char lead_byte) noexcept;
[[nodiscard]] bool is_ident_start_utf8(std::string_view s, size_t offset) noexcept;
[[nodiscard]] bool is_ident_continue_utf8(std::string_view s, size_t offset) noexcept;
[[nodiscard]] bool parse_ole_datetime(std::string_view inner, double& out_serial) noexcept;
[[nodiscard]] std::string_view token_kind_name(TokenKind kind) noexcept;

[[nodiscard]] LexResult lex_source(std::string_view source_utf8, const LexOptions& opts = {});

} // namespace easy_lang
