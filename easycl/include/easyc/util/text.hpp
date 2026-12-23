#pragma once

// 文本编码边界 + 终端显示宽度。
//
// 字符集枚举与 ANSI <-> UTF-8 转换直接复用 eobjparse::text，不维护第二份实现。

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "eobjparse/text.hpp"

namespace easyc::text {

using eobjparse::text::Charset;
using eobjparse::text::CharsetName;
using eobjparse::text::DecodeToUtf8;
using eobjparse::text::EncodeFromUtf8;
using eobjparse::text::GbkToUtf8;
using eobjparse::text::Utf8ToGbk;

#if defined(_WIN32)
// Windows 命令行参数是宽字符，路径也可能是非 GBK 字符；CLI 用它做入口转换。
[[nodiscard]] std::string WideToUtf8(std::wstring_view wide);
[[nodiscard]] std::wstring Utf8ToWide(std::string_view utf8);
#endif

// 终端显示宽度：ASCII 记 1，CJK/全角记 2（只用于表格对齐）。
[[nodiscard]] std::size_t DisplayWidth(std::string_view utf8);

// 按显示宽度右侧补空格（不截断）。
[[nodiscard]] std::string PadRight(std::string_view utf8, std::size_t width);

}  // namespace easyc::text
