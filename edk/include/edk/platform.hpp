#pragma once

// 扩展目标平台声明表 C-ABI（NotifyLib::NasGetPlatformTable = 1055）。
// 突破原版 lib2.h 高 4 位 OsFlag 限制，以 64 位 ExtOs 掩码声明 HarmonyOS/iOS/macOS 等平台，
// 保持原有 ABI 结构体布局不变，与 Rust edk-abi 逐字节对齐。

#include <edk/abi.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace edk::platform {

inline constexpr std::uint32_t kPlatformTableAbiVersion = 1u;
inline constexpr std::uint32_t kMaxPlatformOverrides    = 4096u;

using os_mask_t = std::uint64_t;

// 64 位扩展操作系统掩码（低 4 位对应历史 OsFlag，高 60 位留给现代平台）
enum class ExtOs : os_mask_t {
    None       = 0ull,
    Windows    = 1ull << 0,
    Linux      = 1ull << 1,
    Unix       = 1ull << 2,
    Android    = 1ull << 3,
    HarmonyOS  = 1ull << 4,
    iOS        = 1ull << 5,
    macOS      = 1ull << 6,
    LegacyAll  = Windows | Linux | Unix | Android,
    KnownAll   = Windows | Linux | Unix | Android | HarmonyOS | iOS | macOS,
};
static_assert(sizeof(ExtOs) == 8, "edk::platform::ExtOs must be 8 bytes");

[[nodiscard]] constexpr os_mask_t Raw(ExtOs value) noexcept {
    return static_cast<os_mask_t>(value);
}

[[nodiscard]] constexpr ExtOs operator|(ExtOs a, ExtOs b) noexcept {
    return static_cast<ExtOs>(Raw(a) | Raw(b));
}

[[nodiscard]] constexpr ExtOs operator&(ExtOs a, ExtOs b) noexcept {
    return static_cast<ExtOs>(Raw(a) & Raw(b));
}

[[nodiscard]] constexpr ExtOs operator~(ExtOs a) noexcept {
    return static_cast<ExtOs>(~Raw(a));
}

[[nodiscard]] constexpr bool HasOs(os_mask_t mask, ExtOs target) noexcept {
    return (mask & Raw(target)) != 0ull;
}

[[nodiscard]] constexpr os_mask_t from_legacy_bits(std::uint32_t legacy32) noexcept {
    os_mask_t out = 0ull;
    if ((legacy32 & abi::os_win) != 0u)     out |= Raw(ExtOs::Windows);
    if ((legacy32 & abi::os_linux) != 0u)   out |= Raw(ExtOs::Linux);
    if ((legacy32 & abi::os_unix) != 0u)    out |= Raw(ExtOs::Unix);
    if ((legacy32 & abi::os_android) != 0u) out |= Raw(ExtOs::Android);
    return out;
}

[[nodiscard]] constexpr ExtOs from_legacy_os(abi::OsFlag os) noexcept {
    return static_cast<ExtOs>(from_legacy_bits(abi::Raw(os)));
}

[[nodiscard]] constexpr os_mask_t from_legacy_cmd_state(std::uint16_t cmd_state) noexcept {
    return from_legacy_bits(static_cast<std::uint32_t>(cmd_state) << 16u);
}

[[nodiscard]] constexpr os_mask_t from_legacy_event_state(std::uint32_t event_state) noexcept {
    return from_legacy_bits((event_state & abi::event_os(abi::os_all)) << 1u);
}

[[nodiscard]] constexpr std::uint32_t to_legacy_bits(os_mask_t ext_mask) noexcept {
    std::uint32_t out = 0u;
    if (HasOs(ext_mask, ExtOs::Windows)) out |= abi::os_win;
    if (HasOs(ext_mask, ExtOs::Linux))   out |= abi::os_linux;
    if (HasOs(ext_mask, ExtOs::Unix))    out |= abi::os_unix;
    if (HasOs(ext_mask, ExtOs::Android)) out |= abi::os_android;
    return out;
}

