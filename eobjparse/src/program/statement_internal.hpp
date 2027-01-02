#pragma once

// 子程序语句流模块内部共享声明（尺寸推导、表达式解码与调用分类辅助）。

#include <cstddef>
#include <span>
#include <string>

#include "eobjparse/program/statement.hpp"

namespace eobjparse::program::detail {

inline constexpr u32 kMaxDepth = 64u;
inline constexpr u32 kMaxExprDepth = 16u;
inline constexpr u32 kMaxStreamDepth = 256u;
inline constexpr u32 kMaxTokens = 0x40000u;
inline constexpr u8 kStreamSeparatorLast = 0x56u;

[[nodiscard]] inline bool IsCallLikeTag(u8 byte) noexcept {
    return IsStatementTag(byte) || byte == TokenByte(Token::CallExpressionVariant);
}

[[nodiscard]] std::string HexByte(u8 value);

// 单条语句在流中的行长度（到参数结束符 0x01 为止，不含计数注释后的折叠代码块）。
[[nodiscard]] u32 StatementRowLength(std::span<const u8> view, std::size_t at) noexcept;

// 单条语句在流中的总字节数（包含计数注释尾部紧跟的缩略折叠代码块）。
[[nodiscard]] u32 StatementSpan(std::span<const u8> view, std::size_t at) noexcept;

// 解码引用链：0x38 + u32 声明 ID + 修饰* + 0x37。
[[nodiscard]] Argument DecodeChain(
    std::span<const u8> view, std::size_t at, text::Charset charset, u32 depth, u32& span);

// 解析调用语句的前缀、两段文本、接收者与参数列表。
void FillStatementFields(
    std::span<const u8> view, std::size_t at, text::Charset charset, Statement& statement);

} // namespace eobjparse::program::detail
