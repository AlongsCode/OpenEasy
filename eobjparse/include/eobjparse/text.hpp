#pragma once

// eobjparse 文本编码与标识符辅助工具。

#include <cstdint>
#include <string>
#include <string_view>

namespace eobjparse::text {

// 与 SystemInfo::charset 及 edk::abi::lang 一一对应。
enum class Charset : std::uint32_t {
    Unknown = 0,
    Gbk     = 1,
    Ascii   = 2,
    Big5    = 3,
    Sjis    = 4,
    Utf8    = 5,
};

[[nodiscard]] std::string_view CharsetName(Charset charset) noexcept;

// 归档遗留 ANSI 字节流 <-> 内部 UTF-8 互转。
// 平台说明：UTF-8 与 ASCII 路径完全由纯 C++ 处理，零系统调用；
// 历史代码页（GBK/Big5/Shift-JIS）在 Windows 下使用 MultiByteToWideChar/WideCharToMultiByte，
// 在 POSIX 平台下回退使用 <iconv.h>。
[[nodiscard]] std::string DecodeToUtf8(std::string_view bytes, Charset charset);
[[nodiscard]] std::string EncodeFromUtf8(std::string_view utf8, Charset charset);

[[nodiscard]] std::string GbkToUtf8(std::string_view gbk);
[[nodiscard]] std::string Utf8ToGbk(std::string_view utf8);

// 跨平台纯 UTF-8 忽略 ASCII 大小写比较（用于事件名/编译条件宏匹配，不依赖 Win32 CompareStringOrdinal）。
[[nodiscard]] bool CaseInsensitiveEqualUtf8(std::string_view a, std::string_view b) noexcept;

// 计算原版 e.exe 可丢失程序段（0x05）救援名表的检索哈希键（e.exe:0x40AA75）。
[[nodiscard]] std::uint32_t ComputeSavedNameKey(std::string_view utf8Name,
                                                Charset charset = Charset::Gbk);

} // namespace eobjparse::text