[[nodiscard]] constexpr const char* display_name(ExtOs os) noexcept {
    switch (os) {
        case ExtOs::Windows:   return "Windows";
        case ExtOs::Linux:     return "Linux";
        case ExtOs::Unix:      return "Unix";
        case ExtOs::Android:   return "Android";
        case ExtOs::HarmonyOS: return "HarmonyOS";
        case ExtOs::iOS:       return "iOS";
        case ExtOs::macOS:     return "macOS";
        default:               return "Windows";
    }
}

[[nodiscard]] inline std::string format_os_list(os_mask_t mask, std::string_view sep = "/") {
    struct Entry { ExtOs os; const char* name; };
    static constexpr Entry kEntries[] = {
        {ExtOs::Windows,   "Windows"},
        {ExtOs::Linux,     "Linux"},
        {ExtOs::Unix,      "Unix"},
        {ExtOs::Android,   "Android"},
        {ExtOs::HarmonyOS, "HarmonyOS"},
        {ExtOs::iOS,       "iOS"},
        {ExtOs::macOS,     "macOS"},
    };
    std::string out;
    for (const auto& item : kEntries) {
        if (!HasOs(mask, item.os)) continue;
        if (!out.empty()) out.append(sep);
        out.append(item.name);
    }
    if (out.empty()) out = "Windows";
    return out;
}

// 覆盖条目作用对象类型
enum class EntryKind : std::uint32_t {
    Command  = 0u, // index 为 m_pBeginCmdInfo 零基下标
    DataType = 1u, // index 为 m_pDataType 零基下标
};

// 覆盖条目合并模式
enum class OverrideMode : std::uint32_t {
    Replace = 0u, // 将该项完整平台掩码设为 os_mask
    Exclude = 1u, // 从该项已解析掩码中清除 os_mask 对应位
    Include = 2u, // 向该项已解析掩码中追加 os_mask 对应位
};

// 表级解析策略标志（platform_support_table::table_flags）
enum class TableFlags : std::uint32_t {
    None                         = 0u,
    // default_cmd_os / default_type_os 仅自动附加到旧状态已声明 OS_LINUX 的项
    DefaultsRequireLegacyLinux   = 1u << 0,
    // default_cmd_os / default_type_os 仅自动附加到旧状态已声明 OS_ANDROID 的项
    DefaultsRequireLegacyAndroid = 1u << 1,
};

[[nodiscard]] constexpr std::uint32_t Raw(TableFlags value) noexcept {
    return static_cast<std::uint32_t>(value);
}
[[nodiscard]] constexpr TableFlags operator|(TableFlags a, TableFlags b) noexcept {
    return static_cast<TableFlags>(Raw(a) | Raw(b));
}
[[nodiscard]] constexpr TableFlags operator&(TableFlags a, TableFlags b) noexcept {
    return static_cast<TableFlags>(Raw(a) & Raw(b));
}

// C-ABI 单条命令/类型覆盖声明（x86/x64 严格 24 字节无隐式填充）
struct platform_override {
    std::uint32_t kind;     // EntryKind
    std::uint32_t index;    // 0-based index
    std::uint32_t mode;     // OverrideMode
    std::uint32_t reserved; // 必须为 0
    os_mask_t     os_mask;  // ExtOs 位掩码
};
static_assert(sizeof(platform_override) == 24, "edk::platform::platform_override must be 24 bytes");

// C-ABI 支持库扩展平台声明表（由 NotifyLib::NasGetPlatformTable = 1055 返回）
struct platform_support_table {
    std::uint32_t            abi_version;     // 固定为 kPlatformTableAbiVersion (1)
    std::uint32_t            struct_size;     // sizeof(platform_support_table)
    os_mask_t                lib_os;          // 库级扩展 OS 掩码
    os_mask_t                default_cmd_os;  // 命令默认附加的扩展 OS 掩码
    os_mask_t                default_type_os; // 数据类型默认附加的扩展 OS 掩码
    std::uint32_t            override_count;  // overrides 条目数（<= kMaxPlatformOverrides）
    std::uint32_t            table_flags;     // TableFlags 位掩码
    const platform_override* overrides;       // override_count == 0 时可为 nullptr
};

