#pragma once

// 易语言 32 位元素 ID 位域定义（对照原版 e.exe 与 krnln_static.lib）：
//   bits 28..31: 作用域（0x1 变量/组件、0x2 局部/菜单、0x3 成员、0x4 类/类型/模块导入）
//   bits 24..27: 组类型（0x4 子程序、0x5 变量、0x6 组件/菜单、0x8 资源、0x9 程序集、0xA DLL）
//   bits  0..23: 作用域内序号

#include <cstdint>

#if (defined(_MSVC_LANG) && _MSVC_LANG >= 201703L) || (!defined(_MSVC_LANG) && __cplusplus >= 201703L)
#define EDK_IDS_INLINE_CONSTEXPR inline constexpr
#define EDK_IDS_NODISCARD [[nodiscard]]
#else
#define EDK_IDS_INLINE_CONSTEXPR static constexpr
#define EDK_IDS_NODISCARD
#endif

namespace edk {
namespace ids {

EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindShift      = 24u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindMask       = 0xFFu;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kLow24Mask      = 0x00FFFFFFu;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kHighByteMask   = 0xFF000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindNibbleMask = 0x0F000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kGroupMask      = 0x0F000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kScopeMask      = 0xF0000000u;

// 高 4 位作用域标志（bits 28..31）
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kScopeVariable     = 0x10000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kScopeLocal        = 0x20000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kScopeMenu         = 0x20000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kScopeMember       = 0x30000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kScopeModuleImport = 0x40000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kScopeDllParam     = 0x40000000u;

// 数据类型高 2 位分类掩码（0x80 = 基础 SDT_*、0x40 = 用户自定义类型/类、0x00 = 支持库类型）
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kTypeCategoryMask   = 0xC0000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kTypeUserScope      = 0x40000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kTypePrimitiveScope = 0x80000000u;

// 常见元素种类的高字节前缀（与低 24 位序号按位或即可构成完整 ID）
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindSubprogram       = 0x04000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindVariable         = 0x05000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindUnit             = 0x06000000u; // 窗口根单元：0x06xxxxxx
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindResource         = 0x08000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindAssembly         = 0x09000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindDllCommand       = 0x0A000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindAssemblyVariable = kScopeVariable | kKindVariable; // 0x15000000
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindFormUnit         = kScopeVariable | kKindUnit;     // 0x16000000
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindFormMenu         = kScopeMenu     | kKindUnit;     // 0x26000000
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindDataType         = 0x41000000u;
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kKindForm             = 0x52000000u;

// 内置菜单项数据类型标识（(核心库槽位=1 << 16) | 菜单类型号=3）
EDK_IDS_INLINE_CONSTEXPR std::uint32_t kFormMenuDataType     = 0x00010003u;

enum class AssemblyKind : std::uint32_t {
    Ordinary = 0x09u, // 普通程序集
    Window   = 0x19u, // 窗口程序集
    Class    = 0x49u, // 类模块程序集
};

enum class ResourceKind : std::uint8_t {
    Constant = 1u, // 常量
    Picture  = 2u, // 图片或图片组
    Sound    = 3u, // 声音
};

EDK_IDS_NODISCARD constexpr std::uint32_t AllType(std::uint32_t id) noexcept {
    return id & kHighByteMask;
}
EDK_IDS_NODISCARD constexpr std::uint32_t SubType(std::uint32_t id) noexcept {
    return id & kScopeMask;
}
EDK_IDS_NODISCARD constexpr std::uint32_t GroupType(std::uint32_t id) noexcept {
    return id & kGroupMask;
}
EDK_IDS_NODISCARD constexpr std::uint32_t Low24(std::uint32_t id) noexcept {
    return id & kLow24Mask;
}
EDK_IDS_NODISCARD constexpr std::uint32_t SetLow24(std::uint32_t id, std::uint32_t value) noexcept {
    return (id & kHighByteMask) | (value & kLow24Mask);
}
EDK_IDS_NODISCARD constexpr bool IsValidId(std::uint32_t id) noexcept {
    return Low24(id) != 0u && GroupType(id) != 0u;
}
EDK_IDS_NODISCARD constexpr std::uint32_t KindByte(std::uint32_t id) noexcept {
    return (id >> kKindShift) & kKindMask;
}
EDK_IDS_NODISCARD constexpr std::uint32_t ScopeOf(std::uint32_t id) noexcept {
    return id & kScopeMask;
}

// 菜单项 ID 判定：组类型 == 0x06000000 且 子类型 == 0x20000000（即高字节为 0x26）
EDK_IDS_NODISCARD constexpr bool IsMenuItemId(std::uint32_t id) noexcept {
    return AllType(id) == kKindFormMenu;
}
EDK_IDS_NODISCARD constexpr bool IsWindowUnitId(std::uint32_t id) noexcept {
    return AllType(id) == kKindUnit;
}
EDK_IDS_NODISCARD constexpr bool IsFormControlId(std::uint32_t id) noexcept {
    return AllType(id) == kKindFormUnit;
}

EDK_IDS_NODISCARD constexpr bool IsUserDataType(std::uint32_t type) noexcept {
    return (type & kTypeCategoryMask) == kTypeUserScope;
}
EDK_IDS_NODISCARD constexpr bool IsPrimitiveDataType(std::uint32_t type) noexcept {
    return (type & kTypeCategoryMask) == kTypePrimitiveScope;
}
EDK_IDS_NODISCARD constexpr bool IsLibraryDataType(std::uint32_t type) noexcept {
    return type != 0u && !IsPrimitiveDataType(type) && !IsUserDataType(type);
}

EDK_IDS_NODISCARD constexpr AssemblyKind AssemblyKindOf(std::uint32_t id) noexcept {
    return static_cast<AssemblyKind>(KindByte(id));
}
EDK_IDS_NODISCARD constexpr bool IsWindowAssembly(std::uint32_t id) noexcept {
    return AssemblyKindOf(id) == AssemblyKind::Window;
}
EDK_IDS_NODISCARD constexpr ResourceKind ResourceKindOf(std::uint32_t id) noexcept {
    return (id >> 28u) == 2u ? ResourceKind::Picture
         : (id >> 28u) == 3u ? ResourceKind::Sound
                             : ResourceKind::Constant;
}

} // namespace ids
} // namespace edk

#undef EDK_IDS_INLINE_CONSTEXPR
#undef EDK_IDS_NODISCARD
