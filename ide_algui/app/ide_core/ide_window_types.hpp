#pragma once

#include "ide_code_compiler.hpp"
#include "edk/runtime_identity.hpp"
#include "eobjparse/project.hpp"

namespace easycore_ide::core {

// Legacy windows are provided by the core itself. ERT projects need a
// separate provider as long as they own a form, even in a DLL or module.
inline std::string_view required_ui_provider(const eobjparse::Project& raw) {
    using Target = eobjparse::sections::CompileTarget;
    const auto& libs = raw.program.libraries;
    if (libs.empty() || edk::runtime::from_guid(libs.front().guid) != edk::runtime::CoreKind::Ert)
        return {};
    switch (raw.systemInfo.target) {
    case Target::UniversalApp: return "algui";
    case Target::WindowsForm: return "win32";
    case Target::WindowsConsole:
    case Target::WindowsDll:
    case Target::WindowsModule:
    case Target::LinuxConsole:
    case Target::LinuxModule:
        if (!raw.resource.forms.empty()) return "win32";
        break;
    default: break;
    }
    return {};
}

// The provider defines local type numbers. The high word is the project's one-based library slot.
inline uint32_t window_root_type(const eobjparse::Project& raw) {
    const auto& libs = raw.program.libraries;
    if (libs.empty() || edk::runtime::from_guid(libs.front().guid) == edk::runtime::CoreKind::Legacy)
        return 0x00010001u;
    for (size_t slot = 1; slot < libs.size() && slot < 0xffffu; ++slot) {
        if (edk::runtime::same_id(libs[slot].guid, edk::abi::kWin32LibraryGuid))
            return (static_cast<uint32_t>(slot + 1u) << 16u) | 1u;
    }
    return 0u;
}

inline uint32_t window_root_type(const SdkMetadataIndex* sdk) {
    if (!sdk || sdk->ui_kind() != edk::runtime::UiKind::Win32) return 0;
    for (const auto& [slot, lib] : sdk->library_infos()) {
        if (slot == 0 ? edk::runtime::from_guid(lib.guid) == edk::runtime::CoreKind::Legacy
                      : edk::runtime::same_id(lib.guid, edk::abi::kWin32LibraryGuid))
            return ((static_cast<uint32_t>(slot) + 1u) << 16u) | 1u;
    }
    return 0;
}

inline uint32_t window_menu_type(uint32_t root_type) {
    return root_type ? (root_type & 0xffff0000u) | (edk::ids::kFormMenuDataType & 0xffffu) : 0;
}

// 经典 Win32 窗口基类方法继承判定（对齐 easycl saved_statement.cpp 与原版 e.exe）：
// - 可视窗口组件（WindowUnit && !FunctionProvider）：继承除 5 个顶层窗口专属命令外的全部窗口方法
// - 功能型窗口组件（WindowUnit && FunctionProvider，如 时钟/外部数据库/客户/服务器/端口）：仅继承生命周期方法 销毁(216)
inline bool window_base_method_inherited(uint32_t cmd_id, bool is_function_provider) noexcept {
    if (is_function_provider) return cmd_id == 216u;
    return cmd_id != 428u && cmd_id != 430u && cmd_id != 432u && cmd_id != 450u && cmd_id != 451u;
}

} // namespace easycore_ide::core
