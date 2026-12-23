#pragma once

// 段 0x01（用户信息段 UserInfo）—— 10 个文本字段 + 4 个版本号 u32 + omitVersion u32 +
// 20 字节编译插件名 + exportPublicClassMethods u32 + reservedTail u32。
// 已对照原版 e.exe:0x455781（保存）与 e.exe:0x4561E0（读取）核对。

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/text.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

inline constexpr std::size_t kUserInfoCompilerPluginBytes = 20u;
inline constexpr std::size_t kUserInfoFixedTailBytes = 48u; // 5*u32 + 20B + 2*u32

struct UserInfo {
    std::string programName;
    std::string programDescription;
    std::string author;
    std::string postalCode;
    std::string address;
    std::string phone;
    std::string fax;         // IDE 中显示为“QQ/传真”
    std::string email;
    std::string homepage;
    std::string copyright;   // IDE 中显示为“其他/版权声明”

    u32 major = 1;
    u32 minor = 0;
    u32 build = 0;
    u32 revision = 0;
    u32 omitVersion = 0;     // 0 表示写入程序版本信息，非 0 表示忽略版本信息
    bool writeVersionInApp = true;

    std::string compilerPlugin;                        // 解码后的 UTF-8 文本（在 NUL 处截断）
    std::array<u8, kUserInfoCompilerPluginBytes> rawCompilerPlugin{}; // 原始 20 字节定长字段
    bool useRawCompilerPlugin = false;                 // 为 true 时按原样写出填充字节

    u32 exportPublicClassMethodsRaw = 0;               // +0x50 原始 u32 值
    bool exportPublicClassMethods = false;
    u32 reservedTail = 0;                              // +0x54 尾部保留字（原版 e.exe 构造清零、序列化原样透传，业务逻辑零消费）
    bytes extraTrailing;                               // 防御性保留字段（若存在多余尾部字节）
};

[[nodiscard]] std::expected<UserInfo, Diagnostic> ReadUserInfo(std::span<const u8> data,
                                                               text::Charset charset);
[[nodiscard]] std::expected<UserInfo, Diagnostic> ReadUserInfo(const archive::Archive& archive,
                                                               text::Charset charset);

// 当 stripAuthorForModule 为 true 时，复现原版 e.exe:0x455781 发布 .ec 模块的行为：清空 strings[2..9]。
[[nodiscard]] bytes WriteUserInfo(const UserInfo& info, text::Charset charset,
                                  bool stripAuthorForModule = false);

} // namespace eobjparse::sections
