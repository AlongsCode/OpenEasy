#pragma once

#include <edk/platform.hpp>
#include <edk/runtime_identity.hpp>

namespace easyc::project {

// 与 IDE 共享界面体系判定。一个库可以同时提供平台无关的命令和仅限 Win32 的组件。
struct TargetAvailability {
    bool windows = true;
    bool universal = false;
    bool android = false;
    edk::platform::ExtOs targetOs = edk::platform::ExtOs::None;

    [[nodiscard]] constexpr edk::platform::ExtOs resolved_os() const noexcept {
        if (targetOs != edk::platform::ExtOs::None) return targetOs;
        return android ? edk::platform::ExtOs::Android
             : windows ? edk::platform::ExtOs::Windows
                       : edk::platform::ExtOs::Linux;
    }

    [[nodiscard]] constexpr edk::runtime::UiKind ui() const noexcept {
        using edk::runtime::UiKind;
        return universal ? UiKind::AlGui : windows ? UiKind::Win32 : UiKind::None;
    }

    [[nodiscard]] constexpr bool component(std::uint32_t dtState) const noexcept {
        return edk::runtime::component_supported(ui(), dtState);
    }

    // 命令元数据中的本库类型以一基序号表示，其他库的类型已经带库号。
    [[nodiscard]] static constexpr std::uint32_t signature_type(size_t slot, std::uint32_t type) noexcept {
        type &= ~0x20000000u;
        return type && !(type >> 16) ? (std::uint32_t(slot + 1) << 16) | type : type;
    }

    [[nodiscard]] bool command(size_t slot, const edk::abi::lib_info& lib,
                               const edk::abi::cmd_info& cmd, std::string_view name,
                               const edk::platform::platform_support_table* platformTable = nullptr,
                               std::uint32_t cmdIndex = 0u) const noexcept {
        namespace abi = edk::abi;
        namespace plat = edk::platform;
        if (lib.m_szGuid && !edk::runtime::window_command_supported(ui(), lib.m_szGuid, name))
            return false;
        const auto target = resolved_os();
        const auto libOs = plat::resolve_library_os(abi::Raw(lib.m_dwState), platformTable);
        if (slot && !plat::HasOs(libOs, target)) return false;
        const auto cmdOs = plat::resolve_command_os(abi::Raw(cmd.m_wState), cmdIndex, platformTable);
        return cmdOs.explicit_mask ? plat::HasOs(cmdOs.mask, target)
                                   : (target == plat::ExtOs::Windows || slot != 0u);
    }
};

} // namespace easyc::project
