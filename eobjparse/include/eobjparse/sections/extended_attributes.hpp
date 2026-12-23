#pragma once

// 段 0x12（扩展属性段 ExtendedAttributes，非关键可选段 important = 0）：
//   为工程内的任意声明（数据类型、成员、子程序、参数、局部变量、程序集/类、
//   全局变量、DLL 命令等）挂载结构化 UTF-8 扩展属性（如 JSON名、忽略JSON、空值省略、
//   可错误、异步、请求路由等）。
//   原版 e.exe 5.9 遇到 important = 0 的未知段会自动安全跳过；
//   同时 IsSourceOnlySection = false，发布 .ec 易模块时仅导出公开声明的扩展属性。

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "eobjparse/archive/format.hpp"
#include "eobjparse/types.hpp"

namespace eobjparse::sections {

inline constexpr u32 kExtendedAttributesMagic = 0x45415452u; // 'E','A','T','R'
inline constexpr u16 kExtendedAttributesVersion = 1u;

enum class AttrTargetKind : u8 {
    Unknown     = 0,
    Assembly    = 1,  // 普通程序集 / 窗口程序集
    Class       = 2,  // 类模块
    Handler     = 3,  // 子程序 / 类方法
    Param       = 4,  // 子程序参数
    Local       = 5,  // 局部变量
    AssemblyVar = 6,  // 程序集变量 / 类成员变量
    Global      = 7,  // 全局变量
    DataType    = 8,  // 自定义数据类型
    Member      = 9,  // 自定义数据类型成员
    DllCommand  = 10, // DLL 命令
    DllParam    = 11, // DLL 命令参数
};

struct ExtendedAttribute {
    u32 targetId = 0;                          // 目标声明 ID（如 DataType.id / Variable.id / Handler.id）
    u32 ownerId = 0;                           // 所属作用域 ID（成员为 DataType.id、参数/局部为 Handler.id、程序集变量为 Assembly.id、DLL参数为 DllCommand.id、顶层声明为 0）
    AttrTargetKind targetKind = AttrTargetKind::Unknown;
    u8 flags = 0;                              // 预留标志位
    u16 reserved = 0;
    std::string name;                          // 规范 UTF-8 属性名（不含前导 '@'，如 "JSON名"、"忽略JSON"）
    std::string value;                         // UTF-8 属性值（如 "user_name"、"真"）

    [[nodiscard]] bool operator==(const ExtendedAttribute&) const = default;
};

struct ExtendedAttributes {
    bool present = false;
    u16 version = kExtendedAttributesVersion;
    u16 flags = 0;
    std::vector<ExtendedAttribute> entries;
    bytes extraTrailing;

    [[nodiscard]] bool Empty() const noexcept { return entries.empty(); }

    [[nodiscard]] std::vector<const ExtendedAttribute*> FindForTarget(
        u32 targetId, u32 ownerId = 0) const;

    [[nodiscard]] const ExtendedAttribute* FindFirst(
        u32 targetId, u32 ownerId, std::string_view attrNameUtf8) const noexcept;

    void RemoveForTarget(u32 targetId, u32 ownerId = 0);
    void RemoveForOwner(u32 ownerId);
    void Add(ExtendedAttribute entry);
};

// 规范化属性名：去除首尾空白及可选前导 '@'。
[[nodiscard]] std::string NormalizeAttributeName(std::string_view rawUtf8);

[[nodiscard]] std::expected<ExtendedAttributes, Diagnostic> ReadExtendedAttributes(
    std::span<const u8> data);
[[nodiscard]] std::expected<ExtendedAttributes, Diagnostic> ReadExtendedAttributes(
    const archive::Archive& archive);

[[nodiscard]] bytes WriteExtendedAttributes(const ExtendedAttributes& attrs);

} // namespace eobjparse::sections
