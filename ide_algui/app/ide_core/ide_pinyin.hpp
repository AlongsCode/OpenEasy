#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace easycore_ide::core {

// 跨平台 UTF-8 拼音匹配引擎（零 <windows.h> / 零 wchar_t / 零 GBK 投影）
//   - 直接解码 UTF-8 码点查 Unicode 基本汉字区（0x4E00..0x9FA5，20,902 字 + 多音字表）
//   - BMP 区间 Unicode 码点与原版 UTF-16 一致

enum class SymbolMatchKind : uint8_t {
    None = 0,
    Exact,                // 原文完全一致（忽略 ASCII 大小写）
    Prefix,               // 原文前缀匹配
    EnglishExact,         // 英文名完全一致
    PinyinInitialsExact,  // 拼音首字母完整匹配（支持多音字）
    PinyinFullExact,      // 全拼完整匹配（支持多音字）
    PinyinMixedExact,     // 汉字与全拼、首字母混输，完整匹配
    EnglishPrefix,        // 英文名前缀匹配
    PinyinInitialsPrefix, // 拼音首字母前缀匹配（如 xxk -> 信息框，支持多音字）
    PinyinSyllablePrefix, // 全拼/混拼前缀匹配（如 xinxikuang / xinxk -> 信息框）
    Substring,            // 原文子串匹配
    EnglishSubstring,     // 英文名子串匹配
};

struct SymbolMatchResult {
    SymbolMatchKind kind = SymbolMatchKind::None;
    int32_t         score = 0;

    explicit operator bool() const noexcept { return kind != SymbolMatchKind::None; }
};

// 提取 UTF-8 文本的拼音首字母（汉字取首读音首字母，ASCII 字母转小写，其余忽略）
std::string pinyin_initials_utf8(std::string_view utf8);

// 提取 UTF-8 文本的全拼（无空格，汉字取首读音全拼，非汉字原样保留并小写 ASCII）
std::string pinyin_full_utf8(std::string_view utf8);

// 跨平台 UTF-8 + 多音字拼音 + 英文名综合匹配
//   - explicit_pinyin_only: 当用户输入显式拼音前缀 ';' / ':' 时为 true，跳过原文前缀只走拼音匹配
//   - whole_only:           为 true 时要求完整匹配（用于推导点成员接收者）
SymbolMatchResult match_symbol_utf8(std::string_view candidate_utf8,
                                    std::string_view english_utf8,
                                    std::string_view query_utf8,
                                    bool explicit_pinyin_only = false,
                                    bool whole_only = false);

// 判断字符串是否全部由 ASCII 字母/数字/下划线/空格构成（适合走拼音匹配）
bool is_ascii_pinyin_query(std::string_view query_utf8) noexcept;

} // namespace easycore_ide::core
