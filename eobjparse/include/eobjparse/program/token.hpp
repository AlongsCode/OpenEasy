#pragma once

// 易语言二进制语句流令牌标签（用于 0x03 / 0x05 段）。
// 本头文件保持独立且兼容 C++17+（不依赖 C++23 / <expected>）。

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace eobjparse::program {

enum class Token : std::uint8_t {
    ArgumentsEnd          = 0x01,
    EmptyArgument         = 0x16,
    NumberLiteral         = 0x17,
    BooleanLiteral        = 0x18,
    DateTimeLiteral       = 0x19,
    TextLiteral           = 0x1A,
    ProjectConstant       = 0x1B,
    LibraryConstant       = 0x1C,
    VariableReference     = 0x1D,
    SubprogramAddress     = 0x1E,
    ArrayLiteralBegin     = 0x1F,
    ArrayLiteralEnd       = 0x20,
    CallExpression        = 0x21,
    CallExpressionVariant = 0x22,
    SdkTypeElement        = 0x23,
    UInt64Literal         = 0x24,

    NoCallTarget          = 0x36,
    ReferenceEnd          = 0x37,
    ReferenceBegin        = 0x38,
    MemberAccess          = 0x39,
    ArrayIndexBegin       = 0x3A,
    IntegerArrayIndex     = 0x3B,

    ElseSeparator         = 0x50,
    IfBranchEnd           = 0x51,
    IfTrueBranchEnd       = 0x52,
    CaseBranchEnd         = 0x53,
    DefaultBranchEnd      = 0x54,
    LoopBodyEnd           = 0x55,

    CallStatement         = 0x6A,
    IfStatement           = 0x6B,
    IfTrueStatement       = 0x6C,
    SwitchBegin           = 0x6D,
    CaseStatement         = 0x6E,
    DefaultSeparator      = 0x6F,
    LoopBegin             = 0x70,
    LoopTail              = 0x71,
    IfEnd                 = 0x72,
    IfTrueEnd             = 0x73,
    SwitchEnd             = 0x74,
    EditPlaceholder       = 0x75,
};

[[nodiscard]] constexpr std::uint8_t TokenByte(Token token) noexcept {
    return static_cast<std::uint8_t>(token);
}

enum class TokenClass : std::uint8_t {
    Unknown    = 0,
    Literal    = 1, // 0x16..0x24
    Operand    = 2, // 0x36..0x3B
    Terminator = 3, // 0x01
    Statement  = 4, // 0x6A..0x75
    Separator  = 5, // 0x50..0x55
};

[[nodiscard]] constexpr TokenClass ClassOfToken(std::uint8_t byte) noexcept {
    if (byte >= TokenByte(Token::CallStatement) && byte <= TokenByte(Token::EditPlaceholder))
        return TokenClass::Statement;
    if (byte >= TokenByte(Token::ElseSeparator) && byte <= TokenByte(Token::LoopBodyEnd))
        return TokenClass::Separator;
    if (byte >= TokenByte(Token::NoCallTarget) && byte <= TokenByte(Token::IntegerArrayIndex))
        return TokenClass::Operand;
    if (byte >= TokenByte(Token::EmptyArgument) && byte <= TokenByte(Token::UInt64Literal))
        return TokenClass::Literal;
    if (byte == TokenByte(Token::ArgumentsEnd))
        return TokenClass::Terminator;
    return TokenClass::Unknown;
}

[[nodiscard]] constexpr bool IsCallStatement(std::uint8_t byte) noexcept {
    switch (static_cast<Token>(byte)) {
        case Token::CallStatement:
        case Token::IfStatement:
        case Token::IfTrueStatement:
        case Token::CaseStatement:
        case Token::LoopBegin:
        case Token::LoopTail:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] constexpr bool IsStatementTag(std::uint8_t byte) noexcept {
    return IsCallStatement(byte) || byte == TokenByte(Token::CallExpression);
}

[[nodiscard]] constexpr bool IsBlockHeader(std::uint8_t byte) noexcept {
    switch (static_cast<Token>(byte)) {
        case Token::IfStatement:
        case Token::IfTrueStatement:
        case Token::SwitchBegin:
        case Token::LoopBegin:
            return true;
        default:
            return false;
    }
}

[[nodiscard]] constexpr bool IsBlockEnd(std::uint8_t byte) noexcept {
    return byte >= TokenByte(Token::IfEnd) && byte <= TokenByte(Token::SwitchEnd);
}

[[nodiscard]] constexpr bool IsBlockCloser(std::uint8_t byte) noexcept {
    return byte >= TokenByte(Token::LoopTail) && byte <= TokenByte(Token::SwitchEnd);
}

[[nodiscard]] constexpr bool IsBlockSeparator(std::uint8_t byte) noexcept {
    return byte >= TokenByte(Token::ElseSeparator) && byte <= TokenByte(Token::LoopBodyEnd);
}

namespace CallLibrary {
inline constexpr std::uint16_t kPendingText    = 0xFFFFu;
inline constexpr std::uint16_t kUserSubprogram = 0xFFFEu;
inline constexpr std::uint16_t kDllCommand     = 0xFFFDu;
inline constexpr std::uint16_t kSpecialTarget  = 0xFFFCu;
} // namespace CallLibrary

inline constexpr std::size_t kCallTagSize             = 1u;
inline constexpr std::size_t kCallPrefixSize          = 12u;
inline constexpr std::size_t kCallCommandOffset       = 1u;
inline constexpr std::size_t kCallLibraryOffset       = 5u;
inline constexpr std::size_t kCallFlagsOffset         = 7u;
inline constexpr std::size_t kCallFirstTextLenOffset  = 9u;
inline constexpr std::size_t kCallFirstTextDataOffset = 13u;
inline constexpr std::size_t kCallFixedHeaderBytes    = 17u;
inline constexpr std::size_t kCallPrefixLibraryOffset = 4u;
inline constexpr std::size_t kCallPrefixFlagsOffset   = 6u;
inline constexpr std::size_t kCallPrefixTextLenOffset = 8u;
inline constexpr std::size_t kCallPrefixSecondLenBase = 12u;
inline constexpr std::size_t kCallPrefixTargetBase    = 16u;

inline constexpr std::uint32_t kCallResultReferenceId = 0x0500FFFEu;

// 返回二进制语句令牌的 UTF-8 中文名称（由 token.cpp 统一以 UTF-8 编译，避免非 /utf-8 调用方乱码）。
[[nodiscard]] std::string_view TokenName(std::uint8_t byte) noexcept;

} // namespace eobjparse::program