[[nodiscard]] constexpr bool is_valid_table(const platform_support_table* tbl) noexcept {
    if (!tbl) return false;
    if (tbl->abi_version != kPlatformTableAbiVersion) return false;
    if (tbl->struct_size < sizeof(platform_support_table)) return false;
    if (tbl->override_count > kMaxPlatformOverrides) return false;
    if (tbl->override_count > 0u && !tbl->overrides) return false;
    return true;
}

struct ResolvedOs {
    os_mask_t mask = 0ull;
    bool      explicit_mask = false;
};

namespace detail {

[[nodiscard]] constexpr bool passes_default_filter(std::uint32_t table_flags, os_mask_t legacy_mask) noexcept {
    if ((table_flags & Raw(TableFlags::DefaultsRequireLegacyLinux)) != 0u &&
        !HasOs(legacy_mask, ExtOs::Linux)) {
        return false;
    }
    if ((table_flags & Raw(TableFlags::DefaultsRequireLegacyAndroid)) != 0u &&
        !HasOs(legacy_mask, ExtOs::Android)) {
        return false;
    }
    return true;
}

inline void apply_overrides(EntryKind kind, std::uint32_t index,
                            const platform_support_table* tbl,
                            ResolvedOs& out) noexcept {
    if (!is_valid_table(tbl) || tbl->override_count == 0u) return;
    const std::uint32_t raw_kind = static_cast<std::uint32_t>(kind);
    for (std::uint32_t i = 0; i < tbl->override_count; ++i) {
        const auto& ov = tbl->overrides[i];
        if (ov.kind != raw_kind || ov.index != index) continue;
        switch (static_cast<OverrideMode>(ov.mode)) {
            case OverrideMode::Replace:
                out.mask = ov.os_mask;
                out.explicit_mask = true;
                break;
            case OverrideMode::Exclude:
                out.mask &= ~ov.os_mask;
                out.explicit_mask = true;
                break;
            case OverrideMode::Include:
                out.mask |= ov.os_mask;
                out.explicit_mask = true;
                break;
            default:
                break;
        }
    }
}

} // namespace detail

// 解析支持库级别的统一 64 位目标平台掩码（若旧位与扩展表均为空，按历史默认视为 Windows）。
[[nodiscard]] inline os_mask_t resolve_library_os(std::uint32_t legacy_lib_state,
                                                  const platform_support_table* tbl) noexcept {
    os_mask_t mask = from_legacy_bits(legacy_lib_state);
    if (is_valid_table(tbl)) {
        mask |= tbl->lib_os;
    }
    return mask != 0ull ? mask : Raw(ExtOs::Windows);
}

// 解析单条命令的统一 64 位目标平台掩码。
[[nodiscard]] inline ResolvedOs resolve_command_os(std::uint16_t legacy_cmd_state,
                                                   std::uint32_t cmd_index,
                                                   const platform_support_table* tbl) noexcept {
    const os_mask_t legacy = from_legacy_cmd_state(legacy_cmd_state);
    ResolvedOs out{legacy, legacy != 0ull};
    if (is_valid_table(tbl)) {
        if (tbl->default_cmd_os != 0ull && detail::passes_default_filter(tbl->table_flags, legacy)) {
            out.mask |= tbl->default_cmd_os;
            out.explicit_mask = true;
        }
        detail::apply_overrides(EntryKind::Command, cmd_index, tbl, out);
    }
    return out;
}

