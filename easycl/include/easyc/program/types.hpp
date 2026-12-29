#pragma once

// 内置数据类型 id 与名称/宽度表 —— 类型枚举直接复用 edk::abi::SystemDataType。

#include <string_view>

#include <edk/abi.hpp>
#include "easyc/types.hpp"

namespace easyc::program {

using BuiltinType = edk::abi::SystemDataType;

[[nodiscard]] constexpr u32 TypeId(BuiltinType type) noexcept { return edk::abi::Raw(type); }

// The IDE uses the unsigned 0x24 payload for integer literals from 2^53
// onwards. Keep the signed range signed, and preserve old small UInt64 tokens.
[[nodiscard]] constexpr u32 WideLiteralType(u64 magnitude) noexcept {
    return TypeId(magnitude >= (u64{1} << 53) && magnitude < (u64{1} << 63)
                  ? BuiltinType::Int64 : BuiltinType::UInt64);
}

// id 是否落在内置类型集合里。
[[nodiscard]] bool IsBuiltinType(u32 id);

// 中文名（UTF-8）；不是内置类型时返回空。
[[nodiscard]] std::string_view BuiltinTypeName(u32 id);

// 英文名（与原版类型表一致）。
[[nodiscard]] std::string_view BuiltinTypeEnglish(u32 id);

// 字节大小；无大小概念（无/通用型/条件语句型）返回 0。
[[nodiscard]] u32 BuiltinTypeSize(u32 id);

// 发射的非数组字段按 DWORD 扩充（64 位目标下指针/文本/字节集/子程序指针/平台整数占 2 个 DWORD）。紧凑数组元素仍使用原始宽度。
[[nodiscard]] u32 BuiltinSlotDwords(u32 id, bool pointer64 = false);

}  // namespace easyc::program
