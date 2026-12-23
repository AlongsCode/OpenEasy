#pragma once

// 结构体静态描述表 C-ABI（供编译器生成供 JSON.从结构/到结构 使用的 packed 成员偏移表）。

#include <cstddef>
#include <cstdint>

namespace edk::reflect {

inline constexpr std::uint32_t kReflectAbiVersion = 1u;

// 成员基础类型编码（与 easycl packed <{...}> 内存模型严格对齐）
enum class TypeKind : std::uint8_t {
    Void     = 0,
    Byte     = 1,  // 字节型：结构体成员槽占 4B (i32 零扩展)，数组元素占 1B (u8)
    Short    = 2,  // 短整数型：结构体成员槽占 4B (i32 符号扩展)，数组元素占 2B (i16)
    UInt16   = 3,  // 无符号短整数型：结构体成员槽占 4B (i32)，数组元素占 2B (u16)
    Int      = 4,  // 整数型：4B (i32)
    UInt32   = 5,  // 无符号整数型：4B (u32)
    Int64    = 6,  // 长整数型：8B (i64)
    UInt64   = 7,  // 无符号长整数型：8B (u64)
    IntPtr   = 8,  // 整数指针型：sizeof(void*)
    UIntPtr  = 9,  // 无符号整数指针型：sizeof(void*)
    Float    = 10, // 小数型：4B (float)
    Double   = 11, // 双精度小数型：8B (double)
    Bool     = 12, // 逻辑型：4B (i32: 0 / 非 0)
    DateTime = 13, // 日期时间型：8B (double: OLE DATE)
    Text     = 14, // 文本型：ptr -> C 字符串 (char*，空指针视为空串)
    Bin      = 15, // 字节集：ptr -> [i32 dim=1, i32 len, u8 bytes...]
    Json     = 16, // JSON 对象：ptr -> [json_handle*] (1 槽堆盒)
    Struct   = 17, // 嵌套自定义数据类型：ptr -> packed 结构体堆内存
};

// 成员扩展属性与结构标志位
enum class FieldFlags : std::uint32_t {
    None       = 0u,
    IgnoreJson = 1u << 0, // @忽略JSON
    OmitEmpty  = 1u << 1, // @空值省略
    Required   = 1u << 2, // @必填
    ReadOnly   = 1u << 3, // @只读
    IsArray    = 1u << 4, // 数组成员：结构体槽内存放 ptr -> [i32 dims, i32 bound0, ..., elems...]
    ByRef      = 1u << 5, // 预留
};

[[nodiscard]] constexpr std::uint32_t Raw(FieldFlags f) noexcept {
    return static_cast<std::uint32_t>(f);
}
[[nodiscard]] constexpr FieldFlags operator|(FieldFlags a, FieldFlags b) noexcept {
    return static_cast<FieldFlags>(Raw(a) | Raw(b));
}
[[nodiscard]] constexpr bool HasFieldFlag(std::uint32_t flags, FieldFlags bit) noexcept {
    return (flags & Raw(bit)) != 0u;
}

struct struct_desc;

// 与 easycl 生成的 @easy_new_XXXXXXXX(ptr %slot) / @easy_release_XXXXXXXX(ptr %slot) 精确匹配的 C 函数指针
using struct_slot_fn = void (*)(void** slot);

// 指针字段前置，避免 x86 (28B) / x64 (40B) 隐式填充。
struct field_desc {
    const char*        name_utf8;      // 成员原始名（UTF-8）
    const char*        json_name_utf8; // JSON 键名（未指定 @JSON名 时等于 name_utf8）
    const struct_desc* sub_desc;       // 嵌套结构体 / 结构体数组元素描述（非结构体为 nullptr）
    std::uint32_t      offset;         // 在 packed <{...}> 结构体中的精确字节偏移
    std::uint32_t      elem_size;      // 非数组时为结构体槽字节宽；数组时为单个数组元素字节宽
    std::uint32_t      flags;          // FieldFlags 位掩码
    std::uint8_t       type_kind;      // TypeKind
    std::uint8_t       array_dims;     // 数组维数（0 表示非数组）
    std::uint16_t      reserved;       // 保留置 0
};

static_assert(sizeof(field_desc) == 3u * sizeof(void*) + 16u,
              "edk::reflect::field_desc must have zero implicit padding");

// 结构体静态描述表（指针前置，x86=36B / x64=56B，无隐式填充）
struct struct_desc {
    const char*       name_utf8;   // 数据类型名（UTF-8）
    const field_desc* fields;      // 成员描述表首地址
    struct_slot_fn    new_fn;      // 可选：分配并默认初始化结构体到 *slot (@easy_new_XXXXXXXX)
    struct_slot_fn    release_fn;  // 可选：释放 *slot 并置空 (@easy_release_XXXXXXXX)
    std::uint32_t     abi_version; // 固定为 kReflectAbiVersion (1)
    std::uint32_t     struct_size; // sizeof(struct_desc)
    std::uint32_t     type_id;     // .e 工程中的 DataType ID (如 0x41000001)
    std::uint32_t     byte_size;   // packed <{...}> 结构体总字节数
    std::uint32_t     field_count; // fields 数组长度
    std::uint32_t     flags;       // 结构体级扩展标志（预留置 0）
};

static_assert(sizeof(struct_desc) == 4u * sizeof(void*) + 24u,
              "edk::reflect::struct_desc must have zero implicit padding");

} // namespace edk::reflect