// 解析单个库数据类型的统一 64 位目标平台掩码。
// 传统 Win32 窗口组件（WindowUnit 且非 UniversalUnit）不自动继承 default_type_os，除非显式覆盖。
[[nodiscard]] inline ResolvedOs resolve_type_os(std::uint32_t legacy_type_state,
                                                std::uint32_t type_index,
                                                const platform_support_table* tbl) noexcept {
    const os_mask_t legacy = from_legacy_bits(legacy_type_state);
    ResolvedOs out{legacy, legacy != 0ull};
    const bool legacy_win_unit =
        ((legacy_type_state & abi::Raw(abi::DataTypeState::WindowUnit)) != 0u) &&
        ((legacy_type_state & abi::Raw(abi::DataTypeState::UniversalUnit)) == 0u);
    if (is_valid_table(tbl)) {
        if (tbl->default_type_os != 0ull && !legacy_win_unit &&
            detail::passes_default_filter(tbl->table_flags, legacy)) {
            out.mask |= tbl->default_type_os;
            out.explicit_mask = true;
        }
        detail::apply_overrides(EntryKind::DataType, type_index, tbl, out);
    }
    return out;
}

// 解析组件属性的目标平台掩码：历史 4 位来自 prop_state，扩展平台位（HarmonyOS/iOS/macOS 等）继承自所属类型。
[[nodiscard]] constexpr ResolvedOs resolve_property_os(std::uint16_t legacy_prop_state,
                                                       os_mask_t owner_type_os) noexcept {
    const os_mask_t legacy = from_legacy_cmd_state(legacy_prop_state);
    const os_mask_t ext_inherited = owner_type_os & ~Raw(ExtOs::LegacyAll);
    const os_mask_t mask = legacy | ext_inherited;
    return ResolvedOs{mask, mask != 0ull};
}

// 解析组件事件的目标平台掩码：历史 4 位来自 event_state，扩展平台位继承自所属类型。
[[nodiscard]] constexpr ResolvedOs resolve_event_os(std::uint32_t legacy_event_state,
                                                    os_mask_t owner_type_os) noexcept {
    const os_mask_t legacy = from_legacy_event_state(legacy_event_state);
    const os_mask_t ext_inherited = owner_type_os & ~Raw(ExtOs::LegacyAll);
    const os_mask_t mask = legacy | ext_inherited;
    return ResolvedOs{mask, mask != 0ull};
}

// 供探测宿主 / EasyCL / IDE 跨进程传递或缓存用的自拥有副本。
struct TableSnapshot {
    os_mask_t                      lib_os = 0ull;
    os_mask_t                      default_cmd_os = 0ull;
    os_mask_t                      default_type_os = 0ull;
    std::uint32_t                  table_flags = 0u;
    std::vector<platform_override> overrides;

    [[nodiscard]] platform_support_table as_abi_table() const noexcept {
        return platform_support_table{
            kPlatformTableAbiVersion,
            static_cast<std::uint32_t>(sizeof(platform_support_table)),
            lib_os,
            default_cmd_os,
            default_type_os,
            static_cast<std::uint32_t>(overrides.size()),
            table_flags,
            overrides.empty() ? nullptr : overrides.data(),
        };
    }

    [[nodiscard]] static TableSnapshot from_abi_table(const platform_support_table& tbl) {
        TableSnapshot out;
        out.lib_os = tbl.lib_os;
        out.default_cmd_os = tbl.default_cmd_os;
        out.default_type_os = tbl.default_type_os;
        out.table_flags = tbl.table_flags;
        if (tbl.override_count > 0u && tbl.overrides && tbl.override_count <= kMaxPlatformOverrides) {
            out.overrides.assign(tbl.overrides, tbl.overrides + tbl.override_count);
        }
        return out;
    }
};

// 供 C++ 支持库作者静态声明 platform_support_table 的便捷构造器。
[[nodiscard]] constexpr platform_support_table make_table(
    ExtOs lib_os,
    ExtOs default_cmd_os,
    ExtOs default_type_os,
    TableFlags flags = TableFlags::None,
    const platform_override* overrides = nullptr,
    std::uint32_t override_count = 0u) noexcept {
    return platform_support_table{
        kPlatformTableAbiVersion,
        static_cast<std::uint32_t>(sizeof(platform_support_table)),
        Raw(lib_os),
        Raw(default_cmd_os),
        Raw(default_type_os),
        override_count,
        Raw(flags),
        overrides,
    };
}

} // namespace edk::platform
